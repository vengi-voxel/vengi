/**
 * @file
 */

#include "voxelrender/Shadow.h"
#include "voxelrender/SceneGraphRenderer.h"
#include "voxelrender/WorldGrid.h"
#include "color/RGBA.h"
#include "core/ConfigVar.h"
#include "core/Platform.h"
#include "core/ScopedValue.h"
#include "core/SharedPtr.h"
#include "core/TimeProvider.h"
#include "core/UUID.h"
#include "core/Var.h"
#include "io/BufferedReadWriteStream.h"
#include "palette/Material.h"
#include "palette/Palette.h"
#include "scenegraph/SceneGraph.h"
#include "scenegraph/SceneGraphNode.h"
#include "scenegraph/SceneGraphNodeData.h"
#include "scenegraph/SceneGraphNodeLight.h"
#include "scenegraph/SceneGraphUtil.h"
#include "util/VarUtil.h"
#include "video/Camera.h"
#include "video/Texture.h"
#include "video/Types.h"
#include "video/tests/AbstractGLTest.h"
#include "voxel/MeshState.h"
#include "voxel/SurfaceExtractor.h"
#include "voxel/RawVolume.h"
#include "voxel/Voxel.h"
#include "voxelrender/BrickGrid.h"
#include "voxelrender/ImageGenerator.h"
#include "voxelrender/RenderContext.h"
#include "voxelrender/RenderUtil.h"
#include "voxelformat/FormatThumbnail.h"
#include "image/Image.h"
#include "math/QuatOps.h"
#include "math/Vec4f.h"
#include "math/Vec3f.h"
#include "math/Vec2i.h"

