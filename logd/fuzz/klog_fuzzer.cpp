/*
 * Copyright 2019 The Android Open Source Project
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

#include <stdint.h>
#include <unistd.h>

#include <android-base/logging.h>

#include "../LogKlog.h"
#include "../LogReaderList.h"
#include "../LogReaderThread.h"
#include "../LogStatistics.h"
#include "../SerializedLogBuffer.h"

char* android::uidToName(uid_t) {
    return strdup("fake");
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    // We want a random tag length and a random remaining message length
    if (data == nullptr || size < 2) {
        return 0;
    }

    android::base::SetMinimumLogSeverity(android::base::ERROR);

    LogReaderList reader_list;
    LogTags tags;
    LogStatistics stats(true, true);
    std::unique_ptr<LogBuffer> log_buffer(new SerializedLogBuffer(&reader_list, &tags, &stats));

    size_t data_left = size;

    LogKlog klog(log_buffer.get(), -1, -1, false, &stats);

    klog.ThreadFunction([&](int, void* buf, size_t count) -> ssize_t {
        if (data_left <= 1) {
            return -1;
        }
        size_t line_size = (*data++ & 0x3FF) + 1;  // Kernel log lines are max 1024 in size;
        data_left--;

        line_size = std::min(line_size, data_left);
        line_size = std::min(line_size, count);
        data_left -= line_size;

        memcpy(buf, data, line_size);
        data += line_size;

        return line_size;
    });

    return 0;
}
