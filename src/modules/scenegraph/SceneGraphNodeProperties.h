/**
 * @file
 */

#pragma once

#include "core/collection/DynamicStringMap.h"

namespace scenegraph {

static constexpr const char *PropCopyright = "Copyright";
static constexpr const char *PropVersion = "Version";
static constexpr const char *PropGenerator = "Generator";
static constexpr const char *PropTitle = "Title";
static constexpr const char *PropDescription = "Description";
static constexpr const char *PropMetadata = "Metadata";
static constexpr const char *PropAuthor = "Author";
static constexpr const char *PropCompany = "Company";
static constexpr const char *PropWebsite = "Website";
static constexpr const char *PropCamMode = "cam_mode";
static constexpr const char *PropCamNearPlane = "cam_nearplane";
static constexpr const char *PropCamFarPlane = "cam_farplane";
static constexpr const char *PropCamWidth = "cam_width";
static constexpr const char *PropCamHeight = "cam_height";
static constexpr const char *PropCamAspect = "cam_aspect";
static constexpr const char *PropCamFov = "cam_fov";
static constexpr const char *PropCamFrustum = "frustum";
static constexpr const char *PropParent = "parent";
static constexpr const char *PropParentUUID = "parent-uuid";
static constexpr const char *PropSunIntensity = "sun_intensity";
static constexpr const char *PropSunArea = "sun_area";
static constexpr const char *PropSunElevation = "sun_elevation";
static constexpr const char *PropSunAzimuth = "sun_azimuth";
static constexpr const char *PropSunColor = "sun_color";
static constexpr const char *PropAmbientColor = "ambient_color";
static constexpr const char *PropClearColor = "clear_color";
static constexpr const char *PropMimetype = "mimetype";
static constexpr const char *PropRole = "role";
enum class PhysicsBodyType : uint8_t { None, Static, Kinematic, Trigger };
enum class PhysicsColliderShape : uint8_t { Box, Sphere, Capsule };

static constexpr const char *PhysicsBodyTypeNames[] = {"none", "static", "kinematic", "trigger", nullptr};
static constexpr const char *PhysicsColliderShapeNames[] = {"box", "sphere", "capsule", nullptr};
static constexpr const char *PropPhysicsBodyType = "physics_bodytype";
static constexpr const char *PropPhysicsColliderShape = "physics_collider_shape";
static constexpr const char *PropPhysicsColliderBounds = "physics_collider_bounds";
static constexpr const char *PropPhysicsFriction = "physics_friction";
static constexpr const char *PropPhysicsMass = "physics_mass";
static constexpr const char *PropPhysicsBounciness = "physics_bounciness";
static constexpr const char *PropPhysicsStepUp = "physics_step_up";
static constexpr const char *PropPhysicsCollisionGroup = "physics_collision_group";
static constexpr const char *PropPhysicsCollisionLayers = "physics_collision_layers";
static constexpr const char *PropPhysicsCollisionMask = "physics_collision_mask";
static constexpr const char *DefaultAmbientColor = "#4D4D4D";
static constexpr const char *PropAmbientIntensity = "ambient_intensity";
static constexpr const char *PropSunDisk = "sun_disk";
static constexpr const char *PropSunShadows = "sun_shadows";
static constexpr const char *PropFroxelBone = "froxel_bone";
static constexpr const char *PropFroxelScript = "froxel_script";
static constexpr const char *PropFroxelScriptAuto = "froxel_script_auto";
static constexpr const char *PropFroxelScriptLocalMin = "froxel_script_local_min";

static constexpr const char *PropAudioChannel = "audio_channel";
static constexpr const char *PropAudioSource = "audio_source";
static constexpr const char *PropAudioRange = "audio_range";
static constexpr const char *PropAudioVolume = "audio_volume";
static constexpr const char *PropAudioPitch = "audio_pitch";
static constexpr const char *PropAudioLoop = "audio_loop";
static constexpr const char *PropAudioFalloff = "audio_falloff";

using SceneGraphNodeProperties = core::DynamicStringMap<core::String, 11, 8>;

} // namespace scenegraph