namespace voxelrender {

using video::VoxelBVHMode;

TEST(BVHShadowTest, testAutoSelectionRejectsOutliersAndSmallGains) {
	const auto choose = [](uint64_t pages) {
		BVHShadowTimings timings;
		EXPECT_FALSE(timings.usePages());
		timings.record(1000);
		timings.record(100);
		timings.record(100);
		EXPECT_TRUE(timings.usePages());
		timings.record(pages);
		timings.record(2000);
		timings.record(pages);
		EXPECT_TRUE(timings.complete());
		return timings.usePages();
	};
	EXPECT_TRUE(choose(80));
	EXPECT_TRUE(choose(90));
	EXPECT_FALSE(choose(95));
	EXPECT_FALSE(choose(150));
	EXPECT_FALSE(choose(0));
}

TEST(BrickGridTest, testDirectionalBoxLimits) {
	// Check the empty strips in a full block and a partial block.
	uint32_t cells[13] = {};
	cells[0] = 0x101u;
	cells[7] = 0xffffffffu;
	cells[12] = 0x280u;
	buildBVHBrickGrid(cells, {13, 1, 1});
	EXPECT_EQ(0x101u, cells[0]);
	EXPECT_EQ(0xffffffffu, cells[7]);
	EXPECT_EQ(0x280u, cells[12]);
	for (int x = 1; x < 12; ++x) {
		if (x == 7) {
			continue;
		}
		EXPECT_EQ(1u, cells[x] >> 30u);
		EXPECT_EQ(x < 7 ? 1u : 0u, (cells[x] >> 8u) & 7u);
		EXPECT_EQ(x < 7 ? 6u : 3u, (cells[x] >> 11u) & 7u);
	}
}

TEST(BrickGridTest, testBVHShadowBoxGrowthOrder) {
	// In XZY storage the diagonal blocker permits growth along Y or Z, but not both.
	uint32_t cells[4] = {0, 0, 0, 0x101u};
	buildBVHBrickGrid(cells, {1, 2, 2});
	EXPECT_EQ(0u, (cells[0] >> 17u) & 7u); // Z
	EXPECT_EQ(1u, (cells[0] >> 23u) & 7u); // Y
	EXPECT_EQ(0x101u, cells[3]);
}

TEST(BrickGridTest, testDirectionalSpansStayEmpty) {
	const math::Vec3i size(137, 13, 9);
	const int n = size.x * size.y * size.z;
	core::Buffer<uint32_t> grid(n);
	for (int i = 0; i < n; ++i) {
		if (i % size.x < 17 && i % 11 == 0) {
			grid[i] = 0xfe000081u;
		}
	}
	const core::Buffer<uint32_t> original(grid);
	buildBVHBrickGrid(grid.data(), size);
	int levels = 0;
	for (int i = 0; i < n; ++i) {
		const uint32_t word = grid[i];
		if (original[i]) {
			ASSERT_EQ(original[i], word);
			continue;
		}
		ASSERT_EQ(0u, word & 255u);
		const int level = word >> 30u;
		ASSERT_GT(level, 0);
		levels |= 1 << level;
		const int w = 1 << (3 * (level - 1));
		const math::Vec3i cell(i % size.x, i / size.x % size.y, i / (size.x * size.y));
		math::Vec3i lo, hi;
		for (int d = 0; d < 3; ++d) {
			const int spans = word >> (8 + 6 * d);
			const int block = cell[d] & -(8 * w);
			lo[d] = block + (spans & 7) * w;
			hi[d] = block + (1 + ((spans >> 3) & 7)) * w;
			ASSERT_LE(lo[d], cell[d]);
			ASSERT_GT(hi[d], cell[d]);
			ASSERT_GE(lo[d], 0);
		}
		for (int z = lo.z; z < core_min(hi.z, size.z); ++z) {
			for (int y = lo.y; y < core_min(hi.y, size.y); ++y) {
				for (int x = lo.x; x < core_min(hi.x, size.x); ++x) {
					if (original[(z * size.y + y) * size.x + x]) {
						FAIL() << i;
					}
				}
			}
		}
	}
	EXPECT_EQ(14, levels);
}

TEST(BrickGridTest, testPartialBlocksAndAtlasLayers) {
	EXPECT_EQ(math::Vec3i(1), brickAtlasDimensions(0, 4));
	EXPECT_EQ(math::Vec3i(4, 4, 2), brickAtlasDimensions(17, 4));
	uint32_t cells[13] = {BrickIdBias, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
	buildEmptySpaceHierarchy(cells, {13, 1, 1});
	EXPECT_EQ(BrickIdBias, cells[0]);
	EXPECT_EQ(0u, cells[1]);
	EXPECT_EQ(1u, cells[2]);
	EXPECT_EQ(2u, cells[7]);
	EXPECT_EQ(3u, cells[8]);
	EXPECT_EQ(3u, cells[12]);
}

TEST(BrickGridTest, testBVHSpansPreserveOccupiedBricks) {
	uint32_t cells[13] = {};
	cells[0] = 0x180u;
	cells[12] = 0x201u;
	buildBVHBrickGrid(cells, {13, 1, 1});
	EXPECT_EQ(0x180u, cells[0]);
	for (int i = 1; i < 12; ++i) {
		EXPECT_EQ(1u, cells[i] >> 30u);
	}
	EXPECT_EQ(0x201u, cells[12]);
	uint32_t partial[9] = {};
	partial[8] = 0x101u;
	buildBVHBrickGrid(partial, {1, 1, 9});
	EXPECT_EQ(2u, partial[7] >> 30u);
	EXPECT_EQ(0x101u, partial[8]);
}

TEST(BrickGridTest, testBVHLargeEmptyBlocksAndBoundaries) {
	const math::Vec3i size(137, 19, 19);
	core::Buffer<uint32_t> cells(size.x * size.y * size.z);
	const auto index = [&](int x, int y, int z) {
		return (z * size.y + y) * size.x + x;
	};
	cells[index(7, 7, 7)] = 0x180u;
	cells[index(136, 18, 18)] = 0x201u;
	buildBVHBrickGrid(cells.data(), size);
	EXPECT_EQ(0x180u, cells[index(7, 7, 7)]);
	EXPECT_EQ(1u, cells[index(6, 7, 7)] >> 30u);
	EXPECT_EQ(2u, cells[index(8, 8, 8)] >> 30u);
	EXPECT_EQ(2u, cells[index(63, 8, 8)] >> 30u);
	EXPECT_EQ(3u, cells[index(64, 8, 8)] >> 30u);
	EXPECT_EQ(3u, cells[index(127, 0, 0)] >> 30u);
	EXPECT_EQ(2u, cells[index(128, 8, 8)] >> 30u);
	EXPECT_EQ(1u, cells[index(136, 17, 18)] >> 30u);
	EXPECT_EQ(0x201u, cells[index(136, 18, 18)]);
}

class TestableSceneGraphRenderer : public SceneGraphRenderer {
public:
	TestableSceneGraphRenderer(const core::TimeProviderPtr &timeProvider) : SceneGraphRenderer(timeProvider) {
	}
	using SceneGraphRenderer::prepare;
	bool usingBVH() const { return _volumeRenderer.usingBVH(); }
};

class SceneGraphRendererTest : public video::AbstractGLTest {
protected:
	voxel::MeshStatePtr _meshState;
	TestableSceneGraphRenderer _renderer;

	SceneGraphRendererTest() : _renderer(core::make_shared<core::TimeProvider>()) {
	}

	virtual bool useRaycast() const { return false; }

	void SetUp() override {
		Super::SetUp();
		if (IsSkipped()) {
			return;
		}
		video::ShaderVarState state;
		setShaderVars(state);
		core::Var::registerVar(core::VarDef(cfg::RenderVoxelBVH, (int)VoxelBVHMode::Disabled,
										   (int)VoxelBVHMode::Disabled, (int)VoxelBVHMode::ForcedPages, "", ""));
		core::Var::registerVar(core::VarDef(cfg::RenderRaycast, false, "", ""))->setVal(useRaycast());
		_meshState = core::make_shared<voxel::MeshState>();
		_meshState->construct();
		ASSERT_TRUE(_meshState->init());
		_renderer.construct();
		ASSERT_TRUE(_renderer.init(false));
		ASSERT_EQ(useRaycast(), _renderer.raycasting());
	}

	void TearDown() override {
		if (_meshState) {
			_renderer.shutdown();
			(void)_meshState->shutdown();
			_meshState = voxel::MeshStatePtr();
		}
		Super::TearDown();
	}

private:
	using Super = video::AbstractGLTest;
};

class ForwardRendererTest : public SceneGraphRendererTest, public ::testing::WithParamInterface<bool> {
	bool useRaycast() const override { return GetParam(); }
};

INSTANTIATE_TEST_SUITE_P(Forward, ForwardRendererTest, ::testing::Bool());

TEST_F(SceneGraphRendererTest, testBVHTransformsPaletteAndEdits) {
	util::ScopedVarChange binary(cfg::VoxelMeshMode, (int)voxel::SurfaceExtractionType::Binary);
	util::ScopedVarChange enabled(cfg::RenderVoxelBVH, (int)VoxelBVHMode::ForcedDirect);
	util::ScopedVarChange checker(cfg::RenderCheckerBoard, false);
	util::ScopedVarChange outline(cfg::RenderOutline, false);
	_renderer.update(_meshState);
	_renderer.setAmbientColor(math::Vec3f(1));
	_renderer.setDiffuseColor(math::Vec3f(0));
	scenegraph::SceneGraph scene;
	const auto add = [&](float z, color::RGBA color) {
		scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
		node.createVolume(voxel::Region(-4, -4, -4, 3, 3, 3));
		node.volume()->fill(voxel::createVoxel(voxel::VoxelType::Generic, 1));
		node.palette().setColor(1, color);
		node.transform().setLocalTranslation({0, 0, z});
		return scene.emplace(core::move(node));
	};
	add(-20.0f, color::RGBA(255, 0, 0));
	const int front = add(1.25f, color::RGBA(0, 255, 0));
	scene.node(front).transform().setLocalOrientation(math::angleAxis(0.35f, math::Vec3f(0, 1, 0)));
	scene.node(front).transform().setLocalScale({1.25f, 0.75f, 1.0f});
	const int ref = scenegraph::createNodeReference(scene, scene.node(front));
	scene.node(ref).transform().setLocalTranslation({30, 0, 0});
	RenderContext context;
	ASSERT_TRUE(context.init({65, 65}));
	context.sceneGraph = &scene;
	context.renderMode = RenderMode::Scene;
	video::Camera camera;
	camera.setSize({65, 65});
	camera.setFarPlane(150);
	camera.setWorldPosition({0, 0, 20});
	camera.lookAt({0, 0, 0});
	camera.update(0);
	const auto draw = [&](bool expectBVH = true) {
		scene.updateTransforms();
		context.beginFrame();
		_renderer.render(_meshState, context, camera, false, true);
		context.endFrame();
		EXPECT_EQ(expectBVH, _renderer.usingBVH());
		const image::ImagePtr img = context.frameBuffer.image("bvh");
		EXPECT_TRUE(img);
		return img ? img->colorAt(32, 32) : color::RGBA();
	};
	EXPECT_GT(draw().g, 180);
	EXPECT_EQ(0u, _renderer.indexCount(scene.node(front).uuid(), voxel::MeshType_Opaque));
	scene.node(front).transform().setLocalTranslation({12.5f, 0, 0});
	EXPECT_GT(draw().r, 180);
	scene.node(ref).transform().setLocalTranslation({0, 0, 1.25f});
	scene.node(front).palette().setColor(1, color::RGBA(0, 0, 255));
	EXPECT_GT(draw().b, 180);
	// The reference must lose and regain the same atlas slot as the edited model.
	scene.node(front).volume()->fill(voxel::Voxel());
	_renderer.scheduleRegionExtraction(_meshState, scene.node(front).uuid(), scene.node(front).volume()->region());
	EXPECT_GT(draw().r, 180);
	scene.node(front).volume()->fill(voxel::createVoxel(voxel::VoxelType::Generic, 2));
	scene.node(front).palette().setColor(2, color::RGBA(0, 255, 0));
	_renderer.scheduleRegionExtraction(_meshState, scene.node(front).uuid(), scene.node(front).volume()->region());
	EXPECT_GT(draw().g, 180);
	{
		util::ScopedVarChange automatic(cfg::RenderVoxelBVH, (int)VoxelBVHMode::Automatic);
		EXPECT_GT(draw(false).g, 180);
		EXPECT_GT(_renderer.indexCount(scene.node(front).uuid(), voxel::MeshType_Opaque), 0u);
	}
	{
		util::ScopedVarChange disabled(cfg::RenderVoxelBVH, (int)VoxelBVHMode::Disabled);
		EXPECT_GT(draw(false).g, 180);
	}
	EXPECT_GT(draw().g, 180);
	// A crowded tile must still find the closest surface, also after reversing the view.
	for (int i = 0; i < 40; ++i) {
		const int other = scenegraph::createNodeReference(scene, scene.node(front));
		scene.node(other).transform().setLocalTranslation({0, 0, (float)-i});
	}
	// Coincident bounds collapse to sibling leaves. A miss must skip the
	// whole group and still reach the next model in either traversal order.
	for (int i = 0; i < 40; ++i) {
		const int other = scenegraph::createNodeReference(scene, scene.node(front));
		scene.node(other).transform().setLocalTranslation({10, 0, -15});
	}
	add(-60.0f, color::RGBA(0, 0, 255));
	EXPECT_GT(draw().g, 180);
	camera.setWorldPosition({0, 0, -80});
	camera.lookAt({0, 0, 0});
	camera.update(0);
	EXPECT_GT(draw().b, 180);
	context.shutdown();
}

TEST_F(SceneGraphRendererTest, testBVHSparseTileReferences) {
	util::ScopedVarChange enabled(cfg::RenderVoxelBVH, (int)VoxelBVHMode::ForcedDirect);
	util::ScopedVarChange checker(cfg::RenderCheckerBoard, false);
	util::ScopedVarChange outline(cfg::RenderOutline, false);
	_renderer.update(_meshState);
	_renderer.setAmbientColor(math::Vec3f(1));
	_renderer.setDiffuseColor(math::Vec3f(0));
	scenegraph::SceneGraph scene;
	scenegraph::SceneGraphNode sparse(scenegraph::SceneGraphNodeType::Model);
	// Unequal Y and Z brick strides and an odd offset within each brick.
	sparse.createVolume(voxel::Region(-36, -3, -5, 36, 4, 6));
	const voxel::Voxel solid = voxel::createVoxel(voxel::VoxelType::Generic, 1);
	for (int x : {-36, -1, 1, 36}) {
		sparse.volume()->setVoxel(x, 0, 0, solid);
	}
	sparse.palette().setColor(1, color::RGBA(0, 255, 0));
	const int source = scene.emplace(core::move(sparse));
	// The ray through the hole must reach the next texels in the tile list.
	for (int i = 1; i <= 8; ++i) {
		const int ref = scenegraph::createNodeReference(scene, scene.node(source));
		scene.node(ref).transform().setLocalTranslation({0, 0, (float)i * 2});
	}
	scenegraph::SceneGraphNode back(scenegraph::SceneGraphNodeType::Model);
	back.createVolume(voxel::Region(0, 0, -5, 0, 0, -5));
	back.volume()->fill(solid);
	back.palette().setColor(1, color::RGBA(255, 0, 0));
	scene.emplace(core::move(back));
	scene.updateTransforms();
	RenderContext context;
	ASSERT_TRUE(context.init({65, 65}));
	context.sceneGraph = &scene;
	context.renderMode = RenderMode::Scene;
	video::Camera camera;
	camera.setSize({65, 65});
	camera.setFarPlane(150);
	const auto draw = [&](float x) {
		camera.setWorldPosition({x, 0.5f, 30});
		camera.lookAt({x, 0.5f, 0});
		camera.update(0);
		context.beginFrame();
		_renderer.render(_meshState, context, camera, false, true);
		context.endFrame();
		EXPECT_TRUE(_renderer.usingBVH());
		const image::ImagePtr img = context.frameBuffer.image("sparse");
		EXPECT_TRUE(img);
		return img ? img->colorAt(32, 32) : color::RGBA();
	};
	EXPECT_GT(draw(-35.5f).g, 180);
	EXPECT_GT(draw(36.5f).g, 180);
	EXPECT_GT(draw(0.5f).r, 180);
	scene.node(source).volume()->setVoxel(0, 0, 0, solid);
	_renderer.scheduleRegionExtraction(_meshState, scene.node(source).uuid(), scene.node(source).volume()->region());
	EXPECT_GT(draw(0.5f).g, 180);
	context.shutdown();
}

TEST_F(SceneGraphRendererTest, testBVHGrazingBrickEdges) {
	util::ScopedVarChange enabled(cfg::RenderVoxelBVH, (int)VoxelBVHMode::ForcedDirect);
	util::ScopedVarChange checker(cfg::RenderCheckerBoard, false);
	util::ScopedVarChange outline(cfg::RenderOutline, false);
	_renderer.update(_meshState);
	_renderer.setAmbientColor(math::Vec3f(1));
	_renderer.setDiffuseColor(math::Vec3f(0));
	scenegraph::SceneGraph scene;
	scenegraph::SceneGraphNode model(scenegraph::SceneGraphNodeType::Model);
	// The X and Z brick boundaries are offset by one voxel. The diagonal
	// crosses into the green cell and only touches the edge of the red one.
	model.createVolume(voxel::Region(-8, 0, -9, 63, 0, 62));
	model.palette().setColor(1, color::RGBA(255, 0, 0));
	model.palette().setColor(2, color::RGBA(0, 255, 0));
	model.volume()->setVoxel(1, 0, 2, voxel::createVoxel(voxel::VoxelType::Generic, 1));
	model.volume()->setVoxel(1, 0, 1, voxel::createVoxel(voxel::VoxelType::Generic, 2));
	const int id = scene.emplace(core::move(model));
	scene.updateTransforms();
	RenderContext context;
	ASSERT_TRUE(context.init({65, 65}));
	context.sceneGraph = &scene;
	context.renderMode = RenderMode::Scene;
	video::Camera camera;
	camera.setSize({65, 65});
	camera.setFarPlane(512);
	const auto draw = [&](float offset) {
		camera.setWorldPosition({128, 0.5f, 128 + offset});
		camera.lookAt({0, 0.5f, offset});
		camera.update(0);
		context.beginFrame();
		_renderer.render(_meshState, context, camera, false, true);
		context.endFrame();
		EXPECT_TRUE(_renderer.usingBVH());
		const image::ImagePtr img = context.frameBuffer.image("edge");
		EXPECT_TRUE(img);
		return img ? img->colorAt(32, 32) : color::RGBA();
	};
	const auto checkEdge = [&]() {
		EXPECT_GT(draw(-0.01f).g, 180);
		EXPECT_GT(draw(0.0f).g, 180);
		EXPECT_GT(draw(0.01f).r, 180);
	};
	checkEdge();
	// Change the empty boxes along the ray without touching its path.
	scene.node(id).volume()->setVoxel(31, 0, 35, voxel::createVoxel(voxel::VoxelType::Generic, 1));
	_renderer.scheduleRegionExtraction(_meshState, scene.node(id).uuid(), scene.node(id).volume()->region());
	checkEdge();
	context.shutdown();
}

TEST_F(SceneGraphRendererTest, testBVHFilteredShadowMatchesMeshes) {
	util::ScopedVarChange local(cfg::ClientLocalShadows, 1);
	util::ScopedVarChange cascades(cfg::ClientShadowCascades, 3);
	util::ScopedVarChange shadows(cfg::ClientShadowMap, true);
	util::ScopedVarChange checker(cfg::RenderCheckerBoard, false);
	util::ScopedVarChange outline(cfg::RenderOutline, false);
	util::ScopedVarChange binary(cfg::VoxelMeshMode, (int)voxel::SurfaceExtractionType::Binary);
	_renderer.update(_meshState);
	_renderer.setAmbientColor({0.1f, 0.1f, 0.1f});
	scenegraph::SceneGraph scene;
	const auto box = [&](const voxel::Region &region) {
		scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
		node.createVolume(region);
		node.volume()->fill(voxel::createVoxel(voxel::VoxelType::Generic, 1));
		node.palette().setColor(1, color::RGBA(220, 220, 220));
		return scene.emplace(core::move(node));
	};
	box(voxel::Region(-10, -1, -10, 9, 0, 9));
	const int caster = box(voxel::Region(-2, 1));
	scene.node(caster).transform().setLocalTranslation({18.25f, 19, 0});
	scene.node(caster).transform().setLocalOrientation(math::angleAxis(0.35f, math::Vec3f(0, 0, 1)));
	scene.node(caster).transform().setLocalScale({1.0f, 0.6f, 1.5f});
	scenegraph::SceneGraphNodeLight sun;
	sun.setLightType(scenegraph::LightType::Directional);
	sun.setIntensity(2.0f);
	const int sunId = scene.emplace(core::move(sun));
	// Force a local depth texture upload while keeping direct light off the top of the floor.
	scenegraph::SceneGraphNodeLight lamp;
	lamp.setLightType(scenegraph::LightType::Point);
	lamp.setRange(12.0f);
	lamp.setIntensity(80.0f);
	lamp.transform().setLocalTranslation({0, -4, 0});
	scene.emplace(core::move(lamp));
	RenderContext context;
	context.shadowSceneLight = true;
	ASSERT_TRUE(context.init({129, 129}));
	context.sceneGraph = &scene;
	context.renderMode = RenderMode::Scene;
	video::Camera camera;
	camera.setSize({129, 129});
	camera.setFarPlane(100);
	const auto draw = [&](VoxelBVHMode mode) {
		util::ScopedVarChange enabled(cfg::RenderVoxelBVH, (int)mode);
		context.beginFrame();
		_renderer.render(_meshState, context, camera, true, true);
		context.endFrame();
		EXPECT_EQ(mode != VoxelBVHMode::Disabled, _renderer.usingBVH());
		if (mode == VoxelBVHMode::ForcedPages && video::hasFeature(video::Feature::FragmentStorage)) {
			EXPECT_NE(context.lighting.sunBVH, nullptr);
			if (context.lighting.sunBVH) {
				EXPECT_TRUE(context.lighting.sunBVH->usingPages());
			}
		}
		EXPECT_NE(context.lighting.localShadowMap, context.lighting.shadowMap);
		return context.frameBuffer.image("filtered shadow");
	};
	for (int i = -1; i <= 1; ++i) {
		camera.setWorldPosition({i * 6.0f, 20, 17});
		camera.lookAt({0, 1, 0});
		camera.update(0);
		const math::Vec3f dir = math::normalize(math::Vec3f(1, 1, i * 0.07f));
		scene.node(sunId).transform().setLocalOrientation(math::rotation({0, 0, 1}, dir));
		scene.updateTransforms();
		const image::ImagePtr mesh = draw(VoxelBVHMode::Disabled);
		const image::ImagePtr bvh = draw(VoxelBVHMode::ForcedDirect);
		const image::ImagePtr pages = draw(VoxelBVHMode::ForcedPages);
		ASSERT_TRUE(mesh && bvh && pages);
		int intermediate = 0;
		int errors = 0;
		const int dark = mesh->colorAt(64, 64).r;
		const int light = mesh->colorAt(40, 64).r;
		ASSERT_GT(light, dark + 20);
		// Compare the floor, including the penumbra but excluding geometry silhouettes.
		for (int y = 44; y <= 84; ++y) {
			for (int x = 40; x <= 88; ++x) {
				const int expected = mesh->colorAt(x, y).r;
				intermediate += expected > dark + 2 && expected < light - 2;
				errors += math::abs(expected - (int)bvh->colorAt(x, y).r) > 2;
				// Allow up to 1% of the full 8-bit range per color channel. Alpha must match exactly.
				constexpr int tolerance = 255 / 100;
				const color::RGBA ref = bvh->colorAt(x, y);
				const color::RGBA actual = pages->colorAt(x, y);
				errors += math::abs((int)actual.r - ref.r) > tolerance || math::abs((int)actual.g - ref.g) > tolerance ||
						  math::abs((int)actual.b - ref.b) > tolerance || actual.a != ref.a;
			}
		}
		EXPECT_GT(intermediate, 10);
		EXPECT_EQ(errors, 0);
	}
	// Debug views use the shadow map even when the scene sun normally uses traced shadows.
	{
		util::ScopedVarChange debugShadow(cfg::ClientDebugShadow, true);
		const image::ImagePtr mesh = draw(VoxelBVHMode::Disabled);
		const image::ImagePtr bvh = draw(VoxelBVHMode::ForcedDirect);
		ASSERT_TRUE(mesh && bvh);
		EXPECT_GT(bvh->colorAt(40, 64).r, bvh->colorAt(64, 64).r + 20);
		for (int x = 40; x <= 88; ++x) {
			EXPECT_NEAR(mesh->colorAt(x, 64).r, bvh->colorAt(x, 64).r, 2);
		}
	}
	context.shutdown();
}

TEST_F(SceneGraphRendererTest, testBVHMovingSunAndOffscreenCaster) {
	util::ScopedVarChange enabled(cfg::RenderVoxelBVH, (int)VoxelBVHMode::ForcedDirect);
	util::ScopedVarChange shadows(cfg::ClientShadowMap, true);
	util::ScopedVarChange checker(cfg::RenderCheckerBoard, false);
	util::ScopedVarChange outline(cfg::RenderOutline, false);
	util::ScopedVarChange binary(cfg::VoxelMeshMode, (int)voxel::SurfaceExtractionType::Binary);
	_renderer.update(_meshState);
	_renderer.setAmbientColor({0.1f, 0.1f, 0.1f});
	scenegraph::SceneGraph scene;
	scenegraph::SceneGraphNode floor(scenegraph::SceneGraphNodeType::Model);
	floor.createVolume(voxel::Region(-10, -1, -10, 9, 0, 9));
	floor.volume()->fill(voxel::createVoxel(voxel::VoxelType::Generic, 1));
	floor.palette().setColor(1, color::RGBA(220, 220, 220));
	scene.emplace(core::move(floor));
	// Leave space for long shadow steps before the ray reaches the small caster.
	scenegraph::SceneGraphNode blocker(scenegraph::SceneGraphNodeType::Model);
	blocker.createVolume(voxel::Region(-2, -2, -20, 131, 131, 19));
	for (int z = -2; z <= 1; ++z) {
		for (int y = -2; y <= 1; ++y) {
			blocker.volume()->setVoxelsRow(-2, y, z, 4, voxel::createVoxel(voxel::VoxelType::Generic, 1));
		}
	}
	const int caster = scene.emplace(core::move(blocker));
	scenegraph::SceneGraphNodeLight sun;
	sun.setLightType(scenegraph::LightType::Directional);
	sun.setIntensity(2.0f);
	const int sunId = scene.emplace(core::move(sun));
	RenderContext context;
	context.shadowSceneLight = true;
	ASSERT_TRUE(context.init({65, 65}));
	context.sceneGraph = &scene;
	context.renderMode = RenderMode::Scene;
	video::Camera camera;
	camera.setSize({65, 65});
	camera.setFarPlane(100);
	camera.setWorldPosition({0, 18, 24});
	camera.lookAt({0, 1, 0});
	camera.update(0);
	const auto draw = [&](float side) {
		const math::Vec3f dir = math::normalize(math::Vec3f(side, 1, 0));
		scene.node(sunId).transform().setLocalOrientation(math::rotation({0, 0, 1}, dir));
		scene.updateTransforms();
		context.beginFrame();
		_renderer.render(_meshState, context, camera, true, true);
		context.endFrame();
		EXPECT_NE(context.lighting.sunBVH, nullptr);
		EXPECT_FALSE(_renderer.isVisible(_meshState, scene.node(caster).uuid()));
		const image::ImagePtr img = context.frameBuffer.image("bvh sun");
		EXPECT_TRUE(img);
		return img ? img->colorAt(32, 32).r : 0;
	};
	for (VoxelBVHMode mode : {VoxelBVHMode::ForcedDirect, VoxelBVHMode::ForcedPages}) {
		util::ScopedVarChange bvh(cfg::RenderVoxelBVH, (int)mode);
		scene.node(caster).transform().setLocalTranslation({42, 43, 0});
		const uint64_t before = video::renderStats().drawCalls;
		const int shadow = draw(1);
		const uint64_t after = video::renderStats().drawCalls;
		EXPECT_EQ(shadow, draw(1));
		if (mode == VoxelBVHMode::ForcedPages && context.lighting.sunBVH && context.lighting.sunBVH->usingPages()) {
			EXPECT_LT(video::renderStats().drawCalls - after, after - before);
		}
		EXPECT_GT(draw(-1), shadow + 20);
		EXPECT_EQ(draw(1), shadow);
		EXPECT_EQ(draw(1), shadow);
		// Moving the camera changes primary hits even if a shadow projection stays fixed.
		camera.setWorldPosition({7, 18, 24});
		camera.lookAt({0, 1, 0});
		camera.update(0);
		EXPECT_NEAR(draw(1), shadow, 2);
		EXPECT_GT(draw(-1), shadow + 20);
		camera.setWorldPosition({0, 18, 24});
		camera.lookAt({0, 1, 0});
		camera.update(0);
		EXPECT_EQ(draw(1), shadow);
		scene.node(caster).transform().setLocalTranslation({-42, 43, 0});
		EXPECT_GT(draw(1), shadow + 20);
	}
	context.shutdown();
}

class IncrementalRaycastTest : public SceneGraphRendererTest {
	bool useRaycast() const override { return true; }
};

TEST_F(IncrementalRaycastTest, testTextureBoxesCheckExtentAndPayload) {
	video::TextureConfig cfg;
	cfg.type(video::TextureType::Texture3D).format(video::TextureFormat::R32U).layers(3);
	cfg.filter(video::TextureFilter::Nearest);
	video::Texture texture(cfg, 2, 2);
	const uint32_t data[12] = {};
	texture.upload((const uint8_t *)data, 3);
	const video::TextureRegion3D boxes[] = {{{0, 0, 0}, {2, 2, 2}}, {{1, 1, 2}, {1, 1, 1}}};
	EXPECT_FALSE(texture.uploadRegions(boxes, 2, data, 8));
	EXPECT_FALSE(texture.uploadRegions(boxes, 2, data, 10));
	const video::TextureRegion3D outside{{0, 0, 2}, {1, 1, 2}};
	EXPECT_FALSE(texture.uploadRegions(&outside, 1, data, 2));
	const uint64_t before = video::renderStats().bufferBytesUploaded;
	EXPECT_TRUE(texture.uploadRegions(boxes, 2, data, 9));
	EXPECT_EQ(36u, video::renderStats().bufferBytesUploaded - before);
}

TEST_F(IncrementalRaycastTest, testSkipBlocksAndSlotReuse) {
	_renderer.setAmbientColor(math::Vec3f(1));
	_renderer.setDiffuseColor(math::Vec3f(0));
	scenegraph::SceneGraph scene;
	scenegraph::SceneGraphNode model(scenegraph::SceneGraphNodeType::Model);
	model.createVolume(voxel::Region(-4, -4, -75, 4, 4, 55));
	model.palette().setColor(1, color::RGBA(255, 0, 0));
	model.palette().setColor(2, color::RGBA(0, 255, 0));
	const voxel::Voxel red = voxel::createVoxel(voxel::VoxelType::Generic, 1);
	const voxel::Voxel green = voxel::createVoxel(voxel::VoxelType::Generic, 2);
	model.volume()->setVoxel(0, 0, -70, red);
	model.volume()->setVoxel(0, 0, -60, green);
	const int id = scene.emplace(core::move(model));
	scene.updateTransforms();
	RenderContext context;
	ASSERT_TRUE(context.init({65, 65}));
	context.sceneGraph = &scene;
	context.renderMode = RenderMode::Scene;
	video::Camera camera;
	camera.setSize({65, 65});
	camera.setFarPlane(200);
	camera.setWorldPosition({0.5f, 0.5f, 65});
	camera.lookAt({0.5f, 0.5f, 0});
	camera.update(0);
	uint64_t bytes = 0;
	const auto draw = [&]() {
		context.beginFrame();
		const uint64_t before = video::renderStats().bufferBytesUploaded;
		_renderer.render(_meshState, context, camera, false, true);
		bytes = video::renderStats().bufferBytesUploaded - before;
		context.endFrame();
		EXPECT_EQ(core::getVar(cfg::RenderRaycast)->boolVal(), _renderer.raycasting());
		const image::ImagePtr img = context.frameBuffer.image("live");
		EXPECT_TRUE(img);
		return img ? img->colorAt(32, 32) : color::RGBA();
	};
	const auto edit = [&](int z, voxel::Voxel v) {
		scene.node(id).volume()->setVoxel(0, 0, z, v);
		_renderer.scheduleRegionExtraction(_meshState, scene.node(id).uuid(), voxel::Region(0, 0, z, 0, 0, z));
	};
	EXPECT_GT(draw().g, 200);
	EXPECT_GT(draw().g, 200);
	const uint64_t unchanged = bytes;
	edit(-60, red);
	edit(-60, green);
	edit(-60, red);
	EXPECT_GT(draw().r, 200);
	EXPECT_EQ(unchanged + 2048, bytes);
	edit(-60, voxel::Voxel());
	EXPECT_GT(draw().r, 200);
	// The ray enters the previously empty 64-voxel block well before the inserted voxel.
	edit(-3, green);
	EXPECT_GT(draw().g, 200);
	EXPECT_EQ(unchanged + 2048 + 2 * 2 * 8 * 4, bytes);
	edit(-70, green);
	edit(-3, red);
	EXPECT_GT(draw().r, 200);
	EXPECT_EQ(unchanged + 4096, bytes);
	edit(54, green);
	EXPECT_GT(draw().g, 200);
	edit(54, voxel::Voxel());
	edit(-3, voxel::Voxel());
	EXPECT_GT(draw().g, 200);
	edit(-70, voxel::Voxel());
	EXPECT_EQ(0, draw().g);
	edit(-3, red);
	EXPECT_GT(draw().r, 200);
	for (int i = 0; i < 2; ++i) {
		edit(-3, green);
		core::getVar(cfg::RenderRaycast)->setVal(false);
		EXPECT_GT(draw().g, 200);
		EXPECT_GT(_renderer.indexCount(scene.node(id).uuid(), voxel::MeshType_Opaque), 0u);
		edit(-3, red);
		core::getVar(cfg::RenderRaycast)->setVal(true);
		EXPECT_GT(draw().r, 200);
		EXPECT_EQ(0u, _renderer.indexCount(scene.node(id).uuid(), voxel::MeshType_Opaque));
	}
	EXPECT_EQ(0, _meshState->pendingExtractions());
	context.shutdown();
}

TEST_F(IncrementalRaycastTest, testIndirectLightAcrossFrames) {
	_renderer.setAmbientColor(math::Vec3f(0.6f));
	scenegraph::SceneGraph scene;
	scenegraph::SceneGraphNode receiver(scenegraph::SceneGraphNodeType::Model);
	receiver.createVolume(voxel::Region(-6, -6, -1, 6, 6, -1));
	receiver.volume()->fill(voxel::createVoxel(voxel::VoxelType::Generic, 1));
	receiver.palette().setColor(1, color::RGBA(150, 150, 150));
	scene.emplace(core::move(receiver));
	scenegraph::SceneGraphNode emitter(scenegraph::SceneGraphNodeType::Model);
	emitter.createVolume(voxel::Region(2, -8, 1, 2, 8, 8));
	emitter.volume()->fill(voxel::createVoxel(voxel::VoxelType::Generic, 1));
	emitter.palette().setColor(1, color::RGBA(255, 0, 0));
	emitter.palette().setEmit(1);
	const int id = scene.emplace(core::move(emitter));
	scenegraph::SceneGraphNodeLight light;
	light.setLightType(scenegraph::LightType::Point);
	light.setIntensity(0.1f);
	scene.emplace(core::move(light));
	scene.updateTransforms();
	RenderContext context;
	ASSERT_TRUE(context.init({65, 65}));
	context.sceneGraph = &scene;
	context.gameView = true;
	context.shadowSceneLight = true;
	context.renderMode = RenderMode::Scene;
	video::Camera camera;
	camera.setSize({65, 65});
	camera.setWorldPosition({0, 0, 4});
	camera.lookAt({0, 0, 0});
	camera.update(0);
	const auto draw = [&]() {
		context.beginFrame();
		_renderer.render(_meshState, context, camera, true, true);
		context.endFrame();
		const image::ImagePtr img = context.frameBuffer.image("indirect");
		EXPECT_TRUE(img);
		return img ? img->colorAt(32, 32) : color::RGBA();
	};
	for (int i = 0; i < 8; ++i) {
		draw();
	}
	const color::RGBA lit = draw();
	EXPECT_GT(lit.r, lit.g + 4);
	scene.node(id).setVisible(false);
	const color::RGBA dark = draw();
	EXPECT_NEAR(dark.r, dark.g, 1);
	EXPECT_LT(dark.r, lit.r);
	context.shutdown();
}

TEST_F(IncrementalRaycastTest, testMovingFireLightAndLocalShadow) {
	_renderer.setAmbientColor(math::Vec3f(0.1f));
	scenegraph::SceneGraph scene;
	const auto box = [&](const voxel::Region &region) {
		scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
		node.createVolume(region);
		node.volume()->fill(voxel::createVoxel(voxel::VoxelType::Generic, 1));
		node.palette().setColor(1, color::RGBA(155, 155, 155));
		return scene.emplace(core::move(node));
	};
	box(voxel::Region(-6, -6, -1, 6, 6, -1));
	const int wall = box(voxel::Region(1, -2, 2, 3, 2, 2));
	scenegraph::SceneGraphNodeLight light;
	light.setLightType(scenegraph::LightType::Point);
	light.setLightColor(color::RGBA(255, 154, 61));
	light.setRange(10.0f);
	light.setIntensity(80.0f);
	light.transform().setLocalTranslation({4, 0, 4});
	const int lamp = scene.emplace(core::move(light));
	RenderContext context;
	ASSERT_TRUE(context.init({129, 97}));
	context.sceneGraph = &scene;
	context.gameView = true;
	context.shadowSceneLight = true;
	context.renderMode = RenderMode::Scene;
	video::Camera camera;
	camera.setSize({129, 97});
	camera.setWorldPosition({0, 0, 6});
	camera.lookAt({0, 0, 0});
	camera.update(0);
	const auto draw = [&]() {
		scene.updateTransforms();
		context.beginFrame();
		_renderer.render(_meshState, context, camera, true, true);
		context.endFrame();
		const image::ImagePtr img = context.frameBuffer.image("fire");
		EXPECT_TRUE(img);
		return img ? img->colorAt(64, 48) : color::RGBA();
	};
	const color::RGBA shaded = draw();
	scene.node(lamp).transform().setLocalTranslation({-4, 0, 4});
	const color::RGBA lit = draw();
	EXPECT_GT(lit.r, shaded.r + 20);
	EXPECT_GT(lit.r, lit.b + 20);
	scene.node(lamp).transform().setLocalTranslation({4, 0, 4});
	scene.node(wall).setVisible(false);
	EXPECT_GT(draw().r, shaded.r + 20);
	scene.node(lamp).setVisible(false);
	EXPECT_LT(draw().r, lit.r - 20);
	context.shutdown();
}

TEST_F(IncrementalRaycastTest, testWorldGridWrapAndPalette) {
	scenegraph::SceneGraph scene;
	scenegraph::SceneGraphNode model(scenegraph::SceneGraphNodeType::Model);
	model.createVolume(voxel::Region(-63, 0, 0, -63, 0, 0));
	model.volume()->fill(voxel::createVoxel(voxel::VoxelType::Generic, 1));
	model.palette().setColor(1, color::RGBA(255, 0, 0));
	const int id = scene.emplace(core::move(model));
	scene.updateTransforms();
	RenderContext context;
	ASSERT_TRUE(context.init({65, 65}));
	context.sceneGraph = &scene;
	context.renderMode = RenderMode::Scene;
	WorldGrid grid;
	const auto update = [&](float x) {
		_renderer.prepare(_meshState, context);
		const uint64_t before = video::renderStats().bufferBytesUploaded;
		EXPECT_TRUE(grid.update(*_meshState.get(), {x, 0, 0}));
		return video::renderStats().bufferBytesUploaded - before;
	};
	EXPECT_GT(update(0), 0u);
	EXPECT_EQ(update(7), 0u);
	EXPECT_EQ(update(8), 2048u);
	EXPECT_EQ(update(0), 2048u);
	scene.node(id).palette().setColor(1, color::RGBA(0, 255, 0));
	EXPECT_EQ(update(0), 2048u);
	EXPECT_EQ(update(0), 0u);
	grid.shutdown();
	context.shutdown();
}

TEST_F(IncrementalRaycastTest, testReflectionTracksEditedWall) {
	_renderer.setAmbientColor(math::Vec3f(1));
	scenegraph::SceneGraph scene;
	scenegraph::SceneGraphNode water(scenegraph::SceneGraphNodeType::Model);
	water.createVolume(voxel::Region(-4, -1, -3, 4, -1, 3));
	water.volume()->fill(voxel::createVoxel(voxel::VoxelType::Transparent, 1));
	water.palette().setColor(1, color::RGBA(0, 0, 128, 105));
	scene.emplace(core::move(water));
	scenegraph::SceneGraphNode wall(scenegraph::SceneGraphNodeType::Model);
	wall.createVolume(voxel::Region(-4, 0, -5, 4, 5, -5));
	wall.volume()->fill(voxel::createVoxel(voxel::VoxelType::Generic, 1));
	wall.palette().setColor(1, color::RGBA(255, 0, 0));
	wall.palette().setColor(2, color::RGBA(0, 255, 0));
	const int id = scene.emplace(core::move(wall));
	scenegraph::SceneGraphNodeLight sun;
	sun.setLightType(scenegraph::LightType::Directional);
	sun.setAngularRadius(0.85f);
	scene.emplace(core::move(sun));
	scene.updateTransforms();
	RenderContext context;
	ASSERT_TRUE(context.init({129, 129}));
	context.sceneGraph = &scene;
	context.gameView = true;
	context.shadowSceneLight = true;
	context.renderMode = RenderMode::Scene;
	video::Camera camera;
	camera.setSize({129, 129});
	camera.setWorldPosition({0, 4, 8});
	camera.lookAt({0, 0, 0});
	camera.update(0);
	const auto draw = [&]() {
		context.beginFrame();
		_renderer.render(_meshState, context, camera, true, true);
		context.endFrame();
		const image::ImagePtr img = context.frameBuffer.image("reflection");
		EXPECT_TRUE(img);
		return img ? img->colorAt(64, 64) : color::RGBA();
	};
	const color::RGBA before = draw();
	EXPECT_GT(before.r, before.g + 5);
	context.enableIndirectLight = false;
	const color::RGBA direct = draw();
	EXPECT_GT(direct.b, direct.r);
	EXPECT_LT(direct.r, before.r);
	context.enableIndirectLight = true;
	scene.node(id).volume()->fill(voxel::createVoxel(voxel::VoxelType::Generic, 2));
	_renderer.scheduleRegionExtraction(_meshState, scene.node(id).uuid(), scene.node(id).region());
	const color::RGBA after = draw();
	EXPECT_GT(after.g, after.r + 5);

	// Keep the front reflection when switching from weighted to sorted blending.
	context.oitFrameBuffer.shutdown();
	const color::RGBA sorted = draw();
	EXPECT_GT(sorted.g, sorted.r + 5);

	// The wall now lies entirely above the camera frustum but still crosses the reflected ray.
	scene.node(id).transform().setLocalTranslation({0, 6, -8});
	scene.updateTransforms();
	const color::RGBA distant = draw();
	EXPECT_GT(distant.g, distant.r + 5);
	scene.node(id).volume()->fill(voxel::createVoxel(voxel::VoxelType::Generic, 1));
	_renderer.scheduleRegionExtraction(_meshState, scene.node(id).uuid(), scene.node(id).region());
	const color::RGBA edited = draw();
	EXPECT_GT(edited.r, edited.g + 5);
	scene.node(id).transform().setLocalTranslation({20, 6, -8});
	scene.updateTransforms();
	const color::RGBA moved = draw();
	EXPECT_LT(moved.r, edited.r);
	context.shutdown();
}

TEST_P(ForwardRendererTest, testDecalProjectsOnlyInsideVisibleBox) {
	scenegraph::SceneGraph scene;
	scenegraph::SceneGraphNode model(scenegraph::SceneGraphNodeType::Model);
	model.createVolume(voxel::Region(-4, -4, 0, 4, 4, 0));
	model.volume()->fill(voxel::createVoxel(voxel::VoxelType::Generic, 1));
	model.palette().setColor(1, color::RGBA(220, 40, 40));
	scene.emplace(core::move(model));
	const uint8_t pixels[] = {0, 0, 255, 255, 0, 255, 0, 255, 255, 255, 0, 255, 0, 0, 0, 0};
	io::BufferedReadWriteStream png;
	ASSERT_TRUE(image::Image::writePNG(png, pixels, 2, 2, 4));
	scenegraph::SceneGraphNodeData data;
	data.setName("Paint");
	data.setProperty(scenegraph::PropMimetype, "image/png");
	ASSERT_TRUE(data.setBlobData(png.getBuffer(), png.size()));
	scene.emplace(core::move(data));
	scenegraph::SceneGraphNode point(scenegraph::SceneGraphNodeType::Point);
	point.setProperty("decal.image", "Paint");
	point.transform().setLocalScale({3, 3, 0.3f});
	point.transform().setLocalTranslation({0, 0, 1});
	const int id = scene.emplace(core::move(point));
	RenderContext context;
	ASSERT_TRUE(context.init({64, 64}));
	context.sceneGraph = &scene;
	context.renderMode = RenderMode::Scene;
	context.onlyModels = true;
	video::Camera camera;
	camera.setSize({64, 64});
	camera.setWorldPosition({0, 0, 12});
	camera.lookAt({0, 0, 0});
	camera.update(0);
	const auto draw = [&]() {
		scene.updateTransforms();
		context.beginFrame();
		_renderer.render(_meshState, context, camera, false, true);
		context.resolveMultisampling();
		context.renderDecals(camera);
		context.frameBuffer.unbind();
		return context.displayFrameBuffer().image("decal");
	};
	const image::ImagePtr painted = draw();
	scene.node(id).setVisible(false);
	const image::ImagePtr hidden = draw();
	scene.node(id).setVisible(true);
	scene.node(id).transform().setLocalTranslation({0, 0, -1});
	const image::ImagePtr behind = draw();
	_renderer.clear(_meshState);
	context.shutdown();
	ASSERT_TRUE(painted && hidden && behind);
	EXPECT_GT(painted->colorAt(23, 23).b, 240);
	EXPECT_GT(painted->colorAt(40, 23).g, 240);
	EXPECT_EQ(hidden->colorAt(40, 40), painted->colorAt(40, 40));
	EXPECT_LT(hidden->colorAt(23, 23).b, 200);
	EXPECT_EQ(hidden->colorAt(23, 23), behind->colorAt(23, 23));
	EXPECT_EQ(hidden->colorAt(15, 32), painted->colorAt(15, 32));
}

TEST_P(ForwardRendererTest, testLocalLightBehindSurface) {
	_renderer.setAmbientColor(math::Vec3f(0.1f));
	_renderer.setDiffuseColor(math::Vec3f(0));
	scenegraph::SceneGraph scene;
	scenegraph::SceneGraphNode wall(scenegraph::SceneGraphNodeType::Model);
	wall.createVolume(voxel::Region(-4, -4, 0, 3, 3, 0));
	wall.volume()->fill(voxel::createVoxel(voxel::VoxelType::Generic, 1));
	wall.palette().setColor(1, color::RGBA(220, 220, 220));
	const int wallId = scene.emplace(core::move(wall));
	scenegraph::SceneGraphNodeLight light;
	light.setLightType(scenegraph::LightType::Point);
	light.setIntensity(100.0f);
	light.setRange(20.0f);
	const int lamp = scene.emplace(core::move(light));
	RenderContext context;
	ASSERT_TRUE(context.init({64, 64}));
	context.sceneGraph = &scene;
	context.renderMode = RenderMode::Scene;
	video::Camera camera;
	camera.setSize({64, 64});
	camera.setWorldPosition({0, 0, 12});
	camera.lookAt({0, 0, 0});
	camera.update(0);
	const auto draw = [&](const math::Vec3f &position, bool visible) {
		scene.node(lamp).setVisible(visible);
		scene.node(lamp).transform().setLocalTranslation(position);
		scene.updateTransforms();
		context.beginFrame();
		_renderer.render(_meshState, context, camera, false, true);
		context.endFrame();
		return context.frameBuffer.image("wall");
	};
	const image::ImagePtr behind = draw({0, 0, -4}, true);
	const image::ImagePtr front = draw({0, 0, 6}, true);
	const image::ImagePtr unlit = draw({0, 0, 6}, false);

	// A tilted wall receives light from negative Z when the source is far enough to the right.
	scene.node(wallId).transform().setLocalOrientation(math::angleAxis(math::radians(45.0f), math::Vec3f(0, 1, 0)));
	const math::Vec3f side(6, 0, -2);
	const image::ImagePtr tilted = draw(side, true);
	// Enable the light masks with three additional lights behind the wall.
	for (int i = 0; i < 3; ++i) {
		scenegraph::SceneGraphNodeLight extra;
		extra.setLightType(scenegraph::LightType::Point);
		extra.setIntensity(100.0f);
		extra.setRange(20.0f);
		extra.transform().setLocalTranslation({-4, (float)i, -4});
		scene.emplace(core::move(extra));
	}
	const image::ImagePtr masked = draw(side, true);
	context.shutdown();
	ASSERT_TRUE(behind && front && unlit && tilted && masked);
	EXPECT_GT(tilted->colorAt(32, 32).r, unlit->colorAt(32, 32).r);
	EXPECT_EQ(tilted->colorAt(32, 32), masked->colorAt(32, 32));
	EXPECT_EQ(unlit->colorAt(32, 32), behind->colorAt(32, 32));
	EXPECT_GT(front->colorAt(32, 32).r, behind->colorAt(32, 32).r);
}

TEST_P(ForwardRendererTest, testGameDepthPrepassOnlyForMeshes) {
	scenegraph::SceneGraph scene;
	palette::Palette palette;
	palette.setColor(1, color::RGBA(220, 40, 40));
	palette.setColor(2, color::RGBA(40, 220, 40));
	for (int i = 0; i < 2; ++i) {
		scenegraph::SceneGraphNode model(scenegraph::SceneGraphNodeType::Model);
		model.createVolume(voxel::Region(-4 + i * 3, -3, i * 2, 1 + i * 3, 3, i * 2));
		model.volume()->fill(voxel::createVoxel(voxel::VoxelType::Generic, i + 1));
		model.setPalette(palette);
		scene.emplace(core::move(model));
	}
	// A second palette shares the packed geometry buffer and overlaps both meshes.
	scenegraph::SceneGraphNode back(scenegraph::SceneGraphNodeType::Model);
	back.createVolume(voxel::Region(-5, -4, 0, 5, 4, 0));
	back.volume()->fill(voxel::createVoxel(voxel::VoxelType::Generic, 1));
	back.palette().setColor(1, color::RGBA(40, 40, 220));
	back.transform().setLocalTranslation({0, 0, -2});
	scene.emplace(core::move(back));
	for (int i = 0; i < 4; ++i) {
		scenegraph::SceneGraphNodeLight light;
		light.setLightType(scenegraph::LightType::Point);
		light.transform().setLocalTranslation({(float)i, 5, 8});
		scene.emplace(core::move(light));
	}
	scene.updateTransforms();
	RenderContext context;
	ASSERT_TRUE(context.init({64, 64}));
	context.sceneGraph = &scene;
	context.renderMode = RenderMode::Scene;
	context.onlyModels = true;
	video::Camera camera;
	camera.setSize({64, 64});
	camera.setWorldPosition({0, 0, 14});
	camera.lookAt({0, 0, 0});
	camera.update(0);
	image::ImagePtr images[2];
	uint64_t calls[2];
	for (int i = 0; i < 2; ++i) {
		context.gameView = i == 1;
		context.beginFrame();
		const uint64_t before = video::renderStats().drawCalls;
		_renderer.render(_meshState, context, camera, false, true);
		calls[i] = video::renderStats().drawCalls - before;
		context.endFrame();
		images[i] = context.frameBuffer.image("overlapping models");
	}
	_renderer.clear(_meshState);
	context.shutdown();
	ASSERT_TRUE(images[0] && images[1]);
	if (GetParam()) {
		EXPECT_EQ(calls[1], calls[0]);
	} else {
		EXPECT_GT(calls[1], calls[0]);
	}
	EXPECT_GT(images[1]->colorAt(32, 32).g, images[1]->colorAt(32, 32).r);
	for (int y = 0; y < 64; ++y) {
		for (int x = 0; x < 64; ++x) {
			ASSERT_EQ(images[0]->colorAt(x, y), images[1]->colorAt(x, y));
		}
	}
}

TEST_P(ForwardRendererTest, testInstancedReferenceShadowsMatchUniqueMeshesIncludingMirrors) {
	core::getVar(cfg::ClientShadowMap)->setVal(true);
	core::getVar(cfg::ClientDebugShadow)->setVal(false);
	core::getVar(cfg::ClientDebugShadowMapCascade)->setVal(false);
	_renderer.setSunAngle({45, 40, 0});
	palette::Palette palette;
	palette.minecraft();
	image::ImagePtr images[2][3];
	uint64_t calls[2]{};
	for (int variant = 0; variant < 2; ++variant) {
		scenegraph::SceneGraph scene;
		scenegraph::SceneGraphNode floor(scenegraph::SceneGraphNodeType::Model);
		floor.createVolume(voxel::Region(0, 0, 0, 23, 0, 23));
		floor.setPalette(palette);
		for (int z = 0; z < 24; ++z)
			for (int x = 0; x < 24; ++x)
				floor.volume()->setVoxel(x, 0, z, voxel::createVoxel(voxel::VoxelType::Generic, 1));
		scene.emplace(core::move(floor));
		int source = -1;
		for (int i = 0; i < 8; ++i) {
			int id;
			if (variant == 0 && i > 0)
				id = scenegraph::createNodeReference(scene, scene.node(source));
			else {
				scenegraph::SceneGraphNode model(scenegraph::SceneGraphNodeType::Model);
				model.createVolume(voxel::Region(0, 0, 0, 1, 5, 2));
				model.setPalette(palette);
				for (int y = 0; y < 6; ++y)
					for (int z = 0; z < 3; ++z)
						for (int x = 0; x < 2; ++x)
							if (y < 2 || z == 0)
								model.volume()->setVoxel(x, y, z, voxel::createVoxel(voxel::VoxelType::Generic, 2));
				id = scene.emplace(core::move(model));
				if (i == 0)
					source = id;
			}
			auto &transform = scene.node(id).transform();
			transform.setLocalTranslation(math::Vec3f(4 + (i % 4) * 5, 1, 6 + (i / 4) * 9));
			if (i % 2)
				transform.setLocalScale({-1, 1, 1});
		}
		scene.updateTransforms();
		RenderContext context;
		ASSERT_TRUE(context.init({128, 128}));
		context.sceneGraph = &scene;
		context.renderMode = RenderMode::Scene;
		context.onlyModels = true;
		video::Camera camera;
		camera.setSize({128, 128});
		camera.setNearPlane(.1f);
		camera.setFarPlane(100);
		camera.setWorldPosition({36, 30, 40});
		camera.lookAt({12, 0, 12});
		camera.update(0);
		video::clearColor({0, 0, 0, 1});
		for (int view = 0; view < 3; ++view) {
			camera.setWorldPosition({36.0f - view * 20.0f, 30.0f, 40.0f - view * 10.0f});
			camera.lookAt({12, 0, 12});
			camera.update(0);
			context.beginFrame();
			const uint64_t before = video::renderStats().drawCalls;
			_renderer.render(_meshState, context, camera, true, true);
			calls[variant] += video::renderStats().drawCalls - before;
			context.endFrame();
			images[variant][view] = context.frameBuffer.image("reference shadows");
			ASSERT_TRUE(images[variant][view]);
		}
		_renderer.clear(_meshState);
		context.shutdown();
	}
	EXPECT_LT(calls[0], calls[1]);
	int visible = 0;
	for (int view = 0; view < 3; ++view)
	for (int y = 0; y < 128; ++y)
		for (int x = 0; x < 128; ++x) {
			const auto a = images[0][view]->colorAt(x, y);
			const auto b = images[1][view]->colorAt(x, y);
			visible += a.r > 10 || a.g > 10 || a.b > 10;
			EXPECT_NEAR(a.r, b.r, 1);
			EXPECT_NEAR(a.g, b.g, 1);
			EXPECT_NEAR(a.b, b.b, 1);
		}
	EXPECT_GT(visible, 1000);
}

TEST_P(ForwardRendererTest, testOffscreenCasterShadowsVisibleFloorWithoutFittingDistantVoxels) {
	util::ScopedVarChange shadows(cfg::ClientShadowMap, true);
	_renderer.setAmbientColor({0.5f, 0.6f, 0.7f});
	palette::Palette palette;
	palette.setColor(1, color::RGBA(220, 220, 220));
	scenegraph::SceneGraph scene;
	const auto addBox = [&](const voxel::Region &region) {
		scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
		node.createVolume(region);
		node.volume()->fill(voxel::createVoxel(voxel::VoxelType::Generic, 1));
		node.setPalette(palette);
		return scene.emplace(core::move(node));
	};
	addBox(voxel::Region(-10, -1, -10, 9, 0, 9));
	// This caster extends the depth range, putting the distant box inside the usual depth padding.
	scene.node(addBox(voxel::Region(-2, 1))).transform().setLocalTranslation({50, 50, 6});
	const int caster = addBox(voxel::Region(-2, 1));
	const int outlier = addBox(voxel::Region(0, 0));
	scenegraph::SceneGraphNodeLight sun;
	sun.setLightType(scenegraph::LightType::Directional);
	sun.transform().setLocalOrientation(math::rotation({0, 0, 1}, sunDirectionFromAngle({45, 0, 0})));
	const int sunId = scene.emplace(core::move(sun));
	RenderContext context;
	context.shadowSceneLight = true;
	ASSERT_TRUE(context.init({128, 128}));
	context.sceneGraph = &scene;
	context.renderMode = RenderMode::Scene;
	video::Camera camera;
	camera.setSize({128, 128});
	camera.setNearPlane(0.1f);
	camera.setFarPlane(80);
	camera.setWorldPosition({0, 18, 24});
	camera.lookAt({0, 0, 0});
	camera.update(0);
	const auto render = [&](float distance, const math::Vec3f &position, bool cullNodes = false) {
		util::ScopedVarChange culling(cfg::RenderCullNodes, cullNodes);
		scene.node(caster).transform().setLocalTranslation({distance, distance, 0});
		scene.node(outlier).transform().setLocalTranslation(position);
		scene.updateTransforms();
		context.beginFrame();
		_renderer.render(_meshState, context, camera, true, true);
		context.endFrame();
		return context.frameBuffer.image("shadow receiver");
	};
	// Both positions project onto the center of the floor. Only the nearer one is in range.
	const image::ImagePtr lit = render(68, {0, -100, 0});
	const image::ImagePtr shadow = render(42, {0, -100, 0});
	const image::ImagePtr cached = render(42, {0, -100, 0});
	ASSERT_TRUE(cached && shadow);
	EXPECT_EQ(shadow->colorAt(64, 64), cached->colorAt(64, 64));
	{
		util::ScopedVarChange reduced(cfg::ClientShadowCascades, 2);
		const image::ImagePtr two = render(42, {0, -100, 0});
		ASSERT_TRUE(two);
		EXPECT_NEAR(220 * 0.5f, two->colorAt(64, 64).r, 1);
	}
	context.beginFrame();
	const uint64_t passes = video::renderStats().renderPasses;
	_renderer.render(_meshState, context, camera, false, true);
	EXPECT_EQ(passes, video::renderStats().renderPasses);
	context.endFrame();
	const image::ImagePtr disabled = context.frameBuffer.image("disabled shadows");
	ASSERT_TRUE(disabled && shadow);
	EXPECT_NEAR(220 * 0.5f, shadow->colorAt(64, 64).r, 1);
	EXPECT_GT(disabled->colorAt(64, 64).r, shadow->colorAt(64, 64).r + 20);
	const image::ImagePtr below = render(42, {0, -5000, 0});
	const image::ImagePtr culled = render(42, {0, -5000, 0}, true);
	EXPECT_FALSE(_renderer.isVisible(_meshState, scene.node(outlier).uuid()));
	// The lower corner is beyond the far plane, but part of the voxel is inside.
	render(42, camera.eye() + camera.forward() * (camera.farPlane() + 0.25f), true);
	EXPECT_TRUE(_renderer.isVisible(_meshState, scene.node(outlier).uuid()));

	scene.node(sunId).setVisible(false);
	// The first shadow map belongs to a lamp whose range excludes the center pixel.
	scenegraph::SceneGraphNodeLight distant;
	distant.setLightType(scenegraph::LightType::Point);
	distant.setRange(3.0f);
	distant.setIntensity(100.0f);
	distant.transform().setLocalTranslation({-7, 2, 0});
	scene.emplace(core::move(distant));
	scenegraph::SceneGraphNodeLight lamp;
	lamp.setLightType(scenegraph::LightType::Point);
	lamp.setRange(32.0f);
	lamp.setIntensity(600.0f);
	lamp.transform().setLocalTranslation({10, 10, 0});
	const int lampId = scene.emplace(core::move(lamp));
	util::ScopedVarChange local(cfg::ClientLocalShadows, 2);
	const image::ImagePtr blocked = render(5, {0, -100, 0});
	scene.node(lampId).transform().setLocalTranslation({-10, 10, 0});
	const image::ImagePtr moved = render(5, {0, -100, 0});
	scene.node(lampId).transform().setLocalTranslation({10, 10, 0});
	core::getVar(cfg::ClientLocalShadows)->setVal(0);
	const image::ImagePtr unblocked = render(5, {0, -100, 0});
	context.shutdown();
	ASSERT_TRUE(blocked && moved && unblocked);
	EXPECT_GT(moved->colorAt(64, 64).r, blocked->colorAt(64, 64).r + 20);
	EXPECT_NEAR(moved->colorAt(64, 64).r, unblocked->colorAt(64, 64).r, 3);
	ASSERT_TRUE(lit && shadow && below && culled);
	EXPECT_GT(lit->colorAt(64, 64).r, shadow->colorAt(64, 64).r + 20);
	const size_t bytes = (size_t)shadow->width() * shadow->height() * shadow->components();
	EXPECT_EQ(0, core_memcmp(shadow->data(), below->data(), bytes));
	EXPECT_EQ(0, core_memcmp(shadow->data(), culled->data(), bytes));
}

TEST_F(SceneGraphRendererTest, testMovingCasterRestoresLocalDepth) {
	util::ScopedVarChange shadows(cfg::ClientShadowMap, true);
	util::ScopedVarChange local(cfg::ClientLocalShadows, 1);
	util::ScopedVarChange lod(cfg::RenderLod, false);
	util::ScopedVarChange binary(cfg::VoxelMeshMode, (int)voxel::SurfaceExtractionType::Binary);
	_renderer.setAmbientColor({0.1f, 0.1f, 0.1f});
	scenegraph::SceneGraph scene;
	const voxel::Voxel solid = voxel::createVoxel(voxel::VoxelType::Generic, 1);
	scenegraph::SceneGraphNode floor(scenegraph::SceneGraphNodeType::Model);
	floor.createVolume(voxel::Region(-12, -6, -12, 11, 0, 11));
	// Enough fixed geometry to exercise depth reuse on the downward cube face.
	for (int z = -12; z < 12; ++z) {
		for (int x = -12; x < 12; ++x) {
			for (int y = -6; y <= 0; ++y) {
				if (y == 0 || (x + y + z) % 2 == 0) {
					floor.volume()->setVoxel(x, y, z, solid);
				}
			}
		}
	}
	floor.palette().setColor(1, color::RGBA(220, 220, 220));
	const int base = scene.emplace(core::move(floor));
	scenegraph::SceneGraphNode cube(scenegraph::SceneGraphNodeType::Model);
	cube.createVolume(voxel::Region(-2, 1));
	cube.volume()->fill(solid);
	cube.setPalette(scene.node(base).palette());
	const int caster = scene.emplace(core::move(cube));
	scenegraph::SceneGraphNodeLight light;
	light.setLightType(scenegraph::LightType::Point);
	light.setIntensity(600.0f);
	light.setRange(40.0f);
	light.transform().setLocalTranslation({0, 14, 0});
	const int lamp = scene.emplace(core::move(light));
	RenderContext context;
	context.shadowSceneLight = true;
	ASSERT_TRUE(context.init({128, 128}));
	context.sceneGraph = &scene;
	context.renderMode = RenderMode::Scene;
	video::Camera camera;
	camera.setSize({128, 128});
	camera.setNearPlane(0.1f);
	camera.setFarPlane(100);
	camera.setWorldPosition({0, 20, 25});
	camera.lookAt({0, 0, 0});
	camera.update(0);
	const auto draw = [&](float x) {
		scene.node(caster).transform().setLocalTranslation({x, 5, 0});
		scene.updateTransforms();
		context.beginFrame();
		_renderer.render(_meshState, context, camera, true, true);
		context.endFrame();
		return context.frameBuffer.image("moving caster");
	};
	draw(-4);
	const image::ImagePtr initial = draw(-4);
	const image::ImagePtr moved = draw(4);
	const uint64_t before = video::renderStats().blits;
	const image::ImagePtr reused = draw(-4);
	EXPECT_GT(video::renderStats().blits, before);
	scene.node(base).transform().setLocalTranslation({0, -2, 0});
	const image::ImagePtr lowered = draw(-4);
	scene.node(lamp).transform().setLocalTranslation({5, 14, 0});
	const image::ImagePtr shifted = draw(-4);
	_renderer.clear(_meshState);
	const image::ImagePtr fresh = draw(-4);
	scene.node(lamp).transform().setLocalTranslation({0, 14, 0});
	_renderer.clear(_meshState);
	const image::ImagePtr freshLowered = draw(-4);
	context.shutdown();
	ASSERT_TRUE(initial && moved && reused && lowered && shifted && fresh && freshLowered);
	const size_t bytes = (size_t)initial->width() * initial->height() * initial->components();
	EXPECT_NE(0, core_memcmp(initial->data(), moved->data(), bytes));
	EXPECT_EQ(0, core_memcmp(initial->data(), reused->data(), bytes));
	EXPECT_NE(0, core_memcmp(shifted->data(), lowered->data(), bytes));
	EXPECT_EQ(0, core_memcmp(shifted->data(), fresh->data(), bytes));
	EXPECT_EQ(0, core_memcmp(lowered->data(), freshLowered->data(), bytes));
}

TEST_F(SceneGraphRendererTest, testFaceCullingPreservesMirroredAndOrthographicViews) {
	util::ScopedVarChange binary(cfg::VoxelMeshMode, (int)voxel::SurfaceExtractionType::Binary);
	util::ScopedVarChange lod(cfg::RenderLod, false);
	scenegraph::SceneGraph scene;
	scenegraph::SceneGraphNode model(scenegraph::SceneGraphNodeType::Model);
	model.createVolume(voxel::Region(-4, -4, -4, 3, 3, 3));
	palette::Palette palette;
	palette.setColor(1, color::RGBA(180, 90, 40));
	model.setPalette(palette);
	for (int z = -4; z < 4; ++z) {
		for (int y = -4; y < 4; ++y) {
			for (int x = -4; x < 4; ++x) {
				if ((x + y + z) % 2 == 0) {
					model.volume()->setVoxel(x, y, z, voxel::createVoxel(voxel::VoxelType::Generic, 1));
				}
			}
		}
	}
	const int id = scene.emplace(core::move(model));
	RenderContext context;
	ASSERT_TRUE(context.init({96, 96}));
	context.sceneGraph = &scene;
	context.renderMode = RenderMode::Scene;
	context.onlyModels = true;
	video::Camera camera;
	camera.setSize({96, 96});
	camera.setNearPlane(0.1f);
	camera.setFarPlane(100.0f);
	const auto draw = [&](bool cull) {
		util::ScopedVarChange culling(cfg::RenderCullNodes, cull);
		context.beginFrame();
		_renderer.render(_meshState, context, camera, false, true);
		context.endFrame();
		return context.frameBuffer.image("face ranges");
	};
	for (float sign : {1.0f, -1.0f}) {
		scene.node(id).transform().setLocalScale({sign, 1, 1});
		scene.updateTransforms();
		for (video::CameraMode mode : {video::CameraMode::Perspective, video::CameraMode::Orthogonal}) {
			camera.setMode(mode);
			camera.setWorldPosition({11, sign * 9, sign * 13});
			camera.lookAt({0, 0, 0});
			camera.update(0);
			const image::ImagePtr full = draw(false);
			const image::ImagePtr culled = draw(true);
			ASSERT_TRUE(full && culled);
			EXPECT_GT(full->colorAt(48, 48).r, 10);
			EXPECT_EQ(0, core_memcmp(full->data(), culled->data(), full->width() * full->height() * full->components()));
		}
	}
	context.shutdown();
}

TEST_P(ForwardRendererTest, testBinaryTerrainAcrossMultipleChunksCoversItsWorldPosition) {
	core::getVar(cfg::VoxelMeshMode)->setVal((int)voxel::SurfaceExtractionType::Binary);
	core::getVar(cfg::ClientShadowMap)->setVal(false);
	_renderer.setAmbientColor(math::Vec3f(1));
	_renderer.setDiffuseColor(math::Vec3f(0));
	scenegraph::SceneGraph scene;
	scenegraph::SceneGraphNode floor(scenegraph::SceneGraphNodeType::Model);
	floor.createVolume(voxel::Region(0, 0, 0, 127, 0, 127));
	palette::Palette palette;
	palette.setColor(1, color::RGBA(77, 126, 68));
	floor.setPalette(palette);
	for (int z = 0; z < 128; ++z)
		for (int x = 0; x < 128; ++x)
			floor.volume()->setVoxel(x, 0, z, voxel::createVoxel(voxel::VoxelType::Generic, 1));
	const int id = scene.emplace(core::move(floor));
	scene.updateTransforms();
	RenderContext context;
	ASSERT_TRUE(context.init({128, 128}));
	context.sceneGraph = &scene;
	context.renderMode = RenderMode::Scene;
	context.onlyModels = true;
	video::Camera camera;
	camera.setSize({128, 128});
	camera.setNearPlane(.1f);
	camera.setFarPlane(1000);
	camera.setWorldPosition({64, 160, 180});
	camera.lookAt({64, 0, 64});
	camera.update(0);
	for (int i = 0; i < 6; ++i) {
		context.beginFrame();
		_renderer.render(_meshState, context, camera, false, true);
		context.endFrame();
	}
	EXPECT_EQ(!GetParam(), _renderer.indexCount(scene.node(id).uuid(), voxel::MeshType_Opaque) > 0u);
	auto image = context.frameBuffer.image("large terrain");
	ASSERT_TRUE(image);
	EXPECT_GT(image->colorAt(64, 64).g, 60);
	for (float x : {12.0f, 115.0f}) {
		camera.setWorldPosition({x, 12, 72});
		camera.lookAt({x, 0, 64});
		camera.update(0);
		context.beginFrame();
		_renderer.render(_meshState, context, camera, false, true);
		context.endFrame();
		const image::ImagePtr closeup = context.frameBuffer.image("terrain chunk");
		ASSERT_TRUE(closeup);
		EXPECT_GT(closeup->colorAt(64, 64).g, 60);
	}
	context.shutdown();
}

TEST_F(SceneGraphRendererTest, testIdenticalShadowCascadesShareOneLayer) {
	util::ScopedVarChange cascades(cfg::ClientShadowCascades, 3);
	Shadow shadow;
	ShadowParameters params;
	params.maxDepthBuffers = 3;
	params.maxMapSize = 128;
	ASSERT_TRUE(shadow.init(params));
	video::Camera camera;
	camera.setSize({256, 256});
	camera.setNearPlane(0.1f);
	camera.setFarPlane(500.0f);
	camera.setWorldPosition({0, 0, 100});
	camera.lookAt({0, 0, 0});
	camera.update(0);
	const auto draw = [&]() {
		int layers = 0;
		shadow.render([&](int layer, const math::Mat4f &projection) {
			EXPECT_EQ(layers, layer);
			EXPECT_EQ(shadow.cascades()[layer], projection);
			++layers;
			return true;
		});
		return layers;
	};
	shadow.update(camera, true, math::Vec3f(-1), math::Vec3f(1));
	EXPECT_EQ(1, draw());
	EXPECT_EQ(camera.farPlane(), shadow.distances()[0]);
	shadow.update(camera, true);
	EXPECT_EQ(3, draw());
	EXPECT_LT(shadow.distances()[0], shadow.distances()[1]);
	EXPECT_EQ(camera.farPlane(), shadow.distances()[2]);
	shadow.update(camera, true, math::Vec3f(-1), math::Vec3f(1));
	EXPECT_EQ(1, draw());
	for (float distance : shadow.distances()) {
		EXPECT_EQ(camera.farPlane(), distance);
	}
	shadow.shutdown();
}

TEST_F(SceneGraphRendererTest, testBloomAddsEmissionAndPreservesGlowAttachment) {
	core::Var::registerVar(core::VarDef(cfg::ClientBloomPasses, 3, 1, 5, "", ""));
	util::ScopedVarChange msaa(cfg::ClientMultiSampleSamples, 0);
	RenderContext context;
	ASSERT_TRUE(context.init({128, 96}));
	context.sceneHasGlow = true;
	for (int passes : {1, 3}) {
		util::ScopedVarChange blur(cfg::ClientBloomPasses, passes);
		context.beginFrame();
		const math::Vec4f colors[] = {math::Vec4f(0.25f, 0.0f, 0.0f, 1.0f), math::Vec4f(0.0f, 0.0625f, 0.0f, 0.0f)};
		video::clear(video::ClearFlag::Color, colors, 2);
		const uint64_t before = video::renderStats().fullscreenPasses;
		context.applyBloom();
		EXPECT_EQ(before + 6u * passes, video::renderStats().fullscreenPasses);
		context.endFrame();
		const image::ImagePtr color = context.frameBuffer.image("bloom");
		const image::ImagePtr glow = context.frameBuffer.image("emission", video::FrameBufferAttachment::Color1);
		ASSERT_TRUE(color && glow);
		EXPECT_NEAR(64, color->colorAt(64, 48).r, 1);
		EXPECT_NEAR(16 * (1 + passes), color->colorAt(64, 48).g, 1);
		EXPECT_NEAR(16, glow->colorAt(64, 48).g, 1);
	}
	context.shutdown();
}

TEST_P(ForwardRendererTest, testOffCenterGlassUsesSceneDepthWithoutCopy) {
	util::ScopedVarChange msaa(cfg::ClientMultiSampleSamples, 0);
	_renderer.setAmbientColor(math::Vec3f(1));
	_renderer.setDiffuseColor(math::Vec3f(0));
	scenegraph::SceneGraph scene;
	scenegraph::SceneGraphNode glass(scenegraph::SceneGraphNodeType::Model);
	glass.createVolume(voxel::Region(1, 1, 0, 2, 2, 0));
	glass.palette().setColor(1, color::RGBA(255, 0, 0, 128));
	glass.volume()->fill(voxel::createVoxel(voxel::VoxelType::Transparent, 1));
	scene.emplace(core::move(glass));
	scene.updateTransforms();
	RenderContext context;
	ASSERT_TRUE(context.init({128, 96}));
	context.sceneGraph = &scene;
	context.renderMode = RenderMode::Scene;
	context.onlyModels = true;
	ASSERT_TRUE(context.hasOit());
	video::Camera camera;
	camera.setSize({128, 96});
	camera.setWorldPosition({0, 0, 12});
	camera.lookAt({0, 0, 0});
	camera.update(0);
	video::clearColor(math::Vec4f(0));
	context.beginFrame();
	const uint64_t before = video::renderStats().blits;
	_renderer.render(_meshState, context, camera, false, true);
	EXPECT_EQ(before + (GetParam() ? 1u : 0u), video::renderStats().blits);
	context.endFrame();
	const image::ImagePtr img = context.frameBuffer.image("off-center glass");
	ASSERT_TRUE(img);
	const math::Vec2i pixel = camera.worldToScreen({2, 2, 1});
	EXPECT_GT(img->colorAt(pixel.x, pixel.y).r, 0);
	EXPECT_EQ(0, img->colorAt(pixel.x, 96 - pixel.y).r);
	context.shutdown();
}

TEST_P(ForwardRendererTest, testBlackEmissionDoesNotTintTheSceneWhenBloomIsEnabled) {
	for (int samples : {0, 4}) {
		util::ScopedVarChange scopedVar(cfg::ClientMultiSampleSamples, samples);
		RenderContext context;
		ASSERT_TRUE(context.init(math::Vec2i(64)));
		video::clearColor(math::Vec4f(0.125f, 0.25f, 0.375f, 1));
		context.beginFrame();
		context.resolveMultisampling();
		context.sceneHasGlow = true;
		context.applyBloom();
		context.beginOverlays();
		context.endFrame();
		const auto &display = context.displayFrameBuffer();
		const auto image = display.image("bloom");
		ASSERT_TRUE(image);
		for (int y : {0, 32, 63}) {
			for (int x : {0, 32, 63}) {
				const auto color = image->colorAt(x, y);
				EXPECT_NEAR(32, color.r, 1) << "samples " << samples;
				EXPECT_NEAR(64, color.g, 1) << "samples " << samples;
				EXPECT_NEAR(96, color.b, 1) << "samples " << samples;
			}
		}
		context.shutdown();
	}
}

TEST_F(SceneGraphRendererTest, testMultisamplingChangesWithoutResizing) {
	const int maxSamples = video::supportedSamples(video::limiti(video::Limit::MaxSamples));
	if (maxSamples < 2 || core::isWebPlatform() || core::isAndroidPlatform()) {
		GTEST_SKIP() << "Scene multisampling unavailable";
	}
	util::ScopedVarChange disabled(cfg::ClientMultiSampleSamples, 0);
	RenderContext context;
	ASSERT_TRUE(context.init(math::Vec2i(32)));
	EXPECT_FALSE(context.enableMultisampling);
	EXPECT_NE(video::InvalidId, context.displayFrameBuffer().colorOnlyHandle());
	{
		util::ScopedVarChange enabled(cfg::ClientMultiSampleSamples, maxSamples + 1);
		ASSERT_TRUE(context.updateMultisampling());
		ASSERT_TRUE(context.enableMultisampling);
		EXPECT_EQ(maxSamples, context.multisampleSamples);
		const video::Id handle = context.frameBuffer.handle();
		EXPECT_TRUE(context.updateMultisampling());
		EXPECT_EQ(handle, context.frameBuffer.handle());
		ASSERT_TRUE(context.resize(math::Vec2i(64)));
		context.beginFrame();
		context.resolveMultisampling();
		EXPECT_NE(video::InvalidId, context.displayFrameBuffer().colorOnlyHandle());
		context.beginOverlays();
		context.endFrame();
		EXPECT_EQ(math::Vec2i(64), context.displayFrameBuffer().dimension());
	}
	ASSERT_TRUE(context.updateMultisampling());
	EXPECT_FALSE(context.enableMultisampling);
	EXPECT_EQ(video::InvalidId, context.resolveFrameBuffer.handle());
	EXPECT_TRUE(context.displayFrameBuffer().texture());
	context.shutdown();
}

TEST_F(SceneGraphRendererTest, testUnsupportedMultisamplingStaysOffAfterUpdateAndResize) {
	core::ScopedValue<uint32_t> samples(video::renderState().sampleCounts, 0u);
	util::ScopedVarChange scopedVar(cfg::ClientMultiSampleSamples, 4);
	RenderContext context;
	ASSERT_TRUE(context.init(math::Vec2i(32)));
	EXPECT_TRUE(context.updateMultisampling());
	EXPECT_FALSE(context.enableMultisampling);
	EXPECT_TRUE(context.resize(math::Vec2i(64)));
	EXPECT_FALSE(context.enableMultisampling);
	EXPECT_TRUE(context.displayFrameBuffer().texture());
	context.shutdown();
}

TEST_F(SceneGraphRendererTest, testSharedOitDepthResolveInvalidation) {
	if (video::supportedSamples(4) < 2) {
		GTEST_SKIP() << "Requires MSAA";
	}
	util::ScopedVarChange msaa(cfg::ClientMultiSampleSamples, 4);
	RenderContext context;
	ASSERT_TRUE(context.init(math::Vec2i(32)));
	ASSERT_TRUE(context.enableMultisampling && context.hasOit());
	context.beginFrame();
	const video::Id scene = context.frameBuffer.handle();
	const video::Id oit = context.oitFrameBuffer.handle();
	const video::Id display = context.displayFrameBuffer().handle();
	const uint64_t before = video::renderStats().blits;
	video::blitFramebuffer(scene, oit, video::ClearFlag::Depth, 32, 32);
	context.oitFrameBuffer.bind(false);
	video::clear(video::ClearFlag::Color);
	context.oitFrameBuffer.unbind();
	context.resolveMultisampling();
	// One depth resolve serves both targets. Both color attachments still resolve.
	EXPECT_EQ(before + 3, video::renderStats().blits);

	video::bindFramebuffer(scene);
	video::clear(video::ClearFlag::Depth);
	video::blitFramebuffer(scene, display, video::ClearFlag::Depth, 32, 32);
	EXPECT_EQ(before + 4, video::renderStats().blits);
	context.oitFrameBuffer.bind(true);
	context.oitFrameBuffer.unbind();
	video::blitFramebuffer(scene, display, video::ClearFlag::Depth, 32, 32);
	EXPECT_EQ(before + 5, video::renderStats().blits);
	video::blitFramebuffer(scene, display, video::ClearFlag::Depth, 16, 16);
	video::blitFramebuffer(scene, display, video::ClearFlag::Depth, 32, 32);
	EXPECT_EQ(before + 7, video::renderStats().blits);
	context.beginOverlays();
	context.endFrame();
	context.shutdown();
}

TEST_F(SceneGraphRendererTest, testSceneBackgroundDoesNotPolluteBloomAttachment) {
	for (int samples : {0, 4}) {
		util::ScopedVarChange scopedVar(cfg::ClientMultiSampleSamples, samples);
		RenderContext context;
		ASSERT_TRUE(context.init(math::Vec2i(32)));
		video::clearColor(math::Vec4f(0.125f, 0.25f, 0.375f, 1));
		context.beginFrame();
		context.resolveMultisampling();
		context.beginOverlays();
		context.endFrame();
		const auto &display = context.displayFrameBuffer();
		const auto glow = display.image("glow", video::FrameBufferAttachment::Color1);
		const auto scene = display.image("scene");
		ASSERT_TRUE(glow && scene);
		EXPECT_EQ(color::RGBA(0, 0, 0, 0), glow->colorAt(0, 0));
		EXPECT_NEAR(32, scene->colorAt(0, 0).r, 1);
		EXPECT_NEAR(64, scene->colorAt(0, 0).g, 1);
		EXPECT_NEAR(96, scene->colorAt(0, 0).b, 1);
		context.shutdown();
	}
}

TEST_F(SceneGraphRendererTest, testUuidVolumeIdxStableAndReused) {
	const core::UUID uuidA = core::UUID::generate();
	const core::UUID uuidB = core::UUID::generate();

	const int idxA = _renderer.getOrAssignVolumeIdx(uuidA);
	EXPECT_GE(idxA, 0);
	EXPECT_EQ(idxA, _renderer.getOrAssignVolumeIdx(uuidA));
	EXPECT_EQ(idxA, _renderer.getVolumeIdx(uuidA));

	const int idxB = _renderer.getOrAssignVolumeIdx(uuidB);
	EXPECT_GE(idxB, 0);
	EXPECT_NE(idxA, idxB);

	_renderer.nodeRemove(_meshState, uuidA);
	EXPECT_EQ(-1, _renderer.getVolumeIdx(uuidA));
	EXPECT_EQ(idxB, _renderer.getVolumeIdx(uuidB));
	EXPECT_EQ(1, _renderer.freeVolumeIndexCount());

	const core::UUID uuidC = core::UUID::generate();
	const int idxC = _renderer.getOrAssignVolumeIdx(uuidC);
	EXPECT_EQ(idxA, idxC) << "freed compact volume index should be reused";
	EXPECT_EQ(0, _renderer.freeVolumeIndexCount());
}

TEST_F(SceneGraphRendererTest, testNodeRemoveWithoutVolumeIsSafe) {
	const core::UUID uuid = core::UUID::generate();
	const int idx = _renderer.getOrAssignVolumeIdx(uuid);
	EXPECT_GE(idx, 0);
	// Never called setVolume / scheduleRegionExtraction - deleteMesh path must tolerate unset buffers.
	_renderer.nodeRemove(_meshState, uuid);
	EXPECT_EQ(-1, _renderer.getVolumeIdx(uuid));
	_renderer.nodeRemove(_meshState, uuid);
}

TEST_F(SceneGraphRendererTest, testPrepareDropsNodesMissingFromSceneGraph) {
	scenegraph::SceneGraph sceneA;
	{
		scenegraph::SceneGraphNode model(scenegraph::SceneGraphNodeType::Model);
		model.setName("a");
		voxel::RawVolume *v = new voxel::RawVolume(voxel::Region(0, 0));
		v->setVoxel(0, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 1));
		model.setVolume(v);
		ASSERT_NE(InvalidNodeId, sceneA.emplace(core::move(model)));
	}
	sceneA.updateTransforms();

	RenderContext ctxA;
	ctxA.sceneGraph = &sceneA;
	ctxA.renderMode = RenderMode::Scene;
	_renderer.prepare(_meshState, ctxA);
	const core::UUID uuidA = sceneA.firstModelNode()->uuid();
	EXPECT_GE(_renderer.getVolumeIdx(uuidA), 0);

	scenegraph::SceneGraph sceneB;
	{
		scenegraph::SceneGraphNode model(scenegraph::SceneGraphNodeType::Model);
		model.setName("b");
		voxel::RawVolume *v = new voxel::RawVolume(voxel::Region(0, 0));
		v->setVoxel(0, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 1));
		model.setVolume(v);
		ASSERT_NE(InvalidNodeId, sceneB.emplace(core::move(model)));
	}
	sceneB.updateTransforms();

