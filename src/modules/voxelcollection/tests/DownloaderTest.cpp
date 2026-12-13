/**
 * @file
 */

#include "voxelcollection/Downloader.h"
#include "app/tests/AbstractTest.h"
#include "io/Archive.h"
#include "io/MemoryArchive.h"
#include "voxelcollection/GithubAPI.h"

namespace voxelcollection {

class DownloaderTest : public app::AbstractTest {};

TEST_F(DownloaderTest, testParseSources) {
	const core::String json = R"(
		{
			"sources": [
				{
					"name": "Vengi voxelized",
					"license": "custom",
					"thumbnail": "https://raw.githubusercontent.com/vengi-voxel/voxelized/main/sponza-scale-0.3.png",
					"github": {
						"repo": "vengi-voxel/voxelized",
						"commit": "main",
						"license": "https://raw.githubusercontent.com/KhronosGroup/glTF-Sample-Models/main/2.0/Sponza/README.md"
					}
				},
				{
					"name": "Vengi",
					"license": "custom",
					"thumbnail": "https://raw.githubusercontent.com/vengi-voxel/voxelized/main/sponza-scale-0.3.png",
					"github": {
						"repo": "vengi-voxel/vengi",
						"path": "data",
						"commit": "master"
					}
				}
			]
		}
	)";
	Downloader downloader;
	const core::DynamicArray<VoxelSource> &sources = downloader.sources(json);
	ASSERT_EQ(2u, sources.size());
	ASSERT_EQ("Vengi voxelized", sources[0].name);
	ASSERT_EQ("custom", sources[0].license);
	ASSERT_EQ("https://raw.githubusercontent.com/vengi-voxel/voxelized/main/sponza-scale-0.3.png",
			  sources[0].thumbnail);
	ASSERT_EQ("github", sources[0].provider);
	ASSERT_EQ("vengi-voxel/voxelized", sources[0].github.repo);
	ASSERT_EQ("main", sources[0].github.commit);
	ASSERT_EQ("https://raw.githubusercontent.com/KhronosGroup/glTF-Sample-Models/main/2.0/Sponza/README.md",
			  sources[0].github.license);
	ASSERT_EQ("Vengi", sources[1].name);
	ASSERT_EQ("custom", sources[1].license);
	ASSERT_EQ("https://raw.githubusercontent.com/vengi-voxel/voxelized/main/sponza-scale-0.3.png",
			  sources[1].thumbnail);
	ASSERT_EQ("github", sources[1].provider);
	ASSERT_EQ("vengi-voxel/vengi", sources[1].github.repo);
	ASSERT_EQ("master", sources[1].github.commit);
}

TEST_F(DownloaderTest, testSourcesCache) {
	const io::MemoryArchivePtr &archive = io::openMemoryArchive();
	const core::String json = R"({"sources":[{"name":"Cached","license":"custom","github":{"repo":"a/b","commit":"main"}}]})";
	ASSERT_TRUE(archive->add("browser-data.json", (const uint8_t *)json.c_str(), json.size()));

	Downloader downloader;
	const VoxelSources &sources = downloader.sources(archive, false);
	ASSERT_EQ(1u, sources.size());
	ASSERT_EQ("Cached", sources[0].name);
	ASSERT_EQ("github", sources[0].provider);
	ASSERT_EQ("a/b", sources[0].github.repo);
}

TEST_F(DownloaderTest, testHasCached) {
	const io::MemoryArchivePtr &archive = io::openMemoryArchive();
	Downloader downloader;

	VoxelSource githubSource;
	githubSource.name = "Github";
	githubSource.provider = "github";
	githubSource.github.repo = "org/repo";
	githubSource.github.commit = "main";
	ASSERT_FALSE(downloader.hasCached(archive, githubSource));
	ASSERT_TRUE(archive->add(github::treeCacheFile(githubSource.github.repo, githubSource.github.commit).c_str(),
							 (const uint8_t *)"{}", 2));
	ASSERT_TRUE(downloader.hasCached(archive, githubSource));

	VoxelSource gitlabSource;
	gitlabSource.name = "Gitlab";
	gitlabSource.provider = "gitlab";
	gitlabSource.gitlab.repo = "org/repo";
	gitlabSource.gitlab.commit = "main";
	ASSERT_FALSE(downloader.hasCached(archive, gitlabSource));
	ASSERT_TRUE(archive->add(gitlab::treeCacheFile(gitlabSource.gitlab.repo, gitlabSource.gitlab.commit, 1).c_str(),
							 (const uint8_t *)"[]", 2));
	ASSERT_TRUE(downloader.hasCached(archive, gitlabSource));
}

// disabled because it requires network access
TEST_F(DownloaderTest, DISABLED_testDownloadJsonAndParse) {
	Downloader downloader;
	const io::ArchivePtr &archive = io::openMemoryArchive();
	const VoxelSources &sources = downloader.sources(archive);
	ASSERT_FALSE(sources.empty());
}

// disabled because it requires network access
TEST_F(DownloaderTest, DISABLED_testResolve) {
	const io::ArchivePtr &archive = io::openMemoryArchive();
	Downloader downloader;
	VoxelSource source;
	source.name = "Vengi";
	source.provider = "github";
	source.github.repo = "vengi-voxel/vengi";
	source.github.commit = "master";
	source.github.path = "data";
	source.github.license = "https://raw.githubusercontent.com/vengi-voxel/vengi/master/LICENSE";
	const VoxelFiles &collection = downloader.resolve(archive, source);
	ASSERT_FALSE(collection.empty());
	const VoxelFile &voxelFile = collection.front();
	ASSERT_EQ(voxelFile.source, "Vengi");
	ASSERT_EQ(voxelFile.licenseUrl, source.github.license);
}

