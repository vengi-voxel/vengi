/**
 * @file
 */

#pragma once

#include "color/RGBA.h"
#include "core/DirtyState.h"
#include "core/Optional.h"
#include "core/SharedPtr.h"
#include "core/String.h"
#include "core/UUID.h"
#include "core/collection/Buffer.h"
#include "core/collection/DynamicArray.h"
#include "math/AABB.h"
#include "math/Quatf.h"
#include "math/Vec3f.h"
#include "scenegraph/IKConstraint.h"
#include "scenegraph/SceneGraphAnimation.h"
#include "scenegraph/SceneGraphKeyFrame.h"
#include "scenegraph/SceneGraphNodeBlob.h"
#include "scenegraph/SceneGraphNodeProperties.h"
#include "scenegraph/SceneGraphNodeType.h"
#include "voxel/Region.h"

namespace voxel {
class RawVolume;
}
namespace palette {
class Palette;
class NormalPalette;
}

namespace scenegraph {

class SceneGraph;
class SceneGraphNode;
#define DEFAULT_ANIMATION "Default"

struct ColorHistogramEntry {
	uint8_t colorIndex = 0;
	int count = 0;
	float percentage = 0.0f;
};

using SceneGraphNodeChildren = const core::Buffer<core::UUID, 32>;

/**
 * @brief Struct that holds the metadata and the volume
 * @sa SceneGraph
 * @ingroup SceneGraph
 */
class SceneGraphNode {
	friend class SceneGraph;
	friend class SceneSpatialIndex;
	mutable core::DirtyState *_spatialIndex = nullptr;
	void invalidateBounds() {
		if (_spatialIndex) {
			_spatialIndex->markDirty();
		}
	}

public:
	SceneGraphNode(SceneGraphNodeType type, const core::UUID &uuid = core::UUID());
	SceneGraphNode(SceneGraphNode &&move) noexcept;
	SceneGraphNode &operator=(SceneGraphNode &&move) noexcept;

protected:
	/**
	 * this will ensure that we are releasing the volume memory in this instance
	 * @sa release()
	 */
	static constexpr uint16_t VolumeOwned = 1 << 0;
	static constexpr uint16_t Visible = 1 << 1;
	static constexpr uint16_t Locked = 1 << 2;

	// local or internal ids - if you need to identify a node e.g. across the network, or in the memento state, use the uuid instead
	int _id = InvalidNodeId;
	/** Parent identity (stable across undo/re-add). Empty UUID means no parent (root). */
	core::UUID _parent;

	SceneGraphNodeType _type;
	uint16_t _flags = 0u;
	color::RGBA _color{255, 255, 255, 255};
	/** Whole-node render fade in 0..1 (1 = fully opaque). Does not alter voxel data. */
	float _opacity = 1.0f;
	math::Vec3f _pivot {0.0f};

	core::UUID _uuid;
	/** Target Model UUID when @c type is ModelReference (stable across undo/re-add). */
	core::UUID _referenceUUID;
	core::String _name;
	bool *_rootDataDirty = nullptr;
	voxel::RawVolume *_volume = nullptr;
	SceneGraphKeyFramesMap _keyFramesMap;
	SceneGraphKeyFrames *_keyFrames = nullptr;
	core::Buffer<core::UUID, 32> _children;
	SceneGraphNodeProperties _properties;
	// Keep the serialized properties authoritative and decode them only on writes.
	struct PhysicsSettings {
		PhysicsSettings();
		float mass;
		float friction;
		float bounciness = 0.0f;
		uint16_t group = 0;
		uint16_t layers = 1;
		uint16_t mask = UINT16_MAX;
		PhysicsBodyType type = PhysicsBodyType::None;
		PhysicsColliderShape shape = PhysicsColliderShape::Box;
		bool stepUp = true;
		bool collision = true;
		bool hasBounds = false;
		math::AABB<float> bounds{math::Vec3f(0.0f), math::Vec3f(0.0f)};
	} _physics;
	mutable core::Optional<palette::Palette> _palette;
	mutable core::Optional<palette::NormalPalette> _normalPalette;
	core::Optional<IKConstraint> _ikConstraint;
	SceneGraphNodeBlobData _blobData;

	/**
	 * @brief Called in emplace() if a parent is given
	 */
	void setParent(const core::UUID &uuid);
	void setId(int id);
	void sortKeyFrames();
	void updatePhysicsProperty(const core::String &key, const core::String &value);

public:
	~SceneGraphNode();
	/**
	 * @brief Releases the memory of the volume instance (only if owned).
	 */
	void release();
	/**
	 * @brief Release the ownership without freeing the memory
	 */
	void releaseOwnership();
	bool owns() const;

