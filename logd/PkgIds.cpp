/*
 * Copyright (C) 2020 The Android Open Source Project
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *      http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#include <stdlib.h>
#include <errno.h>
#include <unistd.h>
#include <map>
#include <string>
#include <pthread.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/inotify.h>
#include <packagelistparser/packagelistparser.h>

#define PACKAGES_LIST_FILE  "/data/system/packages.list"

using  AppIdMap = std::map<uid_t, std::string>;
static AppIdMap* appid_to_package;

struct pkgid_map {
    pthread_rwlock_t lock;
    AppIdMap* appid_to_package;
};

static struct pkgid_map global_idmap;

namespace android {
    extern void prdebug(const char* fmt, ...);
}

static bool package_parse_callback(pkg_info *info, void *userdata) {
    struct pkgid_map *global = (struct pkgid_map *)userdata;
    // different pkgName may map to the same uid since shareduiserid.
    if (info->name != NULL && info->name[0] != '\0') {
        global->appid_to_package->emplace(info->uid, info->name);
    }
    packagelist_free(info);
    return true;
}

static bool read_package_list(struct pkgid_map* global) {
    pthread_rwlock_wrlock(&global->lock);

    global->appid_to_package->clear();
    bool rc = packagelist_parse(package_parse_callback, global);
    android::prdebug("read_package_list: found: %d packages", global->appid_to_package->size());

    pthread_rwlock_unlock(&global->lock);
    return rc;
}

static void watch_package_list(struct pkgid_map* global) {
    struct inotify_event *event;
    char event_buf[512];

    int nfd = inotify_init();
    if (nfd == -1) {
        android::prdebug("inotify_init failed");
        return;
    }

    bool active = false;
    while (1) {
        if (!active) {
            int res = inotify_add_watch(nfd, PACKAGES_LIST_FILE, IN_DELETE_SELF);
            if (res == -1) {
                if (errno == ENOENT || errno == EACCES) {
                    android::prdebug("missing " PACKAGES_LIST_FILE "; retrying...");
                    sleep(3);
                    continue;
                } else {
                    android::prdebug("inotify_add_watch failed");
                    return;
                }
            }

            if (read_package_list(global) == false) {
                android::prdebug("read_package_list failed");
                return;
            }
            active = true;
        }

        int event_pos = 0;
        ssize_t res = TEMP_FAILURE_RETRY(read(nfd, event_buf, sizeof(event_buf)));
        if (res == -1) {
            android::prdebug("failed to read inotify event");
            return;
        } else if (static_cast<size_t>(res) < sizeof(*event)) {
            android::prdebug("failed to read inotify event: read %d expected %d",
                       res, sizeof(event_buf));
            return;
        }

        while (res >= static_cast<ssize_t>(sizeof(*event))) {
            int event_size;
            event = reinterpret_cast<struct inotify_event*>(event_buf + event_pos);

            if ((event->mask & IN_IGNORED) == IN_IGNORED) {
                active = false;
            }

            event_size = sizeof(*event) + event->len;
            res -= event_size;
            event_pos += event_size;
        }
    }
}

char* getNameByUid(uid_t uid) {
    pthread_rwlock_rdlock(&global_idmap.lock);

    char* res = nullptr;
    const auto& iter = global_idmap.appid_to_package->find(uid);
    if (iter != global_idmap.appid_to_package->end()) {
        // android::prdebug("getNameByUid: %d => '%s'", uid, iter->second.c_str());
        res = strdup(iter->second.c_str());
    }

    pthread_rwlock_unlock(&global_idmap.lock);
    return res;
}

static void* start_handler(void* data) {
    struct pkgid_map *global = (struct pkgid_map *)data;
    watch_package_list(global);
    return nullptr;
}

void initPkgIds() {
    pthread_t th_wpl;
    pthread_rwlock_init(&global_idmap.lock, nullptr);
    global_idmap.appid_to_package = new AppIdMap;
    pthread_create(&th_wpl, nullptr, start_handler, &global_idmap);
}
