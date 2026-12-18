/**
 * @file
 */

#include "SceneGraphUtil.h"
#include "scenegraph/SceneGraph.h"
#include "core/Log.h"
#include "core/UUID.h"
#include "core/collection/DynamicArray.h"
#include "math/Easing.h"
#include "voxel/RawVolume.h"
#include "scenegraph/SceneGraphNode.h"
#include "scenegraph/SceneGraphNodeData.h"
#include "scenegraph/SceneGraphNodeParticleEmitter.h"
#include "voxelutil/VolumeCropper.h"
#include "voxelutil/VolumeSplitter.h"
#include "core/collection/DynamicMap.h"
#include "math/Quatf.h"
#include "math/Mat4f.h"
#include "math/Vec3i.h"
#include "math/Vec3f.h"
#include "math/Scalar.h"

namespace scenegraph {

using UUIDRemap = core::DynamicMap<core::UUID, core::UUID, 251, core::UUIDHash>;

static int addToGraph(SceneGraph &sceneGraph, SceneGraphNode &&node, int parent) {
	if (parent > 0 && !sceneGraph.hasNode(parent)) {
		Log::error("Can't find parent node %i for %s", parent, node.name().c_str());
		parent = sceneGraph.root().id();
	}
	int newNodeId = sceneGraph.emplace(core::move(node), parent);
	if (newNodeId == InvalidNodeId) {
		Log::error("Failed to add node to the scene");
		return InvalidNodeId;
	}
	return newNodeId;
}

static void copy(const SceneGraphNode &node, SceneGraphNode &target, bool copyKeyFrames = true) {
	target.setName(node.name());
	if (copyKeyFrames) {
		target.setAllKeyFrames(node.allKeyFrames(), DEFAULT_ANIMATION);
	}
	target.setVisible(node.visible());
	target.setLocked(node.locked());
	target.setOpacity(node.opacity());
	target.setPivot(node.pivot());
	target.setColor(node.color());
	target.addProperties(node.properties());
	// Reference UUID is copied as-is - the caller remaps via uuid map after import/copy
	target.setReferenceUUID(node.referenceUUID());
	if (node.hasPalette()) {
		target.setPalette(node.palette());
	}
	if (node.hasNormalPalette()) {
		target.setNormalPalette(node.normalPalette());
	}
	if (target.isDataNode() && node.hasBlobData()) {
		toDataNode(target).setBlobData(node.blobData());
	}
	if (node.type() == SceneGraphNodeType::Model) {
		core_assert(node.volume() != nullptr);
	} else if (node.type() == SceneGraphNodeType::ModelReference) {
		core_assert(node.hasReference());
	} else {
		core_assert(node.volume() == nullptr);
	}
}

int createNodeReference(SceneGraph &sceneGraph, const SceneGraphNode &node, int parent) {
	if (!node.isReferenceable()) {
		return InvalidNodeId;
	}

	SceneGraphNode newNode(SceneGraphNodeType::ModelReference);
	if (!newNode.setReference(node)) {
		return InvalidNodeId;
	}
	newNode.setName(node.name() + " reference");
	newNode.setColor(node.color());
	newNode.setPivot(node.pivot());
	newNode.setKeyFrames(node.keyFrames());
	if (node.hasPalette()) {
		newNode.setPalette(node.palette());
	}
	if (node.hasNormalPalette()) {
		newNode.setNormalPalette(node.normalPalette());
	}
	const int mainNodeId = addToGraph(sceneGraph, core::move(newNode), parent < 0 ? sceneGraph.parentId(node) : parent);
	if (mainNodeId == InvalidNodeId) {
		Log::error("Failed to add node to the scene graph");
		return InvalidNodeId;
	}
	for (const core::UUID &childUUID : node.children()) {
		const SceneGraphNode *childNode = sceneGraph.findNodeByUUID(childUUID);
		if (childNode == nullptr) {
			continue;
		}
		if (childNode->isReferenceable()) {
			createNodeReference(sceneGraph, *childNode, mainNodeId);
		} else {
#if 1
			Log::warn("Don't add node %i - it is not referenceable", childNode->id());
#else
			SceneGraphNode newNode(childNode->type());
			copy(*childNode, newNode);
			addToGraph(sceneGraph, core::move(newNode), mainNodeId);
#endif
		}
	}
	return mainNodeId;
}

void copyNode(const SceneGraphNode &src, SceneGraphNode &target, bool copyVolume, bool copyKeyFrames) {
	if (copyVolume) {
		core_assert_msg(src.volume() != nullptr, "Source node has no volume - and is of type %d", (int)src.type());
		target.setVolume(new voxel::RawVolume(src.volume()));
	} else if (src.isModelNode()) {
		target.setUnownedVolume(src.volume());
	}
	copy(src, target, copyKeyFrames);
}

int copyNodeToSceneGraph(SceneGraph &sceneGraph, const SceneGraphNode &node, int parent, bool recursive) {
	SceneGraphNode newNode(node.type());
	copy(node, newNode);
	if (newNode.type() == SceneGraphNodeType::Model) {
		newNode.setVolume(new voxel::RawVolume(node.volume()));
	}
	const int nodeId = addToGraph(sceneGraph, core::move(newNode), parent);
	if (recursive) {
		for (const core::UUID &childUUID : node.children()) {
			const SceneGraphNode *child = sceneGraph.findNodeByUUID(childUUID);
			if (child == nullptr) {
				continue;
			}
			copyNodeToSceneGraph(sceneGraph, *child, nodeId, recursive);
		}
	}
	return nodeId;
}

int moveNodeToSceneGraph(SceneGraph &sceneGraph, SceneGraphNode &node, int parent, const core::Function<void(int)> &onNodeAdded) {
	core::UUID uuid = node.uuid();
	if (sceneGraph.findNodeByUUID(uuid) != nullptr) {
		Log::debug("UUID collision detected - generating new UUID for node '%s'", node.name().c_str());
		uuid = core::UUID::generate();
	}
	SceneGraphNode newNode(node.type(), uuid);
	copy(node, newNode);
	if (const IKConstraint *constraint = node.ikConstraint()) {
		newNode.setIkConstraint(*constraint);
	}
	if (newNode.type() == SceneGraphNodeType::Model) {
		core_assert(node.owns());
		newNode.setVolume(node.volume());
		node.releaseOwnership();
		node.setUnownedVolume(nullptr);
	}
	int newNodeId = addToGraph(sceneGraph, core::move(newNode), parent);
	if (onNodeAdded && newNodeId != InvalidNodeId) {
		onNodeAdded(newNodeId);
	}
	return newNodeId;
}

static int addSceneGraphNode_r(SceneGraph &target, const SceneGraph &source, SceneGraphNode &sourceNode, int parent,
							   UUIDRemap &uuidMap, int &nodesAdded) {
	const core::UUID sourceUUID = sourceNode.uuid();
	const int newNodeId = moveNodeToSceneGraph(target, sourceNode, parent);
	if (newNodeId == InvalidNodeId) {
		Log::error("Failed to add node to the scene graph");
		return InvalidNodeId;
	}
	uuidMap.put(sourceUUID, target.node(newNodeId).uuid());

	nodesAdded += sourceNode.type() == SceneGraphNodeType::Model ? 1 : 0;
	for (const core::UUID &childUUID : sourceNode.children()) {
		SceneGraphNode *sourceChildNode = const_cast<SceneGraphNode *>(source.findNodeByUUID(childUUID));
		if (sourceChildNode == nullptr) {
			continue;
		}
		addSceneGraphNode_r(target, source, *sourceChildNode, newNodeId, uuidMap, nodesAdded);
	}

	return newNodeId;
}

static void remapParticleSprites(SceneGraph &scene, const UUIDRemap &uuidMap) {
	for (const auto *entry : uuidMap) {
		SceneGraphNode *node = scene.findNodeByUUID(entry->value);
		if (!node || !node->isParticleEmitterNode()) {
			continue;
		}
		auto &emitter = toParticleEmitterNode(*node);
		const core::UUID sprite = emitter.spriteUUID();
		core::UUID mapped;
		if (sprite.isValid() && uuidMap.get(sprite, mapped)) {
			emitter.setSpriteUUID(mapped);
		}
	}
}

static void remapIKEffectors(SceneGraph &scene, const UUIDRemap &uuidMap) {
	for (const auto *entry : uuidMap) {
		SceneGraphNode *node = scene.findNodeByUUID(entry->value);
		if (node == nullptr || !node->hasIKConstraint()) {
			continue;
		}
		IKConstraint *constraint = node->ikConstraint();
		core::UUID mapped;
		if (constraint->poleUUID.isValid() && uuidMap.get(constraint->poleUUID, mapped)) {
			constraint->poleUUID = mapped;
		}
		if (constraint->hasEffector() && uuidMap.get(constraint->effectorUUID, mapped)) {
			constraint->effectorUUID = mapped;
		}
	}
}

static void remapModelReferences(SceneGraph &target, const UUIDRemap &uuidMap) {
	core::DynamicArray<int> refNodeIds;
	for (const auto &entry : target.nodes()) {
		if (entry->second.isReferenceNode()) {
			refNodeIds.push_back(entry->second.id());
		}
	}
	for (int refNodeId : refNodeIds) {
		if (!target.hasNode(refNodeId)) {
			continue;
		}
		SceneGraphNode &node = target.node(refNodeId);
		const core::UUID &oldRefUUID = node.referenceUUID();
		if (!oldRefUUID.isValid()) {
			Log::error("ModelReference node %i ('%s') has no reference UUID", node.id(), node.name().c_str());
			node.clearReference();
			continue;
		}
		if (const SceneGraphNode *direct = target.findNodeByUUID(oldRefUUID)) {
			if (direct->isModelNode()) {
				node.setReference(*direct);
				continue;
			}
		}
		core::UUID newRefUUID;
		if (!uuidMap.get(oldRefUUID, newRefUUID)) {
			Log::error("Failed to remap ModelReference node %i ('%s'): UUID %s is not in the imported uuid map",
					   node.id(), node.name().c_str(), oldRefUUID.str().c_str());
			node.clearReference();
			continue;
		}
		SceneGraphNode *mapped = target.findNodeByUUID(newRefUUID);
		if (mapped == nullptr || !node.setReference(*mapped)) {
			Log::error("Failed to remap ModelReference node %i ('%s'): remapped UUID %s is not a Model", node.id(),
					   node.name().c_str(), newRefUUID.str().c_str());
			node.clearReference();
		}
	}
}

int addSceneGraphNodes(SceneGraph &target, SceneGraph &source, int parent, const core::Function<void(int)> &onSubtreeAdded) {
	const SceneGraphNode &sourceRoot = source.root();
	int nodesAdded = 0;
	target.node(parent).addProperties(sourceRoot.properties());

	for (const core::String &animation : source.animations()) {
		target.addAnimation(animation);
	}

	core::Buffer<int> addedRoots;
	UUIDRemap uuidMap;
	for (const core::UUID &childUUID : sourceRoot.children()) {
		SceneGraphNode *sourceNode = source.findNodeByUUID(childUUID);
		if (sourceNode == nullptr) {
			continue;
		}
		const int id = addSceneGraphNode_r(target, source, *sourceNode, parent, uuidMap, nodesAdded);
		if (id != InvalidNodeId) {
			addedRoots.push_back(id);
		}
	}
	// moveNodeToSceneGraph copies reference UUIDs as-is; remap them if model UUIDs changed
	remapModelReferences(target, uuidMap);
	remapParticleSprites(target, uuidMap);
	remapIKEffectors(target, uuidMap);
	if (onSubtreeAdded) {
		for (int id : addedRoots) {
			onSubtreeAdded(id);
		}
	}
	return nodesAdded;
}

/**
 * @return the main node id that was added
 */
static int copySceneGraphNode_r(SceneGraph &target, const SceneGraph &source, const SceneGraphNode &sourceNode, int parent,
								core::DynamicMap<int, int> &nodeMap, UUIDRemap &uuidMap, bool copyVolumes) {
	SceneGraphNode newNode(sourceNode.type());
	copy(sourceNode, newNode);
	if (const IKConstraint *constraint = sourceNode.ikConstraint()) {
		newNode.setIkConstraint(*constraint);
	}
	if (newNode.type() == SceneGraphNodeType::Model) {
		if (copyVolumes) {
			newNode.setVolume(new voxel::RawVolume(sourceNode.volume()));
		} else {
			newNode.setUnownedVolume(sourceNode.volume());
		}
	}
	const int newNodeId = addToGraph(target, core::move(newNode), parent);
	if (newNodeId == InvalidNodeId) {
		Log::error("Failed to add node to the scene graph");
		return InvalidNodeId;
	}
	nodeMap.put(sourceNode.id(), newNodeId);
	uuidMap.put(sourceNode.uuid(), target.node(newNodeId).uuid());

	for (const core::UUID &childUUID : sourceNode.children()) {
		const SceneGraphNode *sourceChildNode = source.findNodeByUUID(childUUID);
		if (sourceChildNode == nullptr) {
			continue;
		}
		copySceneGraphNode_r(target, source, *sourceChildNode, newNodeId, nodeMap, uuidMap, copyVolumes);
	}

	return newNodeId;
}

core::Buffer<int> copySceneGraph(SceneGraph &target, const SceneGraph &source, int parent, bool copyVolumes) {
	const SceneGraphNode &sourceRoot = source.root();
	core::Buffer<int> nodesAdded;
	core::DynamicMap<int, int> nodeMap;
	UUIDRemap uuidMap;

	for (const core::String &animation : source.animations()) {
		target.addAnimation(animation);
	}

	target.node(parent).addProperties(sourceRoot.properties());
	for (const core::UUID &childUUID : sourceRoot.children()) {
		const SceneGraphNode *sourceNode = source.findNodeByUUID(childUUID);
		if (sourceNode == nullptr) {
			continue;
		}
		nodesAdded.push_back(copySceneGraphNode_r(target, source, *sourceNode, parent, nodeMap, uuidMap, copyVolumes));
	}

	remapModelReferences(target, uuidMap);
	remapParticleSprites(target, uuidMap);
	remapIKEffectors(target, uuidMap);

	return nodesAdded;
}

static int copySceneGraphNodeResolveRef_r(SceneGraph &target, const SceneGraph &source,
										  const SceneGraphNode &sourceNode, int parent, bool copyVolumes, UUIDRemap &uuidMap) {
	SceneGraphNodeType type = sourceNode.type();
	if (type == SceneGraphNodeType::ModelReference) {
		type = SceneGraphNodeType::Model;
	}
	SceneGraphNode newNode(type);
	copy(sourceNode, newNode);
	if (const IKConstraint *constraint = sourceNode.ikConstraint()) {
		newNode.setIkConstraint(*constraint);
	}
	if (sourceNode.isReferenceNode()) {
		newNode.setPalette(source.resolvePalette(sourceNode));
	}
	if (type == SceneGraphNodeType::Model) {
		const voxel::RawVolume *srcVol = source.resolveVolume(sourceNode);
		if (srcVol) {
			if (copyVolumes) {
				newNode.setVolume(new voxel::RawVolume(*srcVol));
			} else {
				newNode.setUnownedVolume(srcVol);
			}
		}
	}
	const int newNodeId = addToGraph(target, core::move(newNode), parent);
	if (newNodeId == InvalidNodeId) {
		Log::error("Failed to add node to the scene graph");
		return InvalidNodeId;
	}
	uuidMap.put(sourceNode.uuid(), target.node(newNodeId).uuid());

	for (const core::UUID &childUUID : sourceNode.children()) {
		const SceneGraphNode *sourceChildNode = source.findNodeByUUID(childUUID);
		if (sourceChildNode == nullptr) {
			continue;
		}
		copySceneGraphNodeResolveRef_r(target, source, *sourceChildNode, newNodeId, copyVolumes, uuidMap);
	}

	return newNodeId;
}

void copySceneGraphResolveReferences(SceneGraph &target, const SceneGraph &source, int parent, bool copyVolumes) {
	const SceneGraphNode &sourceRoot = source.root();
	UUIDRemap uuidMap;

	for (const core::String &animation : source.animations()) {
		target.addAnimation(animation);
	}

	target.node(parent).addProperties(sourceRoot.properties());
	for (const core::UUID &childUUID : sourceRoot.children()) {
		const SceneGraphNode *sourceNode = source.findNodeByUUID(childUUID);
		if (sourceNode == nullptr) {
			continue;
		}
		copySceneGraphNodeResolveRef_r(target, source, *sourceNode, parent, copyVolumes, uuidMap);
	}
	remapParticleSprites(target, uuidMap);
	remapIKEffectors(target, uuidMap);
}

static void splitVolumes_r(const SceneGraph &src, SceneGraph &dest, int srcNodeId, int destParentId,
						   core::DynamicMap<int, core::Buffer<int>> &splitMap,
						   bool crop, bool createEmpty, bool skipHidden, const math::Vec3i &maxSize) {
	if (!src.hasNode(srcNodeId)) {
		return;
	}
	const SceneGraphNode &node = src.node(srcNodeId);
	if (skipHidden && !node.visible()) {
		return;
	}

	if (node.type() == SceneGraphNodeType::Model) {
		const voxel::Region &region = node.region();
		if (!region.isValid()) {
			Log::warn("invalid region for node %i", node.id());
			return;
		}

		if (math::all(math::lessThanEqual(region.getDimensionsInVoxels(), maxSize))) {
			SceneGraphNode newNode(SceneGraphNodeType::Model);
			copyNode(node, newNode, true);
			int newNodeId = addToGraph(dest, core::move(newNode), destParentId);
			if (newNodeId != InvalidNodeId) {
				auto iter = splitMap.find(node.id());
				if (iter == splitMap.end()) {
					core::Buffer<int> vec;
					vec.push_back(newNodeId);
					splitMap.put(node.id(), core::move(vec));
				} else {
					iter->value.push_back(newNodeId);
				}
				for (const core::UUID &childUUID : node.children()) {
					const SceneGraphNode *child = src.findNodeByUUID(childUUID);
					if (child == nullptr) {
						continue;
					}
					splitVolumes_r(src, dest, child->id(), newNodeId, splitMap, crop, createEmpty, skipHidden, maxSize);
				}
			}
		} else {
			Log::debug("Split needed for node '%s'", node.name().c_str());
			core::Buffer<voxel::RawVolume *> rawVolumes = voxelutil::splitVolume(node.volume(), maxSize, createEmpty);
			Log::debug("Created %i volumes", (int)rawVolumes.size());
			int firstPartId = InvalidNodeId;
			for (voxel::RawVolume *v : rawVolumes) {
				if (v == nullptr) {
					continue;
				}
				SceneGraphNode newNode(SceneGraphNodeType::Model);
				if (crop) {
					if (voxel::RawVolume *cv = voxelutil::cropVolume(v)) {
						delete v;
						v = cv;
					}
				}
				copyNode(node, newNode, false);
				newNode.setVolume(v);
				int newNodeId = addToGraph(dest, core::move(newNode), destParentId);
				if (newNodeId != InvalidNodeId) {
					auto iter = splitMap.find(node.id());
					if (iter == splitMap.end()) {
						core::Buffer<int> vec;
						vec.push_back(newNodeId);
						splitMap.put(node.id(), core::move(vec));
					} else {
						iter->value.push_back(newNodeId);
					}
					if (firstPartId == InvalidNodeId) {
						firstPartId = newNodeId;
					}
				}
			}
			if (firstPartId != InvalidNodeId) {
				for (const core::UUID &childUUID : node.children()) {
					const SceneGraphNode *child = src.findNodeByUUID(childUUID);
					if (child == nullptr) {
						continue;
					}
					splitVolumes_r(src, dest, child->id(), firstPartId, splitMap, crop, createEmpty, skipHidden, maxSize);
				}
			}
		}
	} else {
		SceneGraphNode newNode(node.type());
		copy(node, newNode, true);
		int newNodeId = addToGraph(dest, core::move(newNode), destParentId);
		if (newNodeId != InvalidNodeId) {
			auto iter = splitMap.find(node.id());
			if (iter == splitMap.end()) {
				core::Buffer<int> vec;
				vec.push_back(newNodeId);
				splitMap.put(node.id(), core::move(vec));
			} else {
				iter->value.push_back(newNodeId);
			}
			for (const core::UUID &childUUID : node.children()) {
				const SceneGraphNode *child = src.findNodeByUUID(childUUID);
				if (child == nullptr) {
					continue;
				}
				splitVolumes_r(src, dest, child->id(), newNodeId, splitMap, crop, createEmpty, skipHidden, maxSize);
			}
		}
	}
}

bool splitVolumes(const scenegraph::SceneGraph &srcSceneGraph, scenegraph::SceneGraph &destSceneGraph, bool crop,
				  bool createEmpty, bool skipHidden, const math::Vec3i &maxSize) {
	core_assert(&srcSceneGraph != &destSceneGraph);
	destSceneGraph.reserve(srcSceneGraph.size());
	core::DynamicMap<int, core::Buffer<int>> splitMap;

	for (const core::UUID &childUUID : srcSceneGraph.root().children()) {
		const SceneGraphNode *child = srcSceneGraph.findNodeByUUID(childUUID);
		if (child == nullptr) {
			continue;
		}
		splitVolumes_r(srcSceneGraph, destSceneGraph, child->id(), destSceneGraph.root().id(), splitMap, crop, createEmpty, skipHidden, maxSize);
	}

	// Fix references
	// We need to collect references first because we might add new nodes while iterating
	core::Buffer<int> referenceNodes;
	for (auto iter = destSceneGraph.begin(SceneGraphNodeType::ModelReference); iter != destSceneGraph.end(); ++iter) {
		referenceNodes.push_back((*iter).id());
	}

	for (int refNodeId : referenceNodes) {
		if (!destSceneGraph.hasNode(refNodeId)) {
			continue;
		}
		SceneGraphNode &refNode = destSceneGraph.node(refNodeId);
		const SceneGraphNode *srcTarget = srcSceneGraph.findNodeByUUID(refNode.referenceUUID());
		if (srcTarget == nullptr) {
			continue;
		}
		const int oldTargetId = srcTarget->id();
		auto mapIter = splitMap.find(oldTargetId);
		if (mapIter != splitMap.end()) {
			const core::Buffer<int> &newTargets = mapIter->value;
			if (!newTargets.empty()) {
				if (!refNode.setReference(destSceneGraph.node(newTargets[0]))) {
					Log::error("Failed to retarget ModelReference %i after split", refNodeId);
					continue;
				}
				for (size_t i = 1; i < newTargets.size(); ++i) {
					SceneGraphNode newRefNode(SceneGraphNodeType::ModelReference);
					copy(refNode, newRefNode, true);
					if (!newRefNode.setReference(destSceneGraph.node(newTargets[i]))) {
						Log::error("Failed to create split ModelReference for target %i", newTargets[i]);
						continue;
					}
					addToGraph(destSceneGraph, core::move(newRefNode), destSceneGraph.parentId(refNode));
				}
			}
		}
	}

	return !destSceneGraph.empty();
}

static math::Vec3f interpolateVec3(InterpolationType interpolationType, double current, double start, double end,
								const math::Vec3f &p0, const math::Vec3f &p1, const math::Vec3f &p2, const math::Vec3f &p3) {
	return math::Vec3f((float)interpolate(interpolationType, current, start, end, p0.x, p1.x, p2.x, p3.x),
					 (float)interpolate(interpolationType, current, start, end, p0.y, p1.y, p2.y, p3.y),
					 (float)interpolate(interpolationType, current, start, end, p0.z, p1.z, p2.z, p3.z));
}

SceneGraphTransform sampleLocalTransform(const SceneGraphKeyFrames &keys, FrameIndex frame, bool *step) {
	core_assert(!keys.empty());
	size_t next = 0, end = keys.size();
	while (next < end) {
		const size_t middle = next + (end - next) / 2;
		if (keys[middle].frameIdx <= frame)
			next = middle + 1;
		else
			end = middle;
	}
	const size_t prev = next == 0 ? 0 : next - 1;
	const auto &a = keys[prev];
	if (step)
		*step = a.interpolation == InterpolationType::Instant;
	if (next == 0 || next == keys.size())
		return a.transform();
	const auto &b = keys[next];
	const auto &p0 = prev > 0 ? keys[prev - 1] : a;
	const auto &p3 = next + 1 < keys.size() ? keys[next + 1] : b;
	const double current = (double)frame;
	const double start = (double)a.frameIdx;
	const double endTime = (double)b.frameIdx;
	const double time = interpolate(a.interpolation, current, start, endTime);
	const float t = math::clamp((float)((time - start) / (endTime - start)), 0.0f, 1.0f);
	SceneGraphTransform result;
	result.setLocalTranslation(interpolateVec3(a.interpolation, current, start, endTime,
											   p0.transform().localTranslation(), a.transform().localTranslation(),
											   b.transform().localTranslation(), p3.transform().localTranslation()));
	result.setLocalScale(interpolateVec3(a.interpolation, current, start, endTime, p0.transform().localScale(),
										 a.transform().localScale(), b.transform().localScale(),
										 p3.transform().localScale()));
	math::Quatf orientation = b.transform().localOrientation();
	const math::Quatf startOrient = a.transform().localOrientation();
	if (a.longRotation) {
		// Opposite hemispheres select the long arc. slerp would undo this sign choice.
		if (math::dot(startOrient, orientation) > 0.0f) {
			orientation = -orientation;
		}
		const float dot = math::clamp(math::dot(startOrient, orientation), -1.0f, 1.0f);
		const math::Quatf tangent = orientation - startOrient * dot;
		const float length = math::length(tangent);
		if (length > 0.000001f) {
			const float angle = math::acos(dot) * t;
			orientation = startOrient * math::cos(angle) + tangent * (math::sin(angle) / length);
		} else {
			// Identical orientations cannot specify the axis of a full turn.
			orientation = math::slerp(startOrient, b.transform().localOrientation(), t);
		}
	} else {
		orientation = math::slerp(startOrient, orientation, t);
	}
	result.setLocalOrientation(math::normalize(orientation));
	return result;
}

double interpolate(InterpolationType interpolationType, double current, double start, double end, double p0, double p1,
				   double p2, double p3) {
	if (math::abs(start - end) < math::epsilond) {
		return p1;
	}
	if (interpolationType == InterpolationType::CatmullRom) {
		const double t = (current - start) / (end - start);
		return util::easing::catmullRom(p0, p1, p2, p3, t);
	}

	double t = 0.0;
	switch (interpolationType) {
	case InterpolationType::Instant:
		t = util::easing::full(current, start, end);
		break;
	case InterpolationType::Linear:
		t = util::easing::linear(current, start, end);
		break;
	case InterpolationType::QuadEaseIn:
		t = util::easing::quadIn(current, start, end);
		break;
	case InterpolationType::QuadEaseOut:
		t = util::easing::quadOut(current, start, end);
		break;
	case InterpolationType::QuadEaseInOut:
		t = util::easing::quadInOut(current, start, end);
		break;
	case InterpolationType::CubicEaseIn:
		t = util::easing::cubicIn(current, start, end);
		break;
	case InterpolationType::CubicEaseOut:
		t = util::easing::cubicOut(current, start, end);
		break;
	case InterpolationType::CubicEaseInOut:
		t = util::easing::cubicInOut(current, start, end);
		break;
	case InterpolationType::CubicBezier:
		t = util::easing::cubicBezier(current, start, end, 0.1, 1.0);
		break;
	case InterpolationType::CatmullRom:
	case InterpolationType::Max:
		break;
	}
	return p1 + (p2 - p1) * t;
}

double interpolate(InterpolationType interpolationType, double current, double start, double end) {
	return interpolate(interpolationType, current, start, end, start, start, end, end);
}

void offsetNodeWorldTransforms(SceneGraphNode &node, const math::Vec3f &delta) {
	const math::Mat4f offset = math::translate(math::Mat4f(1.0f), delta);
	SceneGraphKeyFramesMap &keyFramesMap = node.allKeyFrames();
	for (const auto &entry : keyFramesMap) {
		for (SceneGraphKeyFrame &keyFrame : entry->value) {
			SceneGraphTransform &transform = keyFrame.transform();
			transform.setWorldMatrix(offset * transform.worldMatrix());
		}
	}
}

} // namespace voxel
