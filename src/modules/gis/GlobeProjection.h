/**
 * @file
 */

#pragma once

#include "math/Vec2f.h"
#include "math/Vec3f.h"

namespace gis {

class GlobeProjection {
private:
	const float _longitude;
	const float _sinLatitude;
	const float _cosLatitude;

public:
	static float wrapLongitude(float longitude) {
		return math::mod(longitude + 180.0f, 360.0f) - 180.0f;
	}

	static float clampViewLatitude(float latitude) {
		constexpr float limit = 89.9f;
		return math::clamp(latitude, -limit, limit);
	}

	static math::Vec2f equirectangularUV(const math::Vec2f &coordinates) {
		return {(coordinates.y + 180.0f) / 360.0f, (90.0f - coordinates.x) / 180.0f};
	}

	GlobeProjection(float latitude, float longitude)
		: _longitude(longitude), _sinLatitude(math::sin(math::radians(latitude))),
		  _cosLatitude(math::cos(math::radians(latitude))) {
	}

	// Disk coordinates are east and north. The result is latitude and longitude in degrees.
	math::Vec2f unproject(float x, float y) const {
		const float depth = math::sqrt(math::max(0.0f, 1.0f - x * x - y * y));
		const float lat = math::asin(math::clamp(y * _cosLatitude + depth * _sinLatitude, -1.0f, 1.0f));
		const float lon = _longitude + math::degrees(math::atan(x, depth * _cosLatitude - y * _sinLatitude));
		return {math::degrees(lat), wrapLongitude(lon)};
	}

	// Positive depth denotes the visible hemisphere.
	math::Vec3f project(float latitude, float longitude) const {
		const float lat = math::radians(latitude);
		const float delta = math::radians(longitude - _longitude);
		const float north = math::sin(lat);
		const float forward = math::cos(lat) * math::cos(delta);
		return {math::cos(lat) * math::sin(delta), north * _cosLatitude - forward * _sinLatitude,
			north * _sinLatitude + forward * _cosLatitude};
	}
};

} // namespace gis
