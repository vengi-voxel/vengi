/**
 * @file
 */

#pragma once

#include "core/collection/DynamicArray.h"
#include "core/collection/DynamicStringMap.h"

namespace gis {

struct GeomPoint {
	double lat = 0.0;
	double lon = 0.0;
	double elevation = 0.0;
};

using Ring = core::DynamicArray<GeomPoint>;
using Rings = core::DynamicArray<Ring>;

struct OSMElement {
	int64_t id = 0;
	core::String type;
	core::String name;
	Ring geometry;
	Rings holes;
	core::DynamicStringMap<core::String> properties;
};

uint64_t endpointKey(const GeomPoint &point);
bool containsPoint(const Ring &ring, const GeomPoint &point);
bool parseOverpassJson(const core::String &json, core::DynamicArray<OSMElement> &elements);

} // namespace gis
