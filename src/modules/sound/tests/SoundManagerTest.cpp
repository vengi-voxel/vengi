#include "app/tests/AbstractTest.h"
#include "core/collection/Buffer.h"
#include "io/Filesystem.h"
#include "sound/SoundManager.h"
#include <SDL3/SDL_hints.h>

namespace sound {

class SoundManagerTest : public app::AbstractTest {};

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
		manager.stopSound(handle);
		EXPECT_TRUE(manager.playSound(handle));
		manager.freeSound(handle);
	}
	EXPECT_EQ(nullptr, manager.loadSound("OggS", 4));
}

} // namespace sound
