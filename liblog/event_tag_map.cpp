/*
 * Copyright (C) 2007-2016 The Android Open Source Project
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

#include <assert.h>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>

#include <optional>
#include <string_view>
#include <unordered_map>
#include <vector>

#include <log/event_tag_map.h>
#include <private/android_logger.h>
#include <utils/FastStrcmp.h>
#include <utils/RWLock.h>

#define OUT_TAG "EventTagMap"

// A simple value object that represents an mmapped file.
class MmapHelper {
public:
  // Create a new MmapHelper. Returns an empty optional if there was an error.
  static std::optional<MmapHelper> create(const char* tagfile) {
    int fd = open(tagfile, O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
      return {};
    }
    off_t end = lseek(fd, 0L, SEEK_END);
    if (end < 0) {
      return {};
    }
    (void)lseek(fd, 0L, SEEK_SET);
    void* addr = mmap(NULL, end, PROT_READ, MAP_SHARED, fd, 0);
    int save_errno = errno;
    close(fd);
    errno = save_errno;
    if (addr == MAP_FAILED || addr == nullptr) {
      return {};
    }
    return std::make_optional(MmapHelper(tagfile, addr, end));
  }

  ~MmapHelper() {
    if (addr != nullptr) {
      munmap(addr, len);
    }
  }

  MmapHelper(MmapHelper&& other) noexcept {
    if (addr != nullptr) {
      munmap(addr, len);
    }
    name = other.name;
    addr = other.addr;
    len = other.len;
    other.name = nullptr;
    other.addr = nullptr;
    other.len = 0;
  }

  // No copying
  MmapHelper (const MmapHelper&) = delete;
  MmapHelper& operator= (const MmapHelper&) = delete;

  const char* getName() const { return name; }
  const void* getAddr() const { return addr; }
  size_t getLen() const { return len; }
private:
  MmapHelper(const char* name, void* addr, size_t len) : name(name), addr(addr), len(len) {}

  const char* name = nullptr;
  void* addr = nullptr;
  size_t len = 0;
};

typedef std::pair<std::string_view, std::string_view> TagFmt;

// Map
struct EventTagMap {
  // memory-mapped source files; we get strings from here
  std::vector<MmapHelper> files;

 private:
  std::unordered_map<uint32_t, TagFmt> Idx2TagFmt;
  std::unordered_map<std::string_view, uint32_t> Tag2Idx;
  // protect unordered sets
  android::RWLock rwlock;

 public:
  bool emplaceUnique(uint32_t tag, const TagFmt& tagfmt, bool verbose = false);
  const TagFmt* find(uint32_t tag) const;
  int find(std::string_view tag) const;
};

bool EventTagMap::emplaceUnique(uint32_t tag, const TagFmt& tagfmt,
                                bool verbose) {
  bool ret = true;
  static const char errorFormat[] =
      OUT_TAG ": duplicate tag entries %" PRIu32 ":%.*s:%.*s and %" PRIu32
              ":%.*s:%.*s)\n";
  android::RWLock::AutoWLock writeLock(rwlock);
  {
    auto it = Idx2TagFmt.find(tag);
    if (it != Idx2TagFmt.end()) {
      if (it->second.first == tagfmt.first && it->second.second == tagfmt.second) {
        // Already inserted. Allow duplicates that are exactly the same in case they're
        // event-log-tags from a library that's common to two different binaries on different
        // partitions.
        return true;
      }
      if (verbose) {
        fprintf(stderr, errorFormat, it->first, (int)it->second.first.length(),
                it->second.first.data(), (int)it->second.second.length(),
                it->second.second.data(), tag, (int)tagfmt.first.length(),
                tagfmt.first.data(), (int)tagfmt.second.length(),
                tagfmt.second.data());
      }
      ret = false;
    } else {
      Idx2TagFmt.emplace(std::make_pair(tag, tagfmt));
    }
  }

  {
    auto it = Tag2Idx.find(tagfmt.first);
    if (!tagfmt.second.length() && (it != Tag2Idx.end())) {
      Tag2Idx.erase(it);
      it = Tag2Idx.end();
    }
    if (it == Tag2Idx.end()) {
      Tag2Idx.emplace(std::make_pair(tagfmt.first, tag));
    }
  }

  return ret;
}

const TagFmt* EventTagMap::find(uint32_t tag) const {
  android::RWLock::AutoRLock readLock(const_cast<android::RWLock&>(rwlock));
  auto it = Idx2TagFmt.find(tag);
  if (it == Idx2TagFmt.end()) return NULL;
  return &(it->second);
}

int EventTagMap::find(std::string_view tag) const {
  android::RWLock::AutoRLock readLock(const_cast<android::RWLock&>(rwlock));
  auto it = Tag2Idx.find(std::move(tag));
  if (it == Tag2Idx.end()) return -1;
  return it->second;
}

// The position after the end of a valid section of the tag string,
// caller makes sure delimited appropriately.
static const char* endOfTag(const char* cp) {
  while (*cp && (isalnum(*cp) || strchr("_.-@,", *cp))) ++cp;
  return cp;
}

// Scan one tag line.
//
// "pData" should be pointing to the first digit in the tag number.  On
// successful return, it will be pointing to the last character in the
// tag line (i.e. the character before the start of the next line).
//
// Returns 0 on success, nonzero on failure.
static int scanTagLine(EventTagMap* map, const char*& pData, int line_num) {
  char* ep;
  unsigned long val = strtoul(pData, &ep, 10);
  const char* cp = ep;
  if (cp == pData) {
    fprintf(stderr, OUT_TAG ": malformed tag number on line %d\n", line_num);
    errno = EINVAL;
    return -1;
  }

  uint32_t tagIndex = val;
  if (tagIndex != val) {
    fprintf(stderr, OUT_TAG ": tag number too large on line %d\n", line_num);
    errno = ERANGE;
    return -1;
  }

  while ((*++cp != '\n') && isspace(*cp)) {
  }

  if (*cp == '\n') {
    fprintf(stderr, OUT_TAG ": missing tag string on line %d\n", line_num);
    errno = EINVAL;
    return -1;
  }

  const char* tag = cp;
  cp = endOfTag(cp);
  size_t tagLen = cp - tag;

  if (!isspace(*cp)) {
    fprintf(stderr, OUT_TAG ": invalid tag char %c on line %d\n", *cp, line_num);
    errno = EINVAL;
    return -1;
  }

  while (isspace(*cp) && (*cp != '\n')) ++cp;
  const char* fmt = NULL;
  size_t fmtLen = 0;
  if (*cp && (*cp != '#')) {
    fmt = cp;
    while (*cp && (*cp != '\n') && (*cp != '#')) ++cp;
    while ((cp > fmt) && isspace(*(cp - 1))) --cp;
    fmtLen = cp - fmt;
  }

  // KISS Only report identicals if they are global
  // Ideally we want to check if there are identicals
  // recorded for the same uid, but recording that
  // unused detail in our database is too burdensome.
  bool verbose = true;
  while (*cp && (*cp != '#') && (*cp != '\n')) ++cp;
  if (*cp == '#') {
    do {
      ++cp;
    } while (isspace(*cp) && (*cp != '\n'));
    verbose = !!fastcmp<strncmp>(cp, "uid=", strlen("uid="));
  }

  while (*cp && (*cp != '\n')) ++cp;
#ifdef DEBUG
  fprintf(stderr, "%d: %p: %.*s\n", line_num, tag, (int)(cp - pData), pData);
#endif
  pData = cp;

  if (map->emplaceUnique(
          tagIndex,
          TagFmt(std::make_pair(std::string_view(tag, tagLen), std::string_view(fmt, fmtLen))),
          verbose)) {
    return 0;
  }
  errno = EMLINK;
  return -1;
}

[[clang::no_destroy]]
static const std::vector<const char*> eventTagFiles = {
  "/system/etc/event-log-tags",
  "/system_ext/etc/event-log-tags",
  "/product/etc/event-log-tags",
  "/vendor/etc/event-log-tags",
  "/dev/event-log-tags",
};

// Parse the tags out of the file.
static int parseMapLines(EventTagMap* map, size_t which) {
  const auto& file = map->files[which];
  const char* cp = static_cast<const char*>(file.getAddr());
  size_t len = file.getLen();
  const char* endp = cp + len;

  // insist on EOL at EOF; simplifies parsing and null-termination
  if (!len || (*(endp - 1) != '\n')) {
#ifdef DEBUG
    fprintf(stderr, OUT_TAG ": map file %zu[%zu] missing EOL on last line\n",
            which, len);
#endif
    if (which) {  // do not propagate errors for other files
      return 0;
    }
    errno = EINVAL;
    return -1;
  }

  bool lineStart = true;
  int lineNum = 1;
  while (cp < endp) {
    if (*cp == '\n') {
      lineStart = true;
      lineNum++;
    } else if (lineStart) {
      if (*cp == '#') {
        // comment; just scan to end
        lineStart = false;
      } else if (isdigit(*cp)) {
        // looks like a tag; scan it out
        if (scanTagLine(map, cp, lineNum) != 0) {
          if (!which || (errno != EMLINK)) {
            return -1;
          }
        }
        lineNum++;  // we eat the '\n'
                    // leave lineStart==true
      } else if (isspace(*cp)) {
        // looks like leading whitespace; keep scanning
      } else {
        fprintf(stderr,
                OUT_TAG
                ": unexpected chars (0x%02x) in tag number on line %d\n",
                *cp, lineNum);
        errno = EINVAL;
        return -1;
      }
    } else {
      // this is a blank or comment line
    }
    cp++;
  }

  return 0;
}

// Open the map file and allocate a structure to manage it.
//
// We create a private mapping because we want to terminate the log tag
// strings with '\0'.
EventTagMap* android_openEventTagMap(const char* fileName) {
  std::vector<MmapHelper> files;
  if (fileName == nullptr) {
    files.reserve(eventTagFiles.size());
    for (size_t i=0; i<eventTagFiles.size(); ++i) {
      const auto& file = eventTagFiles[i];
      auto mapped_file = MmapHelper::create(file);
      if (mapped_file.has_value()) {
        files.push_back(std::move(*mapped_file));
      } else {
        fprintf(stderr, OUT_TAG ": mmap(%s) failed: %s\n", file, strerror(errno));
        if (i == 0) {
          // only bail out if /system/etc/event-log-tags failed to open, the others are newer
          // and may not be present on old devices.
          return nullptr;
        }
      }
    }
  } else {
    files.reserve(1);
    auto mapped_file = MmapHelper::create(fileName);
    if (mapped_file.has_value()) {
      files.push_back(std::move(*mapped_file));
    } else {
      fprintf(stderr, OUT_TAG ": mmap(%s) failed: %s\n", fileName, strerror(errno));
      return nullptr;
    }
  }

  EventTagMap* newTagMap = new EventTagMap;
  newTagMap->files = std::move(files);
  for (size_t i=0; i<newTagMap->files.size(); ++i) {
    if (parseMapLines(newTagMap, i) != 0) {
      delete newTagMap;
      return nullptr;
    }
  }

  return newTagMap;
}

// Close the map.
void android_closeEventTagMap(EventTagMap* map) {
  if (map) delete map;
}

// Look up an entry in the map.
const char* android_lookupEventTag_len(const EventTagMap* map, size_t* len, unsigned int tag) {
  if (len) *len = 0;
  const TagFmt* str = map->find(tag);
  if (!str) return NULL;
  if (len) *len = str->first.length();
  return str->first.data();
}

// Look up an entry in the map.
const char* android_lookupEventFormat_len(const EventTagMap* map, size_t* len, unsigned int tag) {
  if (len) *len = 0;
  const TagFmt* str = map->find(tag);
  if (!str) return NULL;
  if (len) *len = str->second.length();
  return str->second.data();
}

