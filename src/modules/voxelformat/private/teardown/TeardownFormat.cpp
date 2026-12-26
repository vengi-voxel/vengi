/**
 * @file
 */

#include "color/ColorUtil.h"
#include "voxel/RawVolume.h"
#include "TeardownFormat.h"
#include "core/Log.h"
#include "core/ScopedPtr.h"
#include "io/StreamUtil.h"
#include "io/StreamUtilQuat.h"
#include "io/ZipReadStream.h"
#include "palette/Palette.h"
#include "scenegraph/SceneGraph.h"
#include "scenegraph/SceneGraphAnimation.h"
#include "scenegraph/SceneGraphNode.h"
#include "scenegraph/SceneGraphNodeProperties.h"
#include "scenegraph/SceneGraphTransform.h"
#include "voxel/Voxel.h"
#include "math/Quatf.h"
#include "math/Vec4f.h"
#include "math/Vec3f.h"
#include "math/Vec2f.h"

namespace voxelformat {

#define wrap(read)                                                                                                     \
	if ((read) != 0) {                                                                                                 \
		Log::error("Could not load teardown bin file: Not enough data in stream " CORE_STRINGIFY(read) " (line %i)",   \
				   (int)__LINE__);                                                                                     \
		return false;                                                                                                  \
	}

#define wrapBool(read)                                                                                                 \
	if ((read) != true) {                                                                                              \
		Log::error("Could not load teardown bin file: Not enough data in stream " CORE_STRINGIFY(read) " (line %i)",   \
				   (int)__LINE__);                                                                                     \
		return false;                                                                                                  \
	}

static const int TDStringLength = 4096;

static bool readTransform(io::ReadStream &s, math::Vec3f &pos, math::Quatf &rot) {
	wrapBool(io::readVec3(s, pos))
	wrapBool(io::readQuat(s, rot))
	return true;
}

static void setTransform(scenegraph::SceneGraphNode &node, const math::Vec3f &pos, const math::Quatf &quat) {
	// Teardown uses Y-up coordinate system (gravity = (0, -10, 0)), same as vengi.
	// No coordinate system conversion is needed.
	scenegraph::SceneGraphTransform transform;
	transform.setLocalOrientation(quat);
	transform.setLocalTranslation(pos);
	scenegraph::KeyFrameIndex keyFrameIdx = 0;
	node.setTransform(keyFrameIdx, transform);
}

bool TeardownFormat::readEntity(scenegraph::SceneGraph &sceneGraph, io::ReadStream &s, int parent, int &nodeId) {
	EntityType entityType;
	wrap(s.readUInt8(*(uint8_t *)&entityType))
	uint32_t handle;
	wrap(s.readUInt32(handle))
	Log::debug("Handle: %u, type: %u", handle, (uint8_t)entityType);
	uint8_t tagCount;
	wrap(s.readUInt8(tagCount))
	for (uint8_t t = 0; t < tagCount; ++t) {
		core::String tag;
		wrapBool(s.readString(TDStringLength, tag, true))
		core::String val;
		wrapBool(s.readString(TDStringLength * 10, val, true))
	}
	core::String desc;
	wrapBool(s.readString(TDStringLength * 10, desc, true))
	// Reset nodeId for this entity - prevents leaking from previous sibling entities
	nodeId = InvalidNodeId;

	switch (entityType) {
	case EntityType::Body:
		wrapBool(readBody(sceneGraph, s, parent, nodeId))
		break;
	case EntityType::Shape: {
		wrapBool(readShape(sceneGraph, s, parent, nodeId))
		break;
	}
	case EntityType::Light:
		wrapBool(readLight(s))
		break;
	case EntityType::Location: {
		wrapBool(readLocation(s))
		break;
	}
	case EntityType::Water:
		wrapBool(readWater(s))
		break;
	case EntityType::Joint:
		wrapBool(readJoint(s))
		break;
	case EntityType::Vehicle:
		wrapBool(readVehicle(s))
		break;
	case EntityType::Wheel:
		wrapBool(readWheel(s))
		break;
	case EntityType::Screen:
		wrapBool(readScreen(s))
		break;
	case EntityType::Trigger:
		wrapBool(readTrigger(s))
		break;
	case EntityType::Script:
		wrapBool(readScript(s))
		break;
	case EntityType::Animator:
		wrapBool(readAnimator(s))
		break;
	case EntityType::Rig:
		wrapBool(readRig(s))
		break;
	default:
		Log::error("Invalid entity type: %d", (uint8_t)entityType);
		return false;
	}
	uint32_t children;
	wrap(s.readUInt32(children))
	// If this entity created a node, use it as the parent for children.
	// Otherwise fall back to the incoming parent id so children are attached to the correct node.
	int parentId = (nodeId != InvalidNodeId) ? nodeId : parent;
	for (uint32_t c = 0; c < children; ++c) {
		int childNodeId = InvalidNodeId;
		if (!readEntity(sceneGraph, s, parentId, childNodeId)) {
			Log::error("Failed to read children %u/%u", c, children);
			return false;
		}
	}
	uint32_t sentinel;
	wrap(s.readUInt32(sentinel))
	if (sentinel != 0xBEEFBEEF) {
		Log::error("Could not load teardown bin file: Invalid entity sentinel");
		return false;
	}
	return true;
}

bool TeardownFormat::loadGroups(const core::String &filename, const io::ArchivePtr &archive,
								scenegraph::SceneGraph &sceneGraph, const LoadContext &ctx) {
	core::ScopedPtr<io::SeekableReadStream> stream(archive->readStream(filename));
	if (!stream) {
		Log::error("Could not load file %s", filename.c_str());
		return false;
	}
	io::ZipReadStream s(*stream);
	uint8_t magic[5];
	for (int i = 0; i < lengthof(magic); ++i) {
		wrap(s.readUInt8(magic[i]))
	}
	if (magic[0] != 'T' || magic[1] != 'D' || magic[2] != 'B' || magic[3] != 'I' || magic[4] != 'N') {
		Log::error("Invalid teardown bin magic");
		return false;
	}

	uint8_t version[3];
	for (int i = 0; i < lengthof(version); ++i) {
		wrap(s.readUInt8(version[i]))
	}

	Log::debug("Teardown bin version: %u.%u.%u", version[0], version[1], version[2]);
	if (version[0] < 2) {
		Log::error("Teardown bin version %u.%u.%u is too old (need >= 2.0.0)", version[0], version[1], version[2]);
		return false;
	}
	_version2_0 = version[0] == 2 && version[1] == 0;
	if (version[0] > 2 || version[1] > 3 || (version[1] == 3 && version[2] > 0)) {
		Log::warn("Teardown bin version %u.%u.%u is newer than 2.3.0; parsing may fail", version[0], version[1],
				  version[2]);
	}

	core::String levelId;
	wrapBool(s.readString(TDStringLength, levelId, true))
	core::String levelPath;
	wrapBool(s.readString(TDStringLength, levelPath, true))
	core::String layers;
	wrapBool(s.readString(TDStringLength, layers, true))
	core::String mod;
	wrapBool(s.readString(TDStringLength, mod, true))

	uint32_t sceneUnk1;
	wrap(s.readUInt32(sceneUnk1))

	uint32_t aaa1;
	wrap(s.readUInt32(aaa1))
	if (aaa1 != 0xAAA1) {
		Log::error("Invalid aaa1 sentinel: 0x%X (expected 0xAAA1)", aaa1);
		return false;
	}

	uint32_t enabledMods;
	wrap(s.readUInt32(enabledMods))
	for (uint32_t i = 0; i < enabledMods; ++i) {
		core::String key;
		core::String value;
		wrapBool(s.readString(TDStringLength, key, true))
		wrapBool(s.readString(TDStringLength, value, true))
	}

	uint32_t spawnedMods;
	wrap(s.readUInt32(spawnedMods))
	for (uint32_t i = 0; i < spawnedMods; ++i) {
		core::String key;
		core::String value;
		wrapBool(s.readString(TDStringLength, key, true))
		wrapBool(s.readString(TDStringLength, value, true))
	}

	math::Vec3f shadowVolume;
	wrapBool(io::readVec3(s, shadowVolume))

	math::Vec3f gravity;
	wrapBool(io::readVec3(s, gravity))

	math::Vec3f spawnPos;
	math::Quatf spawnRot;
	wrapBool(readTransform(s, spawnPos, spawnRot))

	uint32_t worldBody;
	wrap(s.readUInt32(worldBody))

	uint32_t explosionLua;
	wrap(s.readUInt32(explosionLua))

	uint32_t characterLua;
	wrap(s.readUInt32(characterLua))

	uint32_t achievementLua;
	wrap(s.readUInt32(achievementLua))

	// post processing
	float brightness;
	wrap(s.readFloat(brightness))

	math::Vec4f color;
	wrapBool(io::readVec4(s, color))

	float saturation;
	wrap(s.readFloat(saturation))

	float gamma;
	wrap(s.readFloat(gamma))

	float bloom;
	wrap(s.readFloat(bloom))

	uint32_t playerCount;
	wrap(s.readUInt32(playerCount))
	for (uint32_t i = 0; i < playerCount; ++i) {
		uint32_t playerId;
		wrap(s.readUInt32(playerId))
	}

	for (uint32_t i = 0; i < playerCount; ++i) {
		math::Vec3f playerPos;
		math::Quatf playerRot;
		wrapBool(readTransform(s, playerPos, playerRot))

		float pitch;
		wrap(s.readFloat(pitch))

		float yaw;
		wrap(s.readFloat(yaw))

		math::Quatf orientation;
		wrapBool(io::readQuat(s, orientation))

		math::Quatf cameraOrientation;
		wrapBool(io::readQuat(s, cameraOrientation))

		math::Vec3f velocity;
		wrapBool(io::readVec3(s, velocity))

		float health;
		wrap(s.readFloat(health))

		float bluetideTimer;
		wrap(s.readFloat(bluetideTimer))

		float timeUnderwater;
		wrap(s.readFloat(timeUnderwater))

		uint32_t drivenVehicle;
		wrap(s.readUInt32(drivenVehicle))

		int flashlight1;
		wrap(s.readInt32(flashlight1))

		int flashlight2;
		wrap(s.readInt32(flashlight2))

		uint32_t unk1;
		wrap(s.readUInt32(unk1))

		uint32_t unk2;
		wrap(s.readUInt32(unk2))

		float unk3;
		wrap(s.readFloat(unk3))

		float unk4;
		wrap(s.readFloat(unk4))

		int animator1;
		wrap(s.readInt32(animator1))

		uint32_t unk5;
		wrap(s.readUInt32(unk5))

		int animator2;
		wrap(s.readInt32(animator2))

		if (!_version2_0) {
			uint8_t extra[10];
			wrapBool(s.read(extra, sizeof(extra)) == (int)sizeof(extra))
		}

		for (uint32_t j = 0; j < 17; ++j) {
			readToolInfo(s);
		}

		uint32_t modToolsCount;
		wrap(s.readUInt32(modToolsCount))

		for (uint32_t j = 0; j < modToolsCount; ++j) {
			readToolInfo(s);
			core::String path;
			wrapBool(s.readString(TDStringLength, path, true))
			core::String file;
			wrapBool(s.readString(TDStringLength, file, true))
			uint32_t group;
			wrap(s.readUInt32(group))
		}

		core::String currentTool;
		wrapBool(s.readString(TDStringLength, currentTool, true))
	}

	// environment
	core::String skyBoxTexture;
	wrapBool(s.readString(TDStringLength, skyBoxTexture, true))
	Log::debug("Environment texture: %s", skyBoxTexture.c_str());

	math::Vec4f skyBoxTint;
	wrapBool(io::readVec4(s, skyBoxTint))

	float skyBoxBrightness;
	wrap(s.readFloat(skyBoxBrightness))

	float skyBoxRot;
	wrap(s.readFloat(skyBoxRot))

	math::Vec3f sunTintBrightness;
	wrapBool(io::readVec3(s, sunTintBrightness))

	math::Vec4f sunColorTint;
	wrapBool(io::readColor(s, sunColorTint))

	math::Vec3f sunDir;
	wrapBool(io::readVec3(s, sunDir))

	float sunBrightness;
	wrap(s.readFloat(sunBrightness))

	float sunSpread;
	wrap(s.readFloat(sunSpread))

	float sunLength;
	wrap(s.readFloat(sunLength))

	float sunFogScale;
	wrap(s.readFloat(sunFogScale))

	float sunGlare;
	wrap(s.readFloat(sunGlare))

	/*bool autoDir =*/s.readBool();

	math::Vec4f skyBoxConstant;
	wrapBool(io::readVec4(s, skyBoxConstant))

	float skyBoxAmbient;
	wrap(s.readFloat(skyBoxAmbient))

	float skyBoxAmbientExponent;
	wrap(s.readFloat(skyBoxAmbientExponent))

	math::Vec2f envExposure;
	wrapBool(io::readVec2(s, envExposure))

	float envBrightness;
	wrap(s.readFloat(envBrightness))

	uint8_t type;
	wrap(s.readUInt8(type))

	math::Vec4f fogColor;
	wrapBool(io::readColor(s, fogColor))

	math::Vec4f fogParameters;
	wrapBool(io::readVec4(s, fogParameters))

	float fogHeightOffset;
	wrap(s.readFloat(fogHeightOffset))

	float waterWetness;
	wrap(s.readFloat(waterWetness))

	float waterPuddleAmount;
	wrap(s.readFloat(waterPuddleAmount))

	float waterPuddleSize;
	wrap(s.readFloat(waterPuddleSize))

	float waterRain;
	wrap(s.readFloat(waterRain))

	/*bool envHighlight =*/s.readBool();

	core::String envAmbientPath;
	wrapBool(s.readString(TDStringLength, envAmbientPath, true))

	float envAmbientVolume;
	wrap(s.readFloat(envAmbientVolume))

	float envSlippery;
	wrap(s.readFloat(envSlippery))

	float envFogScale;
	wrap(s.readFloat(envFogScale))

	math::Vec4f snowDir;
	wrapBool(io::readVec4(s, snowDir))

	math::Vec2f snowAmount;
	wrapBool(io::readVec2(s, snowAmount))

	/* bool snowOnGround = */ s.readBool();

	math::Vec3f envWind;
	wrapBool(io::readVec3(s, envWind))

	float envWaterHurt;
	wrap(s.readFloat(envWaterHurt))

	core::String envLensDirt;
	wrapBool(s.readString(TDStringLength, envLensDirt, true))

	// boundary
	uint32_t vertexCount;
	wrap(s.readUInt32(vertexCount))
	for (uint32_t i = 0; i < vertexCount; ++i) {
		math::Vec2f vertex;
		wrapBool(io::readVec2(s, vertex))
	}
	float boundaryPadLeft;
	wrap(s.readFloat(boundaryPadLeft))
	float boundaryPadTop;
	wrap(s.readFloat(boundaryPadTop))
	float boundaryPadRight;
	wrap(s.readFloat(boundaryPadRight))
	float boundaryPadBottom;
	wrap(s.readFloat(boundaryPadBottom))
	float boundaryMaxHeight;
	wrap(s.readFloat(boundaryMaxHeight))

	uint32_t projectileCount;
	wrap(s.readUInt32(projectileCount))
	for (uint32_t i = 0; i < projectileCount; ++i) {
		math::Vec3f origin;
		wrapBool(io::readVec3(s, origin))
		math::Vec3f direction;
		wrapBool(io::readVec3(s, direction))
		float dist;
		wrap(s.readFloat(dist))
		float maxDist;
		wrap(s.readFloat(maxDist))
		float strength;
		wrap(s.readFloat(strength))
		uint32_t projType;
		wrap(s.readUInt32(projType))
		uint32_t playerId;
		wrap(s.readUInt32(playerId))
		/*bool impact = */ s.readBool();
	}

	uint32_t fireCount;
	wrap(s.readUInt32(fireCount))
	for (uint32_t i = 0; i < fireCount; ++i) {
		uint32_t fireShape;
		wrap(s.readUInt32(fireShape))
		math::Vec3f firePos;
		wrapBool(io::readVec3(s, firePos))
		float fireMaxTime;
		wrap(s.readFloat(fireMaxTime))
		float fireTime;
		wrap(s.readFloat(fireTime))
		/*bool firePainted =*/s.readBool();
		/*bool fireBroken =*/s.readBool();
		uint32_t fireSpawnCount;
		wrap(s.readUInt32(fireSpawnCount))
	}

	uint32_t sceneUnk2;
	wrap(s.readUInt32(sceneUnk2))

	uint32_t paletteCount;
	wrap(s.readUInt32(paletteCount))
	palettes.resize(paletteCount);
	for (uint32_t i = 0; i < paletteCount; ++i) {
		palette::Palette &palette = palettes[i];
		palette.setSize(256);
		for (int j = 0; j < 256; j++) {
			uint8_t mattype;
			wrap(s.readUInt8(mattype))
			math::Vec4f rgba;
			wrapBool(io::readVec4(s, rgba))
			palette.setColor(j, color::getRGBA(rgba));
			float reflectivity;
			wrap(s.readFloat(reflectivity))
			float shinyness;
			wrap(s.readFloat(shinyness))
			float metalness;
			wrap(s.readFloat(metalness))
			float emissive;
			wrap(s.readFloat(emissive))
			/*bool isTint =*/s.readBool();

			palette::Material material;
			if (rgba.a < 1.0f) {
				material.type = palette::MaterialType::Glass;
				material.roughness = 1.0f - shinyness;
				material.indexOfRefraction = 1.5f; // typical glass IOR
				material.setValue(palette::MaterialProperty::MaterialRoughness, material.roughness);
				material.setValue(palette::MaterialProperty::MaterialIndexOfRefraction, material.indexOfRefraction);
			} else if (emissive > 0.0f) {
				material.type = palette::MaterialType::Emit;
				int flux = 0;
				if (emissive > 100.0f)
					flux = 4;
				else if (emissive > 10.0f)
					flux = 3;
				else if (emissive > 1.0f)
					flux = 2;
				else if (emissive > 0.1f)
					flux = 1;
				float emission = emissive / math::pow(10.0f, (float)(flux - 1));
				material.emit = math::clamp(emission, 0.0f, 1.0f);
				material.flux = (float)flux;
				material.setValue(palette::MaterialProperty::MaterialEmit, material.emit);
				material.setValue(palette::MaterialProperty::MaterialFlux, material.flux);
			} else if (reflectivity > 0.0f || shinyness > 0.0f || metalness > 0.0f) {
				// Metal material
				material.type = palette::MaterialType::Metal;
				material.roughness = 1.0f - shinyness;
				material.specular = math::clamp(1.0f + reflectivity, 0.0f, 1.0f);
				material.metal = metalness;
				material.setValue(palette::MaterialProperty::MaterialRoughness, material.roughness);
				material.setValue(palette::MaterialProperty::MaterialSpecular, material.specular);
				material.setValue(palette::MaterialProperty::MaterialMetal, material.metal);
			} else {
				// Default diffuse material
				material.type = palette::MaterialType::Diffuse;
			}
			palette.setMaterial(j, material);
		}
		/*bool hasTransparent =*/s.readBool();

		// black / yellow / rgba tint indices
		s.skip(256 * 3 * sizeof(color::RGBA));
	}

	uint32_t registryCount;
	wrap(s.readUInt32(registryCount))
	// Teardown 2.3.0 prefixes the registry count with 0xffffffff.
	if (registryCount == UINT32_MAX) {
		wrap(s.readUInt32(registryCount))
	}
	for (uint32_t i = 0; i < registryCount; ++i) {
		core::String key;
		wrapBool(s.readString(TDStringLength, key, true))
		core::String value;
		wrapBool(s.readString(TDStringLength * 10, value, true))
		/*bool sync =*/s.readBool();
	}

	uint32_t topEntityCount;
	wrap(s.readUInt32(topEntityCount))
	Log::debug("%u top entities", topEntityCount);
	for (uint32_t i = 0; i < topEntityCount; ++i) {
		ctx.report("entity", (int)i, (int)topEntityCount);
		int nodeId = InvalidNodeId;
		if (!readEntity(sceneGraph, s, sceneGraph.root().id(), nodeId)) {
			Log::error("Failed to read top entity %u/%u", i, topEntityCount);
			return false;
		}
	}
	ctx.report("entity", (int)topEntityCount, (int)topEntityCount);

	sceneGraph.updateTransforms();

	return true;
}

bool TeardownFormat::readToolInfo(io::ReadStream &s) {
	/*bool enabled =*/s.readBool();
	core::String id;
	wrapBool(s.readString(TDStringLength, id, true))
	core::String name;
	wrapBool(s.readString(TDStringLength, name, true))
	math::Vec3f pos;
	math::Quatf rot;
	wrapBool(readTransform(s, pos, rot))
	float ammoPickupAmount;
	wrap(s.readFloat(ammoPickupAmount))
	if (ammoPickupAmount > 0) {
		int ammo;
		wrap(s.readInt32(ammo))
	}
	return true;
}

bool TeardownFormat::readBody(scenegraph::SceneGraph &sceneGraph, io::ReadStream &s, int parent, int &nodeId) {
	uint16_t flags;
	wrap(s.readUInt16(flags))
	math::Vec3f pos;
	math::Quatf rot;
	wrapBool(readTransform(s, pos, rot))
	math::Vec3f velocity;
	wrapBool(io::readVec3(s, velocity))
	math::Vec3f angularVelocity;
	wrapBool(io::readVec3(s, angularVelocity))
	/*bool dynamic =*/s.readBool();
	uint8_t active;
	wrap(s.readUInt8(active))
	float friction;
	wrap(s.readFloat(friction))
	uint8_t frictionMode;
	wrap(s.readUInt8(frictionMode))
	float restitution;
	wrap(s.readFloat(restitution))
	uint8_t restitutionMode;
	wrap(s.readUInt8(restitutionMode))

	// Create a Group node for the body to maintain proper scene hierarchy
	scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Group);
	pos = pos * 10.0f; // 1 position unit (meters) = 10 voxels
	setTransform(node, pos, rot);
	node.setName("Body");
	nodeId = sceneGraph.emplace(core::move(node), parent);
	return true;
}

