/**
 * @file
 */

#include "SceneGraphRenderer.h"
#include "core/TraceScoped.h"
#include "app/ForParallel.h"
#include "core/Log.h"
#include "core/collection/DynamicArray.h"
#include "render/CameraRenderer.h"
#include "scenegraph/SceneGraph.h"
#include "scenegraph/SceneGraphAnimation.h"
#include "scenegraph/SceneGraphNode.h"
#include "scenegraph/SceneGraphNodeCamera.h"
#include "video/Camera.h"
#include "voxel/RawVolume.h"
#include "voxelrender/RawVolumeRenderer.h"
#include "voxelrender/RenderUtil.h"
#include <limits>
#include "math/Mat4f.h"
#include "math/Vec3f.h"
#include "math/Vec2i.h"

namespace voxelrender {

SceneGraphRenderer::SceneGraphRenderer(const core::TimeProviderPtr &timeProvider)
	: _volumeRenderer(timeProvider) {
}

int SceneGraphRenderer::allocateVolumeIdx(const core::UUID &uuid) {
	int idx;
	if (!_freeVolumeIndices.empty()) {
		idx = _freeVolumeIndices.pop();
	} else {
		idx = _nextVolumeIdx++;
	}
	_uuidToVolumeIdx.put(uuid, idx);
	return idx;
}

void SceneGraphRenderer::freeVolumeIdx(const core::UUID &uuid) {
	int idx;
	if (!_uuidToVolumeIdx.get(uuid, idx)) {
		return;
	}
	_uuidToVolumeIdx.remove(uuid);
	_freeVolumeIndices.push(idx);
}

int SceneGraphRenderer::getOrAssignVolumeIdx(const core::UUID &uuid) {
	const int existing = getVolumeIdx(uuid);
	if (existing >= 0) {
		return existing;
	}
	return allocateVolumeIdx(uuid);
}

void SceneGraphRenderer::construct() {
	_volumeRenderer.construct();
}

bool SceneGraphRenderer::init(bool normals, int maxShadowMapSize) {
	if (!_volumeRenderer.init(normals, maxShadowMapSize)) {
		return false;
	}
	if (!_cameraRenderer.init(0)) {
		Log::warn("Failed to initialize camera renderer");
	}
	return true;
}

void SceneGraphRenderer::update(const voxel::MeshStatePtr &meshState) {
	core_trace_scoped(SceneGraphRendererUpdate);
	_volumeRenderer.update(meshState);
}

void SceneGraphRenderer::scheduleRegionExtraction(const voxel::MeshStatePtr &meshState,
												  const core::UUID &uuid,
												  const voxel::Region &region) {
	const int idx = getOrAssignVolumeIdx(uuid);
	if (sliceViewActiveForNode(uuid)) {
		_sliceVolumeDirty = true;
		return;
	}
	_volumeRenderer.scheduleRegionExtraction(meshState, idx, region);
}

void SceneGraphRenderer::setAmbientColor(const math::Vec3f &color) {
	_volumeRenderer.setAmbientColor(color);
}

void SceneGraphRenderer::setDiffuseColor(const math::Vec3f &color) {
	_volumeRenderer.setDiffuseColor(color);
}

void SceneGraphRenderer::setSunAngle(const math::Vec3f &angle) {
	_volumeRenderer.setSunAngle(angle);
}

void SceneGraphRenderer::shutdown() {
	_volumeRenderer.shutdown();
	_cameraRenderer.shutdown();
	_visibleNodesScratch.release();
}

void SceneGraphRenderer::clear(const voxel::MeshStatePtr &meshState) {
	_volumeRenderer.clear(meshState);
	_sliceRegion = voxel::Region::InvalidRegion;
	_uuidToVolumeIdx.clear();
	_freeVolumeIndices.clear();
	_nextVolumeIdx = 0;
}

const voxel::Region &SceneGraphRenderer::sliceRegion() const {
	return _sliceRegion;
}

void SceneGraphRenderer::setSliceRegion(const voxel::Region &region) {
	if (_sliceRegion != region) {
		_sliceVolumeDirty = true;
	}
	_sliceRegion = region;
}

bool SceneGraphRenderer::isSliceModeActive() const {
	return _sliceRegion.isValid();
}

void SceneGraphRenderer::nodeRemove(const voxel::MeshStatePtr &meshState, const core::UUID &uuid) {
	if (_sliceVolumeNodeUUID == uuid) {
		_sliceVolumeDirty = true;
	}
	const int idx = getVolumeIdx(uuid);
	if (idx < 0) {
		return;
	}
	// ignore the return value because the volume is owned by the node
	(void)_volumeRenderer.resetVolume(meshState, idx);
	freeVolumeIdx(uuid);
}

void SceneGraphRenderer::releaseMissingNodes(const voxel::MeshStatePtr &meshState,
											 const scenegraph::SceneGraph &sceneGraph) {
	core::DynamicArray<core::UUID> stale;
	for (auto e : _uuidToVolumeIdx) {
		if (sceneGraph.findNodeByUUID(e->key) == nullptr) {
			stale.push_back(e->key);
		}
	}
	for (const core::UUID &uuid : stale) {
		nodeRemove(meshState, uuid);
	}
}

uint32_t SceneGraphRenderer::indexCount(const core::UUID &uuid, voxel::MeshType type) const {
	return _volumeRenderer.indexCount(getVolumeIdx(uuid), type);
}

uint32_t SceneGraphRenderer::lodIndexCount(const core::UUID &uuid, int lod) const {
	return _volumeRenderer.lodIndexCount(getVolumeIdx(uuid), lod);
}

bool SceneGraphRenderer::isVisible(const voxel::MeshStatePtr &meshState, const core::UUID &uuid, bool hideEmpty) const {
	const int idx = getVolumeIdx(uuid);
	if (idx < 0) {
		return false;
	}
	return _volumeRenderer.isVisible(meshState, idx, hideEmpty);
}

/**
 * @sa scenegraph::SceneGraph::worldMatrix()
 */
void SceneGraphRenderer::prepareMeshStateTransform(const voxel::MeshStatePtr &meshState,
												   const scenegraph::SceneGraph &sceneGraph,
												   const scenegraph::FrameIndex &frame,
												   const scenegraph::SceneGraphNode &node, int idx) const {
	core_trace_scoped(PrepareMeshStateTransform);
	const voxel::Region &region = sceneGraph.resolveRegion(node);

	const scenegraph::FrameTransform frameTransform = sceneGraph.transformForFrame(node, frame);
	const math::Mat4f &wm = frameTransform.worldMatrix();
	meshState->setCullFace(idx, math::det3x3(wm) < 0.0f ? video::Face::Front : video::Face::Back);

	const math::Vec3f &pivot = node.pivot();
	const math::Vec3f dimensions(region.getDimensionsInVoxels());
	const math::Mat4f worldMatrix = math::translate(wm, -pivot * dimensions);
	// Static scenes recompute the same matrix every frame; skip AABB rebuild when unchanged.
	if (meshState->sameModelMatrix(idx, worldMatrix) && meshState->mins(idx) != meshState->maxs(idx)) {
		return;
	}
	math::Vec3f mins;
	math::Vec3f maxs;
	// Region corners are inclusive. Even a single voxel occupies a full cell.
	voxel::Region(region.getLowerCorner(), region.getUpperCorner() + 1).transformArvo(worldMatrix, mins, maxs);
	meshState->setModelMatrix(idx, worldMatrix, mins, maxs);
}

bool SceneGraphRenderer::sliceViewActiveForNode(const core::UUID &uuid) const {
	if (!sliceViewActive()) {
		return false;
	}
	return _sliceVolumeNodeUUID == uuid;
}

bool SceneGraphRenderer::sliceViewActive() const {
	return _sliceRegion.isValid();
}

void SceneGraphRenderer::handleSliceView(const voxel::MeshStatePtr &meshState, scenegraph::SceneGraphNode &node) {
	core_trace_scoped(HandleSliceView);
	// check several things to re-create the slice volume
	// * a new activated node
	// * the region changed
	// * we don't yet have a sliced volume view but requested one
	const int idx = getOrAssignVolumeIdx(node);
	if (idx < 0) {
		return;
	}

	if (_sliceVolumeDirty || _sliceVolumeNodeUUID != node.uuid() || !_sliceVolume ||
		_sliceVolume->region() != _sliceRegion) {
		const voxel::RawVolume *nodeVolume = node.volume();
		// this enforces the lock on the volume renderer if the volume is currently extracted
		core::SharedPtr<voxel::RawVolume> newVolume(core::make_shared<voxel::RawVolume>(nodeVolume, _sliceRegion));
		const bool meshDelete = !_sliceVolumeDirty;
		const voxel::RawVolume *oldV = _volumeRenderer.setVolume(meshState, idx, newVolume.get(), &node.palette(),
																 &node.normalPalette(), meshDelete);
		if (_sliceVolumeDirty || oldV != nullptr) {
			_volumeRenderer.scheduleRegionExtraction(meshState, idx, newVolume->region());
		}
		_sliceVolume = newVolume;
		_sliceVolumeNodeUUID = node.uuid();

		const voxel::Region &region = _sliceVolume->region();
		meshState->setModelMatrix(idx, math::Mat4f(1.0f), region.getLowerCorner(), region.getUpperCorner() + 1);
	}
	_sliceVolumeDirty = false;
}

void SceneGraphRenderer::updateNodeState(const voxel::MeshStatePtr &meshState, const RenderContext &renderContext,
										 const scenegraph::SceneGraphNode &activeNode,
										 const scenegraph::SceneGraphNode &node, int idx) const {
	core_trace_scoped(UpdateNodeState);
	bool hideNode = false;
	if (renderContext.hideInactive) {
		if (activeNode.isGroupNode() || activeNode.isRootNode()) {
			if (node.parentUUID() != activeNode.uuid()) {
				hideNode = true;
			}
		} else {
			hideNode = node.id() != activeNode.id();
		}
	} else {
		hideNode = renderContext.isSceneMode() ? !renderContext.sceneGraph->visibleForFrame(node, renderContext.frame)
												: !node.visible();
	}
	meshState->hide(idx, hideNode);

	bool gray = renderContext.grayInactive && node.id() != activeNode.id();
	if (renderContext.gameView && !hideNode) {
		for (const scenegraph::SceneGraphNode *n = &node; n && !gray; n = renderContext.sceneGraph->parentNode(*n)) {
			gray = n->property("render_gray") == "true";
		}
	}
	meshState->gray(idx, gray);
	if (renderContext.markLocked) {
		meshState->setLocked(idx, node.locked());
	} else {
		meshState->setLocked(idx, false);
	}
	meshState->setOpacity(idx, node.opacity());
}

void SceneGraphRenderer::prepareReferenceNodes(const voxel::MeshStatePtr &meshState, const RenderContext &renderContext) {
	core_trace_scoped(PrepareReferenceNodes);
	meshState->resetReferences();
	if (!renderContext.isSceneMode()) {
		return;
	}
	const scenegraph::SceneGraph &sceneGraph = *renderContext.sceneGraph;
	const int activeNodeId = sceneGraph.activeNode();
	const scenegraph::SceneGraphNode &activeNode = sceneGraph.node(activeNodeId);
	for (auto entry : sceneGraph.nodes()) {
		const scenegraph::SceneGraphNode &node = entry->second;
		if (!node.isReferenceNode()) {
			continue;
		}
		const scenegraph::SceneGraphNode *referencedNode = sceneGraph.findNodeByUUID(node.referenceUUID());
		if (referencedNode == nullptr || !referencedNode->isModelNode()) {
			Log::error("Skip ModelReference node %i ('%s'): invalid reference %s", node.id(), node.name().c_str(),
					   node.referenceUUID().str().c_str());
			continue;
		}

		const int idx = getOrAssignVolumeIdx(node);
		_volumeRenderer.ensureRenderState(idx);
		updateNodeState(meshState, renderContext, activeNode, node, idx);
		if (meshState->hidden(idx)) {
			continue;
		}
		const int referencedIdx = getVolumeIdx(*referencedNode);
		meshState->setReference(idx, referencedIdx);
		prepareMeshStateTransform(meshState, sceneGraph, renderContext.frame, node, idx);
	}
}

void SceneGraphRenderer::prepareCameraNodes(const RenderContext &renderContext) {
	core_trace_scoped(PrepareCameraNodes);
	_cameras.clear();
	if (renderContext.onlyModels) {
		return;
	}

	const scenegraph::SceneGraph &sceneGraph = *renderContext.sceneGraph;
	for (auto entry : sceneGraph.nodes()) {
		const scenegraph::SceneGraphNode &node = entry->value;
		if (!node.isCameraNode()) {
			continue;
		}
		const scenegraph::SceneGraphNodeCamera &cameraNode = scenegraph::toCameraNode(node);
		if (!sceneGraph.visibleForFrame(cameraNode, renderContext.frame)) {
			continue;
		}
		core_trace_scoped(PrepareCameraNode);
		const math::Vec2i size(cameraNode.width(), cameraNode.height());
		_cameras.emplace_back(cameraNode.id(), toCamera(size, sceneGraph, cameraNode, renderContext.frame), cameraNode.color());
	}
}

void SceneGraphRenderer::applyTransform(const voxel::MeshStatePtr &meshState, const RenderContext &renderContext,
										const scenegraph::SceneGraph &sceneGraph,
										const scenegraph::SceneGraphNode &node, int idx) {
	if (renderContext.applyTransforms()) {
		prepareMeshStateTransform(meshState, sceneGraph, renderContext.frame, node, idx);
	} else {
		meshState->setCullFace(idx, video::Face::Back);
		const voxel::Region &region = node.region();
		meshState->setModelMatrix(idx, math::Mat4f(1.0f), region.getLowerCorner(), region.getUpperCorner() + 1);
	}
}

void SceneGraphRenderer::prepareModelNodes(const voxel::MeshStatePtr &meshState, const RenderContext &renderContext) {
	core_trace_scoped(PrepareModelNodes);
	const scenegraph::SceneGraph &sceneGraph = *renderContext.sceneGraph;
	const int activeNodeId = sceneGraph.activeNode();
	if (sliceViewActive()) {
		scenegraph::SceneGraphNode &sliceNode = sceneGraph.node(activeNodeId);
		handleSliceView(meshState, sliceNode);
	} else {
		_sliceVolume = nullptr;
		_sliceVolumeDirty = false;
		_sliceVolumeNodeUUID = core::UUID();
	}
	const scenegraph::SceneGraphNode &activeNode = sceneGraph.node(activeNodeId);

	// Phase 1: update visibility flags sequentially (cheap, avoids thread pool overhead)
	core::Buffer<VisibleNode> &visibleNodes = _visibleNodesScratch;
	{
		core_trace_value_scoped(PrepareModelNodesVisibility, sceneGraph.size());
		visibleNodes.clear();
		visibleNodes.reserve(sceneGraph.size());
		for (auto entry : sceneGraph.nodes()) {
			const scenegraph::SceneGraphNode &node = entry->value;
			if (!node.isModelNode()) {
				continue;
			}
			const int nodeId = entry->key;
			const int idx = getOrAssignVolumeIdx(node);
			if (idx < 0) {
				continue;
			}
			updateNodeState(meshState, renderContext, activeNode, node, idx);

			if (meshState->hidden(idx)) {
				continue;
			}
			if (meshState->volume(idx) == nullptr) {
				continue;
			}
			visibleNodes.push_back({nodeId, idx});
		}
	}

	// Phase 2: compute transforms in parallel (expensive, only for visible nodes)
	if (!visibleNodes.empty()) {
		core_trace_value_scoped(PrepareModelNodesTransforms, visibleNodes.size());
		app::for_parallel(0, (int)visibleNodes.size(), [&](int start, int end) {
			for (int i = start; i < end; ++i) {
				const VisibleNode &vn = visibleNodes[i];
				const scenegraph::SceneGraphNode &node = sceneGraph.node(vn.nodeId);
				applyTransform(meshState, renderContext, sceneGraph, node, vn.idx);
			}
		});
	}

	core_trace_scoped(PrepareModelNodesSyncVolumes);
	for (auto entry : sceneGraph.nodes()) {
		scenegraph::SceneGraphNode &node = entry->value;
		if (!node.isModelNode()) {
			continue;
		}

		const int idx = getOrAssignVolumeIdx(node);
		if (idx < 0 || meshState->hidden(idx)) {
			continue;
		}

		if (sliceViewActiveForNode(node.uuid())) {
			continue;
		}
		const voxel::RawVolume *v = meshState->volume(idx);
		const voxel::RawVolume *nodeVolume = sceneGraph.resolveVolume(node);
		_volumeRenderer.setVolume(meshState, idx, node, true);
		if (v != nodeVolume) {
			_volumeRenderer.scheduleRegionExtraction(meshState, idx, node.region());
			if (v == nullptr) {
				// This is needed to setup the model matrix correctly for the first time - otherwise thumbnails wouldn't
				// work, as they only have one render call
				applyTransform(meshState, renderContext, sceneGraph, node, idx);
			}
		}
	}
}

void SceneGraphRenderer::prepare(const voxel::MeshStatePtr &meshState, const RenderContext &renderContext) {
	core_trace_scoped(Prepare);
	core_assert_always(renderContext.sceneGraph != nullptr);
	{
		core_trace_scoped(ReleaseMissingNodes);
		releaseMissingNodes(meshState, *renderContext.sceneGraph);
	}
	// Fill world matrices once so parallel prepareMeshStateTransform lookups stay lock-free.
	renderContext.sceneGraph->buildFrameTransforms(renderContext.frame);
	prepareCameraNodes(renderContext);
	prepareModelNodes(meshState, renderContext);
	prepareReferenceNodes(meshState, renderContext);
}

void SceneGraphRenderer::render(const voxel::MeshStatePtr &meshState, RenderContext &renderContext, const video::Camera &camera, bool shadow,
								bool waitPending) {
	core_trace_scoped(SceneGraphRenderer);
	prepare(meshState, renderContext);
	if (waitPending) {
		core_trace_scoped(SceneGraphRendererWaitPending);
		meshState->extractAllPending();
		_volumeRenderer.update(meshState, true);
	}

	_volumeRenderer.render(meshState, renderContext, camera, shadow);
	if (renderContext.showCameras()) {
		for (render::CameraRenderer::Node &cameraNode : _cameras) {
			if (cameraNode.camera == camera) {
				continue;
			}
			cameraNode.camera.setSize(camera.size());
			cameraNode.camera.update(0.0);
			_cameraRenderer.render(camera, cameraNode);
		}
	}
}

} // namespace voxelrender
