/**
 * @file
 */

#include "SceneRenderer.h"
#include "core/TraceScoped.h"
#include "app/App.h"
#include "app/I18N.h"
#include "color/ColorUtil.h"
#include "core/Log.h"
#include "core/concurrent/Thread.h"
#include "core/collection/DynamicSet.h"
#include "scenegraph/FrameTransform.h"
#include "scenegraph/SceneGraphNode.h"
#include "scenegraph/SceneGraphNodeData.h"
#include "scenegraph/SceneGraphNodeLight.h"
#include "scenegraph/SceneGraphNodeParticleEmitter.h"
#include "scenegraph/SceneUtil.h"
#include "ui/Style.h"
#include "voxedit-util/AddNodePreview.h"
#include "video/ScopedState.h"
#include "voxedit-util/Config.h"
#include "voxedit-util/ShadingMode.h"
#include "voxel/RawVolume.h"
#include "voxelrender/RawVolumeRenderer.h"
#include "voxelrender/SceneGraphRenderer.h"
#include "math/Mat4f.h"
#include "math/Mat4Ops.h"
#include "math/QuatOps.h"
#include "math/Vec3i.h"
#include "math/Vec3f.h"

namespace voxedit {

SceneRenderer::SceneRenderer(const core::TimeProviderPtr &timeProvider)
	: _meshState(core::make_shared<voxel::MeshState>()), _sceneGraphRenderer(timeProvider) {
}

void SceneRenderer::construct() {
	_sceneGraphRenderer.construct();
	_meshState->construct();
}

bool SceneRenderer::init() {
	_showAABB = core::getVar(cfg::VoxEditShowaabb);
	_showColliders = core::getVar(cfg::VoxEditShowColliders);
	_showBones = core::getVar(cfg::VoxEditShowBones);
	_renderShadow = core::getVar(cfg::VoxEditRendershadow);
	const core::VarDef voxEditShadingMode(cfg::VoxEditShadingMode, 1, 0, LegacyShadowsAndLightsMode, N_("Shading mode"),
										  N_("Shading mode: 0=Unlit, 1=Lit, 2=Shadows"));
	_shadingMode = core::Var::registerVar(voxEditShadingMode);
	if (_shadingMode->intVal() == LegacyShadowsAndLightsMode) {
		_shadingMode->setVal((int)ShadingMode::Shadows);
		_renderShadow->setVal(true);
	}
	_grayInactive = core::getVar(cfg::VoxEditGrayInactive);
	_hideInactive = core::getVar(cfg::VoxEditHideInactive);
	const core::VarDef voxEditDiffuseColor(cfg::VoxEditDiffuseColor, "0.7 0.7 0.7", N_("Default Sun color"),
										   N_("Color of the Sun created for new scenes, in r g b format"));
	core::Var::registerVar(voxEditDiffuseColor);
	const core::VarDef voxEditSunAngle(cfg::VoxEditSunAngle, "35.0 135.0 0.0", N_("Default Sun angle"),
									   N_("Elevation and azimuth of the Sun created for new scenes, in degrees"));
	core::Var::registerVar(voxEditSunAngle);

	if (!_meshState->init()) {
		Log::error("Failed to initialize the mesh state");
		return false;
	}
	if (!_sceneGraphRenderer.init(_meshState->hasNormals())) {
		Log::error("Failed to initialize the volume renderer");
		return false;
	}
	if (!_shapeRenderer.init()) {
		Log::error("Failed to initialize the shape renderer");
		return false;
	}
	_wireBoxes.init();
	_colliderBoxes.init();
	_shapeBuilder.clear();
	_shapeBuilder.setColor({1.0f, 0.83f, 0.28f, 1.0f});
	_shapeBuilder.wireLightBulb({0.6f, 0.64f, 0.69f, 1.0f});
	_indices.lightBulb = _shapeRenderer.create(_shapeBuilder);
	_shapeBuilder.clear();

	_shapeBuilder.setColor({0.4f, 0.78f, 1.0f, 1.0f});
	_shapeBuilder.obb(math::OBBF(math::Vec3f(-0.65f), math::Vec3f(0.65f)));
	_indices.dataMarker = _shapeRenderer.create(_shapeBuilder);
	_shapeBuilder.clear();
	_shapeBuilder.setColor({0.4f, 0.9f, 0.7f, 1.0f});
	_shapeBuilder.wireSpeaker();
	_indices.speaker = _shapeRenderer.create(_shapeBuilder);
	_shapeBuilder.clear();

	return _indices.lightBulb >= 0 && _indices.dataMarker >= 0 && _indices.speaker >= 0 && initLightGuides();
}

bool SceneRenderer::initLightGuides() {
	constexpr int segments = 32;
	_shapeBuilder.setColor({1.0f, 0.83f, 0.28f, 1.0f});
	for (int i = 0; i < segments; ++i) {
		const float a = math::twoPi * i / segments;
		const float b = math::twoPi * (i + 1) / segments;
		const float x0 = math::cos(a), y0 = math::sin(a);
		const float x1 = math::cos(b), y1 = math::sin(b);
		_shapeBuilder.line({x0, y0, 0}, {x1, y1, 0});
		_shapeBuilder.line({x0, 0, y0}, {x1, 0, y1});
		_shapeBuilder.line({0, x0, y0}, {0, x1, y1});
	}
	_indices.lightRange = _shapeRenderer.create(_shapeBuilder);
	_shapeBuilder.clear();

	for (int i = 0; i < segments; ++i) {
		const float a = math::twoPi * i / segments;
		const float b = math::twoPi * (i + 1) / segments;
		const math::Vec3f rim(math::cos(a), math::sin(a), -1.0f);
		_shapeBuilder.line(rim, {math::cos(b), math::sin(b), -1});
		if (i % (segments / 4) == 0) {
			_shapeBuilder.line({0, 0, 0}, rim);
		}
	}
	_indices.lightCone = _shapeRenderer.create(_shapeBuilder);
	_shapeBuilder.clear();

	constexpr math::Vec3f arrowOrigins[] = {{-1.25f, -0.65f, 0}, {0, 0.65f, 0}, {1.25f, -0.65f, 0}};
	for (const math::Vec3f &origin : arrowOrigins) {
		const math::Vec3f tip = origin + math::Vec3f(0, 0, -5);
		_shapeBuilder.line(origin, tip);
		_shapeBuilder.arrow(origin + math::Vec3f(-0.4f, 0, -4), tip, origin + math::Vec3f(0.4f, 0, -4));
		_shapeBuilder.arrow(origin + math::Vec3f(0, -0.4f, -4), tip, origin + math::Vec3f(0, 0.4f, -4));
	}
	_indices.lightArrows = _shapeRenderer.create(_shapeBuilder);
	_shapeBuilder.clear();
	return _indices.lightRange >= 0 && _indices.lightCone >= 0 && _indices.lightArrows >= 0;
}

const voxel::Region &SceneRenderer::sliceRegion() const {
	return _sceneGraphRenderer.sliceRegion();
}

SceneRenderer::RendererStats SceneRenderer::rendererStats() const {
	checkMainThread();
	RendererStats stats;
	stats.pendingExtractions = _meshState->pendingExtractions();
	stats.pendingMeshes = _meshState->pendingMeshes();
	stats.culledVolumes = _sceneGraphRenderer.culledVolumeCount();
	stats.freeVolumeIndices = _sceneGraphRenderer.freeVolumeIndexCount();
	stats.nextVolumeIdx = _sceneGraphRenderer.nextVolumeIdx();
	stats.mappedNodes = _sceneGraphRenderer.mappedNodeCount();
	return stats;
}

void SceneRenderer::shutdown() {
	_particleRenderer.shutdown();
	_sceneGraphRenderer.shutdown();
	// don't free the volumes here, they belong to the scene graph
	(void)_meshState->shutdown();

	_wireBoxes.shutdown();
	_colliderBoxes.shutdown();
	_shapeRenderer.shutdown();
	_shapeBuilder.shutdown();

	_indices.sliceRegion = -1;
	_indices.aabb = -1;
	_indices.colliders = -1;
	_indices.bone = -1;
	_indices.addNodeFace = -1;
	_indices.addNodePreview = -1;
	_indices.particleEmitters = -1;
	_indices.lightBulb = -1;
	_indices.dataMarker = -1;
	_indices.speaker = -1;
	_indices.lightRange = -1;
	_indices.lightCone = -1;
	_indices.lightArrows = -1;
	_addNodePreview.reset();
}

/**
 * @brief Return the real model node, not the reference
 */
static const scenegraph::SceneGraphNode *sceneGraphModelNode(const scenegraph::SceneGraph &sceneGraph,
															const core::UUID &nodeUUID) {
	const scenegraph::SceneGraphNode *n = sceneGraph.findNodeByUUID(nodeUUID);
	if (n != nullptr) {
		if (n->hasReference()) {
			const scenegraph::SceneGraphNode *referencedNode = sceneGraph.findNodeByUUID(n->referenceUUID());
			if (referencedNode != nullptr) {
				n = referencedNode;
			}
		}
		return n;
	}
	return nullptr;
}

void SceneRenderer::updateColliderMesh(const scenegraph::SceneGraph &graph, scenegraph::FrameIndex frame) {
	const uint64_t revision = graph.physics().transformRevision();
	if (!_cache.collidersDirty && _cache.lastColliderFrame == frame && _cache.lastColliderRevision == revision) {
		return;
	}
	core_trace_scoped(UpdateColliderMesh);
	const bool instanced = _colliderBoxes.available();
	if (instanced) {
		_colliderBoxes.clear(graph.nodes().size());
	}
	const auto addBox = [&](const math::Vec3f &center, const math::Vec3f &half, const math::Mat3f &axes,
							const math::Vec4f &color) {
		if (instanced) {
			_colliderBoxes.add(center, half, axes, color);
		} else {
			_shapeBuilder.setColor(color);
			_shapeBuilder.setPosition(center);
			_shapeBuilder.setRotation(axes);
			_shapeBuilder.aabb(-half, half);
		}
	};
	_shapeBuilder.clear();
	for (const auto *entry : graph.nodes()) {
		const scenegraph::SceneGraphNode &node = entry->value;
		const scenegraph::PhysicsBodyType type = node.physicsBodyType();
		if (type == scenegraph::PhysicsBodyType::None) {
			continue;
		}
		if (type == scenegraph::PhysicsBodyType::Kinematic) {
			scenegraph::KinematicBody body;
			if (!graph.physics().bodyForFrame(node, frame, body)) {
				continue;
			}
			const math::Vec4f color(0.1f, 0.9f, 1.0f, 1.0f);
			const math::Mat3f axes = math::mat3_cast(body.rotation);
			if (body.rounded()) {
				_shapeBuilder.setColor(color);
				_shapeBuilder.setPosition(body.center());
				_shapeBuilder.setRotation(axes);
				_shapeBuilder.wireCapsule(body.roundedRadius(), math::length(body.capsuleAxis()));
			} else {
				addBox(body.center(), body.halfExtents, axes, color);
			}
			continue;
		}
		const bool trigger = type == scenegraph::PhysicsBodyType::Trigger;
		math::AABB<float> bounds;
		if (!node.physicsColliderBounds(bounds) || !node.collisionEnabled() ||
			(!trigger && (!graph.visibleForFrame(node, frame) || node.opacity() <= 0.0f)) ||
			(!node.isGroupNode() && (!node.isAnyModelNode() || !graph.resolveRegion(node).isValid()))) {
			continue;
		}
		const math::Mat4f matrix =
			node.isGroupNode() ? graph.transformForFrame(node, frame).worldMatrix() : graph.worldMatrix(node, frame);
		const math::Vec3f center(matrix * math::Vec4f(bounds.getCenter(), 1.0f));
		addBox(center, bounds.getWidth() * 0.5f, math::Mat3f(matrix),
			   trigger ? math::Vec4f(1.0f, 0.6f, 0.1f, 1.0f) : math::Vec4f(0.3f, 1.0f, 0.3f, 1.0f));
	}
	if (instanced && !_colliderBoxes.update()) {
		return;
	}
	if (!_shapeBuilder.getVertices().empty()) {
		_shapeRenderer.createOrUpdate(_indices.colliders, _shapeBuilder);
	} else if (_indices.colliders >= 0) {
		_shapeRenderer.deleteMesh(_indices.colliders);
		_indices.colliders = -1;
	}
	_cache.collidersDirty = false;
	_cache.lastColliderFrame = frame;
	_cache.lastColliderRevision = revision;
}

void SceneRenderer::doUpdateAABBMesh(bool sceneMode, const scenegraph::SceneGraph &sceneGraph,
									 scenegraph::FrameIndex frameIdx) {
	if (!sceneMode || (!_showAABB->boolVal() && !_addNodePreview.active)) {
		return;
	}
	const core::UUID &activeNodeUUID = sceneGraph.activeNodeUUID();
	if (!sceneGraph.hasNode(activeNodeUUID)) {
		return;
	}
	const scenegraph::SceneGraphNode &activeNode = sceneGraph.node(activeNodeUUID);
	const int activeNodeId = activeNode.id();
	const uint64_t simulationRevision = sceneGraph.physics().transformRevision();
	if (!_cache.aabbDirty && frameIdx == _cache.lastAABBFrame && activeNodeId == _cache.lastAABBActiveNode &&
		simulationRevision == _cache.lastAABBSimulationRevision) {
		return;
	}
	core_trace_scoped(UpdateAABBMesh);
	const bool instanced = _wireBoxes.available();
	if (instanced) {
		_wireBoxes.clear(sceneGraph.nodes().size() + 1);
	} else {
		_shapeBuilder.clear();
	}
	const auto addModelBox = [&](const scenegraph::SceneGraphNode &node, const voxel::Region &region,
								 const math::Vec4f &color) {
		const scenegraph::FrameTransform transform = sceneGraph.transformForFrame(node, frameIdx);
		if (instanced) {
			// Drawing only needs the forward transform, so avoid building an OBB and its inverse.
			const math::Vec3f dimensions = region.getDimensionsInVoxels();
			const math::Mat4f matrix = transform.calculateWorldMatrix(node.pivot(), dimensions);
			_wireBoxes.add(math::Vec3f(matrix * math::Vec4f(region.calcCenterf(), 1.0f)),
						   scenegraph::calculateExtents(dimensions), math::Mat3f(matrix), color);
		} else {
			_shapeBuilder.setColor(color);
			_shapeBuilder.obb(scenegraph::toOBB(true, region, node.pivot(), transform));
		}
	};
	const bool activeNodeLocked = activeNode.locked();
	const math::Vec4f &inactiveColor = style::color(style::ColorInactiveNode);
	int modelNodes = 0;
	for (auto entry : sceneGraph.nodes()) {
		const scenegraph::SceneGraphNode &node = entry->second;
		if (!node.isAnyModelNode()) {
			continue;
		}
		if (!node.visible()) {
			continue;
		}
		if (node.uuid() == activeNodeUUID) {
			continue;
		}
		math::Vec4f boxColor = inactiveColor;
		if (activeNodeLocked && node.locked()) {
			boxColor = style::color(style::ColorLockedNode);
		} else if (node.isReferenceNode()) {
			boxColor = style::color(style::ColorReferenceNode);
		}
		const voxel::Region &region = sceneGraph.resolveRegion(node);
		if (!region.isValid()) {
			Log::error("Skip AABB for node %s (%i) of type %i: invalid region", node.name().c_str(), node.id(),
					   (int)node.type());
			continue;
		}
		addModelBox(node, region, boxColor);
		++modelNodes;
	}

	if (activeNode.isAnyModelNode() && activeNode.visible()) {
		const voxel::RawVolume *v = sceneGraph.resolveVolume(activeNode);
		core_assert(v != nullptr);
		addModelBox(activeNode, v->region(), style::color(style::ColorActiveNode));
	}

	if (modelNodes > 1 && !activeNode.children().empty()) {
		const math::AABB<float> &aabb = sceneGraph.calculateGroupAABB(activeNode, frameIdx);
		if (aabb.isValid()) {
			const math::Vec4f &color = style::color(style::ColorGroupNode);
			if (instanced) {
				_wireBoxes.add(aabb.getCenter(), aabb.getWidth() * 0.5f, math::Mat3f::identity(), color);
			} else {
				_shapeBuilder.setColor(color);
				_shapeBuilder.obb(math::OBBF(aabb.mins(), aabb.maxs()));
			}
		}
	}

	if (instanced) {
		if (!_wireBoxes.update()) {
			return;
		}
	} else {
		_shapeRenderer.createOrUpdate(_indices.aabb, _shapeBuilder);
	}
	_cache.aabbDirty = false;
	_cache.lastAABBFrame = frameIdx;
	_cache.lastAABBActiveNode = activeNodeId;
	_cache.lastAABBSimulationRevision = simulationRevision;
}

void SceneRenderer::doUpdateBoneMesh(bool sceneMode, const scenegraph::SceneGraph &sceneGraph,
									 scenegraph::FrameIndex frameIdx) {
	if (!sceneMode) {
		return;
	}
	if (!_showBones->boolVal()) {
		return;
	}
	if (!_cache.boneDirty && frameIdx == _cache.lastBoneFrame) {
		return;
	}
	core_trace_scoped(UpdateBoneMesh);
	_shapeBuilder.clear();
	_shapeBuilder.setPrimitive(video::Primitive::Triangles);
	_shapeBuilder.setColor(style::color(style::ColorBone));

	const bool hideInactive = _hideInactive->boolVal();
	const core::UUID &activeNodeUUID = sceneGraph.activeNodeUUID();
	for (auto entry : sceneGraph.nodes()) {
		const scenegraph::SceneGraphNode &node = entry->second;
		if (!node.isAnyModelNode()) {
			continue;
		}
		if (!node.visible()) {
			continue;
		}
		const scenegraph::SceneGraphNode *pnode = sceneGraph.parentNode(node);
		if (pnode == nullptr || !pnode->isAnyModelNode()) {
			continue;
		}
		if (!pnode->visible()) {
			continue;
		}

		const bool isActiveNode = node.uuid() == activeNodeUUID;
		if (hideInactive && !isActiveNode) {
			continue;
		}

		const scenegraph::FrameTransform &transform = sceneGraph.transformForFrame(node, frameIdx);
		const scenegraph::FrameTransform &ptransform = sceneGraph.transformForFrame(*pnode, frameIdx);
		const math::Vec3f &ptranslation = ptransform.worldTranslation();
		const math::Vec3f &translation = transform.worldTranslation();

		_shapeBuilder.bone(ptranslation, translation);
	}

	_shapeRenderer.createOrUpdate(_indices.bone, _shapeBuilder);
	_cache.boneDirty = false;
	_cache.lastBoneFrame = frameIdx;
}

void SceneRenderer::doUpdateParticleEmitterMesh(bool sceneMode, const scenegraph::SceneGraph &sceneGraph,
												scenegraph::FrameIndex frameIdx) {
	if (!sceneMode) {
		return;
	}
	const int activeNodeId = sceneGraph.activeNode();
	if (!_cache.particleEmittersDirty && frameIdx == _cache.lastParticleEmittersFrame &&
		activeNodeId == _cache.lastParticleEmittersActiveNode) {
		return;
	}
	core_trace_scoped(UpdateParticleEmitterMesh);
	_shapeBuilder.clear();
	_shapeBuilder.setPrimitive(video::Primitive::Lines);

	const bool hideInactive = _hideInactive->boolVal();
	const core::UUID &activeNodeUUID = sceneGraph.activeNodeUUID();
	for (auto it = sceneGraph.begin(scenegraph::SceneGraphNodeType::ParticleEmitter); it != sceneGraph.end(); ++it) {
		const scenegraph::SceneGraphNode &node = *it;
		if (!node.visible()) {
			continue;
		}
		const bool isActive = node.uuid() == activeNodeUUID;
		if (hideInactive && !isActive) {
			continue;
		}
		_shapeBuilder.setColor(isActive ? style::color(style::ColorActiveNode)
										: style::color(style::ColorInactiveNode));
		const math::Mat4f matrix = sceneGraph.transformForFrame(node, frameIdx).worldMatrix();
		const math::Vec3f pos(matrix[3]);
		constexpr float Radius = 1.0f;
		const math::Vec3f px(pos.x + Radius, pos.y, pos.z);
		const math::Vec3f nx(pos.x - Radius, pos.y, pos.z);
		const math::Vec3f py(pos.x, pos.y + Radius, pos.z);
		const math::Vec3f ny(pos.x, pos.y - Radius, pos.z);
		const math::Vec3f pz(pos.x, pos.y, pos.z + Radius);
		const math::Vec3f nz(pos.x, pos.y, pos.z - Radius);
		_shapeBuilder.line(nx, px);
		_shapeBuilder.line(ny, py);
		_shapeBuilder.line(nz, pz);
		_shapeBuilder.line(py, px);
		_shapeBuilder.line(py, nx);
		_shapeBuilder.line(py, pz);
		_shapeBuilder.line(py, nz);
		_shapeBuilder.line(ny, px);
		_shapeBuilder.line(ny, nx);
		_shapeBuilder.line(ny, pz);
		_shapeBuilder.line(ny, nz);
		_shapeBuilder.line(px, pz);
		_shapeBuilder.line(pz, nx);
		_shapeBuilder.line(nx, nz);
		_shapeBuilder.line(nz, px);

		math::Vec3f dir(matrix * math::Vec4f(scenegraph::toParticleEmitterNode(node).direction(), 0.0f));
		const float dirLen = math::length(dir);
		dir = (math::isfinite(dirLen) && dirLen > 0.0001f) ? (dir / dirLen) : math::Vec3f(0.0f, 1.0f, 0.0f);
		const math::Vec3f refUp =
			math::abs(dir.y) > 0.99f ? math::Vec3f(1.0f, 0.0f, 0.0f) : math::Vec3f(0.0f, 1.0f, 0.0f);
		const math::Vec3f side = math::normalize(math::cross(dir, refUp));
		const math::Vec3f tip = pos + dir * 3.0f;
		_shapeBuilder.line(pos, tip);
		_shapeBuilder.line(tip, tip - dir * 0.6f + side * 0.4f);
		_shapeBuilder.line(tip, tip - dir * 0.6f - side * 0.4f);
	}

	if (_shapeBuilder.getVertices().empty()) {
		if (_indices.particleEmitters >= 0) {
			_shapeRenderer.deleteMesh(_indices.particleEmitters);
			_indices.particleEmitters = -1;
		}
	} else {
		_shapeRenderer.createOrUpdate(_indices.particleEmitters, _shapeBuilder);
	}
	_cache.particleEmittersDirty = false;
	_cache.lastParticleEmittersFrame = frameIdx;
	_cache.lastParticleEmittersActiveNode = activeNodeId;
}

const voxel::RawVolume *SceneRenderer::volumeForNode(const scenegraph::SceneGraphNode &node) {
	int idx = _sceneGraphRenderer.getVolumeIdx(node);
	const voxel::RawVolume *v = _meshState->volume(idx);
	if (v == nullptr) {
		v = node.volume();
	}
	return v;
}

bool SceneRenderer::isVisible(const core::UUID &uuid, bool hideEmpty) const {
	checkMainThread();
	return _sceneGraphRenderer.isVisible(_meshState, uuid, hideEmpty);
}

void SceneRenderer::checkMainThread() const {
	core_assert(app::App::getInstance()->isMainThread(core::getCurrentThreadId()));
}

void SceneRenderer::handleCommandBuffer() {
	core::DynamicArray<CommandEvent> cmds;
	{
		core::ScopedLock lock(_commandBufferMutex);
		cmds = core::move(_commandBuffer);
	}

	// The scene may already have freed a removed or replaced volume. Drop any
	// extraction requests for that volume that were queued before its removal.
	core::DynamicSet<core::UUID, 251, core::UUIDHash> removedNodes;
	for (size_t i = cmds.size(); i > 0; --i) {
		CommandEvent &cmd = cmds[i - 1];
		if (cmd.type == CommandType::RemoveNode) {
			removedNodes.insert(core::UUID(cmd.node.uuid[0], cmd.node.uuid[1]));
		} else if (cmd.type == CommandType::NodeRegion &&
				   removedNodes.has(core::UUID(cmd.nodeRegion.uuid[0], cmd.nodeRegion.uuid[1]))) {
			cmd.type = CommandType::MarkDirty;
		}
	}

	for (const CommandEvent &cmd : cmds) {
		switch (cmd.type) {
		case CommandType::NodeRegion: {
			const core::UUID uuid(cmd.nodeRegion.uuid[0], cmd.nodeRegion.uuid[1]);
			const voxel::Region region(
				math::Vec3i(cmd.nodeRegion.regionMins[0], cmd.nodeRegion.regionMins[1], cmd.nodeRegion.regionMins[2]),
				math::Vec3i(cmd.nodeRegion.regionMaxs[0], cmd.nodeRegion.regionMaxs[1], cmd.nodeRegion.regionMaxs[2]));
			_sceneGraphRenderer.scheduleRegionExtraction(_meshState, uuid, region);
			_cache.aabbDirty = true;
			_cache.collidersDirty = true;
			_cache.boneDirty = true;
			break;
		}
		case CommandType::SliceRegion: {
			const voxel::Region region(
				math::Vec3i(cmd.sliceRegion.regionMins[0], cmd.sliceRegion.regionMins[1], cmd.sliceRegion.regionMins[2]),
				math::Vec3i(cmd.sliceRegion.regionMaxs[0], cmd.sliceRegion.regionMaxs[1],
						   cmd.sliceRegion.regionMaxs[2]));
			_sceneGraphRenderer.setSliceRegion(region);
			break;
		}
		case CommandType::RemoveNode: {
			const core::UUID uuid(cmd.node.uuid[0], cmd.node.uuid[1]);
			_sceneGraphRenderer.nodeRemove(_meshState, uuid);
			_cache.aabbDirty = true;
			_cache.collidersDirty = true;
			_cache.boneDirty = true;
			_cache.particleEmittersDirty = true;
			break;
		}
		case CommandType::UnhideNode: {
			const core::UUID uuid(cmd.node.uuid[0], cmd.node.uuid[1]);
			const int idx = _sceneGraphRenderer.getVolumeIdx(uuid);
			if (idx >= 0) {
				_meshState->hide(idx, false);
			}
			_cache.particleEmittersDirty = true;
			break;
		}
		case CommandType::Clear: {
			_sceneGraphRenderer.clear(_meshState);
			_cache.aabbDirty = true;
			_cache.collidersDirty = true;
			_cache.boneDirty = true;
			_cache.particleEmittersDirty = true;
			break;
		}
		case CommandType::MarkDirty: {
			_cache.aabbDirty = true;
			_cache.collidersDirty = true;
			_cache.boneDirty = true;
			_cache.particleEmittersDirty = true;
			break;
		}

		}
	}
}

void SceneRenderer::waitForPendingExtractions() {
	_meshState->extractAllPending();
}

void SceneRenderer::update() {
	core_trace_scoped(SceneRendererUpdate);

	handleCommandBuffer();

	_sceneGraphRenderer.update(_meshState);
}

void SceneRenderer::doUpdateSliceRegionMesh() {
	if (!isSliceModeActive()) {
		return;
	}
	core_trace_scoped(UpdateSliceRegionMesh);
	_shapeBuilder.clear();

	const math::AABB<float> &aabb = scenegraph::toAABB(sliceRegion());
	_shapeBuilder.setColor(style::color(style::ColorSliceRegion));
	_shapeBuilder.aabb(aabb);
	_shapeRenderer.createOrUpdate(_indices.sliceRegion, _shapeBuilder);
}

void SceneRenderer::setAddNodePreview(const AddNodePreview &preview) {
	_addNodePreview = preview;
}

static void addObbFaceQuad(video::ShapeBuilder &shapeBuilder, const math::OBBF &obb, voxel::FaceNames face) {
	math::Vec3f quad[4];
	scenegraph::obbFaceQuad(obb, face, quad);
	shapeBuilder.setPrimitive(video::Primitive::Triangles);
	const uint32_t i0 = shapeBuilder.addVertex(quad[0]);
	const uint32_t i1 = shapeBuilder.addVertex(quad[1]);
	const uint32_t i2 = shapeBuilder.addVertex(quad[2]);
	const uint32_t i3 = shapeBuilder.addVertex(quad[3]);
	shapeBuilder.addIndex(i0, i1, i2);
	shapeBuilder.addIndex(i2, i3, i0);
}

void SceneRenderer::doUpdateAddNodePreviewMesh() {
	if (!_addNodePreview.active || !_addNodePreview.previewValid ||
		_addNodePreview.hoverFace == voxel::FaceNames::Max) {
		if (_indices.addNodeFace >= 0) {
			_shapeRenderer.deleteMesh(_indices.addNodeFace);
			_indices.addNodeFace = -1;
		}
		if (_indices.addNodePreview >= 0) {
			_shapeRenderer.deleteMesh(_indices.addNodePreview);
			_indices.addNodePreview = -1;
		}
		_cache.lastAddNodePreview.reset();
		return;
	}
	if (_addNodePreview.active == _cache.lastAddNodePreview.active &&
		_addNodePreview.previewValid == _cache.lastAddNodePreview.previewValid &&
		_addNodePreview.sourceNodeId == _cache.lastAddNodePreview.sourceNodeId &&
		_addNodePreview.hoverFace == _cache.lastAddNodePreview.hoverFace &&
		_addNodePreview.previewObb.origin() == _cache.lastAddNodePreview.previewObb.origin() &&
		_addNodePreview.previewObb.extents() == _cache.lastAddNodePreview.previewObb.extents()) {
		return;
	}
	core_trace_scoped(UpdateAddNodePreviewMesh);

	_shapeBuilder.clear();
	_shapeBuilder.setColor(style::color(style::ColorAddNodeFaceHighlight));
	addObbFaceQuad(_shapeBuilder, _addNodePreview.highlightObb, _addNodePreview.hoverFace);
	_shapeRenderer.createOrUpdate(_indices.addNodeFace, _shapeBuilder);

	_shapeBuilder.clear();
	_shapeBuilder.setColor(style::color(style::ColorAddNodePreview));
	_shapeBuilder.obb(_addNodePreview.previewObb);
	_shapeRenderer.createOrUpdate(_indices.addNodePreview, _shapeBuilder);

	_cache.lastAddNodePreview = _addNodePreview;
}

void SceneRenderer::renderParticles(voxelrender::RenderContext &renderContext, const video::Camera &camera,
									const core::DynamicArray<particle::Particle> &particles) {
	if (particles.empty()) {
		if (_particleRenderer.stats().visible > 0) {
			_particleRenderer.render(particles, camera, renderContext.displayFrameBuffer());
		}
		return;
	}
	if (!_particleRenderer.init()) {
		return;
	}
	if (_particleRenderer.render(particles, camera, renderContext.displayFrameBuffer(), true, true, renderContext.lighting)) {
		renderContext.sceneHasGlow |= _particleRenderer.stats().visible > 0;
	}
}

void SceneRenderer::renderScene(voxelrender::RenderContext &renderContext, const video::Camera &camera) {
	core_trace_scoped(RenderScene);
	checkMainThread();
	// UI actions can replace scene data after update(), before this render call.
	handleCommandBuffer();
	if (renderContext.sceneGraph == nullptr) {
		Log::error("No scenegraph given to render");
		return;
	}

	const bool hideInactiveNow = _hideInactive->boolVal();
	const bool grayInactiveNow = _grayInactive->boolVal();
	if (hideInactiveNow != _cache.lastHideInactive || grayInactiveNow != _cache.lastGrayInactive) {
		_cache.lastHideInactive = hideInactiveNow;
		_cache.lastGrayInactive = grayInactiveNow;
		markDirty();
	}
	renderContext.hideInactive = hideInactiveNow && !renderContext.gameView;
	renderContext.grayInactive = grayInactiveNow && !renderContext.gameView;
	const ShadingMode mode = shadingModeFromValue(_shadingMode->intVal());
	renderContext.enableSceneLights = usesSceneLights(mode);
	renderContext.shadowSceneLight = true;
	math::Vec3f ambient(1.0f);
	if (renderContext.enableSceneLights) {
		const scenegraph::SceneGraphNode &root = renderContext.sceneGraph->root();
		const core::String &storedColor = root.property(scenegraph::PropAmbientColor);
		ambient = math::Vec3f(color::fromRGBA(color::fromHex(
			storedColor.empty() ? scenegraph::DefaultAmbientColor : storedColor.c_str())));
		const core::String &storedIntensity = root.property(scenegraph::PropAmbientIntensity);
		const float intensity = storedIntensity.empty() ? 1.0f : storedIntensity.toFloat();
		const float strength = math::isfinite(intensity) ? math::clamp(intensity, 0.0f, 1.0f) : 1.0f;
		ambient = color::linearToSrgb(color::srgbToLinear(ambient) * strength);
	}
	_sceneGraphRenderer.setAmbientColor(ambient);

	video::ScopedState depthTest(video::State::DepthTest, true);
	_sceneGraphRenderer.render(_meshState, renderContext, camera, _renderShadow->boolVal(), false);
}

void SceneRenderer::renderDataMarkers(const voxelrender::RenderContext &renderContext, const video::Camera &camera) {
	const scenegraph::SceneGraph &graph = *renderContext.sceneGraph;
	for (auto it = graph.begin(scenegraph::SceneGraphNodeType::Data); it != graph.end(); ++it) {
		const scenegraph::SceneGraphNodeData &node = scenegraph::toDataNode(*it);
		const bool active = node.id() == graph.activeNode();
		if ((!active && renderContext.hideInactive) || !graph.visibleForFrame(node, renderContext.frame)) {
			continue;
		}
		const math::Vec3f position(graph.worldMatrix(node, renderContext.frame)[3]);
		if (!math::all(math::isfinite(position))) {
			continue;
		}
		_shapeRenderer.render(node.audioDataFormat() ? _indices.speaker : _indices.dataMarker, camera,
							  math::translate(math::Mat4f(1.0f), position));
	}
}

void SceneRenderer::renderLightMarkers(const voxelrender::RenderContext &renderContext, const video::Camera &camera) {
	const scenegraph::SceneGraph &graph = *renderContext.sceneGraph;
	for (auto it = graph.begin(scenegraph::SceneGraphNodeType::Light); it != graph.end(); ++it) {
		const auto &light = scenegraph::toLightNode(*it);
		const bool active = light.id() == graph.activeNode();
		if ((!active && (renderContext.isEditMode() || renderContext.hideInactive)) || !graph.visibleForFrame(light, renderContext.frame)) {
			continue;
		}
		const math::Mat4f world = graph.worldMatrix(light, renderContext.frame);
		const math::Vec3f position(world[3]);
		if (!math::all(math::isfinite(position))) {
			continue;
		}
		const math::Mat4f marker = math::translate(math::Mat4f(1.0f), position);
		_shapeRenderer.render(_indices.lightBulb, camera, marker);
		if (!active) {
			continue;
		}
		const scenegraph::LightType type = light.lightType();
		if (type == scenegraph::LightType::Point) {
			if (light.range() > 0.0f) {
				_shapeRenderer.render(_indices.lightRange, camera, math::scale(marker, math::Vec3f(light.range())));
			}
			continue;
		}

		// The light shines along local -Z, with range measured in world units.
		const math::Vec3f back(world[2]);
		const float lengthSquared = math::dot(back, back);
		if (!math::isfinite(lengthSquared) || lengthSquared <= 0.0f) {
			continue;
		}
		const math::Vec3f z = back / math::sqrt(lengthSquared);
		const math::Vec3f up = math::abs(z.y) < 0.99f ? math::Vec3f(0, 1, 0) : math::Vec3f(1, 0, 0);
		const math::Vec3f x = math::normalize(math::cross(up, z));
		const math::Vec3f y = math::cross(z, x);
		const math::Mat4f aim(math::Vec4f(x, 0), math::Vec4f(y, 0), math::Vec4f(z, 0), marker[3]);
		if (type == scenegraph::LightType::Directional) {
			_shapeRenderer.render(_indices.lightArrows, camera, aim);
			continue;
		}

		// The cone is clipped by a spherical range, so rim points lie at that distance from the apex.
		const float halfAngle = math::radians(light.coneAngle() * 0.5f);
		const float range = light.range() > 0.0f ? light.range() : 5.0f;
		const float radius = range * math::sin(halfAngle);
		const float length = range * math::cos(halfAngle);
		_shapeRenderer.render(_indices.lightCone, camera, math::scale(aim, {radius, radius, length}));
	}
}

void SceneRenderer::renderUI(voxelrender::RenderContext &renderContext, const video::Camera &camera) {
	core_trace_scoped(RenderUI);
	checkMainThread();
	if (renderContext.sceneGraph == nullptr) {
		Log::error("No scenegraph given to render");
		return;
	}

	doUpdateAABBMesh(renderContext.isSceneMode(), *renderContext.sceneGraph, renderContext.frame);
	doUpdateBoneMesh(renderContext.isSceneMode(), *renderContext.sceneGraph, renderContext.frame);
	doUpdateParticleEmitterMesh(renderContext.isSceneMode(), *renderContext.sceneGraph, renderContext.frame);

	// TODO: PERF: add dirty state checks here by comparing the old with the current value with values in struct Cache
	doUpdateSliceRegionMesh();
	doUpdateAddNodePreviewMesh();

	video::ScopedState depthTest(video::State::DepthTest, true);
	video::ScopedState blend(video::State::Blend, true);
	const scenegraph::SceneGraph &sceneGraph = *renderContext.sceneGraph;
	if (renderContext.isSceneMode()) {
		const bool showAabb = _showAABB->boolVal() || _addNodePreview.active;
		if (showAabb) {
			if (_wireBoxes.available()) {
				_wireBoxes.render(camera);
			} else {
				_shapeRenderer.render(_indices.aabb, camera);
			}
		}
		if (_showColliders->boolVal() && !renderContext.onlyModels) {
			updateColliderMesh(sceneGraph, renderContext.frame);
			video::ScopedState depth(video::State::DepthTest, false);
			_colliderBoxes.render(camera);
			if (_indices.colliders >= 0) {
				_shapeRenderer.render(_indices.colliders, camera);
			}
		}
		if (_indices.particleEmitters >= 0) {
			_shapeRenderer.render(_indices.particleEmitters, camera);
		}
		if (_addNodePreview.active && _addNodePreview.previewValid) {
			video::ScopedState depthDepthTest(video::State::DepthTest, false);
			_shapeRenderer.render(_indices.addNodeFace, camera);
			_shapeRenderer.render(_indices.addNodePreview, camera);
		}
		if (_showBones->boolVal()) {
			video::ScopedState depthDepthTest(video::State::DepthTest, false);
			_shapeRenderer.render(_indices.bone, camera);
		}
		// TODO: allow to render a grid in scene mode - makes shifting a lot easier
		// TODO: render arrows for the distance of the region mins to the origin - to indicate a shifted region

		if (isSliceModeActive()) {
			// TODO: model matrix for the slice region
			_shapeRenderer.render(_indices.sliceRegion, camera);
		}
	} else if (isSliceModeActive()) {
		const scenegraph::SceneGraphNode *n = sceneGraphModelNode(sceneGraph, sceneGraph.activeNodeUUID());
		if (n != nullptr && n->isModelNode()) {
			const bool applyTransforms = n->region().isValid() && renderContext.applyTransforms();
			_shapeRenderer.render(_indices.sliceRegion, camera,
								  sceneGraph.worldMatrix(*n, renderContext.frame, applyTransforms));
		}
	}
	if (!renderContext.onlyModels) {
		renderLightMarkers(renderContext, camera);
		if (renderContext.isSceneMode()) {
			renderDataMarkers(renderContext, camera);
		}
	}
}

} // namespace voxedit
