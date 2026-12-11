/**
 * @file
 */

#include "OSMFormat.h"
#include "color/ColorUtil.h"
#include "core/Common.h"
#include "core/ConfigVar.h"
#include "core/Log.h"
#include "core/ScopedPtr.h"
#include "core/String.h"
#include "core/StringUtil.h"
#include "core/Var.h"
#include "core/collection/DynamicMap.h"
#include "io/Archive.h"
#include "io/Stream.h"
#include "math/Mat4f.h"
#include "palette/Palette.h"
#include "scenegraph/SceneGraph.h"
#include "scenegraph/SceneGraphNode.h"
#include "voxel/RawVolume.h"
#include "voxelutil/VolumeMerger.h"
#include "voxelutil/VolumeVisitor.h"
#include "voxelformat/external/earcut.hpp"
#include "voxelformat/private/mesh/Mesh.h"
#include "voxelformat/private/mesh/Polygon.h"
#include "math/Vec3f.h"
#include "math/Vec2f.h"
#include "math/Scalar.h"
#include <SDL3/SDL_stdinc.h>
#include <climits>

namespace mapbox::util {

template<size_t I>
struct nth<I, math::Vec2f> {
	static float get(const math::Vec2f &point) {
		static_assert(I < 2, "A ring coordinate has two components");
		return point[I];
	}
};

} // namespace mapbox::util

