/**
 * @file
 */

#pragma once

#include "core/Function.h"
#include "core/collection/MRUBuffer.h"
#include "image/CaptureTool.h"
#include "scenegraph/SceneGraphNode.h"
#include "sceneui/SceneFog.h"
#include "sceneui/SceneThumbnails.h"
#include "sceneui/SceneTouch.h"
#include "sceneui/SceneUI.h"
#include "ui/IMGUIEx.h"
#include "ui/Panel.h"
#include "video/Camera.h"
#include "voxelrender/RawVolumeRenderer.h"
#include "voxelrender/RenderUtil.h"
#include "math/Mat4f.h"
#include "math/Vec3f.h"
#include "math/Vec2i.h"
#include "math/Vec2f.h"

namespace io {
class FileStream;
}

namespace voxedit {

class SceneManager;
typedef core::SharedPtr<SceneManager> SceneManagerPtr;

/**
 * @brief Viewport panel for the voxedit UI.
 *
 * @note There can be multiple viewport instances active at the same time. Keep that in mind when managing shared resources and state.
 */
class Viewport : public ui::Panel {
private:
	using Super = ui::Panel;

	const int _id;
	const core::String _uiId;
	const bool _detailedTitle;
	// was the view manipulator used to change the camera?
	bool _cameraManipulated = false;
	// is this viewport instance hovered at the moment?
	bool _hovered = false;
	// is this viewport instance visible at all?
	bool _visible = false;
	bool _viewportUIElementHovered = false;
	/**
	 * while we are still modifying the transform or shifting the volume we don't want to
	 * flood the memento states - thus we lock the memento handler and track this here.
	 * @sa lock()
	 * @sa unlock()
	 * @sa reset()
	 */
	bool _transformMementoLocked = false;
	math::Mat4f _transformLocalMatrix{1.0f};

	math::Axis _sliceAxis = math::Axis::Y;

	voxelrender::SceneCameraMode _camMode = voxelrender::SceneCameraMode::Free;
	image::CaptureTool _captureTool;
	bool _capturingSceneAudio = false;
	SceneManagerPtr _sceneMgr;
	core::MRUBuffer<color::RGBA, 10> _recentColors;
	color::RGBA _lastTrackedColor = {0, 0, 0, 0};

	/**
	 * @sa lock()
	 * @sa unlock()
	 */
	void reset();
	/**
	 * @param[in] keyFrameIdx Only given when we are modifying a transform in scene mode - in edit mode this
	 * should be @c InvalidKeyFrame
	 * @sa lock()
	 * @sa reset()
	 */
	void unlock(const scenegraph::SceneGraphNode &node, scenegraph::KeyFrameIndex keyFrameIdx = InvalidKeyFrame);
	/**
	 * @param[in] keyFrameIdx Only given when we are modifying a transform in scene mode - in edit mode this
	 * should be @c InvalidKeyFrame
	 * @sa unlock()
	 * @sa reset()
	 */
	void lock(const scenegraph::SceneGraphNode &node, scenegraph::KeyFrameIndex keyFrameIdx = InvalidKeyFrame);

	double _nowSeconds = 0.0;
	double _resizeRequestSeconds = 1.0;
	math::Vec2i _resizeRequestSize{0, 0};
	math::Vec2i _pos{0};
	math::Vec2f _canvasMin{0.0f};
	sceneui::GameCameraState _gameCameraState;
	sceneui::SceneTouch _gameTouch;
	sceneui::SceneThumbnails _thumbnails;
	sceneui::SceneFog _fog;
	math::Vec2f _canvasMax{0.0f};
	ImVec2 _sliceControlsMax{0.0f, 0.0f};
	math::Vec2i _size{0};

	struct Bounds {
		math::Vec3f mins{0};
		math::Vec3f maxs{0};
	};
	Bounds _boundsNode;
	Bounds _bounds;

