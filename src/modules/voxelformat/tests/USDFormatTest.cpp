/**
 * @file
 */

#include "AbstractFormatTest.h"
#include "core/ConfigVar.h"
#include "core/ScopedPtr.h"
#include "core/StringUtil.h"
#include "image/Image.h"
#include "io/MemoryArchive.h"
#include "io/ZipArchive.h"
#include "palette/Palette.h"
#include "scenegraph/SceneGraph.h"
#include "scenegraph/SceneGraphTransform.h"
#include "util/VarUtil.h"
#include "voxel/SurfaceExtractor.h"
#include "voxelformat/VolumeFormat.h"
#include "voxelutil/VolumeCropper.h"

namespace voxelformat {

class USDFormatTest : public AbstractFormatTest {};

TEST_F(USDFormatTest, testLoadSkinAnimation) {
	scenegraph::SceneGraph scene;
	testLoad(scene, "usd-skin.usda");
	const scenegraph::SceneGraphNode *node = scene.firstModelNode();
	ASSERT_NE(nullptr, node);
	EXPECT_EQ(core::String("Panel Bone"), node->name());
	const float first = scene.transformForFrame(*node, 0).worldTranslation().x;
	EXPECT_FLOAT_EQ(3.0f, scene.transformForFrame(*node, 12).worldTranslation().x - first);
	EXPECT_FLOAT_EQ(6.0f, scene.transformForFrame(*node, 24).worldTranslation().x - first);
}

TEST_F(USDFormatTest, testLoadRelativeReference) {
	scenegraph::SceneGraph scene;
	testLoad(scene, "usd-reference.usda");
	const scenegraph::SceneGraphNode *node = scene.firstModelNode();
	ASSERT_NE(nullptr, node);
	EXPECT_EQ(core::String("Reference panel"), node->name());
	const math::Vec3f position = node->transform(0).worldTranslation();
	EXPECT_FLOAT_EQ(8.0f, position.x);
	// The upward-facing polygon fills the voxel immediately below its surface.
	EXPECT_FLOAT_EQ(4.0f, position.y);
	EXPECT_FLOAT_EQ(-2.0f, position.z);
	EXPECT_EQ(color::RGBA(255, 0, 0), node->palette().color(0));
	EXPECT_FLOAT_EQ(11.0f, scene.transformForFrame(*node, 12).worldTranslation().x);
	EXPECT_FLOAT_EQ(14.0f, scene.transformForFrame(*node, 24).worldTranslation().x);

	const io::ArchivePtr archive = io::openMemoryArchive();
	const char *filename = "animated.usdz";
	ASSERT_TRUE(saveFormat(scene, filename, nullptr, archive, testSaveCtx));
	scenegraph::SceneGraph restored;
	io::FileDescription desc;
	desc.set(filename);
	ASSERT_TRUE(loadFormat(desc, archive, restored, testLoadCtx));
	const scenegraph::SceneGraphNode *restoredNode = restored.firstModelNode();
	ASSERT_NE(nullptr, restoredNode);
	const float firstX = restored.transformForFrame(*restoredNode, 0).worldTranslation().x;
	EXPECT_FLOAT_EQ(3.0f, restored.transformForFrame(*restoredNode, 12).worldTranslation().x - firstX);
	EXPECT_FLOAT_EQ(6.0f, restored.transformForFrame(*restoredNode, 24).worldTranslation().x - firstX);
}

TEST_F(USDFormatTest, testLoadRelativeLayerFromMemoryArchive) {
	const io::ArchivePtr disk = helper_filesystemarchive();
	const io::ArchivePtr archive = io::openMemoryArchive();
	for (const char *name : {"usd-reference.usda", "usd-mesh.usda"}) {
		core::ScopedPtr<io::SeekableReadStream> stream(disk->readStream(name));
		ASSERT_TRUE(stream);
		ASSERT_TRUE(archive->write(core::string::path("nested", name), *stream));
	}
	scenegraph::SceneGraph scene;
	io::FileDescription desc;
	desc.set("nested/usd-reference.usda");
	ASSERT_TRUE(loadFormat(desc, archive, scene, testLoadCtx));
	const scenegraph::SceneGraphNode *node = scene.firstModelNode();
	ASSERT_NE(nullptr, node);
	EXPECT_EQ(core::String("Reference panel"), node->name());
	EXPECT_FLOAT_EQ(14.0f, scene.transformForFrame(*node, 24).worldTranslation().x);
}

TEST_F(USDFormatTest, testRoundTrip) {
	scenegraph::SceneGraph source;
	testLoad(source, "cube.vengi");
	const scenegraph::SceneGraphNode *sourceNode = source.firstModelNode();
	ASSERT_NE(nullptr, sourceNode);
	math::Vec3i sourceMins, sourceMaxs;
	ASSERT_TRUE(voxelutil::computeSolidBounds(sourceNode->volume(), sourceMins, sourceMaxs));
	const io::ArchivePtr archive = io::openMemoryArchive();
	const char *const filenames[] = {"cube.usd", "cube.usda", "cube.usdc", "cube.usdz"};
	for (const char *filename : filenames) {
		SCOPED_TRACE(filename);
		ASSERT_TRUE(saveFormat(source, filename, nullptr, archive, testSaveCtx));
		scenegraph::SceneGraph result;
		io::FileDescription desc;
		desc.set(filename);
		ASSERT_TRUE(loadFormat(desc, archive, result, testLoadCtx));
		const scenegraph::SceneGraphNode *node = result.firstModelNode();
		ASSERT_NE(nullptr, node);
		EXPECT_EQ(sourceNode->name(), node->name());
		math::Vec3i mins, maxs;
		ASSERT_TRUE(voxelutil::computeSolidBounds(node->volume(), mins, maxs));
		EXPECT_EQ(sourceMaxs - sourceMins, maxs - mins);
	}
}

TEST_F(USDFormatTest, testPreviewMaterialsAndTexture) {
	const io::ArchivePtr disk = helper_filesystemarchive();
	const io::ArchivePtr input = io::openMemoryArchive();
	core::ScopedPtr<io::SeekableReadStream> usd(disk->readStream("usd-materials.usda"));
	ASSERT_TRUE(usd);
	ASSERT_TRUE(input->write("nested/usd-materials.usda", *usd));
	const color::RGBA sampled(13, 78, 162);
	{
		core::ScopedPtr<io::SeekableWriteStream> texture(input->writeStream("nested/palette-nippon.png"));
		ASSERT_TRUE(texture);
		ASSERT_TRUE(image::Image::writePNG(*texture, (const uint8_t *)&sampled, 1, 1, 4));
	}
	io::FileDescription inputDesc;
	inputDesc.set("nested/usd-materials.usda");
	scenegraph::SceneGraph source;
	ASSERT_TRUE(loadFormat(inputDesc, input, source, testLoadCtx));
	const scenegraph::SceneGraphNode *node = source.firstModelNode();
	ASSERT_NE(nullptr, node);
	const color::RGBA red(255, 0, 0);
	const palette::Palette &palette = node->palette();
	const int texturedIdx = palette.getClosestMatch(sampled);
	const int redIdx = palette.getClosestMatch(red);
	ASSERT_GE(texturedIdx, 0);
	ASSERT_GE(redIdx, 0);
	EXPECT_EQ(sampled, palette.color(texturedIdx));
	EXPECT_EQ(red, palette.color(redIdx));
	EXPECT_FLOAT_EQ(0.8f, palette.material(texturedIdx).metal);
	EXPECT_FLOAT_EQ(0.375f, palette.material(texturedIdx).roughness);
	EXPECT_FLOAT_EQ(1.6f, palette.material(texturedIdx).indexOfRefraction);
	EXPECT_FLOAT_EQ(0.75f, palette.material(redIdx).roughness);

	const io::ArchivePtr archive = io::openMemoryArchive();
	const char *filename = "materials.usdz";
	const util::ScopedVarChange mode(cfg::VoxformatMeshMode,
									 core::string::toString((int)voxel::SurfaceExtractionType::GreedyTexture));
	ASSERT_TRUE(saveFormat(source, filename, nullptr, archive, testSaveCtx));
	core::ScopedPtr<io::SeekableReadStream> file(archive->readStream(filename));
	ASSERT_TRUE(file);
	const io::ArchivePtr packaged = io::openZipArchive(file);
	ASSERT_TRUE(packaged);
	io::ArchiveFiles textures;
	packaged->list("*.png", textures);
	EXPECT_FALSE(textures.empty());
	scenegraph::SceneGraph restored;
	io::FileDescription desc;
	desc.set(filename);
	ASSERT_TRUE(loadFormat(desc, archive, restored, testLoadCtx));
	const scenegraph::SceneGraphNode *restoredNode = restored.firstModelNode();
	ASSERT_NE(nullptr, restoredNode);
	const palette::Palette &restoredPalette = restoredNode->palette();
	ASSERT_GE(restoredPalette.getClosestMatch(sampled), 0);
	EXPECT_EQ(sampled, restoredPalette.color(restoredPalette.getClosestMatch(sampled)));
}

} // namespace voxelformat