	RenderContext ctxB;
	ctxB.sceneGraph = &sceneB;
	ctxB.renderMode = RenderMode::Scene;
	_renderer.prepare(_meshState, ctxB);
	EXPECT_EQ(-1, _renderer.getVolumeIdx(uuidA)) << "uuid volume slots from the old scene must not survive prepare";
	const core::UUID uuidB = sceneB.firstModelNode()->uuid();
	_renderer.prepare(_meshState, ctxB);
	EXPECT_GE(_renderer.getVolumeIdx(uuidB), 0);
	ASSERT_TRUE(sceneB.removeNode(sceneB.firstModelNode()->id(), false));
	_renderer.prepare(_meshState, ctxB);
	EXPECT_EQ(-1, _renderer.getVolumeIdx(uuidB));
}

TEST_F(SceneGraphRendererTest, testClearResetsUuidMapping) {
	const core::UUID uuid = core::UUID::generate();
	EXPECT_GE(_renderer.getOrAssignVolumeIdx(uuid), 0);
	_renderer.clear(_meshState);
	EXPECT_EQ(-1, _renderer.getVolumeIdx(uuid));
	EXPECT_EQ(0, _renderer.mappedNodeCount());
	EXPECT_EQ(0, _renderer.nextVolumeIdx());
}

