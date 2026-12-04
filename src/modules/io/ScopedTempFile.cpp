/**
 * @file
 */

#include "ScopedTempFile.h"
#include "Filesystem.h"
#include "FilesystemEntry.h"
#include "core/Common.h"
#include "core/Log.h"
#include "core/StringUtil.h"
#include "system/System.h"

namespace io {

namespace {

bool isUnsafeTempPath(const core::String &path) {
	if (path.empty()) {
		return true;
	}
	if (core::string::endsWith(path, "/") || core::string::endsWith(path, "\\")) {
		return true;
	}
	if (path == "." || path == "..") {
		return true;
	}
	if (core::string::endsWith(path, "/.") || core::string::endsWith(path, "/..") ||
		core::string::endsWith(path, "\\.") || core::string::endsWith(path, "\\..")) {
		return true;
	}
	return false;
}

} // namespace

ScopedTempFile::ScopedTempFile(const core::String &path) : _path(path) {
	if (isUnsafeTempPath(_path)) {
		Log::warn("ScopedTempFile: ignoring unsafe path '%s'", _path.c_str());
		return;
	}
	if (Filesystem::sysExists(_path) || !fs_readlink(core::Path(_path)).empty()) {
		Log::warn("ScopedTempFile: path '%s' already exists, will not remove on destruction", _path.c_str());
		return;
	}
	_owned = true;
}

ScopedTempFile::ScopedTempFile(const core::Path &path) : ScopedTempFile(path.str()) {
}

ScopedTempFile::~ScopedTempFile() {
	remove();
}

ScopedTempFile::ScopedTempFile(ScopedTempFile &&other) noexcept : _path(core::move(other._path)), _owned(other._owned) {
	other._owned = false;
	other._path.clear();
}

ScopedTempFile &ScopedTempFile::operator=(ScopedTempFile &&other) noexcept {
	if (this != &other) {
		remove();
		_path = core::move(other._path);
		_owned = other._owned;
		other._owned = false;
		other._path.clear();
	}
	return *this;
}

bool ScopedTempFile::remove() {
	if (!_owned || _path.empty()) {
		return false;
	}
	_owned = false;
	if (!Filesystem::sysExists(_path)) {
		return false;
	}
	if (Filesystem::sysIsReadableDir(_path)) {
		Log::warn("ScopedTempFile: refusing to remove directory '%s'", _path.c_str());
		return false;
	}
	FilesystemEntry entry;
	if (fs_stat(core::Path(_path), entry) && entry.isDirectory()) {
		Log::warn("ScopedTempFile: refusing to remove directory '%s'", _path.c_str());
		return false;
	}
	return Filesystem::sysRemoveFile(_path);
}

} // namespace io
