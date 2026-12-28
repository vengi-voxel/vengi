/**
 * @file
 */
#pragma once

#include "Physics.h"
#include "SceneGraphAnimation.h"
#include "core/NonCopyable.h"
#include "core/collection/DynamicMap.h"
#include "core/collection/DynamicSet.h"
#include "math/Mat4f.h"

namespace scenegraph {

class SceneGraph;
class SceneGraphNode;

struct PhysicsTriggerEvent {
	int triggerId;
	int bodyId;
	bool entered;
};

using PhysicsTriggerPairs = core::DynamicSet<uint64_t, 251>;

/** Physics state used by both the runtime and scene transform queries. */
class ScenePhysics : public core::NonCopyable {
private:
	SceneGraph &_graph;
	bool _simulationEnabled = false;
	uint64_t _simulationRevision = 0;
	uint64_t _simulationTransformRevision = 0;
	core::DynamicMap<int, KinematicBody, 251> _simulationBodies;
	struct StaticPhysicsTransform {
		math::Mat4f modelToWorld;
		math::Mat4f worldToModel;
		uint64_t revision;
	};
	core::DynamicMap<int, StaticPhysicsTransform> _staticPhysicsTransforms;
	PhysicsTriggerPairs _triggerPairs;
	core::DynamicArray<PhysicsTriggerEvent> _triggerEvents;

public:
	explicit ScenePhysics(SceneGraph &graph) : _graph(graph) {}
	void setEnabled(bool enabled);
	bool enabled() const { return _simulationEnabled; }
	uint64_t revision() const { return _simulationRevision; }
	uint64_t transformRevision() const { return _simulationTransformRevision; }
	bool hasBodies() const { return !_simulationBodies.empty(); }
	void removeNode(int nodeId) { _staticPhysicsTransforms.remove(nodeId); }
	void reset();
	/**
	 * @brief Split a static voxel model after damage. Face-connected components touching the bottom layer stay fixed.
	 * Returns the IDs of new kinematic children in pieces. Call syncBodies before stepping the simulation.
	 * Returns false without moving voxels for invalid or shared models or if the input plus cropped volumes exceed limits.
	 */
	bool detachUnsupported(int nodeId, core::DynamicArray<int> &pieces, size_t maxPieces = 64,
						   int64_t maxVoxels = 1024 * 1024);
	void syncBodies(FrameIndex frame);
	bool step(FrameIndex frame, double dt);
	const KinematicBody *body(int nodeId) const;
	const core::DynamicArray<PhysicsTriggerEvent> &triggerEvents() const { return _triggerEvents; }
	bool applyImpulse(int nodeId, const math::Vec3f &impulse);
	bool resetBody(int nodeId, const math::Vec3f &worldOrigin, const math::Quatf *orientation = nullptr,
				   const math::Vec3f &velocity = math::Vec3f(0.0f), const math::Vec3f &angularVelocity = math::Vec3f(0.0f));
	/** @brief Get the simulated pose or fit a preview to the model at this frame. */
	bool bodyForFrame(const SceneGraphNode &node, FrameIndex frame, KinematicBody &result,
					  size_t *remainingWork = nullptr) const;
	bool traceImpulse(int nodeId, FrameIndex frame, const math::Vec3f &impulse, int steps,
					  core::DynamicArray<math::Vec3f> &points, size_t &remainingWork) const;
};

} // namespace scenegraph
