/**
 * @file
 */

#include "TestSceneGraphRenderer.h"
#include "core/Log.h"
#include "core/ConfigVar.h"
#include "core/Var.h"
#include "image/Image.h"
#include "io/BufferedReadWriteStream.h"
#include "scenegraph/SceneGraphNodeData.h"
#include "scenegraph/SceneGraphUtil.h"
#include "palette/Palette.h"
#include "scenegraph/SceneGraphNode.h"
#include "scenegraph/SceneGraphNodeLight.h"
#include "testcore/TestAppMain.h"
#include "video/ScopedState.h"
#include "video/Types.h"
#include "voxel/RawVolume.h"
#include "voxel/Region.h"
#include "voxel/Voxel.h"
#include "voxelgenerator/ShapeGenerator.h"
#include "voxelrender/RenderUtil.h"
#include "math/Quatf.h"
#include "math/QuatOps.h"
#include "math/Vec3i.h"
#include "math/Vec3f.h"
#include "math/Scalar.h"


TestSceneGraphRenderer::TestSceneGraphRenderer(const io::FilesystemPtr &filesystem,
											   const core::TimeProviderPtr &timeProvider)
	: Super(filesystem, timeProvider), _renderer(timeProvider) {
	init(ORGANISATION, "testscenegraphrenderer");
	setCameraMotion(true);
	setRenderPlane(true);
	setRenderAxis(true);
	registerArg("--decal").setDescription("Project a translucent color pattern onto the sphere").addFlag(ARGUMENT_FLAG_BOOL);
	registerArg("--bvh-pages").setDescription("Trace BVH shadow pages on demand").addFlag(ARGUMENT_FLAG_BOOL);
	registerArg("--bvh").setDescription("Trace the transformed models through the scene BVH").addFlag(ARGUMENT_FLAG_BOOL);
	registerArg("--gray-sphere").setDescription("Render the sphere in grayscale").addFlag(ARGUMENT_FLAG_BOOL);
	registerArg("--glass-cube").setDescription("Render a translucent cube over the background").addFlag(ARGUMENT_FLAG_BOOL);
	registerArg("--toggle-raycast").setDescription("Switch voxel renderers at frames 3 and 8").addFlag(ARGUMENT_FLAG_BOOL);
	registerArg("--game-lights").setDescription("Render the game view with overlapping point lights").addFlag(ARGUMENT_FLAG_BOOL);
	registerArg("--shadow-close").setDescription("Inspect contact shadows close to the first casters").addFlag(ARGUMENT_FLAG_BOOL);
	registerArg("--shadow-lod").setDescription("Check shadows on a thin patterned floor").addFlag(ARGUMENT_FLAG_BOOL);
	registerArg("--shadow-grid").setDescription("Render a grid of shadow casters (side length, up to 32)");
	registerArg("--shadow-motion").setDescription("Move a caster across the shadow grid").addFlag(ARGUMENT_FLAG_BOOL);
	registerArg("--shadow-outlier").setDescription("Add a voxel far below the shadow receivers").addFlag(ARGUMENT_FLAG_BOOL);
}

