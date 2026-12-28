/**
 * @file
 */
#include "TestIMGUI.h"
#include "core/ConfigVar.h"
#include "core/Log.h"
#include "core/StringUtil.h"
#include "core/Var.h"
#include "image/Image.h"
#include "io/BufferedReadWriteStream.h"
#include "io/Filesystem.h"
#include "scenegraph/SceneGraphNodeData.h"
#include "sceneui/SceneUI.h"
#include "sceneruntime/SceneScriptUI.h"
#include "palette/Palette.h"
#include "testcore/TestAppMain.h"
#include "ui/dearimgui/imgui_internal.h"
#include "ui/IMGUIEx.h"
#include "ui/IMGUIStyle.h"
#include "ui/IconsLucide.h"
#include "engine-config.h"
#ifdef USE_IMPLOT_DEMO
#include "ui/dearimgui/implot.h"
#endif
#include "video/Camera.h"
#include "video/Renderer.h"
#include "voxel/RawVolume.h"
#include "voxel/Voxel.h"

TestIMGUI::TestIMGUI(const io::FilesystemPtr &filesystem, const core::TimeProviderPtr &timeProvider)
	: Super(filesystem, timeProvider) {
	init(ORGANISATION, "testimgui");
	setRenderAxis(false);
	setCameraMotion(false);
	_fullScreenApplication = false;
	_windowWidth = 1280;
	_windowHeight = 800;
}

app::AppState TestIMGUI::onConstruct() {
	const app::AppState state = Super::onConstruct();
	registerArg("--ai-view").setDescription("Preview the behaviour tree inspector").addFlag(ARGUMENT_FLAG_BOOL);
	registerArg("--scene-ui").setDescription("Preview styled Lua scene widgets").addFlag(ARGUMENT_FLAG_BOOL);
	// Keep widgets in the main framebuffer so --screenshot captures the UI.
	core::Var::getVar(cfg::UIMultiMonitor)->setVal("false");
	return state;
}

