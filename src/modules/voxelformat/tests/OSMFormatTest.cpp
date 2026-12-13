/**
 * @file
 */

#include "AbstractFormatTest.h"
#include "core/ConfigVar.h"
#include "core/SharedProgress.h"
#include "io/MemoryArchive.h"
#include "palette/Palette.h"
#include "scenegraph/SceneGraph.h"
#include "util/VarUtil.h"
#include "voxel/RawVolume.h"
#include "voxelformat/VolumeFormat.h"
#include "voxelformat/private/mesh/gis/OSMFormat.h"

namespace voxelformat {

class OSMFormatTest : public AbstractFormatTest {
protected:
	void loadOSM(const core::String &json, scenegraph::SceneGraph &graph, float metersPerVoxel = 1.0f,
				 const gis::OSMSelection *selection = nullptr, bool mergeTerrain = false) {
		const util::ScopedVarChange meters(cfg::VoxformatOSMMetersPerVoxel, metersPerVoxel);
		const util::ScopedVarChange merge(cfg::VoxformatOSMMergeTerrain, mergeTerrain);
		const auto archive = io::openMemoryArchive();
		ASSERT_TRUE(archive->add("test.osm.json", (const uint8_t *)json.c_str(), json.size()));
		OSMFormat format;
		LoadContext ctx = testLoadCtx;
		ctx.osmSelection = selection;
		ASSERT_TRUE(format.load("test.osm.json", archive, graph, ctx));
	}
};

TEST_F(OSMFormatTest, testSplitMultipolygonKeepsCourtyard) {
	scenegraph::SceneGraph graph;
	loadOSM(R"({"elements":[
		{"type":"relation","id":4294967301,"tags":{"type":"multipolygon","building":"yes","name":"Courtyard","height":"8 m"},
		 "members":[
			{"type":"way","role":"outer","ref":1,"geometry":[{"lat":-0.00015,"lon":-0.00015},{"lat":-0.00015,"lon":0.00015}]},
			{"type":"way","role":"outer","ref":2,"geometry":[{"lat":0.00015,"lon":0.00015},{"lat":-0.00015,"lon":0.00015}]},
			{"type":"way","role":"outer","ref":3,"geometry":[{"lat":0.00015,"lon":0.00015},{"lat":0.00015,"lon":-0.00015}]},
			{"type":"way","role":"outer","ref":4,"geometry":[{"lat":-0.00015,"lon":-0.00015},{"lat":0.00015,"lon":-0.00015}]},
			{"type":"way","role":"inner","ref":5,"geometry":[{"lat":-0.00005,"lon":-0.00005},{"lat":-0.00005,"lon":0.00005},{"lat":0.00005,"lon":0.00005}]},
			{"type":"way","role":"inner","ref":6,"geometry":[{"lat":-0.00005,"lon":-0.00005},{"lat":0.00005,"lon":-0.00005},{"lat":0.00005,"lon":0.00005}]},
			{"type":"way","role":"outer","ref":7,"geometry":[{"lat":0.00022,"lon":0},{"lat":0.00022,"lon":0.0001},{"lat":0.0003,"lon":0.0001},{"lat":0.0003,"lon":0},{"lat":0.00022,"lon":0}]},
			{"type":"way","role":"outer","ref":8,"geometry":[{"lat":0.00042,"lon":0},{"lat":0.0005,"lon":0.0001}]}
		 ]}
	]})", graph);
	int parts = 0;
	const voxel::RawVolume *courtyard = nullptr;
	for (auto it = graph.beginModel(); it != graph.end(); ++it) {
		const scenegraph::SceneGraphNode &node = *it;
		if (node.name() != "Courtyard") {
			continue;
		}
		EXPECT_EQ("4294967301", node.property("osm:id"));
		EXPECT_EQ("relation", node.property("osm:type"));
		++parts;
		ASSERT_NE(nullptr, node.volume());
		if (node.volume()->region().getWidthInVoxels() > 20) {
			courtyard = node.volume();
		}
	}
	EXPECT_EQ(2, parts);
	ASSERT_NE(nullptr, courtyard);
	const voxel::Region &region = courtyard->region();
	const math::Vec3i center = region.getCenter();
	EXPECT_TRUE(voxel::isAir(courtyard->voxel(center).getMaterial()));
	EXPECT_TRUE(voxel::isAir(courtyard->voxel(center.x, region.getUpperY(), center.z).getMaterial()));
	EXPECT_TRUE(voxel::isBlocked(courtyard->voxel(region.getLowerX() + 4, center.y, center.z).getMaterial()));
}

