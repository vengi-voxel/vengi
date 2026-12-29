/**
 * @file
 */

#include "app/tests/AbstractTest.h"
#include "core/tests/TestHelper.h"
#include "io/Filesystem.h"
#include "core/Algorithm.h"
#include "core/Enum.h"
#include "core/StringUtil.h"
#include "io/FormatDescription.h"
#include "io/system/System.h"
#include <gtest/gtest.h>

namespace io {

class FilesystemTest : public app::AbstractTest {};

::std::ostream &operator<<(::std::ostream &ostream, const core::DynamicArray<io::FilesystemEntry> &val) {
	for (const auto &e : val) {
		ostream << e.name.c_str() << " - " << core::enumVal(e.type) << ", ";
	}
	return ostream;
}

TEST_F(FilesystemTest, RenameReplacesFilesAndPreservesDestinationOnFailure) {
	const core::String directory = _testApp->filesystem()->homeWritePath("rename-path-test");
	ASSERT_TRUE(Filesystem::sysCreateDir(directory));
	const core::String source = directory + "/source";
	const core::String destination = directory + "/destination";
	ASSERT_TRUE(Filesystem::sysWrite(source, "new"));
	ASSERT_TRUE(Filesystem::sysWrite(destination, "old"));
	ASSERT_TRUE(Filesystem::sysRenamePath(source, destination));
	EXPECT_FALSE(Filesystem::sysExists(source));
	EXPECT_EQ("new", _testApp->filesystem()->load(destination));
	EXPECT_FALSE(Filesystem::sysRenamePath(source, destination));
	EXPECT_FALSE(Filesystem::sysRenamePath("", destination));
	EXPECT_FALSE(Filesystem::sysRenamePath(destination, ""));
	EXPECT_EQ("new", _testApp->filesystem()->load(destination));
	ASSERT_TRUE(Filesystem::sysRemoveFile(destination));
	const core::Path moved(directory + "-moved");
	ASSERT_TRUE(Filesystem::sysRenamePath(core::Path(directory), moved));
	EXPECT_FALSE(Filesystem::sysExists(directory));
	EXPECT_TRUE(Filesystem::sysIsReadableDir(moved));
	EXPECT_TRUE(Filesystem::sysRemoveDir(moved));
}

TEST_F(FilesystemTest, testScanMissingDirectory) {
	const core::Path path(_testApp->filesystem()->homeWritePath("missing-scandir-directory"));
	ASSERT_FALSE(Filesystem::sysExists(path));
	const core::DynamicArray<FilesystemEntry> entries = fs_scandir(path);
	EXPECT_TRUE(entries.empty());
	EXPECT_EQ(0u, entries.capacity());
}

TEST_F(FilesystemTest, testListDirectory) {
	io::Filesystem fs;
	EXPECT_TRUE(fs.init("test", "test")) << "Failed to initialize the filesystem";
	EXPECT_TRUE(io::Filesystem::sysCreateDir("listdirtest/dir1"));
	EXPECT_TRUE(io::Filesystem::sysWrite("listdirtest/dir1/ignored", "ignore"));
	EXPECT_TRUE(io::Filesystem::sysWrite("listdirtest/dir1/ignoredtoo", "ignore"));
	EXPECT_TRUE(io::Filesystem::sysWrite("listdirtest/file1", "1"));
	EXPECT_TRUE(io::Filesystem::sysWrite("listdirtest/file2", "2"));
	core::DynamicArray<io::FilesystemEntry> entities;
	fs.list("listdirtest/", entities, "");
	EXPECT_FALSE(entities.empty());
	EXPECT_EQ(3u, entities.size()) << entities;
	entities.sort([](const io::FilesystemEntry &first, const io::FilesystemEntry &second) {
		return first.name > second.name;
	});
	if (entities.size() >= 3) {
		EXPECT_EQ("dir1", entities[0].name) << entities[0].name.c_str();
		EXPECT_EQ("file1", entities[1].name) << entities[1].name.c_str();
		EXPECT_EQ("file2", entities[2].name) << entities[2].name.c_str();
		EXPECT_EQ(io::FilesystemEntry::Type::dir, entities[0].type) << entities[0].name.c_str();
		EXPECT_EQ(io::FilesystemEntry::Type::file, entities[1].type) << entities[1].name.c_str();
		EXPECT_EQ(io::FilesystemEntry::Type::file, entities[2].type) << entities[2].name.c_str();
	}
	fs.shutdown();
}

#ifndef _WIN32
TEST_F(FilesystemTest, testSysIsHidden) {
	EXPECT_TRUE(io::Filesystem::sysIsHidden("/foo/.bar"));
	EXPECT_TRUE(io::Filesystem::sysIsHidden("foo/.bar"));
	EXPECT_TRUE(io::Filesystem::sysIsHidden(".bar"));
}
#endif

TEST_F(FilesystemTest, testDirectoryExists) {
	io::Filesystem fs;
	EXPECT_TRUE(fs.init("test", "test")) << "Failed to initialize the filesystem";
	EXPECT_TRUE(io::Filesystem::sysCreateDir("testdirexists"));
	EXPECT_TRUE(io::Filesystem::sysIsReadableDir("testdirexists"));
	EXPECT_TRUE(fs.exists("testdirexists"));
	EXPECT_FALSE(io::Filesystem::sysIsReadableDir("testdirdoesnotexist"));
	EXPECT_FALSE(fs.exists("testdirdoesnotexist"));
	fs.shutdown();
}

TEST_F(FilesystemTest, testFileExists) {
	io::Filesystem fs;
	EXPECT_TRUE(fs.init("test", "test")) << "Failed to initialize the filesystem";
	EXPECT_TRUE(fs.exists("iotest.txt"));
	EXPECT_FALSE(fs.exists("iotestdoesnotexist.txt"));
	fs.shutdown();
}

TEST_F(FilesystemTest, testListDirectoryFilter) {
	io::Filesystem fs;
	EXPECT_TRUE(fs.init("test", "test")) << "Failed to initialize the filesystem";
	EXPECT_TRUE(io::Filesystem::sysCreateDir("listdirtestfilter"));
	EXPECT_TRUE(io::Filesystem::sysWrite("listdirtestfilter/image.Png", "1"));
	EXPECT_TRUE(io::Filesystem::sysWrite("listdirtestfilter/foobar.foo", "1"));
	EXPECT_TRUE(io::Filesystem::sysWrite("listdirtestfilter/foobar.png", "1"));
	EXPECT_TRUE(io::Filesystem::sysWrite("listdirtestfilter/foobar.jpeg", "1"));
	EXPECT_TRUE(io::Filesystem::sysWrite("listdirtestfilter/foobar.jpg", "1"));
	core::DynamicArray<io::FilesystemEntry> entities;
	const FormatDescription desc = {"", "", {"jpeg", "jpg"}, {}, 0u};
	const core::String &jpegFilePattern = convertToFilePattern(desc);
	fs.list("listdirtestfilter/", entities, jpegFilePattern);
	EXPECT_FALSE(entities.empty());
	EXPECT_EQ(2u, entities.size()) << entities;
	entities.sort([](const io::FilesystemEntry &first, const io::FilesystemEntry &second) {
		return first.name > second.name;
	});
	if (entities.size() >= 2) {
		EXPECT_EQ(io::FilesystemEntry::Type::file, entities[0].type);
		EXPECT_EQ("foobar.jpeg", entities[0].name);
		EXPECT_EQ(io::FilesystemEntry::Type::file, entities[1].type);
		EXPECT_EQ("foobar.jpg", entities[1].name);
	}
	fs.shutdown();
}

TEST_F(FilesystemTest, testAbsolutePath) {
	io::Filesystem fs;
	EXPECT_TRUE(fs.init("test", "test")) << "Failed to initialize the filesystem";
	EXPECT_TRUE(io::Filesystem::sysCreateDir("absolutePathInCurDir"));
	const core::String &absolutePathInCurDir = fs.sysAbsolutePath("absolutePathInCurDir");
	EXPECT_EQ(core::string::path(io::Filesystem::sysCurrentDir().str(), "absolutePathInCurDir"), absolutePathInCurDir);
	EXPECT_TRUE(core::string::isAbsolutePath(absolutePathInCurDir));
	const core::String &abspath = fs.sysAbsolutePath("");
	EXPECT_EQ(io::Filesystem::sysCurrentDir().str(), abspath);
	fs.shutdown();
}

TEST_F(FilesystemTest, testIsRelativePath) {
	io::Filesystem fs;
	EXPECT_TRUE(fs.init("test", "test")) << "Failed to initialize the filesystem";
	EXPECT_TRUE(io::Filesystem::sysIsRelativePath("./foo"));
#ifdef _WIN32
	EXPECT_FALSE(io::Filesystem::sysIsRelativePath("C:"));
#endif
	EXPECT_TRUE(io::Filesystem::sysIsRelativePath("foo"));
	EXPECT_TRUE(io::Filesystem::sysIsRelativePath("foo/bar"));
	EXPECT_TRUE(io::Filesystem::sysIsRelativePath("foo/bar/"));
	EXPECT_FALSE(io::Filesystem::sysIsRelativePath("/foo"));
	EXPECT_FALSE(io::Filesystem::sysIsRelativePath("/foo/bar"));
	EXPECT_FALSE(io::Filesystem::sysIsRelativePath("/foo/bar/"));
	fs.shutdown();
}

TEST_F(FilesystemTest, testIsReadableDir) {
	io::Filesystem fs;
	EXPECT_TRUE(fs.init("test", "test")) << "Failed to initialize the filesystem";
	EXPECT_TRUE(io::Filesystem::sysIsReadableDir(fs.homePath())) << fs.homePath().c_str() << " is not readable";
	fs.shutdown();
}

TEST_F(FilesystemTest, testListFilter) {
	io::Filesystem fs;
	EXPECT_TRUE(fs.init("test", "test")) << "Failed to initialize the filesystem";
	EXPECT_TRUE(io::Filesystem::sysCreateDir("listdirtestfilter"));
	EXPECT_TRUE(io::Filesystem::sysCreateDir("listdirtestfilter/dirxyz"));
	EXPECT_TRUE(io::Filesystem::sysWrite("listdirtestfilter/filexyz", "1"));
	EXPECT_TRUE(io::Filesystem::sysWrite("listdirtestfilter/fileother", "2"));
	EXPECT_TRUE(io::Filesystem::sysWrite("listdirtestfilter/fileignore", "3"));
	core::DynamicArray<io::FilesystemEntry> entities;
	fs.list("listdirtestfilter/", entities, "*xyz");
	EXPECT_EQ(2u, entities.size()) << entities;
	ASSERT_FALSE(entities.empty()) << "Could not find any match";
	EXPECT_EQ(io::FilesystemEntry::Type::dir, entities[0].type);
	EXPECT_EQ(io::FilesystemEntry::Type::file, entities[1].type);
	fs.shutdown();
}

TEST_F(FilesystemTest, testMkdir) {
	io::Filesystem fs;
	EXPECT_TRUE(fs.init("test", "test")) << "Failed to initialize the filesystem";
	EXPECT_TRUE(io::Filesystem::sysCreateDir("testdir"));
	EXPECT_TRUE(io::Filesystem::sysCreateDir("testdir2/subdir/other"));
	EXPECT_TRUE(io::Filesystem::sysRemoveDir("testdir2/subdir/other"));
	EXPECT_TRUE(io::Filesystem::sysRemoveDir("testdir2/subdir"));
	EXPECT_TRUE(io::Filesystem::sysRemoveDir("testdir2"));
	fs.shutdown();
}

TEST_F(FilesystemTest, testPushPopDir) {
	io::Filesystem fs;
	EXPECT_TRUE(fs.init("test", "test")) << "Failed to initialize the filesystem";
	EXPECT_TRUE(io::Filesystem::sysCreateDir("testdir"));
	EXPECT_TRUE(fs.sysPushDir(core::Path("testdir")));
	EXPECT_TRUE(fs.sysPopDir());
	fs.shutdown();
}

TEST_F(FilesystemTest, testWriteExplicitCurDir) {
	io::Filesystem fs;
	EXPECT_TRUE(fs.init("test", "test")) << "Failed to initialize the filesystem";
	EXPECT_TRUE(fs.homeWrite("./testfile", "123")) << "Failed to write content to testfile in " << fs.homePath().c_str();
	const core::String &content = fs.load("./testfile");
	EXPECT_EQ("123", content) << "Written content doesn't match expected";
	fs.shutdown();
}

TEST_F(FilesystemTest, testWrite) {
	io::Filesystem fs;
	EXPECT_TRUE(fs.init("test", "test")) << "Failed to initialize the filesystem";
	EXPECT_TRUE(fs.homeWrite("testfile", "123")) << "Failed to write content to testfile in " << fs.homePath().c_str();
	const core::String &content = fs.load("testfile");
	EXPECT_EQ("123", content) << "Written content doesn't match expected";
	fs.shutdown();
}

TEST_F(FilesystemTest, testWriteNewDir) {
	io::Filesystem fs;
	EXPECT_TRUE(fs.init("test", "test")) << "Failed to initialize the filesystem";
	EXPECT_TRUE(fs.homeWrite("dir123/testfile", "123")) << "Failed to write content to testfile in dir123";
	core::String filename;
	core::String filepath;
	core::String content;
	{
		const io::FilePtr& file = fs.open("dir123/testfile");
		filename = file->name();
		filepath = file->dir().str();
		content = file->load();
		file->close();
	}
	EXPECT_EQ("123", content) << "Written content doesn't match expected";
	EXPECT_TRUE(io::Filesystem::sysRemoveFile(filename)) << "Failed to delete " << filename.c_str();
	EXPECT_TRUE(io::Filesystem::sysRemoveDir(filepath)) << "Failed to delete " << filepath.c_str();
	fs.shutdown();
}

TEST_F(FilesystemTest, testCreateDirRecursive) {
	io::Filesystem fs;
	EXPECT_TRUE(fs.init("test", "test")) << "Failed to initialize the filesystem";
	EXPECT_TRUE(io::Filesystem::sysCreateDir("dir1/dir2/dir3/dir4", true));
	EXPECT_TRUE(io::Filesystem::sysRemoveDir("dir1/dir2/dir3/dir4"));
	EXPECT_TRUE(io::Filesystem::sysRemoveDir("dir1/dir2/dir3"));
	EXPECT_TRUE(io::Filesystem::sysRemoveDir("dir1/dir2"));
	EXPECT_TRUE(io::Filesystem::sysRemoveDir("dir1"));
	fs.shutdown();
}

TEST_F(FilesystemTest, testCreateDirNonRecursiveFail) {
	io::Filesystem fs;
	EXPECT_TRUE(fs.init("test", "test")) << "Failed to initialize the filesystem";
	EXPECT_FALSE(io::Filesystem::sysCreateDir("does/not/exist", false));
	fs.shutdown();
}

TEST_F(FilesystemTest, testHomeWritePathTraversal) {
	io::Filesystem fs;
	EXPECT_TRUE(fs.init("test", "test")) << "Failed to initialize the filesystem";
	// valid relative path should produce a result under home
	EXPECT_FALSE(fs.homeWritePath("testfile").empty());
	EXPECT_TRUE(core::string::startsWith(fs.homeWritePath("testfile"), fs.homePath().str()));
	// path traversal attempts must return empty
	EXPECT_TRUE(fs.homeWritePath("../../etc/passwd").empty());
	EXPECT_TRUE(fs.homeWritePath("subdir/../../..").empty());
	fs.shutdown();
}

TEST_F(FilesystemTest, testSysOfferDownload) {
	EXPECT_FALSE(io::Filesystem::sysOfferDownload(""));
	EXPECT_FALSE(io::Filesystem::sysOfferDownload("does-not-exist-offer-download.bin"));
#ifndef __EMSCRIPTEN__
	io::Filesystem fs;
	EXPECT_TRUE(fs.init("test", "test")) << "Failed to initialize the filesystem";
	EXPECT_TRUE(io::Filesystem::sysCreateDir("offerdownloadtest"));
	EXPECT_TRUE(io::Filesystem::sysWrite("offerdownloadtest/file.bin", "payload"));
	// Desktop builds never trigger a browser download
	EXPECT_FALSE(io::Filesystem::sysOfferDownload("offerdownloadtest/file.bin"));
	EXPECT_TRUE(io::Filesystem::sysRemoveFile("offerdownloadtest/file.bin"));
	EXPECT_TRUE(io::Filesystem::sysRemoveDir("offerdownloadtest"));
	fs.shutdown();
#endif
}

TEST_F(FilesystemTest, testRelativeScriptsFolder) {
	io::Filesystem fs;
	ASSERT_TRUE(fs.init("test", "test"));
	const core::String sandbox = "rel-scripts-sandbox";
	ASSERT_TRUE(io::Filesystem::sysCreateDir(core::string::path(sandbox, "scripts")));
	ASSERT_TRUE(io::Filesystem::sysWrite(core::string::path(sandbox, "scripts", "relscript-mod.lua"), "return 1"));
	ASSERT_TRUE(fs.sysPushDir(core::Path(sandbox)));
	ASSERT_TRUE(fs.registerPath("scripts/"));

	core::DynamicArray<io::FilesystemEntry> entities;
	fs.list("scripts", entities, "relscript-mod.lua");
	int mods = 0;
	for (const io::FilesystemEntry &entry : entities) {
		if (entry.name == "relscript-mod.lua") {
			++mods;
		}
	}
	EXPECT_EQ(1, mods) << entities;

	const io::FilePtr file = fs.open("relscript-mod.lua");
	ASSERT_TRUE(file);
	EXPECT_TRUE(file->exists()) << file->name().c_str();
	EXPECT_TRUE(core::string::endsWith(file->name(), "scripts/relscript-mod.lua")) << file->name().c_str();
	// Windows cannot unlink a file that still has an open handle
	file->close();

	ASSERT_TRUE(fs.sysPopDir());
	EXPECT_TRUE(io::Filesystem::sysRemoveFile(core::string::path(sandbox, "scripts", "relscript-mod.lua")));
	EXPECT_TRUE(io::Filesystem::sysRemoveDir(core::string::path(sandbox, "scripts")));
	EXPECT_TRUE(io::Filesystem::sysRemoveDir(sandbox));
	fs.shutdown();
}

} // namespace io
