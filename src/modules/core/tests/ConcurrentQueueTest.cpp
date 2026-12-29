/**
 * @file
 */

#include <future>
#include <gtest/gtest.h>
#include "core/collection/ConcurrentQueue.h"
#include "core/collection/DynamicArray.h"
#include <thread>

namespace collection {

class ConcurrentQueueTest : public testing::Test {
};

TEST_F(ConcurrentQueueTest, testWrappedBatch) {
	core::ConcurrentQueue<int> queue(5);
	queue.pushAll(core::DynamicArray<int>{1, 2, 3, 4});
	core::DynamicArray<int> output{0};
	ASSERT_TRUE(queue.pop(output, 3));
	queue.pushAll(core::DynamicArray<int>{5, 6, 7, 8});
	ASSERT_TRUE(queue.popAll(output));
	EXPECT_FALSE(queue.popAll(output));
	ASSERT_EQ(9u, output.size());
	for (int i = 0; i <= 8; ++i) {
		EXPECT_EQ(i, output[i]);
	}
	queue.release();
	queue.emplace(9);
	ASSERT_TRUE(queue.pop(output, 100));
	EXPECT_EQ(9, output.back());
	EXPECT_TRUE(queue.empty());
}

TEST_F(ConcurrentQueueTest, testPushPop) {
	core::ConcurrentQueue<int> queue;
	const int n = 1000;
	for (int i = 0; i < n; ++i) {
		queue.push(i);
	}
	ASSERT_EQ((int)queue.size(), n);
	for (int i = 0; i < n; ++i) {
		int v;
		ASSERT_TRUE(queue.pop(v));
		ASSERT_EQ(i, v);
	}
}

TEST_F(ConcurrentQueueTest, testPushWaitAndPop) {
	core::ConcurrentQueue<int> queue;
	const int n = 1000;
	for (int i = 0; i < n; ++i) {
		queue.push(i);
	}
	ASSERT_EQ((int)queue.size(), n);
	for (int i = 0; i < n; ++i) {
		int v;
		ASSERT_TRUE(queue.waitAndPop(v));
		ASSERT_EQ(i, v);
	}
}

TEST_F(ConcurrentQueueTest, testPushWaitAndPopConcurrent) {
	const uint32_t n = 1000u;
	core::ConcurrentQueue<uint32_t> queue(n);
	std::thread thread([&] () {
		for (uint32_t i = 0; i < n; ++i) {
			queue.push(i);
		}
	});
	for (uint32_t i = 0; i < n; ++i) {
		uint32_t v;
		ASSERT_TRUE(queue.waitAndPop(v));
		ASSERT_EQ(i, v);
	}
	thread.join();
}

TEST_F(ConcurrentQueueTest, testPushThread) {
	const uint32_t n = 1000u;
	core::ConcurrentQueue<uint32_t> queue(n);
	std::thread threadPush([&] () {
		for (uint32_t i = 0u; i < n; ++i) {
			queue.push(i);
		}
	});
	threadPush.join();
	EXPECT_EQ(n, queue.size());
}

#ifndef _MSC_VER
// ConcurrentQueueTest.cpp(79,34): error C2672: 'std::async': no matching overloaded function found
TEST_F(ConcurrentQueueTest, testPushWaitAndPopMultipleThreads) {
	const uint32_t n = 1000u;
	core::ConcurrentQueue<uint32_t> queue(n);
	std::thread threadPush([&] () {
		for (uint32_t i = 0u; i < n; ++i) {
			queue.push(i);
		}
	});
	std::future<bool> future = std::async(std::launch::async, [&queue] () {
		for (uint32_t i = 0u; i < n; ++i) {
			uint32_t v;
			if (!queue.waitAndPop(v)) {
				return false;
			}
			if (i != v) {
				return false;
			}
		}
		return true;
	});
	threadPush.join();
	EXPECT_TRUE(future.get());
}
#endif

TEST_F(ConcurrentQueueTest, testAbortWait) {
	core::ConcurrentQueue<int> queue;
	std::thread threadWait([&] () {
		int v;
		queue.waitAndPop(v);
	});
	std::this_thread::sleep_for(std::chrono::milliseconds(100));
	queue.abortWait();
	threadWait.join();
}

}
