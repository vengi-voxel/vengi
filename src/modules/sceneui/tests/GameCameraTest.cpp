/**
 * @file
 */

#include "sceneui/SceneUI.h"
#include "app/tests/AbstractTest.h"
#include "scenegraph/SceneGraph.h"
#include "sceneruntime/SceneScriptHud.h"
#include "ui/dearimgui/imgui.h"
#include "video/Camera.h"
#include "voxel/RawVolume.h"

namespace sceneui {

class GameCameraTest : public app::AbstractTest {};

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
	camera.update(0.0);
	EXPECT_GT(camera.farPlane(), camera.targetDistance() + 400.0f);
}

} // namespace sceneui
