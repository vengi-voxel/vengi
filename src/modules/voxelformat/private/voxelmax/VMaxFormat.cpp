/**
 * @file
 */

#include "VMaxFormat.h"
#include "VMaxCompact.h"
#include "app/App.h"
#include "core/ArrayLength.h"
#include "core/Common.h"
#include "core/Log.h"
#include "core/ScopedPtr.h"
#include "core/StandardLib.h"
#include "core/StringUtil.h"
#include "core/collection/Buffer.h"
#include "core/collection/Map.h"
#include "image/Image.h"
#include "io/Archive.h"
#include "io/BufferedReadWriteStream.h"
#include "io/LZFSEReadStream.h"
#include "io/MemoryReadStream.h"
#include "io/Stream.h"
#include "io/ZipArchive.h"
#include "json/JSON.h"
#include "lzfse.h"
#include "palette/Material.h"
#include "palette/Palette.h"
#include "scenegraph/SceneGraph.h"
#include "scenegraph/SceneGraphKeyFrame.h"
#include "scenegraph/SceneGraphNode.h"
#include "scenegraph/SceneGraphNodeCamera.h"
#include "scenegraph/SceneGraphNodeProperties.h"
#include "scenegraph/SceneGraphTransform.h"
#include "voxel/Morton.h"
#include "voxel/RawVolume.h"
#include "voxel/Region.h"
#include "voxel/Voxel.h"
#include "voxelformat/Format.h"
#include "voxelformat/FormatThumbnail.h"
#include "voxelutil/VolumeVisitor.h"
#include "math/Quatf.h"
#include "math/Mat4f.h"
#include "math/Vec4f.h"
#include "math/Vec3i.h"
#include "math/Vec3f.h"
#include "math/QuatOps.h"
#include "math/Axes.h"

