/**
 * @file
 */

#pragma once

#include "DecalRenderer.h"
#include "core/NonCopyable.h"
#include "core/Var.h"
#include "render/BloomRenderer.h"
#include "render/SurfaceOverlayRenderer.h"
#include "scenegraph/SceneGraphAnimation.h"
#include "video/FrameBuffer.h"
#include "math/Vec2i.h"

namespace video {
class UniformBuffer;
}

namespace scenegraph {
class SceneGraph;
}

namespace voxelrender {

enum class RenderMode : uint8_t {
	Edit, Scene, Max
};

class VoxelBVH;

// Borrowed from the voxel renderer for subsequent passes in the same frame.
struct SceneLighting {
	const video::UniformBuffer *uniforms = nullptr;
	const video::FrameBuffer *shadowMap = nullptr;
	const video::FrameBuffer *localShadowMap = nullptr;
	const VoxelBVH *sunBVH = nullptr;
};

struct RenderContext : public core::NonCopyable {
	video::FrameBuffer frameBuffer;        // Main framebuffer (multisampled when MSAA is enabled)
	video::FrameBuffer resolveFrameBuffer; // Resolve target for multisampled framebuffer
	render::BloomRenderer bloomRenderer;
	render::SurfaceOverlayRenderer surfaceOverlay;
	video::FrameBuffer oitFrameBuffer; // Weighted blended OIT accum + reveal (non-MSAA)
	const scenegraph::SceneGraph *sceneGraph = nullptr;
	scenegraph::FrameIndex frame = 0;
	bool hideInactive = false;
	bool grayInactive = false;
	bool onlyModels = false;
	bool gameView = false;
	bool markLocked = true;
	// Per-target bloom switch (FBOs stay allocated). Callers combine this with cl_bloom.
	bool enableBloom = true;
	bool enableSceneLights = true;
	bool enableIndirectLight = true;
	SceneLighting lighting;
	bool shadowSceneLight = false;
	bool sceneHasGlow = false;
	// render the built-in normals
	bool renderNormals = false;
	bool applyTransformsInEditMode = true;
	RenderMode renderMode = RenderMode::Edit;
	// multisampling configuration
	bool enableMultisampling = false;
	int multisampleSamples = 0;

	bool isEditMode() const;
	bool isSceneMode() const;
	bool showCameras() const;
	bool applyTransforms() const;
	bool hasOit() const;
	video::FrameBuffer &displayFrameBuffer();
	const video::FrameBuffer &displayFrameBuffer() const;

	bool init(const math::Vec2i &size);
	void shutdown();
	bool resize(const math::Vec2i &size);
	bool updateMultisampling();
	/** Bind and clear the scene target, keeping the emission attachment black. */
	void beginFrame();
	/**
	 * Resolve MSAA Color0, Color1, and depth into resolveFrameBuffer. No-op without MSAA.
	 * Color1 (emit/glow) is blitted separately so Color0 is not copied onto it.
	 */
	void resolveMultisampling();
	void renderDecals(const video::Camera &camera);
	/**
	 * Composite bloom onto the displayed color target. Must run after MSAA resolve and
	 * before overlay (grid, cursor, gizmos) rendering so those stay unbloomed.
	 */
	void applyBloom();
	/**
	 * Bind the displayed color target for overlays after resolve/bloom. MSAA switches
	 * from the multisample FBO to the resolve FBO (without clearing). Restricts draws
	 * to Color0 so overlays cannot write the glow attachment.
	 */
	void beginOverlays();
	/**
	 * Restore Color0+Color1 draw buffers and unbind the framebuffer used for this frame.
	 */
	void endFrame();

private:
	DecalRenderer _decals;
	core::VarPtr _samplesVar;
	int sceneSamples() const;
	// Remember failed MSAA requests so the fallback stays active until resize or a settings change.
	int _requestedSamples = 0;
	bool initSceneBuffers(const math::Vec2i &size, int samples);
};

} // namespace voxelrender