bool TeardownFormat::readVoxels(scenegraph::SceneGraphNode &node, io::ReadStream &s) {
	uint32_t sx, sy, sz;
	wrap(s.readUInt32(sx))
	wrap(s.readUInt32(sy))
	wrap(s.readUInt32(sz))
	const uint64_t voxelCnt = (uint64_t)sx * (uint64_t)sy * (uint64_t)sz;
	if (voxelCnt > 0) {
		// Voxels are stored in their natural XYZ order from the file.
		// The shape transform already maps from local voxel space to Y-up world space.
		voxel::Region region(0, 0, 0, sx - 1, sy - 1, sz - 1);
		if (!region.isValid()) {
			Log::error("The region is invalid: %i:%i:%i", sx - 1, sy - 1, sz - 1);
			return false;
		}
		voxel::RawVolume *v = new voxel::RawVolume(region);
		node.setVolume(v);
		if (!v->valid()) {
			return false;
		}
		uint32_t encoded;
		wrap(s.readUInt32(encoded))
		// Run-length encoding: pairs of (run_length, palette_index)
		// Voxels are stored in XYZ order (X changes fastest)
		uint32_t voxelIndex = 0;
		for (uint32_t i = 0; i < encoded / 2; ++i) {
			uint8_t rl, idx;
			wrap(s.readUInt8(rl))
			wrap(s.readUInt8(idx))

			// Decode run-length encoded voxels
			const uint32_t runLength = (uint32_t)rl + 1; // run length is stored as n-1
			for (uint32_t r = 0; r < runLength && voxelIndex < voxelCnt; ++r) {
				// Convert linear index to 3D coordinates
				// data[x + sizex * (y + sizey * z)]
				const uint32_t x = voxelIndex % sx;
				const uint32_t y = (voxelIndex / sx) % sy;
				const uint32_t z = voxelIndex / (sx * sy);

				if (idx > 0) { // 0 is empty/air
					const voxel::Voxel voxel = voxel::createVoxel(voxel::VoxelType::Generic, idx);
					v->setVoxel((int)x, (int)y, (int)z, voxel);
				}
				++voxelIndex;
			}
		}
	}
	uint32_t paletteId;
	wrap(s.readUInt32(paletteId))
	if (paletteId < palettes.size()) {
		node.setPalette(palettes[paletteId]);
	}
	float scale;
	wrap(s.readFloat(scale))
	for (int i = 0; i < 8; ++i) {
		uint8_t lightMask;
		wrap(s.readUInt8(lightMask))
	}
	/*bool isDisconnected =*/s.readBool();
	return true;
}

