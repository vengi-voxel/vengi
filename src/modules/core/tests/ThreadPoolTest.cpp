/**
 * @file
 */

#include <gtest/gtest.h>
#include "core/concurrent/Concurrency.h"
#include "core/concurrent/ThreadPool.h"
#include "core/collection/DynamicArray.h"
#include "core/concurrent/Atomic.h"

namespace core {

class ThreadPoolTest: public testing::Test {
public:
	core::AtomicInt _count;
	bool _executed = false;

	void SetUp() override {
		_count = 0;
		_executed = false;
	}
};

TEST_F(ThreadPoolTest, testMostCpus) {
	const uint32_t workers = mostcpus();
#if defined(__EMSCRIPTEN__) && !defined(__EMSCRIPTEN_PTHREADS__)
	EXPECT_EQ(workers, 0u);
#else
	EXPECT_GE(workers, 1u);
#endif
	EXPECT_LE(workers, cpus());
}

#ifdef __EMSCRIPTEN__
TEST_F(ThreadPoolTest, testBrowserWorkerLimit) {
	core::ThreadPool pool(VENGI_PTHREAD_POOL_SIZE + 1);
	EXPECT_EQ(pool.size(), (size_t)VENGI_PTHREAD_POOL_SIZE);
}
#endif

TEST_F(ThreadPoolTest, testNoWorkers) {
	core::ThreadPool pool(0);
	pool.init();
	pool.schedule([this]() { _executed = true; });
	EXPECT_TRUE(_executed);
	core::Future<int> result = pool.enqueue([]() { return 42; });
	EXPECT_EQ(42, result.get());
	int sum = 0;
	pool.parallelFor(4, [&sum](int i) { sum += i; });
	EXPECT_EQ(6, sum);
	pool.shutdown(true);
	pool.schedule([&sum]() { ++sum; });
	EXPECT_EQ(6, sum);
}

TEST_F(ThreadPoolTest, testPush) {
	core::ThreadPool pool(1);
	pool.init();
	auto future = pool.enqueue([this] () {
		_executed = true;
	});
	future.get();
	ASSERT_TRUE(_executed) << "Thread wasn't executed";
}

TEST_F(ThreadPoolTest, testParallelForCallerAndWorker) {
	core::ThreadPool pool(2);
	if (pool.size() == 0) {
		GTEST_SKIP() << "This build has no worker threads";
	}
	pool.init();
	core_trace_mutex(core::Lock, lock, "ParallelForTest");
	core::ConditionVariable ready;
	core::ThreadId threads[2] = {};
	pool.parallelFor(2, [&](int i) {
		core::ScopedLock guard(lock);
		threads[i] = core::getCurrentThreadId();
		if (i == 0) {
			while (threads[1] == 0 && ready.waitTimeout(lock, 2000) == core::ConditionVariableState::Signaled) {
			}
		} else {
			ready.notify_one();
		}
	});
	EXPECT_EQ(core::getCurrentThreadId(), threads[0]);
	EXPECT_NE(0u, threads[1]);
	EXPECT_NE(threads[0], threads[1]);
}

TEST_F(ThreadPoolTest, testConcurrentParallelFor) {
	core::ThreadPool pool(3);
	pool.init();
	auto run = [&]() {
		for (int i = 0; i < 50; ++i) {
			pool.parallelFor(37, [&](int) { ++_count; });
		}
	};
	auto future = pool.enqueue(run);
	run();
	future.wait();
	EXPECT_EQ(2 * 50 * 37, (int)_count);
}

TEST_F(ThreadPoolTest, testMultiplePush) {
	const int x = 1000;
	core::ThreadPool pool(2);
	pool.init();
	for (int i = 0; i < x; ++i) {
		pool.schedule([this] () {
			++_count;
		});
	}
	pool.shutdown(true);
	ASSERT_EQ(x, _count) << "Not all threads were executed";
}

TEST_F(ThreadPoolTest, testMultiplePushNested) {
	const int x = 100;
	core::ThreadPool pool(3);
	pool.init();
	static core::AtomicInt nestedCount = 0;
	core::DynamicArray<core::Future<void>> futures;
	for (int i = 0; i < x; ++i) {
		futures.emplace_back(pool.enqueue([this, &pool] () {
			++_count;
			auto fut = pool.enqueue([] () {
				++nestedCount;
			});
			if (fut.valid())
				fut.wait();
		}));
	}
	for (auto &fut : futures) {
		if (fut.valid()) {
			fut.wait();
		}
	}
	pool.shutdown(true);
	ASSERT_EQ(x, _count) << "Not all threads were executed";
	ASSERT_EQ(x, nestedCount) << "Not all nested threads were executed";
}

TEST_F(ThreadPoolTest, testImmediateShutdownNoDeadlock) {
	for (int i = 0; i < 50; ++i) {
		core::ThreadPool pool(4);
		pool.init();
		pool.shutdown(true);
	}
}

}
