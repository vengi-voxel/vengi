/**
 * @file
 */

#include "scenegraph/SceneGraphUtil.h"
#include "app/tests/AbstractTest.h"
#include "palette/Palette.h"
#include "scenegraph/SceneGraph.h"
#include "scenegraph/SceneGraphNode.h"
#include "voxel/RawVolume.h"
#include "math/Quatf.h"
#include "math/Vec3i.h"
#include "math/Vec3f.h"
#include "math/Scalar.h"

namespace scenegraph {

class SceneGraphUtilTest : public app::AbstractTest {};

TEST_F(SceneGraphUtilTest, testSampleLocalTransform) {
	SceneGraphKeyFrames keys{SceneGraphKeyFrame{}, SceneGraphKeyFrame{}};
	keys[0].frameIdx = 4;
	keys[1].frameIdx = 24;
	keys[1].transform().setLocalTranslation(math::Vec3f(8, 0, 0));
	keys[1].transform().setLocalScale(math::Vec3f(3));
	keys[1].transform().setLocalOrientation(math::angleAxis(math::radians(90.0f), math::Vec3f(0, 1, 0)));
	EXPECT_EQ(math::Vec3f(0), sampleLocalTransform(keys, 0).localTranslation());
	EXPECT_EQ(math::Vec3f(8, 0, 0), sampleLocalTransform(keys, 30).localTranslation());
	const auto midpoint = sampleLocalTransform(keys, 14);
	EXPECT_EQ(math::Vec3f(4, 0, 0), midpoint.localTranslation());
	EXPECT_EQ(math::Vec3f(2), midpoint.localScale());
	EXPECT_NEAR(math::sin(math::radians(22.5f)), midpoint.localOrientation().y, 0.0001f);
	keys[0].interpolation = InterpolationType::QuadEaseIn;
	EXPECT_FLOAT_EQ(2.0f, sampleLocalTransform(keys, 14).localTranslation().x);
	keys[0].interpolation = InterpolationType::Instant;
	bool step = false;
	EXPECT_FLOAT_EQ(0.0f, sampleLocalTransform(keys, 13, &step).localTranslation().x);
	EXPECT_TRUE(step);
	EXPECT_FLOAT_EQ(8.0f, sampleLocalTransform(keys, 15).localTranslation().x);
	EXPECT_FLOAT_EQ(8.0f, sampleLocalTransform(keys, 24).localTranslation().x);
	keys.resize(1);
	EXPECT_EQ(math::Vec3f(0), sampleLocalTransform(keys, 24).localTranslation());
}

TEST_F(SceneGraphUtilTest, testSampleLocalTransformCatmullRom) {
	auto makeKey = [](FrameIndex frame, float x, InterpolationType type) {
		SceneGraphKeyFrame kf;
		kf.frameIdx = frame;
		kf.interpolation = type;
		kf.transform().setLocalTranslation(math::Vec3f(x, 0.0f, 0.0f));
		kf.transform().setLocalScale(math::Vec3f(1.0f + x * 0.1f, 1.0f, 1.0f));
		return kf;
	};

	// Two keys: neighbors are duplicated, midpoint stays on the chord
	{
		SceneGraphKeyFrames keys;
		keys.push_back(makeKey(0, 0.0f, InterpolationType::CatmullRom));
		keys.push_back(makeKey(10, 10.0f, InterpolationType::CatmullRom));
		EXPECT_FLOAT_EQ(0.0f, sampleLocalTransform(keys, 0).localTranslation().x);
		EXPECT_FLOAT_EQ(5.0f, sampleLocalTransform(keys, 5).localTranslation().x);
		EXPECT_FLOAT_EQ(10.0f, sampleLocalTransform(keys, 10).localTranslation().x);
	}

	// Four keys (0, 10, 10, 0): the middle segment overshoots like Blockbench/THREE.SplineCurve
	{
		SceneGraphKeyFrames keys;
		keys.push_back(makeKey(0, 0.0f, InterpolationType::CatmullRom));
		keys.push_back(makeKey(10, 10.0f, InterpolationType::CatmullRom));
		keys.push_back(makeKey(20, 10.0f, InterpolationType::CatmullRom));
		keys.push_back(makeKey(30, 0.0f, InterpolationType::CatmullRom));
		EXPECT_FLOAT_EQ(0.0f, sampleLocalTransform(keys, 0).localTranslation().x);
		EXPECT_FLOAT_EQ(10.0f, sampleLocalTransform(keys, 10).localTranslation().x);
		EXPECT_FLOAT_EQ(11.25f, sampleLocalTransform(keys, 15).localTranslation().x);
		EXPECT_FLOAT_EQ(10.0f, sampleLocalTransform(keys, 20).localTranslation().x);
		EXPECT_FLOAT_EQ(0.0f, sampleLocalTransform(keys, 30).localTranslation().x);
		EXPECT_FLOAT_EQ(2.125f, sampleLocalTransform(keys, 15).localScale().x);

		keys[1].interpolation = InterpolationType::Linear;
		EXPECT_FLOAT_EQ(10.0f, sampleLocalTransform(keys, 15).localTranslation().x);
	}

	// First segment has no p0: uses (p1, p1, p2, p3)
	{
		SceneGraphKeyFrames keys;
		keys.push_back(makeKey(0, 0.0f, InterpolationType::CatmullRom));
		keys.push_back(makeKey(10, 10.0f, InterpolationType::CatmullRom));
		keys.push_back(makeKey(20, 30.0f, InterpolationType::CatmullRom));
		EXPECT_FLOAT_EQ(3.75f, sampleLocalTransform(keys, 5).localTranslation().x);
	}
}

TEST_F(SceneGraphUtilTest, testLongRotation) {
	for (int sign = -1; sign <= 1; sign += 2) {
		SceneGraphKeyFrames keys{SceneGraphKeyFrame{}, SceneGraphKeyFrame{}};
		keys[1].frameIdx = 20;
		keys[1].transform().setLocalOrientation(
			math::angleAxis(math::radians(90.0f), math::Vec3f(0, 1, 0)) * (float)sign);
		for (int frame = 0; frame <= 20; ++frame) {
			const float t = frame / 20.0f;
			for (bool longRotation : {false, true}) {
				keys[0].longRotation = longRotation;
				const math::Quatf actual = sampleLocalTransform(keys, frame).localOrientation();
				const math::Quatf expected = math::angleAxis(math::radians(longRotation ? -270.0f : 90.0f) * t,
														math::Vec3f(0, 1, 0));
				EXPECT_NEAR(1.0f, math::abs(math::dot(actual, expected)), 0.00001f) << frame;
			}
		}
	}
}

TEST_F(SceneGraphUtilTest, testLongRotationIdenticalOrientations) {
	for (int sign = -1; sign <= 1; sign += 2) {
		SceneGraphKeyFrames keys{SceneGraphKeyFrame{}, SceneGraphKeyFrame{}};
		keys[0].longRotation = true;
		const math::Quatf orientation = math::angleAxis(0.7f, math::normalize(math::Vec3f(1, 2, 3)));
		keys[0].transform().setLocalOrientation(orientation);
		keys[1].transform().setLocalOrientation(orientation * (float)sign);
		keys[1].frameIdx = 20;
		for (int frame = 0; frame <= 20; ++frame) {
			const math::Quatf actual = sampleLocalTransform(keys, frame).localOrientation();
			EXPECT_NEAR(1.0f, math::abs(math::dot(actual, orientation)), 0.00001f);
		}
	}
}

TEST_F(SceneGraphUtilTest, testAddSceneGraphNodes) {
	SceneGraph source;
	int groupNodeId = -1;
	{
		SceneGraphNode node(SceneGraphNodeType::Group);
		node.setName("group");
		groupNodeId = source.emplace(core::move(node));
	}
	{
		SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
		node.setName("model");
		node.createVolume(voxel::Region(0, 0));
		source.emplace(core::move(node), groupNodeId);
	}
	SceneGraph target;
	EXPECT_EQ(1, addSceneGraphNodes(target, source, target.root().id()));
	ASSERT_TRUE(target.hasNode(1));
	EXPECT_EQ(SceneGraphNodeType::Group, target.node(1).type());
	ASSERT_TRUE(target.hasNode(2));
	EXPECT_EQ(SceneGraphNodeType::Model, target.node(2).type());
	ASSERT_EQ(target.node(1).uuid(), target.node(2).parentUUID());
}

TEST_F(SceneGraphUtilTest, testCopyAndImportIKEffectors) {
	SceneGraph source;
	SceneGraphNode targetNode(SceneGraphNodeType::Point);
	targetNode.setName("target");
	const core::UUID targetUUID = targetNode.uuid();
	ASSERT_NE(InvalidNodeId, source.emplace(core::move(targetNode)));
	SceneGraphNode joint(SceneGraphNodeType::Group);
	joint.setName("joint");
	IKConstraint constraint;
	constraint.anchor = true;
	joint.setIkConstraint(constraint);
	const int jointId = source.emplace(core::move(joint));
	ASSERT_NE(InvalidNodeId, jointId);
	SceneGraphNode tip(SceneGraphNodeType::Point);
	tip.setName("tip");
	constraint.anchor = false;
	constraint.effectorUUID = targetUUID;
	tip.setIkConstraint(constraint);
	ASSERT_NE(InvalidNodeId, source.emplace(core::move(tip), jointId));
	SceneGraph copied;
	copySceneGraph(copied, source);
	const SceneGraphNode *copiedTip = copied.findNodeByName("tip");
	const SceneGraphNode *copiedTarget = copied.findNodeByName("target");
	ASSERT_NE(nullptr, copiedTip);
	ASSERT_NE(nullptr, copiedTarget);
	ASSERT_TRUE(copiedTip->hasIKConstraint());
	EXPECT_EQ(copiedTarget->uuid(), copiedTip->ikConstraint()->effectorUUID);
	EXPECT_NE(targetUUID, copiedTarget->uuid());

	SceneGraph imported;
	SceneGraphNode collision(SceneGraphNodeType::Point, targetUUID);
	collision.setName("existing target");
	ASSERT_NE(InvalidNodeId, imported.emplace(core::move(collision)));
	addSceneGraphNodes(imported, source, 0);
	const SceneGraphNode *importedTip = imported.findNodeByName("tip");
	const SceneGraphNode *importedTarget = imported.findNodeByName("target");
	ASSERT_NE(nullptr, importedTip);
	ASSERT_NE(nullptr, importedTarget);
	ASSERT_TRUE(importedTip->hasIKConstraint());
	EXPECT_EQ(importedTarget->uuid(), importedTip->ikConstraint()->effectorUUID);
	EXPECT_NE(targetUUID, importedTarget->uuid());
}

TEST_F(SceneGraphUtilTest, testCopySceneGraphWithReferences) {
	SceneGraph source;
	int modelNodeId = -1;
	{
		SceneGraphNode node(SceneGraphNodeType::Model);
		node.setName("model");
		node.createVolume(voxel::Region(0, 0));
		modelNodeId = source.emplace(core::move(node));
	}
	ASSERT_NE(InvalidNodeId, modelNodeId);
	{
		SceneGraphNode node(SceneGraphNodeType::ModelReference);
		node.setName("reference");
		ASSERT_TRUE(node.setReference(source.node(modelNodeId)));
		int refNodeId = source.emplace(core::move(node));
		ASSERT_NE(InvalidNodeId, refNodeId);
	}

	ASSERT_EQ(3u, source.nodeSize());
	ASSERT_EQ(2u, source.root().children().size());

	SceneGraph target;
	copySceneGraph(target, source);

	ASSERT_EQ(3u, target.nodeSize()); // Root + Model + Reference

	int targetModelId = -1;
	int targetRefId = -1;

	for (auto iter = target.begin(SceneGraphNodeType::Model); iter != target.end(); ++iter) {
		targetModelId = (*iter).id();
	}
	for (auto iter = target.begin(SceneGraphNodeType::ModelReference); iter != target.end(); ++iter) {
		targetRefId = (*iter).id();
	}

	ASSERT_NE(-1, targetModelId);
	ASSERT_NE(-1, targetRefId);

	const SceneGraphNode &targetRefNode = target.node(targetRefId);
	EXPECT_EQ(target.node(targetModelId).uuid(), targetRefNode.referenceUUID());
}

TEST_F(SceneGraphUtilTest, testAddSceneGraphNodesWithReferences) {
	SceneGraph source;
	int modelNodeId = InvalidNodeId;
	{
		SceneGraphNode node(SceneGraphNodeType::Model);
		node.setName("model");
		node.createVolume(voxel::Region(0, 0));
		modelNodeId = source.emplace(core::move(node));
	}
	ASSERT_NE(InvalidNodeId, modelNodeId);
	{
		SceneGraphNode node(SceneGraphNodeType::ModelReference);
		node.setName("reference");
		ASSERT_TRUE(node.setReference(source.node(modelNodeId)));
		ASSERT_NE(InvalidNodeId, source.emplace(core::move(node)));
	}

	// Pre-populate the target so imported node ids differ from the source ids.
	SceneGraph target;
	{
		SceneGraphNode existing(SceneGraphNodeType::Group);
		existing.setName("existing-group");
		ASSERT_NE(InvalidNodeId, target.emplace(core::move(existing)));
	}
	{
		SceneGraphNode existing(SceneGraphNodeType::Model);
		existing.setName("existing-model");
		existing.createVolume(voxel::Region(0, 0));
		ASSERT_NE(InvalidNodeId, target.emplace(core::move(existing)));
	}

	EXPECT_EQ(1, addSceneGraphNodes(target, source, target.root().id()));

	int targetModelId = InvalidNodeId;
	int targetRefId = InvalidNodeId;
	for (auto iter = target.begin(SceneGraphNodeType::Model); iter != target.end(); ++iter) {
		if ((*iter).name() == "model") {
			targetModelId = (*iter).id();
		}
	}
	for (auto iter = target.begin(SceneGraphNodeType::ModelReference); iter != target.end(); ++iter) {
		if ((*iter).name() == "reference") {
			targetRefId = (*iter).id();
		}
	}
	ASSERT_NE(InvalidNodeId, targetModelId);
	ASSERT_NE(InvalidNodeId, targetRefId);
	EXPECT_NE(modelNodeId, targetModelId);
	EXPECT_EQ(target.node(targetModelId).uuid(), target.node(targetRefId).referenceUUID());
	ASSERT_NE(nullptr, target.findNodeByUUID(target.node(targetRefId).referenceUUID()));
	EXPECT_TRUE(target.findNodeByUUID(target.node(targetRefId).referenceUUID())->isModelNode());
	EXPECT_TRUE(target.resolveRegion(target.node(targetRefId)).isValid());
}

TEST_F(SceneGraphUtilTest, testSetReferenceRejectsNonModel) {
	SceneGraph sceneGraph;
	int groupId = InvalidNodeId;
	int modelId = InvalidNodeId;
	{
		SceneGraphNode group(SceneGraphNodeType::Group);
		group.setName("group");
		groupId = sceneGraph.emplace(core::move(group));
		ASSERT_NE(InvalidNodeId, groupId);
	}
	{
		SceneGraphNode model(SceneGraphNodeType::Model);
		model.setName("model");
		model.createVolume(voxel::Region(0, 0));
		modelId = sceneGraph.emplace(core::move(model));
		ASSERT_NE(InvalidNodeId, modelId);
	}

	SceneGraphNode reference(SceneGraphNodeType::ModelReference);
	EXPECT_FALSE(reference.setReference(sceneGraph.node(groupId)));
	EXPECT_FALSE(reference.hasReference());
	ASSERT_TRUE(reference.setReference(sceneGraph.node(modelId)));
	EXPECT_EQ(sceneGraph.node(modelId).uuid(), reference.referenceUUID());

	const int refNodeId = sceneGraph.emplace(core::move(reference));
	ASSERT_NE(InvalidNodeId, refNodeId);
	EXPECT_TRUE(sceneGraph.validate());

	// Simulate a corrupt reference UUID and ensure validate() catches it.
	sceneGraph.node(refNodeId).setReferenceUUID(sceneGraph.node(groupId).uuid());
	EXPECT_FALSE(sceneGraph.validate());
}

TEST_F(SceneGraphUtilTest, testSplitVolumesWithReferences) {
	SceneGraph source;
	int modelNodeId = -1;
	{
		SceneGraphNode node(SceneGraphNodeType::Model);
		node.setName("model");
		voxel::RawVolume *v = new voxel::RawVolume(voxel::Region(0, 0, 0, 1, 0, 0));
		v->setVoxel(0, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 1));
		v->setVoxel(1, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 1));
		node.setVolume(v);
		modelNodeId = source.emplace(core::move(node));
	}
	{
		SceneGraphNode node(SceneGraphNodeType::ModelReference);
		node.setName("reference");
		ASSERT_TRUE(node.setReference(source.node(modelNodeId)));
		source.emplace(core::move(node));
	}

	SceneGraph target;
	math::Vec3i maxSize(1, 1, 1);
	splitVolumes(source, target, false, false, false, maxSize);

	int modelCount = 0;
	for (auto iter = target.begin(SceneGraphNodeType::Model); iter != target.end(); ++iter) {
		modelCount++;
	}
	EXPECT_EQ(2, modelCount);

	int refCount = 0;
	core::Buffer<core::UUID> referencedUUIDs;
	for (auto iter = target.begin(SceneGraphNodeType::ModelReference); iter != target.end(); ++iter) {
		refCount++;
		referencedUUIDs.push_back((*iter).referenceUUID());
	}
	EXPECT_EQ(2, refCount);
	EXPECT_EQ(2u, referencedUUIDs.size());
	if (referencedUUIDs.size() == 2) {
		EXPECT_NE(referencedUUIDs[0], referencedUUIDs[1]);
	}
}

