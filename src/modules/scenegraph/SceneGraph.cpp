/**
 * @file
 */

#include "SceneGraph.h"
#include "SceneGraphLUA.h"
#include "SceneScriptInput.h"
#include "core/TraceScoped.h"
#include "SceneUtil.h"
#include "app/Async.h"
#include "core/Algorithm.h"
#include "core/Common.h"
#include "core/Log.h"
#include "core/ScopedPtr.h"
#include "core/StandardLib.h"
#include "core/collection/DynamicArray.h"
#include "core/concurrent/Lock.h"
#include "io/FormatDescription.h"
#include "palette/NormalPalette.h"
#include "palette/Palette.h"
#include "palette/PaletteLookup.h"
#include "scenegraph/FrameTransform.h"
#include "scenegraph/IKSolver.h"
#include "scenegraph/Physics.h"
#include "scenegraph/CollisionNode.h"
#include "scenegraph/SceneGraphAnimation.h"
#include "scenegraph/SceneGraphKeyFrame.h"
#include "scenegraph/SceneGraphNode.h"
#include "scenegraph/SceneGraphNodeCamera.h"
#include "math/OBB.h"
#include "math/QuatOps.h"
#include "scenegraph/SceneGraphUtil.h"
#include "voxel/MaterialColor.h"
#include "voxel/RawVolume.h"
#include "voxel/Region.h"
#include "voxel/SparseVolume.h"
#include <SDL3/SDL_stdinc.h>
#include "voxel/Voxel.h"
#include "voxel/external/stb_rect_pack.h"
#include "voxelutil/VolumeMerger.h"
#include "voxelutil/VolumeRotator.h"
#include "voxelutil/VolumeVisitor.h"
#include "voxelutil/VoxelUtil.h"
#include "core/collection/Buffer.h"
#include "math/Mat4f.h"
#include "math/Vec3i.h"
#include "math/Vec3f.h"
#include "math/Mat4Ops.h"

