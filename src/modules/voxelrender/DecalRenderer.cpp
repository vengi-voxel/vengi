/**
 * @file
 */
#include "DecalRenderer.h"
#include "math/Mat4Ops.h"
#include "scenegraph/SceneGraph.h"
#include "scenegraph/SceneGraphImage.h"
#include "scenegraph/SceneGraphNodeData.h"
#include "video/Camera.h"
#include "video/Renderer.h"
#include "video/ScopedBlendMode.h"
#include "video/ScopedFrameBuffer.h"
#include "video/ScopedState.h"
#include "video/ScopedViewPort.h"
#include "video/Shader.h"

namespace voxelrender {

static constexpr size_t MaxDecals = 64;

bool DecalRenderer::init() {
	if (_ready) {
		return true;
	}
	alignas(16) shader::DecalData::VertData vert{};
	alignas(16) shader::DecalData::FragData frag{};
	const int position = _quad.createFullscreenQuad();
	_ready = position != -1 && _shader.setup() && _data.create(vert) && _data.create(frag) &&
			 _quad.addAttribute(_shader.getPosAttribute(position, &math::Vec2f::x));
	if (!_ready) {
		shutdown();
	}
	return _ready;
}

void DecalRenderer::render(const scenegraph::SceneGraph &graph, scenegraph::FrameIndex frame,
						   const video::Camera &camera, const video::FrameBuffer &target) {
	_decals.clear();
	core::DynamicArray<Entry> &active = _activeImages;
	for (auto i = graph.begin(scenegraph::SceneGraphNodeType::Point); i != graph.end(); ++i) {
		const scenegraph::SceneGraphNode &point = *i;
		const core::String name = point.property("decal.image");
		if (name.empty() || !graph.visibleForFrame(point, frame) || point.opacity() <= 0.0f) {
			continue;
		}
		const scenegraph::SceneGraphNodeData *data = graph.rootDataNode(name);
		if (!data || !data->hasBlobData() || !data->imageDataFormat()) {
			continue;
		}
		const math::Mat4f matrix = graph.worldMatrix(point, frame);
		const float det = math::determinant(matrix);
		if (!math::isfinite(det) || math::abs(det) < 1e-10f) {
			continue;
		}
		const scenegraph::SceneGraphNodeBlobData &blob = data->blobData();
		const auto findImage = [&](const core::DynamicArray<Entry> &entries) -> const Entry * {
			for (const Entry &entry : entries) {
				if (entry.blob == blob) {
					return &entry;
				}
			}
			return nullptr;
		};
		const Entry *entry = findImage(active);
		if (!entry) {
			entry = findImage(_images);
			if (entry) {
				active.push_back(*entry);
			} else {
				const image::ImagePtr image = scenegraph::loadEmbeddedImage(*data);
				video::TexturePtr texture;
				if (image) {
					video::TextureConfig cfg = video::createDefaultTextureConfig();
					cfg.filterMin(video::TextureFilter::LinearMipmapLinear);
					texture = core::make_shared<video::Texture>(cfg);
					texture->upload(image);
				}
				active.push_back({blob, texture});
			}
			entry = &active.back();
		}
		if (entry->texture) {
			_decals.push_back({matrix, entry->texture, point.opacity()});
		}
		if (_decals.size() == MaxDecals || active.size() == MaxDecals) {
			break;
		}
	}
	_images.clear();
	core::DynamicArray<Entry> spare = core::move(_images);
	_images = core::move(active);
	active = core::move(spare);
	if (_decals.empty() || !init()) {
		return;
	}
	const math::Vec2i size = target.dimension();
	const video::ScopedFrameBuffer framebuffer(target);
	const video::ScopedViewPort viewport(0, 0, size.x, size.y);
	const video::ScopedState scissor(video::State::Scissor, false);
	if (_depth.dimension() != size) {
		_depth.shutdown();
		video::FrameBufferConfig cfg;
		cfg.dimension(size).depthTexture(true).depthTextureFormat(video::TextureFormat::D32F);
		if (!_depth.init(cfg)) {
			_depth.shutdown();
			return;
		}
	}
	// Sampling depth from the current draw target would create a feedback loop.
	video::blitFramebuffer(target.handle(), _depth.handle(), video::ClearFlag::Depth, size.x, size.y);
	video::bindFramebuffer(target.handle());
	const video::ScopedState depth(video::State::DepthTest, false);
	const video::ScopedState writeDepth(video::State::DepthMask, false);
	const video::ScopedState cull(video::State::CullFace, false);
	const video::ScopedBlendMode blend(video::BlendMode::SourceAlpha, video::BlendMode::OneMinusSourceAlpha,
									   video::BlendEquation::Add);
	const video::ScopedShader shader(_shader);
	const video::FrameBufferAttachment attachments[] = {video::FrameBufferAttachment::Color0,
														video::FrameBufferAttachment::Color1};
	video::drawBuffers(1, attachments);
	for (const Projection &decal : _decals) {
		alignas(16) shader::DecalData::VertData vert{};
		alignas(16) shader::DecalData::FragData frag{};
		vert.projector = camera.viewProjectionMatrix() * decal.transform;
		frag.unproject = math::inverse(vert.projector);
		frag.opacity = decal.opacity;
		if (!_data.update(vert) || !_data.update(frag) || !_shader.setVert(_data.getVertUniformBuffer()) ||
			!_shader.setFrag(_data.getFragUniformBuffer())) {
			break;
		}
		video::bindTexture(_shader.getBoundDepthTexUnit(), _depth, video::FrameBufferAttachment::Depth);
		video::bindTexture(_shader.getBoundDecalTexUnit(), decal.texture);
		if (_quad.bind()) {
			video::drawArrays(video::Primitive::Triangles, 6);
			_quad.unbind();
		}
	}
	video::drawBuffers(2, attachments);
}

void DecalRenderer::shutdown() {
	_images.release();
	_activeImages.release();
	_decals.release();
	_depth.shutdown();
	_quad.shutdown();
	_data.shutdown();
	_shader.shutdown();
	_ready = false;
}

} // namespace voxelrender
