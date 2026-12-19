/**
 * @file
 */

#include "voxelcollection/CollectionManager.h"
#include "app/tests/AbstractTest.h"
#include "core/SharedPtr.h"
#include "image/Image.h"
#include "io/FileStream.h"
#include "io/Filesystem.h"
#include "io/ScopedTempFile.h"
#include "video/TexturePool.h"
#include "voxelcollection/Downloader.h"
#include "voxelformat/FormatConfig.h"
#include "voxelformat/Preview.h"

namespace voxelcollection {

class CollectionManagerTest : public app::AbstractTest {
protected:
	video::TexturePoolPtr _texturePool;
	core::SharedPtr<CollectionManager> _mgr;

	virtual void SetUp() override {
		app::AbstractTest::SetUp();
		voxelformat::FormatConfig::init();
		_texturePool = core::make_shared<video::TexturePool>();
		// _texturePool->init();
		_mgr = core::make_shared<CollectionManager>(_testApp->filesystem(), _texturePool);
		ASSERT_TRUE(_mgr->init());
		_mgr->setLocalDir(_testApp->filesystem()->homePath().str());
		ASSERT_EQ(_testApp->filesystem()->homePath().str(), _mgr->localDir());
	}

	virtual void TearDown() override {
		_texturePool->shutdown();
		_mgr->shutdown();
		_mgr = {};
		app::AbstractTest::TearDown();
	}

	void checkEmptySourceCompletes(const char *json) {
		const char *cacheFile = "github-test-empty-collection-master.json";
		ASSERT_TRUE(_testApp->filesystem()->homeWrite(cacheFile, json));
		VoxelSource source;
		source.name = "Empty collection";
		source.provider = "github";
		source.github.repo = "test/empty-collection";
		source.github.commit = "master";
		_mgr->resolve(source, false);
		ASSERT_TRUE(_mgr->resolved(source));
		_mgr->update(0.0);
		const auto iter = _mgr->voxelFilesMap().find(source.name);
		ASSERT_NE(iter, _mgr->voxelFilesMap().end());
		EXPECT_TRUE(iter->value.files.empty());
		EXPECT_TRUE(iter->value.sorted);
		EXPECT_TRUE(io::Filesystem::sysRemoveFile(_testApp->filesystem()->homeWritePath(cacheFile)));
	}
};

TEST_F(CollectionManagerTest, testPreviewLimits) {
	EXPECT_TRUE(voxelformat::canPreviewModel("TOMB6.KVX", voxelformat::MaxPreviewBytes));
	EXPECT_FALSE(voxelformat::canPreviewModel("big.vox", voxelformat::MaxPreviewBytes + 1));
	EXPECT_FALSE(voxelformat::canPreviewModel("mesh.OBJ", 123));
	EXPECT_FALSE(voxelformat::canPreviewModel("unknown.xyzxyz", 123));
}

TEST_F(CollectionManagerTest, testModelSidecars) {
	const auto &fs = _testApp->filesystem();
	const core::String root = fs->homeWritePath("browser-sidecars");
	io::ScopedTempFile rig(root + "/rig.vxr");
	io::ScopedTempFile part(root + "/part.vxm");
	io::ScopedTempFile rigPreview(rig.path() + ".png");
	io::ScopedTempFile partPreview(part.path() + ".png");
	io::ScopedTempFile standalone(root + "/other.vxr.png");
	ASSERT_TRUE(rig.valid() && part.valid() && rigPreview.valid() && partPreview.valid() && standalone.valid());
	for (const char *name : {"rig.vxr", "part.vxm", "rig.vxr.png", "part.vxm.png", "other.vxr.png"}) {
		ASSERT_TRUE(fs->homeWrite(core::String("browser-sidecars/") + name, "fixture"));
	}
	ASSERT_TRUE(_mgr->setLocalDir(root));
	const VoxelCollection models = _mgr->localFolder("");
	ASSERT_EQ(3u, models.files.size());
	for (const VoxelFile &file : models.files) {
		EXPECT_TRUE(file.name == "rig.vxr" || file.name == "part.vxm" || file.name == "other.vxr.png");
	}
	EXPECT_EQ(3u, _mgr->imageFolder(root).files.size());
}

TEST_F(CollectionManagerTest, testDownloadAllCachesOffscreenPreviews) {
	const auto &fs = _testApp->filesystem();
	const char *tree = "github-test-batch-master.json";
	io::ScopedTempFile treeFile(fs->homeWritePath(tree));
	io::ScopedTempFile first(fs->homeWritePath("batch/a.vengi"));
	io::ScopedTempFile second(fs->homeWritePath("batch/b.vengi"));
	ASSERT_TRUE(treeFile.valid() && first.valid() && second.valid());
	ASSERT_TRUE(fs->homeWrite(tree, R"({"tree":[{"type":"blob","path":"a.vengi","size":512},
		{"type":"blob","path":"b.vengi","size":512}]})"));
	io::FileStream data(fs->open("ambient-occlusion.vengi"));
	ASSERT_GT(data.size(), 0);
	ASSERT_EQ(data.size(), fs->homeWrite("batch/a.vengi", data));
	VoxelSource source;
	source.name = "Batch";
	source.provider = "github";
	source.github.repo = "test/batch";
	source.github.commit = "master";
	_mgr->resolve(source, false);
	_mgr->update(0.0, 1);
	EXPECT_FALSE(_mgr->downloadAll(source.name));
	_mgr->update(0.0, 1);
	ASSERT_EQ(2, _mgr->collectionSize(source.name));
	const VoxelFiles &files = _mgr->voxelFilesMap().find(source.name)->value.files;
	ASSERT_TRUE(files[0].downloaded);
	ASSERT_FALSE(files[1].downloaded);
	io::ScopedTempFile previewA(fs->homeWritePath(files[0].thumbnailFile()));
	io::ScopedTempFile previewB(fs->homeWritePath(files[1].thumbnailFile()));
	ASSERT_TRUE(previewA.valid() && previewB.valid());
	// Seed the HTTP cache after listing so no network access is needed.
	data.seek(0);
	ASSERT_EQ(data.size(), fs->homeWrite("batch/b.vengi", data));
	ASSERT_TRUE(_mgr->downloadAll(source.name));
	EXPECT_FALSE(_mgr->downloadAll(source.name));
	EXPECT_EQ(2, _mgr->batchTotal());
	_mgr->stopDownloads();
	for (int i = 0; i < 500 && !_mgr->downloading().empty(); ++i) {
		wait(5);
		_mgr->update(0.0);
	}
	EXPECT_TRUE(fs->exists(previewA.path()));
	EXPECT_FALSE(fs->exists(previewB.path()));
	ASSERT_TRUE(_mgr->downloadAll(source.name));
	for (int i = 0; i < 500 && _mgr->batchTotal() > 0; ++i) {
		wait(5);
		_mgr->update(0.0);
	}
	EXPECT_EQ(0, _mgr->batchTotal());
	EXPECT_EQ(0, _mgr->batchFailed());
	EXPECT_EQ(2u, _mgr->downloads().size());
	EXPECT_TRUE(files[1].downloaded);
	EXPECT_TRUE(fs->exists(previewB.path()));
	EXPECT_TRUE(_texturePool->cache().empty());
}

