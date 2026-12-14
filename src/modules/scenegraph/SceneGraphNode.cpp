/**
 * @file
 */

#include "color/ColorUtil.h"
#include "SceneGraphNode.h"
#include "core/Assert.h"
#include "core/UUID.h"
#include "core/Log.h"
#include "core/StringUtil.h"
#include "io/FormatDescription.h"
#include "palette/NormalPalette.h"
#include "palette/Palette.h"
#include "scenegraph/SceneGraph.h"
#include "scenegraph/SceneGraphAnimation.h"
#include "voxel/MaterialColor.h"
#include "voxel/RawVolume.h"
#include "voxel/Region.h"
#include "voxel/Voxel.h"
#include "voxelutil/VolumeVisitor.h"
#include "voxelutil/VoxelUtil.h"
#include "math/Quatf.h"
#include "math/Scalar.h"
#include <SDL3/SDL_stdinc.h>
#include "math/Vec3f.h"

namespace scenegraph {

SceneGraphNode::SceneGraphNode(SceneGraphNode &&move) noexcept {
	_volume = move._volume;
	move._volume = nullptr;
	_name = core::move(move._name);
	_id = move._id;
	move._id = InvalidNodeId;
	_uuid = move._uuid;
	_referenceUUID = move._referenceUUID;
	move._referenceUUID = core::UUID();
	_palette = core::move(move._palette);
	_normalPalette = core::move(move._normalPalette);
	_ikConstraint = core::move(move._ikConstraint);
	_blobData = core::move(move._blobData);
	_color = move._color;
	_opacity = move._opacity;
	_parent = move._parent;
	move._parent = core::UUID();
	_pivot = move._pivot;
	_keyFrames = move._keyFrames;
	move._keyFrames = nullptr;
	_keyFramesMap = core::move(move._keyFramesMap);
	_properties = core::move(move._properties);
	_children = core::move(move._children);
	_type = move._type;
	move._type = SceneGraphNodeType::Max;
	_flags = move._flags;
	move._flags &= ~VolumeOwned;
}

SceneGraphNode::~SceneGraphNode() {
	release();
}

SceneGraphNode &SceneGraphNode::operator=(SceneGraphNode &&move) noexcept {
	if (&move == this) {
		return *this;
	}
	if (move._flags & VolumeOwned) {
		setVolume(move._volume);
	} else {
		setUnownedVolume(move._volume);
	}
	move._volume = nullptr;
	_name = core::move(move._name);
	_id = move._id;
	move._id = InvalidNodeId;
	_uuid = move._uuid;
	_referenceUUID = move._referenceUUID;
	move._referenceUUID = core::UUID();
	_palette = core::move(move._palette);
	_normalPalette = core::move(move._normalPalette);
	_ikConstraint = core::move(move._ikConstraint);
	_blobData = core::move(move._blobData);
	_color = move._color;
	_opacity = move._opacity;
	_parent = move._parent;
	move._parent = core::UUID();
	_pivot = move._pivot;
	_keyFrames = move._keyFrames;
	move._keyFrames = nullptr;
	_keyFramesMap = core::move(move._keyFramesMap);
	_properties = core::move(move._properties);
	_children = core::move(move._children);
	_type = move._type;
	_flags = move._flags;
	move._flags &= ~VolumeOwned;
	return *this;
}

SceneGraphNode::SceneGraphNode(SceneGraphNodeType type, const core::UUID &uuid)
	: _type(type), _flags(VolumeOwned | Visible), _uuid(uuid) {
	if (!_uuid.isValid()) {
		_uuid = core::UUID::generate();
	}
	// ensure that there is at least one animation with keyframes
	setAnimation(DEFAULT_ANIMATION);
}

bool SceneGraphNode::addAnimation(const core::String &anim) {
	if (_keyFramesMap.hasKey(anim)) {
		Log::debug("Animation %s already exists", anim.c_str());
		return false;
	}
	SceneGraphKeyFrames frames;
	frames.emplace_back(SceneGraphKeyFrame{});
	_keyFramesMap.emplace(anim, core::move(frames));
	Log::debug("Added animation %s to node %s (%i)", anim.c_str(), _name.c_str(), _id);
	return true;
}

bool SceneGraphNode::removeAnimation(const core::String &anim) {
	auto iter = _keyFramesMap.find(anim);
	if (iter == _keyFramesMap.end()) {
		return false;
	}
	if (_keyFrames == &iter->value) {
		_keyFrames = nullptr;
	}
	_keyFramesMap.erase(iter);
	if (_keyFramesMap.empty()) {
		setAnimation(DEFAULT_ANIMATION);
	}
	return true;
}

bool SceneGraphNode::setAnimation(const core::String &anim) {
	auto iter = _keyFramesMap.find(anim);
	if (iter == _keyFramesMap.end()) {
		Log::debug("Node %s (%i) doesn't have animation %s yet - adding it now", _name.c_str(), _id, anim.c_str());
		if (!addAnimation(anim)) {
			Log::error("Failed to add animation %s to node '%s' (%i)", anim.c_str(), _name.c_str(), _id);
			return false;
		}
		iter = _keyFramesMap.find(anim);
	}

	if (_keyFrames == &iter->value) {
		return true;
	}

	Log::debug("Switched animation for node %s (%i) to %s", _name.c_str(), _id, anim.c_str());
	_keyFrames = &iter->value;
	core_assert_msg(!_keyFrames->empty(), "Empty keyframes for anim %s", anim.c_str());
	core_assert(keyFramesValidate());
	return true;
}

voxel::Region SceneGraphNode::remapToPalette(const palette::Palette &newPalette, int skipColorIndex) {
	if (type() != SceneGraphNodeType::Model) {
		return voxel::Region::InvalidRegion;
	}
	return voxelutil::remapToPalette(volume(), palette(), newPalette, skipColorIndex);
}

void SceneGraphNode::setNormalPalette(const palette::NormalPalette &normalPalette) {
	if (normalPalette.size() <= 0) {
		return;
	}
	_normalPalette.setValue(normalPalette);
	_normalPalette.value()->markDirty();
}

bool SceneGraphNode::hasNormalPalette() const {
	return _normalPalette.hasValue();
}

palette::NormalPalette &SceneGraphNode::normalPalette() const {
	if (!hasNormalPalette()) {
		_normalPalette.setValue(voxel::getNormalPalette());
	}
	return *_normalPalette.value();
}

bool SceneGraphNode::hasPalette() const {
	return _palette.hasValue();
}

void SceneGraphNode::setPalette(const palette::Palette &palette) {
	if (palette.size() <= 0) {
		return;
	}
	_palette.setValue(palette);
	_palette.value()->markDirty();
}

palette::Palette &SceneGraphNode::palette() const {
	if (!_palette.hasValue()) {
		_palette.setValue(voxel::getPalette());
	}
	return *_palette.value();
}

bool SceneGraphNode::hasVoxels() const {
	if (_type != SceneGraphNodeType::Model) {
		return false;
	}
	const voxel::RawVolume *v = volume();
	if (v == nullptr || v->isEmpty(v->region())) {
		return false;
	}
	return true;
}

bool SceneGraphNode::removeUnusedColors(bool reindexPalette) {
	voxel::RawVolume *v = volume();
	if (v == nullptr) {
		return false;
	}
	core::Array<bool, palette::PaletteMaxColors> usedColors;
	usedColors.fill(false);

	palette::Palette &pal = palette();
	voxelutil::visitVolumeParallel(*v, [&usedColors] (int x, int y, int z, const voxel::Voxel& voxel) {
		usedColors[voxel.getColor()] = true;
	});
	int unused = 0;
	for (size_t i = 0; i < palette::PaletteMaxColors; ++i) {
		if (!usedColors[i]) {
			++unused;
		}
	}
	if (unused >= palette::PaletteMaxColors) {
		Log::warn("Removing all colors from the palette is not allowed");
		return false;
	}
	Log::debug("Unused colors: %i", unused);
	if (reindexPalette) {
		int newMappingPos = 0;
		core::Array<uint8_t, palette::PaletteMaxColors> newMapping;
		for (size_t i = 0; i < palette::PaletteMaxColors; ++i) {
			if (usedColors[i]) {
				newMapping[i] = newMappingPos++;
			}
		}
		palette::Palette newPalette;
		for (size_t i = 0; i < palette::PaletteMaxColors; ++i) {
			if (usedColors[i]) {
				newPalette.setColor(newMapping[i], pal.color(i));
				newPalette.setMaterial(newMapping[i], pal.material(i));
			}
		}
		core_assert(newPalette.colorCount() > 0);
		pal = newPalette;
		auto func = [v, &newMapping, &pal](int x, int y, int z, const voxel::Voxel &voxel) {
			v->setVoxel(x, y, z, voxel::createVoxel(pal, newMapping[voxel.getColor()]));
		};
		voxelutil::visitVolumeParallel(*v, func);
		pal.markDirty();
		pal.markSave();
	} else {
		for (size_t i = 0; i < pal.size(); ++i) {
			if (!usedColors[i]) {
				pal.setColor(i, color::RGBA(127, 127, 127, 255));
			}
		}
		pal.markDirty();
		pal.markSave();
	}
	return true;
}

void SceneGraphNode::fixErrors() {
	if (_type == SceneGraphNodeType::Model) {
		if (_volume == nullptr) {
			createVolume(voxel::Region(0, 0));
		}
	}
	for (const auto &e : _keyFramesMap) {
		if (e->value.empty()) {
			continue;
		}
		for (SceneGraphKeyFrame &kf : e->value) {
			if (!kf.transform().validate()) {
				kf.transform() = SceneGraphTransform();
			}
		}
	}
}

bool SceneGraphNode::validate() const {
	if (_type == SceneGraphNodeType::Model) {
		if (_volume == nullptr) {
			Log::error("Model node %s (%i) has no volume", _name.c_str(), _id);
			return false;
		}
	}
	if (_type == SceneGraphNodeType::ModelReference) {
		if (!_referenceUUID.isValid()) {
			Log::error("Model reference node %s (%i) has no reference", _name.c_str(), _id);
			return false;
		}
	}
	for (const auto &e : _keyFramesMap) {
		if (e->value.empty()) {
			continue;
		}
		for (const SceneGraphKeyFrame &kf : e->value) {
			if (!kf.transform().validate()) {
				Log::error("Invalid keyframe %i for node %s (%i)", kf.frameIdx, _name.c_str(), _id);
				return false;
			}
		}
	}
	return true;
}

bool SceneGraphNode::setPivot(const math::Vec3f &pivot) {
	core_assert_msg(!math::isnan(pivot.x), "x is nan");
	core_assert_msg(!math::isnan(pivot.y), "y is nan");
	core_assert_msg(!math::isnan(pivot.z), "z is nan");
	core_assert_msg(!math::isinf(pivot.x), "x is inf");
	core_assert_msg(!math::isinf(pivot.y), "y is inf");
	core_assert_msg(!math::isinf(pivot.z), "z is inf");
	_pivot = pivot;
	return true;
}

const math::Vec3f &SceneGraphNode::pivot() const {
	return _pivot;
}

math::Vec3f SceneGraphNode::worldPivot() const {
	const voxel::Region &r = region();
	return r.getLowerCornerf() + _pivot * math::Vec3f(r.getDimensionsInVoxels());
}

void SceneGraphNode::localTranslate(const math::Vec3f &localTranslation) {
	Log::debug("Translate the node by %f %f %f", localTranslation.x, localTranslation.y, localTranslation.z);
	for (auto *keyFrames : _keyFramesMap) {
		for (SceneGraphKeyFrame &keyFrame : keyFrames->value) {
			SceneGraphTransform &transform = keyFrame.transform();
			transform.setLocalTranslation(transform.localTranslation() + localTranslation);
		}
	}
}

void SceneGraphNode::setTranslation(const math::Vec3f &translation, bool world) {
	for (auto *keyFrames : _keyFramesMap) {
		for (SceneGraphKeyFrame &keyFrame : keyFrames->value) {
			SceneGraphTransform &transform = keyFrame.transform();
			if (world) {
				transform.setWorldTranslation(translation);
			} else {
				transform.setLocalTranslation(translation);
			}
		}
	}
}

void SceneGraphNode::setScale(const math::Vec3f &scale, bool world) {
	for (auto *keyFrames : _keyFramesMap) {
		for (SceneGraphKeyFrame &keyFrame : keyFrames->value) {
			SceneGraphTransform &transform = keyFrame.transform();
			if (world) {
				transform.setWorldScale(scale);
			} else {
				transform.setLocalScale(scale);
			}
		}
	}
}

void SceneGraphNode::setRotation(const math::Quatf &rotation, bool world) {
	for (auto *keyFrames : _keyFramesMap) {
		for (SceneGraphKeyFrame &keyFrame : keyFrames->value) {
			SceneGraphTransform &transform = keyFrame.transform();
			if (world) {
				transform.setWorldOrientation(rotation);
			} else {
				transform.setLocalOrientation(rotation);
			}
		}
	}
}

void SceneGraphNode::release() {
	if (_flags & VolumeOwned) {
		delete _volume;
		releaseOwnership();
	}
	_volume = nullptr;
}

void SceneGraphNode::releaseOwnership() {
	_flags &= ~VolumeOwned;
}

void SceneGraphNode::setVolume(voxel::RawVolume *volume) {
	core_assert_msg(_type == SceneGraphNodeType::Model, "Expected to get a model node, but got a node with type %i",
					(int)_type);
	release();
	_flags |= VolumeOwned;
	_volume = volume;
}

void SceneGraphNode::setUnownedVolume(const voxel::RawVolume *volume) {
	core_assert_msg(_type == SceneGraphNodeType::Model, "Expected to get a model node, but got a node with type %i",
					(int)_type);
	release();
	_volume = const_cast<voxel::RawVolume *>(volume);
}

void SceneGraphNode::createVolume(const voxel::Region &region) {
	setVolume(new voxel::RawVolume(region));
}

bool SceneGraphNode::isReferenceNode() const {
	return _type == SceneGraphNodeType::ModelReference;
}

bool SceneGraphNode::isAnyModelNode() const {
	return _type == SceneGraphNodeType::Model || _type == SceneGraphNodeType::ModelReference;
}

bool SceneGraphNode::isCameraNode() const {
	return _type == scenegraph::SceneGraphNodeType::Camera;
}

bool SceneGraphNode::isModelNode() const {
	return _type == SceneGraphNodeType::Model;
}

bool SceneGraphNode::isGroupNode() const {
	return _type == SceneGraphNodeType::Group;
}

bool SceneGraphNode::isPointNode() const {
	return _type == SceneGraphNodeType::Point;
}

bool SceneGraphNode::isParticleEmitterNode() const {
	return _type == SceneGraphNodeType::ParticleEmitter;
}

bool SceneGraphNode::isRootNode() const {
	return _type == SceneGraphNodeType::Root;
}

bool SceneGraphNode::isReferenceable() const {
	return _type == SceneGraphNodeType::Model;
}

const core::UUID &SceneGraphNode::referenceUUID() const {
	return _referenceUUID;
}

bool SceneGraphNode::hasReference() const {
	return _referenceUUID.isValid();
}

bool SceneGraphNode::setReference(const SceneGraphNode &modelNode, bool forceChangeNodeType) {
	if (!modelNode.isModelNode()) {
		Log::error("Can't reference node %i ('%s') of type %i - only Model nodes are allowed", modelNode.id(),
				   modelNode.name().c_str(), (int)modelNode.type());
		return false;
	}
	if (!modelNode.uuid().isValid()) {
		Log::error("Can't reference node %i ('%s') - invalid UUID", modelNode.id(), modelNode.name().c_str());
		return false;
	}
	if (_type != SceneGraphNodeType::ModelReference) {
		if (forceChangeNodeType) {
			setUnownedVolume(nullptr);
			_type = SceneGraphNodeType::ModelReference;
		} else {
			return false;
		}
	}
	_referenceUUID = modelNode.uuid();
	return true;
}

void SceneGraphNode::setReferenceUUID(const core::UUID &uuid) {
	_referenceUUID = uuid;
}

void SceneGraphNode::clearReference() {
	_referenceUUID = core::UUID();
}

bool SceneGraphNode::unreferenceModelNode(const SceneGraphNode &node) {
	if (_type != SceneGraphNodeType::ModelReference) {
		Log::error("Failed to unreference - %i is no reference node", _id);
		return false;
	}
	core_assert(_referenceUUID.isValid());
	if (node.type() != SceneGraphNodeType::Model) {
		Log::error("Failed to unreference - node %i is no model node", node.id());
		return false;
	}
	if (node.uuid() != _referenceUUID) {
		Log::error("This node wasn't referenced - can't unreference from %s, expected %s", node.uuid().str().c_str(),
				   _referenceUUID.str().c_str());
		return false;
	}
	_type = SceneGraphNodeType::Model;
	_referenceUUID = core::UUID();
	setVolume(new voxel::RawVolume(node.volume()));
	setPalette(node.palette());
	return true;
}

const voxel::Region &SceneGraphNode::region() const {
	if (_volume == nullptr) {
		return voxel::Region::InvalidRegion;
	}
	return _volume->region();
}

bool SceneGraphNode::hasSelection() const {
	if (_volume == nullptr) {
		return false;
	}
	return _volume->hasFlags(_volume->region(), voxel::FlagOutline);
}

void SceneGraphNode::invertSelection() {
	if (_volume == nullptr) {
		return;
	}
	_volume->toggleFlags(_volume->region(), voxel::FlagOutline);
}

void SceneGraphNode::clearSelection() {
	if (_volume == nullptr) {
		return;
	}
	_volume->removeFlags(_volume->region(), voxel::FlagOutline);
}

void SceneGraphNode::select(const voxel::Region &region) {
	if (_volume == nullptr) {
		return;
	}
	if (!region.isValid()) {
		return;
	}
	voxel::Region clamped = region;
	if (!clamped.cropTo(_volume->region())) {
		return;
	}
	_volume->setFlags(clamped, voxel::FlagOutline);
}

void SceneGraphNode::unselect(const voxel::Region &region) {
	if (_volume == nullptr) {
		return;
	}
	if (!region.isValid()) {
		return;
	}
	voxel::Region clamped = region;
	if (!clamped.cropTo(_volume->region())) {
		return;
	}
	_volume->removeFlags(clamped, voxel::FlagOutline);
}

bool SceneGraphNode::isLeaf() const {
	return _children.empty();
}

bool SceneGraphNode::addChild(const core::UUID &uuid) {
	if (!uuid.isValid()) {
		return false;
	}
	for (const core::UUID &childUUID : _children) {
		if (childUUID == uuid) {
			return false;
		}
	}
	_children.push_back(uuid);
	return true;
}

bool SceneGraphNode::removeChild(const core::UUID &uuid) {
	const int n = (int)_children.size();
	for (int i = 0; i < n; ++i) {
		if (_children[i] == uuid) {
			_children.erase(i);
			return true;
		}
	}
	return false;
}

const SceneGraphNodeChildren &SceneGraphNode::children() const {
	return _children;
}

const SceneGraphNodeProperties &SceneGraphNode::properties() const {
	return _properties;
}

void SceneGraphNode::setProperties(const SceneGraphNodeProperties &properties) {
	_properties = properties;
	updatePhysicsBodyFlags(property(PropPhysicsBodyType));
}

bool SceneGraphNode::removeProperty(const core::String &key) {
	if (key == PropPhysicsBodyType) {
		_flags &= ~(PhysicsStatic | PhysicsKinematic);
	}
	return _properties.remove(key);
}

void SceneGraphNode::updatePhysicsBodyFlags(const core::String &value) {
	_flags &= ~(PhysicsStatic | PhysicsKinematic);
	if (value == PhysicsBodyTypeNames[(int)PhysicsBodyType::Static]) {
		_flags |= PhysicsStatic;
	} else if (value == PhysicsBodyTypeNames[(int)PhysicsBodyType::Kinematic]) {
		_flags |= PhysicsKinematic;
	}
}

void SceneGraphNode::setPhysicsBodyType(PhysicsBodyType type) {
	setProperty(PropPhysicsBodyType, PhysicsBodyTypeNames[(int)type]);
}

static float physicsProperty(const SceneGraphNode &node, const char *key, double min, double max, float fallback) {
	double value;
	if (core::string::parseDouble(node.property(key), value) && value >= min && value <= max) {
		return (float)value;
	}
	return fallback;
}

float SceneGraphNode::physicsFriction() const {
	return physicsProperty(*this, PropPhysicsFriction, 0.0, 1.0, 1.0f - KinematicBody::DefaultFrictionDecay);
}

float SceneGraphNode::physicsMass() const {
	return physicsProperty(*this, PropPhysicsMass, KinematicBody::MinMass, KinematicBody::MaxMass, KinematicBody::DefaultMass);
}

float SceneGraphNode::physicsBounciness() const {
	return physicsProperty(*this, PropPhysicsBounciness, 0.0, 1.0, 0.0f);
}

core::String SceneGraphNode::property(const core::String &key) const {
	core::String value;
	_properties.get(key, value);
	return value;
}

float SceneGraphNode::propertyf(const core::String &key) const {
	return property(key).toFloat();
}

void SceneGraphNode::addProperties(const SceneGraphNodeProperties &map) {
	for (const auto &entry : map) {
		setProperty(entry->key, entry->value);
	}
}

bool SceneGraphNode::setProperty(const core::String &key, const char *value) {
	setProperty(key, core::String(value));
	return true;
}

bool SceneGraphNode::setProperty(const core::String &key, bool value) {
	setProperty(key, core::string::toString(value));
	return true;
}

bool SceneGraphNode::setProperty(const core::String& key, float value) {
	return setProperty(key, core::string::toString(value));
}

bool SceneGraphNode::setProperty(const core::String& key, uint32_t value) {
	return setProperty(key, core::string::toString(value));
}

bool SceneGraphNode::setProperty(const core::String& key, color::RGBA value) {
	return setProperty(key, color::toHex(value, true));
}

bool SceneGraphNode::setProperty(const core::String &key, const core::String &value) {
	auto iter = _properties.find(key);
	if (iter != _properties.end()) {
		if (iter->value == value) {
			return false;
		}
	}
	_properties.put(key, value);
	if (key == PropPhysicsBodyType) {
		updatePhysicsBodyFlags(value);
	}
	return true;
}

SceneGraphKeyFrame &SceneGraphNode::keyFrame(KeyFrameIndex keyFrameIdx) {
	SceneGraphKeyFrames *kfs = keyFrames();
	core_assert(kfs != nullptr);
	if ((int)kfs->size() <= keyFrameIdx) {
		kfs->resize(keyFrameIdx + 1);
	}
	return (*kfs)[keyFrameIdx];
}

const SceneGraphKeyFrame *SceneGraphNode::keyFrame(KeyFrameIndex keyFrameIdx) const {
	const SceneGraphKeyFrames &kfs = keyFrames();
	if ((int)kfs.size() <= keyFrameIdx) {
		return nullptr;
	}
	return &kfs[keyFrameIdx];
}

bool SceneGraphNode::keyFramesValidate() const {
	const SceneGraphKeyFrames &kfs = keyFrames();
	if (kfs.empty()) {
		Log::error("Invalid key frames: We need at least one key frame for each animation");
		return false;
	}
	int lastKeyFrameIdx = -1;
	for (const SceneGraphKeyFrame &kf : kfs) {
		if (kf.frameIdx < 0) {
			Log::error("Invalid key frames: index is invalid: %i", kf.frameIdx);
			return false;
		}
		if (kf.frameIdx <= lastKeyFrameIdx) {
			Log::error("Invalid key frames: index is not sorted: %i <= %i", kf.frameIdx, lastKeyFrameIdx);
			return false;
		}
		lastKeyFrameIdx = kf.frameIdx;
	}
	return true;
}

KeyFrameVisibility SceneGraphNode::visibilityForFrame(FrameIndex frame) const {
	const auto &keys = keyFrames();
	if (keys.empty() || keys.front().visibility == KeyFrameVisibility::Inherit) {
		return KeyFrameVisibility::Inherit;
	}
	size_t next = 0, end = keys.size();
	while (next < end) {
		const size_t mid = next + (end - next) / 2;
		if (keys[mid].frameIdx <= frame) {
			next = mid + 1;
		} else {
			end = mid;
		}
	}
	size_t key = next == 0 ? 0 : next - 1;
	while (key > 0 && keys[key].visibility == KeyFrameVisibility::Inherit) {
		--key;
	}
	return keys[key].visibility;
}

SceneGraphTransform &SceneGraphNode::transform(KeyFrameIndex keyFrameIdx) {
	return keyFrame(keyFrameIdx).transform();
}

const SceneGraphTransform &SceneGraphNode::transform(KeyFrameIndex keyFrameIdx) const {
	const SceneGraphKeyFrames &kfs = keyFrames();
	while (keyFrameIdx > 0 && keyFrameIdx >= (int)kfs.size()) {
		--keyFrameIdx;
	}
	return kfs[keyFrameIdx].transform();
}

void SceneGraphNode::setTransform(KeyFrameIndex keyFrameIdx, const SceneGraphTransform &transform) {
	SceneGraphKeyFrame &nodeFrame = keyFrame(keyFrameIdx);
	nodeFrame.setTransform(transform);
}

const SceneGraphKeyFrames &SceneGraphNode::keyFrames() const {
	static SceneGraphKeyFrames kfDummy{SceneGraphKeyFrame{}};
	if (_keyFrames == nullptr) {
		Log::error("No animation set for node '%s' (%i)", _name.c_str(), _id);
		return kfDummy;
	}
	return *_keyFrames;
}

const SceneGraphKeyFrames &SceneGraphNode::keyFrames(const core::String &anim) const {
	static SceneGraphKeyFrames kfDummy{SceneGraphKeyFrame{}};
	auto iter = _keyFramesMap.find(anim);
	if (iter == _keyFramesMap.end()) {
		Log::error("No keyframes for animation '%s'", anim.c_str());
		return kfDummy;
	}
	return iter->value;
}

SceneGraphKeyFrames &SceneGraphNode::keyFrames(const core::String &anim) {
	static SceneGraphKeyFrames kfDummy{SceneGraphKeyFrame{}};
	auto iter = _keyFramesMap.find(anim);
	if (iter == _keyFramesMap.end()) {
		Log::error("No keyframes for animation '%s'", anim.c_str());
		return kfDummy;
	}
	return iter->value;
}

SceneGraphKeyFrames *SceneGraphNode::keyFrames() {
	return _keyFrames;
}

bool SceneGraphNode::hasActiveAnimation() const {
	return _keyFrames != nullptr;
}

bool SceneGraphNode::hasKeyFrame(FrameIndex frameIdx) const {
	const SceneGraphKeyFrames *kfs = _keyFrames;
	if (kfs == nullptr) {
		return false;
	}
	for (size_t i = 0; i < kfs->size(); ++i) {
		const SceneGraphKeyFrame &kf = (*kfs)[i];
		if (kf.frameIdx == frameIdx) {
			return true;
		}
	}
	return false;
}

KeyFrameIndex SceneGraphNode::addKeyFrame(FrameIndex frameIdx) {
	SceneGraphKeyFrames *kfs = keyFrames();
	if (kfs == nullptr) {
		Log::debug("There is no animation active for node %s (%i)", _name.c_str(), _id);
		return InvalidKeyFrame;
	}
	for (size_t i = 0; i < kfs->size(); ++i) {
		const SceneGraphKeyFrame &kf = (*kfs)[i];
		if (kf.frameIdx == frameIdx) {
			Log::debug("keyframe already exists at index %i", (int)i);
			return InvalidKeyFrame;
		}
	}

	SceneGraphKeyFrame keyFrame;
	keyFrame.frameIdx = frameIdx;
	kfs->push_back(keyFrame);
	sortKeyFrames();
	size_t i = 0;
	for (; i < kfs->size(); ++i) {
		const SceneGraphKeyFrame &kf = (*kfs)[i];
		if (kf.frameIdx == frameIdx) {
			break;
		}
	}
	core_assert(i != kfs->size());
	return i;
}

void SceneGraphNode::sortKeyFrames() {
	static auto frameSorter = [](const SceneGraphKeyFrame &a, const SceneGraphKeyFrame &b) {
		return a.frameIdx > b.frameIdx;
	};
	if (SceneGraphKeyFrames *kfs = keyFrames()) {
		kfs->sort(frameSorter);
	}
}

bool SceneGraphNode::moveKeyFrame(FrameIndex fromFrameIdx, FrameIndex toFrameIdx) {
	if (toFrameIdx < 0) {
		toFrameIdx = 0;
	}
	if (fromFrameIdx == toFrameIdx) {
		return false;
	}
	SceneGraphKeyFrames *kfs = keyFrames();
	if (kfs == nullptr) {
		return false;
	}
	KeyFrameIndex fromIdx = InvalidKeyFrame;
	for (size_t i = 0; i < kfs->size(); ++i) {
		const SceneGraphKeyFrame &kf = (*kfs)[i];
		if (kf.frameIdx == fromFrameIdx) {
			fromIdx = (KeyFrameIndex)i;
		} else if (kf.frameIdx == toFrameIdx) {
			return false;
		}
	}
	if (fromIdx == InvalidKeyFrame) {
		return false;
	}
	(*kfs)[fromIdx].frameIdx = toFrameIdx;
	sortKeyFrames();
	return true;
}

bool SceneGraphNode::removeKeyFrame(FrameIndex frameIdx) {
	const SceneGraphKeyFrames *kfs = keyFrames();
	if (kfs == nullptr || kfs->size() <= 1) {
		return false;
	}
	const KeyFrameIndex keyFrameIdx = keyFrameForFrame(frameIdx);
	return removeKeyFrameByIndex(keyFrameIdx);
}

bool SceneGraphNode::removeKeyFrameByIndex(KeyFrameIndex keyFrameIdx) {
	SceneGraphKeyFrames *kfs = keyFrames();
	if (kfs == nullptr || kfs->size() <= 1) {
		return false;
	}
	kfs->erase(keyFrameIdx);
	return true;
}

bool SceneGraphNode::duplicateKeyFrames(const core::String &fromAnimation, const core::String &toAnimation) {
	_keyFramesMap.put(toAnimation, keyFrames(fromAnimation));
	return true;
}

bool SceneGraphNode::setKeyFrames(const SceneGraphKeyFrames &kf) {
	if (kf.empty()) {
		return false;
	}
	if (SceneGraphKeyFrames *kfs = keyFrames()) {
		*kfs = kf;
		return true;
	}
	return false;
}

void SceneGraphNode::setAllKeyFrames(const SceneGraphKeyFramesMap &map, const core::String &animation) {
	_keyFramesMap = map;
	setAnimation(animation);
}

const SceneGraphKeyFramesMap &SceneGraphNode::allKeyFrames() const {
	return _keyFramesMap;
}

SceneGraphKeyFramesMap &SceneGraphNode::allKeyFrames() {
	return _keyFramesMap;
}

bool SceneGraphNode::hasKeyFrameForFrame(FrameIndex frameIdx, KeyFrameIndex *existingIndex) const {
	const SceneGraphKeyFrames &kfs = keyFrames();
	const KeyFrameIndex n = (KeyFrameIndex)kfs.size();
	for (KeyFrameIndex i = 0; i < n; ++i) {
		const SceneGraphKeyFrame &kf = kfs[i];
		if (kf.frameIdx == frameIdx) {
			if (existingIndex) {
				*existingIndex = i;
			}
			return true;
		}
	}
	return false;
}

KeyFrameIndex SceneGraphNode::nextKeyFrameForFrame(FrameIndex frameIdx) const {
	const SceneGraphKeyFrames &kfs = keyFrames();
	// this assumes that the key frames are sorted by their frame
	const int n = (int)kfs.size();
	core_assert(n > 0);
	int closest = 0;
	for (int i = 0; i < n; ++i) {
		const SceneGraphKeyFrame &kf = kfs[i];
		if (kf.frameIdx <= frameIdx) {
			closest = i;
		} else {
			return i;
		}
	}
	return closest;
}

KeyFrameIndex SceneGraphNode::previousKeyFrameForFrame(FrameIndex frameIdx) const {
	const SceneGraphKeyFrames &kfs = keyFrames();
	// this assumes that the key frames are sorted by their frame
	const int n = (int)kfs.size();
	core_assert(n > 0);
	int closest = 0;
	for (int i = 0; i < n; ++i) {
		const SceneGraphKeyFrame &kf = kfs[i];
		if (kf.frameIdx < frameIdx) {
			closest = i;
		}
	}
	return closest;
}

KeyFrameIndex SceneGraphNode::keyFrameForFrame(FrameIndex frameIdx) const {
	const SceneGraphKeyFrames &kfs = keyFrames();
	// this assumes that the key frames are sorted by their frame
	const int n = (int)kfs.size();
	core_assert(n > 0);
	for (int i = 0; i < n; ++i) {
		const SceneGraphKeyFrame &kf = kfs[i];
		if (kf.frameIdx == frameIdx) {
			return i;
		} else if (kf.frameIdx > frameIdx) {
			if (i == 0) {
				return 0;
			}
			return i - 1;
		}
	}
	return n - 1;
}

FrameIndex SceneGraphNode::maxFrame() const {
	FrameIndex maxFrameIdx = 0;
	const SceneGraphKeyFrames &kfs = keyFrames();
	for (const auto &keyframe : kfs) {
		maxFrameIdx = core_max(keyframe.frameIdx, maxFrameIdx);
	}
	return maxFrameIdx;
}

core::DynamicArray<ColorHistogramEntry> SceneGraphNode::colorHistogram(bool includeEmpty) const {
	core::DynamicArray<ColorHistogramEntry> result;
	const voxel::RawVolume *v = volume();
	if (v == nullptr) {
		return result;
	}
	int colorCounts[palette::PaletteMaxColors] = {};

	auto func = [&](int x, int y, int z, const voxel::Voxel &voxel) {
		const uint8_t color = voxel.getColor();
		colorCounts[color]++;
	};
	int totalVoxels = voxelutil::visitVolume(*v, func);

	result.reserve(palette::PaletteMaxColors);
	for (int i = 0; i < palette::PaletteMaxColors; i++) {
		ColorHistogramEntry entry;
		entry.colorIndex = i;
		entry.count = colorCounts[i];
		if (colorCounts[i] > 0) {
			entry.percentage = totalVoxels > 0 ? (float)colorCounts[i] / (float)totalVoxels * 100.0f : 0.0f;
		} else if (!includeEmpty) {
			continue;
		}
		result.emplace_back(core::move(entry));
	}
	return result;
}

bool SceneGraphNode::isSceneScript() const {
	if (!isLuaDataNode()) {
		return false;
	}
	return property(scenegraph::PropRole) == "scene-script";
}

bool SceneGraphNode::isLuaDataNode() const {
	if (!isDataNode()) {
		return false;
	}
	const auto iter = _properties.find(scenegraph::PropMimetype);
	return iter != _properties.end() && iter->value == io::format::lua()->mimeType();
}

const io::FormatDescription *SceneGraphNode::imageDataFormat() const {
	if (!isDataNode()) {
		return nullptr;
	}
	const core::String &mime = property(scenegraph::PropMimetype);
	for (const io::FormatDescription *format = io::format::images(); format->valid(); ++format) {
		if (mime == format->mimetype) {
			return format;
		}
	}
	return nullptr;
}

const io::FormatDescription *SceneGraphNode::audioDataFormat() const {
	if (!isDataNode()) {
		return nullptr;
	}
	const core::String &mime = property(scenegraph::PropMimetype);
	for (const io::FormatDescription *format = io::format::audio(); format->valid(); ++format) {
		if (mime == format->mimetype) {
			return format;
		}
	}
	return nullptr;
}

static float audioProperty(const SceneGraphNode &node, const char *key, float fallback, float min, float max) {
	const core::String value = node.property(key);
	char *end;
	const float parsed = (float)SDL_strtod(value.c_str(), &end);
	if (end == value.c_str() || *end != '\0' || !math::isfinite(parsed)) {
		return fallback;
	}
	return math::clamp(parsed, min, max);
}

float SceneGraphNode::audioRange() const {
	return audioProperty(*this, PropAudioRange, 32.0f, 0.0f, 1000000.0f);
}

float SceneGraphNode::audioVolume() const {
	return audioProperty(*this, PropAudioVolume, 1.0f, 0.0f, 1.0f);
}

float SceneGraphNode::audioPitch() const {
	return audioProperty(*this, PropAudioPitch, 1.0f, 0.125f, 8.0f);
}

bool SceneGraphNode::audioLoop() const {
	return core::string::toBool(property(PropAudioLoop));
}

bool SceneGraphNode::isSceneScriptModule() const {
	return hasBlobData() && isLuaDataNode() && property(scenegraph::PropRole) == "scene-module";
}

bool SceneGraphNode::setBlobData(const void *bytes, size_t size) {
	if (size == 0) {
		clearBlobData();
		return true;
	}
	if (bytes == nullptr || size > MaxBlobBytes) {
		return false;
	}
	BlobData buf(size);
	core_memcpy(buf.data(), bytes, size);
	_blobData = core::make_shared<BlobData>(core::move(buf));
	return true;
}

} // namespace scenegraph
