/**
 * @file
 */
#include "SceneFog.h"
#include "math/Mat4Ops.h"
#include "ui/IMGUIEx.h"
#include "video/Camera.h"
#include "video/Renderer.h"
#include "video/ScopedFrameBuffer.h"
#include "video/ScopedState.h"
#include "video/ScopedViewPort.h"
#include "video/Shader.h"

namespace sceneui {

const video::FrameBuffer &SceneFog::render(const video::FrameBuffer &scene, const video::Camera &camera,
										   const scenegraph::SceneScriptHud::FogOfWar &fog) {
	if (fog.visibility.empty()) {
		_pixels.clear();
		return scene;
	}
	alignas(16) shader::ScenefogData::FragData frag{};
	frag.unproject = math::inverse(camera.viewProjectionMatrix());
	frag.origin = math::Vec4f(fog.origin, 0.0f);
	frag.invCell = math::Vec4f(math::Vec3f(1.0f) / fog.cellSize, (float)fog.layers);
	if (!_ready) {
		const int position = _quad.createFullscreenQuad();
		if (position == -1 || !_shader.setup() || !_data.create(frag) ||
			!_quad.addAttribute(_shader.getPosAttribute(position, &math::Vec2f::x))) {
			shutdown();
			return scene;
		}
		_ready = true;
	}
	const math::Vec2i size = scene.dimension();
	if (_output.dimension() != size || _output.handle() == video::InvalidId) {
		_output.shutdown();
		video::FrameBufferConfig cfg;
		cfg.dimension(size).colorTexture(true);
		if (!_output.init(cfg)) {
			_output.shutdown();
			return scene;
		}
		_depth.shutdown();
		video::FrameBufferConfig depth;
		depth.dimension(size).depthTexture(true).depthTextureFormat(video::TextureFormat::D32F);
		if (!_depth.init(depth)) {
			_depth.shutdown();
			_output.shutdown();
			return scene;
		}
	}
	bool dirty = _pixels.size() != fog.visibility.size() || _mask.width() != fog.width;
	const int step = dirty ? 255 : math::clamp((int)(ImGui::GetIO().DeltaTime * 1280.0f), 1, 255);
	if (dirty) {
		_pixels.clear();
		_pixels.resize(fog.visibility.size());
	}
	for (size_t i = 0; i < _pixels.size(); ++i) {
		const int prev = step == 255 ? 0 : (int)(_pixels[i] & 255u);
		const int delta = (int)fog.visibility[i] - prev;
		if (delta != 0 || step == 255) {
			_pixels[i] = (prev + math::clamp(delta, -step, step)) * 0x01010101u;
			dirty = true;
		}
	}
	if (dirty) {
		_mask.upload(video::TextureFormat::RGBA, video::TextureFilter::Linear, fog.width, fog.depth * fog.layers,
					 (const uint8_t *)_pixels.data());
	}
	const video::ScopedFrameBuffer framebuffer(_output);
	const video::ScopedViewPort viewport(0, 0, size.x, size.y);
	const video::ScopedState depth(video::State::DepthTest, false);
	const video::ScopedState scissor(video::State::Scissor, false);
	video::blitFramebuffer(scene.handle(), _depth.handle(), video::ClearFlag::Depth, size.x, size.y);
	video::bindFramebuffer(_output.handle());
	const video::ScopedState cull(video::State::CullFace, false);
	const video::ScopedState blend(video::State::Blend, false);
	const video::ScopedShader shader(_shader);
	if (!_data.update(frag) || !_shader.setFrag(_data.getFragUniformBuffer())) {
		return scene;
	}
	video::bindTexture(_shader.getBoundSceneTexUnit(), scene, video::FrameBufferAttachment::Color0);
	video::bindTexture(_shader.getBoundDepthTexUnit(), _depth, video::FrameBufferAttachment::Depth);
	_mask.bind(_shader.getBoundVisibilityTexUnit());
	if (!_quad.bind()) {
		return scene;
	}
	video::drawArrays(video::Primitive::Triangles, 6);
	_quad.unbind();
	return _output;
}

void SceneFog::shutdown() {
	_depth.shutdown();
	_output.shutdown();
	_mask.shutdown();
	_pixels.clear();
	_quad.shutdown();
	_data.shutdown();
	_shader.shutdown();
	_ready = false;
}

} // namespace sceneui