bool TeardownFormat::readShape(scenegraph::SceneGraph &sceneGraph, io::ReadStream &s, int parent, int &nodeId) {
	uint16_t flags;
	wrap(s.readUInt16(flags))
	math::Vec3f pos;
	math::Quatf rot;
	wrapBool(readTransform(s, pos, rot))
	uint16_t shapeFlags;
	wrap(s.readUInt16(shapeFlags))
	uint8_t collisionLayer;
	wrap(s.readUInt8(collisionLayer))
	uint8_t collisionMask;
	wrap(s.readUInt8(collisionMask))
	float density;
	wrap(s.readFloat(density))
	float strength;
	wrap(s.readFloat(strength))

	uint16_t texTile;
	wrap(s.readUInt16(texTile))
	uint16_t blendTile;
	wrap(s.readUInt16(blendTile))
	float texWeight;
	wrap(s.readFloat(texWeight))
	float blendWeight;
	wrap(s.readFloat(blendWeight))
	math::Vec3f textureOffset;
	wrapBool(io::readVec3(s, textureOffset))

	float emissiveScale;
	wrap(s.readFloat(emissiveScale))
	/*bool isBroken =*/s.readBool();
	uint8_t hasVoxels;
	wrap(s.readUInt8(hasVoxels))
	scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
	wrapBool(readVoxels(node, s))
	if (hasVoxels && node.volume() != nullptr) {
		pos = pos * 10.0f; // 1 position unit (meters) = 10 voxels
		setTransform(node, pos, rot);
		node.setName("Shape");
		nodeId = sceneGraph.emplace(core::move(node), parent);
	}

	uint8_t origin;
	wrap(s.readUInt8(origin))
	uint32_t animator;
	wrap(s.readUInt32(animator))
	return true;
}

