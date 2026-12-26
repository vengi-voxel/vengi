/**
 * @file
 */

#include "Particle.h"
#include "core/Algorithm.h"
#include "core/collection/Buffer.h"
#include "video/Camera.h"
#include "math/Vec4f.h"
#include <string.h>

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
		uint32_t order;
	};

	core::Buffer<SortKey> keys;
	constexpr size_t RadixThreshold = 256;
	keys.reserve(size >= RadixThreshold ? 2 * size : size);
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
		uint32_t order = UINT32_MAX;
		if (p.blend != Blend::Additive) {
			// Descending IEEE 754 depth, with both signed zeros sharing a key.
			uint32_t bits = 0;
			static_assert(sizeof(bits) == sizeof(depth));
			memcpy(&bits, &depth, sizeof(bits));
			order = depth == 0.0f ? 0x7fffffffu : (bits >> 31u ? bits : bits ^ 0x7fffffffu);
		}
		keys.push_back({index, order});
	}
	if (keys.size() < RadixThreshold) {
		core::sort(keys.begin(), keys.end(), [](const SortKey &a, const SortKey &b) {
			return a.order == b.order ? a.index < b.index : a.order < b.order;
		});
	} else {
		// Four stable passes preserve input order for equal depths and additive particles.
		SortKey *src = keys.data();
		SortKey *dst = src + keys.size();
		for (uint32_t shift = 0; shift < 32; shift += 8) {
			uint32_t offsets[256] = {};
			for (size_t i = 0; i < keys.size(); ++i) {
				++offsets[(src[i].order >> shift) & 255u];
			}
			uint32_t base = 0;
			for (uint32_t &offset : offsets) {
				const uint32_t count = offset;
				offset = base;
				base += count;
			}
			for (size_t i = 0; i < keys.size(); ++i) {
				dst[offsets[(src[i].order >> shift) & 255u]++] = src[i];
			}
			core::exchange(src, dst);
		}
	}
	for (const SortKey &key : keys) {
		batch.push_back(particles[key.index]);
	}
}

} // namespace particle