app::AppState TestSceneGraphRenderer::onInit() {
	app::AppState state = Super::onInit();
	if (state != app::AppState::Running) {
		return state;
	}

	if (hasArg("--bvh") || hasArg("--bvh-pages")) {
		core::getVar(cfg::RenderRaycast)->setVal(false);
		using video::VoxelBVHMode;
		const VoxelBVHMode mode = hasArg("--bvh-pages") ? VoxelBVHMode::ForcedPages : VoxelBVHMode::ForcedDirect;
		core::getVar(cfg::RenderVoxelBVH)->setVal((int)mode);
	}

	_meshState = core::make_shared<voxel::MeshState>();
	_meshState->construct();
	if (!_meshState->init()) {
		Log::error("Failed to init mesh state");
		return app::AppState::InitFailure;
	}

	_renderer.construct();
	if (!_renderer.init(_meshState->hasNormals())) {
		Log::error("Failed to init scene graph renderer");
		return app::AppState::InitFailure;
	}

	if (!_renderContext.init(windowDimension())) {
		Log::error("Failed to init render context");
		return app::AppState::InitFailure;
	}
	_renderContext.renderMode = voxelrender::RenderMode::Scene;
	_renderContext.sceneGraph = &_sceneGraph;
	_renderContext.onlyModels = true;

	// create the first model node - a sphere
	{
		const voxel::Region region(0, 0, 0, 31, 31, 31);
		voxel::RawVolume *volume = new voxel::RawVolume(region);
		const math::Vec3i center = region.getCenter();
		const int diameter = 29;
		const math::Vec3i centerBottom(center.x, region.getLowerY(), center.z);
		voxelgenerator::shape::createEllipse(*volume, centerBottom, math::Axis::Y, diameter, diameter, diameter,
											 voxel::createVoxel(voxel::VoxelType::Generic, 1));

		scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
		node.setVolume(volume);
		node.setName("sphere");
		palette::Palette pal;
		pal.nippon();
		if (hasArg("--gray-sphere")) {
			pal.setEmit(1);
			node.setProperty("render_gray", "true");
			_renderContext.gameView = true;
		}
		node.setPalette(pal);
		scenegraph::SceneGraphTransform transform;
		const math::Quatf orientation =
			math::angleAxis(math::radians(25.0f), math::Vec3f(1.0f, 0.0f, 0.0f)) *
			math::angleAxis(math::radians(35.0f), math::Vec3f(0.0f, 1.0f, 0.0f)) *
			math::angleAxis(math::radians(15.0f), math::Vec3f(0.0f, 0.0f, 1.0f));
		transform.setLocalOrientation(orientation);
		const scenegraph::FrameIndex frameIdx = 0;
		node.setTransform(frameIdx, transform);
		_sceneGraph.emplace(core::move(node));
	}

	// create a second model node - a cube, offset to the side
	{
		const voxel::Region region(0, 0, 0, 15, 15, 15);
		voxel::RawVolume *volume = new voxel::RawVolume(region);
		const bool glass = hasArg("--glass-cube");
		const voxel::VoxelType type = glass ? voxel::VoxelType::Transparent : voxel::VoxelType::Generic;
		voxelgenerator::shape::createCubeNoCenter(*volume, region.getLowerCorner(), region.getWidthInVoxels(),
												  region.getHeightInVoxels(), region.getDepthInVoxels(),
												  voxel::createVoxel(type, 2));

		scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
		node.setVolume(volume);
		node.setName("cube");
		palette::Palette pal;
		pal.nippon();
		if (glass) {
			pal.setColor(2, color::RGBA(40, 160, 255, 128));
		}
		node.setPalette(pal);
		scenegraph::SceneGraphTransform transform;
		transform.setLocalTranslation(math::Vec3f(40.0f, 0.0f, 0.0f));
		const math::Quatf orientation =
			math::angleAxis(math::radians(20.0f), math::Vec3f(1.0f, 0.0f, 0.0f)) *
			math::angleAxis(math::radians(30.0f), math::Vec3f(0.0f, 1.0f, 0.0f)) *
			math::angleAxis(math::radians(10.0f), math::Vec3f(0.0f, 0.0f, 1.0f));
		transform.setLocalOrientation(orientation);
		const scenegraph::FrameIndex frameIdx = 0;
		node.setTransform(frameIdx, transform);
		_sceneGraph.emplace(core::move(node));
	}

	if (hasArg("--decal")) {
		const uint8_t pixels[] = {255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255, 0, 0, 0, 0};
		io::BufferedReadWriteStream png;
		scenegraph::SceneGraphNodeData image;
		image.setName("Pattern");
		image.setProperty(scenegraph::PropMimetype, "image/png");
		if (!image::Image::writePNG(png, pixels, 2, 2, 4) || !image.setBlobData(png.getBuffer(), png.size())) {
			return app::AppState::InitFailure;
		}
		_sceneGraph.emplace(core::move(image));
		scenegraph::SceneGraphNode point(scenegraph::SceneGraphNodeType::Point);
		point.setProperty("decal.image", "Pattern");
		point.transform().setLocalTranslation({15, 15, 15});
		point.transform().setLocalScale({22, 22, 32});
		_sceneGraph.emplace(core::move(point));
	}

	const bool shadowLod = hasArg("--shadow-lod");
#ifdef IMGUI_ENABLE_TEST_ENGINE
	if (shadowLod || hasArg("--decal")) {
		_showTestEngine = false;
	}
#endif
	if (hasArg("--shadow-grid") || hasArg("--shadow-close") || shadowLod) {
		core::getVar(cfg::ClientShadowMap)->setVal(true);
		const int side = math::clamp(getArgVal("--shadow-grid", "8").toInt(), 1, 32);
		for (int z = 0; z < side; ++z) {
			for (int x = 0; x < side; ++x) {
				const auto &source = _sceneGraph.node(1 + (x + z) % 2);
				const int id = z % 2 ? scenegraph::copyNodeToSceneGraph(_sceneGraph, source, 0)
									: scenegraph::createNodeReference(_sceneGraph, source);
				auto &transform = _sceneGraph.node(id).transform();
				transform.setLocalTranslation({x * 40.0f, 0.0f, z * 40.0f});
				if (x % 2) {
					transform.setLocalScale({-1.0f, 1.0f, 1.0f});
				}
			}
		}
		scenegraph::SceneGraphNode floor(scenegraph::SceneGraphNodeType::Model);
		const int height = shadowLod ? 3 : 2;
		floor.createVolume(voxel::Region(-40, -height, -40, side * 40, shadowLod ? 0 : -1, side * 40));
		voxelgenerator::shape::createCubeNoCenter(*floor.volume(), floor.region().getLowerCorner(),
			floor.region().getWidthInVoxels(), height, floor.region().getDepthInVoxels(),
			voxel::createVoxel(voxel::VoxelType::Generic, 3));
		if (shadowLod) {
			// Keep the receiver above the mesh simplification threshold.
			for (int z = -40; z <= side * 40; ++z) {
				for (int x = -40; x <= side * 40; ++x) {
					if (((x / 4 + z / 4) & 1) != 0) {
						floor.volume()->setVoxel(x, -1, z, voxel::createVoxel(voxel::VoxelType::Generic, 4));
					}
				}
			}
		}
		palette::Palette pal;
		pal.nippon();
		floor.setPalette(pal);
		_sceneGraph.emplace(core::move(floor));
	}

	_sceneGraph.updateTransforms();

	const voxel::Region sceneRegion = _sceneGraph.sceneRegion();
	voxelrender::configureCamera(camera(), sceneRegion, voxelrender::SceneCameraMode::Free, 500.0f);
	if (hasArg("--glass-cube")) {
		setRenderPlane(false);
		setRenderAxis(false);
		_renderContext.gameView = true;
		camera().setRotationType(video::CameraRotationType::Eye);
		camera().setWorldPosition({110, 30, 55});
		camera().lookAt({24, 14, 14});
	}
	if (hasArg("--shadow-close") || shadowLod) {
		setRenderPlane(false);
		setRenderAxis(false);
		camera().setRotationType(video::CameraRotationType::Eye);
		camera().setNearPlane(0.1f);
		camera().setTargetDistance(100.0f);
		if (shadowLod) {
			camera().setWorldPosition({80.0f, 105.0f, 200.0f});
			camera().setTarget({80.0f, 0.0f, 80.0f});
			camera().lookAt(camera().target());
		} else {
			camera().setWorldPosition({65.0f, 6.0f, 65.0f});
			camera().setTarget({85.0f, 1.0f, 85.0f});
			camera().lookAt(camera().target());
		}
		_renderer.setSunAngle({35.0f, 90.3f, 0.0f});
	}
	camera().update(0.0);
	if (hasArg("--game-lights")) {
		_renderContext.gameView = true;
		_renderContext.shadowSceneLight = true;
		if (shadowLod || hasArg("--shadow-close")) {
			_renderer.setAmbientColor({0.5f, 0.6f, 0.7f});
			scenegraph::SceneGraphNodeLight sun;
			sun.setLightType(scenegraph::LightType::Directional);
			const math::Vec3f direction = voxelrender::sunDirectionFromAngle({50.0f, 52.0f, 0.0f});
			sun.transform().setLocalOrientation(math::rotation({0, 0, 1}, direction));
			sun.setIntensity(1.35f);
			sun.setAngularRadius(0.85f);
			_sceneGraph.emplace(core::move(sun));
			// A glowing strip casts colored light onto the adjacent floor.
			scenegraph::SceneGraphNode strip(scenegraph::SceneGraphNodeType::Model);
			strip.createVolume(voxel::Region(79, 0, 74, 88, 2, 74));
			strip.volume()->fill(voxel::createVoxel(voxel::VoxelType::Generic, 1));
			strip.palette().setColor(1, color::RGBA(255, 62, 18));
			strip.palette().setEmit(1);
			_sceneGraph.emplace(core::move(strip));
		}
		for (int i = 0; i < 4; ++i) {
			scenegraph::SceneGraphNodeLight light;
			light.setLightType(scenegraph::LightType::Point);
			light.setRange(90.0f);
			light.setIntensity(1500.0f);
			light.transform().setLocalTranslation({(i & 1) ? 45.0f : -10.0f, 35.0f, (i & 2) ? 45.0f : -10.0f});
			_sceneGraph.emplace(core::move(light));
		}
		_sceneGraph.updateTransforms();
	}
	if (hasArg("--shadow-outlier")) {
		scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
		node.createVolume(voxel::Region(0, 0));
		node.volume()->setVoxel(0, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 1));
		node.setPalette(_sceneGraph.node(1).palette());
		node.transform().setLocalTranslation({80.0f, -5000.0f, 80.0f});
		_sceneGraph.emplace(core::move(node));
		_sceneGraph.updateTransforms();
	}

	return state;
}

