/**
 * @file
 */

#pragma once

#include "core/Var.h"
#include "core/collection/DynamicArray.h"
#include "io/FormatDescription.h"
#include "sceneruntime/SceneScriptInput.h"
#include "ui/IMGUIApp.h"
#include "video/TexturePool.h"
#include "video/TouchGesture.h"
#include "voxedit-util/ISceneRenderer.h"
#include "voxedit-util/SceneManager.h"
#include "voxedit-util/ScenePaletteCache.h"
#include "voxedit-util/modifier/ModifierType.h"
#include "voxelcollection/CollectionManager.h"
#include "voxelui/ScenePreview.h"
#include "voxelui/ScriptApi.h"
#include <SDL3/SDL_events.h>

namespace voxedit {
class MainWindow;
class Viewport;
class SceneManager;
typedef core::SharedPtr<SceneManager> SceneManagerPtr;
} // namespace voxedit

/**
 * @brief This is a voxel editor that can import and export multiple mesh/voxel formats.
 *
 * @ingroup Tools
 */
class VoxEdit : public ui::IMGUIApp {
private:
	using Super = ui::IMGUIApp;
	scenegraph::SceneScriptInput &sceneScriptInput() {
		return _sceneMgr->sceneRuntime().input();
	}
	bool _playRequested = false;
	bool _stopPlayRequested = false;
	bool _launchGame = false;
	bool _launchPending = false;
	bool _showConsoleBeforePlay = false;
	bool _showTestEngineBeforePlay = false;
	bool startGameView(bool approveScript);
	int _sceneScriptViewportId = -1;
	const voxedit::Viewport *sceneScriptViewport() const;
	void collectSceneScriptMouse(const voxedit::Viewport &viewport);

protected:
	voxedit::MainWindow *_mainWindow = nullptr;
	core::DynamicArray<io::FormatDescription> _paletteFormats;
	voxedit::SceneManagerPtr _sceneMgr;
	voxedit::SceneRendererPtr _sceneRenderer;
	voxelcollection::CollectionManagerPtr _collectionMgr;
	video::TexturePoolPtr _texturePool;
	voxedit::ScenePaletteCache _paletteCache;
	voxelui::ScenePreview _fileDialogPreview;
	voxelui::ScriptApi _scriptApi;
	core::VarPtr _penPressureAffectsRadius;
	core::VarPtr _penRadiusMin;
	core::VarPtr _penRadiusMax;
	core::VarPtr _penEraserSwitchesMode;
	core::VarPtr _emulatePen;
	core::VarPtr _touchDraw;
	bool _penEraserActive = false;
	bool _emulatedPenDown = false;
	bool _emulatedPenMoved = false;
	int _emulatedPenTravel = 0;
	ModifierType _penPrevModifierType = ModifierType::Place;
	core::String _penBrushId;
	uint32_t _penId = 0;
	uint32_t _pressurePen = 0;
	float _penPressure = 1.0f;
	SDL_WindowID _penWindow = 0;
	voxedit::Viewport *_penViewport = nullptr;
	int32_t _penKey = 0;
	uint64_t _penEditId = 0;

	struct TouchContact {
		SDL_FingerID id;
		math::Vec2f position;
	};
	core::DynamicArray<TouchContact> _touchContacts;
	SDL_WindowID _touchWindow = 0;
	SDL_TouchID _touchDevice = 0;
	voxedit::Viewport *_touchViewport = nullptr;
	math::Vec2f _touchOrigin{0.0f};
	video::TouchGesture _touchGesture;
	math::Vec2f _touchPanRemainder{0.0f};
	int32_t _touchKey = 0;
	bool _touchMultiple = false;
	uint64_t _touchEditId = 0;
	ImGuiMouseSource _slicePointerSource = ImGuiMouseSource_Mouse;
	uint64_t _sliceEditId = 0;

	bool handleSDLEvent(SDL_Event &event) override;
	void handleTouch(const SDL_TouchFingerEvent &event);
	void setTouchKey(int32_t key);
	void cancelTouch();
	void applyTouchGesture();
	void updateSlicePointer();
	void releaseSlicePointer(bool canceled);
	void cancelPointerEdit(uint64_t editId);
	void beginPenBrush(bool eraser);
	void applyPenPressure(float pressure);
	void endPenBrush();
	void endPen(const math::Vec2f &position, bool canceled);
	int viewportBindingContext(const voxedit::Viewport &viewport) const;

	// 0 is the default binding
	enum KeyBindings {
		Magicavoxel = 0,
		Blender = 1,
		Vengi = 2,
		Qubicle = 3,
		Goxel = 4,
		_3dsMax = 5,
		Max
	};

	void loadKeymap(int keymap) override;
	void validateKeyBindings() override;
	void importPalette(const core::String &file);
	void saveProjectAs();
	bool emulatePenActive(int32_t mouseId) const;
	static float emulatedPenPressure(int relX, int relY);
	void endEmulatedPen();

protected:
	void printUsageHeader() const override;

public:
	VoxEdit(const io::FilesystemPtr &filesystem, const core::TimeProviderPtr &timeProvider,
			const voxedit::SceneManagerPtr &sceneMgr, const voxelcollection::CollectionManagerPtr &collectionMgr,
			const video::TexturePoolPtr &texturePool, const voxedit::SceneRendererPtr &sceneRenderer);

	void onRenderUI() override;
	bool onMouseWheel(void *windowHandle, float x, float y, int32_t mouseId) override;
	void onMouseButtonPress(void *windowHandle, int32_t x, int32_t y, uint8_t button, uint8_t clicks, int32_t mouseId) override;
	void onMouseButtonRelease(void *windowHandle, int32_t x, int32_t y, uint8_t button, int32_t mouseId) override;
	void onMouseMotion(void *windowHandle, int32_t x, int32_t y, int32_t relX, int32_t relY, int32_t mouseId) override;

	void onDropFile(void *windowHandle, const core::String &file) override;
	void onDropText(void *windowHandle, const core::String& text) override;
	void onPenAxis(void *windowHandle, uint32_t pen, float x, float y, video::PenAxis axis, float value) override;
	void onPenDown(void *windowHandle, uint32_t pen, float x, float y, bool eraser) override;
	void onPenUp(void *windowHandle, uint32_t pen, float x, float y, bool eraser) override;
	void onPenMotion(void *windowHandle, uint32_t pen, float x, float y) override;
	void onPenProximityOut(void *windowHandle, uint32_t pen) override;
	void onPenButtonDown(void *windowHandle, uint32_t pen, float x, float y, uint8_t button) override;
	void onPenButtonUp(void *windowHandle, uint32_t pen, float x, float y, uint8_t button) override;
	bool allowedToQuit() override;

	app::AppState onConstruct() override;
	app::AppState onInit() override;
	bool recoverDevice() override;
	app::AppState onCleanup() override;
	app::AppState onRunning() override;

	void toggleScene();
};
