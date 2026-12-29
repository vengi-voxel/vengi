/**
 * @file
 */

#include "sceneruntime/SceneRuntime.h"
#include "voxelformat/private/vengi/VENGIFormat.h"
#include "AbstractFormatTest.h"
#include "core/ConfigVar.h"
#include "core/FourCC.h"
#include "core/ScopedPtr.h"
#include "io/BufferedReadWriteStream.h"
#include "io/FormatDescription.h"
#include "io/MemoryArchive.h"
#include "io/StreamArchive.h"
#include "io/ZipReadStream.h"
#include "io/ZipWriteStream.h"
#include "voxelformat/VolumeFormat.h"
#include "palette/Palette.h"
#include "scenegraph/IKConstraint.h"
#include "scenegraph/SceneGraph.h"
#include "scenegraph/SceneGraphNode.h"
#include "scenegraph/SceneGraphNodeData.h"
#include "scenegraph/SceneGraphNodeLight.h"
#include "scenegraph/SceneGraphNodeParticleEmitter.h"
#include "util/VarUtil.h"
#include "voxel/ChunkMesh.h"
#include "voxel/Mesh.h"
#include "voxel/RawVolume.h"
#include "voxel/SurfaceExtractor.h"
#include "voxel/Voxel.h"
#include "voxelformat/private/mesh/GLTFFormat.h"
#include "voxelformat/tests/TestHelper.h"
#include "voxelutil/VolumeVisitor.h"
#include "math/Vec3i.h"
#include "math/Vec3f.h"
#include "math/Vec2f.h"

