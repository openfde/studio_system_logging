#include <assert.h>
#include <list>
#include <unordered_map>

class LRUStore {
  public:
    LRUStore(size_t max_size_) : max_cache_size_(max_size_){};

    void put(const int64_t pid, const std::string& name) {
        // If the pid is already in the store, just bump it up to mark it as MRU
        // (Most Recently Used).
        auto it = map_.find(pid);
        if (it != map_.end()) {
            store_.splice(store_.begin(), store_, it->second);
            return;
        }

        // Insert in both the store and the map
        store_.emplace_front(pid, name);
        map_.insert(make_pair(pid, store_.begin()));

        // Trim to remain within the max size
        while (map_.size() > max_cache_size_) {
            auto last_it = store_.end();
            last_it--;
            map_.erase(last_it->first);
            store_.pop_back();
        }
    };

    bool has(const int64_t pid) { return map_.find(pid) != map_.end(); };

    std::string get(const int64_t pid) {
        // We don't have it in the store
        if (!has(pid)) {
            return "";
        }

        // We have it.
        // Move entry to the beginning, it becomes the most recently used entry.
        auto it = map_.find(pid);
        store_.splice(store_.begin(), store_, it->second);

        return it->second->second;
    };

    size_t size() { return store_.size(); }

  private:
    std::list<std::pair<int64_t, std::string>> store_;

    // O(1) acccess to the store via a map
    std::unordered_map<int64_t, decltype(store_.begin())> map_;

    // Max number of item this LRU is allowed to store.
    size_t max_cache_size_;
};