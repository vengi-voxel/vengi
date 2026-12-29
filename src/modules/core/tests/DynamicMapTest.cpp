/**
 * @file
 */

#include <gtest/gtest.h>
#include "core/collection/DynamicMap.h"
#include "core/SharedPtr.h"
#include "core/String.h"
#include "core/StringUtil.h"
#include "core/collection/DynamicStringMap.h"
#include "core/collection/DynamicSet.h"

namespace core {

TEST(DynamicMapTest, testInsertWithCollisions) {
	DynamicMap<int, int, 1> map;
	EXPECT_TRUE(map.putIfAbsent(1, 10));
	EXPECT_TRUE(map.putIfAbsent(2, 20));
	EXPECT_FALSE(map.putIfAbsent(2, 30));
	ASSERT_NE(map.end(), map.find(2));
	EXPECT_EQ(20, map.find(2)->value);
	map.emplace(2, 40);
	EXPECT_EQ(40, map.find(2)->value);
	EXPECT_EQ(2u, map.size());
	DynamicSet<int, 1> keys;
	EXPECT_TRUE(keys.insert(1));
	EXPECT_TRUE(keys.insert(2));
	EXPECT_FALSE(keys.insert(2));
	EXPECT_EQ(2u, keys.size());
}

TEST(DynamicMapTest, testResetAfterRemoval) {
	DynamicMap<int, int, 1> map;
	map.reserve(3);
	map.put(1, 1);
	map.put(2, 2);
	map.put(3, 3);
	ASSERT_TRUE(map.remove(2));
	map.reset();
	for (int i = 4; i <= 6; ++i) {
		map.put(i, i);
	}
	for (int i = 4; i <= 6; ++i) {
		int value = 0;
		EXPECT_TRUE(map.get(i, value));
		EXPECT_EQ(i, value);
	}
	map.clear();
	EXPECT_FALSE(map.hasKey(4));
}

TEST(DynamicMapTest, testReuseBlocksAfterResetAndMove) {
	using Map = DynamicMap<int, SharedPtr<int>, 3, privdynamicmap::DefaultHasher, privdynamicmap::EqualCompare, 2>;
	Map map;
	const void *addresses[6];
	for (int i = 0; i < 6; ++i) {
		map.emplace(i, core::make_shared<int>(i));
		addresses[i] = *map.find(i);
	}
	const WeakPtr<int> last(map.find(5)->value);
	Map moved(core::move(map));
	moved.reset();
	EXPECT_TRUE(last.expired());
	moved.emplace(0, core::make_shared<int>(0));
	moved.reset();
	map = core::move(moved);
	for (int i = 0; i < 6; ++i) {
		map.emplace(i, core::make_shared<int>(i));
		ASSERT_NE(map.end(), map.find(i));
		EXPECT_EQ(addresses[i], *map.find(i));
		EXPECT_EQ(i, *map.find(i)->value.get());
	}
	const WeakPtr<int> removed(map.find(2)->value);
	const WeakPtr<int> retained(map.find(4)->value);
	ASSERT_TRUE(map.remove(2));
	EXPECT_TRUE(removed.expired());
	EXPECT_FALSE(retained.expired());
	map.reset();
	EXPECT_TRUE(retained.expired());
	map.emplace(1, core::make_shared<int>(1));
	EXPECT_EQ(addresses[0], *map.find(1));
	moved.emplace(3, core::make_shared<int>(3));
	EXPECT_TRUE(moved.hasKey(3));
}

TEST(DynamicMapTest, testPutGet) {
	core::DynamicMap<int64_t, int64_t, 11, std::hash<int64_t>> map;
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

TEST(DynamicMapTest, testCollision) {
	core::DynamicMap<int64_t, int64_t, 11, std::hash<int64_t>> map;
	for (int64_t i = 0; i < 128; ++i) {
		map.put(i, i);
	}
	int64_t value = 0;
	for (int64_t i = 0; i < 128; ++i) {
		EXPECT_TRUE(map.get(i, value));
		EXPECT_EQ(i, value);
	}
}

TEST(DynamicMapTest, testClear) {
	core::DynamicMap<int, int> reusable;
	reusable.reserve(1);
	reusable.put(1, 1);
	const void *first = *reusable.find(1);
	reusable.reset();
	reusable.put(2, 2);
	EXPECT_EQ(first, *reusable.find(2));
	reusable.put(3, 3);
	reusable.remove(2);
	reusable.reset();
	EXPECT_TRUE(reusable.empty());
	reusable.put(4, 4);
	reusable.put(5, 5);
	EXPECT_EQ(4, reusable.find(4)->value);
	EXPECT_EQ(5, reusable.find(5)->value);

	core::DynamicMap<int64_t, int64_t, 11, std::hash<int64_t>> map;
	for (int64_t i = 0; i < 16; ++i) {
		map.put(i, i);
	}
	EXPECT_EQ(16u, map.size());
	EXPECT_FALSE(map.empty());
	map.clear();
	EXPECT_EQ(0u, map.size());
	EXPECT_TRUE(map.empty());
}

TEST(DynamicMapTest, testResetSparseBuckets) {
	core::DynamicMap<int, core::String, 251> map;
	map.put(0, "first");
	map.put(251, "collision");
	map.put(250, "last");
	map.reset();
	EXPECT_TRUE(map.empty());
	EXPECT_EQ(map.end(), map.begin());
	EXPECT_EQ(map.end(), map.find(250));
	map.put(251, "again");
	map.put(0, "second");
	ASSERT_TRUE(map.remove(251));
	map.reset();
	map.put(0, "reused");
	ASSERT_NE(map.end(), map.find(0));
	EXPECT_EQ("reused", map.find(0)->value);
	map.clear();
	map.clear();
	EXPECT_EQ(map.end(), map.find(0));
}

TEST(DynamicMapTest, testFind) {
	core::DynamicMap<int64_t, int64_t, 11, std::hash<int64_t>> map;
	for (int64_t i = 0; i < 1024; i += 2) {
		map.put(i, i);
	}
	auto iter = map.find(0);
	EXPECT_NE(map.end(), iter);
	EXPECT_EQ(0u, iter->value);

	iter = map.find(1);
	EXPECT_EQ(map.end(), iter);
}

TEST(DynamicMapTest, testIterator) {
	core::DynamicMap<int64_t, int64_t, 11, std::hash<int64_t>> map;
	EXPECT_EQ(map.begin(), map.end());
	EXPECT_EQ(map.end(), map.find(42));
	map.put(1, 1);
	EXPECT_NE(map.begin(), map.end());
	EXPECT_EQ(++map.begin(), map.end());
}

TEST(DynamicMapTest, testIterate) {
	// leave empty buckets
	core::DynamicMap<int64_t, int64_t, 11, std::hash<int64_t>> map;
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

TEST(DynamicMapTest, testIterateRangeBased) {
	core::DynamicMap<int64_t, int64_t, 11, std::hash<int64_t>> map;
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

TEST(DynamicMapTest, testStringSharedPtr) {
	core::DynamicStringMap<core::SharedPtr<core::String>, 4> map;
	auto foobar = core::make_shared<core::String>("foobar");
	map.put("foobar", foobar);
	map.put("barfoo", core::make_shared<core::String>("barfoo"));
	map.put("foobar", core::make_shared<core::String>("barfoo"));
	for (auto iter = map.begin(); iter != map.end(); ++iter) {
	}
	map.clear();
	foobar = {};
}

TEST(DynamicMapTest, testCopy) {
	core::DynamicStringMap<core::SharedPtr<core::String>> map;
	map.put("foobar", core::make_shared<core::String>("barfoo"));
	auto map2 = map;
	map2.clear();
}

TEST(DynamicMapTest, testCopyBlocks) {
	core::DynamicStringMap<core::SharedPtr<core::String>> map;
	for (int i = 0; i < 1024; ++i) {
		map.put(core::string::toString(i), core::make_shared<core::String>("barfoo"));
	}
	auto map2 = map;
	map2.clear();
}

TEST(DynamicMapTest, testCopyBlocksMove) {
	core::DynamicStringMap<core::SharedPtr<core::String>> map;
	for (int i = 0; i < 1024; ++i) {
		map.put(core::string::toString(i), core::make_shared<core::String>("barfoo"));
	}
	core::DynamicStringMap<core::SharedPtr<core::String>> map2;
	map2 = core::move(map);
}

TEST(DynamicMapTest, testMove) {
	core::DynamicStringMap<core::SharedPtr<core::String>> map2;
	{
		core::DynamicStringMap<core::SharedPtr<core::String>> map;
		map.put("foobar", core::make_shared<core::String>("barfoo"));
		EXPECT_NE(map.end(), map.find("foobar"));
		map2 = core::move(map);
		EXPECT_EQ(map.end(), map.find("foobar"));
		map.clear();
	}
	EXPECT_NE(map2.end(), map2.find("foobar"));
	EXPECT_EQ(map2.end(), map2.find("foobar2"));
	map2.clear();
}

TEST(DynamicMapTest, testErase) {
	core::DynamicStringMap<core::SharedPtr<core::String>> map;
	map.put("foobar", core::make_shared<core::String>("barfoo"));
	EXPECT_EQ(1u, map.size());
	auto iter = map.find("foobar");
	EXPECT_NE(iter, map.end());
	map.erase(iter);
	EXPECT_EQ(0u, map.size());
}

TEST(DynamicMapTest, testAssign) {
	core::DynamicStringMap<core::SharedPtr<core::String>> map;
	map.put("foobar", core::make_shared<core::String>("barfoo"));
	core::DynamicStringMap<core::SharedPtr<core::String>> map2;
	map2 = map;
	EXPECT_EQ(1u, map.size());
	EXPECT_EQ(1u, map2.size());
	map2.clear();
	EXPECT_EQ(1u, map.size());
	EXPECT_EQ(0u, map2.size());
}

TEST(DynamicMapTest, testAssignEmpty) {
	core::DynamicStringMap<core::SharedPtr<core::String>> map;
	map.put("foobar", core::make_shared<core::String>("barfoo"));
	map = {};
}

TEST(DynamicMapTest, testMoveAndFreeSlots) {
	core::DynamicStringMap<core::SharedPtr<core::String>> map;
	for (int i = 0; i < 16; ++i) {
		map.put(core::String::format("foobar%i", i), core::make_shared<core::String>("barfoo"));
	}
	EXPECT_TRUE(map.remove("foobar0"));
	map.put("foobar32", core::make_shared<core::String>("barfoo"));
	EXPECT_EQ(16u, map.size());
	EXPECT_FALSE(map.empty());
	core::DynamicStringMap<core::SharedPtr<core::String>> copy(map);
	map.clear();
	EXPECT_EQ(0u, map.size());
	EXPECT_TRUE(map.empty());
	map = copy;
	EXPECT_EQ(16u, map.size());
	EXPECT_FALSE(map.empty());
	map.clear();
	map = {};
	map = core::move(copy);
	EXPECT_EQ(16u, map.size());
	EXPECT_FALSE(map.empty());
}
}