namespace voxelformat {

namespace {

constexpr float WaterSurface = -1.0f;
constexpr float DefaultMetersPerVoxel = 0.1f;

} // namespace

static float osmLength(const core::String &tag, float fallback = 0.0f) {
	char *end = nullptr;
	const double value = SDL_strtod(tag.c_str(), &end);
	if (end == tag.c_str() || !(value >= 0.0 && value <= math::MaxFloat)) {
		return fallback;
	}
	const core::String unit = core::String(end).trim();
	if (unit.empty() || unit == "m") {
		return (float)value;
	}
	if (unit == "ft" || unit == "'") {
		return (float)(value * 0.3048);
	}
	if (unit[0] == '\'') {
		const char *start = unit.c_str() + 1;
		const double inches = SDL_strtod(start, &end);
		if (end != start && inches >= 0.0 && inches < 12.0 && core::String(end).trim() == "\"") {
			return (float)(value * 0.3048 + inches * 0.0254);
		}
	}
	return fallback;
}

color::RGBA OSMFormat::featureTypeColor(FeatureType type) {
	switch (type) {
	case FeatureType::Building:
		core_assert_msg(false, "Use featureSubtypeColor for buildings to allow custom colors");
		return color::RGBA(180, 120, 100, 255);
	case FeatureType::Highway:
		return color::RGBA(100, 100, 100, 255);
	case FeatureType::Natural:
		return color::RGBA(80, 160, 80, 255);
	case FeatureType::Water:
		return color::RGBA(70, 130, 200, 255);
	case FeatureType::LandUse:
		return color::RGBA(160, 190, 120, 255);
	case FeatureType::Railway:
		return color::RGBA(110, 110, 110, 255);
	case FeatureType::Leisure:
		return color::RGBA(140, 200, 100, 255);
	case FeatureType::Amenity:
		return color::RGBA(180, 150, 180, 255);
	case FeatureType::Aeroway:
		return color::RGBA(160, 160, 170, 255);
	case FeatureType::Aerialway:
		return color::RGBA(80, 80, 80, 255);
	case FeatureType::Boundary:
		return color::RGBA(200, 100, 150, 255);
	case FeatureType::Unknown:
	default:
		return color::RGBA(200, 200, 200, 255);
	}
}

color::RGBA OSMFormat::featureSubtypeColor(const OSMElement &elem) {
	switch (elem.featureType) {
	case FeatureType::Highway: {
		core::String surface;
		elem.properties.get("surface", surface);
		if (surface == "dirt" || surface == "earth" || surface == "ground" || surface == "unpaved")
			return color::RGBA(148, 116, 87, 255);
		if (surface == "gravel" || surface == "fine_gravel" || surface == "compacted")
			return color::RGBA(158, 150, 131, 255);
		if (surface == "paving_stones" || surface == "sett" || surface == "cobblestone")
			return color::RGBA(151, 145, 137, 255);
		if (surface == "concrete")
			return color::RGBA(175, 173, 166, 255);
		return featureTypeColor(elem.featureType);
	}
	case FeatureType::Natural:
		if (elem.isForest())
			return color::RGBA(34, 139, 34, 255);
		if (elem.naturalType == "scrub")
			return color::RGBA(107, 142, 35, 255);
		if (elem.naturalType == "water")
			return color::RGBA(70, 130, 200, 255);
		if (elem.naturalType == "glacier")
			return color::RGBA(200, 230, 255, 255);
		if (elem.naturalType == "wetland")
			return color::RGBA(70, 170, 150, 255);
		if (elem.naturalType == "heath")
			return color::RGBA(170, 160, 80, 255);
		if (elem.naturalType == "grassland")
			return color::RGBA(140, 200, 100, 255);
		if (elem.naturalType == "bare_rock")
			return color::RGBA(160, 160, 160, 255);
		if (elem.naturalType == "sand" || elem.naturalType == "beach")
			return color::RGBA(210, 190, 140, 255);
		if (elem.naturalType == "reef")
			return color::RGBA(100, 180, 220, 255);
		if (elem.isTree())
			return color::RGBA(34, 139, 34, 255);
		if (elem.naturalType == "peak")
			return color::RGBA(139, 90, 43, 255);
		return featureTypeColor(elem.featureType);
	case FeatureType::LandUse:
		if (elem.landuseType == "residential")
			return color::RGBA(220, 200, 170, 255);
		if (elem.landuseType == "commercial" || elem.landuseType == "retail")
			return color::RGBA(230, 180, 180, 255);
		if (elem.landuseType == "industrial")
			return color::RGBA(200, 190, 210, 255);
		if (elem.landuseType == "farmland" || elem.landuseType == "farmyard")
			return color::RGBA(230, 220, 155, 255);
		if (elem.landuseType == "forest")
			return color::RGBA(34, 139, 34, 255);
		if (elem.isGrass())
			return color::RGBA(140, 200, 100, 255);
		if (elem.landuseType == "cemetery")
			return color::RGBA(100, 130, 100, 255);
		if (elem.landuseType == "military")
			return color::RGBA(200, 150, 150, 255);
		if (elem.landuseType == "orchard" || elem.landuseType == "vineyard")
			return color::RGBA(170, 200, 100, 255);
		if (elem.landuseType == "allotments")
			return color::RGBA(190, 200, 140, 255);
		if (elem.landuseType == "brownfield" || elem.landuseType == "greenfield")
			return color::RGBA(180, 160, 120, 255);
		if (elem.landuseType == "recreation_ground")
			return color::RGBA(140, 200, 140, 255);
		if (elem.landuseType == "flowerbed")
			return color::RGBA(200, 160, 180, 255);
		if (elem.landuseType == "construction")
			return color::RGBA(170, 160, 130, 255);
		return featureTypeColor(elem.featureType);
	case FeatureType::Railway:
		return color::RGBA(103, 99, 91, 255);
	case FeatureType::Leisure:
		if (elem.leisureType == "park" || elem.leisureType == "garden")
			return color::RGBA(140, 200, 100, 255);
		if (elem.leisureType == "golf_course")
			return color::RGBA(120, 200, 120, 255);
		if (elem.leisureType == "pitch" || elem.leisureType == "sports_centre")
			return color::RGBA(100, 180, 120, 255);
		if (elem.leisureType == "nature_reserve")
			return color::RGBA(50, 140, 50, 255);
		if (elem.leisureType == "playground")
			return color::RGBA(180, 200, 120, 255);
		if (elem.leisureType == "swimming_pool")
			return color::RGBA(100, 160, 220, 255);
		return featureTypeColor(elem.featureType);
	case FeatureType::Amenity:
		if (elem.amenityType == "school" || elem.amenityType == "university" || elem.amenityType == "college")
			return color::RGBA(200, 180, 140, 255);
		if (elem.amenityType == "hospital")
			return color::RGBA(220, 160, 160, 255);
		if (elem.amenityType == "place_of_worship")
			return color::RGBA(180, 170, 200, 255);
		return featureTypeColor(elem.featureType);
	case FeatureType::Aeroway:
		if (elem.aerowayType == "runway")
			return color::RGBA(140, 140, 150, 255);
		if (elem.aerowayType == "taxiway")
			return color::RGBA(160, 160, 170, 255);
		if (elem.aerowayType == "apron")
			return color::RGBA(180, 180, 185, 255);
		return featureTypeColor(elem.featureType);
	default:
		return featureTypeColor(elem.featureType);
	}
}

math::Vec3f OSMFormat::latLonToLocal(double lat, double lon, double elevation, const CoordSystem &cs) const {
	const math::Vec2d local = gis::projectToLocalMeters(lat, lon, cs.centerLat, cs.centerLon);
	return {(float)(local.x / cs.metersPerVoxel), (float)(elevation / cs.metersPerVoxel),
			(float)(local.y / cs.metersPerVoxel)};
}

float OSMFormat::estimateBuildingHeight(const OSMElement &elem) {
	// height = total height from ground to top of roof (including roof)
	if (elem.height > 0.0f) {
		return elem.height;
	}
	// Estimate from levels: building:levels + roof:levels, each floor ~3m
	if (elem.levels > 0) {
		const float facadeLevels = (float)elem.levels;
		const float roofLevels = (float)elem.roofLevels;
		return (facadeLevels + roofLevels) * 3.0f;
	}
	// Fallback by building type
	if (elem.buildingType == "house" || elem.buildingType == "residential" || elem.buildingType == "detached") {
		return 6.0f;
	}
	if (elem.buildingType == "commercial" || elem.buildingType == "retail" || elem.buildingType == "office") {
		return 12.0f;
	}
	if (elem.buildingType == "industrial" || elem.buildingType == "warehouse") {
		return 8.0f;
	}
	if (elem.buildingType == "church" || elem.buildingType == "cathedral") {
		return 20.0f;
	}
	if (elem.buildingType == "apartments") {
		return 15.0f;
	}
	return 9.0f; // Default: 3 stories
}

float OSMFormat::estimateMinHeight(const OSMElement &elem) {
	// min_height takes precedence
	if (elem.minHeight > 0.0f) {
		return elem.minHeight;
	}
	// building:min_level: convert to height, each level ~3m
	if (elem.minLevel > 0) {
		return (float)elem.minLevel * 3.0f;
	}
	return 0.0f;
}

float OSMFormat::estimateRoofHeight(const OSMElement &elem, float totalHeight, float shortExtent) {
	// roof:height is explicit
	if (elem.roofHeight >= 0.0f) {
		return elem.roofHeight;
	}
	// roof:angle: compute roof height from angle and half the short extent
	// tan(angle) = roofHeight / (shortExtent / 2)
	if (elem.roofAngle > 0.0f && elem.roofAngle < 90.0f) {
		const float angleRad = elem.roofAngle * math::pi / 180.0f;
		return math::tan(angleRad) * (shortExtent * 0.5f);
	}
	// roof:levels: each roof level ~3m
	if (elem.roofLevels > 0) {
		return (float)elem.roofLevels * 3.0f;
	}
	// For non-flat roof shapes, default to a reasonable proportion
	const core::String &shape = elem.roofShape;
	if (shape.empty() || shape == "flat") {
		return 0.0f;
	}
	// Default: roof is ~1/3 of total height, but at least 2m
	const float defaultRoof = math::max(totalHeight * 0.33f, 2.0f);
	return math::min(defaultRoof, totalHeight * 0.5f);
}

float OSMFormat::estimateRoadHalfWidth(const core::String &highwayType) {
	if (highwayType == "motorway" || highwayType == "trunk") {
		return 6.0f;
	}
	if (highwayType == "primary" || highwayType == "secondary") {
		return 4.0f;
	}
	if (highwayType == "tertiary" || highwayType == "residential" || highwayType == "unclassified") {
		return 3.0f;
	}
	if (highwayType == "service" || highwayType == "living_street") {
		return 2.0f;
	}
	if (highwayType == "footway" || highwayType == "path" || highwayType == "cycleway" || highwayType == "steps") {
		return 1.0f;
	}
	if (highwayType == "pedestrian") {
		return 3.0f;
	}
	return 2.5f;
}

float OSMFormat::estimateLinearHalfWidth(const OSMElement &elem) {
	core::String tag;
	if (elem.featureType == FeatureType::Highway) {
		if (elem.properties.get("width:carriageway", tag)) {
			const float width = osmLength(tag);
			if (width > 0.0f) {
				return width * 0.5f;
			}
		}
	}
	if (elem.properties.get("width", tag)) {
		const float width = osmLength(tag);
		if (width > 0.0f) {
			return width * 0.5f;
		}
	}
	if (elem.featureType == FeatureType::Highway) {
		if (elem.properties.get("lanes", tag) && core::string::isNumber(tag)) {
			const double lanes = core::string::toDouble(tag);
			if (lanes >= 1.0 && lanes <= 32.0 && lanes == math::floor(lanes)) {
				const bool fastRoad = elem.highwayType == "motorway" || elem.highwayType == "trunk";
				return (float)lanes * (fastRoad ? 1.75f : 1.625f);
			}
		}
		return estimateRoadHalfWidth(elem.highwayType);
	}
	if (elem.featureType == FeatureType::Water) {
		if (elem.waterwayType == "river")
			return 5.0f;
		if (elem.waterwayType == "canal")
			return 3.0f;
		return 0.75f;
	}
	if (elem.featureType == FeatureType::Railway) {
		if (elem.railwayType == "rail")
			return 2.0f;
		if (elem.railwayType == "subway")
			return 2.0f;
		if (elem.railwayType == "light_rail")
			return 1.5f;
		if (elem.railwayType == "tram")
			return 1.5f;
		if (elem.railwayType == "narrow_gauge")
			return 1.0f;
		return 1.5f;
	}
	if (elem.featureType == FeatureType::Aeroway) {
		if (elem.aerowayType == "runway")
			return 22.5f;
		if (elem.aerowayType == "taxiway")
			return 11.0f;
		return 5.0f;
	}
	if (elem.featureType == FeatureType::Aerialway) {
		return 0.5f;
	}
	if (elem.featureType == FeatureType::Natural) {
		if (elem.naturalType == "tree_row")
			return 2.0f;
		return 1.5f;
	}
	return 2.5f;
}

void OSMFormat::OSMElement::applyProperties(scenegraph::SceneGraphNode &node) const {
	for (const auto &tag : properties) {
		node.setProperty(tag->first.c_str(), tag->second.c_str());
	}
	node.setProperty("osm:id", core::string::toString(id));
	node.setProperty("osm:type", type);
}

bool OSMFormat::pointNode(scenegraph::SceneGraph &sceneGraph, const OSMElement &elem, const CoordSystem &cs) const {
	if (elem.geometry.empty()) {
		return false;
	}

	const GeomPoint &gp = elem.geometry[0];
	const math::Vec3f pos = latLonToLocal(gp.lat, gp.lon, gp.elevation, cs);
	const color::RGBA color = elem.featureType == FeatureType::Building ?
								  color::RGBA(180, 160, 140, 255) : featureSubtypeColor(elem);

	scenegraph::SceneGraphNode groundNode(scenegraph::SceneGraphNodeType::Point);
	groundNode.setName(elem.name);
	groundNode.setTranslation(pos);
	groundNode.setColor(color);
	elem.applyProperties(groundNode);
	return sceneGraph.emplace(core::move(groundNode), sceneGraph.root().id()) != InvalidNodeId;
}

bool OSMFormat::trafficSign(scenegraph::SceneGraph &graph, const OSMElement &elem, const CoordSystem &cs,
							int parent) const {
	core::String tag, direction;
	elem.properties.get("traffic_sign", tag);
	elem.properties.get("direction", direction);
	const bool stop = tag == "stop" || tag == "DE:206";
	const bool yield = tag == "give_way" || tag == "DE:205";
	if ((!stop && !yield) || cs.metersPerVoxel > 0.25 || cs.metersPerVoxel < 0.01) {
		return false;
	}
	const GeomPoint &point = elem.geometry.front();
	const math::Vec3i base(math::round(latLonToLocal(point.lat, point.lon, point.elevation, cs)));
	const int radius = (int)math::round(0.35 / cs.metersPerVoxel);
	const int mount = (int)math::round(2.0 / cs.metersPerVoxel);
	const double bearing = core::string::isNumber(direction) ? core::string::toDouble(direction) : 0.0;
	const bool alongZ = math::abs(math::sin(math::radians(bearing))) > math::abs(math::cos(math::radians(bearing)));
	const math::Vec3i side = alongZ ? math::Vec3i(0, 0, 1) : math::Vec3i(1, 0, 0);
	const math::Vec3i up(0, 1, 0);
	const voxel::Region region(base - side * radius + up, base + side * radius + up * (mount + 2 * radius));
	core::ScopedPtr<voxel::RawVolume> volume(new voxel::RawVolume(region));
	if (!volume->valid()) {
		return false;
	}
	palette::Palette palette;
	palette.setColor(0, color::RGBA(115, 115, 115, 255));
	palette.setColor(1, color::RGBA(190, 25, 30, 255));
	palette.setColor(2, color::RGBA(245, 245, 238, 255));
	const auto set = [&](const math::Vec3i &pos, uint8_t color) {
		if (cs.radius == 0.0f || math::length2(math::Vec2f((float)pos.x, (float)pos.z)) <= cs.radius * cs.radius) {
			volume->setVoxel(pos, voxel::createVoxel(palette, color));
		}
	};
	for (int y = 1; y < mount + radius; ++y) {
		set(base + up * y, 0);
	}
	for (int y = 0; y <= 2 * radius; ++y) {
		const int span = stop ? math::min(radius, 2 * radius - math::abs(y - radius) - (radius + 1) / 2) : y / 2;
		for (int x = -span; x <= span; ++x) {
			const bool white = yield && y < 2 * radius && math::abs(x) < span;
			set(base + side * x + up * (mount + y), white ? 2 : 1);
		}
	}
	scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
	node.setName(elem.name);
	node.setVolume(volume.release());
	node.setPalette(palette);
	elem.applyProperties(node);
	return graph.emplace(core::move(node), parent) != InvalidNodeId;
}

bool OSMFormat::treeToVoxels(scenegraph::SceneGraph &sceneGraph, const OSMElement &elem, const CoordSystem &cs,
							 int parentGroupId, const core::IProgress &progress) const {
	if (elem.geometry.empty()) {
		return false;
	}

	const GeomPoint &gp = elem.geometry[0];
	const math::Vec3f pos = latLonToLocal(gp.lat, gp.lon, gp.elevation, cs);
	const int wx = (int)math::round(pos.x);
	const int wy = (int)math::round(pos.y) + 1; // start above ground plane
	const int wz = (int)math::round(pos.z);

	const double voxelsPerMeter = 1.0 / cs.metersPerVoxel;
	if (voxelsPerMeter > INT_MAX / 8) {
		return false;
	}
	const int unit = (int)math::max(1.0, math::round(voxelsPerMeter));
	const int x0 = wx - unit / 2, z0 = wz - unit / 2;
	const voxel::Region region(x0 - unit, wy, z0 - unit, x0 + 2 * unit - 1, wy + 7 * unit - 1, z0 + 2 * unit - 1);
	if (!checkValidRegion(region)) {
		return false;
	}
	core::ScopedPtr<voxel::RawVolume> volume(new voxel::RawVolume(region));
	if (!volume->valid()) {
		return false;
	}

	palette::Palette palette;
	const color::RGBA trunkColor(139, 90, 43, 255);
	const color::RGBA leafColor(34, 139, 34, 255);
	palette.setColor(0, trunkColor);
	palette.setColor(1, leafColor);
	const voxel::Voxel trunkVoxel = voxel::createVoxel(palette, 0);
	const voxel::Voxel leafVoxel = voxel::createVoxel(palette, 1);
	for (int z = region.getLowerZ(); z <= region.getUpperZ(); ++z) {
		if (progress.cancelled()) {
			return false;
		}
		for (int x = region.getLowerX(); x <= region.getUpperX(); ++x) {
			if (cs.radius != 0.0f && math::length2(math::Vec2f((float)x, (float)z)) > cs.radius * cs.radius) {
				continue;
			}
			const bool centerX = x >= x0 && x < x0 + unit;
			const bool centerZ = z >= z0 && z < z0 + unit;
			const bool trunk = centerX && centerZ;
			const int top = trunk ? 7 : centerX || centerZ ? 6 : 5;
			for (int y = trunk ? 0 : 3 * unit; y < top * unit; ++y) {
				volume->setVoxel(x, wy + y, z, y < 3 * unit ? trunkVoxel : leafVoxel);
			}
		}
	}

	scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
	node.setName(elem.name);
	node.setVolume(volume.release());
	node.setPalette(palette);
	elem.applyProperties(node);
	return sceneGraph.emplace(core::move(node), parentGroupId) != InvalidNodeId;
}

bool OSMFormat::parseOverpassJson(const core::String &json, core::DynamicArray<OSMElement> &elements) const {
	core::DynamicArray<gis::OSMElement> source;
	if (!gis::parseOverpassJson(json, source)) {
		return false;
	}
	elements.reserve(source.size());
	for (gis::OSMElement &feature : source) {
		OSMElement elem;
		static_cast<gis::OSMElement &>(elem) = core::move(feature);
		const auto &tags = elem.properties;
		const auto tag = [&](const char *key) {
			core::String value;
			tags.get(key, value);
			return value;
		};
		// Height
		if (tags.hasKey("height")) {
			elem.height = osmLength(tag("height"));
		}
		if (tags.hasKey("min_height")) {
			elem.minHeight = osmLength(tag("min_height"));
		}
		if (tags.hasKey("building:levels")) {
			const core::String levelsStr = tag("building:levels");
			elem.levels = core::string::toInt(levelsStr);
		}
		if (tags.hasKey("building:min_level")) {
			const core::String mlStr = tag("building:min_level");
			elem.minLevel = core::string::toInt(mlStr);
		}
		if (tags.hasKey("roof:levels")) {
			const core::String rlStr = tag("roof:levels");
			elem.roofLevels = core::string::toInt(rlStr);
		}
		if (tags.hasKey("roof:height")) {
			elem.roofHeight = osmLength(tag("roof:height"), -1.0f);
		}
		if (tags.hasKey("roof:angle")) {
			const core::String raStr = tag("roof:angle").c_str();
			elem.roofAngle = (float)core::string::toFloat(raStr.c_str());
		}
		if (tags.hasKey("roof:shape")) {
			elem.roofShape = tag("roof:shape");
		}
		if (tags.hasKey("roof:orientation")) {
			elem.roofOrientation = tag("roof:orientation");
		}

		// Determine feature type
		if (tags.hasKey("building")) {
			elem.featureType = FeatureType::Building;
			elem.buildingType = tag("building");
		} else if (tags.hasKey("highway") || (elem.type == "node" && tags.hasKey("traffic_sign"))) {
			elem.featureType = FeatureType::Highway;
			elem.highwayType = tag("highway");
		} else if (tags.hasKey("railway")) {
			elem.featureType = FeatureType::Railway;
			elem.railwayType = tag("railway");
		} else if (tags.hasKey("aeroway")) {
			elem.featureType = FeatureType::Aeroway;
			elem.aerowayType = tag("aeroway");
		} else if (tags.hasKey("aerialway")) {
			elem.featureType = FeatureType::Aerialway;
			elem.aerialwayType = tag("aerialway");
		} else if (tags.hasKey("waterway") ||
				   (tags.hasKey("natural") && tag("natural") == "water") ||
				   tags.hasKey("water")) {
			elem.featureType = FeatureType::Water;
			elem.waterwayType = tag("waterway");
		} else if (tags.hasKey("natural") && tag("natural") != "peninsula") {
			elem.featureType = FeatureType::Natural;
			elem.naturalType = tag("natural");
		} else if (tags.hasKey("landuse")) {
			elem.featureType = FeatureType::LandUse;
			elem.landuseType = tag("landuse");
		} else if (tags.hasKey("leisure")) {
			elem.featureType = FeatureType::Leisure;
			elem.leisureType = tag("leisure");
		} else if (tags.hasKey("amenity")) {
			elem.featureType = FeatureType::Amenity;
			elem.amenityType = tag("amenity");
		} else if (tags.hasKey("boundary")) {
			elem.featureType = FeatureType::Boundary;
			elem.boundaryType = tag("boundary");
		} else if (tags.hasKey("building:part")) {
			elem.featureType = FeatureType::Building;
			elem.buildingType = tag("building:part");
		}

		// Skip underground structures
		if (tags.hasKey("location") && tag("location") == "underground") {
			continue;
		}
		const core::String tunnel = tag("tunnel");
		if (elem.featureType == FeatureType::Water && !tunnel.empty() && tunnel != "no") {
			continue;
		}
		if (tags.hasKey("layer")) {
			const core::String layerStr = tag("layer");
			const int layer = core::string::toInt(layerStr);
			if (layer < 0) {
				continue;
			}
		}

		if (elem.featureType == FeatureType::Unknown) {
			continue; // Skip elements we can't classify
		}

		if (elem.name.empty()) {
			elem.name = core::String::format("%s_%lld",
											 elem.featureType == FeatureType::Building	  ? "building"
											 : elem.featureType == FeatureType::Highway	  ? "road"
											 : elem.featureType == FeatureType::Natural	  ? "natural"
											 : elem.featureType == FeatureType::Water	  ? "water"
											 : elem.featureType == FeatureType::LandUse	  ? "landuse"
											 : elem.featureType == FeatureType::Railway	  ? "railway"
											 : elem.featureType == FeatureType::Leisure	  ? "leisure"
											 : elem.featureType == FeatureType::Amenity	  ? "amenity"
											 : elem.featureType == FeatureType::Aeroway	  ? "aeroway"
											 : elem.featureType == FeatureType::Aerialway ? "aerialway"
											 : elem.featureType == FeatureType::Boundary  ? "boundary"
																						  : "unknown",
											 (long long)elem.id);
		}

		elements.emplace_back(core::move(elem));
	}
	return true;
}

math::Vec3f OSMFormat::roofPt(const RoofParams &rp, float u, float v, float y) {
	return math::Vec3f(rp.ocX + rp.ridgeDir2.x * u + rp.perpDir2.x * v, y,
					 rp.ocZ + rp.ridgeDir2.y * u + rp.perpDir2.y * v);
}

math::Vec2f OSMFormat::toUV(const RoofParams &rp, float wx, float wz) {
	const float dx = wx - rp.ocX;
	const float dz = wz - rp.ocZ;
	return math::Vec2f(dx * rp.ridgeDir2.x + dz * rp.ridgeDir2.y, dx * rp.perpDir2.x + dz * rp.perpDir2.y);
}

void OSMFormat::edgeToRidgeRoof(const RoofParams &rp, const core::DynamicArray<math::Vec3f> &verts, size_t numVerts,
								color::RGBA roofColor, Mesh &mesh, float ridgeHalfU, float ridgeV) {
	mesh.reserveAdditionalTris(2 * numVerts);
	for (size_t i = 0; i < numVerts; ++i) {
		const size_t j = (i + 1) % numVerts;
		const math::Vec3f ev0(verts[i].x, verts[i].y + rp.archBaseY + rp.wallHeight, verts[i].z);
		const math::Vec3f ev1(verts[j].x, verts[j].y + rp.archBaseY + rp.wallHeight, verts[j].z);
		const math::Vec2f uv0 = toUV(rp, verts[i].x, verts[i].z);
		const math::Vec2f uv1 = toUV(rp, verts[j].x, verts[j].z);
		// Nearest point on the ridge line for each vertex
		const float cu0 = math::clamp(uv0.x, -ridgeHalfU, ridgeHalfU);
		const math::Vec3f rp0 = roofPt(rp, cu0, ridgeV, rp.pY);
		const float cu1 = math::clamp(uv1.x, -ridgeHalfU, ridgeHalfU);
		const math::Vec3f rp1 = roofPt(rp, cu1, ridgeV, rp.pY);
		if (math::distance(rp0, rp1) < 0.001f) {
			// Both vertices project to the same ridge point -> triangle (hip/gable end)
			Polygon p;
			p.addVertex(ev0, math::Vec2f(0.0f), roofColor);
			p.addVertex(ev1, math::Vec2f(0.0f), roofColor);
			p.addVertex(rp0, math::Vec2f(0.0f), roofColor);
			p.toTris(mesh);
		} else {
			// Quad from footprint edge to ridge segment (slope face)
			Polygon p;
			p.addVertex(ev0, math::Vec2f(0.0f), roofColor);
			p.addVertex(ev1, math::Vec2f(0.0f), roofColor);
			p.addVertex(rp1, math::Vec2f(0.0f), roofColor);
			p.addVertex(rp0, math::Vec2f(0.0f), roofColor);
			p.toTris(mesh);
		}
	}
}

template<typename HeightFn>
void OSMFormat::perVertexHeightRoof(const RoofParams &rp, const core::DynamicArray<math::Vec3f> &verts, size_t numVerts,
									color::RGBA roofColor, color::RGBA wallColor, Mesh &mesh, HeightFn heightFn) {
	// Roof surface polygon
	Polygon roofPoly;
	for (size_t i = 0; i < numVerts; ++i) {
		const math::Vec2f uv = toUV(rp, verts[i].x, verts[i].z);
		const float h = heightFn(uv.x, uv.y);
		const float roofY = verts[i].y + rp.archBaseY + rp.wallHeight + h;
		roofPoly.addVertex(math::Vec3f(verts[i].x, roofY, verts[i].z), math::Vec2f(0.0f), roofColor);
	}
	roofPoly.toTris(mesh);
	// Gable/end walls: fill vertical gaps between wall top and roof surface
	for (size_t i = 0; i < numVerts; ++i) {
		const size_t j = (i + 1) % numVerts;
		const math::Vec2f uv0 = toUV(rp, verts[i].x, verts[i].z);
		const math::Vec2f uv1 = toUV(rp, verts[j].x, verts[j].z);
		const float h0 = heightFn(uv0.x, uv0.y);
		const float h1 = heightFn(uv1.x, uv1.y);
		if (h0 < 0.01f && h1 < 0.01f) {
			continue;
		}
		const float eave0 = verts[i].y + rp.archBaseY + rp.wallHeight;
		const float eave1 = verts[j].y + rp.archBaseY + rp.wallHeight;
		Polygon gable;
		gable.addVertex(math::Vec3f(verts[i].x, eave0, verts[i].z), math::Vec2f(0.0f), wallColor);
		gable.addVertex(math::Vec3f(verts[i].x, eave0 + h0, verts[i].z), math::Vec2f(0.0f), wallColor);
		gable.addVertex(math::Vec3f(verts[j].x, eave1 + h1, verts[j].z), math::Vec2f(0.0f), wallColor);
		gable.addVertex(math::Vec3f(verts[j].x, eave1, verts[j].z), math::Vec2f(0.0f), wallColor);
		gable.toTris(mesh);
	}
}

bool OSMFormat::buildingToMesh(const OSMElement &elem, const CoordSystem &cs, Mesh &mesh) const {
	if (elem.geometry.size() < 3) {
		return false;
	}

	// Convert geometry to local coordinates
	core::DynamicArray<math::Vec3f> verts;
	verts.reserve(elem.geometry.size());
	for (const GeomPoint &gp : elem.geometry) {
		verts.push_back(latLonToLocal(gp.lat, gp.lon, gp.elevation, cs));
	}

	// Skip closing vertex if it duplicates the first
	size_t numVerts = verts.size();
	if (numVerts > 3 && math::distance(verts[0], verts[numVerts - 1]) < 0.001f) {
		--numVerts;
	}
	if (numVerts < 3) {
		return false;
	}

	// Compute footprint AABB
	float roofMinX = math::MaxFloat, roofMaxX = -math::MaxFloat;
	float roofMinZ = math::MaxFloat, roofMaxZ = -math::MaxFloat;
	float avgTerrainY = 0.0f;
	for (size_t i = 0; i < numVerts; ++i) {
		roofMinX = math::min(roofMinX, verts[i].x);
		roofMaxX = math::max(roofMaxX, verts[i].x);
		roofMinZ = math::min(roofMinZ, verts[i].z);
		roofMaxZ = math::max(roofMaxZ, verts[i].z);
		avgTerrainY += verts[i].y;
	}
	avgTerrainY /= (float)numVerts;
	const float xExtent = roofMaxX - roofMinX;
	const float zExtent = roofMaxZ - roofMinZ;

	// height calculation:
	// totalHeight = ground to top of roof
	// roofH = height of the roof portion
	// wallHeight = totalHeight - roofH (facade height)
	// minH = min_height or building:min_level * 3m (height below building structure)
	const float metersPerVoxel = (float)cs.metersPerVoxel;
	const float totalHeightMeters = estimateBuildingHeight(elem);
	const float minHMeters = estimateMinHeight(elem);
	if (minHMeters >= totalHeightMeters) {
		return false;
	}
	const float shortExtentMeters = math::min(xExtent, zExtent) * metersPerVoxel;
	float roofHMeters = estimateRoofHeight(elem, totalHeightMeters, shortExtentMeters);
	// Clamp roof height so walls are at least 1m
	if (roofHMeters > totalHeightMeters - minHMeters - 1.0f) {
		roofHMeters = math::max(0.0f, totalHeightMeters - minHMeters - 1.0f);
	}
	const float wallHeight = (totalHeightMeters - roofHMeters - minHMeters) / metersPerVoxel;
	const float roofPeakHeight = roofHMeters / metersPerVoxel;
	const float archBaseY = minHMeters / metersPerVoxel;

	// Colors
	core::String buildingColorHex = "0xb4a08cff";
	elem.properties.get("building:colour", buildingColorHex);
	const color::RGBA wallColor = color::fromHex(buildingColorHex.c_str());

	core::String roofColorHex = "0xc87864ff";
	elem.properties.get("roof:colour", roofColorHex);
	const color::RGBA roofColor = color::fromHex(roofColorHex.c_str());

	// A ridge projected across a courtyard would close it. Keep the full tagged height for its flat roof.
	if (!elem.holes.empty()) {
		return extrudeArea(elem, cs, archBaseY, totalHeightMeters / metersPerVoxel, wallColor, roofColor, mesh);
	}

	// Walls: one quad per edge
	mesh.reserveAdditionalTris(2 * numVerts);
	for (size_t i = 0; i < numVerts; ++i) {
		const math::Vec3f &v0 = verts[i];
		const math::Vec3f &v1 = verts[(i + 1) % numVerts];

		const float base0 = v0.y + archBaseY;
		const float base1 = v1.y + archBaseY;

		const math::Vec3f bl(v0.x, base0, v0.z);
		const math::Vec3f tl(v0.x, base0 + wallHeight, v0.z);
		const math::Vec3f tr(v1.x, base1 + wallHeight, v1.z);
		const math::Vec3f br(v1.x, base1, v1.z);

		const size_t base = mesh.vertices.size();
		for (int k = 0; k < 4; ++k) {
			MeshVertex mv;
			mv.color = wallColor;
			mesh.vertices.push_back(mv);
		}
		mesh.vertices[base + 0].pos = bl;
		mesh.vertices[base + 1].pos = tl;
		mesh.vertices[base + 2].pos = tr;
		mesh.vertices[base + 3].pos = br;

		mesh.indices.push_back((voxel::IndexType)(base + 0));
		mesh.indices.push_back((voxel::IndexType)(base + 1));
		mesh.indices.push_back((voxel::IndexType)(base + 2));
		mesh.indices.push_back((voxel::IndexType)(base + 0));
		mesh.indices.push_back((voxel::IndexType)(base + 2));
		mesh.indices.push_back((voxel::IndexType)(base + 3));
	}

	// Eave height = base of roof (top of walls)
	const float avgEaveY = avgTerrainY + archBaseY + wallHeight;

	// Determine roof shape
	core::String roofShape = elem.roofShape;
	if (roofShape.empty()) {
		roofShape = "flat";
	}
	// Normalize common aliases
	if (roofShape == "pitched") {
		roofShape = "gabled";
	} else if (roofShape == "pyramid") {
		roofShape = "pyramidal";
	} else if (roofShape == "lean_to") {
		roofShape = "skillion";
	}

	// Oriented Bounding Rectangle (OBR) for roof shapes
	// Find the longest polygon edge to determine the building's major axis.
	// The ridge runs parallel to this axis (unless roof:orientation=across).
	math::Vec2f ridgeDir2(1.0f, 0.0f);
	float maxEdgeLen2 = 0.0f;
	for (size_t i = 0; i < numVerts; ++i) {
		const size_t j = (i + 1) % numVerts;
		const math::Vec2f edge(verts[j].x - verts[i].x, verts[j].z - verts[i].z);
		const float len2 = math::dot(edge, edge);
		if (len2 > maxEdgeLen2) {
			maxEdgeLen2 = len2;
			ridgeDir2 = edge;
		}
	}
	const float edgeLen = math::sqrt(maxEdgeLen2);
	if (edgeLen > 0.001f) {
		ridgeDir2 /= edgeLen;
	}
	// roof:orientation=across rotates ridge 90 degree to be perpendicular to the longest side
	if (elem.roofOrientation == "across") {
		ridgeDir2 = math::Vec2f(-ridgeDir2.y, ridgeDir2.x);
	}
	// Perpendicular direction (90 degree CCW rotation in XZ plane)
	const math::Vec2f perpDir2(-ridgeDir2.y, ridgeDir2.x);

	// Compute centroid of the polygon footprint in XZ
	float cX = 0.0f, cZ = 0.0f;
	for (size_t i = 0; i < numVerts; ++i) {
		cX += verts[i].x;
		cZ += verts[i].z;
	}
	cX /= (float)numVerts;
	cZ /= (float)numVerts;

	// Project all vertices onto the oriented axes to find extents
	float minU = math::MaxFloat, maxU = -math::MaxFloat;
	float minV = math::MaxFloat, maxV = -math::MaxFloat;
	for (size_t i = 0; i < numVerts; ++i) {
		const float dx = verts[i].x - cX;
		const float dz = verts[i].z - cZ;
		const float u = dx * ridgeDir2.x + dz * ridgeDir2.y;
		const float v = dx * perpDir2.x + dz * perpDir2.y;
		minU = math::min(minU, u);
		maxU = math::max(maxU, u);
		minV = math::min(minV, v);
		maxV = math::max(maxV, v);
	}
	const float halfU = (maxU - minU) * 0.5f; // half-extent along ridge
	const float halfV = (maxV - minV) * 0.5f; // half-extent across ridge
	// OBR center (may differ from centroid if polygon is asymmetric)
	const float oMidU = (minU + maxU) * 0.5f;
	const float oMidV = (minV + maxV) * 0.5f;
	const float ocX = cX + ridgeDir2.x * oMidU + perpDir2.x * oMidV;
	const float ocZ = cZ + ridgeDir2.y * oMidU + perpDir2.y * oMidV;

	RoofParams rp;
	rp.ridgeDir2 = ridgeDir2;
	rp.perpDir2 = perpDir2;
	rp.ocX = ocX;
	rp.ocZ = ocZ;
	rp.eY = avgEaveY;
	rp.pY = avgEaveY + roofPeakHeight;
	rp.archBaseY = archBaseY;
	rp.wallHeight = wallHeight;
	rp.roofPeakHeight = roofPeakHeight;
	rp.halfU = halfU;
	rp.halfV = halfV;

	const float eY = rp.eY;

	// Generate roof geometry
	if (roofPeakHeight <= 0.0f || roofShape == "flat") {
		// Flat roof: polygon at wall top
		Polygon roofPoly;
		for (size_t i = 0; i < numVerts; ++i) {
			const float roofY = verts[i].y + archBaseY + wallHeight;
			roofPoly.addVertex(math::Vec3f(verts[i].x, roofY, verts[i].z), math::Vec2f(0.0f), roofColor);
		}
		roofPoly.toTris(mesh);
	} else if (roofShape == "pyramidal" || roofShape == "cone") {
		// All slopes to a single apex (ridgeHalfU = 0)
		edgeToRidgeRoof(rp, verts, numVerts, roofColor, mesh, 0.0f, 0.0f);
	} else if (roofShape == "gabled") {
		// Ridge spans full length (ridgeHalfU = halfU); gable ends are vertical
		edgeToRidgeRoof(rp, verts, numVerts, roofColor, mesh, halfU, 0.0f);
	} else if (roofShape == "hipped") {
		// Ridge shortened by halfV from each end; hip slopes at ends
		const float ridgeHalfU = math::max(0.0f, halfU - halfV);
		edgeToRidgeRoof(rp, verts, numVerts, roofColor, mesh, ridgeHalfU, 0.0f);
	} else if (roofShape == "half-hipped") {
		// Like hipped but with a much longer ridge (smaller hips)
		const float hipFraction = 0.33f;
		const float ridgeHalfU = math::max(0.0f, halfU - halfV * hipFraction);
		edgeToRidgeRoof(rp, verts, numVerts, roofColor, mesh, ridgeHalfU, 0.0f);
	} else if (roofShape == "saltbox") {
		// Asymmetric gable: ridge offset toward -V side
		const float ridgeV = -halfV * 0.33f;
		edgeToRidgeRoof(rp, verts, numVerts, roofColor, mesh, halfU, ridgeV);
	} else if (roofShape == "skillion") {
		// Mono-pitch: height varies linearly across V
		perVertexHeightRoof(rp, verts, numVerts, roofColor, wallColor, mesh, [&](float /*u*/, float v) -> float {
			return roofPeakHeight * (halfV - v) / (2.0f * halfV);
		});
	} else if (roofShape == "gambrel") {
		// Double-slope gable: steep lower + gentle upper, per-vertex height
		const float breakFrac = 0.6f;
		const float breakV = halfV * breakFrac;
		const float breakH = roofPeakHeight * 0.5f;
		perVertexHeightRoof(rp, verts, numVerts, roofColor, wallColor, mesh, [&](float /*u*/, float v) -> float {
			const float absV = math::abs(v);
			if (absV >= halfV) {
				return 0.0f;
			}
			if (absV >= breakV) {
				return breakH * (halfV - absV) / (halfV - breakV);
			}
			return breakH + (roofPeakHeight - breakH) * (breakV - absV) / breakV;
		});
	} else if (roofShape == "mansard") {
		// Hipped with break + flat top, per-vertex height
		const float breakH = roofPeakHeight * 0.7f;
		const float breakT = 0.65f; // normalized distance at which break occurs
		perVertexHeightRoof(rp, verts, numVerts, roofColor, wallColor, mesh, [&](float u, float v) -> float {
			const float tu = (halfU > 0.001f) ? math::abs(u) / halfU : 0.0f;
			const float tv = (halfV > 0.001f) ? math::abs(v) / halfV : 0.0f;
			const float t = math::max(tu, tv); // 0 at center, 1 at edge
			if (t >= 1.0f) {
				return 0.0f;
			}
			if (t >= breakT) {
				return breakH * (1.0f - t) / (1.0f - breakT);
			}
			return breakH + (roofPeakHeight - breakH) * (breakT - t) / breakT;
		});
	} else if (roofShape == "dome" || roofShape == "onion") {
		// Approximate dome/onion with latitude/longitude segments centered on OBR
		const int segments = 8;
		const int rings = 6;
		mesh.reserveAdditionalTris(2 * segments * rings);
		for (int ring = 0; ring < rings; ++ring) {
			const float phi0 = ((float)ring / (float)rings) * math::halfPi;
			const float phi1 = ((float)(ring + 1) / (float)rings) * math::halfPi;
			float rU0, rV0, rU1, rV1;
			if (roofShape == "onion") {
				const float bulge0 = 1.0f + 0.3f * math::sin(phi0 * 2.0f);
				const float bulge1 = 1.0f + 0.3f * math::sin(phi1 * 2.0f);
				rU0 = halfU * math::cos(phi0) * bulge0;
				rV0 = halfV * math::cos(phi0) * bulge0;
				rU1 = halfU * math::cos(phi1) * bulge1;
				rV1 = halfV * math::cos(phi1) * bulge1;
			} else {
				rU0 = halfU * math::cos(phi0);
				rV0 = halfV * math::cos(phi0);
				rU1 = halfU * math::cos(phi1);
				rV1 = halfV * math::cos(phi1);
			}
			const float y0 = eY + roofPeakHeight * math::sin(phi0);
			const float y1 = eY + roofPeakHeight * math::sin(phi1);
			for (int seg = 0; seg < segments; ++seg) {
				const float theta0 = ((float)seg / (float)segments) * math::twoPi;
				const float theta1 = ((float)(seg + 1) / (float)segments) * math::twoPi;
				const math::Vec3f v00 = roofPt(rp, rU0 * math::cos(theta0), rV0 * math::sin(theta0), y0);
				const math::Vec3f v10 = roofPt(rp, rU1 * math::cos(theta0), rV1 * math::sin(theta0), y1);
				const math::Vec3f v11 = roofPt(rp, rU1 * math::cos(theta1), rV1 * math::sin(theta1), y1);
				const math::Vec3f v01 = roofPt(rp, rU0 * math::cos(theta1), rV0 * math::sin(theta1), y0);
				if (ring == rings - 1) {
					Polygon p;
					p.addVertex(v00, math::Vec2f(0.0f), roofColor);
					p.addVertex(v10, math::Vec2f(0.0f), roofColor);
					p.addVertex(v01, math::Vec2f(0.0f), roofColor);
					p.toTris(mesh);
				} else {
					Polygon p;
					p.addVertex(v00, math::Vec2f(0.0f), roofColor);
					p.addVertex(v10, math::Vec2f(0.0f), roofColor);
					p.addVertex(v11, math::Vec2f(0.0f), roofColor);
					p.addVertex(v01, math::Vec2f(0.0f), roofColor);
					p.toTris(mesh);
				}
			}
		}
	} else if (roofShape == "round") {
		// Barrel vault: semicircular cross-section perpendicular to ridge
		const int arcSegments = 8;
		mesh.reserveAdditionalTris(2 * arcSegments + 2 * arcSegments);
		for (int seg = 0; seg < arcSegments; ++seg) {
			const float angle0 = ((float)seg / (float)arcSegments) * math::pi;
			const float angle1 = ((float)(seg + 1) / (float)arcSegments) * math::pi;
			const float sv0 = -halfV * math::cos(angle0);
			const float sy0 = eY + roofPeakHeight * math::sin(angle0);
			const float sv1 = -halfV * math::cos(angle1);
			const float sy1 = eY + roofPeakHeight * math::sin(angle1);
			{
				Polygon p;
				p.addVertex(roofPt(rp, -halfU, sv0, sy0), math::Vec2f(0.0f), roofColor);
				p.addVertex(roofPt(rp, halfU, sv0, sy0), math::Vec2f(0.0f), roofColor);
				p.addVertex(roofPt(rp, halfU, sv1, sy1), math::Vec2f(0.0f), roofColor);
				p.addVertex(roofPt(rp, -halfU, sv1, sy1), math::Vec2f(0.0f), roofColor);
				p.toTris(mesh);
			}
		}
		// End caps (semicircular fan)
		for (int seg = 0; seg < arcSegments; ++seg) {
			const float angle0 = ((float)seg / (float)arcSegments) * math::pi;
			const float angle1 = ((float)(seg + 1) / (float)arcSegments) * math::pi;
			{
				Polygon p;
				p.addVertex(roofPt(rp, -halfU, 0.0f, eY), math::Vec2f(0.0f), roofColor);
				p.addVertex(roofPt(rp, -halfU, -halfV * math::cos(angle0), eY + roofPeakHeight * math::sin(angle0)),
							math::Vec2f(0.0f), roofColor);
				p.addVertex(roofPt(rp, -halfU, -halfV * math::cos(angle1), eY + roofPeakHeight * math::sin(angle1)),
							math::Vec2f(0.0f), roofColor);
				p.toTris(mesh);
			}
			{
				Polygon p;
				p.addVertex(roofPt(rp, halfU, 0.0f, eY), math::Vec2f(0.0f), roofColor);
				p.addVertex(roofPt(rp, halfU, -halfV * math::cos(angle1), eY + roofPeakHeight * math::sin(angle1)),
							math::Vec2f(0.0f), roofColor);
				p.addVertex(roofPt(rp, halfU, -halfV * math::cos(angle0), eY + roofPeakHeight * math::sin(angle0)),
							math::Vec2f(0.0f), roofColor);
				p.toTris(mesh);
			}
		}
	} else {
		// Unknown roof shape: fall back to flat
		Log::debug("OSM: Unknown roof:shape '%s', falling back to flat", roofShape.c_str());
		Polygon roofPoly;
		for (size_t i = 0; i < numVerts; ++i) {
			const float roofY = verts[i].y + archBaseY + wallHeight;
			roofPoly.addVertex(math::Vec3f(verts[i].x, roofY, verts[i].z), math::Vec2f(0.0f), roofColor);
		}
		roofPoly.toTris(mesh);
	}

	// Bottom face (floor)
	{
		Polygon floorPoly;
		for (size_t i = numVerts; i > 0; --i) {
			const float floorY = verts[i - 1].y + archBaseY;
			floorPoly.addVertex(math::Vec3f(verts[i - 1].x, floorY, verts[i - 1].z), math::Vec2f(0.0f), wallColor);
		}
		floorPoly.toTris(mesh);
	}

	return true;
}

static void addQuad(Mesh &mesh, voxel::IndexType a, voxel::IndexType b, voxel::IndexType c, voxel::IndexType d) {
	mesh.indices.push_back(a);
	mesh.indices.push_back(b);
	mesh.indices.push_back(c);
	mesh.indices.push_back(a);
	mesh.indices.push_back(c);
	mesh.indices.push_back(d);
}

void OSMFormat::planRoadGrades(core::DynamicArray<OSMElement> &elements, float metersPerVoxel) {
	core::DynamicMap<uint64_t, float> roads, rails;
	const float layerHeight = math::max(2.0f, 4.0f / metersPerVoxel);
	for (OSMElement &elem : elements) {
		if ((elem.featureType != FeatureType::Highway && elem.featureType != FeatureType::Railway) ||
			elem.geometry.size() < 2) {
			continue;
		}
		core::String bridge, layer;
		elem.properties.get("bridge", bridge);
		elem.properties.get("layer", layer);
		const int minimum = !bridge.empty() && bridge != "no" ? 1 : 0;
		const int level = math::clamp(core::string::toInt(layer), minimum, 5);
		if (level == 0) {
			continue;
		}
		elem.roadGrade.deck = (float)level * layerHeight;
		auto &landings = elem.featureType == FeatureType::Highway ? roads : rails;
		const uint64_t endpoints[] = {gis::endpointKey(elem.geometry.front()), gis::endpointKey(elem.geometry.back())};
		for (uint64_t endpoint : endpoints) {
			float height = 0.0f;
			landings.get(endpoint, height);
			landings.put(endpoint, math::max(height, elem.roadGrade.deck));
		}
	}
	for (OSMElement &elem : elements) {
		if ((elem.featureType != FeatureType::Highway && elem.featureType != FeatureType::Railway) ||
			elem.geometry.size() < 2) {
			continue;
		}
		const auto &landings = elem.featureType == FeatureType::Highway ? roads : rails;
		elem.roadGrade.start = elem.roadGrade.deck;
		elem.roadGrade.end = elem.roadGrade.deck;
		landings.get(gis::endpointKey(elem.geometry.front()), elem.roadGrade.start);
		landings.get(gis::endpointKey(elem.geometry.back()), elem.roadGrade.end);
	}
}

void OSMFormat::gradeRoad(core::DynamicArray<math::Vec3f> &points, const RoadGrade &grade) {
	if (grade.start == grade.deck && grade.end == grade.deck) {
		for (math::Vec3f &point : points) {
			point.y += grade.deck;
		}
		return;
	}

	// Use a short approach at each raised endpoint and shorten both ramps proportionally on short ways.
	constexpr float RunPerRise = 5.0f;
	float total = 0.0f;
	for (size_t i = 1; i < points.size(); ++i) {
		total += math::distance(points[i - 1], points[i]);
	}
	const float startRise = grade.start - grade.deck;
	const float endRise = grade.end - grade.deck;
	const float runFactor = math::min(RunPerRise, total / (startRise + endRise));
	const float startRun = startRise * runFactor;
	const float endRun = endRise * runFactor;
	const auto heightAt = [&](float distance) {
		const float fromStart = startRun > 0.0f ? startRise * (1.0f - distance / startRun) : 0.0f;
		const float fromEnd = endRun > 0.0f ? endRise * (1.0f - (total - distance) / endRun) : 0.0f;
		return grade.deck + math::max(0.0f, math::max(fromStart, fromEnd));
	};
	const float breakpoints[] = {startRun, total - endRun};
	core::DynamicArray<math::Vec3f> graded;
	math::Vec3f first = points.front();
	first.y += grade.start;
	graded.push_back(first);
	float distance = 0.0f;
	for (size_t i = 1; i < points.size(); ++i) {
		const float segmentLength = math::distance(points[i - 1], points[i]);
		float lastDistance = distance;
		for (float endOfRamp : breakpoints) {
			if (endOfRamp > lastDistance + 0.001f && endOfRamp < distance + segmentLength - 0.001f) {
				math::Vec3f point = math::mix(points[i - 1], points[i], (endOfRamp - distance) / segmentLength);
				point.y += grade.deck;
				graded.push_back(point);
				lastDistance = endOfRamp;
			}
		}
		distance += segmentLength;
		math::Vec3f point = points[i];
		point.y += i + 1 == points.size() ? grade.end : heightAt(distance);
		graded.push_back(point);
	}
	points = core::move(graded);
}

bool OSMFormat::roadToMesh(const OSMElement &elem, const CoordSystem &cs, Mesh &mesh, float &height) const {
	const float halfWidth = estimateLinearHalfWidth(elem) / (float)cs.metersPerVoxel;
	const color::RGBA color = featureSubtypeColor(elem);
	const bool treeRow = elem.featureType == FeatureType::Natural && elem.naturalType == "tree_row";
	const float baseY = elem.featureType == FeatureType::Water ? WaterSurface - 1.0f : (treeRow ? 0.0f : 1.0f);
	height = treeRow ? math::max(3.0f, 8.0f / (float)cs.metersPerVoxel) : 1.0f;

	core::DynamicArray<math::Vec3f> points;
	for (const GeomPoint &point : elem.geometry) {
		const math::Vec3f pos = latLonToLocal(point.lat, point.lon, point.elevation, cs);
		if (!points.empty()) {
			const math::Vec3f delta = pos - points.back();
			if (delta.x * delta.x + delta.z * delta.z < 0.000001f) {
				continue;
			}
		}
		points.push_back(pos);
	}
	if (points.size() < 2) {
		return false;
	}
	gradeRoad(points, elem.roadGrade);
	core::DynamicArray<math::Vec3f> normals;
	normals.reserve(points.size() - 1);
	for (size_t i = 1; i < points.size(); ++i) {
		const math::Vec3f delta = points[i] - points[i - 1];
		normals.push_back(math::normalize(math::Vec3f(-delta.z, 0.0f, delta.x)));
	}
	const bool closed = points.size() > 3 && math::distance(points.front(), points.back()) < 0.001f;

	// Adjacent segments share a cross section. Limit the miter at sharp bends.
	const math::Vec3f up(0.0f, height, 0.0f);
	const auto section = [&](const math::Vec3f &center, const math::Vec3f &normal, float width, float shift,
							 float y, color::RGBA material) {
		const math::Vec3f left = center + normal * (shift - width) + math::Vec3f(0.0f, y, 0.0f);
		const math::Vec3f right = left + normal * (2.0f * width);
		mesh.vertices.emplace_back(MeshVertex{left, {}, material});
		mesh.vertices.emplace_back(MeshVertex{right, {}, material});
		mesh.vertices.emplace_back(MeshVertex{right + up, {}, material});
		mesh.vertices.emplace_back(MeshVertex{left + up, {}, material});
	};
	const auto connect = [&](voxel::IndexType first, size_t count, bool loop) {
		for (size_t i = 1; i < count; ++i) {
			const auto a = first + (voxel::IndexType)(4 * (i - 1));
			for (voxel::IndexType j = 0; j < 4; ++j) {
				const voxel::IndexType k = (j + 1) % 4;
				addQuad(mesh, a + j, a + 4 + j, a + 4 + k, a + k);
			}
		}
		if (!loop) {
			addQuad(mesh, first, first + 1, first + 2, first + 3);
			const auto end = first + (voxel::IndexType)(4 * (count - 1));
			addQuad(mesh, end, end + 3, end + 2, end + 1);
		}
	};
	const auto ribbon = [&](float width, float shift, float y, color::RGBA material) {
		const auto first = (voxel::IndexType)mesh.vertices.size();
		mesh.reserveAdditionalTris(8 * normals.size() + 4);
		for (size_t i = 0; i < points.size(); ++i) {
			const math::Vec3f &prev = i == 0 ? (closed ? normals.back() : normals.front()) : normals[i - 1];
			const math::Vec3f &next = i == normals.size() ? (closed ? normals.front() : normals.back()) : normals[i];
			const math::Vec3f sum = prev + next;
			const math::Vec3f bisector = math::length(sum) < 0.001f ? next : math::normalize(sum);
			section(points[i], bisector / math::max(0.5f, math::dot(next, bisector)), width, shift, y, material);
		}
		connect(first, points.size(), closed);
	};
	ribbon(halfWidth, 0.0f, baseY, color);
	const bool track = elem.railwayType == "rail" || elem.railwayType == "subway" || elem.railwayType == "light_rail" ||
		elem.railwayType == "tram" || elem.railwayType == "narrow_gauge";
	core::String area;
	if (track && cs.metersPerVoxel <= 0.5f && cs.metersPerVoxel >= 0.01f &&
		(!elem.properties.get("area", area) || area != "yes")) {
		core::String gaugeTag;
		elem.properties.get("gauge", gaugeTag);
		const int gaugeMM = core::string::isNumber(gaugeTag) ? core::string::toInt(gaugeTag) : 0;
		const float gauge = gaugeMM >= 300 && gaugeMM <= 3000 ? gaugeMM * 0.001f :
			elem.railwayType == "narrow_gauge" ? 1.0f : 1.435f;
		const float scale = (float)(1.0 / cs.metersPerVoxel);
		const float railOffset = gauge * 0.5f * scale;
		const float railWidth = math::max(0.5f, 0.045f * scale);
		const float sleeperWidth = railOffset + math::max(1.0f, 0.35f * scale);
		const float pitch = math::max(2.0f, 0.65f * scale);
		const float sleeperDepth = math::max(0.5f, 0.12f * scale);
		float phase = pitch * 0.5f;
		for (size_t i = 0; i < normals.size(); ++i) {
			const math::Vec3f &from = points[i];
			const math::Vec3f delta = points[i + 1] - from;
			const float length = math::length(math::Vec2f(delta.x, delta.z));
			const math::Vec3f run = delta / length;
			float begin = sleeperDepth, end = length - sleeperDepth;
			if (cs.radius > 0.0f) {
				const float closest = -from.x * run.x - from.z * run.z;
				const float reach = cs.radius + sleeperWidth + sleeperDepth;
				begin = math::max(begin, closest - reach);
				end = math::min(end, closest + reach);
			}
			const float start = begin + math::mod(phase - begin, pitch);
			for (double d = start; d <= end; d += pitch) {
				const auto first = (voxel::IndexType)mesh.vertices.size();
				const color::RGBA wood(101, 72, 53, 255);
				section(from + run * (float)(d - sleeperDepth), normals[i], sleeperWidth, 0.0f, baseY + height, wood);
				section(from + run * (float)(d + sleeperDepth), normals[i], sleeperWidth, 0.0f, baseY + height, wood);
				connect(first, 2, false);
			}
			phase = math::mod(phase - length, pitch);
		}
		const color::RGBA steel(166, 172, 176, 255);
		ribbon(railWidth, -railOffset, baseY + 2.0f * height, steel);
		ribbon(railWidth, railOffset, baseY + 2.0f * height, steel);
	}
	return true;
}

bool OSMFormat::extrudeArea(const OSMElement &elem, const CoordSystem &cs, float baseY, float topY,
						   color::RGBA wallColor, color::RGBA topColor, Mesh &mesh) const {
	using PlaneRing = core::DynamicArray<math::Vec2f>;
	core::DynamicArray<PlaneRing> footprint;
	core::DynamicArray<math::Vec3f> points;
	const auto project = [&](const Ring &ring) {
		size_t count = ring.size();
		if (count > 3 && gis::endpointKey(ring.front()) == gis::endpointKey(ring.back())) {
			--count;
		}
		PlaneRing projected;
		projected.reserve(count);
		for (size_t i = 0; i < count; ++i) {
			const GeomPoint &point = ring[i];
			const math::Vec3f pos = latLonToLocal(point.lat, point.lon, point.elevation, cs);
			projected.push_back(math::Vec2f(pos.x, pos.z));
			points.push_back(pos);
		}
		footprint.emplace_back(core::move(projected));
	};
	project(elem.geometry);
	for (const Ring &hole : elem.holes) {
		project(hole);
	}
	const auto tris = mapbox::earcut<voxel::IndexType>(footprint);
	if (tris.empty()) {
		return false;
	}
	const math::Vec3f base(0.0f, baseY, 0.0f), top(0.0f, topY, 0.0f);
	mesh.reserveAdditionalTris(2 * points.size() + 2 * tris.size() / 3);
	for (const math::Vec3f &p : points) {
		mesh.vertices.emplace_back(MeshVertex{p + base, {}, wallColor});
		mesh.vertices.emplace_back(MeshVertex{p + top, {}, topColor});
	}
	for (size_t i = 0; i < tris.size(); i += 3) {
		const voxel::IndexType a = tris[i];
		voxel::IndexType b = tris[i + 1], c = tris[i + 2];
		if (math::cross(points[b] - points[a], points[c] - points[a]).y < 0.0f) {
			core::exchange(b, c);
		}
		mesh.indices.push_back(2 * a + 1);
		mesh.indices.push_back(2 * b + 1);
		mesh.indices.push_back(2 * c + 1);
		mesh.indices.push_back(2 * a);
		mesh.indices.push_back(2 * c);
		mesh.indices.push_back(2 * b);
	}
	voxel::IndexType first = 0;
	for (size_t r = 0; r < footprint.size(); ++r) {
		const PlaneRing &ring = footprint[r];
		const voxel::IndexType count = (voxel::IndexType)ring.size();
		double area = 0.0;
		for (size_t i = 0; i < ring.size(); ++i) {
			const math::Vec2f &a = ring[i];
			const math::Vec2f &b = ring[(i + 1) % ring.size()];
			area += (double)a[0] * b[1] - (double)b[0] * a[1];
		}
		const bool reverse = (area < 0.0) != (r > 0);
		for (voxel::IndexType i = 0; i < count; ++i) {
			const voxel::IndexType a = first + i, b = first + (i + 1) % count;
			const voxel::IndexType v = (voxel::IndexType)mesh.vertices.size();
			mesh.vertices.emplace_back(MeshVertex{points[a] + base, {}, wallColor});
			mesh.vertices.emplace_back(MeshVertex{points[a] + top, {}, wallColor});
			mesh.vertices.emplace_back(MeshVertex{points[b] + top, {}, wallColor});
			mesh.vertices.emplace_back(MeshVertex{points[b] + base, {}, wallColor});
			if (reverse) {
				addQuad(mesh, v + 3, v + 2, v + 1, v);
			} else {
				addQuad(mesh, v, v + 1, v + 2, v + 3);
			}
		}
		first += count;
	}
	return true;
}

bool OSMFormat::areaToMesh(const OSMElement &elem, const CoordSystem &cs, Mesh &mesh, float &height) const {
	if (elem.geometry.size() < 3) {
		return false;
	}
	const color::RGBA color = featureSubtypeColor(elem);
	const FeatureType type = elem.featureType;
	if (type == FeatureType::Water) {
		height = 1.0f;
		return extrudeArea(elem, cs, WaterSurface - height, WaterSurface, color, color, mesh);
	}
	height = 0.0f;
	if (elem.isForest() || (type == FeatureType::LandUse && elem.landuseType == "forest")) {
		height = 10.0f;
	} else if (type == FeatureType::Natural && elem.naturalType == "scrub") {
		height = 3.0f;
	} else if (type == FeatureType::Natural && elem.naturalType == "glacier") {
		height = 5.0f;
	} else if (type == FeatureType::LandUse && (elem.landuseType == "orchard" || elem.landuseType == "vineyard")) {
		height = 4.0f;
	} else if (type == FeatureType::Leisure && elem.leisureType == "nature_reserve") {
		height = 2.0f;
	}
	height = math::max(1.0f, height / (float)cs.metersPerVoxel);
	return extrudeArea(elem, cs, 0.0f, height, color, color, mesh);
}

bool OSMFormat::featureToMesh(const OSMElement &elem, const CoordSystem &cs, Mesh &mesh, float &height) const {
	switch (elem.featureType) {
	case FeatureType::Building:
		return buildingToMesh(elem, cs, mesh);
	case FeatureType::Highway: {
		core::String area;
		elem.properties.get("area", area);
		if (area == "yes") {
			height = 1.0f;
			const color::RGBA color = featureSubtypeColor(elem);
			return extrudeArea(elem, cs, 1.0f, 2.0f, color, color, mesh);
		}
		return roadToMesh(elem, cs, mesh, height);
	}
	case FeatureType::Railway:
	case FeatureType::Aerialway:
		return roadToMesh(elem, cs, mesh, height);
	case FeatureType::Aeroway:
		if (elem.aerowayType == "runway" || elem.aerowayType == "taxiway") {
			return roadToMesh(elem, cs, mesh, height);
		}
		break;
	case FeatureType::Natural:
		if (elem.naturalType == "tree_row") {
			return roadToMesh(elem, cs, mesh, height);
		}
		break;
	case FeatureType::Water: {
		const bool linear = !elem.waterwayType.empty() && elem.waterwayType != "riverbank" &&
						elem.type == "way" && !elem.properties.hasKey("water");
		core::String area;
		elem.properties.get("area", area);
		if (linear && area != "yes") {
			return roadToMesh(elem, cs, mesh, height);
		}
		break;
	}
	case FeatureType::Unknown:
		return false;
	default:
		break;
	}
	return areaToMesh(elem, cs, mesh, height);
}

bool OSMFormat::buildingTouchesSelection(const OSMElement &elem, const CoordSystem &cs) const {
	const auto crosses = [&](const Ring &ring) {
		const GeomPoint &last = ring.back();
		math::Vec3f a = latLonToLocal(last.lat, last.lon, 0.0, cs);
		for (const GeomPoint &point : ring) {
			const math::Vec3f b = latLonToLocal(point.lat, point.lon, 0.0, cs);
			const math::Vec3f ab = b - a;
			const float length2 = math::length2(ab);
			const float t = length2 > 0.0f ? math::clamp(-math::dot(a, ab) / length2, 0.0f, 1.0f) : 0.0f;
			if (math::length2(a + ab * t) <= cs.radius * cs.radius) {
				return true;
			}
			a = b;
		}
		return false;
	};
	if (crosses(elem.geometry)) {
		return true;
	}
	const GeomPoint center{cs.centerLat, cs.centerLon};
	if (!gis::containsPoint(elem.geometry, center)) {
		return false;
	}
	for (const Ring &hole : elem.holes) {
		if (gis::containsPoint(hole, center)) {
			return crosses(hole);
		}
	}
	return true;
}

namespace {

math::Vec2f xz(const math::Vec3f &position) {
	return {position.x, position.z};
}

bool meetsDisk(const math::Vec2f &mins, const math::Vec2f &maxs, float radius) {
	const math::Vec2f nearest = math::max(mins, math::min(maxs, math::Vec2f(0.0f)));
	return math::length2(nearest) <= radius * radius;
}

// Clip the triangulated footprint so concave areas and holes stay intact. The same cut
// applies to both road edges and respects elevations already assigned to bridge ramps.
class SelectionClip {
	static constexpr int Sides = 64;
	const float _radius;
	const float _planeDistance;
	math::Vec2f _normals[Sides];

public:
	explicit SelectionClip(float radius) : _radius(radius), _planeDistance(radius * math::cos(math::pi / Sides)) {
		for (int i = 0; i < Sides; ++i) {
			const float angle = 2.0f * math::pi * ((float)i + 0.5f) / Sides;
			_normals[i] = {math::cos(angle), math::sin(angle)};
		}
	}

