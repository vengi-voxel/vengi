/**
 * @file
 */

#pragma once

#include "core/IComponent.h"
#include "core/SharedPtr.h"
#include "core/collection/ConcurrentQueue.h"
#include "core/collection/DynamicSet.h"
#include "core/collection/StringSet.h"
#include "core/concurrent/Future.h"
#include "io/Archive.h"
#include "io/Filesystem.h"
#include "video/Texture.h"
#include "video/TexturePool.h"
#include "voxelcollection/Downloader.h"

namespace voxelcollection {

class CollectionManager : public core::IComponent {
private:
	io::ArchivePtr _archive;

	using QueuePtr = core::SharedPtr<core::ConcurrentQueue<VoxelFile>>;
	QueuePtr _newVoxelFiles;
	VoxelFileMap _voxelFilesMap;

	struct ThumbnailJob {
		core::String id;
		core::Future<image::ImagePtr> result;
	};
	// Only start work for visible cards. Do not accumulate a backlog while scrolling.
	ThumbnailJob _thumbnailJobs[2];
	core::Future<VoxelSources> _catalog;
	core::Future<VoxelFiles> _download;
	core::String _downloading;
	core::String _failedDownload;
	VoxelFiles _downloads;
	VoxelFiles _batch;
	int _batchDone = 0;
	int _batchFailed = 0;
	void beginDownload(const VoxelFile &file, bool cachePreviews);
	void nextDownload();
	core::DynamicSet<core::String, 257, core::StringHash> _failedThumbnails;
	core::DynamicSet<core::String, 257, core::StringHash> _downloadIds;
	void addDownload(const VoxelFile &file);
	void scanDownloads();
	using ResolvedSourceQueuePtr = core::SharedPtr<core::ConcurrentQueue<core::String>>;
	ResolvedSourceQueuePtr _resolvedSourceQueue;
	video::TexturePoolPtr _texturePool;
	io::FilesystemPtr _filesystem;

	int _count = 0;

	core::String _localDir;

	core::StringSet _onlineResolvedSources;
	VoxelSources _sources;
	static bool download(const io::ArchivePtr &archive, VoxelFile &voxelFile);

public:
	CollectionManager(const io::FilesystemPtr &filesystem, const video::TexturePoolPtr &texturePool);
	virtual ~CollectionManager();

	bool init() override;
	/**
	 * @param[in] n The amount of new voxel file instances to add in one update() call
	 */
	void update(double nowSeconds, int n = 100);
	void shutdown() override;

	const core::String &localDir() const;
	bool setLocalDir(const core::String &dir);

	bool local();
	VoxelCollection localFolder(const core::String &relativeDir) const;
	VoxelCollection imageFolder(const core::String &dir) const;
	/**
	 * @brief Load the online voxel collection sources
	 * @param[in] force If @c true, ignore the cached browser-data json and re-download
	 */
	bool online(bool force = false);
	bool loadingCatalog() const {
		return _catalog.valid();
	}
	const VoxelFiles &downloads() const {
		return _downloads;
	}
	void startDownload(const VoxelFile &file);
	int collectionSize(const core::String &source) const;
	bool downloadAll(const core::String &source);
	void stopDownloads();
	int batchTotal() const {
		return (int)_batch.size();
	}
	int batchDone() const {
		return _batchDone;
	}
	int batchFailed() const {
		return _batchFailed;
	}
	const core::String &batchSource() const {
		return _batch.empty() ? core::String::Empty : _batch.front().source;
	}
	const core::String &downloading() const {
		return _downloading;
	}
	const core::String &failedDownload() const {
		return _failedDownload;
	}
	/**
	 * @brief Resolve a voxel source into voxel files
	 * @param[in] force If @c true, ignore cached provider json and re-download
	 */
	void resolve(const VoxelSource &source, bool async = true, bool force = false);
	bool resolved(const VoxelSource &source) const;
	/**
	 * @brief Whether a previously downloaded provider listing exists locally
	 */
	bool cached(const VoxelSource &source) const;
	/**
	 * @brief Clear online collections and re-download the source list
	 */
	void reloadOnline();
	/**
	 * @brief Re-download the cached provider json for a single source and re-resolve it
	 */
	void reload(const VoxelSource &source);

	/** Request a preview each frame the asset is visible. Texture upload happens in update(). */
	void loadThumbnail(const VoxelFile &file, bool retry = false);

	bool download(VoxelFile &voxelFile);

	const VoxelFileMap &voxelFilesMap() const;
	const VoxelSources &sources() const;
	int allEntries() const;

	core::String absolutePath(const VoxelFile &voxelFile) const;
};

inline const core::String &CollectionManager::localDir() const {
	return _localDir;
}

inline const VoxelSources &CollectionManager::sources() const {
	return _sources;
}

typedef core::SharedPtr<CollectionManager> CollectionManagerPtr;

}; // namespace voxelcollection
