/**
 * @file
 */

#include "GMLParser.h"
#include "core/Log.h"
#include "core/TraceScoped.h"
#include "math/Scalar.h"
#include "core/StringUtil.h"
#include "tinyxml2.h"
#include <SDL3/SDL_stdinc.h>

namespace gis {

// Helper function to match element names with optional namespace prefix
static bool matchElementName(const char *fullName, const char *localName) {
	if (fullName == nullptr || localName == nullptr) {
		return false;
	}
	// Check for exact match
	if (SDL_strcmp(fullName, localName) == 0) {
		return true;
	}
	// Check for namespace:localName pattern
	const char *colon = SDL_strchr(fullName, ':');
	if (colon != nullptr) {
		return SDL_strcmp(colon + 1, localName) == 0;
	}
	return false;
}

const tinyxml2::XMLElement *GMLParser::findChildElement(const tinyxml2::XMLElement *parent, const char *localName) {
	if (parent == nullptr) {
		return nullptr;
	}
	for (const tinyxml2::XMLElement *child = parent->FirstChildElement(); child != nullptr;
		 child = child->NextSiblingElement()) {
		if (matchElementName(child->Name(), localName)) {
			return child;
		}
	}
	return nullptr;
}

const tinyxml2::XMLElement *GMLParser::findNextSiblingElement(const tinyxml2::XMLElement *element,
															  const char *localName) {
	if (element == nullptr) {
		return nullptr;
	}
	for (const tinyxml2::XMLElement *sibling = element->NextSiblingElement(); sibling != nullptr;
		 sibling = sibling->NextSiblingElement()) {
		if (matchElementName(sibling->Name(), localName)) {
			return sibling;
		}
	}
	return nullptr;
}

static int parseDoubles(const char *text, double *values, int count) {
	if (text == nullptr) {
		return 0;
	}
	const char *ptr = text;
	int parsed = 0;
	for (int i = 0; i < count; ++i) {
		while (*ptr == ' ' || *ptr == '\t' || *ptr == '\n' || *ptr == '\r') {
			++ptr;
		}
		if (*ptr == '\0') {
			break;
		}
		char *endPtr = nullptr;
		values[i] = SDL_strtod(ptr, &endPtr);
		if (endPtr == ptr) {
			break;
		}
		ptr = endPtr;
		++parsed;
	}
	return parsed;
}

int GMLParser::getSrsDimension(const tinyxml2::XMLElement *element) {
	if (element == nullptr) {
		return 3;
	}
	int dim = element->IntAttribute("srsDimension", 0);
	if (dim >= 2 && dim <= 3) {
		return dim;
	}
	// Walk up to find srsDimension on a parent element
	const tinyxml2::XMLElement *parent = element->Parent() ? element->Parent()->ToElement() : nullptr;
	while (parent != nullptr) {
		dim = parent->IntAttribute("srsDimension", 0);
		if (dim >= 2 && dim <= 3) {
			return dim;
		}
		parent = parent->Parent() ? parent->Parent()->ToElement() : nullptr;
	}
	return 3; // default to 3D
}

bool GMLParser::parsePosList(const char *posData, core::DynamicArray<math::Vec3f> &vertices, const math::Vec3d &offset,
							 int srsDimension) const {
	if (posData == nullptr) {
		return false;
	}

	const char *ptr = posData;
	while (*ptr) {
		// Skip whitespace
		while (*ptr == ' ' || *ptr == '\t' || *ptr == '\n' || *ptr == '\r') {
			++ptr;
		}
		if (*ptr == '\0') {
			break;
		}

		char *endPtr = nullptr;
		double x = SDL_strtod(ptr, &endPtr);
		if (endPtr == ptr) {
			break;
		}
		ptr = endPtr;

		while (*ptr == ' ' || *ptr == '\t' || *ptr == '\n' || *ptr == '\r') {
			++ptr;
		}
		double y = SDL_strtod(ptr, &endPtr);
		if (endPtr == ptr) {
			Log::error("Failed to parse y coordinate");
			return false;
		}
		ptr = endPtr;

		double z = 0.0;
		if (srsDimension >= 3) {
			while (*ptr == ' ' || *ptr == '\t' || *ptr == '\n' || *ptr == '\r') {
				++ptr;
			}
			z = SDL_strtod(ptr, &endPtr);
			if (endPtr == ptr) {
				Log::error("Failed to parse z coordinate");
				return false;
			}
			ptr = endPtr;
		}

		// GML uses geographic coordinates, apply offset to normalize
		// Swap Y and Z for proper orientation (GML: X=east, Y=north, Z=up -> our: X, Z, Y)
		const math::Vec3f vertex((float)(x - offset.x), (float)(y - offset.y), (float)(z - offset.z));
		vertices.push_back(vertex);
	}
	return true;
}

bool GMLParser::parseCoordinatesElement(const tinyxml2::XMLElement *coordsElement,
										core::DynamicArray<math::Vec3f> &vertices, const math::Vec3d &offset) const {
	if (coordsElement == nullptr) {
		return false;
	}
	const char *text = coordsElement->GetText();
	if (text == nullptr) {
		return false;
	}

	// Per GML XSD CoordinatesType: cs (coordinate separator) defaults to ",",
	// ts (tuple separator) defaults to " ", decimal defaults to "."
	const char *csAttr = coordsElement->Attribute("cs");
	const char *tsAttr = coordsElement->Attribute("ts");
	const char cs = (csAttr && csAttr[0]) ? csAttr[0] : ',';
	const char ts = (tsAttr && tsAttr[0]) ? tsAttr[0] : ' ';

	const char *ptr = text;
	while (*ptr) {
		// Skip whitespace/tuple separators
		while (*ptr == ' ' || *ptr == '\t' || *ptr == '\n' || *ptr == '\r' || *ptr == ts) {
			++ptr;
		}
		if (*ptr == '\0') {
			break;
		}

		char *endPtr = nullptr;
		double x = SDL_strtod(ptr, &endPtr);
		if (endPtr == ptr) {
			break;
		}
		ptr = endPtr;
		if (*ptr == cs) {
			++ptr;
		}

		double y = SDL_strtod(ptr, &endPtr);
		if (endPtr == ptr) {
			return false;
		}
		ptr = endPtr;

		double z = 0.0;
		if (*ptr == cs) {
			++ptr;
			z = SDL_strtod(ptr, &endPtr);
			if (endPtr == ptr) {
				return false;
			}
			ptr = endPtr;
		}

		const math::Vec3f vertex((float)(x - offset.x), (float)(y - offset.y), (float)(z - offset.z));
		vertices.push_back(vertex);
	}
	return true;
}

bool GMLParser::parseLinearRing(const tinyxml2::XMLElement *linearRing, GMLPolygon &polygon,
								const math::Vec3d &offset) const {
	if (linearRing == nullptr) {
		return false;
	}

	// Per GML XSD, LinearRing content is a choice of:
	// 1. A sequence of pos or pointProperty elements (minOccurs=4)
	// 2. A single posList element
	// 3. A single coordinates element (deprecated)
	// 4. A sequence of coord elements (deprecated GML2)

	// Try posList first (most common in modern GML)
	const tinyxml2::XMLElement *posList = findChildElement(linearRing, "posList");
	if (posList != nullptr) {
		const char *text = posList->GetText();
		if (text != nullptr) {
			const int dim = getSrsDimension(posList);
			parsePosList(text, polygon.vertices, offset, dim);
		}
	}

	// Try individual pos elements
	for (const tinyxml2::XMLElement *pos = findChildElement(linearRing, "pos"); pos != nullptr;
		 pos = findNextSiblingElement(pos, "pos")) {
		const char *text = pos->GetText();
		if (text != nullptr) {
			const int dim = getSrsDimension(pos);
			parsePosList(text, polygon.vertices, offset, dim);
		}
	}

	// Try deprecated coordinates element
	const tinyxml2::XMLElement *coords = findChildElement(linearRing, "coordinates");
	if (coords != nullptr) {
		parseCoordinatesElement(coords, polygon.vertices, offset);
	}

	return !polygon.vertices.empty();
}

bool GMLParser::parsePolygon(const tinyxml2::XMLElement *polygonElement, core::DynamicArray<GMLPolygon> &polygons,
							 const math::Vec3d &offset, SurfaceType surfaceType) const {
	core_trace_scoped(ParsePolygon);
	if (polygonElement == nullptr) {
		return false;
	}

	// Get polygon ID if available (per XSD: gml:id attribute from AbstractGMLType)
	const char *id = polygonElement->Attribute("gml:id");
	if (id == nullptr) {
		id = polygonElement->Attribute("id");
	}

	// Per GML XSD PolygonType: exterior (0..1) + interior (0..*)
	const tinyxml2::XMLElement *exterior = findChildElement(polygonElement, "exterior");
	if (exterior == nullptr) {
		// Also check deprecated outerBoundaryIs (GML2 backward compat)
		exterior = findChildElement(polygonElement, "outerBoundaryIs");
	}
	if (exterior == nullptr) {
		return false;
	}

	const tinyxml2::XMLElement *linearRing = findChildElement(exterior, "LinearRing");
	if (linearRing == nullptr) {
		return false;
	}

	GMLPolygon polygon;
	polygon.surfaceType = surfaceType;
	if (id != nullptr) {
		polygon.id = id;
	}
	if (!parseLinearRing(linearRing, polygon, offset)) {
		return false;
	}
	polygons.emplace_back(core::move(polygon));

	// Parse interior rings (holes) - each becomes a separate polygon for triangulation
	for (const tinyxml2::XMLElement *interior = findChildElement(polygonElement, "interior"); interior != nullptr;
		 interior = findNextSiblingElement(interior, "interior")) {
		const tinyxml2::XMLElement *innerRing = findChildElement(interior, "LinearRing");
		if (innerRing != nullptr) {
			GMLPolygon holePolygon;
			holePolygon.surfaceType = surfaceType;
			if (parseLinearRing(innerRing, holePolygon, offset)) {
				polygons.emplace_back(core::move(holePolygon));
			}
		}
	}

	// Also check deprecated innerBoundaryIs (GML2 backward compat)
	for (const tinyxml2::XMLElement *innerBoundary = findChildElement(polygonElement, "innerBoundaryIs");
		 innerBoundary != nullptr; innerBoundary = findNextSiblingElement(innerBoundary, "innerBoundaryIs")) {
		const tinyxml2::XMLElement *innerRing = findChildElement(innerBoundary, "LinearRing");
		if (innerRing != nullptr) {
			GMLPolygon holePolygon;
			holePolygon.surfaceType = surfaceType;
			if (parseLinearRing(innerRing, holePolygon, offset)) {
				polygons.emplace_back(core::move(holePolygon));
			}
		}
	}

	return true;
}

bool GMLParser::parseMultiSurface(const tinyxml2::XMLElement *multiSurface, core::DynamicArray<GMLPolygon> &polygons,
								  const math::Vec3d &offset, SurfaceType surfaceType) const {
	core_trace_scoped(ParseMultiSurface);
	if (multiSurface == nullptr) {
		return false;
	}

	// Iterate through surfaceMember elements (per XSD: MultiSurfaceType)
	for (const tinyxml2::XMLElement *surfaceMember = findChildElement(multiSurface, "surfaceMember");
		 surfaceMember != nullptr; surfaceMember = findNextSiblingElement(surfaceMember, "surfaceMember")) {

		const tinyxml2::XMLElement *polygonElement = findChildElement(surfaceMember, "Polygon");
		if (polygonElement != nullptr) {
			parsePolygon(polygonElement, polygons, offset, surfaceType);
		}

		// Also check for CompositeSurface inside surfaceMember
		const tinyxml2::XMLElement *compSurface = findChildElement(surfaceMember, "CompositeSurface");
		if (compSurface != nullptr) {
			for (const tinyxml2::XMLElement *innerMember = findChildElement(compSurface, "surfaceMember");
				 innerMember != nullptr; innerMember = findNextSiblingElement(innerMember, "surfaceMember")) {
				const tinyxml2::XMLElement *innerPoly = findChildElement(innerMember, "Polygon");
				if (innerPoly != nullptr) {
					parsePolygon(innerPoly, polygons, offset, surfaceType);
				}
			}
		}
	}

	// Per XSD: surfaceMembers is the array property (SurfaceArrayPropertyType)
	const tinyxml2::XMLElement *surfaceMembers = findChildElement(multiSurface, "surfaceMembers");
	if (surfaceMembers != nullptr) {
		for (const tinyxml2::XMLElement *polygonElement = findChildElement(surfaceMembers, "Polygon");
			 polygonElement != nullptr; polygonElement = findNextSiblingElement(polygonElement, "Polygon")) {
			parsePolygon(polygonElement, polygons, offset, surfaceType);
		}
	}

	return !polygons.empty();
}

GMLParser::SurfaceType GMLParser::surfaceTypeFromName(const char *name) {
	if (SDL_strcmp(name, "WallSurface") == 0) {
		return SurfaceType::Wall;
	} else if (SDL_strcmp(name, "RoofSurface") == 0) {
		return SurfaceType::Roof;
	} else if (SDL_strcmp(name, "GroundSurface") == 0) {
		return SurfaceType::Ground;
	}
	return SurfaceType::Unknown;
}

bool GMLParser::parseCityGMLBoundedBy(const tinyxml2::XMLElement *boundedBy, core::DynamicArray<GMLPolygon> &polygons,
									  const math::Vec3d &offset) const {
	if (boundedBy == nullptr) {
		return false;
	}

	// Look for different surface types: WallSurface, RoofSurface, GroundSurface
	const char *surfaceTypes[] = {"WallSurface", "RoofSurface", "GroundSurface"};

	for (const char *surfaceTypeName : surfaceTypes) {
		const tinyxml2::XMLElement *surface = findChildElement(boundedBy, surfaceTypeName);
		if (surface == nullptr) {
			continue;
		}

		const SurfaceType surfaceType = surfaceTypeFromName(surfaceTypeName);

		// Try lod2MultiSurface first
		const tinyxml2::XMLElement *lodMultiSurface = findChildElement(surface, "lod2MultiSurface");
		if (lodMultiSurface == nullptr) {
			// Try lod1MultiSurface
			lodMultiSurface = findChildElement(surface, "lod1MultiSurface");
		}

		if (lodMultiSurface != nullptr) {
			const tinyxml2::XMLElement *gmlMultiSurface = findChildElement(lodMultiSurface, "MultiSurface");
			if (gmlMultiSurface != nullptr) {
				parseMultiSurface(gmlMultiSurface, polygons, offset, surfaceType);
			}
		}
	}

	return !polygons.empty();
}

bool GMLParser::parseBuilding(const tinyxml2::XMLElement *building, core::DynamicArray<GMLPolygon> &polygons,
							  const math::Vec3d &offset) const {
	if (building == nullptr) {
		return false;
	}

	const char *buildingId = building->Attribute("gml:id");
	if (buildingId == nullptr) {
		buildingId = building->Attribute("id");
	}
	if (buildingId != nullptr) {
		Log::debug("Parsing building: %s", buildingId);
	}

	// Parse all CityGML boundedBy elements within this building
	for (const tinyxml2::XMLElement *boundedBy = findChildElement(building, "boundedBy"); boundedBy != nullptr;
		 boundedBy = findNextSiblingElement(boundedBy, "boundedBy")) {
		parseCityGMLBoundedBy(boundedBy, polygons, offset);
	}

	// Parse any direct geometry on the building (e.g. lod1Solid, lod2MultiSurface etc.)
	parseAnyGeometry(building, polygons, offset, SurfaceType::Unknown);

	// Also look for building parts
	for (const tinyxml2::XMLElement *buildingPart = findChildElement(building, "consistsOfBuildingPart");
		 buildingPart != nullptr; buildingPart = findNextSiblingElement(buildingPart, "consistsOfBuildingPart")) {

		const tinyxml2::XMLElement *innerPart = findChildElement(buildingPart, "BuildingPart");
		if (innerPart != nullptr) {
			parseBuilding(innerPart, polygons, offset);
		}
	}

	return !polygons.empty();
}

// Parse a gml:MultiGeometry element (per XSD: MultiGeometryType has geometryMember/geometryMembers)
bool GMLParser::parseMultiGeometry(const tinyxml2::XMLElement *multiGeometry, core::DynamicArray<GMLPolygon> &polygons,
								   const math::Vec3d &offset, SurfaceType surfaceType) const {
	core_trace_scoped(ParseMultiGeometry);
	if (multiGeometry == nullptr) {
		return false;
	}

	const size_t initialCount = polygons.size();

	// Per XSD: geometryMember elements (GeometryPropertyType)
	for (const tinyxml2::XMLElement *member = findChildElement(multiGeometry, "geometryMember"); member != nullptr;
		 member = findNextSiblingElement(member, "geometryMember")) {

		const tinyxml2::XMLElement *polygon = findChildElement(member, "Polygon");
		if (polygon != nullptr) {
			parsePolygon(polygon, polygons, offset, surfaceType);
			continue;
		}

		const tinyxml2::XMLElement *multiSurface = findChildElement(member, "MultiSurface");
		if (multiSurface != nullptr) {
			parseMultiSurface(multiSurface, polygons, offset, surfaceType);
			continue;
		}

		const tinyxml2::XMLElement *compSurface = findChildElement(member, "CompositeSurface");
		if (compSurface != nullptr) {
			for (const tinyxml2::XMLElement *surfaceMember = findChildElement(compSurface, "surfaceMember");
				 surfaceMember != nullptr; surfaceMember = findNextSiblingElement(surfaceMember, "surfaceMember")) {
				const tinyxml2::XMLElement *poly = findChildElement(surfaceMember, "Polygon");
				if (poly != nullptr) {
					parsePolygon(poly, polygons, offset, surfaceType);
				}
			}
			continue;
		}

		// Nested MultiGeometry
		const tinyxml2::XMLElement *nested = findChildElement(member, "MultiGeometry");
		if (nested != nullptr) {
			parseMultiGeometry(nested, polygons, offset, surfaceType);
			continue;
		}
	}

	// Per XSD: geometryMembers array property (GeometryArrayPropertyType)
	const tinyxml2::XMLElement *members = findChildElement(multiGeometry, "geometryMembers");
	if (members != nullptr) {
		for (const tinyxml2::XMLElement *child = members->FirstChildElement(); child != nullptr;
			 child = child->NextSiblingElement()) {
			if (matchElementName(child->Name(), "Polygon")) {
				parsePolygon(child, polygons, offset, surfaceType);
			} else if (matchElementName(child->Name(), "MultiSurface")) {
				parseMultiSurface(child, polygons, offset, surfaceType);
			}
		}
	}

	return polygons.size() > initialCount;
}

// Helper to find and parse any geometry element (MultiSurface, MultiGeometry, CompositeSurface, Solid, etc.)
bool GMLParser::parseAnyGeometry(const tinyxml2::XMLElement *parent, core::DynamicArray<GMLPolygon> &polygons,
								 const math::Vec3d &offset, SurfaceType surfaceType) const {
	core_trace_scoped(ParseAnyGeometry);
	if (parent == nullptr) {
		return false;
	}

	const size_t initialCount = polygons.size();

	// Try lod0 through lod4 in order of preference (highest detail first)
	const char *lodPrefixes[] = {"lod4", "lod3", "lod2", "lod1", "lod0"};
	const char *geometryTypes[] = {"MultiSurface", "Solid", "Geometry", "MultiCurve", "Surface"};

	for (const char *prefix : lodPrefixes) {
		for (const char *geomType : geometryTypes) {
			core::String lodName = core::String(prefix) + geomType;
			const tinyxml2::XMLElement *lodElement = findChildElement(parent, lodName.c_str());
			if (lodElement == nullptr) {
				continue;
			}

			Log::debug("parseAnyGeometry: found lod element '%s'", lodName.c_str());

			// MultiSurface inside LOD element
			const tinyxml2::XMLElement *multiSurface = findChildElement(lodElement, "MultiSurface");
			if (multiSurface != nullptr) {
				parseMultiSurface(multiSurface, polygons, offset, surfaceType);
			}

			// MultiGeometry inside LOD element (per XSD MultiGeometryType)
			const tinyxml2::XMLElement *multiGeometry = findChildElement(lodElement, "MultiGeometry");
			if (multiGeometry != nullptr) {
				parseMultiGeometry(multiGeometry, polygons, offset, surfaceType);
			}

			// Solid: per XSD, exterior contains Shell/CompositeSurface with surfaceMembers
			const tinyxml2::XMLElement *solid = findChildElement(lodElement, "Solid");
			if (solid != nullptr) {
				const tinyxml2::XMLElement *exterior = findChildElement(solid, "exterior");
				if (exterior != nullptr) {
					const tinyxml2::XMLElement *shell = findChildElement(exterior, "Shell");
					if (shell == nullptr) {
						shell = findChildElement(exterior, "CompositeSurface");
					}
					if (shell != nullptr) {
						for (const tinyxml2::XMLElement *surfaceMember = findChildElement(shell, "surfaceMember");
							 surfaceMember != nullptr;
							 surfaceMember = findNextSiblingElement(surfaceMember, "surfaceMember")) {
							const tinyxml2::XMLElement *polygonEl = findChildElement(surfaceMember, "Polygon");
							if (polygonEl != nullptr) {
								parsePolygon(polygonEl, polygons, offset, surfaceType);
							}
						}
					}
				}
			}

			// Direct CompositeSurface
			const tinyxml2::XMLElement *compSurface = findChildElement(lodElement, "CompositeSurface");
			if (compSurface != nullptr) {
				for (const tinyxml2::XMLElement *surfaceMember = findChildElement(compSurface, "surfaceMember");
					 surfaceMember != nullptr; surfaceMember = findNextSiblingElement(surfaceMember, "surfaceMember")) {
					const tinyxml2::XMLElement *polygonEl = findChildElement(surfaceMember, "Polygon");
					if (polygonEl != nullptr) {
						parsePolygon(polygonEl, polygons, offset, surfaceType);
					}
				}
			}

			// Direct Polygon inside the lod element
			const tinyxml2::XMLElement *directPolygon = findChildElement(lodElement, "Polygon");
			if (directPolygon != nullptr) {
				parsePolygon(directPolygon, polygons, offset, surfaceType);
			}
		}
	}

	return polygons.size() > initialCount;
}

bool GMLParser::parseLandUse(const tinyxml2::XMLElement *landUse, core::DynamicArray<GMLPolygon> &polygons,
							 const math::Vec3d &offset) const {
	if (landUse == nullptr) {
		return false;
	}

	const char *id = landUse->Attribute("gml:id");
	if (id == nullptr) {
		id = landUse->Attribute("id");
	}
	if (id != nullptr) {
		Log::debug("Parsing land use: %s", id);
	}

	parseAnyGeometry(landUse, polygons, offset, SurfaceType::LandUse);

	return !polygons.empty();
}

bool GMLParser::parseReliefFeature(const tinyxml2::XMLElement *relief, core::DynamicArray<GMLPolygon> &polygons,
								   const math::Vec3d &offset) const {
	if (relief == nullptr) {
		return false;
	}

	const char *id = relief->Attribute("gml:id");
	if (id == nullptr) {
		id = relief->Attribute("id");
	}
	if (id != nullptr) {
		Log::debug("Parsing relief feature: %s", id);
	}

	// Look for reliefComponent containing TINRelief
	for (const tinyxml2::XMLElement *component = findChildElement(relief, "reliefComponent"); component != nullptr;
		 component = findNextSiblingElement(component, "reliefComponent")) {

		const tinyxml2::XMLElement *tinRelief = findChildElement(component, "TINRelief");
		if (tinRelief != nullptr) {
			// TINRelief contains tin element with TriangulatedSurface
			const tinyxml2::XMLElement *tin = findChildElement(tinRelief, "tin");
			if (tin != nullptr) {
				const tinyxml2::XMLElement *triSurface = findChildElement(tin, "TriangulatedSurface");
				if (triSurface != nullptr) {
					// TriangulatedSurface contains trianglePatches with Triangle elements
					const tinyxml2::XMLElement *patches = findChildElement(triSurface, "trianglePatches");
					if (patches == nullptr) {
						patches = findChildElement(triSurface, "patches");
					}
					if (patches != nullptr) {
						for (const tinyxml2::XMLElement *triangle = findChildElement(patches, "Triangle");
							 triangle != nullptr; triangle = findNextSiblingElement(triangle, "Triangle")) {
							// Each Triangle has an exterior with LinearRing
							GMLPolygon polygon;
							polygon.surfaceType = SurfaceType::Terrain;
							const tinyxml2::XMLElement *exterior = findChildElement(triangle, "exterior");
							if (exterior != nullptr) {
								const tinyxml2::XMLElement *ring = findChildElement(exterior, "LinearRing");
								if (ring != nullptr && parseLinearRing(ring, polygon, offset)) {
									polygons.emplace_back(core::move(polygon));
								}
							}
						}
					}
				}
			}
		}
	}

	return !polygons.empty();
}

bool GMLParser::parseVegetation(const tinyxml2::XMLElement *vegetation, core::DynamicArray<GMLPolygon> &polygons,
								const math::Vec3d &offset) const {
	if (vegetation == nullptr) {
		return false;
	}

	const char *id = vegetation->Attribute("gml:id");
	if (id == nullptr) {
		id = vegetation->Attribute("id");
	}
	if (id != nullptr) {
		Log::debug("Parsing vegetation: %s", id);
	}

	parseAnyGeometry(vegetation, polygons, offset, SurfaceType::Vegetation);

	return !polygons.empty();
}

bool GMLParser::parseWaterBody(const tinyxml2::XMLElement *waterBody, core::DynamicArray<GMLPolygon> &polygons,
							   const math::Vec3d &offset) const {
	if (waterBody == nullptr) {
		return false;
	}

	const char *id = waterBody->Attribute("gml:id");
	if (id == nullptr) {
		id = waterBody->Attribute("id");
	}
	if (id != nullptr) {
		Log::debug("Parsing water body: %s", id);
	}

	parseAnyGeometry(waterBody, polygons, offset, SurfaceType::Water);

	// WaterBody also has boundedBy with WaterSurface, WaterGroundSurface, etc.
	for (const tinyxml2::XMLElement *boundedBy = findChildElement(waterBody, "boundedBy"); boundedBy != nullptr;
		 boundedBy = findNextSiblingElement(boundedBy, "boundedBy")) {

		const char *surfaceTypes[] = {"WaterSurface", "WaterGroundSurface", "WaterClosureSurface"};
		for (const char *surfaceTypeName : surfaceTypes) {
			const tinyxml2::XMLElement *surface = findChildElement(boundedBy, surfaceTypeName);
			if (surface != nullptr) {
				parseAnyGeometry(surface, polygons, offset, SurfaceType::Water);
			}
		}
	}

	return !polygons.empty();
}

bool GMLParser::parseTransportation(const tinyxml2::XMLElement *transportation,
									core::DynamicArray<GMLPolygon> &polygons, const math::Vec3d &offset) const {
	if (transportation == nullptr) {
		return false;
	}

	const char *id = transportation->Attribute("gml:id");
	if (id == nullptr) {
		id = transportation->Attribute("id");
	}
	if (id != nullptr) {
		Log::debug("Parsing transportation: %s", id);
	}

	parseAnyGeometry(transportation, polygons, offset, SurfaceType::Road);

	// Transportation also uses TrafficArea and AuxiliaryTrafficArea
	const char *areaTypes[] = {"trafficArea", "auxiliaryTrafficArea"};
	for (const char *areaType : areaTypes) {
		for (const tinyxml2::XMLElement *area = findChildElement(transportation, areaType); area != nullptr;
			 area = findNextSiblingElement(area, areaType)) {
			const tinyxml2::XMLElement *trafficArea = findChildElement(area, "TrafficArea");
			if (trafficArea == nullptr) {
				trafficArea = findChildElement(area, "AuxiliaryTrafficArea");
			}
			if (trafficArea != nullptr) {
				parseAnyGeometry(trafficArea, polygons, offset, SurfaceType::Road);
			}
		}
	}

	return !polygons.empty();
}

bool GMLParser::parseBridge(const tinyxml2::XMLElement *bridge, core::DynamicArray<GMLPolygon> &polygons,
							const math::Vec3d &offset) const {
	if (bridge == nullptr) {
		return false;
	}

	const char *id = bridge->Attribute("gml:id");
	if (id == nullptr) {
		id = bridge->Attribute("id");
	}
	if (id != nullptr) {
		Log::debug("Parsing bridge: %s", id);
	}

	// Direct geometry on the bridge itself
	parseAnyGeometry(bridge, polygons, offset, SurfaceType::Bridge);

	// Parse outerBridgeConstruction elements (CityGML bridge module)
	for (const tinyxml2::XMLElement *construction = findChildElement(bridge, "outerBridgeConstruction");
		 construction != nullptr; construction = findNextSiblingElement(construction, "outerBridgeConstruction")) {
		const tinyxml2::XMLElement *element = findChildElement(construction, "BridgeConstructionElement");
		if (element != nullptr) {
			parseAnyGeometry(element, polygons, offset, SurfaceType::Bridge);
		}
	}

	// Parse outerBridgeInstallation elements
	for (const tinyxml2::XMLElement *installation = findChildElement(bridge, "outerBridgeInstallation");
		 installation != nullptr; installation = findNextSiblingElement(installation, "outerBridgeInstallation")) {
		const tinyxml2::XMLElement *element = findChildElement(installation, "BridgeInstallation");
		if (element != nullptr) {
			parseAnyGeometry(element, polygons, offset, SurfaceType::Bridge);
		}
	}

	// Bridges have CityGML boundedBy with surface types
	for (const tinyxml2::XMLElement *boundedBy = findChildElement(bridge, "boundedBy"); boundedBy != nullptr;
		 boundedBy = findNextSiblingElement(boundedBy, "boundedBy")) {
		const char *surfaceTypes[] = {"WallSurface",	   "RoofSurface",		  "GroundSurface",
									  "OuterFloorSurface", "OuterCeilingSurface", "ClosureSurface"};
		for (const char *surfaceTypeName : surfaceTypes) {
			const tinyxml2::XMLElement *surface = findChildElement(boundedBy, surfaceTypeName);
			if (surface != nullptr) {
				parseAnyGeometry(surface, polygons, offset, SurfaceType::Bridge);
			}
		}
	}

	// BridgePart handling (similar to BuildingPart)
	for (const tinyxml2::XMLElement *bridgePart = findChildElement(bridge, "consistsOfBridgePart");
		 bridgePart != nullptr; bridgePart = findNextSiblingElement(bridgePart, "consistsOfBridgePart")) {
		const tinyxml2::XMLElement *innerPart = findChildElement(bridgePart, "BridgePart");
		if (innerPart != nullptr) {
			parseBridge(innerPart, polygons, offset);
		}
	}

	return !polygons.empty();
}

bool GMLParser::parseGenericCityObject(const tinyxml2::XMLElement *obj, core::DynamicArray<GMLPolygon> &polygons,
									   const math::Vec3d &offset) const {
	if (obj == nullptr) {
		return false;
	}

	const char *id = obj->Attribute("gml:id");
	if (id == nullptr) {
		id = obj->Attribute("id");
	}
	if (id != nullptr) {
		Log::debug("Parsing generic city object: %s", id);
	}

	parseAnyGeometry(obj, polygons, offset, SurfaceType::Unknown);

	return !polygons.empty();
}

bool GMLParser::parseEnvelope(const tinyxml2::XMLElement *envelope, math::Vec3d &lowerCorner, math::Vec3d &upperCorner) const {
	if (envelope == nullptr) {
		return false;
	}

	const tinyxml2::XMLElement *lower = findChildElement(envelope, "lowerCorner");
	if (lower == nullptr) {
		return false;
	}
	if (lower->IntAttribute("srcDimension", 3) != 3) {
		Log::error("Unsupported srcDimension on lowerCorner, expected 3");
		return false;
	}
	const char *text = lower->GetText();
	if (text == nullptr) {
		return false;
	}
	parseDoubles(text, &lowerCorner.x, 3);

	const tinyxml2::XMLElement *upper = findChildElement(envelope, "upperCorner");
	if (upper == nullptr) {
		return false;
	}
	if (upper->IntAttribute("srcDimension", 3) != 3) {
		Log::error("Unsupported srcDimension on upperCorner, expected 3");
		return false;
	}
	text = upper->GetText();
	if (text == nullptr) {
		return false;
	}
	parseDoubles(text, &upperCorner.x, 3);

	Log::debug("GML envelope lower corner: %f %f %f", lowerCorner.x, lowerCorner.y, lowerCorner.z);
	Log::debug("GML envelope upper corner: %f %f %f", upperCorner.x, upperCorner.y, upperCorner.z);
	return true;
}

core::String GMLParser::getObjectName(const tinyxml2::XMLElement *element, const char *typeName) {
	if (element == nullptr) {
		return typeName;
	}

	// Try gml:name child element first (per GML AbstractGMLType)
	const tinyxml2::XMLElement *nameElement = findChildElement(element, "name");
	if (nameElement != nullptr && nameElement->GetText() != nullptr) {
		return nameElement->GetText();
	}

	// Try gml:id attribute
	const char *id = element->Attribute("gml:id");
	if (id == nullptr) {
		id = element->Attribute("id");
	}
	if (id != nullptr) {
		return id;
	}

	return typeName;
}

bool GMLParser::parseRegionFilter(const core::String &regionStr, math::Vec3d &mins, math::Vec3d &maxs) {
	if (regionStr.empty()) {
		return false;
	}

	const char *ptr = regionStr.c_str();
	double values[6] = {0.0, 0.0, 0.0, 0.0, 0.0, 0.0};
	if (parseDoubles(ptr, values, 6) != 6) {
		return false;
	}
	mins.x = values[0];
	mins.y = values[1];
	mins.z = values[2];
	maxs.x = values[3];
	maxs.y = values[4];
	maxs.z = values[5];

	// Ensure min <= max
	for (int i = 0; i < 3; ++i) {
		if (mins[i] > maxs[i]) {
			const double tmp = mins[i];
			mins[i] = maxs[i];
			maxs[i] = tmp;
		}
	}

	Log::debug("GML region filter: (%f %f %f) to (%f %f %f)", mins.x, mins.y, mins.z, maxs.x, maxs.y, maxs.z);
	return true;
}

bool GMLParser::intersects(const CityObject &object, const math::Vec3d &mins, const math::Vec3d &maxs) {
	math::Vec3d objectMins(math::MaxDouble), objectMaxs(-math::MaxDouble);
	for (const GMLPolygon &polygon : object.polygons) {
		for (const math::Vec3f &position : polygon.vertices) {
			const math::Vec3d world = object.offset + math::Vec3d(position.x, position.y, position.z);
			objectMins = math::min(objectMins, world);
			objectMaxs = math::max(objectMaxs, world);
		}
	}
	return objectMaxs.x >= mins.x && objectMins.x <= maxs.x &&
		   objectMaxs.y >= mins.y && objectMins.y <= maxs.y &&
		   objectMaxs.z >= mins.z && objectMins.z <= maxs.z;
}

bool GMLParser::parseCityModel(const tinyxml2::XMLElement *cityModel, core::DynamicArray<CityObject> &objects,
						   const core::String &regionFilter) const {
	if (cityModel == nullptr) {
		return false;
	}

	// First, find the envelope to get the offset for coordinate normalization
	math::Vec3d offsetMins(0.0);
	const tinyxml2::XMLElement *boundedBy = findChildElement(cityModel, "boundedBy");
	if (boundedBy != nullptr) {
		const tinyxml2::XMLElement *envelope = findChildElement(boundedBy, "Envelope");
		math::Vec3d offsetMaxs(0.0);
		if (parseEnvelope(envelope, offsetMins, offsetMaxs)) {
			math::Vec3d gmlFilterMins(0.0);
			math::Vec3d gmlFilterMaxs(0.0);
			if (parseRegionFilter(regionFilter, gmlFilterMins, gmlFilterMaxs)) {
				if (offsetMaxs.x < gmlFilterMins.x || offsetMins.x > gmlFilterMaxs.x ||
					offsetMaxs.y < gmlFilterMins.y || offsetMins.y > gmlFilterMaxs.y ||
					offsetMaxs.z < gmlFilterMins.z || offsetMins.z > gmlFilterMaxs.z) {
					Log::debug("CityModel envelope [%i %i %i %i %i %i] does not intersect filter region, skipping [%i %i %i %i %i %i]",
							  (int)offsetMins.x, (int)offsetMins.y, (int)offsetMins.z, (int)offsetMaxs.x, (int)offsetMaxs.y,
							  (int)offsetMaxs.z, (int)gmlFilterMins.x, (int)gmlFilterMins.y, (int)gmlFilterMins.z,
							  (int)gmlFilterMaxs.x, (int)gmlFilterMaxs.y, (int)gmlFilterMaxs.z);
					return false;
				}
			}
		}
	}

	// Dispatch table: element name -> parser function + type label
	struct CityObjectDispatch {
		const char *elementName;
		const char *typeName;
		bool (GMLParser::*parser)(const tinyxml2::XMLElement *, core::DynamicArray<GMLPolygon> &,
								  const math::Vec3d &) const;
	};

	const CityObjectDispatch dispatchers[] = {
		{"Building", "Building", &GMLParser::parseBuilding},
		{"LandUse", "LandUse", &GMLParser::parseLandUse},
		{"ReliefFeature", "ReliefFeature", &GMLParser::parseReliefFeature},
		{"PlantCover", "PlantCover", &GMLParser::parseVegetation},
		{"SolitaryVegetationObject", "Vegetation", &GMLParser::parseVegetation},
		{"WaterBody", "WaterBody", &GMLParser::parseWaterBody},
		{"Road", "Road", &GMLParser::parseTransportation},
		{"Railway", "Railway", &GMLParser::parseTransportation},
		{"Track", "Track", &GMLParser::parseTransportation},
		{"Square", "Square", &GMLParser::parseTransportation},
		{"Bridge", "Bridge", &GMLParser::parseBridge},
		{"GenericCityObject", "GenericCityObject", &GMLParser::parseGenericCityObject},
		{"CityFurniture", "CityFurniture", &GMLParser::parseGenericCityObject},
	};

	// Find and parse all cityObjectMember elements
	for (const tinyxml2::XMLElement *member = findChildElement(cityModel, "cityObjectMember"); member != nullptr;
		 member = findNextSiblingElement(member, "cityObjectMember")) {

		const tinyxml2::XMLElement *firstChild = member->FirstChildElement();
		if (firstChild != nullptr) {
			Log::debug("Found cityObjectMember with child: %s", firstChild->Name());
		}

		bool found = false;
		for (const CityObjectDispatch &dispatch : dispatchers) {
			const tinyxml2::XMLElement *element = findChildElement(member, dispatch.elementName);
			if (element != nullptr) {
				CityObject obj;
				obj.type = dispatch.typeName;
				obj.name = getObjectName(element, dispatch.typeName);
				obj.offset = offsetMins;
				(this->*dispatch.parser)(element, obj.polygons, offsetMins);
				if (!obj.polygons.empty()) {
					objects.emplace_back(core::move(obj));
				}
				found = true;
				break;
			}
		}

		// Fallback: try to parse any first child element as a generic object
		if (!found) {
			const tinyxml2::XMLElement *unknownChild = member->FirstChildElement();
			if (unknownChild != nullptr) {
				Log::debug("Trying to parse unknown element '%s' as generic city object", unknownChild->Name());
				CityObject obj;
				obj.type = "Unknown";
				obj.name = getObjectName(unknownChild, "Unknown");
				obj.offset = offsetMins;
				parseGenericCityObject(unknownChild, obj.polygons, offsetMins);
				if (!obj.polygons.empty()) {
					objects.emplace_back(core::move(obj));
				}
			}
		}
	}

	Log::debug("Total objects parsed: %d", (int)objects.size());
	return true;
}

bool GMLParser::parseXMLFile(const core::String &content, core::DynamicArray<CityObject> &objects,
						   const core::String &regionFilter) const {
	core_trace_scoped(ParseXMLFile);

	tinyxml2::XMLDocument doc;
	tinyxml2::XMLError error = doc.Parse(content.c_str(), content.size());
	if (error != tinyxml2::XML_SUCCESS) {
		Log::error("Failed to parse GML XML: %s", doc.ErrorStr());
		return false;
	}

	// Find the root CityModel element
	const tinyxml2::XMLElement *root = doc.RootElement();
	if (root == nullptr) {
		Log::error("No root element in GML file");
		return false;
	}

	// Check if this is a CityModel
	if (!matchElementName(root->Name(), "CityModel")) {
		Log::error("Root element is not CityModel: %s", root->Name());
		return false;
	}

	return parseCityModel(root, objects, regionFilter);
}

} // namespace gis
