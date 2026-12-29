/**
 * @file
 */

#include "scenegraph/JsonExporter.h"
#include "app/tests/AbstractTest.h"
#include "core/ConfigVar.h"
#include "core/Var.h"
#include "voxel/SurfaceExtractor.h"
#include "io/BufferedReadWriteStream.h"
#include "scenegraph/SceneGraph.h"
#include "scenegraph/SceneGraphNodeParticleEmitter.h"
#include "voxel/RawVolume.h"
#include <gtest/gtest.h>

namespace scenegraph {

class JsonExporterTest : public app::AbstractTest {};

TEST_F(JsonExporterTest, testExportToBufferedStream) {
	SceneGraph sceneGraph;
	voxel::RawVolume v(voxel::Region(0, 1));
	SceneGraphNode node(SceneGraphNodeType::Model);
	node.setUnownedVolume(&v);
	node.setName("model1");
	sceneGraph.emplace(core::move(node), 0);

	io::BufferedReadWriteStream stream;
	const uint32_t flags = JSONEXPORTER_PALETTE | JSONEXPORTER_NODEDETAILS | JSONEXPORTER_CHILDREN;
	sceneGraphJson(sceneGraph, stream, flags);
	stream.seek(0);
	std::string json((const char *)stream.getBuffer(), (size_t)stream.size());
	EXPECT_FALSE(json.empty());
	EXPECT_NE(json.find("model1"), std::string::npos);
	EXPECT_NE(json.find("volume"), std::string::npos);
	EXPECT_NE(json.find("voxel_count"), std::string::npos);
}

class JsonExporterFlagsTest : public app::AbstractTest {
protected:
	SceneGraph _sceneGraph;
	voxel::RawVolume *_parentVolume = nullptr;
	voxel::RawVolume *_childVolume = nullptr;

	void SetUp() override {
		app::AbstractTest::SetUp();
		_parentVolume = new voxel::RawVolume(voxel::Region(0, 1));
		_childVolume = new voxel::RawVolume(voxel::Region(0, 1));

		SceneGraphNode parent(SceneGraphNodeType::Model);
		parent.setVolume(_parentVolume);
		parent.setName("parent");
		int parentId = _sceneGraph.emplace(core::move(parent), 0);

		SceneGraphNode child(SceneGraphNodeType::Model);
		child.setVolume(_childVolume);
		child.setName("child");
		_sceneGraph.emplace(core::move(child), parentId);
	}

	std::string exportJson(uint32_t flags) {
		io::BufferedReadWriteStream stream;
		sceneGraphJson(_sceneGraph, stream, flags);
		return std::string((const char *)stream.getBuffer(), (size_t)stream.size());
	}
};

TEST_F(JsonExporterFlagsTest, testMeshStatsDoNotAccumulateBetweenNodes) {
	core::registerVar(core::VarDef(cfg::VoxformatMergequads, "true", 0));
	core::registerVar(core::VarDef(cfg::VoxformatReusevertices, "true", 0));
	core::registerVar(core::VarDef(cfg::VoxformatAmbientocclusion, "false", 0));
	core::registerVar(core::VarDef(cfg::VoxformatMeshMode, (int)voxel::SurfaceExtractionType::Binary, "", ""));
	_parentVolume->setVoxel(0, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 1));
	_childVolume->setVoxel(1, 1, 1, voxel::createVoxel(voxel::VoxelType::Transparent, 2));
	io::BufferedReadWriteStream stream;
	const uint32_t flags = JSONEXPORTER_CHILDREN | JSONEXPORTER_NODEDETAILS | JSONEXPORTER_MESHDETAILS;
	const NodeStats stats = sceneGraphNodeJson(_sceneGraph, _sceneGraph.root().id(), stream, flags);
	EXPECT_EQ(2, stats.voxels);
	EXPECT_EQ(48, stats.vertices);
	EXPECT_EQ(72, stats.indices);
}

