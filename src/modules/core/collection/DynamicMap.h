/**
 * @file
 */

#pragma once

#include "core/Common.h"
#include "core/collection/Array.h"
#include "core/collection/DynamicArray.h"
#include <stdint.h>
#include <stddef.h>
#include <initializer_list>

namespace core {

namespace privdynamicmap {

struct EqualCompare {
	template<typename T>
	inline bool operator() (const T& lhs, const T& rhs) const {
		return lhs == rhs;
	}
};

struct DefaultHasher {
	template<typename T>
	inline size_t operator() (const T& o) const {
		return (size_t)o;
	}
};

struct SharedPtrHasher {
	template<typename T>
	inline size_t operator() (const T& o) const {
		return (size_t)(intptr_t)o.get();
	}
};

}

/**
 * @brief Dynamic growing hash map.
 * @sa Map
 * @ingroup Collections
 */
template<typename KEYTYPE, typename VALUETYPE, size_t BUCKETSIZE = 11, typename HASHER = privdynamicmap::DefaultHasher,
		 typename COMPARE = privdynamicmap::EqualCompare, size_t BLOCK_SIZE = 256>
class DynamicMap {
public:
	using value_type = VALUETYPE;
	using key_type = KEYTYPE;

	struct KeyValue {
		inline KeyValue(const KEYTYPE& _key, const VALUETYPE& _value) :
				key(_key), value(_value), next(nullptr), first(key), second(value) {
		}

		inline KeyValue(const KEYTYPE& _key, VALUETYPE&& _value) :
				key(_key), value(core::forward<VALUETYPE>(_value)), next(nullptr), first(key), second(value) {
		}

		inline KeyValue(KeyValue &&other) noexcept :
				key(core::move(other.key)), value(core::move(other.value)), next(
						nullptr), first(key), second(value) {
		}

		KEYTYPE key;
		VALUETYPE value;
		KeyValue *next;
		const KEYTYPE &first;
		const VALUETYPE &second;
	};
protected:
	struct Block {
		KeyValue *_nodes;
		size_t _used = 0;
		const size_t _size;
		Block *_next = nullptr;

		Block(size_t count) : _nodes(static_cast<KeyValue *>(core_malloc(sizeof(KeyValue) * count))), _size(count) {
		}

		Block(const Block&) = delete;
		Block &operator=(const Block&) = delete;
		Block(Block &&) = delete;
		Block &operator=(Block &&) = delete;

		~Block() {
			core_free(_nodes);
			_nodes = nullptr;
			_used = 0;
		}

		bool full() const {
			return _used >= _size;
		}
	};

	core::Array<KeyValue *, BUCKETSIZE> _buckets;
	HASHER _hasher;
	size_t _size = 0;

	Block *_firstBlock = nullptr;
	Block *_currentBlock = nullptr;
	core::DynamicArray<KeyValue *> _freeList;

	template<typename... Args>
	KeyValue *allocateNode(Args &&...args) {
		if (!_freeList.empty()) {
			KeyValue *node = _freeList.back();
			_freeList.pop();
			return ::new (node) KeyValue(core::forward<Args>(args)...);
		}

		Block *block = _currentBlock;
		if (core_unlikely(!block || block->full())) {
			Block *&next = block ? block->_next : _firstBlock;
			if (!next) {
				next = new Block(BLOCK_SIZE);
			}
			block = _currentBlock = next;
			block->_used = 0;
		}

		KeyValue *node = &block->_nodes[block->_used++];
		return ::new (node) KeyValue(core::forward<Args>(args)...);
	}

	void freeNode(KeyValue *node) {
		node->~KeyValue();
		_freeList.push_back(node);
	}

public:
	DynamicMap(std::initializer_list<KeyValue> other) {
		_buckets.fill(nullptr);
		reserve(other.size());
		for (auto i = other.begin(); i != other.end(); ++i) {
			put(i->key, i->value);
		}
	}
	DynamicMap() {
		_buckets.fill(nullptr);
	}
	DynamicMap(const DynamicMap& other) {
		_buckets.fill(nullptr);
		reserve(other.size());
		for (auto i = other.begin(); i != other.end(); ++i) {
			put(i->key, i->value);
		}
	}
	DynamicMap(DynamicMap &&other) noexcept
		: _buckets(other._buckets), _hasher(other._hasher), _size(other._size), _firstBlock(other._firstBlock),
		  _currentBlock(other._currentBlock), _freeList(core::move(other._freeList)) {
		other._firstBlock = other._currentBlock = nullptr;
		other._buckets.fill(nullptr);
		other._size = 0;
	}
	~DynamicMap() {
		clear();
	}
	DynamicMap &operator=(DynamicMap &&other) noexcept {
		if (this != &other) {
			clear();
			_buckets = other._buckets;
			_hasher = other._hasher;
			_size = other._size;
			other._size = 0;
			_firstBlock = other._firstBlock;
			_currentBlock = other._currentBlock;
			other._firstBlock = other._currentBlock = nullptr;
			_freeList = core::move(other._freeList);
			other._buckets.fill(nullptr);
		}
		return *this;
	}

	DynamicMap& operator=(const DynamicMap& other) {
		clear();
		reserve(other.size());
		for (auto i = other.begin(); i != other.end(); ++i) {
			put(i->key, i->value);
		}
		return *this;
	}

	void reserve(size_t n) {
		if (n > 0 && !_firstBlock) {
			_firstBlock = _currentBlock = new Block(n);
		}
	}

	class iterator {
	private:
		const DynamicMap* _map;
		size_t _bucket;
		KeyValue* _ptr;
	public:
		constexpr iterator() :
			_map(nullptr), _bucket(0), _ptr(nullptr) {
		}

