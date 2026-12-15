/**
 * @file
 */

#include "USDArchiveResolver.h"
#include "core/Log.h"
#include "core/ScopedPtr.h"
#include "core/StringUtil.h"
#include "core/UUID.h"
#include "core/collection/StringMap.h"
#include "core/concurrent/Lock.h"
#include "io/Filesystem.h"
#include "io/Stream.h"
#include <limits.h>
#include <pxr/base/arch/fileSystem.h>
#include <pxr/base/plug/registry.h>
#include <pxr/base/tf/fileUtils.h>
#include <pxr/usd/ar/asset.h>
#include <pxr/usd/ar/defineResolver.h>

namespace voxelformat {
namespace {

constexpr const char ArchiveScheme[] = "vengi-archive:";

struct ArchiveRegistry {
	core::Lock lock;
	core::StringMap<io::ArchivePtr> archives;
};

ArchiveRegistry &archiveRegistry() {
	static ArchiveRegistry registry;
	return registry;
}

bool splitIdentifier(const core::String &identifier, core::String &id, core::String &path) {
	if (!core::string::startsWith(identifier, ArchiveScheme)) {
		return false;
	}
	constexpr size_t first = sizeof(ArchiveScheme) - 1;
	const size_t separator = identifier.find_first_of('/', first);
	if (separator == core::String::npos || separator == first) {
		return false;
	}
	id = identifier.substr(first, separator - first);
	path = identifier.substr(separator + 1);
	return !path.empty();
}

core::String makeIdentifier(const core::String &id, const core::String &path) {
	return core::String(ArchiveScheme) + id + "/" + core::Path(path).lexicallyNormal();
}

class USDArchiveAsset final : public pxr::ArAsset {
private:
	const io::ArchivePtr _archive;
	const core::ScopedPtr<io::SeekableReadStream> _stream;
	const size_t _size;
	mutable std::shared_ptr<const char> _buffer;

	size_t readLocked(void *buffer, size_t count, size_t offset) const {
		if (_buffer) {
			core_memcpy(buffer, _buffer.get() + offset, count);
			return count;
		}
		if (_stream->seek((int64_t)offset) != (int64_t)offset) {
			return 0;
		}
		size_t total = 0;
		while (total < count) {
			const size_t chunk = core_min(count - total, (size_t)INT_MAX);
			const int read = _stream->read((char *)buffer + total, chunk);
			if (read <= 0) {
				break;
			}
			total += (size_t)read;
		}
		return total;
	}

public:
	USDArchiveAsset(const io::ArchivePtr &archive, io::SeekableReadStream *stream)
		: _archive(archive), _stream(stream), _size((size_t)stream->size()) {
	}

	size_t GetSize() const override {
		return _size;
	}

	size_t Read(void *buffer, size_t count, size_t offset) const override {
		if (count == 0 || offset >= _size) {
			return 0;
		}
		// Streams from a MemoryArchive can share a cursor.
		core::ScopedLock lock(archiveRegistry().lock);
		return readLocked(buffer, core_min(count, _size - offset), offset);
	}

	std::shared_ptr<const char> GetBuffer() const override {
		core::ScopedLock lock(archiveRegistry().lock);
		if (!_buffer) {
			char *bytes = (char *)core_malloc(_size);
			if (!bytes) {
				return nullptr;
			}
			if (readLocked(bytes, _size, 0) != _size) {
				core_free(bytes);
				return nullptr;
			}
			_buffer.reset(bytes, [](char *ptr) { core_free(ptr); });
		}
		return _buffer;
	}

	std::pair<FILE *, size_t> GetFileUnsafe() const override {
		return {nullptr, 0};
	}
};

} // namespace

class USDArchiveResolver final : public pxr::ArResolver {
protected:
	std::string _CreateIdentifier(const std::string &assetPath, const pxr::ArResolvedPath &anchor) const override {
		const core::String path(assetPath.c_str());
		if (path.empty() || core::string::startsWith(path, ArchiveScheme)) {
			return assetPath;
		}
		core::String id, parent;
		if (!splitIdentifier(anchor.GetPathString().c_str(), id, parent)) {
			return {};
		}
		const core::String fullPath =
			core::string::isAbsolutePath(path) ? path : core::string::path(core::string::extractDir(parent), path);
		return makeIdentifier(id, fullPath).c_str();
	}

