/**
 * @file
 */

#pragma once

#include "BuildView.h"
#include "BuildviewShader.h"
#include "core/IProgress.h"
#include "core/SharedPtr.h"
#include "math/Mat4f.h"
#include "math/Vec3f.h"
#include "palette/Palette.h"
#include "scenegraph/SceneGraph.h"
#include "video/Buffer.h"
#include "video/Camera.h"
#include "voxel/RawVolume.h"

namespace voxelrender {

/**
 * Extracts solid voxels from a scene graph into an instanced unit-cube draw,
 * and plays back the Build view drop / bounce animation.
 */
class BuildViewRenderer {
private:
	struct MeshVertex {
		math::Vec3f pos;
		math::Vec3f normal;
	};

	shader::BuildviewShader &_shader;
	shader::BuildviewData _uniforms;
	video::Buffer _buffer;
	buildview::Preview _preview;
	int _meshVertices = -1;
	int _meshIndices = -1;
	int _instancesBuffer = -1;
	int _indexCount = 0;
	bool _initialized = false;
	bool createCubeMesh();

public:
	BuildViewRenderer();
	bool init();
	void shutdown();

	struct Source {
		const voxel::RawVolume *volume;
		math::Mat4f world;
		palette::Palette palette;
		core::SharedPtr<voxel::RawVolume> ownedVolume;
	};
	using Sources = core::DynamicArray<Source>;

	// Capture the visible volumes and evaluated transforms on the editor thread.
	static core::SharedPtr<Sources> snapshot(const scenegraph::SceneGraph &sceneGraph, scenegraph::FrameIndex frame);
	// The worker prepares CPU data. The editor thread owns GPU uploads.
	static core::SharedPtr<buildview::Preview> prepare(const Sources &sources, core::IProgress &progress);
	bool upload(buildview::Preview &&preview);
	bool extract(const scenegraph::SceneGraph &sceneGraph, scenegraph::FrameIndex frame);

	void render(const video::Camera &camera, float progress, float bounce,
				buildview::BuildMode mode = buildview::DefaultMode);

	int voxelCount() const {
		return (int)_preview.instances.size();
	}
	bool truncated() const {
		return _preview.truncated;
	}
	bool hasBounds() const {
		return !_preview.instances.empty();
	}
	const math::AABB<float> &bounds() const {
		return _preview.bounds;
	}
	bool initialized() const {
		return _initialized;
	}
};

} // namespace voxelrender