		iterator(const DynamicMap* map, size_t bucket, KeyValue *ptr) :
				_map(map), _bucket(bucket), _ptr(ptr) {
		}

		CORE_FORCE_INLINE KeyValue* operator*() const {
			return _ptr;
		}

		CORE_FORCE_INLINE iterator& operator++() {
			if (_ptr->next != nullptr) {
				_ptr = _ptr->next;
				return *this;
			}
			size_t bucket = _bucket;
			for (++bucket; bucket < BUCKETSIZE; ++bucket) {
				KeyValue* ptr = _map->_buckets[bucket];
				if (ptr != nullptr) {
					_ptr = ptr;
					_bucket = bucket;
					return *this;
				}
			}
			_ptr = nullptr;
			_bucket = 0;
			return *this;
		}

		CORE_FORCE_INLINE KeyValue* operator->() const {
			return _ptr;
		}

		CORE_FORCE_INLINE bool operator!=(const iterator& rhs) const {
			return _ptr != rhs._ptr;
		}

		CORE_FORCE_INLINE bool operator==(const iterator& rhs) const {
			return _ptr == rhs._ptr;
		}
	};

	inline size_t size() const {
		return _size;
	}

	inline bool empty() const {
		return _size == 0u;
	}

	bool get(const KEYTYPE& key, VALUETYPE& value) const {
		const size_t hashValue = (size_t)_hasher(key);
		KeyValue *entry = _buckets[hashValue % BUCKETSIZE];
		while (entry != nullptr) {
			if (COMPARE()(entry->key, key)) {
				value = entry->value;
				return true;
			}
			entry = entry->next;
		}
		return false;
	}

	bool hasKey(const KEYTYPE& key) const {
		const size_t hashValue = (size_t)_hasher(key);
		KeyValue *entry = _buckets[hashValue % BUCKETSIZE];
		while (entry != nullptr) {
			if (COMPARE()(entry->key, key)) {
				return true;
			}
			entry = entry->next;
		}
		return false;
	}

	iterator find(const KEYTYPE& key) const {
		const size_t hashValue = (size_t)_hasher(key);
		KeyValue *entry = _buckets[hashValue % BUCKETSIZE];
		while (entry != nullptr) {
			if (COMPARE()(entry->key, key)) {
				return iterator(this, hashValue % BUCKETSIZE, entry);
			}
			entry = entry->next;
		}
		return end();
	}

private:
	template<bool REPLACE, typename V>
	bool insert(const KEYTYPE &key, V &&value) {
		const size_t hashValue = (size_t)_hasher(key);
		KeyValue **link = &_buckets[hashValue % BUCKETSIZE];
		while (*link != nullptr) {
			if (COMPARE()((*link)->key, key)) {
				if constexpr (REPLACE) {
					(*link)->value = core::forward<V>(value);
				}
				return false;
			}
			link = &(*link)->next;
		}
		*link = allocateNode(key, core::forward<V>(value));
		++_size;
		return true;
	}

public:
	void emplace(const KEYTYPE& key, VALUETYPE&& value) {
		insert<true>(key, core::move(value));
	}

	bool putIfAbsent(const KEYTYPE& key, const VALUETYPE& value) {
		return insert<false>(key, value);
	}

	void put(const KEYTYPE& key, const VALUETYPE& value) {
		insert<true>(key, value);
	}

	iterator begin() const {
		if (empty()) {
			return end();
		}
		for (size_t i = 0u; i < BUCKETSIZE; ++i) {
			KeyValue *entry = _buckets[i];
			if (entry != nullptr) {
				return iterator(this, i, entry);
			}
		}
		return end();
	}

	constexpr iterator end() const {
		return iterator();
	}

	/** Destroy entries but keep the node storage for the next update. */
	void reset() {
		if (_size == 0 && _freeList.empty()) {
			return;
		}
		if constexpr (!core::is_trivially_destructible<KeyValue>::value) {
			if (_freeList.empty()) {
				for (Block *block = _firstBlock; block != _currentBlock->_next; block = block->_next) {
					for (size_t i = 0; i < block->_used; ++i) {
						block->_nodes[i].~KeyValue();
					}
				}
			} else {
				// Removed nodes are already destroyed. Only visit live entries.
				for (KeyValue *entry : _buckets) {
					while (entry) {
						KeyValue *next = entry->next;
						entry->~KeyValue();
						entry = next;
					}
				}
			}
		}
		// Later blocks are rewound when allocation reaches them.
		_currentBlock = _firstBlock;
		_currentBlock->_used = 0;
		_buckets.fill(nullptr);
		_freeList.clear();
		_size = 0;
	}

	void clear() {
		reset();
		while (_firstBlock) {
			Block *next = _firstBlock->_next;
			delete _firstBlock;
			_firstBlock = next;
		}
		_currentBlock = nullptr;
	}

	inline void erase(const iterator& iter) {
		remove(iter->key);
	}

	bool remove(const KEYTYPE& key) {
		const size_t hashValue = (size_t)_hasher(key);
		KeyValue *entry = _buckets[hashValue % BUCKETSIZE];
		KeyValue *prev = nullptr;

		while (entry != nullptr) {
			if (COMPARE()(entry->key, key)) {
				break;
			}
			prev = entry;
			entry = entry->next;
		}
		if (entry == nullptr) {
			return false;
		}

		if (prev == nullptr) {
			_buckets[hashValue % BUCKETSIZE] = entry->next;
		} else {
			prev->next = entry->next;
		}

		freeNode(entry);
		--_size;
		return true;
	}
};
}