bool TeardownFormat::readLight(io::ReadStream &s) {
	/*bool enabled =*/s.readBool();
	uint8_t type;
	wrap(s.readUInt8(type))
	math::Vec3f pos;
	math::Quatf rot;
	wrapBool(readTransform(s, pos, rot))
	math::Vec4f color;
	wrapBool(io::readColor(s, color))
	float scale;
	wrap(s.readFloat(scale))
	float reach;
	wrap(s.readFloat(reach))
	float size;
	wrap(s.readFloat(size))
	float unshadowed;
	wrap(s.readFloat(unshadowed))
	float angle;
	wrap(s.readFloat(angle))
	float penumbra;
	wrap(s.readFloat(penumbra))
	float fogiter;
	wrap(s.readFloat(fogiter))
	float fogscale;
	wrap(s.readFloat(fogscale))
	float areaSize0;
	wrap(s.readFloat(areaSize0))
	float areaSize1;
	wrap(s.readFloat(areaSize1))
	float capsule;
	wrap(s.readFloat(capsule))
	math::Vec3f position;
	wrapBool(io::readVec3(s, position))
	uint8_t index;
	wrap(s.readUInt8(index))
	float flickering;
	wrap(s.readFloat(flickering))
	core::String soundPath;
	wrapBool(s.readString(TDStringLength, soundPath, true))
	float soundVol;
	wrap(s.readFloat(soundVol))
	float glare;
	wrap(s.readFloat(glare))
	core::String breakSound;
	wrapBool(s.readString(TDStringLength, breakSound, true))
	return true;
}

