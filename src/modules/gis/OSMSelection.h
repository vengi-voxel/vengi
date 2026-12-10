/**
 * @file
 */

#pragma once

#include "math/Vec2d.h"

namespace gis {

struct OSMSelection {
	static constexpr double DefaultRadiusKm = 0.05;
	double lat = 0.0;
	double lon = 0.0;
	double radiusKm = DefaultRadiusKm;

	bool valid() const;
};

double clampOSMLatitude(double latitude);
math::Vec2d projectToLocalMeters(double lat, double lon, double centerLat, double centerLon);

} // namespace gis