TEST_F(OSMFormatTest, testWidthsAndLinearWaterway) {
	scenegraph::SceneGraph graph;
	loadOSM(R"({"elements":[
		{"type":"way","id":1,"tags":{"highway":"residential","name":"Explicit","lanes":"4","width":"20 m","width:carriageway":"13 ft","surface":"gravel"},
		 "geometry":[{"lat":0,"lon":0},{"lat":0,"lon":0.0002}]},
		{"type":"way","id":2,"tags":{"highway":"residential","name":"Lanes","lanes":"4","width":"unknown"},
		 "geometry":[{"lat":0.0002,"lon":0},{"lat":0.0002,"lon":0.0002}]},
		{"type":"way","id":3,"tags":{"waterway":"stream","name":"Stream"},
		 "geometry":[{"lat":0.0004,"lon":0},{"lat":0.0004,"lon":0.0002}]},
		{"type":"node","id":4294967302,"lat":0.0003,"lon":0,"tags":{"natural":"peak","name":"Marker","wikidata":"Q123"}}
	]})", graph);
	const auto *narrow = graph.findNodeByName("Explicit");
	const auto *wide = graph.findNodeByName("Lanes");
	const auto *stream = graph.findNodeByName("Stream");
	const auto *marker = graph.findNodeByName("Marker");
	ASSERT_NE(nullptr, narrow);
	ASSERT_NE(nullptr, wide);
	ASSERT_NE(nullptr, stream);
	ASSERT_NE(nullptr, marker);
	ASSERT_NE(nullptr, narrow->volume());
	ASSERT_NE(nullptr, wide->volume());
	ASSERT_NE(nullptr, stream->volume());
	EXPECT_LE(narrow->volume()->region().getDepthInVoxels(), 6);
	EXPECT_GE(wide->volume()->region().getDepthInVoxels(), 12);
	EXPECT_GT(stream->volume()->region().getWidthInVoxels(), 15);
	EXPECT_EQ("4294967302", marker->property("osm:id"));
	EXPECT_EQ("node", marker->property("osm:type"));
	EXPECT_EQ("Q123", marker->property("wikidata"));
}

TEST_F(OSMFormatTest, testBridgeAndApproachesClearWater) {
	const core::String json = R"({"elements":[
		{"type":"way","id":1,"tags":{"highway":"residential","bridge":"yes","name":"Bridge"},
		 "geometry":[{"lat":0,"lon":-0.00015},{"lat":0,"lon":0.00015}]},
		{"type":"way","id":2,"tags":{"highway":"residential","name":"Approach"},
		 "geometry":[{"lat":0,"lon":-0.0005},{"lat":0,"lon":-0.00015}]},
		{"type":"way","id":3,"tags":{"highway":"residential","name":"Exit"},
		 "geometry":[{"lat":0,"lon":0.00015},{"lat":0,"lon":0.0005}]},
		{"type":"way","id":4,"tags":{"waterway":"canal","width":"8 m","name":"Canal"},
		 "geometry":[{"lat":-0.0002,"lon":0},{"lat":0.0002,"lon":0}]},
		{"type":"way","id":5,"tags":{"waterway":"stream","tunnel":"culvert","name":"Culvert"},
		 "geometry":[{"lat":-0.0001,"lon":0.0001},{"lat":0.0001,"lon":0.0001}]},
		{"type":"way","id":6,"tags":{"water":"canal","natural":"water","name":"Basin"},
		 "geometry":[{"lat":0.00008,"lon":0.00027},{"lat":0.00008,"lon":0.00039},
					 {"lat":0.00018,"lon":0.00039},{"lat":0.00018,"lon":0.00027},{"lat":0.00008,"lon":0.00027}]}
	]})";
	const auto column = [](const scenegraph::SceneGraphNode &node, int x, int z) {
		const math::Vec3i origin(node.transform(0).worldTranslation());
		const voxel::RawVolume &volume = *node.volume();
		math::Vec2i bounds(1000, -1000);
		for (int y = volume.region().getLowerY(); y <= volume.region().getUpperY(); ++y) {
			if (voxel::isBlocked(volume.voxel(x - origin.x, y, z - origin.z).getMaterial())) {
				bounds.x = math::min(bounds.x, y + origin.y);
				bounds.y = math::max(bounds.y, y + origin.y);
			}
		}
		return bounds;
	};
	for (int mode : {0, 1}) {
		SCOPED_TRACE(mode);
		const util::ScopedVarChange voxelization(cfg::VoxformatVoxelizeMode, mode);
		scenegraph::SceneGraph graph;
		loadOSM(json, graph, 2.0f);
		const auto *bridge = graph.findNodeByName("Bridge");
		const auto *approach = graph.findNodeByName("Approach");
		const auto *canal = graph.findNodeByName("Canal");
		const auto *basin = graph.findNodeByName("Basin");
		const auto *ground = graph.findNodeByName("Ground");
		ASSERT_NE(nullptr, bridge);
		ASSERT_NE(nullptr, approach);
		ASSERT_NE(nullptr, canal);
		ASSERT_NE(nullptr, basin);
		ASSERT_NE(nullptr, ground);
		EXPECT_EQ(nullptr, graph.findNodeByName("Culvert"));
		const auto water = column(*canal, 0, 0);
		const auto deck = column(*bridge, 0, 0);
		ASSERT_LE(water.x, water.y);
		ASSERT_LE(deck.x, deck.y);
		EXPECT_GT(deck.x, water.y + 1);
		EXPECT_EQ(-1000, column(*ground, 0, 0).y);
		EXPECT_EQ(0, column(*ground, -15, 5).y);
		EXPECT_GT(column(*approach, -10, 0).y, column(*approach, -22, 0).y);
		const auto pool = column(*basin, 18, 7);
		ASSERT_LE(pool.x, pool.y);
		EXPECT_LE(pool.y, -1);
		EXPECT_EQ(-1000, column(*ground, 18, 7).y);
	}
}