bool TeardownFormat::readLocation(io::ReadStream &s) {
	uint16_t flags;
	wrap(s.readUInt16(flags))
	math::Vec3f pos;
	math::Quatf rot;
	wrapBool(readTransform(s, pos, rot))
	return true;
}

static bool readWaterEffects(io::ReadStream &s) {
	uint32_t foamColorEmitMode;
	wrap(s.readUInt32(foamColorEmitMode))
	core::String foamTexture;
	wrapBool(s.readString(TDStringLength, foamTexture, true))
	float foamScale;
	wrap(s.readFloat(foamScale))
	float foamScaleLarge;
	wrap(s.readFloat(foamScaleLarge))
	float foamScaleSmall;
	wrap(s.readFloat(foamScaleSmall))

	uint32_t splashTexture;
	wrap(s.readUInt32(splashTexture))
	math::Vec4f splashColorA;
	wrapBool(io::readColor(s, splashColorA))
	math::Vec4f splashColorB;
	wrapBool(io::readColor(s, splashColorB))
	float splashAlphaA;
	wrap(s.readFloat(splashAlphaA))
	float splashAlphaB;
	wrap(s.readFloat(splashAlphaB))
	float splashEmissiveA;
	wrap(s.readFloat(splashEmissiveA))
	float splashEmissiveB;
	wrap(s.readFloat(splashEmissiveB))
	float splashDrag;
	wrap(s.readFloat(splashDrag))
	float splashStretch;
	wrap(s.readFloat(splashStretch))
	float splashLifetime;
	wrap(s.readFloat(splashLifetime))
	float splashLifetimeRnd;
	wrap(s.readFloat(splashLifetimeRnd))
	float splashGravity;
	wrap(s.readFloat(splashGravity))
	float splashGravityRnd;
	wrap(s.readFloat(splashGravityRnd))
	float splashVelocityScale;
	wrap(s.readFloat(splashVelocityScale))

	core::String splashSmall;
	wrapBool(s.readString(TDStringLength, splashSmall, true))
	core::String splashMedium;
	wrapBool(s.readString(TDStringLength, splashMedium, true))
	core::String splashLarge;
	wrapBool(s.readString(TDStringLength, splashLarge, true))
	core::String doFloat;
	wrapBool(s.readString(TDStringLength, doFloat, true))
	core::String underwater;
	wrapBool(s.readString(TDStringLength, underwater, true))

	return true;
}

bool TeardownFormat::readWater(io::ReadStream &s) {
	uint16_t flags;
	wrap(s.readUInt16(flags))
	math::Vec3f pos;
	math::Quatf rot;
	wrapBool(readTransform(s, pos, rot))
	float depth;
	wrap(s.readFloat(depth))
	float wave;
	wrap(s.readFloat(wave))
	float ripple;
	wrap(s.readFloat(ripple))
	float motion;
	wrap(s.readFloat(motion))
	float foam;
	wrap(s.readFloat(foam))
	math::Vec4f color;
	wrapBool(io::readColor(s, color))

	float ringheight;
	wrap(s.readFloat(ringheight))
	math::Vec4f pbr;
	wrapBool(io::readVec4(s, pbr))
	float drag;
	wrap(s.readFloat(drag))

	if (_version2_0) {
		uint8_t effects[1 + 25 * sizeof(float) + 1];
		wrapBool(s.read(effects, sizeof(effects)) == (int)sizeof(effects))
	} else {
		wrapBool(readWaterEffects(s))
	}

	float visibility;
	wrap(s.readFloat(visibility))
	uint32_t vertexCount;
	wrap(s.readUInt32(vertexCount))
	for (uint32_t i = 0; i < vertexCount; ++i) {
		math::Vec2f v;
		wrapBool(io::readVec2(s, v))
	}
	return true;
}

bool TeardownFormat::readRope(io::ReadStream &s) {
	math::Vec4f color;
	wrapBool(io::readColor(s, color))
	float zero;
	wrap(s.readFloat(zero))
	float strength;
	wrap(s.readFloat(strength))
	float maxStretch;
	wrap(s.readFloat(maxStretch))
	float slack;
	wrap(s.readFloat(slack))
	float segLen;
	wrap(s.readFloat(segLen))
	uint8_t active;
	wrap(s.readUInt8(active))
	uint32_t segments;
	wrap(s.readUInt32(segments))
	for (uint32_t i = 0; i < segments; ++i) {
		math::Vec3f from;
		wrapBool(io::readVec3(s, from))
		math::Vec3f to;
		wrapBool(io::readVec3(s, to))
	}
	return true;
}