namespace scenegraph {

SceneGraph::MergeResult::MergeResult(voxel::RawVolume *volume, const palette::Palette &palette,
									 const palette::NormalPalette &normalPalette)
	: _volume(volume) {
	_palette.setValue(palette);
	_normalPalette.setValue(normalPalette);
}

SceneGraph::MergeResult::MergeResult(MergeResult &&other) noexcept
	: _volume(other._volume), _palette(core::move(other._palette)), _normalPalette(core::move(other._normalPalette)) {
	other._volume = nullptr;
}

SceneGraph::MergeResult &SceneGraph::MergeResult::operator=(MergeResult &&other) noexcept {
	if (this == &other) {
		return *this;
	}
	delete _volume;
	_volume = other._volume;
	other._volume = nullptr;
	_palette = core::move(other._palette);
	_normalPalette = core::move(other._normalPalette);
	return *this;
}

SceneGraph::MergeResult::~MergeResult() {
	delete _volume;
}

const palette::Palette &SceneGraph::MergeResult::palette() const {
	if (!_palette.hasValue()) {
		static palette::Palette empty;
		return empty;
	}
	return *_palette.value();
}

const palette::NormalPalette &SceneGraph::MergeResult::normalPalette() const {
	if (!_normalPalette.hasValue()) {
		static palette::NormalPalette empty;
		return empty;
	}
	return *_normalPalette.value();
}

voxel::RawVolume *SceneGraph::MergeResult::volume() const {
	voxel::RawVolume *tmp = _volume;
	_volume = nullptr;
	return tmp;
}

SceneGraph::SceneGraph() : _activeAnimation(DEFAULT_ANIMATION) {
	clear();
}

SceneGraph::~SceneGraph() {
	resetScript();
	for (const auto &entry : _nodes) {
		entry->value.release();
	}
	_nodes.clear();
	_uuidToNodeId.clear();
	_listeners.clear();
}

SceneGraph::SceneGraph(SceneGraph &&other) noexcept
	: _nodes(core::move(other._nodes)), _uuidToNodeId(core::move(other._uuidToNodeId)), _nextNodeId(other._nextNodeId),
	  _activeNodeId(other._activeNodeId), _animations(core::move(other._animations)),
	  _activeAnimation(core::move(other._activeAnimation)), _cachedMaxFrame(other._cachedMaxFrame) {
	other.setScriptEnabled(false);
	other.resetSimulation();
	other._nextNodeId = 0;
	other._activeNodeId = InvalidNodeId;
	_dirty = other.dirty();
}

SceneGraph &SceneGraph::operator=(SceneGraph &&other) noexcept {
	if (this != &other) {
		resetSimulation();
		other.resetSimulation();
		setScriptEnabled(false);
		other.setScriptEnabled(false);
		_nodes = core::move(other._nodes);
		_uuidToNodeId = core::move(other._uuidToNodeId);
		_nextNodeId = other._nextNodeId;
		other._nextNodeId = 0;
		_activeNodeId = other._activeNodeId;
		other._activeNodeId = InvalidNodeId;
		_animations = core::move(other._animations);
		_activeAnimation = core::move(other._activeAnimation);
		_cachedMaxFrame = other._cachedMaxFrame;
		_dirty = other.dirty();
		other._frameTransformCache.clear();
		_frameTransformCache.clear();
		other._frameWorldMatricesReady = false;
		_frameWorldMatricesReady = false;
		other._frameWorldMatricesStatic = false;
		_frameWorldMatricesStatic = false;
		other._frameWorldMatrices.clear();
		_frameWorldMatrices.clear();
	}
	return *this;
}

SceneGraph SceneGraph::snapshot() const {
	SceneGraph result;
	result._nodes.clear();
	result._uuidToNodeId.clear();
	result._animations = _animations;
	result._activeAnimation = _activeAnimation;
	result._activeNodeId = _activeNodeId;
	result._nextNodeId = _nextNodeId;
	for (const auto *entry : _nodes) {
		const SceneGraphNode &source = entry->value;
		SceneGraphNode node(source.type(), source.uuid());
		copyNode(source, node, source.volume() != nullptr);
		node.setId(source.id());
		node._parent = source._parent;
		node._children = source._children;
		node._ikConstraint = source._ikConstraint;
		node.setAnimation(_activeAnimation);
		result._uuidToNodeId.put(node.uuid(), node.id());
		result._nodes.emplace(node.id(), core::move(node));
	}
	result.updateTransforms();
	return result;
}

void SceneGraph::registerListener(SceneGraphListener *listener) {
	for (SceneGraphListener *l : _listeners) {
		if (l == listener) {
			Log::error("Listener is already registered");
			return;
		}
	}
	_listeners.push_back(listener);
}

bool SceneGraph::isRegistered(SceneGraphListener *listener) const {
	return core::find(_listeners.begin(), _listeners.end(), listener) != _listeners.end();
}

void SceneGraph::unregisterListener(SceneGraphListener *listener) {
	for (auto iter = _listeners.begin(); iter != _listeners.end(); ++iter) {
		if (*iter == listener) {
			_listeners.erase(iter);
			return;
		}
	}
	Log::error("Listener not found - could not unregister");
}

bool SceneGraph::setAnimation(const core::String &animation) {
	if (animation.empty()) {
		Log::debug("Can't set empty animation");
		return false;
	}
	if (!hasAnimation(animation)) {
		Log::debug("Animation %s not found", animation.c_str());
		return false;
	}
	_activeAnimation = animation;
	for (const auto &entry : _nodes) {
		entry->value.setAnimation(animation);
	}
	markKeyFramesDirty(InvalidNodeId);
	for (SceneGraphListener *listener : _listeners) {
		listener->onAnimationChanged(animation);
	}
	return true;
}

const SceneGraphAnimationIds &SceneGraph::animations() const {
	return _animations;
}

bool SceneGraph::duplicateAnimation(const core::String &animation, const core::String &newName) {
	if (animation.empty() || newName.empty()) {
		Log::error("Invalid animation names given");
		return false;
	}
	if (!hasAnimation(animation)) {
		Log::error("Animation %s not found", animation.c_str());
		return false;
	}
	if (hasAnimation(newName)) {
		Log::error("Animation %s already exists", newName.c_str());
		return false;
	}
	Log::debug("Add new animation %s by duplicating from %s", newName.c_str(), animation.c_str());
	_animations.push_back(newName);
	for (const auto &entry : _nodes) {
		SceneGraphNode &node = entry->value;
		if (!node.duplicateKeyFrames(animation, newName)) {
			Log::warn("Failed to set keyframes for node %i and animation %s", node.id(), animation.c_str());
		}
	}
	for (SceneGraphListener *listener : _listeners) {
		listener->onAnimationAdded(newName);
	}
	updateTransforms_r(node(0));
	markKeyFramesDirty(InvalidNodeId);
	return true;
}

bool SceneGraph::addAnimation(const core::String &animation) {
	if (animation.empty()) {
		return false;
	}
	if (hasAnimation(animation)) {
		return false;
	}
	_animations.push_back(animation);
	for (SceneGraphListener *listener : _listeners) {
		listener->onAnimationAdded(animation);
	}
	return true;
}

bool SceneGraph::setAnimations(const core::DynamicArray<core::String> &animations) {
	_animations = animations;
	if (_animations.empty()) {
		addAnimation(DEFAULT_ANIMATION);
		setAnimation(DEFAULT_ANIMATION);
	} else {
		if (!hasAnimation(_activeAnimation)) {
			setAnimation(*_animations.begin());
		}
	}
	return true;
}

bool SceneGraph::hasAnimation(const core::String &animation) const {
	return core::find(_animations.begin(), _animations.end(), animation) != _animations.end();
}

bool SceneGraph::removeAnimation(const core::String &animation) {
	auto iter = core::find(_animations.begin(), _animations.end(), animation);
	if (iter == _animations.end()) {
		return false;
	}
	_animations.erase(iter);
	for (const auto &entry : _nodes) {
		entry->value.removeAnimation(animation);
	}
	if (_animations.empty()) {
		addAnimation(DEFAULT_ANIMATION);
		setAnimation(DEFAULT_ANIMATION);
	} else if (_activeAnimation == animation) {
		setAnimation(*_animations.begin());
	}
	for (SceneGraphListener *listener : _listeners) {
		listener->onAnimationRemoved(animation);
	}
	return true;
}

bool SceneGraph::hasAnimations() const {
	for (const core::String &animation : animations()) {
		for (const auto &entry : _nodes) {
			if (entry->value.keyFrames(animation).size() > 1) {
				return true;
			}
		}
	}
	return false;
}

const core::String &SceneGraph::activeAnimation() const {
	return _activeAnimation;
}

void SceneGraph::markMaxFramesDirty() {
	_cachedMaxFrame = -1;
}

void SceneGraph::markKeyFramesDirty(int nodeId) {
	invalidateFrameTransformCache(nodeId);
	markMaxFramesDirty();
}

FrameIndex SceneGraph::maxFrames() const {
	if (_cachedMaxFrame <= -1) {
		for (const auto &entry : nodes()) {
			const SceneGraphNode &node = entry->second;
			if (node.allKeyFrames().empty()) {
				continue;
			}
			const FrameIndex maxFrame = node.maxFrame();
			_cachedMaxFrame = core_max(maxFrame, _cachedMaxFrame);
		}
	}
	return _cachedMaxFrame;
}

bool SceneGraph::setActiveNode(int nodeId) {
	if (!hasNode(nodeId)) {
		return false;
	}
	_activeNodeId = nodeId;
	return true;
}

bool SceneGraph::setActiveNode(const core::UUID &uuid) {
	if (!uuid.isValid()) {
		return false;
	}
	const SceneGraphNode *n = findNodeByUUID(uuid);
	if (n == nullptr) {
		return false;
	}
	_activeNodeId = n->id();
	return true;
}

SceneGraphNode *SceneGraph::firstModelNode() const {
	auto iter = begin(SceneGraphNodeType::Model);
	if (iter != end()) {
		return &(*iter);
	}
	return nullptr;
}

palette::Palette &SceneGraph::firstPalette() const {
	SceneGraphNode *node = firstModelNode();
	if (node == nullptr) {
		return voxel::getPalette();
	}
	return node->palette();
}

const core::UUID &SceneGraph::uuid(int nodeId) const {
	auto iter = _nodes.find(nodeId);
	if (iter == _nodes.end()) {
		return _emptyUUID;
	}
	return iter->value.uuid();
}

SceneGraphNode &SceneGraph::node(int nodeId) const {
	auto iter = _nodes.find(nodeId);
	if (iter == _nodes.end()) {
		Log::error("No node for id %i found in the scene graph - returning root node", nodeId);
		return _nodes.find(0)->value;
	}
	return iter->value;
}

SceneGraphNode &SceneGraph::node(const core::UUID &nodeUUID) const {
	const SceneGraphNode *n = findNodeByUUID(nodeUUID);
	if (n == nullptr) {
		Log::error("No node for uuid %s found in the scene graph - returning root node", nodeUUID.str().c_str());
		return _nodes.find(0)->value;
	}
	return node(n->id());
}

bool SceneGraph::hasNode(int nodeId) const {
	if (nodeId == InvalidNodeId) {
		return false;
	}
	return _nodes.hasKey(nodeId);
}

bool SceneGraph::hasNode(const core::UUID &nodeUUID) const {
	return findNodeByUUID(nodeUUID) != nullptr;
}

const SceneGraphNode &SceneGraph::root() const {
	return node(0);
}

int SceneGraph::prevModelNode(int nodeId) const {
	auto iter = _nodes.find(nodeId);
	if (iter == _nodes.end()) {
		return InvalidNodeId;
	}
	const SceneGraphNode &ownNode = iter->second;
	const SceneGraphNode *parent = this->parentNode(ownNode);
	if (parent == nullptr) {
		return InvalidNodeId;
	}
	int lastChild = InvalidNodeId;
	const auto &children = parent->children();
	for (const core::UUID &childUUID : children) {
		const SceneGraphNode *child = findNodeByUUID(childUUID);
		if (child == nullptr) {
			continue;
		}
		if (child->id() == nodeId) {
			if (lastChild == InvalidNodeId) {
				break;
			}
			return lastChild;
		}
		if (child->isAnyModelNode()) {
			lastChild = child->id();
		}
	}
	if (parent->isAnyModelNode()) {
		return parent->id();
	}
	return InvalidNodeId;
}

int SceneGraph::nextModelNode(int nodeId) const {
	auto iter = _nodes.find(nodeId);
	if (iter == _nodes.end()) {
		return InvalidNodeId;
	}
	const SceneGraphNode &ownNode = iter->second;
	const SceneGraphNode *parent = this->parentNode(ownNode);
	if (parent == nullptr) {
		return InvalidNodeId;
	}
	bool foundOwnChild = false;
	const auto &children = parent->children();
	for (const core::UUID &childUUID : children) {
		const SceneGraphNode *child = findNodeByUUID(childUUID);
		if (child == nullptr) {
			continue;
		}
		if (child->id() == nodeId) {
			foundOwnChild = true;
			continue;
		}
		if (foundOwnChild) {
			if (child->isAnyModelNode()) {
				return child->id();
			}
		}
	}
	for (iterator modelIter(nodeId + 1, _nextNodeId, SceneGraphNodeType::Model, this); modelIter != end(); ++modelIter) {
		return (*modelIter).id();
	}
	return InvalidNodeId;
}

scenegraph::SceneGraphNodeCamera *SceneGraph::activeCameraNode() const {
	int nodeId = activeNode();
	if (nodeId == InvalidNodeId) {
		return nullptr;
	}
	scenegraph::SceneGraphNode &n = node(nodeId);
	if (n.isCameraNode()) {
		return &toCameraNode(n);
	}
	return nullptr;
}

math::AABB<float> SceneGraph::calculateGroupAABB(const SceneGraphNode &node, FrameIndex frameIdx) const {
	core_trace_scoped(CalculateGroupAABB);
	const FrameTransform &transform = transformForFrame(node, frameIdx);
	math::AABB<float> aabb;
	if (node.isAnyModelNode()) {
		const voxel::Region &nregion = resolveRegion(node);
		const math::OBBF &obb = toOBB(true, nregion, node.pivot(), transform);
		aabb = toAABB(obb);
	} else {
		aabb = math::AABB<float>(transform.worldTranslation(), transform.worldTranslation() + 1.0f);
	}

	for (const core::UUID &childUUID : node.children()) {
		const SceneGraphNode *cnode = findNodeByUUID(childUUID);
		if (cnode == nullptr) {
			continue;
		}
		const math::AABB<float> &caabb = calculateGroupAABB(*cnode, frameIdx);
		if (caabb.isValid()) {
			if (aabb.isValid()) {
				aabb.accumulate(caabb);
			} else {
				aabb = caabb;
			}
		}
	}

	return aabb;
}

math::Mat4f SceneGraph::worldMatrix(const scenegraph::SceneGraphNode &node, scenegraph::FrameIndex frameIdx, bool applyTransforms) const {
	math::Mat4f mat(1.0f);
	if (!applyTransforms) {
		return mat;
	}
	if (node.isAnyModelNode()) {
		const voxel::Region &region = resolveRegion(node);
		core_assert(region.isValid());
		const scenegraph::FrameTransform &transform = transformForFrame(node, frameIdx);
		mat = transform.calculateWorldMatrix(node.pivot(), region.getDimensionsInVoxels());
	} else if (node.isPointNode() || node.isParticleEmitterNode() || node.isCameraNode() || node.isLightNode() ||
			   node.isDataNode()) {
		mat = transformForFrame(node, frameIdx).worldMatrix();
	}
	return mat;
}

// TODO: PERF: sweeping (sweep plane algorithm)
void SceneGraph::getCollisionNodes(CollisionNodes &out, FrameIndex frameIdx, const math::AABB<float> &aabb) const {
	core_trace_scoped(GetCollisionNodes);
	const voxel::Region &regionAABB = toRegion(aabb);

	if (frameIdx == InvalidFrame) {
		out.reserve(nodes().size());
		for (const auto &e : nodes()) {
			const scenegraph::SceneGraphNode &node = e->second;
			if (!node.visible() || !node.isAnyModelNode()) {
				continue;
			}
			const voxel::RawVolume *volume = resolveVolume(node);
			if (!volume) {
				continue;
			}
			const voxel::Region &region = volume->region();
			if (!voxel::intersects(region, regionAABB)) {
				continue;
			}
			out.emplace_back(volume, math::Mat4f(1.0f));
		}
		return;
	}

	core::DynamicArray<const scenegraph::SceneGraphNode *> cnodes;
	cnodes.reserve(nodes().size());
	for (const auto &e : nodes()) {
		const scenegraph::SceneGraphNode &node = e->second;
		if (!node.visible() || !node.isAnyModelNode()) {
			continue;
		}
		const voxel::RawVolume *volume = resolveVolume(node);
		if (!volume) {
			continue;
		}
		cnodes.push_back(&node);
	}

	const math::Vec3f &queryMins = aabb.mins();
	const math::Vec3f &queryMaxs = aabb.maxs();

	out.resize(cnodes.size());
	app::for_parallel(0, (int)cnodes.size(), [&](int begin, int end) {
		for (int i = begin; i < end; ++i) {
			const scenegraph::SceneGraphNode &node = *cnodes[i];
			const voxel::RawVolume *volume = resolveVolume(node);
			const math::Mat4f &worldMat = worldMatrix(node, frameIdx, true);
			math::Vec3f transformedMins;
			math::Vec3f transformedMaxs;
			volume->region().transformArvo(worldMat, transformedMins, transformedMaxs);
			if (transformedMaxs.x < queryMins.x || transformedMins.x > queryMaxs.x ||
				transformedMaxs.y < queryMins.y || transformedMins.y > queryMaxs.y ||
				transformedMaxs.z < queryMins.z || transformedMins.z > queryMaxs.z) {
				continue;
			}

			const math::Mat4f &worldToModel = math::inverse(worldMat);
			out[i] = CollisionNode(volume, worldToModel);
		}
	});
}

void SceneGraph::invalidateFrameTransformCache(int nodeId) {
	_frameWorldMatricesReady = false;
	_frameWorldMatricesStatic = false;
	if (nodeId == InvalidNodeId || !hasNode(nodeId)) {
		core::ScopedLock scoped(_mutex);
		_frameTransformCache.clear();
		return;
	}

	// before we go over each and every child, we wipe the cache
	// completely in case the node has children
	// we would have to delete all children cache entry recursively
	// to get the parent transforms exposed to the children
	if (node(nodeId).children().empty()) {
		core::DynamicArray<FrameTransformCacheKey> keysToErase;
		keysToErase.reserve(_frameTransformCache.size());

		core::ScopedLock scoped(_mutex);
		for (const auto &e : _frameTransformCache) {
			if (e->first.nodeId == nodeId) {
				keysToErase.push_back(e->first);
			}
		}

		for (const FrameTransformCacheKey &key : keysToErase) {
			_frameTransformCache.remove(key);
		}
	} else {
		core::ScopedLock scoped(_mutex);
		_frameTransformCache.clear();
	}
}

FrameTransform SceneGraph::composeFrameTransform(const SceneGraphNode &node, const math::Mat4f &parentWorld,
												 FrameIndex frameIdx) const {
	// TODO: SCENEGRAPH: solve flipping of child transforms if parent has rotation applied - see
	// https://github.com/vengi-voxel/vengi/issues/420
	FrameTransform transform;
	KeyFrameIndex keyFrameIdx = InvalidKeyFrame;
	if (node.keyFrames().size() == 1) {
		const SceneGraphKeyFrame *kf = node.keyFrame(0);
		transform.setWorldMatrix(parentWorld * kf->transform().localMatrix());
	} else if (node.hasKeyFrameForFrame(frameIdx, &keyFrameIdx)) {
		const SceneGraphKeyFrame *kf = node.keyFrame(keyFrameIdx);
		transform.setWorldMatrix(parentWorld * kf->transform().localMatrix());
	} else {
		const KeyFrameIndex start = node.previousKeyFrameForFrame(frameIdx);
		const KeyFrameIndex end = node.nextKeyFrameForFrame(frameIdx);
		if (start == end) {
			const SceneGraphKeyFrame *kf = node.keyFrame(start);
			transform.setWorldMatrix(parentWorld * kf->transform().localMatrix());
		} else {
			const SceneGraphTransform local = sampleLocalTransform(node.keyFrames(), frameIdx);
			transform.setWorldMatrix(parentWorld * local.calculateLocalMatrix());
		}
	}
	if (node.physicsBodyType() == PhysicsBodyType::Kinematic) {
		if (const KinematicBody *body = physicsBody(node.id())) {
			math::Mat4f world = transform.worldMatrix();
			if (body->rotation != body->initialRotation) {
				const math::Quatf delta = body->rotation * math::conjugate(body->initialRotation);
				world = math::mat4_cast(delta) * world;
			}
			world[3] = math::Vec4f(body->modelOrigin(), 1.0f);
			transform.setWorldMatrix(world);
		}
	}
	return transform;
}

void SceneGraph::buildFrameTransforms_r(const SceneGraphNode &node, const math::Mat4f &parentWorld,
										FrameIndex frameIdx) const {
	const FrameTransform transform = composeFrameTransform(node, parentWorld, frameIdx);
	const int id = node.id();
	if (id >= 0 && id < (int)_frameWorldMatrices.size()) {
		_frameWorldMatrices[id] = transform.worldMatrix();
	}
	for (const core::UUID &childUUID : node.children()) {
		if (const SceneGraphNode *child = findNodeByUUID(childUUID)) {
			buildFrameTransforms_r(*child, transform.worldMatrix(), frameIdx);
		}
	}
}

void SceneGraph::buildFrameTransforms(FrameIndex frameIdx) const {
	if (_frameWorldMatricesReady && _frameWorldMatricesFrame == frameIdx) {
		return;
	}
	// Static scenes keep the same world matrices for every frame index.
	if (_frameWorldMatricesReady && _frameWorldMatricesStatic) {
		_frameWorldMatricesFrame = frameIdx;
		return;
	}
	core_trace_scoped(BuildFrameTransforms);
	if ((int)_frameWorldMatrices.size() < _nextNodeId) {
		_frameWorldMatrices.resize(_nextNodeId);
	}

	// Single pass: copy solved keyframe worlds for static scenes. If any node has
	// multiple keyframes, fall back to hierarchical sampling for this frameIdx.
	bool animated = !_simulationBodies.empty();
	if (!animated) {
		core_trace_scoped(BuildFrameTransformsFromKeyFrames);
		for (const auto &entry : _nodes) {
			const SceneGraphNode &n = entry->value;
			if (n.keyFrames().size() > 1) {
				animated = true;
				break;
			}
			const int id = n.id();
			if (id < 0 || id >= (int)_frameWorldMatrices.size()) {
				continue;
			}
			if (n.keyFrames().empty()) {
				_frameWorldMatrices[id] = math::Mat4f::identity();
				continue;
			}
			const SceneGraphKeyFrame *kf = n.keyFrame(0);
			_frameWorldMatrices[id] = kf != nullptr ? kf->transform().worldMatrix() : math::Mat4f::identity();
		}
	}
	if (animated) {
		const SceneGraphNode &root = node(0);
		buildFrameTransforms_r(root, math::Mat4f(1.0f), frameIdx);
		_frameWorldMatricesStatic = false;
	} else {
		_frameWorldMatricesStatic = true;
	}
	_frameWorldMatricesFrame = frameIdx;
	_frameWorldMatricesReady = true;
}

FrameTransform SceneGraph::transformForFrame(const SceneGraphNode &node, FrameIndex frameIdx) const {
	core_trace_scoped(TransformForFrame);
	if (_frameWorldMatricesReady && _frameWorldMatricesFrame == frameIdx) {
		const int id = node.id();
		if (id >= 0 && id < (int)_frameWorldMatrices.size()) {
			FrameTransform transform;
			transform.setWorldMatrix(_frameWorldMatrices[id]);
			return transform;
		}
	}
	const FrameTransformCacheKey nf{node.id(), frameIdx};
	{
		core_trace_scoped(CachePath);
		core::ScopedLock scoped(_mutex);
		auto cacheIter = _frameTransformCache.find(nf);
		if (cacheIter != _frameTransformCache.end()) {
			return cacheIter->second;
		}
	}
	core_trace_scoped(NoneCachePath);
	FrameTransform parentTransform;
	if (const SceneGraphNode *parent = parentNode(node)) {
		parentTransform = transformForFrame(*parent, frameIdx);
	} else {
		parentTransform.setWorldMatrix(math::Mat4f(1.0f));
	}

	FrameTransform transform = composeFrameTransform(node, parentTransform.worldMatrix(), frameIdx);
	core::ScopedLock scoped(_mutex);
	_frameTransformCache.put(nf, transform);
	return transform;
}

bool SceneGraph::visibleForFrame(const SceneGraphNode &node, FrameIndex frame) const {
	const KeyFrameVisibility visibility = node.visibilityForFrame(frame);
	if (visibility == KeyFrameVisibility::Hidden || (visibility == KeyFrameVisibility::Inherit && !node.visible())) {
		return false;
	}
	for (const SceneGraphNode *parent = parentNode(node); parent != nullptr; parent = parentNode(*parent)) {
		if (parent->visibilityForFrame(frame) == KeyFrameVisibility::Hidden) {
			return false;
		}
	}
	return true;
}

bool SceneGraph::updateTransforms_r(SceneGraphNode &n, bool updateChildren) {
	bool changed = false;
	for (SceneGraphKeyFrame &keyframe : *n.keyFrames()) {
		if (keyframe.transform().update(*this, n, keyframe.frameIdx, updateChildren)) {
			changed = true;
		}
	}
	for (const core::UUID &childUUID : n.children()) {
		if (SceneGraphNode *child = findNodeByUUID(childUUID)) {
			changed |= updateTransforms_r(*child, updateChildren);
		}
	}
	return changed;
}

bool SceneGraph::solveIK() {
	bool changed = false;
	for (const auto &entry : _nodes) {
		SceneGraphNode &node = entry->value;
		if (!node.hasIKConstraint()) {
			continue;
		}
		const IKConstraint *constraint = node.ikConstraint();
		if (!constraint->hasEffector()) {
			continue;
		}
		const SceneGraphKeyFrames *kfs = node.keyFrames();
		if (kfs == nullptr) {
			continue;
		}
		for (const SceneGraphKeyFrame &kf : *kfs) {
			if (IKSolver::solve(*this, node, kf.frameIdx)) {
				changed = true;
			}
		}
	}
	return changed;
}

bool SceneGraph::hasIKConstraints() const {
	for (const auto &entry : _nodes) {
		if (entry->value.hasIKConstraint()) {
			return true;
		}
	}
	return false;
}

void SceneGraph::updateTransforms() {
	updateTransforms(true);
}

void SceneGraph::updateTransforms(bool updateChildren) {
	core_trace_scoped(UpdateTransforms);
	const core::String animId = _activeAnimation;
	bool clearCache = false;
	for (const core::String &animation : animations()) {
		core_assert_always(setAnimation(animation));
		clearCache |= updateTransforms_r(node(0), updateChildren);
	}
	if (_activeAnimation != animId) {
		core_assert_always(setAnimation(animId));
	}
	// Run the IK solver after all transforms are updated
	clearCache |= solveIK();
	if (clearCache) {
		_frameWorldMatricesReady = false;
		_frameWorldMatricesStatic = false;
		core::ScopedLock scoped(_mutex);
		_frameTransformCache.clear();
	}
}

void SceneGraph::updateNodeTransforms(const int *nodeIds, size_t count, bool updateChildren, bool runIK) {
	core_trace_scoped(UpdateNodeTransforms);
	bool clearCache = false;
	for (size_t i = 0; i < count; ++i) {
		auto iter = _nodes.find(nodeIds[i]);
		if (iter == _nodes.end()) {
			continue;
		}
		clearCache |= updateTransforms_r(iter->value, updateChildren);
	}
	if (runIK) {
		clearCache |= solveIK();
	}
	if (clearCache) {
		_frameWorldMatricesReady = false;
		_frameWorldMatricesStatic = false;
		core::ScopedLock scoped(_mutex);
		_frameTransformCache.clear();
	}
}

voxel::Region SceneGraph::maxRegion() const {
	int64_t maxVoxels = 0;
	voxel::Region r;
	for (const auto &n : nodes()) {
		const SceneGraphNode &node = n->second;
		if (!node.isModelNode()) {
			continue;
		}
		if (node.region().voxels() > maxVoxels) {
			maxVoxels = node.region().voxels();
			r = node.region();
		}
	}
	return r;
}

voxel::Region SceneGraph::calcRegion() const {
	voxel::Region r;
	bool validVolume = false;
	for (const auto &n : nodes()) {
		const SceneGraphNode &node = n->second;
		if (!node.isModelNode()) {
			continue;
		}
		if (validVolume) {
			r.accumulate(node.region());
			continue;
		}
		r = node.region();
		validVolume = true;
	}
	return r;
}

const voxel::Region &SceneGraph::region() const {
	if (_regionDirty) {
		_region = calcRegion();
		_regionDirty = false;
	}
	return _region;
}

voxel::Region SceneGraph::sceneRegion(FrameIndex frameIdx, bool onlyVisible) const {
	voxel::Region r;
	bool validVolume = false;
	for (const auto &n : nodes()) {
		const SceneGraphNode &node = n->second;
		if (!node.isAnyModelNode()) {
			continue;
		}
		if (onlyVisible && !node.visible()) {
			continue;
		}
		const voxel::Region &nodeRegion = sceneRegion(node, frameIdx);
		if (validVolume) {
			r.accumulate(nodeRegion);
			continue;
		}
		r = nodeRegion;
		validVolume = true;
	}
	return r;
}

voxel::Region SceneGraph::groupRegion(const SceneGraphNode &node, FrameIndex frameIdx) const {
	core_trace_scoped(GroupRegion);
	math::AABB<float> aabb = calculateGroupAABB(node, frameIdx);
	return toRegion(aabb);
}

math::OBBF SceneGraph::sceneOBB(const SceneGraphNode &node, FrameIndex frameIdx) const {
	core_trace_scoped(SceneOBB);
	const auto &transform = transformForFrame(node, frameIdx);
	const voxel::Region &region = resolveRegion(node);
	const math::OBBF &obb = toOBB(true, region, node.pivot(), transform);
	return obb;
}

voxel::Region SceneGraph::sceneRegion(const SceneGraphNode &node, FrameIndex frameIdx) const {
	if (node.isGroupNode()) {
		return groupRegion(node, frameIdx);
	} else if (node.isRootNode()) {
		return sceneRegion(frameIdx, false);
	} else if (node.isAnyModelNode()) {
		return toRegion(sceneOBB(node, frameIdx));
	} else if (node.isPointNode() || node.isParticleEmitterNode() || node.isCameraNode()) {
		const math::Vec3i p(math::floor(transformForFrame(node, frameIdx).worldTranslation()));
		return voxel::Region(p, p);
	}
	return voxel::Region::InvalidRegion;
}

void SceneGraph::fixErrors() {
	Log::warn("Attempt to fix errors in the scene graph");
	_nodes.for_parallel([](const SceneGraphNodes::key_type &key, SceneGraphNode &value) {
		value.fixErrors();
	});
	updateTransforms();
}

bool SceneGraph::validate() const {
	bool valid = true;
	for (const auto &entry : _nodes) {
		const SceneGraphNode &value = entry->value;
		if (!value.validate()) {
			valid = false;
		}
		if (!value.isReferenceNode()) {
			continue;
		}
		const SceneGraphNode *ref = findNodeByUUID(value.referenceUUID());
		if (ref == nullptr) {
			Log::error("ModelReference node %s (%i) points to missing UUID %s", value.name().c_str(), value.id(),
					   value.referenceUUID().str().c_str());
			valid = false;
			continue;
		}
		if (!ref->isModelNode()) {
			Log::error("ModelReference node %s (%i) points to non-model node %i (type %i)", value.name().c_str(),
					   value.id(), ref->id(), (int)ref->type());
			valid = false;
		}
	}
	return valid;
}

SceneGraphNode *SceneGraph::findNodeByPropertyValue(const core::String &key, const core::String &value) const {
	for (const auto &entry : _nodes) {
		if (entry->value.property(key) == value) {
			return &entry->value;
		}
	}
	return nullptr;
}

SceneGraphNode *SceneGraph::findNodeByName(const core::String &name) {
	for (const auto &entry : _nodes) {
		Log::trace("node name: %s", entry->value.name().c_str());
		if (entry->value.name() == name) {
			return &entry->value;
		}
	}
	return nullptr;
}

SceneGraphNode *SceneGraph::findNodeByUUID(const core::UUID &uuid) {
	if (!uuid.isValid()) {
		return nullptr;
	}
	auto iter = _uuidToNodeId.find(uuid);
	if (iter == _uuidToNodeId.end()) {
		return nullptr;
	}
	auto nodeIter = _nodes.find(iter->value);
	if (nodeIter == _nodes.end()) {
		return nullptr;
	}
	return &nodeIter->value;
}

const SceneGraphNode *SceneGraph::findNodeByUUID(const core::UUID &uuid) const {
	if (!uuid.isValid()) {
		return nullptr;
	}
	auto iter = _uuidToNodeId.find(uuid);
	if (iter == _uuidToNodeId.end()) {
		return nullptr;
	}
	auto nodeIter = _nodes.find(iter->value);
	if (nodeIter == _nodes.end()) {
		return nullptr;
	}
	return &nodeIter->value;
}

SceneGraphNode *SceneGraph::parentNode(const SceneGraphNode &node) {
	return findNodeByUUID(node.parentUUID());
}

const SceneGraphNode *SceneGraph::parentNode(const SceneGraphNode &node) const {
	return findNodeByUUID(node.parentUUID());
}

int SceneGraph::parentId(const SceneGraphNode &node) const {
	const SceneGraphNode *parent = parentNode(node);
	return parent != nullptr ? parent->id() : InvalidNodeId;
}

const SceneGraphNode *SceneGraph::findNodeByName(const core::String &name) const {
	for (const auto &entry : _nodes) {
		Log::trace("node name: %s", entry->value.name().c_str());
		if (entry->value.name() == name) {
			return &entry->value;
		}
	}
	return nullptr;
}

SceneGraphNode *SceneGraph::first() {
	if (!_nodes.empty()) {
		return &_nodes.begin()->value;
	}
	return nullptr;
}

void SceneGraph::setRootUUID(const core::UUID &uuid) {
	if (!uuid.isValid()) {
		return;
	}
	auto iter = _nodes.find(0);
	if (iter == _nodes.end()) {
		return;
	}
	const core::UUID oldUUID = iter->value.uuid();
	if (oldUUID == uuid) {
		return;
	}
	iter->value._uuid = uuid;
	if (oldUUID.isValid()) {
		_uuidToNodeId.remove(oldUUID);
	}
	_uuidToNodeId.put(uuid, 0);
}

int SceneGraph::emplace(SceneGraphNode &&node, int parent) {
	const SceneGraphNodeType type = node.type();
	core_assert_msg((int)type < (int)SceneGraphNodeType::Max, "%i", (int)type);
	if (type == SceneGraphNodeType::Root && _nextNodeId != 0) {
		Log::error("No second root node is allowed in the scene graph");
		node.release();
		return InvalidNodeId;
	}
	if (type == SceneGraphNodeType::Model) {
		core_assert(node.volume() != nullptr);
		core_assert(node.region().isValid());
		if (node.volume() == nullptr) {
			return InvalidNodeId;
		}
	}
	const int nodeId = _nextNodeId;
	if (type != SceneGraphNodeType::Root && parent < 0) {
		Log::error("Invalid parent id given: %i - non-root nodes must have a valid parent", parent);
		node.release();
		return InvalidNodeId;
	}
	if (parent >= nodeId) {
		Log::error("Invalid parent id given: %i", parent);
		node.release();
		return InvalidNodeId;
	}

	if (findNodeByUUID(node.uuid()) != nullptr) {
		const core::String &uuidStr = node.uuid().str();
		Log::error("Node with UUID %s already exists in the scene graph", uuidStr.c_str());
		node.release();
		return InvalidNodeId;
	}

	if (parent >= 0) {
		auto parentIter = _nodes.find(parent);
		if (parentIter == _nodes.end()) {
			Log::error("Could not find parent node with id %i", parent);
			node.release();
			return InvalidNodeId;
		}
		if (parentIter->value.isDataNode()) {
			node.release();
			return InvalidNodeId;
		}
		Log::debug("Add child %i to node %i", nodeId, parent);
		parentIter->value.addChild(node.uuid());
		node.setParent(parentIter->value.uuid());
	} else {
		node.setParent(core::UUID());
	}
	++_nextNodeId;
	node.setId(nodeId);
	if (node.name().empty()) {
		node.setName(core::String::format("node %i", nodeId));
	}
	if (_activeNodeId == InvalidNodeId) {
		// try to set a sane default value for the active node
		if (node.isAnyModelNode()) {
			_activeNodeId = nodeId;
		}
	}
	node.setAnimation(_activeAnimation);
	Log::debug("Adding scene graph node of type %i with id %i", (int)type, node.id());
	const core::UUID nodeUUID = node.uuid();
	_nodes.emplace(nodeId, core::forward<SceneGraphNode>(node));
	_uuidToNodeId.put(nodeUUID, nodeId);
	if (type == SceneGraphNodeType::Data) {
		invalidateScriptApproval();
	}
	if (type == SceneGraphNodeType::Model) {
		_regionDirty = true;
	}
	for (SceneGraphListener *listener : _listeners) {
		listener->onNodeAdded(nodeId);
	}
	markMaxFramesDirty();
	return nodeId;
}

int SceneGraph::emplace(SceneGraphNode &&node, const core::UUID &parentUUID) {
	const SceneGraphNode *parent = findNodeByUUID(parentUUID);
	if (parent == nullptr) {
		Log::error("Could not find parent node with UUID %s", parentUUID.str().c_str());
		node.release();
		return InvalidNodeId;
	}
	return emplace(core::move(node), parent->id());
}

bool SceneGraph::nodeHasChildren(const SceneGraphNode &n, int childId) const {
	if (!hasNode(childId)) {
		return false;
	}
	const core::UUID &childUUID = node(childId).uuid();
	for (const core::UUID &c : n.children()) {
		if (c == childUUID) {
			return true;
		}
	}
	for (const core::UUID &c : n.children()) {
		const SceneGraphNode *child = findNodeByUUID(c);
		if (child != nullptr && nodeHasChildren(*child, childId)) {
			return true;
		}
	}
	return false;
}

bool SceneGraph::canChangeParent(const SceneGraphNode &node, int newParentId) const {
	if (node.id() == root().id()) {
		return false;
	}
	if (!hasNode(newParentId)) {
		return false;
	}
	return !nodeHasChildren(node, newParentId);
}

bool SceneGraph::canChangeParent(const SceneGraphNode &node, const core::UUID &newParentUUID) const {
	const SceneGraphNode *parent = findNodeByUUID(newParentUUID);
	if (parent == nullptr) {
		return false;
	}
	return canChangeParent(node, parent->id());
}

bool SceneGraph::changeParent(int nodeId, int newParentId, NodeMoveFlag flag) {
	if (!hasNode(nodeId)) {
		return false;
	}
	SceneGraphNode &n = node(nodeId);
	if (!canChangeParent(n, newParentId)) {
		return false;
	}

	SceneGraphNode *oldParent = parentNode(n);
	if (oldParent == nullptr) {
		return false;
	}
	if (!oldParent->removeChild(n.uuid())) {
		return false;
	}
	SceneGraphNode &newParent = node(newParentId);
	if (newParent.isDataNode() || !newParent.addChild(n.uuid())) {
		oldParent->addChild(n.uuid());
		return false;
	}
	n.setParent(newParent.uuid());
	invalidateScriptApproval();
	if (flag == NodeMoveFlag::UpdateTransform) {
		for (const core::String &animation : animations()) {
			for (SceneGraphKeyFrame &keyframe : n.keyFrames(animation)) {
				SceneGraphTransform &transform = keyframe.transform();
				transform.markDirtyParent();
			}
		}
		updateTransforms();
	} else if (flag == NodeMoveFlag::KeepWorldTransform) {
		for (const core::String &animation : animations()) {
			for (SceneGraphKeyFrame &keyframe : n.keyFrames(animation)) {
				SceneGraphTransform &transform = keyframe.transform();
				const math::Mat4f worldMatrix = transform.worldMatrix();
				transform.setWorldMatrix(worldMatrix);
			}
		}
		updateTransforms();
	}
	for (SceneGraphListener *listener : _listeners) {
		listener->onNodeChangedParent(nodeId);
	}

	return true;
}

bool SceneGraph::changeParent(const core::UUID &nodeUUID, const core::UUID &newParentUUID, NodeMoveFlag flag) {
	const SceneGraphNode *n = findNodeByUUID(nodeUUID);
	const SceneGraphNode *parent = findNodeByUUID(newParentUUID);
	if (n == nullptr || parent == nullptr) {
		return false;
	}
	return changeParent(n->id(), parent->id(), flag);
}

bool SceneGraph::isReferenced(int nodeId) const {
	if (!hasNode(nodeId)) {
		return false;
	}
	return isReferenced(node(nodeId).uuid());
}

bool SceneGraph::isReferenced(const core::UUID &nodeUUID) const {
	if (!nodeUUID.isValid()) {
		return false;
	}
	for (const auto &entry : _nodes) {
		const SceneGraphNode &n = entry->second;
		if (!n.isReferenceNode()) {
			continue;
		}
		if (n.referenceUUID() == nodeUUID) {
			return true;
		}
	}
	return false;
}

bool SceneGraph::isEffector(int nodeId) const {
	if (!hasNode(nodeId)) {
		return false;
	}
	return isEffector(node(nodeId).uuid());
}

bool SceneGraph::isEffector(const core::UUID &nodeUUID) const {
	if (!nodeUUID.isValid()) {
		return false;
	}
	for (const auto &entry : _nodes) {
		const SceneGraphNode &n = entry->second;
		if (n.hasIKConstraint() && n.ikConstraint()->effectorUUID == nodeUUID) {
			return true;
		}
	}
	return false;
}

void SceneGraph::setNodeVolume(SceneGraphNode &node, voxel::RawVolume *volume) {
	core_assert(findNodeByUUID(node.uuid()) == &node);
	if (node.volume() == volume) {
		return;
	}
	node.setVolume(volume);
	_regionDirty = true;
	for (SceneGraphListener *listener : _listeners) {
		listener->onNodeVolumeChanged(node.id());
	}
}

bool SceneGraph::removeNode(int nodeId, bool recursive) {
	auto iter = _nodes.find(nodeId);
	if (iter == _nodes.end()) {
		Log::debug("Could not remove node %i - not found", nodeId);
		return false;
	}
	resetScript();
	const SceneGraphNodeType type = iter->value.type();
	if (type == SceneGraphNodeType::Root) {
		core_assert(nodeId == 0);
		clear();
		return true;
	}
	if (isReferenced(nodeId)) {
		Log::error("Could not remove node %i - it is still referenced by other nodes", nodeId);
		return false;
	}
	for (const auto &entry : _nodes) {
		SceneGraphNode &n = entry->value;
		if (!n.hasIKConstraint()) {
			continue;
		}

		IKConstraint *ikConstraint = n.ikConstraint();
		if (ikConstraint->effectorUUID == iter->value.uuid()) {
			ikConstraint->effectorUUID = core::UUID();
		}
	}
	bool state = true;
	SceneGraphNode *parent = parentNode(iter->value);
	core_assert(parent != nullptr);
	const core::UUID removedUUID = iter->value.uuid();
	core_assert_always(parent->removeChild(removedUUID));

	const SceneGraphNodeChildren childrenCopy = iter->value.children();
	if (recursive) {
		state = childrenCopy.empty();
		for (const core::UUID &childUUID : childrenCopy) {
			const SceneGraphNode *child = findNodeByUUID(childUUID);
			if (child != nullptr) {
				state |= removeNode(child->id(), recursive);
			}
		}
	} else {
		// reparent any children
		for (const core::UUID &childUUID : childrenCopy) {
			SceneGraphNode *cnode = findNodeByUUID(childUUID);
			if (cnode == nullptr) {
				continue;
			}
			core_assert(cnode->parentUUID() == removedUUID);
			cnode->setParent(parent->uuid());
			core_assert_always(parent->addChild(childUUID));
		}
	}
	for (SceneGraphListener *listener : _listeners) {
		listener->onNodeRemove(nodeId);
	}
	_staticPhysicsTransforms.remove(nodeId);
	_uuidToNodeId.remove(removedUUID);
	_nodes.erase(iter);
	invalidateScriptApproval();
	if (_activeNodeId == nodeId) {
		if (!empty(SceneGraphNodeType::Model)) {
			// get the first model node
			_activeNodeId = (*beginModel()).id();
		} else {
			_activeNodeId = root().id();
		}
	}
	if (type == SceneGraphNodeType::Model) {
		_regionDirty = true;
	}
	markKeyFramesDirty(InvalidNodeId);
	return state;
}

bool SceneGraph::removeNode(const core::UUID &nodeUUID, bool recursive) {
	const SceneGraphNode *n = findNodeByUUID(nodeUUID);
	if (n == nullptr) {
		return false;
	}
	return removeNode(n->id(), recursive);
}

void SceneGraph::setAllKeyFramesForNode(SceneGraphNode &node, const SceneGraphKeyFramesMap &keyFrames) {
	node.setAllKeyFrames(keyFrames, _activeAnimation);
	visitChildren(node.id(), true, [](SceneGraphNode &child) {
		auto &nodeKeyFrames = child.allKeyFrames();
		for (const auto &entry : nodeKeyFrames) {
			for (scenegraph::SceneGraphKeyFrame &frame : entry->value) {
				frame.transform().markDirtyParent();
			}
		}
	});
}

void SceneGraph::reserve(size_t size) {
}

bool SceneGraph::empty(SceneGraphNodeType type) const {
	for (const auto &entry : _nodes) {
		if (entry->value.type() == type) {
			return false;
		}
	}
	return true;
}

bool SceneGraph::isEmpty() const {
	return root().children().empty();
}

size_t SceneGraph::size(SceneGraphNodeType type) const {
	if (type == SceneGraphNodeType::All) {
		return _nodes.size();
	}
	size_t n = 0;
	for (const auto &entry : _nodes) {
		if (entry->value.type() == type) {
			++n;
		} else if (type == SceneGraphNodeType::AllModels) {
			if (entry->value.isAnyModelNode()) {
				++n;
			}
		}
	}
	return n;
}

void SceneGraph::clear() {
	setScriptEnabled(false);
	resetSimulation();
	invalidateFrameTransformCache(InvalidNodeId);
	for (const auto &entry : _nodes) {
		entry->value.release();
	}
	_nodes.clear();
	_uuidToNodeId.clear();
	_animations.clear();
	addAnimation(DEFAULT_ANIMATION);
	setAnimation(DEFAULT_ANIMATION);
	_nextNodeId = 1;

	SceneGraphNode node(SceneGraphNodeType::Root);
	node.setName("root");
	node.setId(0);
	node.setParent(core::UUID());
	const core::UUID rootUUID = node.uuid();
	_nodes.emplace(0, core::move(node));
	_uuidToNodeId.put(rootUUID, 0);
	_region = voxel::Region::InvalidRegion;
}

const SceneGraphNode *SceneGraph::rootDataNode(const core::String &name, bool *ambiguous) const {
	if (ambiguous) {
		*ambiguous = false;
	}
	if (!hasNode(0)) {
		return nullptr;
	}
	const SceneGraphNode *data = nullptr;
	for (const core::UUID &uuid : root().children()) {
		const SceneGraphNode *node = findNodeByUUID(uuid);
		if (!node || !node->isDataNode() || node->name() != name) {
			continue;
		}
		if (data) {
			if (ambiguous) {
				*ambiguous = true;
			}
			return nullptr;
		}
		data = node;
	}
	return data;
}

const SceneGraphNode *SceneGraph::scriptNode(bool *ambiguous) const {
	if (ambiguous) {
		*ambiguous = false;
	}
	if (!hasNode(0)) {
		return nullptr;
	}
	const SceneGraphNode *script = nullptr;
	for (const core::UUID &uuid : root().children()) {
		const SceneGraphNode *child = findNodeByUUID(uuid);
		if (child && child->isSceneScript()) {
			if (script != nullptr) {
				if (ambiguous) {
					*ambiguous = true;
				}
				return nullptr;
			}
			script = child;
		}
	}
	return script;
}

core::String SceneGraph::script() const {
	const SceneGraphNode *script = scriptNode();
	if (!script || !script->hasBlobData()) {
		return core::String::Empty;
	}
	const SceneGraphNodeBlobData &blob = script->blobData();
	return core::String((const char *)blob->data(), blob->size());
}

bool SceneGraph::hasScript() const {
	const SceneGraphNode *script = scriptNode();
	return script && script->hasBlobData();
}

bool SceneGraph::setScript(const core::String &script) {
	if (!hasNode(0) || script.size() > SceneGraphNode::MaxBlobBytes) {
		return false;
	}
	if (script.empty()) {
		clearScript();
		return true;
	}
	bool ambiguous;
	const SceneGraphNode *existing = scriptNode(&ambiguous);
	if (ambiguous) {
		return false;
	}
	if (existing) {
		if (this->script() == script) {
			return true;
		}
		if (!node(existing->id()).setBlobData(script.c_str(), script.size())) {
			return false;
		}
		invalidateScriptApproval();
		return true;
	}
	SceneGraphNode data(SceneGraphNodeType::Data);
	data.setName("Scene Script");
	data.setProperty(scenegraph::PropRole, "scene-script");
	data.setProperty(scenegraph::PropMimetype, io::format::lua()->mimeType());
	return data.setBlobData(script.c_str(), script.size()) && emplace(core::move(data), 0) != InvalidNodeId;
}

void SceneGraph::clearScript() {
	if (const SceneGraphNode *script = scriptNode()) {
		removeNode(script->id(), false);
	}
	setScriptEnabled(false);
}

void SceneGraph::resetScript() {
	if (_scriptRuntime != nullptr) {
		_scriptRuntime->reset();
	}
}

void SceneGraph::setSimulationEnabled(bool enabled) {
	if (_simulationEnabled != enabled) {
		_simulationEnabled = enabled;
		resetSimulation();
		resetScript();
	}
}

bool SceneGraph::scriptEnabled() const {
	if (!_approvedScript) {
		return false;
	}
	const SceneGraphNode *script = scriptNode();
	if (!script || script->blobData() != _approvedScript) {
		return false;
	}
	size_t i = 0;
	for (const core::UUID &uuid : root().children()) {
		const SceneGraphNode *module = findNodeByUUID(uuid);
		if (!module || !module->isSceneScriptModule()) {
			continue;
		}
		if (i == _approvedModules.size()) {
			return false;
		}
		const ApprovedModule &approved = _approvedModules[i++];
		if (approved.uuid != uuid || approved.name != module->name() || approved.source != module->blobData()) {
			return false;
		}
	}
	return i == _approvedModules.size();
}

void SceneGraph::setScriptEnabled(bool enabled) {
	if (enabled && scriptEnabled()) {
		return;
	}
	_approvedModules.clear();
	_approvedScript.release();
	resetScript();
	const SceneGraphNode *script = enabled ? scriptNode() : nullptr;
	if (!script || !script->hasBlobData()) {
		return;
	}
	_approvedScript = script->blobData();
	for (const core::UUID &uuid : root().children()) {
		const SceneGraphNode *module = findNodeByUUID(uuid);
		if (module && module->isSceneScriptModule()) {
			_approvedModules.push_back({uuid, module->name(), module->blobData()});
		}
	}
}

void SceneGraph::invalidateScriptApproval() {
	if (_approvedScript && !scriptEnabled()) {
		setScriptEnabled(false);
	}
}

const core::String &SceneGraph::scriptError() const {
	if (_scriptRuntime == nullptr) {
		return core::String::Empty;
	}
	return _scriptRuntime->error();
}

const SceneScriptChanges &SceneGraph::scriptChanges() const {
	if (_scriptRuntime == nullptr) {
		static const SceneScriptChanges empty;
		return empty;
	}
	return _scriptRuntime->changes();
}

const SceneScriptEvents &SceneGraph::scriptEvents() const {
	static const SceneScriptEvents empty;
	return _scriptRuntime ? _scriptRuntime->events() : empty;
}

const SceneScriptHud &SceneGraph::scriptHud() const {
	static const SceneScriptHud empty;
	return _scriptRuntime && !_simulationFailed ? _scriptRuntime->hud() : empty;
}

bool SceneGraph::tick(double deltaSeconds, double nowSeconds, FrameIndex frameIdx, SceneScriptInput *input) {
	invalidateScriptApproval();
	if (_approvedScript && _scriptRuntime == nullptr) {
		_scriptRuntime = new SceneGraphScript();
	}
	if (_scriptRuntime) {
		_scriptRuntime->beginUpdate();
	}
	if (!simulationEnabled()) {
		return _approvedScript && _scriptRuntime->tick(*this, _approvedScript, deltaSeconds, nowSeconds, frameIdx);
	}
	if (_simulationFailed) {
		return false;
	}
	constexpr double Step = 1.0 / 60.0;
	// Drop backlog on long frames so the simulation cannot stall its host while catching up.
	if (deltaSeconds > 0.0) {
		_simulationRemainder = core_min(_simulationRemainder + deltaSeconds, 4.0 * Step);
	}
	while (_simulationRemainder + 1e-9 >= Step) {
		_simulationRemainder = core_max(0.0, _simulationRemainder - Step);
		_simulationTime += Step;
		syncPhysicsBodies(frameIdx);
		if (_approvedScript) {
			_scriptRuntime->tick(*this, _approvedScript, Step, _simulationTime, frameIdx, input);
			if (input) {
				input->clearMouseEdges();
			}
			for (const auto *change : _scriptRuntime->changes()) {
				if (change->value.properties) {
					syncPhysicsBodies(frameIdx);
					break;
				}
			}
		}
		if (!simulatePhysics(frameIdx, Step)) {
			Log::error("Scene simulation exceeded its physics work budget");
			_simulationFailed = true;
			return false;
		}
	}
	return scriptError().empty();
}

bool SceneGraph::hasMoreThanOnePalette() const {
	uint64_t hash = 0;
	for (auto entry : nodes()) {
		if (!entry->second.isAnyModelNode()) {
			continue;
		}
		const SceneGraphNode &node = entry->second;
		if (hash == 0) {
			hash = node.palette().hash();
		} else if (hash != node.palette().hash()) {
			Log::debug("Scenegraph has more than one palette");
			return true;
		}
	}
	Log::debug("Scenegraph has only one palette");
	return false;
}

bool SceneGraph::checkSamePalette() const {
	uint64_t hash = 0;
	for (const auto entry : _nodes) {
		const SceneGraphNode &node = entry->second;
		if (!node.isAnyModelNode()) {
			continue;
		}

		if (hash == 0) {
			hash = node.palette().hash();
		} else {
			if (hash != node.palette().hash()) {
				Log::debug("Palettes differ between model nodes");
				return false;
			}
		}
	}
	Log::debug("Palettes are the same for model nodes");
	return true;
}

palette::Palette SceneGraph::mergePalettes(bool removeUnused, int emptyIndex) const {
	if (checkSamePalette()) {
		return firstPalette();
	}

	palette::Palette palette;
	bool tooManyColors = false;
	for (const auto entry : _nodes) {
		const SceneGraphNode &node = entry->second;
		if (!node.isAnyModelNode()) {
			continue;
		}
		const palette::Palette &nodePalette = node.palette();
		for (int i = 0; i < nodePalette.colorCount(); ++i) {
			const color::RGBA rgba = nodePalette.color(i);
			if (palette.hasColor(rgba)) {
				continue;
			}
			uint8_t index = 0;
			int skipIndex = rgba.a == 0 ? -1 : emptyIndex;
			if (!palette.tryAdd(rgba, false, &index, false, skipIndex)) {
				if (index < palette.colorCount() - 1) {
					tooManyColors = true;
					break;
				}
			}
			if (nodePalette.hasEmit(i)) {
				palette.setEmit(index, nodePalette.material(i).emit);
			}
		}
		if (tooManyColors) {
			break;
		}
	}
	if (tooManyColors) {
		Log::debug("too many colors - quantize");
		palette.setSize(0);
		for (int i = 0; i < palette::PaletteMaxColors; ++i) {
			palette.setMaterial(i, palette::Material{});
		}
		core::DynamicArray<color::RGBA> allColors;
		for (const auto &e : nodes()) {
			const SceneGraphNode &node = e->second;
			if (!node.isAnyModelNode()) {
				continue;
			}
			core::Array<bool, palette::PaletteMaxColors> used;
			if (removeUnused) {
				used.fill(false);
				auto func = [&used](int, int, int, const voxel::Voxel &voxel) { used[voxel.getColor()] = true; };
				voxelutil::visitVolumeParallel(*resolveVolume(node), func);
			} else {
				used.fill(true);
			}
			const palette::Palette &nodePalette = node.palette();
			for (int i = 0; i < nodePalette.colorCount(); ++i) {
				if (used[i]) {
					allColors.push_back(nodePalette.color(i));
				}
			}
		}
		palette.quantize(allColors.data(), allColors.size());
	}
	palette.markDirty();
	return palette;
}

static bool resolveModelReferenceTarget(const SceneGraph &sceneGraph, const SceneGraphNode &n, int &outRefId) {
	const SceneGraphNode *ref = sceneGraph.findNodeByUUID(n.referenceUUID());
	if (ref == nullptr) {
		Log::error("ModelReference node %i ('%s') points to missing UUID %s", n.id(), n.name().c_str(),
				   n.referenceUUID().str().c_str());
		return false;
	}
	if (!ref->isModelNode() && !ref->isReferenceNode()) {
		Log::error("ModelReference node %i ('%s') points to non-model node %i (type %i)", n.id(), n.name().c_str(),
				   ref->id(), (int)ref->type());
		return false;
	}
	outRefId = ref->id();
	return true;
}

const palette::Palette &SceneGraph::resolvePalette(const SceneGraphNode &n) const {
	if (n.type() == SceneGraphNodeType::ModelReference) {
		int refId = InvalidNodeId;
		if (!resolveModelReferenceTarget(*this, n, refId)) {
			return n.palette();
		}
		return resolvePalette(node(refId));
	}
	core_assert_msg(n.type() == SceneGraphNodeType::Model, "Trying to resolve palette for node of type %i", (int)n.type());
	return n.palette();
}

voxel::Region SceneGraph::resolveRegion(const SceneGraphNode &n) const {
	if (n.type() == SceneGraphNodeType::ModelReference) {
		int refId = InvalidNodeId;
		if (!resolveModelReferenceTarget(*this, n, refId)) {
			return voxel::Region::InvalidRegion;
		}
		return resolveRegion(node(refId));
	}
	core_assert_msg(n.type() == SceneGraphNodeType::Model, "Trying to resolve region for node of type %i", (int)n.type());
	return n.region();
}

const voxel::RawVolume *SceneGraph::resolveVolume(const SceneGraphNode &n) const {
	if (n.type() == SceneGraphNodeType::ModelReference) {
		int refId = InvalidNodeId;
		if (!resolveModelReferenceTarget(*this, n, refId)) {
			return nullptr;
		}
		return resolveVolume(node(refId));
	}
	core_assert_msg(n.type() == SceneGraphNodeType::Model, "Trying to resolve volume for node of type %i", (int)n.type());
	return n.volume();
}

voxel::RawVolume *SceneGraph::resolveVolume(SceneGraphNode &n) {
	if (n.type() == SceneGraphNodeType::ModelReference) {
		int refId = InvalidNodeId;
		if (!resolveModelReferenceTarget(*this, n, refId)) {
			return nullptr;
		}
		return resolveVolume(node(refId));
	}
	return n.volume();
}

void SceneGraph::bakeIntoSparse(const FrameIndex &frameIdx, voxel::SparseVolume &target, const SceneGraphNode &node, const palette::Palette &paletteConversion) const {
	const voxel::RawVolume *v = resolveVolume(node);
	core_assert(v != nullptr);
	core_assert(v->region().isValid());
	palette::PaletteLookup palLookup(paletteConversion);
	const palette::Palette &nodePalette = node.palette();

	auto func = [&](int x, int y, int z, const voxel::Voxel &voxel) {
		if (voxel::isAir(voxel.getMaterial())) {
			return;
		}
		const color::RGBA color = nodePalette.color(voxel.getColor());
		const uint8_t newColor = palLookup.findClosestIndex(color);
		target.setVoxel(x, y, z, voxel::createVoxel(paletteConversion, newColor));
	};

	const FrameTransform &transform = transformForFrame(node, frameIdx);
	if (transform.isIdentity()) {
		voxelutil::visitVolume(*v, func);
		return;
	}

	const math::Mat4f &worldMat = transform.worldMatrix();
	core::ScopedPtr<voxel::RawVolume> rotated(voxelutil::applyTransformToVolume(*v, worldMat, node.pivot()));
	voxelutil::visitVolume(*rotated, func);
}

SceneGraph::MergeResult SceneGraph::merge(bool skipHidden) const {
	core_trace_scoped(Merge);
	const size_t n = size(SceneGraphNodeType::AllModels);
	if (n == 0) {
		return MergeResult{};
	}

	const FrameIndex frameIdx = 0;
	const palette::Palette &mergedPalette = mergePalettes(true);
	const palette::NormalPalette &normalPalette = firstModelNode()->normalPalette();

	// Same palette + identity transforms: merge densily into a RawVolume. This avoids
	// per-voxel DynamicMap inserts in SparseVolume (dominant cost for Minecraft regions).
	if (checkSamePalette()) {
		core::Buffer<const voxel::RawVolume *> volumes;
		volumes.reserve(n);
		bool identityTransforms = true;
		visitChildren(root().id(), true, [&](const SceneGraphNode &node) {
			if (!identityTransforms || !node.isAnyModelNode()) {
				return;
			}
			if (skipHidden && !node.visible()) {
				return;
			}
			if (!transformForFrame(node, frameIdx).isIdentity()) {
				identityTransforms = false;
				return;
			}
			const voxel::RawVolume *v = resolveVolume(node);
			if (v == nullptr || !v->region().isValid()) {
				return;
			}
			volumes.push_back(v);
		});
		if (identityTransforms && !volumes.empty()) {
			voxel::RawVolume *mergedVolume = voxelutil::merge(volumes);
			if (mergedVolume == nullptr || !mergedVolume->valid()) {
				Log::error("Failed to allocate merged volume");
				delete mergedVolume;
				return MergeResult{};
			}
			if (mergedVolume->isEmpty(mergedVolume->region())) {
				delete mergedVolume;
				return MergeResult{};
			}
			return MergeResult{mergedVolume, mergedPalette, normalPalette};
		}
	}

	voxel::SparseVolume merged;
	visitChildren(root().id(), true, [&](const SceneGraphNode &node) {
		if (!node.isAnyModelNode()) {
			return;
		}
		if (skipHidden && !node.visible()) {
			return;
		}
		bakeIntoSparse(frameIdx, merged, node, mergedPalette);
	});
	const voxel::Region mergedRegion = merged.calculateRegion();
	if (!mergedRegion.isValid()) {
		return MergeResult{};
	}
	voxel::RawVolume *mergedVolume = new voxel::RawVolume(mergedRegion);
	if (!mergedVolume->valid()) {
		Log::error("Failed to allocate merged volume (%" SDL_PRIu64 " bytes)", (uint64_t)voxel::RawVolume::size(mergedRegion));
		delete mergedVolume;
		return MergeResult{};
	}
	merged.copyTo(*mergedVolume);
	return MergeResult{mergedVolume, mergedPalette, normalPalette};
}

void SceneGraph::align(int padding) {
	core::Buffer<stbrp_rect> stbRects;
	int width = 0;
	int depth = 0;
	for (const auto &entry : nodes()) {
		const SceneGraphNode &node = entry->second;
		if (!node.isModelNode()) {
			continue;
		}
		const voxel::Region &region = node.region();
		width += region.getWidthInVoxels() + padding;
		depth += region.getDepthInVoxels() + padding;
		stbrp_rect rect;
		core_memset(&rect, 0, sizeof(rect));
		rect.id = node.id();
		rect.w = region.getWidthInVoxels() + padding;
		rect.h = region.getDepthInVoxels() + padding;
		stbRects.emplace_back(rect);
	}
	if (width == 0 || depth == 0) {
		return;
	}

	if (stbRects.size() <= 1) {
		return;
	}

	core::Buffer<stbrp_node> stbNodes;
	stbNodes.resize(width);

	stbrp_context context;
	int divisor = 16;
	for (int i = 0; i < 5; ++i) {
		core_memset(&context, 0, sizeof(context));
		const int w = width / divisor;
		const int d = depth / divisor;
		if (w == 0 || d == 0) {
			Log::warn("Could not align scene graph nodes - too small dimensions");
			return;
		}
		stbrp_init_target(&context, w, d, stbNodes.data(), (int)stbNodes.size());
		if (stbrp_pack_rects(&context, stbRects.data(), (int)stbRects.size()) == 1) {
			Log::debug("Used width: %i, depth: %i for packing", w, d);
			break;
		}
		if (divisor == 1) {
			Log::warn("Could not pack rects for alignment the scene graph nodes");
			return;
		}
		divisor /= 2;
	}
	for (const stbrp_rect &rect : stbRects) {
		if (!rect.was_packed) {
			Log::warn("Failed to pack node %i", rect.id);
			continue;
		}
		SceneGraphNode &n = node(rect.id);
		SceneGraphTransform transform;
		n.setTransform(0, transform);
		n.setPivot(math::Vec3f(0.0f));
		n.volume()->translate(-n.region().getLowerCorner());
		n.volume()->translate(math::Vec3i(rect.x, 0, rect.y));
	}
	for (SceneGraphListener *listener : _listeners) {
		listener->onNodesAligned();
	}
	updateTransforms();
	markDirty();
}

} // namespace scenegraph
