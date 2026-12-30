/**
 * @file
 */

#include "Shadow.h"
#include "core/TraceScoped.h"
#include "math/Frustum.h"
#include "video/Camera.h"
#include "video/Trace.h"
#include "core/Var.h"
#include "core/Log.h"
#include "video/Renderer.h"
#include "math/Mat4f.h"
#include "math/Mat3f.h"
#include "math/Vec4f.h"
#include "math/Vec3f.h"
#include "math/Vec2i.h"
#include "math/Vec2f.h"
#include "math/Conversions.h"
#include "math/Mat4Ops.h"
#include "math/Axes.h"

namespace voxelrender {

Shadow::~Shadow() {
	core_assert_msg(_parameters.maxDepthBuffers == -1, "Shadow::shutdown() wasn't called");
}

bool Shadow::init(const ShadowParameters& parameters) {
	if (parameters.maxDepthBuffers < 1) {
		return false;
	}
	if (parameters.maxDepthBuffers > shader::VoxelShaderConstants::getMaxDepthBuffers()) {
		return false;
	}
	const int configuredSize = core::getVar(cfg::ClientShadowMapSize)->intVal();
	const int size = parameters.maxMapSize > 0 ? core_min(configuredSize, parameters.maxMapSize) : configuredSize;
	const int maxTextureSize = video::limiti(video::Limit::MaxTextureSize);
	if (size <= 0 || size > maxTextureSize) {
		Log::error("Invalid shadow map size %i (device limit: %i)", size, maxTextureSize);
		return false;
	}
	const video::FrameBufferConfig& cfg = video::defaultDepthBufferConfig(math::Vec2i(size), parameters.maxDepthBuffers);
	if (!_depthBuffer.init(cfg)) {
		Log::error("Failed to init the depthbuffer");
		_depthBuffer.shutdown();
		return false;
	}

	_parameters = parameters;
	_activeCascades = parameters.maxDepthBuffers;
	const math::Vec3f sunPos(25.0f, 100.0f, 25.0f);
	setPosition(sunPos, math::Vec3f(0.0f), math::up());
	return true;
}

void Shadow::shutdown() {
	++_depthRevision;
	_depthBuffer.shutdown();
	_parameters = ShadowParameters();
}

namespace {

void lightSpaceAABB(const math::Mat4f &lightView, const math::Vec3f *worldPts, int n, math::Vec3f &mins, math::Vec3f &maxs) {
	mins = math::Vec3f(1.0e8f);
	maxs = math::Vec3f(-1.0e8f);
	for (int i = 0; i < n; ++i) {
		const math::Vec3f lp(lightView * math::Vec4f(worldPts[i], 1.0f));
		mins = math::min(mins, lp);
		maxs = math::max(maxs, lp);
	}
}

math::AABB<float> viewBounds(const math::Mat4f &view, const math::Vec3f &mins, const math::Vec3f &maxs) {
	const math::Vec3f center(view * math::Vec4f((mins + maxs) * 0.5f, 1.0f));
	const math::Vec3f half = (maxs - mins) * 0.5f;
	const math::Vec3f extent = math::abs(math::Vec3f(view[0])) * half.x + math::abs(math::Vec3f(view[1])) * half.y +
							   math::abs(math::Vec3f(view[2])) * half.z;
	return {center - extent, center + extent};
}

math::Mat4f lightOrtho(const math::Mat4f &lightView, const math::Vec3f &lightMins, const math::Vec3f &lightMaxs,
					  const math::Vec2i &dim, float farPlane, const core::Buffer<math::AABB<float>> &offscreenLightBounds) {
	math::Vec3f center = (lightMins + lightMaxs) * 0.5f;
	const math::Vec3f extent = (lightMaxs - lightMins) * 0.5f;
	float radius = core_max(extent.x, extent.y);
	radius = core_max(radius, 8.0f);
	radius += 2.0f;

	if (dim.x > 0 && dim.y > 0) {
		const float xRound = radius * 2.0f / (float)dim.x;
		const float yRound = radius * 2.0f / (float)dim.y;
		if (xRound > 0.0f && yRound > 0.0f) {
			center.x = math::round(center.x / xRound) * xRound;
			center.y = math::round(center.y / yRound) * yRound;
		}
	}

	// Offscreen casters can extend depth towards the light, never the receiver footprint.
	const float limit = lightMaxs.z + farPlane;
	const math::AABB<float> upstream(lightMins.x, lightMins.y, lightMaxs.z, lightMaxs.x, lightMaxs.y, limit);
	float maxZ = lightMaxs.z;
	for (const math::AABB<float> &caster : offscreenLightBounds) {
		if (caster.getUpperZ() > maxZ && math::intersects(upstream, caster)) {
			maxZ = caster.getUpperZ();
		}
	}
	const float zPad = core_max(32.0f, core_max(extent.z, radius) * 0.25f);
	const float zNear = -core_min(maxZ + zPad, limit);
	float zFar = -lightMins.z + 16.0f;
	if (zFar < zNear + 1.0f) {
		zFar = zNear + 1.0f;
	}
	const math::Mat4f lightProjection = video::clipDepthZeroToOne()
		? math::orthoRH_ZO(center.x - radius, center.x + radius, center.y - radius, center.y + radius, zNear, zFar)
		: math::ortho(center.x - radius, center.x + radius, center.y - radius, center.y + radius, zNear, zFar);
	return lightProjection * lightView;
}

} // namespace

math::AABB<float> Shadow::lightSpaceBounds(const math::Vec3f &mins, const math::Vec3f &maxs) const {
	return viewBounds(_lightView, mins, maxs);
}

void Shadow::update(const video::Camera &camera, bool active, const math::Vec3f &receiverMins,
					const math::Vec3f &receiverMaxs, const core::Buffer<math::AABB<float>> &offscreenLightBounds) {
	core_trace_scoped(ShadowCalculate);

	_activeCascades = 0;
	_cascades.fill(math::Mat4f::identity());
	_distances.fill(camera.farPlane());
	if (!active) {
		return;
	}

	const bool hasReceivers = math::all(math::lessThanEqual(receiverMins, receiverMaxs));
	const math::Vec2i &dim = dimension();
	float near = camera.isOrthographic() ? camera.nearPlane() : core_max(camera.nearPlane(), 0.01f);
	float far = camera.farPlane();
	math::AABB<float> receivers;
	if (hasReceivers) {
		receivers = lightSpaceBounds(receiverMins, receiverMaxs);
		const math::AABB<float> view = viewBounds(camera.viewMatrix(), receiverMins, receiverMaxs);
		const float sceneNear = core_max(near, -view.getUpperZ());
		const float sceneFar = core_min(far, -view.getLowerZ());
		if (sceneNear < sceneFar) {
			near = sceneNear;
			far = sceneFar;
		}
	}

	const int slices = math::clamp(core::getVar(cfg::ClientShadowCascades)->intVal(), 1, _parameters.maxDepthBuffers);
	float sliceNear = near;
	for (int i = 0; i < slices; ++i) {
		const float fraction = (float)(i + 1) / (float)slices;
		float sliceFar = math::mix(near, far, fraction);
		if (!camera.isOrthographic()) {
			const float logarithmic = near * math::pow(far / near, fraction);
			sliceFar = math::mix(sliceFar, logarithmic, math::clamp(_parameters.sliceWeight, 0.0f, 1.0f));
		}
		math::Vec3f corners[math::FRUSTUM_VERTICES_MAX];
		camera.splitFrustum(sliceNear, sliceFar, corners);
		math::Vec3f lightMins;
		math::Vec3f lightMaxs;
		lightSpaceAABB(_lightView, corners, math::FRUSTUM_VERTICES_MAX, lightMins, lightMaxs);
		if (hasReceivers) {
			const math::Vec2f clippedMins = math::max(math::Vec2f(lightMins), math::Vec2f(receivers.mins()));
			const math::Vec2f clippedMaxs = math::min(math::Vec2f(lightMaxs), math::Vec2f(receivers.maxs()));
			if (clippedMins.x < clippedMaxs.x && clippedMins.y < clippedMaxs.y) {
				lightMins.x = clippedMins.x;
				lightMins.y = clippedMins.y;
				lightMaxs.x = clippedMaxs.x;
				lightMaxs.y = clippedMaxs.y;
			} else {
				lightMins = receivers.mins();
				lightMaxs = receivers.maxs();
			}
			lightMins.z = receivers.getLowerZ();
			lightMaxs.z = receivers.getUpperZ();
		}
		// Adjacent slices can cover the same receiver bounds. Render that projection once
		// and extend its depth interval to include both slices.
		const math::Mat4f projection = lightOrtho(_lightView, lightMins, lightMaxs, dim, camera.farPlane(), offscreenLightBounds);
		if (_activeCascades == 0 || _cascades[_activeCascades - 1] != projection) {
			_cascades[_activeCascades++] = projection;
		}
		_distances[_activeCascades - 1] = i == slices - 1 ? camera.farPlane() : sliceFar;
		sliceNear = sliceFar;
	}
}

bool Shadow::bind(video::TextureUnit unit) {
	const bool state = video::bindTexture(unit, _depthBuffer, video::FrameBufferAttachment::Depth);
	core_assert(state);
	return state;
}

void Shadow::render(const funcRender& renderCallback, bool clearDepthBuffer, const funcRender &needsUpdate) {
	++_depthRevision;
	renderLayers(_depthBuffer, &_cascades[0], _activeCascades, renderCallback, clearDepthBuffer, needsUpdate);
}

void Shadow::renderLayers(video::FrameBuffer &buffer, const math::Mat4f *projections, int count,
						  const funcRender &renderCallback, bool clearDepthBuffer, const funcRender &needsUpdate) {
	core_trace_scoped(ShadowPass);
	video_trace_scoped(ShadowRender);
	const bool oldBlend = video::disable(video::State::Blend);
	// Greedy voxel meshes are single-sided. Front-face culling wrote only the
	// sides away from the sun, so casters self-shadowed and cast a back-face hull.
	video::enable(video::State::CullFace);
	video::cullFace(video::Face::Back);

	video::enable(video::State::PolygonOffsetFill);
	video::polygonOffset(math::Vec2f(1.0f, 2.0f));

	video::colorMask(false, false, false, false);
	bool bound = false;
	for (int i = 0; i < count; ++i) {
		core_trace_value_scoped(ShadowCascade, i);
		if (needsUpdate && !needsUpdate(i, projections[i])) {
			continue;
		}
		if (!bound) {
			buffer.bind(false);
			bound = true;
		}
		buffer.bindTextureAttachment(video::FrameBufferAttachment::Depth, i, clearDepthBuffer);
		if (!renderCallback(i, projections[i])) {
			break;
		}
	}
	if (bound) {
		buffer.unbind();
	}
	video::colorMask(true, true, true, true);

	// Restore polygon offset state
	video::polygonOffset(math::Vec2f(0.0f));
	video::disable(video::State::PolygonOffsetFill);

	video::cullFace(video::Face::Back);
	if (oldBlend) {
		video::enable(video::State::Blend);
	}
}

const math::Vec2i& Shadow::dimension() const {
	return _depthBuffer.dimension();
}

void Shadow::setPosition(const math::Vec3f& eye, const math::Vec3f& center, const math::Vec3f& up) {
	setLightViewMatrix(math::lookAt(eye, center, up));
}

void Shadow::setLightViewMatrix(const math::Mat4f& lightView) {
	_lightView = lightView;
	_sunDirection = math::Vec3f(math::column(math::inverse(_lightView), 2));
}

math::Vec3f Shadow::sunPosition() const {
	const math::Mat3f rotMat(_lightView);
	const math::Vec3f d(_lightView[3]);
	return -d * rotMat;
}

}
