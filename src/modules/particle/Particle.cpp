/**
 * @file
 */

#include "Particle.h"
#include "core/Algorithm.h"
#include "core/collection/Buffer.h"
#include "video/Camera.h"
#include "math/Vec4f.h"

namespace particle {

namespace {

constexpr size_t MaxParticleBatchSize = 8192;

} // namespace

void prepare(const core::DynamicArray<Particle> &particles, const video::Camera &camera,
			 core::DynamicArray<Particle> &batch) {
	batch.clear();
	size_t size = math::min(particles.size(), MaxParticleBatchSize);
	batch.reserve(size);

	struct SortKey {
		size_t index;
		float depth;
		Blend blend;
	};

	core::Buffer<SortKey> keys;
	keys.reserve(size);
	for (size_t index = 0; index < particles.size(); ++index) {
		if (keys.size() == MaxParticleBatchSize) {
			break;
		}
		const Particle &p = particles[index];
		if (!p.isValid()) {
			continue;
		}
		const float depth = -(camera.viewMatrix() * math::Vec4f(p.position, 1)).z;
		if (depth < camera.nearPlane() || depth > camera.farPlane()) {
			continue;
		}
		keys.push_back({index, depth, p.blend});
	}
	// Cache camera depth once. A unique tie breaker also prevents the generic
	// quicksort's quadratic equal-key case for coplanar clouds and additive batches.
	core::sort(keys.begin(), keys.end(), [](const SortKey &a, const SortKey &b) {
		if ((a.blend == Blend::Additive) != (b.blend == Blend::Additive)) {
			return b.blend == Blend::Additive;
		}
		if (a.blend != Blend::Additive && a.depth != b.depth) {
			return a.depth > b.depth;
		}
		return a.index < b.index;
	});
	for (const SortKey &key : keys) {
		batch.push_back(particles[key.index]);
	}
}

} // namespace particle
