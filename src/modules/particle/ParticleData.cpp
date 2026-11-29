/**
 * @file
 * Particle simulation data intentionally has no graphics dependency.
 */

#include "Particle.h"

namespace particle {

bool Particle::isValid() const {
	if (size <= 0 || blend >= Blend::Max || shape >= Shape::Max) {
		return false;
	}
	if (shape == Shape::Sprite && (!sprite || !sprite->isLoaded() || sprite->width() <= 0 || sprite->height() <= 0)) {
		return false;
	}
	if (!math::isfinite(size) || !math::isfinite(rotation) || !math::isfinite(aspect) || aspect <= 0 ||
		!math::isfinite(age) || !math::isfinite(seed) || !math::isfinite(softness) ||
		!math::isfinite(emission)) {
		return false;
	}
	return math::all(math::isfinite(position)) && math::all(math::isfinite(velocity)) &&
		   math::all(math::isfinite(color)) && color.a > 0;
}

} // namespace particle
