/**
 * @file
 */

#include "AbstractFormatTest.h"
#include "voxelformat/private/binvox/BinVoxFormat.h"
#include "voxelformat/private/commandconquer/VXLFormat.h"
#include "voxelformat/private/cubeworld/CubFormat.h"
#include "voxelformat/private/goxel/GoxFormat.h"
#include "voxelformat/private/image/PNGFormat.h"
#include "voxelformat/private/magicavoxel/VoxFormat.h"
#include "voxelformat/private/mesh/GLTFFormat.h"
#include "voxelformat/private/mesh/OBJFormat.h"
#include "voxelformat/private/mesh/STLFormat.h"
#include "voxelformat/private/qubicle/QBCLFormat.h"
#include "voxelformat/private/qubicle/QBFormat.h"
#include "voxelformat/private/qubicle/QBTFormat.h"
#include "voxelformat/private/sandbox/VXMFormat.h"
#include "voxelformat/private/sandbox/VXRFormat.h"
#include "voxelformat/private/slab6/KV6Format.h"
#include "voxelformat/private/slab6/KVXFormat.h"
#include "voxelformat/private/slab6/SLAB6VoxFormat.h"
#include "voxelformat/private/sproxel/SproxelFormat.h"
#include "voxelformat/private/vengi/VENGIFormat.h"
#include "voxelformat/private/voxelmax/VMaxFormat.h"
#include "voxelformat/tests/TestHelper.h"

