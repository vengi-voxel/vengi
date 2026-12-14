/**
 * @file
 */

#include "image/AVI.h"
#include "app/App.h"
#include "app/tests/AbstractTest.h"
#include "color/RGBA.h"
#include "core/StringUtil.h"
#include "image/Image.h"
#include "io/File.h"
#include "io/FileStream.h"
#include <string.h>

namespace image {

class AVITest : public app::AbstractTest {};

TEST_F(AVITest, testCreate) {
	AVI avi;
	const io::FilePtr &avifile = io::filesystem()->open("test.avi", io::FileMode::SysWrite);
	io::FileStream stream(avifile);
	ASSERT_TRUE(stream.valid());

	const color::RGBA r = color::RGBA(255, 0, 0);
	const color::RGBA b = color::RGBA(0, 0, 0);
	const color::RGBA img1[]{
		r, r, b, b, b, b,
		r, r, b, b, b, b,
		b, b, b, b, b, b,
		b, b, b, b, b, b,
		b, b, b, b, b, b,
		b, b, b, b, b, b,
	};
	const color::RGBA img2[]{
		b, b, b, b, b, b,
		b, b, b, b, b, b,
		r, r, b, b, b, b,
		r, r, b, b, b, b,
		b, b, b, b, b, b,
		b, b, b, b, b, b,
	};
	const color::RGBA img3[]{
		b, b, b, b, b, b,
		b, b, b, b, b, b,
		b, b, b, b, b, b,
		b, b, b, b, b, b,
		b, b, r, r, b, b,
		b, b, r, r, b, b,
	};
	ASSERT_TRUE(avi.open(stream, 6, 6));
	for (int i = 0; i < 100; ++i) {
		ASSERT_TRUE(avi.writeFrame(stream, (const uint8_t *)img1, 6, 6));
		ASSERT_TRUE(avi.writeFrame(stream, (const uint8_t *)img2, 6, 6));
		ASSERT_TRUE(avi.writeFrame(stream, (const uint8_t *)img3, 6, 6));
	}
	ASSERT_TRUE(avi.close(stream));
}

TEST_F(AVITest, testCreateWithAudio) {
	const char *filename = "test-audio.avi";
	io::FileStream stream(io::filesystem()->open(filename, io::FileMode::SysWrite));
	ASSERT_TRUE(stream.valid());

	AVI avi;
	ASSERT_FALSE(avi.open(stream, 6, 6, 25, 8000, 0));
	EXPECT_EQ(stream.pos(), 0);
	ASSERT_TRUE(avi.open(stream, 6, 6, 25, 8000, 1));
	const int64_t movi = stream.pos() - 4;
	const color::RGBA pixels[36]{};
	uint8_t pcm[640 * 2]{0x34, 0x12, 0x78, 0x56};
	ASSERT_TRUE(avi.writeFrame(stream, (const uint8_t *)pixels, 6, 6));
	const int64_t audio = stream.pos();
	EXPECT_FALSE(avi.writeAudio(stream, pcm, 1));
	EXPECT_EQ(stream.pos(), audio);
	ASSERT_TRUE(avi.writeAudio(stream, pcm, 638));
	io::BufferedReadWriteStream jpeg;
	ASSERT_TRUE(Image::writeJPEG(jpeg, (const uint8_t *)pixels, 6, 6, 4, 90));
	ASSERT_TRUE(avi.writeJPEGFrame(stream, jpeg.getBuffer(), jpeg.size()));
	ASSERT_TRUE(avi.writeAudio(stream, pcm + 638, sizeof(pcm) - 638));
	const int64_t index = stream.pos();
	ASSERT_TRUE(avi.close(stream));
	stream.close();

	io::FileStream input(io::filesystem()->open(filename, io::FileMode::SysRead));
	ASSERT_TRUE(input.valid());
	const auto readUInt32 = [&input](int64_t pos) {
		EXPECT_EQ(input.seek(pos), pos);
		uint32_t value = 0;
		EXPECT_EQ(input.readUInt32(value), 0);
		return value;
	};
	EXPECT_EQ(readUInt32(4), input.size() - 8);
	EXPECT_EQ(readUInt32(48), 2u); // avih.dwTotalFrames
	EXPECT_EQ(readUInt32(56), 2u); // avih.dwStreams
	const int64_t audioHeader = movi - 8 - 100 + 20;
	EXPECT_EQ(readUInt32(audioHeader), FourCC('a','u','d','s'));
	EXPECT_EQ(readUInt32(audioHeader + 20), 2u); // strh.dwScale
	EXPECT_EQ(readUInt32(audioHeader + 24), 16000u); // strh.dwRate
	EXPECT_EQ(readUInt32(audioHeader + 32), 640u); // strh.dwLength
	EXPECT_EQ(readUInt32(audioHeader + 44), 2u); // strh.dwSampleSize

	EXPECT_EQ(readUInt32(movi - 4), index - movi);
	EXPECT_EQ(readUInt32(movi), FourCC('m','o','v','i'));
	EXPECT_EQ(readUInt32(audio), FourCC('0','1','w','b'));
	EXPECT_EQ(readUInt32(audio + 4), 638u);
	uint8_t samples[638];
	ASSERT_EQ(input.read(samples, sizeof(samples)), (int)sizeof(samples));
	EXPECT_EQ(memcmp(samples, pcm, sizeof(samples)), 0);
	EXPECT_EQ(readUInt32(index), FourCC('i','d','x','1'));
	EXPECT_EQ(readUInt32(index + 4), 4u * 16);
	int64_t chunk = movi + 4;
	for (int i = 0; i < 4; ++i) {
		const int64_t entry = index + 8 + i * 16;
		const uint32_t chunkId = i % 2 == 0 ? FourCC('0','0','d','c') : FourCC('0','1','w','b');
		const uint32_t size = readUInt32(chunk + 4);
		EXPECT_EQ(readUInt32(chunk), chunkId);
		EXPECT_EQ(readUInt32(entry), chunkId);
		EXPECT_EQ(readUInt32(entry + 8), chunk - movi);
		EXPECT_EQ(readUInt32(entry + 12), size);
		chunk += 8 + size;
	}
	EXPECT_EQ(chunk, index);
}

} // namespace image