TEST_F(SceneGraphUtilTest, testCopyNode) {
	SceneGraphNode src(SceneGraphNodeType::Model);
	src.setName("model");
	src.createVolume(voxel::Region(0, 0));
	src.setLocked(true);
	src.setVisible(false);
	src.setOpacity(0.5f);

	SceneGraphNode target(SceneGraphNodeType::Model);
	copyNode(src, target, true);

	EXPECT_EQ(src.name(), target.name());
	EXPECT_EQ(src.locked(), target.locked());
	EXPECT_EQ(src.visible(), target.visible());
	EXPECT_FLOAT_EQ(src.opacity(), target.opacity());
	EXPECT_NE(src.volume(), target.volume()); // Should be a copy
	EXPECT_NE(nullptr, target.volume());
}

TEST_F(SceneGraphUtilTest, testNodeOpacityClamp) {
	SceneGraphNode node(SceneGraphNodeType::Model);
	EXPECT_FLOAT_EQ(1.0f, node.opacity());
	node.setOpacity(0.25f);
	EXPECT_FLOAT_EQ(0.25f, node.opacity());
	node.setOpacity(-1.0f);
	EXPECT_FLOAT_EQ(0.0f, node.opacity());
	node.setOpacity(2.0f);
	EXPECT_FLOAT_EQ(1.0f, node.opacity());
}

