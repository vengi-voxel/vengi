#include "VoxEdit.h"
#include "voxedit-util/SceneRenderer.h"
#include "voxedit-util/modifier/ModifierRenderer.h"

#undef SDL_MAIN_HANDLED
#include <SDL3/SDL_main.h>

int main(int argc, char *argv[]) {
	const io::FilesystemPtr &filesystem = core::make_shared<io::Filesystem>();
	const core::TimeProviderPtr &timeProvider = core::make_shared<core::TimeProvider>();
	const voxedit::SceneRendererPtr &sceneRenderer = core::make_shared<voxedit::SceneRenderer>(timeProvider);
	const voxedit::ModifierRendererPtr &modifierRenderer = core::make_shared<voxedit::ModifierRenderer>(timeProvider);
	const video::TexturePoolPtr &texturePool = core::make_shared<video::TexturePool>();
	const voxedit::SceneManagerPtr &sceneMgr = core::make_shared<voxedit::SceneManager>(
		timeProvider, filesystem, sceneRenderer, modifierRenderer);
	const voxelcollection::CollectionManagerPtr &collectionMgr =
		core::make_shared<voxelcollection::CollectionManager>(filesystem, texturePool);
	// Thread stack sizes vary by platform. Keep the editor instance on the heap.
	const core::SharedPtr<VoxEdit> app =
		core::make_shared<VoxEdit>(filesystem, timeProvider, sceneMgr, collectionMgr, texturePool, sceneRenderer);
	return app->startMainLoop(argc, argv);
}
