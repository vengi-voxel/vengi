/**
 * @file
 */

#pragma once

#include "gis/GMLParser.h"
#include "voxelformat/private/mesh/MeshFormat.h"
#include "math/Vec3d.h"
#include "math/Vec3f.h"

namespace voxelformat {

/**
 * @brief Geography Markup Language (GML) / CityGML format loader
 *
 * This format loader handles GML files which are typically zip archives containing
 * XML files that represent geographic features like buildings. The loader parses
 * CityGML XML files and extracts polygon geometry from building surfaces (walls,
 * roofs, ground surfaces) and converts them to triangles for voxelization.
 *
 * The format is commonly used for 3D city models and uses GML (Geography Markup Language)
 * for encoding geographic information according to the ISO 19100 standards.
 *
 * CityGML/GML uses Z-up
 *
 * CityGML uses real-world coordinates in meters.
 *
 * Supported elements:
 * - bldg:Building (WallSurface, RoofSurface, GroundSurface)
 * - luse:LandUse
 * - dem:ReliefFeature / TINRelief
 * - veg:PlantCover / SolitaryVegetationObject
 * - wtr:WaterBody
 * - tran:Road / Railway
 * - brid:Bridge
 * - gen:GenericCityObject
 * - gml:Polygon with LinearRing coordinates
 *
 * @li https://www.ogc.org/standards/citygml
 * @li https://www.ogc.org/standards/gml
 * @li https://www.citygmlwiki.org/index.php?title=KIT_Sample_files_Energy_ADE
 * @li https://filipbiljecki.com/code/Random3Dcity
 * @li https://github.com/tudelft3d/Random3Dcity
 * @li https://suche.transparenz.hamburg.de/dataset/3d-stadtmodell-lod2-de-hamburg2
 *
 * @ingroup Formats
 */
class GMLFormat : public MeshFormat {
private:
	using CityObject = gis::GMLParser::CityObject;
	using GMLPolygon = gis::GMLParser::GMLPolygon;
	using SurfaceType = gis::GMLParser::SurfaceType;

	static color::RGBA surfaceTypeColor(SurfaceType type);
	bool polygonsToMesh(const core::DynamicArray<GMLPolygon> &polygons, Mesh &mesh) const;

protected:
	bool voxelizeGroups(const core::String &filename, const io::ArchivePtr &archive, scenegraph::SceneGraph &sceneGraph,
						const LoadContext &ctx) override;

	bool saveMeshes(const core::Map<int, int> &, const scenegraph::SceneGraph &, const ChunkMeshes &meshes,
					const core::String &filename, const io::ArchivePtr &archive, const math::Vec3f &scale, bool quad,
					bool withColor, bool withTexCoords) override {
		return false; // Save not supported
	}

public:
	static const io::FormatDescription &format() {
		static io::FormatDescription f{"Geography Markup Language", "", {"gml", "xml"}, {}, VOX_FORMAT_FLAG_MESH};
		return f;
	}
};

} // namespace voxelformat
