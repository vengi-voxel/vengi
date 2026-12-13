/**
 * @file
 */

#include "BuildViewRenderer.h"
#include "color/ColorUtil.h"
#include "core/Algorithm.h"
#include "core/Log.h"
#include "core/TraceScoped.h"
#include "core/collection/Buffer.h"
#include "core/collection/DynamicMap.h"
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

using buildview::Instance;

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
	_preview = {};
	_buffer.shutdown();
	_uniforms.shutdown();
	if (_initialized) {
		_shader.shutdown();
	}
	_initialized = false;
	_meshVertices = -1;
	_meshIndices = -1;
	_instancesBuffer = -1;
	_indexCount = 0;
}

static BuildViewRenderer::Sources collectSources(const scenegraph::SceneGraph &sceneGraph, scenegraph::FrameIndex frame) {
	BuildViewRenderer::Sources sources;
	for (const auto &entry : sceneGraph.nodes()) {
		const scenegraph::SceneGraphNode &node = entry->value;
		if (!node.isAnyModelNode() || !sceneGraph.visibleForFrame(node, frame)) {
			continue;
		}
		if (const voxel::RawVolume *volume = sceneGraph.resolveVolume(node)) {
			sources.push_back({volume, sceneGraph.worldMatrix(node, frame), sceneGraph.resolvePalette(node), {}});
		}
	}
	return sources;
}

core::SharedPtr<BuildViewRenderer::Sources> BuildViewRenderer::snapshot(const scenegraph::SceneGraph &sceneGraph,
																	  scenegraph::FrameIndex frame) {
	auto sources = core::make_shared<Sources>(collectSources(sceneGraph, frame));
	core::DynamicMap<const voxel::RawVolume *, core::SharedPtr<voxel::RawVolume>> copies;
	for (Source &source : *sources.get()) {
		auto copy = copies.find(source.volume);
		if (copy == copies.end()) {
			auto snapshot = core::make_shared<voxel::RawVolume>(*source.volume);
			if (!snapshot->isContiguous() && !snapshot->isSparse()) {
				return {};
			}
			copies.put(source.volume, snapshot);
			source.ownedVolume = core::move(snapshot);
		} else {
			source.ownedVolume = copy->value;
		}
		source.volume = source.ownedVolume.get();
	}
	return sources;
}

core::SharedPtr<buildview::Preview> BuildViewRenderer::prepare(const Sources &sources, core::IProgress &progress) {
	core_trace_scoped(BuildViewExtract);
	auto preview = core::make_shared<buildview::Preview>();
	preview->instances.reserve(4096);
	core::ProgressRange extraction(progress, 0.0f, 0.85f);
	core::StepProgress steps(extraction, (int)sources.size());
	int sourceIndex = 0;
	for (const Source &source : sources) {
		const voxel::Region &region = source.volume->region();
		const math::Vec3i mins = region.getLowerCorner();
		const math::Vec3i maxs = region.getUpperCorner();
		const auto append = [&](int x, int y, int z, const voxel::Voxel &voxel) {
			if ((int)preview->instances.size() >= buildview::MaxVoxels) {
				preview->truncated = true;
				return true;
			}
			const math::Vec4f worldPos =
				source.world * math::Vec4f((float)x + 0.5f, (float)y + 0.5f, (float)z + 0.5f, 1.0f);
			const math::Vec3f center(worldPos);
			if (preview->instances.empty()) {
				preview->bounds = math::AABB<float>(center, center);
			} else {
				preview->bounds.accumulate(center);
			}
			if (preview->instances.size() == preview->instances.capacity()) {
				preview->instances.reserve(core_min(preview->instances.capacity() * 2, (size_t)buildview::MaxVoxels));
			}
			preview->instances.push_back({math::Vec4f(center, 1.0f), color::fromRGBA(source.palette.color(voxel.getColor()))});
			return false;
		};

		// Check cancellation even while scanning empty slices.
		for (int64_t z = mins.z; z <= maxs.z && !preview->truncated; z += 16) {
			if (progress.cancelled()) {
				return {};
			}
			const int last = (int)core_min(z + 15, (int64_t)maxs.z);
			const voxel::Region slices(math::Vec3i(mins.x, mins.y, (int)z), math::Vec3i(maxs.x, maxs.y, last));
			voxelutil::visitVolume(*source.volume, slices, append, voxelutil::VisitSolid());
			steps.report(sourceIndex, (float)((int64_t)last - mins.z + 1) / (float)region.getDepthInVoxels());
		}
		if (preview->truncated) {
			break;
		}
		++sourceIndex;
	}

	if (progress.cancelled()) {
		return {};
	}
	progress.setProgress(0.85f);
	if (preview->instances.size() > 1) {
		const auto &instances = preview->instances;
		core::Buffer<size_t> order(instances.size());
		for (size_t i = 0; i < order.size(); ++i) {
			order[i] = i;
		}
		const auto less = [&instances](size_t lhs, size_t rhs) {
			const math::Vec4f &a = instances[lhs].center;
			const math::Vec4f &b = instances[rhs].center;
			if (a.y != b.y) {
				return a.y < b.y;
			}
			if (a.x != b.x) {
				return a.x < b.x;
			}
			if (a.z != b.z) {
				return a.z < b.z;
			}
			// Overlapping voxels retain their extraction order.
			return lhs < rhs;
		};

		constexpr size_t chunkSize = 4096;
		for (size_t start = 0; start < order.size(); start += chunkSize) {
			if (progress.cancelled()) {
				return {};
			}
			core::sort(order.begin() + start, order.begin() + core_min(start + chunkSize, order.size()), less);
		}
		for (size_t width = chunkSize; width < order.size(); width *= 2) {
			for (size_t start = 0; start + width < order.size(); start += width * 2) {
				if (progress.cancelled()) {
					return {};
				}
				core::inplace_merge(order.begin() + start, order.begin() + start + width,
									order.begin() + core_min(start + width * 2, order.size()), less);
			}
		}

		core::DynamicArray<Instance> sorted;
		sorted.reserve(order.size());
		for (const size_t index : order) {
			sorted.push_back(instances[index]);
		}
		preview->instances = core::move(sorted);
	}
	if (progress.cancelled()) {
		return {};
	}
	progress.setProgress(1.0f);
	return preview;
}

bool BuildViewRenderer::upload(buildview::Preview &&preview) {
	if (!preview.instances.empty() &&
		!_buffer.update(_instancesBuffer, preview.instances.data(), preview.instances.size() * sizeof(Instance), true)) {
		Log::error("Failed to upload build view instances");
		return false;
	}
	_preview = core::move(preview);
	return true;
}

bool BuildViewRenderer::extract(const scenegraph::SceneGraph &sceneGraph, scenegraph::FrameIndex frame) {
	auto preview = prepare(collectSources(sceneGraph, frame), core::NullProgress::get());
	return preview && upload(core::move(*preview.get())) && voxelCount() > 0;
}

void BuildViewRenderer::render(const video::Camera &camera, float progress, float bounce,
							   buildview::BuildMode mode) {
	core_trace_scoped(BuildViewRender);
	if (!_initialized || _preview.instances.empty()) {
		return;
	}
	const int voxels = (int)_preview.instances.size();
	const int visible = buildview::visibleCount(progress, voxels);
	if (visible <= 0) {
		return;
	}

	const math::Vec3f extents = _preview.bounds.getWidth();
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
