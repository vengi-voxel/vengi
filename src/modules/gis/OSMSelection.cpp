/**
 * @file
 */

#include "OSMSelection.h"
#include "math/Scalar.h"

namespace gis {

bool OSMSelection::valid() const {
	return lat > -90.0 && lat < 90.0 && lon >= -180.0 && lon <= 180.0 &&
		   radiusKm > 0.0 && radiusKm <= 20000.0;
}

double clampOSMLatitude(double latitude) {
	constexpr double limit = 89.999999;
	return math::clamp(latitude, -limit, limit);
}

math::Vec2d projectToLocalMeters(double lat, double lon, double centerLat, double centerLon) {
	constexpr double earthRadius = 6371000.0;
	const double x = earthRadius * math::radians(lon - centerLon) * math::cos(math::radians(centerLat));
	const double north = earthRadius * math::radians(lat - centerLat);
	return {x, north};
}

} // namespace gis