TEST_P(ForwardRendererTest, testGrayGroupInGameView) {
	scenegraph::SceneGraph graph;
	const int group = graph.emplace(scenegraph::SceneGraphNode(scenegraph::SceneGraphNodeType::Group));
	ASSERT_NE(InvalidNodeId, group);
	scenegraph::SceneGraphNode model(scenegraph::SceneGraphNodeType::Model);
	model.createVolume(voxel::Region(0, 0));
	const int id = graph.emplace(core::move(model), group);
	ASSERT_NE(InvalidNodeId, id);
	graph.updateTransforms();
	RenderContext ctx;
	ctx.sceneGraph = &graph;
	ctx.renderMode = RenderMode::Scene;
	graph.node(group).setProperty("render_gray", "true");
	_renderer.prepare(_meshState, ctx);
	const int idx = _renderer.getVolumeIdx(graph.node(id));
	ASSERT_GE(idx, 0);
	EXPECT_FALSE(_meshState->grayed(idx));
	ctx.gameView = true;
	_renderer.prepare(_meshState, ctx);
	EXPECT_TRUE(_meshState->grayed(idx));
	ASSERT_TRUE(graph.changeParent(id, 0));
	_renderer.prepare(_meshState, ctx);
	EXPECT_FALSE(_meshState->grayed(idx));
	ASSERT_TRUE(graph.changeParent(id, group));
	graph.node(group).keyFrame(0).visibility = scenegraph::KeyFrameVisibility::Hidden;
	_renderer.prepare(_meshState, ctx);
	EXPECT_TRUE(_meshState->hidden(idx));
	graph.node(group).keyFrame(0).visibility = scenegraph::KeyFrameVisibility::Inherit;
	graph.node(group).setProperty("render_gray", "false");
	_renderer.prepare(_meshState, ctx);
	EXPECT_FALSE(_meshState->grayed(idx));
}