TEST_F(OSMFormatTest, testRadiusClipsOverlappingGeometry) {
	const core::String json = R"({"elements":[
		{"type":"relation","id":1,"tags":{"type":"multipolygon","landuse":"forest","name":"Forest"},"members":[
		 {"type":"way","role":"outer","ref":11,"geometry":[{"lat":-2,"lon":-2},{"lat":-2,"lon":2},
		  {"lat":2,"lon":2},{"lat":2,"lon":-2},{"lat":-2,"lon":-2}]},
		 {"type":"way","role":"inner","ref":12,"geometry":[{"lat":-0.00015,"lon":-0.00015},
		  {"lat":-0.00015,"lon":0.00015},{"lat":0.00015,"lon":0.00015},{"lat":0.00015,"lon":-0.00015},
		  {"lat":-0.00015,"lon":-0.00015}]}]},
		{"type":"way","id":2,"tags":{"highway":"residential","name":"Road"},
		 "geometry":[{"lat":0,"lon":-1},{"lat":0,"lon":1}]},
		{"type":"way","id":3,"tags":{"building":"yes","name":"Edge building"},"geometry":[
		 {"lat":0.00078,"lon":0.00010},{"lat":0.00078,"lon":0.00024},{"lat":0.00120,"lon":0.00024},
		 {"lat":0.00120,"lon":0.00010},{"lat":0.00078,"lon":0.00010}]},
		{"type":"way","id":4,"tags":{"building":"yes","name":"Outside building"},"geometry":[
		 {"lat":0.00075,"lon":0.00075},{"lat":0.00075,"lon":0.00085},{"lat":0.00085,"lon":0.00085},
		 {"lat":0.00085,"lon":0.00075},{"lat":0.00075,"lon":0.00075}]},
		{"type":"node","id":5,"lat":0.0008,"lon":0.0008,"tags":{"natural":"tree","name":"Outside tree"}}
	]})";
	const gis::OSMSelection selection{0.0, 0.0, 0.1};
	const auto blocked = [](const scenegraph::SceneGraphNode &node, int x, int y, int z) {
		return voxel::isBlocked(node.volume()->voxel(math::Vec3i(x, y, z) -
			math::Vec3i(node.transform(0).worldTranslation())).getMaterial());
	};
	for (int mode : {0, 1}) {
		SCOPED_TRACE(mode);
		const util::ScopedVarChange voxelization(cfg::VoxformatVoxelizeMode, mode);
		scenegraph::SceneGraph graph;
		loadOSM(json, graph, 2.0f, &selection);
		const auto *ground = graph.findNodeByName("Ground");
		const auto *forest = graph.findNodeByName("Forest");
		const auto *road = graph.findNodeByName("Road");
		const auto *building = graph.findNodeByName("Edge building");
		ASSERT_NE(nullptr, ground);
		ASSERT_NE(nullptr, forest);
		ASSERT_NE(nullptr, road);
		ASSERT_NE(nullptr, building);
		EXPECT_EQ(101, ground->volume()->region().getWidthInVoxels());
		EXPECT_LE(forest->volume()->region().getDepthInVoxels(), 103);
		const int roadWidth = road->volume()->region().getWidthInVoxels();
		EXPECT_GE(roadWidth, 101);
		EXPECT_LE(roadWidth, 104);
		EXPECT_FALSE(blocked(*ground, 38, 0, 38));
		EXPECT_FALSE(blocked(*forest, 38, 2, 38));
		EXPECT_FALSE(blocked(*forest, 0, 2, 0));
		EXPECT_TRUE(blocked(*forest, 12, 2, 12));
		EXPECT_TRUE(blocked(*road, 48, 1, 0));
		EXPECT_GT(building->volume()->region().getUpperZ() + building->transform(0).worldTranslation().z, 60.0f);
		EXPECT_EQ(nullptr, graph.findNodeByName("Outside building"));
		EXPECT_EQ(nullptr, graph.findNodeByName("Outside tree"));
	}
	OSMFormat format;
	OSMFormat::Preview preview;
	ASSERT_TRUE(format.preview(json, selection, preview));
	EXPECT_FALSE(preview.triangles.empty());
	EXPECT_FALSE(format.preview(json, gis::OSMSelection{0.0, 0.0, 0.0}, preview));
	EXPECT_TRUE(preview.triangles.empty());
}

