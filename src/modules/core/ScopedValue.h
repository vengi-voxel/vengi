/**
 * @file
 */

#pragma once

#include "core/Common.h"
#include "core/NonCopyable.h"

namespace core {

/**
 * @brief RAII helper that saves a variable's current value and restores it when leaving scope.
 */
template<typename T>
class ScopedValue : public core::NonCopyable {
private:
	T &_ref;
	T _saved;
	bool _active = true;

public:
	explicit ScopedValue(T &target) : _ref(target), _saved(target) {
	}

	ScopedValue(T &target, const T &newValue) : _ref(target), _saved(target) {
		_ref = newValue;
	}

	ScopedValue(T &target, T &&newValue) : _ref(target), _saved(core::move(target)) {
		_ref = core::move(newValue);
	}

	~ScopedValue() {
		if (_active) {
			_ref = core::move(_saved);
		}
	}

	void release() {
		_active = false;
	}

	const T &saved() const {
		return _saved;
	}
};

} // namespace core