TEST_F(SceneGraphUtilTest, testCopyNodeToSceneGraph) {
	SceneGraph source;
	int nodeId = -1;
	{
		SceneGraphNode node(SceneGraphNodeType::Model);
		node.setName("model");
		node.createVolume(voxel::Region(0, 0));
		nodeId = source.emplace(core::move(node));
	}

	SceneGraph target;
	int newNodeId = copyNodeToSceneGraph(target, source.node(nodeId), target.root().id());
	ASSERT_NE(InvalidNodeId, newNodeId);
	EXPECT_TRUE(target.hasNode(newNodeId));
	EXPECT_EQ("model", target.node(newNodeId).name());
}

TEST_F(SceneGraphUtilTest, testMoveNodeToSceneGraph) {
	SceneGraph source;
	int nodeId = -1;
	{
		SceneGraphNode node(SceneGraphNodeType::Model);
		node.setName("model");
		node.createVolume(voxel::Region(0, 0));
		nodeId = source.emplace(core::move(node));
	}

	SceneGraph target;
	int newNodeId = moveNodeToSceneGraph(target, source.node(nodeId), target.root().id());
	ASSERT_NE(InvalidNodeId, newNodeId);
	EXPECT_TRUE(target.hasNode(newNodeId));
	EXPECT_EQ("model", target.node(newNodeId).name());
	EXPECT_EQ(nullptr, source.node(nodeId).volume()); // Ownership transferred
}