	voxelrender::RenderContext _renderContext;
	voxelrender::RenderContext _modifierRenderContext;
	video::Camera _camera;

	core::VarPtr _showAxisVar;
	core::VarPtr _gizmoOperations;
	core::VarPtr _gizmoAllowAxisFlip;
	core::VarPtr _gizmoSnap;
	core::VarPtr _modelGizmo;
	core::VarPtr _viewDistance;
	core::VarPtr _viewMode;
	core::VarPtr _cursorDetails;
	core::VarPtr _pivotMode;
	core::VarPtr _hideInactive;
	core::VarPtr _sceneMode;
	core::VarPtr _gridSize;
	core::VarPtr _autoKeyFrame;
	core::VarPtr _localSpace;
	core::VarPtr _renderNormals;
	core::VarPtr _animationPlaying;
	scenegraph::FrameIndex _lastFrameIdx = InvalidFrame;
	int _lastActiveCameraNodeId = InvalidNodeId;
	core::VarPtr _clipping;
	core::VarPtr _brushGizmo;
	core::VarPtr _viewportHud;

	core::String _windowTitle;
	core::String _screenshotCommand;
	bool _cachedTitleSceneMode = false;
	voxelrender::SceneCameraMode _cachedTitleCamMode = voxelrender::SceneCameraMode::Max;

	bool wantGizmo() const;
	math::Mat4f gizmoMatrix(const scenegraph::SceneGraphNode &node, scenegraph::KeyFrameIndex &keyFrameIdx) const;
	void updateBounds(const scenegraph::SceneGraphNode &node);
	const float *gizmoBounds(const scenegraph::SceneGraphNode &node);
	bool gizmoManipulate(const video::Camera &camera, const float *boundsPtr, math::Mat4f &matrix, math::Mat4f &deltaMatrix,
						 uint32_t operation) const;
	uint32_t gizmoMode() const;
	uint32_t gizmoOperation(const scenegraph::SceneGraphNode &node) const;
	void renderToFrameBuffer();
	bool setupFrameBuffer(const math::Vec2i &frameBufferSize);
	void updateGizmoValues(const scenegraph::SceneGraphNode &node, scenegraph::KeyFrameIndex keyFrameIdx,
						   const math::Mat4f &matrix);
	/**
	 * See the return value documentation of @c renderGizmo()
	 * @sa renderGizmo()
	 */
	bool runGizmo(const video::Camera &camera);
	/**
	 * @brief Run the per-brush gizmo if the active brush provides one
	 * @return true if the brush gizmo was interacted with
	 */
	bool runBrushGizmo(const video::Camera &camera, float headerSize);
	void manipulatePivot(scenegraph::SceneGraphNode &node, const math::Mat4f &deltaMatrix);
	void manipulateNodeTransform(const scenegraph::SceneGraph &sceneGraph, scenegraph::SceneGraphNode &node,
								 scenegraph::KeyFrameIndex &keyFrameIdx, const math::Mat4f &worldMatrix);
	void manipulateNodeVolumeRegion(scenegraph::SceneGraphNode &node, const math::Mat4f &worldMatrix);
	void renderCameraManipulator(video::Camera &camera, float headerSize);
	/**
	 * @return @c true if the the gizmo was used in edit mode.
	 * @note This does not return @c true if the gizmo was used in scene mode. This is due to the fact that the edit
	 * mode volume trace has to be reset when we activate the gizmo. Otherwise you would span an aabb for the modifier
	 * to get executed in
	 */
	bool renderGizmo(video::Camera &camera, float headerSize, const ImVec2 &size);
	void updateViewportInput();
	void renderViewportImage(const math::Vec2i &contentSize);
	void renderSceneScriptHud() const;
	void dragAndDrop();
	void dragModel();
	void renderCursor();
	void renderCursorDetails() const;
	bool renderSlicer(const math::Vec2i &contentSize);
	enum class IKHandle { None, RollMin, RollMax, Radius, Center };
	IKHandle _ikHandle = IKHandle::None;
	size_t _ikCone = 0;
	core::UUID _ikJoint;
	bool _ikHover = false;
	ImVec2 _ikStart;
	float ikGuideRadius(const math::Vec3f &origin) const;
	void renderIKLimits(const scenegraph::SceneGraphNode &node);
	void renderIK();
	bool projectIK(const math::Vec3f &position, ImVec2 &point) const;
	bool showIKChain(const scenegraph::SceneGraphNode &tip, int mode) const;
	void renderViewport();
	void toggleVideoRecording();
	void menuBarPolygonModeOptions();
	void menuBarCaptureOptions();
	void menuBarScreenshotOptions(command::CommandExecutionListener *listener);
	void menuBarView(command::CommandExecutionListener *listener);
	void menuBarRenderModeToggle();
	void menuBarMementoOptions(command::CommandExecutionListener *listener);
	void menuBarRecentColors();
	void renderMenuBar(command::CommandExecutionListener *listener);
	void resize(const math::Vec2i &contentSize);
	void resizeCamera(const math::Vec2i &contentSize);
	void delayResize(const math::Vec2i &contentSize);
	math::Vec2f dpiScale() const;
	image::ImagePtr renderToImage(const char *imageName);
	void setRenderMode(voxelrender::RenderMode renderMode);

public:
	Viewport(ui::IMGUIApp *app, const SceneManagerPtr &sceneMgr, int id, voxelrender::RenderMode renderMode,
			 bool detailedTitle = true);
	~Viewport();