	pxr::ArResolvedPath _Resolve(const std::string &identifier) const override {
		core::String id, path;
		if (!splitIdentifier(identifier.c_str(), id, path)) {
			return {};
		}
		ArchiveRegistry &registry = archiveRegistry();
		core::ScopedLock lock(registry.lock);
		io::ArchivePtr archive;
		if (!registry.archives.get(id, archive)) {
			return {};
		}
		if (!archive->exists(path)) {
			// FilesystemArchive can still open relative paths via the virtual search paths.
			const core::ScopedPtr<io::SeekableReadStream> stream(archive->readStream(path));
			if (!stream) {
				return {};
			}
		}
		return pxr::ArResolvedPath(identifier);
	}

	std::shared_ptr<pxr::ArAsset> _OpenAsset(const pxr::ArResolvedPath &resolved) const override {
		core::String id, path;
		if (!splitIdentifier(resolved.GetPathString().c_str(), id, path)) {
			return nullptr;
		}
		ArchiveRegistry &registry = archiveRegistry();
		core::ScopedLock lock(registry.lock);
		io::ArchivePtr archive;
		if (!registry.archives.get(id, archive)) {
			return nullptr;
		}
		core::ScopedPtr<io::SeekableReadStream> stream(archive->readStream(path));
		if (!stream || stream->size() <= 0 || (uint64_t)stream->size() > SIZE_MAX) {
			return nullptr;
		}
		return std::make_shared<USDArchiveAsset>(archive, stream.release());
	}

	std::string _CreateIdentifierForNewAsset(const std::string &, const pxr::ArResolvedPath &) const override {
		return {};
	}

	pxr::ArResolvedPath _ResolveForNewAsset(const std::string &) const override {
		return {};
	}

	std::shared_ptr<pxr::ArWritableAsset> _OpenAssetForWrite(const pxr::ArResolvedPath &, WriteMode) const override {
		return nullptr;
	}
};

} // namespace voxelformat

PXR_NAMESPACE_OPEN_SCOPE
AR_DEFINE_RESOLVER(voxelformat::USDArchiveResolver, ArResolver);
PXR_NAMESPACE_CLOSE_SCOPE

namespace voxelformat {

bool initializeUSDArchiveResolver() {
	static const bool initialized = []() {
		// PlugRegistry requires a manifest path even for a resolver linked into the executable.
		const core::String dir(pxr::ArchMakeTmpSubdir(pxr::ArchGetTmpDir(), "vengi-usd-resolver").c_str());
		if (dir.empty()) {
			return false;
		}
		const core::String manifest = core::string::path(dir, "plugInfo.json");
		const bool written = io::Filesystem::sysWrite(manifest, R"json({
  "Plugins": [{
    "Name": "VengiUSDArchiveResolver",
    "Type": "resource",
    "Root": ".",
    "ResourcePath": ".",
    "Info": {
      "Types": {
        "voxelformat::USDArchiveResolver": {
          "bases": ["ArResolver"],
          "uriSchemes": ["vengi-archive"]
        }
      }
    }
  }]
})json");
		if (written) {
			pxr::PlugRegistry::GetInstance().RegisterPlugins(manifest.c_str());
		}
		pxr::TfRmTree(dir.c_str(), pxr::TfWalkIgnoreErrorHandler);
		if (written) {
			for (const auto &scheme : pxr::ArGetRegisteredURISchemes()) {
				if (scheme == "vengi-archive") {
					return true;
				}
			}
		}
		return false;
	}();
	if (!initialized) {
		Log::error("Could not register the OpenUSD archive resolver");
	}
	return initialized;
}

USDArchiveContext::USDArchiveContext(const io::ArchivePtr &archive) : _id(core::UUID::generate().str()) {
	ArchiveRegistry &registry = archiveRegistry();
	core::ScopedLock lock(registry.lock);
	registry.archives.put(_id, archive);
}

USDArchiveContext::~USDArchiveContext() {
	ArchiveRegistry &registry = archiveRegistry();
	core::ScopedLock lock(registry.lock);
	registry.archives.erase(registry.archives.find(_id));
}

core::String USDArchiveContext::identifier(const core::String &filename) const {
	return makeIdentifier(_id, filename);
}

} // namespace voxelformat
