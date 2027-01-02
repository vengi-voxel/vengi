/**
 * @file
 */

#include "sceneui/SceneTouch.h"
#include "sceneui/SceneUI.h"
#include "sceneui/SceneUIAssets.h"
#include "io/Filesystem.h"
#include "scenegraph/SceneGraphNodeData.h"
#include "sceneui/SceneAIView.h"
#include "sceneruntime/SceneRuntime.h"
#include "app/tests/AbstractTest.h"
#include "scenegraph/SceneGraph.h"
#include "sceneruntime/SceneScriptHud.h"
#include "ui/dearimgui/imgui.h"
#include "video/Camera.h"
#include "video/TouchGesture.h"
#include "voxel/RawVolume.h"

namespace sceneui {

class GameCameraTest : public app::AbstractTest {};

TEST_F(GameCameraTest, testSceneFontLifetime) {
	const io::FilePtr file = io::filesystem()->open("font.ttf");
	ASSERT_GT(file->length(), 100);
	scenegraph::BlobData bytes(file->length());
	ASSERT_EQ(file->length(), file->read(bytes.data(), (int)bytes.size()));
	scenegraph::SceneGraph graph;
	scenegraph::SceneGraphNodeData node;
	node.setProperty(scenegraph::PropMimetype, "font/ttf");
	ASSERT_TRUE(node.setBlobData(bytes.data(), bytes.size()));
	const int id = graph.emplace(core::move(node));
	ASSERT_NE(InvalidNodeId, id);
	ImGuiContext *ctx = ImGui::CreateContext();
	ImGuiIO &io = ImGui::GetIO();
	io.IniFilename = nullptr;
	io.DisplaySize = {800, 600};
	io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
	SceneUIAssets assets;
	for (int i = 0; i < 2; ++i) {
		io.Fonts->Clear();
		io.Fonts->AddFontDefault();
		ImGui::NewFrame();
		assets.beginFrame(graph);
		ImFont *font = assets.font(graph, id);
#ifdef IMGUI_ENABLE_FREETYPE
		EXPECT_NE(nullptr, font);
		EXPECT_EQ(font, assets.font(graph, id));
		EXPECT_EQ(2, io.Fonts->Fonts.Size);
#else
		EXPECT_EQ(nullptr, font);
#endif
		ImGui::EndFrame();
	}
	for (int length : {8, 256}) {
		scenegraph::toDataNode(graph.node(id)).setBlobData(bytes.data(), length);
		assets.beginFrame(graph);
		EXPECT_EQ(nullptr, assets.font(graph, id));
		EXPECT_EQ(1, io.Fonts->Fonts.Size);
	}
	assets.clear();
	ImGui::DestroyContext(ctx);
}

TEST_F(GameCameraTest, testSceneClearColor) {
	scenegraph::SceneGraph graph;
	EXPECT_EQ(math::Vec4f(0.0f), gameClearColor(graph));
	graph.node(graph.root().id()).setProperty(scenegraph::PropClearColor, "#9adde8");
	EXPECT_EQ(math::Vec4f(154, 221, 232, 255) / 255.0f, gameClearColor(graph));
	graph.node(graph.root().id()).setProperty(scenegraph::PropClearColor, "invalid");
	EXPECT_EQ(math::Vec4f(0.0f), gameClearColor(graph));
}

TEST_F(GameCameraTest, testScriptedCameraMovesWithSubject) {
	video::Camera camera;
	GameCameraState state;
	scenegraph::SceneGraph graph;
	scenegraph::SceneScriptHud hud;
	const int id = graph.emplace(scenegraph::SceneGraphNode(scenegraph::SceneGraphNodeType::Camera));
	const math::Vec2i size(640, 360);
	for (float x : {0.0f, 1.5f, 7.5f, 7.5f, 10.5f}) {
		ASSERT_FALSE(updateGameCamera(camera, state, graph, 0, hud, size, 1.0 / 60.0));
		graph.node(id).transform().setLocalTranslation({x, 0.0f, 30.0f});
		graph.updateTransforms();
		ASSERT_FALSE(updateGameCamera(camera, state, graph, 0, hud, size));
		EXPECT_EQ(size / 2, camera.worldToScreen({x, 0.0f, 0.0f}));
	}
}

TEST_F(GameCameraTest, testOrbitOnFraming) {
	video::Camera camera;
	GameCameraState state;
	scenegraph::SceneGraph graph;
	scenegraph::SceneScriptHud hud;
	const auto step = [&]() {
		EXPECT_TRUE(updateGameCamera(camera, state, graph, 0, hud, {800, 600}, 0.4));
		return math::normalize(camera.worldPosition() - camera.target());
	};
	hud.cameraPitch = 0.0f;
	hud.cameraYaw = math::pi * 0.75f;
	EXPECT_GT(step().x, 0.7f);
	hud.cameraOrbitSeconds = 0.8f;
	hud.cameraYaw = -math::pi * 0.75f;
	EXPECT_NEAR(step().z, -1.0f, 0.001f);
	EXPECT_LT(step().x, -0.7f);
	rotateGameCamera(camera, {80.0f, 20.0f});
	const math::Vec3f manual = math::normalize(camera.worldPosition() - camera.target());
	EXPECT_LT(math::length(step() - manual), 0.001f);

	scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
	node.setVolume(new voxel::RawVolume(voxel::Region(0, 10)));
	hud.cameraTarget = graph.emplace(core::move(node));
	hud.cameraPitch = 0.8f;
	const float halfway = step().y;
	EXPECT_GT(halfway, manual.y);
	EXPECT_LT(halfway, math::sin(hud.cameraPitch));
	EXPECT_NEAR(step().y, math::sin(hud.cameraPitch), 0.001f);
}

TEST_F(GameCameraTest, testTouchOrbit) {
	video::Camera camera;
	GameCameraState state;
	scenegraph::SceneGraph graph;
	scenegraph::SceneRuntime runtime;
	ASSERT_TRUE(graph.setScript("function tick() g_ui.frameCamera(nil, nil, 0, 0) end"));
	runtime.setScriptEnabled(graph, true);
	ASSERT_TRUE(runtime.tick(graph, 0.01)) << runtime.error().c_str();
	ASSERT_TRUE(updateGameCamera(camera, state, graph, 0, runtime.hud(), {800, 600}));
	const math::Vec3f target = camera.target();
	const float distance = camera.targetDistance();
	video::TouchGesture gesture;
	gesture.rotation = math::pi * 0.5f;
	SceneTouch::navigate(camera, gesture);
	ASSERT_TRUE(updateGameCamera(camera, state, graph, 0, runtime.hud(), {800, 600}));
	EXPECT_EQ(target, camera.target());
	const math::Vec3f offset = (camera.worldPosition() - target) / distance;
	EXPECT_NEAR(1.0f, offset.x, 0.001f);
	EXPECT_NEAR(0.0f, offset.y, 0.001f);
	EXPECT_NEAR(0.0f, offset.z, 0.001f);
}

TEST_F(GameCameraTest, testKeyboardPan) {
	video::Camera camera;
	GameCameraState state;
	scenegraph::SceneGraph graph;
	scenegraph::SceneScriptHud hud;
	hud.cameraYaw = 0.0f;
	ASSERT_TRUE(updateGameCamera(camera, state, graph, 0, hud, {800, 600}));
	ImGuiContext *ctx = ImGui::CreateContext();
	ImGuiIO &io = ImGui::GetIO();
	io.IniFilename = nullptr;
	io.DisplaySize = {800, 600};
	io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
	const auto move = [&](bool enabled) {
		const math::Vec3f start = camera.target();
		ImGui::NewFrame();
		ImGui::SetNextWindowFocus();
		ImGui::Begin("Game");
		navigateGameCamera(camera, {0, 0, 800, 600}, enabled);
		ImGui::End();
		ImGui::EndFrame();
		camera.update(0.0);
		return camera.target() - start;
	};
	io.AddKeyEvent(ImGuiKey_W, true);
	EXPECT_EQ(math::Vec3f(0.0f), move(false));
	const math::Vec3f forward = move(true);
	EXPECT_LT(forward.z, 0.0f);
	io.AddKeyEvent(ImGuiKey_D, true);
	const math::Vec3f diagonal = move(true);
	EXPECT_GT(diagonal.x, 0.0f);
	EXPECT_FLOAT_EQ(0.0f, diagonal.y);
	EXPECT_NEAR(math::length(forward), math::length(diagonal), 0.0001f);
	io.AddKeyEvent(ImGuiKey_D, false);
	rotateGameCamera(camera, {-math::pi / 0.016f, 0.0f});
	camera.update(0.0);
	EXPECT_NEAR(forward.z, move(true).x, 0.0001f);
	ImGui::DestroyContext(ctx);
}

TEST_F(GameCameraTest, testBehaviourInspector) {
	ImGuiContext *ctx = ImGui::CreateContext();
	ImGuiIO &io = ImGui::GetIO();
	io.IniFilename = nullptr;
	io.DisplaySize = {800, 600};
	io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
	scenegraph::SceneGraph graph;
	scenegraph::SceneRuntime runtime;
	ASSERT_TRUE(graph.setScript(R"(
		local bt = g_scenegraph.module("ai.tree")
		local nodes = {}
		for i = 1, 1700 do nodes[i] = bt.wait(i) end
		local a = bt.agent("guard", bt.sequence(nodes), {speed = 4})
		a:expose("speed", 0, 10)
		function tick(dt) a:tick(dt) end
	)"));
	runtime.setScriptEnabled(graph, true);
	ASSERT_TRUE(runtime.tick(graph, 0.1)) << runtime.error().c_str();
	scenegraph::SceneAIDebugger &debugger = runtime.aiDebugger();
	SceneAIView view;
	const auto frame = [&]() {
		ImGui::NewFrame();
		ImGui::SetNextWindowSize({540, 550});
		ImGui::Begin("Inspector");
		view.render(debugger);
		ImGui::End();
		ImGui::EndFrame();
	};
	frame();
	EXPECT_EQ("snapshot 0", debugger.request);
	ASSERT_TRUE(runtime.tick(graph, 0.1)) << runtime.error().c_str();
	EXPECT_TRUE(debugger.response.contains("wait 1\t"));
	EXPECT_TRUE(debugger.response.contains("value\tspeed\t4\tnumber\t0\t10"));
	frame();
	ASSERT_TRUE(runtime.tick(graph, 0.1));
	EXPECT_TRUE(debugger.response.contains("state\trunning"));
	EXPECT_FALSE(debugger.response.contains("node\t"));
	debugger.request = "snapshot 1 @36";
	ASSERT_TRUE(runtime.tick(graph, 0.1));
	EXPECT_TRUE(debugger.response.contains("wait 1700\t"));
	frame();
	debugger.request.clear();
	debugger.response = "No agents";
	frame();
	EXPECT_EQ("snapshot 0", debugger.request);
	ImGui::DestroyContext(ctx);
}

TEST_F(GameCameraTest, testWorldPolygonZoom) {
	ImGuiContext *ctx = ImGui::CreateContext();
	ImGuiIO &io = ImGui::GetIO();
	io.IniFilename = nullptr;
	io.DisplaySize = {800, 600};
	io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
	video::Camera camera;
	camera.setSize({800, 600});
	ImGui::NewFrame();
	ImGui::Begin("Game");
	ImDrawList *draw = ImGui::GetWindowDrawList();
	draw->Flags &= ~ImDrawFlags_AAFill;
	for (float distance : {20.0f, 60.0f}) {
		camera.setWorldPosition({0, 0, distance});
		camera.lookAt({0, 0, 0});
		camera.update(0.0);
		const math::Vec3f anchor(0, 0, 5);
		const math::Vec3f target(1, 0, 5);
		const int pixels = camera.worldToScreen(target).x - camera.worldToScreen(anchor).x;
		EXPECT_GT(pixels, 1);
		scenegraph::SceneScriptHud hud;
		hud.worldPolygons.push_back({anchor, target, {1, 0, 0, 1}, {{0, 0}, {1, 0}, {1, 1}}, 3});
		const int first = draw->VtxBuffer.Size;
		renderHud(hud, camera, {0, 0, 800, 600});
		ASSERT_EQ(first + 3, draw->VtxBuffer.Size);
		EXPECT_EQ(IM_COL32(255, 0, 0, 255), draw->VtxBuffer[first].col);
		EXPECT_NEAR(draw->VtxBuffer[first + 1].pos.x - draw->VtxBuffer[first].pos.x, pixels, 1.0f);
		EXPECT_NEAR(draw->VtxBuffer[first + 2].pos.y - draw->VtxBuffer[first].pos.y, pixels, 1.0f);
	}
	ImGui::End();
	ImGui::EndFrame();
	ImGui::DestroyContext(ctx);
}

TEST_F(GameCameraTest, testZoomOutWithDistantModels) {
	scenegraph::SceneGraph graph;
	const auto addModel = [&](int z) {
		scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
		node.setVolume(new voxel::RawVolume(voxel::Region(0, 0, z, 10, 10, z + 10)));
		return graph.emplace(core::move(node));
	};
	scenegraph::SceneScriptHud hud;
	hud.cameraTarget = addModel(0);
	addModel(-400);
	graph.updateTransforms();
	video::Camera camera;
	GameCameraState state;
	ASSERT_TRUE(updateGameCamera(camera, state, graph, 0, hud, {800, 600}));
	EXPECT_LT(camera.targetDistance(), 100.0f);
	camera.setTargetDistance(1000.0f);
	ASSERT_TRUE(updateGameCamera(camera, state, graph, 0, hud, {800, 600}));
	EXPECT_GT(camera.farPlane(), camera.targetDistance() + 400.0f);
	EXPECT_GE(camera.nearPlane(), 1.0f);
	camera.setTargetDistance(10.0f);
	ASSERT_TRUE(updateGameCamera(camera, state, graph, 0, hud, {800, 600}));
	EXPECT_FLOAT_EQ(camera.nearPlane(), 0.1f);
}

} // namespace sceneui