namespace voxelformat {

class ConvertTest : public AbstractFormatTest {};

TEST_F(ConvertTest, testVoxToVXMPalette) {
	VoxFormat src;
	VXMFormat target;
	const voxel::ValidateFlags flags = voxel::ValidateFlags::All & ~(voxel::ValidateFlags::Palette);
	testFirstAndLastPaletteIndexConversion(src, "palette-in.vox", target, "palette-check.vxm", flags);
}

TEST_F(ConvertTest, testVoxToSLAB6VoxPalette) {
	VoxFormat src;
	SLAB6VoxFormat target;
	const voxel::ValidateFlags flags = voxel::ValidateFlags::All & ~(voxel::ValidateFlags::Palette);
	testFirstAndLastPaletteIndexConversion(src, "palette-in.vox", target, "palette-check.vox", flags);
}

TEST_F(ConvertTest, testVoxToVXM) {
	VoxFormat src;
	VXMFormat target;
	// vxm can't store transforms (translation/rotation/scale) - only the voxel data and pivot.
	const voxel::ValidateFlags flags =
		voxel::ValidateFlags::All & ~(voxel::ValidateFlags::Palette | voxel::ValidateFlags::Translation |
									  voxel::ValidateFlags::Animations | voxel::ValidateFlags::Scale);
	testLoadSaveAndLoadSceneGraph("robo.vox", src, "convert-robo.vxm", target, flags);
}

TEST_F(ConvertTest, testQbToVox) {
	QBFormat src;
	VoxFormat target;
	// qubicle doesn't store all colors in the palette - but only the used colors - that's why the amount might differ
	const voxel::ValidateFlags flags = voxel::ValidateFlags::All & ~voxel::ValidateFlags::Palette;
	testLoadSaveAndLoadSceneGraph("chr_knight.qb", src, "convert-chr_knight.vox", target, flags, 0.004f);
}

TEST_F(ConvertTest, testVengiToVXL) {
	VENGIFormat src;
	VXLFormat target;
	const voxel::ValidateFlags flags = voxel::ValidateFlags::All & ~voxel::ValidateFlags::Palette;
	testLoadSaveAndLoadSceneGraph("bat_anim.vengi", src, "convert-bat_anim.vxl", target, flags);
}

TEST_F(ConvertTest, testVoxToQb) {
	VoxFormat src;
	QBFormat target;
	// qubicle doesn't store all colors in the palette - but only the used colors - that's why the amount might differ
	const voxel::ValidateFlags flags = voxel::ValidateFlags::All & ~voxel::ValidateFlags::Palette;
	testLoadSaveAndLoadSceneGraph("robo.vox", src, "convert-robo.qb", target, flags);
}

TEST_F(ConvertTest, testVoxToVox) {
	VoxFormat src;
	VoxFormat target;
	testLoadSaveAndLoadSceneGraph("robo.vox", src, "convert-robo.vox", target);
}

TEST_F(ConvertTest, testVoxToVMax) {
	VoxFormat src;
	VMaxFormat target;
	const voxel::ValidateFlags flags = voxel::ValidateFlags::All & ~voxel::ValidateFlags::Palette;
	testLoadSaveAndLoadSceneGraph("robo.vox", src, "convert-robo.vmax.zip", target, flags);
}

TEST_F(ConvertTest, testQbToBinvox) {
	QBFormat src;
	BinVoxFormat target;
	// binvox doesn't have colors and is a single volume format (no need to check transforms)
	const voxel::ValidateFlags flags = voxel::ValidateFlags::None;
	testConvert("chr_knight.qb", src, "convert-chr_knight.binvox", target, flags);
}

TEST_F(ConvertTest, testQbToSTL) {
	QBFormat src;
	STLFormat target;
	// stl doesn't have colors and is a single volume format (no need to check transforms)
	const voxel::ValidateFlags flags = voxel::ValidateFlags::None;
	testConvert("chr_knight.qb", src, "convert-chr_knight.stl", target, flags);
}

TEST_F(ConvertTest, testQbToOBJ) {
	QBFormat src;
	OBJFormat target;
	// the palette size is reduced here to the real amount of used colors
	const voxel::ValidateFlags flags =
		(voxel::ValidateFlags::All | voxel::ValidateFlags::IgnoreHollow) & ~(voxel::ValidateFlags::Palette);
	testLoadSaveAndLoadSceneGraph("chr_knight.qb", src, "convert-chr_knight.obj", target, flags, 0.014f);
}

TEST_F(ConvertTest, testBinvoxToQb) {
	BinVoxFormat src;
	QBFormat target;
	// qubicle doesn't store all colors in the palette - but only the used colors - that's why the amount might differ
	const voxel::ValidateFlags flags = voxel::ValidateFlags::All & ~voxel::ValidateFlags::Palette;
	testLoadSaveAndLoadSceneGraph("test.binvox", src, "convert-test.qb", target, flags);
}

TEST_F(ConvertTest, testVXLToQb) {
	VXLFormat src;
	QBFormat target;
	// qubicle doesn't store all colors in the palette - but only the used colors - that's why the amount might differ
	const voxel::ValidateFlags flags =
		(voxel::ValidateFlags::All & ~(voxel::ValidateFlags::Palette | voxel::ValidateFlags::Pivot)) |
		voxel::ValidateFlags::OccupiedExact;
	testLoadSaveAndLoadSceneGraph("rgb.vxl", src, "convert-rgb.qb", target, flags);
}

TEST_F(ConvertTest, testQbToQbt) {
	QBFormat src;
	QBTFormat target;
	// qubicle doesn't store all colors in the palette - but only the used colors - that's why the amount might differ
	const voxel::ValidateFlags flags = voxel::ValidateFlags::All & ~(voxel::ValidateFlags::Palette | voxel::ValidateFlags::SceneGraphModelsParent);
	testLoadSaveAndLoadSceneGraph("chr_knight.qb", src, "convert-chr_knight.qbt", target, flags);
}

TEST_F(ConvertTest, testQbToPng) {
	QBFormat src;
	PNGFormat target;
	// PNG stores RGBA pixels and reconstructs palette from slices on load
	// transparent voxels are lost (PNG skips alpha=0 pixels)
	const voxel::ValidateFlags flags = voxel::ValidateFlags::Color | voxel::ValidateFlags::IgnoreHollow;
	testConvert("rgb.qb", src, "convertqbtopng-rgb.png", target, flags, 0.72f);
}

TEST_F(ConvertTest, testQbToSproxel) {
	QBFormat src;
	SproxelFormat target;
	// sproxel csv can't store transforms - only the voxel data.
	const voxel::ValidateFlags flags = voxel::ValidateFlags::Color;
	testConvert("chr_knight.qb", src, "convert-chr_knight.csv", target, flags);
}

TEST_F(ConvertTest, testSproxelToQb) {
	SproxelFormat src;
	QBFormat target;
	// qubicle doesn't store all colors in the palette - but only the used colors - that's why the amount might differ
	const voxel::ValidateFlags flags = voxel::ValidateFlags::All & ~voxel::ValidateFlags::Palette;
	testLoadSaveAndLoadSceneGraph("rgb.csv", src, "convert-rgb.qb", target, flags);
}

TEST_F(ConvertTest, testQbToQb) {
	QBFormat src;
	QBFormat target;
	testLoadSaveAndLoadSceneGraph("chr_knight.qb", src, "convert-chr_knight.qb", target);
}

TEST_F(ConvertTest, testQbToCub) {
	QBFormat src;
	CubFormat target;
	// order of colors in palette differs and cub is a single volume format
	const voxel::ValidateFlags flags = voxel::ValidateFlags::AllPaletteColorOrderDiffers & ~(voxel::ValidateFlags::SceneGraphModels);
	testConvert("chr_knight.qb", src, "convert-chr_knight.cub", target, flags);
}

TEST_F(ConvertTest, testCubToQb) {
	CubFormat src;
	QBFormat target;
	// qb doesn't build a palette yet
	const voxel::ValidateFlags flags = voxel::ValidateFlags::All & ~(voxel::ValidateFlags::Palette);
	testLoadSaveAndLoadSceneGraph("rgb.cub", src, "convert-rgb.qb", target, flags);
}

TEST_F(ConvertTest, testGoxToQb) {
	GoxFormat src;
	QBFormat target;
	// qubicle doesn't store all colors in the palette - but only the used colors - that's why the amount might differ
	const voxel::ValidateFlags flags = voxel::ValidateFlags::All & ~voxel::ValidateFlags::Palette;
	testLoadSaveAndLoadSceneGraph("test.gox", src, "convert-test.qb", target, flags);
}

TEST_F(ConvertTest, testQBCLToQb) {
	QBCLFormat src;
	QBFormat target;
	// QB bakes the pivot into its integer grid origin. Compare world cells instead of translation.
	// the palette order depends on the order that we visited the voxels - as we are writing rgba values here
	const voxel::ValidateFlags flags =
		(voxel::ValidateFlags::All & ~(voxel::ValidateFlags::Transform | voxel::ValidateFlags::Palette | voxel::ValidateFlags::SceneGraphModelsParent)) |
		voxel::ValidateFlags::PaletteColorOrderDiffers | voxel::ValidateFlags::OccupiedExact;
	testLoadSaveAndLoadSceneGraph("qubicle.qbcl", src, "convert-qubicle.qb", target, flags);
}

TEST_F(ConvertTest, testQbtToQb) {
	QBTFormat src;
	QBFormat target;
	// QB bakes the pivot into its integer grid origin. Compare world cells instead of translation.
	// the palette order depends on the order that we visited the voxels - as we are writing rgba values here
	const voxel::ValidateFlags flags =
		(voxel::ValidateFlags::All & ~(voxel::ValidateFlags::Transform | voxel::ValidateFlags::Palette | voxel::ValidateFlags::SceneGraphModelsParent)) |
		voxel::ValidateFlags::PaletteColorOrderDiffers | voxel::ValidateFlags::OccupiedExact;
	testLoadSaveAndLoadSceneGraph("qubicle.qbt", src, "convert-qubicle.qb", target, flags);
}

TEST_F(ConvertTest, testKV6ToQb) {
	KV6Format src;
	QBFormat target;
	// qubicle doesn't store all colors in the palette - but only the used colors - that's why the amount might differ
	// QB bakes the pivot into the grid origin; compare occupied world cells.
	const voxel::ValidateFlags flags =
		(voxel::ValidateFlags::AllPaletteMinMatchingColors & ~voxel::ValidateFlags::Transform) |
		voxel::ValidateFlags::OccupiedExact;
	testLoadSaveAndLoadSceneGraph("test.kv6", src, "convert-test.qb", target, flags);
}

TEST_F(ConvertTest, testQbToVXR) {
	QBFormat src;
	VXRFormat target;
	// qubicle doesn't store all colors in the palette - but only the used colors - that's why the amount might differ
	// qb doesn't store a pivot
	const voxel::ValidateFlags flags =
		voxel::ValidateFlags::All & ~(voxel::ValidateFlags::Pivot | voxel::ValidateFlags::Palette | voxel::ValidateFlags::SceneGraphModelsParent);
	testLoadSaveAndLoadSceneGraph("robo.qb", src, "convert-robo.vxr", target, flags);
}

TEST_F(ConvertTest, testQbToQBCL) {
	QBFormat src;
	QBCLFormat target;
	const voxel::ValidateFlags flags =
		voxel::ValidateFlags::All & ~(voxel::ValidateFlags::Palette | voxel::ValidateFlags::PaletteColorOrderDiffers);
	testLoadSaveAndLoadSceneGraph("rgb.qb", src, "convert-rgb.qbcl", target, flags);
}

TEST_F(ConvertTest, testQbToVXM) {
	QBFormat src;
	VXMFormat target;
	// qubicle doesn't store all colors in the palette - but only the used colors - that's why the amount might differ
	// vxm doesn't store the position - this is handled in vxr/vxa - so it's ok here to skip the translation check
	// qb doesn't store the pivot
	const voxel::ValidateFlags flags =
		voxel::ValidateFlags::All &
		~(voxel::ValidateFlags::Translation | voxel::ValidateFlags::Animations | voxel::ValidateFlags::Pivot | voxel::ValidateFlags::Palette);
	testLoadSaveAndLoadSceneGraph("chr_knight.qb", src, "convert-chr_knight.vxm", target, flags);
}

TEST_F(ConvertTest, testQbToVXL) {
	QBFormat src;
	VXLFormat target;
	// qubicle doesn't store all colors in the palette - but only the used colors - that's why the amount might differ
	const voxel::ValidateFlags flags =
		(voxel::ValidateFlags::All & ~(voxel::ValidateFlags::Palette | voxel::ValidateFlags::Pivot)) |
		voxel::ValidateFlags::OccupiedExact;
	testLoadSaveAndLoadSceneGraph("chr_knight.qb", src, "convert-chr_knight.vxl", target, flags);
}

TEST_F(ConvertTest, testQBCLToQBCL) {
	QBCLFormat src;
	QBCLFormat target;
	const voxel::ValidateFlags flags = voxel::ValidateFlags::All | voxel::ValidateFlags::SceneGraphHierarchy;
	testLoadSaveAndLoadSceneGraph("chr_knight.qbcl", src, "convert-chr_knight.qbcl", target, flags);
}

TEST_F(ConvertTest, testVengiToQBCLKnight) {
	VENGIFormat src;
	QBCLFormat target;
	const io::ArchivePtr archive = helper_filesystemarchive();
	scenegraph::SceneGraph expected;
	ASSERT_TRUE(src.load("chr_knight2.vengi", archive, expected, testLoadCtx));
	ASSERT_TRUE(target.save(expected, "convert-chr_knight2.qbcl", archive, testSaveCtx));
	const scenegraph::SceneGraphNode *group = expected.findNodeByName("chr_knight2");
	ASSERT_NE(nullptr, group);
	ASSERT_TRUE(group->isGroupNode());
	// QBCL stores the model hierarchy directly below its project root.
	ASSERT_TRUE(expected.removeNode(group->id(), false));
	expected.updateTransforms();
	scenegraph::SceneGraph loaded;
	ASSERT_TRUE(target.load("convert-chr_knight2.qbcl", archive, loaded, testLoadCtx));
	const voxel::ValidateFlags flags =
		voxel::ValidateFlags::Color | voxel::ValidateFlags::Pivot | voxel::ValidateFlags::SceneGraphModels |
		voxel::ValidateFlags::SceneGraphHierarchy;
	voxel::sceneGraphComparator(expected, loaded, flags);
}

TEST_F(ConvertTest, testVengiToVengiKnight) {
	VENGIFormat src;
	VENGIFormat target;
	const voxel::ValidateFlags flags = voxel::ValidateFlags::All | voxel::ValidateFlags::SceneGraphHierarchy;
	testConvert("chr_knight2.vengi", src, "convert-chr_knight2.vengi", target, flags);
}

TEST_F(ConvertTest, testVXMToQb) {
	VXMFormat src;
	QBFormat target;
	// the palette color amount differs, because qubicle is a rgba format and only stores used colors
	// QB bakes the pivot into the grid origin; compare occupied world cells.
	const voxel::ValidateFlags flags =
		(voxel::ValidateFlags::All & ~(voxel::ValidateFlags::Transform | voxel::ValidateFlags::Palette)) |
		voxel::ValidateFlags::OccupiedExact;
	testLoadSaveAndLoadSceneGraph("test.vxm", src, "convert-test.qb", target, flags);
}

TEST_F(ConvertTest, testVXRToQb) {
	VXRFormat src;
	QBFormat target;
	// qubicle doesn't store all colors in the palette - but only the used colors - that's why the amount might differ
	// qb doesn't store a pivot
	// qb doesn't allow animations
	// qb stores translation as integer, vxr as float
	const voxel::ValidateFlags flags =
		voxel::ValidateFlags::All & ~(voxel::ValidateFlags::Pivot | voxel::ValidateFlags::Palette |
									  voxel::ValidateFlags::Animations | voxel::ValidateFlags::Translation);
	testLoadSaveAndLoadSceneGraph("e2de1723/e2de1723.vxr", src, "convert-e2de1723.qb", target, flags);
}

TEST_F(ConvertTest, testKVXToQb) {
	KVXFormat src;
	QBFormat target;
	// QB bakes the pivot into the grid origin; compare occupied world cells.
	const voxel::ValidateFlags flags =
		(voxel::ValidateFlags::All & ~(voxel::ValidateFlags::Transform | voxel::ValidateFlags::Palette)) |
		voxel::ValidateFlags::OccupiedExact;
	testConvert("test.kvx", src, "convert-test.qb", target, flags);
}

TEST_F(ConvertTest, testLoadRGBSmallVoxToQb) {
	testRGBSmallSaveLoad("rgb_small.vox", "test.qb");
}

TEST_F(ConvertTest, testLoadRGBSmallVoxToXRaw) {
	testRGBSmallSaveLoad("rgb_small.vox", "test.xraw");
}

TEST_F(ConvertTest, testLoadRGBSmallQbToVox) {
	testRGBSmallSaveLoad("rgb_small.qb", "test.vox");
}

TEST_F(ConvertTest, testLoadRGBSmallQbTo3ZH) {
	testRGBSmallSaveLoad("rgb_small.qb", "test.3zh");
}

TEST_F(ConvertTest, testLoadRGBSmallVoxToQbcl) {
	testRGBSmallSaveLoad("rgb_small.vox", "test.qbcl");
}

TEST_F(ConvertTest, testLoadRGBSmallQbclToVox) {
	testRGBSmallSaveLoad("rgb_small.qbcl", "test.vox");
}

TEST_F(ConvertTest, testVXLToVXR) {
	VXLFormat src;
	VXRFormat target;
	// the palette of vxm contains one transparent entry that is used to indicate empty voxels - thus the palette has
	// one entry less
	const voxel::ValidateFlags flags =
		(voxel::ValidateFlags::All &
		 ~(voxel::ValidateFlags::Pivot | voxel::ValidateFlags::Palette | voxel::ValidateFlags::SceneGraphModelsParent)) |
		voxel::ValidateFlags::OccupiedExact;
	testLoadSaveAndLoadSceneGraph("cc.vxl", src, "convert-cc.vxr", target, flags);
}

TEST_F(ConvertTest, testKV6ToKV6) {
	KV6Format src;
	KV6Format target;
	const voxel::ValidateFlags flags =
		voxel::ValidateFlags::AllPaletteMinMatchingColors | voxel::ValidateFlags::OccupiedExact;
	testConvert("test.kv6", src, "convert-test.kv6", target, flags);
}

TEST_F(ConvertTest, testKV6ToKV62) {
	KV6Format src;
	KV6Format target;
	const voxel::ValidateFlags flags =
		voxel::ValidateFlags::AllPaletteMinMatchingColors | voxel::ValidateFlags::OccupiedExact;
	testConvert("test2.kv6", src, "convert-test2.kv6", target, flags);
}

TEST_F(ConvertTest, testQBToSLAB6Vox) {
	SLAB6VoxFormat src;
	SLAB6VoxFormat target;
	const voxel::ValidateFlags flags = voxel::ValidateFlags::All;
	testConvert("slab6_vox_test.vox", src, "convert-slab6_vox_test.vox", target, flags);
}

TEST_F(ConvertTest, testQBToKV6) {
	QBFormat src;
	KV6Format target;
	const voxel::ValidateFlags flags = voxel::ValidateFlags::AllPaletteMinMatchingColors |
									  voxel::ValidateFlags::IgnoreHollow | voxel::ValidateFlags::OccupiedDestSubset;
	testConvert("kvx_save.qb", src, "convert-kvx_save.kv6", target, flags);
}

TEST_F(ConvertTest, testVengiToKV6) {
	VENGIFormat src;
	KV6Format target;
	const voxel::ValidateFlags flags = voxel::ValidateFlags::AllPaletteColorsScaled;
	testConvert("testkv6-multiple-slots.vengi", src, "vengi-to-kv6-broken.kv6", target, flags, 4.0f);
}

TEST_F(ConvertTest, testKVXToKV6) {
	KVXFormat src;
	KV6Format target;
	const voxel::ValidateFlags flags = voxel::ValidateFlags::AllPaletteMinMatchingColors |
									  voxel::ValidateFlags::IgnoreHollow | voxel::ValidateFlags::OccupiedDestSubset;
	testConvert("test.kvx", src, "convert-test.kv6", target, flags, 0.026f);
}

TEST_F(ConvertTest, testKVXToKV6ChrKnight) {
	KVXFormat f1;
	KV6Format f2;
	voxel::ValidateFlags flags = voxel::ValidateFlags::All & ~voxel::ValidateFlags::Pivot;
	testConvertSceneGraph("slab6_vox_test.kvx", f1, "slab6_vox_test.kv6", f2, flags);
}

TEST_F(ConvertTest, testQBChrKnightToKV6) {
	QBFormat src;
	KV6Format target;
	const voxel::ValidateFlags flags =
		(voxel::ValidateFlags::AllPaletteMinMatchingColors | voxel::ValidateFlags::IgnoreHollow | voxel::ValidateFlags::PaletteColorsScaled) & ~(voxel::ValidateFlags::SceneGraphModels);
	testConvert("chr_knight.qb", src, "convert-chr_knight.kv6", target, flags, 4);
}

TEST_F(ConvertTest, testQBToKVX) {
	QBFormat src;
	KVXFormat target;
	const voxel::ValidateFlags flags =
		((voxel::ValidateFlags::AllPaletteMinMatchingColors | voxel::ValidateFlags::IgnoreHollow) &
		 ~voxel::ValidateFlags::Pivot) |
		voxel::ValidateFlags::OccupiedDestSubset;
	testConvert("kvx_save.qb", src, "convert-kvx_save.kvx", target, flags);
}

TEST_F(ConvertTest, testQBChrKnightToKVX) {
	QBFormat src;
	KVXFormat target;
	// KVX has all colors in the palette set - and thus the color amount doesn't match
	const voxel::ValidateFlags flags = (voxel::ValidateFlags::All | voxel::ValidateFlags::IgnoreHollow) &
									   ~(voxel::ValidateFlags::Palette | voxel::ValidateFlags::SceneGraphModels);
	testConvert("chr_knight.qb", src, "convert-chr_knight.kvx", target, flags);
}

TEST_F(ConvertTest, testKVXToKVX) {
	KVXFormat src;
	KVXFormat target;
	const voxel::ValidateFlags flags = ((voxel::ValidateFlags::All | voxel::ValidateFlags::IgnoreHollow) &
									   ~(voxel::ValidateFlags::Palette)) |
									  voxel::ValidateFlags::OccupiedDestSubset;
	testConvert("test.kvx", src, "convert-test.kvx", target, flags);
}

TEST_F(ConvertTest, testVengiToKVX) {
	VENGIFormat src;
	KVXFormat target;
	const voxel::ValidateFlags flags = voxel::ValidateFlags::AllPaletteColorsScaled;
	testConvert("testkv6-multiple-slots.vengi", src, "vengi-to-kvx-broken.kvx", target, flags, 4.0f);
}

// TODO: VOXELFORMAT: one color is missing - likely an interior-only color lost because KV6 only stores surface voxels
TEST_F(ConvertTest, testVoxToKV6) {
	VoxFormat src;
	KV6Format target;
	// KV6 stores placement as a pivot only. VOX keeps AABB offset in translation
	// (pivot 0); save bakes that into the KV6 pivot, so neither T nor pivot match.
	const voxel::ValidateFlags flags =
		(voxel::ValidateFlags::AllPaletteMinMatchingColors & ~voxel::ValidateFlags::Translation &
		 ~voxel::ValidateFlags::Pivot & ~voxel::ValidateFlags::Animations) |
		voxel::ValidateFlags::OccupiedDestSubset;
	testConvert("vox-to-kv6-broken.vox", src, "vox-to-kv6-broken.kv6", target, flags);
}

// GLTF is a mesh format - voxelization introduces boundary differences
TEST_F(ConvertTest, testGLTFToGLTF) {
	GLTFFormat src;
	GLTFFormat target;
	const voxel::ValidateFlags flags = voxel::ValidateFlags::Mesh & ~voxel::ValidateFlags::Pivot;
	testLoadSaveAndLoadSceneGraph("glTF/BoxAnimated.glb", src, "convert-BoxAnimated2.glb", target, flags);
}

// VXM doesn't store translation - that's handled by VXR/VXA
TEST_F(ConvertTest, testVoxToVXR) {
	VoxFormat src;
	VXMFormat target;
	const voxel::ValidateFlags flags =
		voxel::ValidateFlags::All & ~(voxel::ValidateFlags::Translation | voxel::ValidateFlags::Animations);
	testLoadSaveAndLoadSceneGraph("robo.vox", src, "convert-robo.vxr", target, flags);
}

TEST_F(ConvertTest, testQbToGox) {
	QBFormat src;
	GoxFormat target;
	// qubicle doesn't store all colors in the palette - but only the used colors - that's why the amount might differ
	const voxel::ValidateFlags flags = voxel::ValidateFlags::All & ~voxel::ValidateFlags::Palette;
	testLoadSaveAndLoadSceneGraph("chr_knight.qb", src, "convert-chr_knight.gox", target, flags);
}

// GLTF is a mesh format - pivot is not preserved in the round-trip
TEST_F(ConvertTest, testVengiToGLTF) {
	VENGIFormat src;
	GLTFFormat target;
	const voxel::ValidateFlags flags = voxel::ValidateFlags::Mesh & ~voxel::ValidateFlags::Pivot;
	testLoadSaveAndLoadSceneGraph("bat_anim.vengi", src, "convert-bat_anim.gltf", target, flags);
}

TEST_F(ConvertTest, testVengiToVox) {
	VENGIFormat src;
	VoxFormat target;
	const voxel::ValidateFlags flags = voxel::ValidateFlags::Color | voxel::ValidateFlags::Scale |
									   voxel::ValidateFlags::SceneGraphModels;
	testConvert("minecraft-skin.vengi", src, "minecraft-skin.vox", target, flags);
}

// https://github.com/vengi-voxel/vengi/issues/841
TEST_F(ConvertTest, testVengiToVoxAquarium) {
	VENGIFormat src;
	VoxFormat target;
	// compare merged volumes at world positions to check both transparency and positioning
	// the palette merge across nodes can introduce color quantization error
	const voxel::ValidateFlags flags = voxel::ValidateFlags::Color | voxel::ValidateFlags::SceneGraphHierarchy;
	testConvert("aquarium.vengi", src, "convert-aquarium.vox", target, flags, 0.84f);
}

// https://github.com/vengi-voxel/vengi/issues/746
// https://github.com/vengi-voxel/vengi/issues/670
TEST_F(ConvertTest, testVXLToVox) {
	VXLFormat src;
	VoxFormat target;
	// VXL uses pivot-based transforms while VOX uses lower-corner-based transforms,
	// so per-node translation comparison won't match. We validate the merged result instead.
	const voxel::ValidateFlags flags = voxel::ValidateFlags::Color | voxel::ValidateFlags::SceneGraphModels;
	testConvert("cc.vxl", src, "convert-cc.vox", target, flags);
}

TEST_F(ConvertTest, testConvertMaterialVengiToVox) {
	scenegraph::SceneGraph sceneGraph;
	testMaterial(sceneGraph, "test_material_to_vengi.vox");
}

TEST_F(ConvertTest, testConvertMaterialVengiToGLTF) {
	scenegraph::SceneGraph sceneGraph;
	testMaterial(sceneGraph, "test_material.gltf");
}

} // namespace voxelformat