namespace voxelformat {

namespace vmax {

// Scene fields
constexpr const char *Version = "v";
constexpr const char *Objects = "objects";
constexpr const char *Groups = "groups";
constexpr const char *Camera = "cam";
constexpr const char *ActiveObject = "ao";
constexpr const char *ActiveGroup = "ag";
constexpr const char *ActiveFace = "af";
constexpr const char *AmbientIntensity = "aint";
constexpr const char *EnvironmentIntensity = "eint";
constexpr const char *OutlineSize = "outlinesz";
constexpr const char *Saturation = "sat";
constexpr const char *ShadowIntensity = "shadowint";
constexpr const char *Temperature = "temp";
constexpr const char *Contrast = "cont";
constexpr const char *Tint = "tint";
constexpr const char *Background = "background";
constexpr const char *SunColor = "lcolor";
constexpr const char *SunIntensity = "lint";
constexpr const char *BloomRadius = "bloombrad";
constexpr const char *BloomIntensity = "bloomint";
constexpr const char *BloomThreshold = "bloomthr";
constexpr const char *OutlineIntensity = "outlineint";
constexpr const char *NativeRenderFlag = "nrn";
constexpr const char *ScreenSpaceReflections = "ssr";

// Camera fields
constexpr const char *CameraRoll = "da";
constexpr const char *CameraPitch = "ha";
constexpr const char *CameraYaw = "wa";
constexpr const char *SunRoll = "lda";
constexpr const char *SunElevation = "lha";
constexpr const char *SunAzimuth = "lwa";
constexpr const char *CameraPanX = "px";
constexpr const char *CameraPanY = "py";
constexpr const char *CameraZoom = "z";
constexpr const char *CameraOrigin = "o";

// Object and group fields
constexpr const char *Id = "id";
constexpr const char *ParentId = "pid";
constexpr const char *Selected = "s";
constexpr const char *Hidden = "h";
constexpr const char *ObjectName = "n";
constexpr const char *GroupName = "name";
constexpr const char *ContentsFile = "data";
constexpr const char *PaletteFile = "pal";
constexpr const char *HistoryFile = "hist";
constexpr const char *Position = "t_p";
constexpr const char *Rotation = "t_r";
constexpr const char *LegacyEulerRotation = "t_a";
constexpr const char *Scale = "t_s";
constexpr const char *Alignment = "t_al";
constexpr const char *PivotAlignment = "t_pa";
constexpr const char *PivotFace = "t_pf";
constexpr const char *PivotOffset = "t_po";
constexpr const char *Index = "ind";
constexpr const char *BoundsCenter = "e_c";
constexpr const char *BoundsMin = "e_mi";
constexpr const char *BoundsMax = "e_ma";

// Vengi metadata fields
constexpr const char *Properties = "vengi_properties";
constexpr const char *NodeType = "vengi_type";

} // namespace vmax

#define jsonVec(json, key, name, obj)                                                                                  \
	if (!(json).contains(key) || !(json).get(key).isArray()) {                                                         \
		const core::String dump = (json).dump();                                                                       \
		Log::debug("Failed to parse json array '%s': %s", key, dump.c_str());                                          \
	} else {                                                                                                           \
		for (int i = 0; i < (obj).name.length(); ++i) {                                                                \
			(obj).name[i] = (json).get(key).get(i).floatVal();                                                         \
		}                                                                                                              \
	}

#define jsonInt(json, key, name, obj)                                                                                  \
	if (!(json).contains(key) || !(json).get(key).isNumberInteger()) {                                                 \
		const core::String dump = (json).dump();                                                                       \
		Log::debug("Failed to parse json integer '%s': %s", key, dump.c_str());                                        \
	} else {                                                                                                           \
		(obj).name = (json).get(key).intVal();                                                                         \
	}

#define jsonFloat(json, key, name, obj)                                                                                \
	if (!(json).contains(key)) {                                                                                       \
		const core::String dump = (json).dump();                                                                       \
		Log::debug("Failed to parse json float '%s': %s", key, dump.c_str());                                          \
	} else if ((json).get(key).isNumberFloat()) {                                                                      \
		(obj).name = (json).get(key).floatVal();                                                                       \
	} else if ((json).get(key).isNumberInteger()) {                                                                    \
		(obj).name = (float)(json).get(key).intVal();                                                                  \
	} else {                                                                                                           \
		const core::String dump = (json).dump();                                                                       \
		Log::debug("Failed to parse json float '%s': %s", key, dump.c_str());                                          \
	}

#define jsonBool(json, key, name, obj)                                                                                 \
	if (!(json).contains(key) || !(json).get(key).isBool()) {                                                          \
		const core::String dump = (json).dump();                                                                       \
		Log::debug("Failed to parse json bool '%s': %s", key, dump.c_str());                                           \
	} else {                                                                                                           \
		(obj).name = (json).get(key).boolVal();                                                                        \
	}

#define jsonString(json, key, name, obj)                                                                               \
	if (!(json).contains(key) || !(json).get(key).isString()) {                                                        \
		const core::String dump = (json).dump();                                                                       \
		Log::debug("Failed to parse json string '%s': %s", key, dump.c_str());                                         \
	} else {                                                                                                           \
		(obj).name = (json).get(key).str().c_str();                                                                    \
	}

#define wrap(action)                                                                                                   \
	if ((action) == -1) {                                                                                              \
		Log::error("Error: Failed to execute " CORE_STRINGIFY(action) " (line %i)", (int)__LINE__);                    \
		return false;                                                                                                  \
	}

// Swap Y and Z between VoxelMax (Z-up) and vengi (Y-up). This is its own inverse.
static math::Vec3f vmaxAxes(const math::Vec3f &v) {
	return math::Vec3f(v.x, v.z, v.y);
}

static math::Quatf vmaxAxisAngleToQuat(const math::Vec4f &t_r) {
	const math::Vec3f axis = vmaxAxes(math::Vec3f(t_r));
	// (x,y,z)->(x,z,y) has det -1, so R conjugates as R(C*axis, -angle).
	const float angle = -t_r.w;
	const float len2 = math::dot(axis, axis);
	if (len2 <= 1.0e-12f || math::abs(angle) <= 1.0e-8f) {
		return math::Quatf(1.0f, 0.0f, 0.0f, 0.0f);
	}
	return math::angleAxis(angle, axis / math::sqrt(len2));
}

static core::String vmaxPaletteFileForContents(const core::String &contentsPath) {
	const core::String name = core::string::extractFilenameWithExtension(contentsPath);
	int idx = 0;
	if (SDL_sscanf(name.c_str(), "contents%i.", &idx) == 1 && idx > 0) {
		return core::String::format("palette%i.png", idx);
	}
	return "palette.png";
}

static core::String vmaxPaletteSettingsFile(const core::String &paletteName) {
	return core::string::stripExtension(paletteName) + ".settings.vmaxpsb";
}

static bool vmaxHasPalette(const io::ArchivePtr &archive, const core::String &path) {
	return archive->exists(path) || archive->exists(vmaxPaletteSettingsFile(path));
}

static core::String vmaxJoin(const core::String &dir, const core::String &name) {
	if (name.empty()) {
		return name;
	}
	if (dir.empty()) {
		return name;
	}
	return core::string::path(dir, name);
}

static void vmaxLoadProperties(const json::Json &json, scenegraph::SceneGraphNodeProperties &properties) {
	const json::Json props = json.get(vmax::Properties);
	if (!props.isObject()) {
		return;
	}
	for (auto iter = props.begin(); iter != props.end(); ++iter) {
		if ((*iter).isString()) {
			properties.put(iter.key(), (*iter).str());
		}
	}
}

// Try LZFSE first (VoxelMax decoder rule), then fall back to raw bplist.
// Uncompressed files usually start with bplist00; compressed LZFSE blocks use bvx2.
static util::BinaryPList vmaxReadPlist(io::SeekableReadStream &stream) {
	char magic[8];
	const int64_t start = stream.pos();
	if (stream.read(magic, sizeof(magic)) != sizeof(magic) || stream.seek(start) == -1) {
		return {};
	}
	if (core_memcmp(magic, "bplist00", sizeof(magic)) != 0) {
		io::LZFSEReadStream decoded(stream);
		if (decoded.size() > 0) {
			const util::BinaryPList plist = util::BinaryPList::parse(decoded);
			if (plist.valid()) {
				return plist;
			}
		}
		if (stream.seek(start) == -1) {
			return {};
		}
	}
	return util::BinaryPList::parse(stream);
}

static math::Vec4f vmaxEulerToAxisAngle(const math::Vec3f &euler) {
	const math::Quatf q(euler);
	const float angle = math::angle(q);
	if (math::abs(angle) <= 1.0e-8f) {
		return math::Vec4f(0.0f, 0.0f, 1.0f, 0.0f);
	}
	return math::Vec4f(math::axis(q), angle);
}

static void vmaxParseAxisAngleOrEuler(const json::Json &obj, math::Vec4f &t_r) {
	if (obj.contains(vmax::Rotation) && obj.get(vmax::Rotation).isArray()) {
		const json::Json &arr = obj.get(vmax::Rotation);
		for (int i = 0; i < 4 && i < (int)arr.size(); ++i) {
			t_r[i] = arr.get(i).floatVal();
		}
		return;
	}
	// Legacy SceneKit Euler radians fallback when t_r is absent.
	if (obj.contains(vmax::LegacyEulerRotation) && obj.get(vmax::LegacyEulerRotation).isArray()) {
		const json::Json &arr = obj.get(vmax::LegacyEulerRotation);
		math::Vec3f euler(0.0f);
		for (int i = 0; i < 3 && i < (int)arr.size(); ++i) {
			euler[i] = arr.get(i).floatVal();
		}
		t_r = vmaxEulerToAxisAngle(euler);
	}
}

static bool vmaxPlistNumber(const util::BinaryPList &value, double &out) {
	if (value.isReal()) {
		out = value.asReal();
		return true;
	}
	if (value.isInt()) {
		out = (double)value.asInt();
		return true;
	}
	return false;
}

// encodes as '0'..'8'. material index '1'..'8' map to voxel bytes 0..7.
static bool vmaxParseLayerIndex(const util::BinaryPList &value, int &layer) {
	if (value.isString()) {
		const core::String &s = value.asString();
		if (s.size() == 1u) {
			const char c = s.c_str()[0];
			if (c >= '1' && c <= '8') {
				layer = (int)(c - '1');
				return true;
			}
		}
		return false;
	}
	if (value.isInt()) {
		const int v = (int)value.asInt();
		if (v >= 1 && v <= 8) {
			layer = v - 1;
			return true;
		}
	}
	return false;
}

// NSFileWrapper packages are a directory (Name.vmax/) or a zip. scene.json is the catalog.
static bool vmaxIsPackage(const io::ArchivePtr &archive, const core::String &filename, core::String &packageDir) {
	const core::String dirScene = vmaxJoin(filename, "scene.json");
	if (archive->exists(dirScene)) {
		packageDir = filename;
		return true;
	}
	if (core::string::extractExtension(filename) == "vmaxb") {
		const core::String dir = core::string::extractDir(filename);
		if (archive->exists(vmaxJoin(dir, "scene.json"))) {
			packageDir = dir;
			return true;
		}
	}
	return false;
}

void VMaxFormat::applySceneTransform(scenegraph::SceneGraphNode &node, const math::Vec3f &t_p, const math::Vec4f &t_r,
									 const math::Vec3f &t_s) const {
	applySceneTransform(node, t_p, t_r, t_s, math::Vec3f(0.0f));
}

void VMaxFormat::applySceneTransform(scenegraph::SceneGraphNode &node, const math::Vec3f &t_p, const math::Vec4f &t_r,
									 const math::Vec3f &t_s, const math::Vec3f &volumeMins) const {
	scenegraph::SceneGraphTransform transform;
	// VoxelMax uses T * R * S from t_p/t_r/t_s and applies that matrix on the parent chain.
	// Decoder stores e_c but does not fold it into the matrix.
	// Voxels stay in the 256 work-area; crop + T(volumeMins) restores those coords.
	// vmaxAxes is (x,z,y) (det -1); vmaxAxisAngleToQuat uses -t_r.w so R conjugates.
	const math::Mat4f local = math::translate(math::Mat4f(1.0f), vmaxAxes(t_p)) *
							math::mat4_cast(vmaxAxisAngleToQuat(t_r)) *
							math::scale(math::Mat4f(1.0f), vmaxAxes(t_s)) *
							math::translate(math::Mat4f(1.0f), volumeMins);
	transform.setLocalMatrix(local);
	const scenegraph::KeyFrameIndex keyFrameIdx = 0;
	node.setTransform(keyFrameIdx, transform);
}

void VMaxFormat::applySceneMetadata(scenegraph::SceneGraph &sceneGraph, const VMaxScene &scene) const {
	scenegraph::SceneGraphNode &root = sceneGraph.node(sceneGraph.root().id());
	root.addProperties(scene.properties);
	root.setProperty(scenegraph::PropSunShadows, scene.shadowint > 0.0f);
	root.setProperty(scenegraph::PropSunIntensity, scene.lint);
	root.setProperty(scenegraph::PropSunColor, scene.lcolor);
	root.setProperty(scenegraph::PropSunElevation, scene.cam.lha);
	root.setProperty(scenegraph::PropSunAzimuth, scene.cam.lwa);
	root.setProperty("background", scene.background);
	root.setProperty("vmax_v", (uint32_t)scene.v);
	root.setProperty("vmax_sat", scene.sat);
	root.setProperty("vmax_cont", scene.cont);
	root.setProperty("vmax_tint", scene.tint);
	root.setProperty("vmax_temp", scene.temp);
	root.setProperty("vmax_aint", scene.aint);
	root.setProperty("vmax_eint", scene.eint);
	root.setProperty("vmax_shadowint", scene.shadowint);
	root.setProperty("vmax_bloomint", scene.bloomint);
	root.setProperty("vmax_bloomthr", scene.bloomthr);
	root.setProperty("vmax_bloombrad", scene.bloombrad);
	root.setProperty("vmax_outlineint", scene.outlineint);
	root.setProperty("vmax_outlinesz", scene.outlinesz);
	root.setProperty("vmax_ssr", scene.ssr);
	root.setProperty("vmax_nrn", scene.nrn);
	if (!scene.af.empty()) {
		root.setProperty("vmax_af", scene.af);
	}
}

void VMaxFormat::addSceneCamera(scenegraph::SceneGraph &sceneGraph, const VMaxCamera &cam) const {
	// Stick camera: look-at o with pan (px,py), orbit by wa/ha/da (radians), distance z.
	// MagicaVoxel-style view matrix after Z-up remap; yaw sign matches their (pitch,-yaw,roll).
	const math::Vec3f target = vmaxAxes(cam.o) + math::Vec3f(cam.px, 0.0f, cam.py);
	const math::Quatf quat(math::Vec3f(cam.ha, -cam.wa, cam.da));
	const float distance = cam.z > 0.0f ? cam.z : 512.0f;
	const math::Vec3f forward = math::conjugate(quat) * math::forward();
	const math::Vec3f position = target - forward * distance;
	const math::Mat4f viewMatrix = math::translate(math::mat4_cast(quat), -position);

	scenegraph::SceneGraphNodeCamera camNode;
	camNode.setName("Camera");
	scenegraph::SceneGraphTransform transform;
	transform.setWorldMatrix(viewMatrix);
	camNode.setTransform(0, transform);
	camNode.setPerspective();
	camNode.setFieldOfView(45);
	camNode.setNearPlane(0.1f);
	camNode.setFarPlane(core_max(distance * 4.0f, 256.0f));
	camNode.setProperty("vmax_wa", cam.wa);
	camNode.setProperty("vmax_ha", cam.ha);
	camNode.setProperty("vmax_da", cam.da);
	camNode.setProperty("vmax_z", distance);
	sceneGraph.emplace(core::move(camNode), sceneGraph.root().id());
}

void VMaxFormat::reparentByParentUUID(scenegraph::SceneGraph &sceneGraph) const {
	// Objects may reference a parent that appears later in scene.json; fix after all nodes exist.
	core::DynamicArray<int> nodeIds;
	for (auto iter = sceneGraph.begin(scenegraph::SceneGraphNodeType::All); iter != sceneGraph.end(); ++iter) {
		nodeIds.push_back((*iter).id());
	}
	for (int nodeId : nodeIds) {
		if (!sceneGraph.hasNode(nodeId)) {
			continue;
		}
		scenegraph::SceneGraphNode &node = sceneGraph.node(nodeId);
		const core::String &parentUUID = node.property(scenegraph::PropParentUUID);
		if (parentUUID.empty()) {
			continue;
		}
		scenegraph::SceneGraphNode *parent = sceneGraph.findNodeByUUID(core::UUID(parentUUID));
		if (parent == nullptr) {
			Log::warn("Could not reparent node %s to %s", node.uuid().str().c_str(), parentUUID.c_str());
			continue;
		}
		if (sceneGraph.parentId(node) == parent->id()) {
			continue;
		}
		if (!sceneGraph.changeParent(node.id(), parent->id(), scenegraph::NodeMoveFlag::None)) {
			Log::warn("Failed to reparent node %s", node.uuid().str().c_str());
		}
	}
}

void VMaxFormat::applyActiveNode(scenegraph::SceneGraph &sceneGraph, const VMaxScene &scene) const {
	if (!scene.ao.empty()) {
		const core::UUID id(scene.ao);
		if (id.isValid() && sceneGraph.setActiveNode(id)) {
			return;
		}
	}
	if (!scene.ag.empty()) {
		const core::UUID id(scene.ag);
		if (id.isValid() && sceneGraph.setActiveNode(id)) {
			return;
		}
	}
	for (const VMaxObject &obj : scene.objects) {
		if (obj.s && obj.id.isValid() && sceneGraph.setActiveNode(obj.id)) {
			return;
		}
	}
	for (const VMaxGroup &group : scene.groups) {
		if (group.s && group.id.isValid() && sceneGraph.setActiveNode(group.id)) {
			return;
		}
	}
}

bool VMaxFormat::loadAnimations(const io::ArchivePtr &archive, const core::String &packageDir,
								scenegraph::SceneGraph &sceneGraph) const {
	const core::String path = vmaxJoin(packageDir, "animations.vmaxa");
	if (!archive->exists(path)) {
		return false;
	}
	core::ScopedPtr<io::SeekableReadStream> stream(archive->readStream(path));
	if (!stream) {
		return false;
	}
	core::String jsonStr;
	if (!stream->readString((int)stream->remaining(), jsonStr)) {
		return false;
	}
	const json::Json root = json::Json::parse(jsonStr.c_str());
	if (!root.isObject() || !root.contains("clips") || !root.get("clips").isArray()) {
		Log::warn("Invalid VoxelMax animations file %s", path.c_str());
		return false;
	}
	const json::Json &clips = root.get("clips");
	bool loaded = false;
	for (int clipIdx = 0; clipIdx < clips.size(); ++clipIdx) {
		const json::Json &clip = clips.get(clipIdx);
		if (!clip.isObject()) {
			continue;
		}
		const core::String clipName =
			clip.contains("name") && clip.get("name").isString() ? clip.get("name").str().c_str() : "Animation";
		float frameRate = 24.0f;
		if (clip.contains("frameRate") && clip.get("frameRate").isNumber()) {
			frameRate = clip.get("frameRate").floatVal();
			if (frameRate < 1.0f) {
				frameRate = 1.0f;
			} else if (frameRate > 120.0f) {
				frameRate = 120.0f;
			}
		}
		if (!clip.contains("tracks") || !clip.get("tracks").isArray()) {
			continue;
		}
		sceneGraph.addAnimation(clipName);
		const json::Json &tracks = clip.get("tracks");
		for (int trackIdx = 0; trackIdx < tracks.size(); ++trackIdx) {
			const json::Json &track = tracks.get(trackIdx);
			if (!track.isObject() || !track.contains("targetID") || !track.contains("channel") ||
				!track.contains("keyframes")) {
				continue;
			}
			const core::UUID targetId(track.get("targetID").str().c_str());
			scenegraph::SceneGraphNode *node = sceneGraph.findNodeByUUID(targetId);
			if (node == nullptr) {
				Log::debug("Animation track target %s not found", track.get("targetID").str().c_str());
				continue;
			}
			const core::String channel = track.get("channel").str().c_str();
			const json::Json &keys = track.get("keyframes");
			if (!keys.isArray()) {
				continue;
			}
			// Capture rest before switching: addAnimation() seeds an identity keyframe.
			const math::Vec3f restTranslation = node->transform(0).localTranslation();
			const math::Quatf restOrientation = node->transform(0).localOrientation();
			const math::Vec3f restScale = node->transform(0).localScale();
			node->addAnimation(clipName);
			node->setAnimation(clipName);
			for (int keyIdx = 0; keyIdx < keys.size(); ++keyIdx) {
				const json::Json &key = keys.get(keyIdx);
				if (!key.isObject() || !key.contains("time") || !key.contains("value")) {
					continue;
				}
				const float time = key.get("time").floatVal();
				const scenegraph::FrameIndex frameIdx = (scenegraph::FrameIndex)(time * frameRate + 0.5f);
				scenegraph::KeyFrameIndex kfIdx = node->addKeyFrame(frameIdx);
				if (kfIdx == InvalidKeyFrame) {
					kfIdx = node->keyFrameForFrame(frameIdx);
				}
				if (kfIdx == InvalidKeyFrame) {
					continue;
				}
				scenegraph::SceneGraphKeyFrame &kf = node->keyFrame(kfIdx);
				kf.interpolation = scenegraph::InterpolationType::Linear;
				if (key.contains("interpolation") && key.get("interpolation").isString()) {
					const core::String interp = key.get("interpolation").str().c_str();
					if (interp == "step") {
						kf.interpolation = scenegraph::InterpolationType::Instant;
					} else if (interp == "catmullrom") {
						kf.interpolation = scenegraph::InterpolationType::CatmullRom;
					} else if (interp == "bezier") {
						kf.interpolation = scenegraph::InterpolationType::CubicBezier;
					}
				}
				scenegraph::SceneGraphTransform &transform = kf.transform();
				transform.setLocalTranslation(restTranslation);
				transform.setLocalOrientation(restOrientation);
				transform.setLocalScale(restScale);
				const json::Json &value = key.get("value");
				if (channel == "position" && value.contains("vector3")) {
					const json::Json &v = value.get("vector3");
					const math::Vec3f offset(v.get("x").floatVal(), v.get("y").floatVal(), v.get("z").floatVal());
					transform.setLocalTranslation(restTranslation + vmaxAxes(offset));
				} else if (channel == "scale" && value.contains("vector3")) {
					const json::Json &v = value.get("vector3");
					const math::Vec3f scale(v.get("x").floatVal(), v.get("y").floatVal(), v.get("z").floatVal());
					transform.setLocalScale(restScale * vmaxAxes(scale));
				} else if (channel == "rotation" && value.contains("vector3")) {
					// Euler degrees, composed Rz*Ry*Rx, additive to rest.
					const json::Json &v = value.get("vector3");
					const math::Vec3f deg(v.get("x").floatVal(), v.get("y").floatVal(), v.get("z").floatVal());
					const math::Vec3f rad = math::radians(vmaxAxes(deg));
					const math::Quatf delta = math::Quatf(rad);
					transform.setLocalOrientation(math::normalize(restOrientation * delta));
				} else if (channel == "rotation" && value.contains("quaternion")) {
					const json::Json &v = value.get("quaternion");
					const math::Quatf q(v.get("w").floatVal(), v.get("x").floatVal(), v.get("y").floatVal(),
										v.get("z").floatVal());
					transform.setLocalOrientation(math::normalize(q));
				} else if (channel == "visibility" && value.contains("boolean")) {
					node->setVisible(value.get("boolean").boolVal());
				}
				loaded = true;
			}
		}
		if (loaded) {
			sceneGraph.setAnimation(clipName);
		}
	}
	return loaded;
}

bool VMaxFormat::loadSceneJson(const io::ArchivePtr &archive, VMaxScene &scene,
							   const core::String &sceneJsonPath) const {
	core::ScopedPtr<io::SeekableReadStream> stream(archive->readStream(sceneJsonPath));
	if (!stream) {
		Log::error("Failed to load %s", sceneJsonPath.c_str());
		return false;
	}

	core::String jsonStr;
	stream->readString(stream->size(), jsonStr);
	json::Json json = json::Json::parse(jsonStr);
	if (json.isNull()) {
		Log::error("Failed to parse the json");
		return false;
	}

	vmaxLoadProperties(json, scene.properties);
	jsonString(json, vmax::ActiveObject, ao, scene);
	jsonString(json, vmax::ActiveGroup, ag, scene);
	jsonString(json, vmax::ActiveFace, af, scene);
	jsonFloat(json, vmax::AmbientIntensity, aint, scene);
	jsonFloat(json, vmax::EnvironmentIntensity, eint, scene);
	jsonFloat(json, vmax::OutlineSize, outlinesz, scene);
	jsonFloat(json, vmax::Saturation, sat, scene);
	jsonFloat(json, vmax::ShadowIntensity, shadowint, scene);
	jsonFloat(json, vmax::Temperature, temp, scene);
	jsonFloat(json, vmax::Contrast, cont, scene);
	jsonFloat(json, vmax::Tint, tint, scene);
	jsonString(json, vmax::Background, background, scene);
	jsonString(json, vmax::SunColor, lcolor, scene);
	jsonFloat(json, vmax::BloomRadius, bloombrad, scene);
	jsonFloat(json, vmax::BloomIntensity, bloomint, scene);
	jsonFloat(json, vmax::BloomThreshold, bloomthr, scene);
	jsonInt(json, vmax::Version, v, scene);
	jsonFloat(json, vmax::OutlineIntensity, outlineint, scene);
	jsonBool(json, vmax::NativeRenderFlag, nrn, scene);
	jsonBool(json, vmax::ScreenSpaceReflections, ssr, scene);
	jsonFloat(json, vmax::SunIntensity, lint, scene);

	if (json.contains(vmax::Camera) && json.get(vmax::Camera).isObject()) {
		const json::Json cam = json.get(vmax::Camera);
		jsonFloat(cam, vmax::CameraRoll, da, scene.cam);
		jsonFloat(cam, vmax::CameraPitch, ha, scene.cam);
		jsonFloat(cam, vmax::CameraYaw, wa, scene.cam);
		jsonFloat(cam, vmax::SunRoll, lda, scene.cam);
		jsonFloat(cam, vmax::SunElevation, lha, scene.cam);
		jsonFloat(cam, vmax::SunAzimuth, lwa, scene.cam);
		jsonFloat(cam, vmax::CameraPanX, px, scene.cam);
		jsonFloat(cam, vmax::CameraPanY, py, scene.cam);
		jsonFloat(cam, vmax::CameraZoom, z, scene.cam);
		jsonVec(cam, vmax::CameraOrigin, o, scene.cam);
	}

	if (!json.contains(vmax::Objects) || !json.get(vmax::Objects).isArray()) {
		Log::error("Failed to parse the scene json - expected an array of objects");
		return false;
	}
	const json::Json objects = json.get(vmax::Objects);
	for (const json::Json &obj : objects) {
		VMaxObject o;
		vmaxLoadProperties(obj, o.properties);
		jsonBool(obj, vmax::Selected, s, o);
		jsonBool(obj, vmax::Hidden, h, o);
		jsonString(obj, vmax::ObjectName, n, o);
		jsonString(obj, vmax::ContentsFile, data, o);
		jsonString(obj, vmax::PaletteFile, pal, o);
		jsonString(obj, vmax::ParentId, pid, o);
		jsonString(obj, vmax::HistoryFile, hist, o);
		jsonString(obj, vmax::Id, id, o);
		jsonString(obj, vmax::Alignment, t_al, o);
		jsonString(obj, vmax::PivotAlignment, t_pa, o);
		jsonString(obj, vmax::PivotOffset, t_po, o);
		jsonString(obj, vmax::PivotFace, t_pf, o);
		jsonVec(obj, vmax::Index, ind, o);
		jsonVec(obj, vmax::BoundsCenter, e_c, o);
		jsonVec(obj, vmax::BoundsMin, e_mi, o);
		jsonVec(obj, vmax::BoundsMax, e_ma, o);
		jsonVec(obj, vmax::Position, t_p, o);
		jsonVec(obj, vmax::Scale, t_s, o);
		vmaxParseAxisAngleOrEuler(obj, o.t_r);
		if (o.n.empty() && !o.data.empty()) {
			o.n = core::string::extractFilename(o.data);
		}
		scene.objects.push_back(o);
	}

	if (json.contains(vmax::Groups) && json.get(vmax::Groups).isArray()) {
		const json::Json groups = json.get(vmax::Groups);
		for (const json::Json &obj : groups) {
			VMaxGroup o;
			vmaxLoadProperties(obj, o.properties);
			const core::String type = obj.strVal(vmax::NodeType, "");
			if (type == "camera") {
				o.type = scenegraph::SceneGraphNodeType::Camera;
			} else if (type == "point") {
				o.type = scenegraph::SceneGraphNodeType::Point;
			}
			jsonBool(obj, vmax::Selected, s, o);
			jsonBool(obj, vmax::Hidden, h, o);
			jsonString(obj, vmax::GroupName, name, o);
			jsonString(obj, vmax::ParentId, pid, o);
			jsonString(obj, vmax::Id, id, o);
			jsonVec(obj, vmax::BoundsCenter, e_c, o);
			jsonVec(obj, vmax::BoundsMin, e_mi, o);
			jsonVec(obj, vmax::BoundsMax, e_ma, o);
			jsonVec(obj, vmax::Position, t_p, o);
			jsonVec(obj, vmax::Scale, t_s, o);
			vmaxParseAxisAngleOrEuler(obj, o.t_r);
			scene.groups.push_back(o);
		}
	}

	return true;
}

bool VMaxFormat::loadScenePackage(const io::ArchivePtr &archive, const core::String &packageDir,
								  scenegraph::SceneGraph &sceneGraph, const LoadContext &ctx) {
	VMaxScene scene;
	if (!loadSceneJson(archive, scene, vmaxJoin(packageDir, "scene.json"))) {
		return false;
	}

	Log::debug("Load %i scene objects", (int)scene.objects.size());
	Log::debug("Load %i scene groups", (int)scene.groups.size());
	applySceneMetadata(sceneGraph, scene);
	bool storedCamera = false;
	for (const VMaxGroup &group : scene.groups) {
		storedCamera |= group.type == scenegraph::SceneGraphNodeType::Camera;
	}
	if (!storedCamera) {
		addSceneCamera(sceneGraph, scene.cam);
	}
	for (VMaxObject &obj : scene.objects) {
		obj.data = vmaxJoin(packageDir, obj.data);
		obj.pal = vmaxJoin(packageDir, obj.pal);
	}
	for (size_t i = 0; i < scene.groups.size(); ++i) {
		ctx.report("group", (int)i, (int)scene.groups.size());
		if (stopExecution()) {
			return false;
		}
		const VMaxGroup &obj = scene.groups[i];
		scenegraph::SceneGraphNode node(obj.type, obj.id);
		node.addProperties(obj.properties);
		node.setName(obj.name);
		applySceneTransform(node, obj.t_p, obj.t_r, obj.t_s);
		node.setVisible(!obj.h);
		node.setProperty("vmax_selected", obj.s);
		if (obj.pid.isValid()) {
			node.setProperty(scenegraph::PropParentUUID, obj.pid.str());
		}
		if (sceneGraph.emplace(core::move(node)) == InvalidNodeId) {
			const core::String uuidStr = obj.id.str();
			Log::error("Failed to add group %s to the scene graph", uuidStr.c_str());
			return false;
		}
	}
	ctx.report("group", (int)scene.groups.size(), (int)scene.groups.size());
	for (size_t i = 0; i < scene.objects.size(); ++i) {
		ctx.report("object", (int)i, (int)scene.objects.size());
		if (stopExecution()) {
			return false;
		}
		const VMaxObject &obj = scene.objects[i];
		if (obj.data.empty()) {
			Log::error("Scene object %i has no contents path", (int)i);
			return false;
		}

		palette::Palette vmaxPalette;
		VmaxLayerMaterials layers;
		if (!loadPaletteFromArchive(archive, obj.pal, vmaxPalette, ctx, layers)) {
			core::ScopedPtr<io::SeekableReadStream> contents(archive->readStream(obj.data));
			if (!contents || !loadPaletteFromVmaxb(*contents, vmaxPalette, layers)) {
				Log::error("Failed to load palette for object %s", obj.n.c_str());
				return false;
			}
		}
		if (!loadObjectFromArchive(obj.data, archive, sceneGraph, ctx, obj, vmaxPalette, layers)) {
			Log::error("Failed to load object %s", obj.n.c_str());
			return false;
		}
		Log::debug("Load scene object %i of %i", (int)i, (int)scene.objects.size());
	}
	ctx.report("object", (int)scene.objects.size(), (int)scene.objects.size());
	reparentByParentUUID(sceneGraph);
	applyActiveNode(sceneGraph, scene);
	if (!loadAnimations(archive, packageDir, sceneGraph)) {
		Log::debug("No VoxelMax animations loaded from %s", packageDir.c_str());
	}
	return true;
}

bool VMaxFormat::loadGroupsPalette(const core::String &filename, const io::ArchivePtr &archive,
								   scenegraph::SceneGraph &sceneGraph, palette::Palette &palette,
								   const LoadContext &ctx) {
	core::String packageDir;
	if (vmaxIsPackage(archive, filename, packageDir)) {
		Log::debug("Load VoxelMax package from %s", vmaxJoin(packageDir, "scene.json").c_str());
		return loadScenePackage(archive, packageDir, sceneGraph, ctx);
	}

	const core::String &ext = core::string::extractExtension(filename);
	const bool onlyOneObject = ext == "vmaxb";
	if (onlyOneObject) {
		core::ScopedPtr<io::SeekableReadStream> stream(archive->readStream(filename));
		if (!stream) {
			Log::error("Could not load file %s", filename.c_str());
			return false;
		}
		palette::Palette vmaxPalette;
		VmaxLayerMaterials layers;
		const core::String palFile = vmaxPaletteFileForContents(filename);
		const core::String palPath = vmaxJoin(core::string::extractDir(filename), palFile);
		Log::debug("Standalone vmaxb palette: %s", palPath.c_str());
		bool paletteLoaded = vmaxHasPalette(archive, palPath) &&
			loadPaletteFromArchive(archive, palPath, vmaxPalette, ctx, layers);
		if (!paletteLoaded && palPath != palFile && vmaxHasPalette(archive, palFile)) {
			paletteLoaded = loadPaletteFromArchive(archive, palFile, vmaxPalette, ctx, layers);
		}
		if (!paletteLoaded) {
			if (stream->seek(0) == -1 || !loadPaletteFromVmaxb(*stream, vmaxPalette, layers)) {
				return false;
			}
			if (stream->seek(0) == -1) {
				return false;
			}
		}
		VMaxObject obj;
		obj.data = core::string::extractFilenameWithExtension(filename);
		if (!loadObject(filename, stream, sceneGraph, ctx, obj, vmaxPalette, layers)) {
			Log::error("Failed to load object %s", obj.n.c_str());
			return false;
		}
		return true;
	}

	core::ScopedPtr<io::SeekableReadStream> stream(archive->readStream(filename));
	if (!stream) {
		Log::error("Could not load file %s", filename.c_str());
		return false;
	}
	io::ArchivePtr zipArchive = io::openZipArchive(stream);
	if (!zipArchive) {
		Log::error("Failed to open VoxelMax archive %s", filename.c_str());
		return false;
	}
	// Spec: scene.json is at the zip root, or inside one top-level *.vmax/ folder.
	core::String zipPackageDir;
	if (!zipArchive->exists("scene.json")) {
		io::ArchiveFiles files;
		zipArchive->list("", files, "");
		for (const io::FilesystemEntry &file : files) {
			const core::String &path = file.fullPath.empty() ? file.name : file.fullPath;
			if (core::string::extractFilenameWithExtension(path) == "scene.json") {
				zipPackageDir = core::string::extractDir(path);
				break;
			}
		}
		if (zipPackageDir.empty()) {
			Log::error("No scene.json found in VoxelMax archive %s", filename.c_str());
			return false;
		}
	}
	return loadScenePackage(zipArchive, zipPackageDir, sceneGraph, ctx);
}

bool VMaxFormat::loadObjectFromArchive(const core::String &filename, const io::ArchivePtr &archive,
									   scenegraph::SceneGraph &sceneGraph, const LoadContext &ctx,
									   const VMaxObject &obj, const palette::Palette &palette,
									   const VmaxLayerMaterials &layers) const {
	if (obj.data.empty()) {
		Log::error("Empty object contents path");
		return false;
	}
	core::ScopedPtr<io::SeekableReadStream> data(archive->readStream(obj.data));
	if (!data) {
		Log::error("Failed to load %s", obj.data.c_str());
		return false;
	}
	if (data->seek(0) == -1) {
		Log::error("Failed to seek to the beginning of the sub stream");
		return false;
	}
	return loadObject(filename, data, sceneGraph, ctx, obj, palette, layers);
}

bool VMaxFormat::loadObject(const core::String &filename, io::SeekableReadStream* data, scenegraph::SceneGraph &sceneGraph, const LoadContext &ctx,
							const VMaxObject &obj, const palette::Palette &palette, const VmaxLayerMaterials &layers) const {
	io::BufferedReadWriteStream fileBytes(*data, data->remaining());
	const uint8_t *raw = fileBytes.getBuffer();
	const size_t rawSize = (size_t)fileBytes.size();
	util::BinaryPList plist;
	core::DynamicArray<vmaxcompact::Snapshot> compactSnapshots;
	const bool compactFile = vmaxcompact::isCompact(raw, rawSize) || vmaxcompact::isLegacyVxc(raw, rawSize);
	if (compactFile) {
		core::Buffer<uint8_t> metadata;
		if (!vmaxcompact::readContents(raw, rawSize, metadata, compactSnapshots)) {
			return false;
		}
		io::MemoryReadStream metaStream(metadata.data(), metadata.size());
		plist = util::BinaryPList::parse(metaStream);
	} else {
		if (fileBytes.seek(0) == -1) {
			return false;
		}
		plist = vmaxReadPlist(fileBytes);
	}
	if (!plist.isDict()) {
		Log::error("Expected a bplist dict");
		return false;
	}

	palette::Palette pal = palette;
	VmaxLayerMaterials objectLayers = layers;
	const util::BinaryPList &embeddedPal = plist.getDictEntry("pal");
	if (embeddedPal.isDict()) {
		if (pal.colorCount() == 0) {
			const util::BinaryPList &colors = embeddedPal.getDictEntry("colors");
			if (colors.isData() && colors.size() >= 4u) {
				image::ImagePtr img = image::createEmptyImage("vmax-pal");
				const int ncolors = (int)(colors.size() / 4u);
				if (!img->loadRGBA(colors.asData().data(), ncolors, 1) || !pal.load(img)) {
					Log::debug("Failed to load embedded vmaxb pal.colors");
				}
			}
		}
		applyVmaxPaletteSettings(embeddedPal, pal, objectLayers);
	}
	struct VoxelData {
		math::Vec3i position;
		uint8_t material;
		uint8_t color;
	};
	core::DynamicArray<VoxelData> voxels;
	int order = 8;
	const util::BinaryPList &eo = plist.getDictEntry("eo");
	if (eo.isInt() && eo.asInt() >= 5 && eo.asInt() <= 9) {
		order = (int)eo.asInt();
	}
	math::Vec3i workMin(0), workMax((1 << order) - 1);
	const util::BinaryPList &vp = plist.getDictEntry("tools").getDictEntry("vp");
	if (vp.isDict()) {
		const util::BinaryPList &lo = vp.getDictEntry("min");
		const util::BinaryPList &hi = vp.getDictEntry("max");
		if (!lo.isArray() || !hi.isArray() || lo.size() != 3 || hi.size() != 3) {
			Log::error("Invalid VoxelMax work area");
			return false;
		}
		for (int axis = 0; axis < 3; ++axis) {
			if (!lo.asArray()[axis].isInt() || !hi.asArray()[axis].isInt()) {
				return false;
			}
			workMin[axis] = (int)lo.asArray()[axis].asInt();
			workMax[axis] = (int)hi.asArray()[axis].asInt();
			if (workMin[axis] < 0 || workMax[axis] > 511 || workMin[axis] > workMax[axis]) {
				return false;
			}
		}
	}
	const auto decodeBytes = [&](const uint8_t *ds, size_t byteCount, const math::Vec3i &base, int offset, int stride) {
		if (stride <= 0 || byteCount % (size_t)stride != 0 || offset < 0 ||
			(size_t)offset + byteCount / (size_t)stride > 32768u || (byteCount > 0 && ds == nullptr)) {
			Log::error("Invalid VoxelMax chunk data or Morton offset");
			return false;
		}
		const size_t slots = byteCount / (size_t)stride;
		const size_t required = voxels.size() + slots;
		if (required > voxels.capacity()) {
			voxels.reserve(core_max(required, voxels.capacity() * 2));
		}
		for (size_t slot = 0; slot < slots; ++slot) {
			const uint8_t color = ds[slot * (size_t)stride + (size_t)stride - 1u];
			if (color == 0) {
				continue;
			}
			uint8_t x, y, z;
			voxel::mortonIndexToCoord((uint32_t)(offset + (int)slot), x, y, z);
			const math::Vec3i position = base + math::Vec3i(x, y, z);
			if (math::any(math::lessThan(position, workMin)) || math::any(math::greaterThan(position, workMax))) {
				continue;
			}
			voxels.push_back({math::Vec3i(position.x, position.z, position.y),
							  (uint8_t)(stride == 2 ? ds[slot * (size_t)stride] & 7 : 0), (uint8_t)(color - 1)});
		}
		return true;
	};
	const auto decode = [&](const util::BinaryPList &bytes, const math::Vec3i &base, int offset, int stride) {
		if (!bytes.isData()) {
			Log::error("Invalid VoxelMax chunk data or Morton offset");
			return false;
		}
		return decodeBytes(bytes.asData().data(), bytes.size(), base, offset, stride);
	};

	const util::BinaryPList &version = plist.getDictEntry(vmax::Version);
	if (version.valid() && (!version.isInt() || version.asInt() > 4u)) {
		Log::error("Unsupported VoxelMax contents version");
		return false;
	}
	const util::BinaryPList &legacyChunks = plist.getDictEntry("chunks");
	const util::BinaryPList &snapshots = plist.getDictEntry("snapshots");
	if (!compactSnapshots.empty()) {
		core::Map<uint32_t, size_t> latest;
		for (size_t i = 0; i < compactSnapshots.size(); ++i) {
			if (compactSnapshots[i].chunk >= 4096u) {
				Log::error("Invalid VoxelMax chunk identifier");
				return false;
			}
			latest.put(compactSnapshots[i].chunk, i);
		}
		for (size_t i = 0; i < compactSnapshots.size(); ++i) {
			if (stopExecution()) {
				return false;
			}
			const vmaxcompact::Snapshot &snap = compactSnapshots[i];
			if (latest.find(snap.chunk)->value != i) {
				continue;
			}
			if (!snap.present || snap.voxels.empty()) {
				continue;
			}
			uint8_t x, y, z;
			voxel::mortonIndexToCoord(snap.chunk, x, y, z);
			if (!decodeBytes(snap.voxels.data(), snap.voxels.size(), math::Vec3i(x, y, z) * 32, snap.first, 2)) {
				return false;
			}
		}
	} else if ((version.valid() && version.isInt() && version.asInt() < 4) || (!snapshots.valid() && legacyChunks.valid())) {
		const util::BinaryPList &legacyVoxels = plist.getDictEntry("voxels");
		if (!legacyChunks.isData() || legacyChunks.size() % 16 != 0 || !legacyVoxels.isArray() ||
			legacyVoxels.size() != legacyChunks.size() / 16) {
			Log::error("Invalid legacy VoxelMax chunks/voxels storage");
			return false;
		}
		io::MemoryReadStream records(legacyChunks.asData().data(), legacyChunks.size());
		struct LegacyChunk {
			math::Vec3i base;
			int stride;
		};
		core::DynamicArray<LegacyChunk> chunks;
		for (size_t i = 0; i < legacyVoxels.size(); ++i) {
			int32_t origin[3], flag;
			for (int axis = 0; axis < 3; ++axis) {
				wrap(records.readInt32(origin[axis]))
			}
			wrap(records.readInt32(flag))
			math::Vec3i base;
			for (int axis = 0; axis < 3; ++axis) {
				// Floor division, including negative chunk origins.
				const int value = origin[axis];
				base[axis] = (value / 32 - (value % 32 < 0 ? 1 : 0)) * 32;
			}
			chunks.push_back({base, version.asInt() >= 1 && flag == 1 ? 2 : 1});
		}
		for (size_t i = 0; i < chunks.size(); ++i) {
			bool replaced = false;
			for (size_t j = i + 1; j < chunks.size(); ++j) {
				if (chunks[i].base == chunks[j].base) {
					replaced = true;
					break;
				}
			}
			if (!replaced && !decode(legacyVoxels.asArray()[i], chunks[i].base, 0, chunks[i].stride)) {
				return false;
			}
		}
	} else {
		if (!snapshots.isArray()) {
			Log::error("Expected VoxelMax snapshots");
			return false;
		}
		core::Map<uint32_t, size_t> latest;
		for (size_t i = 0; i < snapshots.size(); ++i) {
			const util::BinaryPList &storage = snapshots.asArray()[i].getDictEntry("s");
			const util::BinaryPList &cid = storage.getDictEntry("id").getDictEntry("c");
			// 512^3 workspaces have 16^3 chunks, encoded as Morton IDs 0..4095.
			if (!cid.valid() || !cid.isInt() || cid.asInt() >= 4096u) {
				Log::error("Invalid VoxelMax chunk identifier");
				return false;
			}
			latest.put((uint32_t)cid.asInt(), i);
		}
		for (size_t i = 0; i < snapshots.size(); ++i) {
			if (stopExecution()) {
				return false;
			}
			const util::BinaryPList &storage = snapshots.asArray()[i].getDictEntry("s");
			const uint32_t cid = (uint32_t)storage.getDictEntry("id").getDictEntry("c").asInt();
			if (latest.find(cid)->value != i) {
				continue;
			}
			const util::BinaryPList &stats = storage.getDictEntry("st");
			const util::BinaryPList &count = stats.getDictEntry("count");
			const util::BinaryPList &selectedCount = stats.getDictEntry("scount");
			if ((count.valid() && (!count.isInt() || count.asInt() > 32768u)) ||
				(selectedCount.valid() && (!selectedCount.isInt() || selectedCount.asInt() > 32768u))) {
				Log::error("Invalid VoxelMax snapshot voxel count");
				return false;
			}
			// Empty chunks have no payload. Their min/max can contain sentinel values,
			// and VoxelMax's writer omits ds when the storage pointer is null.
			if (count.valid() && count.isInt() && count.asInt() == 0u) {
				continue;
			}
			const util::BinaryPList &mins = stats.getDictEntry("min");
			const util::BinaryPList &chunkOrder = stats.getDictEntry("extent").getDictEntry("o");
			if (!mins.isArray() || mins.size() != 4 || !mins.asArray()[3].isInt() ||
				mins.asArray()[3].asInt() >= 32768u || !chunkOrder.isInt() || chunkOrder.asInt() != 5) {
				Log::error("Invalid VoxelMax snapshot stats");
				return false;
			}
			const util::BinaryPList &bytes = storage.getDictEntry("ds");
			const util::BinaryPList &maxs = stats.getDictEntry("max");
			// count is the number of occupied voxels, not the length of ds: the
			// Morton span includes air between min and max. Keep accepting older
			// standalone files with minimal stats, but validate max when supplied.
			if (maxs.valid() && (!maxs.isArray() || maxs.size() != 4 || !maxs.asArray()[3].isInt() ||
				maxs.asArray()[3].asInt() >= 32768u || maxs.asArray()[3].asInt() < mins.asArray()[3].asInt() ||
				!bytes.isData() || bytes.size() != (maxs.asArray()[3].asInt() - mins.asArray()[3].asInt() + 1u) * 2u)) {
				Log::error("Invalid VoxelMax snapshot Morton span");
				return false;
			}
			uint8_t x, y, z;
			voxel::mortonIndexToCoord(cid, x, y, z);
			if (!decode(bytes, math::Vec3i(x, y, z) * 32, (int)mins.asArray()[3].asInt(), 2)) {
				return false;
			}
		}
	}
	Log::debug("VoxelMax object '%s' decoded %i voxels (compactSnapshots=%i)", obj.n.c_str(), (int)voxels.size(),
			   (int)compactSnapshots.size());
	if (voxels.empty()) {
		return true;
	}

	// Each used (layer,color) pair needs its own palette entry. Split only when
	// the 256-entry vengi palette fills up, preserving all 8 * 255 combinations.
	int entries[8][256];
	core_memset(entries, 0xFF, sizeof(entries));
	int combinations = 0;
	for (const VoxelData &v : voxels) {
		if (entries[v.material][v.color] == -1) {
			entries[v.material][v.color] = combinations++;
		}
	}
	int parent = sceneGraph.root().id();
	if (obj.pid.isValid()) {
		if (scenegraph::SceneGraphNode *parentNode = sceneGraph.findNodeByUUID(obj.pid)) {
			parent = parentNode->id();
		}
	}
	for (int part = 0; part < (combinations + 255) / 256; ++part) {
		palette::Palette partPalette;
		partPalette.setName(pal.name());
		math::Vec3i mins(512), maxs(-1);
		for (int layer = 0; layer < 8; ++layer) {
			for (int color = 0; color < 255; ++color) {
				const int entry = entries[layer][color];
				if (entry < 0 || entry / 256 != part) {
					continue;
				}
				const uint8_t index = (uint8_t)(entry % 256);
				partPalette.setColor(index, objectLayers.hasBaseColors ? objectLayers.baseColors[color] : pal.color((uint8_t)color));
				partPalette.setMaterial(index, pal.material((uint8_t)color));
				if (objectLayers.present[layer]) {
					applyVmaxLayerMaterial(partPalette, index, objectLayers.layers[layer]);
				}
			}
		}
		for (const VoxelData &v : voxels) {
			if (entries[v.material][v.color] / 256 == part) {
				mins = math::min(mins, v.position);
				maxs = math::max(maxs, v.position);
			}
		}
		partPalette.setSize(core_min(256, combinations - part * 256));
		voxel::RawVolume *volume = new voxel::RawVolume(voxel::Region(math::Vec3i(0), maxs - mins));
		for (const VoxelData &v : voxels) {
			const int entry = entries[v.material][v.color];
			if (entry / 256 == part) {
				volume->setVoxel(v.position - mins, voxel::createVoxel(partPalette, (uint8_t)(entry % 256)));
			}
		}
		scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Model, part == 0 ? obj.id : core::UUID());
		node.addProperties(obj.properties);
		node.setName(part == 0 ? obj.n : core::String::format("%s-%i", obj.n.c_str(), part + 1));
		applySceneTransform(node, obj.t_p, obj.t_r, obj.t_s, math::Vec3f(mins));
		if (obj.pid.isValid()) {
			node.setProperty(scenegraph::PropParentUUID, obj.pid.str());
		}
		if (part == 0) {
			node.setProperty("vmax_ind", core::String::format("%g:%g:%g", obj.ind.x, obj.ind.y, obj.ind.z));
			node.setProperty("vmax_selected", obj.s);
			if (!obj.hist.empty()) {
				node.setProperty("vmax_hist", obj.hist);
			}
		}
		node.setVisible(!obj.h);
		node.setVolume(volume);
		node.setPalette(partPalette);
		if (sceneGraph.emplace(core::move(node), parent) == InvalidNodeId) {
			return false;
		}
	}
	return true;
}

