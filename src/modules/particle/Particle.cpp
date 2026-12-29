/**
 * @file
 */

#include "Particle.h"
#include "core/Algorithm.h"
#include "core/StandardLib.h"
#include "video/Camera.h"
#include "math/Vec4f.h"

namespace particle {

namespace {

constexpr size_t MaxParticleBatchSize = 8192;

} // namespace

void ParticleBatch::prepare(const core::DynamicArray<Particle> &particles, const video::Camera &camera) {
	_keys.clear();
	_emissive = false;
	_soft = false;
	_needsDepth = false;
	const size_t size = math::min(particles.size(), MaxParticleBatchSize);
	constexpr size_t RadixThreshold = 256;
	_keys.reserve(size >= RadixThreshold ? 2 * size : size);
	for (size_t index = 0; index < particles.size(); ++index) {
		if (_keys.size() == MaxParticleBatchSize) {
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
		_emissive |= p.emission > 0.0f;
		_soft |= p.softness > 0.0f;
		_needsDepth |= p.softness <= 0.0f || (p.shape == Shape::Voxel && p.blend == Blend::Opaque);
		uint32_t order = UINT32_MAX;
		if (p.blend != Blend::Additive) {
			// Descending IEEE 754 depth, with both signed zeros sharing a key.
			uint32_t bits = 0;
			static_assert(sizeof(bits) == sizeof(depth));
			core_memcpy(&bits, &depth, sizeof(bits));
			order = depth == 0.0f ? 0x7fffffffu : (bits >> 31u ? bits : bits ^ 0x7fffffffu);
		}
		_keys.push_back({&p, order});
	}
	if (_keys.size() < RadixThreshold) {
		core::sort(_keys.begin(), _keys.end(), [](const SortKey &a, const SortKey &b) {
			return a.order == b.order ? a.particle < b.particle : a.order < b.order;
		});
	} else {
		// Four stable passes preserve input order for equal depths and additive particles.
		SortKey *src = _keys.data();
		SortKey *dst = src + _keys.size();
		for (uint32_t shift = 0; shift < 32; shift += 8) {
			uint32_t offsets[256] = {};
			for (size_t i = 0; i < _keys.size(); ++i) {
				++offsets[(src[i].order >> shift) & 255u];
			}
			uint32_t base = 0;
			for (uint32_t &offset : offsets) {
				const uint32_t count = offset;
				offset = base;
				base += count;
			}
			for (size_t i = 0; i < _keys.size(); ++i) {
				dst[offsets[(src[i].order >> shift) & 255u]++] = src[i];
			}
			core::exchange(src, dst);
		}
	}
}

void prepare(const core::DynamicArray<Particle> &particles, const video::Camera &camera,
			 core::DynamicArray<Particle> &batch) {
	ParticleBatch sorted;
	sorted.prepare(particles, camera);
	batch.clear();
	batch.reserve(sorted.size());
	for (size_t i = 0; i < sorted.size(); ++i) {
		batch.push_back(sorted[i]);
	}
}

} // namespace particle
