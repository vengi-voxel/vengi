/**
 * @file
 */

#pragma once

#include "app/App.h"
#include "render/ShapeRenderer.h"
#include "voxel/MeshState.h"
#include "RaycastRenderer.h"
#include "VoxelBVH.h"
#include "core/ScopedPtr.h"
#include "ShadowmapData.h"
#include "ShadowmapShader.h"
#include "VoxelShader.h"
#include "VoxeldepthShader.h"
#include "VoxelnormShader.h"
#include "VoxeloitShader.h"
#include "VoxelnormoitShader.h"
#include "OitShader.h"
#include "core/NonCopyable.h"
#include "core/Var.h"
#include "core/collection/Array.h"
#include "core/collection/DynamicArray.h"
#include "video/Buffer.h"
#include "video/Types.h"
#include "voxel/RawVolume.h"
#include "voxel/Region.h"
#include "voxelrender/Shadow.h"
#include "voxelrender/RenderContext.h"
#include "voxelrender/RenderFrame.h"
#include "voxelrender/RenderState.h"
#include "video/ShaderStorageBuffer.h"
#include "math/Mat4f.h"
#include "math/Vec3f.h"

namespace video {
class Camera;
}

namespace scenegraph {
class SceneGraphNode;
class SceneGraph;
}

namespace palette {
class Palette;
}

/**
 * Basic voxel rendering
 */
namespace voxelrender {

/**
 * @brief Handles the shaders, vertex buffers and rendering of a voxel::RawVolume - including the mesh extraction part
 * @sa MeshRenderer
 * @sa voxel::RawVolume
 */
class RawVolumeRenderer : public core::NonCopyable {
protected:
	core::DynamicArray<RenderState> _state;
	bool _hasNormals = false;
	core::ScopedPtr<RaycastRenderer> _rays;
	core::VarPtr _raycast;
	VoxelBVH _bvh;
	core::VarPtr _bvhMode;
	video::VoxelBVHMode bvhMode() const {
		return _bvhMode ? (video::VoxelBVHMode)_bvhMode->intVal() : video::VoxelBVHMode::Disabled;
	}
	bool _useBVH = false;
	bool _raycastRequested = false;
	bool _useRaycast = false;
	void drawRays(const voxel::MeshStatePtr &meshState, const core::Buffer<int> &sorted,
				  const math::Mat4f &projection, RaycastRenderer::Pass pass);
	void drawOitMeshes(const voxel::MeshStatePtr &meshState, const core::Buffer<int> &volumes);

	uint64_t _paletteHash = 0;
	uint32_t _normalsPaletteHash = 0;

	shader::VoxelData _voxelData;

	alignas(16) shader::VoxelData::FragData _voxelShaderFragData{};
	alignas(16) shader::VoxelData::VertData _voxelShaderVertData;

	shader::VoxelShader &_voxelShader;
	shader::VoxeldepthShader &_depthShader;
	shader::VoxelnormShader &_voxelNormShader;
	shader::VoxeloitShader &_voxelOitShader;
	shader::VoxelnormoitShader &_voxelNormOitShader;
	shader::OitShader &_oitShader;
	shader::ShadowmapData _shadowMapUniformBlock;
	shader::ShadowmapShader &_shadowMapShader;
	voxelrender::Shadow _shadow;

	render::ShapeRenderer _shapeRenderer;
	video::ShapeBuilder _shapeBuilder;
	video::Buffer _oitVbo;
	int _oitBufferIndex = -1;
	int _oitTexBufferIndex = -1;

	core::Buffer<int> _shadowCasterScratch;
	core::Buffer<math::AABB<float>> _offscreenLightBounds;
	core::Buffer<int> _deferredUploadScratch;
	core::Buffer<int> _sortBeforeRenderScratch;
	core::Buffer<uint8_t> _uploadVerticesScratch;
	core::Buffer<uint8_t> _uploadNormalsScratch;
	core::Buffer<uint8_t> _uploadIndicesScratch;
	RenderFrame _renderFrames[2];
	int _submitFrameIdx = 0;

