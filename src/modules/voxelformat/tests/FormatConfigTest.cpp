/**
 * @file
 */

#include "voxelformat/FormatConfig.h"
#include "core/ConfigVar.h"
#include "core/Var.h"
#include "io/BufferedReadWriteStream.h"
#include "io/FormatDescription.h"
#include "voxelformat/VolumeFormat.h"
#include "voxelformat/private/binvox/BinVoxFormat.h"
#include "voxelformat/private/image/AsepriteFormat.h"
#include "voxelformat/private/image/PNGFormat.h"
#include "voxelformat/private/image/PxoFormat.h"
#include "voxelformat/private/minecraft/SkinFormat.h"
#include "voxelformat/private/magicavoxel/VoxFormat.h"
#include "voxelformat/private/mesh/GLTFFormat.h"
#include "voxelformat/private/mesh/OBJFormat.h"
#include "voxelformat/private/mesh/PLYFormat.h"
#include "voxelformat/private/mesh/STLFormat.h"
#include "voxelformat/private/mesh/ThreeMFFormat.h"
#include "voxelformat/private/minecraft/DatFormat.h"
#include "voxelformat/private/minecraft/MCRFormat.h"
#include "voxelformat/private/minecraft/MCWorldFormat.h"
#include "voxelformat/private/qubicle/QBTFormat.h"
#include <gtest/gtest.h>
#include <string.h>