TEST_P(ForwardRendererTest, testModelReferenceLinksToTargetMeshSlot) {
	scenegraph::SceneGraph sceneGraph;
	int modelId = InvalidNodeId;
	{
		scenegraph::SceneGraphNode model(scenegraph::SceneGraphNodeType::Model);
		model.setName("model");
		voxel::RawVolume *v = new voxel::RawVolume(voxel::Region(0, 0));
		v->setVoxel(0, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 1));
		model.setVolume(v);
		modelId = sceneGraph.emplace(core::move(model));
		ASSERT_NE(InvalidNodeId, modelId);
	}
	const int refId = scenegraph::createNodeReference(sceneGraph, sceneGraph.node(modelId));
	ASSERT_NE(InvalidNodeId, refId);
	sceneGraph.updateTransforms();

	RenderContext renderContext;
	renderContext.sceneGraph = &sceneGraph;
	renderContext.renderMode = RenderMode::Scene;
	_renderer.prepare(_meshState, renderContext);

	const scenegraph::SceneGraphNode &model = sceneGraph.node(modelId);
	const scenegraph::SceneGraphNode &ref = sceneGraph.node(refId);
	const int modelIdx = _renderer.getVolumeIdx(model);
	const int refIdx = _renderer.getVolumeIdx(ref);
	ASSERT_GE(modelIdx, 0);
	ASSERT_GE(refIdx, 0);
	EXPECT_NE(modelIdx, refIdx);
	EXPECT_EQ(modelIdx, _meshState->reference(refIdx));
	EXPECT_EQ(-1, _meshState->reference(modelIdx));
	EXPECT_EQ(math::Vec3f(1.0f), _meshState->maxs(modelIdx) - _meshState->mins(modelIdx));
	EXPECT_EQ(math::Vec3f(1.0f), _meshState->maxs(refIdx) - _meshState->mins(refIdx));
}