TEST_F(OSMFormatTest, testMergedTerrainAndRoadDetails) {
	const core::String json = R"({"elements":[
		{"type":"way","id":1,"tags":{"highway":"residential","name":"Main","width":"6","lanes":"2"},
		 "geometry":[{"lat":0,"lon":-0.0002},{"lat":0,"lon":0},{"lat":0,"lon":0.0002}]},
		{"type":"way","id":2,"tags":{"highway":"footway","surface":"gravel","name":"Path"},
		 "geometry":[{"lat":-0.0001,"lon":0.0001},{"lat":0.0001,"lon":0.0001}]},
		{"type":"way","id":3,"tags":{"highway":"residential","bridge":"yes","name":"Bridge"},
		 "geometry":[{"lat":-0.0001,"lon":-0.0001},{"lat":0.0001,"lon":-0.0001}]},
		{"type":"node","id":4,"lat":0,"lon":0,"tags":{"highway":"crossing","crossing:markings":"zebra"}},
		{"type":"node","id":5,"lat":0.000045,"lon":0,"tags":{"traffic_sign":"stop","name":"Stop"}},
		{"type":"node","id":6,"lat":-0.000045,"lon":0,"tags":{"natural":"tree","name":"Tree"}}
	]})";
	const gis::OSMSelection selection{0.0, 0.0, 0.025};
	for (int mode : {0, 1}) {
		SCOPED_TRACE(mode);
		const util::ScopedVarChange voxelization(cfg::VoxformatVoxelizeMode, mode);
		scenegraph::SceneGraph graph;
		loadOSM(json, graph, 0.1f, &selection, true);
		const auto *terrain = graph.findNodeByName("Terrain");
		ASSERT_NE(nullptr, terrain);
		ASSERT_NE(nullptr, terrain->volume());
		EXPECT_EQ(nullptr, graph.findNodeByName("Main"));
		EXPECT_EQ(nullptr, graph.findNodeByName("Path"));
		EXPECT_EQ(nullptr, graph.findNodeByName("Bridge"));
		const auto top = [&](const scenegraph::SceneGraphNode &node, int x, int z, int maxY) {
			for (int y = maxY; y >= node.volume()->region().getLowerY(); --y) {
				const voxel::Voxel voxel = node.volume()->voxel(x, y, z);
				if (voxel::isBlocked(voxel.getMaterial())) {
					return node.palette().color(voxel.getColor());
				}
			}
			return color::RGBA(0, 0, 0, 0);
		};
		const color::RGBA white(238, 236, 224, 255), asphalt(100, 100, 100, 255);
		EXPECT_EQ(white, top(*terrain, 0, 10, 3));
		EXPECT_EQ(asphalt, top(*terrain, 0, 15, 3));
		EXPECT_EQ(asphalt, top(*terrain, 111, 12, 3));
		EXPECT_EQ(asphalt, top(*terrain, -111, 12, 3));
		EXPECT_EQ(asphalt, top(*terrain, -111, 12, 42));
		EXPECT_TRUE(voxel::isBlocked(terrain->volume()->voxel(-111, 41, 12).getMaterial()));
		EXPECT_TRUE(voxel::isAir(terrain->volume()->voxel(-111, 20, 12).getMaterial()));
		bool dashed = false;
		for (int x = 25; x < 90; ++x) {
			dashed |= top(*terrain, x, 0, 3) == white;
		}
		EXPECT_TRUE(dashed);
		const auto *stop = graph.findNodeByName("Stop");
		ASSERT_NE(nullptr, stop);
		ASSERT_NE(nullptr, stop->volume());
		EXPECT_EQ(color::RGBA(190, 25, 30, 255), top(*stop, 0, 50, 26));
		const auto *tree = graph.findNodeByName("Tree");
		ASSERT_NE(nullptr, tree);
		ASSERT_NE(nullptr, tree->volume());
		EXPECT_EQ(70, tree->volume()->region().getHeightInVoxels());
	}
}

