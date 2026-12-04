/**
 * @file
 */

#pragma once

#include "core/Path.h"
#include "core/String.h"

namespace io {

/**
 * @brief RAII helper that removes a temporary file on destruction.
 *
 * Sanity checks prevent deleting pre-existing files, unsafe paths, or directories.
 * If the path already exists when constructed (or is empty/unsafe), @c valid() returns
 * @c false and the destructor will not delete anything.
 */
class ScopedTempFile {
private:
	core::String _path;
	bool _owned = false;

public:
	explicit ScopedTempFile(const core::String &path);
	explicit ScopedTempFile(const core::Path &path);
	~ScopedTempFile();

	ScopedTempFile(const ScopedTempFile &) = delete;
	ScopedTempFile &operator=(const ScopedTempFile &) = delete;
	ScopedTempFile(ScopedTempFile &&other) noexcept;
	ScopedTempFile &operator=(ScopedTempFile &&other) noexcept;

	bool valid() const {
		return _owned;
	}

	const core::String &path() const {
		return _path;
	}

	void release() {
		_owned = false;
	}

	bool remove();
};

} // namespace io
