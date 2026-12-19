/**
 * @file
 */

#include "CollectionManager.h"
#include "app/Async.h"
#include "app/I18N.h"
#include "core/Log.h"
#include "core/ScopedPtr.h"
#include "core/SharedPtr.h"
#include "core/StringUtil.h"
#include "core/Var.h"
#include "http/HttpCacheStream.h"
#include "image/Image.h"
#include "io/Archive.h"
#include "io/FilesystemArchive.h"
#include "io/Stream.h"
#include "scenegraph/SceneGraph.h"
#include "scenegraph/SceneGraphImage.h"
#include "voxelcollection/Downloader.h"
#include "voxelformat/Preview.h"

namespace voxelcollection {

CollectionManager::CollectionManager(const io::FilesystemPtr &filesystem, const video::TexturePoolPtr &texturePool)
	: _texturePool(texturePool), _filesystem(filesystem) {
	_archive = io::openFilesystemArchive(filesystem, "", false);
	// make them shared pointers so that the async tasks can still access them
	// no matter if the CollectionManager is destroyed or not
	_newVoxelFiles = core::make_shared<QueuePtr::value_type>();
	_resolvedSourceQueue = core::make_shared<ResolvedSourceQueuePtr::value_type>();
}

CollectionManager::~CollectionManager() {
}

bool CollectionManager::init() {
	VoxelSource local;
	local.name = LOCAL_SOURCE;
	_sources.push_back(local);
	core::String documents = _filesystem->sysSpecialDir(io::FilesystemDirectories::FS_Dir_Documents);
	if (documents.empty()) {
		documents = _filesystem->sysSpecialDir(io::FilesystemDirectories::FS_Dir_Public);
	}
	if (documents.empty()) {
		documents = _filesystem->sysSpecialDir(io::FilesystemDirectories::FS_Dir_Download);
	}
	if (documents.empty()) {
		documents = _filesystem->homePath().str();
	}
	core_assert(!documents.empty());
	const core::VarDef assetPanelLocalDirectory(cfg::AssetPanelLocalDirectory, documents, N_("Local directory"), N_("The local directory to load voxel files from"));
	const core::VarPtr &var = core::Var::registerVar(assetPanelLocalDirectory);
	_localDir = var->strVal();
	if (_localDir.empty()) {
		_localDir = documents;
		var->setVal(documents);
	}
	scanDownloads();
	return true;
}

core::String CollectionManager::absolutePath(const VoxelFile &voxelFile) const {
	// this has to match with the http cache stream
	if (voxelFile.isLocal()) {
		return voxelFile.targetFile();
	}
	return _filesystem->homeWritePath(voxelFile.targetFile());
}

bool CollectionManager::setLocalDir(const core::String &dir) {
	if (dir.empty()) {
		return false;
	}
	if (_localDir.empty() || dir != _localDir) {
		Log::debug("change local dir to %s", dir.c_str());
		_localDir = dir;
		auto iter = _voxelFilesMap.find(LOCAL_SOURCE);
		if (iter != _voxelFilesMap.end()) {
			_count -= (int)iter->value.files.size();
			_voxelFilesMap.remove(LOCAL_SOURCE);
		}
		core::getVar(cfg::AssetPanelLocalDirectory)->setVal(_localDir);
		return true;
	}
	return false;
}

void CollectionManager::shutdown() {
}

bool CollectionManager::local() {
	const core::String localDir = _localDir;
	if (localDir.empty()) {
		Log::debug("No local dir set");
		return false;
	}
	auto iter = _voxelFilesMap.find(LOCAL_SOURCE);
	if (iter != _voxelFilesMap.end()) {
		_count -= (int)iter->value.files.size();
	}
	const VoxelCollection &collection = localFolder("");
	_count += (int)collection.files.size();
	_voxelFilesMap.put(LOCAL_SOURCE, collection);
	return true;
}

static bool isModelSidecar(const io::ArchivePtr &archive, const core::String &path) {
	if (!core::string::endsWith(path, ".png", true)) {
		return false;
	}
	const core::String model = core::string::stripExtension(path);
	return voxelformat::isModelFormat(model) && archive->exists(model);
}

static VoxelCollection scanFolder(const io::ArchivePtr &archive, const core::String &dir, bool images) {
	VoxelCollection collection;
	core::DynamicArray<io::FilesystemEntry> entities;
	archive->list(dir, entities, "");
	for (const io::FilesystemEntry &entry : entities) {
		if (entry.isDirectory()) {
			if (!entry.isLink() && entry.name != "." && entry.name != "..") {
				collection.folders.push_back(entry.name);
			}
			continue;
		}
		if (!entry.isFile() || !(images ? io::isImage(entry.name) : io::isA(entry.name, voxelformat::voxelLoad()))) {
			continue;
		}
		if (!images && isModelSidecar(archive, entry.fullPath)) {
			continue;
		}
		VoxelFile file;
		file.name = entry.name;
		file.fullPath = entry.fullPath;
		file.url = "file://" + entry.fullPath;
		file.source = LOCAL_SOURCE;
		file.image = images;
		file.localMtime = entry.mtime;
		file.localSize = entry.size;
		file.downloaded = true;
		collection.files.push_back(file);
	}
	collection.folders.sort(core::Less<core::String>());
	collection.files.sort(core::Less<VoxelFile>());
	return collection;
}

VoxelCollection CollectionManager::localFolder(const core::String &relativeDir) const {
	return scanFolder(_archive, core::string::path(_localDir, relativeDir), false);
}

VoxelCollection CollectionManager::imageFolder(const core::String &dir) const {
	return scanFolder(_archive, dir, true);
}

void CollectionManager::scanDownloads() {
	// Read only the local catalog. Downloader::sources(archive) may contact the server.
	const core::String path = _filesystem->homeWritePath("browser-data.json");
	if (!_archive->exists(path)) {
		return;
	}
	Downloader downloader;
	for (const VoxelSource &source : downloader.sources(_filesystem->load(path))) {
		const core::String dir = core::string::cleanPath(source.name);
		if (dir.empty() || dir == "." || dir.contains("..") || source.isLocal()) {
			continue;
		}
		const core::String root = core::string::sanitizeDirPath(_filesystem->homeWritePath(dir));
		if (root.empty() || !_archive->exists(root)) {
			continue;
		}
		core::DynamicArray<io::FilesystemEntry> entries;
		_filesystem->list(root, entries, "", 32);
		for (const auto &entry : entries) {
			if (!entry.isFile() || !core::string::startsWith(entry.fullPath, root) ||
				!io::isA(entry.name, voxelformat::voxelLoad()) || isModelSidecar(_archive, entry.fullPath)) {
				continue;
			}
			VoxelFile file;
			file.source = source.name;
			file.license = source.license;
			file.fullPath = entry.fullPath.substr(root.size());
			file.name = entry.name;
			file.downloaded = true;
			addDownload(file);
		}
	}
}

void CollectionManager::addDownload(const VoxelFile &file) {
	if (_downloadIds.insert(file.id())) {
		_downloads.push_back(file);
	}
}

bool CollectionManager::online(bool force) {
	if (_catalog.valid()) {
		return false;
	}
	_catalog = app::async([archive = _archive, force]() {
		Downloader downloader;
		return downloader.sources(archive, force);
	});
	return true;
}

static image::ImagePtr readThumbnail(const io::ArchivePtr &archive, const core::String &path) {
	if (!archive->exists(path)) {
		return {};
	}
	core::ScopedPtr<io::SeekableReadStream> stream(archive->readStream(path));
	if (!stream || stream->size() > (int64_t)voxelformat::MaxPreviewBytes) {
		return {};
	}
	return image::loadImageThumbnail(path, *stream, 128);
}

static image::ImagePtr assetThumbnail(const io::ArchivePtr &archive, const VoxelFile &file) {
	const core::String path = file.targetFile();
	if (file.image) {
		return readThumbnail(archive, path);
	}
	const core::String cache = file.thumbnailFile();
	// Preserve sidecars supplied with a model, but never write into the source folder.
	image::ImagePtr image = readThumbnail(archive, path + ".png");
	if (image && image->isLoaded()) {
		return image;
	}
	image = readThumbnail(archive, cache);
	if (image && image->isLoaded()) {
		return image;
	}
	if (!file.downloaded) {
		if (file.thumbnailUrl.empty()) {
			return {};
		}
		http::HttpCacheStream stream(archive, cache, file.thumbnailUrl);
		if (stream.size() > (int64_t)voxelformat::MaxPreviewBytes) {
			return {};
		}
		return image::loadImageThumbnail(cache, stream, 128);
	}

	uint64_t bytes = file.localSize;
	if (!file.isLocal()) {
		core::ScopedPtr<io::SeekableReadStream> stream(archive->readStream(path));
		if (!stream) {
			return {};
		}
		bytes = stream->size();
	}
	if (!voxelformat::canPreviewModel(path, bytes)) {
		return {};
	}
	if (io::isImage(path)) {
		image = readThumbnail(archive, path);
	} else {
		voxelformat::LoadContext ctx;
		image = voxelformat::loadScreenshot(path, archive, ctx);
		if (!image || !image->isLoaded()) {
			io::FileDescription desc;
			desc.set(path);
			scenegraph::SceneGraph scene;
			if (!voxelformat::loadFormat(desc, archive, scene, ctx)) {
				return {};
			}
			// The CPU renderer can run on a worker without touching the editor's graphics context.
			voxelutil::IsoRenderConfig config;
			const voxel::Region &region = scene.sceneRegion();
			if (!region.isValid()) {
				return {};
			}
			if (region.getWidthInVoxels() + region.getDepthInVoxels() >= 2 * region.getHeightInVoxels()) {
				config.imgW = 128;
			} else {
				config.imgH = 128;
			}
			image = scenegraph::renderIsometricImage(scene, config);
		}
	}
	if (!image || !image->isLoaded()) {
		return {};
	}
	core::ScopedPtr<io::SeekableWriteStream> stream(archive->writeStream(cache));
	if (!stream || !image::writePNG(image, *stream)) {
		Log::warn("Could not cache thumbnail for %s", path.c_str());
	}
	return image;
}

void CollectionManager::startDownload(const VoxelFile &file) {
	if (_download.valid() || !_batch.empty() || file.downloaded) {
		return;
	}
	_batchFailed = 0;
	_failedDownload.clear();
	beginDownload(file, false);
}

int CollectionManager::collectionSize(const core::String &source) const {
	// A resolved listing can take several update() calls to drain into the map.
	if (source == LOCAL_SOURCE || !_newVoxelFiles->empty()) {
		return 0;
	}
	const auto iter = _voxelFilesMap.find(source);
	return iter == _voxelFilesMap.end() ? 0 : (int)iter->value.files.size();
}

bool CollectionManager::downloadAll(const core::String &source) {
	if (_download.valid() || !_batch.empty() || collectionSize(source) == 0) {
		return false;
	}
	// ZIP expansion, sorting and reloads can change the listing while downloading.
	_batch = _voxelFilesMap.find(source)->value.files;
	_batchDone = 0;
	_batchFailed = 0;
	_failedDownload.clear();
	nextDownload();
	return true;
}

void CollectionManager::stopDownloads() {
	_batch.release();
	_batchDone = 0;
}

void CollectionManager::nextDownload() {
	if (_batch.empty() || _download.valid()) {
		return;
	}
	const VoxelFile &file = _batch[_batchDone];
	const core::String id = file.id();
	for (const ThumbnailJob &job : _thumbnailJobs) {
		if (job.result.valid() && job.id == id) {
			return;
		}
	}
	beginDownload(file, true);
}

void CollectionManager::beginDownload(const VoxelFile &file, bool cachePreviews) {
	_downloading = file.id();
	_download = app::async([archive = _archive, file, cachePreviews]() {
		VoxelFiles files;
		if (io::isZipArchive(file.name)) {
			Downloader downloader;
			downloader.handleArchive(archive, file, files);
		} else {
			VoxelFile model = file;
			if (model.downloaded || download(archive, model)) {
				files.push_back(model);
			}
		}
		if (cachePreviews) {
			// Cache offscreen previews on disk without retaining the whole collection on the GPU.
			for (const VoxelFile &model : files) {
				if (!archive->exists(model.thumbnailFile()) && !archive->exists(model.targetFile() + ".png")) {
					assetThumbnail(archive, model);
				}
			}
		}
		return files;
	});
}

void CollectionManager::loadThumbnail(const VoxelFile &file, bool retry) {
	const core::String &id = file.id();
	if (id == _downloading || _texturePool->has(id) || (!file.downloaded && file.thumbnailUrl.empty())) {
		return;
	}
	if (retry) {
		_failedThumbnails.remove(id);
	} else if (_failedThumbnails.has(id)) {
		return;
	}
	ThumbnailJob *available = nullptr;
	for (ThumbnailJob &job : _thumbnailJobs) {
		if (!job.result.valid()) {
			available = &job;
		} else if (job.id == id) {
			return;
		}
	}
	if (available) {
		available->id = id;
		available->result = app::async([archive = _archive, file]() { return assetThumbnail(archive, file); });
	}
}

void CollectionManager::resolve(const VoxelSource &source, bool async, bool force) {
	if (source.isLocal()) {
		local();
		return;
	}
	if (force) {
		auto iter = _voxelFilesMap.find(source.name);
		if (iter != _voxelFilesMap.end()) {
			_count -= (int)iter->value.files.size();
			if (_count < 0) {
				_count = 0;
			}
			_voxelFilesMap.remove(source.name);
		}
		_onlineResolvedSources.remove(source.name);
	}
	if (!_onlineResolvedSources.insert(source.name)) {
		return;
	}
	auto func = [archive = _archive, voxelFiles = _newVoxelFiles, resolvedSources = _resolvedSourceQueue, source,
				 force]() {
		Downloader downloader;
		const VoxelFiles &files = downloader.resolve(archive, source, force);
		voxelFiles->push(files.begin(), files.end());
		resolvedSources->push(source.name);
	};
	if (async) {
		app::schedule(func);
	} else {
		func();
	}
}

bool CollectionManager::resolved(const VoxelSource &source) const {
	if (source.isLocal()) {
		return _voxelFilesMap.hasKey(LOCAL_SOURCE);
	}
	return _onlineResolvedSources.has(source.name);
}

bool CollectionManager::cached(const VoxelSource &source) const {
	Downloader downloader;
	return downloader.hasCached(_archive, source);
}

void CollectionManager::reloadOnline() {
	VoxelSources localSources;
	for (const VoxelSource &source : _sources) {
		if (source.isLocal()) {
			localSources.push_back(source);
			continue;
		}
		auto iter = _voxelFilesMap.find(source.name);
		if (iter != _voxelFilesMap.end()) {
			_count -= (int)iter->value.files.size();
			_voxelFilesMap.remove(source.name);
		}
		_onlineResolvedSources.remove(source.name);
	}
	if (_count < 0) {
		_count = 0;
	}
	_sources = core::move(localSources);
	online(true);
}

void CollectionManager::reload(const VoxelSource &source) {
	if (source.isLocal()) {
		local();
		return;
	}
	resolve(source, true, true);
}

void CollectionManager::update(double nowSeconds, int n) {
	if (_download.ready()) {
		const VoxelFiles &files = _download.get();
		_download = {};
		if (files.empty()) {
			_failedDownload = _downloading;
			if (!_batch.empty()) {
				++_batchFailed;
			}
		}
		for (const VoxelFile &file : files) {
			addDownload(file);
			_failedThumbnails.remove(file.id());
		}
		if (!files.empty()) {
			auto iter = _voxelFilesMap.find(files.front().source);
			if (iter != _voxelFilesMap.end()) {
				VoxelFiles &listing = iter->value.files;
				for (size_t i = 0; i < listing.size(); ++i) {
					if (listing[i].fullPath != files.front().fullPath && !io::isZipArchive(listing[i].name)) {
						continue;
					}
					if (listing[i].id() != _downloading) {
						continue;
					}
					if (io::isZipArchive(listing[i].name)) {
						listing.erase(i);
						listing.append(files);
						_count += (int)files.size() - 1;
						iter->value.sorted = false;
						iter->value.timestamp = nowSeconds;
					} else {
						listing[i].downloaded = true;
					}
					break;
				}
			}
		}
		_downloading.clear();
		if (!_batch.empty() && ++_batchDone == batchTotal()) {
			_batch.release();
		}
	}
	if (_catalog.ready()) {
		const VoxelSources &sources = _catalog.get();
		_catalog = {};
		core::StringSet known;
		for (const VoxelSource &source : _sources) {
			known.insert(source.name);
		}
		for (const VoxelSource &source : sources) {
			if (!source.name.empty() && known.insert(source.name)) {
				_sources.push_back(source);
			}
		}
	}
	core::String resolvedSource;
	while (_resolvedSourceQueue->pop(resolvedSource)) {
		if (!_voxelFilesMap.hasKey(resolvedSource)) {
			VoxelCollection collection{{}, nowSeconds, true};
			_voxelFilesMap.put(resolvedSource, collection);
		}
	}

	for (ThumbnailJob &job : _thumbnailJobs) {
		if (!job.result.ready()) {
			continue;
		}
		image::ImagePtr image = job.result.get();
		job.result = {};
		if (image && image->isLoaded()) {
			image->setName(job.id);
			_texturePool->addImage(image);
		} else {
			_failedThumbnails.insert(job.id);
		}
	}

	nextDownload();

	VoxelFiles voxelFiles;
	_newVoxelFiles->pop(voxelFiles, n);

	for (const VoxelFile &voxelFile : voxelFiles) {
		if (voxelFile.downloaded && !voxelFile.isLocal()) {
			addDownload(voxelFile);
		}
		auto iter = _voxelFilesMap.find(voxelFile.source);
		if (iter != _voxelFilesMap.end()) {
			VoxelCollection &collection = iter->value;
			collection.files.push_back(voxelFile);
			collection.timestamp = nowSeconds;
			collection.sorted = false;
		} else {
			VoxelCollection collection{{voxelFile}, nowSeconds, true};
			_voxelFilesMap.put(voxelFile.source, collection);
		}
	}
	for (auto e : _voxelFilesMap) {
		VoxelCollection &collection = e->value;
		if (collection.sorted) {
			continue;
		}
		if (collection.timestamp + 5.0 > nowSeconds) {
			continue;
		}
		app::sort_parallel(collection.files.begin(), collection.files.end(), core::Less<VoxelFile>());
		collection.sorted = true;
	}
	_count += voxelFiles.size();
}

bool CollectionManager::download(const io::ArchivePtr &archive, VoxelFile &voxelFile) {
	Downloader downloader;
	if (downloader.download(archive, voxelFile)) {
		voxelFile.downloaded = true;
		return true;
	}
	return false;
}

bool CollectionManager::download(VoxelFile &voxelFile) {
	return download(_archive, voxelFile);
}

const VoxelFileMap &CollectionManager::voxelFilesMap() const {
	return _voxelFilesMap;
}

int CollectionManager::allEntries() const {
	return _count;
}

} // namespace voxelcollection