bool TeardownFormat::readJoint(io::ReadStream &s) {
	uint32_t type;
	wrap(s.readUInt32(type))
	uint32_t shape0, shape1;
	wrap(s.readUInt32(shape0))
	wrap(s.readUInt32(shape1))
	math::Vec3f pos0;
	wrapBool(io::readVec3(s, pos0))
	math::Vec3f pos1;
	wrapBool(io::readVec3(s, pos1))
	math::Vec3f axis0;
	wrapBool(io::readVec3(s, axis0))
	math::Vec3f axis1;
	wrapBool(io::readVec3(s, axis1))
	/*bool connected =*/s.readBool();
	/*bool collide =*/s.readBool();
	float rotstrength;
	wrap(s.readFloat(rotstrength))
	float rotspring;
	wrap(s.readFloat(rotspring))
	math::Quatf hingeRot;
	wrapBool(io::readQuat(s, hingeRot))
	math::Vec2f limits;
	wrapBool(io::readVec2(s, limits))
	float maxvel;
	wrap(s.readFloat(maxvel))
	float strength;
	wrap(s.readFloat(strength))
	float size;
	wrap(s.readFloat(size))
	/*bool sound =*/s.readBool();
	/*bool autodisable =*/s.readBool();
	float connStrength;
	wrap(s.readFloat(connStrength))
	float disconnect;
	wrap(s.readFloat(disconnect))
	if (type == 4 /*Rope*/) {
		wrapBool(readRope(s))
	}
	return true;
}

bool TeardownFormat::readVehicle(io::ReadStream &s) {
	uint16_t flags;
	wrap(s.readUInt16(flags))
	uint32_t body;
	wrap(s.readUInt32(body))
	math::Vec3f pos1;
	math::Quatf rot1;
	wrapBool(readTransform(s, pos1, rot1))
	math::Vec3f pos2;
	math::Quatf rot2;
	wrapBool(readTransform(s, pos2, rot2))
	uint32_t wheelCount;
	wrap(s.readUInt32(wheelCount))
	for (uint32_t i = 0; i < wheelCount; ++i) {
		uint32_t tmp;
		wrap(s.readUInt32(tmp))
	}
	float topspeed;
	wrap(s.readFloat(topspeed))
	float topClamp;
	wrap(s.readFloat(topClamp))
	float spring;
	wrap(s.readFloat(spring))
	float damping;
	wrap(s.readFloat(damping))
	float accel;
	wrap(s.readFloat(accel))
	float strength;
	wrap(s.readFloat(strength))
	float friction;
	wrap(s.readFloat(friction))
	float maxSteer;
	wrap(s.readFloat(maxSteer))
	/* bool handbrake = */ s.readBool();
	float antispin;
	wrap(s.readFloat(antispin))
	float steerassist;
	wrap(s.readFloat(steerassist))
	float assistmul;
	wrap(s.readFloat(assistmul))
	float antiroll;
	wrap(s.readFloat(antiroll))
	core::String sndPath;
	wrapBool(s.readString(TDStringLength, sndPath, true))
	float sndVol;
	wrap(s.readFloat(sndVol))
	math::Vec3f camera;
	wrapBool(io::readVec3(s, camera))
	math::Vec3f player;
	wrapBool(io::readVec3(s, player))
	math::Vec3f driver_seat;
	wrapBool(io::readVec3(s, driver_seat))
	math::Vec3f exit;
	wrapBool(io::readVec3(s, exit))
	math::Vec3f propeller;
	wrapBool(io::readVec3(s, propeller))
	float difflock;
	wrap(s.readFloat(difflock))
	float health;
	wrap(s.readFloat(health))
	uint32_t mainVoxel;
	wrap(s.readUInt32(mainVoxel))
	/* braking */ s.readBool();
	float passiveBrake;
	wrap(s.readFloat(passiveBrake))
	uint32_t refCount;
	wrap(s.readUInt32(refCount))
	for (uint32_t i = 0; i < refCount; ++i) {
		uint32_t ref;
		wrap(s.readUInt32(ref))
	}
	uint32_t exhaustCount;
	wrap(s.readUInt32(exhaustCount))
	for (uint32_t i = 0; i < exhaustCount; ++i) {
		math::Vec3f pos;
		math::Quatf rot;
		wrapBool(readTransform(s, pos, rot))
		float str;
		wrap(s.readFloat(str))
	}
	uint32_t vitalCount;
	wrap(s.readUInt32(vitalCount))
	for (uint32_t i = 0; i < vitalCount; ++i) {
		uint32_t b;
		wrap(s.readUInt32(b))
		math::Vec3f pos;
		wrapBool(io::readVec3(s, pos))
		float r;
		wrap(s.readFloat(r))
		uint32_t nv;
		wrap(s.readUInt32(nv))
	}
	uint32_t animCount;
	wrap(s.readUInt32(animCount))
	for (uint32_t i = 0; i < animCount; ++i) {
		core::String name;
		wrapBool(s.readString(TDStringLength, name, true))
		math::Vec3f pos;
		math::Quatf rot;
		wrapBool(readTransform(s, pos, rot))
		uint32_t h;
		wrap(s.readUInt32(h))
	}

	uint32_t passengerCount;
	wrap(s.readUInt32(passengerCount))
	for (uint32_t i = 0; i < passengerCount; ++i) {
		int unk1[3];
		wrap(s.readInt32(unk1[0]))
		wrap(s.readInt32(unk1[1]))
		wrap(s.readInt32(unk1[2]))
		/* bool unk2 = */ s.readBool();
	}

	float bounds;
	wrap(s.readFloat(bounds))
	/* bool noroll = */ s.readBool();
	float breakth;
	wrap(s.readFloat(breakth))
	float smoke;
	wrap(s.readFloat(smoke))
	return true;
}

bool TeardownFormat::readWheel(io::ReadStream &s) {
	uint16_t flags;
	wrap(s.readUInt16(flags))
	uint32_t vehicle;
	wrap(s.readUInt32(vehicle))
	uint32_t vehicleBody;
	wrap(s.readUInt32(vehicleBody))
	uint32_t body;
	wrap(s.readUInt32(body))
	uint32_t shape;
	wrap(s.readUInt32(shape))
	uint32_t groundShape;
	wrap(s.readUInt32(groundShape))
	for (int i = 0; i < 3; ++i) {
		uint32_t v;
		wrap(s.readUInt32(v))
	}
	/* bool onGround = */ s.readBool();
	math::Vec3f pos1;
	math::Quatf rot1;
	wrapBool(readTransform(s, pos1, rot1))
	math::Vec3f pos2;
	math::Quatf rot2;
	wrapBool(readTransform(s, pos2, rot2))
	float steer;
	wrap(s.readFloat(steer))
	float drive;
	wrap(s.readFloat(drive))
	math::Vec2f travel;
	wrapBool(io::readVec2(s, travel))
	float radius;
	wrap(s.readFloat(radius))
	float width;
	wrap(s.readFloat(width))
	float angularSpeed;
	wrap(s.readFloat(angularSpeed))
	float stance;
	wrap(s.readFloat(stance))
	float verticalOffset;
	wrap(s.readFloat(verticalOffset))
	return true;
}