image::ImagePtr VMaxFormat::loadScreenshot(const core::String &filename, const io::ArchivePtr &archive,
										   const LoadContext &ctx) {
	const core::String &thumbnailPath = core::string::path("QuickLook", "Thumbnail.png");
	core::ScopedPtr<io::SeekableReadStream> thumbnailStream;

	core::String packageDir;
	if (vmaxIsPackage(archive, filename, packageDir)) {
		const core::String path = vmaxJoin(packageDir, thumbnailPath);
		if (archive->exists(path)) {
			thumbnailStream = archive->readStream(path);
		}
	} else {
		core::ScopedPtr<io::SeekableReadStream> stream(archive->readStream(filename));
		if (!stream) {
			Log::error("Could not load file %s", filename.c_str());
			return image::ImagePtr();
		}
		const io::ArchivePtr &zipArchive = io::openZipArchive(stream);
		if (zipArchive) {
			if (zipArchive->exists(thumbnailPath)) {
				thumbnailStream = zipArchive->readStream(thumbnailPath);
			}
		} else {
			const core::String fullPath = vmaxJoin(core::string::extractDir(filename), thumbnailPath);
			if (archive->exists(fullPath)) {
				thumbnailStream = archive->readStream(fullPath);
			}
		}
	}
	if (!thumbnailStream) {
		return image::ImagePtr();
	}
	Log::debug("Found thumbnail %s in archive %s", thumbnailPath.c_str(), filename.c_str());

	const core::String &name = core::string::extractFilenameWithExtension(thumbnailPath);
	return image::loadImage(name, *thumbnailStream);
}

