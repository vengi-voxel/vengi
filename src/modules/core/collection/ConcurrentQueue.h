/**
 * @file
 */

#pragma once

#include "core/concurrent/Atomic.h"
#include "core/concurrent/Lock.h"
#include "core/concurrent/ConditionVariable.h"
#include "core/collection/Queue.h"
#include "core/Common.h"
#include "core/Assert.h"
#include <stdint.h>

namespace core {

template<class Data>
class ConcurrentQueue {
private:
	using Collection = core::Queue<Data>;
	Collection _data core_thread_guarded_by(_mutex);
	mutable core_trace_mutex(core::Lock,  _mutex, "ConcurrentQueue");
	core::ConditionVariable _conditionVariable;
	core::AtomicBool _abort { false };
public:
	using value_type = Data;
	using Key = Data;

	ConcurrentQueue(size_t reserve = 0u) {
		if (reserve) {
			_data.reserve(reserve);
		}
	}

	~ConcurrentQueue() {
		abortWait();
	}

	void abortWait() {
		_abort = true;
		_conditionVariable.notify_all();
	}

	void reset() {
		_abort = false;
	}

	void clear() {
		core::ScopedLock lock(_mutex);
		_data.clear();
	}

	void release() {
		core::ScopedLock lock(_mutex);
		_data.release();
	}

	template<typename ITER>
	void push(ITER first, ITER last) {
		{
			core::ScopedLock lock(_mutex);
			for (ITER i = first; i != last; ++i) {
				_data.push(*i);
			}
		}
		_conditionVariable.notify_one();
	}

	template<typename ITER, typename FUNC>
	void push(ITER first, ITER last, FUNC&& func) {
		{
			core::ScopedLock lock(_mutex);
			for (ITER i = first; i != last; ++i) {
				_data.push(func(*i));
			}
		}
		_conditionVariable.notify_one();
	}

	template<class COLLECTION>
	void pushAll(const COLLECTION& collection) {
		{
			core::ScopedLock lock(_mutex);
			_data.append(collection);
		}
		_conditionVariable.notify_one();
	}

	void push(Data const& data) {
		{
			core::ScopedLock lock(_mutex);
			_data.push(data);
		}
		_conditionVariable.notify_one();
	}

	void push(Data&& data) {
		{
			core::ScopedLock lock(_mutex);
			_data.push(core::move(data));
		}
		_conditionVariable.notify_one();
	}

	template<typename ... _Args>
	void emplace(_Args&&... __args) {
		{
			core::ScopedLock lock(_mutex);
			_data.emplace(core::forward<_Args>(__args)...);
		}
		_conditionVariable.notify_one();
	}

	inline bool empty() const {
		core::ScopedLock lock(_mutex);
		return _data.empty();
	}

	inline uint32_t size() const {
		core::ScopedLock lock(_mutex);
		return (uint32_t)_data.size();
	}

	bool pop(Data& poppedValue) {
		core::ScopedLock lock(_mutex);
		return _data.try_pop(poppedValue);
	}

	template<class COLLECTION>
	bool popAll(COLLECTION& out) {
		core::ScopedLock lock(_mutex);
		if (_data.empty()) {
			return false;
		}

		out.append(core::move(_data));
		_data.clear();
		return true;
	}

	template<class COLLECTION>
	bool pop(COLLECTION& out, size_t n) {
		core::ScopedLock lock(_mutex);
		if (_data.empty()) {
			return false;
		}

		const size_t count = core_min(_data.size(), n);
		out.reserve(out.size() + count);
		for (size_t i = 0; i < count; ++i) {
			out.emplace_back(_data.pop());
		}
		return true;
	}

	bool waitAndPop(Data& poppedValue) {
		core::ScopedLock lock(_mutex);
		while (_data.empty() && !_abort) {
			if (!_conditionVariable.wait(_mutex)) {
				return false;
			}
		}
		if (_abort) {
			return false;
		}
		return _data.try_pop(poppedValue);
	}
};

}