void TestSceneGraphRenderer::doRender() {
	if (hasArg("--shadow-motion")) {
		_sceneGraph.node(1).transform().setLocalTranslation({50.0f + (float)(_frameCounter % 60), 10.0f, 65.0f});
		_sceneGraph.updateTransforms();
	}
	if (hasArg("--toggle-raycast") && (_frameCounter == 3 || _frameCounter == 8)) {
		const core::VarPtr &raycast = core::getVar(cfg::RenderRaycast);
		raycast->setVal(!raycast->boolVal());
	}
	video::ScopedState scopedDepth(video::State::DepthTest, true);
	video::ScopedState scopedCull(video::State::CullFace, true);
	video::ScopedState scopedDepthMask(video::State::DepthMask, true);
	video::ScopedState scopedBlend(video::State::Blend, true);

	if (!hasArg("--decal") && !hasArg("--game-lights") && !hasArg("--glass-cube")) {
		_renderer.render(_meshState, _renderContext, camera(), true, true);
		return;
	}
	const math::Vec2i size = frameBufferDimension();
	_renderContext.resize(size);
	_renderContext.beginFrame();
	_renderer.render(_meshState, _renderContext, camera(), true, true);
	_renderContext.resolveMultisampling();
	_renderContext.renderDecals(camera());
	_renderContext.beginOverlays();
	_renderContext.endFrame();
	video::blitFramebuffer(_renderContext.displayFrameBuffer().handle(), video::InvalidId, video::ClearFlag::Color, size.x, size.y);
}

app::AppState TestSceneGraphRenderer::onCleanup() {
	_renderer.clear(_meshState);
	_renderer.shutdown();
	_renderContext.shutdown();
	if (_meshState) {
		(void)_meshState->shutdown();
	}
	return Super::onCleanup();
}

TEST_APP(TestSceneGraphRenderer)
