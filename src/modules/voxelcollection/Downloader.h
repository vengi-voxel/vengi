/**
 * @file
 */

#pragma once

#include "GithubAPI.h"
#include "GitlabAPI.h"
#include "core/String.h"
#include "core/collection/DynamicArray.h"
#include "core/collection/DynamicStringMap.h"
#include "io/Archive.h"

namespace voxelcollection {

struct VoxelSourceGithub {
	core::String repo;
	core::String commit;
	// limit the repository to a specific path - or if empty, search the whole repository for supported files
	core::String path;
	core::String license;
	bool enableMeshes = false;
};

struct VoxelSourceGitlab {
	core::String repo;
	core::String commit;
	// limit the repository to a specific path - or if empty, search the whole repository for supported files
	core::String path;
	core::String license;
	bool enableMeshes = false;
};

struct VoxelSourceSingle {
	core::String url;
};

#define LOCAL_SOURCE "local"

struct VoxelSource {
	core::String name;
	core::String license;
	core::String thumbnail;
	core::String provider;
	VoxelSourceGithub github;
	VoxelSourceGitlab gitlab;
	VoxelSourceSingle single;

	inline bool isLocal() const {
		return name == LOCAL_SOURCE;
	}
};

class VoxelFile {
public:
	core::String source;
	// the name of the fill - including extension, without directory
	core::String name;
	// the full path relative to the voxel source including any directory
	// except for the local source - where is the full path to the file on
	// the local filesystem
	core::String fullPath;
	core::String license;
	core::String licenseUrl;
	core::String thumbnailUrl;
	core::String url;
	bool downloaded = false;
	bool image = false;
	uint64_t localMtime = 0;
	uint64_t localSize = 0;

	// return the target file path relative to the voxel source with the source and directory name
	core::String targetFile() const;
	// return the target directory relative to the voxel source with the source and directory name - but without the
	// filename
	core::String targetDir() const;

	core::String id() const;
	core::String thumbnailFile() const;

	inline bool isLocal() const {
		return source == "local";
	}

	inline bool operator<(const VoxelFile &other) const {
		return name < other.name;
	}

	inline bool operator==(const VoxelFile &other) const {
		return source == other.source && name == other.name;
	}
};

using VoxelFiles = core::DynamicArray<VoxelFile>;
struct VoxelCollection {
	VoxelFiles files;
	double timestamp = 0.0;
	bool sorted = false;
	core::DynamicArray<core::String> folders{};
};
using VoxelFileMap = core::DynamicStringMap<VoxelCollection>;

using VoxelSources = core::DynamicArray<VoxelSource>;

class Downloader {
public:
	bool handleArchive(const io::ArchivePtr &archive, const VoxelFile &file, VoxelFiles &files) const;

protected:
	bool handleFile(const io::ArchivePtr &archive, VoxelFiles &files, VoxelFile &file, bool enableMeshes) const;

public:
	/**
	 * @brief Download or load the cached browser-data source list
	 * @param[in] force If @c true, ignore the local cache and re-download
	 */
	VoxelSources sources(const io::ArchivePtr &archive, bool force = false);
	VoxelSources sources(const core::String &json);
	/**
	 * @brief Resolve a voxel source into voxel files
	 * @param[in] force If @c true, ignore cached provider json and re-download
	 */
	VoxelFiles resolve(const io::ArchivePtr &archive, const VoxelSource &source, bool force = false) const;
	/**
	 * @brief Whether a previously downloaded provider listing exists in the archive
	 */
	bool hasCached(const io::ArchivePtr &archive, const VoxelSource &source) const;

	bool download(const io::ArchivePtr &archive, const VoxelFile &file) const;

	core::DynamicArray<VoxelFile> processEntries(const core::DynamicArray<github::TreeEntry> &entries,
												 const VoxelSource &source, const io::ArchivePtr &archive) const;
	core::DynamicArray<VoxelFile> processEntries(const core::DynamicArray<gitlab::TreeEntry> &entries,
												 const VoxelSource &source, const io::ArchivePtr &archive) const;
};

} // namespace voxelcollection
