/*
 * Copyright (C) 2023 The Android Open Source Project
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

#include "processCache.h"

#include <stdint.h>
#include "android-base/file.h"

const std::string ProcessCache::PollCmdline(uint64_t pid) {
    const std::string path = std::string("/proc/") + std::to_string(pid) + "/cmdline";

    std::string cmdline;
    bool success = android::base::ReadFileToString(path, &cmdline);
    if (!success) {
        return "";
    }

    int start = 0;
    uint64_t len = cmdline.length();
    uint64_t end = len;
    for (uint64_t i = 0; i < len; i++) {
        const char c = cmdline[i];
        if (c == '/') {
            start = i + 1;
            continue;
        }
        if (c == ' ' || c == '\0') {
            end = i;
            break;
        }
    }
    if (start - end > 0) {
        return cmdline.substr(start, end - start);
    }
    return "";
}

const std::string ProcessCache::PollComm(uint64_t pid) {
    const std::string path = std::string("/proc/") + std::to_string(pid) + "/comm";
    std::string cmdline;
    bool success = android::base::ReadFileToString(path, &cmdline);
    if (!success) {
        return "";
    }
    return cmdline;
}

std::string ProcessCache::Resolve(uint64_t pid) {
    std::string cmdline = PollCmdline(pid);
    if (!cmdline.empty()) {
        return cmdline;
    }

    cmdline = PollComm(pid);
    if (!cmdline.empty()) {
        return cmdline;
    }

    return "";
}

std::string ProcessCache::GetName(uint64_t pid) {
    if (cache.has(pid)) {
        return cache.get(pid);
    }

    std::string cmdline = Resolve(pid);
    cache.put(pid, cmdline);
    return cmdline;
}
