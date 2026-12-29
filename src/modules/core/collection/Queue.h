/**
 * @file
 */

#pragma once

#include "core/Assert.h"
#include "core/Common.h"
#include "core/NonCopyable.h"
#include <SDL3/SDL_stdinc.h>
#include <new>
#include <stddef.h>

namespace core {

/**
 * A queue based on a ring buffer. INCREASE sets the initial capacity.
 * @ingroup Collections
 */
template<class TYPE, size_t INCREASE = 32u>
class Queue : public NonCopyable {
private:
	static_assert(INCREASE > 0, "Queue capacity must be positive");
	// Only occupied slots contain a live value.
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

	void popFront() {
		_buffer[_head].~TYPE();
		_head = next(_head);
		--_size;
	}

public:
	~Queue() {
		release();
	}

	bool empty() const {
		return _size == 0;
	}

	void clear() {
		if constexpr (!core::is_trivially_destructible<TYPE>::value) {
			while (!empty()) {
				popFront();
			}
		}
		_size = 0;
		_head = 0;
		_tail = 0;
	}

	void release() {
		clear();
		SDL_aligned_free(_buffer);
		_buffer = nullptr;
		_capacity = 0;
	}

	void reserve(size_t size) {
		if (size <= _capacity) {
			return;
		}
		core_assert_always(size <= SIZE_MAX / sizeof(TYPE));
		TYPE *newBuffer = (TYPE *)SDL_aligned_alloc(alignof(TYPE), size * sizeof(TYPE));
		core_assert_always(newBuffer != nullptr);
		for (size_t i = 0; i < _size; ++i) {
			TYPE &value = (*this)[i];
			new (&newBuffer[i]) TYPE(core::move(value));
			value.~TYPE();
		}
		SDL_aligned_free(_buffer);
		_buffer = newBuffer;
		_capacity = size;
		_head = 0;
		_tail = _size;
	}

	void push(const TYPE &value) {
		emplace(value);
	}

	void push(TYPE &&value) {
		emplace(core::move(value));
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

	template<class COLLECTION>
	void append(const COLLECTION &collection) {
		const size_t n = collection.size();
		if (_size + n > _capacity) {
			reserve(core_max(_size + n, _capacity * 2));
		}
		const size_t first = core_min(n, _capacity - _tail);
		for (size_t i = 0; i < first; ++i) {
			new (&_buffer[_tail + i]) TYPE(collection[i]);
		}
		for (size_t i = first; i < n; ++i) {
			new (&_buffer[i - first]) TYPE(collection[i]);
		}
		_tail += n;
		if (_tail >= _capacity) {
			_tail -= _capacity;
		}
		_size += n;
	}

	TYPE pop() {
		core_assert_msg(!empty(), "Cannot pop from empty queue");
		TYPE result = core::move(front());
		popFront();
		return result;
	}

	bool try_pop(TYPE &out) {
		if (empty()) {
			return false;
		}
		out = core::move(front());
		popFront();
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
