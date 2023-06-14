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

#pragma once

#include <cstdint>
#include <deque>
#include <string>
#include <unordered_map>

#include "utils/LruCache.h"

// An interface to associate pid to a name. Implemented by looking up /proc/PID.
// To lower syscall impact, results are cached with a 100 entry LRU cache.
class Proc {
  public:
    Proc() : cache(kMaxCacheEntries) {}

    ~Proc() = default;

    // Returns the executable name or in the case of an app, the package name associated
    // with a process pid.
    std::string GetName(uint64_t pid);

  private:
    const std::string ReadCmdline(uint64_t pid);
    const std::string ReadComm(uint64_t pid);
    std::string Resolve(uint64_t pid);

    static const uint64_t kMaxCacheEntries = 100;
    android::LruCache<uint64_t, std::string> cache;
};