TEST_F(CollectionManagerTest, testRasterModelThumbnail) {
	const io::FilesystemPtr &fs = _testApp->filesystem();
	VoxelSource source;
	source.name = "Image fixture";
	source.provider = "single";
	source.single.url = "https://example.invalid/large.png";
	io::ScopedTempFile input(fs->homeWritePath("image_fixture/large.png"));
	ASSERT_TRUE(input.valid());
	const color::RGBA color(40, 80, 120, 255);
	const image::ImagePtr image = image::createEmptyImage("large.png");
	ASSERT_TRUE(image->resize(640, 480));
	for (int y = 0; y < image->height(); ++y) {
		for (int x = 0; x < image->width(); ++x) {
			image->setColor(color, x, y);
		}
	}
	{
		io::FileStream stream(fs->open("image_fixture/large.png", io::FileMode::Write));
		ASSERT_TRUE(stream.valid());
		ASSERT_TRUE(image::writePNG(image, stream));
	}
	ASSERT_TRUE(fs->exists(input.path()));
	_mgr->resolve(source, false);
	_mgr->update(0.0);
	ASSERT_EQ(1, _mgr->collectionSize(source.name));
	const VoxelFile &file = _mgr->voxelFilesMap().find(source.name)->value.files.front();
	ASSERT_TRUE(file.downloaded);
	io::ScopedTempFile preview(fs->homeWritePath(file.thumbnailFile()));
	ASSERT_TRUE(preview.valid());
	ASSERT_TRUE(_mgr->downloadAll(source.name));
	for (int i = 0; i < 500 && _mgr->batchTotal() > 0; ++i) {
		wait(5);
		_mgr->update(0.0);
	}
	EXPECT_EQ(0, _mgr->batchTotal());
	const image::ImagePtr thumbnail = image::loadImage(preview.path());
	ASSERT_TRUE(thumbnail && thumbnail->isLoaded());
	EXPECT_EQ(128, thumbnail->width());
	EXPECT_EQ(96, thumbnail->height());
	EXPECT_EQ(color, thumbnail->colorAt(64, 48));
}