	core::Buffer<DrawInstanceData> _drawInstanceScratch;
	core::Buffer<video::DrawElementsIndirectCommand> _indirectScratch;
	struct LodDrawItem {
		int idx;
		int bufferIndex;
		uint8_t lod;
		video::Face cullFace;
		uint32_t firstIndex = 0;
		uint32_t count = 0;
	};
	struct GeometryRange {
		int32_t baseVertex = -1;
		uint32_t firstIndex = 0;
	};
	core::Buffer<GeometryRange> _geometryRanges;
	video::Buffer _sharedGeometry;
	size_t _geometryUpdates = 0u;
	void prepareSharedGeometry(const voxel::MeshStatePtr &meshState);

	struct ShadowCaster {
		math::Mat4f model;
		int source;
		uint8_t lod;
		video::Face face;
		bool cached;
	};
	struct ShadowLayer {
		math::Mat4f projection;
		core::Buffer<ShadowCaster> casters;
		core::ScopedPtr<video::FrameBuffer> background;
		enum class Background { None, Build, Restore };
		Background action = Background::None;
		bool valid = false;
	};
	static constexpr int SunLayers = shader::VoxelShaderConstants::getMaxDepthBuffers();
	static constexpr int LocalLayers = 8 * 6;
	core::Array<ShadowLayer, SunLayers + LocalLayers> _shadowLayers;
	video::FrameBuffer _localDepth;
	core::VarPtr _localShadows;
	void renderLocalShadows(const voxel::MeshStatePtr &meshState);
	void renderShadowLayer(const voxel::MeshStatePtr &meshState, int layer, const math::Mat4f &projection);
	core::Buffer<LodDrawItem> _depthDrawScratch;
	core::Buffer<LodDrawItem> _lodDrawScratch;
	video::ShaderStorageBuffer _drawInstanceSSBO{video::BufferMode::Stream};
	video::Buffer _indirectDrawBuffer;
	int32_t _indirectDrawBufferIdx = -1;
	bool _useMultiDraw = false;

	uint8_t *ensureUploadScratch(core::Buffer<uint8_t> &scratch, size_t bytes);

	core::VarPtr _shadowMap;
	core::VarPtr _cullNodes;
	core::VarPtr _lod;
	core::VarPtr _selectionTint;
	core::VarPtr _gamma;
	core::VarPtr _checkerboard;
	core::VarPtr _debugShadow;
	core::VarPtr _debugCascade;
	core::VarPtr _tonemapping;
	core::VarPtr _renderOutline;
	core::VarPtr _renderNormals;

	core::TimeProviderPtr _timeProvider;

	void updatePalette(const voxel::MeshStatePtr &meshState, int idx);
	/**
	 * Upload vertex UBO. Full upload when palette/normals changed; otherwise only
	 * the per-draw tail (viewprojection, model, flags) to cut buffer bytes.
	 */
	bool uploadVertUniforms(bool paletteChanged);
	enum UpdateBufferFlags : uint8_t {
		Vertices = 1 << 0,
		Normals = 1 << 1,
		Indices = 1 << 2,
		DeferOpaque = 1 << 3,
		All = Vertices | Normals | Indices
	};
	/**
	 * @brief This is merging the multiple @c voxel::Mesh instances into one big vertex/index buffer
	 */
	CORE_NO_SANITIZE_ADDRESS bool updateBufferForVolume(const voxel::MeshStatePtr &meshState, int idx, voxel::MeshType type, UpdateBufferFlags flags = UpdateBufferFlags::All);
	void deleteMesh(int idx, voxel::MeshType meshType);
	void deleteMeshes(int idx);
	void clearLodMeshes(int idx);
	bool ensureLodMesh(const voxel::MeshStatePtr &meshState, int bufferIndex, int lod);
	int resolveLod(const voxel::MeshStatePtr &meshState, int bufferIndex, int desiredLod);
	void updateCulling(const voxel::MeshStatePtr &meshState, int idx, const video::Camera &camera);

