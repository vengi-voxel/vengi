/**
 * @file
 */

#include <gtest/gtest.h>
#include "core/collection/Queue.h"

namespace core {

struct QueueTestType {
	int a;
	int b;

	inline bool operator==(const QueueTestType& rhs) const {
		return a == rhs.a && b == rhs.b;
	}
};

TEST(QueueTest, testWrappedGrowth) {
	Queue<int, 3> queue;
	for (int i = 0; i < 3; ++i) {
		queue.push(i);
	}
	EXPECT_EQ(2, queue.back());
	EXPECT_EQ(0, queue.pop());
	queue.emplace(3);
	queue.push(4);
	EXPECT_EQ(6u, queue.capacity());
	EXPECT_EQ(1, queue.front());
	EXPECT_EQ(4, queue.back());
	for (int i = 1; i <= 4; ++i) {
		EXPECT_EQ(i, queue.pop());
	}
	queue.release();
	EXPECT_EQ(0u, queue.capacity());
	queue.push(5);
	EXPECT_EQ(5, queue.front());
}

TEST(QueueTest, testSlotLifetime) {
	struct Item {
		int &live;
		explicit Item(int &count) : live(count) { ++live; }
		Item(Item &&other) : live(other.live) { ++live; }
		~Item() { --live; }
	};
	int live = 0;
	{
		Queue<Item, 2> queue;
		queue.emplace(live);
		queue.emplace(live);
		queue.emplace(live);
		EXPECT_EQ(3, live);
		queue.pop();
		EXPECT_EQ(2, live);
		queue.clear();
		EXPECT_EQ(0, live);
		queue.emplace(live);
	}
	EXPECT_EQ(0, live);
}

TEST(QueueTest, testPush) {
	core::Queue<QueueTestType> list;
	list.push({1, 1});
	EXPECT_EQ(1u, list.size());
	list.push({2, 2});
	EXPECT_EQ(2u, list.size());
	list.push({3, 3});
	EXPECT_EQ(3u, list.size());
}

TEST(QueueTest, testPop) {
	core::Queue<QueueTestType> list;
	list.push({1, 42});
	EXPECT_EQ(1u, list.size());
	QueueTestType t = list.pop();
	EXPECT_EQ(0u, list.size());
	EXPECT_EQ(1, t.a);
	EXPECT_EQ(42, t.b);
}

TEST(QueueTest, testTryPop) {
	core::Queue<QueueTestType> list;
	QueueTestType val;
	EXPECT_FALSE(list.try_pop(val));
	list.push({1, 42});
	EXPECT_TRUE(list.try_pop(val));
	EXPECT_EQ(0u, list.size());
	EXPECT_EQ(1, val.a);
	EXPECT_EQ(42, val.b);
}

TEST(QueueTest, testResize) {
	core::Queue<QueueTestType, 1> list;
	QueueTestType val;
	EXPECT_FALSE(list.try_pop(val));
	const size_t capacities[] = {1, 2, 4, 4, 8, 8, 8, 8, 16, 16};
	for (int i = 0; i < 10; ++i) {
		list.push({i, i * 10});
		EXPECT_EQ(capacities[i], list.capacity());
		EXPECT_EQ(i + 1u, list.size());
	}
	EXPECT_TRUE(list.try_pop(val));
	EXPECT_EQ(9u, list.size());
	EXPECT_EQ(0, val.a);
	EXPECT_EQ(0, val.b);
	EXPECT_TRUE(list.try_pop(val));
	EXPECT_EQ(8u, list.size());
	EXPECT_EQ(1, val.a);
	EXPECT_EQ(10, val.b);
}

}