	static core::String viewportId(int id, bool printable = false);

	void stopVideoRecording();

	void toggleScene();
	bool isSceneMode() const;
	bool isGameMode() const;
	bool isFixedCamera() const;

	video::Camera &camera();
	const video::Camera &camera() const;

	bool isHovered() const;
	bool containsCanvas(const char *windowName, const math::Vec2f &position) const;
	math::Vec2f canvasPosition(const math::Vec2f &position) const;
	bool canvasRay(const math::Vec2f &position, math::Ray &ray) const;
	bool handleGameTouch(const SDL_TouchFingerEvent &event);
	void cancelGameTouch() { _gameTouch.cancel(); }
	void updateCanvasInput(const math::Vec2f &position);
	bool isVisible() const;
	void renderHud();
	void setEnableBloom(bool enable);
	/**
	 * Update the ui
	 */
	void update(double nowSeconds, command::CommandExecutionListener *listener);
	bool init();
	bool initFrameBuffers();
	bool initGame();
	bool updateGame(double nowSeconds, sceneui::SceneNetworkMenu &networkMenu, const core::Function<bool()> &menuBar);
	void shutdown();

	int id() const;
	const math::Vec2i &pos() const;
	const math::Vec2i &size() const;

	void resetCamera();
	void setCamMode(voxelrender::SceneCameraMode mode);
	bool saveImage(const char *filename);
#ifdef IMGUI_ENABLE_TEST_ENGINE
	void registerUITests(ImGuiTestEngine *engine, const char *id) override;
#endif
};

inline const video::Camera &Viewport::camera() const {
	return _camera;
}

inline video::Camera &Viewport::camera() {
	return _camera;
}

inline int Viewport::id() const {
	return _id;
}

inline bool Viewport::isHovered() const {
	return _hovered && !_cameraManipulated && !_viewportUIElementHovered;
}

inline void Viewport::setEnableBloom(bool enable) {
	_renderContext.enableBloom = enable;
}

inline bool Viewport::isVisible() const {
	return _visible;
}

inline math::Vec2f Viewport::canvasPosition(const math::Vec2f &position) const {
	return position - _canvasMin;
}

inline const math::Vec2i &Viewport::pos() const {
	return _pos;
}

inline const math::Vec2i &Viewport::size() const {
	return _size;
}

} // namespace voxedit
