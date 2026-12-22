/**
 * @file
 */

#include "ThreadPool.h"
#include "core/TraceScoped.h"
#include "core/Log.h"
#include "core/String.h"
#include "core/concurrent/Concurrency.h"

namespace core {

thread_local bool ThreadPool::_inThreadPool = false;

struct ThreadPool::ParallelFor {
	const core::Function<void(int)> &fn;
	const int count;
	core::AtomicInt next{1}; // The caller owns index zero.
	int workers = 0; // Protected by _queueMutex

	void run(int i, core::ConditionVariable &queueCondition) {
		// Wake another worker only if there is still work to claim.
		if (i + 1 < count) {
			queueCondition.notify_one();
		}
		while (i < count) {
			fn(i);
			i = next.increment();
		}
	}
};

void ThreadPool::parallelFor(int count, const core::Function<void(int)> &fn) {
	ParallelFor range{fn, count};
	bool published = false;
	{
		core::ScopedLock lock(_queueMutex);
		if (_parallel == nullptr && !_stop && count > 1) {
			_parallel = &range;
			published = true;
		}
	}
	if (!published) {
		// Nested or concurrent loops must not wait for an occupied pool.
		for (int i = 0; i < count; ++i) {
			fn(i);
		}
		return;
	}
	range.run(0, _queueCondition);
	// No indices remain. Wait for every worker that borrowed this stack frame.
	core::ScopedLock lock(_queueMutex);
	_parallelDone.wait(_queueMutex, [&range]() { return range.workers == 0; });
	_parallel = nullptr;
}

ThreadPool::ThreadPool(size_t threads, const char *name)
#if defined(__EMSCRIPTEN__) && !defined(__EMSCRIPTEN_PTHREADS__)
	: _threads(0), _name(name) {
	(void)threads;
#else
	: _threads(threads), _name(name) {
#endif
	if (_name == nullptr) {
		_name = "ThreadPool";
	}
}

void ThreadPool::abort() {
	{
		core::ScopedLock lock(_queueMutex);
		_tasks.clear();
	}
	// wake workers so they can notice abort / stop condition
	_queueCondition.notify_all();
}

void ThreadPool::dump() const {
	size_t queued = 0;
	int threads = 0;
	int active = 0;
	{
		core::ScopedLock lock(_queueMutex);
		queued = _tasks.size();
		threads = (int)_threads;
		active = (int)_activeWorkers;
	}
	Log::info("ThreadPool '%s' dump: %d threads, %d queued tasks, %d active workers", _name, threads, (int)queued, active);
}

void ThreadPool::init() {
	_force = false;
	_stop = false;
	_workers.reserve(_threads);
	for (size_t i = 0; i < _threads; ++i) {
		const core::String threadName = core::String::format("%s-%i", _name, (int)i);
		_workers.emplace_back(core::Thread(core::Function<void()>([this, i] {
			_inThreadPool = true;
			const core::String n = core::String::format("%s-%i", this->_name, (int)i);
			if (!setThreadName(n.c_str())) {
				Log::debug("Failed to set thread name for pool thread %i", (int)i);
			}
			core_trace_thread(n.c_str());
			for (;;) {
				core::Function<void()> task;
				ParallelFor *range = nullptr;
				{
					core::ScopedLock lock(this->_queueMutex);
					_queueCondition.wait(_queueMutex, [this]() core_thread_no_thread_safety_analysis {
						return _stop || !_tasks.empty() || (_parallel != nullptr && _parallel->next < _parallel->count);
					});

					if (_stop && (_force || _tasks.empty())) {
						break;
					}
					if (!_tasks.empty()) {
						task = _tasks.pop();
					} else {
						range = _parallel;
						++range->workers;
					}
					_activeWorkers.increment();
				}

				core_trace_begin_frame(n.c_str());
				core_trace_scoped(ThreadPoolWorker);
				Log::trace("Execute task in %i", (int)i);
				if (range != nullptr) {
					range->run(range->next.increment(), _queueCondition);
					core::ScopedLock lock(_queueMutex);
					if (--range->workers == 0) {
						_parallelDone.notify_one();
					}
				} else if (task) {
					task();
				}
				Log::trace("End of task in %i", (int)i);
				core_trace_end_frame(n.c_str());

				_activeWorkers.decrement();
			}
			Log::debug("Shutdown worker thread for %i", (int)i);
		}), threadName.c_str()));
	}
}

ThreadPool::~ThreadPool() {
	shutdown(true);
}

void ThreadPool::shutdown(bool wait) {
	{
		core::ScopedLock lock(_queueMutex);
		if (!_stop) {
			_force = !wait;
			_stop = true;
			if (_force) {
				_tasks.clear();
			}
		}
	}
	_queueCondition.notify_all();
	for (core::Thread &worker : _workers) {
		if (worker.joinable()) {
			worker.join();
		}
	}
	_workers.clear();
}

void ThreadPool::schedule(core::Function<void()> &&f) {
	if (_stop) {
		return;
	}

	if (_threads == 0) {
		f();
		return;
	}
	{
		core::ScopedLock lock(_queueMutex);

		if (_stop) {
			return;
		}
		_tasks.emplace(core::move(f));
	}
	_queueCondition.notify_one();
}

} // namespace core
