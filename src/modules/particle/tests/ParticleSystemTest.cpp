/**
 * @file
 */

#include "app/tests/AbstractTest.h"
#include "io/FileStream.h"
#include "io/Filesystem.h"
#include "particle/ParticleSystem.h"
#include "scenegraph/SceneGraphNodeParticleEmitter.h"

namespace particle {

class ParticleSystemTest : public app::AbstractTest {};

TEST_F(ParticleSystemTest, testRejectsOversizedSpriteResources) {
	const scenegraph::BlobData bytes(MaxSpriteBytes + 1);
	EXPECT_FALSE(ParticleSystem::loadSprite("oversized.png", bytes));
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
	emitter.setSprite("sprites/test.png");

	io::FileStream png(io::filesystem()->open("particle-interlaced.png"));
	ASSERT_TRUE(png.valid());
	scenegraph::BlobData bytes(png.size());
	ASSERT_EQ((int)bytes.size(), png.read(bytes.data(), bytes.size()));
	ASSERT_TRUE(emitter.setBlobData(bytes.data(), bytes.size()));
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
	missingSprite.setSprite("sprites/does-not-exist.png");
	const int badId = badScene.emplace(core::move(missingSprite));
	badScene.updateTransforms();
	ASSERT_TRUE(preview.start(badScene));
	EXPECT_FALSE(preview.emit(badId));
	EXPECT_TRUE(preview.error().contains("embedded PNG"));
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

} // namespace particle
