/**
 * @file
 */

#include "app/tests/AbstractTest.h"
#include "scenegraph/SceneGraphNodeData.h"
#include "image/Image.h"
#include "io/BufferedReadWriteStream.h"
#include "io/FileStream.h"
#include "io/Filesystem.h"
#include "io/FormatDescription.h"
#include "particle/ParticleSystem.h"
#include "scenegraph/SceneGraphNodeParticleEmitter.h"

namespace particle {

class ParticleSystemTest : public app::AbstractTest {};

TEST_F(ParticleSystemTest, testVoxelFallsAndExpires) {
	scenegraph::SceneGraph scene;
	scenegraph::SceneGraphNodeParticleEmitter emitter;
	using Param = scenegraph::SceneGraphNodeParticleEmitter::Parameter;
	emitter.setShape((int)Shape::Voxel);
	emitter.setCount(1);
	emitter.setLife(0.1f);
	emitter.setParameter(Param::Speed, 0.0f);
	emitter.setParameter(Param::Gravity, 10.0f);
	emitter.setParameter(Param::Spin, 0.0f);
	const int id = scene.emplace(core::move(emitter));
	scene.updateTransforms();
	ParticleSystem particles;
	ASSERT_TRUE(particles.start(scene));
	ASSERT_TRUE(particles.emit(id));
	ASSERT_TRUE(particles.update(ParticleSystem::FixedTimeStep, false));
	ASSERT_EQ(1u, particles.particles().size());
	const Particle &cube = particles.particles().front();
	EXPECT_EQ(Shape::Voxel, cube.shape);
	EXPECT_FLOAT_EQ(0.0f, cube.rotation);
	EXPECT_LT(cube.velocity.y, 0.0f);
	ASSERT_TRUE(particles.update(0.15, false));
	EXPECT_TRUE(particles.particles().empty());
}

TEST_F(ParticleSystemTest, testRejectsOversizedSpriteResources) {
	const scenegraph::BlobData bytes(MaxSpriteBytes + 1);
	EXPECT_FALSE(ParticleSystem::loadSprite("oversized.png", bytes));
}

TEST_F(ParticleSystemTest, testEmitterLayersUseSceneImagesAndSeeReplacement) {
	scenegraph::SceneGraph scene;
	const uint8_t red[] = {255, 0, 0, 255};
	const uint8_t blue[] = {0, 0, 255, 255};
	io::BufferedReadWriteStream redPNG, bluePNG;
	ASSERT_TRUE(image::Image::writePNG(redPNG, red, 1, 1, 4));
	ASSERT_TRUE(image::Image::writePNG(bluePNG, blue, 1, 1, 4));
	scenegraph::SceneGraphNodeData redImage;
	redImage.setProperty(scenegraph::PropMimetype, io::format::png().mimeType());
	ASSERT_TRUE(redImage.setBlobData(redPNG.getBuffer(), redPNG.size()));
	const int redId = scene.emplace(core::move(redImage));
	ASSERT_NE(InvalidNodeId, redId);
	scenegraph::SceneGraphNodeData blueImage;
	blueImage.setProperty(scenegraph::PropMimetype, io::format::png().mimeType());
	ASSERT_TRUE(blueImage.setBlobData(bluePNG.getBuffer(), bluePNG.size()));
	const int blueId = scene.emplace(core::move(blueImage));
	ASSERT_NE(InvalidNodeId, blueId);

	scenegraph::SceneGraphNodeParticleEmitter emitter;
	emitter.setShape((int)Shape::Sprite);
	emitter.setCount(1);
	emitter.setSpriteUUID(scene.uuid(redId));
	const int parent = scene.emplace(core::move(emitter));
	ASSERT_NE(InvalidNodeId, parent);
	scenegraph::SceneGraphNodeParticleEmitter layer;
	layer.setShape((int)Shape::Sprite);
	layer.setCount(1);
	layer.setSpriteUUID(scene.uuid(blueId));
	ASSERT_NE(InvalidNodeId, scene.emplace(core::move(layer), parent));
	ParticleSystem particles;
	ASSERT_TRUE(particles.start(scene));
	ASSERT_TRUE(particles.emit(parent)) << particles.error().c_str();
	ASSERT_TRUE(particles.update(ParticleSystem::FixedTimeStep));
	ASSERT_EQ(2u, particles.particles().size());
	EXPECT_NE(particles.particles()[0].sprite->colorAt(0, 0), particles.particles()[1].sprite->colorAt(0, 0));
	EXPECT_FALSE(particles.spriteResourcesChanged());
	scenegraph::toDataNode(scene.node(redId)).setBlobData(scene.node(blueId).blobData());
	EXPECT_TRUE(particles.spriteResourcesChanged());
	ASSERT_TRUE(particles.emit(parent));
	ASSERT_TRUE(particles.update(ParticleSystem::FixedTimeStep));
	ASSERT_EQ(4u, particles.particles().size());
	int blueParticles = 0;
	for (const Particle &p : particles.particles()) {
		blueParticles += p.sprite->colorAt(0, 0) == color::RGBA(0, 0, 255, 255);
	}
	EXPECT_EQ(3, blueParticles);
	EXPECT_FALSE(particles.spriteResourcesChanged());
}

TEST_F(ParticleSystemTest, testPreviewsWithWorldTransformsAndRestartsDeterministically) {
	scenegraph::SceneGraph scene;
	scenegraph::SceneGraphNode parent(scenegraph::SceneGraphNodeType::Group);
	parent.setTranslation(math::Vec3f(8, 0, 0));
	const int parentId = scene.emplace(core::move(parent));
	scenegraph::SceneGraphNodeParticleEmitter emitter;
	scenegraph::SceneGraphNodeParticleEmitter::Settings impactSettings;
	scenegraph::SceneGraphNodeParticleEmitter::builtinPresetSettings("impact", impactSettings);
	emitter.applySettings(impactSettings);
	emitter.setTranslation(math::Vec3f(2, 3, 4));
	emitter.setCount(12.0f);
	emitter.setLayers(false);
	emitter.setSeed(17);
	emitter.setShape((int)Shape::Sprite);

	io::FileStream png(io::filesystem()->open("particle-interlaced.png"));
	ASSERT_TRUE(png.valid());
	scenegraph::BlobData bytes(png.size());
	ASSERT_EQ((int)bytes.size(), png.read(bytes.data(), bytes.size()));
	scenegraph::SceneGraphNodeData sprite;
	sprite.setProperty(scenegraph::PropMimetype, io::format::png().mimeType());
	ASSERT_TRUE(sprite.setBlobData(bytes.data(), bytes.size()));
	const int spriteId = scene.emplace(core::move(sprite));
	ASSERT_NE(InvalidNodeId, spriteId);
	emitter.setSpriteUUID(scene.uuid(spriteId));
	const int id = scene.emplace(core::move(emitter), parentId);
	scene.updateTransforms();

	ParticleSystem preview;
	math::Vec3f first;
	for (int pass = 0; pass < 2; ++pass) {
		ASSERT_TRUE(preview.start(scene, 0)) << preview.error().c_str();
		ASSERT_TRUE(preview.emit(id)) << preview.error().c_str();
		ASSERT_TRUE(preview.update(ParticleSystem::FixedTimeStep / 2)) << preview.error().c_str();
		EXPECT_TRUE(preview.particles().empty());
		ASSERT_TRUE(preview.update(ParticleSystem::FixedTimeStep / 2)) << preview.error().c_str();
		ASSERT_EQ(12u, preview.particles().size());
		const Particle &particle = preview.particles().front();
		ASSERT_EQ(Shape::Sprite, particle.shape);
		ASSERT_TRUE(particle.sprite);
		EXPECT_TRUE(particle.sprite->isLoaded());
		const auto &position = particle.position;
		EXPECT_NEAR(10.0f, position.x, 2.0f);
		if (pass == 0) {
			first = position;
		} else {
			EXPECT_EQ(first, position);
		}
		const float age = particle.age;
		ASSERT_TRUE(preview.update(ParticleSystem::FixedTimeStep)) << preview.error().c_str();
		ASSERT_EQ(12u, preview.particles().size());
		EXPECT_FLOAT_EQ(age * 2, preview.particles().front().age);
		preview.stop();
		EXPECT_TRUE(preview.particles().empty());
	}
}

TEST_F(ParticleSystemTest, testExplosionEmitsLayersAndRejectsMissingSprite) {
	scenegraph::SceneGraph scene;
	scenegraph::SceneGraphNodeParticleEmitter emitter;
	scenegraph::SceneGraphNodeParticleEmitter::Settings explosionSettings;
	ASSERT_TRUE(scenegraph::SceneGraphNodeParticleEmitter::builtinPresetSettings("explosion", explosionSettings));
	emitter.applySettings(explosionSettings);
	const int id = scene.emplace(core::move(emitter));
	scene.updateTransforms();

	ParticleSystem preview;
	ASSERT_TRUE(preview.start(scene));
	ASSERT_TRUE(preview.emit(id));
	ASSERT_TRUE(preview.update(ParticleSystem::FixedTimeStep));
	bool hasRing = false;
	bool hasSpark = false;
	bool hasSmoke = false;
	for (const Particle &p : preview.particles()) {
		hasRing |= p.shape == Shape::Ring;
		hasSpark |= p.shape == Shape::Spark;
		hasSmoke |= p.shape == Shape::Smoke;
	}
	EXPECT_TRUE(hasRing);
	EXPECT_TRUE(hasSpark);
	EXPECT_TRUE(hasSmoke);

	scenegraph::SceneGraph badScene;
	scenegraph::SceneGraphNodeParticleEmitter missingSprite;
	missingSprite.setShape((int)Shape::Sprite);
	missingSprite.setSpriteUUID(core::UUID::generate());
	const int badId = badScene.emplace(core::move(missingSprite));
	badScene.updateTransforms();
	ASSERT_TRUE(preview.start(badScene));
	EXPECT_FALSE(preview.emit(badId));
	EXPECT_TRUE(preview.error().contains("sprite image is missing"));
}

TEST_F(ParticleSystemTest, testCustomSettingsAndAutomaticEmissionWorkWithoutLua) {
	scenegraph::SceneGraph scene;
	scenegraph::SceneGraphNodeParticleEmitter::Settings custom;
	custom.setValue(scenegraph::SceneGraphNodeParticleEmitter::Parameter::Count, 5.0f);
	custom.setValue(scenegraph::SceneGraphNodeParticleEmitter::Parameter::Life, 1.0f);
	custom.setValue(scenegraph::SceneGraphNodeParticleEmitter::Parameter::Size, 1.0f);
	custom.setValue(scenegraph::SceneGraphNodeParticleEmitter::Parameter::SizeStart, 1.0f);
	custom.setValue(scenegraph::SceneGraphNodeParticleEmitter::Parameter::SizeMid, 1.0f);
	custom.setValue(scenegraph::SceneGraphNodeParticleEmitter::Parameter::SizeEnd, 1.0f);
	custom.setValue(scenegraph::SceneGraphNodeParticleEmitter::Parameter::Alpha, 1.0f);
	custom.setValue(scenegraph::SceneGraphNodeParticleEmitter::Parameter::AlphaMid, 1.0f);
	custom.setValue(scenegraph::SceneGraphNodeParticleEmitter::Parameter::AlphaEnd, 1.0f);
	custom.setValue(scenegraph::SceneGraphNodeParticleEmitter::Parameter::MidTime, 0.5f);

	scenegraph::SceneGraphNodeParticleEmitter emitter;
	emitter.applySettings(custom);
	emitter.setAutoEmit(true);
	emitter.setRate(30.0f);
	scene.emplace(core::move(emitter));
	scene.updateTransforms();

	ParticleSystem preview;
	ASSERT_TRUE(preview.start(scene));
	ASSERT_TRUE(preview.update(ParticleSystem::FixedTimeStep * 2));
	EXPECT_EQ(5u, preview.particles().size());
}

TEST_F(ParticleSystemTest, testCatchUpMatchesIndividualTicks) {
	using Param = scenegraph::SceneGraphNodeParticleEmitter::Parameter;
	scenegraph::SceneGraph scene;
	scenegraph::SceneGraphNodeParticleEmitter emitter;
	emitter.setAutoEmit(true);
	emitter.setRate(60.0f);
	emitter.setCount(8);
	emitter.setLife(0.08f);
	emitter.setParameter(Param::Drag, 4.0f);
	emitter.setParameter(Param::MidTime, 0.3f);
	const int id = scene.emplace(core::move(emitter));
	scene.updateTransforms();

	ParticleSystem stepped, batched;
	ASSERT_TRUE(stepped.start(scene));
	ASSERT_TRUE(batched.start(scene));
	ASSERT_TRUE(stepped.emit(id));
	ASSERT_TRUE(batched.emit(id, true));
	ASSERT_EQ(8u, batched.particles().size());
	EXPECT_FLOAT_EQ(0.0f, batched.particles().front().age);
	for (int ticks : {1, 4, 15, 2}) {
		for (int i = 0; i < ticks; ++i) {
			ASSERT_TRUE(stepped.update(ParticleSystem::FixedTimeStep));
		}
		ASSERT_TRUE(batched.update(ticks * ParticleSystem::FixedTimeStep));
		ASSERT_FALSE(stepped.particles().empty());
		ASSERT_EQ(stepped.particles().size(), batched.particles().size());
		for (size_t i = 0; i < stepped.particles().size(); ++i) {
			const Particle &a = stepped.particles()[i];
			const Particle &b = batched.particles()[i];
			EXPECT_EQ(a.position, b.position);
			EXPECT_EQ(a.velocity, b.velocity);
			EXPECT_EQ(a.color, b.color);
			EXPECT_EQ(a.size, b.size);
			EXPECT_EQ(a.age, b.age);
			EXPECT_EQ(a.rotation, b.rotation);
		}
	}
}

} // namespace particle