TEST_F(JsonExporterFlagsTest, testSkipNodedetails) {
	uint32_t flags = JSONEXPORTER_NODEDETAILS | JSONEXPORTER_CHILDREN;
	std::string withFlag = exportJson(flags);
	std::string withoutFlag = exportJson(flags & ~JSONEXPORTER_NODEDETAILS);
	EXPECT_NE(withFlag.find("\"volume\""), std::string::npos);
	EXPECT_EQ(withoutFlag.find("\"volume\""), std::string::npos);
}

TEST_F(JsonExporterFlagsTest, testSkipChildren) {
	uint32_t flags = JSONEXPORTER_NODEDETAILS | JSONEXPORTER_CHILDREN;
	std::string withFlag = exportJson(flags);
	std::string withoutFlag = exportJson(flags & ~JSONEXPORTER_CHILDREN);
	EXPECT_NE(withFlag.find("\"children\""), std::string::npos);
	EXPECT_EQ(withoutFlag.find("\"children\""), std::string::npos);
}

TEST_F(JsonExporterFlagsTest, testChildrenWithSkipNodedetails) {
	// This tests the bug fix: children should appear even when nodedetails is skipped
	std::string json = exportJson(JSONEXPORTER_CHILDREN);
	EXPECT_NE(json.find("\"children\""), std::string::npos);
	EXPECT_NE(json.find("child"), std::string::npos);
}

TEST_F(JsonExporterFlagsTest, testAnimationsFlag) {
	uint32_t withAnims = JSONEXPORTER_NODEDETAILS | JSONEXPORTER_CHILDREN | JSONEXPORTER_ANIMATIONS;
	uint32_t withoutAnims = JSONEXPORTER_NODEDETAILS | JSONEXPORTER_CHILDREN;
	std::string withFlag = exportJson(withAnims);
	std::string withoutFlag = exportJson(withoutAnims);
	EXPECT_NE(withFlag.find("\"animations\""), std::string::npos);
	EXPECT_NE(withFlag.find("\"keyframes\""), std::string::npos);
	EXPECT_EQ(withoutFlag.find("\"animations\""), std::string::npos);
	EXPECT_NE(withoutFlag.find("\"volume\""), std::string::npos);
}

TEST_F(JsonExporterFlagsTest, testPaletteOnlyOmitsStats) {
	const uint32_t flags = JSONEXPORTER_PALETTE | JSONEXPORTER_CHILDREN;
	std::string json = exportJson(flags);
	EXPECT_EQ(json.find("\"stats\""), std::string::npos);
	EXPECT_EQ(json.find("voxel_count"), std::string::npos);
}

TEST_F(JsonExporterFlagsTest, testPaletteWithChildren) {
	const uint32_t flags = JSONEXPORTER_PALETTE | JSONEXPORTER_CHILDREN;
	std::string json = exportJson(flags);
	EXPECT_NE(json.find("\"children\""), std::string::npos);
	EXPECT_NE(json.find("child"), std::string::npos);
	EXPECT_EQ(json.find("\"volume\""), std::string::npos);
}

TEST_F(JsonExporterTest, testExportParticleEmitterNode) {
	SceneGraph sceneGraph;
	SceneGraphNodeParticleEmitter emitter;
	emitter.setName("emitter1");
	emitter.setCount(17.0f);
	emitter.setLife(1.5f);
	emitter.setSeed(9);
	emitter.setAutoEmit(true);
	emitter.setRate(4.0f);
	sceneGraph.emplace(core::move(emitter), 0);

	io::BufferedReadWriteStream stream;
	sceneGraphJson(sceneGraph, stream, JSONEXPORTER_NODEDETAILS | JSONEXPORTER_CHILDREN);
	const core::String json((const char *)stream.getBuffer(), (size_t)stream.size());
	EXPECT_TRUE(json.contains("\"particle\":{")) << json.c_str();
	EXPECT_TRUE(json.contains("\"seed\":9")) << json.c_str();
	EXPECT_TRUE(json.contains("\"auto\":true")) << json.c_str();
	EXPECT_TRUE(json.contains("\"count\":17.0")) << json.c_str();
}

} // namespace scenegraph