void TestIMGUI::renderStylePreview() {
	const ImVec2 display = ImGui::GetIO().DisplaySize;
	ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowSize(ImVec2(display.x - 24.0f, display.y - 24.0f), ImGuiCond_FirstUseEver);
	if (!ImGui::Begin("Style Preview", nullptr, ImGuiWindowFlags_MenuBar)) {
		ImGui::End();
		return;
	}

	if (ImGui::BeginMenuBar()) {
		if (ImGui::BeginMenu("File")) {
			ImGui::MenuItem("New");
			ImGui::MenuItem("Open");
			ImGui::Separator();
			if (ImGui::MenuItem("Quit")) {
				requestQuit();
			}
			ImGui::EndMenu();
		}
		if (ImGui::BeginMenu("View")) {
			ImGui::MenuItem("Demo Window", nullptr, &_showTestWindow);
			ImGui::MenuItem("Metrics", nullptr, &_showMetricsWindow);
			ImGui::EndMenu();
		}
		ImGui::EndMenuBar();
	}

	ImGui::Headline("Widget spacing");
	ImGui::TextWrappedUnformatted("Typical vengi widgets used to judge padding, item spacing and color themes.");
	const core::VarPtr &uiStyleVar = core::getVar(cfg::UIStyle);
	const int currentStyle = uiStyleVar->intVal();
	if (ImGui::BeginCombo("Color theme", ImGui::GetStyleName(currentStyle))) {
		for (int i = 0; i < ImGui::MaxStyles; ++i) {
			const bool isSelected = i == currentStyle;
			if (ImGui::Selectable(ImGui::GetStyleName(i), isSelected)) {
				uiStyleVar->setVal(i);
			}
			if (isSelected) {
				ImGui::SetItemDefaultFocus();
			}
		}
		ImGui::EndCombo();
	}
	ImGui::Separator();

	if (ImGui::BeginTable("##stylepreview_cols", 2, ImGuiTableFlags_SizingStretchSame | ImGuiTableFlags_BordersInnerV)) {
		ImGui::TableNextColumn();

		ImGui::TextUnformatted("Buttons");
		ImGui::Button("Apply");
		ImGui::SameLine();
		ImGui::Button("Reset");
		ImGui::SameLine();
		ImGui::DisabledButton("Disabled", true);
		ImGui::IconButton(ICON_LC_PLUS, "Add");
		ImGui::SameLine();
		ImGui::IconButton(ICON_LC_TRASH, "Delete");
		ImGui::SameLine();
		ImGui::ToggleButton("Toggle", _checkbox);

		ImGui::Separator();
		ImGui::Checkbox("Grid visible", &_checkbox);
		ImGui::SameLine();
		ImGui::BeginDisabled();
		ImGui::Checkbox("Locked", &_checkboxDisabled);
		ImGui::EndDisabled();
		ImGui::RadioButton("Brush", &_radio, 0);
		ImGui::SameLine();
		ImGui::RadioButton("Select", &_radio, 1);
		ImGui::SameLine();
		ImGui::RadioButton("Erase", &_radio, 2);

		ImGui::Separator();
		ImGui::SliderFloat("Intensity", &_slider, 0.0f, 1.0f, "%.2f");
		ImGui::SliderInt("Size", &_sliderInt, 1, 16);
		ImGui::ProgressBar(_progress, ImVec2(-1.0f, 0.0f));

		ImGui::TableNextColumn();

		ImGui::InputText("Name", &_input);
		const char *brushItems[] = {"Box", "Sphere", "Plane", "Path"};
		ImGui::Combo("Brush type", &_combo, brushItems, IM_ARRAYSIZE(brushItems));
		ImGui::InputXYZ("Position", _position);
		ImGui::ColorEdit4("Accent", &_color.x, ImGuiColorEditFlags_NoInputs);
		ImGui::SetNextItemWidth(-1.0f);
		ImGui::InputTextMultiline("##notes", &_input, ImVec2(-1.0f, ImGui::GetTextLineHeight() * 4.0f));

		if (ImGui::CollapsingHeader("Advanced", ImGuiTreeNodeFlags_DefaultOpen)) {
			ImGui::BulletText("Window, frame and item padding");
			ImGui::BulletText("Table cell padding");
			ImGui::BulletText("Tree indent spacing");
		}

		ImGui::EndTable();
	}

	if (ImGui::BeginTabBar("##stylepreview_tabs")) {
		if (ImGui::BeginTabItem("Table")) {
			if (ImGui::BeginTable("##stylepreview_table", 3,
								  ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
				ImGui::TableSetupColumn("Layer");
				ImGui::TableSetupColumn("Voxels");
				ImGui::TableSetupColumn("Visible");
				ImGui::TableHeadersRow();
				for (int i = 0; i < 4; ++i) {
					ImGui::TableNextRow();
					ImGui::TableNextColumn();
					ImGui::Text("Layer %d", i + 1);
					ImGui::TableNextColumn();
					ImGui::Text("%d", (i + 1) * 128);
					ImGui::TableNextColumn();
					ImGui::Checkbox(("##vis" + core::string::toString(i)).c_str(), &_checkbox);
				}
				ImGui::EndTable();
			}
			ImGui::EndTabItem();
		}
		if (ImGui::BeginTabItem("Tree")) {
			if (ImGui::TreeNodeEx("Scene", ImGuiTreeNodeFlags_DefaultOpen)) {
				if (ImGui::TreeNodeEx("Model", ImGuiTreeNodeFlags_DefaultOpen)) {
					ImGui::TreeNodeEx("Mesh", ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen);
					ImGui::TreeNodeEx("Pivot", ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen);
					ImGui::TreePop();
				}
				ImGui::TreeNodeEx("Camera", ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen);
				ImGui::TreePop();
			}
			ImGui::EndTabItem();
		}
		if (ImGui::BeginTabItem("Child")) {
			if (ImGui::BeginChild("##stylepreview_child", ImVec2(0.0f, ImGui::Height(8)), ImGuiChildFlags_Borders)) {
				for (int i = 0; i < 8; ++i) {
					ImGui::Selectable(("Node " + core::string::toString(i)).c_str(), i == _listbox);
				}
			}
			ImGui::EndChild();
			ImGui::EndTabItem();
		}
		ImGui::EndTabBar();
	}

	ImGui::Separator();
	if (ImGui::Button("Demo Window")) {
		_showTestWindow ^= true;
	}
	ImGui::SameLine();
	if (ImGui::Button("Metrics")) {
		_showMetricsWindow ^= true;
	}
	ImGui::SameLine();
	if (ImGui::Button("Implot")) {
		_showImPlotWindow ^= true;
	}
	ImGui::SameLine();
	if (ImGui::Button("Quit")) {
		requestQuit();
	}
	ImGui::SameLine();
	ImGui::Text("Application average %.3f ms/frame (%.1f FPS)", 1000.0f / ImGui::GetIO().Framerate,
				ImGui::GetIO().Framerate);

	ImGui::End();
}

void TestIMGUI::onRenderUI() {
	if (hasArg("--ai-view")) {
		_runtime.tick(_scene, deltaFrameSeconds());
		ImGui::SetNextWindowPos({40, 40});
		ImGui::SetNextWindowSize({460, 690});
		if (ImGui::Begin("AI inspector")) {
			_aiView.render(_runtime.aiDebugger());
		}
		ImGui::End();
		return;
	}
	if (hasArg("--scene-ui")) {
		if (!_runtime.tick(_scene, deltaFrameSeconds())) {
			Log::error("%s", _runtime.error().c_str());
			requestQuit();
			return;
		}
		ImGui::SetNextWindowPos({80, 80}, ImGuiCond_Always);
		ImGui::SetNextWindowSize({510, 290});
		if (ImGui::Begin("Scene UI preview")) {
			const ImVec2 origin = ImGui::GetCursorScreenPos();
			const ImVec2 size = ImGui::GetContentRegionAvail();
			video::Camera camera;
			camera.setSize({(int)size.x, (int)size.y});
			camera.setWorldPosition({0, 0, 10});
			camera.lookAt({0, 0, 0});
			camera.update(0.0);
			sceneui::renderHud(_runtime.hud(), camera, {origin.x, origin.y, size.x, size.y});
			sceneui::render(_runtime, _scene, _sceneAssets, {origin.x, origin.y}, {size.x, size.y});
		}
		ImGui::End();
		return;
	}
	renderStylePreview();

	if (_showMetricsWindow) {
		ImGui::ShowMetricsWindow(&_showMetricsWindow);
	}
	if (_showImPlotWindow) {
#if USE_IMPLOT_DEMO
		ImPlot::ShowDemoWindow();
#endif
	}

	if (_showTestWindow) {
		ImGui::SetNextWindowPos(ImVec2(0, 0), ImGuiCond_FirstUseEver);
		ImGui::SetNextWindowSize(ImVec2(ImGui::Size(40), ImGui::Height(20)), ImGuiCond_FirstUseEver);
		ImGui::ShowDemoWindow(&_showTestWindow);
	}
}

app::AppState TestIMGUI::onInit() {
	app::AppState state = Super::onInit();
	if (state != app::AppState::Running) {
		return state;
	}
	_logLevelVar->setVal((int)Log::Level::Debug);
	Log::init();
	if (hasArg("--ai-view")) {
		_showTestEngine = false;
		core::getVar(cfg::UIShowMetrics)->setVal("false");
		_scene.setScript(R"(
			local bt = g_scenegraph.module("ai.tree")
			local a = bt.agent("Guard", bt.reactiveSelector {
				bt.condition("Alert", function(b) return b.alert end),
				bt.sequence {bt.wait(10), bt.wait(1)}
			}, {speed = 4, alert = false})
			a:expose("speed", 0, 10)
			a:expose("alert")
			function tick(dt) a:tick(dt) end
		)");
		_runtime.setScriptEnabled(_scene, true);
	}

	if (hasArg("--scene-ui")) {
		_showTestEngine = false;
		core::getVar(cfg::UIShowMetrics)->setVal("false");
		for (int i = 0; i < ImGuiCol_COUNT; ++i) {
			core_assert(SDL_strcmp(scenegraph::SceneStyleColors[i], ImGui::GetStyleColorName(i)) == 0);
		}
		for (int i = 0; i < ImGuiStyleVar_COUNT; ++i) {
			core_assert(scenegraph::SceneStyleVars[i].components == (int)ImGui::GetStyleVarInfo(i)->Count);
		}
		scenegraph::SceneGraphNode model(scenegraph::SceneGraphNodeType::Model);
		model.setName("Preview");
		model.setVisible(false);
		model.createVolume(voxel::Region(0, 0, 0, 7, 0, 7));
		for (int z = 0; z < 8; ++z) {
			for (int x = 0; x < 8; ++x) {
				model.volume()->setVoxel(x, 0, z, voxel::createVoxel(model.palette(), (x + z) % 2 + 1));
			}
		}
		_scene.emplace(core::move(model));
		const uint8_t pixel[] = {255, 160, 32, 255};
		io::BufferedReadWriteStream png;
		scenegraph::SceneGraphNodeData marker;
		marker.setName("Marker");
		marker.setProperty(scenegraph::PropMimetype, "image/png");
		if (!image::Image::writePNG(png, pixel, 1, 1, 4) || !marker.setBlobData(png.getBuffer(), png.size())) {
			return app::AppState::InitFailure;
		}
		_scene.emplace(core::move(marker));
		const io::FilePtr file = io::filesystem()->open("font.ttf");
		if (file->length() <= 0) {
			return app::AppState::InitFailure;
		}
		scenegraph::BlobData bytes(file->length());
		scenegraph::SceneGraphNodeData font;
		font.setName("Pixel");
		font.setProperty(scenegraph::PropMimetype, "font/ttf");
		if (file->read(bytes.data(), (int)bytes.size()) != file->length() || !font.setBlobData(bytes.data(), bytes.size())) {
			return app::AppState::InitFailure;
		}
		_scene.emplace(core::move(font));
		_scene.setScript(R"(
			local count, sound, gain = 0, true, 0.6
			function tick()
				g_hud.worldPolygon(g_vec3.new(0), g_vec3.new(1, 0, 0), g_vec4.new(1, 0.65, 0.2, 1),
					g_vec2.new(6, 0), g_vec2.new(7, 1.5), g_vec2.new(6, 3), g_vec2.new(5, 1.5))
				g_ui.pushStyleVar("WindowPadding", 14, 12)
				g_ui.pushStyleColor("ChildBg", 0.08, 0.13, 0.2)
				g_ui.beginWindow("Audio", 0, 0, 360, 220)
				g_ui.pushStyleVar("FrameRounding", 6)
				g_ui.pushStyleColor("Button", 0.1, 0.45, 0.5)
				if g_ui.button("play", "Play") then count = count + 1 end
				g_ui.sameLine()
				sound = g_ui.checkbox("sound", "Sound", sound)
				gain = g_ui.slider("gain", "Gain", gain, 0, 1)
				g_ui.separator()
				g_ui.text("Plays: " .. count, 18, "Pixel")
				g_ui.thumbnail(g_scenegraph.getByName("Preview"), 64, 64)
				local x, y, _, down = g_ui.pointer(g_input.MOUSE.LEFT)
				if down then
					g_ui.image("Marker", 48, 48, "stretch", x - 24, y - 24, 0.6, true)
				end
				g_ui.popStyleColor()
				g_ui.popStyleVar()
				g_ui.endWindow()
				g_ui.popStyleColor()
				g_ui.popStyleVar()
				g_ui.pushStyleColor("ChildBg", 0.5, 0.2, 0.3)
				g_ui.beginWindow("Overlay", 370, 0, 96, 96, 0)
				g_ui.thumbnail(g_scenegraph.getByName("Preview"), 64, 64, nil, false, "Preview\n100%")
				g_ui.endWindow()
				g_ui.popStyleColor()
			end
		)");
		_runtime.setScriptEnabled(_scene, true);
	}
	video::clearColor(::color::Black());
	return state;
}

app::AppState TestIMGUI::onCleanup() {
	_sceneAssets.clear();
	return Super::onCleanup();
}

void TestIMGUI::doRender() {
}

TEST_APP(TestIMGUI)
