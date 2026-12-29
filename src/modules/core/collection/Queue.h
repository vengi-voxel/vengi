/**
 * @file
 */

#pragma once

#include "core/Assert.h"
#include "core/Common.h"
#include <stddef.h>

namespace core {

/**
 * A queue based on a ring buffer. INCREASE sets the initial capacity.
 * @ingroup Collections
 */
template<class TYPE, size_t INCREASE = 32u>
class Queue {
private:
	static_assert(INCREASE > 0, "Queue capacity must be positive");
	TYPE *_buffer = nullptr;
	size_t _capacity = 0;
	size_t _head = 0;
	size_t _tail = 0;
	size_t _size = 0;

	size_t next(size_t index) const {
		return index + 1 == _capacity ? 0 : index + 1;
	}

	size_t position(size_t index) const {
		core_assert(index < _size);
		// Keep contiguous batch reads free of per-element wrap checks.
		if (_head == 0) {
			return index;
		}
		const size_t pos = _head + index;
		return pos >= _capacity ? pos - _capacity : pos;
	}

public:
	Queue() = default;

	~Queue() {
		delete[] _buffer;
	}

	bool empty() const {
		return _size == 0;
	}

	void clear() {
		_size = 0;
		_head = 0;
		_tail = 0;
	}

	void reserve(size_t size) {
		if (size > _capacity) {
			size_t newCapacity = size;
			TYPE *newBuffer = new TYPE[newCapacity];
			for (size_t i = 0; i < _size; ++i) {
				newBuffer[i] = core::move((*this)[i]);
			}
			delete[] _buffer;
			_buffer = newBuffer;
			_capacity = newCapacity;
			_head = 0;
			_tail = _size;
		}
	}

	void push(const TYPE &value) {
		if (_size == _capacity) {
			reserve(core_max(INCREASE, _capacity * 2));
		}
		_buffer[_tail] = value;
		_tail = next(_tail);
		++_size;
	}

	void push(TYPE &&value) {
		if (_size == _capacity) {
			reserve(core_max(INCREASE, _capacity * 2));
		}
		_buffer[_tail] = core::move(value);
		_tail = next(_tail);
		++_size;
	}

	template<typename... Args>
	void emplace(Args &&...args) {
		if (_size == _capacity) {
			reserve(core_max(INCREASE, _capacity * 2));
		}
		new (&_buffer[_tail]) TYPE(core::forward<Args>(args)...);
		_tail = next(_tail);
		++_size;
	}

	TYPE pop() {
		core_assert_msg(!empty(), "Cannot pop from empty queue");
		TYPE result = core::move(_buffer[_head]);
		_head = next(_head);
		--_size;
		return result;
	}

	bool try_pop(TYPE &out) {
		if (empty()) {
			return false;
		}
		out = core::move(_buffer[_head]);
		_head = next(_head);
		--_size;
		return true;
	}

	CORE_FORCE_INLINE TYPE &operator[](size_t index) {
		return _buffer[position(index)];
	}

	CORE_FORCE_INLINE const TYPE &operator[](size_t index) const {
		return _buffer[position(index)];
	}

	CORE_FORCE_INLINE TYPE &front() {
		core_assert(!empty());
		return _buffer[_head];
	}

	CORE_FORCE_INLINE const TYPE &front() const {
		core_assert(!empty());
		return _buffer[_head];
	}

	CORE_FORCE_INLINE TYPE &back() {
		core_assert(!empty());
		return _buffer[_tail == 0 ? _capacity - 1 : _tail - 1];
	}

	CORE_FORCE_INLINE const TYPE &back() const {
		core_assert(!empty());
		return _buffer[_tail == 0 ? _capacity - 1 : _tail - 1];
	}

	CORE_FORCE_INLINE size_t size() const {
		return _size;
	}

	CORE_FORCE_INLINE size_t capacity() const {
		return _capacity;
	}
};

} // namespace core
