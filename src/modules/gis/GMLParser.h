/**
 * @file
 */

#pragma once

#include "core/String.h"
#include "core/collection/DynamicArray.h"
#include "math/Vec3d.h"
#include "math/Vec3f.h"

namespace tinyxml2 {
class XMLElement;
}

namespace gis {

class GMLParser {
public:
	// Surface types for color assignment
	enum class SurfaceType : uint8_t { Unknown, Wall, Roof, Ground, LandUse, Vegetation, Water, Terrain, Road, Bridge };

	struct GMLPolygon {
		core::DynamicArray<math::Vec3f> vertices;
		core::String id;
		SurfaceType surfaceType = SurfaceType::Unknown;
	};

	// Represents a single city object (building, bridge, etc.) with its own polygons
	struct CityObject {
		core::String name;
		core::String type;
		core::DynamicArray<GMLPolygon> polygons;
		math::Vec3d offset{0.0}; // envelope offset used during parsing
	};

	static bool intersects(const CityObject &object, const math::Vec3d &mins, const math::Vec3d &maxs);
	static bool parseRegionFilter(const core::String &regionStr, math::Vec3d &mins, math::Vec3d &maxs);

private:
	static SurfaceType surfaceTypeFromName(const char *name);

	// Parse a space-separated list of coordinates (3 doubles per vertex by default)
	bool parsePosList(const char *posData, core::DynamicArray<math::Vec3f> &vertices, const math::Vec3d &offset,
					  int srsDimension = 3) const;
	// Parse the deprecated gml:coordinates element (cs/ts/decimal separators)
	bool parseCoordinatesElement(const tinyxml2::XMLElement *coordsElement, core::DynamicArray<math::Vec3f> &vertices,
								 const math::Vec3d &offset) const;
	bool parseLinearRing(const tinyxml2::XMLElement *linearRing, GMLPolygon &polygon, const math::Vec3d &offset) const;
	// Parse a gml:Polygon (exterior + optional interior rings)
	bool parsePolygon(const tinyxml2::XMLElement *polygonElement, core::DynamicArray<GMLPolygon> &polygons,
					  const math::Vec3d &offset, SurfaceType surfaceType) const;
	bool parseMultiSurface(const tinyxml2::XMLElement *multiSurface, core::DynamicArray<GMLPolygon> &polygons,
						   const math::Vec3d &offset, SurfaceType surfaceType) const;
	bool parseMultiGeometry(const tinyxml2::XMLElement *multiGeometry, core::DynamicArray<GMLPolygon> &polygons,
							const math::Vec3d &offset, SurfaceType surfaceType) const;
	bool parseAnyGeometry(const tinyxml2::XMLElement *parent, core::DynamicArray<GMLPolygon> &polygons,
						  const math::Vec3d &offset, SurfaceType surfaceType) const;
	bool parseCityGMLBoundedBy(const tinyxml2::XMLElement *boundedBy, core::DynamicArray<GMLPolygon> &polygons,
							   const math::Vec3d &offset) const;
	bool parseBuilding(const tinyxml2::XMLElement *building, core::DynamicArray<GMLPolygon> &polygons,
					   const math::Vec3d &offset) const;
	bool parseLandUse(const tinyxml2::XMLElement *landUse, core::DynamicArray<GMLPolygon> &polygons,
					  const math::Vec3d &offset) const;
	bool parseReliefFeature(const tinyxml2::XMLElement *relief, core::DynamicArray<GMLPolygon> &polygons,
							const math::Vec3d &offset) const;
	bool parseVegetation(const tinyxml2::XMLElement *vegetation, core::DynamicArray<GMLPolygon> &polygons,
						 const math::Vec3d &offset) const;
	bool parseWaterBody(const tinyxml2::XMLElement *waterBody, core::DynamicArray<GMLPolygon> &polygons,
						const math::Vec3d &offset) const;
	bool parseTransportation(const tinyxml2::XMLElement *transportation, core::DynamicArray<GMLPolygon> &polygons,
							 const math::Vec3d &offset) const;
	bool parseBridge(const tinyxml2::XMLElement *bridge, core::DynamicArray<GMLPolygon> &polygons,
					 const math::Vec3d &offset) const;
	bool parseGenericCityObject(const tinyxml2::XMLElement *obj, core::DynamicArray<GMLPolygon> &polygons,
								const math::Vec3d &offset) const;
	bool parseEnvelope(const tinyxml2::XMLElement *envelope, math::Vec3d &lowerCorner, math::Vec3d &upperCorner) const;
	static core::String getObjectName(const tinyxml2::XMLElement *element, const char *typeName);
	bool parseCityModel(const tinyxml2::XMLElement *cityModel, core::DynamicArray<CityObject> &objects,
						const core::String &regionFilter) const;
public:
	bool parseXMLFile(const core::String &content, core::DynamicArray<CityObject> &objects,
						const core::String &regionFilter) const;


private:
	static int getSrsDimension(const tinyxml2::XMLElement *element);

	// Helper to find child element with namespace prefix
	static const tinyxml2::XMLElement *findChildElement(const tinyxml2::XMLElement *parent, const char *localName);
	static const tinyxml2::XMLElement *findNextSiblingElement(const tinyxml2::XMLElement *element,
															  const char *localName);

};

} // namespace gis