namespace voxelformat {

class VENGIFormatTest : public AbstractFormatTest {};

TEST_F(VENGIFormatTest, testLoadVengiScene) {
	scenegraph::SceneGraph scene;
	scenegraph::SceneGraphNodeLight light;
	const core::UUID uuid = light.uuid();
	scene.emplace(core::move(light));
	io::BufferedReadWriteStream stream;
	VENGIFormat format;
	ASSERT_TRUE(format.saveGroups(scene, "light.vengi", io::openStreamArchive((io::SeekableWriteStream *)&stream), {}));
	stream.seek(0);
	scenegraph::SceneGraph loaded;
	ASSERT_TRUE(loadVengi("light.vengi", io::openStreamArchive((io::SeekableReadStream *)&stream), loaded, {}));
	EXPECT_NE(nullptr, loaded.findNodeByUUID(uuid));
}

TEST_F(VENGIFormatTest, testParticleEmitterNodeRoundTripPreservesTypeAndDefinition) {
	scenegraph::SceneGraph scene;
	scenegraph::SceneGraphNodeParticleEmitter emitter;
	emitter.setName("Smoke emitter");
	emitter.setCount(24.0f);
	emitter.transform().setLocalTranslation(math::Vec3f(2, 3, 4));
	emitter.keyFrame(emitter.addKeyFrame(6)).triggerEvent = true;
	const core::UUID uuid = emitter.uuid();
	scene.emplace(core::move(emitter));
	scene.updateTransforms();
	io::BufferedReadWriteStream stream;
	VENGIFormat format;
	ASSERT_TRUE(format.saveGroups(scene, "emitter.vengi", io::openStreamArchive((io::SeekableWriteStream *)&stream), {}));
	stream.seek(sizeof(uint32_t));
	{
		io::ZipReadStream payload(stream, stream.size());
		uint32_t version = 0;
		ASSERT_NE(-1, payload.readUInt32(version));
		EXPECT_EQ(14u, version);
	}
	stream.seek(0);
	scenegraph::SceneGraph loaded;
	ASSERT_TRUE(format.loadGroups("emitter.vengi", io::openStreamArchive((io::SeekableReadStream *)&stream), loaded, {}));
	EXPECT_EQ(0u, loaded.size(scenegraph::SceneGraphNodeType::Group));
	const scenegraph::SceneGraphNode *node = loaded.findNodeByUUID(uuid);
	ASSERT_NE(nullptr, node);
	EXPECT_TRUE(node->isParticleEmitterNode());
	EXPECT_FALSE(node->isPointNode());
	const scenegraph::SceneGraphNodeParticleEmitter &loadedEmitter = scenegraph::toParticleEmitterNode(*node);
	EXPECT_FLOAT_EQ(24.0f, loadedEmitter.count());
	EXPECT_EQ(math::Vec3f(2, 3, 4), node->transform().localTranslation());
	EXPECT_FALSE(loadedEmitter.hasBlobData());
	const scenegraph::AnimationEvents events = loaded.animationEvents(0, 10);
	ASSERT_EQ(1u, events.size());
	EXPECT_EQ(6, events.front().frame);
	EXPECT_EQ(node->id(), events.front().nodeId);

	stream.seek(0);
	io::FileDescription description;
	description.set("emitter.vengi");
	scenegraph::SceneGraph generic;
	ASSERT_TRUE(loadFormat(description, io::openStreamArchive((io::SeekableReadStream *)&stream), generic, {}));
	EXPECT_EQ(1u, generic.size(scenegraph::SceneGraphNodeType::ParticleEmitter));

	io::BufferedReadWriteStream truncated;
	stream.seek(0);
	const int64_t halfSize = stream.size() / 2;
	core::Buffer<uint8_t> raw(halfSize);
	ASSERT_EQ((int)halfSize, stream.read(raw.data(), raw.size()));
	ASSERT_EQ((int)halfSize, truncated.write(raw.data(), raw.size()));
	truncated.seek(0);
	scenegraph::SceneGraph bad;
	EXPECT_FALSE(
		format.loadGroups("truncated.vengi", io::openStreamArchive((io::SeekableReadStream *)&truncated), bad, {}));
}

TEST_F(VENGIFormatTest, testParticleSpriteDataReferenceRoundTrip) {
	scenegraph::SceneGraph scene;
	scenegraph::SceneGraphNodeData sprite;
	sprite.setProperty(scenegraph::PropMimetype, io::format::png().mimeType());
	ASSERT_TRUE(sprite.setBlobData("image data", 10));
	const int spriteId = scene.emplace(core::move(sprite));
	ASSERT_NE(InvalidNodeId, spriteId);
	const core::UUID spriteUUID = scene.uuid(spriteId);

	scenegraph::SceneGraphNodeParticleEmitter emitter;
	emitter.setShape(4);
	emitter.setSpriteUUID(spriteUUID);
	const core::UUID emitterUUID = emitter.uuid();
	ASSERT_NE(InvalidNodeId, scene.emplace(core::move(emitter)));
	const io::ArchivePtr archive = io::openMemoryArchive();
	VENGIFormat format;
	ASSERT_TRUE(format.saveGroups(scene, "sprite-data.vengi", archive, {}));
	scenegraph::SceneGraph loaded;
	ASSERT_TRUE(format.loadGroups("sprite-data.vengi", archive, loaded, {}));
	const auto *loadedEmitter = loaded.findNodeByUUID(emitterUUID);
	ASSERT_NE(nullptr, loadedEmitter);
	EXPECT_FALSE(loadedEmitter->hasBlobData());
	const scenegraph::SceneGraphNodeData *loadedSprite =
		scenegraph::toParticleEmitterNode(*loadedEmitter).spriteSource(loaded);
	ASSERT_NE(nullptr, loadedSprite);
	EXPECT_EQ(spriteUUID, loadedSprite->uuid());
	EXPECT_EQ(10u, loadedSprite->blobData()->size());
}

TEST_F(VENGIFormatTest, testUnknownNodeBlobSubTypeIsSkipped) {
	scenegraph::SceneGraph scene;
	scenegraph::SceneGraphNodeData data;
	data.setName("BlobData");
	const uint8_t dataBytes[] = {9, 8, 7};
	ASSERT_TRUE(data.setBlobData(dataBytes, sizeof(dataBytes)));
	const core::UUID uuid = data.uuid();
	scene.emplace(core::move(data));

	io::BufferedReadWriteStream saved;
	VENGIFormat format;
	ASSERT_TRUE(format.saveGroups(scene, "blob.vengi", io::openStreamArchive((io::SeekableWriteStream *)&saved), {}));
	saved.seek(sizeof(uint32_t));
	io::ZipReadStream unzip(saved, saved.size());
	io::BufferedReadWriteStream unzipBuf;
	uint8_t tmp[256];
	while (!unzip.eos()) {
		const int r = unzip.read(tmp, sizeof(tmp));
		ASSERT_GE(r, 0);
		if (r == 0) {
			break;
		}
		ASSERT_EQ(r, unzipBuf.write(tmp, r));
	}
	const uint8_t *raw = unzipBuf.getBuffer();
	const size_t rawSize = (size_t)unzipBuf.size();

	// Insert an unknown BLOB chunk right before the Data node's BLOB chunk.
	const uint32_t blobMagic = FourCC('B', 'L', 'O', 'B');
	size_t insertPos = rawSize;
	for (size_t i = 0; i + sizeof(blobMagic) <= rawSize; ++i) {
		uint32_t val = 0;
		core_memcpy(&val, &raw[i], sizeof(val));
		if (val == blobMagic) {
			insertPos = i;
			break;
		}
	}
	ASSERT_LT(insertPos, rawSize);

	io::BufferedReadWriteStream patched;
	ASSERT_TRUE(patched.writeUInt32(FourCC('V', 'E', 'N', 'G')));
	{
		io::ZipWriteStream zip(patched, 4);
		ASSERT_EQ((int)insertPos, zip.write(raw, insertPos));
		ASSERT_TRUE(zip.writeUInt32(FourCC('B', 'L', 'O', 'B')));
		ASSERT_TRUE(zip.writeUInt32(FourCC('T', 'E', 'S', 'T')));
		const uint8_t unknownBytes[] = {1, 2, 3, 4, 5};
		ASSERT_TRUE(zip.writeUInt32(sizeof(unknownBytes)));
		ASSERT_EQ((int)sizeof(unknownBytes), zip.write(unknownBytes, sizeof(unknownBytes)));
		ASSERT_EQ((int)(rawSize - insertPos), zip.write(raw + insertPos, rawSize - insertPos));
		ASSERT_TRUE(zip.flush());
	}
	patched.seek(0);

	scenegraph::SceneGraph loaded;
	ASSERT_TRUE(format.loadGroups("blob.vengi", io::openStreamArchive((io::SeekableReadStream *)&patched), loaded, {}));
	const scenegraph::SceneGraphNode *loadedNode = loaded.findNodeByUUID(uuid);
	ASSERT_NE(nullptr, loadedNode);
	ASSERT_TRUE(loadedNode->hasBlobData());
	ASSERT_EQ(sizeof(dataBytes), loadedNode->blobData()->size());
	EXPECT_EQ(0, core_memcmp(dataBytes, loadedNode->blobData()->data(), sizeof(dataBytes)));
}

TEST_F(VENGIFormatTest, testSaveReportsFlushFailure) {
	class FailingStream : public io::BufferedReadWriteStream {
	public:
		bool flush() override {
			return false;
		}
	};
	class FailingArchive : public io::MemoryArchive {
	public:
		io::SeekableWriteStream *writeStream(const core::String &) override {
			return new FailingStream();
		}
	};
	scenegraph::SceneGraph sceneGraph;
	ASSERT_NO_FATAL_FAILURE(testLoad(sceneGraph, "cube.vengi", 1));
	VENGIFormat format;
	EXPECT_FALSE(format.save(sceneGraph, "failed.vengi", core::make_shared<FailingArchive>(), testSaveCtx));
}

TEST_F(VENGIFormatTest, testMeshChrKnightGreedyTexture) {
	util::ScopedVarChange var(cfg::VoxformatMeshMode, (int)voxel::SurfaceExtractionType::GreedyTexture);
	scenegraph::SceneGraph sceneGraph;
	testLoad(sceneGraph, "chr_knight.vengi", 19);
	if (HasFatalFailure()) {
		return;
	}

	struct Expected {
		uint32_t vertices;
		uint32_t indices;
	} expected[] = {{24, 36},  {24, 36},  {212, 318}, {136, 204}, {88, 132}, {68, 102}, {64, 96},
					{68, 102}, {64, 96},  {24, 36},   {68, 102},  {24, 36},  {40, 60},  {24, 36},
					{24, 36},  {68, 102}, {24, 36},   {40, 60},   {24, 36}};
	int nodes = 0;
	for (const auto &e : sceneGraph.nodes()) {
		const scenegraph::SceneGraphNode &node = e->value;
		if (node.type() != scenegraph::SceneGraphNodeType::Model) {
			continue;
		}
		const voxel::RawVolume *v = node.volume();
		voxel::ChunkMesh mesh;
		voxel::SurfaceExtractionContext ctx = voxel::createContext(voxel::SurfaceExtractionType::GreedyTexture, v,
																   v->region(), node.palette(), mesh, math::Vec3i(0));
		voxel::extractSurface(ctx);
		EXPECT_EQ(expected[nodes].vertices, mesh.mesh[0].getVertexVector().size());
		EXPECT_EQ(expected[nodes].indices, mesh.mesh[0].getIndexVector().size());
		nodes++;
	}
}

TEST_F(VENGIFormatTest, testMeshCubeGreedyTexture) {
	util::ScopedVarChange var(cfg::VoxformatMeshMode, (int)voxel::SurfaceExtractionType::GreedyTexture);
	scenegraph::SceneGraph sceneGraph;
	testLoad(sceneGraph, "cube.vengi", 1);
	if (HasFatalFailure()) {
		return;
	}

	scenegraph::SceneGraphNode *node = sceneGraph.firstModelNode();
	ASSERT_NE(node, nullptr);

	const voxel::RawVolume *v = node->volume();
	voxel::ChunkMesh mesh;
	voxel::SurfaceExtractionContext ctx = voxel::createContext(voxel::SurfaceExtractionType::GreedyTexture, v,
															   v->region(), node->palette(), mesh, math::Vec3i(0));
	voxel::extractSurface(ctx);
	uint32_t expectedFaces = 6u;
	const voxel::VertexArray &vertices = mesh.mesh[0].getVertexVector();
	const voxel::IndexArray &indices = mesh.mesh[0].getIndexVector();
	ASSERT_EQ(expectedFaces * 4u, vertices.size());
	ASSERT_EQ(expectedFaces * 6u, indices.size());

	// clang-format off
	const voxel::IndexArray::value_type expectedIndices[] = {
		0, 1, 2, 0, 2, 3,
		4, 5, 6, 4, 6, 7,
		8, 9, 10, 8, 10, 11,
		12, 13, 14, 12, 14, 15,
		16, 17, 18, 16, 18, 19,
		20, 21, 22, 20, 22, 23
	};
	const math::Vec3f expectedPositions[] = {
		{0, 0, 0}, {0, 0, 3}, {0, 3, 3}, {0, 3, 0},
		{3, 0, 0}, {3, 3, 0}, {3, 3, 3}, {3, 0, 3},
		{0, 0, 0}, {3, 0, 0}, {3, 0, 3}, {0, 0, 3},
		{0, 3, 0}, {0, 3, 3}, {3, 3, 3}, {3, 3, 0},
		{0, 0, 0}, {0, 3, 0}, {3, 3, 0}, {3, 0, 0},
		{0, 0, 3}, {3, 0, 3}, {3, 3, 3}, {0, 3, 3}
	};
	// clang-format on

	for (uint32_t i = 0; i < indices.size(); i++) {
		ASSERT_EQ(expectedIndices[i], indices[i]) << "index " << i;
	}
	for (uint32_t i = 0; i < vertices.size(); i++) {
		ASSERT_EQ(expectedPositions[i], vertices[i].position) << "vertex " << i;
	}
}

TEST_F(VENGIFormatTest, testMeshCubeGreedyTextureGLTF) {
	util::ScopedVarChange var(cfg::VoxformatMeshMode, (int)voxel::SurfaceExtractionType::GreedyTexture);
	scenegraph::SceneGraph sceneGraph;
	testLoad(sceneGraph, "cube.vengi", 1);
	if (HasFatalFailure()) {
		return;
	}
	const io::ArchivePtr &archive = helper_filesystemarchive();

	const core::String modeFilename = "cube.gltf";
	GLTFFormat format;
	ASSERT_TRUE(format.save(sceneGraph, modeFilename, archive, testSaveCtx))
		<< "Could not save " << modeFilename.c_str();

	scenegraph::SceneGraph sceneGraphLoad;
	ASSERT_TRUE(format.load(modeFilename, archive, sceneGraphLoad, testLoadCtx))
		<< "Could not load " << modeFilename.c_str();
	voxel::sceneGraphComparator(sceneGraph, sceneGraphLoad, voxel::ValidateFlags::Mesh);
	scenegraph::SceneGraphNode *node = sceneGraphLoad.firstModelNode();
	ASSERT_NE(node, nullptr);
	const voxel::RawVolume *v = node->volume();
	ASSERT_EQ(27, voxelutil::countVoxels(*v));
}

TEST_F(VENGIFormatTest, testSaveSmallVolume) {
	VENGIFormat f;
	testSaveSmallVolume("testSaveSmallVolume.vengi", &f);
}

TEST_F(VENGIFormatTest, testSaveLoadVoxel) {
	VENGIFormat f;
	testSaveLoadVoxel("testSaveLoadVoxel.vengi", &f);
}

TEST_F(VENGIFormatTest, testSaveLoadIKConstraint) {
	VENGIFormat f;
	palette::Palette pal;
	pal.magicaVoxel();
	const voxel::Region &region = voxel::Region::fromSize(2);
	voxel::RawVolume original(region);
	ASSERT_TRUE(original.setVoxel(0, 0, 0, voxel::createVoxel(pal, 1)));

	scenegraph::SceneGraph sceneGraphSave;
	int effectorNodeId;
	{
		scenegraph::SceneGraphNode effectorNode(scenegraph::SceneGraphNodeType::Model);
		effectorNode.setUnownedVolume(&original);
		effectorNode.setPalette(pal);
		effectorNode.setName("effector-node");
		effectorNodeId = sceneGraphSave.emplace(core::move(effectorNode));
		ASSERT_NE(InvalidNodeId, effectorNodeId);
	}
	{
		scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
		node.setUnownedVolume(&original);
		node.setPalette(pal);
		node.keyFrame(0).ikInfluence = 0.3f;
		node.setName("ik-node");

		scenegraph::IKConstraint ik;
		ik.effectorUUID = sceneGraphSave.node(effectorNodeId).uuid();
		ik.poleUUID = ik.effectorUUID;
		ik.hinge = true;
		ik.axis = 2;
		ik.poleAngle = 0.8f;
		ik.rest = math::angleAxis(1.0f, math::Vec3f(1,0,0));
		ik.rollMin = -1.5f;
		ik.rollMax = 2.0f;
		ik.visible = false;
		ik.anchor = true;
		scenegraph::IKConstraint::RadiusConstraint swing;
		swing.center = math::Vec2f(0.5f, 1.0f);
		swing.radius = 0.75f;
		ik.swingLimits.push_back(swing);
		node.setIkConstraint(ik);

		sceneGraphSave.emplace(core::move(node));
	}

	const io::ArchivePtr &archive = helper_archive();
	ASSERT_TRUE(f.saveGroups(sceneGraphSave, "testIK.vengi", archive, testSaveCtx));

	scenegraph::SceneGraph sceneGraphLoad;
	ASSERT_TRUE(f.loadGroups("testIK.vengi", archive, sceneGraphLoad, testLoadCtx));

	// find the ik-node by name
	const scenegraph::SceneGraphNode *loadedIKNode = nullptr;
	const scenegraph::SceneGraphNode *loadedEffectorNode = nullptr;
	for (auto iter = sceneGraphLoad.beginModel(); iter != sceneGraphLoad.end(); ++iter) {
		if ((*iter).name() == "ik-node") {
			loadedIKNode = &*iter;
		} else if ((*iter).name() == "effector-node") {
			loadedEffectorNode = &*iter;
		}
	}
	ASSERT_NE(nullptr, loadedIKNode);
	ASSERT_NE(nullptr, loadedEffectorNode);
	EXPECT_FLOAT_EQ(0.3f, loadedIKNode->keyFrame(0)->ikInfluence);
	ASSERT_TRUE(loadedIKNode->hasIKConstraint());
	const scenegraph::IKConstraint *loadedIK = loadedIKNode->ikConstraint();
	ASSERT_NE(nullptr, loadedIK);
	EXPECT_EQ(loadedEffectorNode->uuid(), loadedIK->effectorUUID);
	EXPECT_EQ(loadedIK->poleUUID, loadedEffectorNode->uuid());
	EXPECT_EQ(2, loadedIK->axis);
	EXPECT_TRUE(loadedIK->hinge);
	EXPECT_FLOAT_EQ(0.8f, loadedIK->poleAngle);
	EXPECT_FLOAT_EQ(math::sin(0.5f), loadedIK->rest.x);
	EXPECT_FLOAT_EQ(-1.5f, loadedIK->rollMin);
	EXPECT_FLOAT_EQ(2.0f, loadedIK->rollMax);
	EXPECT_FALSE(loadedIK->visible);
	EXPECT_TRUE(loadedIK->anchor);
	ASSERT_EQ(1u, loadedIK->swingLimits.size());
	EXPECT_FLOAT_EQ(0.5f, loadedIK->swingLimits[0].center.x);
	EXPECT_FLOAT_EQ(1.0f, loadedIK->swingLimits[0].center.y);
	EXPECT_FLOAT_EQ(0.75f, loadedIK->swingLimits[0].radius);
}

TEST_F(VENGIFormatTest, testSparseAirRuns) {
	VENGIFormat format;
	palette::Palette pal;
	pal.magicaVoxel();
	voxel::RawVolume original(voxel::Region(-1, 0, -128, 9, 8, 140));
	for (int x = 1; x <= 9; ++x) {
		for (int y = 0; y <= 8; ++y) {
			for (int z = 0; z < 9; ++z) {
				original.setVoxel(x, y, z, voxel::createVoxel(pal, 5, 3, 0u, 42u));
			}
		}
	}
	ASSERT_TRUE(original.isSparse());
	for (int z = -125; z <= 140; ++z) {
		original.setVoxel(0, 1, z, voxel::createVoxel(pal, (uint8_t)(z + 126), 3, 0u, 42u));
	}
	original.setVoxel(-1, 0, 127, voxel::createVoxel(pal, 1));
	original.setVoxel(-1, 1, -128, voxel::createVoxel(pal, 2));
	original.setVoxel(1, 2, 100, voxel::createVoxel(pal, 3, 5, 0u, 42u));
	scenegraph::SceneGraph graph;
	scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
	node.setUnownedVolume(&original);
	node.setPalette(pal);
	ASSERT_NE(InvalidNodeId, graph.emplace(core::move(node)));

	const io::ArchivePtr &archive = helper_archive();
	ASSERT_TRUE(format.saveGroups(graph, "air.vengi", archive, testSaveCtx));
	scenegraph::SceneGraph loaded;
	ASSERT_TRUE(format.loadGroups("air.vengi", archive, loaded, testLoadCtx));
	ASSERT_NE(nullptr, loaded.firstModelNode());
	const voxel::RawVolume *volume = loaded.firstModelNode()->volume();
	ASSERT_NE(nullptr, volume);
	EXPECT_TRUE(volume->isSparse());
	EXPECT_TRUE(original.equals(*volume));
}

TEST_F(VENGIFormatTest, testSaveLoadBoneIndices) {
	VENGIFormat f;
	palette::Palette pal;
	pal.magicaVoxel();
	const voxel::Region &region = voxel::Region::fromSize(2);
	voxel::RawVolume original(region);
	ASSERT_TRUE(original.setVoxel(0, 0, 0, voxel::createVoxel(pal, 1, NO_NORMAL, 0u, 3u)));
	ASSERT_TRUE(original.setVoxel(1, 0, 0, voxel::createVoxel(pal, 2, NO_NORMAL, 0u, 7u)));
	ASSERT_TRUE(original.setVoxel(0, 1, 0, voxel::createVoxel(pal, 3, NO_NORMAL, 0u, 255u)));

	scenegraph::SceneGraph sceneGraphSave;
	{
		scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
		node.setUnownedVolume(&original);
		node.setPalette(pal);
		node.setName("bones");
		ASSERT_NE(InvalidNodeId, sceneGraphSave.emplace(core::move(node)));
	}

	const io::ArchivePtr &archive = helper_archive();
	ASSERT_TRUE(f.saveGroups(sceneGraphSave, "testBones.vengi", archive, testSaveCtx));

	scenegraph::SceneGraph sceneGraphLoad;
	ASSERT_TRUE(f.loadGroups("testBones.vengi", archive, sceneGraphLoad, testLoadCtx));
	const scenegraph::SceneGraphNode *loaded = sceneGraphLoad.firstModelNode();
	ASSERT_NE(nullptr, loaded);
	const voxel::RawVolume *loadedVolume = loaded->volume();
	ASSERT_NE(nullptr, loadedVolume);

	const voxel::Voxel &v0 = loadedVolume->voxel(0, 0, 0);
	EXPECT_EQ(1u, v0.getColor());
	EXPECT_EQ(3u, v0.getBoneIdx());

	const voxel::Voxel &v1 = loadedVolume->voxel(1, 0, 0);
	EXPECT_EQ(2u, v1.getColor());
	EXPECT_EQ(7u, v1.getBoneIdx());

	const voxel::Voxel &v2 = loadedVolume->voxel(0, 1, 0);
	EXPECT_EQ(3u, v2.getColor());
	EXPECT_EQ(255u, v2.getBoneIdx());
}

TEST_F(VENGIFormatTest, testSaveLoadOpacity) {
	VENGIFormat f;
	palette::Palette pal;
	pal.magicaVoxel();
	const voxel::Region &region = voxel::Region::fromSize(2);
	voxel::RawVolume original(region);
	ASSERT_TRUE(original.setVoxel(0, 0, 0, voxel::createVoxel(pal, 1)));

	scenegraph::SceneGraph sceneGraphSave;
	{
		scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
		node.setUnownedVolume(&original);
		node.setPalette(pal);
		node.setName("faded");
		node.setOpacity(0.4f);
		node.setPhysicsBodyType(scenegraph::PhysicsBodyType::Kinematic);
		node.setProperty(scenegraph::PropPhysicsFriction, 0.35f);
		node.setProperty(scenegraph::PropPhysicsMass, 2.5f);
		node.setProperty(scenegraph::PropPhysicsBounciness, 0.75f);
		ASSERT_NE(InvalidNodeId, sceneGraphSave.emplace(core::move(node)));
	}

	const io::ArchivePtr &archive = helper_archive();
	ASSERT_TRUE(f.save(sceneGraphSave, "testOpacity.vengi", archive, testSaveCtx));

	scenegraph::SceneGraph sceneGraphLoad;
	ASSERT_TRUE(f.load("testOpacity.vengi", archive, sceneGraphLoad, testLoadCtx));
	const scenegraph::SceneGraphNode *loaded = sceneGraphLoad.firstModelNode();
	ASSERT_NE(nullptr, loaded);
	EXPECT_EQ("faded", loaded->name());
	EXPECT_FLOAT_EQ(0.4f, loaded->opacity());
	EXPECT_EQ(scenegraph::PhysicsBodyType::Kinematic, loaded->physicsBodyType());
	EXPECT_FLOAT_EQ(0.35f, loaded->physicsFriction());
	EXPECT_FLOAT_EQ(2.5f, loaded->physicsMass());
	EXPECT_FLOAT_EQ(0.75f, loaded->physicsBounciness());
}

TEST_F(VENGIFormatTest, testSceneScriptRoundTrip) {
	scenegraph::SceneRuntime runtime;
	VENGIFormat f;
	palette::Palette pal;
	pal.magicaVoxel();
	const voxel::Region &region = voxel::Region::fromSize(2);
	voxel::RawVolume original(region);
	ASSERT_TRUE(original.setVoxel(0, 0, 0, voxel::createVoxel(pal, 1)));

	scenegraph::SceneGraph sceneGraphSave;
	{
		scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
		node.setUnownedVolume(&original);
		node.setPalette(pal);
		node.setName("scripted");
		ASSERT_NE(InvalidNodeId, sceneGraphSave.emplace(core::move(node)));
	}
	scenegraph::SceneGraphNodeData module;
	module.setName("colors");
	module.setProperty(scenegraph::PropMimetype, io::format::lua()->mimeType());
	module.setProperty(scenegraph::PropRole, "scene-module");
	const core::String moduleSource = "return { 11, 22, 33 }";
	ASSERT_TRUE(module.setBlobData(moduleSource.c_str(), moduleSource.size()));
	ASSERT_NE(InvalidNodeId, sceneGraphSave.emplace(core::move(module)));
	const core::String script = R"(
		local colors = g_scenegraph.module("colors")
		function tick(dt, now, frame)
			local node = g_scenegraph.get(g_scenegraph.nodeIds()[1])
			node:palette():setColor(1, colors[1], colors[2], colors[3], 255)
		end
	)";
	ASSERT_TRUE(sceneGraphSave.setScript(script));