TEST_P(ForwardRendererTest, testRenderTransparentWeightedOIT) {
	scenegraph::SceneGraph sceneGraph;
	scenegraph::SceneGraphNode model(scenegraph::SceneGraphNodeType::Model);
	model.setName("model");
	voxel::RawVolume *v = new voxel::RawVolume(voxel::Region(0, 0, 0, 7, 7, 7));
	palette::Palette pal;
	pal.nippon();
	pal.setColor(2, color::RGBA(40, 80, 200, 128));
	pal.setMaterialType(2, palette::MaterialType::Glass);
	v->setVoxel(1, 1, 1, voxel::createVoxel(voxel::VoxelType::Generic, 1));
	v->setVoxel(3, 3, 3, voxel::createVoxel(voxel::VoxelType::Transparent, 2));
	v->setVoxel(4, 3, 3, voxel::createVoxel(voxel::VoxelType::Transparent, 2));
	model.setVolume(v);
	model.setPalette(pal);
	ASSERT_NE(InvalidNodeId, sceneGraph.emplace(core::move(model)));
	sceneGraph.updateTransforms();

	RenderContext renderContext;
	ASSERT_TRUE(renderContext.init(math::Vec2i(64, 64)));
	renderContext.sceneGraph = &sceneGraph;
	renderContext.renderMode = RenderMode::Scene;
	renderContext.enableBloom = false;
	ASSERT_TRUE(renderContext.hasOit());
	const video::TexturePtr accum = renderContext.oitFrameBuffer.texture(video::FrameBufferAttachment::Color0);
	const video::TexturePtr reveal = renderContext.oitFrameBuffer.texture(video::FrameBufferAttachment::Color1);
	ASSERT_TRUE(accum && reveal);
	EXPECT_EQ(video::TextureFormat::RGBA16F, accum->format());
	if (video::hasFeature(video::Feature::R16FBlend)) {
		EXPECT_EQ(video::TextureFormat::R16F, reveal->format());
		EXPECT_FALSE(renderContext.oitFrameBuffer.image("reveal", video::FrameBufferAttachment::Color1));
	} else {
		EXPECT_EQ(video::TextureFormat::RGBA16F, reveal->format());
	}

	video::Camera camera;
	camera.setSize(math::Vec2i(64, 64));
	configureCamera(camera, sceneGraph.sceneRegion(), SceneCameraMode::Free, 500.0f);

	renderContext.frameBuffer.bind(true);
	_renderer.render(_meshState, renderContext, camera, false, true);
	renderContext.frameBuffer.unbind();
	if (video::isVulkanRenderer() && video::supportedSamples(4) >= 2) {
		util::ScopedVarChange msaa(cfg::ClientMultiSampleSamples, 4);
		ASSERT_TRUE(renderContext.updateMultisampling());
		ASSERT_TRUE(renderContext.enableMultisampling && renderContext.hasOit());
		renderContext.beginFrame();
		const uint64_t before = video::renderStats().blits;
		_renderer.render(_meshState, renderContext, camera, false, true);
		EXPECT_EQ(before + 1 + GetParam(), video::renderStats().blits);
		// The second opaque draw requires new depth for transparency.
		_renderer.render(_meshState, renderContext, camera, false, true);
		EXPECT_EQ(before + 2 + 2 * GetParam(), video::renderStats().blits);
		renderContext.resolveMultisampling();
		EXPECT_EQ(before + 4 + 2 * GetParam(), video::renderStats().blits);
		renderContext.beginOverlays();
		renderContext.endFrame();
	}
	renderContext.shutdown();
}

