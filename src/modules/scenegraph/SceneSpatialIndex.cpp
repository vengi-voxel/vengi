/**
 * @file
 */

#include "SceneSpatialIndex.h"
#include "SceneGraph.h"
#include "SceneUtil.h"
#include "voxel/RawVolume.h"

namespace scenegraph {

bool SceneSpatialIndex::bounds(const SceneGraph &graph, const SceneGraphNode &node, math::AABB<float> &box) const {
	if (!node.isGroupNode() && !node.isAnyModelNode()) {
		return false;
	}
	math::AABB<float> custom;
	if (node.isGroupNode()) {
		if (!node.physicsColliderBounds(custom)) {
			return false;
		}
		box = worldBounds(custom, graph.transformForFrame(node, _frame).worldMatrix());
	} else {
		const voxel::RawVolume *volume = graph.resolveVolume(node);
		if (!volume || !volume->valid()) {
			return false;
		}
		const math::Mat4f matrix = graph.worldMatrix(node, _frame);
		box = worldBounds(toAABB(volume->region()), matrix);
		// The camera can collide with a custom box while raycasts still hit the voxels.
		if (node.physicsColliderBounds(custom)) {
			box.accumulate(worldBounds(custom, matrix));
		}
	}
	return box.isValid();
}

void SceneSpatialIndex::rebuild(const SceneGraph &graph) {
	core_trace_scoped(RebuildSceneOctree);
	_pending.clear();
	_entries.clear();
	math::AABB<float> region;
	for (const auto *item : graph.nodes()) {
		const SceneGraphNode &node = item->value;
		node._spatialIndex = this;
		math::AABB<float> box;
		if (!bounds(graph, node, box)) {
			continue;
		}
		if (_entries.empty()) {
			region = box;
		} else {
			region.accumulate(box);
		}
		_entries.emplace(node.id(), Entry{&node, box, false, {}, {}});
	}
	_tree = nullptr;
	if (!_entries.empty()) {
		// Leave room for moving objects and avoid splitting flat scenes at ground level.
		const math::Vec3f size = region.getWidth();
		const float span = core_max(1.0f, core_max(size.x, core_max(size.y, size.z)));
		const math::Vec3f lower = region.mins() - span * 0.125f;
		_tree = new Tree({lower, lower + span * 1.25f}, 6);
		for (auto *item : _entries) {
			_tree->insert(&item->value);
		}
	}
	markClean();
}

void SceneSpatialIndex::invalidate(const SceneGraph &graph, int nodeId) {
	if (dirty()) {
		return;
	}
	if (nodeId == InvalidNodeId || !graph.hasNode(nodeId)) {
		markDirty();
		return;
	}
	const auto queue = [&](const SceneGraphNode &node) {
		const auto i = _entries.find(node.id());
		if (i != _entries.end() && !i->value.pending) {
			i->value.pending = true;
			_pending.push_back(&i->value);
		}
	};
	queue(graph.node(nodeId));
	graph.visitChildren(nodeId, true, queue);
}

void SceneSpatialIndex::collect(const SceneGraph &graph, FrameIndex frame, const math::AABB<float> &area) {
	core_trace_scoped(QuerySceneOctree);
	_matches.clear();
	if (dirty() || frame != _frame) {
		_frame = frame;
		rebuild(graph);
	} else {
		for (Entry *entry : _pending) {
			entry->pending = false;
			math::AABB<float> box;
			if (!bounds(graph, *entry->node, box) || !_tree->remove(entry)) {
				markDirty();
				break;
			}
			entry->bounds = box;
			entry->collision.volume = nullptr;
			if (!_tree->insert(entry)) {
				markDirty();
				break;
			}
		}
		_pending.clear();
		if (dirty()) {
			rebuild(graph);
		}
	}
	if (_tree) {
		_tree->query(area, _matches);
	}
}

void SceneSpatialIndex::query(const SceneGraph &graph, core::Buffer<const SceneGraphNode *> &out, FrameIndex frame,
							  const math::AABB<float> &area) {
	collect(graph, frame, area);
	out.clear();
	out.reserve(_matches.size());
	for (const Entry *entry : _matches) {
		out.push_back(entry->node);
	}
}

void SceneSpatialIndex::collisions(const SceneGraph &graph, CollisionNodes &out, FrameIndex frame,
								   const math::AABB<float> &area) {
	collect(graph, frame, area);
	out.clear();
	out.reserve(_matches.size());
	for (Entry *entry : _matches) {
		const SceneGraphNode &node = *entry->node;
		if (!node.visible() || node.physicsBodyType() == PhysicsBodyType::Trigger ||
			(node.isGroupNode() && node.physicsBodyType() != PhysicsBodyType::Static)) {
			continue;
		}
		if (!entry->collision.volume) {
			const voxel::RawVolume *volume = node.isGroupNode() ? nullptr : graph.resolveVolume(node);
			math::Mat4f matrix = node.isGroupNode() ? graph.transformForFrame(node, frame).worldMatrix()
													: graph.worldMatrix(node, frame);
			const voxel::RawVolume *collider =
				node.physicsBodyType() == PhysicsBodyType::Static ? colliderVolume(node, volume, matrix) : volume;
			math::Mat4f inverse;
			if (!collider || !inverseCollisionTransform(matrix, inverse)) {
				continue;
			}
			math::Vec3f mins, maxs;
			(collider == volume ? volume->region() : voxel::Region(0, 1)).transformArvo(matrix, mins, maxs);
			entry->collisionBounds = {mins, maxs};
			entry->collision = CollisionNode(collider, inverse);
		}
		if (math::intersects(entry->collisionBounds, area)) {
			out.push_back(entry->collision);
		}
	}
}

} // namespace scenegraph
