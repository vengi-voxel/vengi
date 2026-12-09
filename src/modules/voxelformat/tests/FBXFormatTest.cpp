/**
 * @file
 */

#include "io/MemoryArchive.h"
#include "math/Mat4f.h"
#include "math/QuatOps.h"
#include "scenegraph/SceneGraphNodeLight.h"
#include "voxel/RawVolume.h"
#include "voxelformat/VolumeFormat.h"
#include "AbstractFormatTest.h"
#include "core/collection/Buffer.h"
#include "palette/Material.h"
#include "scenegraph/SceneGraph.h"
#include "scenegraph/SceneGraphNode.h"
#include "voxelformat/tests/TestHelper.h"
#include "voxelformat/private/mesh/FBXFormat.h"

namespace voxelformat {

class FBXFormatTest : public AbstractFormatTest {};

TEST_F(FBXFormatTest, testSceneLightsRoundTrip) {
	scenegraph::SceneGraph source;
	scenegraph::SceneGraphNode model(scenegraph::SceneGraphNodeType::Model);
	model.setName("ParentMesh");
	model.createVolume(voxel::Region(0, 0, 0, 0, 0, 0));
	model.volume()->setVoxel(0, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 1));
	model.transform(0).setLocalTranslation({5, 10, 15});
	model.transform(0).setLocalOrientation(math::angleAxis(0.4f, math::Vec3f(0, 1, 0)));
	const int parent = source.emplace(core::move(model));

	scenegraph::SceneGraphNodeLight spot;
	spot.setName("Spot");
	spot.setLightType(scenegraph::LightType::Spot);
	spot.setIntensity(3.0f);
	spot.setRange(27.0f);
	spot.setConeAngle(75.0f);
	spot.setInnerConeAngle(24.0f);
	spot.transform(0).setLocalTranslation({3, 5, 7});
	spot.transform(0).setLocalOrientation(math::angleAxis(0.8f, math::Vec3f(1, 0, 0)));
	const auto aimFrame = spot.addKeyFrame(12);
	spot.transform(aimFrame).setLocalTranslation({5, 6, 8});
	spot.transform(aimFrame).setLocalOrientation(math::angleAxis(1.2f, math::Vec3f(1, 0, 0)));
	const int spotId = source.emplace(core::move(spot), parent);
	scenegraph::SceneGraphNode child(scenegraph::SceneGraphNodeType::Group);
	child.setName("Child");
	child.transform(0).setLocalTranslation({0, 0, 2});
	source.emplace(core::move(child), spotId);

	scenegraph::SceneGraphNodeLight point;
	point.setName("Point");
	point.setLightType(scenegraph::LightType::Point);
	point.setRange(0.0f);
	point.setVisible(false);
	source.emplace(core::move(point));
	scenegraph::SceneGraphNodeLight sun;
	sun.setName("Sun");
	sun.setLightType(scenegraph::LightType::Directional);
	sun.setLightColor(color::RGBA(48, 128, 196));
	source.emplace(core::move(sun));
	source.updateTransforms();

	const io::MemoryArchivePtr archive = io::openMemoryArchive();
	ASSERT_TRUE(saveFormat(source, "lights.fbx", nullptr, archive, testSaveCtx));
	scenegraph::SceneGraph loaded;
	ASSERT_TRUE(loadFormat({"lights.fbx", {}}, archive, loaded, testLoadCtx));
	ASSERT_EQ(3u, loaded.size(scenegraph::SceneGraphNodeType::Light));
	ASSERT_EQ(1u, loaded.size(scenegraph::SceneGraphNodeType::AllModels));
	const auto *loadedSpot = loaded.findNodeByName("Spot");
	const auto *loadedPoint = loaded.findNodeByName("Point");
	const auto *loadedSun = loaded.findNodeByName("Sun");
	ASSERT_TRUE(loadedSpot && loadedSpot->isLightNode());
	ASSERT_TRUE(loadedPoint && loadedPoint->isLightNode());
	ASSERT_TRUE(loadedSun && loadedSun->isLightNode());
	EXPECT_EQ(scenegraph::LightType::Spot, scenegraph::toLightNode(*loadedSpot).lightType());
	EXPECT_FLOAT_EQ(3.0f, scenegraph::toLightNode(*loadedSpot).intensity());
	EXPECT_FLOAT_EQ(27.0f, scenegraph::toLightNode(*loadedSpot).range());
	EXPECT_FLOAT_EQ(75.0f, scenegraph::toLightNode(*loadedSpot).coneAngle());
	EXPECT_FLOAT_EQ(24.0f, scenegraph::toLightNode(*loadedSpot).innerConeAngle());
	EXPECT_EQ(scenegraph::LightType::Point, scenegraph::toLightNode(*loadedPoint).lightType());
	EXPECT_FLOAT_EQ(0.0f, scenegraph::toLightNode(*loadedPoint).range());
	EXPECT_FALSE(loadedPoint->visible());
	EXPECT_EQ(scenegraph::LightType::Directional, scenegraph::toLightNode(*loadedSun).lightType());
	EXPECT_EQ(color::RGBA(48, 128, 196), scenegraph::toLightNode(*loadedSun).lightColor());