TEST_P(ForwardRendererTest, testGlassLayersStopAtOpaqueDepthAndRefreshAfterEdit) {
	_renderer.setAmbientColor(math::Vec3f(1));
	_renderer.setDiffuseColor(math::Vec3f(0));
	scenegraph::SceneGraph scene;
	scenegraph::SceneGraphNode panes(scenegraph::SceneGraphNodeType::Model);
	panes.createVolume(voxel::Region(-4, -4, -20, 4, 4, 20));
	panes.palette().setColor(1, color::RGBA(255, 0, 0, 128));
	panes.palette().setColor(2, color::RGBA(0, 255, 0, 128));
	panes.palette().setColor(3, color::RGBA(0, 0, 255, 128));
	for (int i = 0; i < 3; ++i) {
		panes.volume()->setVoxel(0, 0, 4 - 4 * i, voxel::createVoxel(voxel::VoxelType::Transparent, i + 1));
	}
	const int id = scene.emplace(core::move(panes));
	scenegraph::SceneGraphNode wall(scenegraph::SceneGraphNodeType::Model);
	wall.createVolume(voxel::Region(-2, -2, -2, 2, 2, -2));
	wall.volume()->fill(voxel::createVoxel(voxel::VoxelType::Generic, 1));
	wall.palette().setColor(1, color::RGBA(0, 0, 0));
	scene.emplace(core::move(wall));
	scene.updateTransforms();
	RenderContext context;
	ASSERT_TRUE(context.init({64, 64}));
	context.sceneGraph = &scene;
	context.renderMode = RenderMode::Scene;
	video::Camera camera;
	camera.setSize({64, 64});
	camera.setWorldPosition({0.5f, 0.5f, 10});
	camera.lookAt({0.5f, 0.5f, 0});
	camera.update(0);
	const auto draw = [&]() {
		context.beginFrame();
		_renderer.render(_meshState, context, camera, false, true);
		context.endFrame();
		EXPECT_EQ(GetParam(), _renderer.raycasting());
		const image::ImagePtr image = context.frameBuffer.image("layers");
		EXPECT_TRUE(image);
		return image ? image->colorAt(32, 32) : color::RGBA();
	};
	const color::RGBA oit = draw();
	EXPECT_GT(oit.r, 10);
	EXPECT_GT(oit.g, 10);
	EXPECT_EQ(0, oit.b);
	context.oitFrameBuffer.shutdown();
	const color::RGBA sorted = draw();
	EXPECT_GT(sorted.r, 10);
	EXPECT_GT(sorted.g, 10);
	EXPECT_EQ(0, sorted.b);
	scene.node(id).volume()->setVoxel(0, 0, 4, voxel::Voxel());
	_renderer.scheduleRegionExtraction(_meshState, scene.node(id).uuid(), voxel::Region(0, 0, 4, 0, 0, 4));
	const color::RGBA edited = draw();
	EXPECT_EQ(0, edited.r);
	EXPECT_NEAR(128, edited.g, 1);
	EXPECT_EQ(0, edited.b);
	// Adding glass outside the initial bounds must expand them on a partial upload.
	camera.setWorldPosition({2.5f, 0.5f, 10});
	camera.lookAt({2.5f, 0.5f, 0});
	camera.update(0);
	EXPECT_EQ(0, draw().r);
	scene.node(id).volume()->setVoxel(2, 0, 4, voxel::createVoxel(voxel::VoxelType::Transparent, 1));
	_renderer.scheduleRegionExtraction(_meshState, scene.node(id).uuid(), voxel::Region(2, 0, 4, 2, 0, 4));
	EXPECT_NEAR(128, draw().r, 1);
	if (GetParam()) {
		EXPECT_EQ(0, _meshState->pendingExtractions());
		EXPECT_EQ(0, _meshState->pendingMeshes());
		EXPECT_EQ(0u, _renderer.indexCount(scene.node(id).uuid(), voxel::MeshType_Transparency));
	}
	context.shutdown();
}

TEST_P(ForwardRendererTest, testSceneSpanningNearPlaneAndWireframeToggle) {
	_renderer.setAmbientColor(math::Vec3f(1));
	_renderer.setDiffuseColor(math::Vec3f(0));
	scenegraph::SceneGraph scene;
	scenegraph::SceneGraphNode model(scenegraph::SceneGraphNodeType::Model);
	model.createVolume(voxel::Region(-80, -80, -8, 80, 80, 8));
	model.palette().setColor(1, color::RGBA(45, 200, 80));
	model.palette().setColor(2, color::RGBA(255, 0, 0));
	for (int y = -8; y <= 8; ++y) {
		for (int x = -8; x <= 8; ++x) {
			model.volume()->setVoxel(x, y, -2, voxel::createVoxel(voxel::VoxelType::Generic, 1));
			// The camera sits inside a second slab, looking through its back face.
			for (int z = 2; z <= 5; ++z) {
				model.volume()->setVoxel(x, y, z, voxel::createVoxel(voxel::VoxelType::Generic, 2));
			}
		}
	}
	const int id = scene.emplace(core::move(model));
	scene.updateTransforms();
	RenderContext context;
	ASSERT_TRUE(context.init({64, 64}));
	context.sceneGraph = &scene;
	context.renderMode = RenderMode::Scene;
	video::Camera camera;
	camera.setSize({64, 64});
	camera.setWorldPosition({0, 0, 4});
	camera.lookAt({0, 0, 0});
	camera.update(0);
	const video::PolygonMode modes[] = {video::PolygonMode::Solid, video::PolygonMode::WireFrame,
										video::PolygonMode::Solid, video::PolygonMode::Points, video::PolygonMode::Solid};
	for (video::PolygonMode mode : modes) {
		const bool solid = mode == video::PolygonMode::Solid;
		camera.setPolygonMode(mode);
		context.beginFrame();
		_renderer.render(_meshState, context, camera, false, true);
		context.endFrame();
		EXPECT_EQ(GetParam() && solid, _renderer.raycasting());
		if (!solid) {
			EXPECT_GT(_renderer.indexCount(scene.node(id).uuid(), voxel::MeshType_Opaque), 0u);
			continue;
		}
		const image::ImagePtr image = context.frameBuffer.image("near plane");
		ASSERT_TRUE(image);
		for (int y : {4, 60}) {
			for (int x : {4, 60}) {
				EXPECT_GT(image->colorAt(x, y).g, 100);
			}
		}
	}
	context.shutdown();
}

TEST_P(ForwardRendererTest, testOrthographicNormalPaletteOpacityAndLockTint) {
	_renderer.setAmbientColor(math::Vec3f(1));
	_renderer.setDiffuseColor(math::Vec3f(0));
	scenegraph::SceneGraph scene;
	scenegraph::SceneGraphNode model(scenegraph::SceneGraphNodeType::Model);
	model.createVolume(voxel::Region(-4, -4, 0, 4, 4, 0));
	model.palette().setColor(0, color::RGBA(220, 40, 35));
	model.normalPalette().setNormal(0, math::Vec3f(0, 1, 0));
	model.volume()->fill(voxel::createVoxel(voxel::VoxelType::Generic, 0, NORMAL_PALETTE_OFFSET));
	// At partial opacity the center must still render outside the glass bounds.
	model.palette().setColor(1, color::RGBA(0, 255, 0, 128));
	model.volume()->setVoxel(-4, 0, 0, voxel::createVoxel(voxel::VoxelType::Transparent, 1));
	const int id = scene.emplace(core::move(model));
	scene.updateTransforms();
	RenderContext context;
	ASSERT_TRUE(context.init({64, 64}));
	context.sceneGraph = &scene;
	context.renderMode = RenderMode::Scene;
	video::Camera camera;
	camera.setSize({64, 64});
	camera.setMode(video::CameraMode::Orthogonal);
	camera.setWorldPosition({0, 0, 12});
	camera.lookAt({0, 0, 0});
	camera.update(0);
	video::clearColor({0, 0, 0, 1});
	const auto draw = [&]() {
		context.beginFrame();
		_renderer.render(_meshState, context, camera, false, true);
		context.endFrame();
		const image::ImagePtr image = context.frameBuffer.image("palette");
		EXPECT_TRUE(image);
		return image ? image->colorAt(32, 32) : color::RGBA();
	};
	EXPECT_NEAR(220, draw().r, 1);
	{
		util::ScopedVarChange showNormals(cfg::RenderNormals, true);
		const color::RGBA normal = draw();
		EXPECT_GT(normal.g, 250);
		EXPECT_NEAR(128, normal.r, 2);
	}
	scene.node(id).setLocked(true);
	EXPECT_NEAR(132, draw().r, 1);
	scene.node(id).setLocked(false);
	scene.node(id).setOpacity(0.5f);
	EXPECT_NEAR(110, draw().r, 2);
	scene.node(id).palette().setColor(0, color::RGBA(40, 80, 240));
	EXPECT_NEAR(120, draw().b, 2);
	scene.node(id).setOpacity(0.0f);
	EXPECT_EQ(0, draw().b);
	context.shutdown();
}

TEST_P(ForwardRendererTest, testBloomThenOverlays) {
	scenegraph::SceneGraph sceneGraph;
	scenegraph::SceneGraphNode model(scenegraph::SceneGraphNodeType::Model);
	model.setName("model");
	voxel::RawVolume *v = new voxel::RawVolume(voxel::Region(0, 0, 0, 7, 7, 7));
	palette::Palette pal;
	pal.nippon();
	pal.setEmit(1, 1.0f);
	v->setVoxel(1, 1, 1, voxel::createVoxel(voxel::VoxelType::Generic, 1));
	model.setVolume(v);
	model.setPalette(pal);
	ASSERT_NE(InvalidNodeId, sceneGraph.emplace(core::move(model)));
	sceneGraph.updateTransforms();

	RenderContext renderContext;
	ASSERT_TRUE(renderContext.init(math::Vec2i(64, 64)));
	renderContext.sceneGraph = &sceneGraph;
	renderContext.renderMode = RenderMode::Scene;
	renderContext.enableBloom = true;

	video::Camera camera;
	camera.setSize(math::Vec2i(64, 64));
	configureCamera(camera, sceneGraph.sceneRegion(), SceneCameraMode::Free, 500.0f);

	renderContext.frameBuffer.bind(true);
	_renderer.render(_meshState, renderContext, camera, false, true);
	renderContext.resolveMultisampling();
	renderContext.applyBloom();
	renderContext.beginOverlays();
	renderContext.endFrame();
	renderContext.shutdown();
}

TEST_P(ForwardRendererTest, testClearAfterRenderDropsVolumesSafely) {
	scenegraph::SceneGraph sceneGraph;
	scenegraph::SceneGraphNode model(scenegraph::SceneGraphNodeType::Model);
	model.setName("model");
	voxel::RawVolume *v = new voxel::RawVolume(voxel::Region(0, 0, 0, 15, 15, 15));
	v->setVoxel(1, 1, 1, voxel::createVoxel(voxel::VoxelType::Generic, 1));
	model.setVolume(v);
	ASSERT_NE(InvalidNodeId, sceneGraph.emplace(core::move(model)));
	sceneGraph.updateTransforms();

	RenderContext renderContext;
	ASSERT_TRUE(renderContext.init(math::Vec2i(64, 64)));
	renderContext.sceneGraph = &sceneGraph;
	renderContext.renderMode = RenderMode::Scene;
	renderContext.enableBloom = false;

	video::Camera camera;
	camera.setSize(math::Vec2i(64, 64));
	configureCamera(camera, sceneGraph.sceneRegion(), SceneCameraMode::Free, 500.0f);

	renderContext.frameBuffer.bind(true);
	_renderer.render(_meshState, renderContext, camera, false, true);
	renderContext.frameBuffer.unbind();

	// render() builds cull lists on the calling thread. Drop renderer pointers
	// before the scene graph frees the volumes.
	_renderer.clear(_meshState);
	sceneGraph.clear();
	renderContext.shutdown();
}