bool VMaxFormat::parseVmaxMaterial(const util::BinaryPList &node, VmaxMaterial &material, int &layer) const {
	if (!node.isDict()) {
		return false;
	}
	layer = -1;
	vmaxParseLayerIndex(node.getDictEntry("mi"), layer);
	const util::BinaryPList &name = node.getDictEntry("name");
	if (name.isString()) {
		material.name = name.asString();
	}
	double value = 0.0;
	if (vmaxPlistNumber(node.getDictEntry("sic"), value)) {
		material.emission = value;
		material.hasEmission = true;
	}
	if (vmaxPlistNumber(node.getDictEntry("mc"), value)) {
		material.metalness = value;
		material.hasMetalness = true;
	}
	if (vmaxPlistNumber(node.getDictEntry("rc"), value)) {
		material.roughness = value;
		material.hasRoughness = true;
	}
	const util::BinaryPList &shadows = node.getDictEntry("sh");
	if (shadows.isBoolean()) {
		material.enableShadows = shadows.asBoolean();
	}
	const util::BinaryPList &dispersion = node.getDictEntry("md");
	const util::BinaryPList &medium = dispersion.isDict() ? dispersion : node.getDictEntry("medium");
	if (medium.isDict()) {
		if (vmaxPlistNumber(medium.getDictEntry("t"), value)) {
			material.transmission = value;
			material.hasTransmission = true;
		}
		if (vmaxPlistNumber(medium.getDictEntry("a"), value)) {
			material.absorption = value;
			material.hasAbsorption = true;
		}
		if (vmaxPlistNumber(medium.getDictEntry("i"), value)) {
			material.ior = value;
			material.hasIor = true;
		}

	}
	return layer >= 0 && layer < 8;
}

