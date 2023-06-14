#include <assert.h>
#include <list>
#include <unordered_map>

class LRUStore {
  public:
    LRUStore(size_t max_size_) : max_cache_size_(max_size_){};

    void put(const int64_t pid, const std::string& name) {
        // If the pid is already in the store, just bump found up to mark found as MRU
        // (Most Recently Used).
        auto found = map_.find(pid);
        if (found != map_.end()) {
            entries.splice(entries.begin(), entries, found->second);
            return;
        }

        // Insert in both the store and the map
        entries.emplace_front(pid, name);
        map_.insert(make_pair(pid, entries.begin()));

        // Trim to remain within the max size
        while (map_.size() > max_cache_size_) {
            auto lastEntry = --entries.end();
            map_.erase(lastEntry->first);
            entries.pop_back();
        }
    };

    bool has(const int64_t pid) { return map_.find(pid) != map_.end(); };

    std::string get(const int64_t pid) {
        // We don't have found in the store
        if (!has(pid)) {
            return "";
        }

        // We have found.
        // Move entry to the beginning, found becomes the most recently used entry.
        auto found = map_.find(pid);
        entries.splice(entries.begin(), entries, found->second);

        return found->second->second;
    };

    size_t size() { return entries.size(); }

  private:
    std::list<std::pair<int64_t, std::string>> entries;

    // O(1) acccess to the store via a map
    std::unordered_map<int64_t, decltype(entries.begin())> map_;

    // Max number of item this LRU is allowed to store.
    size_t max_cache_size_;
};