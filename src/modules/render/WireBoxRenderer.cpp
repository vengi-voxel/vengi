/**
 * @file
 */
#include "WireBoxRenderer.h"
#include "core/ArrayLength.h"
#include "video/Renderer.h"
#include "video/ScopedBlendMode.h"
#include "video/ScopedState.h"

namespace render {

namespace {
constexpr int EdgeCount = 12;
constexpr uint16_t QuadIndices[] = {0, 1, 2, 2, 3, 0};
constexpr int IndexCount = EdgeCount * lengthof(QuadIndices);
}

bool WireBoxRenderer::init() {
	if (!video::hasFeature(video::Feature::InstancedArrays) || !_shader.setup()) {
		return false;
	}
	alignas(16) shader::WireboxData::VertData data{};
	if (!_uniforms.create(data)) {
		shutdown();
		return false;
	}
	uint16_t indices[IndexCount];
	for (int edge = 0; edge < EdgeCount; ++edge) {
		for (int i = 0; i < (int)lengthof(QuadIndices); ++i) {
			indices[edge * lengthof(QuadIndices) + i] = edge * 4 + QuadIndices[i];
		}
	}
	_instanceBuffer = _buffer.create();
	if (_instanceBuffer < 0 || _buffer.create(indices, sizeof(indices), video::BufferType::IndexBuffer) < 0) {
		shutdown();
		return false;
	}
	_buffer.setMode(_instanceBuffer, video::BufferMode::Dynamic);
	video::Attribute attributes[] = {
		_shader.getOriginAttribute(_instanceBuffer, &Instance::origin),
		_shader.getAxisxAttribute(_instanceBuffer, &Instance::axisX),
		_shader.getAxisyAttribute(_instanceBuffer, &Instance::axisY),
		_shader.getAxiszAttribute(_instanceBuffer, &Instance::axisZ),
		_shader.getColorAttribute(_instanceBuffer, &Instance::color)
	};
	for (video::Attribute &attribute : attributes) {
		attribute.divisor = 1;
		attribute.stride = sizeof(Instance);
		if (!_buffer.addAttribute(attribute)) {
			shutdown();
			return false;
		}
	}
	return true;
}

void WireBoxRenderer::shutdown() {
	_buffer.shutdown();
	_uniforms.shutdown();
	_shader.shutdown();
	_instanceBuffer = -1;
	_uploadedInstances = 0;
}

void WireBoxRenderer::clear(size_t reserve) {
	_instances.clear();
	_instances.reserve(reserve);
}

void WireBoxRenderer::add(const math::Vec3f &origin, const math::Vec3f &half, const math::Mat3f &axes,
						  const math::Vec4f &color) {
	_instances.push_back(Instance{origin, axes[0] * half.x, axes[1] * half.y, axes[2] * half.z, color});
}

void WireBoxRenderer::add(const math::OBBF &box, const math::Vec4f &color) {
	add(box.origin(), box.extents(), math::Mat3f(box.rotation()), color);
}

bool WireBoxRenderer::update() {
	_uploadedInstances = 0;
	if (!_instances.empty() && !_buffer.update(_instanceBuffer, _instances.data(), _instances.size() * sizeof(Instance))) {
		return false;
	}
	_uploadedInstances = _instances.size();
	return true;
}

bool WireBoxRenderer::render(const video::Camera &camera) {
	if (_uploadedInstances == 0) {
		return false;
	}
	const math::Vec2i &size = camera.size();
	alignas(16) shader::WireboxData::VertData data{};
	data.viewprojection = camera.viewProjectionMatrix();
	data.viewport = math::Vec4f((float)core_max(size.x, 1), (float)core_max(size.y, 1), 2.0f, 0.0f);
	if (!_uniforms.update(data)) {
		return false;
	}
	video::ScopedShader shader(_shader);
	_shader.setVert(_uniforms.getVertUniformBuffer());
	video::ScopedBlendMode blend(video::BlendMode::SourceAlpha, video::BlendMode::OneMinusSourceAlpha,
								 video::BlendEquation::Add);
	video::ScopedState depthMask(video::State::DepthMask, false);
	video::ScopedState cull(video::State::CullFace, false);
	if (!_buffer.bind()) {
		return false;
	}
	video::drawElementsInstanced(video::Primitive::Triangles, IndexCount, video::DataType::UnsignedShort,
								 _uploadedInstances);
	return _buffer.unbind();
}

} // namespace render