void VMaxFormat::applyVmaxLayerMaterial(palette::Palette &palette, uint8_t palIdx, const VmaxMaterial &material) const {
	// Assign the type without applying UI defaults, which would erase authored values.
	palette::Material resolved = palette.material(palIdx);
	if (material.hasEmission) {
		// VoxelMax's 0-100 emission slider stores sic in 0-20. Normalize to
		// vengi's 0-1 factor, retaining the relative strength of material layers.
		resolved.setValue(palette::MaterialEmit, (float)math::clamp(material.emission / 20.0, 0.0, 1.0));
	}
	if (material.hasEmission && material.emission > 0.0) {
		resolved.type = palette::MaterialType::Emit;
	} else if (material.hasTransmission && material.transmission > 0.0) {
		resolved.type = palette::MaterialType::Glass;
	} else if (material.hasMetalness && material.metalness > 0.10001) {
		resolved.type = palette::MaterialType::Metal;
	} else if (material.hasEmission || material.hasTransmission) {
		resolved.type = palette::MaterialType::Diffuse;
	}
	if (material.hasMetalness) {
		resolved.setValue(palette::MaterialMetal, (float)math::clamp((material.metalness - 0.1) / 0.8, 0.0, 1.0));
	}
	if (material.hasRoughness) {
		resolved.setValue(palette::MaterialRoughness, (float)math::clamp((material.roughness - 0.1) / 0.8, 0.0, 1.0));
	}
	if (material.hasIor) {
		resolved.setValue(palette::MaterialIndexOfRefraction, (float)material.ior);
	}
	if (material.hasAbsorption) {
		resolved.setValue(palette::MaterialAttenuation, (float)material.absorption);
	}
	palette.setMaterial(palIdx, resolved);
	if (material.hasTransmission && material.transmission > 0.0) {
		// Approximate optical transmission with blending
		color::RGBA color = palette.color(palIdx);
		const uint8_t alpha = (uint8_t)math::round(255.0 * (1.0 - 0.5 * math::clamp(material.transmission, 0.0, 1.0)));
		color.a = core_min(color.a, alpha);
		palette.setColor(palIdx, color);
	}
}

void VMaxFormat::applyVmaxPaletteSettings(const util::BinaryPList &plist, palette::Palette &palette,
										  VmaxLayerMaterials &layers) const {
	if (!plist.isDict()) {
		return;
	}
	const util::BinaryPList &name = plist.getDictEntry("name");
	if (name.isString()) {
		palette.setName(name.asString());
	}
	int activeLayer = layers.activeLayer;
	if (vmaxParseLayerIndex(plist.getDictEntry("ali"), activeLayer)) {
		layers.activeLayer = activeLayer;
	}

	const util::BinaryPList &materialsNode = plist.getDictEntry("materials");
	if (materialsNode.isArray()) {
		const util::PListArray &materialsArray = materialsNode.asArray();
		Log::debug("Found %i VoxelMax layer materials", (int)materialsArray.size());
		for (size_t i = 0; i < materialsArray.size(); ++i) {
			VmaxMaterial material;
			int layer = -1;
			if (!parseVmaxMaterial(materialsArray[i], material, layer)) {
				if (i < 8) {
					layer = (int)i;
				} else {
					continue;
				}
			}
			layers.layers[layer] = material;
			layers.present[layer] = true;
		}
	}

	int applyLayer = layers.activeLayer;
	int firstLayer = -1;
	bool layersMatch = true;
	for (int i = 0; i < 8; ++i) {
		if (!layers.present[i]) {
			continue;
		}
		if (firstLayer == -1) {
			firstLayer = i;
			continue;
		}
		const VmaxMaterial &a = layers.layers[firstLayer];
		const VmaxMaterial &b = layers.layers[i];
		if (math::abs(a.roughness - b.roughness) > 1.0e-4 || math::abs(a.metalness - b.metalness) > 1.0e-4 ||
			math::abs(a.emission - b.emission) > 1.0e-4 || math::abs(a.transmission - b.transmission) > 1.0e-4 ||
			math::abs(a.ior - b.ior) > 1.0e-4 || math::abs(a.absorption - b.absorption) > 1.0e-4 ||
			a.hasEmission != b.hasEmission || a.hasTransmission != b.hasTransmission ||
			a.hasMetalness != b.hasMetalness || a.hasRoughness != b.hasRoughness ||
			a.hasIor != b.hasIor || a.hasAbsorption != b.hasAbsorption) {
			layersMatch = false;
			break;
		}
	}
	if (layersMatch && firstLayer != -1) {
		applyLayer = firstLayer;
	}
	if (applyLayer < 0 || applyLayer > 7 || !layers.present[applyLayer]) {
		applyLayer = firstLayer;
	}

	// Palette-only import uses the active layer. Object decoding must start from
	// the original colors when assigning each (layer,color) pair, especially glass alpha.
	if (!layers.hasBaseColors) {
		for (int i = 0; i < palette.colorCount(); ++i) {
			layers.baseColors[i] = palette.color((uint8_t)i);
		}
		layers.hasBaseColors = true;
	}
	const util::BinaryPList &lc = plist.getDictEntry("lc");
	if (applyLayer >= 0 && lc.isData() && layers.present[applyLayer]) {
		const util::PListByteArray &usage = lc.asData();
		const size_t n = core_min(usage.size(), (size_t)palette::PaletteMaxColors);
		for (size_t i = 1; i < n; ++i) {
			if (usage[i] == 0) {
				continue;
			}
			applyVmaxLayerMaterial(palette, (uint8_t)(i - 1), layers.layers[applyLayer]);
		}
	}

	const util::BinaryPList &voxmats = plist.getDictEntry("voxmats");
	if (!voxmats.isArray()) {
		return;
	}
	const util::PListArray &voxArray = voxmats.asArray();
	for (size_t i = 0; i < voxArray.size(); ++i) {
		const util::BinaryPList &entry = voxArray[i];
		if (!entry.isDict()) {
			continue;
		}
		const util::BinaryPList &idNode = entry.getDictEntry("id");
		if (!idNode.isInt()) {
			continue;
		}
		const int palIdx = (int)idNode.asInt() - 1;
		if (palIdx < 0 || palIdx >= 255) {
			continue;
		}
		const util::BinaryPList &tp = entry.getDictEntry("tp");
		if (tp.isString() && tp.asString().size() == 1u) {
			switch (tp.asString().c_str()[0]) {
			case 'm':
				palette.setMaterialType((uint8_t)palIdx, palette::MaterialType::Metal);
				break;
			case 'g':
				palette.setMaterialType((uint8_t)palIdx, palette::MaterialType::Glass);
				break;
			case 'e':
				palette.setMaterialType((uint8_t)palIdx, palette::MaterialType::Emit);
				break;
			case 'b':
				palette.setMaterialType((uint8_t)palIdx, palette::MaterialType::Blend);
				break;
			case 'c':
				palette.setMaterialType((uint8_t)palIdx, palette::MaterialType::Media);
				break;
			default:
				palette.setMaterialType((uint8_t)palIdx, palette::MaterialType::Diffuse);
				break;
			}
		}
		double value = 0.0;
		if (vmaxPlistNumber(entry.getDictEntry("mt"), value)) {
			palette.setMetal((uint8_t)palIdx, (float)value);
		}
		if (vmaxPlistNumber(entry.getDictEntry("rg"), value)) {
			palette.setRoughness((uint8_t)palIdx, (float)value);
		}
		if (vmaxPlistNumber(entry.getDictEntry("io"), value)) {
			palette.setIndexOfRefraction((uint8_t)palIdx, (float)value);
		}
		if (vmaxPlistNumber(entry.getDictEntry("em"), value) && value > 0.0) {
			palette.setEmit((uint8_t)palIdx, (float)value);
		}
		if (vmaxPlistNumber(entry.getDictEntry("ap"), value)) {
			palette.setAlpha((uint8_t)palIdx, (float)value);
		}
		if (vmaxPlistNumber(entry.getDictEntry("fl"), value)) {
			palette.setFlux((uint8_t)palIdx, (float)value);
		}
		if (vmaxPlistNumber(entry.getDictEntry("ld"), value)) {
			palette.setLowDynamicRange((uint8_t)palIdx, (float)value);
		}
		if (vmaxPlistNumber(entry.getDictEntry("dn"), value)) {
			palette.setDensity((uint8_t)palIdx, (float)value);
		}
		if (vmaxPlistNumber(entry.getDictEntry("md"), value)) {
			palette.setMedia((uint8_t)palIdx, (float)value);
		}
		if (vmaxPlistNumber(entry.getDictEntry("ph"), value)) {
			palette.setPhase((uint8_t)palIdx, (float)value);
		}
	}
}