	bool isReferenceNode() const;
	bool isReferenceable() const;
	bool isAnyModelNode() const;
	bool isCameraNode() const;
	bool isLightNode() const;
	bool isModelNode() const;
	bool isGroupNode() const;
	bool isRootNode() const;
	bool isPointNode() const;
	bool isDataNode() const;
	bool isParticleEmitterNode() const;

	void fixErrors();
	bool validate() const;

	color::RGBA color() const;
	void setColor(color::RGBA color);

	int id() const;
	const core::UUID &parentUUID() const;
	/**
	 * @brief UUID of the referenced Model (only meaningful for ModelReference nodes).
	 */
	const core::UUID &referenceUUID() const;
	bool hasReference() const;
	/**
	 * @brief Point this ModelReference at @p modelNode.
	 * Only @c SceneGraphNodeType::Model targets are allowed.
	 */
	bool setReference(const SceneGraphNode &modelNode, bool forceChangeNodeType = false);
	/**
	 * @brief Assign a raw reference UUID without validating the target.
	 * For load/copy remapping only; follow up with @c setReference(modelNode) or @c SceneGraph::validate().
	 */
	void setReferenceUUID(const core::UUID &uuid);
	void clearReference();
	bool unreferenceModelNode(const SceneGraphNode &node);

	bool hasPalette() const;
	palette::Palette &palette() const;
	void setPalette(const palette::Palette &palette);

	bool hasNormalPalette() const;
	palette::NormalPalette &normalPalette() const;
	void setNormalPalette(const palette::NormalPalette &normalPalette);

	bool hasVoxels() const;

	/**
	 * @param[in] reindexPalette the palette is being compacted and voxel references are being adjusted accordingly
	 */
	bool removeUnusedColors(bool reindexPalette);

	// normalized pivot of [0-1] to be somewhere inside the volume region
	bool setPivot(const math::Vec3f &pivot);
	// normalized pivot of [0-1] to be somewhere inside the volume region
	const math::Vec3f &pivot() const;
	// world pivot of the node, which is the pivot applied to the world matrix and the region mins
	math::Vec3f worldPivot() const;

	/**
	 * @brief Apply the given @c localTranslation vector to all keyframe transform of this node
	 */
	void localTranslate(const math::Vec3f &localTranslation);
	/**
	 * @brief Set the given @c translation vector to all keyframe transform of this node
	 */
	void setTranslation(const math::Vec3f &translation, bool world = false);
	void setScale(const math::Vec3f &scale, bool world = false);
	/**
	 * @brief Set the given @c rotation to all keyframe transform of this node
	 */
	void setRotation(const math::Quatf &rotation, bool world = false);

	SceneGraphNodeType type() const;

	/**
	 * @brief A node is a leaf if it doesn't have any children
	 */
	bool isLeaf() const;
	/**
	 * @param[in] uuid The child node UUID to add to the child relation
	 * @note This doesn't add the node itself to the graph
	 */
	bool addChild(const core::UUID &uuid);
	/**
	 * @param[in] uuid The child node UUID to remove from the child relation
	 * @note This doesn't remove the node itself from the graph
	 */
	bool removeChild(const core::UUID &uuid);

	/**
	 * @note If this node is a reference node ( @c SceneGraphNodeType::ModelReference ) then this will return @c
	 * nullptr, too - use @c SceneGraph::resolveVolume() instead.
	 * @return voxel::RawVolume - might be @c nullptr
	 */
	const voxel::RawVolume *volume() const;
	/**
	 * @note If this node is a reference node ( @c SceneGraphNodeType::ModelReference ) then this will return @c
	 * nullptr, too - use @c SceneGraph::resolveVolume() instead.
	 * @return voxel::RawVolume - might be @c nullptr
	 */
	voxel::RawVolume *volume();
	/**
	 * @brief Remaps the voxel colors to the new given palette
	 * @note The palette is not set by this method - you have to call @c setPalette() on your own.
	 */
	voxel::Region remapToPalette(const palette::Palette &palette, int skipColorIndex = -1);
	/**
	 * @note If this node is a reference node ( @c SceneGraphNodeType::ModelReference ) then this will return an invalid
	 * region - use @c SceneGraph::resolveRegion() instead.
	 * @return voxel::Region instance that is invalid when the volume is not set for this instance.
	 */
	const voxel::Region &region() const;
	/**
	 * @param volume voxel::RawVolume instance. Might be @c nullptr.
	 * @note Takes ownership of the volume - the node will delete it when done.
	 */
	void setVolume(voxel::RawVolume *volume);
	/**
	 * @brief Creates a new empty volume for this node with the given region.
	 * @param region The region for the new volume.
	 */
	void createVolume(const voxel::Region &region);
	/**
	 * @brief Set the volume without taking ownership.
	 * @param volume voxel::RawVolume instance. Might be @c nullptr.
	 * @note The caller must ensure the volume outlives this node. The node will not delete the volume.
	 */
	void setUnownedVolume(const voxel::RawVolume *volume);