bool TeardownFormat::readScreen(io::ReadStream &s) {
	uint16_t flags;
	wrap(s.readUInt16(flags))
	math::Vec3f pos;
	math::Quatf rot;
	wrapBool(readTransform(s, pos, rot))
	math::Vec2f size;
	wrapBool(io::readVec2(s, size))
	float bulge;
	wrap(s.readFloat(bulge))
	uint32_t resX, resY;
	wrap(s.readUInt32(resX))
	wrap(s.readUInt32(resY))
	core::String script;
	wrapBool(s.readString(TDStringLength, script, true))
	/*bool enabled =*/s.readBool();
	/*bool interactive =*/s.readBool();
	float emissive;
	wrap(s.readFloat(emissive))
	float fxraster;
	wrap(s.readFloat(fxraster))
	float fxca;
	wrap(s.readFloat(fxca))
	float fxnoise;
	wrap(s.readFloat(fxnoise))
	float fxglitch;
	wrap(s.readFloat(fxglitch))
	return true;
}

bool TeardownFormat::readTrigger(io::ReadStream &s) {
	uint16_t flags;
	wrap(s.readUInt16(flags))
	math::Vec3f pos;
	math::Quatf rot;
	wrapBool(readTransform(s, pos, rot))
	uint32_t type;
	wrap(s.readUInt32(type))
	float sphere;
	wrap(s.readFloat(sphere))
	math::Vec3f boxSize;
	wrapBool(io::readVec3(s, boxSize))
	float polygon;
	wrap(s.readFloat(polygon))
	uint32_t vertexCount;
	wrap(s.readUInt32(vertexCount))
	for (uint32_t i = 0; i < vertexCount; ++i) {
		math::Vec2f v;
		wrapBool(io::readVec2(s, v))
	}
	core::String path;
	wrapBool(s.readString(TDStringLength, path, true))
	float ramp;
	wrap(s.readFloat(ramp))
	uint8_t stype;
	wrap(s.readUInt8(stype))
	float volume;
	wrap(s.readFloat(volume))
	return true;
}

bool TeardownFormat::readScriptCore(io::ReadStream &s) {
	uint32_t entries;
	wrap(s.readUInt32(entries))
	for (uint32_t i = 0; i < entries; ++i) {
		core::String k, v;
		wrapBool(s.readString(TDStringLength, k, true))
		wrapBool(s.readString(TDStringLength * 10, v, true))
	}

	float tick;
	wrap(s.readFloat(tick))
	float update;
	wrap(s.readFloat(update))
	/*bool unk1 = */ s.readBool();
	/*bool unk2 = */ s.readBool();

	uint32_t varCount;
	wrap(s.readUInt32(varCount))
	wrapBool(readLuaTable(s))

	uint32_t entityCount;
	wrap(s.readUInt32(entityCount))
	for (uint32_t i = 0; i < entityCount; ++i) {
		uint32_t e;
		wrap(s.readUInt32(e))
	}

	uint32_t soundCount;
	wrap(s.readUInt32(soundCount))
	for (uint32_t i = 0; i < soundCount; ++i) {
		uint32_t t;
		wrap(s.readUInt32(t))
		core::String p;
		wrapBool(s.readString(TDStringLength, p, true))
		core::String n;
		wrapBool(s.readString(TDStringLength, n, true))
	}

	uint32_t transitionCount;
	wrap(s.readUInt32(transitionCount))
	for (uint32_t i = 0; i < transitionCount; ++i) {
		core::String var;
		wrapBool(s.readString(TDStringLength, var, true))
		uint8_t trans;
		wrap(s.readUInt8(trans))
		float tt, ct, cv, tv;
		wrap(s.readFloat(tt))
		wrap(s.readFloat(ct))
		wrap(s.readFloat(cv))
		wrap(s.readFloat(tv))
	}

	uint32_t unk3Count;
	wrap(s.readUInt32(unk3Count))
	for (uint32_t i = 0; i < unk3Count; ++i) {
		uint32_t handle;
		wrap(s.readUInt32(handle))
		core::String path;
		wrapBool(s.readString(TDStringLength, path, true))
	}

	// Note: vector size type is uint16_t
	uint16_t unk4Count;
	wrap(s.readUInt16(unk4Count))
	for (uint16_t i = 0; i < unk4Count; ++i) {
		uint32_t first, second;
		wrap(s.readUInt32(first))
		wrap(s.readUInt32(second))
	}

	return true;
}

bool TeardownFormat::readScript(io::ReadStream &s) {
	uint16_t flags;
	wrap(s.readUInt16(flags))
	uint32_t unk1;
	wrap(s.readUInt32(unk1))
	core::String file;
	wrapBool(s.readString(TDStringLength, file, true))
	core::String unk2;
	wrapBool(s.readString(TDStringLength, unk2, true))
	/*bool unk3 =*/s.readBool();
	/*bool unk4 =*/s.readBool();
	bool hasServer = s.readBool();
	if (hasServer) {
		wrapBool(readScriptCore(s))
	}
	wrapBool(readScriptCore(s))
	return true;
}

bool TeardownFormat::readLuaValue(io::ReadStream &s, int typeId) {
	// lua_table.h defines the numeric values as:
	// NIL = 0, Boolean = 1, Number = 3, String = 4, Table = 5, Reference = 0xFFFFFFFB
	const uint32_t refType = 0xFFFFFFFBu;
	switch ((uint32_t)typeId) {
	case 0u: // NIL
		return true;
	case 1u: // Boolean
		(void)s.readBool();
		return true;
	case 3u: { // Number (double)
		double d;
		return s.readDouble(d) == 0;
	}
	case 4u: { // String
		core::String v;
		return s.readString(TDStringLength * 10, v, true);
	}
	case 5u: // Table
		return readLuaTable(s);
	case refType: { // Reference (signed -5 stored as 0xFFFFFFFB)
		uint32_t ref;
		return s.readUInt32(ref) == 0;
	}
	default:
		Log::error("readLuaValue: invalid type %u", typeId);
		return false;
	}
}