	const io::ArchivePtr &archive = helper_archive();
	ASSERT_TRUE(f.save(sceneGraphSave, "testSceneScript.vengi", archive, testSaveCtx));

	scenegraph::SceneGraph sceneGraphLoad;
	ASSERT_TRUE(f.load("testSceneScript.vengi", archive, sceneGraphLoad, testLoadCtx));
	EXPECT_TRUE(sceneGraphLoad.hasScript());
	EXPECT_EQ(script, sceneGraphLoad.script());
	EXPECT_FALSE(sceneGraphLoad.root().hasBlobData());
	ASSERT_NE(nullptr, sceneGraphLoad.scriptNode());
	EXPECT_TRUE(sceneGraphLoad.scriptNode()->isDataNode());
	EXPECT_FALSE(runtime.tick(sceneGraphLoad, 0.016, 0.016, 0));
	runtime.setScriptEnabled(sceneGraphLoad, true);
	ASSERT_TRUE(runtime.tick(sceneGraphLoad, 0.016, 0.016, 0));
	const scenegraph::SceneGraphNode *loaded = sceneGraphLoad.firstModelNode();
	ASSERT_NE(nullptr, loaded);
	EXPECT_EQ(color::RGBA(11, 22, 33, 255), loaded->palette().color(1));
}

