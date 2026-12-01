/**
 * @file
 */

#include "AbstractFormatTest.h"
#include "core/ConfigVar.h"
#include "core/IProgress.h"
#include "core/ScopedPtr.h"
#include "core/collection/DynamicArray.h"
#include "core/collection/StringSet.h"
#include "io/BufferedReadWriteStream.h"
#include "io/MemoryArchive.h"
#include "io/ZipArchive.h"
#include "math/QuatOps.h"
#include "palette/Palette.h"
#include "scenegraph/SceneGraph.h"
#include "scenegraph/SceneGraphNode.h"
#include "util/VarUtil.h"
#include "voxel/Mesh.h"
#include "voxel/RawVolume.h"
#include "voxel/Voxel.h"
#include "voxelformat/private/mesh/ThreeMFFormat.h"
#include "voxelformat/private/qubicle/QBFormat.h"
#include "voxelformat/tests/TestHelper.h"
#include "voxelutil/VolumeVisitor.h"

namespace voxelformat {

class ThreeMFFormatTest : public AbstractFormatTest {};

static int channelDelta(uint8_t a, uint8_t b) {
	const int d = (int)a - (int)b;
	return d < 0 ? -d : d;
}

TEST_F(ThreeMFFormatTest, testLoadSaveRGB) {
	util::ScopedVarChange splitByColor(cfg::Voxformat3MFSplitByColor, "false");
	QBFormat src;
	ThreeMFFormat target;
	// palette indices are rebuilt from triangle colors
	const voxel::ValidateFlags flags =
		(voxel::ValidateFlags::All | voxel::ValidateFlags::IgnoreHollow) & ~(voxel::ValidateFlags::Palette);
	testLoadSaveAndLoadSceneGraph("rgb.qb", src, "rgb.3mf", target, flags, 0.014f);
}

TEST_F(ThreeMFFormatTest, testPivotIsBakedOnce) {
	util::ScopedVarChange volumetric(cfg::Voxformat3MFVolumetric, "false");
	palette::Palette palette;
	palette.magicaVoxel();
	voxel::RawVolume original(voxel::Region(0, 0));
	ASSERT_TRUE(original.setVoxel(0, 0, 0, voxel::createVoxel(palette, 1)));

	scenegraph::SceneGraph sceneGraph;
	{
		scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
		node.setName("shifted");
		node.setPalette(palette);
		node.setUnownedVolume(&original);
		node.setPivot(math::Vec3f(0.5f));
		node.transform(0).setLocalTranslation(math::Vec3f(5.0f, 0.0f, 0.0f));
		ASSERT_NE(InvalidNodeId, sceneGraph.emplace(core::move(node)));
	}
	ThreeMFFormat format;
	const io::ArchivePtr archive = helper_archive();
	ASSERT_TRUE(format.save(sceneGraph, "shifted.3mf", archive, testSaveCtx));

	core::ScopedPtr<io::SeekableReadStream> file(archive->readStream("shifted.3mf"));
	ASSERT_TRUE(file);
	const io::ArchivePtr zip = io::openZipArchive(file);
	ASSERT_TRUE(zip);
	core::ScopedPtr<io::SeekableReadStream> model(zip->readStream("3D/3dmodel.model"));
	ASSERT_TRUE(model);
	core::String xml;
	ASSERT_TRUE(model->readString((int)model->size(), xml, false));
	const char *item = strstr(xml.c_str(), "<item ");
	ASSERT_NE(nullptr, item) << xml.c_str();
	const char *itemEnd = strchr(item, '>');
	ASSERT_NE(nullptr, itemEnd);
	const core::String itemTag(item, (size_t)(itemEnd - item));
	EXPECT_EQ(nullptr, strstr(itemTag.c_str(), "transform=")) << itemTag.c_str();

	float minX = 1.0e10f;
	float maxX = -1.0e10f;
	for (const char *cursor = xml.c_str(); (cursor = strstr(cursor, "<vertex x=\"")) != nullptr; cursor += 11) {
		float x = 0.0f;
		ASSERT_EQ(1, sscanf(cursor, "<vertex x=\"%f\"", &x));
		minX = core_min(minX, x);
		maxX = core_max(maxX, x);
	}
	// translation 5, pivot 0.5 on a 1 voxel cube: vertices sit around 4.5, not at 0 and not at 10
	EXPECT_GT(minX, 3.0f) << xml.c_str();
	EXPECT_LT(maxX, 7.0f) << xml.c_str();
}

TEST_F(ThreeMFFormatTest, testMeshRoundtrip) {
	util::ScopedVarChange volumetric(cfg::Voxformat3MFVolumetric, "false");
	util::ScopedVarChange fill(cfg::VoxformatFillHollow, "false");
	palette::Palette palette;
	palette.magicaVoxel();
	const color::RGBA expected = palette.color(1);
	voxel::RawVolume original(voxel::Region(0, 0));
	ASSERT_TRUE(original.setVoxel(0, 0, 0, voxel::createVoxel(palette, 1)));

	scenegraph::SceneGraph sceneGraph;
	{
		scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
		node.setName("cube");
		node.setPalette(palette);
		node.setUnownedVolume(&original);
		ASSERT_NE(InvalidNodeId, sceneGraph.emplace(core::move(node)));
	}
	ThreeMFFormat format;
	const io::ArchivePtr archive = helper_archive();
	ASSERT_TRUE(format.save(sceneGraph, "cube.3mf", archive, testSaveCtx));

	scenegraph::SceneGraph loaded;
	ASSERT_TRUE(format.load("cube.3mf", archive, loaded, testLoadCtx));
	const scenegraph::SceneGraphNode *node = loaded.firstModelNode();
	ASSERT_NE(nullptr, node);
	ASSERT_NE(nullptr, node->volume());
	int found = 0;
	color::RGBA got(0, 0, 0, 0);
	voxelutil::visitVolume(*node->volume(), [&](int, int, int, const voxel::Voxel &voxel) {
		got = node->palette().color(voxel.getColor());
		++found;
	});
	EXPECT_EQ(1, found);
	EXPECT_EQ(expected, got);
}

TEST_F(ThreeMFFormatTest, testVolumetricKeepsInterior) {
	util::ScopedVarChange volumetric(cfg::Voxformat3MFVolumetric, "true");
	util::ScopedVarChange fill(cfg::VoxformatFillHollow, "true");
	palette::Palette palette;
	palette.magicaVoxel();
	const color::RGBA shell = palette.color(1);
	voxel::RawVolume original(voxel::Region(0, 2));
	for (int z = 0; z < 3; ++z) {
		for (int y = 0; y < 3; ++y) {
			for (int x = 0; x < 3; ++x) {
				if (x == 0 || x == 2 || y == 0 || y == 2 || z == 0 || z == 2) {
					ASSERT_TRUE(original.setVoxel(x, y, z, voxel::createVoxel(palette, 1)));
				}
			}
		}
	}

	scenegraph::SceneGraph sceneGraph;
	{
		scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
		node.setName("shell");
		node.setPalette(palette);
		node.setUnownedVolume(&original);
		ASSERT_NE(InvalidNodeId, sceneGraph.emplace(core::move(node)));
	}
	ThreeMFFormat format;
	const io::ArchivePtr archive = helper_archive();
	ASSERT_TRUE(format.save(sceneGraph, "shell.3mf", archive, testSaveCtx));

	scenegraph::SceneGraph loaded;
	ASSERT_TRUE(format.load("shell.3mf", archive, loaded, testLoadCtx));
	const scenegraph::SceneGraphNode *node = loaded.firstModelNode();
	ASSERT_NE(nullptr, node);
	const voxel::RawVolume *volume = node->volume();
	ASSERT_NE(nullptr, volume);
	EXPECT_EQ(26, voxelutil::countVoxels(*volume));
	EXPECT_TRUE(voxel::isAir(volume->voxel(1, 1, 1).getMaterial()));
	const color::RGBA got = node->palette().color(volume->voxel(0, 0, 0).getColor());
	EXPECT_LE(channelDelta(got.r, shell.r), 3);
	EXPECT_LE(channelDelta(got.g, shell.g), 3);
	EXPECT_LE(channelDelta(got.b, shell.b), 3);
}

TEST_F(ThreeMFFormatTest, testImportUnitCube) {
	util::ScopedVarChange fill(cfg::VoxformatFillHollow, "false");
	const char *model =
		"<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
		"<model unit=\"millimeter\" xml:lang=\"en-US\" xmlns=\"http://schemas.microsoft.com/3dmanufacturing/core/2015/02\">\n"
		"<resources><object id=\"1\" type=\"model\" name=\"unit\"><mesh><vertices>\n"
		"<vertex x=\"0\" y=\"0\" z=\"0\"/><vertex x=\"1\" y=\"0\" z=\"0\"/><vertex x=\"1\" y=\"1\" z=\"0\"/><vertex x=\"0\" y=\"1\" z=\"0\"/>\n"
		"<vertex x=\"0\" y=\"0\" z=\"1\"/><vertex x=\"1\" y=\"0\" z=\"1\"/><vertex x=\"1\" y=\"1\" z=\"1\"/><vertex x=\"0\" y=\"1\" z=\"1\"/>\n"
		"</vertices><triangles>\n"
		"<triangle v1=\"0\" v2=\"2\" v3=\"1\"/><triangle v1=\"0\" v2=\"3\" v3=\"2\"/>\n"
		"<triangle v1=\"4\" v2=\"5\" v3=\"6\"/><triangle v1=\"4\" v2=\"6\" v3=\"7\"/>\n"
		"<triangle v1=\"0\" v2=\"1\" v3=\"5\"/><triangle v1=\"0\" v2=\"5\" v3=\"4\"/>\n"
		"<triangle v1=\"3\" v2=\"7\" v3=\"6\"/><triangle v1=\"3\" v2=\"6\" v3=\"2\"/>\n"
		"<triangle v1=\"0\" v2=\"4\" v3=\"7\"/><triangle v1=\"0\" v2=\"7\" v3=\"3\"/>\n"
		"<triangle v1=\"1\" v2=\"2\" v3=\"6\"/><triangle v1=\"1\" v2=\"6\" v3=\"5\"/>\n"
		"</triangles></mesh></object></resources><build><item objectid=\"1\"/></build></model>\n";
	const char *rels =
		"<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
		"<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">\n"
		"<Relationship Target=\"/3D/3dmodel.model\" Id=\"rel-1\" Type=\"http://schemas.microsoft.com/3dmanufacturing/2013/01/3dmodel\"/>\n"
		"</Relationships>\n";
	const char *types =
		"<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
		"<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">\n"
		"<Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>\n"
		"<Default Extension=\"model\" ContentType=\"application/vnd.ms-package.3dmanufacturing-3dmodel+xml\"/>\n"
		"</Types>\n";

	io::BufferedReadWriteStream blob;
	{
		io::ZipArchive zip;
		ASSERT_TRUE(zip.init(&blob));
		{
			core::ScopedPtr<io::SeekableWriteStream> stream(zip.writeStream("[Content_Types].xml"));
			ASSERT_TRUE(stream && stream->writeString(types, false));
		}
		{
			core::ScopedPtr<io::SeekableWriteStream> stream(zip.writeStream("_rels/.rels"));
			ASSERT_TRUE(stream && stream->writeString(rels, false));
		}
		{
			core::ScopedPtr<io::SeekableWriteStream> stream(zip.writeStream("3D/3dmodel.model"));
			ASSERT_TRUE(stream && stream->writeString(model, false));
		}
		zip.shutdown();
	}
	const io::MemoryArchivePtr archive = io::openMemoryArchive();
	ASSERT_TRUE(archive->add("unit.3mf", blob.getBuffer(), (size_t)blob.size()));
	ThreeMFFormat format;
	scenegraph::SceneGraph graph;
	ASSERT_TRUE(format.load("unit.3mf", archive, graph, testLoadCtx));
	const scenegraph::SceneGraphNode *node = graph.firstModelNode();
	ASSERT_NE(nullptr, node);
	ASSERT_NE(nullptr, node->volume());
	const int count = voxelutil::countVoxels(*node->volume());
	EXPECT_GE(count, 1);
	const math::Vec3i dim = node->region().getDimensionsInVoxels();
	EXPECT_LE(dim.x, 3);
	EXPECT_LE(dim.y, 3);
	EXPECT_LE(dim.z, 3);
}

struct ThreeMFZipEntry {
	const char *path;
	const char *content;
};

static io::MemoryArchivePtr make3MFPackageEntries(const char *filename, const ThreeMFZipEntry *entries, size_t count) {
	const char *rels =
		"<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
		"<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">\n"
		"<Relationship Target=\"/3D/3dmodel.model\" Id=\"rel-1\" Type=\"http://schemas.microsoft.com/3dmanufacturing/2013/01/3dmodel\"/>\n"
		"</Relationships>\n";
	const char *types =
		"<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
		"<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">\n"
		"<Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>\n"
		"<Default Extension=\"model\" ContentType=\"application/vnd.ms-package.3dmanufacturing-3dmodel+xml\"/>\n"
		"</Types>\n";

	io::BufferedReadWriteStream blob;
	{
		io::ZipArchive zip;
		if (!zip.init(&blob)) {
			return {};
		}
		auto writeEntry = [&zip](const char *path, const char *content) {
			core::ScopedPtr<io::SeekableWriteStream> stream(zip.writeStream(path));
			return stream && stream->writeString(content, false);
		};
		if (!writeEntry("[Content_Types].xml", types) || !writeEntry("_rels/.rels", rels)) {
			return {};
		}
		for (size_t i = 0; i < count; ++i) {
			if (!writeEntry(entries[i].path, entries[i].content)) {
				return {};
			}
		}
		zip.shutdown();
	}
	const io::MemoryArchivePtr archive = io::openMemoryArchive();
	if (!archive->add(filename, blob.getBuffer(), (size_t)blob.size())) {
		return {};
	}
	return archive;
}

static io::MemoryArchivePtr make3MFPackage(const char *filename, const char *modelXml) {
	const ThreeMFZipEntry entry{"3D/3dmodel.model", modelXml};
	return make3MFPackageEntries(filename, &entry, 1);
}

TEST_F(ThreeMFFormatTest, testImportTransformMatrixAndComponent) {
	util::ScopedVarChange fill(cfg::VoxformatFillHollow, "false");
	// Object 1 is [0,1]^3 in 3MF coords.
	// Object 2 transforms Object 1 by +90 deg around Z and translates +10 in X:
	//   [x y z 1] * [0 1 0; -1 0 0; 0 0 1; 10 0 0] = [-y + 10, x, z], giving [9,10] x [0,1] x [0,1].
	// Build item translates by (0, 5, 0) in 3MF coords -> [9,10] x [5,6] x [0,1].
	// In Vengi coords (x, z, -y): [9,10] x [0,1] x [-6,-5].
	const char *model =
		"<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
		"<model unit=\"millimeter\" xml:lang=\"en-US\" xmlns=\"http://schemas.microsoft.com/3dmanufacturing/core/2015/02\">\n"
		"<resources>"
		"<object id=\"1\" type=\"model\" name=\"box\"><mesh><vertices>\n"
		"<vertex x=\"0\" y=\"0\" z=\"0\"/><vertex x=\"1\" y=\"0\" z=\"0\"/><vertex x=\"1\" y=\"1\" z=\"0\"/><vertex x=\"0\" y=\"1\" z=\"0\"/>\n"
		"<vertex x=\"0\" y=\"0\" z=\"1\"/><vertex x=\"1\" y=\"0\" z=\"1\"/><vertex x=\"1\" y=\"1\" z=\"1\"/><vertex x=\"0\" y=\"1\" z=\"1\"/>\n"
		"</vertices><triangles>\n"
		"<triangle v1=\"0\" v2=\"2\" v3=\"1\"/><triangle v1=\"0\" v2=\"3\" v3=\"2\"/>\n"
		"<triangle v1=\"4\" v2=\"5\" v3=\"6\"/><triangle v1=\"4\" v2=\"6\" v3=\"7\"/>\n"
		"<triangle v1=\"0\" v2=\"1\" v3=\"5\"/><triangle v1=\"0\" v2=\"5\" v3=\"4\"/>\n"
		"<triangle v1=\"3\" v2=\"7\" v3=\"6\"/><triangle v1=\"3\" v2=\"6\" v3=\"2\"/>\n"
		"<triangle v1=\"0\" v2=\"4\" v3=\"7\"/><triangle v1=\"0\" v2=\"7\" v3=\"3\"/>\n"
		"<triangle v1=\"1\" v2=\"2\" v3=\"6\"/><triangle v1=\"1\" v2=\"6\" v3=\"5\"/>\n"
		"</triangles></mesh></object>"
		"<object id=\"2\" type=\"model\" name=\"comp\"><components>\n"
		"<component objectid=\"1\" transform=\"0 1 0 -1 0 0 0 0 1 10 0 0\"/>\n"
		"</components></object>"
		"</resources><build><item objectid=\"2\" transform=\"1 0 0 0 1 0 0 0 1 0 5 0\"/></build></model>\n";

	const io::MemoryArchivePtr archive = make3MFPackage("comp.3mf", model);
	ASSERT_TRUE(archive);
	ThreeMFFormat format;
	scenegraph::SceneGraph graph;
	ASSERT_TRUE(format.load("comp.3mf", archive, graph, testLoadCtx));
	graph.updateTransforms();

	math::Vec3f mins(0.0f), maxs(0.0f);
	ASSERT_TRUE(voxel::occupiedWorldAABB(graph, mins, maxs));
	EXPECT_GE(mins.x, 8.5f);
	EXPECT_LE(maxs.x, 10.5f);
	EXPECT_GE(mins.y, -0.5f);
	EXPECT_LE(maxs.y, 1.5f);
	EXPECT_GE(mins.z, -6.5f);
	EXPECT_LE(maxs.z, -4.5f);
}

TEST_F(ThreeMFFormatTest, testNonZeroLowerCornerAndParentTransform) {
	util::ScopedVarChange volumetric(cfg::Voxformat3MFVolumetric, "false");
	util::ScopedVarChange fill(cfg::VoxformatFillHollow, "false");
	palette::Palette palette;
	palette.magicaVoxel();

	// 2x2x2 region with non-zero lower corner (2, 4, 6) and integer pivot offset (1, 1, 1).
	voxel::RawVolume original(voxel::Region(2, 4, 6, 3, 5, 7));
	ASSERT_TRUE(original.setVoxel(2, 4, 6, voxel::createVoxel(palette, 1)));
	ASSERT_TRUE(original.setVoxel(3, 5, 7, voxel::createVoxel(palette, 2)));

	scenegraph::SceneGraph sceneGraph;
	int groupId = InvalidNodeId;
	{
		scenegraph::SceneGraphNode group(scenegraph::SceneGraphNodeType::Group);
		group.setName("parent");
		group.transform(0).setLocalTranslation(math::Vec3f(10.0f, 0.0f, 0.0f));
		group.transform(0).setLocalOrientation(math::angleAxis(math::radians(90.0f), math::Vec3f(0.0f, 1.0f, 0.0f)));
		groupId = sceneGraph.emplace(core::move(group));
		ASSERT_NE(InvalidNodeId, groupId);
	}
	{
		scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
		node.setName("child");
		node.setPalette(palette);
		node.setUnownedVolume(&original);
		node.setPivot(math::Vec3f(0.5f));
		node.transform(0).setLocalTranslation(math::Vec3f(0.0f, 5.0f, 0.0f));
		ASSERT_NE(InvalidNodeId, sceneGraph.emplace(core::move(node), groupId));
	}
	sceneGraph.updateTransforms();

	ThreeMFFormat format;
	const io::ArchivePtr archive = helper_archive();
	ASSERT_TRUE(format.save(sceneGraph, "hierarchy.3mf", archive, testSaveCtx));

	{
		core::ScopedPtr<io::SeekableReadStream> file(archive->readStream("hierarchy.3mf"));
		ASSERT_TRUE(file);
		const io::ArchivePtr zip = io::openZipArchive(file);
		ASSERT_TRUE(zip);
		core::ScopedPtr<io::SeekableReadStream> model(zip->readStream("3D/3dmodel.model"));
		ASSERT_TRUE(model);
		core::String xml;
		ASSERT_TRUE(model->readString((int)model->size(), xml, false));

		math::Vec3f vMin(1.0e10f), vMax(-1.0e10f);
		for (const char *cursor = xml.c_str(); (cursor = strstr(cursor, "<vertex ")) != nullptr; cursor += 8) {
			float x = 0.0f, y = 0.0f, z = 0.0f;
			ASSERT_EQ(3, sscanf(cursor, "<vertex x=\"%f\" y=\"%f\" z=\"%f\"", &x, &y, &z));
			vMin = math::min(vMin, math::Vec3f(x, y, z));
			vMax = math::max(vMax, math::Vec3f(x, y, z));
		}
		// Voxel cubes [2,4]x[4,6]x[6,8] - pivot(1,1,1) + child(0,5,0) = [1,3]x[8,10]x[5,7]
		// Rotated +90 deg Y -> [5,7]x[8,10]x[-3,-1], + parent(10,0,0) -> Vengi [15,17]x[8,10]x[-3,-1]
		// Converted to 3MF (x, -z, y) -> [15,17]x[1,3]x[8,10]
		EXPECT_NEAR(15.0f, vMin.x, 0.01f);
		EXPECT_NEAR(1.0f, vMin.y, 0.01f);
		EXPECT_NEAR(8.0f, vMin.z, 0.01f);
		EXPECT_NEAR(17.0f, vMax.x, 0.01f);
		EXPECT_NEAR(3.0f, vMax.y, 0.01f);
		EXPECT_NEAR(10.0f, vMax.z, 0.01f);
	}

	scenegraph::SceneGraph loaded;
	ASSERT_TRUE(format.load("hierarchy.3mf", archive, loaded, testLoadCtx));
	loaded.updateTransforms();
	math::Vec3f mins(0.0f), maxs(0.0f);
	ASSERT_TRUE(voxel::occupiedWorldAABB(loaded, mins, maxs));
	EXPECT_GE(mins.x, 14.5f);
	EXPECT_LE(maxs.x, 17.5f);
	EXPECT_GE(mins.y, 7.5f);
	EXPECT_LE(maxs.y, 10.5f);
	EXPECT_GE(mins.z, -3.5f);
	EXPECT_LE(maxs.z, -0.5f);

	// Also verify aquarium-style side wall: non-zero region mins (1, 1, 21), pivot 0.5, local translation (15, 9, 0.5)
	voxel::RawVolume wall(voxel::Region(1, 1, 21, 30, 18, 21));
	ASSERT_TRUE(wall.setVoxel(1, 1, 21, voxel::createVoxel(palette, 1)));
	ASSERT_TRUE(wall.setVoxel(30, 18, 21, voxel::createVoxel(palette, 1)));
	scenegraph::SceneGraph wallGraph;
	{
		scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
		node.setName("side3");
		node.setPalette(palette);
		node.setUnownedVolume(&wall);
		node.setPivot(math::Vec3f(0.5f));
		node.transform(0).setLocalTranslation(math::Vec3f(15.0f, 9.0f, 0.5f));
		ASSERT_NE(InvalidNodeId, wallGraph.emplace(core::move(node)));
	}
	wallGraph.updateTransforms();
	ASSERT_TRUE(format.save(wallGraph, "wall.3mf", archive, testSaveCtx));
	{
		core::ScopedPtr<io::SeekableReadStream> file(archive->readStream("wall.3mf"));
		ASSERT_TRUE(file);
		const io::ArchivePtr zip = io::openZipArchive(file);
		ASSERT_TRUE(zip);
		core::ScopedPtr<io::SeekableReadStream> model(zip->readStream("3D/3dmodel.model"));
		ASSERT_TRUE(model);
		core::String xml;
		ASSERT_TRUE(model->readString((int)model->size(), xml, false));
		math::Vec3f vMin(1.0e10f), vMax(-1.0e10f);
		for (const char *cursor = xml.c_str(); (cursor = strstr(cursor, "<vertex ")) != nullptr; cursor += 8) {
			float x = 0.0f, y = 0.0f, z = 0.0f;
			ASSERT_EQ(3, sscanf(cursor, "<vertex x=\"%f\" y=\"%f\" z=\"%f\"", &x, &y, &z));
			vMin = math::min(vMin, math::Vec3f(x, y, z));
			vMax = math::max(vMax, math::Vec3f(x, y, z));
		}
		// Vengi world [1..31, 1..19, 21..22] -> 3MF [1..31, -22..-21, 1..19]
		EXPECT_NEAR(1.0f, vMin.x, 0.01f);
		EXPECT_NEAR(-22.0f, vMin.y, 0.01f);
		EXPECT_NEAR(1.0f, vMin.z, 0.01f);
		EXPECT_NEAR(31.0f, vMax.x, 0.01f);
		EXPECT_NEAR(-21.0f, vMax.y, 0.01f);
		EXPECT_NEAR(19.0f, vMax.z, 0.01f);
	}
}

TEST_F(ThreeMFFormatTest, testVolumetricTransformRoundtrip) {
	util::ScopedVarChange volumetric(cfg::Voxformat3MFVolumetric, "true");
	util::ScopedVarChange fill(cfg::VoxformatFillHollow, "false");
	palette::Palette palette;
	palette.magicaVoxel();

	voxel::RawVolume original(voxel::Region(2, 4, 6, 3, 5, 7));
	ASSERT_TRUE(original.setVoxel(2, 4, 6, voxel::createVoxel(palette, 1)));
	ASSERT_TRUE(original.setVoxel(3, 5, 7, voxel::createVoxel(palette, 2)));

	scenegraph::SceneGraph sceneGraph;
	int groupId = InvalidNodeId;
	{
		scenegraph::SceneGraphNode group(scenegraph::SceneGraphNodeType::Group);
		group.setName("parent");
		group.transform(0).setLocalTranslation(math::Vec3f(10.0f, 0.0f, 0.0f));
		group.transform(0).setLocalOrientation(math::angleAxis(math::radians(90.0f), math::Vec3f(0.0f, 1.0f, 0.0f)));
		groupId = sceneGraph.emplace(core::move(group));
		ASSERT_NE(InvalidNodeId, groupId);
	}
	{
		scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
		node.setName("child");
		node.setPalette(palette);
		node.setUnownedVolume(&original);
		node.setPivot(math::Vec3f(0.5f));
		node.transform(0).setLocalTranslation(math::Vec3f(0.0f, 5.0f, 0.0f));
		ASSERT_NE(InvalidNodeId, sceneGraph.emplace(core::move(node), groupId));
	}
	sceneGraph.updateTransforms();

	ThreeMFFormat format;
	const io::ArchivePtr archive = helper_archive();
	ASSERT_TRUE(format.save(sceneGraph, "vol_hierarchy.3mf", archive, testSaveCtx));

	scenegraph::SceneGraph loaded;
	ASSERT_TRUE(format.load("vol_hierarchy.3mf", archive, loaded, testLoadCtx));
	loaded.updateTransforms();
	voxel::occupiedWorldComparator(sceneGraph, loaded, false);
}

TEST_F(ThreeMFFormatTest, testOmitTransparent) {
	util::ScopedVarChange fill(cfg::VoxformatFillHollow, "false");
	palette::Palette palette;
	palette.setSize(4);
	palette.setColor(0, color::RGBA(0, 0, 0, 0));
	palette.setColor(1, color::RGBA(255, 0, 0, 255));
	palette.setColor(2, color::RGBA(0, 255, 0, 128));
	palette.setColor(3, color::RGBA(0, 0, 255, 100));

	voxel::RawVolume mixedVol(voxel::Region(0, 0, 0, 1, 0, 0));
	ASSERT_TRUE(mixedVol.setVoxel(0, 0, 0, voxel::createVoxel(palette, 1)));
	ASSERT_TRUE(mixedVol.setVoxel(1, 0, 0, voxel::createVoxel(palette, 2)));

	voxel::RawVolume glassVol(voxel::Region(0, 0, 0, 0, 0, 0));
	ASSERT_TRUE(glassVol.setVoxel(0, 0, 0, voxel::createVoxel(palette, 3)));

	scenegraph::SceneGraph sceneGraph;
	{
		scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
		node.setName("mixed");
		node.setPalette(palette);
		node.setUnownedVolume(&mixedVol);
		ASSERT_NE(InvalidNodeId, sceneGraph.emplace(core::move(node)));
	}
	{
		scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
		node.setName("glass");
		node.setPalette(palette);
		node.setUnownedVolume(&glassVol);
		node.transform(0).setLocalTranslation(math::Vec3f(4.0f, 0.0f, 0.0f));
		ASSERT_NE(InvalidNodeId, sceneGraph.emplace(core::move(node)));
	}
	sceneGraph.updateTransforms();

	ThreeMFFormat format;
	const io::ArchivePtr archive = helper_archive();

	for (const char *volStr : {"false", "true"}) {
		SCOPED_TRACE(volStr);
		util::ScopedVarChange volumetric(cfg::Voxformat3MFVolumetric, volStr);
		{
			util::ScopedVarChange omit(cfg::Voxformat3MFOmitTransparent, "false");
			ASSERT_TRUE(format.save(sceneGraph, "keep_trans.3mf", archive, testSaveCtx));
			scenegraph::SceneGraph loaded;
			ASSERT_TRUE(format.load("keep_trans.3mf", archive, loaded, testLoadCtx));
			const size_t expectedModels = !strcmp(volStr, "true") ? 2u : 3u;
			EXPECT_EQ(expectedModels, loaded.size(scenegraph::SceneGraphNodeType::Model));
			int totalVoxels = 0;
			for (auto iter = loaded.beginModel(); iter != loaded.end(); ++iter) {
				totalVoxels += voxelutil::countVoxels(*(*iter).volume());
			}
			EXPECT_EQ(3, totalVoxels);
		}
		{
			util::ScopedVarChange omit(cfg::Voxformat3MFOmitTransparent, "true");
			ASSERT_TRUE(format.save(sceneGraph, "omit_trans.3mf", archive, testSaveCtx));

			{
				core::ScopedPtr<io::SeekableReadStream> file(archive->readStream("omit_trans.3mf"));
				ASSERT_TRUE(file);
				const io::ArchivePtr zip = io::openZipArchive(file);
				ASSERT_TRUE(zip);
				core::ScopedPtr<io::SeekableReadStream> model(zip->readStream("3D/3dmodel.model"));
				ASSERT_TRUE(model);
				core::String xml;
				ASSERT_TRUE(model->readString((int)model->size(), xml, false));
				EXPECT_EQ(nullptr, strstr(xml.c_str(), "name=\"glass\"")) << xml.c_str();
				EXPECT_EQ(nullptr, strstr(xml.c_str(), "#00ff00")) << xml.c_str();
				EXPECT_EQ(nullptr, strstr(xml.c_str(), "#0000ff")) << xml.c_str();
			}

			scenegraph::SceneGraph loaded;
			ASSERT_TRUE(format.load("omit_trans.3mf", archive, loaded, testLoadCtx));
			EXPECT_EQ(1u, loaded.size(scenegraph::SceneGraphNodeType::Model));
			const scenegraph::SceneGraphNode *node = loaded.firstModelNode();
			ASSERT_NE(nullptr, node);
			EXPECT_EQ("mixed", node->name());
			EXPECT_EQ(1, voxelutil::countVoxels(*node->volume()));
		}
	}
}

TEST_F(ThreeMFFormatTest, testTargetColorsExport) {
	util::ScopedVarChange targetColors(cfg::VoxformatTargetColors, "4");
	util::ScopedVarChange omitTransparent(cfg::Voxformat3MFOmitTransparent, "true");
	util::ScopedVarChange volumetric(cfg::Voxformat3MFVolumetric, "false");
	util::ScopedVarChange fill(cfg::VoxformatFillHollow, "false");

	palette::Palette pal;
	pal.setSize(11);
	pal.setColor(0, color::RGBA(0, 0, 0, 0));
	pal.setColor(1, color::RGBA(255, 0, 0, 255));
	pal.setColor(2, color::RGBA(0, 255, 0, 255));
	pal.setColor(3, color::RGBA(0, 0, 255, 255));
	pal.setColor(4, color::RGBA(255, 255, 0, 255));
	pal.setColor(5, color::RGBA(255, 0, 255, 255));
	pal.setColor(6, color::RGBA(0, 255, 255, 255));
	pal.setColor(7, color::RGBA(255, 128, 0, 255));
	pal.setColor(8, color::RGBA(128, 0, 255, 255));
	pal.setColor(9, color::RGBA(200, 200, 200, 128));
	pal.setColor(10, color::RGBA(10, 20, 30, 100));

	voxel::RawVolume volA(voxel::Region(0, 0, 0, 4, 0, 0));
	ASSERT_TRUE(volA.setVoxel(0, 0, 0, voxel::createVoxel(pal, 1)));
	ASSERT_TRUE(volA.setVoxel(1, 0, 0, voxel::createVoxel(pal, 2)));
	ASSERT_TRUE(volA.setVoxel(2, 0, 0, voxel::createVoxel(pal, 3)));
	ASSERT_TRUE(volA.setVoxel(3, 0, 0, voxel::createVoxel(pal, 4)));
	ASSERT_TRUE(volA.setVoxel(4, 0, 0, voxel::createVoxel(pal, 9)));

	voxel::RawVolume volB(voxel::Region(0, 0, 0, 3, 0, 0));
	ASSERT_TRUE(volB.setVoxel(0, 0, 0, voxel::createVoxel(pal, 5)));
	ASSERT_TRUE(volB.setVoxel(1, 0, 0, voxel::createVoxel(pal, 6)));
	ASSERT_TRUE(volB.setVoxel(2, 0, 0, voxel::createVoxel(pal, 7)));
	ASSERT_TRUE(volB.setVoxel(3, 0, 0, voxel::createVoxel(pal, 8)));

	voxel::RawVolume volGlass(voxel::Region(0, 0, 0, 0, 0, 0));
	ASSERT_TRUE(volGlass.setVoxel(0, 0, 0, voxel::createVoxel(pal, 10)));

	scenegraph::SceneGraph sceneGraph;
	{
		scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
		node.setName("a");
		node.setPalette(pal);
		node.setUnownedVolume(&volA);
		ASSERT_NE(InvalidNodeId, sceneGraph.emplace(core::move(node)));
	}
	{
		scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
		node.setName("b");
		node.setPalette(pal);
		node.setUnownedVolume(&volB);
		node.transform(0).setLocalTranslation(math::Vec3f(0.0f, 3.0f, 0.0f));
		ASSERT_NE(InvalidNodeId, sceneGraph.emplace(core::move(node)));
	}
	{
		scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
		node.setName("glass");
		node.setPalette(pal);
		node.setUnownedVolume(&volGlass);
		node.transform(0).setLocalTranslation(math::Vec3f(0.0f, 6.0f, 0.0f));
		ASSERT_NE(InvalidNodeId, sceneGraph.emplace(core::move(node)));
	}
	sceneGraph.updateTransforms();

	ThreeMFFormat format;
	const io::ArchivePtr archive = helper_archive();
	ASSERT_TRUE(format.save(sceneGraph, "quantized4.3mf", archive, testSaveCtx));

	core::StringSet exportedColors;
	{
		core::ScopedPtr<io::SeekableReadStream> file(archive->readStream("quantized4.3mf"));
		ASSERT_TRUE(file);
		const io::ArchivePtr zip = io::openZipArchive(file);
		ASSERT_TRUE(zip);
		core::ScopedPtr<io::SeekableReadStream> model(zip->readStream("3D/3dmodel.model"));
		ASSERT_TRUE(model);
		core::String xml;
		ASSERT_TRUE(model->readString((int)model->size(), xml, false));
		EXPECT_EQ(nullptr, strstr(xml.c_str(), "name=\"glass\"")) << xml.c_str();
		const char *firstCg = strstr(xml.c_str(), "<m:colorgroup ");
		ASSERT_NE(nullptr, firstCg);
		EXPECT_EQ(nullptr, strstr(firstCg + 14, "<m:colorgroup "));
		for (const char *cursor = xml.c_str(); (cursor = strstr(cursor, "<m:color color=\"")) != nullptr; cursor += 16) {
			const char *end = strchr(cursor + 16, '"');
			ASSERT_NE(nullptr, end);
			const core::String hex(cursor + 16, (size_t)(end - (cursor + 16)));
			EXPECT_EQ(9u, hex.size()) << hex.c_str();
			EXPECT_EQ("ff", hex.substr(7, 2)) << hex.c_str();
			exportedColors.insert(hex);
		}
	}
	EXPECT_GT(exportedColors.size(), 0u);
	EXPECT_LE(exportedColors.size(), 4u);
}

TEST_F(ThreeMFFormatTest, testWatertightExport) {
	util::ScopedVarChange volumetric(cfg::Voxformat3MFVolumetric, "false");
	util::ScopedVarChange splitByColor(cfg::Voxformat3MFSplitByColor, "false");
	util::ScopedVarChange fill(cfg::VoxformatFillHollow, "true");
	palette::Palette pal;
	pal.magicaVoxel();

	// Build a stepped, multi-color shape whose coplanar faces produce greedy-meshed T-junctions
	voxel::RawVolume original(voxel::Region(0, 0, 0, 3, 2, 2));
	for (int z = 0; z < 2; ++z) {
		for (int y = 0; y < 3; ++y) {
			for (int x = 0; x < 4; ++x) {
				ASSERT_TRUE(original.setVoxel(x, y, z, voxel::createVoxel(pal, 1)));
			}
		}
	}
	for (int y = 0; y < 2; ++y) {
		for (int x = 1; x < 3; ++x) {
			ASSERT_TRUE(original.setVoxel(x, y, 2, voxel::createVoxel(pal, 2)));
		}
	}
	ASSERT_TRUE(original.setVoxel(0, 1, 1, voxel::createVoxel(pal, 3)));

	scenegraph::SceneGraph sceneGraph;
	{
		scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
		node.setName("stepped");
		node.setPalette(pal);
		node.setUnownedVolume(&original);
		ASSERT_NE(InvalidNodeId, sceneGraph.emplace(core::move(node)));
	}
	sceneGraph.updateTransforms();

	ThreeMFFormat format;
	const io::ArchivePtr archive = helper_archive();
	ASSERT_TRUE(format.save(sceneGraph, "watertight.3mf", archive, testSaveCtx));

	{
		core::ScopedPtr<io::SeekableReadStream> file(archive->readStream("watertight.3mf"));
		ASSERT_TRUE(file);
		const io::ArchivePtr zip = io::openZipArchive(file);
		ASSERT_TRUE(zip);
		core::ScopedPtr<io::SeekableReadStream> model(zip->readStream("3D/3dmodel.model"));
		ASSERT_TRUE(model);
		core::String xml;
		ASSERT_TRUE(model->readString((int)model->size(), xml, false));

		core::StringSet uniqueVerts;
		int vertexCount = 0;
		for (const char *cursor = xml.c_str(); (cursor = strstr(cursor, "<vertex ")) != nullptr; cursor += 8) {
			const char *end = strchr(cursor, '>');
			ASSERT_NE(nullptr, end);
			const core::String tag(cursor, (size_t)(end - cursor));
			EXPECT_TRUE(uniqueVerts.insert(tag)) << "Duplicate vertex found: " << tag.c_str();
			++vertexCount;
		}
		EXPECT_GT(vertexCount, 0);

		voxel::Mesh mesh(core_max(128, vertexCount), 128, true);
		for (int v = 0; v < vertexCount; ++v) {
			mesh.addVertex(voxel::VoxelVertex{});
		}
		for (const char *cursor = xml.c_str(); (cursor = strstr(cursor, "<triangle ")) != nullptr; cursor += 10) {
			int v1 = -1, v2 = -1, v3 = -1;
			ASSERT_EQ(3, sscanf(cursor, "<triangle v1=\"%i\" v2=\"%i\" v3=\"%i\"", &v1, &v2, &v3));
			EXPECT_GE(v1, 0);
			EXPECT_LT(v1, vertexCount);
			EXPECT_GE(v2, 0);
			EXPECT_LT(v2, vertexCount);
			EXPECT_GE(v3, 0);
			EXPECT_LT(v3, vertexCount);
			if (v1 >= 0 && v1 < vertexCount && v2 >= 0 && v2 < vertexCount && v3 >= 0 && v3 < vertexCount) {
				mesh.addTriangle((voxel::IndexType)v1, (voxel::IndexType)v2, (voxel::IndexType)v3);
			}
		}
		const voxel::MeshTopologyStats stats = mesh.analyzeTopology(0.0);
		EXPECT_GT(stats.triangles, 0);
		EXPECT_EQ(0, stats.degenerateTriangles);
		EXPECT_EQ(0, stats.coincidentTriangles);
		EXPECT_EQ(0, stats.openEdges) << "Mesh has open boundary edges (likely unwelded vertices or T-junctions)";
		EXPECT_EQ(0, stats.nonManifoldEdges);
		EXPECT_TRUE(stats.isWatertightAndManifold());
	}

	scenegraph::SceneGraph loaded;
	ASSERT_TRUE(format.load("watertight.3mf", archive, loaded, testLoadCtx));
	const scenegraph::SceneGraphNode *node = loaded.firstModelNode();
	ASSERT_NE(nullptr, node);
	ASSERT_NE(nullptr, node->volume());
	EXPECT_EQ(voxelutil::countVoxels(original), voxelutil::countVoxels(*node->volume()));
}

namespace {

void checkObjectManifold(const char *objBegin, const char *objEnd) {
	int vertexCount = 0;
	for (const char *c = objBegin; (c = strstr(c, "<vertex ")) != nullptr && c < objEnd; c += 8) {
		++vertexCount;
	}
	EXPECT_GT(vertexCount, 0);

	voxel::Mesh mesh(core_max(128, vertexCount), 128, true);
	for (int v = 0; v < vertexCount; ++v) {
		mesh.addVertex(voxel::VoxelVertex{});
	}
	for (const char *c = objBegin; (c = strstr(c, "<triangle ")) != nullptr && c < objEnd; c += 10) {
		int v1 = -1, v2 = -1, v3 = -1;
		ASSERT_EQ(3, sscanf(c, "<triangle v1=\"%i\" v2=\"%i\" v3=\"%i\"", &v1, &v2, &v3));
		EXPECT_GE(v1, 0);
		EXPECT_LT(v1, vertexCount);
		EXPECT_GE(v2, 0);
		EXPECT_LT(v2, vertexCount);
		EXPECT_GE(v3, 0);
		EXPECT_LT(v3, vertexCount);
		if (v1 >= 0 && v1 < vertexCount && v2 >= 0 && v2 < vertexCount && v3 >= 0 && v3 < vertexCount) {
			mesh.addTriangle((voxel::IndexType)v1, (voxel::IndexType)v2, (voxel::IndexType)v3);
		}
	}

	const voxel::MeshTopologyStats stats = mesh.analyzeTopology(0.0);
	EXPECT_GT(stats.triangles, 0);
	EXPECT_EQ(0, stats.degenerateTriangles);
	EXPECT_EQ(0, stats.coincidentTriangles);
	EXPECT_EQ(0, stats.openEdges);
	EXPECT_EQ(0, stats.nonManifoldEdges);
	EXPECT_TRUE(stats.isWatertightAndManifold());
}

} // namespace

TEST_F(ThreeMFFormatTest, testManifoldPinchAndMixedTransparency) {
	util::ScopedVarChange volumetric(cfg::Voxformat3MFVolumetric, "false");
	util::ScopedVarChange splitByColor(cfg::Voxformat3MFSplitByColor, "false");
	util::ScopedVarChange omitTransparent(cfg::Voxformat3MFOmitTransparent, "false");

	// Part 1: diagonal edge pinch + corner pinch + adjacent transparent voxel
	{
		palette::Palette pal;
		pal.setSize(3);
		pal.setColor(0, color::RGBA(0, 0, 0, 0));
		pal.setColor(1, color::RGBA(255, 80, 40, 255));
		pal.setColor(2, color::RGBA(80, 180, 255, 100));

		voxel::RawVolume vol(voxel::Region(0, 0, 0, 2, 2, 1));
		ASSERT_TRUE(vol.setVoxel(0, 0, 0, voxel::createVoxel(pal, 1)));
		ASSERT_TRUE(vol.setVoxel(1, 1, 0, voxel::createVoxel(pal, 1)));
		ASSERT_TRUE(vol.setVoxel(2, 2, 1, voxel::createVoxel(pal, 1)));
		ASSERT_TRUE(vol.setVoxel(1, 0, 0, voxel::createVoxel(pal, 2)));

		scenegraph::SceneGraph sceneGraph;
		{
			scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
			node.setName("mixed");
			node.setPalette(pal);
			node.setUnownedVolume(&vol);
			ASSERT_NE(InvalidNodeId, sceneGraph.emplace(core::move(node)));
		}
		sceneGraph.updateTransforms();

		ThreeMFFormat format;
		const io::ArchivePtr archive = helper_archive();
		ASSERT_TRUE(format.save(sceneGraph, "pinch.3mf", archive, testSaveCtx));

		core::ScopedPtr<io::SeekableReadStream> file(archive->readStream("pinch.3mf"));
		ASSERT_TRUE(file);
		const io::ArchivePtr zip = io::openZipArchive(file);
		ASSERT_TRUE(zip);
		core::ScopedPtr<io::SeekableReadStream> model(zip->readStream("3D/3dmodel.model"));
		ASSERT_TRUE(model);
		core::String xml;
		ASSERT_TRUE(model->readString((int)model->size(), xml, false));

		EXPECT_NE(nullptr, strstr(xml.c_str(), "name=\"mixed\"")) << xml.c_str();
		EXPECT_NE(nullptr, strstr(xml.c_str(), "name=\"mixed_transparent\"")) << xml.c_str();

		int objCount = 0;
		for (const char *obj = xml.c_str(); (obj = strstr(obj, "<object ")) != nullptr; obj += 8) {
			const char *objEnd = strstr(obj, "</object>");
			ASSERT_NE(nullptr, objEnd);
			checkObjectManifold(obj, objEnd);
			++objCount;
		}
		EXPECT_EQ(2, objCount);
	}

	// Part 2: quantizing mixed opaque + transparent scene to 4 colors preserves opacity separation
	{
		util::ScopedVarChange targetColors(cfg::VoxformatTargetColors, "4");
		palette::Palette pal;
		pal.setSize(9);
		pal.setColor(0, color::RGBA(0, 0, 0, 0));
		pal.setColor(1, color::RGBA(255, 0, 0, 255));
		pal.setColor(2, color::RGBA(0, 255, 0, 255));
		pal.setColor(3, color::RGBA(0, 0, 255, 255));
		pal.setColor(4, color::RGBA(255, 255, 0, 255));
		pal.setColor(5, color::RGBA(255, 0, 255, 255));
		pal.setColor(6, color::RGBA(128, 64, 32, 255));
		pal.setColor(7, color::RGBA(200, 230, 255, 30));
		pal.setColor(8, color::RGBA(180, 220, 240, 80));

		voxel::RawVolume vol(voxel::Region(0, 0, 0, 7, 0, 0));
		for (int x = 0; x < 8; ++x) {
			ASSERT_TRUE(vol.setVoxel(x, 0, 0, voxel::createVoxel(pal, x + 1)));
		}

		scenegraph::SceneGraph sceneGraph;
		{
			scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
			node.setName("opaque_and_glass");
			node.setPalette(pal);
			node.setUnownedVolume(&vol);
			ASSERT_NE(InvalidNodeId, sceneGraph.emplace(core::move(node)));
		}
		sceneGraph.updateTransforms();

		ThreeMFFormat format;
		const io::ArchivePtr archive = helper_archive();
		ASSERT_TRUE(format.save(sceneGraph, "mixed4.3mf", archive, testSaveCtx));

		core::ScopedPtr<io::SeekableReadStream> file(archive->readStream("mixed4.3mf"));
		ASSERT_TRUE(file);
		const io::ArchivePtr zip = io::openZipArchive(file);
		ASSERT_TRUE(zip);
		core::ScopedPtr<io::SeekableReadStream> model(zip->readStream("3D/3dmodel.model"));
		ASSERT_TRUE(model);
		core::String xml;
		ASSERT_TRUE(model->readString((int)model->size(), xml, false));

		EXPECT_NE(nullptr, strstr(xml.c_str(), "name=\"opaque_and_glass\"")) << xml.c_str();
		EXPECT_NE(nullptr, strstr(xml.c_str(), "name=\"opaque_and_glass_transparent\"")) << xml.c_str();

		const char *firstCg = strstr(xml.c_str(), "<m:colorgroup ");
		ASSERT_NE(nullptr, firstCg);
		EXPECT_EQ(nullptr, strstr(firstCg + 14, "<m:colorgroup "));
		const char *cgEnd = strstr(firstCg, "</m:colorgroup>");
		ASSERT_NE(nullptr, cgEnd);

		core::DynamicArray<core::String> groupColors;
		core::StringSet allColors;
		for (const char *mc = firstCg; (mc = strstr(mc, "<m:color color=\"")) != nullptr && mc < cgEnd; mc += 16) {
			const char *q = strchr(mc + 16, '"');
			ASSERT_NE(nullptr, q);
			const core::String hex(mc + 16, (size_t)(q - (mc + 16)));
			ASSERT_EQ(9u, hex.size());
			groupColors.push_back(hex);
			allColors.insert(hex);
		}
		EXPECT_GT(allColors.size(), 0u);
		EXPECT_LE(allColors.size(), 4u);

		for (const char *obj = xml.c_str(); (obj = strstr(obj, "<object ")) != nullptr; obj += 8) {
			const char *objEnd = strstr(obj, "</object>");
			ASSERT_NE(nullptr, objEnd);
			const char *openEnd = strchr(obj, '>');
			ASSERT_NE(nullptr, openEnd);
			const core::String header(obj, (size_t)(openEnd - obj));
			const bool isTransObj = strstr(header.c_str(), "_transparent\"") != nullptr;
			int objPindex = 0;
			const char *pindexAttr = strstr(header.c_str(), "pindex=\"");
			if (pindexAttr != nullptr) {
				ASSERT_EQ(1, sscanf(pindexAttr, "pindex=\"%i\"", &objPindex));
			}
			bool sawTriP1 = false;
			for (const char *tri = obj; (tri = strstr(tri, "<triangle ")) != nullptr && tri < objEnd; tri += 10) {
				const char *triEnd = strchr(tri, '>');
				ASSERT_NE(nullptr, triEnd);
				const core::String triTag(tri, (size_t)(triEnd - tri));
				if (const char *p1Attr = strstr(triTag.c_str(), "p1=\"")) {
					int p1 = 0;
					ASSERT_EQ(1, sscanf(p1Attr, "p1=\"%i\"", &p1));
					ASSERT_GE(p1, 0);
					ASSERT_LT(p1, (int)groupColors.size());
					const core::String &hex = groupColors[p1];
					if (isTransObj) {
						EXPECT_NE("ff", hex.substr(7, 2)) << hex.c_str();
					} else {
						EXPECT_EQ("ff", hex.substr(7, 2)) << hex.c_str();
					}
					sawTriP1 = true;
				}
			}
			if (!sawTriP1) {
				ASSERT_GE(objPindex, 0);
				ASSERT_LT(objPindex, (int)groupColors.size());
				const core::String &hex = groupColors[objPindex];
				if (isTransObj) {
					EXPECT_NE("ff", hex.substr(7, 2)) << hex.c_str();
				} else {
					EXPECT_EQ("ff", hex.substr(7, 2)) << hex.c_str();
				}
			}
		}
	}
}

TEST_F(ThreeMFFormatTest, testSplitByColor) {
	util::ScopedVarChange volumetric(cfg::Voxformat3MFVolumetric, "false");
	util::ScopedVarChange splitByColor(cfg::Voxformat3MFSplitByColor, "true");
	util::ScopedVarChange fill(cfg::VoxformatFillHollow, "true");
	palette::Palette pal;
	pal.magicaVoxel();

	voxel::RawVolume original(voxel::Region(0, 0, 0, 3, 2, 2));
	for (int z = 0; z < 2; ++z) {
		for (int y = 0; y < 3; ++y) {
			for (int x = 0; x < 4; ++x) {
				ASSERT_TRUE(original.setVoxel(x, y, z, voxel::createVoxel(pal, 1)));
			}
		}
	}
	for (int y = 0; y < 2; ++y) {
		for (int x = 1; x < 3; ++x) {
			ASSERT_TRUE(original.setVoxel(x, y, 2, voxel::createVoxel(pal, 2)));
		}
	}
	ASSERT_TRUE(original.setVoxel(0, 1, 1, voxel::createVoxel(pal, 3)));

	scenegraph::SceneGraph sceneGraph;
	{
		scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
		node.setName("stepped");
		node.setPalette(pal);
		node.setUnownedVolume(&original);
		ASSERT_NE(InvalidNodeId, sceneGraph.emplace(core::move(node)));
	}
	sceneGraph.updateTransforms();

	ThreeMFFormat format;
	const io::ArchivePtr archive = helper_archive();
	ASSERT_TRUE(format.save(sceneGraph, "split_color.3mf", archive, testSaveCtx));

	{
		core::ScopedPtr<io::SeekableReadStream> file(archive->readStream("split_color.3mf"));
		ASSERT_TRUE(file);
		const io::ArchivePtr zip = io::openZipArchive(file);
		ASSERT_TRUE(zip);
		core::ScopedPtr<io::SeekableReadStream> model(zip->readStream("3D/3dmodel.model"));
		ASSERT_TRUE(model);
		core::String xml;
		ASSERT_TRUE(model->readString((int)model->size(), xml, false));

		const char *firstCg = strstr(xml.c_str(), "<m:colorgroup ");
		ASSERT_NE(nullptr, firstCg);
		EXPECT_EQ(nullptr, strstr(firstCg + 14, "<m:colorgroup ")) << xml.c_str();
		EXPECT_EQ(nullptr, strstr(xml.c_str(), " p1=\"")) << xml.c_str();

		const char *assembly = strstr(xml.c_str(), "name=\"stepped\"");
		ASSERT_NE(nullptr, assembly) << xml.c_str();
		const char *compStart = strstr(assembly, "<components>");
		const char *compEnd = strstr(assembly, "</components>");
		ASSERT_NE(nullptr, compStart) << xml.c_str();
		ASSERT_NE(nullptr, compEnd) << xml.c_str();
		int compCount = 0;
		for (const char *c = compStart; (c = strstr(c, "<component objectid=")) != nullptr && c < compEnd; c += 20) {
			++compCount;
		}
		EXPECT_EQ(3, compCount);

		int meshObjects = 0;
		for (const char *obj = xml.c_str(); (obj = strstr(obj, "<object ")) != nullptr; obj += 8) {
			const char *objEnd = strstr(obj, "</object>");
			ASSERT_NE(nullptr, objEnd);
			const char *mesh = strstr(obj, "<mesh>");
			if (mesh != nullptr && mesh < objEnd) {
				checkObjectManifold(obj, objEnd);
				++meshObjects;
			}
		}
		EXPECT_EQ(3, meshObjects);
	}

	scenegraph::SceneGraph loaded;
	ASSERT_TRUE(format.load("split_color.3mf", archive, loaded, testLoadCtx));
	EXPECT_EQ(3u, loaded.size(scenegraph::SceneGraphNodeType::Model));
	int loadedVoxels = 0;
	for (auto iter = loaded.beginModel(); iter != loaded.end(); ++iter) {
		loadedVoxels += voxelutil::countVoxels(*(*iter).volume());
	}
	EXPECT_EQ(voxelutil::countVoxels(original), loadedVoxels);
}

TEST_F(ThreeMFFormatTest, testGenus1PinchEdge) {
	util::ScopedVarChange volumetric(cfg::Voxformat3MFVolumetric, "false");
	util::ScopedVarChange splitByColor(cfg::Voxformat3MFSplitByColor, "true");
	palette::Palette pal;
	pal.setSize(2);
	pal.setColor(0, color::RGBA(0, 0, 0, 0));
	pal.setColor(1, color::RGBA(240, 180, 60, 255));

	// 3x2x2 solid block minus 2 opposite middle octants creates a diagonal pinch edge
	// whose endpoints both stay in a single connected fan through the solid end walls.
	voxel::RawVolume vol(voxel::Region(0, 0, 0, 2, 1, 1));
	for (int z = 0; z <= 1; ++z) {
		for (int y = 0; y <= 1; ++y) {
			for (int x = 0; x <= 2; ++x) {
				ASSERT_TRUE(vol.setVoxel(x, y, z, voxel::createVoxel(pal, 1)));
			}
		}
	}
	ASSERT_TRUE(vol.setVoxel(1, 0, 0, voxel::Voxel()));
	ASSERT_TRUE(vol.setVoxel(1, 1, 1, voxel::Voxel()));

	scenegraph::SceneGraph sceneGraph;
	{
		scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
		node.setName("genus1");
		node.setPalette(pal);
		node.setUnownedVolume(&vol);
		ASSERT_NE(InvalidNodeId, sceneGraph.emplace(core::move(node)));
	}
	sceneGraph.updateTransforms();

	ThreeMFFormat format;
	const io::ArchivePtr archive = helper_archive();
	ASSERT_TRUE(format.save(sceneGraph, "genus1_pinch.3mf", archive, testSaveCtx));

	core::ScopedPtr<io::SeekableReadStream> file(archive->readStream("genus1_pinch.3mf"));
	ASSERT_TRUE(file);
	const io::ArchivePtr zip = io::openZipArchive(file);
	ASSERT_TRUE(zip);
	core::ScopedPtr<io::SeekableReadStream> model(zip->readStream("3D/3dmodel.model"));
	ASSERT_TRUE(model);
	core::String xml;
	ASSERT_TRUE(model->readString((int)model->size(), xml, false));

	int meshObjects = 0;
	for (const char *obj = xml.c_str(); (obj = strstr(obj, "<object ")) != nullptr; obj += 8) {
		const char *objEnd = strstr(obj, "</object>");
		ASSERT_NE(nullptr, objEnd);
		const char *mesh = strstr(obj, "<mesh>");
		if (mesh != nullptr && mesh < objEnd) {
			checkObjectManifold(obj, objEnd);
			++meshObjects;
		}
	}
	EXPECT_EQ(1, meshObjects);
}

static core::String makeUnitCubePartXml(const char *name, const char *hexColor) {
	return core::String::format(
		"<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
		"<model unit=\"millimeter\" xml:lang=\"en-US\" xmlns=\"http://schemas.microsoft.com/3dmanufacturing/core/2015/02\" "
		"xmlns:m=\"http://schemas.microsoft.com/3dmanufacturing/material/2015/02\">\n"
		"<resources>\n"
		"<m:colorgroup id=\"2\"><m:color color=\"%s\"/></m:colorgroup>\n"
		"<object id=\"1\" type=\"model\" name=\"%s\" pid=\"2\" pindex=\"0\"><mesh><vertices>\n"
		"<vertex x=\"0\" y=\"0\" z=\"0\"/><vertex x=\"1\" y=\"0\" z=\"0\"/><vertex x=\"1\" y=\"1\" z=\"0\"/><vertex x=\"0\" y=\"1\" z=\"0\"/>\n"
		"<vertex x=\"0\" y=\"0\" z=\"1\"/><vertex x=\"1\" y=\"0\" z=\"1\"/><vertex x=\"1\" y=\"1\" z=\"1\"/><vertex x=\"0\" y=\"1\" z=\"1\"/>\n"
		"</vertices><triangles>\n"
		"<triangle v1=\"0\" v2=\"2\" v3=\"1\"/><triangle v1=\"0\" v2=\"3\" v3=\"2\"/>\n"
		"<triangle v1=\"4\" v2=\"5\" v3=\"6\"/><triangle v1=\"4\" v2=\"6\" v3=\"7\"/>\n"
		"<triangle v1=\"0\" v2=\"1\" v3=\"5\"/><triangle v1=\"0\" v2=\"5\" v3=\"4\"/>\n"
		"<triangle v1=\"3\" v2=\"7\" v3=\"6\"/><triangle v1=\"3\" v2=\"6\" v3=\"2\"/>\n"
		"<triangle v1=\"0\" v2=\"4\" v3=\"7\"/><triangle v1=\"0\" v2=\"7\" v3=\"3\"/>\n"
		"<triangle v1=\"1\" v2=\"2\" v3=\"6\"/><triangle v1=\"1\" v2=\"6\" v3=\"5\"/>\n"
		"</triangles></mesh></object></resources><build/></model>\n",
		hexColor, name);
}

static bool nodeOccupiedWorldAABB(const scenegraph::SceneGraphNode &node, math::Vec3f &mins, math::Vec3f &maxs) {
	if (node.volume() == nullptr) {
		return false;
	}
	const math::Mat4f &worldMat = node.transform(0).worldMatrix();
	bool first = true;
	voxelutil::visitVolume(*node.volume(), [&](int x, int y, int z, const voxel::Voxel &) {
		const math::Vec3f p(worldMat * math::Vec4f((float)x, (float)y, (float)z, 1.0f));
		if (first) {
			mins = maxs = p;
			first = false;
		} else {
			mins = math::min(mins, p);
			maxs = math::max(maxs, p);
		}
	});
	return !first;
}

TEST_F(ThreeMFFormatTest, testProductionExtensionComponentPath) {
	util::ScopedVarChange fill(cfg::VoxformatFillHollow, "false");
	const char *rootModel =
		"<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
		"<model unit=\"millimeter\" xml:lang=\"en-US\" xmlns=\"http://schemas.microsoft.com/3dmanufacturing/core/2015/02\" "
		"xmlns:p=\"http://schemas.microsoft.com/3dmanufacturing/production/2015/06\">\n"
		"<resources>\n"
		"<object id=\"1\" type=\"model\" name=\"assembly\">\n"
		"<components>\n"
		"<component p:path=\"/3D/Objects/part_a.model\" objectid=\"1\" transform=\"1 0 0 0 1 0 0 0 1 2 0 0\"/>\n"
		"<component p:path=\"Objects/part_b.model\" objectid=\"1\" transform=\"1 0 0 0 1 0 0 0 1 10 0 0\"/>\n"
		"</components>\n"
		"</object>\n"
		"</resources>\n"
		"<build>\n"
		"<item objectid=\"1\" transform=\"1 0 0 0 1 0 0 0 1 3 0 0\"/>\n"
		"<item p:path=\"/3D/Objects/part_c.model\" objectid=\"1\" transform=\"1 0 0 0 1 0 0 0 1 25 0 0\"/>\n"
		"</build>\n"
		"</model>\n";

	const core::String partA = makeUnitCubePartXml("partA", "#ff0000ff");
	const core::String partB = makeUnitCubePartXml("partB", "#00ff00ff");
	const core::String partC = makeUnitCubePartXml("partC", "#0000ffff");
	const ThreeMFZipEntry entries[] = {
		{"3D/3dmodel.model", rootModel},
		{"3D/Objects/part_a.model", partA.c_str()},
		{"3D/Objects/part_b.model", partB.c_str()},
		{"3D/Objects/part_c.model", partC.c_str()},
	};
	const io::MemoryArchivePtr archive = make3MFPackageEntries("prod.3mf", entries, lengthof(entries));
	ASSERT_TRUE(archive);

	ThreeMFFormat format;
	scenegraph::SceneGraph graph;
	ASSERT_TRUE(format.load("prod.3mf", archive, graph, testLoadCtx));
	graph.updateTransforms();

	EXPECT_EQ(3u, graph.size(scenegraph::SceneGraphNodeType::Model));
	EXPECT_EQ(1u, graph.size(scenegraph::SceneGraphNodeType::Group));

	const scenegraph::SceneGraphNode *groupNode = graph.findNodeByName("assembly");
	ASSERT_NE(nullptr, groupNode);
	EXPECT_EQ(scenegraph::SceneGraphNodeType::Group, groupNode->type());

	struct ExpectedPart {
		const char *name;
		color::RGBA color;
		float minX;
		float maxX;
		int expectedParentId;
	} expected[] = {
		{"partA", color::RGBA(255, 0, 0, 255), 4.5f, 6.5f, groupNode->id()},
		{"partB", color::RGBA(0, 255, 0, 255), 12.5f, 14.5f, groupNode->id()},
		{"partC", color::RGBA(0, 0, 255, 255), 24.5f, 26.5f, graph.root().id()},
	};

	for (const ExpectedPart &exp : expected) {
		const scenegraph::SceneGraphNode *node = graph.findNodeByName(exp.name);
		ASSERT_NE(nullptr, node) << exp.name;
		EXPECT_EQ(exp.expectedParentId, graph.parentId(*node));
		ASSERT_NE(nullptr, node->volume());
		bool sawVoxel = false;
		voxelutil::visitVolume(*node->volume(), [&](int, int, int, const voxel::Voxel &v) {
			EXPECT_EQ(exp.color, node->palette().color(v.getColor())) << exp.name;
			sawVoxel = true;
		});
		EXPECT_TRUE(sawVoxel) << exp.name;
		math::Vec3f mins(0.0f), maxs(0.0f);
		ASSERT_TRUE(nodeOccupiedWorldAABB(*node, mins, maxs)) << exp.name;
		EXPECT_GE(mins.x, exp.minX) << exp.name;
		EXPECT_LE(maxs.x, exp.maxX) << exp.name;
	}

	// Verify cross-part cycle detection fails cleanly without infinite recursion
	const char *cyclicRoot =
		"<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
		"<model unit=\"millimeter\" xml:lang=\"en-US\" xmlns=\"http://schemas.microsoft.com/3dmanufacturing/core/2015/02\" "
		"xmlns:p=\"http://schemas.microsoft.com/3dmanufacturing/production/2015/06\">\n"
		"<resources><object id=\"1\" type=\"model\"><components>\n"
		"<component p:path=\"/3D/Objects/loop.model\" objectid=\"1\"/>\n"
		"</components></object></resources><build><item objectid=\"1\"/></build></model>\n";
	const char *cyclicLoop =
		"<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
		"<model unit=\"millimeter\" xml:lang=\"en-US\" xmlns=\"http://schemas.microsoft.com/3dmanufacturing/core/2015/02\" "
		"xmlns:p=\"http://schemas.microsoft.com/3dmanufacturing/production/2015/06\">\n"
		"<resources><object id=\"1\" type=\"model\"><components>\n"
		"<component p:path=\"/3D/3dmodel.model\" objectid=\"1\"/>\n"
		"</components></object></resources><build/></model>\n";
	const ThreeMFZipEntry cyclicEntries[] = {
		{"3D/3dmodel.model", cyclicRoot},
		{"3D/Objects/loop.model", cyclicLoop},
	};
	const io::MemoryArchivePtr cyclicArchive = make3MFPackageEntries("cycle.3mf", cyclicEntries, lengthof(cyclicEntries));
	ASSERT_TRUE(cyclicArchive);
	scenegraph::SceneGraph cyclicGraph;
	EXPECT_FALSE(format.load("cycle.3mf", cyclicArchive, cyclicGraph, testLoadCtx));
}

TEST_F(ThreeMFFormatTest, testBambuSlicerMetadataNamesAndColors) {
	util::ScopedVarChange fill(cfg::VoxformatFillHollow, "false");
	const char *rootModel =
		"<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
		"<model unit=\"millimeter\" xml:lang=\"en-US\" xmlns=\"http://schemas.microsoft.com/3dmanufacturing/core/2015/02\" "
		"xmlns:p=\"http://schemas.microsoft.com/3dmanufacturing/production/2015/06\">\n"
		"<resources>\n"
		"<object id=\"10\" type=\"model\">\n"
		"<components>\n"
		"<component p:path=\"/3D/Objects/object_1.model\" objectid=\"1\" transform=\"1 0 0 0 1 0 0 0 1 0 0 0\"/>\n"
		"<component p:path=\"/3D/Objects/object_1.model\" objectid=\"2\" transform=\"1 0 0 0 1 0 0 0 1 5 0 0\"/>\n"
		"</components>\n"
		"</object>\n"
		"</resources>\n"
		"<build><item objectid=\"10\"/></build>\n"
		"</model>\n";
	const char *subModel =
		"<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
		"<model unit=\"millimeter\" xml:lang=\"en-US\" xmlns=\"http://schemas.microsoft.com/3dmanufacturing/core/2015/02\">\n"
		"<resources>\n"
		"<object id=\"1\" type=\"model\"><mesh><vertices>\n"
		"<vertex x=\"0\" y=\"0\" z=\"0\"/><vertex x=\"1\" y=\"0\" z=\"0\"/><vertex x=\"1\" y=\"1\" z=\"0\"/><vertex x=\"0\" y=\"1\" z=\"0\"/>\n"
		"<vertex x=\"0\" y=\"0\" z=\"1\"/><vertex x=\"1\" y=\"0\" z=\"1\"/><vertex x=\"1\" y=\"1\" z=\"1\"/><vertex x=\"0\" y=\"1\" z=\"1\"/>\n"
		"</vertices><triangles>\n"
		"<triangle v1=\"0\" v2=\"2\" v3=\"1\"/><triangle v1=\"0\" v2=\"3\" v3=\"2\"/>\n"
		"<triangle v1=\"4\" v2=\"5\" v3=\"6\"/><triangle v1=\"4\" v2=\"6\" v3=\"7\"/>\n"
		"<triangle v1=\"0\" v2=\"1\" v3=\"5\"/><triangle v1=\"0\" v2=\"5\" v3=\"4\"/>\n"
		"<triangle v1=\"3\" v2=\"7\" v3=\"6\"/><triangle v1=\"3\" v2=\"6\" v3=\"2\"/>\n"
		"<triangle v1=\"0\" v2=\"4\" v3=\"7\"/><triangle v1=\"0\" v2=\"7\" v3=\"3\"/>\n"
		"<triangle v1=\"1\" v2=\"2\" v3=\"6\"/><triangle v1=\"1\" v2=\"6\" v3=\"5\"/>\n"
		"</triangles></mesh></object>\n"
		"<object id=\"2\" type=\"model\"><mesh><vertices>\n"
		"<vertex x=\"0\" y=\"0\" z=\"0\"/><vertex x=\"1\" y=\"0\" z=\"0\"/><vertex x=\"1\" y=\"1\" z=\"0\"/><vertex x=\"0\" y=\"1\" z=\"0\"/>\n"
		"<vertex x=\"0\" y=\"0\" z=\"1\"/><vertex x=\"1\" y=\"0\" z=\"1\"/><vertex x=\"1\" y=\"1\" z=\"1\"/><vertex x=\"0\" y=\"1\" z=\"1\"/>\n"
		"</vertices><triangles>\n"
		"<triangle v1=\"0\" v2=\"2\" v3=\"1\"/><triangle v1=\"0\" v2=\"3\" v3=\"2\"/>\n"
		"<triangle v1=\"4\" v2=\"5\" v3=\"6\"/><triangle v1=\"4\" v2=\"6\" v3=\"7\"/>\n"
		"<triangle v1=\"0\" v2=\"1\" v3=\"5\"/><triangle v1=\"0\" v2=\"5\" v3=\"4\"/>\n"
		"<triangle v1=\"3\" v2=\"7\" v3=\"6\"/><triangle v1=\"3\" v2=\"6\" v3=\"2\"/>\n"
		"<triangle v1=\"0\" v2=\"4\" v3=\"7\"/><triangle v1=\"0\" v2=\"7\" v3=\"3\"/>\n"
		"<triangle v1=\"1\" v2=\"2\" v3=\"6\"/><triangle v1=\"1\" v2=\"6\" v3=\"5\"/>\n"
		"</triangles></mesh></object>\n"
		"</resources><build/></model>\n";
	const char *projectSettings = "{\"filament_colour\": [\"#C12E1F\", \"#0086D6\"]}";
	const char *modelSettings =
		"<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
		"<config>\n"
		"  <object id=\"10\">\n"
		"    <metadata key=\"name\" value=\"RAINBOW_SET\"/>\n"
		"    <metadata key=\"extruder\" value=\"1\"/>\n"
		"    <part id=\"1\" subtype=\"normal_part\">\n"
		"      <metadata key=\"name\" value=\"RED_PART\"/>\n"
		"    </part>\n"
		"    <part id=\"2\" subtype=\"normal_part\">\n"
		"      <metadata key=\"name\" value=\"BLUE_PART\"/>\n"
		"      <metadata key=\"extruder\" value=\"2\"/>\n"
		"    </part>\n"
		"  </object>\n"
		"</config>\n";

	const ThreeMFZipEntry entries[] = {
		{"3D/3dmodel.model", rootModel},
		{"3D/Objects/object_1.model", subModel},
		{"Metadata/project_settings.config", projectSettings},
		{"Metadata/model_settings.config", modelSettings},
	};
	const io::MemoryArchivePtr archive = make3MFPackageEntries("bambu.3mf", entries, lengthof(entries));
	ASSERT_TRUE(archive);

	ThreeMFFormat format;
	scenegraph::SceneGraph graph;
	ASSERT_TRUE(format.load("bambu.3mf", archive, graph, testLoadCtx));

	const scenegraph::SceneGraphNode *group = graph.findNodeByName("RAINBOW_SET");
	ASSERT_NE(nullptr, group);
	EXPECT_EQ(scenegraph::SceneGraphNodeType::Group, group->type());

	const scenegraph::SceneGraphNode *red = graph.findNodeByName("RED_PART");
	ASSERT_NE(nullptr, red);
	ASSERT_NE(nullptr, red->volume());
	voxelutil::visitVolume(*red->volume(), [&](int, int, int, const voxel::Voxel &v) {
		EXPECT_EQ(color::fromHex("#C12E1F"), red->palette().color(v.getColor()));
	});

	const scenegraph::SceneGraphNode *blue = graph.findNodeByName("BLUE_PART");
	ASSERT_NE(nullptr, blue);
	ASSERT_NE(nullptr, blue->volume());
	voxelutil::visitVolume(*blue->volume(), [&](int, int, int, const voxel::Voxel &v) {
		EXPECT_EQ(color::fromHex("#0086D6"), blue->palette().color(v.getColor()));
	});
}

TEST_F(ThreeMFFormatTest, testLoadProgress) {
	util::ScopedVarChange fill(cfg::VoxformatFillHollow, "false");
	const char *rootModel =
		"<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
		"<model unit=\"millimeter\" xml:lang=\"en-US\" xmlns=\"http://schemas.microsoft.com/3dmanufacturing/core/2015/02\" "
		"xmlns:p=\"http://schemas.microsoft.com/3dmanufacturing/production/2015/06\">\n"
		"<resources>\n"
		"<object id=\"1\" type=\"model\" name=\"assembly\">\n"
		"<components>\n"
		"<component p:path=\"/3D/Objects/part_a.model\" objectid=\"1\" transform=\"1 0 0 0 1 0 0 0 1 0 0 0\"/>\n"
		"<component p:path=\"/3D/Objects/part_b.model\" objectid=\"1\" transform=\"1 0 0 0 1 0 0 0 1 4 0 0\"/>\n"
		"</components>\n"
		"</object>\n"
		"</resources>\n"
		"<build><item objectid=\"1\"/></build>\n"
		"</model>\n";
	const core::String partA = makeUnitCubePartXml("partA", "#ff0000ff");
	const core::String partB = makeUnitCubePartXml("partB", "#00ff00ff");
	const ThreeMFZipEntry entries[] = {
		{"3D/3dmodel.model", rootModel},
		{"3D/Objects/part_a.model", partA.c_str()},
		{"3D/Objects/part_b.model", partB.c_str()},
	};
	const io::MemoryArchivePtr archive = make3MFPackageEntries("progress.3mf", entries, lengthof(entries));
	ASSERT_TRUE(archive);

	struct RecordingProgress : public core::IProgress {
		int calls = 0;
		float lastValue = -1.0f;
		bool sawText = false;
		void setProgress(float value) override {
			EXPECT_GE(value, 0.0f);
			EXPECT_LE(value, 1.0f);
			EXPECT_GE(value + 0.0001f, lastValue);
			lastValue = value;
			++calls;
		}
		void setText(const char *text) override {
			if (text != nullptr && text[0] != '\0') {
				sawText = true;
			}
		}
	};

	RecordingProgress progress;
	LoadContext ctx;
	ctx.progress = &progress;

	ThreeMFFormat format;
	scenegraph::SceneGraph graph;
	ASSERT_TRUE(format.load("progress.3mf", archive, graph, ctx));
	EXPECT_GT(progress.calls, 2);
	EXPECT_FLOAT_EQ(1.0f, progress.lastValue);
	EXPECT_TRUE(progress.sawText);
}

} // namespace voxelformat
