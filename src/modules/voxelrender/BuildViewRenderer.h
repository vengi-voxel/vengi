/**
 * @file
 */

#pragma once

#include "BuildView.h"
#include "BuildviewShader.h"
#include "core/collection/DynamicArray.h"
#include "math/AABB.h"
#include "math/Vec3f.h"
#include "math/Vec4f.h"
#include "scenegraph/SceneGraph.h"
#include "video/Buffer.h"
#include "video/Camera.h"

namespace voxelrender {

/**
 * Extracts solid voxels from a scene graph into an instanced unit-cube draw,
 * and plays back the Build view drop / bounce animation.
 */
class BuildViewRenderer {
private:
	struct Instance {
		math::Vec4f center;
		math::Vec4f color;
	};
	struct MeshVertex {
		math::Vec3f pos;
		math::Vec3f normal;
	};

	shader::BuildviewShader &_shader;
	shader::BuildviewData _uniforms;
	video::Buffer _buffer;
	core::DynamicArray<Instance> _instances;
	math::AABB<float> _bounds;
	int _meshVertices = -1;
	int _meshIndices = -1;
	int _instancesBuffer = -1;
	int _indexCount = 0;
	bool _initialized = false;
	bool _truncated = false;
	bool _hasBounds = false;

	bool createCubeMesh();
	bool uploadInstances();

public:
	BuildViewRenderer();
	bool init();
	void shutdown();

	/**
	 * Rebuild the instance list from all visible model nodes at @p frame.
	 * Returns false if no voxels were found (still clears previous state).
	 */
	bool extract(const scenegraph::SceneGraph &sceneGraph, scenegraph::FrameIndex frame);

	void render(const video::Camera &camera, float progress, float bounce,
				buildview::BuildMode mode = buildview::DefaultMode);

	int voxelCount() const {
		return (int)_instances.size();
	}
	bool truncated() const {
		return _truncated;
	}
	bool hasBounds() const {
		return _hasBounds;
	}
	const math::AABB<float> &bounds() const {
		return _bounds;
	}
	bool initialized() const {
		return _initialized;
	}
};

} // namespace voxelrender