TEST_F(CollectionManagerTest, testLocalFolderRescan) {
	const auto &fs = _testApp->filesystem();
	io::ScopedTempFile model(fs->homeWritePath("local-browser/test.vox"));
	ASSERT_TRUE(model.valid());
	ASSERT_TRUE(fs->homeWrite("local-browser/test.vox", "fixture"));
	ASSERT_TRUE(_mgr->setLocalDir(fs->homeWritePath("local-browser")));
	ASSERT_TRUE(_mgr->local());
	ASSERT_EQ(1, _mgr->allEntries());
	ASSERT_TRUE(_mgr->local());
	EXPECT_EQ(1, _mgr->allEntries());
	const auto iter = _mgr->voxelFilesMap().find(LOCAL_SOURCE);
	ASSERT_NE(iter, _mgr->voxelFilesMap().end());
	ASSERT_EQ(1u, iter->value.files.size());
	EXPECT_EQ("test.vox", iter->value.files.front().name);
	EXPECT_EQ(model.path(), iter->value.files.front().targetFile());
	EXPECT_TRUE(iter->value.files.front().downloaded);
}

TEST_F(CollectionManagerTest, testLocalSubfolders) {
	const auto &fs = _testApp->filesystem();
	const char *name = "browser-base/Animals/Birds/hawk.TXT";
	io::ScopedTempFile model(fs->homeWritePath(name));
	ASSERT_TRUE(model.valid());
	ASSERT_TRUE(fs->homeWrite(name, "# Goxel\n"));
	const core::String root = fs->homeWritePath("browser-base");
	ASSERT_TRUE(_mgr->setLocalDir(root));
	ASSERT_TRUE(_mgr->local());
	const auto iter = _mgr->voxelFilesMap().find(LOCAL_SOURCE);
	ASSERT_NE(iter, _mgr->voxelFilesMap().end());
	EXPECT_TRUE(iter->value.files.empty());
	ASSERT_EQ(1u, iter->value.folders.size());
	EXPECT_EQ("Animals", iter->value.folders.front());
	const VoxelCollection &animals = _mgr->localFolder("Animals");
	ASSERT_EQ(1u, animals.folders.size());
	EXPECT_EQ("Birds", animals.folders.front());
	const VoxelCollection &birds = _mgr->localFolder("Animals/Birds");
	ASSERT_EQ(1u, birds.files.size());
	EXPECT_EQ(model.path(), birds.files.front().targetFile());
	EXPECT_EQ(root, _mgr->localDir());
}

TEST_F(CollectionManagerTest, testEmptySourceCompletes) {
	checkEmptySourceCompletes("{\"tree\": []}");
}

TEST_F(CollectionManagerTest, testInvalidSourceResponseCompletes) {
	checkEmptySourceCompletes("{}");
}

TEST_F(CollectionManagerTest, testReloadSource) {
	const char *cacheFile = "github-test-empty-collection-master.json";
	ASSERT_TRUE(_testApp->filesystem()->homeWrite(cacheFile, "{\"tree\": []}"));
	VoxelSource source;
	source.name = "Empty collection";
	source.provider = "github";
	source.github.repo = "test/empty-collection";
	source.github.commit = "master";
	_mgr->resolve(source, false);
	ASSERT_TRUE(_mgr->resolved(source));
	_mgr->update(0.0);
	ASSERT_NE(_mgr->voxelFilesMap().find(source.name), _mgr->voxelFilesMap().end());

	// sync force-reload clears and re-resolves from the (still present) cache
	_mgr->resolve(source, false, true);
	ASSERT_TRUE(_mgr->resolved(source));
	_mgr->update(0.0);
	const auto iter = _mgr->voxelFilesMap().find(source.name);
	ASSERT_NE(iter, _mgr->voxelFilesMap().end());
	EXPECT_TRUE(iter->value.files.empty());
	EXPECT_TRUE(io::Filesystem::sysRemoveFile(_testApp->filesystem()->homeWritePath(cacheFile)));
}