bool VMaxFormat::loadPaletteFromVmaxb(io::SeekableReadStream &stream, palette::Palette &palette,
									  VmaxLayerMaterials &layers) const {
	const util::BinaryPList plist = vmaxReadPlist(stream);
	const util::BinaryPList &embeddedPal = plist.getDictEntry("pal");
	if (!embeddedPal.isDict()) {
		return false;
	}
	if (palette.colorCount() == 0) {
		const util::BinaryPList &colors = embeddedPal.getDictEntry("colors");
		if (colors.isData() && colors.size() >= 4u) {
			image::ImagePtr img = image::createEmptyImage("vmax-pal");
			const int ncolors = (int)(colors.size() / 4u);
			if (!img->loadRGBA(colors.asData().data(), ncolors, 1) || !palette.load(img)) {
				Log::error("Failed to load embedded vmaxb pal.colors");
				return false;
			}
		}
	}
	applyVmaxPaletteSettings(embeddedPal, palette, layers);
	return palette.colorCount() > 0;
}

bool VMaxFormat::loadPaletteFromArchive(const io::ArchivePtr &archive, const core::String &paletteName,
										palette::Palette &palette, const LoadContext &ctx,
										VmaxLayerMaterials &layers) const {
	if (paletteName.empty()) {
		Log::error("Empty palette path");
		return false;
	}
	core::ScopedPtr<io::SeekableReadStream> stream(archive->readStream(paletteName));
	if (!stream) {
		const core::String &settingsName = vmaxPaletteSettingsFile(paletteName);
		core::ScopedPtr<io::SeekableReadStream> settingsStream(archive->readStream(settingsName));
		if (settingsStream) {
			const util::BinaryPList &settings = vmaxReadPlist(*settingsStream);
			const util::BinaryPList &colors = settings.getDictEntry("colors");
			const image::ImagePtr &image = image::createEmptyImage(settingsName);
			if (colors.isData() && !colors.empty() && colors.size() % 4 == 0 && colors.size() <= 255 * 4 &&
				image->loadRGBA(colors.asData().data(), (int)(colors.size() / 4), 1) && palette.load(image)) {
				applyVmaxPaletteSettings(settings, palette, layers);
				return true;
			}
		}
		Log::error("Failed to load %s", paletteName.c_str());
		return false;
	}

	const image::ImagePtr &img = image::loadImage(paletteName, *stream);
	if (!img->isLoaded()) {
		Log::error("Failed to load image %s", paletteName.c_str());
		return false;
	}
	if (!palette.load(img)) {
		Log::error("Failed to load palette from image %s", paletteName.c_str());
		return false;
	}

	core::String settingsName = vmaxPaletteSettingsFile(paletteName);
	if (!archive->exists(settingsName)) {
		const core::String &fallback = vmaxJoin(core::string::extractDir(paletteName), "palette.settings.vmaxpsb");
		if (archive->exists(fallback)) {
			settingsName = fallback;
		} else if (archive->exists("palette.settings.vmaxpsb")) {
			settingsName = "palette.settings.vmaxpsb";
		} else {
			settingsName = "";
		}
	}

	if (!settingsName.empty()) {
		core::ScopedPtr<io::SeekableReadStream> paletteSettingsStream(archive->readStream(settingsName));
		if (paletteSettingsStream) {
			const util::BinaryPList &plist = vmaxReadPlist(*paletteSettingsStream);
			applyVmaxPaletteSettings(plist, palette, layers);
		}
	} else {
		Log::debug("No palette settings sidecar found for %s", paletteName.c_str());
	}

	return true;
}

size_t VMaxFormat::loadPalette(const core::String &filename, const io::ArchivePtr &archive, palette::Palette &palette,
							   const LoadContext &ctx) {
	core::String paletteName = core::string::extractExtension(filename) == "vmaxb" ? vmaxPaletteFileForContents(filename) : "palette.png";
	VmaxLayerMaterials layers;
	core::String packageDir;
	if (vmaxIsPackage(archive, filename, packageDir)) {
		VMaxScene scene;
		if (loadSceneJson(archive, scene, vmaxJoin(packageDir, "scene.json")) && !scene.objects.empty() &&
			!scene.objects[0].pal.empty()) {
			paletteName = scene.objects[0].pal;
		}
		if (loadPaletteFromArchive(archive, vmaxJoin(packageDir, paletteName), palette, ctx, layers)) {
			return palette.colorCount();
		}
		return 0u;
	}
	core::ScopedPtr<io::SeekableReadStream> archiveStream(archive->readStream(filename));
	if (!archiveStream) {
		const core::String fullPath = vmaxJoin(core::string::extractDir(filename), paletteName);
		if (!loadPaletteFromArchive(archive, fullPath, palette, ctx, layers)) {
			Log::error("Failed to load palette from %s", fullPath.c_str());
			return 0u;
		}
		return palette.colorCount();
	}
	if (core::string::extractExtension(filename) == "vmaxb" &&
		!vmaxHasPalette(archive, vmaxJoin(core::string::extractDir(filename), paletteName))) {
		if (loadPaletteFromVmaxb(*archiveStream, palette, layers)) {
			return palette.colorCount();
		}
		archiveStream->seek(0);
	}
	io::ArchivePtr zipArchive = io::openZipArchive(archiveStream);
	if (zipArchive) {
		Log::debug("Found zip archive %s", filename.c_str());
		VMaxScene scene;
		if (loadSceneJson(zipArchive, scene, "scene.json") && !scene.objects.empty() && !scene.objects[0].pal.empty()) {
			paletteName = scene.objects[0].pal;
		}
		if (!loadPaletteFromArchive(zipArchive, paletteName, palette, ctx, layers)) {
			Log::error("Failed to load palette from %s", paletteName.c_str());
			return 0u;
		}
	} else {
		const core::String fullPath = vmaxJoin(core::string::extractDir(filename), paletteName);
		if (!loadPaletteFromArchive(archive, fullPath, palette, ctx, layers)) {
			if (core::string::extractExtension(filename) == "vmaxb") {
				if (archiveStream->seek(0) != -1 && loadPaletteFromVmaxb(*archiveStream, palette, layers)) {
					return palette.colorCount();
				}
			}
			Log::error("Failed to load palette from %s", fullPath.c_str());
			return 0u;
		}
	}
	return palette.colorCount();
}

static json::Json vmaxVector(const math::Vec3f &v) {
	json::Json array = json::Json::array();
	for (int i = 0; i < 3; ++i) {
		array.push(v[i]);
	}
	return array;
}

static json::Json vmaxProperties(const scenegraph::SceneGraphNode &node) {
	json::Json props = json::Json::object();
	for (const auto &entry : node.properties()) {
		props.set(entry->key.c_str(), entry->value);
	}
	return props;
}

static util::BinaryPList vmaxString(const core::String &value) {
	return util::BinaryPList(core::String(value));
}

static util::BinaryPList vmaxInts(const math::Vec3i &v) {
	util::PListArray array;
	for (int i = 0; i < 3; ++i) {
		array.emplace_back((uint32_t)v[i]);
	}
	return util::BinaryPList(core::move(array));
}

static bool writeVmaxPlist(io::WriteStream &stream, const util::BinaryPList &plist) {
	io::BufferedReadWriteStream bytes;
	if (!plist.write(bytes)) {
		return false;
	}
	// LZFSE falls back to uncompressed blocks when compression would grow the input.
	core::Buffer<uint8_t> encoded(bytes.size() + bytes.size() / 16 + 1024);
	core::Buffer<uint8_t> scratch(lzfse_encode_scratch_size());
	const size_t size = lzfse_encode_buffer(encoded.data(), encoded.size(), bytes.getBuffer(), bytes.size(), scratch.data());
	return size > 0 && stream.write(encoded.data(), size) == (int64_t)size;
}

struct VmaxExportPart {
	int colors[256];
	int layers[256];
	palette::Material materials[8];
	int colorCount = 0;
	int materialCount = 0;
	uint8_t usage[256]{};

	VmaxExportPart() {
		core_memset(colors, 0xff, sizeof(colors));
		core_memset(layers, 0xff, sizeof(layers));
	}
};

static core::DynamicArray<VmaxExportPart> vmaxParts(const voxel::RawVolume &volume, const palette::Palette &palette) {
	bool used[256]{};
	voxelutil::visitVolume(volume, [&](int, int, int, const voxel::Voxel &voxel) {
		used[voxel.getColor()] = true;
	});
	core::DynamicArray<VmaxExportPart> parts;
	for (int color = 0; color < 256; ++color) {
		if (!used[color]) {
			continue;
		}
		const palette::Material &material = palette.material((uint8_t)color);
		bool assigned = false;
		for (VmaxExportPart &part : parts) {
			int layer = 0;
			for (; layer < part.materialCount; ++layer) {
				if (part.materials[layer] == material) {
					break;
				}
			}
			if (part.colorCount == 255 || (layer == part.materialCount && layer == 8)) {
				continue;
			}
			if (layer == part.materialCount) {
				part.materials[part.materialCount++] = material;
			}
			part.colors[color] = ++part.colorCount;
			part.layers[color] = layer;
			part.usage[part.colors[color]] = (uint8_t)(1u << layer);
			assigned = true;
			break;
		}
		if (!assigned) {
			VmaxExportPart part;
			part.materials[0] = material;
			part.materialCount = 1;
			part.colors[color] = ++part.colorCount;
			part.layers[color] = 0;
			part.usage[1] = 1;
			parts.push_back(core::move(part));
		}
	}
	return parts;
}

static util::BinaryPList vmaxPaletteSettings(const palette::Palette &palette, const VmaxExportPart &part) {
	util::PListDict settings;
	settings.put("name", vmaxString(palette.name()));
	settings.put("ali", vmaxString("1"));
	settings.put("current", util::BinaryPList((uint32_t)1));
	settings.put("rt", vmaxString("n"));
	util::PListByteArray colors(255 * 4);
	util::PListByteArray usage(256);
	core_memcpy(usage.data(), part.usage, sizeof(part.usage));
	for (int i = 0; i < 256; ++i) {
		if (part.colors[i] > 0) {
			const color::RGBA rgba = palette.color((uint8_t)i);
			core_memcpy(colors.data() + (part.colors[i] - 1) * 4, &rgba, 4);
		}
	}
	settings.put("colors", util::BinaryPList(core::move(colors)));
	settings.put("lc", util::BinaryPList(core::move(usage)));
	util::PListArray materials;
	for (int i = 0; i < part.materialCount; ++i) {
		const palette::Material &source = part.materials[i];
		util::PListDict material;
		material.put("mi", vmaxString(core::String::format("%i", i + 1)));
		material.put("sh", util::BinaryPList(true));
		material.put("mc", util::BinaryPList(0.1 + 0.8 * source.metal));
		material.put("rc", util::BinaryPList(0.1 + 0.8 * source.roughness));
		material.put("sic", util::BinaryPList(20.0 * source.emit));
		util::PListDict medium;
		medium.put("t", util::BinaryPList(source.type == palette::MaterialType::Glass ? 1.0 : 0.0));
		medium.put("i", util::BinaryPList((double)source.indexOfRefraction));
		medium.put("a", util::BinaryPList((double)source.attenuation));
		material.put("md", util::BinaryPList(core::move(medium)));
		materials.emplace_back(core::move(material));
	}
	settings.put("materials", util::BinaryPList(core::move(materials)));
	return util::BinaryPList(core::move(settings));
}