	// meta data

	const core::String &name() const;
	const core::UUID &uuid() const;
	void setName(const core::String &name);
	bool visible() const;
	KeyFrameVisibility visibilityForFrame(FrameIndex frame) const;
	void setVisible(bool visible);
	bool locked() const;
	void setLocked(bool locked);
	PhysicsBodyType physicsBodyType() const { return _physics.type; }
	bool collisionEnabled() const { return _physics.collision; }
	void setPhysicsBodyType(PhysicsBodyType type);
	PhysicsColliderShape physicsColliderShape() const { return _physics.shape; }
	/** Optional model-space bounds, before pivot and scale. */
	bool physicsColliderBounds(math::AABB<float> &bounds) const;
	static core::String encodeColliderBounds(const math::AABB<float> &bounds);
	float physicsFriction() const { return _physics.friction; }
	float physicsMass() const { return _physics.mass; }
	float physicsBounciness() const { return _physics.bounciness; }
	bool physicsStepUp() const { return _physics.stepUp; }
	uint16_t physicsCollisionGroup() const { return _physics.group; }
	uint16_t physicsCollisionLayers() const { return _physics.layers; }
	uint16_t physicsCollisionMask() const { return _physics.mask; }
	/**
	 * @brief Per-node render opacity multiplier in 0..1.
	 * Values below 1 fade the whole node (see-through) without changing voxels.
	 */
	float opacity() const;
	void setOpacity(float opacity);

	bool hasSelection() const;

	void invertSelection();
	void clearSelection();
	void select(const voxel::Region &region);
	void unselect(const voxel::Region &region);

	const SceneGraphNodeChildren &children() const;
	const SceneGraphNodeProperties &properties() const;
	void setProperties(const SceneGraphNodeProperties &properties);
	bool removeProperty(const core::String &key);
	core::String property(const core::String& key) const;
	float propertyf(const core::String& key) const;
	void addProperties(const SceneGraphNodeProperties& map);

	/**
	 * @return @c false if no change was made to the properties. This can have the reason of exceeding the max allowed
	 * properties or that the key already has the given value. If the properties were changed, this returns @c true
	 */
	bool setProperty(const core::String& key, const char *value);
	bool setProperty(const core::String& key, bool value);
	bool setProperty(const core::String& key, float value);
	bool setProperty(const core::String& key, uint32_t value);
	bool setProperty(const core::String& key, color::RGBA value);
	bool setProperty(const core::String& key, const core::String& value);

	IKConstraint* ikConstraint();
	const IKConstraint* ikConstraint() const;
	bool hasIKConstraint() const;
	bool isIKAnchor() const;
	void setIkConstraint(const IKConstraint &constraint);
	void removeIkConstraint();

	const SceneGraphNodeBlobData &blobData() const;
	bool hasBlobData() const;
	FrameIndex maxFrame() const;
	KeyFrameIndex addKeyFrame(FrameIndex frameIdx);
	bool hasKeyFrame(FrameIndex frameIdx) const;
	/**
	 * @brief Move an existing keyframe from @c fromFrameIdx to @c toFrameIdx
	 * @return @c false if the source keyframe does not exist or the target frame is already occupied
	 */
	bool moveKeyFrame(FrameIndex fromFrameIdx, FrameIndex toFrameIdx);
	bool removeKeyFrame(FrameIndex frameIdx);
	bool removeKeyFrameByIndex(KeyFrameIndex keyFrameIdx);
	const SceneGraphKeyFrames &keyFrames() const;
	const SceneGraphKeyFrames &keyFrames(const core::String &anim) const;
	SceneGraphKeyFrames &keyFrames(const core::String &anim);
	bool duplicateKeyFrames(const core::String &fromAnimation, const core::String &toAnimation);
	/**
	 * @sa hasActiveAnimation()
	 */
	SceneGraphKeyFrames *keyFrames();
	/**
	 * @brief Set the keyframes for the current active animation
	 */
	bool setKeyFrames(const SceneGraphKeyFrames&);
	void setAllKeyFrames(const SceneGraphKeyFramesMap &map, const core::String &animation);
	const SceneGraphKeyFramesMap &allKeyFrames() const;
	SceneGraphKeyFramesMap &allKeyFrames();
	/**
	 * @brief Check that all key frames are valid. This basically means that they are sorted in the right order
	 */
	bool keyFramesValidate() const;
	bool hasActiveAnimation() const;
	bool addAnimation(const core::String &anim);
	bool removeAnimation(const core::String &anim);
	bool setAnimation(const core::String &anim);
	/**
	 * @brief Get the index of the keyframe for the given frame.
	 * Or if no direct key frame exists, the key frame that is interpolated towards
	 */
	KeyFrameIndex keyFrameForFrame(FrameIndex frameIdx) const;
	bool hasKeyFrameForFrame(FrameIndex frameIdx, KeyFrameIndex *existingIndex = nullptr) const;
	KeyFrameIndex previousKeyFrameForFrame(FrameIndex frameIdx) const;
	KeyFrameIndex nextKeyFrameForFrame(FrameIndex frameIdx) const;
	void setTransform(KeyFrameIndex keyFrameIdx, const SceneGraphTransform &transform);
	SceneGraphTransform &transform(KeyFrameIndex keyFrameIdx = 0);
	const SceneGraphTransform &transform(KeyFrameIndex keyFrameIdx = 0) const;