	for (const char *name : {"Spot", "Child"}) {
		SCOPED_TRACE(name);
		const auto *loadedNode = loaded.findNodeByName(name);
		ASSERT_NE(nullptr, loadedNode);
		for (int frame : {0, 12}) {
			SCOPED_TRACE(frame);
			const math::Mat4f actual = loaded.transformForFrame(*loadedNode, frame).worldMatrix();
			const math::Mat4f expected = source.transformForFrame(*source.findNodeByName(name), frame).worldMatrix();
			for (int col = 0; col < 4; ++col) {
				for (int row = 0; row < 4; ++row) {
					EXPECT_NEAR(expected[col][row], actual[col][row], 0.001f);
				}
			}
		}
	}
}

TEST_F(FBXFormatTest, testLoad) {
	scenegraph::SceneGraph sceneGraph;
	testLoad(sceneGraph, "chr_knight.fbx", 17);
	const scenegraph::SceneGraphNode *modelNode = sceneGraph.firstModelNode();
	ASSERT_NE(modelNode, nullptr);
	EXPECT_EQ(modelNode->name(), "K_Foot_Right");
	EXPECT_EQ(modelNode->children().size(), 0u);
}

TEST_F(FBXFormatTest, testLoadAnimation) {
	scenegraph::SceneGraph sceneGraph;
	testLoad(sceneGraph, "chr_knight.fbx", 17);
	// The file has one animation stack: "Take 001"
	const auto &animations = sceneGraph.animations();
	ASSERT_GE(animations.size(), 2u); // Default + Take 001
	bool foundTake = false;
	for (const auto &anim : animations) {
		if (anim == "Take 001") {
			foundTake = true;
		}
	}
	EXPECT_TRUE(foundTake) << "Expected 'Take 001' animation";

	// Check that animated group nodes have keyframes
	for (const auto &entry : sceneGraph.nodes()) {
		const scenegraph::SceneGraphNode &node = entry->second;
		if (node.name() == "Handle_Root") {
			ASSERT_TRUE(node.allKeyFrames().hasKey("Take 001"));
			const auto &kfs = node.keyFrames("Take 001");
			EXPECT_GT(kfs.size(), 1u) << "Handle_Root should have multiple keyframes";
			// Verify scale is imported
			const auto &s = kfs[0].transform().localScale();
			EXPECT_FLOAT_EQ(s.x, 1.0f);
			EXPECT_FLOAT_EQ(s.y, 1.0f);
			EXPECT_FLOAT_EQ(s.z, 1.0f);
			break;
		}
	}

	// Static mesh nodes should have only 1 keyframe for Take 001
	for (const auto &entry : sceneGraph.nodes()) {
		const scenegraph::SceneGraphNode &node = entry->second;
		if (node.name() == "K_Foot_Right" && node.allKeyFrames().hasKey("Take 001")) {
			const auto &kfs = node.keyFrames("Take 001");
			EXPECT_EQ(kfs.size(), 1u) << "Static mesh node should have 1 keyframe";
			break;
		}
	}
}