TEST_F(OSMFormatTest, testElevatedRailGeometry) {
	const core::String json = R"({"elements":[
		{"type":"way","id":1,"tags":{"railway":"subway","bridge":"yes","layer":"2","gauge":"1000"},
		 "geometry":[{"lat":0,"lon":-0.001},{"lat":0,"lon":0.001}]}
	]})";
	const gis::OSMSelection selection{0.0, 0.0, 0.008};
	for (int mode : {0, 1}) {
		SCOPED_TRACE(mode);
		const util::ScopedVarChange voxelization(cfg::VoxformatVoxelizeMode, mode);
		scenegraph::SceneGraph graph;
		loadOSM(json, graph, 0.1f, &selection, true);
		const auto *terrain = graph.findNodeByName("Terrain");
		ASSERT_NE(nullptr, terrain);
		const auto *volume = terrain->volume();
		ASSERT_NE(nullptr, volume);
		const int railTop = volume->region().getUpperY();
		EXPECT_TRUE(voxel::isBlocked(volume->voxel(0, railTop, -5).getMaterial()));
		EXPECT_TRUE(voxel::isBlocked(volume->voxel(0, railTop, 5).getMaterial()));
		EXPECT_TRUE(voxel::isAir(volume->voxel(0, railTop, 0).getMaterial()));
		EXPECT_TRUE(voxel::isAir(volume->voxel(0, 40, 0).getMaterial()));
		EXPECT_TRUE(voxel::isAir(volume->voxel(83, railTop, 5).getMaterial()));
		bool sleeper = false, gap = false;
		for (int x = -25; x < 25; ++x) {
			const auto voxel = volume->voxel(x, 83, 0);
			sleeper |= voxel::isBlocked(voxel.getMaterial());
			gap |= voxel::isAir(voxel.getMaterial());
		}
		EXPECT_TRUE(sleeper);
		EXPECT_TRUE(gap);
	}
}

TEST_F(OSMFormatTest, testCancelVoxelization) {
	class CancellingProgress : public core::SharedProgress {
	public:
		void setProgress(float value) override {
			core::SharedProgress::setProgress(value);
			if (value > 0.2f && value < 1.0f) {
				cancel();
			}
		}
	};
	const core::String json = R"({"elements":[{"type":"way","id":1,"tags":{"highway":"residential"},
		"geometry":[{"lat":0,"lon":-0.01},{"lat":0,"lon":0.01}]}]})";
	const auto archive = io::openMemoryArchive();
	io::FileDescription file;
	file.set("cancel.osm.json");
	ASSERT_TRUE(archive->add(file.name, (const uint8_t *)json.c_str(), json.size()));
	const gis::OSMSelection selection{0.0, 0.0, 0.1};
	for (int mode : {0, 1}) {
		SCOPED_TRACE(mode);
		const util::ScopedVarChange voxelization(cfg::VoxformatVoxelizeMode, mode);
		CancellingProgress progress;
		LoadContext ctx;
		ctx.progress = &progress;
		ctx.osmSelection = &selection;
		scenegraph::SceneGraph graph;
		EXPECT_FALSE(loadFormat(file, archive, graph, ctx));
		EXPECT_TRUE(progress.cancelled());
		EXPECT_TRUE(graph.root().children().empty());
	}
}

} // namespace voxelformat