	bool initRenderer(bool normals);
	bool initStateBuffers(bool normals);
	void initStateBuffer(int idx);
	void shutdownStateBuffers();
	void setRaycast(bool enabled);
	bool resetStateBuffers(bool normals);
	bool updateIndexBufferForVolume(const voxel::MeshStatePtr &meshState, int idx, voxel::MeshType type, size_t indCount);
	/**
	 * @brief Updates the vertex buffers manually
	 */
	bool updateBufferForVolume(const voxel::MeshStatePtr &meshState, int idx);
	/**
	 * Cull + build sorted opaque/transparent draw lists into @p frame.
	 * Safe to run on a worker thread (no GL calls).
	 */
	void prepareRenderFrame(const voxel::MeshStatePtr &meshState, const video::Camera &camera, RenderFrame &frame,
							bool orderIndependentTransparency);
	void bindDrawInstances(const DrawInstanceData *data, int count);
	/**
	 * Upload instance SSBO from @_drawInstanceScratch and issue one or multi-draw for
	 * a run of volumes that share the same mesh buffer and mesh type.
	 */
	void submitMultiDraw(video::Buffer &geometry);
	void renderOpaque(const voxel::MeshStatePtr &meshState, const video::Camera &camera,
					  const core::Buffer<int> &sorted, bool depthPrepass);
	void drawOpaque(const voxel::MeshStatePtr &meshState, const core::Buffer<LodDrawItem> &draws, bool depthOnly);
	bool prepareShadowLayer(const voxel::MeshStatePtr &meshState, int layer, const math::Mat4f &projection);
	void renderShadowVolumes(const voxel::MeshStatePtr &meshState, const math::Mat4f &projection);
	void renderTransparency(const voxel::MeshStatePtr &meshState, RenderContext &renderContext, const video::Camera &camera,
							const core::Buffer<int> &sorted);
	void renderTransparencyOIT(const voxel::MeshStatePtr &meshState, RenderContext &renderContext,
							   const video::Camera &camera, const core::Buffer<int> &volumes);
	void compositeOIT(RenderContext &renderContext, const voxel::MeshStatePtr &meshState, const video::Camera &camera);
	void renderNormals(const voxel::MeshStatePtr &meshState, const RenderContext &renderContext, const video::Camera &camera);
	void sortBeforeRender(const voxel::MeshStatePtr &meshState, const video::Camera &camera);
public:
	RawVolumeRenderer(const core::TimeProviderPtr &timeProvider);

	void render(const voxel::MeshStatePtr &meshState, RenderContext &renderContext, const video::Camera &camera,
				bool shadow);
	bool usingBVH() const { return _useBVH; }
	bool raycasting() const { return _useRaycast; }
	void ensureRenderState(int idx);
	void ensureSize(int idx);
	void clear(const voxel::MeshStatePtr &meshState);
	/**
	 * @brief Checks whether the given volume @c idx is visible
	 * @param[in] idx The volume index
	 * @param[in] hideEmpty If @c true, the function will return @c false if the volume is empty
	 * @return @c true if the volume is visible, @c false otherwise
	 */
	bool isVisible(const voxel::MeshStatePtr &meshState, int idx, bool hideEmpty = true) const;

	void scheduleRegionExtraction(const voxel::MeshStatePtr &meshState, int idx, const voxel::Region& region);

	int culledVolumeCount() const;

	/**
	 * @param[in,out] volume The RawVolume pointer
	 * @return The old volume that was managed by the class, @c nullptr if there was none
	 */
	[[nodiscard]] voxel::RawVolume *setVolume(const voxel::MeshStatePtr &meshState, int idx, voxel::RawVolume *volume,
											  palette::Palette *palette, palette::NormalPalette *normalPalette,
											  bool meshDelete);
	void setVolume(const voxel::MeshStatePtr &meshState, int idx, scenegraph::SceneGraphNode &node, bool deleteMesh);

	/**
	 * @return The old volume that was managed by the class, @c nullptr if there was none
	 */
	[[nodiscard]] voxel::RawVolume *resetVolume(const voxel::MeshStatePtr &meshState, int idx);

	void setAmbientColor(const math::Vec3f &color);
	void setDiffuseColor(const math::Vec3f &color);
	void setSunAngle(const math::Vec3f &angle);

	uint32_t indexCount(int idx, voxel::MeshType type) const;
	uint32_t lodIndexCount(int idx, int lod) const;

	void construct();

	/**
	 * @sa shutdown()
	 */
	bool init(bool normals, int maxShadowMapSize = 0);

	void update(const voxel::MeshStatePtr &meshState, bool ignoreTimeBudget = false);

	/**
	 * @sa init()
	 */
	void shutdown();
};

} // namespace voxelrender