	/**
	 * @note Only use this accessor if you know that the given key frame index exists
	 */
	/**
	 * @brief Compute color histogram with edge/interior classification
	 * @return Array of ColorHistogramEntry sorted by count descending
	 */
	core::DynamicArray<ColorHistogramEntry> colorHistogram(bool includeEmpty = true) const;

	SceneGraphKeyFrame &keyFrame(KeyFrameIndex keyFrameIdx);
	const SceneGraphKeyFrame *keyFrame(KeyFrameIndex keyFrameIdx) const;
};

inline IKConstraint *SceneGraphNode::ikConstraint() {
	return hasIKConstraint() ? _ikConstraint.value() : nullptr;
}

inline const IKConstraint *SceneGraphNode::ikConstraint() const {
	return hasIKConstraint() ? _ikConstraint.value() : nullptr;
}

inline bool SceneGraphNode::hasIKConstraint() const {
	return _ikConstraint.hasValue();
}

inline bool SceneGraphNode::isIKAnchor() const {
	return hasIKConstraint() && _ikConstraint->anchor;
}

inline void SceneGraphNode::setIkConstraint(const IKConstraint &constraint) {
	_ikConstraint.setValue(constraint);
}

inline void SceneGraphNode::removeIkConstraint() {
	_ikConstraint = core::Optional<IKConstraint>();
}

inline const SceneGraphNodeBlobData &SceneGraphNode::blobData() const {
	return _blobData;
}

inline bool SceneGraphNode::isLightNode() const {
	return _type == SceneGraphNodeType::Light;
}

inline bool SceneGraphNode::isDataNode() const {
	return _type == SceneGraphNodeType::Data;
}

inline bool SceneGraphNode::hasBlobData() const {
	return _blobData && !_blobData->empty();
}

inline bool SceneGraphNode::owns() const {
	return _volume;
}

inline color::RGBA SceneGraphNode::color() const {
	return _color;
}

inline void SceneGraphNode::setColor(color::RGBA color) {
	_color = color;
}

inline void SceneGraphNode::setId(int id) {
	_id = id;
}

inline const core::UUID &SceneGraphNode::parentUUID() const {
	return _parent;
}

inline void SceneGraphNode::setParent(const core::UUID &uuid) {
	if (_rootDataDirty && _parent != uuid) {
		*_rootDataDirty = true;
	}
	_parent = uuid;
}

inline SceneGraphNodeType SceneGraphNode::type() const {
	return _type;
}

inline int SceneGraphNode::id() const {
	return _id;
}

inline const voxel::RawVolume *SceneGraphNode::volume() const {
	if (_type != SceneGraphNodeType::Model) {
		return nullptr;
	}
	return _volume;
}

inline voxel::RawVolume *SceneGraphNode::volume() {
	if (_type != SceneGraphNodeType::Model) {
		return nullptr;
	}
	return _volume;
}

inline const core::String &SceneGraphNode::name() const {
	return _name;
}

inline const core::UUID &SceneGraphNode::uuid() const {
	return _uuid;
}

inline void SceneGraphNode::setName(const core::String &name) {
	if (_rootDataDirty && _name != name) {
		*_rootDataDirty = true;
	}
	_name = name;
}

inline bool SceneGraphNode::visible() const {
	return _flags & Visible;
}

inline void SceneGraphNode::setVisible(bool visible) {
	if (visible) {
		_flags |= Visible;
	} else {
		_flags &= ~Visible;
	}
}

inline bool SceneGraphNode::locked() const {
	return _flags & Locked;
}

inline void SceneGraphNode::setLocked(bool locked) {
	if (locked) {
		_flags |= Locked;
	} else {
		_flags &= ~Locked;
	}

}

inline float SceneGraphNode::opacity() const {
	return _opacity;
}

inline void SceneGraphNode::setOpacity(float opacity) {
	_opacity = math::clamp(opacity, 0.0f, 1.0f);
}

} // namespace scenegraph
