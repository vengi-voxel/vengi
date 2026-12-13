/**
 * @file
 */

#pragma once

#include "core/SharedPtr.h"
#include "math/Vec3f.h"
#include "ui/Panel.h"
#include "video/Camera.h"
#include "voxelrender/BuildView.h"
#include "voxelrender/BuildViewRenderer.h"
#include "voxelrender/RenderContext.h"

namespace ui {
class IMGUIApp;
}

namespace voxedit {

class SceneManager;
typedef core::SharedPtr<SceneManager> SceneManagerPtr;

/**
 * Brick-by-brick Build view: extracts scene voxels as instanced cubes and
 * plays the drop / bounce assembly animation.
 */
class BuildPanel : public ui::Panel {
private:
	using Super = ui::Panel;
	SceneManagerPtr _sceneMgr;
	voxelrender::BuildViewRenderer _renderer;
	voxelrender::RenderContext _context;
	video::Camera _camera;
	math::Vec3f _target{0.0f, 0.0f, 0.0f};
	float _yaw = 0.65f;
	float _pitch = 0.4f;
	float _distance = 80.0f;
	float _seconds = voxelrender::buildview::DefaultSeconds;
	float _bounce = voxelrender::buildview::DefaultBounce;
	voxelrender::buildview::BuildMode _mode = voxelrender::buildview::DefaultMode;
	float _progress = 0.0f;
	double _lastFrame = 0.0;
	uint64_t _sceneStamp = 0;
	scenegraph::FrameIndex _requestedFrame = -1;
	bool _extracting = false;
	bool _retryBuild = false;
	bool _playing = true;
	bool _loop = true;
	bool _hovered = false;
	bool _draggingCamera = false;
	bool _cameraInitialized = false;
	bool _initialized = false;

	uint64_t sceneContentStamp() const;
	void updatePreview();
	void resetCameraToBounds();
	void updatePlayback(double nowSeconds);
	void exportVideo();
	void renderMenuBar();
	void renderCanvas();
	void updateCameraInput();

public:
	BuildPanel(ui::IMGUIApp *app, const SceneManagerPtr &sceneMgr);
	bool init();
	void shutdown();
	void update(const char *id);
	bool isHovered() const {
		return _hovered;
	}
	video::Camera &camera() {
		return _camera;
	}
	const video::Camera &camera() const {
		return _camera;
	}
#ifdef IMGUI_ENABLE_TEST_ENGINE
	void registerUITests(ImGuiTestEngine *engine, const char *id) override;
#endif
};

} // namespace voxedit
