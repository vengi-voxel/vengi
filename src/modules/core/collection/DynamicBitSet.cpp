/**
 * @file
 */

#include "DynamicBitSet.h"
#include "core/Assert.h"
#include "core/StandardLib.h"

namespace core {

DynamicBitSet::DynamicBitSet(size_t size) : _size(size) {
	if (_size > 0) {
		const size_t elements = requiredElements(_size);
		_buffer = (Type *)core_malloc(elements * sizeof(Type));
		clear();
	}
}

DynamicBitSet::~DynamicBitSet() {
	core_free(_buffer);
	_buffer = nullptr;
}

DynamicBitSet::DynamicBitSet(const DynamicBitSet &other) : _size(other._size) {
	if (_size > 0) {
		const size_t elements = requiredElements(_size);
		_buffer = (Type *)core_malloc(elements * sizeof(Type));
		core_memcpy(_buffer, other._buffer, elements * sizeof(Type));
	}
}

DynamicBitSet &DynamicBitSet::operator=(const DynamicBitSet &other) {
	if (this != &other) {
		core_free(_buffer);
		_buffer = nullptr;
		_size = other._size;
		if (_size > 0) {
			const size_t elements = requiredElements(_size);
			_buffer = (Type *)core_malloc(elements * sizeof(Type));
			core_memcpy(_buffer, other._buffer, elements * sizeof(Type));
		}
	}
	return *this;
}

DynamicBitSet::DynamicBitSet(DynamicBitSet &&other) noexcept : _buffer(other._buffer), _size(other._size) {
	other._buffer = nullptr;
	other._size = 0;
}

DynamicBitSet &DynamicBitSet::operator=(DynamicBitSet &&other) noexcept {
	if (this != &other) {
		core_free(_buffer);
		_buffer = other._buffer;
		_size = other._size;
		other._buffer = nullptr;
		other._size = 0;
	}
	return *this;
}

void DynamicBitSet::resize(size_t newSize) {
	if (newSize == _size) {
		return;
	}
	const size_t elements = requiredElements(_size);
	const size_t newElements = requiredElements(newSize);
	if (newElements == 0) {
		core_free(_buffer);
		_buffer = nullptr;
	} else if (newElements != elements) {
		Type *newBuffer = (Type *)core_realloc(_buffer, newElements * sizeof(Type));
		core_assert_always(newBuffer != nullptr);
		_buffer = newBuffer;
		for (size_t i = elements; i < newElements; ++i) {
			_buffer[i] = Type(0);
		}
	}
	_size = newSize;
}

void DynamicBitSet::fill() {
	const size_t elements = requiredElements(_size);
	for (size_t i = 0; i < elements; ++i) {
		_buffer[i] = ~Type(0);
	}
}

void DynamicBitSet::clear() {
	const size_t elements = requiredElements(_size);
	for (size_t i = 0; i < elements; ++i) {
		_buffer[i] = Type(0);
	}
}

size_t DynamicBitSet::bytes() const {
	return requiredElements(_size) * sizeof(Type);
}

bool DynamicBitSet::hasBitsSet() const {
	// TODO: PERF: use core::memchr_not
	const size_t elements = requiredElements(_size);
	for (size_t i = 0; i < elements; ++i) {
		if (_buffer[i] != 0) {
			return true;
		}
	}
	return false;
}

void DynamicBitSet::invert() {
	const size_t elements = requiredElements(_size);
	for (size_t i = 0; i < elements; ++i) {
		_buffer[i] = ~_buffer[i];
	}
}

bool DynamicBitSet::operator==(const DynamicBitSet &other) const {
	if (_size != other._size) {
		return false;
	}
	const size_t elements = requiredElements(_size);
	for (size_t i = 0; i < elements; ++i) {
		if (_buffer[i] != other._buffer[i]) {
			return false;
		}
	}
	return true;
}

bool DynamicBitSet::operator!=(const DynamicBitSet &other) const {
	return !(*this == other);
}

} // namespace core
