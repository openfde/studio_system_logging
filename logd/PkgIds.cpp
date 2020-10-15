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
#include <thread>
#include <atomic>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/inotify.h>
#include <android-base/logging.h>
#include <android-base/unique_fd.h>
#include <packagelistparser/packagelistparser.h>

#include "PkgIds.h"

using android::base::unique_fd;

#define PACKAGES_LIST_FILE  "/data/system/packages.list"

using  AppIdMap = std::map<uid_t, std::string>;

struct pkgid_map {
    bool active;
    pthread_rwlock_t lock;
    std::atomic<bool> running;
    AppIdMap* appid_to_package;
    std::unique_ptr<std::thread> pklp_thread;

    pkgid_map()
        : running(false),
          appid_to_package(nullptr) {}
};

static struct pkgid_map global_idmap;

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
    LOG(INFO) << "read_package_list, total packages: " << global->appid_to_package->size();

    pthread_rwlock_unlock(&global->lock);
    return rc;
}

static void watch_package_list(struct pkgid_map* global) {
    struct inotify_event *event;
    char event_buf[512];

    unique_fd nfd(inotify_init1(IN_CLOEXEC));
    if (nfd == -1) {
        LOG(FATAL) << "inotify_init failed";
        return;
    }

    global->active = false;
    while (1) {
        if (!global->active) {
            int res = inotify_add_watch(nfd, PACKAGES_LIST_FILE, IN_DELETE_SELF);
            LOG(INFO) << "start watching " PACKAGES_LIST_FILE " ...";
            if (res == -1) {
                if (errno == ENOENT || errno == EACCES) {
                    LOG(INFO) << "missing " PACKAGES_LIST_FILE "; retrying...";
                    sleep(3);
                    continue;
                } else {
                    LOG(ERROR) << "inotify_add_watch failed";
                    return;
                }
            }

            if (read_package_list(global) == false) {
                LOG(ERROR) << "read_package_list failed";
                return;
            }
            global->active = true;
        }

        int event_pos = 0;
        ssize_t res = TEMP_FAILURE_RETRY(read(nfd, event_buf, sizeof(event_buf)));
        if ((res == -1) || (static_cast<size_t>(res) < sizeof(*event))) {
            LOG(ERROR) << "failed to read inotify event, res: " << res;
            global->active = false;
            continue;
        }

        while (res >= static_cast<ssize_t>(sizeof(*event))) {
            int event_size;
            event = reinterpret_cast<struct inotify_event*>(event_buf + event_pos);

            if ((event->mask & IN_IGNORED) == IN_IGNORED) {
                global->active = false;
            }

            event_size = sizeof(*event) + event->len;
            res -= event_size;
            event_pos += event_size;
        }
    }
}

char* getNameByUid(uid_t uid) {
    char* res = nullptr;
    pthread_rwlock_rdlock(&global_idmap.lock);
    if (!global_idmap.active) {
        res = INACTIVE_NAME_VAL;
    } else {
        const auto& iter = global_idmap.appid_to_package->find(uid);
        if (iter != global_idmap.appid_to_package->end()) {
            res = strdup(iter->second.c_str());
        }
    }
    pthread_rwlock_unlock(&global_idmap.lock);
    return res;
}

static void start_handler(struct pkgid_map* global) {
    global->running = true;
    watch_package_list(global);
    global->running = false;
}

void initPkgIds() {
    pthread_t th_wpl;
    pthread_rwlock_init(&global_idmap.lock, nullptr);
    global_idmap.appid_to_package = new AppIdMap;
}

void startPkgMonitor() {
    pthread_rwlock_wrlock(&global_idmap.lock);

    if (global_idmap.pklp_thread.get() == nullptr) {
        global_idmap.pklp_thread = std::make_unique<std::thread>(start_handler, &global_idmap);
    } else if (!global_idmap.running) {
        global_idmap.pklp_thread.reset(new std::thread(start_handler, &global_idmap));
    }

    pthread_rwlock_unlock(&global_idmap.lock);
}
