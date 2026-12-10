/**
 * @file
 */

#include "OSMParser.h"
#include "core/Log.h"
#include "core/collection/DynamicMultiMap.h"
#include "json/JSON.h"
#include "math/Scalar.h"

namespace gis {

static int64_t osmId(const json::Json &value, const char *key) {
	const double id = value.doubleVal(key, 0.0);
	// JSON numbers are stored as doubles. Restrict IDs to the exact integer range.
	if (!(id >= -9007199254740991.0 && id <= 9007199254740991.0) || id != math::floor(id)) {
		return 0;
	}
	return (int64_t)id;
}

static bool readPoint(const json::Json &value, GeomPoint &point) {
	point.lat = value.doubleVal("lat", 91.0);
	point.lon = value.doubleVal("lon", 181.0);
	return point.lat >= -90.0 && point.lat <= 90.0 && point.lon >= -180.0 && point.lon <= 180.0;
}

static bool readGeometry(const json::Json &value, Ring &points) {
	if (!value.isArray()) {
		return false;
	}
	for (const auto &coordinate : value) {
		GeomPoint point;
		if (!readPoint(coordinate, point)) {
			return false;
		}
		if (points.empty() || point.lat != points.back().lat || point.lon != points.back().lon) {
			points.push_back(point);
		}
	}
	return points.size() >= 2;
}

uint64_t endpointKey(const GeomPoint &point) {
	// Standard OSM node coordinates have seven decimal places.
	const uint32_t lat = (uint32_t)math::round((point.lat + 90.0) * 1.0e7);
	const uint32_t lon = (uint32_t)math::round((point.lon + 180.0) * 1.0e7);
	return ((uint64_t)lat << 32u) | lon;
}

static double ringArea(const Ring &ring);

static void joinRings(Rings &pieces, Rings &rings) {
	core::DynamicMultiMap<uint64_t, size_t, 251> endpoints;
	for (size_t i = 0; i < pieces.size(); ++i) {
		const uint64_t first = endpointKey(pieces[i].front());
		const uint64_t last = endpointKey(pieces[i].back());
		if (first != last) {
			endpoints.insert(first, i);
			endpoints.insert(last, i);
		}
	}
	for (Ring &piece : pieces) {
		if (piece.empty()) {
			continue;
		}
		Ring ring = core::move(piece);
		const uint64_t start = endpointKey(ring.front());
		uint64_t end = endpointKey(ring.back());
		while (end != start) {
			const auto candidates = endpoints.equal_range(end);
			auto next = candidates.first;
			while (next != candidates.second && pieces[next->value].empty()) {
				++next;
			}
			if (next == candidates.second) {
				break;
			}
			const Ring part = core::move(pieces[next->value]);
			const bool forward = endpointKey(part.front()) == end;
			for (size_t i = 1; i < part.size(); ++i) {
				ring.push_back(part[forward ? i : part.size() - 1 - i]);
			}
			end = endpointKey(ring.back());
		}
		if (end == start && ring.size() >= 4) {
			ring.back() = ring.front();
			if (ringArea(ring) != 0.0) {
				rings.emplace_back(core::move(ring));
			}
		}
	}
}

static double ringArea(const Ring &ring) {
	const GeomPoint &origin = ring.front();
	double area = 0.0;
	for (size_t i = 1; i < ring.size(); ++i) {
		const GeomPoint &a = ring[i - 1];
		const GeomPoint &b = ring[i];
		area += (a.lon - origin.lon) * (b.lat - origin.lat) - (b.lon - origin.lon) * (a.lat - origin.lat);
	}
	return area * 0.5;
}

bool containsPoint(const Ring &ring, const GeomPoint &point) {
	bool inside = false;
	for (size_t i = 1; i < ring.size(); ++i) {
		const GeomPoint &a = ring[i - 1];
		const GeomPoint &b = ring[i];
		if ((a.lat > point.lat) != (b.lat > point.lat) &&
			point.lon < a.lon + (b.lon - a.lon) * (point.lat - a.lat) / (b.lat - a.lat)) {
			inside = !inside;
		}
	}
	return inside;
}

static void readMultipolygon(const json::Json &members, const OSMElement &feature,
								core::DynamicArray<OSMElement> &elements) {
	Rings outerPieces, innerPieces;
	for (const auto &member : members) {
		if (member.strVal("type", "") != "way") {
			continue;
		}
		const core::String role = member.strVal("role", "");
		if (role != "outer" && role != "inner" && !role.empty()) {
			continue;
		}
		Ring piece;
		if (readGeometry(member.get("geometry"), piece)) {
			Rings &pieces = role == "inner" ? innerPieces : outerPieces;
			pieces.emplace_back(core::move(piece));
		}
	}
	Rings outer, inner;
	joinRings(outerPieces, outer);
	joinRings(innerPieces, inner);
	const size_t firstPolygon = elements.size();
	for (Ring &ring : outer) {
		elements.push_back(feature);
		elements.back().geometry = core::move(ring);
	}
	for (Ring &hole : inner) {
		size_t owner = elements.size();
		double smallestArea = math::MaxDouble;
		for (size_t i = firstPolygon; i < elements.size(); ++i) {
			const Ring &shell = elements[i].geometry;
			const double area = math::abs(ringArea(shell));
			if (area < smallestArea && containsPoint(shell, hole.front())) {
				smallestArea = area;
				owner = i;
			}
		}
		if (owner < elements.size()) {
			elements[owner].holes.emplace_back(core::move(hole));
		}
	}
}

bool parseOverpassJson(const core::String &json, core::DynamicArray<OSMElement> &elements) {
	json::Json doc = json::Json::parse(json.c_str());
	if (!doc.isValid()) {
		Log::error("OSM: Failed to parse JSON");
		return false;
	}
	if (!doc.contains("elements")) {
		Log::error("OSM: No 'elements' array in JSON response");
		return false;
	}

	const auto &jsonElements = doc.get("elements");
	if (!jsonElements.isArray()) {
		Log::error("OSM: 'elements' is not an array");
		return false;
	}

	for (const auto &je : jsonElements) {
		const core::String type = je.strVal("type", "");
		const auto tags = je.get("tags");
		const auto members = je.get("members");
		const core::String relationType = tags.strVal("type", "");
		const bool multipolygon = type == "relation" && members.isArray() &&
								  (relationType == "multipolygon" || relationType == "boundary");

		OSMElement elem;
		elem.id = osmId(je, "id");
		elem.type = type;

		if (type == "node") {
			GeomPoint pt;
			if (!readPoint(je, pt)) {
				continue;
			}
			elem.geometry.push_back(pt);
		} else if (type == "way" || type == "relation") {
			if (!multipolygon && !readGeometry(je.get("geometry"), elem.geometry)) {
				continue;
			}
		} else {
			continue;
		}

		if (tags.isObject()) {
			for (auto it = tags.begin(); it != tags.end(); ++it) {
				elem.properties.put(it.key().c_str(), (*it).str().c_str());
			}
			elem.properties.get("name", elem.name);
		}

		if (multipolygon) {
			const size_t before = elements.size();
			readMultipolygon(members, elem, elements);
			if (elements.size() != before || !readGeometry(je.get("geometry"), elem.geometry)) {
				continue;
			}
		}
		elements.emplace_back(core::move(elem));
	}

	Log::info("OSM: Parsed %d features from JSON", (int)elements.size());
	return true;
}

} // namespace gis