TEST_F(SceneGraphUtilTest, testCreateNodeReference) {
	SceneGraph sceneGraph;
	int modelNodeId = -1;
	{
		SceneGraphNode node(SceneGraphNodeType::Model);
		node.setName("model");
		node.createVolume(voxel::Region(0, 0));
		modelNodeId = sceneGraph.emplace(core::move(node));
	}

	int refNodeId = createNodeReference(sceneGraph, sceneGraph.node(modelNodeId));
	ASSERT_NE(InvalidNodeId, refNodeId);
	EXPECT_TRUE(sceneGraph.hasNode(refNodeId));
	EXPECT_EQ(SceneGraphNodeType::ModelReference, sceneGraph.node(refNodeId).type());
	EXPECT_EQ(sceneGraph.node(modelNodeId).uuid(), sceneGraph.node(refNodeId).referenceUUID());
}

TEST_F(SceneGraphUtilTest, testInterpolate) {
	EXPECT_DOUBLE_EQ(0.0, interpolate(InterpolationType::Linear, 0.0, 0.0, 10.0));
	EXPECT_DOUBLE_EQ(5.0, interpolate(InterpolationType::Linear, 5.0, 0.0, 10.0));
	EXPECT_DOUBLE_EQ(10.0, interpolate(InterpolationType::Linear, 10.0, 0.0, 10.0));

	// Instant (Step at 0.5)
	EXPECT_DOUBLE_EQ(0.0, interpolate(InterpolationType::Instant, 4.0, 0.0, 10.0));
	EXPECT_DOUBLE_EQ(10.0, interpolate(InterpolationType::Instant, 6.0, 0.0, 10.0));

	// QuadEaseIn (t^2)
	// t = 0.5 -> 0.25. Value = 0 + 10 * 0.25 = 2.5
	EXPECT_DOUBLE_EQ(2.5, interpolate(InterpolationType::QuadEaseIn, 5.0, 0.0, 10.0));

	// QuadEaseOut (t * (2 - t))
	// t = 0.5 -> 0.5 * 1.5 = 0.75. Value = 0 + 10 * 0.75 = 7.5
	EXPECT_DOUBLE_EQ(7.5, interpolate(InterpolationType::QuadEaseOut, 5.0, 0.0, 10.0));

	// CatmullRom without neighbors duplicates the endpoints
	EXPECT_DOUBLE_EQ(5.0, interpolate(InterpolationType::CatmullRom, 5.0, 0.0, 10.0));
	EXPECT_DOUBLE_EQ(5.0, interpolate(InterpolationType::CatmullRom, 0.5, 0.0, 1.0, 0.0, 0.0, 10.0, 10.0));
	// Four values: midpoint of (0, 10, 10, 0) overshoots
	EXPECT_DOUBLE_EQ(11.25, interpolate(InterpolationType::CatmullRom, 0.5, 0.0, 1.0, 0.0, 10.0, 10.0, 0.0));
	EXPECT_DOUBLE_EQ(2.5, interpolate(InterpolationType::QuadEaseIn, 0.5, 0.0, 1.0, 0.0, 0.0, 10.0, 10.0));
}

