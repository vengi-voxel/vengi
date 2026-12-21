#include "VoxEdit.h"
#include "core/Log.h"
#include "core/StringUtil.h"
#include "voxedit-util/SceneRenderer.h"
#include "voxedit-util/modifier/ModifierRenderer.h"
#include <SDL3/SDL_hints.h>

class VoxEditTest : public VoxEdit, private Log::ILogListener {
private:
	using Super = VoxEdit;

	void onLog(Log::Level level, const char *message) override {
		if (_exitCode == 0 && level == Log::Level::Error && core::string::startsWith(message, "Vulkan [Validation]")) {
			_exitCode = 1;
		}
	}

	app::AppState onCleanup() override {
		Log::registerLogListener(this);
		const app::AppState state = Super::onCleanup();
		Log::unregisterLogListener(this);
		return state;
	}

public:
	VoxEditTest(const io::FilesystemPtr &filesystem, const core::TimeProviderPtr &timeProvider,
				const voxedit::SceneManagerPtr &sceneMgr, const voxelcollection::CollectionManagerPtr &collectionMgr,
				const video::TexturePoolPtr &texturePool, const voxedit::SceneRendererPtr &sceneRenderer)
		: VoxEdit(filesystem, timeProvider, sceneMgr, collectionMgr, texturePool, sceneRenderer) {
		_showWindow = false;
		// Keep framebuffer memory bounded for software-GL CI runners (default is fullscreen).
		_fullScreenApplication = false;
		_windowWidth = 1600;
		_windowHeight = 900;
		_wantCrashLogs = false;
		_persistUISettings = false;
	}

	bool allowedToQuit() override {
		return true;
	}
};

#include "core/sdl/SDLConsoleMain.h"

int main(int argc, char *argv[]) {
	SDL_SetHintWithPriority(SDL_HINT_AUDIO_DRIVER, "dummy", SDL_HINT_OVERRIDE);
	const io::FilesystemPtr &filesystem = core::make_shared<io::Filesystem>();
	const core::TimeProviderPtr &timeProvider = core::make_shared<core::TimeProvider>();
	const voxedit::SceneRendererPtr &sceneRenderer = core::make_shared<voxedit::SceneRenderer>(timeProvider);
	const voxedit::ModifierRendererPtr &modifierRenderer = core::make_shared<voxedit::ModifierRenderer>(timeProvider);
	const video::TexturePoolPtr &texturePool = core::make_shared<video::TexturePool>();
	const voxedit::SceneManagerPtr &sceneMgr = core::make_shared<voxedit::SceneManager>(
		timeProvider, filesystem, sceneRenderer, modifierRenderer);
	const voxelcollection::CollectionManagerPtr &collectionMgr =
		core::make_shared<voxelcollection::CollectionManager>(filesystem, texturePool);
	VoxEditTest app(filesystem, timeProvider, sceneMgr, collectionMgr, texturePool, sceneRenderer);
	return app.startMainLoop(argc, argv);
}
