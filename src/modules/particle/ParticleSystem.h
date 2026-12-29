/**
 * @file
 */

#pragma once

#include "Particle.h"
#include "core/SharedPtr.h"
#include "core/collection/Buffer.h"
#include "core/collection/DynamicArray.h"
#include "core/collection/DynamicMap.h"
#include "scenegraph/SceneGraph.h"
#include "scenegraph/SceneGraphNode.h"
#include "scenegraph/SceneGraphNodeParticleEmitter.h"

namespace io {
struct FormatDescription;
}

namespace particle {

class ParticleSystem {
private:
	struct ParticleSpec {
		scenegraph::SceneGraphNodeParticleEmitter::Settings settings;
		float stepDrag;
		Shape shape;
		Blend blend;
		image::ImagePtr sprite;
	};
	struct LiveParticle {
		math::Vec3f position{0};
		math::Vec3f velocity{0};
		float age = 0.0f;
		float life = 0.0f;
		float size = 0.0f;
		float rotation = 0.0f;
		float spin = 0.0f;
		float seed = 0.0f;
		core::SharedPtr<ParticleSpec> spec;
	};
	struct SpriteResource {
		scenegraph::SceneGraphNodeBlobData blob;
		const io::FormatDescription *format = nullptr;
		image::ImagePtr image;
	};

	const scenegraph::SceneGraph *_scene = nullptr;
	const scenegraph::SceneGraph *_resources = nullptr;
	scenegraph::FrameIndex _frame = 0;
	core::DynamicMap<core::UUID, SpriteResource, 251, core::UUIDHash> _sprites;
	core::DynamicArray<LiveParticle> _live;
	core::DynamicMap<int, double> _automatic;
	core::DynamicArray<Particle> _particles;
	core::String _error;
	double _accumulator = 0;
	int64_t _seed = 1;

	float nextRandom();
	image::ImagePtr sprite(const core::UUID &dataUUID);
	bool burst(const scenegraph::SceneGraphNodeParticleEmitter::Settings &settings, const math::Vec3f &position,
			   const math::Vec3f &direction, bool allowLayers = true, const image::ImagePtr &sprite = {});
	bool emitNode(int nodeId);
	bool emitAutomaticBursts();
	void simulate(float dt, bool publish);

public:
	static constexpr double FixedTimeStep = 1.0 / 60.0;
	static constexpr float MaxLifetime = 10.0f;
	static image::ImagePtr loadSprite(const core::String &name, const scenegraph::BlobData &bytes);

	bool start(const scenegraph::SceneGraph &scene, scenegraph::FrameIndex frame = 0,
			   const scenegraph::SceneGraph *resources = nullptr);
	bool spriteResourcesChanged() const;
	void stop();
	/** Publish particles immediately when previewing an exact animation frame. */
	bool emit(int nodeId, bool immediate = false);
	bool update(double seconds, bool autoEmit = true);
	void setSceneFrame(scenegraph::FrameIndex frame) {
		_frame = frame;
	}

	bool running() const {
		return _scene != nullptr;
	}
	const core::String &error() const {
		return _error;
	}
	const core::DynamicArray<Particle> &particles() const {
		return _particles;
	}
};

} // namespace particle