TEST_F(CollectionManagerTest, testExplicitDownloadUpdatesBothViews) {
	const auto &fs = _testApp->filesystem();
	VoxelSource source;
	source.name = "Browser fixture";
	source.provider = "single";
	source.single.url = "https://example.invalid/fixture.vox";
	const char *cached = "browser_fixture/fixture.vox";
	io::ScopedTempFile cleanup(fs->homeWritePath(cached));
	ASSERT_TRUE(cleanup.valid());
	_mgr->resolve(source, false);
	_mgr->update(0.0);
	const auto iter = _mgr->voxelFilesMap().find(source.name);
	ASSERT_NE(iter, _mgr->voxelFilesMap().end());
	ASSERT_EQ(1u, iter->value.files.size());
	const VoxelFile &file = iter->value.files.front();
	ASSERT_FALSE(file.downloaded);
	ASSERT_TRUE(_mgr->downloads().empty());
	// Populate the HTTP cache locally so the action never requires a live server.
	ASSERT_TRUE(fs->homeWrite(cached, "fixture"));
	_mgr->startDownload(file);
	EXPECT_FALSE(_mgr->downloading().empty());
	for (int i = 0; i < 200 && !_mgr->downloading().empty(); ++i) {
		wait(5);
		_mgr->update(0.0);
	}
	EXPECT_TRUE(_mgr->failedDownload().empty());
	ASSERT_EQ(1u, _mgr->downloads().size());
	EXPECT_EQ(file.targetFile(), _mgr->downloads().front().targetFile());
	EXPECT_TRUE(file.downloaded);
}

TEST_F(CollectionManagerTest, testLocalDownloadsAndExplicitCatalog) {
	const auto &fs = _testApp->filesystem();
	const char *catalog = "browser-data.json";
	const char *tree = "github-test-empty-collection-master.json";
	const char *model = "cached_test/models/test.vox";
	io::ScopedTempFile catalogCleanup(fs->homeWritePath(catalog));
	io::ScopedTempFile treeCleanup(fs->homeWritePath(tree));
	io::ScopedTempFile modelCleanup(fs->homeWritePath(model));
	ASSERT_TRUE(catalogCleanup.valid());
	ASSERT_TRUE(treeCleanup.valid());
	ASSERT_TRUE(modelCleanup.valid());
	ASSERT_TRUE(fs->homeWrite(
		catalog,
		R"({"sources":[{"name":"Cached test","github":{"repo":"test/empty-collection","commit":"master"}}]})"));
	ASSERT_TRUE(fs->homeWrite(tree, R"({"tree":[]})"));
	ASSERT_TRUE(fs->homeWrite(model, "fixture"));

	CollectionManager mgr(fs, _texturePool);
	ASSERT_TRUE(mgr.init());
	EXPECT_EQ(1u, mgr.sources().size());
	EXPECT_FALSE(mgr.loadingCatalog());
	ASSERT_EQ(1u, mgr.downloads().size());
	EXPECT_EQ(model, mgr.downloads().front().targetFile());
	EXPECT_TRUE(mgr.downloads().front().downloaded);
	ASSERT_TRUE(mgr.online());
	for (int i = 0; i < 200 && mgr.loadingCatalog(); ++i) {
		wait(5);
		mgr.update(0.0);
	}
	ASSERT_EQ(2u, mgr.sources().size());
	const VoxelSource &source = mgr.sources()[1];
	EXPECT_TRUE(mgr.cached(source));
	EXPECT_FALSE(mgr.resolved(source));
	mgr.resolve(source, false);
	mgr.update(0.0);
	EXPECT_TRUE(mgr.resolved(source));
	mgr.shutdown();
}

TEST_F(CollectionManagerTest, DISABLED_testOnline) {
	const size_t before = _mgr->sources().size();
	ASSERT_TRUE(_mgr->online());
	_mgr->update(0.0, 1);

	ASSERT_GT(_mgr->sources().size(), before);
	bool foundVengi = false;
	for (const auto &source : _mgr->sources()) {
		if (source.name == "Vengi") {
			foundVengi = true;
			_mgr->resolve(source);
			break;
		}
	}
	ASSERT_TRUE(foundVengi) << "Could not find the vengi source";
	_mgr->update(0.0, 10);
	ASSERT_GT(_mgr->allEntries(), 0);

	auto iter = _mgr->voxelFilesMap().find("Vengi");
	ASSERT_TRUE(iter != _mgr->voxelFilesMap().end());
	VoxelFile voxelFile = iter->value.files.front();
	ASSERT_TRUE(_mgr->download(voxelFile));
	ASSERT_TRUE(voxelFile.downloaded);
}

} // namespace voxelcollection