	bool clip(Mesh &mesh, float height, const core::IProgress &progress) const {
		math::Vec3f mins, maxs;
		if (!mesh.calculateAABB(mins, maxs) || !meetsDisk(xz(mins), xz(maxs), _radius)) {
			return false;
		}
		const math::Vec2f furthest = math::max(math::abs(xz(mins)), math::abs(xz(maxs)));
		if (math::length2(furthest) <= _planeDistance * _planeDistance) {
			return true;
		}
		Mesh clipped;
		for (size_t i = 0; i < mesh.indices.size(); i += 3) {
			if (progress.cancelled()) {
				return false;
			}
			const MeshVertex &vertex = mesh.vertices[mesh.indices[i]];
			const math::Vec3f &a = vertex.pos;
			const math::Vec3f &b = mesh.vertices[mesh.indices[i + 1]].pos;
			const math::Vec3f &c = mesh.vertices[mesh.indices[i + 2]].pos;
			if (!meetsDisk(xz(math::min(a, math::min(b, c))), xz(math::max(a, math::max(b, c))), _radius)) {
				continue;
			}
			math::Vec3f buffers[2][Sides + 3];
			math::Vec3f *input = buffers[0], *output = buffers[1];
			input[0] = a;
			input[1] = b;
			input[2] = c;
			int count = 3;
			bool wasCut = false;
			for (const math::Vec2f &normal : _normals) {
				int written = 0;
				math::Vec3f previous = input[count - 1];
				float prevDistance = math::dot(xz(previous), normal) - _planeDistance;
				for (int j = 0; j < count; ++j) {
					const math::Vec3f &current = input[j];
					const float distance = math::dot(xz(current), normal) - _planeDistance;
					if ((distance < 0.0f && prevDistance > 0.0f) || (distance > 0.0f && prevDistance < 0.0f)) {
						// Interpolate from the nearer endpoint for cuts into long edges.
						output[written++] = math::abs(prevDistance) < math::abs(distance) ?
							previous + (current - previous) * (prevDistance / (prevDistance - distance)) :
							current + (previous - current) * (distance / (distance - prevDistance));
					}
					if (distance <= 0.0f) {
						output[written++] = current;
					} else {
						wasCut = true;
					}
					previous = current;
					prevDistance = distance;
				}
				count = written;
				if (count < 3) {
					break;
				}
				core::exchange(input, output);
			}
			if (count < 3) {
				continue;
			}
			const auto first = (voxel::IndexType)clipped.vertices.size();
			for (int j = 0; j < count; ++j) {
				clipped.vertices.emplace_back(MeshVertex{input[j], {}, vertex.color});
			}
			for (int j = 2; j < count; ++j) {
				clipped.indices.push_back(first);
				clipped.indices.push_back(first + j - 1);
				clipped.indices.push_back(first + j);
			}
			if (!wasCut || height <= 0.0f || math::cross(b - a, c - a).y <= 0.0f) {
				continue;
			}
			// Each new top edge on a clipping plane gets a wall down to the underside.
			const float tolerance = _radius * 0.00001f;
			for (int j = 0; j < count; ++j) {
				const int k = (j + 1) % count;
				for (const math::Vec2f &normal : _normals) {
					if (math::abs(math::dot(xz(input[j]), normal) - _planeDistance) > tolerance ||
						math::abs(math::dot(xz(input[k]), normal) - _planeDistance) > tolerance) {
						continue;
					}
					const auto bottom = (voxel::IndexType)clipped.vertices.size();
					const math::Vec3f down(0.0f, height, 0.0f);
					clipped.vertices.emplace_back(MeshVertex{input[j] - down, {}, vertex.color});
					clipped.vertices.emplace_back(MeshVertex{input[k] - down, {}, vertex.color});
					addQuad(clipped, first + k, first + j, bottom, bottom + 1);
					break;
				}
			}
		}
		mesh = core::move(clipped);
		return !mesh.indices.empty();
	}
};

} // namespace

void OSMFormat::paintRoad(scenegraph::SceneGraph &graph, scenegraph::SceneGraphNode &node, const OSMElement &elem,
						  const CoordSystem &cs, const core::DynamicMap<uint64_t, bool> &crossings,
						  const math::Vec3f &scale, const core::IProgress &progress, math::Vec3i offset) const {
	if (cs.metersPerVoxel > 0.5 || estimateRoadHalfWidth(elem.highwayType) <= 1.0f ||
		scale.x <= 0.0f || scale.z <= 0.0f || progress.cancelled()) {
		return;
	}
	offset += math::Vec3i(node.transform(0).localTranslation());
	for (const core::UUID &child : node.children()) {
		paintRoad(graph, graph.node(child), elem, cs, crossings, scale, progress, offset);
	}
	voxel::RawVolume *volume = node.volume();
	if (!volume) {
		return;
	}
	const float voxelsPerMeter = (float)(1.0 / cs.metersPerVoxel);
	const float halfWidth = estimateLinearHalfWidth(elem) * voxelsPerMeter;
	const float stripeHalfWidth = math::max(0.5f, 0.075f * voxelsPerMeter);
	core::String area, lanes, laneMarkings;
	elem.properties.get("area", area);
	if (area == "yes") {
		return;
	}
	elem.properties.get("lanes", lanes);
	elem.properties.get("lane_markings", laneMarkings);
	const bool centerline = lanes == "2" && laneMarkings != "no";
	palette::Palette &palette = node.palette();
	const color::RGBA whiteColor(238, 236, 224, 255);
	const color::RGBA roadColor = featureSubtypeColor(elem);
	const math::Vec2f xzScale = xz(scale);
	const voxel::Region &region = volume->region();
	const math::Vec2f lower(region.getLowerX() + offset.x, region.getLowerZ() + offset.z);
	const math::Vec2f upper(region.getUpperX() + offset.x, region.getUpperZ() + offset.z);
	voxel::Voxel whiteVoxel, roadVoxel;
	float distance = 0.0f;
	for (size_t i = 1; i < elem.geometry.size(); ++i) {
		const GeomPoint &from = elem.geometry[i - 1], &to = elem.geometry[i];
		const bool startCrossing = crossings.hasKey(gis::endpointKey(from));
		const bool endCrossing = crossings.hasKey(gis::endpointKey(to));
		const math::Vec2f a = xz(latLonToLocal(from.lat, from.lon, 0.0, cs));
		const math::Vec2f b = xz(latLonToLocal(to.lat, to.lon, 0.0, cs));
		const float length = math::distance(a, b);
		if (length < 0.001f || (!centerline && !startCrossing && !endCrossing)) {
			continue;
		}
		if (voxel::isAir(whiteVoxel.getMaterial())) {
			palette.tryAdd(whiteColor, false, nullptr, false);
			whiteVoxel = voxel::createVoxel(palette, palette.getClosestMatch(whiteColor));
			roadVoxel = voxel::createVoxel(palette, palette.getClosestMatch(roadColor));
		}
		const math::Vec2f axis = (b - a) / length;
		const math::Vec2f side(-axis.y, axis.x);
		const auto paint = [&](const math::Vec2f &start, const math::Vec2f &end, float width, bool zebra) {
			const math::Vec2f padding = math::abs(side) * width;
			const math::Vec2f mins = math::max(lower, (math::min(start, end) - padding) * xzScale);
			const math::Vec2f maxs = math::min(upper, (math::max(start, end) + padding) * xzScale);
			if (mins.x > maxs.x || mins.y > maxs.y) {
				return;
			}
			const float extent = math::distance(start, end);
			for (int z = (int)math::ceil(mins.y); z <= (int)math::floor(maxs.y) && !progress.cancelled(); ++z) {
				float minX = mins.x, maxX = maxs.x;
				if (math::abs(side.x) > 0.001f) {
					const float centerX = (start.x - (z / scale.z - start.y) * side.y / side.x) * scale.x;
					const float reach = width * scale.x / math::abs(side.x);
					minX = math::max(minX, centerX - reach);
					maxX = math::min(maxX, centerX + reach);
				}
				if (minX > maxX) {
					continue;
				}
				for (int x = (int)math::ceil(minX); x <= (int)math::floor(maxX); ++x) {
					const math::Vec2f relative = math::Vec2f(x, z) / xzScale - start;
					const float along = math::dot(relative, axis);
					const float across = math::dot(relative, side);
					if (along < -0.001f || along > extent + 0.001f || math::abs(across) > width) {
						continue;
					}
					const bool white = zebra ? math::mod(across * (float)cs.metersPerVoxel + 0.25f, 1.0f) < 0.5f :
						math::mod((distance + along) * (float)cs.metersPerVoxel, 6.0f) < 3.0f;
					if (!white && !zebra) {
						continue;
					}
					for (int y = region.getUpperY(); y >= region.getLowerY(); --y) {
						const math::Vec3i pos(x - offset.x, y, z - offset.z);
						if (voxel::isBlocked(volume->voxel(pos).getMaterial())) {
							volume->setVoxel(pos, white ? whiteVoxel : roadVoxel);
							break;
						}
					}
				}
			}
		};
		if (centerline) {
			paint(a, b, stripeHalfWidth, false);
		}
		const math::Vec2f crossingDepth = axis * (1.5f * voxelsPerMeter);
		if (startCrossing) {
			paint(a - crossingDepth, a + crossingDepth, halfWidth, true);
		}
		if (endCrossing) {
			paint(b - crossingDepth, b + crossingDepth, halfWidth, true);
		}
		distance += length;
	}
}

bool OSMFormat::preview(const core::String &json, const gis::OSMSelection &selection, Preview &result) const {
	result.triangles.clear();
	core::DynamicArray<OSMElement> elements;
	if (!selection.valid() || !parseOverpassJson(json, elements)) {
		return false;
	}
	const CoordSystem cs{selection.lat, selection.lon, 1.0, (float)(selection.radiusKm * 1000.0)};
	const FeatureType drawOrder[] = {FeatureType::Boundary, FeatureType::LandUse, FeatureType::Leisure,
		FeatureType::Natural, FeatureType::Water, FeatureType::Aeroway, FeatureType::Aerialway, FeatureType::Highway,
		FeatureType::Railway, FeatureType::Building, FeatureType::Amenity};
	for (FeatureType type : drawOrder) {
		for (const OSMElement &elem : elements) {
			if (elem.featureType != type) {
				continue;
			}
			const color::RGBA color = type == FeatureType::Building ? color::RGBA(180, 160, 140, 255) :
				featureSubtypeColor(elem);
			if (elem.geometry.size() == 1) {
				const GeomPoint &point = elem.geometry.front();
				const math::Vec2f p = xz(latLonToLocal(point.lat, point.lon, point.elevation, cs)) / cs.radius;
				constexpr float size = 0.008f;
				result.triangles.push_back({p + math::Vec2f(-size, -size), p + math::Vec2f(size, -size),
											p + math::Vec2f(0.0f, size), color});
				continue;
			}
			Mesh mesh;
			float height = 0.0f;
			const bool ok = type == FeatureType::Building ? extrudeArea(elem, cs, 0.0f, 1.0f, color, color, mesh) :
				featureToMesh(elem, cs, mesh, height);
			if (!ok) {
				continue;
			}
			for (size_t i = 0; i < mesh.indices.size(); i += 3) {
				const math::Vec3f &a = mesh.vertices[mesh.indices[i]].pos;
				const math::Vec3f &b = mesh.vertices[mesh.indices[i + 1]].pos;
				const math::Vec3f &c = mesh.vertices[mesh.indices[i + 2]].pos;
				if (math::cross(b - a, c - a).y > 0.0f) {
					result.triangles.push_back({xz(a) / cs.radius, xz(b) / cs.radius, xz(c) / cs.radius, color});
				}
			}
		}
	}
	return true;
}

static void carveWaterFootprint(voxel::RawVolume &ground, const scenegraph::SceneGraph &graph,
								const scenegraph::SceneGraphNode &water, const core::IProgress &progress,
								math::Vec3i offset = math::Vec3i(0)) {
	offset += math::Vec3i(water.transform(0).localTranslation());
	const voxel::RawVolume *volume = water.volume();
	if (volume != nullptr) {
		const voxel::Region &region = volume->region();
		for (int z = region.getLowerZ(); z <= region.getUpperZ(); ++z) {
			if (progress.cancelled()) {
				return;
			}
			const voxel::Region slice(region.getLowerX(), region.getLowerY(), z, region.getUpperX(), region.getUpperY(), z);
			voxelutil::visitVolume(*volume, slice, [&](int x, int, int voxelZ, const voxel::Voxel &) {
				for (int y = ground.region().getLowerY(); y <= ground.region().getUpperY(); ++y) {
					ground.setVoxel(x + offset.x, y, voxelZ + offset.z, voxel::Voxel());
				}
			});
		}
	}
	for (const core::UUID &child : water.children()) {
		carveWaterFootprint(ground, graph, graph.node(child), progress, offset);
	}
}

bool OSMFormat::mergeTerrain(scenegraph::SceneGraph &graph, const core::DynamicArray<int> *layers, size_t layerCount,
							 core::IProgress &progress) const {
	struct Part {
		const scenegraph::SceneGraphNode *node;
		voxel::Region region;
	};
	core::DynamicArray<Part> parts;
	palette::Palette palette;
	voxel::Region bounds = voxel::Region::InvalidRegion;
	const auto collect = [&](const auto &self, const scenegraph::SceneGraphNode &node, math::Vec3i offset) -> void {
		offset += math::Vec3i(node.transform(0).localTranslation());
		if (const voxel::RawVolume *volume = node.volume()) {
			voxel::Region region = volume->region();
			region.shift(offset);
			bounds.accumulate(region);
			parts.push_back({&node, region});
			const palette::Palette &source = node.palette();
			for (size_t i = 0; i < source.size(); ++i) {
				palette.tryAdd(source.color((uint8_t)i), false, nullptr, false);
			}
		}
		for (const core::UUID &child : node.children()) {
			self(self, graph.node(child), offset);
		}
	};
	for (size_t i = 0; i < layerCount; ++i) {
		for (int id : layers[i]) {
			collect(collect, graph.node(id), math::Vec3i(0));
		}
	}
	if (parts.size() <= 1) {
		return true;
	}
	if (progress.cancelled() || !checkValidRegion(bounds)) {
		return false;
	}
	core::ScopedPtr<voxel::RawVolume> volume(new voxel::RawVolume(bounds));
	if (!volume->valid()) {
		return false;
	}
	progress.setText("merging OSM terrain");
	for (size_t i = 0; i < parts.size(); ++i) {
		if (progress.cancelled()) {
			return false;
		}
		const Part &part = parts[i];
		const voxel::RawVolume *source = part.node->volume();
		voxelutil::mergeVolumes(&*volume, palette, source, part.node->palette(), part.region, source->region());
		progress.setProgress((float)(i + 1) / (float)parts.size());
	}
	if (progress.cancelled()) {
		return false;
	}
	scenegraph::SceneGraphNode terrain(scenegraph::SceneGraphNodeType::Model);
	terrain.setName("Terrain");
	terrain.setVolume(volume.release());
	terrain.setPalette(palette);
	if (graph.emplace(core::move(terrain)) == InvalidNodeId) {
		return false;
	}
	for (size_t i = 0; i < layerCount; ++i) {
		for (int id : layers[i]) {
			graph.removeNode(id, true);
		}
	}
	return true;
}

bool OSMFormat::voxelizeGroups(const core::String &filename, const io::ArchivePtr &archive,
							   scenegraph::SceneGraph &sceneGraph, const LoadContext &ctx) {
	core::IProgress &progress = ctx.progressRef();
	if (ctx.osmSelection && !ctx.osmSelection->valid()) {
		Log::error("OSM: Invalid coordinates or radius");
		return false;
	}
	core::ScopedPtr<io::SeekableReadStream> stream(archive->readStream(filename));
	if (!stream) {
		Log::error("OSM: Could not open file %s", filename.c_str());
		return false;
	}

	core::String jsonContent;
	if (!stream->readString((int)stream->size(), jsonContent, false)) {
		Log::error("OSM: Failed to read JSON file");
		return false;
	}

	core::DynamicArray<OSMElement> elements;
	if (!parseOverpassJson(jsonContent, elements) || progress.cancelled()) {
		return false;
	}

	if (elements.empty()) {
		Log::warn("OSM: No valid features found in JSON data");
		return false;
	}

	CoordSystem cs;
	cs.metersPerVoxel = ctx.osmMetersPerVoxel != 0.0f ? ctx.osmMetersPerVoxel :
		core::getVar(cfg::VoxformatOSMMetersPerVoxel)->floatVal();
	if (!math::isfinite(cs.metersPerVoxel) || cs.metersPerVoxel <= 0.0) {
		cs.metersPerVoxel = DefaultMetersPerVoxel;
	}
	if (ctx.osmSelection) {
		cs.centerLat = ctx.osmSelection->lat;
		cs.centerLon = ctx.osmSelection->lon;
		cs.radius = (float)(ctx.osmSelection->radiusKm * 1000.0 / cs.metersPerVoxel);
	} else {
		double minLat = 90.0, maxLat = -90.0;
		double minLon = 180.0, maxLon = -180.0;
		for (const OSMElement &elem : elements) {
			for (const GeomPoint &gp : elem.geometry) {
				minLat = math::min(minLat, gp.lat);
				maxLat = math::max(maxLat, gp.lat);
				minLon = math::min(minLon, gp.lon);
				maxLon = math::max(maxLon, gp.lon);
			}
		}
		cs.centerLat = (minLat + maxLat) * 0.5;
		cs.centerLon = (minLon + maxLon) * 0.5;
	}
	if (cs.radius >= (float)(INT_MAX / 2)) {
		Log::error("OSM: The selected area is too large at the current voxel scale");
		return false;
	}
	const SelectionClip clip(cs.radius);
	planRoadGrades(elements, (float)cs.metersPerVoxel);
	core::DynamicMap<uint64_t, bool> crossings;
	for (const OSMElement &elem : elements) {
		if (elem.highwayType != "crossing" || elem.geometry.size() != 1) {
			continue;
		}
		core::String crossing, markings;
		elem.properties.get("crossing", crossing);
		elem.properties.get("crossing:markings", markings);
		if (markings == "zebra" || (markings.empty() && (crossing == "marked" || crossing == "zebra"))) {
			crossings.put(gis::endpointKey(elem.geometry.front()), true);
		}
	}

	Log::debug("OSM: Data center: lat=%.6f lon=%.6f", cs.centerLat, cs.centerLon);

	enum TerrainLayer { Ground, Land, Water, Paths, Roads, Rails, TerrainLayerCount };
	core::DynamicArray<int> terrainLayers[TerrainLayerCount];
	const bool merge = !collectingInputBounds() && (ctx.osmMergeTerrain ? *ctx.osmMergeTerrain :
		core::getVar(cfg::VoxformatOSMMergeTerrain)->boolVal());
	core::ProgressRange featuresProgress(progress, 0.0f, merge ? 0.9f : 1.0f);
	voxel::RawVolume *groundVolume;
	{
		// Compute local XZ bounds for ground plane
		math::Vec2f localMinXZ(-cs.radius), localMaxXZ(cs.radius);
		if (!ctx.osmSelection) {
			localMinXZ = math::Vec2f(math::MaxFloat);
			localMaxXZ = math::Vec2f(-math::MaxFloat);
			for (const OSMElement &elem : elements) {
				for (const GeomPoint &gp : elem.geometry) {
					const math::Vec2f localPos = xz(latLonToLocal(gp.lat, gp.lon, gp.elevation, cs));
					localMinXZ = math::min(localMinXZ, localPos);
					localMaxXZ = math::max(localMaxXZ, localPos);
				}
			}
			localMinXZ -= math::Vec2f(2.0f);
			localMaxXZ += math::Vec2f(2.0f);
		}
		const int x0 = (int)math::floor(localMinXZ.x);
		const int x1 = (int)math::ceil(localMaxXZ.x);
		const int z0 = (int)math::floor(localMinXZ.y);
		const int z1 = (int)math::ceil(localMaxXZ.y);

		const voxel::Region groundRegion(x0, -1, z0, x1, 0, z1);
		if (!checkValidRegion(groundRegion)) {
			return false;
		}
		if (progress.cancelled()) {
			return false;
		}
		core::ScopedPtr<voxel::RawVolume> ground(new voxel::RawVolume(groundRegion));
		if (!ground->valid()) {
			return false;
		}

		const color::RGBA groundColor(180, 170, 150, 255);
		palette::Palette groundPalette;
		groundPalette.setColor(0, groundColor);
		const voxel::Voxel groundVoxel = voxel::createVoxel(groundPalette, 0);

		if (ctx.osmSelection) {
			for (int z = (int)math::ceil(-cs.radius); z <= (int)math::floor(cs.radius); ++z) {
				if (progress.cancelled()) {
					return false;
				}
				const int extent = (int)math::sqrt(math::max(0.0f, cs.radius * cs.radius - (float)z * (float)z));
				for (int x = -extent; x <= extent; ++x) {
					ground->setVoxel(x, -1, z, groundVoxel);
					ground->setVoxel(x, 0, z, groundVoxel);
				}
			}
		} else {
			ground->fill(groundVoxel);
		}

		scenegraph::SceneGraphNode groundNode(scenegraph::SceneGraphNodeType::Model);
		groundNode.setName("Ground");
		groundVolume = ground.release();
		groundNode.setVolume(groundVolume);
		groundNode.setPalette(groundPalette);
		const int groundId = sceneGraph.emplace(core::move(groundNode), sceneGraph.root().id());
		if (groundId == InvalidNodeId) {
			return false;
		}
		terrainLayers[Ground].push_back(groundId);
	}

	// Create group nodes for each feature type
	scenegraph::SceneGraphNode buildingsGroup(scenegraph::SceneGraphNodeType::Group);
	buildingsGroup.setName("Buildings");
	const int buildingsGroupId = sceneGraph.emplace(core::move(buildingsGroup));

	scenegraph::SceneGraphNode roadsGroup(scenegraph::SceneGraphNodeType::Group);
	roadsGroup.setName("Roads");
	const int roadsGroupId = sceneGraph.emplace(core::move(roadsGroup));

	scenegraph::SceneGraphNode naturalGroup(scenegraph::SceneGraphNodeType::Group);
	naturalGroup.setName("Natural");
	const int naturalGroupId = sceneGraph.emplace(core::move(naturalGroup));

	scenegraph::SceneGraphNode waterGroup(scenegraph::SceneGraphNodeType::Group);
	waterGroup.setName("Water");
	const int waterGroupId = sceneGraph.emplace(core::move(waterGroup));

	scenegraph::SceneGraphNode landuseGroup(scenegraph::SceneGraphNodeType::Group);
	landuseGroup.setName("LandUse");
	const int landuseGroupId = sceneGraph.emplace(core::move(landuseGroup));

	scenegraph::SceneGraphNode railwayGroup(scenegraph::SceneGraphNodeType::Group);
	railwayGroup.setName("Railway");
	const int railwayGroupId = sceneGraph.emplace(core::move(railwayGroup));

	scenegraph::SceneGraphNode leisureGroup(scenegraph::SceneGraphNodeType::Group);
	leisureGroup.setName("Leisure");
	const int leisureGroupId = sceneGraph.emplace(core::move(leisureGroup));

	scenegraph::SceneGraphNode amenityGroup(scenegraph::SceneGraphNodeType::Group);
	amenityGroup.setName("Amenity");
	const int amenityGroupId = sceneGraph.emplace(core::move(amenityGroup));

	scenegraph::SceneGraphNode aerowayGroup(scenegraph::SceneGraphNodeType::Group);
	aerowayGroup.setName("Aeroway");
	const int aerowayGroupId = sceneGraph.emplace(core::move(aerowayGroup));

	scenegraph::SceneGraphNode aerialwayGroup(scenegraph::SceneGraphNodeType::Group);
	aerialwayGroup.setName("Aerialway");
	const int aerialwayGroupId = sceneGraph.emplace(core::move(aerialwayGroup));

	scenegraph::SceneGraphNode boundaryGroup(scenegraph::SceneGraphNodeType::Group);
	boundaryGroup.setName("Boundary");
	const int boundaryGroupId = sceneGraph.emplace(core::move(boundaryGroup));

	int nodesCreated = 0;
	int elementIdx = 0;
	for (const OSMElement &elem : elements) {
		if (stopExecution() || progress.cancelled()) {
			return false;
		}
		Mesh mesh;
		int parentGroupId = 0;
		if (elem.geometry.size() == 1) {
			const GeomPoint &point = elem.geometry.front();
			const math::Vec2f pos = xz(latLonToLocal(point.lat, point.lon, point.elevation, cs));
			if (cs.radius == 0.0f || math::length2(pos) <= cs.radius * cs.radius) {
				const bool isTree = elem.featureType == FeatureType::Natural && elem.naturalType == "tree";
				const bool detailed = isTree ? treeToVoxels(sceneGraph, elem, cs, naturalGroupId, progress) :
					!collectingInputBounds() && trafficSign(sceneGraph, elem, cs, roadsGroupId);
				if (detailed || (!progress.cancelled() && pointNode(sceneGraph, elem, cs))) {
					++nodesCreated;
				}
			}
			++elementIdx;
			continue;
		}
		const bool building = elem.featureType == FeatureType::Building;
		if (building && cs.radius > 0.0f && !buildingTouchesSelection(elem, cs)) {
			++elementIdx;
			continue;
		}
		float height = 0.0f;
		if (!featureToMesh(elem, cs, mesh, height) || (!building && cs.radius > 0.0f && !clip.clip(mesh, height, progress))) {
			++elementIdx;
			continue;
		}

		switch (elem.featureType) {
		case FeatureType::Building:
			parentGroupId = buildingsGroupId;
			break;
		case FeatureType::Highway:
			parentGroupId = roadsGroupId;
			break;
		case FeatureType::Railway:
			parentGroupId = railwayGroupId;
			break;
		case FeatureType::Natural:
			parentGroupId = naturalGroupId;
			break;
		case FeatureType::Water:
			parentGroupId = waterGroupId;
			break;
		case FeatureType::LandUse:
			parentGroupId = landuseGroupId;
			break;
		case FeatureType::Leisure:
			parentGroupId = leisureGroupId;
			break;
		case FeatureType::Amenity:
			parentGroupId = amenityGroupId;
			break;
		case FeatureType::Aeroway:
			parentGroupId = aerowayGroupId;
			break;
		case FeatureType::Aerialway:
			parentGroupId = aerialwayGroupId;
			break;
		case FeatureType::Boundary:
			parentGroupId = boundaryGroupId;
			break;
		default:
			++elementIdx;
			continue;
		}

		core::ProgressRange elementRange(featuresProgress,
										 (float)elementIdx / (float)elements.size(),
										 (float)(elementIdx + 1) / (float)elements.size());
		const bool markRoad = !collectingInputBounds() && elem.featureType == FeatureType::Highway;
		math::Vec3f roadScale(1.0f);
		if (markRoad) {
			math::Vec3f mins, maxs;
			mesh.calculateAABB(mins, maxs);
			roadScale = getInputScale(mins, maxs);
		}
		const int nodeId = importMesh(elem.name, sceneGraph, core::move(mesh), parentGroupId, true, &elementRange, true);
		if (progress.cancelled()) {
			return false;
		}
		if (nodeId != InvalidNodeId) {
			scenegraph::SceneGraphNode &node = sceneGraph.node(nodeId);
			elem.applyProperties(node);
			if (markRoad) {
				paintRoad(sceneGraph, node, elem, cs, crossings, roadScale, progress);
			}
			if (elem.featureType == FeatureType::Water) {
				carveWaterFootprint(*groundVolume, sceneGraph, node, progress);
			}
			if (merge) {
				switch (elem.featureType) {
				case FeatureType::Highway:
					terrainLayers[estimateRoadHalfWidth(elem.highwayType) <= 1.0f ? Paths : Roads].push_back(nodeId);
					break;
				case FeatureType::Water:
					terrainLayers[Water].push_back(nodeId);
					break;
				case FeatureType::Railway:
					terrainLayers[Rails].push_back(nodeId);
					break;
				case FeatureType::Aeroway:
				case FeatureType::LandUse:
				case FeatureType::Leisure:
				case FeatureType::Natural:
					terrainLayers[Land].push_back(nodeId);
					break;
				default:
					break;
				}
			}
			++nodesCreated;
		}

		++elementIdx;
		ctx.setProgressText("voxelizing OSM features");
		featuresProgress.setProgress((float)elementIdx / (float)elements.size());
	}

	core::ProgressRange terrainProgress(progress, 0.9f, 1.0f);
	if (merge && !mergeTerrain(sceneGraph, terrainLayers, TerrainLayerCount, terrainProgress)) {
		return false;
	}

	// Remove empty groups
	const int groupIds[] = {buildingsGroupId, roadsGroupId,		naturalGroupId, waterGroupId,
							landuseGroupId,	  railwayGroupId,	leisureGroupId, amenityGroupId,
							aerowayGroupId,	  aerialwayGroupId, boundaryGroupId};
	for (int groupId : groupIds) {
		if (sceneGraph.node(groupId).children().empty()) {
			sceneGraph.removeNode(groupId, false);
		}
	}

	if (nodesCreated == 0) {
		Log::error("OSM: No voxel nodes created from %d features", (int)elements.size());
		return false;
	}

	Log::info("OSM: Created %d voxel nodes from %d features", nodesCreated, (int)elements.size());
	return true;
}

} // namespace voxelformat
