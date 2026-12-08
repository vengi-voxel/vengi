/**
 * @file
 */

#include "BuildViewRenderer.h"
#include "color/ColorUtil.h"
#include "core/Log.h"
#include "core/TraceScoped.h"
#include "math/Mat4f.h"
#include "math/Scalar.h"
#include "palette/Palette.h"
#include "video/Renderer.h"
#include "video/ScopedState.h"
#include "video/Shader.h"
#include "video/Types.h"
#include "voxel/RawVolume.h"
#include "voxel/Voxel.h"
#include "voxelutil/VolumeVisitor.h"

namespace voxelrender {

BuildViewRenderer::BuildViewRenderer() : _shader(shader::BuildviewShader::getInstance()) {
}

bool BuildViewRenderer::createCubeMesh() {
	// Unit cube centered on origin (-0.5 .. 0.5) with per-face normals.
	static const MeshVertex verts[] = {
		{{-0.5f, -0.5f, 0.5f}, {0, 0, 1}},	{{0.5f, -0.5f, 0.5f}, {0, 0, 1}},
		{{0.5f, 0.5f, 0.5f}, {0, 0, 1}},	{{-0.5f, 0.5f, 0.5f}, {0, 0, 1}},
		{{0.5f, -0.5f, -0.5f}, {0, 0, -1}}, {{-0.5f, -0.5f, -0.5f}, {0, 0, -1}},
		{{-0.5f, 0.5f, -0.5f}, {0, 0, -1}}, {{0.5f, 0.5f, -0.5f}, {0, 0, -1}},
		{{-0.5f, -0.5f, -0.5f}, {-1, 0, 0}}, {{-0.5f, -0.5f, 0.5f}, {-1, 0, 0}},
		{{-0.5f, 0.5f, 0.5f}, {-1, 0, 0}},	{{-0.5f, 0.5f, -0.5f}, {-1, 0, 0}},
		{{0.5f, -0.5f, 0.5f}, {1, 0, 0}},	{{0.5f, -0.5f, -0.5f}, {1, 0, 0}},
		{{0.5f, 0.5f, -0.5f}, {1, 0, 0}},	{{0.5f, 0.5f, 0.5f}, {1, 0, 0}},
		{{-0.5f, 0.5f, 0.5f}, {0, 1, 0}},	{{0.5f, 0.5f, 0.5f}, {0, 1, 0}},
		{{0.5f, 0.5f, -0.5f}, {0, 1, 0}},	{{-0.5f, 0.5f, -0.5f}, {0, 1, 0}},
		{{-0.5f, -0.5f, -0.5f}, {0, -1, 0}}, {{0.5f, -0.5f, -0.5f}, {0, -1, 0}},
		{{0.5f, -0.5f, 0.5f}, {0, -1, 0}},	{{-0.5f, -0.5f, 0.5f}, {0, -1, 0}},
	};
	static const uint16_t indices[] = {0,	1,	2,	2,	3,	0,	4,	5,	6,	6,	7,	4,	8,	9,	10, 10, 11, 8,
									  12, 13, 14, 14, 15, 12, 16, 17, 18, 18, 19, 16, 20, 21, 22, 22, 23, 20};

	_meshVertices = _buffer.create(verts, sizeof(verts));
	if (_meshVertices < 0) {
		return false;
	}
	_meshIndices = _buffer.create(indices, sizeof(indices), video::BufferType::IndexBuffer);
	if (_meshIndices < 0) {
		return false;
	}
	_indexCount = (int)(sizeof(indices) / sizeof(indices[0]));

	video::Attribute pos = _shader.getPosAttribute(_meshVertices, &MeshVertex::pos);
	pos.stride = sizeof(MeshVertex);
	if (!_buffer.addAttribute(pos)) {
		return false;
	}
	video::Attribute normal = _shader.getNormalAttribute(_meshVertices, &MeshVertex::normal);
	normal.stride = sizeof(MeshVertex);
	if (!_buffer.addAttribute(normal)) {
		return false;
	}
	return true;
}

bool BuildViewRenderer::init() {
	if (_initialized) {
		return true;
	}
	if (!video::hasFeature(video::Feature::InstancedArrays)) {
		Log::error("Build view requires instanced arrays");
		return false;
	}
	if (!_shader.setup()) {
		Log::error("Failed to setup buildview shader");
		return false;
	}
	alignas(16) shader::BuildviewData::VertData vert{};
	if (!_uniforms.create(vert)) {
		Log::error("Failed to create buildview uniforms");
		_shader.shutdown();
		return false;
	}
	if (!createCubeMesh()) {
		Log::error("Failed to create buildview cube mesh");
		shutdown();
		return false;
	}
	_instancesBuffer = _buffer.create();
	if (_instancesBuffer < 0) {
		shutdown();
		return false;
	}
	_buffer.setMode(_instancesBuffer, video::BufferMode::Dynamic);

	video::Attribute center = _shader.getCenterAttribute(_instancesBuffer, &Instance::center);
	center.divisor = 1;
	center.stride = sizeof(Instance);
	if (!_buffer.addAttribute(center)) {
		shutdown();
		return false;
	}
	video::Attribute color = _shader.getColorAttribute(_instancesBuffer, &Instance::color);
	color.divisor = 1;
	color.stride = sizeof(Instance);
	if (!_buffer.addAttribute(color)) {
		shutdown();
		return false;
	}

	_initialized = true;
	return true;
}

void BuildViewRenderer::shutdown() {
	_instances.clear();
	_hasBounds = false;
	_buffer.shutdown();
	_uniforms.shutdown();
	if (_initialized) {
		_shader.shutdown();
	}
	_initialized = false;
	_truncated = false;
	_meshVertices = -1;
	_meshIndices = -1;
	_instancesBuffer = -1;
	_indexCount = 0;
}

bool BuildViewRenderer::uploadInstances() {
	if (_instances.empty()) {
		return true;
	}
	return _buffer.update(_instancesBuffer, _instances.data(), _instances.size() * sizeof(Instance), true);
}

bool BuildViewRenderer::extract(const scenegraph::SceneGraph &sceneGraph, scenegraph::FrameIndex frame) {
	core_trace_scoped(BuildViewExtract);
	_instances.clear();
	_truncated = false;
	_hasBounds = false;

	_instances.reserve(4096);
	for (const auto &e : sceneGraph.nodes()) {
		const scenegraph::SceneGraphNode &node = e->value;
		if (!node.isAnyModelNode() || !sceneGraph.visibleForFrame(node, frame)) {
			continue;
		}
		const voxel::RawVolume *volume = sceneGraph.resolveVolume(node);
		if (volume == nullptr) {
			continue;
		}
		const palette::Palette &palette = sceneGraph.resolvePalette(node);
		const math::Mat4f world = sceneGraph.worldMatrix(node, frame);
		voxelutil::visitVolume(
			*volume,
			[&](int x, int y, int z, const voxel::Voxel &voxel) -> bool {
				if ((int)_instances.size() >= buildview::MaxVoxels) {
					_truncated = true;
					return true;
				}
				const math::Vec4f worldPos =
					world * math::Vec4f((float)x + 0.5f, (float)y + 0.5f, (float)z + 0.5f, 1.0f);
				Instance instance;
				instance.center = math::Vec4f(worldPos.x, worldPos.y, worldPos.z, 1.0f);
				instance.color = color::fromRGBA(palette.color(voxel.getColor()));
				_instances.push_back(instance);
				const math::Vec3f p(worldPos.x, worldPos.y, worldPos.z);
				if (!_hasBounds) {
					_bounds = math::AABB<float>(p, p);
					_hasBounds = true;
				} else {
					_bounds.accumulate(p);
				}
				return false;
			},
			voxelutil::VisitSolid());
		if (_truncated) {
			break;
		}
	}

	if (_instances.size() > 1) {
		// DynamicArray::sort comparator is true when lhs > rhs (ascending).
		_instances.sort([](const Instance &a, const Instance &b) {
			if (a.center.y != b.center.y) {
				return a.center.y > b.center.y;
			}
			if (a.center.x != b.center.x) {
				return a.center.x > b.center.x;
			}
			return a.center.z > b.center.z;
		});
	}

	if (!uploadInstances()) {
		Log::error("Failed to upload build view instances");
		_instances.clear();
		return false;
	}
	return !_instances.empty();
}

void BuildViewRenderer::render(const video::Camera &camera, float progress, float bounce,
							   buildview::BuildMode mode) {
	core_trace_scoped(BuildViewRender);
	if (!_initialized || _instances.empty()) {
		return;
	}
	const int voxels = (int)_instances.size();
	const int visible = buildview::visibleCount(progress, voxels);
	if (visible <= 0) {
		return;
	}

	const math::Vec3f extents = _hasBounds ? _bounds.getWidth() : math::Vec3f(1.0f);
	const float dropScale = math::max(4.0f, math::max(extents.x, math::max(extents.y, extents.z)) * 0.35f);
	const float modeValue = (float)math::clamp((int)mode, 0, (int)buildview::BuildMode::Max - 1);

	alignas(16) shader::BuildviewData::VertData vert{};
	vert.viewprojection = camera.viewProjectionMatrix();
	vert.lightDir = math::Vec4f(0.35f, -1.0f, 0.25f, modeValue);
	vert.params = math::Vec4f(progress, bounce, (float)voxels, dropScale);
	_uniforms.update(vert);

	video::ScopedState depthTest(video::State::DepthTest, true);
	video::ScopedState depthMask(video::State::DepthMask, true);
	video::ScopedState cullFace(video::State::CullFace, true);
	video::ScopedState blend(video::State::Blend, false);

	video::ScopedShader scoped(_shader);
	_shader.setVert(_uniforms.getVertUniformBuffer());
	_buffer.bind();
	video::drawElementsInstanced(video::Primitive::Triangles, _indexCount, video::DataType::UnsignedShort,
								 (size_t)visible);
	_buffer.unbind();
}

} // namespace voxelrender