TEST_F(DownloaderTest, testListingDefersArchiveAndDetectsLocalFiles) {
	Downloader downloader;
	const io::MemoryArchivePtr &archive = io::openMemoryArchive();
	ASSERT_TRUE(archive->add("cached/test.vox", (const uint8_t *)"test", 4));
	VoxelSource source;
	source.name = "Cached";
	core::DynamicArray<gitlab::TreeEntry> entries;
	entries.push_back({"test.vox", "file://test.vox"});
	entries.push_back({"pack.zip", "file://pack.zip"});
	const VoxelFiles &files = downloader.processEntries(entries, source, archive);
	ASSERT_EQ(2u, files.size());
	EXPECT_TRUE(files[0].downloaded);
	EXPECT_FALSE(files[1].downloaded);
	EXPECT_EQ("pack.zip", files[1].name);
	VoxelFile other = files[0];
	other.source = "Other";
	EXPECT_NE(other.id(), files[0].id());
}

TEST_F(DownloaderTest, testLocalThumbnailKeys) {
	VoxelFile file;
	file.source = LOCAL_SOURCE;
	file.fullPath = "/folder with spaces/test.KVX";
	const core::String cache = file.thumbnailFile();
	EXPECT_EQ(0u, cache.find("thumbnails/"));
	EXPECT_FALSE(cache.contains(file.fullPath));
	file.fullPath = "/other/test.KVX";
	EXPECT_NE(cache, file.thumbnailFile());
	const core::String original = file.thumbnailFile();
	file.localMtime = 1234;
	EXPECT_NE(original, file.thumbnailFile());
	file.localMtime = 0;
	file.localSize = 100;
	EXPECT_NE(original, file.thumbnailFile());
}

TEST_F(DownloaderTest, testTargetFile) {
	VoxelFile file;
	file.source = "Vengi";
	file.name = "test.vox";
	file.fullPath = "test.vox";
	ASSERT_EQ("vengi/test.vox", file.targetFile());
}

TEST_F(DownloaderTest, testTargetFileWithPath) {
	VoxelFile file;
	file.source = "Vengi";
	file.name = "test.vox";
	file.fullPath = "data/test.vox";
	ASSERT_EQ("vengi/data/test.vox", file.targetFile());
}

TEST_F(DownloaderTest, testTargetDir) {
	VoxelFile file;
	file.source = "Vengi";
	file.name = "test.vox";
	file.fullPath = "test.vox";
	ASSERT_EQ("vengi/", file.targetDir());
}

TEST_F(DownloaderTest, testTargetDirWithPath) {
	VoxelFile file;
	file.source = "Vengi";
	file.name = "test.vox";
	file.fullPath = "data/test.vox";
	ASSERT_EQ("vengi/data/", file.targetDir());
}

TEST_F(DownloaderTest, DISABLED_testConvertTreeEntryToVoxelFileGithub) {
	Downloader downloader;

	VoxelSource source;
	source.name = "Vengi";
	source.provider = "github";
	source.github.repo = "vengi-voxel/vengi";
	source.github.commit = "master";
	source.github.path = "data";
	source.github.license = "LICENSE";

	io::ArchivePtr archive = io::openMemoryArchive();
	const core::String path = "data/tests/test_material.vox";

	core::DynamicArray<github::TreeEntry> entries;
	github::TreeEntry entry1{path,
							 github::downloadUrl(archive, source.github.repo, source.github.commit, path, 999999)};

	entries.push_back(entry1);

	// TODO: here we are calling the github api because the license file is fetched with size 0
	const core::DynamicArray<VoxelFile> &collection = downloader.processEntries(entries, source, archive);
	ASSERT_FALSE(collection.empty());
	const VoxelFile &voxelFile = collection.front();
	ASSERT_EQ(voxelFile.source, source.name);
	ASSERT_EQ(voxelFile.name, "test_material.vox");
	ASSERT_EQ(voxelFile.fullPath, path);
	ASSERT_EQ(voxelFile.url, entry1.url);
	ASSERT_EQ(voxelFile.licenseUrl, "https://raw.githubusercontent.com/vengi-voxel/vengi/master/LICENSE");
}

TEST_F(DownloaderTest, testConvertTreeEntryToVoxelFileGitlab) {
	Downloader downloader;

	VoxelSource source;
	source.name = "Vengi";
	source.provider = "gitlab";
	source.gitlab.repo = "vengi-voxel/vengi";
	source.gitlab.commit = "master";
	source.gitlab.path = "data";
	source.gitlab.license = "LICENSE";

	io::ArchivePtr archive = io::openMemoryArchive();

	core::DynamicArray<gitlab::TreeEntry> entries;
	gitlab::TreeEntry entry1{"data/test.vox",
							 gitlab::downloadUrl(source.gitlab.repo, source.gitlab.commit, "data/test.vox")};

	entries.push_back(entry1);

	const core::DynamicArray<VoxelFile> &collection = downloader.processEntries(entries, source, archive);
	ASSERT_FALSE(collection.empty());
	const VoxelFile &voxelFile = collection.front();
	ASSERT_EQ(voxelFile.source, source.name);
	ASSERT_EQ(voxelFile.name, "test.vox");
	ASSERT_EQ(voxelFile.fullPath, "data/test.vox");
	ASSERT_EQ(voxelFile.url, entry1.url);
	ASSERT_EQ(voxelFile.licenseUrl, "https://gitlab.com/vengi-voxel/vengi/-/raw/master/LICENSE");
}

} // namespace voxelcollection
