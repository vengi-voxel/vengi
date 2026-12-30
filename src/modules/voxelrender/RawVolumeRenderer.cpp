/**
 * @file
 */

#include "RawVolumeRenderer.h"
#include "core/TraceScoped.h"
#include "ShaderAttribute.h"
#include "VoxelShaderConstants.h"
#include "app/App.h"
#include "app/Async.h"
#include "app/I18N.h"
#include "core/Algorithm.h"
#include "core/ArrayLength.h"
#include "color/Color.h"
#include "core/ConfigVar.h"
#include "core/Log.h"
#include "core/StandardLib.h"
#include "core/Var.h"
#include "palette/NormalPalette.h"
#include "palette/NormalPaletteColorUtil.h"
#include "palette/Palette.h"
#include "palette/PaletteColorUtil.h"
#include "scenegraph/SceneGraphNode.h"
#include "video/Camera.h"
#include "video/Renderer.h"
#include "video/ScopedBlendMode.h"
#include "video/ScopedFaceCull.h"
#include "video/ScopedFrameBuffer.h"
#include "video/ScopedPolygonMode.h"
#include "video/ScopedScissor.h"
#include "video/ScopedState.h"
#include "video/Shader.h"
#include "video/Texture.h"
#include "video/Types.h"
#include "video/FrameBuffer.h"
#include "voxel/MaterialColor.h"
#include "voxel/MeshState.h"
#include "voxel/RawVolume.h"
#include "voxel/Region.h"
#include "voxel/SurfaceExtractor.h"
#include "voxel/Voxel.h"
#include "voxelutil/VolumeRescaler.h"
#include "voxelutil/VolumeVisitor.h"
#include "RenderUtil.h"
#include "math/Mat4f.h"
#include "math/Mat4Ops.h"
#include "math/Vec4f.h"
#include "math/Vec3i.h"
#include "math/Vec3f.h"
#include "math/Vec2i.h"
#include "math/Vec2f.h"
#include "math/Axes.h"

namespace voxelrender {

namespace {

/**
 * Sort volumes for opaque/OIT submission: palette (UBO), cull face (state), then
 * resolved mesh buffer (VAO skip for reference meshes).
 */
struct VolumeBindSort {
	const voxel::MeshStatePtr &meshState;

	bool operator()(int a, int b) const {
		const int bufA = meshState->resolveIdx(a);
		const int bufB = meshState->resolveIdx(b);
		const uint64_t hashA = meshState->palette(bufA).hash();
		const uint64_t hashB = meshState->palette(bufB).hash();
		if (hashA != hashB) {
			return hashA < hashB;
		}
		const video::Face faceA = meshState->cullFace(a);
		const video::Face faceB = meshState->cullFace(b);
		if (faceA != faceB) {
			return (int)faceA < (int)faceB;
		}
		return bufA < bufB;
	}
};

struct VolumeDistanceSort {
	const voxel::MeshStatePtr &meshState;
	math::Vec3f camPos;

