/**
 * @file
 */

#include "voxelrender/RenderUtil.h"
#include "app/tests/AbstractTest.h"
#include "scenegraph/SceneGraph.h"
#include "scenegraph/SceneGraphNodeLight.h"
#include "math/Vec3i.h"
#include "math/Vec3f.h"
#include "math/Vec2i.h"
#include "math/Scalar.h"

namespace voxelrender {

class RenderUtilTest : public app::AbstractTest {};

TEST_F(RenderUtilTest, testLightMasksCoverRangeBoundariesAndUnboundedLights) {
	math::Vec4f lights[32 * 3]{};
	for (int i = 0; i < 32; ++i) {
		lights[i * 3] = math::Vec4f((float)i * 8.0f - 120.0f, 4, -10, 2);
	}
	lights[0].w = -1;
	lights[3].w = 0;
	math::Vec4u masks[96];
	math::Vec4f origin, scale;
	buildLightMasks(lights, 32, masks, lengthof(masks), origin, scale);
	ASSERT_GT(scale.w, 0.0f);
	const auto mask = [&](const math::Vec3f &pos) {
		const math::Vec3f cell = math::clamp((pos - math::Vec3f(origin)) * math::Vec3f(scale), 0.0f, scale.w);
		return masks[(int)cell.x].x & masks[(int)cell.y].y & masks[(int)cell.z].z;
	};
	for (int i = 2; i < 32; ++i) {
		const math::Vec4f &light = lights[i * 3];
		for (int axis = 0; axis < 3; ++axis) {
			math::Vec3f offset(0);
			offset[axis] = light.w;
			const uint32_t expected = 3u | (1u << i);
			EXPECT_EQ(expected, mask(math::Vec3f(light) - offset) & expected);
			EXPECT_EQ(expected, mask(math::Vec3f(light) + offset) & expected);
		}
	}
	EXPECT_EQ(0u, mask(math::Vec3f(lights[6])) & (1u << 31));
	EXPECT_EQ(0u, mask(math::Vec3f(lights[93])) & (1u << 2));
	buildLightMasks(lights, 4, masks, lengthof(masks), origin, scale);
	EXPECT_GT(scale.w, 0.0f);
	lights[6].w = lights[9].w = 0;
	buildLightMasks(lights, 4, masks, lengthof(masks), origin, scale);
	EXPECT_EQ(0.0f, scale.w);
	buildLightMasks(lights, 1, masks, lengthof(masks), origin, scale);
	EXPECT_EQ(0.0f, scale.w);
}

TEST_F(RenderUtilTest, testLightMasksForAxisAlignedNormals) {
	constexpr int bins = 16;
	math::Vec4u masks[3 * bins];
	for (int axis = 0; axis < 3; ++axis) {
		math::Vec4f lights[4 * 3]{};
		lights[0].w = lights[3].w = 6.0f;
		lights[0][axis] = -2.0f;
		lights[3][axis] = 2.0f;
		lights[6].w = -1.0f;
		lights[7][axis] = 1.0f;
		// The fourth light has unlimited range and must remain in every set.
		math::Vec4f origin, scale;
		buildLightMasks(lights, 4, masks, lengthof(masks), origin, scale);
		ASSERT_EQ(1.0f, scale[axis]);
		ASSERT_EQ(-8.0f, origin[axis]);
		EXPECT_EQ(15u, masks[8][axis]);
		EXPECT_EQ(2u | 8u, masks[bins + 8][axis]);
		EXPECT_EQ(1u | 4u | 8u, masks[2 * bins + 8][axis]);
		for (int bin : {5, 6}) {
			EXPECT_NE(0u, masks[bins + bin][axis] & 1u);
			EXPECT_NE(0u, masks[2 * bins + bin][axis] & 1u);
		}
	}
}

TEST_F(RenderUtilTest, testCullFiniteSceneLights) {
	video::Camera camera;
	camera.setSize({640, 480});
	camera.setRotationType(video::CameraRotationType::Eye);
	camera.setWorldPosition({0, 0, 10});
	camera.lookAt({0, 0, 0});
	camera.update(0.0);
	scenegraph::SceneGraph graph;
	const auto addLight = [&](scenegraph::LightType type, float range, float z = 15.0f) {
		scenegraph::SceneGraphNodeLight light;
		light.setLightType(type);
		light.setRange(range);
		light.transform().setLocalTranslation({0, 0, z});
		EXPECT_NE(InvalidNodeId, graph.emplace(core::move(light)));
	};
	addLight(scenegraph::LightType::Point, 1.0f);
	addLight(scenegraph::LightType::Spot, 2.0f);
	addLight(scenegraph::LightType::Point, 20.0f);
	addLight(scenegraph::LightType::Point, 0.0f);
	addLight(scenegraph::LightType::Directional, 1.0f);
	graph.updateTransforms();
	math::Vec4f data[15];
	EXPECT_EQ(5, packSceneLights(graph, 0, data, lengthof(data)));
	ASSERT_EQ(3, packSceneLights(graph, 0, data, 9, &camera.frustum()));
	EXPECT_FLOAT_EQ(20.0f, data[0].w);
	EXPECT_FLOAT_EQ(0.0f, data[3].w);
	EXPECT_FLOAT_EQ(-1.0f, data[6].w);
	addLight(scenegraph::LightType::Spot, 25.0f, -30.0f);
	graph.updateTransforms();
	ASSERT_EQ(4, packSceneLights(graph, 0, data, lengthof(data), &camera.frustum()));
	EXPECT_EQ(1u << 3, localShadowMask(data, 4, camera, 1));
	EXPECT_EQ(1u | (1u << 3), localShadowMask(data, 4, camera, 2));
	EXPECT_EQ(0u, localShadowMask(data, 4, camera, 0));
	ASSERT_EQ(2, packSceneLights(graph, 0, data, 6, &camera.frustum()));
	EXPECT_FLOAT_EQ(25.0f, data[0].w);
	EXPECT_FLOAT_EQ(-1.0f, data[3].w);
}

TEST_F(RenderUtilTest, testConfigureCameraFarPlane) {
	video::Camera camera;
	camera.setSize(math::Vec2i(1920, 1080));
	const voxel::Region &sceneRegion = voxel::Region::fromSize(math::Vec3i(513, 65, 513));
	const float farPlane = 5000.0f;
	SceneCameraMode mode = SceneCameraMode::Free;
	configureCamera(camera, sceneRegion, mode, farPlane);
	EXPECT_FLOAT_EQ(farPlane, camera.farPlane());
}

TEST_F(RenderUtilTest, testConfigureCameraFreeModeDistance) {
	video::Camera camera;
	camera.setSize(math::Vec2i(1920, 1080));
	camera.setFieldOfView(45.0f);
	const voxel::Region &sceneRegion = voxel::Region::fromSize(math::Vec3i(513, 65, 513));

	configureCamera(camera, sceneRegion, SceneCameraMode::Free, 5000.0f);

	const math::Vec3f center = sceneRegion.calcCenterf();
	const math::Vec3f cameraPos = camera.worldPosition();
	const float actualDistance = math::distance(cameraPos, center);
	const float targetDistance = camera.targetDistance();

	// The actual distance should match the target distance (within some tolerance)
	EXPECT_NEAR(actualDistance, targetDistance, 1.0f);

	// For a 512x64x512 scene, the camera should be reasonably close
	EXPECT_LT(actualDistance, 900.0f) << "Camera too far from scene";
	EXPECT_GT(actualDistance, 400.0f) << "Camera too close to scene";
}

TEST_F(RenderUtilTest, testConfigureCameraFreeModePosition) {
	video::Camera camera;
	camera.setSize(math::Vec2i(1920, 1080));
	const voxel::Region &sceneRegion = voxel::Region::fromSize(math::Vec3i(513, 65, 513));

	configureCamera(camera, sceneRegion, SceneCameraMode::Free, 5000.0f);

	const math::Vec3f center = sceneRegion.calcCenterf();
	const math::Vec3f cameraPos = camera.worldPosition();

	// For Free mode, camera should be positioned diagonally (negative X and Z)
	EXPECT_LT(cameraPos.x, center.x);
	EXPECT_LT(cameraPos.z, center.z);
	EXPECT_FLOAT_EQ(cameraPos.y, (float)sceneRegion.getUpperY());
}

TEST_F(RenderUtilTest, testExplicitFreeAnglesFlatCourseVisibleFromAbove) {
	video::Camera camera;
	camera.setSize({256, 256});
	const voxel::Region region(0, 0, 0, 255, 12, 255);
	const math::Vec3f angles(math::radians(55.0f), math::radians(38.0f), 0.0f);
	configureCamera(camera, region, SceneCameraMode::Free, 5000.0f, angles);
	camera.update(0.0);
	EXPECT_GT(math::abs(camera.worldPosition().y - region.calcCenterf().y), camera.targetDistance() * .6f);
	EXPECT_NEAR(camera.targetDistance(), math::distance(camera.worldPosition(), region.calcCenterf()), .01f);
	EXPECT_GT(math::dot(camera.forward(), math::normalize(region.calcCenterf() - camera.worldPosition())), .99f);
}

TEST_F(RenderUtilTest, testConfigureCameraTopMode) {
	video::Camera camera;
	camera.setSize(math::Vec2i(1920, 1080));
	const voxel::Region &sceneRegion = voxel::Region::fromSize(math::Vec3i(101, 51, 101));

	configureCamera(camera, sceneRegion, SceneCameraMode::Top, 5000.0f);

	const math::Vec3f center = sceneRegion.calcCenterf();
	const math::Vec3f cameraPos = camera.worldPosition();

	// Top view should be directly above the scene
	EXPECT_FLOAT_EQ(cameraPos.x, center.x);
	EXPECT_GT(cameraPos.y, center.y);
	EXPECT_FLOAT_EQ(cameraPos.z, center.z);
}

TEST_F(RenderUtilTest, testConfigureCameraFrontMode) {
	video::Camera camera;
	camera.setSize(math::Vec2i(1920, 1080));
	const voxel::Region &sceneRegion = voxel::Region::fromSize(math::Vec3i(101, 51, 101));

	configureCamera(camera, sceneRegion, SceneCameraMode::Front, 5000.0f);

	const math::Vec3f center = sceneRegion.calcCenterf();
	const math::Vec3f cameraPos = camera.worldPosition();

	// Front view should be in front of the scene (negative Z)
	EXPECT_FLOAT_EQ(cameraPos.x, center.x);
	EXPECT_FLOAT_EQ(cameraPos.y, center.y);
	EXPECT_LT(cameraPos.z, center.z);
}

TEST_F(RenderUtilTest, testConfigureCameraIsometricProjection) {
	video::Camera camera;
	camera.setMode(video::CameraMode::Isometric);
	camera.setSize(math::Vec2i(1920, 1080));
	const voxel::Region &sceneRegion = voxel::Region::fromSize(math::Vec3i(101, 51, 101));

	configureCamera(camera, sceneRegion, SceneCameraMode::Free, 5000.0f);
	camera.update(0.0);

	EXPECT_EQ(video::CameraMode::Isometric, camera.mode());
	EXPECT_TRUE(camera.isOrthographic());
	video::Camera reference;
	reference.setSize(math::Vec2i(1920, 1080));
	reference.setMode(video::CameraMode::Isometric);
	reference.setAngles(video::Camera::IsometricPitch, math::radians(45.0f), 0.0f);
	reference.update(0.0);
	EXPECT_TRUE(math::all(math::epsilonEqual(camera.forward(), reference.forward(), 0.001f)));
	EXPECT_TRUE(math::all(math::epsilonEqual(camera.up(), reference.up(), 0.001f)));
}

// Test with a flat scene (512x64x512) (ace of spades)
TEST_F(RenderUtilTest, testConfigureCameraFlatSceneDistances) {
	video::Camera camera;
	camera.setSize(math::Vec2i(1920, 1080));
	camera.setFieldOfView(45.0f);

	const voxel::Region &flatScene = voxel::Region::fromSize(math::Vec3i(513, 65, 513));

	configureCamera(camera, flatScene, SceneCameraMode::Front, 5000.0f);
	float frontDistance = camera.targetDistance();

	EXPECT_LT(frontDistance, 600.0f) << "Front view distance should account for flat dimension";

	configureCamera(camera, flatScene, SceneCameraMode::Top, 5000.0f);
	float topDistance = camera.targetDistance();
	EXPECT_GT(topDistance, frontDistance) << "Top view should be farther than front (sees larger area)";
}

TEST_F(RenderUtilTest, testConfigureCameraAspectRatioHandling) {
	video::Camera wideCamera;
	wideCamera.setSize(math::Vec2i(2560, 1080)); // Ultra-wide
	wideCamera.setFieldOfView(45.0f);

	video::Camera tallCamera;
	tallCamera.setSize(math::Vec2i(1080, 1920)); // Portrait
	tallCamera.setFieldOfView(45.0f);

	const voxel::Region &scene = voxel::Region::fromSize(101);

	configureCamera(wideCamera, scene, SceneCameraMode::Front, 5000.0f);
	configureCamera(tallCamera, scene, SceneCameraMode::Front, 5000.0f);

	float wideDistance = wideCamera.targetDistance();
	float tallDistance = tallCamera.targetDistance();

	// Ultra-wide camera should need to be farther to fit horizontally
	// Tall camera should need to be farther to fit vertically
	// Both should be reasonable and not excessively far
	EXPECT_GT(wideDistance, 50.0f);
	EXPECT_LT(wideDistance, 500.0f);
	EXPECT_GT(tallDistance, 50.0f);
	EXPECT_LT(tallDistance, 500.0f);
}

TEST_F(RenderUtilTest, testConfigureCameraCubeScene) {
	video::Camera camera;
	camera.setSize(math::Vec2i(1920, 1080));
	camera.setFieldOfView(45.0f);

	// Test with a cube scene (100x100x100)
	const voxel::Region &cubeScene = voxel::Region::fromSize(101);

	configureCamera(camera, cubeScene, SceneCameraMode::Front, 5000.0f);
	float distance = camera.targetDistance();

	// For a 100x100x100 cube at 45 degree FOV, distance should fit the scene nicely
	EXPECT_GT(distance, 50.0f);
	EXPECT_LT(distance, 200.0f);
}

TEST_F(RenderUtilTest, testConfigureCameraVeryFlatScene) {
	video::Camera camera;
	camera.setSize(math::Vec2i(1920, 1080));
	camera.setFieldOfView(45.0f);

	// Test with an extremely flat scene (1000x10x1000)
	const voxel::Region &flatScene = voxel::Region::fromSize(math::Vec3i(1001, 11, 1001));

	configureCamera(camera, flatScene, SceneCameraMode::Front, 5000.0f);
	float frontDistance = camera.targetDistance();

	// Front view sees 1000x10, so should be very close (width dominates)
	EXPECT_LT(frontDistance, 900.0f);

	configureCamera(camera, flatScene, SceneCameraMode::Top, 5000.0f);
	float topDistance = camera.targetDistance();

	// Top view sees 1000x1000, needs to be farther
	EXPECT_GT(topDistance, frontDistance * 1.5f);
}

TEST_F(RenderUtilTest, testConfigureCameraTallScene) {
	video::Camera camera;
	camera.setSize(math::Vec2i(1920, 1080));
	camera.setFieldOfView(45.0f);

	// Test with a tall scene (100x500x100)
	const voxel::Region &tallScene = voxel::Region::fromSize(math::Vec3i(101, 501, 101));

	configureCamera(camera, tallScene, SceneCameraMode::Front, 5000.0f);
	float frontDistance = camera.targetDistance();

	// Front view sees 100x500, vertical dimension dominates
	EXPECT_GT(frontDistance, 200.0f);
	EXPECT_LT(frontDistance, 800.0f);

	configureCamera(camera, tallScene, SceneCameraMode::Top, 5000.0f);
	float topDistance = camera.targetDistance();

	// Top view sees 100x100, should be much closer
	EXPECT_LT(topDistance, frontDistance);
}

TEST_F(RenderUtilTest, testConfigureCameraSmallScene) {
	video::Camera camera;
	camera.setSize(math::Vec2i(1920, 1080));
	camera.setFieldOfView(45.0f);

	// Test with a tiny scene (10x10x10)
	const voxel::Region &smallScene = voxel::Region::fromSize(11);

	configureCamera(camera, smallScene, SceneCameraMode::Free, 5000.0f);
	float distance = camera.targetDistance();

	// Should be close but not too close
	EXPECT_GT(distance, 5.0f);
	EXPECT_LT(distance, 50.0f);
}

TEST_F(RenderUtilTest, testConfigureCameraLargeScene) {
	video::Camera camera;
	camera.setSize(math::Vec2i(1920, 1080));
	camera.setFieldOfView(45.0f);

	// Test with a large scene (2000x2000x2000)
	const voxel::Region &largeScene = voxel::Region::fromSize(2001);

	configureCamera(camera, largeScene, SceneCameraMode::Free, 10000.0f);
	float distance = camera.targetDistance();

	// Should be far but reasonable
	EXPECT_GT(distance, 1000.0f);
	EXPECT_LT(distance, 6000.0f);
}

} // namespace voxelrender