TEST_F(SceneGraphRendererTest, testNewOpaqueSceneDropsPreviousTransparencyMesh) {
	scenegraph::SceneGraph glassScene;
	{
		scenegraph::SceneGraphNode model(scenegraph::SceneGraphNodeType::Model);
		model.setName("glass");
		voxel::RawVolume *v = new voxel::RawVolume(voxel::Region(0, 0, 0, 7, 7, 7));
		palette::Palette pal;
		pal.nippon();
		pal.setColor(2, color::RGBA(40, 80, 200, 128));
		pal.setMaterialType(2, palette::MaterialType::Glass);
		v->setVoxel(1, 1, 1, voxel::createVoxel(voxel::VoxelType::Generic, 1));
		for (int x = 0; x < 8; ++x) {
			for (int z = 0; z < 8; ++z) {
				v->setVoxel(x, 0, z, voxel::createVoxel(voxel::VoxelType::Transparent, 2));
			}
		}
		model.setVolume(v);
		model.setPalette(pal);
		ASSERT_NE(InvalidNodeId, glassScene.emplace(core::move(model)));
	}
	glassScene.updateTransforms();
	const core::UUID glassUuid = glassScene.firstModelNode()->uuid();

	RenderContext renderContext;
	ASSERT_TRUE(renderContext.init(math::Vec2i(64, 64)));
	renderContext.renderMode = RenderMode::Scene;
	renderContext.enableBloom = false;

	video::Camera camera;
	camera.setSize(math::Vec2i(64, 64));
	configureCamera(camera, glassScene.sceneRegion(), SceneCameraMode::Top, 500.0f);
	camera.update(0.0);

	renderContext.sceneGraph = &glassScene;
	renderContext.frameBuffer.bind(true);
	_renderer.render(_meshState, renderContext, camera, false, true);
	renderContext.frameBuffer.unbind();
	EXPECT_GT(_renderer.indexCount(glassUuid, voxel::MeshType_Transparency), 0u);

	scenegraph::SceneGraph opaqueScene;
	{
		scenegraph::SceneGraphNode model(scenegraph::SceneGraphNodeType::Model);
		model.setName("opaque");
		voxel::RawVolume *v = new voxel::RawVolume(voxel::Region(0, 0, 0, 7, 7, 7));
		v->setVoxel(2, 2, 2, voxel::createVoxel(voxel::VoxelType::Generic, 1));
		model.setVolume(v);
		ASSERT_NE(InvalidNodeId, opaqueScene.emplace(core::move(model)));
	}
	opaqueScene.updateTransforms();
	const core::UUID opaqueUuid = opaqueScene.firstModelNode()->uuid();

	renderContext.sceneGraph = &opaqueScene;
	renderContext.frameBuffer.bind(true);
	_renderer.render(_meshState, renderContext, camera, false, true);
	renderContext.frameBuffer.unbind();

	EXPECT_EQ(-1, _renderer.getVolumeIdx(glassUuid));
	EXPECT_EQ(0u, _renderer.indexCount(glassUuid, voxel::MeshType_Transparency));
	EXPECT_EQ(0u, _renderer.indexCount(opaqueUuid, voxel::MeshType_Transparency));
	EXPECT_GT(_renderer.indexCount(opaqueUuid, voxel::MeshType_Opaque), 0u);

	renderContext.shutdown();
}

TEST_F(SceneGraphRendererTest, testVolumeThumbnailNotDarkenedByDefault) {
	util::ScopedVarChange scopedShadowMap(cfg::ClientShadowMap, true);
	util::ScopedVarChange scopedDebugShadow(cfg::ClientDebugShadow, false);
	util::ScopedVarChange scopedShadowMapCascade(cfg::ClientDebugShadowMapCascade, false);

	scenegraph::SceneGraph scene;
	scenegraph::SceneGraphNode model(scenegraph::SceneGraphNodeType::Model);
	model.createVolume(voxel::Region(0, 0, 0, 7, 7, 7));
	palette::Palette palette;
	palette.setColor(1, color::RGBA(200, 160, 100, 255));
	model.setPalette(palette);
	for (int z = 0; z < 8; ++z) {
		for (int y = 0; y < 8; ++y) {
			for (int x = 0; x < 8; ++x) {
				model.volume()->setVoxel(x, y, z, voxel::createVoxel(voxel::VoxelType::Generic, 1));
			}
		}
	}
	ASSERT_NE(InvalidNodeId, scene.emplace(core::move(model)));
	scene.updateTransforms();

	auto avgBrightness = [](const image::ImagePtr &img) {
		double sum = 0.0;
		int count = 0;
		for (int y = 0; y < img->height(); ++y) {
			for (int x = 0; x < img->width(); ++x) {
				const color::RGBA c = img->colorAt(x, y);
				if (c.r > 0 || c.g > 0 || c.b > 0) {
					sum += (double)c.r + (double)c.g + (double)c.b;
					++count;
				}
			}
		}
		return count > 0 ? sum / (double)(count * 3) : 0.0;
	};

	// Default ThumbnailContext disables shadow map darkening even when cl_shadowmap is true.
	voxelformat::ThumbnailContext defaultCtx;
	defaultCtx.outputSize = math::Vec2i(64, 64);
	const image::ImagePtr defaultImg = volumeThumbnail(scene, defaultCtx);
	ASSERT_TRUE(defaultImg);
	const double defaultBright = avgBrightness(defaultImg);
	EXPECT_GT(defaultBright, 120.0);

	// With shadow enabled, sun angle must take effect after SceneGraphRenderer::init().
	// Default free camera looks from (-X, +Y, -Z), so azimuth 225 lights the camera-facing
	// faces while azimuth 45 puts them in shadow.
	voxelformat::ThumbnailContext frontLitCtx = defaultCtx;
	frontLitCtx.shadow = true;
	frontLitCtx.sunElevation = 45.0f;
	frontLitCtx.sunAzimuth = 225.0f;
	const image::ImagePtr frontLitImg = volumeThumbnail(scene, frontLitCtx);
	ASSERT_TRUE(frontLitImg);

	voxelformat::ThumbnailContext backLitCtx = defaultCtx;
	backLitCtx.shadow = true;
	backLitCtx.sunElevation = 45.0f;
	backLitCtx.sunAzimuth = 45.0f;
	const image::ImagePtr backLitImg = volumeThumbnail(scene, backLitCtx);
	ASSERT_TRUE(backLitImg);

	EXPECT_GT(avgBrightness(frontLitImg), avgBrightness(backLitImg) + 30.0);
}

TEST_P(ForwardRendererTest, testShadowLodMatchesVisibleSurface) {
	util::ScopedVarChange shadows(cfg::ClientShadowMap, true);
	_renderer.setSunAngle({65, 25, 0});
	scenegraph::SceneGraph scene;
	scenegraph::SceneGraphNode floor(scenegraph::SceneGraphNodeType::Model);
	floor.createVolume(voxel::Region(-32, 0, -32, 31, 7, 31));
	// A coarse voxel mesh rounds the three-voxel slab up to four.
	for (int z = -32; z < 32; ++z) {
		for (int x = -32; x < 32; ++x) {
			for (int y = 0; y < 3; ++y) {
				floor.volume()->setVoxel(x, y, z, voxel::createVoxel(voxel::VoxelType::Generic, 1 + ((x + z) & 1)));
			}
		}
	}
	const int id = scene.emplace(core::move(floor));
	scenegraph::SceneGraphNode ground(scenegraph::SceneGraphNodeType::Model);
	ground.createVolume(voxel::Region(-1, -2, -1, 0, -2, 0));
	ground.volume()->fill(voxel::createVoxel(voxel::VoxelType::Generic, 1));
	ground.transform().setLocalScale({600, 1, 600});
	scene.emplace(core::move(ground));
	scene.updateTransforms();

	RenderContext context;
	ASSERT_TRUE(context.init({256, 256}));
	context.sceneGraph = &scene;
	context.renderMode = RenderMode::Scene;
	video::Camera camera;
	camera.setSize({256, 256});
	camera.setNearPlane(0.1f);
	camera.setFarPlane(1500.0f);
	camera.setWorldPosition({0, 70, 70});
	camera.lookAt({0, 3, 0});
	camera.update(0);
	const auto render = [&](bool lod) {
		util::ScopedVarChange useLod(cfg::RenderLod, lod);
		context.beginFrame();
		_renderer.render(_meshState, context, camera, true, true);
		context.endFrame();
		return context.frameBuffer.image("flat shadow receiver");
	};
	const image::ImagePtr full = render(false);
	const image::ImagePtr actual = render(true);
	context.shutdown();
	ASSERT_TRUE(full && actual);
	ASSERT_EQ(!GetParam(), _renderer.indexCount(scene.node(id).uuid(), voxel::MeshType_Opaque) > 8192u);
	EXPECT_EQ(0, core_memcmp(full->data(), actual->data(), full->width() * full->height() * full->components()));
}

TEST_P(ForwardRendererTest, testScreenSpaceLodReducesGeometryAndInvalidatesOnUpdate) {
	util::ScopedVarChange scopedLod(cfg::VoxelMeshMode, (int)voxel::SurfaceExtractionType::Binary);
	util::ScopedVarChange scopedShadowMap(cfg::ClientShadowMap, true);
	util::ScopedVarChange scopedDebugShadow(cfg::ClientDebugShadow, false);
	util::ScopedVarChange scopedShadowMapCascade(cfg::ClientDebugShadowMapCascade, false);
	_renderer.setAmbientColor(math::Vec3f(0.8f));
	_renderer.setDiffuseColor(math::Vec3f(0.4f));

	scenegraph::SceneGraph scene;
	scenegraph::SceneGraphNode model(scenegraph::SceneGraphNodeType::Model);
	model.createVolume(voxel::Region(0, 0, 0, 31, 31, 31));
	palette::Palette palette;
	palette.setColor(1, color::RGBA(60, 180, 90, 255));
	palette.setColor(2, color::RGBA(200, 120, 40, 255));
	model.setPalette(palette);
	// 3D checkerboard generates high triangle count (>8192 indices) so LOD activates when scaled down.
	for (int z = 0; z < 32; ++z) {
		for (int y = 0; y < 32; ++y) {
			for (int x = 0; x < 32; ++x) {
				if (((x + y + z) & 1) == 0) {
					const uint8_t colorIdx = (uint8_t)(((x ^ y ^ z) & 2) ? 2 : 1);
					model.volume()->setVoxel(x, y, z, voxel::createVoxel(voxel::VoxelType::Generic, colorIdx));
				}
			}
		}
	}
	model.transform().setLocalScale(math::Vec3f(0.15f));
	const int id = scene.emplace(core::move(model));
	ASSERT_NE(InvalidNodeId, id);
	scene.updateTransforms();
	const core::UUID uuid = scene.node(id).uuid();

	RenderContext context;
	ASSERT_TRUE(context.init({128, 128}));
	context.sceneGraph = &scene;
	context.renderMode = RenderMode::Scene;
	context.onlyModels = true;

	video::Camera camera;
	camera.setSize({128, 128});
	camera.setNearPlane(0.1f);
	camera.setFarPlane(500.0f);
	camera.setWorldPosition({0.0f, 25.0f, 45.0f});
	camera.lookAt({2.4f, 2.4f, 2.4f});
	camera.update(0.0);

	auto countVisible = [](const image::ImagePtr &img) {
		int count = 0;
		for (int y = 0; y < img->height(); ++y) {
			for (int x = 0; x < img->width(); ++x) {
				const color::RGBA c = img->colorAt(x, y);
				if (c.r > 10 || c.g > 10 || c.b > 10) {
					++count;
				}
			}
		}
		return count;
	};

	uint32_t baseIndices;
	int noLodPixels;
	image::ImagePtr fullResolution;

	{
		util::ScopedVarChange scopedRenderLod(cfg::RenderLod, false);
		video::clearColor({0, 0, 0, 1});
		context.beginFrame();
		_renderer.render(_meshState, context, camera, true, true);
		context.endFrame();
		baseIndices = _renderer.indexCount(uuid, voxel::MeshType_Opaque);
		ASSERT_EQ(!GetParam(), baseIndices > 8192u);
		EXPECT_EQ(0u, _renderer.lodIndexCount(uuid, 1));
		EXPECT_EQ(0u, _renderer.lodIndexCount(uuid, 2));
		EXPECT_EQ(0u, _renderer.lodIndexCount(uuid, 3));
		fullResolution = context.frameBuffer.image("no lod");
		ASSERT_TRUE(fullResolution);
		noLodPixels = countVisible(fullResolution);
		EXPECT_GT(noLodPixels, 100);
	}

	{
		util::ScopedVarChange scopedRenderLod(cfg::RenderLod, true);
		context.beginFrame();
		_renderer.render(_meshState, context, camera, true, true);
		context.endFrame();
		uint32_t builtLodIndices = 0u;
		for (int lod = 1; lod < RenderState::MaxLodLevels; ++lod) {
			const uint32_t c = _renderer.lodIndexCount(uuid, lod);
			if (c > 0u) {
				EXPECT_LT(c, baseIndices);
				builtLodIndices = c;
			}
		}
		EXPECT_EQ(!GetParam(), builtLodIndices > 0u);
		const image::ImagePtr lodImg = context.frameBuffer.image("with lod");
		ASSERT_TRUE(lodImg);
		const int lodPixels = countVisible(lodImg);
		EXPECT_GT(lodPixels, noLodPixels / 2);
		if (GetParam()) {
			EXPECT_NE(0, core_memcmp(lodImg->data(), fullResolution->data(), 128 * 128 * lodImg->components()));
		}

		if (GetParam()) {
			// Exclude shadow cache refreshes to measure one brick in each active level.
			const auto drawLod = [&]() {
				context.beginFrame();
				const uint64_t before = video::renderStats().bufferBytesUploaded;
				_renderer.render(_meshState, context, camera, false, true);
				context.endFrame();
				return video::renderStats().bufferBytesUploaded - before;
			};
			const uint64_t stable = drawLod();
			const math::Vec3i pos(30, 30, 30);
			scene.node(id).volume()->setVoxel(pos, voxel::Voxel());
			_renderer.scheduleRegionExtraction(_meshState, uuid, voxel::Region(pos, pos));
			EXPECT_EQ(stable + 4096, drawLod());
			EXPECT_EQ(stable, drawLod());
		}

		// Updating the opaque mesh must invalidate cached LOD buffers.
		scene.node(id).volume()->setVoxel(0, 0, 0, voxel::Voxel());
		_renderer.scheduleRegionExtraction(_meshState, uuid, scene.node(id).region());
	}

	{
		util::ScopedVarChange scopedRenderLod(cfg::RenderLod, false);
		context.beginFrame();
		_renderer.render(_meshState, context, camera, false, true);
		context.endFrame();
		EXPECT_EQ(0u, _renderer.lodIndexCount(uuid, 1));
		EXPECT_EQ(0u, _renderer.lodIndexCount(uuid, 2));
		EXPECT_EQ(0u, _renderer.lodIndexCount(uuid, 3));
	}

	context.shutdown();
}

} // namespace voxelrender
