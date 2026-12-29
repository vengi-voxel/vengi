/**
 * @file
 */

#include <gtest/gtest.h>
#include "core/collection/StringMap.h"
#include "core/SharedPtr.h"
#include "core/collection/StringSet.h"

namespace core {

TEST(HashMapTest, testCachedStringHash) {
	const StringCacheHash hasher;
	const StringCacheHash key("key");
	EXPECT_NE(hasher.hash(), key.hash());
	EXPECT_EQ(key.hash(), hasher(key));
	StringSet strings;
	EXPECT_TRUE(strings.insert(key));
	EXPECT_FALSE(strings.insert("key"));
	EXPECT_TRUE(strings.has(String("key")));
}

TEST(HashMapTest, testInsertWithCollisions) {
	Map<int, int, 1> map;
	EXPECT_TRUE(map.putIfAbsent(1, 10));
	EXPECT_TRUE(map.putIfAbsent(2, 20));
	EXPECT_FALSE(map.putIfAbsent(2, 30));
	ASSERT_NE(map.end(), map.find(2));
	EXPECT_EQ(20, map.find(2)->value);
	map.emplace(2, 40);
	EXPECT_EQ(40, map.find(2)->value);
	EXPECT_EQ(2u, map.size());
	Set<int, 1> keys;
	EXPECT_TRUE(keys.insert(1));
	EXPECT_TRUE(keys.insert(2));
	EXPECT_FALSE(keys.insert(2));
	EXPECT_EQ(2u, keys.size());
}

TEST(HashMapTest, testPutGet) {
	core::Map<int64_t, int64_t> map;
	map.put(1, 1);
	map.put(1, 2);
	map.put(2, 1);
	map.put(3, 1337);
	map.put(4, 42);
	map.put(5, 111);
	map.put(6, 1111);
	int64_t value;
	EXPECT_TRUE(map.get(1, value));
	EXPECT_EQ(2, value);
	EXPECT_TRUE(map.get(2, value));
	EXPECT_EQ(1, value);
	EXPECT_TRUE(map.get(3, value));
	EXPECT_EQ(1337, value);
	EXPECT_TRUE(map.get(4, value));
	EXPECT_EQ(42, value);
	EXPECT_TRUE(map.get(5, value));
	EXPECT_EQ(111, value);
	EXPECT_TRUE(map.get(6, value));
	EXPECT_EQ(1111, value);
}

TEST(HashMapTest, testCollision) {
	core::Map<int64_t, int64_t> map;
	for (int64_t i = 0; i < 128; ++i) {
		map.put(i, i);
	}
	int64_t value = 0;
	for (int64_t i = 0; i < 128; ++i) {
		EXPECT_TRUE(map.get(i, value));
		EXPECT_EQ(i, value);
	}
}

TEST(HashMapTest, testClear) {
	core::Map<int64_t, int64_t> map;
	for (int64_t i = 0; i < 16; ++i) {
		map.put(i, i);
	}
	EXPECT_EQ(16u, map.size());
	EXPECT_FALSE(map.empty());
	map.clear();
	EXPECT_EQ(0u, map.size());
	EXPECT_TRUE(map.empty());
}

TEST(HashMapTest, testFind) {
	core::Map<int64_t, int64_t> map;
	for (int64_t i = 0; i < 1024; i += 2) {
		map.put(i, i);
	}
	auto iter = map.find(0);
	EXPECT_NE(map.end(), iter);
	EXPECT_EQ(0u, iter->value);

	iter = map.find(1);
	EXPECT_EQ(map.end(), iter);
}

TEST(HashMapTest, testIterator) {
	core::Map<int64_t, int64_t> map;
	EXPECT_EQ(map.begin(), map.end());
	EXPECT_EQ(map.end(), map.find(42));
	map.put(1, 1);
	EXPECT_NE(map.begin(), map.end());
	EXPECT_EQ(++map.begin(), map.end());
}

TEST(HashMapTest, testStringMap) {
	core::StringMap<bool> map;
	map.put("foo #12", true);
	map.put("bar", false);
	EXPECT_EQ(2u, map.size());
	EXPECT_TRUE(map.hasKey("foo #12"));
	EXPECT_TRUE(map.hasKey("bar"));
	EXPECT_FALSE(map.hasKey("foobar"));
	const core::String key = "foo #12";
	EXPECT_TRUE(map.hasKey(key));
	EXPECT_NE(map.find(key), map.end());
}

TEST(HashMapTest, testIterate) {
	// leave empty buckets
	core::Map<int64_t, int64_t> map;
	for (int64_t i = 0; i < 32; i += 2) {
		map.put(i, i);
	}
	EXPECT_EQ(16u, map.size());
	int cnt = 0;
	for (auto iter = map.begin(); iter != map.end(); ++iter) {
		++cnt;
	}
	EXPECT_EQ(16, cnt);

	for (int64_t i = 0; i < 1024; ++i) {
		map.put(i, i);
	}
	EXPECT_EQ(1024u, map.size());
	cnt = 0;
	for (auto iter = map.begin(); iter != map.end(); ++iter) {
		++cnt;
	}
	EXPECT_EQ(1024, cnt);
}

TEST(HashMapTest, testIterateRangeBased) {
	core::Map<int64_t, int64_t> map;
	for (int64_t i = 0; i < 32; i += 2) {
		map.put(i, i);
	}
	EXPECT_EQ(16u, map.size());
	int cnt = 0;
	for (auto iter : map) {
		EXPECT_EQ(iter->key, iter->value);
		++cnt;
	}
	EXPECT_EQ(16, cnt);
}

TEST(HashMapTest, testStringSharedPtr) {
	core::StringMap<core::SharedPtr<core::String>> map;
	auto foobar = core::make_shared<core::String>("foobar");
	map.put("foobar", foobar);
	map.put("barfoo", core::make_shared<core::String>("barfoo"));
	map.put("foobar", core::make_shared<core::String>("barfoo"));
	for (auto iter = map.begin(); iter != map.end(); ++iter) {
	}
	map.clear();
	foobar = {};
}

TEST(HashMapTest, testCopy) {
	core::StringMap<core::SharedPtr<core::String>> map;
	map.put("foobar", core::make_shared<core::String>("barfoo"));
	auto map2 = map;
	map2.clear();
}

TEST(HashMapTest, testErase) {
	core::StringMap<core::SharedPtr<core::String>> map;
	map.put("foobar", core::make_shared<core::String>("barfoo"));
	EXPECT_EQ(1u, map.size());
	auto iter = map.find("foobar");
	EXPECT_NE(iter, map.end());
	map.erase(iter);
	EXPECT_EQ(0u, map.size());
}

TEST(HashMapTest, testAssign) {
	core::StringMap<core::SharedPtr<core::String>> map;
	map.put("foobar", core::make_shared<core::String>("barfoo"));
	core::StringMap<core::SharedPtr<core::String>> map2;
	map2 = map;
	EXPECT_EQ(1u, map.size());
	EXPECT_EQ(1u, map2.size());
	map2.clear();
	EXPECT_EQ(1u, map.size());
	EXPECT_EQ(0u, map2.size());
}

}
