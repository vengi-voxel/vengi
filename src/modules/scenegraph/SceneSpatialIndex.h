/**
 * @file
 */

#pragma once

#include "core/DirtyState.h"
#include "core/ScopedPtr.h"
#include "core/collection/Buffer.h"
#include "core/collection/DynamicMap.h"
#include "math/Octree.h"
#include "scenegraph/CollisionNode.h"
#include "scenegraph/SceneGraphKeyFrame.h"

namespace scenegraph {

class SceneGraph;
class SceneGraphNode;

class SceneSpatialIndex : public core::DirtyState {
private:
	struct Entry {
		const SceneGraphNode *node;
		math::AABB<float> bounds;
		bool pending = false;
		CollisionNode collision;
		math::AABB<float> collisionBounds;
		const math::AABB<float> &aabb() const {
			return bounds;
		}
	};
	using Tree = math::Octree<Entry *, float>;
	core::DynamicMap<int, Entry> _entries;
	core::ScopedPtr<Tree> _tree;
	core::Buffer<Entry *> _pending;
	Tree::Contents _matches;
	FrameIndex _frame = InvalidFrame;

	bool bounds(const SceneGraph &graph, const SceneGraphNode &node, math::AABB<float> &box) const;
	void rebuild(const SceneGraph &graph);
	void collect(const SceneGraph &graph, FrameIndex frame, const math::AABB<float> &area);

public:
	void invalidate(const SceneGraph &graph, int nodeId);
	void collisions(const SceneGraph &graph, CollisionNodes &out, FrameIndex frame, const math::AABB<float> &area);
	void query(const SceneGraph &graph, core::Buffer<const SceneGraphNode *> &out, FrameIndex frame,
			   const math::AABB<float> &area);
};

} // namespace scenegraph
