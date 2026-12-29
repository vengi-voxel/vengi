/**
 * @file
 * Particle simulation data intentionally has no graphics dependency.
 */

#include "Particle.h"
#include "math/Constants.h"

namespace particle {

bool Particle::isValid() const {
	if (size <= 0 || blend >= Blend::Max || shape >= Shape::Max) {
		return false;
	}
	if (shape == Shape::Sprite && (!sprite || !sprite->isLoaded() || sprite->width() <= 0 || sprite->height() <= 0)) {
		return false;
	}
	const auto finite = [](float v) { return v >= -math::MaxFloat && v <= math::MaxFloat; };
	return finite(size) && finite(rotation) && finite(aspect) && aspect > 0 && finite(age) && finite(seed) &&
		   finite(softness) && finite(emission) && finite(position.x) && finite(position.y) && finite(position.z) &&
		   finite(velocity.x) && finite(velocity.y) && finite(velocity.z) && finite(color.x) && finite(color.y) &&
		   finite(color.z) && finite(color.w) && color.a > 0;
}

} // namespace particle
