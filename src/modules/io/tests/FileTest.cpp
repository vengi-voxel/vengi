#include "app/tests/AbstractTest.h"
#include "core/StringUtil.h"
#include "io/Filesystem.h"
#include <gtest/gtest.h>

namespace io {

class FileTest : public app::AbstractTest {};

TEST_F(FileTest, testGetPath) {
	io::Filesystem fs;
	fs.init("test", "test");
	const io::FilePtr &file = fs.open("foobar/1.txt", io::FileMode::Read);
	EXPECT_TRUE(core::string::endsWith(file->dir().str(), "foobar/"));
	EXPECT_EQ("txt", file->extension());
	EXPECT_EQ("1", file->fileName());
	EXPECT_TRUE(core::string::endsWith(file->name(), "foobar/1.txt"));
	EXPECT_FALSE(file->exists());
}

TEST_F(FileTest, testOverlappingReads) {
	const auto &fs = _testApp->filesystem();
	const FilePtr first = fs->open("iotest.txt");
	ASSERT_TRUE(first->validHandle());
	const FilePtr second = fs->open(first->name(), FileMode::SysRead);
	ASSERT_TRUE(second->validHandle());
	const core::String data = first->load();
	ASSERT_FALSE(data.empty());
	first->close();
	const FilePtr third = fs->open("iotest.txt");
	EXPECT_EQ(data, second->load());
	EXPECT_EQ(data, third->load());
}

TEST_F(FileTest, testLoad) {
	io::Filesystem fs;
	fs.init("test", "test");
	const io::FilePtr &file = fs.open("iotest.txt", io::FileMode::Read);
	const core::String &str = file->load();
	EXPECT_NE("", str);
}

} // namespace io