	bool operator()(int a, int b) const {
		const math::Vec3f &posA = meshState->centerPos(a, true);
		const math::Vec3f &posB = meshState->centerPos(b, true);
		return math::distance2(camPos, posA) > math::distance2(camPos, posB);
	}
};

} // namespace

RawVolumeRenderer::RawVolumeRenderer(const core::TimeProviderPtr &timeProvider)
	: _voxelShader(shader::VoxelShader::getInstance()), _depthShader(shader::VoxeldepthShader::getInstance()),
	  _voxelNormShader(shader::VoxelnormShader::getInstance()),
	  _voxelOitShader(shader::VoxeloitShader::getInstance()),
	  _voxelNormOitShader(shader::VoxelnormoitShader::getInstance()), _oitShader(shader::OitShader::getInstance()),
	  _shadowMapShader(shader::ShadowmapShader::getInstance()), _timeProvider(timeProvider) {
}

void RawVolumeRenderer::construct() {
}

uint8_t *RawVolumeRenderer::ensureUploadScratch(core::Buffer<uint8_t> &scratch, size_t bytes) {
	if (bytes == 0u) {
		return nullptr;
	}
	scratch.reserve(bytes);
	return scratch.data();
}

bool RawVolumeRenderer::initStateBuffers(bool normals) {
	_hasNormals = normals;
	for (int idx = 0; idx < (int)_state.size(); ++idx) {
		initStateBuffer(idx);
	}
	return true;
}

void RawVolumeRenderer::initStateBuffer(int idx) {
	if (_useRaycast) {
		return;
	}
	const bool normals = _hasNormals;
	{
		RenderState &state = _state[idx];
		for (int i = 0; i < voxel::MeshType_Max; ++i) {
			state._vertexBufferIndex[i] = state._vertexBuffer[i].create();
			if (state._vertexBufferIndex[i] == -1) {
				Log::error("Could not create the vertex buffer object");
				return;
			}

			if (normals) {
				state._normalBufferIndex[i] = state._vertexBuffer[i].create();
				if (state._normalBufferIndex[i] == -1) {
					Log::error("Could not create the normal buffer object");
					return;
				}
			}

			state._indexBufferIndex[i] = state._vertexBuffer[i].create(nullptr, 0, video::BufferType::IndexBuffer);
			if (state._indexBufferIndex[i] == -1) {
				Log::error("Could not create the vertex buffer object for the indices");
				return;
			}
		}
	}

	if (normals) {
		RenderState &state = _state[idx];
		for (int i = 0; i < voxel::MeshType_Max; ++i) {
			const video::Attribute &attributePos =
				getPositionVertexAttribute(state._vertexBufferIndex[i], _voxelNormShader.getLocationPos(),
										   _voxelNormShader.getComponentsPos());
			state._vertexBuffer[i].addAttribute(attributePos);

			const video::Attribute &attributeInfo =
				getInfoVertexAttribute(state._vertexBufferIndex[i], _voxelNormShader.getLocationInfo(),
									   _voxelNormShader.getComponentsInfo());
			state._vertexBuffer[i].addAttribute(attributeInfo);

			const video::Attribute &attributeNormal =
				getNormalVertexAttribute(state._normalBufferIndex[i], _voxelNormShader.getLocationNormal(),
										 _voxelNormShader.getComponentsNormal());
			state._vertexBuffer[i].addAttribute(attributeNormal);
		}
	} else {
		RenderState &state = _state[idx];
		for (int i = 0; i < voxel::MeshType_Max; ++i) {
			const video::Attribute &attributePos = getPositionVertexAttribute(
				state._vertexBufferIndex[i], _voxelShader.getLocationPos(), _voxelShader.getComponentsPos());
			state._vertexBuffer[i].addAttribute(attributePos);

			const video::Attribute &attributeInfo = getInfoVertexAttribute(
				state._vertexBufferIndex[i], _voxelShader.getLocationInfo(), _voxelShader.getComponentsInfo());
			state._vertexBuffer[i].addAttribute(attributeInfo);

			const video::Attribute &attributeInfo2 =
				getInfo2VertexAttribute(state._vertexBufferIndex[i], _voxelShader.getLocationInfo2(),
									   _voxelShader.getComponentsInfo2());
			state._vertexBuffer[i].addAttribute(attributeInfo2);
		}
	}
}

void RawVolumeRenderer::ensureRenderState(int idx) {
	if (idx < (int)_state.size()) {
		return;
	}
	const int oldSize = (int)_state.size();
	_state.resize(idx + 1);
	for (int i = oldSize; i <= idx; ++i) {
		initStateBuffer(i);
	}
}

void RawVolumeRenderer::ensureSize(int idx) {
	ensureRenderState(idx);
}

bool RawVolumeRenderer::init(bool normals, int maxShadowMapSize) {
	ShadowParameters shadowParams;
	shadowParams.maxDepthBuffers = shader::VoxelShaderConstants::getMaxDepthBuffers();
	shadowParams.maxMapSize = maxShadowMapSize;
	if (!_shadow.init(shadowParams)) {
		Log::error("Failed to initialize the shadow object");
		return false;
	}
	if (!initRenderer(normals)) {
		_shadow.shutdown();
		return false;
	}
	return true;
}

void RawVolumeRenderer::setRaycast(bool enabled) {
	// Each renderer observes the shared setting independently, even after a device limit fallback.
	if (_raycastRequested == enabled) {
		return;
	}
	_raycastRequested = enabled;
	if (enabled) {
		_rays = new RaycastRenderer();
		if (_rays->init()) {
			Log::info("Voxel ray casting enabled for cubic volumes");
			return;
		}
		Log::warn("Ray casting unavailable, using mesh rendering");
	}
	if (_rays) {
		_rays->shutdown();
		_rays = nullptr;
	}
}

bool RawVolumeRenderer::initRenderer(bool normals) {
	_shadowMap = core::getVar(cfg::ClientShadowMap);
	_localShadows = core::getVar(cfg::ClientLocalShadows);
	_cullNodes = core::getVar(cfg::RenderCullNodes);
	_lod = core::getVar(cfg::RenderLod);
	_selectionTint = core::getVar(cfg::RenderSelectionTint);
	_gamma = core::getVar(cfg::ClientGamma);
	_checkerboard = core::getVar(cfg::RenderCheckerBoard);
	_debugShadow = core::getVar(cfg::ClientDebugShadow);
	_debugCascade = core::getVar(cfg::ClientDebugShadowMapCascade);
	_tonemapping = core::getVar(cfg::RenderToneMapping);
	_renderOutline = core::getVar(cfg::RenderOutline);
	_renderNormals = core::getVar(cfg::RenderNormals);

	_useMultiDraw = video::hasFeature(video::Feature::MultiDrawIndirect) &&
					video::hasFeature(video::Feature::ShaderStorageBufferObject) &&
					video::hasFeature(video::Feature::ShaderDrawParameters);
	// Voxel shaders are singletons shared by every RawVolumeRenderer. Defines must be
	// applied before the first setup(); later inits only reuse that compilation.
	static bool s_voxelMdiDefinesApplied = false;
	if (_useMultiDraw) {
		if (!_voxelShader.isInitialized()) {
			_voxelShader.addDefine("USEDRAWPARAMETERS", "1");
			_depthShader.addDefine("USEDRAWPARAMETERS", "1");
			_voxelNormShader.addDefine("USEDRAWPARAMETERS", "1");
			_voxelOitShader.addDefine("USEDRAWPARAMETERS", "1");
			_voxelNormOitShader.addDefine("USEDRAWPARAMETERS", "1");
			s_voxelMdiDefinesApplied = true;
			Log::info("Voxel multi-draw-indirect enabled (SSBO + gl_DrawIDARB, GLSL %i)",
					  video::Shader::glslVersion);
		} else {
			_useMultiDraw = s_voxelMdiDefinesApplied;
		}
	} else {
		Log::debug(
			"Voxel multi-draw-indirect disabled (need MultiDrawIndirect+SSBO+ShaderDrawParameters; GLSL %i)",
			video::Shader::glslVersion);
	}

	if (!_voxelShader.setup()) {
		Log::error("Failed to initialize the voxel shader");
		return false;
	}
	if (!_depthShader.setup()) {
		Log::error("Failed to initialize the voxel depth shader");
		return false;
	}
	if (!_voxelNormShader.setup()) {
		Log::error("Failed to initialize the voxelnorm shader");
		return false;
	}
	if (!_voxelOitShader.setup()) {
		Log::error("Failed to initialize the voxeloit shader");
		return false;
	}
	if (!_voxelNormOitShader.setup()) {
		Log::error("Failed to initialize the voxelnormoit shader");
		return false;
	}
	if (!_oitShader.setup()) {
		Log::error("Failed to initialize the oit composite shader");
		return false;
	}
	if (_useMultiDraw && !_shadowMapShader.isInitialized()) {
		_shadowMapShader.addDefine("USEDRAWPARAMETERS", "1");
	}
	if (!_shadowMapShader.setup()) {
		Log::error("Failed to init shadowmap shader");
		return false;
	}
	alignas(16) shader::ShadowmapData::BlockData var{};
	_shadowMapUniformBlock.create(var);

	_bvhMode = core::findVar(cfg::RenderVoxelBVH);
	_raycast = core::findVar(cfg::RenderRaycast);
	setRaycast(_raycast && _raycast->boolVal());
	_useRaycast = _rays && !normals;
	if (!initStateBuffers(normals)) {
		Log::error("Failed to initialize the state buffers");
		return false;
	}

	const int shaderMaterialColorsArraySize = lengthof(shader::VoxelData::VertData::materialcolor);
	if constexpr (shaderMaterialColorsArraySize != palette::PaletteMaxColors) {
		Log::error("Shader parameters and material colors don't match in their size: %i - %i",
				   shaderMaterialColorsArraySize, palette::PaletteMaxColors);
		return false;
	}

	if (_voxelShader.getLocationPos() != _voxelNormShader.getLocationPos()) {
		Log::error("Shader attribute order doesn't match for pos (%i/%i)", _voxelShader.getLocationPos(),
				   _voxelNormShader.getLocationPos());
		return false;
	}

	if (_voxelShader.getLocationInfo() != _voxelNormShader.getLocationInfo()) {
		Log::error("Shader attribute order doesn't match for info (%i/%i)", _voxelShader.getLocationInfo(),
				   _voxelNormShader.getLocationInfo());
		return false;
	}

	if (_voxelShader.getLocationPos() != _voxelOitShader.getLocationPos() ||
		_voxelShader.getLocationInfo() != _voxelOitShader.getLocationInfo() ||
		_voxelShader.getLocationInfo2() != _voxelOitShader.getLocationInfo2()) {
		Log::error("OIT shader attribute order doesn't match the voxel shader");
		return false;
	}

	if (_voxelNormShader.getLocationPos() != _voxelNormOitShader.getLocationPos() ||
		_voxelNormShader.getLocationInfo() != _voxelNormOitShader.getLocationInfo() ||
		_voxelNormShader.getLocationNormal() != _voxelNormOitShader.getLocationNormal()) {
		Log::error("OIT shader attribute order doesn't match the voxelnorm shader");
		return false;
	}

	_oitBufferIndex = _oitVbo.createFullscreenQuad();
	_oitTexBufferIndex = _oitVbo.createFullscreenTextureBufferForFramebuffer();
	if (_oitBufferIndex == -1 || _oitTexBufferIndex == -1) {
		Log::error("Failed to create the OIT composite buffers");
		return false;
	}
	core_assert_always(_oitVbo.addAttribute(_oitShader.getPosAttribute(_oitBufferIndex, &math::Vec2f::x)));
	core_assert_always(_oitVbo.addAttribute(_oitShader.getTexcoordAttribute(_oitTexBufferIndex, &math::Vec2f::x)));

	_voxelShaderFragData.diffusecolor = math::Vec3f(0.0f, 0.0f, 0.0f);
	_voxelShaderFragData.ambientcolor = math::Vec3f(1.0f, 1.0f, 1.0f);
	_voxelShaderFragData.gamma = _gamma->floatVal();
	_voxelShaderFragData.sceneLightCount = 0;
	_voxelShaderFragData.localShadowMask = 0;
	_voxelShaderFragData.sceneShadowLight = -1;
	for (math::Vec4f &lightData : _voxelShaderFragData.sceneLightData) {
		lightData = math::Vec4f(0.0f);
	}

	_voxelData.create(_voxelShaderFragData);
	_voxelData.create(_voxelShaderVertData);
	_voxelShaderVertData.opacity = 1.0f;
	_voxelShaderVertData.usedrawinstances = 0;

	// Vulkan: map VertData per-draw fields into the shader DrawPush block so the
	// backend can keep the large palette UBO stable across unique-mesh draws.
	// DrawPush layout matches DrawInstanceData (see _sharedvert.glsl).
	{
		using Vert = shader::VoxelData::VertData;
		using Push = DrawInstanceData;
		static_assert(offsetof(Vert, gray) - offsetof(Vert, model) == offsetof(Push, gray));
		static_assert(offsetof(Vert, locked) - offsetof(Vert, model) == offsetof(Push, locked));
		const video::UniformPushOverlayField fields[] = {
			{(uint32_t)offsetof(Vert, model), (uint32_t)offsetof(Push, opacity), (uint32_t)offsetof(Push, model)},
			{(uint32_t)offsetof(Vert, opacity), (uint32_t)sizeof(float), (uint32_t)offsetof(Push, opacity)},
		};
		const uint32_t pcSize = (uint32_t)sizeof(Push);
		video::setUniformBufferPushOverlay(_voxelData.getVertUniformBuffer().handle(), fields,
										  (int)lengthof(fields));
		video::setProgramPushConstantSize(_voxelShader.handle(), pcSize);
		video::setProgramPushConstantSize(_depthShader.handle(), pcSize);
		video::setProgramPushConstantSize(_voxelNormShader.handle(), pcSize);
		video::setProgramPushConstantSize(_voxelOitShader.handle(), pcSize);
		video::setProgramPushConstantSize(_voxelNormOitShader.handle(), pcSize);
	}

	if (_useMultiDraw) {
		DrawInstanceData emptyInstance;
		if (!_drawInstanceSSBO.create(&emptyInstance, sizeof(emptyInstance))) {
			Log::warn("Failed to create draw-instance SSBO; falling back to single draws");
			_useMultiDraw = false;
		}
		_indirectDrawBufferIdx = _indirectDrawBuffer.create(nullptr, 0, video::BufferType::IndirectBuffer);
		if (_indirectDrawBufferIdx == -1) {
			Log::warn("Failed to create indirect draw buffer; falling back to single draws");
			_useMultiDraw = false;
		} else {
			_indirectDrawBuffer.setMode(_indirectDrawBufferIdx, video::BufferMode::Stream);
		}
	}

	_shapeRenderer.init();

	return true;
}

void RawVolumeRenderer::scheduleRegionExtraction(const voxel::MeshStatePtr &meshState, int idx, const voxel::Region &region) {
	if (_rays && idx >= 0 && idx < meshState->maxSize()) {
		const int source = meshState->resolveIdx(idx);
		_rays->markDirty(source, region);
		for (ShadowLayer &layer : _shadowLayers) {
			layer.valid = false;
		}
		if (source < (int)_state.size()) {
			_state[source]._dirtyNormals = true;
		}
	}
	if (!_useRaycast && meshState->scheduleRegionExtraction(idx, region)) {
		deleteMeshes(idx);
	}
}

void RawVolumeRenderer::update(const voxel::MeshStatePtr &meshState, bool ignoreTimeBudget) {
	core_trace_scoped(RawVolumeRendererUpdateMeshState);
	if (_useRaycast) {
		return;
	}
	if (meshState->update()) {
		resetStateBuffers(meshState->hasNormals());
	}

	int cnt = 0;

	// Collect hidden-volume entries that need to be re-queued after the loop.
	// Re-queuing inside the loop would spin: pop() clears _pendingMeshDirty,
	// deferPendingMesh() immediately re-pushes, and the next iteration pops it
	// again - burning the full 10ms budget every frame for hidden volumes.
	core::Buffer<int> &deferred = _deferredUploadScratch;
	deferred.clear();
	const core::TimeProviderPtr& timeProvider = app::App::getInstance()->timeProvider();
	const uint64_t startTime = timeProvider->systemMillis();
	for (;;) {
		const int idx = meshState->pop();
		if (idx == -1) {
			break;
		}
		if (meshState->hidden(idx)) {
			// Skip the expensive GPU upload; re-queue after the loop so it is
			// processed when the volume becomes visible again.
			deferred.push_back(idx);
			continue;
		}
		if (!updateBufferForVolume(meshState, idx)) {
			Log::error("Failed to update the mesh at index %i", idx);
		}
		++cnt;
		if (!ignoreTimeBudget) {
			const uint64_t deltaT = timeProvider->systemMillis() - startTime;
			if (deltaT > 10u) { // 10ms max
				Log::debug("Update took too long: %u ms", (int32_t)(deltaT));
				break;
			}
		}
	}
	for (int idx : deferred) {
		meshState->deferPendingMesh(idx);
	}
	if (cnt > 0) {
		Log::debug("Perform %i mesh updates in this frame", cnt);
	}
}

bool RawVolumeRenderer::updateIndexBufferForVolume(const voxel::MeshStatePtr &meshState, int idx, voxel::MeshType type, size_t indCount) {
	core_trace_scoped(UpdateIndexBufferForVolume);
	const size_t indicesBufSize = indCount * sizeof(voxel::IndexType);
	voxel::IndexType *indicesBuf = (voxel::IndexType *)ensureUploadScratch(_uploadIndicesScratch, indicesBufSize);
	voxel::IndexType *indicesPos = indicesBuf;
	voxel::IndexType offset = (voxel::IndexType)0;
	const int bufferIndex = meshState->resolveIdx(idx);
	RenderState &state = _state[bufferIndex];
	for (const auto &i : meshState->meshes(type)) {
		const voxel::MeshState::Meshes &meshes = i->second;
		if (bufferIndex >= (int)meshes.size()) {
			continue;
		}
		const voxel::Mesh *mesh = meshes[bufferIndex];
		if (mesh == nullptr || mesh->getNoOfIndices() <= 0) {
			continue;
		}
		const voxel::IndexArray &indexVector = mesh->getIndexVector();
		core_memcpy(indicesPos, &indexVector[0], indexVector.size() * sizeof(voxel::IndexType));
		for (size_t j = 0; j < indexVector.size(); ++j) {
			*indicesPos++ += offset;
		}
		offset += mesh->getNoOfVertices();
	}
	Log::debug("update indexbuffer: %i (type: %i)", idx, type);
	const size_t reducedIndices = (size_t)(indicesPos - indicesBuf) * sizeof(voxel::IndexType);
	if (!state._vertexBuffer[type].update(state._indexBufferIndex[type], indicesBuf, reducedIndices, true)) {
		Log::error("Failed to update the index buffer");
		return false;
	}
	return true;
}

// The binary mesher emits runs of parallel faces. Keep their index order so visible
// neighbors can still be submitted together. Fall back to the whole chunk for mixed meshes.
static bool appendFaceRanges(core::Buffer<RenderState::ChunkRange> &ranges, const voxel::VertexArray &vertices,
							 const voxel::IndexArray &indices, uint32_t first) {
	const size_t start = ranges.size();
	for (uint32_t i = 0; i < indices.size(); i += 3) {
		const math::Vec3f &a = vertices[indices[i]].position;
		const math::Vec3f &b = vertices[indices[i + 1]].position;
		const math::Vec3f &c = vertices[indices[i + 2]].position;
		const math::Vec3f n = math::cross(b - a, c - a);
		const int axis = n.x != 0.0f ? 0 : n.y != 0.0f ? 1 : 2;
		if (n[axis] == 0.0f || a[axis] != b[axis] || a[axis] != c[axis]) {
			return false;
		}
		const float sign = math::sign(n[axis]);
		if (ranges.size() == start || ranges.back().plane[axis] != sign) {
			if (ranges.size() - start >= 6) {
				return false;
			}
			ranges.push_back({a, a, first + i, 0});
			ranges.back().plane[axis] = sign;
		}
		RenderState::ChunkRange &range = ranges.back();
		range.mins = math::min(range.mins, math::min(a, math::min(b, c)));
		range.maxs = math::max(range.maxs, math::max(a, math::max(b, c)));
		range.count += 3;
		// Cull only if the eye is behind every plane in this run.
		range.plane.w = sign > 0.0f ? -range.mins[axis] : range.maxs[axis];
	}
	return true;
}

CORE_NO_SANITIZE_ADDRESS bool RawVolumeRenderer::updateBufferForVolume(const voxel::MeshStatePtr &meshState, int idx, voxel::MeshType type, UpdateBufferFlags flags) {
	if (idx < 0) {
		return false;
	}
	ensureRenderState(idx);
	core_trace_scoped(RawVolumeRendererUpdate);
	const int bufferIndex = meshState->resolveIdx(idx);
	if (type == voxel::MeshType_Opaque) {
		_state[bufferIndex]._pendingOpaqueIndices = 0;
		if ((size_t)bufferIndex < _geometryRanges.size()) {
			_geometryRanges[bufferIndex] = {};
		}
		++_geometryUpdates;
		for (ShadowLayer &layer : _shadowLayers) {
			layer.valid = false;
		}
		_state[bufferIndex]._opaqueChunks.clear();
	}
	size_t vertCount = 0u;
	size_t normalsCount = 0u;
	size_t indCount = 0u;
	meshState->count(type, bufferIndex, vertCount, normalsCount, indCount);

	RenderState &state = _state[bufferIndex];
	if (indCount == 0u || vertCount == 0u) {
		core_trace_scoped(ClearVertexBuffer);
		Log::debug("clear vertexbuffer: %i", idx);
		video::Buffer &buffer = state._vertexBuffer[type];
		buffer.update(state._vertexBufferIndex[type], nullptr, 0);
		buffer.update(state._normalBufferIndex[type], nullptr, 0);
		buffer.update(state._indexBufferIndex[type], nullptr, 0);
		state._dirtyNormals = true;
		if (type == voxel::MeshType_Opaque) {
			clearLodMeshes(bufferIndex);
		}
		return true;
	}

	if (flags == UpdateBufferFlags::DeferOpaque) {
		// Keep the CPU mesh available for rasterization without duplicating the atlas on the GPU.
		state._pendingOpaqueIndices = (uint32_t)indCount;
		state._dirtyNormals = true;
		clearLodMeshes(bufferIndex);
		return true;
	}

	if (flags == UpdateBufferFlags::Indices) {
		return updateIndexBufferForVolume(meshState, idx, type, indCount);
	}

	const size_t verticesBufSize = vertCount * sizeof(voxel::VoxelVertex);
	voxel::VoxelVertex *verticesBuf = (voxel::VoxelVertex *)ensureUploadScratch(_uploadVerticesScratch, verticesBufSize);
	const size_t normalsBufSize = normalsCount * sizeof(math::Vec3f);
	math::Vec3f *normalsBuf = (math::Vec3f *)ensureUploadScratch(_uploadNormalsScratch, normalsBufSize);
	const size_t indicesBufSize = indCount * sizeof(voxel::IndexType);
	voxel::IndexType *indicesBuf = (voxel::IndexType *)ensureUploadScratch(_uploadIndicesScratch, indicesBufSize);

	voxel::VoxelVertex *verticesPos = verticesBuf;
	math::Vec3f *normalsPos = normalsBuf;
	voxel::IndexType *indicesPos = indicesBuf;

	voxel::IndexType offset = (voxel::IndexType)0;
	for (const auto &i : meshState->meshes(type)) {
		const voxel::MeshState::Meshes &meshes = i->second;
		if (bufferIndex >= (int)meshes.size()) {
			continue;
		}
		const voxel::Mesh *mesh = meshes[bufferIndex];
		if (mesh == nullptr || mesh->getNoOfIndices() <= 0) {
			continue;
		}
		const voxel::VertexArray &vertexVector = mesh->getVertexVector();
		const voxel::NormalArray &normalVector = mesh->getNormalVector();
		const voxel::IndexArray &indexVector = mesh->getIndexVector();
		bool split = false;
		if (type == voxel::MeshType_Opaque && _useMultiDraw && !_hasNormals && indexVector.size() >= 3u * 256u) {
			const size_t start = state._opaqueChunks.size();
			split = appendFaceRanges(state._opaqueChunks, vertexVector, indexVector, (uint32_t)(indicesPos - indicesBuf));
			if (!split) {
				state._opaqueChunks.resize(start);
			}
		}
		if (!split && type == voxel::MeshType_Opaque && _useMultiDraw && indexVector.size() != indCount) {
			math::Vec3f mins = vertexVector[0].position;
			math::Vec3f maxs = mins;
			for (const voxel::VoxelVertex &v : vertexVector) {
				mins = math::min(mins, v.position);
				maxs = math::max(maxs, v.position);
			}
			state._opaqueChunks.push_back({mins, maxs, (uint32_t)(indicesPos - indicesBuf), (uint32_t)indexVector.size()});
		}
		core_memcpy(verticesPos, &vertexVector[0], vertexVector.size() * sizeof(voxel::VoxelVertex));
		if (!normalVector.empty()) {
			core_assert(vertexVector.size() == normalVector.size());
			core_memcpy(normalsPos, &normalVector[0], normalVector.size() * sizeof(math::Vec3f));
			normalsPos += normalVector.size();
		}
		core_memcpy(indicesPos, &indexVector[0], indexVector.size() * sizeof(voxel::IndexType));

		for (size_t j = 0; j < indexVector.size(); ++j) {
			*indicesPos++ += offset;
		}

		verticesPos += vertexVector.size();
		offset += vertexVector.size();
	}
	state._dirtyNormals = true;
	if (type == voxel::MeshType_Opaque) {
		clearLodMeshes(bufferIndex);
	}

	if (flags & UpdateBufferFlags::Vertices) {
		Log::debug("update vertexbuffer: %i (type: %i)", idx, type);
		if (!state._vertexBuffer[type].update(state._vertexBufferIndex[type], verticesBuf, verticesBufSize)) {
			Log::error("Failed to update the vertex buffer");
			return false;
		}
	}

	if (flags & UpdateBufferFlags::Normals) {
		if (state._normalBufferIndex[type] != -1) {
			Log::debug("update normalbuffer: %i (type: %i)", idx, type);
			if (!state._vertexBuffer[type].update(state._normalBufferIndex[type], normalsBuf, normalsBufSize)) {
				Log::error("Failed to update the normal buffer");
				return false;
			}
		}
	}

	if (flags & UpdateBufferFlags::Indices) {
		Log::debug("update indexbuffer: %i (type: %i)", idx, type);
		if (!state._vertexBuffer[type].update(state._indexBufferIndex[type], indicesBuf, indicesBufSize)) {
			Log::error("Failed to update the index buffer");
			return false;
		}
	}
	return true;
}

void RawVolumeRenderer::setAmbientColor(const math::Vec3f &color) {
	_voxelShaderFragData.ambientcolor = color;
}

void RawVolumeRenderer::setDiffuseColor(const math::Vec3f &color) {
	_voxelShaderFragData.diffusecolor = color;
}

// Convert Euler angles (pitch, yaw, roll) to a directional vector
// Note: roll (angle.z) is unused
// Angles are expected in degrees
void RawVolumeRenderer::setSunAngle(const math::Vec3f &angle) {
	const math::Vec3f direction = sunDirectionFromAngle(angle);
	const float sunDistance = 1000.0f;
	const math::Vec3f sunPosition = direction * sunDistance;
	_shadow.setPosition(sunPosition, math::Vec3f(0.0f), math::up());
}

int RawVolumeRenderer::culledVolumeCount() const {
	int culledCount = 0;
	for (int i = 0; i < (int)_state.size(); ++i) {
		const RenderState &state = _state[i];
		if ((_useRaycast ? !state._empty : state.hasData()) && state._culled) {
			++culledCount;
		}
	}
	return culledCount;
}

uint32_t RawVolumeRenderer::indexCount(int idx, voxel::MeshType type) const {
	if (idx < 0 || idx >= (int)_state.size()) {
		return 0u;
	}
	if (type < voxel::MeshType_Opaque || type >= voxel::MeshType_Max) {
		return 0u;
	}
	return _state[idx].indices(type);
}

uint32_t RawVolumeRenderer::lodIndexCount(int idx, int lod) const {
	if (idx < 0 || idx >= (int)_state.size()) {
		return 0u;
	}
	return _state[idx].lodIndices(lod);
}

voxel::RawVolume *RawVolumeRenderer::resetVolume(const voxel::MeshStatePtr &meshState, int idx) {
	return setVolume(meshState, idx, nullptr, nullptr, nullptr, true);
}

bool RawVolumeRenderer::updateBufferForVolume(const voxel::MeshStatePtr &meshState, int idx) {
	core_trace_scoped(RawVolumeRendererUpdateBothBuffers);
	bool success = true;
	if (idx >= 0) {
		_bvh.invalidate(meshState->resolveIdx(idx));
	}
	const bool defer = bvhMode() != video::VoxelBVHMode::Disabled && !meshState->hasNormals();
	if (!updateBufferForVolume(meshState, idx, voxel::MeshType_Opaque, defer ? DeferOpaque : All)) {
		success = false;
	}
	if (!updateBufferForVolume(meshState, idx, voxel::MeshType_Transparency)) {
		success = false;
	}
	return success;
}

void RawVolumeRenderer::clear(const voxel::MeshStatePtr &meshState) {
	core_trace_scoped(RawVolumeRendererClear);
	_bvh.shutdown();
	_useBVH = false;
	meshState->clearPendingExtractions();
	const core::Buffer<int> activeSnapshot = meshState->activeIndices();
	for (int i : activeSnapshot) {
		voxel::RawVolume *old = resetVolume(meshState, i);
		if (old != nullptr && !_useRaycast) {
			updateBufferForVolume(meshState, i);
		}
	}
	meshState->resetReferences();
	meshState->clearMeshes();
	for (int i = 0; i < (int)_state.size(); ++i) {
		deleteMeshes(i);
	}
}

void RawVolumeRenderer::updatePalette(const voxel::MeshStatePtr &meshState, int idx) {
	core_trace_scoped(UpdatePalette);
	const int bufferIndex = meshState->resolveIdx(idx);
	const palette::Palette &palette = meshState->palette(bufferIndex);

	if (palette.hash() != _paletteHash) {
		_paletteHash = palette.hash();
		palette::toVec4f(palette, _voxelShaderVertData.materialcolor, _voxelShaderVertData.glowcolor);
		static_assert(lengthof(_voxelShaderVertData.materialcolor) == palette::PaletteMaxColors);
		static_assert(lengthof(_voxelShaderVertData.glowcolor) == palette::PaletteMaxColors);
	}

	const palette::NormalPalette &normalsPalette = meshState->normalsPalette(bufferIndex);
	if (normalsPalette.hash() != _normalsPaletteHash) {
		_normalsPaletteHash = normalsPalette.hash();
		_voxelShaderVertData.normals[NO_NORMAL] = math::Vec4f(1.0f, 0.0f, 0.0f, 1.0f);
		palette::toVec4f(normalsPalette, &_voxelShaderVertData.normals[NORMAL_PALETTE_OFFSET]);
		static_assert(lengthof(_voxelShaderVertData.normals) == palette::NormalPaletteMaxNormals + NORMAL_PALETTE_OFFSET);
	}
}

bool RawVolumeRenderer::uploadVertUniforms(bool paletteChanged) {
	core_trace_scoped(UploadVertUniforms);
	if (paletteChanged) {
		return _voxelData.update(_voxelShaderVertData);
	}
	// Palette/normals occupy the front of VertData; only the per-draw fields change.
	static constexpr size_t dynamicOffset = offsetof(shader::VoxelData::VertData, viewprojection);
	static constexpr size_t dynamicSize = sizeof(shader::VoxelData::VertData) - dynamicOffset;
	const uint8_t *bytes = (const uint8_t *)&_voxelShaderVertData;
	return _voxelData._vert.updateRange((intptr_t)dynamicOffset, bytes + dynamicOffset, dynamicSize);
}

void RawVolumeRenderer::updateCulling(const voxel::MeshStatePtr &meshState, int idx, const video::Camera &camera) {
	if (meshState->hidden(idx) || meshState->opacity(idx) <= 0.0f) {
		_state[idx]._culled = true;
		return;
	}
	core_trace_scoped(UpdateCulling);
	_state[idx]._culled = false;
	_state[idx]._empty = false;
	// check a potentially referenced mesh here
	const int bufferIndex = meshState->resolveIdx(idx);
	if (_useRaycast ? _rays->base(bufferIndex).empty() : !_state[bufferIndex].hasData()) {
#if 0
		if (_state[bufferIndex]._rawVolume) {
			Log::trace("No data, but volume: %i", bufferIndex);
		}
#endif
		_state[idx]._empty = true;
		return;
	}
	if (!_cullNodes->boolVal()) {
		return;
	}
	const math::Vec3f &mins = meshState->mins(idx);
	const math::Vec3f &maxs = meshState->maxs(idx);
	// Brush previews can omit bounds.
	_state[idx]._culled = mins != maxs && !camera.isVisible(mins, maxs);
}

bool RawVolumeRenderer::isVisible(const voxel::MeshStatePtr &meshState, int idx, bool hideEmpty) const {
	if (meshState->hidden(idx) || meshState->opacity(idx) <= 0.0f) {
		return false;
	}
	if (_state[idx]._culled) {
		return false;
	}
	if (hideEmpty && _state[idx]._empty) {
		return false;
	}
	return true;
}

static inline math::Vec3f centerPos(int x, int y, int z) {
	// we want the center of the voxel
	return {(float)x + 0.5f, (float)y + 0.5f, (float)z + 0.5f};
}

void RawVolumeRenderer::renderNormals(const voxel::MeshStatePtr &meshState, const RenderContext &renderContext, const video::Camera &camera) {
	if (!renderContext.renderNormals) {
		return;
	}

	core_trace_scoped(RenderNormals);
	for (int idx : meshState->activeIndices()) {
		if (!isVisible(meshState, idx)) {
			continue;
		}
		const palette::NormalPalette &normalPalette = meshState->normalsPalette(idx);
		if (normalPalette.size() == 0u) {
			continue;
		}
		if (_state[idx]._dirtyNormals) {
			_shapeBuilder.clear();
			_shapeBuilder.setColor(color::Red());
			if (const voxel::RawVolume *v = meshState->volume(idx)) {
				if (v->region().voxels() < 128 * 128 * 128) {
					const int64_t n = v->region().stride();
					_shapeBuilder.reserve(2 * n, 2 * n);
					voxelutil::visitSurfaceVolume(
						*v, [this, &normalPalette](int x, int y, int z, const voxel::Voxel &voxel) {
							const math::Vec3f &center = centerPos(x, y, z);
							uint8_t normalIndex = voxel.getNormal();
							if (normalIndex == NO_NORMAL) {
								return;
							}
							size_t normalPaletteIndex = normalIndex - NORMAL_PALETTE_OFFSET;
							if (normalPaletteIndex >= normalPalette.size()) {
								return;
							}
							const math::Vec3f &norm = normalPalette.normal3f(normalPaletteIndex);
							_shapeBuilder.line(center, center + norm * 3.0f);
						});
				} else {
					Log::debug("Don't create normals for large volumes");
				}
			}
			_shapeRenderer.createOrUpdate(_state[idx]._normalPreviewBufferIndex, _shapeBuilder);
			_state[idx]._dirtyNormals = false;
		}
		math::Mat4f model(1.0f);
		if (renderContext.applyTransforms()) {
			model = meshState->model(idx);
		}
		_shapeRenderer.render(_state[idx]._normalPreviewBufferIndex, camera, model);
	}
}

static inline float computeVoxelWorldSize(const math::Mat4f &m) {
	const float sx2 = m[0].x * m[0].x + m[0].y * m[0].y + m[0].z * m[0].z;
	const float sy2 = m[1].x * m[1].x + m[1].y * m[1].y + m[1].z * m[1].z;
	const float sz2 = m[2].x * m[2].x + m[2].y * m[2].y + m[2].z * m[2].z;
	return math::sqrt(core_max(sx2, core_max(sy2, sz2)));
}

void RawVolumeRenderer::prepareRenderFrame(const voxel::MeshStatePtr &meshState, const video::Camera &camera,
										   RenderFrame &frame, bool orderIndependentTransparency) {
	core_trace_scoped(PrepareRenderFrame);
	frame.clear();

	const core::Buffer<int> &active = meshState->activeIndices();
	const auto cullRange = [&](int start, int end) {
		for (int i = start; i < end; ++i) {
			updateCulling(meshState, active[i], camera);
		}
	};
	// Dispatching workers costs more than testing about a thousand bounds.
	if (active.size() <= 1024) {
		cullRange(0, (int)active.size());
	} else {
		app::for_parallel(0, (int)active.size(), cullRange);
	}

	const bool wasBVH = _useBVH;
	_useBVH = false;
	const video::VoxelBVHMode mode = bvhMode();
	const bool enabled = mode != video::VoxelBVHMode::Disabled && !_useRaycast;
	const voxel::SurfaceExtractionType mesher = meshState->meshMode();
	if (!enabled && _bvh.ready()) {
		_bvh.shutdown();
	}
	if (enabled && camera.polygonMode() == video::PolygonMode::Solid &&
		(mesher == voxel::SurfaceExtractionType::Binary || mesher == voxel::SurfaceExtractionType::Cubic)) {
		// Count offscreen casters too. Turning away should not trigger a full mesh upload.
		uint64_t triangles = 0;
		for (int idx : active) {
			if (!meshState->hidden(idx) && meshState->opacity(idx) >= 1.0f - 1e-5f) {
				triangles += _state[meshState->resolveIdx(idx)].opaqueIndices() / 3;
			}
		}
		const uint64_t pixels = (uint64_t)camera.size().x * camera.size().y;
		if (mode != video::VoxelBVHMode::Automatic || triangles > (wasBVH ? pixels : 2 * pixels)) {
			_useBVH = _bvh.prepare(*meshState.get(), camera.eye(), camera.viewProjectionMatrix());
		}
	}
	if (wasBVH != _useBVH) {
		for (ShadowLayer &layer : _shadowLayers) {
			layer.valid = false;
		}
	}

	core_trace_value_scoped(BuildRenderLists, active.size());
	// Visible casters must use the same surface in every cascade and the color pass.
	const bool useLod = !_hasNormals && (!_lod || _lod->boolVal());
	const math::Mat4f &proj = camera.projectionMatrix();
	const float projScaleY = 0.5f * (float)camera.size().y * math::abs(proj[1][1]);
	const bool ortho = camera.isOrthographic();
	const math::Vec3f camPos = camera.worldPosition();
	frame.lod.resize(meshState->maxSize());
	frame.opaque.reserve(active.size());
	frame.transparent.reserve(active.size());
	for (int idx : active) {
		const int bufferIndex = meshState->resolveIdx(idx);
		const float opacity = meshState->opacity(idx);
		const bool faded = opacity < 1.0f - 1e-5f;
		if (!_useRaycast && bufferIndex >= 0 && _state[bufferIndex]._pendingOpaqueIndices &&
			(!_useBVH || (faded && opacity > 0.0f))) {
			if (!updateBufferForVolume(meshState, bufferIndex, voxel::MeshType_Opaque)) {
				Log::error("Failed to upload the deferred opaque mesh at index %i", bufferIndex);
			}
		}
		if (!isVisible(meshState, idx)) {
			continue;
		}
		frame.anyVisible = true;
		const uint32_t opaqueCount = _useRaycast ? _rays->base(bufferIndex).opaque
												   : _state[bufferIndex].opaqueIndices();
		const uint32_t transparentCount = _useRaycast ? _rays->base(bufferIndex).transparent
														: _state[bufferIndex].indices(voxel::MeshType_Transparency);
		frame.lod[idx] = 0;
		if (!_useBVH && !faded && useLod && opaqueCount >= 8192u) {
			const float voxelWorldSize = computeVoxelWorldSize(meshState->model(idx));
			float pxPerVoxel = 1.0f;
			if (ortho) {
				pxPerVoxel = voxelWorldSize * projScaleY;
			} else {
				const math::Vec3f &mins = meshState->mins(idx);
				const math::Vec3f &maxs = meshState->maxs(idx);
				const math::Vec3f center = (mins + maxs) * 0.5f;
				const float halfDiag = math::length((maxs - mins) * 0.5f);
				const float dist = core_max(1.0f, math::length(center - camPos) - halfDiag);
				pxPerVoxel = (voxelWorldSize * projScaleY) / dist;
			}
			int desired = 0;
			if (pxPerVoxel < 0.20f) {
				desired = 3;
			} else if (pxPerVoxel < 0.40f) {
				desired = 2;
			} else if (pxPerVoxel < 0.80f) {
				desired = 1;
			}
			if (desired > 0) {
				frame.lod[idx] = (uint8_t)(_useRaycast ? _rays->resolveLod(*meshState.get(), bufferIndex, desired)
													  : resolveLod(meshState, bufferIndex, desired));
			}
		}

		if (!faded && opaqueCount > 0u) {
			frame.opaque.push_back(idx);
		}
		if (transparentCount > 0u || (faded && opaqueCount > 0u)) {
			frame.transparent.push_back(idx);
		}
		if (!frame.sceneHasGlow && meshState->palette(bufferIndex).hasAnyEmit()) {
			frame.sceneHasGlow = true;
		}
	}

	if (!frame.opaque.empty()) {
		app::sort_parallel(frame.opaque.begin(), frame.opaque.end(), VolumeBindSort{meshState});
	}
	if (!frame.transparent.empty()) {
		if (orderIndependentTransparency) {
			app::sort_parallel(frame.transparent.begin(), frame.transparent.end(), VolumeBindSort{meshState});
		} else {
			app::sort_parallel(frame.transparent.begin(), frame.transparent.end(),
							   VolumeDistanceSort{meshState, camera.worldPosition()});
		}
	}
}

void RawVolumeRenderer::bindDrawInstances(const DrawInstanceData *data, int count) {
	core_assert(_useMultiDraw);
	core_assert(data != nullptr && count > 0);
	const size_t bytes = (size_t)count * sizeof(DrawInstanceData);
	core_assert_always(_drawInstanceSSBO.update(data, bytes));
	core_assert_always(_drawInstanceSSBO.bind(3));
}

CORE_NO_SANITIZE_ADDRESS static void packLodMeshChunks(const core::DynamicArray<voxel::ChunkMesh> &chunks,
													   const math::Vec3f &lowerF, const math::Vec3f &maxCornerF,
													   float stepF, voxel::VoxelVertex *verticesBuf,
													   voxel::IndexType *indicesBuf) {
	voxel::VoxelVertex *vPos = verticesBuf;
	voxel::IndexType *iPos = indicesBuf;
	voxel::IndexType vOffset = 0;
	for (const voxel::ChunkMesh &cm : chunks) {
		const voxel::Mesh &m = cm.mesh[voxel::MeshType_Opaque];
		const voxel::VertexArray &verts = m.getVertexVector();
		const voxel::IndexArray &inds = m.getIndexVector();
		for (size_t k = 0; k < verts.size(); ++k) {
			voxel::VoxelVertex v = verts[k];
			v.position = math::min(lowerF + v.position * stepF, maxCornerF);
			*vPos++ = v;
		}
		for (size_t k = 0; k < inds.size(); ++k) {
			*iPos++ = inds[k] + vOffset;
		}
		vOffset += (voxel::IndexType)verts.size();
	}
}

void RawVolumeRenderer::clearLodMeshes(int idx) {
	if (idx < 0 || idx >= (int)_state.size()) {
		return;
	}
	RenderState &state = _state[idx];
	if (state._lodBuiltMask == 0u) {
		return;
	}
	for (int s = 0; s < RenderState::MaxLodLevels - 1; ++s) {
		if (state._lodVertexBufferIndex[s] != -1) {
			state._lodVertexBuffer[s].update(state._lodVertexBufferIndex[s], nullptr, 0);
			state._lodVertexBuffer[s].update(state._lodIndexBufferIndex[s], nullptr, 0);
		}
		state._lodIndexCount[s] = 0u;
	}
	state._lodBuiltMask = 0u;
}

bool RawVolumeRenderer::ensureLodMesh(const voxel::MeshStatePtr &meshState, int bufferIndex, int lod) {
	if (_hasNormals || lod < 1 || lod >= RenderState::MaxLodLevels) {
		return false;
	}
	if (bufferIndex < 0 || bufferIndex >= (int)_state.size()) {
		return false;
	}
	RenderState &state = _state[bufferIndex];
	const int slot = lod - 1;
	if ((state._lodBuiltMask & (1u << lod)) != 0u) {
		return state._lodIndexCount[slot] > 0u;
	}
	state._lodBuiltMask |= (uint8_t)(1u << lod);
	state._lodIndexCount[slot] = 0u;

	const uint32_t baseIndices = state.indices(voxel::MeshType_Opaque);
	if (baseIndices < 8192u) {
		return false;
	}
	const voxel::RawVolume *srcVol = meshState->volume(bufferIndex);
	if (srcVol == nullptr || !srcVol->valid()) {
		return false;
	}
	const voxel::Region &srcRegion = srcVol->region();
	const int step = 1 << lod;
	const int32_t sw = srcRegion.getWidthInVoxels();
	const int32_t sh = srcRegion.getHeightInVoxels();
	const int32_t sd = srcRegion.getDepthInVoxels();
	if (core_max(sw, core_max(sh, sd)) < step * 4) {
		return false;
	}

	core_trace_scoped(BuildLodMesh);
	const int32_t dw = (sw + step - 1) / step;
	const int32_t dh = (sh + step - 1) / step;
	const int32_t dd = (sd + step - 1) / step;
	voxel::RawVolume lodVol(voxel::Region(0, 0, 0, dw - 1, dh - 1, dd - 1));
	if (!lodVol.valid()) {
		return false;
	}
	voxelutil::downsampleOpaqueVolume(*srcVol, lodVol, lod);

	const palette::Palette &pal = meshState->palette(bufferIndex);
	constexpr int32_t chunkStep = 62;
	core::DynamicArray<voxel::Region> chunkRegions;
	for (int32_t cz = 0; cz < dd; cz += chunkStep) {
		const int32_t zMax = core_min(cz + chunkStep - 1, dd - 1);
		for (int32_t cy = 0; cy < dh; cy += chunkStep) {
			const int32_t yMax = core_min(cy + chunkStep - 1, dh - 1);
			for (int32_t cx = 0; cx < dw; cx += chunkStep) {
				const int32_t xMax = core_min(cx + chunkStep - 1, dw - 1);
				const voxel::Region chunkRegion(cx, cy, cz, xMax, yMax, zMax);
				if (!lodVol.isEmpty(chunkRegion)) {
					chunkRegions.push_back(chunkRegion);
				}
			}
		}
	}
	if (chunkRegions.empty()) {
		return false;
	}
	core::DynamicArray<voxel::ChunkMesh> chunks;
	chunks.reserve(chunkRegions.size());
	for (size_t i = 0; i < chunkRegions.size(); ++i) {
		chunks.emplace_back(1024, 1536, true);
	}
	auto extractRange = [&chunkRegions, &chunks, &lodVol, &pal](int start, int end) {
		for (int i = start; i < end; ++i) {
			const voxel::Region &chunkRegion = chunkRegions[i];
			voxel::SurfaceExtractionContext ctx = voxel::createContext(
				voxel::SurfaceExtractionType::Binary, &lodVol, chunkRegion, pal, chunks[i],
				chunkRegion.getLowerCorner());
			voxel::extractSurface(ctx);
		}
	};
	if (chunkRegions.size() > 1) {
		app::for_parallel(0, (int)chunkRegions.size(), extractRange);
	} else {
		extractRange(0, 1);
	}
	size_t totalVerts = 0;
	size_t totalIndices = 0;
	for (const voxel::ChunkMesh &cm : chunks) {
		totalVerts += cm.mesh[voxel::MeshType_Opaque].getNoOfVertices();
		totalIndices += cm.mesh[voxel::MeshType_Opaque].getNoOfIndices();
	}

	if (totalIndices == 0u || totalIndices >= baseIndices) {
		return false;
	}

	const size_t verticesBufSize = totalVerts * sizeof(voxel::VoxelVertex);
	const size_t indicesBufSize = totalIndices * sizeof(voxel::IndexType);
	voxel::VoxelVertex *verticesBuf = (voxel::VoxelVertex *)ensureUploadScratch(_uploadVerticesScratch, verticesBufSize);
	voxel::IndexType *indicesBuf = (voxel::IndexType *)ensureUploadScratch(_uploadIndicesScratch, indicesBufSize);
	const math::Vec3f lowerF(srcRegion.getLowerCorner());
	const math::Vec3f maxCornerF(srcRegion.getUpperCorner() + math::Vec3i(1));
	packLodMeshChunks(chunks, lowerF, maxCornerF, (float)step, verticesBuf, indicesBuf);

	if (state._lodVertexBufferIndex[slot] == -1) {
		state._lodVertexBufferIndex[slot] = state._lodVertexBuffer[slot].create();
		state._lodIndexBufferIndex[slot] = state._lodVertexBuffer[slot].create(nullptr, 0, video::BufferType::IndexBuffer);
		if (state._lodVertexBufferIndex[slot] == -1 || state._lodIndexBufferIndex[slot] == -1) {
			state._lodVertexBuffer[slot].shutdown();
			state._lodVertexBufferIndex[slot] = -1;
			state._lodIndexBufferIndex[slot] = -1;
			return false;
		}
		state._lodVertexBuffer[slot].addAttribute(getPositionVertexAttribute(
			state._lodVertexBufferIndex[slot], _voxelShader.getLocationPos(), _voxelShader.getComponentsPos()));
		state._lodVertexBuffer[slot].addAttribute(getInfoVertexAttribute(
			state._lodVertexBufferIndex[slot], _voxelShader.getLocationInfo(), _voxelShader.getComponentsInfo()));
		state._lodVertexBuffer[slot].addAttribute(getInfo2VertexAttribute(
			state._lodVertexBufferIndex[slot], _voxelShader.getLocationInfo2(), _voxelShader.getComponentsInfo2()));
	}
	video::bindVertexArray(video::InvalidId);
	if (!state._lodVertexBuffer[slot].update(state._lodVertexBufferIndex[slot], verticesBuf, verticesBufSize) ||
		!state._lodVertexBuffer[slot].update(state._lodIndexBufferIndex[slot], indicesBuf, indicesBufSize)) {
		return false;
	}
	state._lodIndexCount[slot] = (uint32_t)totalIndices;
	return true;
}

int RawVolumeRenderer::resolveLod(const voxel::MeshStatePtr &meshState, int bufferIndex, int desiredLod) {
	if (desiredLod <= 0 || _hasNormals || (_lod && !_lod->boolVal())) {
		return 0;
	}
	if (desiredLod >= RenderState::MaxLodLevels) {
		desiredLod = RenderState::MaxLodLevels - 1;
	}
	for (int l = desiredLod; l >= 1; --l) {
		if (ensureLodMesh(meshState, bufferIndex, l)) {
			return l;
		}
	}
	return 0;
}

void RawVolumeRenderer::submitMultiDraw(video::Buffer &vb) {
	const int batchCount = (int)_indirectScratch.size();
	core_trace_value_scoped(SubmitMultiDraw, batchCount);
	core_assert(batchCount > 0 && (int)_drawInstanceScratch.size() == batchCount);
	bindDrawInstances(_drawInstanceScratch.data(), batchCount);
	video::bindVertexArray(video::InvalidId);
	const size_t bytes = (size_t)batchCount * sizeof(video::DrawElementsIndirectCommand);
	core_assert_always(_indirectDrawBuffer.update(_indirectDrawBufferIdx, _indirectScratch.data(), bytes, true));
	vb.bind();
	video::bindBuffer(video::BufferType::IndirectBuffer, _indirectDrawBuffer.bufferHandle(_indirectDrawBufferIdx));
	video::multiDrawElementsIndirect(video::Primitive::Triangles, video::mapType<voxel::IndexType>(), nullptr,
									 batchCount, 0);
	video::unbindBuffer(video::BufferType::IndirectBuffer);
}

void RawVolumeRenderer::renderOpaque(const voxel::MeshStatePtr &meshState, const video::Camera &camera,
									 const core::Buffer<int> &sorted, bool depthPrepass) {
	core_trace_scoped(RenderOpaque);
	if (sorted.empty()) {
		return;
	}
	const video::PolygonMode mode = camera.polygonMode();
	const video::Face oldCullFace = video::currentCullFace();
	video::ScopedPolygonMode polygonMode(mode);

	const bool useLod = !_hasNormals && (!_lod || _lod->boolVal());
	const RenderFrame &frame = _renderFrames[_submitFrameIdx];

	_lodDrawScratch.clear();
	_lodDrawScratch.reserve(sorted.size());
	for (int idx : sorted) {
		const int bufferIndex = meshState->resolveIdx(idx);
		const RenderState &state = _state[bufferIndex];
		const uint8_t lod = frame.lod[idx];
		const video::Face face = meshState->cullFace(idx);
		if (lod != 0 || state._opaqueChunks.empty() || !_cullNodes->boolVal()) {
			_lodDrawScratch.push_back({idx, bufferIndex, lod, face, 0, state.lodIndices(lod)});
			continue;
		}
		math::Frustum local;
		const math::Mat4f &model = meshState->model(idx);
		local.updatePlanes(model, camera.viewProjectionMatrix(), video::clipDepthZeroToOne());
		math::Vec4f localEye(0.0f);
		const float det = math::det3x3(model);
		if (mode == video::PolygonMode::Solid && math::abs(det) > 1e-8f &&
			face == (det < 0.0f ? video::Face::Front : video::Face::Back)) {
			const math::Vec4f eye = camera.isOrthographic() ? math::Vec4f(-camera.forward(), 0.0f) : math::Vec4f(camera.eye(), 1.0f);
			localEye = math::inverse(model) * eye;
		}
		const size_t start = _lodDrawScratch.size();
		for (const RenderState::ChunkRange &chunk : state._opaqueChunks) {
			if (math::dot(chunk.plane, localEye) < -0.001f || !local.isVisible(chunk.mins, chunk.maxs)) {
				continue;
			}
			if (_lodDrawScratch.size() > start && _lodDrawScratch.back().firstIndex + _lodDrawScratch.back().count == chunk.first) {
				_lodDrawScratch.back().count += chunk.count;
			} else {
				_lodDrawScratch.push_back({idx, bufferIndex, lod, face, chunk.first, chunk.count});
			}
		}
	}
	if (useLod && _lodDrawScratch.size() > 1) {
		auto sortFunc = [&meshState](const LodDrawItem &a, const LodDrawItem &b) {
			const uint64_t pa = meshState->palette(a.bufferIndex).hash();
			const uint64_t pb = meshState->palette(b.bufferIndex).hash();
			if (pa != pb) {
				return pa < pb;
			}
			if (a.bufferIndex != b.bufferIndex) {
				return a.bufferIndex < b.bufferIndex;
			}
			if (a.lod != b.lod) {
				return a.lod < b.lod;
			}
			return a.cullFace < b.cullFace;
		};
		core::sort(_lodDrawScratch.begin(), _lodDrawScratch.end(), sortFunc);
	}

	_voxelShaderVertData.viewprojection = camera.viewProjectionMatrix();
	_voxelShaderVertData.vertrenderoutline = _renderOutline->intVal();
	_voxelShaderVertData.shownormals = _renderNormals->intVal();

	{
		core_trace_scoped(OpaqueBindUniformBlocks);
		if (_voxelNormShader.isActive()) {
			core_assert_always(_voxelNormShader.setFrag(_voxelData.getFragUniformBuffer()));
			core_assert_always(_voxelNormShader.setVert(_voxelData.getVertUniformBuffer()));
		} else {
			core_assert_always(_voxelShader.setFrag(_voxelData.getFragUniformBuffer()));
			core_assert_always(_voxelShader.setVert(_voxelData.getVertUniformBuffer()));
		}
	}

	// Draw near occluders first without disturbing the palette batches or coplanar ties in the color pass.
	if (depthPrepass) {
		core_trace_scoped(OpaqueDepthPrepass);
		_depthDrawScratch.clear();
		_depthDrawScratch.append(_lodDrawScratch);
		const math::Vec3f forward = camera.forward();
		const auto depth = [&meshState, forward](int idx) {
			return math::dot(meshState->centerPos(idx, false), forward);
		};
		core::sort(_depthDrawScratch.begin(), _depthDrawScratch.end(), [&depth](const LodDrawItem &a, const LodDrawItem &b) {
			return depth(a.idx) < depth(b.idx);
		});
		_depthShader.activate();
		core_assert_always(_depthShader.setVert(_voxelData.getVertUniformBuffer()));
		video::colorMask(false, false, false, false);
		drawOpaque(meshState, _depthDrawScratch, true);
		video::colorMask(true, true, true, true);
		_depthShader.deactivate();
		video::useProgram(_voxelNormShader.isActive() ? _voxelNormShader.handle() : _voxelShader.handle());
	}
	drawOpaque(meshState, _lodDrawScratch, false);
	video::cullFace(oldCullFace);
}

void RawVolumeRenderer::drawOpaque(const voxel::MeshStatePtr &meshState, const core::Buffer<LodDrawItem> &draws,
								   bool depthOnly) {
	uint64_t lastPaletteHash = _paletteHash;
	uint32_t lastNormalsHash = _normalsPaletteHash;

	core_trace_value_scoped(OpaqueDrawLoop, draws.size());
	if (!_useMultiDraw) {
		for (const LodDrawItem &item : draws) {
			const int idx = item.idx;
			const int bufferIndex = item.bufferIndex;
			const int lod = item.lod;
			const uint32_t indices = _state[bufferIndex].lodIndices(lod);

			if (!depthOnly) {
				updatePalette(meshState, bufferIndex);
			}
			const bool paletteChanged = lastPaletteHash != _paletteHash || lastNormalsHash != _normalsPaletteHash;
			lastPaletteHash = _paletteHash;
			lastNormalsHash = _normalsPaletteHash;

			_voxelShaderVertData.model = meshState->model(idx);
			_voxelShaderVertData.gray = meshState->grayed(idx);
			_voxelShaderVertData.locked = meshState->locked(idx);
			_voxelShaderVertData.opacity = meshState->opacity(idx);
			_voxelShaderVertData.usedrawinstances = 0;
			core_assert_always(uploadVertUniforms(paletteChanged));

			video::cullFace(item.cullFace);
			_state[bufferIndex].opaqueBuffer(lod).bind();
			video::drawElements<voxel::IndexType>(video::Primitive::Triangles, indices);
		}
		video::bindVertexArray(video::InvalidId);
		return;
	}

	const auto packed = [&](const LodDrawItem &item) {
		return !_hasNormals && item.lod == 0 && (size_t)item.bufferIndex < _geometryRanges.size() &&
			   _geometryRanges[item.bufferIndex].baseVertex >= 0;
	};
	const int n = (int)draws.size();
	int i = 0;
	while (i < n) {
		const LodDrawItem &first = draws[i];
		const int firstIdx = first.idx;
		const int bufferIndex = first.bufferIndex;
		const int lod = first.lod;
		const uint32_t indexCount = first.count;
		const video::Face cullFace = first.cullFace;
		const uint64_t runPaletteHash = depthOnly ? 0 : meshState->palette(bufferIndex).hash();
		const uint32_t runNormalsHash = depthOnly ? 0 : meshState->normalsPalette(bufferIndex).hash();

		int j = i + 1;
		for (; j < n; ++j) {
			const LodDrawItem &it = draws[j];
			if (it.cullFace != cullFace || it.lod != lod ||
				(it.bufferIndex != bufferIndex && !(packed(first) && packed(it)))) {
				break;
			}
			if (!depthOnly && (meshState->palette(it.bufferIndex).hash() != runPaletteHash ||
							   meshState->normalsPalette(it.bufferIndex).hash() != runNormalsHash)) {
				break;
			}
		}
		const int batchCount = j - i;

		if (!depthOnly) {
			updatePalette(meshState, bufferIndex);
		}
		const bool paletteChanged = lastPaletteHash != _paletteHash || lastNormalsHash != _normalsPaletteHash;
		lastPaletteHash = _paletteHash;
		lastNormalsHash = _normalsPaletteHash;
		video::cullFace(cullFace);

		if (batchCount == 1) {
			// Unique mesh: keep the cheap UBO path. MCA/voxedit almost never batch.
			_voxelShaderVertData.model = meshState->model(firstIdx);
			_voxelShaderVertData.gray = meshState->grayed(firstIdx);
			_voxelShaderVertData.locked = meshState->locked(firstIdx);
			_voxelShaderVertData.opacity = meshState->opacity(firstIdx);
			_voxelShaderVertData.usedrawinstances = 0;
			core_assert_always(uploadVertUniforms(paletteChanged));
			_state[bufferIndex].opaqueBuffer(lod).bind();
			video::drawElements<voxel::IndexType>(video::Primitive::Triangles, indexCount,
				(void *)((uintptr_t)first.firstIndex * sizeof(voxel::IndexType)));
		} else {
			_voxelShaderVertData.usedrawinstances = 1;
			core_assert_always(uploadVertUniforms(paletteChanged));
			{
				core_trace_value_scoped(FillDrawInstances, batchCount);
				_drawInstanceScratch.clear();
				_drawInstanceScratch.reserve(batchCount);
				_indirectScratch.clear();
				_indirectScratch.reserve(batchCount);
				for (int k = i; k < j; ++k) {
					const LodDrawItem &item = draws[k];
					const int idx = item.idx;
					video::DrawElementsIndirectCommand cmd;
					cmd.count = item.count;
					cmd.firstIndex = item.firstIndex;
					if (packed(item)) {
						const GeometryRange &range = _geometryRanges[item.bufferIndex];
						cmd.firstIndex += range.firstIndex;
						cmd.baseVertex = range.baseVertex;
					}
					_indirectScratch.push_back(cmd);
					DrawInstanceData inst;
					inst.model = meshState->model(idx);
					inst.gray = meshState->grayed(idx) ? 1 : 0;
					inst.locked = meshState->locked(idx) ? 1 : 0;
					inst.opacity = meshState->opacity(idx);
					inst.pad = 0;
					_drawInstanceScratch.push_back(inst);
				}
			}
			submitMultiDraw(packed(first) ? _sharedGeometry : _state[bufferIndex].opaqueBuffer(lod));
		}
		i = j;
	}

	video::bindVertexArray(video::InvalidId);
}

void RawVolumeRenderer::prepareSharedGeometry(const voxel::MeshStatePtr &meshState) {
	if (!_useMultiDraw || !video::hasFeature(video::Feature::InstancedArrays)) {
		return;
	}
	// A single changed caster can draw from its own buffer without copying the whole batch.
	const size_t updates = _geometryUpdates;
	_geometryUpdates = 0u;
	if (_geometryRanges.size() == _state.size() && (updates == 0u || (updates == 1u && _sharedGeometry.attributes() > 0))) {
		return;
	}
	core_trace_scoped(PrepareSharedGeometry);
	_geometryRanges.clear();
	_geometryRanges.resize(_state.size());
	// Keep large terrain meshes in their own buffers and bound duplicate GPU storage.
	constexpr size_t maxBytes = 8 * 1024 * 1024;
	constexpr voxel::MeshType type = voxel::MeshType_Opaque;
	size_t vertices = 0;
	size_t indices = 0;
	core::Buffer<int> packed;
	for (int idx : meshState->activeIndices()) {
		const int source = meshState->resolveIdx(idx);
		if ((size_t)source >= _state.size() || _state[source].indices(type) == 0u) {
			continue;
		}
		GeometryRange &range = _geometryRanges[source];
		if (range.baseVertex >= 0) {
			continue;
		}
		const RenderState &state = _state[source];
		const video::Buffer &buf = state._vertexBuffer[type];
		const size_t vb = buf.size(state._vertexBufferIndex[type]);
		const size_t ib = buf.size(state._indexBufferIndex[type]);
		if (!vb || !ib || vb + ib > 256 * 1024 || vertices + indices + vb + ib > maxBytes) {
			continue;
		}
		range.baseVertex = (int32_t)(vertices / sizeof(voxel::VoxelVertex));
		range.firstIndex = (uint32_t)(indices / sizeof(voxel::IndexType));
		vertices += vb;
		indices += ib;
		packed.push_back(source);
	}
	if (packed.size() < 2) {
		if (!packed.empty()) {
			_geometryRanges[packed.front()] = {};
		}
		return;
	}
	video::bindVertexArray(video::InvalidId);
	if (_sharedGeometry.attributes() == 0) {
		if (_sharedGeometry.create() < 0 ||
			_sharedGeometry.create(nullptr, 0, video::BufferType::IndexBuffer) < 0 ||
			!_sharedGeometry.addAttribute(getPositionVertexAttribute(0, _shadowMapShader.getLocationPos(),
																	 _shadowMapShader.getComponentsPos())) ||
			(!_hasNormals && (!_sharedGeometry.addAttribute(getInfoVertexAttribute(
				0, _voxelShader.getLocationInfo(), _voxelShader.getComponentsInfo())) ||
				!_sharedGeometry.addAttribute(getInfo2VertexAttribute(
				0, _voxelShader.getLocationInfo2(), _voxelShader.getComponentsInfo2()))))) {
			_sharedGeometry.shutdown();
			_geometryRanges.clear();
			_geometryRanges.resize(_state.size());
			return;
		}
	}
	if (!_sharedGeometry.update(0, nullptr, vertices, true) || !_sharedGeometry.update(1, nullptr, indices, true)) {
		_geometryRanges.clear();
		_geometryRanges.resize(_state.size());
		return;
	}
	for (int source : packed) {
		const RenderState &state = _state[source];
		const video::Buffer &buf = state._vertexBuffer[type];
		const int vb = state._vertexBufferIndex[type];
		const int ib = state._indexBufferIndex[type];
		GeometryRange &range = _geometryRanges[source];
		if (!video::copyBufferSubData(buf.bufferHandle(vb), 0, _sharedGeometry.bufferHandle(0),
									  range.baseVertex * sizeof(voxel::VoxelVertex), buf.size(vb)) ||
			!video::copyBufferSubData(buf.bufferHandle(ib), 0, _sharedGeometry.bufferHandle(1),
									  range.firstIndex * sizeof(voxel::IndexType), buf.size(ib))) {
			range = {};
		}
	}
}

void RawVolumeRenderer::renderLocalShadows(const voxel::MeshStatePtr &meshState) {
	if (_localDepth.handle() == video::InvalidId) {
		if (!_localDepth.init(video::defaultDepthBufferConfig(math::Vec2i(256), LocalLayers))) {
			_localDepth.shutdown();
			_voxelShaderFragData.localShadowMask = 0;
			return;
		}
	}
	static const math::Vec3f axes[] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
	math::Mat4f projections[LocalLayers];
	int layers = 0;
	for (int i = 0; i < _voxelShaderFragData.sceneLightCount; ++i) {
		if (!(_voxelShaderFragData.localShadowMask & (1u << i))) {
			continue;
		}
		const math::Vec4f &light = _voxelShaderFragData.sceneLightData[i * 3];
		const math::Vec3f pos(light);
		const float fov = math::radians(90.0f);
		const math::Mat4f projection = video::clipDepthZeroToOne()
			? math::perspectiveFovRH_ZO(fov, 1.0f, 1.0f, 0.1f, light.w)
			: math::perspectiveFovRH_NO(fov, 1.0f, 1.0f, 0.1f, light.w);
		for (const math::Vec3f &axis : axes) {
			const math::Vec3f up = axis.y == 0 ? math::Vec3f(0, 1, 0) : math::Vec3f(0, 0, 1);
			projections[layers++] = projection * math::lookAt(pos, pos + axis, up);
		}
	}
	const auto prepare = [this, &meshState](int layer, const math::Mat4f &projection) {
		return prepareShadowLayer(meshState, SunLayers + layer, projection);
	};
	const auto draw = [this, &meshState](int layer, const math::Mat4f &projection) {
		renderShadowLayer(meshState, SunLayers + layer, projection);
		return true;
	};
	Shadow::renderLayers(_localDepth, projections, layers, draw, true, prepare);
}

bool RawVolumeRenderer::prepareShadowLayer(const voxel::MeshStatePtr &meshState, int layer,
										   const math::Mat4f &lightViewProjection) {
	core_trace_scoped(PrepareShadowLayer);
	math::Frustum frustum;
	frustum.updatePlanes(math::Mat4f::identity(), lightViewProjection, video::clipDepthZeroToOne());
	const bool useLod = !_useBVH && !_useRaycast && layer < SunLayers && !_hasNormals && (!_lod || _lod->boolVal());
	const math::Vec2i shadowDim = _shadow.dimension();
	const math::Vec3f row0(lightViewProjection[0][0], lightViewProjection[1][0], lightViewProjection[2][0]);
	const math::Vec3f row1(lightViewProjection[0][1], lightViewProjection[1][1], lightViewProjection[2][1]);
	const float texelsPerWorldUnit =
		0.5f * (float)core_max(shadowDim.x, shadowDim.y) * core_max(math::length(row0), math::length(row1));

	_lodDrawScratch.clear();
	_lodDrawScratch.reserve(_shadowCasterScratch.size());
	for (int idx : _shadowCasterScratch) {
		if (!frustum.isVisible(meshState->mins(idx), meshState->maxs(idx))) {
			continue;
		}
		const int bufferIndex = meshState->resolveIdx(idx);
		int lod = _useRaycast && !_state[idx]._culled ? _renderFrames[_submitFrameIdx].lod[idx] : 0;
		if (useLod && texelsPerWorldUnit > 0.0f) {
			const math::Vec3f &mins = meshState->mins(idx);
			const math::Vec3f &maxs = meshState->maxs(idx);
			if (math::length(maxs - mins) * texelsPerWorldUnit < 1.5f) {
				continue;
			}
			if (!_state[idx]._culled) {
				lod = _renderFrames[_submitFrameIdx].lod[idx];
			} else if (_state[bufferIndex].indices(voxel::MeshType_Opaque) >= 8192u) {
				const float texelsPerVoxel = computeVoxelWorldSize(meshState->model(idx)) * texelsPerWorldUnit;
				int desired = 0;
				if (texelsPerVoxel < 0.22f) {
					desired = 3;
				} else if (texelsPerVoxel < 0.45f) {
					desired = 2;
				} else if (texelsPerVoxel < 0.90f) {
					desired = 1;
				}
				if (desired > 0) {
					lod = resolveLod(meshState, bufferIndex, desired);
				}
			}
		}
		_lodDrawScratch.push_back({idx, bufferIndex, (uint8_t)lod, meshState->cullFace(idx)});
	}
	ShadowLayer &cache = _shadowLayers[layer];
	const bool sameProjection = cache.valid && cache.projection == lightViewProjection;
	const size_t previous = sameProjection ? cache.casters.size() : 0;
	bool changed = !sameProjection || previous != _lodDrawScratch.size();
	const bool hasBackground = cache.action != ShadowLayer::Background::None;
	bool reusable = !changed && hasBackground;
	cache.casters.resize(_lodDrawScratch.size());
	for (size_t i = 0; i < _lodDrawScratch.size(); ++i) {
		const LodDrawItem &item = _lodDrawScratch[i];
		const math::Mat4f &model = meshState->model(item.idx);
		ShadowCaster &prev = cache.casters[i];
		if (i >= previous || prev.source != item.bufferIndex || prev.lod != item.lod ||
			prev.face != item.cullFace || prev.model != model) {
			if (i < previous && prev.cached) {
				reusable = false;
			}
			prev = {model, item.bufferIndex, item.lod, item.cullFace, false};
			changed = true;
		} else if (!hasBackground) {
			// Once built, the background must keep exactly the same set of casters.
			prev.cached = true;
		}
	}
	cache.projection = lightViewProjection;
	cache.valid = true;
	if (!changed) {
		return false;
	}
	cache.action = reusable ? ShadowLayer::Background::Restore : ShadowLayer::Background::None;
	if (!reusable && sameProjection && !_useRaycast && !_useBVH) {
		// Estimate the cost of a full depth copy against the number of unchanged triangles.
		uint64_t indices = 0;
		for (const ShadowCaster &caster : cache.casters) {
			if (caster.cached) {
				indices += _state[caster.source].lodIndices(caster.lod);
			}
		}
		const math::Vec2i dim = layer < SunLayers ? shadowDim : _localDepth.dimension();
		constexpr uint64_t texelsPerTriangle = 24;
		if (indices / 3 * texelsPerTriangle > (uint64_t)dim.x * dim.y) {
			cache.action = ShadowLayer::Background::Build;
		}
	}
	return true;
}

void RawVolumeRenderer::renderShadowLayer(const voxel::MeshStatePtr &meshState, int layer, const math::Mat4f &projection) {
	ShadowLayer &cache = _shadowLayers[layer];
	if (cache.action != ShadowLayer::Background::None) {
		video::FrameBuffer &target = layer < SunLayers ? _shadow.depthBuffer() : _localDepth;
		const math::Vec2i dim = target.dimension();
		if (!cache.background) {
			cache.background = new video::FrameBuffer();
			video::FrameBufferConfig config;
			config.dimension(dim).depthTexture(true).depthTextureFormat(video::TextureFormat::D32F);
			if (!cache.background->init(config)) {
				cache.background->shutdown();
				cache.background = nullptr;
				cache.action = ShadowLayer::Background::None;
				renderShadowVolumes(meshState, projection);
				return;
			}
		}
		// Restore the unchanged casters first, then depth-test the remaining casters against them.
		_depthDrawScratch.clear();
		size_t fixed = 0;
		for (size_t i = 0; i < _lodDrawScratch.size(); ++i) {
			if (!cache.casters[i].cached) {
				_depthDrawScratch.push_back(_lodDrawScratch[i]);
			} else if (cache.action == ShadowLayer::Background::Build) {
				_lodDrawScratch[fixed++] = _lodDrawScratch[i];
			}
		}
		if (cache.action == ShadowLayer::Background::Build) {
			_lodDrawScratch.resize(fixed);
			renderShadowVolumes(meshState, projection);
			video::blitFramebuffer(target.handle(), cache.background->handle(), video::ClearFlag::Depth, dim.x, dim.y);
		} else {
			video::blitFramebuffer(cache.background->handle(), target.handle(), video::ClearFlag::Depth, dim.x, dim.y);
		}
		_lodDrawScratch.clear();
		_lodDrawScratch.append(_depthDrawScratch);
	}
	renderShadowVolumes(meshState, projection);
}

void RawVolumeRenderer::renderShadowVolumes(const voxel::MeshStatePtr &meshState,
											const math::Mat4f &lightViewProjection) {
	core_trace_scoped(RenderShadowVolumes);
	if (_useBVH) {
		_bvh.drawShadow(lightViewProjection);
		return;
	}
	if (_useRaycast) {
		_sortBeforeRenderScratch.clear();
		for (const LodDrawItem &item : _lodDrawScratch) {
			_sortBeforeRenderScratch.push_back(item.idx);
		}
		drawRays(meshState, _sortBeforeRenderScratch, lightViewProjection, RaycastRenderer::Pass::Shadow);
		return;
	}
	video::ScopedShader scoped(_shadowMapShader);
	const bool useLod = !_hasNormals && (!_lod || _lod->boolVal());
	if (_lodDrawScratch.empty()) {
		return;
	}
	if (useLod && _lodDrawScratch.size() > 1) {
		auto sortFunc = [](const LodDrawItem &a, const LodDrawItem &b) {
			if (a.cullFace != b.cullFace) {
				return a.cullFace < b.cullFace;
			}
			if (a.bufferIndex != b.bufferIndex) {
				return a.bufferIndex < b.bufferIndex;
			}
			return a.lod < b.lod;
		};
		core::sort(_lodDrawScratch.begin(), _lodDrawScratch.end(), sortFunc);
	}

	const bool instanced = _useMultiDraw && video::hasFeature(video::Feature::InstancedArrays);
	alignas(16) shader::ShadowmapData::BlockData var{};
	var.lightviewprojection = lightViewProjection;
	var.usedrawinstances = instanced ? 1 : 0;
	core_assert_always(_shadowMapShader.setBlock(_shadowMapUniformBlock.getBlockUniformBuffer()));
	if (instanced) {
		{
			core_trace_value_scoped(ShadowUploadInstances, _lodDrawScratch.size());
			// Upload all cascade transforms once; each mesh run selects its range by offset.
			_drawInstanceScratch.clear();
			_drawInstanceScratch.reserve(_lodDrawScratch.size());
			for (const LodDrawItem &item : _lodDrawScratch) {
				DrawInstanceData instance{};
				instance.model = meshState->model(item.idx);
				_drawInstanceScratch.push_back(instance);
			}
			bindDrawInstances(_drawInstanceScratch.data(), (int)_drawInstanceScratch.size());
			core_assert_always(_shadowMapUniformBlock.update(var));
		}
		core_trace_scoped(ShadowBuildIndirect);
		_indirectScratch.clear();
		for (size_t i = 0; i < _lodDrawScratch.size();) {
			const LodDrawItem &first = _lodDrawScratch[i];
			size_t end = i + 1;
			while (end < _lodDrawScratch.size() && _lodDrawScratch[end].bufferIndex == first.bufferIndex &&
				   _lodDrawScratch[end].lod == first.lod && _lodDrawScratch[end].cullFace == first.cullFace) {
				++end;
			}
			video::DrawElementsIndirectCommand cmd{};
			cmd.count = _state[first.bufferIndex].lodIndices(first.lod);
			const GeometryRange &range = _geometryRanges[first.bufferIndex];
			if (first.lod == 0 && range.baseVertex >= 0) {
				cmd.baseVertex = range.baseVertex;
				cmd.firstIndex = range.firstIndex;
			}
			cmd.instanceCount = (uint32_t)(end - i);
			cmd.baseInstance = (uint32_t)i;
			_indirectScratch.push_back(cmd);
			i = end;
		}
		video::bindVertexArray(video::InvalidId);
		core_assert_always(_indirectDrawBuffer.update(_indirectDrawBufferIdx, _indirectScratch.data(),
			_indirectScratch.size() * sizeof(video::DrawElementsIndirectCommand), true));
		video::bindBuffer(video::BufferType::IndirectBuffer, _indirectDrawBuffer.bufferHandle(_indirectDrawBufferIdx));
	}
	core_trace_value_scoped(ShadowDrawRuns, _lodDrawScratch.size());
	const video::Face oldCullFace = video::currentCullFace();
	if (instanced) {
		const auto geometry = [&](const LodDrawItem &item) -> video::Buffer & {
			if (item.lod == 0 && _geometryRanges[item.bufferIndex].baseVertex >= 0) {
				return _sharedGeometry;
			}
			return _state[item.bufferIndex].opaqueBuffer(item.lod);
		};
		for (size_t i = 0; i < _indirectScratch.size();) {
			const LodDrawItem &first = _lodDrawScratch[_indirectScratch[i].baseInstance];
			video::Buffer &buffer = geometry(first);
			size_t end = i + 1;
			while (end < _indirectScratch.size()) {
				const LodDrawItem &next = _lodDrawScratch[_indirectScratch[end].baseInstance];
				if (next.cullFace != first.cullFace || &geometry(next) != &buffer) {
					break;
				}
				++end;
			}
			buffer.bind();
			video::cullFace(first.cullFace);
			video::multiDrawElementsIndirect(video::Primitive::Triangles, video::mapType<voxel::IndexType>(),
				(const void *)(i * sizeof(video::DrawElementsIndirectCommand)), (int)(end - i), 0);
			i = end;
		}
		video::unbindBuffer(video::BufferType::IndirectBuffer);
	} else {
		for (const LodDrawItem &item : _lodDrawScratch) {
			var.model = meshState->model(item.idx);
			core_assert_always(_shadowMapUniformBlock.update(var));
			RenderState &state = _state[item.bufferIndex];
			state.opaqueBuffer(item.lod).bind();
			video::cullFace(item.cullFace);
			video::drawElements<voxel::IndexType>(video::Primitive::Triangles, state.lodIndices(item.lod));
		}
	}
	video::bindVertexArray(video::InvalidId);
	video::cullFace(oldCullFace);
}

void RawVolumeRenderer::renderTransparency(const voxel::MeshStatePtr &meshState, RenderContext &renderContext,
										   const video::Camera &camera, const core::Buffer<int> &sorted) {
	core_trace_scoped(RenderTransparency);
	if (sorted.empty()) {
		return;
	}
	const video::PolygonMode mode = camera.polygonMode();
	video::ScopedState scopedBlendTrans(video::State::Blend, true);
	video::ScopedState scopedDepthWrite(video::State::DepthMask, false);
	video::ScopedPolygonMode polygonMode(mode);
	_voxelShaderVertData.viewprojection = camera.viewProjectionMatrix();
	_voxelShaderVertData.vertrenderoutline = _renderOutline->intVal();
	_voxelShaderVertData.shownormals = _renderNormals->intVal();

	if (_voxelNormShader.isActive()) {
		core_assert_always(_voxelNormShader.setFrag(_voxelData.getFragUniformBuffer()));
		core_assert_always(_voxelNormShader.setVert(_voxelData.getVertUniformBuffer()));
	} else {
		core_assert_always(_voxelShader.setFrag(_voxelData.getFragUniformBuffer()));
		core_assert_always(_voxelShader.setVert(_voxelData.getVertUniformBuffer()));
	}

	uint64_t lastPaletteHash = _paletteHash;
	uint32_t lastNormalsHash = _normalsPaletteHash;
	for (int idx : sorted) {
		const int bufferIndex = meshState->resolveIdx(idx);
		const float opacity = meshState->opacity(idx);
		const bool faded = opacity < 1.0f - 1e-5f;
		updatePalette(meshState, idx);
		const bool paletteChanged = lastPaletteHash != _paletteHash || lastNormalsHash != _normalsPaletteHash;
		lastPaletteHash = _paletteHash;
		lastNormalsHash = _normalsPaletteHash;

		_voxelShaderVertData.model = meshState->model(idx);
		_voxelShaderVertData.gray = meshState->grayed(idx);
		_voxelShaderVertData.locked = meshState->locked(idx);
		_voxelShaderVertData.opacity = opacity;
		_voxelShaderVertData.usedrawinstances = 0;
		core_assert_always(uploadVertUniforms(paletteChanged));

		video::ScopedFaceCull scopedFaceCull(meshState->cullFace(idx));

		if (faded) {
			const uint32_t opaqueIndices = _state[bufferIndex].indices(voxel::MeshType_Opaque);
			if (opaqueIndices > 0u) {
				video::ScopedBuffer scopedBuf(_state[bufferIndex]._vertexBuffer[voxel::MeshType_Opaque]);
				core_assert_always(scopedBuf.success());
				video::drawElements<voxel::IndexType>(video::Primitive::Triangles, opaqueIndices);
			}
		}

		const uint32_t transparentIndices = _state[bufferIndex].indices(voxel::MeshType_Transparency);
		if (transparentIndices > 0u) {
			video::ScopedBuffer scopedBuf(_state[bufferIndex]._vertexBuffer[voxel::MeshType_Transparency]);
			core_assert_always(scopedBuf.success());
			video::drawElements<voxel::IndexType>(video::Primitive::Triangles, transparentIndices);
		}
	}
}

void RawVolumeRenderer::renderTransparencyOIT(const voxel::MeshStatePtr &meshState, RenderContext &renderContext,
											  const video::Camera &camera, const core::Buffer<int> &volumes) {
	core_trace_scoped(RenderTransparencyOIT);
	if (volumes.empty()) {
		return;
	}

	const video::Id mainFbo = video::currentFramebuffer();
	int viewport[4];
	video::getViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
	const math::Vec2i &dim = renderContext.oitFrameBuffer.dimension();

	if (mainFbo != renderContext.displayFrameBuffer().handle()) {
		video::blitFramebuffer(mainFbo, renderContext.oitFrameBuffer.handle(), video::ClearFlag::Depth, dim.x, dim.y);
		video::bindFramebuffer(mainFbo);
	}

	renderContext.oitFrameBuffer.bind(false);
	const video::FrameBufferAttachment color01[] = {video::FrameBufferAttachment::Color0,
													video::FrameBufferAttachment::Color1};
	video::drawBuffers(2, color01);
	const math::Vec4f oldClearColor = video::currentClearColor();
	video::clearColor(math::Vec4f(0.0f));
	video::clear(video::ClearFlag::Color);
	video::clearColor(oldClearColor);

	const video::PolygonMode mode = camera.polygonMode();
	video::ScopedBlendMode scopedBlend(video::BlendMode::One, video::BlendMode::One, video::BlendEquation::Add);
	video::ScopedState scopedDepthWrite(video::State::DepthMask, false);
	video::ScopedPolygonMode polygonMode(mode);
	_voxelShaderVertData.viewprojection = camera.viewProjectionMatrix();
	_voxelShaderVertData.vertrenderoutline = _renderOutline->intVal();
	_voxelShaderVertData.shownormals = _renderNormals->intVal();

	if (_useRaycast) {
		drawRays(meshState, volumes, camera.viewProjectionMatrix(), RaycastRenderer::Pass::Oit);
	} else {
		drawOitMeshes(meshState, volumes);
	}
	renderContext.oitFrameBuffer.unbind();
	video::bindFramebuffer(mainFbo);
	video::viewport(viewport[0], viewport[1], viewport[2], viewport[3]);
}

void RawVolumeRenderer::drawOitMeshes(const voxel::MeshStatePtr &meshState, const core::Buffer<int> &volumes) {
	if (_useBVH && _bvh.oit().isActive()) {
		core_assert_always(_bvh.oit().setFrag(_voxelData.getFragUniformBuffer()));
		core_assert_always(_bvh.oit().setVert(_voxelData.getVertUniformBuffer()));
		core_assert_always(_bvh.oit().setTree(_bvh.tree()));
		_bvh.bindShadowTextures();
	} else if (_voxelNormOitShader.isActive()) {
		core_assert_always(_voxelNormOitShader.setFrag(_voxelData.getFragUniformBuffer()));
		core_assert_always(_voxelNormOitShader.setVert(_voxelData.getVertUniformBuffer()));
	} else {
		core_assert_always(_voxelOitShader.setFrag(_voxelData.getFragUniformBuffer()));
		core_assert_always(_voxelOitShader.setVert(_voxelData.getVertUniformBuffer()));
	}

	uint64_t lastPaletteHash = _paletteHash;
	uint32_t lastNormalsHash = _normalsPaletteHash;
	for (int idx : volumes) {
		const int bufferIndex = meshState->resolveIdx(idx);
		const float opacity = meshState->opacity(idx);
		const bool faded = opacity < 1.0f - 1e-5f;
		updatePalette(meshState, idx);
		const bool paletteChanged = lastPaletteHash != _paletteHash || lastNormalsHash != _normalsPaletteHash;
		lastPaletteHash = _paletteHash;
		lastNormalsHash = _normalsPaletteHash;

		_voxelShaderVertData.model = meshState->model(idx);
		_voxelShaderVertData.gray = meshState->grayed(idx);
		_voxelShaderVertData.locked = meshState->locked(idx);
		_voxelShaderVertData.opacity = opacity;
		_voxelShaderVertData.usedrawinstances = 0;
		core_assert_always(uploadVertUniforms(paletteChanged));

		video::ScopedFaceCull scopedFaceCull(meshState->cullFace(idx));

		if (faded) {
			const uint32_t opaqueIndices = _state[bufferIndex].indices(voxel::MeshType_Opaque);
			if (opaqueIndices > 0u) {
				video::ScopedBuffer scopedBuf(_state[bufferIndex]._vertexBuffer[voxel::MeshType_Opaque]);
				core_assert_always(scopedBuf.success());
				video::drawElements<voxel::IndexType>(video::Primitive::Triangles, opaqueIndices);
			}
		}

		const uint32_t transparentIndices = _state[bufferIndex].indices(voxel::MeshType_Transparency);
		if (transparentIndices > 0u) {
			video::ScopedBuffer scopedBuf(_state[bufferIndex]._vertexBuffer[voxel::MeshType_Transparency]);
			core_assert_always(scopedBuf.success());
			video::drawElements<voxel::IndexType>(video::Primitive::Triangles, transparentIndices);
		}
	}
}

void RawVolumeRenderer::drawRays(const voxel::MeshStatePtr &meshState, const core::Buffer<int> &sorted,
								 const math::Mat4f &projection, RaycastRenderer::Pass pass) {
	if (sorted.empty()) {
		return;
	}
	video::ScopedState cull(video::State::CullFace, false);
	video::ScopedPolygonMode mode(video::PolygonMode::Solid);
	const video::Id previous = video::getProgram();
	const bool shadow = pass == RaycastRenderer::Pass::Shadow;
	const bool useLod = shadow || pass == RaycastRenderer::Pass::Solid;
	const math::Mat4f inv = math::inverse(projection);
	_rays->begin(pass, _voxelData.getFragUniformBuffer());
	if (!shadow) {
		core_assert_always(_shadow.bind(video::TextureUnit::Two));
		core_assert_always(video::bindTexture(video::TextureUnit::Six,
			_voxelShaderFragData.localShadowMask ? _localDepth : _shadow.depthBuffer(), video::FrameBufferAttachment::Depth));
	}
	_voxelShaderVertData.viewprojection = projection;
	_voxelShaderVertData.vertrenderoutline = _renderOutline->intVal();
	_voxelShaderVertData.shownormals = _renderNormals->intVal();
	const auto lodFor = [&](int idx) {
		return useLod && !_state[idx]._culled ? _renderFrames[_submitFrameIdx].lod[idx] : 0;
	};
	const int batchSize = video::hasFeature(video::Feature::InstancedArrays) ? lengthof(shader::RaycastData::RayData::project) : 1;
	for (int i = 0; i < (int)sorted.size();) {
		const int idx = sorted[i];
		const int lod = lodFor(idx);
		const int source = meshState->resolveIdx(idx);
		int count = 1;
		while (count < batchSize && i + count < (int)sorted.size() &&
			   meshState->resolveIdx(sorted[i + count]) == source && lodFor(sorted[i + count]) == lod) {
			++count;
		}
		const uint64_t paletteHash = _paletteHash;
		const uint32_t normalsHash = _normalsPaletteHash;
		if (!shadow) {
			updatePalette(meshState, source);
		}
		const bool changed = i == 0 || paletteHash != _paletteHash || normalsHash != _normalsPaletteHash;
		_rays->draw(pass, *meshState.get(), sorted.data() + i, count, lod, projection, inv, _voxelShaderVertData, changed);
		i += count;
	}
	_rays->end(pass);
	video::useProgram(previous);
}

// Outside the projected transparent volumes both OIT attachments are clear.
static bool transparencyBounds(const voxel::MeshState &state, const core::Buffer<int> &volumes,
							   const math::Mat4f &viewProjection, const math::Vec2i &size,
							   math::Vec2i &lower, math::Vec2i &upper) {
	math::Vec2f mins(1.0f);
	math::Vec2f maxs(-1.0f);
	for (int idx : volumes) {
		const math::Vec3f &a = state.mins(idx);
		const math::Vec3f &b = state.maxs(idx);
		for (int i = 0; i < 8; ++i) {
			const math::Vec4f corner(i & 1 ? b.x : a.x, i & 2 ? b.y : a.y, i & 4 ? b.z : a.z, 1.0f);
			const math::Vec4f clip = viewProjection * corner;
			if (clip.w <= 0.0f || !math::all(math::isfinite(clip))) {
				return false;
			}
			const math::Vec2f pos = math::Vec2f(clip.x, -clip.y) / clip.w;
			mins = math::min(mins, pos);
			maxs = math::max(maxs, pos);
		}
	}
	const math::Vec2f halfSize = math::Vec2f(size) * 0.5f;
	lower = math::max(math::Vec2i((math::clamp(mins, -1.0f, 1.0f) + 1.0f) * halfSize) - 1, math::Vec2i(0));
	upper = math::min(math::Vec2i((math::clamp(maxs, -1.0f, 1.0f) + 1.0f) * halfSize) + 2, size);
	return lower.x < upper.x && lower.y < upper.y && (lower != math::Vec2i(0) || upper != size);
}

void RawVolumeRenderer::compositeOIT(RenderContext &renderContext, const voxel::MeshStatePtr &meshState, const video::Camera &camera) {
	core_trace_scoped(CompositeOIT);
	const video::Id mainFbo = video::currentFramebuffer();
	const video::FrameBufferAttachment color0[] = {video::FrameBufferAttachment::Color0};
	const video::FrameBufferAttachment color01[] = {video::FrameBufferAttachment::Color0,
													video::FrameBufferAttachment::Color1};
	if (mainFbo != video::InvalidId) {
		video::drawBuffers(1, color0);
	}

	video::ScopedShader scoped(_oitShader);
	video::ScopedState scopedDepth(video::State::DepthTest, false);
	video::ScopedState scopedDepthMask(video::State::DepthMask, false);
	video::ScopedState scopedCull(video::State::CullFace, false);
	video::ScopedBlendMode scopedBlend(video::BlendMode::SourceAlpha, video::BlendMode::OneMinusSourceAlpha,
									   video::BlendEquation::Add);
	video::ScopedBuffer scopedBuf(_oitVbo);
	core_assert_always(scopedBuf.success());
	core_assert_always(video::bindTexture(video::TextureUnit::Zero, renderContext.oitFrameBuffer,
										  video::FrameBufferAttachment::Color0));
	core_assert_always(video::bindTexture(video::TextureUnit::One, renderContext.oitFrameBuffer,
										  video::FrameBufferAttachment::Color1));
	const math::Vec2i &size = renderContext.oitFrameBuffer.dimension();
	int x, y, w, h;
	video::getViewport(x, y, w, h);
	math::Vec2i lower, upper;
	if (x == 0 && y == 0 && w == size.x && h == size.y && video::getScaleFactor() == 1.0f &&
		transparencyBounds(*meshState.get(), _renderFrames[_submitFrameIdx].transparent,
						   camera.viewProjectionMatrix(), size, lower, upper)) {
		video::ScopedScissor scissor(lower, upper - lower);
		video::drawArrays(video::Primitive::Triangles, 6);
	} else {
		video::drawArrays(video::Primitive::Triangles, 6);
	}

	if (mainFbo != video::InvalidId) {
		video::drawBuffers(2, color01);
	}
}

// Fallback when the weighted OIT framebuffer is unavailable
void RawVolumeRenderer::sortBeforeRender(const voxel::MeshStatePtr &meshState, const video::Camera &camera) {
	core_trace_scoped(RawVolumeRendererSortBeforeRender);
	const voxel::MeshState::MeshesMap &transparencyMeshes = meshState->meshes(voxel::MeshType_Transparency);
	if (transparencyMeshes.empty()) {
		return;
	}
	core::Buffer<int> &indices = _sortBeforeRenderScratch;
	indices.resize(meshState->maxSize());
	const core::Buffer<int> &active = meshState->activeIndices();
	for (const auto &i : transparencyMeshes) {
		for (int idx : active) { indices[idx] = -1; }
		const math::Vec3f worldPosition = camera.worldPosition();
		const voxel::MeshState::Meshes &meshes = i->second;
		for (int idx : active) {
			if (!isVisible(meshState, idx, true)) {
				continue;
			}
			const int bufferIndex = meshState->resolveIdx(idx);
			// TODO: transform - vertices are in object space - eye in world space
			// inverse of state._model - but take pivot into account
			if (bufferIndex >= (int)meshes.size()) {
				continue;
			}
			voxel::Mesh *mesh = meshes[bufferIndex];
			if (!mesh || mesh->isEmpty()) {
				continue;
			}
			if (mesh->sort(worldPosition)) {
				indices[idx] = bufferIndex;
			}
		}
		core_trace_scoped(UpdateBuffers);
		for (int idx : active) {
			if (indices[idx] == -1) {
				continue;
			}
			if (!updateBufferForVolume(meshState, indices[idx], voxel::MeshType_Transparency, UpdateBufferFlags::Indices)) {
				Log::error("Failed to update the transparency mesh at index %i", idx);
			}
		}
	}
}

void RawVolumeRenderer::render(const voxel::MeshStatePtr &meshState, RenderContext &renderContext,
							   const video::Camera &camera, bool shadow) {
	core_trace_scoped(RawVolumeRendererRender);

	const core::Buffer<int> &activeForRender = meshState->activeIndices();
	const bool useOit = renderContext.hasOit();
	setRaycast(_raycast && _raycast->boolVal());
	if (_rays || _useRaycast) {
		// Wireframe, points and smooth surfaces display the actual extracted topology.
		const bool wasRaycast = _useRaycast;
		_useRaycast = _rays && !meshState->hasNormals() && camera.polygonMode() == video::PolygonMode::Solid;
		if (_useRaycast && !_rays->prepare(*meshState.get(), renderContext.frameBuffer.dimension())) {
			Log::warn("Voxel textures exceed device limits, switching to mesh rendering");
			_rays->shutdown();
			_rays = nullptr;
			_useRaycast = false;
		}
		if (wasRaycast != _useRaycast) {
			_paletteHash = 0;
			_normalsPaletteHash = 0;
			resetStateBuffers(meshState->hasNormals());
		}
		if (!wasRaycast && _useRaycast) {
			meshState->clearPendingExtractions();
			meshState->clearMeshes();
		} else if (wasRaycast && !_useRaycast) {
			// Consume a mesh mode change before draining all scheduled work.
			if (!meshState->update()) {
				for (int idx : activeForRender) {
					if (const voxel::RawVolume *v = meshState->volume(idx)) {
						meshState->scheduleRegionExtraction(idx, v->region());
					}
				}
			}
			meshState->extractAllPending();
			update(meshState, true);
		}
	}

	// Build cull lists on this thread so scene mutations (newScene, tests)
	// cannot free volumes while a worker still reads MeshState.
	const int prepareIdx = 1 - _submitFrameIdx;
	prepareRenderFrame(meshState, camera, _renderFrames[prepareIdx], useOit);
	_submitFrameIdx = prepareIdx;

	auto &lightData = _voxelShaderFragData.sceneLightData;
	_voxelShaderFragData.sceneLightCount = renderContext.enableSceneLights && renderContext.sceneGraph != nullptr
		? packSceneLights(*renderContext.sceneGraph, renderContext.frame, lightData, lengthof(lightData), &camera.frustum())
		: 0;
	buildLightMasks(lightData, _voxelShaderFragData.sceneLightCount, _voxelShaderFragData.lightMasks,
					lengthof(_voxelShaderFragData.lightMasks), _voxelShaderFragData.lightOrigin, _voxelShaderFragData.lightScale);
	const bool sceneShadows = shadow && renderContext.shadowSceneLight && _shadowMap->boolVal() &&
							  _renderFrames[_submitFrameIdx].anyVisible;
	_voxelShaderFragData.localShadowMask = sceneShadows
		? localShadowMask(lightData, _voxelShaderFragData.sceneLightCount, camera,
						  core_min(_localShadows->intVal(), LocalLayers / 6))
		: 0;
	_voxelShaderFragData.sceneShadowLight = -1;
	if (shadow && renderContext.shadowSceneLight) {
		for (int i = 0; i < _voxelShaderFragData.sceneLightCount; ++i) {
			if (lightData[i * 3].w < 0.0f) {
				const math::Vec3f direction = -math::Vec3f(lightData[i * 3 + 1]);
				const math::Vec3f up = math::abs(direction.y) < 0.99f ? math::up() : math::Vec3f(1, 0, 0);
				_shadow.setPosition(direction * 1000.0f, math::Vec3f(0.0f), up);
				_voxelShaderFragData.sceneShadowLight = i;
				break;
			}
		}
		shadow = _voxelShaderFragData.sceneShadowLight >= 0;
	}

	_shadowCasterScratch.clear();
	_offscreenLightBounds.clear();
	if (!_useRaycast && !_useBVH) {
		prepareSharedGeometry(meshState);
	}
	const bool renderShadows = _shadowMap->boolVal() && shadow && _renderFrames[_submitFrameIdx].anyVisible;
	if (renderShadows || _voxelShaderFragData.localShadowMask) {
		const bool cullNodes = _cullNodes->boolVal();
		math::Vec3f receiverMins(1.0e8f);
		math::Vec3f receiverMaxs(-1.0e8f);
		{
			core_trace_value_scoped(CollectShadowCasters, activeForRender.size());
			for (int idx : activeForRender) {
				if (meshState->hidden(idx) || meshState->opacity(idx) <= 0.0f) {
					continue;
				}
				const int bufferIndex = meshState->resolveIdx(idx);
				if (_useRaycast ? _rays->base(bufferIndex).empty() : _state[bufferIndex]._empty) {
					continue;
				}
				const math::Vec3f &mins = meshState->mins(idx);
				const math::Vec3f &maxs = meshState->maxs(idx);
				const bool receiver = cullNodes ? !_state[idx]._culled : camera.isVisible(mins, maxs);
				if (receiver) {
					receiverMins = math::min(receiverMins, mins);
					receiverMaxs = math::max(receiverMaxs, maxs);
				}
				if (_useRaycast ? _rays->base(bufferIndex).opaque > 0u : _state[bufferIndex].opaqueIndices() > 0u) {
					_shadowCasterScratch.push_back(idx);
					if (renderShadows && !receiver) {
						_offscreenLightBounds.push_back(_shadow.lightSpaceBounds(mins, maxs));
					}
				}
			}
		}
		_shadow.update(camera, renderShadows, receiverMins, receiverMaxs, _offscreenLightBounds);
	} else {
		_shadow.update(camera, false);
	}

	RenderFrame &frame = _renderFrames[_submitFrameIdx];
	renderContext.sceneHasGlow = frame.sceneHasGlow;
	const bool traceSun = _useBVH && renderShadows && _voxelShaderFragData.sceneShadowLight >= 0 &&
						  !_debugShadow->boolVal() && !_debugCascade->boolVal() && (useOit || frame.transparent.empty());

	{
		core_trace_scoped(SubmitRenderFrame);
		video::ScopedState scopedDepth(video::State::DepthTest);
		video::depthFunc(video::CompareFunc::LessEqual);
		video::ScopedState scopedCullFace(video::State::CullFace);
		video::ScopedState scopedScissor(video::State::Scissor, false);
		video::ScopedState scopedBlend(video::State::Blend, false);
		video::ScopedState scopedDepthMask(video::State::DepthMask);
		if (renderShadows || _voxelShaderFragData.localShadowMask) {
			// Filtering a sorted list preserves mesh/cull-face runs in every cascade.
			{
				core_trace_scoped(SortShadowCasters);
				core::sort(_shadowCasterScratch.begin(), _shadowCasterScratch.end(), [&meshState](int a, int b) {
					const video::Face faceA = meshState->cullFace(a);
					const video::Face faceB = meshState->cullFace(b);
					if (faceA != faceB) {
						return faceA < faceB;
					}
					return meshState->resolveIdx(a) < meshState->resolveIdx(b);
				});
			}
			const auto prepareLayer = [this, &meshState](int layer, const math::Mat4f &projection) {
				return prepareShadowLayer(meshState, layer, projection);
			};
			const auto renderLayer = [this, &meshState](int layer, const math::Mat4f &projection) {
				renderShadowLayer(meshState, layer, projection);
				return true;
			};
			if (traceSun) {
				for (int layer = 0; layer < SunLayers; ++layer) {
					_shadowLayers[layer].valid = false;
				}
			} else if (renderShadows) {
				_shadow.render(renderLayer, true, prepareLayer);
			}
			if (_voxelShaderFragData.localShadowMask) {
				renderLocalShadows(meshState);
			}
		}

		{
			core_trace_scoped(UploadVoxelFragUniforms);
			_voxelShaderFragData.depthsize = _shadow.dimension();
			for (int i = 0; i < shader::VoxelShaderConstants::getMaxDepthBuffers(); ++i) {
				_voxelShaderFragData.cascades[i] = _shadow.cascades()[i];
				_voxelShaderFragData.distances[i] = _shadow.distances()[i];
			}
			_voxelShaderFragData.lightdir = _shadow.sunDirection();
			_voxelShaderFragData.camerapos = math::Vec4f(camera.eye(), 0.0f);
			_voxelShaderFragData.cameradir = math::Vec4f(camera.forward(), camera.isOrthographic() ? 1.0f : 0.0f);
			float t[4];
			_selectionTint->vec4Val(t);
			_voxelShaderFragData.selectiontint = math::Vec4f(t[0], t[1], t[2], t[3]);
			_voxelShaderFragData.timemillis = _timeProvider->tickMillis();
			_voxelShaderFragData.gamma = _gamma->floatVal();
			_voxelShaderFragData.checkerboard = _checkerboard->intVal();
			_voxelShaderFragData.debugshadow = _debugShadow->intVal();
			_voxelShaderFragData.debugcascade = _debugCascade->intVal();
			_voxelShaderFragData.tonemapping = renderContext.enableSceneLights ? _tonemapping->intVal() : ToneMappingNone;
			_voxelShaderFragData.renderoutline = _renderOutline->intVal();
			_voxelShaderFragData.shadowmap = traceSun ? 2 : (renderShadows ? 1 : 0);
			core_assert_always(_voxelData.update(_voxelShaderFragData));
			renderContext.lighting = {&_voxelData.getFragUniformBuffer(), &_shadow.depthBuffer(),
									  _voxelShaderFragData.localShadowMask ? &_localDepth : &_shadow.depthBuffer(), traceSun ? &_bvh : nullptr};
		}
		if (!frame.anyVisible) {
			return;
		}

		video::Id oldShader = video::getProgram();
		if (_useRaycast) {
			const math::Mat4f &vp = camera.viewProjectionMatrix();
			// Ray hits write gl_FragDepth, so a prepass would retrace every ray without early depth rejection.
			drawRays(meshState, frame.opaque, vp, RaycastRenderer::Pass::Solid);
			const bool indirect = renderContext.gameView && renderContext.shadowSceneLight &&
				renderContext.enableIndirectLight &&
				_voxelShaderFragData.sceneLightCount > 0 && !_voxelShaderFragData.debugshadow &&
				!_voxelShaderFragData.debugcascade && (!frame.opaque.empty() || !frame.transparent.empty());
			if (indirect || !frame.transparent.empty()) {
				_rays->copyDepth(video::currentFramebuffer());
			}
			if (indirect) {
				_rays->applyIndirectLight(*meshState.get(), camera, _voxelData.getFragUniformBuffer(), _shadow.depthBuffer());
			}
			if (!frame.transparent.empty()) {
				if (useOit) {
					renderTransparencyOIT(meshState, renderContext, camera, frame.transparent);
					compositeOIT(renderContext, meshState, camera);
				} else {
					video::ScopedBlendMode blend(video::BlendMode::SourceAlpha, video::BlendMode::OneMinusSourceAlpha, video::BlendEquation::Add);
					video::ScopedState depthWrite(video::State::DepthMask, false);
					drawRays(meshState, frame.transparent, vp, RaycastRenderer::Pass::Sorted);
				}
			}
			renderNormals(meshState, renderContext, camera);
			video::useProgram(oldShader);
			return;
		}
		const bool normals = meshState->hasNormals();
		{
			core_trace_scoped(ActivateVoxelShader);
			if (normals) {
				_voxelNormShader.activate();
			} else {
				_voxelShader.activate();
			}
			// Vulkan initializes all depth array layers at creation. The shader only samples them with shadows enabled.
			core_assert_always(_shadow.bind(video::TextureUnit::Two));
			core_assert_always(video::bindTexture(video::TextureUnit::Six, *renderContext.lighting.localShadowMap,
												 video::FrameBufferAttachment::Depth));
		}

		const video::PolygonMode mode = camera.polygonMode();
		if (mode == video::PolygonMode::Points) {
			video::enable(video::State::PolygonOffsetPoint);
		} else if (mode == video::PolygonMode::WireFrame) {
			video::enable(video::State::PolygonOffsetLine);
		} else if (mode == video::PolygonMode::Solid) {
			video::enable(video::State::PolygonOffsetFill);
		}

		// In light-heavy game views, test depth before shading overlapping opaque surfaces.
		const bool depthPrepass = renderContext.gameView && camera.polygonMode() == video::PolygonMode::Solid &&
								  _voxelShaderFragData.sceneLightCount >= 4 && frame.opaque.size() > 1;
		if (_useBVH) {
			_voxelShaderVertData.vertrenderoutline = _renderOutline->intVal();
			_voxelShaderVertData.shownormals = _renderNormals->intVal();
			core_assert_always(uploadVertUniforms(true));
			const video::VoxelBVHMode bvh = bvhMode();
			_bvh.draw(camera.viewProjectionMatrix(), _voxelData.getVertUniformBuffer(), _voxelData.getFragUniformBuffer(),
					  meshState->meshMode() == voxel::SurfaceExtractionType::Binary,
					  traceSun && bvh != video::VoxelBVHMode::ForcedDirect ? &_shadow : nullptr,
					  bvh == video::VoxelBVHMode::Automatic);
		} else {
			renderOpaque(meshState, camera, frame.opaque, depthPrepass);
		}

		if (useOit) {
			if (!frame.transparent.empty()) {
				if (normals) {
					_voxelNormShader.deactivate();
					_voxelNormOitShader.activate();
				} else {
					_voxelShader.deactivate();
					if (traceSun) {
						_bvh.oit().activate();
					} else {
						_voxelOitShader.activate();
					}
				}
				renderTransparencyOIT(meshState, renderContext, camera, frame.transparent);
				if (normals) {
					_voxelNormOitShader.deactivate();
				} else if (traceSun) {
					_bvh.oit().deactivate();
				} else {
					_voxelOitShader.deactivate();
				}
				compositeOIT(renderContext, meshState, camera);
			}
		} else {
			sortBeforeRender(meshState, camera);
			renderTransparency(meshState, renderContext, camera, frame.transparent);
		}

		if (mode == video::PolygonMode::Points) {
			video::disable(video::State::PolygonOffsetPoint);
		} else if (mode == video::PolygonMode::WireFrame) {
			video::disable(video::State::PolygonOffsetLine);
		} else if (mode == video::PolygonMode::Solid) {
			video::disable(video::State::PolygonOffsetFill);
		}
		if (normals) {
			_voxelNormShader.deactivate();
		} else {
			_voxelShader.deactivate();
		}

		renderNormals(meshState, renderContext, camera);
		video::useProgram(oldShader);
	}
}

void RawVolumeRenderer::setVolume(const voxel::MeshStatePtr &meshState, int idx, scenegraph::SceneGraphNode &node, bool deleteMesh) {
	// ignore the return value because the volume is owned by the node
	(void)setVolume(meshState, idx, node.volume(), &node.palette(), &node.normalPalette(), deleteMesh);
}

voxel::RawVolume *RawVolumeRenderer::setVolume(const voxel::MeshStatePtr &meshState, int idx, voxel::RawVolume *volume, palette::Palette *palette,
											   palette::NormalPalette *normalPalette, bool meshDelete) {
	if (idx >= 0) {
		ensureRenderState(idx);
	}
	bool meshDeleted = false;
	if (!meshState->sameNormalPalette(idx, normalPalette)) {
		if (idx >= 0) {
			ensureRenderState(idx);
			_state[idx]._dirtyNormals = true;
		}
	}
	voxel::RawVolume *v = meshState->setVolume(idx, volume, palette, normalPalette, meshDelete, meshDeleted);
	if (meshDeleted || v != nullptr) {
		_bvh.invalidate(idx);
	}
	if (_rays && (meshDeleted || v != nullptr)) {
		_rays->invalidate(idx);
		for (ShadowLayer &layer : _shadowLayers) {
			layer.valid = false;
		}
	}
	if (meshDeleted) {
		deleteMeshes(idx);
	}
	return v;
}

void RawVolumeRenderer::deleteMeshes(int idx) {
	core_trace_scoped(DeleteMeshes);
	if (idx < 0 || idx >= (int)_state.size()) {
		return;
	}
	for (int i = 0; i < voxel::MeshType_Max; ++i) {
		deleteMesh(idx, (voxel::MeshType)i);
	}
	_state[idx]._dirtyNormals = true;
}

void RawVolumeRenderer::deleteMesh(int idx, voxel::MeshType meshType) {
	core_trace_scoped(DeleteMesh);
	if (meshType == voxel::MeshType_Opaque && (size_t)idx < _geometryRanges.size()) {
		_geometryRanges[idx] = {};
	}
	RenderState &state = _state[idx];
	if (meshType == voxel::MeshType_Opaque) {
		state._pendingOpaqueIndices = 0;
	}
	if (state._normalPreviewBufferIndex != -1) {
		_shapeRenderer.deleteMesh(state._normalPreviewBufferIndex);
		state._normalPreviewBufferIndex = -1;
	}
	if (state._vertexBufferIndex[meshType] == -1) {
		return;
	}
	video::Buffer &vertexBuffer = state._vertexBuffer[meshType];
	Log::debug("clear vertexbuffer: %i", idx);

	vertexBuffer.update(state._vertexBufferIndex[meshType], nullptr, 0);
	core_assert(vertexBuffer.size(state._vertexBufferIndex[meshType]) == 0);
	if (state._normalBufferIndex[meshType] != -1) {
		vertexBuffer.update(state._normalBufferIndex[meshType], nullptr, 0);
		core_assert(vertexBuffer.size(state._normalBufferIndex[meshType]) == 0);
	}
	vertexBuffer.update(state._indexBufferIndex[meshType], nullptr, 0);
	core_assert(vertexBuffer.size(state._indexBufferIndex[meshType]) == 0);
	if (meshType == voxel::MeshType_Opaque) {
		clearLodMeshes(idx);
	}
}

void RawVolumeRenderer::shutdownStateBuffers() {
	_sharedGeometry.shutdown();
	for (ShadowLayer &layer : _shadowLayers) {
		layer.valid = false;
		layer.casters.release();
		layer.action = ShadowLayer::Background::None;
		if (layer.background) {
			layer.background->shutdown();
			layer.background = nullptr;
		}
	}
	_geometryRanges.release();
	_geometryUpdates = 0u;
	for (int idx = 0; idx < (int)_state.size(); ++idx) {
		RenderState &state = _state[idx];
		for (int i = 0; i < voxel::MeshType_Max; ++i) {
			state._vertexBuffer[i].shutdown();
			state._vertexBufferIndex[i] = -1;
			state._normalBufferIndex[i] = -1;
			state._indexBufferIndex[i] = -1;
		}
		for (int s = 0; s < RenderState::MaxLodLevels - 1; ++s) {
			state._lodVertexBuffer[s].shutdown();
			state._lodVertexBufferIndex[s] = -1;
			state._lodIndexBufferIndex[s] = -1;
			state._lodIndexCount[s] = 0u;
		}
		state._lodBuiltMask = 0u;
		if (state._normalPreviewBufferIndex != -1) {
			_shapeRenderer.deleteMesh(state._normalPreviewBufferIndex);
			state._normalPreviewBufferIndex = -1;
			state._dirtyNormals = true;
		}
	}
}

bool RawVolumeRenderer::resetStateBuffers(bool normals) {
	shutdownStateBuffers();
	return initStateBuffers(normals);
}

void RawVolumeRenderer::shutdown() {
	_bvh.shutdown();
	_useBVH = false;
	setRaycast(false);
	_useRaycast = false;
	_voxelShader.shutdown();
	_depthShader.shutdown();
	_voxelNormShader.shutdown();
	_voxelOitShader.shutdown();
	_voxelNormOitShader.shutdown();
	_oitShader.shutdown();
	_shadowMapShader.shutdown();
	_voxelData.shutdown();
	_shadowMapUniformBlock.shutdown();
	_shadow.shutdown();
	_localDepth.shutdown();
	shutdownStateBuffers();
	_oitVbo.shutdown();
	_oitBufferIndex = -1;
	_oitTexBufferIndex = -1;
	_shapeRenderer.shutdown();
	_shapeBuilder.shutdown();
	_shadowCasterScratch.release();
	_deferredUploadScratch.release();
	_sortBeforeRenderScratch.release();
	_uploadVerticesScratch.release();
	_uploadNormalsScratch.release();
	_uploadIndicesScratch.release();
	for (int i = 0; i < lengthof(_renderFrames); ++i) {
		_renderFrames[i].release();
	}
	_drawInstanceSSBO.shutdown();
	_indirectDrawBuffer.shutdown();
	_indirectDrawBufferIdx = -1;
	_drawInstanceScratch.release();
	_indirectScratch.release();
	_lodDrawScratch.release();
	_depthDrawScratch.release();
	_submitFrameIdx = 0;
	_useMultiDraw = false;
}

} // namespace voxelrender
