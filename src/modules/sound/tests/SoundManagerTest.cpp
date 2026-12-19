#include "app/tests/AbstractTest.h"
#include "core/collection/Buffer.h"
#include "io/Filesystem.h"
#include "sound/SoundManager.h"
#include <SDL3/SDL_hints.h>

namespace sound {

class SoundManagerTest : public app::AbstractTest {};

TEST_F(SoundManagerTest, testStereoWaveform) {
	const uint8_t wav[] = {
		'R', 'I', 'F', 'F', 44, 0, 0, 0, 'W', 'A', 'V', 'E',
		'f', 'm', 't', ' ', 16, 0, 0, 0, 1, 0, 2, 0, 64, 31, 0, 0, 0, 125, 0, 0, 4, 0, 16, 0,
		'd', 'a', 't', 'a', 8, 0, 0, 0, 0, 64, 0, 192, 0, 224, 0, 32
	};
	Waveform waveform;
	ASSERT_TRUE(buildWaveform(wav, sizeof(wav), waveform));
	EXPECT_EQ(2, waveform.channelCount);
	EXPECT_EQ(8000, waveform.sampleRate);
	EXPECT_DOUBLE_EQ(2.0 / 8000.0, waveform.duration);
	ASSERT_EQ(2u, waveform.channels[0].size());
	ASSERT_EQ(2u, waveform.channels[1].size());
	EXPECT_FLOAT_EQ(0.5f, waveform.channels[0][0].maximum);
	EXPECT_FLOAT_EQ(-0.25f, waveform.channels[0][1].minimum);
	EXPECT_FLOAT_EQ(-0.5f, waveform.channels[1][0].minimum);
	EXPECT_FLOAT_EQ(0.25f, waveform.channels[1][1].maximum);

	EXPECT_FALSE(buildWaveform("OggS", 4, waveform));
	EXPECT_EQ(0, waveform.channelCount);
	EXPECT_TRUE(waveform.channels[0].empty());
	EXPECT_TRUE(waveform.channels[1].empty());
}

TEST_F(SoundManagerTest, testVorbisWaveform) {
	const io::FilePtr file = _testApp->filesystem()->open("sound-tone.ogg");
	const long length = file->length();
	ASSERT_GT(length, 0);
	core::Buffer<uint8_t> bytes((size_t)length);
	ASSERT_EQ(length, file->read(bytes.data(), (int)length));
	Waveform waveform;
	ASSERT_TRUE(buildWaveform(bytes.data(), bytes.size(), waveform));
	EXPECT_EQ(1, waveform.channelCount);
	EXPECT_EQ(8000, waveform.sampleRate);
	EXPECT_DOUBLE_EQ(0.1, waveform.duration);
	EXPECT_EQ(512u, waveform.channels[0].size());
	EXPECT_TRUE(waveform.channels[1].empty());
}

TEST_F(SoundManagerTest, testEmbeddedPlayback) {
	SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy");
	SoundManager manager;
	manager.construct();
	ASSERT_TRUE(manager.init());
	for (const char *name : {"chat-ping.wav", "sound-tone.ogg"}) {
		SCOPED_TRACE(name);
		const io::FilePtr file = _testApp->filesystem()->open(name);
		const long length = file->length();
		ASSERT_GT(length, 0);
		core::Buffer<uint8_t> bytes((size_t)length);
		ASSERT_EQ(length, file->read(bytes.data(), (int)length));
		SoundHandle handle = manager.loadSound(bytes.data(), bytes.size());
		ASSERT_NE(nullptr, handle);
		EXPECT_TRUE(manager.playSound(handle, 0.5f, 1.25f, true));
		ASSERT_TRUE(manager.setSoundParameters(handle, 0.25f, 0.125f));
		EXPECT_FALSE(manager.seekSound(handle, -0.5f));
		EXPECT_FALSE(manager.seekSound(handle, 1.0f));
		ASSERT_TRUE(manager.seekSound(handle, 0.5f));
		EXPECT_NEAR(0.5f, manager.playbackPosition(handle), 0.1f);
		EXPECT_TRUE(manager.isSoundPlaying(handle));
		manager.stopSound(handle);
		EXPECT_TRUE(manager.playSound(handle));
		manager.freeSound(handle);
	}
	EXPECT_EQ(nullptr, manager.loadSound("OggS", 4));
}

TEST_F(SoundManagerTest, testExclusiveChannels) {
	SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy");
	SoundManager manager;
	manager.construct();
	ASSERT_TRUE(manager.init());
	SoundHandle first = manager.loadSound("chat-ping.wav");
	SoundHandle second = manager.loadSound("chat-ping.wav");
	ASSERT_NE(nullptr, first);
	ASSERT_NE(nullptr, second);
	ASSERT_TRUE(manager.playSound(first, 1.0f, 1.0f, true, "engine"));
	EXPECT_TRUE(manager.isChannelPlaying("engine"));
	EXPECT_FALSE(manager.playSound(second, 1.0f, 1.0f, false, "engine"));
	EXPECT_FALSE(manager.isSoundPlaying(second));
	EXPECT_TRUE(manager.playSound(second, 1.0f, 1.0f, true, "birds"));
	manager.stopSound(first);
	EXPECT_FALSE(manager.isChannelPlaying("engine"));
	EXPECT_TRUE(manager.playSound(second, 1.0f, 1.0f, true, "engine"));
	EXPECT_FALSE(manager.isChannelPlaying("birds"));
	manager.freeSound(second);
	EXPECT_FALSE(manager.isChannelPlaying("engine"));
	EXPECT_TRUE(manager.playSound(first, 1.0f, 1.0f, true));
	EXPECT_FALSE(manager.isChannelPlaying(""));
}

TEST_F(SoundManagerTest, testCaptureSceneAudio) {
	SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy");
	SoundManager manager;
	manager.construct();
	ASSERT_TRUE(manager.init());
	const io::FilePtr file = _testApp->filesystem()->open("sound-tone.ogg");
	const long length = file->length();
	ASSERT_GT(length, 0);
	core::Buffer<uint8_t> bytes((size_t)length);
	ASSERT_EQ(length, file->read(bytes.data(), (int)length));
	SoundHandle otherSound = manager.loadSound(bytes.data(), bytes.size());
	ASSERT_NE(otherSound, nullptr);
	ASSERT_TRUE(manager.playSound(otherSound, 1.0f, 1.0f, true));
	ASSERT_TRUE(manager.startSceneCapture());
	EXPECT_FALSE(manager.startSceneCapture());

	uint8_t pcm[4096];
	const auto read = [&]() {
		int size = 0;
		for (int i = 0; i < 100 && size == 0; ++i) {
			_testApp->wait(10);
			size = manager.readSceneCapture(pcm, sizeof(pcm));
		}
		return size;
	};
	int size = read();
	ASSERT_GT(size, 0);
	for (int i = 0; i < size; ++i) {
		ASSERT_EQ(pcm[i], 0);
	}

	SoundHandle sceneSound = manager.loadSound(bytes.data(), bytes.size(), true);
	ASSERT_NE(sceneSound, nullptr);
	ASSERT_TRUE(manager.playSound(sceneSound, 0.5f, 1.25f, true));
	bool heardScene = false;
	for (int i = 0; i < 100 && !heardScene; ++i) {
		size = read();
		ASSERT_GT(size, 0);
		for (int j = 0; j < size; ++j) {
			heardScene |= pcm[j] != 0;
		}
	}
	EXPECT_TRUE(heardScene);
	manager.stopSceneCapture();
	EXPECT_EQ(manager.readSceneCapture(pcm, sizeof(pcm)), 0);
}

} // namespace sound