namespace voxelformat {

class FormatConfigTest : public testing::Test {
protected:
	void SetUp() override {
		FormatConfig::init();
	}
};

TEST_F(FormatConfigTest, testNumericMinMax) {
	const core::VarPtr &voxelSize = core::getVar(cfg::VoxformatVoxelSize);
	EXPECT_EQ("Voxel size", voxelSize->title());
	ASSERT_TRUE(voxelSize->hasMinMax());
	EXPECT_EQ(0, voxelSize->intMinValue());
	EXPECT_EQ(1024, voxelSize->intMaxValue());
}

TEST_F(FormatConfigTest, testPathCvars) {
	const core::VarPtr &palette = core::getVar(cfg::VoxelPalette);
	EXPECT_EQ(core::VarType::Path, palette->type());

	const core::VarPtr &ldraw = core::getVar(cfg::VoxformatLDrawDir);
	EXPECT_EQ(core::VarType::Directory, ldraw->type());

	const core::VarPtr &tex = core::getVar(cfg::VoxformatTexturePath);
	EXPECT_EQ(core::VarType::Directory, tex->type());
}

TEST_F(FormatConfigTest, testFindCVar) {
	const FormatVarMeta *fill = FormatConfig::findVarMeta(cfg::VoxformatFillHollow);
	ASSERT_NE(fill, nullptr);
	EXPECT_NE(0u, fill->flags & FormatCVarFlag_Load);
	EXPECT_EQ(0u, fill->flags & FormatCVarFlag_Save);
	EXPECT_NE(0u, fill->flags & FormatCVarFlag_Mesh);

	const FormatVarMeta *meshMode = FormatConfig::findVarMeta(cfg::VoxformatMeshMode);
	ASSERT_NE(meshMode, nullptr);
	EXPECT_NE(0u, meshMode->flags & FormatCVarFlag_Save);
	EXPECT_NE(0u, meshMode->flags & FormatCVarFlag_Mesh);
	EXPECT_NE(0u, meshMode->flags & FormatCVarFlag_Primary);
	EXPECT_STREQ("Cubes", meshMode->valueTitles[0]);

	EXPECT_EQ(nullptr, FormatConfig::findVarMeta(cfg::VoxelMeshMode));
	EXPECT_EQ(nullptr, FormatConfig::findVarMeta(cfg::VoxelMeshAlloc));
	EXPECT_EQ(nullptr, FormatConfig::findVarMeta("app_version"));
}

TEST_F(FormatConfigTest, testAppliesToMeshSave) {
	const FormatVarMeta *meshMode = FormatConfig::findVarMeta(cfg::VoxformatMeshMode);
	ASSERT_NE(meshMode, nullptr);
	EXPECT_TRUE(FormatConfig::appliesTo(*meshMode, true, GLTFFormat::format()));
	EXPECT_TRUE(FormatConfig::appliesTo(*meshMode, true, OBJFormat::format()));
	EXPECT_FALSE(FormatConfig::appliesTo(*meshMode, false, GLTFFormat::format()));
	EXPECT_FALSE(FormatConfig::appliesTo(*meshMode, true, VoxFormat::format()));
}

TEST_F(FormatConfigTest, testMeshSaveCapabilities) {
	EXPECT_TRUE(FormatConfig::meshSaveSupportsQuads(OBJFormat::format()));
	EXPECT_TRUE(FormatConfig::meshSaveSupportsQuads(PLYFormat::format()));
	EXPECT_FALSE(FormatConfig::meshSaveSupportsQuads(GLTFFormat::format()));
	EXPECT_FALSE(FormatConfig::meshSaveSupportsQuads(STLFormat::format()));

	EXPECT_TRUE(FormatConfig::meshSaveSupportsColor(OBJFormat::format()));
	EXPECT_TRUE(FormatConfig::meshSaveSupportsColor(GLTFFormat::format()));
	EXPECT_FALSE(FormatConfig::meshSaveSupportsColor(STLFormat::format()));
	EXPECT_EQ(FormatConfig::meshSaveSupportsColor(STLFormat::format()),
			  FormatConfig::meshSaveSupportsTexCoords(STLFormat::format()));
	EXPECT_TRUE(FormatConfig::meshSaveSupportsTexCoords(OBJFormat::format()));

	const FormatVarMeta *quads = FormatConfig::findVarMeta(cfg::VoxformatQuads);
	ASSERT_NE(quads, nullptr);
	EXPECT_TRUE(FormatConfig::appliesTo(*quads, true, OBJFormat::format()));
	EXPECT_TRUE(FormatConfig::appliesTo(*quads, true, PLYFormat::format()));
	EXPECT_FALSE(FormatConfig::appliesTo(*quads, true, GLTFFormat::format()));
	EXPECT_FALSE(FormatConfig::appliesTo(*quads, true, STLFormat::format()));

	const FormatVarMeta *withColor = FormatConfig::findVarMeta(cfg::VoxformatWithColor);
	ASSERT_NE(withColor, nullptr);
	EXPECT_TRUE(FormatConfig::appliesTo(*withColor, true, GLTFFormat::format()));
	EXPECT_FALSE(FormatConfig::appliesTo(*withColor, true, STLFormat::format()));

	const core::VarPtr &fixTJunctionsVar = core::getVar(cfg::VoxformatFixTJunctions);
	ASSERT_TRUE(fixTJunctionsVar);
	EXPECT_FALSE(fixTJunctionsVar->boolVal());

	const FormatVarMeta *fixTJunctions = FormatConfig::findVarMeta(cfg::VoxformatFixTJunctions);
	ASSERT_NE(fixTJunctions, nullptr);
	EXPECT_TRUE(FormatConfig::appliesTo(*fixTJunctions, true, STLFormat::format()));
	EXPECT_TRUE(FormatConfig::appliesTo(*fixTJunctions, true, OBJFormat::format()));
	EXPECT_TRUE(FormatConfig::appliesTo(*fixTJunctions, true, GLTFFormat::format()));
	EXPECT_FALSE(FormatConfig::appliesTo(*fixTJunctions, true, ThreeMFFormat::format()));
	EXPECT_FALSE(FormatConfig::appliesTo(*fixTJunctions, false, STLFormat::format()));
}

TEST_F(FormatConfigTest, testAppliesToFormatSpecific) {
	const FormatVarMeta *binvox = FormatConfig::findVarMeta(cfg::VoxformatBinvoxVersion);
	ASSERT_NE(binvox, nullptr);
	EXPECT_EQ(&BinVoxFormat::format(), binvox->formats[0]);
	EXPECT_TRUE(FormatConfig::appliesTo(*binvox, true, BinVoxFormat::format()));
	EXPECT_FALSE(FormatConfig::appliesTo(*binvox, true, VoxFormat::format()));
	EXPECT_FALSE(FormatConfig::appliesTo(*binvox, false, BinVoxFormat::format()));

	const FormatVarMeta *qbtLoad = FormatConfig::findVarMeta(cfg::VoxformatQBTMergeCompounds);
	ASSERT_NE(qbtLoad, nullptr);
	EXPECT_TRUE(FormatConfig::appliesTo(*qbtLoad, false, QBTFormat::format()));
	EXPECT_FALSE(FormatConfig::appliesTo(*qbtLoad, true, QBTFormat::format()));

	const FormatVarMeta *gltf = FormatConfig::findVarMeta(cfg::VoxformatGLTF_KHR_materials_specular);
	ASSERT_NE(gltf, nullptr);
	EXPECT_TRUE(FormatConfig::appliesTo(*gltf, true, GLTFFormat::format()));
	EXPECT_FALSE(FormatConfig::appliesTo(*gltf, true, OBJFormat::format()));
}

TEST_F(FormatConfigTest, testAppliesToGenericSave) {
	const FormatVarMeta *merge = FormatConfig::findVarMeta(cfg::VoxformatMerge);
	ASSERT_NE(merge, nullptr);
	EXPECT_TRUE(FormatConfig::appliesTo(*merge, true, VoxFormat::format()));
	EXPECT_TRUE(FormatConfig::appliesTo(*merge, true, GLTFFormat::format()));
	EXPECT_FALSE(FormatConfig::appliesTo(*merge, false, VoxFormat::format()));
}

TEST_F(FormatConfigTest, testAppliesToMinecraftDatLoad) {
	const FormatVarMeta *mergeRegions = FormatConfig::findVarMeta(cfg::VoxformatMCMergeRegions);
	ASSERT_NE(mergeRegions, nullptr);
	EXPECT_TRUE(FormatConfig::appliesTo(*mergeRegions, false, DatFormat::format()));
	EXPECT_TRUE(FormatConfig::appliesTo(*mergeRegions, false, MCWorldFormat::format()));
	EXPECT_FALSE(FormatConfig::appliesTo(*mergeRegions, false, MCRFormat::format()));
	EXPECT_FALSE(FormatConfig::appliesTo(*mergeRegions, true, DatFormat::format()));

	const FormatVarMeta *loadRadius = FormatConfig::findVarMeta(cfg::VoxformatMCLoadRadius);
	ASSERT_NE(loadRadius, nullptr);
	EXPECT_TRUE(FormatConfig::appliesTo(*loadRadius, false, DatFormat::format()));
	EXPECT_TRUE(FormatConfig::appliesTo(*loadRadius, false, MCWorldFormat::format()));
	EXPECT_FALSE(FormatConfig::appliesTo(*loadRadius, false, MCRFormat::format()));

	const FormatVarMeta *loadRegion = FormatConfig::findVarMeta(cfg::VoxformatMCLoadRegion);
	ASSERT_NE(loadRegion, nullptr);
	EXPECT_TRUE(FormatConfig::appliesTo(*loadRegion, false, DatFormat::format()));
	EXPECT_TRUE(FormatConfig::appliesTo(*loadRegion, false, MCWorldFormat::format()));
	EXPECT_FALSE(FormatConfig::appliesTo(*loadRegion, false, MCRFormat::format()));
}

TEST_F(FormatConfigTest, testFormatNamesExist) {
	const FormatVarMeta *cvars = FormatConfig::varsMeta();
	ASSERT_NE(cvars, nullptr);
	const int count = FormatConfig::cvarCount();
	ASSERT_GT(count, 0);
	for (int i = 0; i < count; ++i) {
		for (int f = 0; f < FormatVarMeta::MaxFormats; ++f) {
			const io::FormatDescription *format = cvars[i].formats[f];
			if (format == nullptr) {
				break;
			}
			bool found = false;
			for (const io::FormatDescription *desc = voxelLoad(); desc->valid(); ++desc) {
				if (*desc == *format) {
					found = true;
					break;
				}
			}
			EXPECT_TRUE(found) << "Unknown format '" << format->name.c_str() << "' on cvar " << cvars[i].name;
		}
		if (cvars[i].flags & (FormatCVarFlag_Load | FormatCVarFlag_Save)) {
			ASSERT_NE(core::findVar(cvars[i].name), nullptr) << "Unregistered cvar " << cvars[i].name;
		}
	}
}

TEST_F(FormatConfigTest, testMeshSimplifyFlags) {
	const FormatVarMeta *simplify = FormatConfig::findVarMeta(cfg::VoxformatMeshSimplify);
	ASSERT_NE(simplify, nullptr);
	EXPECT_NE(0u, simplify->flags & FormatCVarFlag_Load);
	EXPECT_EQ(0u, simplify->flags & FormatCVarFlag_Save);

	// Ratio is used on import (with voxformat_mesh_simplify) and on export (with voxformat_mesh_optimize).
	const FormatVarMeta *ratio = FormatConfig::findVarMeta(cfg::VoxformatMeshSimplifyRatio);
	ASSERT_NE(ratio, nullptr);
	EXPECT_NE(0u, ratio->flags & FormatCVarFlag_Load);
	EXPECT_NE(0u, ratio->flags & FormatCVarFlag_Save);
	EXPECT_TRUE(FormatConfig::appliesTo(*ratio, false, GLTFFormat::format()));
	EXPECT_TRUE(FormatConfig::appliesTo(*ratio, true, GLTFFormat::format()));
}

TEST_F(FormatConfigTest, testWithVoxelNormals) {
	const FormatVarMeta *meta = FormatConfig::findVarMeta(cfg::VoxformatWithVoxelNormals);
	ASSERT_NE(meta, nullptr);
	EXPECT_TRUE(FormatConfig::appliesTo(*meta, true, OBJFormat::format()));
	EXPECT_TRUE(FormatConfig::appliesTo(*meta, true, GLTFFormat::format()));
	EXPECT_FALSE(FormatConfig::appliesTo(*meta, false, OBJFormat::format()));
}

TEST_F(FormatConfigTest, testWriteConfigJsonExtra) {
	io::BufferedReadWriteStream stream;
	FormatConfig::writeConfigJson(stream, core::getVar(cfg::VoxformatFillHollow));
	ASSERT_TRUE(stream.writeUInt8(0));
	const char *json = (const char *)stream.getBuffer();
	ASSERT_NE(json, nullptr);
	EXPECT_NE(strstr(json, "\"load\": true"), nullptr);
	EXPECT_NE(strstr(json, "\"save\": false"), nullptr);
	EXPECT_NE(strstr(json, "\"mesh\": true"), nullptr);
	EXPECT_NE(strstr(json, "\"primary\": true"), nullptr);
	EXPECT_NE(strstr(json, "\"order\":"), nullptr);

	io::BufferedReadWriteStream meshStream;
	FormatConfig::writeConfigJson(meshStream, core::getVar(cfg::VoxformatMeshMode));
	ASSERT_TRUE(meshStream.writeUInt8(0));
	const char *meshJson = (const char *)meshStream.getBuffer();
	ASSERT_NE(meshJson, nullptr);
	EXPECT_NE(strstr(meshJson, "\"save\": true"), nullptr);
	EXPECT_NE(strstr(meshJson, "\"primary\": true"), nullptr);
	EXPECT_NE(strstr(meshJson, "\"value_titles\": ["), nullptr);
	EXPECT_NE(strstr(meshJson, "Cubes"), nullptr);

	io::BufferedReadWriteStream binvoxStream;
	FormatConfig::writeConfigJson(binvoxStream, core::getVar(cfg::VoxformatBinvoxVersion));
	ASSERT_TRUE(binvoxStream.writeUInt8(0));
	const char *binvoxJson = (const char *)binvoxStream.getBuffer();
	ASSERT_NE(binvoxJson, nullptr);
	EXPECT_NE(strstr(binvoxJson, "\"formats\": [\"BinVox\"]"), nullptr);
	EXPECT_NE(strstr(binvoxJson, "\"primary\": false"), nullptr);
	EXPECT_NE(strstr(binvoxJson, "Binvox 1 (white)"), nullptr);

	io::BufferedReadWriteStream quadsStream;
	FormatConfig::writeConfigJson(quadsStream, core::getVar(cfg::VoxformatQuads));
	ASSERT_TRUE(quadsStream.writeUInt8(0));
	const char *quadsJson = (const char *)quadsStream.getBuffer();
	ASSERT_NE(quadsJson, nullptr);
	EXPECT_NE(strstr(quadsJson, "\"formats\": ["), nullptr);
	EXPECT_NE(strstr(quadsJson, "Wavefront Object"), nullptr);
	EXPECT_NE(strstr(quadsJson, "Polygon File Format"), nullptr);
	EXPECT_EQ(strstr(quadsJson, "GL Transmission Format"), nullptr);
	EXPECT_EQ(strstr(quadsJson, "Standard Triangle Language"), nullptr);

	io::BufferedReadWriteStream colorStream;
	FormatConfig::writeConfigJson(colorStream, core::getVar(cfg::VoxformatWithColor));
	ASSERT_TRUE(colorStream.writeUInt8(0));
	const char *colorJson = (const char *)colorStream.getBuffer();
	ASSERT_NE(colorJson, nullptr);
	EXPECT_NE(strstr(colorJson, "GL Transmission Format"), nullptr);
	EXPECT_EQ(strstr(colorJson, "Standard Triangle Language"), nullptr);
}

TEST_F(FormatConfigTest, testIsImageFormat) {
	EXPECT_TRUE(FormatConfig::isImageFormat(PNGFormat::format()));
	EXPECT_TRUE(FormatConfig::isImageFormat(AsepriteFormat::format()));
	EXPECT_TRUE(FormatConfig::isImageFormat(PxoFormat::format()));
	EXPECT_FALSE(FormatConfig::isImageFormat(VoxFormat::format()));
	EXPECT_FALSE(FormatConfig::isImageFormat(SkinFormat::format()));
	EXPECT_TRUE(io::isImage("skin.png"));
	EXPECT_FALSE(io::isImage("skin.mcskin"));
}

TEST_F(FormatConfigTest, testImageSaveTypeAllowsThumbnail) {
	const core::VarPtr &saveType = core::getVar(cfg::VoxformatImageSaveType);
	ASSERT_TRUE(saveType->hasMinMax());
	EXPECT_EQ(0, saveType->intMinValue());
	EXPECT_EQ(3, saveType->intMaxValue());
}

TEST_F(FormatConfigTest, testTargetColorsOption) {
	const core::VarPtr &targetColors = core::getVar(cfg::VoxformatTargetColors);
	ASSERT_TRUE(targetColors);
	EXPECT_EQ(0, targetColors->intVal());

	const FormatVarMeta *meta = FormatConfig::findVarMeta(cfg::VoxformatTargetColors);
	ASSERT_NE(meta, nullptr);
	EXPECT_NE(0u, meta->flags & FormatCVarFlag_Load);
	EXPECT_NE(0u, meta->flags & FormatCVarFlag_Save);
	EXPECT_NE(0u, meta->flags & FormatCVarFlag_All);
	EXPECT_TRUE(FormatConfig::appliesTo(*meta, true, ThreeMFFormat::format()));
	EXPECT_TRUE(FormatConfig::appliesTo(*meta, true, VoxFormat::format()));
	EXPECT_TRUE(FormatConfig::appliesTo(*meta, true, OBJFormat::format()));
	EXPECT_TRUE(FormatConfig::appliesTo(*meta, false, ThreeMFFormat::format()));

	const core::VarPtr &splitByColor = core::getVar(cfg::Voxformat3MFSplitByColor);
	ASSERT_TRUE(splitByColor);
	EXPECT_TRUE(splitByColor->boolVal());
	const FormatVarMeta *splitMeta = FormatConfig::findVarMeta(cfg::Voxformat3MFSplitByColor);
	ASSERT_NE(splitMeta, nullptr);
	EXPECT_TRUE(FormatConfig::appliesTo(*splitMeta, true, ThreeMFFormat::format()));
	EXPECT_FALSE(FormatConfig::appliesTo(*splitMeta, false, ThreeMFFormat::format()));
	EXPECT_FALSE(FormatConfig::appliesTo(*splitMeta, true, OBJFormat::format()));

	io::BufferedReadWriteStream stream;
	FormatConfig::writeConfigJson(stream, targetColors);
	ASSERT_TRUE(stream.writeUInt8(0));
	const char *json = (const char *)stream.getBuffer();
	ASSERT_NE(json, nullptr);
	EXPECT_NE(strstr(json, "\"save\": true"), nullptr);
	EXPECT_NE(strstr(json, "\"load\": true"), nullptr);
	EXPECT_NE(strstr(json, "\"all\": true"), nullptr);
}

} // namespace voxelformat