TEST_F(VENGIFormatTest, testDataNodeRoundTrip) {
	scenegraph::SceneGraph graph;
	scenegraph::SceneGraphNodeData node;
	node.setProperty(scenegraph::PropMimetype, io::format::audio()[0].mimeType());
	node.setProperty(scenegraph::PropAudioRange, 128.0f);
	node.setProperty(scenegraph::PropAudioVolume, 0.5f);
	node.setProperty(scenegraph::PropAudioPitch, 1.25f);
	node.setProperty(scenegraph::PropAudioLoop, true);
	node.setProperty(scenegraph::PropAudioFalloff, "quadratic");
	node.setProperty(scenegraph::PropAudioChannel, "engine");
	const uint8_t bytes[] = {42, 0, 17};
	ASSERT_TRUE(node.setBlobData(bytes, sizeof(bytes)));
	node.keyFrame(node.addKeyFrame(18)).triggerEvent = true;
	const core::UUID uuid = node.uuid();
	ASSERT_NE(InvalidNodeId, graph.emplace(core::move(node)));
	const io::MemoryArchivePtr archive = io::openMemoryArchive();
	scenegraph::SceneGraphNodeLight lightNode;
	lightNode.setLightType(scenegraph::LightType::Directional);
	lightNode.setIntensity(2.0f);
	const core::UUID lightUUID = lightNode.uuid();
	for (const bool withLight : {false, true}) {
		SCOPED_TRACE(withLight);
		if (withLight) {
			ASSERT_NE(InvalidNodeId, graph.emplace(core::move(lightNode)));
		}
		const core::String filename = withLight ? "data-and-light.vengi" : "data-only.vengi";
		ASSERT_TRUE(saveFormat(graph, filename, &VENGIFormat::format(), archive, testSaveCtx));
		{
			core::ScopedPtr<io::SeekableReadStream> stream(archive->readStream(filename));
			ASSERT_TRUE(stream);
			stream->seek(sizeof(uint32_t));
			io::ZipReadStream payload(*stream, stream->size());
			uint32_t version = 0;
			ASSERT_NE(-1, payload.readUInt32(version));
			EXPECT_EQ(14u, version);
		}

		scenegraph::SceneGraph loaded;
		io::FileDescription description;
		description.set(filename);
		ASSERT_TRUE(loadFormat(description, archive, loaded, testLoadCtx));
		const scenegraph::SceneGraphNodeData *data = scenegraph::toDataNode(loaded.findNodeByUUID(uuid));
		ASSERT_TRUE(data && data->isDataNode());
		const scenegraph::AnimationEvents events = loaded.animationEvents(18, 18);
		ASSERT_EQ(1u, events.size());
		EXPECT_EQ(data->id(), events.front().nodeId);
		EXPECT_EQ(io::format::audio(), data->audioDataFormat());
		EXPECT_FLOAT_EQ(128.0f, data->audioRange());
		EXPECT_FLOAT_EQ(0.5f, data->audioVolume());
		EXPECT_FLOAT_EQ(1.25f, data->audioPitch());
		EXPECT_TRUE(data->audioLoop());
		EXPECT_EQ("quadratic", data->property(scenegraph::PropAudioFalloff));
		EXPECT_EQ("engine", data->property(scenegraph::PropAudioChannel));
		ASSERT_TRUE(data->hasBlobData());
		ASSERT_EQ(sizeof(bytes), data->blobData()->size());
		EXPECT_EQ(0, core_memcmp(bytes, data->blobData()->data(), sizeof(bytes)));
		EXPECT_FALSE(loaded.hasScript());
		if (withLight) {
			const auto *light = loaded.findNodeByUUID(lightUUID);
			ASSERT_TRUE(light && light->isLightNode());
			EXPECT_EQ(scenegraph::LightType::Directional, scenegraph::toLightNode(*light).lightType());
			EXPECT_FLOAT_EQ(2.0f, scenegraph::toLightNode(*light).intensity());
		}
	}
}

} // namespace voxelformat
