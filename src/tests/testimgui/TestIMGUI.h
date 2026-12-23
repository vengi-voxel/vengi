/**
 * @file
 */

#pragma once

#include "core/String.h"
#include "sceneruntime/SceneRuntime.h"
#include "sceneui/SceneThumbnails.h"
#include "sceneui/SceneAIView.h"
#include "testcore/TestApp.h"
#include "math/Vec4f.h"
#include "math/Vec3f.h"

/**
 * @brief Renders a Dear ImGui style preview plus optional demo windows
 */
class TestIMGUI : public TestApp {
private:
	using Super = TestApp;
	scenegraph::SceneGraph _scene;
	scenegraph::SceneRuntime _runtime;
	sceneui::SceneThumbnails _thumbnails;
	sceneui::SceneAIView _aiView;
	bool _showTestWindow = false;
	bool _showMetricsWindow = false;
	bool _showImPlotWindow = false;

	bool _checkbox = true;
	bool _checkboxDisabled = false;
	int _radio = 1;
	int _combo = 1;
	int _listbox = 0;
	float _slider = 0.45f;
	int _sliderInt = 4;
	core::String _input = "Voxel layer";
	math::Vec3f _position{1.0f, 2.0f, 3.0f};
	math::Vec4f _color{0.26f, 0.59f, 0.98f, 1.0f};
	float _progress = 0.62f;

	void doRender() override;
	void renderStylePreview();

public:
	TestIMGUI(const io::FilesystemPtr &filesystem, const core::TimeProviderPtr &timeProvider);

	app::AppState onConstruct() override;
	app::AppState onInit() override;
	app::AppState onCleanup() override;
	void onRenderUI() override;
};
