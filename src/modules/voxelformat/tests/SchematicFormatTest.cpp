/**
 * @file
 */

#include "voxelformat/private/minecraft/SchematicFormat.h"
#include "scenegraph/SceneGraph.h"
#include "AbstractFormatTest.h"
#include "core/ScopedPtr.h"
#include "io/ZipWriteStream.h"
#include "util/VarUtil.h"
#include "voxelformat/private/minecraft/MinecraftPaletteMap.h"
#include "voxelformat/private/minecraft/NamedBinaryTag.h"
#include "voxelformat/tests/TestHelper.h"
#include "voxelutil/VolumeVisitor.h"

namespace voxelformat {

class SchematicFormatTest : public AbstractFormatTest {};

TEST_F(SchematicFormatTest, testLoadLitematic) {
	scenegraph::SceneGraph sceneGraph;
	testLoad(sceneGraph, "test.litematic");
	const scenegraph::SceneGraphNode *node = sceneGraph.firstModelNode();
	ASSERT_NE(nullptr, node);
	EXPECT_EQ(voxel::Region(0, 0, 0, 78, 28, 69), node->region());
	// TotalBlocks from the metadata of the file
	EXPECT_EQ(11722, voxelutil::countVoxels(*node->volume()));
}

TEST_F(SchematicFormatTest, testLoadLitematicRegions) {
	scenegraph::SceneGraph sceneGraph;
	testLoad(sceneGraph, "regions.litematic", 2);

	const auto expectBlock = [](const scenegraph::SceneGraphNode *node, int x, int y, int z, const char *block) {
		const voxel::Voxel &voxel = node->volume()->voxel(x, y, z);
		EXPECT_FALSE(voxel::isAir(voxel.getMaterial())) << block << " is missing at " << x << ":" << y << ":" << z;
		EXPECT_EQ(findPaletteIndex(block), (int)voxel.getColor()) << block << " at " << x << ":" << y << ":" << z;
	};

	const scenegraph::SceneGraphNode *first = sceneGraph.findNodeByName("first");
	ASSERT_NE(nullptr, first);
	EXPECT_EQ(voxel::Region(0, 0, 0, 1, 2, 3), first->region());
	expectBlock(first, 0, 0, 0, "minecraft:stone");
	expectBlock(first, 0, 1, 0, "minecraft:lapis_block");
	expectBlock(first, 1, 0, 2, "minecraft:nether_portal"); // stored as the legacy minecraft:portal
	expectBlock(first, 1, 2, 2, "minecraft:diamond_block"); // the palette index is split over two longs
	expectBlock(first, 1, 2, 3, "minecraft:gold_block");
	// cave_air at 1:0:0 and void_air at 0:2:1 must not end up as voxels
	EXPECT_EQ(5, voxelutil::countVoxels(*first->volume()));

	// position 10:5:-1 and size -3:-2:-1
	const scenegraph::SceneGraphNode *second = sceneGraph.findNodeByName("second");
	ASSERT_NE(nullptr, second);
	EXPECT_EQ(voxel::Region(8, 4, -1, 10, 5, -1), second->region());
	expectBlock(second, 8, 4, -1, "minecraft:stone");
	expectBlock(second, 9, 4, -1, "minecraft:lapis_block");
	expectBlock(second, 10, 5, -1, "minecraft:gold_block");
	EXPECT_EQ(3, voxelutil::countVoxels(*second->volume()));
}

TEST_F(SchematicFormatTest, testLoadVikingIsland) {
	// https://www.planetminecraft.com/project/viking-island-4911284/
	testLoad("viking_island.schematic");
}

// no version and no palette - only the block ids, x is running fastest, then z, then y
static bool writeLegacySchematic(const io::ArchivePtr &archive, const core::String &filename, int blockCount) {
	core::Buffer<int8_t> blocks;
	blocks.resize(blockCount);
	blocks.fill(0);
	blocks[0] = 1; // stone at 0:0:0
	blocks[blockCount - 1] = (int8_t)(uint8_t)155; // quartz at 1:2:3 if all 24 blocks are there
	priv::NBTCompound compound;
	compound.put("Width", (int16_t)2);
	compound.put("Height", (int16_t)3);
	compound.put("Length", (int16_t)4);
	compound.put("Materials", priv::NamedBinaryTag("Alpha"));
	compound.put("Blocks", priv::NamedBinaryTag(core::move(blocks)));
	core::ScopedPtr<io::SeekableWriteStream> stream(archive->writeStream(filename));
	if (!stream) {
		return false;
	}
	io::ZipWriteStream zipStream(*stream);
	return priv::NamedBinaryTag::write(priv::NamedBinaryTag(core::move(compound)), "Schematic", zipStream);
}

TEST_F(SchematicFormatTest, testLoadLegacySchematic) {
	const core::String filename = "minecraft-legacy.schematic";
	const io::ArchivePtr &archive = helper_archive();
	ASSERT_TRUE(writeLegacySchematic(archive, filename, 2 * 3 * 4));

	SchematicFormat f;
	scenegraph::SceneGraph sceneGraph;
	ASSERT_TRUE(f.load(filename, archive, sceneGraph, testLoadCtx));
	const scenegraph::SceneGraphNode *node = sceneGraph.firstModelNode();
	ASSERT_NE(nullptr, node);
	const voxel::RawVolume *volume = node->volume();
	EXPECT_EQ(voxel::Region(0, 0, 0, 1, 2, 3), volume->region());
	EXPECT_EQ(2, voxelutil::countVoxels(*volume));
	EXPECT_EQ(1, volume->voxel(0, 0, 0).getColor());
	EXPECT_EQ(155, volume->voxel(1, 2, 3).getColor());
}

TEST_F(SchematicFormatTest, testLoadLegacySchematicNotEnoughBlocks) {
	const core::String filename = "minecraft-legacy-short.schematic";
	const io::ArchivePtr &archive = helper_archive();
	ASSERT_TRUE(writeLegacySchematic(archive, filename, 2 * 3 * 4 - 1));

	SchematicFormat f;
	scenegraph::SceneGraph sceneGraph;
	EXPECT_FALSE(f.load(filename, archive, sceneGraph, testLoadCtx));
}

TEST_F(SchematicFormatTest, testLoadStructory) {
	// https://www.planetminecraft.com/data-pack/structory/
	testLoad("brick_chimney_1.nbt");
}

TEST_F(SchematicFormatTest, testLoadAxiom) {
	testLoad("schematic.bp");
}

TEST_F(SchematicFormatTest, testSaveSmallVoxel) {
	SchematicFormat f;
	util::ScopedVarChange scoped(cfg::VoxformatMerge, "true");
	core::String filename = "minecraft-smallvolumesavetest.schematic";
	SCOPED_TRACE(filename.c_str());
	int mins = 0;
	int maxs = 3;
	const voxel::Region region(mins, maxs);
	voxel::RawVolume original(region);

	original.setVoxel(mins, mins, mins, voxel::createVoxel(voxel::VoxelType::Generic, 1));
	original.setVoxel(maxs, maxs, maxs, voxel::createVoxel(voxel::VoxelType::Generic, 2));
	original.setVoxel(region.getCenter(), voxel::createVoxel(voxel::VoxelType::Generic, 2));

	palette::Palette pal;
	pal.minecraft();

	scenegraph::SceneGraph sceneGraph;
	io::ArchivePtr archive = helper_archive();
	{
		scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
		node.setUnownedVolume(&original);
		node.setPalette(pal);
		sceneGraph.emplace(core::move(node));
		ASSERT_TRUE(f.save(sceneGraph, filename, archive, testSaveCtx)) << "Could not save the scene graph";
	}

	scenegraph::SceneGraph sceneGraphLoad;
	ASSERT_TRUE(f.load(filename, archive, sceneGraphLoad, testLoadCtx)) << "Failed to load the scene grpah";
	voxel::sceneGraphComparator(sceneGraph, sceneGraphLoad, voxel::ValidateFlags::All, 0.001f);
}

} // namespace voxelformat
