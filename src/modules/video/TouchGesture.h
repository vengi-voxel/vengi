/**
 * @file
 */

#pragma once

#include "math/Vec2f.h"

namespace video {

struct TouchGesture {
	math::Vec2f pan{0.0f};
	float pinch = 1.0f;
	float rotation = 0.0f;

	void move(const math::Vec2f &previous, const math::Vec2f &position, const math::Vec2f &other, float minSpan) {
		pan += (position - previous) * 0.5f;
		const math::Vec2f a = previous - other;
		const math::Vec2f b = position - other;
		const float before = math::length(a);
		const float after = math::length(b);
		if (before > minSpan && after > minSpan) {
			pinch *= after / before;
			rotation += math::atan(a.x * b.y - a.y * b.x, math::dot(a, b));
		}
	}
};

} // namespace video