static util::BinaryPList vmaxMortonBounds(const math::Vec3i &v, uint32_t morton) {
	util::PListArray array;
	array.emplace_back(voxel::mortonIndex((uint8_t)v.x, 0, 0));
	array.emplace_back(voxel::mortonIndex(0, (uint8_t)v.y, 0));
	array.emplace_back(voxel::mortonIndex(0, 0, (uint8_t)v.z));
	array.emplace_back(morton);
	return util::BinaryPList(core::move(array));
}

static bool writeVmaxObject(io::WriteStream &stream, const voxel::RawVolume &volume, const VmaxExportPart &part,
							const util::BinaryPList &palette, const core::UUID &uuid, const json::Json &camera) {
	const math::Vec3i lower = volume.region().getLowerCorner();
	const math::Vec3i dimensions = volume.region().getDimensionsInVoxels();
	const math::Vec3i vmaxDimensions = math::Vec3i(dimensions.x, dimensions.z, dimensions.y);
	const int order = core_max(dimensions.x, core_max(dimensions.y, dimensions.z)) > 256 ? 9 : 8;
	util::PListArray snapshots;
	core::Buffer<uint8_t> chunk(32768 * 2);
	for (int cz = 0; cz < (vmaxDimensions.z + 31) / 32; ++cz) {
		for (int cy = 0; cy < (vmaxDimensions.y + 31) / 32; ++cy) {
			for (int cx = 0; cx < (vmaxDimensions.x + 31) / 32; ++cx) {
				if (app::App::getInstance()->shouldQuit()) {
					return false;
				}
				core_memset(chunk.data(), 0, chunk.size());
				uint32_t first = 32768, last = 0, count = 0;
				math::Vec3i mins(31), maxs(0);
				util::PListByteArray usage(256);
				for (int z = 0; z < core_min(32, vmaxDimensions.z - cz * 32); ++z) {
					for (int y = 0; y < core_min(32, vmaxDimensions.y - cy * 32); ++y) {
						for (int x = 0; x < core_min(32, vmaxDimensions.x - cx * 32); ++x) {
							const auto &voxel = volume.voxel(lower + math::Vec3i(cx * 32 + x, cz * 32 + z, cy * 32 + y));
							const int color = part.colors[voxel.getColor()];
							if (voxel::isAir(voxel.getMaterial()) || color < 0) {
								continue;
							}
							const uint32_t morton = voxel::mortonIndex((uint8_t)x, (uint8_t)y, (uint8_t)z);
							chunk[morton * 2] = (uint8_t)part.layers[voxel.getColor()];
							chunk[morton * 2 + 1] = (uint8_t)color;
							usage[color] |= (uint8_t)(1u << part.layers[voxel.getColor()]);
							first = core_min(first, morton);
							last = core_max(last, morton);
							mins = math::min(mins, math::Vec3i(x, y, z));
							maxs = math::max(maxs, math::Vec3i(x, y, z));
							++count;
						}
					}
				}
				if (count == 0) {
					continue;
				}
				util::PListDict range;
				range.put("min", vmaxInts(math::Vec3i(0)));
				range.put("max", vmaxInts(math::Vec3i(31)));
				util::PListDict extent;
				extent.put("o", util::BinaryPList((uint32_t)5));
				extent.put("r", util::BinaryPList(core::move(range)));
				util::PListDict stats;
				stats.put("count", util::BinaryPList(count));
				stats.put("scount", util::BinaryPList((uint32_t)0));
				stats.put("min", vmaxMortonBounds(mins, first));
				stats.put("max", vmaxMortonBounds(maxs, last));
				stats.put("smin", vmaxMortonBounds(math::Vec3i(0), 0));
				stats.put("smax", vmaxMortonBounds(math::Vec3i(31), 32767));
				stats.put("extent", util::BinaryPList(core::move(extent)));
				util::PListDict id;
				id.put("c", util::BinaryPList(voxel::mortonIndex((uint8_t)cx, (uint8_t)cy, (uint8_t)cz)));
				id.put("s", util::BinaryPList((uint32_t)1));
				id.put("t", util::BinaryPList((uint32_t)4)); // checkpoint
				util::PListByteArray data((last - first + 1) * 2);
				core_memcpy(data.data(), chunk.data() + first * 2, data.size());
				util::PListDict storage;
				storage.put("id", util::BinaryPList(core::move(id)));
				storage.put("st", util::BinaryPList(core::move(stats)));
				storage.put("ds", util::BinaryPList(core::move(data)));
				storage.put("lc", util::BinaryPList(core::move(usage)));
				storage.put("dlc", util::BinaryPList(util::PListByteArray(256)));
				util::PListDict snapshot;
				snapshot.put("s", util::BinaryPList(core::move(storage)));
				snapshots.emplace_back(core::move(snapshot));
			}
		}
	}
	util::PListDict viewbox;
	viewbox.put("min", vmaxInts(math::Vec3i(0)));
	viewbox.put("max", vmaxInts(math::Vec3i((1 << order) - 1)));
	util::PListDict tools;
	tools.put("vp", util::BinaryPList(core::move(viewbox)));
	tools.put("al", vmaxString("1"));
	tools.put("mi", util::BinaryPList((uint32_t)1));
	util::PListDict contents;
	contents.put(vmax::Version, util::BinaryPList((uint32_t)4));
	contents.put("eo", util::BinaryPList((uint32_t)order));
	contents.put("uuid", vmaxString(uuid.str()));
	contents.put("snapshots", util::BinaryPList(core::move(snapshots)));
	contents.put("tools", util::BinaryPList(core::move(tools)));
	contents.put("pal", palette);
	util::PListDict view;
	for (const char *key : {vmax::CameraRoll, vmax::CameraPitch, vmax::CameraYaw, vmax::SunRoll, vmax::SunElevation,
						 vmax::SunAzimuth, vmax::CameraPanX, vmax::CameraPanY, vmax::CameraZoom}) {
		view.put(key, util::BinaryPList((double)camera.get(key).floatVal()));
	}
	util::PListArray origin;
	for (int i = 0; i < 3; ++i) {
		origin.emplace_back((double)camera.get(vmax::CameraOrigin).get(i).floatVal());
	}
	view.put(vmax::CameraOrigin, util::BinaryPList(core::move(origin)));
	contents.put(vmax::Camera, util::BinaryPList(core::move(view)));
	return writeVmaxPlist(stream, util::BinaryPList(core::move(contents)));
}

static json::Json vmaxNode(const scenegraph::SceneGraphNode &node, const core::UUID &parent,
						   const math::Vec3f &volumeOffset = math::Vec3f(0.0f)) {
	json::Json json = json::Json::object();
	json.set(vmax::Id, node.uuid().str());
	json.set(vmax::ParentId, parent.isValid() ? parent.str() : "");
	json.set(vmax::Selected, node.property("vmax_selected") == "true");
	json.set(vmax::Hidden, !node.visible());
	json.set(vmax::Properties, vmaxProperties(node));
	const auto &transform = node.transform(0);
	json.set(vmax::Position,
			 vmaxVector(vmaxAxes(math::Vec3f(transform.localMatrix() * math::Vec4f(volumeOffset, 1.0f)))));
	json.set(vmax::Scale, vmaxVector(vmaxAxes(transform.localScale())));
	const math::Quatf rotation = math::normalize(transform.localOrientation());
	const float angle = math::angle(rotation);
	const math::Vec3f axis = angle > 0.000001f ? vmaxAxes(math::axis(rotation)) : math::Vec3f(0.0f, 0.0f, 1.0f);
	json::Json axisAngle = vmaxVector(axis);
	axisAngle.push(-angle);
	json.set(vmax::Rotation, axisAngle);
	json.set(vmax::BoundsCenter, vmaxVector(math::Vec3f(0.0f)));
	json.set(vmax::BoundsMin, vmaxVector(math::Vec3f(0.0f)));
	json.set(vmax::BoundsMax, vmaxVector(math::Vec3f(0.0f)));
	return json;
}

static json::Json vmaxCamera(const scenegraph::SceneGraph &graph) {
	json::Json camera = json::Json::object();
	camera.set(vmax::CameraRoll, 0.0f);
	camera.set(vmax::CameraPitch, 0.19591334f);
	camera.set(vmax::CameraYaw, 0.0f);
	camera.set(vmax::SunRoll, 0.0f);
	camera.set(vmax::SunElevation, graph.root().property(scenegraph::PropSunElevation).empty() ? 1.8209133f :
					  graph.root().propertyf(scenegraph::PropSunElevation));
	camera.set(vmax::SunAzimuth, graph.root().property(scenegraph::PropSunAzimuth).empty() ? 0.25f :
					  graph.root().propertyf(scenegraph::PropSunAzimuth));
	camera.set(vmax::CameraPanX, 0.0f);
	camera.set(vmax::CameraPanY, 0.0f);
	camera.set(vmax::CameraZoom, 512.0f);
	camera.set(vmax::CameraOrigin, vmaxVector(math::Vec3f(0.0f)));
	const auto iter = graph.begin(scenegraph::SceneGraphNodeType::Camera);
	if (iter != graph.end()) {
		const scenegraph::SceneGraphNode &node = *iter;
		const auto transform = graph.transformForFrame(node, 0);
		math::Vec3f scale, translation;
		math::Quatf rotation;
		transform.decompose(scale, rotation, translation);
		const math::Vec3f angles = math::eulerAngles(rotation);
		const float distance = node.propertyf("vmax_z") > 0.0f ? node.propertyf("vmax_z") : 512.0f;
		const math::Vec3f position = -(math::conjugate(rotation) * transform.worldTranslation());
		const math::Vec3f forward = math::conjugate(rotation) * math::forward();
		camera.set(vmax::CameraPitch, angles.x);
		camera.set(vmax::CameraYaw, -angles.y);
		camera.set(vmax::CameraRoll, angles.z);
		camera.set(vmax::CameraZoom, distance);
		camera.set(vmax::CameraOrigin, vmaxVector(vmaxAxes(position + forward * distance)));
	}
	return camera;
}

static const char *vmaxInterpolationName(scenegraph::InterpolationType type) {
	switch (type) {
	case scenegraph::InterpolationType::Instant:
		return "step";
	case scenegraph::InterpolationType::CatmullRom:
		return "catmullrom";
	case scenegraph::InterpolationType::CubicBezier:
		return "bezier";
	default:
		return "linear";
	}
}

static json::Json vmaxAnimVector3(const math::Vec3f &v) {
	json::Json vec = json::Json::object();
	vec.set("x", v.x);
	vec.set("y", v.y);
	vec.set("z", v.z);
	json::Json value = json::Json::object();
	value.set("kind", "vector3");
	value.set("vector3", vec);
	return value;
}

static json::Json vmaxAnimKey(float time, scenegraph::InterpolationType interpolation, const json::Json &value) {
	json::Json key = json::Json::object();
	key.set("id", core::UUID::generate().str());
	key.set("time", time);
	key.set("interpolation", vmaxInterpolationName(interpolation));
	key.set("value", value);
	return key;
}