TEST_F(SceneGraphUtilTest, testSplitVolumesSkipHidden) {
	SceneGraph source;
	{
		SceneGraphNode node(SceneGraphNodeType::Model);
		node.setName("visible");
		node.createVolume(voxel::Region(0, 0));
		source.emplace(core::move(node));
	}
	{
		SceneGraphNode node(SceneGraphNodeType::Model);
		node.setName("hidden");
		node.createVolume(voxel::Region(0, 0));
		node.setVisible(false);
		source.emplace(core::move(node));
	}

	SceneGraph target;
	math::Vec3i maxSize(1, 1, 1);
	splitVolumes(source, target, false, false, true, maxSize);

	EXPECT_EQ(1u, target.size()); // Root + Visible
	EXPECT_EQ(1u, target.root().children().size());
	if (target.root().children().size() > 0) {
		const SceneGraphNode *visibleNode = target.findNodeByUUID(target.root().children()[0]);
		ASSERT_NE(nullptr, visibleNode);
		EXPECT_EQ("visible", visibleNode->name());
	}
}

TEST_F(SceneGraphUtilTest, testSplitVolumesPreservesNodeTypes) {
	SceneGraph source;
	int groupId = -1;
	{
		SceneGraphNode node(SceneGraphNodeType::Group);
		node.setName("group");
		groupId = source.emplace(core::move(node));
	}
	{
		SceneGraphNode node(SceneGraphNodeType::Camera);
		node.setName("camera");
		source.emplace(core::move(node), groupId);
	}
	{
		SceneGraphNode node(SceneGraphNodeType::Point);
		node.setName("point");
		source.emplace(core::move(node), groupId);
	}
	int modelId = -1;
	{
		SceneGraphNode node(SceneGraphNodeType::Model);
		node.setName("model");
		node.createVolume(voxel::Region(0, 0));
		modelId = source.emplace(core::move(node), groupId);
	}
	{
		SceneGraphNode node(SceneGraphNodeType::ModelReference);
		node.setName("reference");
		ASSERT_TRUE(node.setReference(source.node(modelId)));
		source.emplace(core::move(node), groupId);
	}

	SceneGraph target;
	math::Vec3i maxSize(1, 1, 1);
	splitVolumes(source, target, false, false, false, maxSize);

	int groupCount = 0;
	for (auto iter = target.begin(SceneGraphNodeType::Group); iter != target.end(); ++iter) {
		groupCount++;
	}
	EXPECT_EQ(1, groupCount);

	int cameraCount = 0;
	for (auto iter = target.begin(SceneGraphNodeType::Camera); iter != target.end(); ++iter) {
		cameraCount++;
	}
	EXPECT_EQ(1, cameraCount);

	int pointCount = 0;
	for (auto iter = target.begin(SceneGraphNodeType::Point); iter != target.end(); ++iter) {
		pointCount++;
	}
	EXPECT_EQ(1, pointCount);

	int modelCount = 0;
	for (auto iter = target.begin(SceneGraphNodeType::Model); iter != target.end(); ++iter) {
		modelCount++;
	}
	EXPECT_EQ(1, modelCount);

	int refCount = 0;
	for (auto iter = target.begin(SceneGraphNodeType::ModelReference); iter != target.end(); ++iter) {
		refCount++;
	}
	EXPECT_EQ(1, refCount);
}