TEST_F(FBXFormatTest, testSaveSingleVoxel) {
	FBXFormat f;
	// SceneGraphModelsParent excluded: FBX import adds an intermediate root node from ufbx
	const voxel::ValidateFlags flags = (voxel::ValidateFlags::Mesh & ~(voxel::ValidateFlags::Color | voxel::ValidateFlags::Translation | voxel::ValidateFlags::Animations | voxel::ValidateFlags::SceneGraphModelsParent));
	testSaveMesh("rgb.qb", "fbx-savesingle.fbx", &f, flags);
}

TEST_F(FBXFormatTest, testAnimationRoundTrip) {
	FBXFormat f;
	const io::ArchivePtr &archive = helper_filesystemarchive();
	scenegraph::SceneGraph srcGraph;
	ASSERT_TRUE(f.load("chr_knight.fbx", archive, srcGraph, testLoadCtx));
	ASSERT_EQ(srcGraph.size(scenegraph::SceneGraphNodeType::AllModels), 17u);

	// Save to FBX
	const core::String outFile = "chr_knight-roundtrip.fbx";
	ASSERT_TRUE(f.save(srcGraph, outFile, archive, testSaveCtx));

	// Reload
	scenegraph::SceneGraph dstGraph;
	ASSERT_TRUE(f.load(outFile, archive, dstGraph, testLoadCtx));

	// Validate animations are preserved
	const auto &srcAnims = srcGraph.animations();
	const auto &dstAnims = dstGraph.animations();
	ASSERT_EQ(srcAnims.size(), dstAnims.size()) << "Animation count mismatch";
	for (const core::String &anim : srcAnims) {
		bool found = false;
		for (const core::String &dstAnim : dstAnims) {
			if (dstAnim == anim) {
				found = true;
				break;
			}
		}
		EXPECT_TRUE(found) << "Animation '" << anim.c_str() << "' not found in round-tripped file";
	}

	// Validate that animated group nodes retain their keyframes after round-trip.
	// ufbx key reduction may collapse constant channels, so we check that the majority
	// of animated nodes still have >1 keyframe.
	int srcAnimatedNodes = 0;
	int dstAnimatedNodes = 0;
	for (const auto &srcEntry : srcGraph.nodes()) {
		const scenegraph::SceneGraphNode &srcNode = srcEntry->second;
		if (!srcNode.isGroupNode()) {
			continue;
		}
		if (!srcNode.allKeyFrames().hasKey("Take 001")) {
			continue;
		}
		const auto &srcKfs = srcNode.keyFrames("Take 001");
		if (srcKfs.size() <= 1) {
			continue;
		}
		++srcAnimatedNodes;
		for (const auto &dstEntry : dstGraph.nodes()) {
			const scenegraph::SceneGraphNode &dstNode = dstEntry->second;
			if (dstNode.name() != srcNode.name()) {
				continue;
			}
			if (dstNode.allKeyFrames().hasKey("Take 001") && dstNode.keyFrames("Take 001").size() > 1) {
				++dstAnimatedNodes;
			}
			break;
		}
	}
	EXPECT_GT(srcAnimatedNodes, 0) << "Source should have animated nodes";
	EXPECT_GT(dstAnimatedNodes, 0) << "Destination should have animated nodes";
	// Allow some loss due to key reduction, but most nodes should retain animation
	EXPECT_GE(dstAnimatedNodes, srcAnimatedNodes / 2)
		<< "Too many animated nodes lost their keyframes";
}

TEST_F(FBXFormatTest, testMaterial) {
	scenegraph::SceneGraph sceneGraph;
	// FBX Phong cannot store all material properties; type is inferred on load.
	core::Buffer<palette::MaterialProperty> ignoredMaterials;
	ignoredMaterials.push_back(palette::MaterialProperty::MaterialLowDynamicRange);
	ignoredMaterials.push_back(palette::MaterialProperty::MaterialFlux);
	ignoredMaterials.push_back(palette::MaterialProperty::MaterialSp);
	ignoredMaterials.push_back(palette::MaterialProperty::MaterialMedia);
	ignoredMaterials.push_back(palette::MaterialProperty::MaterialDensity);
	ignoredMaterials.push_back(palette::MaterialProperty::MaterialPhase);
	testMaterial(sceneGraph, "test_material.fbx", ignoredMaterials, true);
}

} // namespace voxelformat
