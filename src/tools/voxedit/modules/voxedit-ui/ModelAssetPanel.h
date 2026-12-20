/**
 * @file
 */

#pragma once

#include "command/CommandHandler.h"
#include "io/FormatDescription.h"
#include "ui/Panel.h"
#include "video/TexturePool.h"
#include "voxedit-util/SceneManager.h"
#include "voxelcollection/CollectionManager.h"
#include "voxelui/ScenePreview.h"

namespace voxedit {

// Each host owns its navigation state. The catalog and textures are shared.
struct ModelBrowserState {
	enum class Tab { Local, Online, Images };
	Tab tab = Tab::Local;
	bool online() const {
		return tab == Tab::Online;
	}
	bool images() const {
		return tab == Tab::Images;
	}
	bool list = false;
	enum LocalSource { AllLocal, MyFolder, Downloaded, Templates };
	int localSource = AllLocal;
	bool showsFolders() const {
		return images() || (tab == Tab::Local && (localSource == AllLocal || localSource == MyFolder));
	}
	core::String baseDir;
	core::String subdir;
	voxelcollection::VoxelCollection contents;
	core::String collection;
	core::String query;
	core::String license;
	int format = 0;
	int matches = 0;
	voxelcollection::VoxelFile selected;
	core::String error;

	bool hasSelection() const {
		return !selected.name.empty();
	}
	void clearSelection() {
		selected = {};
		error.clear();
	}
};

class ModelAssetPanel : public ui::Panel {
private:
	using Super = ui::Panel;
	using File = voxelcollection::VoxelFile;
	SceneManagerPtr _sceneMgr;
	voxelcollection::CollectionManagerPtr _collectionMgr;
	video::TexturePoolPtr _texturePool;
	voxelcollection::VoxelFiles _templates;
	core::DynamicArray<io::FormatDescription> _formats;
	voxelui::ScenePreview _dragModel;
	core::String _imageDir;
	image::ImagePtr _dragImage;
	ModelBrowserState _state;
#ifdef IMGUI_ENABLE_TEST_ENGINE
	void registerImageUITests(ImGuiTestEngine *engine, const char *id);
#endif

	void openFolder(ModelBrowserState &state, const core::String &relativeDir);
	void filters(ModelBrowserState &state);
	void contextMenu(const File &file);
	void dragAndDrop(const File &file);
	void card(ModelBrowserState &state, const File &file, float width, float height, bool dock);
	void results(ModelBrowserState &state, bool dock);
	bool activate(const File &file, bool dock);
	video::TexturePtr thumbnail(const File &file);

public:
	ModelAssetPanel(ui::IMGUIApp *app, const SceneManagerPtr &sceneMgr,
					const voxelcollection::CollectionManagerPtr &collectionMgr,
					const video::TexturePoolPtr &texturePool, const io::FilesystemPtr &filesystem);
	bool init();
	void update(const char *id, command::CommandExecutionListener &listener);
	void shutdown();

	void browser(ModelBrowserState &state, float reservedHeight, bool dock);
	bool action(ModelBrowserState &state, bool dock);
#ifdef IMGUI_ENABLE_TEST_ENGINE
	void registerUITests(ImGuiTestEngine *engine, const char *id) override;
#endif
};

} // namespace voxedit
