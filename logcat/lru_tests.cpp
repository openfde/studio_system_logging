#include <gtest/gtest.h>
#include "lru.h"

TEST(LRUTest, BasicPutGet) {
    LRUStore store(2);
    ASSERT_EQ(store.size(), 0);

    store.put(1, "1");
    store.put(2, "2");
    ASSERT_EQ(store.size(), 2);
    ASSERT_EQ(store.get(1), "1");
    ASSERT_EQ(store.get(2), "2");
}

TEST(LRUTest, MaxCapacity) {
    LRUStore store(2);
    ASSERT_EQ(store.size(), 0);

    store.put(1, "1");
    store.put(2, "2");
    store.put(2, "3");
    ASSERT_EQ(store.size(), 2);
}

TEST(LRUTest, Rollover) {
    LRUStore store(2);
    ASSERT_EQ(store.size(), 0);

    store.put(1, "1");
    store.put(2, "2");
    store.put(3, "3");

    ASSERT_EQ(store.size(), 2);
    ASSERT_EQ(store.get(1), "");
    ASSERT_EQ(store.get(2), "2");
    ASSERT_EQ(store.get(3), "3");
}

TEST(LRUTest, Overwrite) {
    LRUStore store(10);
    ASSERT_EQ(store.size(), 0);

    store.put(1, "1");
    ASSERT_EQ(store.size(), 1);
    ASSERT_EQ(store.get(1), "1");

    store.put(1, "1");
    ASSERT_EQ(store.size(), 1);
    ASSERT_EQ(store.get(1), "1");
}
