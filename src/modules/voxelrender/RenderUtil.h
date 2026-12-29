/**
 * @file
 */

#pragma once

#include "app/I18NMarkers.h"
#include "core/ArrayLength.h"
#include "scenegraph/SceneGraphNodeCamera.h"
#include "video/Camera.h"
#include "voxel/Region.h"
#include "math/Vec3f.h"
#include "math/Vec4u.h"
#include "math/Vec2i.h"

namespace scenegraph {
class SceneGraph;
}

namespace voxelrender {

/** Pack visible analytic lights for the shared voxel and path tracing shaders. */
int packSceneLights(const scenegraph::SceneGraph &graph, scenegraph::FrameIndex frame, math::Vec4f *data,
					size_t capacity, const math::Frustum *frustum = nullptr);

/**
 * Three equal sets of world-space bins for arbitrary, positive-axis and negative-axis normals.
 * Each component stores the lights that may contribute along that axis.
 */
void buildLightMasks(const math::Vec4f *lights, int count, math::Vec4u *masks, int maskCount,
					 math::Vec4f &origin, math::Vec4f &scale);

/** Prioritize visible light sources, then fill spare slots with lights reaching into the frustum. */
uint32_t localShadowMask(const math::Vec4f *lights, int count, const video::Camera &camera, int limit);

/**
 * @see voxelformat::toCameraNode()
 */
video::Camera toCamera(const math::Vec2i &size, const scenegraph::SceneGraphNodeCamera &cameraNode);
video::Camera toCamera(const math::Vec2i &size, const scenegraph::SceneGraph &sceneGraph,
					   const scenegraph::SceneGraphNodeCamera &cameraNode, scenegraph::FrameIndex frameIdx);
scenegraph::SceneGraphNodeCamera toCameraNode(const video::Camera &camera);
enum class SceneCameraMode : uint8_t { Free, Top, Bottom, Left, Right, Front, Back, Max };
// I18N: These are not translated, because they are also the values of configuration variables
static constexpr const char *SceneCameraModeStr[] = {N_("Free"), N_("Top"), N_("Bottom"), N_("Left"),
													 N_("Right"), N_("Front"), N_("Back")};
static_assert(lengthof(SceneCameraModeStr) == (int)voxelrender::SceneCameraMode::Max,
			  "Array size doesn't match enum values");
// Lowercase command argument strings matching SceneCameraMode enum order
static constexpr const char *SceneCameraModeArgs[] = {"free", "top", "bottom", "left", "right", "front", "back"};
static_assert(lengthof(SceneCameraModeArgs) == (int)voxelrender::SceneCameraMode::Max,
			  "Array size doesn't match enum values");

// Matches u_tonemapping and r_tonemapping.
enum ToneMapping {
	ToneMappingNone = 0,
	ToneMappingAgx = 1,
	ToneMappingAgxGolden = 2,
	ToneMappingAgxPunchy = 3,
	ToneMappingAces = 4,
	ToneMappingHable = 5,
	ToneMappingReinhard = 6,
	ToneMappingMax
};
static constexpr const char *ToneMappingItems[] = {N_("None"), N_("AgX"), N_("AgX Golden"), N_("AgX Punchy"),
												   N_("ACES"), N_("Hable"), N_("Reinhard")};
static_assert(lengthof(ToneMappingItems) == ToneMappingMax, "Tone mapping labels must match ToneMapping");

/**
 * @brief Tries to place the camera in a way that most of the scene region is visible in the viewport of the camera.
 * @param[in,out] camera The camera to configure
 * @param[in] angles The angles to set the camera to (pitch, yaw, roll in radians)
 */
void configureCamera(video::Camera &camera, const voxel::Region &sceneRegion, SceneCameraMode mode, float farPlane,
					 const math::Vec3f &angles = {0.0f, 0.0f, 0.0f});

/**
 * @brief Convert scene sun Euler angles in degrees (elevation/pitch, azimuth/yaw, unused roll)
 * to a unit direction vector. Matches the forward renderer sun.
 */
math::Vec3f sunDirectionFromAngle(const math::Vec3f &angleDegrees);

} // namespace voxelrender