bool TeardownFormat::readLuaTable(io::ReadStream &s) {
	// sequence of (key_type, key, value_type, value) terminated by key_type == NIL (0)
	for (;;) {
		uint32_t keyType;
		wrap(s.readUInt32(keyType))
		if (keyType == 0u) {
			// NIL marks end
			break;
		}
		wrapBool(readLuaValue(s, (int)keyType))

		uint32_t valueType;
		wrap(s.readUInt32(valueType))
		wrapBool(readLuaValue(s, (int)valueType))
	}
	return true;
}

bool TeardownFormat::readAnimator(io::ReadStream &s) {
	uint16_t flags;
	wrap(s.readUInt16(flags))
	math::Vec3f pos;
	math::Quatf rot;
	wrapBool(readTransform(s, pos, rot))
	core::String path;
	wrapBool(s.readString(TDStringLength, path, true))
	s.readBool();

	uint32_t entries;
	wrap(s.readUInt32(entries))
	for (uint32_t i = 0; i < entries; ++i) {
		uint32_t a, b, c;
		wrap(s.readUInt32(a))
		wrap(s.readUInt32(b))
		wrap(s.readUInt32(c))
		core::String str;
		wrapBool(s.readString(TDStringLength, str, true))
	}

	wrap(s.readUInt32(entries))
	for (uint32_t i = 0; i < entries; ++i) {
		math::Vec3f p;
		math::Quatf r;
		wrapBool(readTransform(s, p, r))
		math::Vec2f v1;
		wrapBool(io::readVec2(s, v1))
		math::Vec2f v2;
		wrapBool(io::readVec2(s, v2))
		float f1, f2;
		wrap(s.readFloat(f1))
		wrap(s.readFloat(f2))
		uint8_t b1, b2;
		wrap(s.readUInt8(b1))
		wrap(s.readUInt8(b2))
		uint32_t i1, i2, i3, i4;
		wrap(s.readUInt32(i1))
		wrap(s.readUInt32(i2))
		wrap(s.readUInt32(i3))
		wrap(s.readUInt32(i4))
		math::Quatf q;
		wrapBool(io::readQuat(s, q))
		math::Vec3f v3_1, v3_2, v3_3, v3_4;
		wrapBool(io::readVec3(s, v3_1))
		wrapBool(io::readVec3(s, v3_2))
		wrapBool(io::readVec3(s, v3_3))
		wrapBool(io::readVec3(s, v3_4))
		uint32_t i5, i6;
		wrap(s.readUInt32(i5))
		wrap(s.readUInt32(i6))
	}

	wrap(s.readUInt32(entries))
	for (uint32_t i = 0; i < entries; ++i) {
		uint32_t i1;
		wrap(s.readUInt32(i1))
		math::Vec3f p2;
		math::Quatf r2;
		wrapBool(readTransform(s, p2, r2))
		float f1, f2;
		wrap(s.readFloat(f1))
		wrap(s.readFloat(f2))
		uint32_t i2, i3;
		wrap(s.readUInt32(i2))
		wrap(s.readUInt32(i3))
		uint8_t b1, b2, b3, b4;
		wrap(s.readUInt8(b1))
		wrap(s.readUInt8(b2))
		wrap(s.readUInt8(b3))
		wrap(s.readUInt8(b4))
		(void)s.readBool();
		scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
		wrapBool(readVoxels(node, s))
		// setTransform(node, p2, r2);
		// sceneGraph.emplace(core::move(node), nodeId);
	}

	wrap(s.readUInt32(entries))
	for (uint32_t i = 0; i < entries; ++i) {
		core::String str;
		wrapBool(s.readString(TDStringLength, str, true))
		uint8_t tmp[56];
		if (s.read(tmp, sizeof(tmp)) != (int)sizeof(tmp)) {
			return false;
		}
	}

	wrap(s.readUInt32(entries))
	for (uint32_t i = 0; i < entries; ++i) {
		core::String str;
		wrapBool(s.readString(TDStringLength, str, true))
		uint8_t tmp[128];
		if (s.read(tmp, sizeof(tmp)) != (int)sizeof(tmp)) {
			return false;
		}
	}

	uint32_t dummy;
	wrap(s.readUInt32(dummy))

	wrap(s.readUInt32(entries))
	for (uint32_t i = 0; i < entries; ++i) {
		if (!_version2_0) {
			core::String str;
			wrapBool(s.readString(TDStringLength, str, true))
		}
		uint8_t tmp[72];
		if (s.read(tmp, sizeof(tmp)) != (int)sizeof(tmp)) {
			return false;
		}
	}

	wrap(s.readUInt32(dummy))

	wrap(s.readUInt32(entries))
	if (entries > 0) {
		const size_t bytes = (size_t)entries * 8;
		if (s.skipDelta((int64_t)bytes) == -1) {
			return false;
		}
	}

	wrap(s.readUInt32(entries))
	for (uint32_t i = 0; i < entries; ++i) {
		core::String str;
		wrapBool(s.readString(TDStringLength, str, true))
	}

	wrap(s.readUInt32(entries))
	if (entries > 0) {
		const size_t bytes = (size_t)entries * 28;
		if (s.skipDelta((int64_t)bytes) == -1) {
			return false;
		}
	}

	wrap(s.readUInt32(entries))
	if (entries > 0) {
		const size_t bytes = (size_t)entries * 28;
		if (s.skipDelta((int64_t)bytes) == -1) {
			return false;
		}
	}

	wrap(s.readUInt32(entries))
	if (entries > 0) {
		const size_t bytes = (size_t)entries * 4;
		if (s.skipDelta((int64_t)bytes) == -1) {
			return false;
		}
	}

	wrap(s.readUInt32(entries))
	for (uint32_t i = 0; i < entries; ++i) {
		core::String str;
		wrapBool(s.readString(TDStringLength, str, true))
		math::Vec3f p3;
		math::Quatf r3;
		wrapBool(readTransform(s, p3, r3))
	}
	return true;
}

bool TeardownFormat::readRig(io::ReadStream &s) {
	uint16_t flags;
	wrap(s.readUInt16(flags))
	uint32_t locCount;
	wrap(s.readUInt32(locCount))
	for (uint32_t i = 0; i < locCount; ++i) {
		core::String tags;
		wrapBool(s.readString(TDStringLength, tags, true))
		math::Vec3f pos;
		math::Quatf rot;
		wrapBool(readTransform(s, pos, rot))
		s.readBool();
	}
	math::Vec3f pos;
	math::Quatf rot;
	wrapBool(readTransform(s, pos, rot))
	s.readBool();
	uint32_t vehicle;
	wrap(s.readUInt32(vehicle))
	uint32_t unk2;
	wrap(s.readUInt32(unk2))
	return true;
}

#undef wrap
#undef wrapBool

} // namespace voxelformat
