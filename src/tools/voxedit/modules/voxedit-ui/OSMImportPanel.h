/**
 * @file
 */

#pragma once

#include "core/SharedPtr.h"
#include "core/concurrent/Future.h"
#include "image/Image.h"
#include "ui/Panel.h"
#include "video/Texture.h"
#include "gis/OSMDataLoader.h"
#include "voxelformat/private/mesh/gis/OSMFormat.h"

namespace voxedit {

class SceneManager;

class OSMImportPanel : public ui::Panel {
private:
	struct PreviewResult {
		voxelformat::OSMFormat::Preview map;
		core::String json;
	};

	core::SharedPtr<SceneManager> _sceneMgr;
	gis::OSMDataLoader::Options _options;
	core::Future<PreviewResult> _previewFuture;
	PreviewResult _preview;
	image::ImagePtr _earthMap;
	video::TexturePtr _globeTexture;
	float _globeLatitude = 25.0f;
	float _globeLongitude = 0.0f;
	bool _globeDirty = true;
	bool _globeDragged = false;
	const char *_message = nullptr;
	bool _open = false;
	bool _focus = false;

	void requestPreview(const core::String &endpoint);
	void requestImport();
	void drawMap() const;
	bool drawGlobe();
	void updateGlobeTexture();

public:
	OSMImportPanel(ui::IMGUIApp *app, const core::SharedPtr<SceneManager> &sceneMgr);
	void open();
	void shutdown();
	void update();
};

} // namespace voxedit