TEST_F(SceneGraphUtilTest, testCopySceneGraphNoVolumeCopy) {
	SceneGraph source;
	{
		SceneGraphNode node(SceneGraphNodeType::Model);
		node.setName("model");
		node.createVolume(voxel::Region(0, 0));
		source.emplace(core::move(node));
	}

	SceneGraph target;
	copySceneGraph(target, source, 0, false);

	ASSERT_EQ(2u, target.nodeSize());
	for (auto iter = target.beginModel(); iter != target.end(); ++iter) {
		const SceneGraphNode &srcNode = *source.beginModel();
		// volume pointer should be the same - not a deep copy
		EXPECT_EQ(srcNode.volume(), (*iter).volume());
	}
}

TEST_F(SceneGraphUtilTest, testCopySceneGraphResolveReferencesNoVolumeCopy) {
	SceneGraph source;
	palette::Palette modelPalette;
	modelPalette.setColor(0, color::RGBA(120, 125, 123, 255));
	modelPalette.setSize(1);
	int modelNodeId = -1;
	{
		SceneGraphNode node(SceneGraphNodeType::Model);
		node.setName("model");
		node.createVolume(voxel::Region(0, 0));
		node.setPalette(modelPalette);
		modelNodeId = source.emplace(core::move(node));
	}
	{
		SceneGraphNode node(SceneGraphNodeType::ModelReference);
		node.setName("reference");
		ASSERT_TRUE(node.setReference(source.node(modelNodeId)));
		palette::Palette stalePalette = modelPalette;
		stalePalette.setColor(0, color::RGBA(220, 159, 180, 255));
		node.setPalette(stalePalette);
		source.emplace(core::move(node));
	}

	SceneGraph target;
	copySceneGraphResolveReferences(target, source, 0, false);

	// Both model and reference should now be model nodes
	int modelCount = 0;
	for (auto iter = target.beginModel(); iter != target.end(); ++iter) {
		const SceneGraphNode &node = *iter;
		// volume should be shared with source, not copied
		EXPECT_EQ(source.node(modelNodeId).volume(), node.volume());
		EXPECT_EQ(modelPalette.color(0), node.palette().color(0));
		modelCount++;
	}
	EXPECT_EQ(2, modelCount);
}

} // namespace scenegraph