static bool writeVmaxAnimations(const scenegraph::SceneGraph &graph, io::Archive &archive) {
	json::Json clips = json::Json::array();
	json::Json composition = json::Json::array();
	const float fps = 24.0f;

	for (const core::String &animName : graph.animations()) {
		if (animName == DEFAULT_ANIMATION) {
			continue;
		}

		json::Json tracks = json::Json::array();
		float maxTime = 0.0f;
		core::UUID firstTarget;

		for (const auto &entry : graph.nodes()) {
			const scenegraph::SceneGraphNode &node = entry->second;
			if (node.isRootNode() || !node.uuid().isValid()) {
				continue;
			}
			if (!node.allKeyFrames().hasKey(animName)) {
				continue;
			}
			const scenegraph::SceneGraphKeyFrames &kfs = node.keyFrames(animName);
			if (kfs.size() <= 1u) {
				continue;
			}

			scenegraph::SceneGraphTransform rest;
			if (node.allKeyFrames().hasKey(DEFAULT_ANIMATION) && !node.keyFrames(DEFAULT_ANIMATION).empty()) {
				rest = node.keyFrames(DEFAULT_ANIMATION)[0].transform();
			} else {
				rest = kfs[0].transform();
			}
			const math::Vec3f restTranslation = rest.localTranslation();
			const math::Quatf restOrientation = rest.localOrientation();
			const math::Vec3f restScale = rest.localScale();

			json::Json positionKeys = json::Json::array();
			json::Json rotationKeys = json::Json::array();
			json::Json scaleKeys = json::Json::array();
			bool hasPosition = false;
			bool hasRotation = false;
			bool hasScale = false;

			for (const scenegraph::SceneGraphKeyFrame &kf : kfs) {
				const float time = (float)kf.frameIdx / fps;
				maxTime = core_max(maxTime, time);
				const scenegraph::SceneGraphTransform &t = kf.transform();

				const math::Vec3f deltaPos = vmaxAxes(t.localTranslation() - restTranslation);
				positionKeys.push(vmaxAnimKey(time, kf.interpolation, vmaxAnimVector3(deltaPos)));
				if (math::any(math::epsilonNotEqual(deltaPos, math::Vec3f(0.0f), 0.001f))) {
					hasPosition = true;
				}

				const math::Quatf deltaRot = math::normalize(math::conjugate(restOrientation) * t.localOrientation());
				const math::Vec3f deltaDeg = vmaxAxes(math::degrees(math::eulerAngles(deltaRot)));
				rotationKeys.push(vmaxAnimKey(time, kf.interpolation, vmaxAnimVector3(deltaDeg)));
				if (math::any(math::epsilonNotEqual(deltaDeg, math::Vec3f(0.0f), 0.1f))) {
					hasRotation = true;
				}

				const math::Vec3f curScale = t.localScale();
				const math::Vec3f scaleRatio(
					restScale.x != 0.0f ? curScale.x / restScale.x : curScale.x,
					restScale.y != 0.0f ? curScale.y / restScale.y : curScale.y,
					restScale.z != 0.0f ? curScale.z / restScale.z : curScale.z);
				const math::Vec3f scaleOut = vmaxAxes(scaleRatio);
				scaleKeys.push(vmaxAnimKey(time, kf.interpolation, vmaxAnimVector3(scaleOut)));
				if (math::any(math::epsilonNotEqual(scaleOut, math::Vec3f(1.0f), 0.001f))) {
					hasScale = true;
				}
			}

			auto pushTrack = [&](const char *channel, const json::Json &keys) {
				json::Json track = json::Json::object();
				track.set("id", core::UUID::generate().str());
				track.set("channel", channel);
				track.set("targetID", node.uuid().str());
				track.set("keyframes", keys);
				tracks.push(track);
			};
			if (hasPosition) {
				pushTrack("position", positionKeys);
			}
			if (hasRotation) {
				pushTrack("rotation", rotationKeys);
			}
			if (hasScale) {
				pushTrack("scale", scaleKeys);
			}
			if ((hasPosition || hasRotation || hasScale) && !firstTarget.isValid()) {
				firstTarget = node.uuid();
			}
		}

		if (tracks.empty()) {
			continue;
		}

		const core::String clipId = core::UUID::generate().str();
		json::Json clip = json::Json::object();
		clip.set("id", clipId);
		clip.set("name", animName);
		clip.set("duration", maxTime <= 0.0f ? 1.0f : maxTime);
		clip.set("frameRate", fps);
		clip.set("loopMode", "loop");
		clip.set("tracks", tracks);
		clip.set("markers", json::Json::array());
		clips.push(clip);

		if (firstTarget.isValid()) {
			json::Json assign = json::Json::object();
			assign.set("element_id", firstTarget.str());
			assign.set("clip_id", clipId);
			assign.set("start_time", 0);
			assign.set("playback_speed", 1);
			composition.push(assign);
		}
	}

	if (clips.empty()) {
		return true;
	}

	json::Json root = json::Json::object();
	root.set("format_version", 1);
	root.set("clips", clips);
	root.set("scene_composition", composition);
	core::ScopedPtr<io::SeekableWriteStream> stream(archive.writeStream("animations.vmaxa"));
	return stream && stream->writeString(root.dump(2), false);
}

static bool writeVmaxPackage(const scenegraph::SceneGraph &graph, io::Archive &archive, const SaveContext &ctx) {
	json::Json scene = json::Json::object();
	scene.set(vmax::Version, 4);
	scene.set(vmax::Properties, vmaxProperties(graph.root()));
	const auto &root = graph.root();
	const char *floatKeys[] = {
		vmax::AmbientIntensity, vmax::EnvironmentIntensity, vmax::OutlineSize, vmax::Saturation,
		vmax::ShadowIntensity, vmax::Temperature, vmax::Contrast, vmax::Tint, vmax::BloomRadius,
		vmax::BloomIntensity, vmax::BloomThreshold, vmax::OutlineIntensity};
	const float defaults[] = {0.25f, 0.5f, 2.0f, 1.0f, 1.0f, 0.0f, 0.0f, 0.0f, 4.0f, 0.6f, 1.0f, 0.4f};
	for (int i = 0; i < lengthof(floatKeys); ++i) {
		const core::String property = core::String("vmax_") + floatKeys[i];
		scene.set(floatKeys[i], root.property(property).empty() ? defaults[i] : root.propertyf(property));
	}
	if (!root.property(scenegraph::PropSunShadows).empty()) {
		scene.set(vmax::ShadowIntensity, root.property(scenegraph::PropSunShadows) == "true" ?
								core_max(0.001f, scene.get(vmax::ShadowIntensity).floatVal()) : 0.0f);
	}
	scene.set(vmax::SunIntensity, root.property(scenegraph::PropSunIntensity).empty() ?
									 0.5f : root.propertyf(scenegraph::PropSunIntensity));
	scene.set(vmax::SunColor, root.property(scenegraph::PropSunColor).empty() ?
								 "#FFFFFFFF" : root.property(scenegraph::PropSunColor));
	scene.set(vmax::Background, root.property("background").empty() ? "#FBFBFBFF" : root.property("background"));
	scene.set(vmax::ActiveFace, root.property("vmax_af").empty() ? "t" : root.property("vmax_af"));
	scene.set(vmax::NativeRenderFlag, root.property("vmax_nrn").empty() || root.property("vmax_nrn") == "true");
	scene.set(vmax::ScreenSpaceReflections, root.property("vmax_ssr") == "true");
	const json::Json camera = vmaxCamera(graph);
	scene.set(vmax::Camera, camera);
	json::Json objects = json::Json::array();
	json::Json groups = json::Json::array();
	int objectIndex = 0;
	const bool rootTransform = root.transform(0).localMatrix() != math::Mat4f(1.0f);
	if (rootTransform) {
		json::Json group = vmaxNode(root, core::UUID());
		group.set(vmax::GroupName, root.name());
		groups.push(group);
	}
	for (auto iter = graph.beginAll(); iter != graph.end(); ++iter) {
		const scenegraph::SceneGraphNode &node = *iter;
		if (node.isRootNode()) {
			continue;
		}
		const auto *parent = graph.parentNode(node);
		const core::UUID pid = parent && (!parent->isRootNode() || rootTransform) ? parent->uuid() : core::UUID();
		if (!node.isAnyModelNode()) {
			json::Json group = vmaxNode(node, pid);
			group.set(vmax::GroupName, node.name());
			if (node.isCameraNode() || node.isPointNode() || node.isParticleEmitterNode()) {
				group.set(vmax::NodeType, node.isCameraNode() ? "camera" : "point");
			}
			groups.push(group);
			if (node.uuid() == graph.activeNodeUUID()) {
				scene.set(vmax::ActiveGroup, node.uuid().str());
			}
			continue;
		}
		const voxel::RawVolume *volume = graph.resolveVolume(node);
		if (!volume) {
			return false;
		}
		const auto &palette = graph.resolvePalette(node);
		const auto parts = vmaxParts(*volume, palette);
		const bool split = parts.size() > 1 || !node.children().empty();
		if (split || parts.empty()) {
			json::Json group = vmaxNode(node, pid);
			group.set(vmax::GroupName, node.name());
			groups.push(group);
		}
		int partIndex = 0;
		for (const VmaxExportPart &part : parts) {
			ctx.report("object", objectIndex, (int)graph.size(scenegraph::SceneGraphNodeType::AllModels));
			const core::String &suffix = objectIndex == 0 ? "" : core::String::format("%i", objectIndex + 1);
			const core::String &dataName = "contents" + suffix + ".vmaxb";
			const core::String &paletteName = vmaxPaletteFileForContents(dataName);
			const core::String &settingsName = vmaxPaletteSettingsFile(paletteName);
			const util::BinaryPList &settings = vmaxPaletteSettings(palette, part);
			const core::UUID uuid = split ? core::UUID::generate() : node.uuid();
			{
				core::ScopedPtr<io::SeekableWriteStream> stream(archive.writeStream(dataName));
				if (!stream || !writeVmaxObject(*stream, *volume, part, settings, uuid, camera)) {
					return false;
				}
			}
			{
				core::ScopedPtr<io::SeekableWriteStream> stream(archive.writeStream(settingsName));
				if (!stream || !settings.write(*stream)) {
					return false;
				}
			}
			{
				core::ScopedPtr<io::SeekableWriteStream> stream(archive.writeStream(paletteName));
				uint8_t rgba[256 * 4]{};
				core_memcpy(rgba, settings.getDictEntry("colors").asData().data(), 255 * 4);
				if (!stream || !image::Image::writePNG(*stream, rgba, 256, 1, 4)) {
					return false;
				}
			}
			const math::Vec3i &dims = volume->region().getDimensionsInVoxels();
			const math::Vec3f offset = math::Vec3f(volume->region().getLowerCorner()) - node.pivot() * math::Vec3f(dims);
			json::Json object = vmaxNode(node, split ? node.uuid() : pid, offset);
			if (split) {
				object.set(vmax::Id, uuid.str());
				object.set(vmax::Position, vmaxVector(vmaxAxes(offset)));
				object.set(vmax::Rotation, json::Json::parse("[0,0,1,0]"));
				object.set(vmax::Scale, vmaxVector(math::Vec3f(1.0f)));
			}
			object.set(vmax::ObjectName, split ? core::String::format("%s-%i", node.name().c_str(), ++partIndex) : node.name());
			object.set(vmax::ContentsFile, dataName);
			object.set(vmax::PaletteFile, paletteName);
			object.set(vmax::HistoryFile, "");
			object.set(vmax::Index, vmaxVector(math::Vec3f((float)objectIndex, 0.0f, 0.0f)));
			object.set(vmax::Alignment, "f");
			object.set(vmax::PivotAlignment, "4");
			object.set(vmax::PivotFace, "8");
			object.set(vmax::BoundsCenter, vmaxVector(vmaxAxes(math::Vec3f(dims) * 0.5f)));
			object.set(vmax::BoundsMin, vmaxVector(-vmaxAxes(math::Vec3f(dims) * 0.5f)));
			object.set(vmax::BoundsMax, vmaxVector(vmaxAxes(math::Vec3f(dims) * 0.5f)));
			objects.push(object);
			if (node.uuid() == graph.activeNodeUUID()) {
				scene.set(split ? vmax::ActiveGroup : vmax::ActiveObject, node.uuid().str());
			}
			++objectIndex;
		}
	}
	scene.set(vmax::Objects, objects);
	scene.set(vmax::Groups, groups);
	{
		core::ScopedPtr<io::SeekableWriteStream> stream(archive.writeStream("scene.json"));
		if (!stream || !stream->writeString(scene.dump(), false)) {
			return false;
		}
	}
	return writeVmaxAnimations(graph, archive);
}

bool VMaxFormat::saveGroups(const scenegraph::SceneGraph &sceneGraph, const core::String &filename,
						   const io::ArchivePtr &archive, const SaveContext &ctx) {
	io::BufferedReadWriteStream output;
	if (core::string::extractExtension(filename) == "vmaxb") {
		if (sceneGraph.size(scenegraph::SceneGraphNodeType::AllModels) != 1) {
			Log::error("Standalone vmaxb export requires one model; use vmax or vmax.zip for scenes");
			return false;
		}
		const scenegraph::SceneGraphNode *node = sceneGraph.firstModelNode();
		const voxel::RawVolume &volume = *sceneGraph.resolveVolume(*node);
		const core::DynamicArray<VmaxExportPart> parts = vmaxParts(volume, sceneGraph.resolvePalette(*node));
		if (parts.size() != 1u) {
			Log::error("Standalone vmaxb supports up to 255 colors and 8 materials; use vmax or vmax.zip");
			return false;
		}
		const auto settings = vmaxPaletteSettings(sceneGraph.resolvePalette(*node), parts[0]);
		if (!writeVmaxObject(output, volume, parts[0], settings, node->uuid(), vmaxCamera(sceneGraph))) {
			return false;
		}
	} else {
		io::ZipArchive zip;
		if (!zip.init(&output) || !writeVmaxPackage(sceneGraph, zip, ctx)) {
			return false;
		}
		if (ctx.thumbnailCreator) {
			ThumbnailContext thumbnailContext;
			const auto image = createThumbnail(sceneGraph, ctx.thumbnailCreator, thumbnailContext);
			if (image && image->isLoaded()) {
				core::ScopedPtr<io::SeekableWriteStream> thumbnail(zip.writeStream("QuickLook/Thumbnail.png"));
				if (!thumbnail || !image->writePNG(*thumbnail)) {
					return false;
				}
			}
		}
		zip.shutdown();
	}
	core::ScopedPtr<io::SeekableWriteStream> stream(archive->writeStream(filename));
	return stream && stream->write(output.getBuffer(), output.size()) == output.size();
}

#undef jsonVec
#undef jsonInt
#undef jsonFloat
#undef jsonBool
#undef jsonString
#undef wrap

} // namespace voxelformat
