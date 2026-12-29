/**
 * @file
 */

#pragma once

#include <limits.h>
#include <stddef.h>
#include <stdint.h>

namespace core {

/**
 * @brief Allows to store boolean values in a compact bit buffer with runtime-determined size
 * @ingroup Collections
 */
class DynamicBitSet {
public:
	using Type = uint64_t;

private:
	static constexpr size_t bitsPerValue = sizeof(Type) * CHAR_BIT;

	static size_t requiredElements(size_t bits) {
		return bits / bitsPerValue + (bits % bitsPerValue != 0);
	}

	Type *_buffer = nullptr;
	size_t _size = 0; // number of bits

public:
	DynamicBitSet() = default;

	explicit DynamicBitSet(size_t size);
	~DynamicBitSet();
	DynamicBitSet(const DynamicBitSet &other);
	DynamicBitSet &operator=(const DynamicBitSet &other);
	DynamicBitSet(DynamicBitSet &&other) noexcept;
	DynamicBitSet &operator=(DynamicBitSet &&other) noexcept;

	inline size_t bits() const {
		return _size;
	}

	void resize(size_t newSize);

	void fill();
	void invert();
	bool hasBitsSet() const;

	void clear();

	size_t bytes() const;

	void set(size_t idx, bool value) {
		if (idx >= _size) {
			return;
		}
		Type &word = _buffer[idx / bitsPerValue];
		const Type mask = Type(1) << (idx % bitsPerValue);
		if (value) {
			word |= mask;
		} else {
			word &= ~mask;
		}
	}

	bool operator[](size_t idx) const {
		return idx < _size && (_buffer[idx / bitsPerValue] & (Type(1) << (idx % bitsPerValue))) != 0;
	}

	bool operator==(const DynamicBitSet &other) const;
	bool operator!=(const DynamicBitSet &other) const;
};

} // namespace core
