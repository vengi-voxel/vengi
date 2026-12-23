/**
 * @file
 */

#include "voxelformat/FormatThumbnail.h"
#include "core/TraceScoped.h"
#include "ImageGenerator.h"
#include "app/App.h"
#include "color/Color.h"
#include "core/Log.h"
#include "core/StringUtil.h"
#include "image/CaptureTool.h"
#include "image/Image.h"
#include "io/File.h"
#include "io/FileStream.h"
#include "scenegraph/SceneGraph.h"
#include "scenegraph/SceneGraphNode.h"
#include "video/Camera.h"
#include "video/Renderer.h"
#include "video/ScopedState.h"
#include "video/Texture.h"
#include "voxel/MeshState.h"
#include "voxelformat/Format.h"
#include "voxelrender/BuildView.h"
#include "voxelrender/BuildViewRenderer.h"
#include "voxelrender/RenderContext.h"
#include "voxelrender/RenderUtil.h"
#include "voxelrender/SceneGraphRenderer.h"
#include "math/Vec3f.h"
#include "math/Scalar.h"

namespace voxelrender {

static image::ImagePtr volumeThumbnail(const voxel::MeshStatePtr &meshState, RenderContext &renderContext, voxelrender::SceneGraphRenderer &volumeRenderer, const voxelformat::ThumbnailContext &ctx) {
	if (!renderContext.sceneGraph) {
		Log::error("No scene graph set");
		return image::ImagePtr();
	}
	const scenegraph::SceneGraph &sceneGraph = *renderContext.sceneGraph;
	// TODO: RENDERER: use scoped state changes like video::ScopedBlendMode
	video::clearColor(ctx.clearColor);
	video::enable(video::State::DepthTest);
	video::depthFunc(video::CompareFunc::LessEqual);
	video::enable(video::State::CullFace);
	video::enable(video::State::DepthMask);
	video::enable(video::State::Blend);
	video::blendFunc(video::BlendMode::SourceAlpha, video::BlendMode::OneMinusSourceAlpha);

	video::TextureConfig textureCfg;
	textureCfg.wrap(video::TextureWrap::ClampToEdge);
	textureCfg.format(video::TextureFormat::RGBA);

	core_trace_scoped(EditorSceneRenderFramebuffer);

	video::Camera camera;

	if (ctx.useSceneCamera && sceneGraph.size(scenegraph::SceneGraphNodeType::Camera) > 0) {
		const scenegraph::SceneGraphNodeCamera &cameraNode =
			scenegraph::toCameraNode(*sceneGraph.begin(scenegraph::SceneGraphNodeType::Camera));
		camera = toCamera(ctx.outputSize, cameraNode);
		if (ctx.distance > 0.01f) {
			camera.setTargetDistance(ctx.distance);
		}
		if (ctx.useWorldPosition) {
			camera.setWorldPosition(ctx.worldPosition);
		}
	} else {
		if (ctx.useSceneCamera) {
			Log::warn("Could not find any camera in the scene");
		}

		camera.setOmega(ctx.omega);
		camera.setSize(ctx.outputSize);
		camera.setMode(video::CameraMode::Perspective);
		camera.setType(video::CameraType::Free);
		voxelrender::SceneCameraMode cameraMode = voxelrender::SceneCameraMode::Free;
		for (int i = 0; i < lengthof(voxelrender::SceneCameraModeStr); ++i) {
			if (core::string::iequals(ctx.cameraMode, voxelrender::SceneCameraModeStr[i])) {
				cameraMode = (voxelrender::SceneCameraMode)i;
				break;
			}
		}
		configureCamera(camera, sceneGraph.sceneRegion(0, true), cameraMode, ctx.farPlane, {ctx.pitch, ctx.yaw, ctx.roll});
		if (ctx.useWorldPosition) {
			camera.setRotationType(video::CameraRotationType::Eye);
			camera.setWorldPosition(ctx.worldPosition);
		}
	}
	camera.update(ctx.deltaFrameSeconds);

	renderContext.beginFrame();
	volumeRenderer.render(meshState, renderContext, camera, ctx.shadow, true);
	renderContext.resolveMultisampling();
	renderContext.renderDecals(camera);
	renderContext.applyBloom();
	renderContext.frameBuffer.unbind();
	video::FrameBuffer &display = renderContext.displayFrameBuffer();
	return display.image("thumbnail", video::FrameBufferAttachment::Color0);
}

image::ImagePtr volumeThumbnail(const scenegraph::SceneGraph &sceneGraph, const voxelformat::ThumbnailContext &ctx) {
	core::TimeProviderPtr timeProvider = app::App::getInstance()->timeProvider();
	voxelrender::SceneGraphRenderer sceneGraphRenderer(timeProvider);
	sceneGraphRenderer.construct();
	RenderContext renderContext;
	renderContext.init(ctx.outputSize);
	renderContext.renderMode = RenderMode::Scene;
	renderContext.sceneGraph = &sceneGraph;
	renderContext.onlyModels = true;
	renderContext.markLocked = false;
	const voxel::MeshStatePtr meshState = core::make_shared<voxel::MeshState>();
	meshState->construct();
	meshState->init();
	if (!sceneGraphRenderer.init(meshState->hasNormals())) {
		Log::error("Failed to initialize the renderer");
		return image::ImagePtr();
	}
	sceneGraphRenderer.setSunAngle(math::Vec3f(ctx.sunElevation, ctx.sunAzimuth, 0.0f));

	const image::ImagePtr &image = volumeThumbnail(meshState, renderContext, sceneGraphRenderer, ctx);
	sceneGraphRenderer.shutdown();
	renderContext.shutdown();
	// don't free the volumes here, they belong to the scene graph
	(void)meshState->shutdown();
	return image;
}

bool volumeTurntable(const scenegraph::SceneGraph &sceneGraph, const core::String &imageFile, voxelformat::ThumbnailContext ctx, int loops) {
	core::TimeProviderPtr timeProvider = app::App::getInstance()->timeProvider();
	voxelrender::SceneGraphRenderer sceneGraphRenderer(timeProvider);
	RenderContext renderContext;
	renderContext.init(ctx.outputSize);
	renderContext.renderMode = RenderMode::Scene;
	renderContext.sceneGraph = &sceneGraph;
	renderContext.onlyModels = true;
	renderContext.markLocked = false;
	const voxel::MeshStatePtr meshState = core::make_shared<voxel::MeshState>();
	meshState->construct();
	meshState->init();

	sceneGraphRenderer.construct();
	if (!sceneGraphRenderer.init(meshState->hasNormals())) {
		Log::error("Failed to initialize the renderer");
		return image::ImagePtr();
	}
	sceneGraphRenderer.setSunAngle(math::Vec3f(ctx.sunElevation, ctx.sunAzimuth, 0.0f));

	const core::String ext = core::string::extractExtension(imageFile);
	const core::String baseFilePath = core::string::stripExtension(imageFile);
	for (int i = 0; i < loops; ++i) {
		const core::String &filepath = core::String::format("%s_%i.%s", baseFilePath.c_str(), i, ext.c_str());
		const io::FilePtr &outfile = io::filesystem()->open(filepath, io::FileMode::SysWrite);
		io::FileStream outStream(outfile);
		const image::ImagePtr &image = volumeThumbnail(meshState, renderContext, sceneGraphRenderer, ctx);
		if (image) {
			if (!image::Image::writePNG(outStream, image->data(), image->width(), image->height(), image->components())) {
				Log::error("Failed to write image %s", filepath.c_str());
				sceneGraphRenderer.shutdown();
				renderContext.shutdown();
				// don't free the volumes here, they belong to the scene graph
				(void)meshState->shutdown();
				return false;
			} else {
				Log::info("Write image %s", filepath.c_str());
			}
		} else {
			Log::error("Failed to create thumbnail for %s", imageFile.c_str());
			sceneGraphRenderer.shutdown();
			renderContext.shutdown();
			// don't free the volumes here, they belong to the scene graph
			(void)meshState->shutdown();
			return false;
		}
		ctx.omega = math::Vec3f(0.0f, math::twoPi / (float)loops, 0.0f);
		ctx.deltaFrameSeconds += 1000.0 / (double)loops;
	}
	sceneGraphRenderer.shutdown();
	renderContext.shutdown();
	// don't free the volumes here, they belong to the scene graph
	(void)meshState->shutdown();
	return true;
}

bool volumeBuildVideo(const scenegraph::SceneGraph &sceneGraph, const core::String &videoFile,
					  const BuildVideoSettings &settings) {
	core_trace_scoped(VolumeBuildVideo);
	if (videoFile.empty()) {
		Log::error("No build video output path given");
		return false;
	}
	const math::Vec2i size(math::max(16, settings.size.x), math::max(16, settings.size.y));
	const float seconds =
		math::clamp(settings.seconds, buildview::MinSeconds, buildview::MaxSeconds);
	const float bounce = math::clamp(settings.bounce, 0.0f, 1.0f);
	const buildview::BuildMode mode =
		(settings.mode < buildview::BuildMode::Max) ? settings.mode : buildview::DefaultMode;

	BuildViewRenderer renderer;
	if (!renderer.init()) {
		Log::error("Failed to initialize build view renderer");
		return false;
	}
	if (!renderer.extract(sceneGraph, settings.frame)) {
		Log::error("No voxels found to assemble for build video");
		renderer.shutdown();
		return false;
	}
	if (renderer.truncated()) {
		Log::warn("Build video truncated to %i voxels", buildview::MaxVoxels);
	}

	RenderContext renderContext;
	if (!renderContext.init(size)) {
		Log::error("Failed to create build video framebuffer");
		renderer.shutdown();
		return false;
	}
	renderContext.enableBloom = false;

	video::Camera camera;
	camera.setMode(video::CameraMode::Perspective);
	camera.setSize(size);
	camera.setNearPlane(0.1f);
	camera.setFarPlane(10000.0f);
	math::Vec3f target = settings.cameraTarget;
	float distance = settings.cameraDistance;
	float yaw = settings.cameraYaw;
	float pitch = settings.cameraPitch;
	if (!settings.useCameraPose) {
		target = math::Vec3f(0.0f);
		distance = 80.0f;
		yaw = 0.65f;
		pitch = 0.4f;
		if (renderer.hasBounds()) {
			target = renderer.bounds().getCenter();
			distance = math::max(16.0f, math::length(renderer.bounds().getWidth()) * 1.6f);
		}
	}
	const math::Vec3f worldPos =
		target + math::Vec3f(math::sin(yaw) * math::cos(pitch), math::sin(pitch),
							 math::cos(yaw) * math::cos(pitch)) *
					 distance;
	camera.setWorldPosition(worldPos);
	camera.lookAt(target);
	camera.update(0.0);

	image::CaptureTool capture;
	if (!capture.startRecording(videoFile.c_str(), size.x, size.y)) {
		Log::error("Failed to start build video recording for %s", videoFile.c_str());
		renderContext.shutdown();
		renderer.shutdown();
		return false;
	}
	const int fps = capture.fps();
	const int frameCount = math::max(2, (int)math::ceil(seconds * (float)fps));
	const double frameDt = 1.0 / (double)fps;
	Log::info("Recording build video: %i frames at %i fps (%.1fs, bounce %.2f, mode %s) -> %s", frameCount, fps,
			  seconds, bounce, buildview::BuildModeArgs[(int)mode], videoFile.c_str());

	const math::Vec4f oldClear = video::currentClearColor();
	video::clearColor(color::Clear());
	bool ok = true;
	for (int i = 0; i < frameCount; ++i) {
		const float progressValue = frameCount <= 1 ? 1.0f : (float)i / (float)(frameCount - 1);
		{
			video::ScopedState depth(video::State::DepthTest, true);
			video::ScopedState mask(video::State::DepthMask, true);
			renderContext.beginFrame();
			renderer.render(camera, progressValue, bounce, mode);
			renderContext.resolveMultisampling();
			renderContext.sceneHasGlow = false;
			renderContext.applyBloom();
			renderContext.beginOverlays();
			renderContext.endFrame();
		}
		const image::ImagePtr frame =
			renderContext.displayFrameBuffer().image("build-frame", video::FrameBufferAttachment::Color0);
		if (!frame || !frame->isLoaded()) {
			Log::error("Failed to read build video frame %i", i);
			ok = false;
			break;
		}
		capture.enqueueFrame(frame, (double)i * frameDt);
	}
	video::clearColor(oldClear);

	if (!capture.stopRecording()) {
		Log::error("Failed to stop build video recording");
		ok = false;
	}
	if (ok && !capture.flush()) {
		Log::error("Failed to flush build video %s", videoFile.c_str());
		ok = false;
	}
	if (!ok) {
		capture.abort();
	} else {
		Log::info("Wrote build video to %s", videoFile.c_str());
	}

	renderContext.shutdown();
	renderer.shutdown();
	return ok;
}

} // namespace voxelrender

