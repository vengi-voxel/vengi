/**
 * @file
 */

#include "GMLFormat.h"
#include "core/TraceScoped.h"
#include "app/Async.h"
#include "core/Common.h"
#include "core/ConfigVar.h"
#include "core/IProgress.h"
#include "core/Log.h"
#include "core/ScopedPtr.h"
#include "core/StringUtil.h"
#include "core/Var.h"
#include "core/collection/DynamicArray.h"
#include "io/Archive.h"
#include "io/ZipArchive.h"
#include "scenegraph/SceneGraph.h"
#include "scenegraph/SceneGraphNode.h"
#include "scenegraph/SceneGraphNodeProperties.h"
#include "math/Vec3d.h"
#include "math/Vec3f.h"
#include "math/Conversions.h"

namespace voxelformat {

color::RGBA GMLFormat::surfaceTypeColor(SurfaceType type) {
	switch (type) {
	case SurfaceType::Roof:
		return color::RGBA(180, 80, 60, 255); // Brownish-red for roofs
	case SurfaceType::Wall:
		return color::RGBA(200, 190, 170, 255); // Light beige for walls
	case SurfaceType::Ground:
		return color::RGBA(100, 130, 90, 255); // Greenish-gray for ground
	case SurfaceType::LandUse:
		return color::RGBA(180, 160, 100, 255); // Sandy/tan for land use
	case SurfaceType::Vegetation:
		return color::RGBA(60, 140, 60, 255); // Green for vegetation
	case SurfaceType::Water:
		return color::RGBA(70, 130, 180, 255); // Steel blue for water
	case SurfaceType::Terrain:
		return color::RGBA(139, 119, 101, 255); // Brown for terrain
	case SurfaceType::Road:
		return color::RGBA(90, 90, 90, 255); // Dark gray for roads
	case SurfaceType::Bridge:
		return color::RGBA(160, 160, 160, 255); // Light gray for bridges
	case SurfaceType::Unknown:
	default:
		return color::RGBA(180, 180, 180, 255); // Gray for unknown
	}
}

bool GMLFormat::polygonsToMesh(const core::DynamicArray<GMLPolygon> &polygons, Mesh &mesh) const {
	core_trace_scoped(PolygonsToMesh);
	int vertices = 0;
	for (const GMLPolygon &polygon : polygons) {
		if (polygon.vertices.size() < 3) {
			continue;
		}
		vertices += polygon.vertices.size();
	}
	mesh.polygons.reserve(polygons.size());
	mesh.vertices.reserve(vertices);

	for (const GMLPolygon &polygon : polygons) {
		if (polygon.vertices.size() < 3) {
			continue;
		}

		const size_t numVertices = polygon.vertices.size();

		// Skip the closing vertex if it's the same as the first
		size_t effectiveVertices = numVertices;
		if (numVertices > 3 && math::distance(polygon.vertices[0], polygon.vertices[numVertices - 1]) < 0.001f) {
			effectiveVertices = numVertices - 1;
		}

		if (effectiveVertices < 3) {
			continue;
		}

		const color::RGBA surfaceColor = surfaceTypeColor(polygon.surfaceType);

		voxel::IndexArray polyIndices;
		for (size_t i = 0; i < effectiveVertices; ++i) {
			MeshVertex vert;
			const math::Vec3f &position = polygon.vertices[i];
			vert.pos = {position.x, position.z, position.y};
			vert.color = surfaceColor;

			polyIndices.push_back((voxel::IndexType)mesh.vertices.size());
			mesh.vertices.push_back(vert);
		}
		mesh.polygons.emplace_back(core::move(polyIndices));
	}

	return !mesh.vertices.empty();
}

bool GMLFormat::voxelizeGroups(const core::String &filename, const io::ArchivePtr &archive,
							   scenegraph::SceneGraph &sceneGraph, const LoadContext &ctx) {
	const gis::GMLParser parser;
	const core::String regionFilter = core::getVar(cfg::VoxformatGMLRegion)->strVal();
	core::ScopedPtr<io::SeekableReadStream> stream(archive->readStream(filename));
	if (!stream) {
		Log::error("Could not load file %s", filename.c_str());
		return false;
	}

	core::DynamicArray<CityObject> allObjects;

	// Check if this is a zip archive (GML files are often distributed as zip)
	if (io::ZipArchive::validStream(*stream)) {
		Log::debug("GML file is a zip archive, extracting XML files");

		io::ArchivePtr zipArchive = io::openZipArchive(stream);
		if (!zipArchive) {
			Log::error("Failed to open GML zip archive");
			return false;
		}

		io::ArchiveFiles xmlFiles;
		zipArchive->list("*.xml", xmlFiles);
		if (xmlFiles.empty()) {
			zipArchive->list("*.gml", xmlFiles);
		}
		if (xmlFiles.empty()) {
			Log::error("No XML or GML files found in archive");
			return false;
		}

		Log::info("Found %d XML/GML files in archive", (int)xmlFiles.size());
		core::AtomicInt filesProcessed = 0;
		core::DynamicArray<core::String> xmlData;
		const core::String &gmlFilenameFilter = core::getVar(cfg::VoxformatGMLFilenameFilter)->strVal();
		for (const io::FilesystemEntry &entry : xmlFiles) {
			Log::debug("Processing XML file: %s", entry.fullPath.c_str());
			if (!gmlFilenameFilter.empty() && !core::string::matches(entry.name, gmlFilenameFilter, true)) {
				Log::info("Skipping file %s due to filename filter", entry.fullPath.c_str());
				continue;
			}
			core::ScopedPtr<io::SeekableReadStream> xmlStream(zipArchive->readStream(entry.fullPath));
			if (!xmlStream) {
				Log::warn("Could not read XML file %s", entry.fullPath.c_str());
				continue;
			}
			const int64_t size = xmlStream->size();
			core::String content;
			if (!xmlStream->readString((int)size, content, false)) {
				Log::warn("Failed to read XML file %s", entry.fullPath.c_str());
				continue;
			}
			if (content.empty()) {
				Log::warn("Empty XML file %s", entry.fullPath.c_str());
				continue;
			}
			xmlData.emplace_back(core::move(content));
			Log::debug("Queued XML file %s for parsing", entry.fullPath.c_str());
			if (stopExecution()) {
				break;
			}
		}

		core_trace_mutex(core::Lock, mutex, "ParseXML");
		app::for_parallel(0, (int)xmlData.size(), [&](int start, int end) {
			core::DynamicArray<CityObject> fileObjects;
			for (int i = start; i < end; ++i) {
				if (stopExecution()) {
					break;
				}
				parser.parseXMLFile(xmlData[i], fileObjects, regionFilter);
				++filesProcessed;

				ctx.report("parse xml files", (int)filesProcessed, (int)xmlFiles.size());
			}

			// TODO: PERF: collecting them in an array of size xmlData.size() and move them later by only allocating
			// once is more efficient than locking for each file and allocating and moving the objects one by one each
			// time
			core::ScopedLock lock(mutex);
			allObjects.append(core::move(fileObjects));
		});

		if (filesProcessed == 0) {
			Log::error("No valid GML data found in any XML file");
			return false;
		}
	} else {
		// Single XML file
		core::String content;
		if (!stream->readString((int)stream->size(), content, false)) {
			Log::error("Failed to read GML XML file");
			return false;
		}
		if (content.empty()) {
			Log::error("Empty GML XML file");
			return false;
		}
		Log::debug("GML file is a single XML file");
		if (!parser.parseXMLFile(content, allObjects, regionFilter)) {
			return false;
		}
	}

	Log::info("Found total of %d objects in GML data", (int)allObjects.size());

	// Parse the region filter (in GML world coordinates) for per-object filtering
	math::Vec3d gmlFilterMins(0.0);
	math::Vec3d gmlFilterMaxs(0.0);
	const bool hasRegionFilter = gis::GMLParser::parseRegionFilter(regionFilter, gmlFilterMins, gmlFilterMaxs);

	int nodesCreated = 0;
	core::StepProgress steps(ctx.progressRef(), (int)allObjects.size());
	int objectIdx = 0;
	for (const CityObject &obj : allObjects) {
		core::ProgressRange range = steps.range(objectIdx++);
		if (hasRegionFilter && !gis::GMLParser::intersects(obj, gmlFilterMins, gmlFilterMaxs)) {
			Log::debug("Object '%s' filtered out by region filter", obj.name.c_str());
			continue;
		}

		Mesh mesh;
		if (!polygonsToMesh(obj.polygons, mesh)) {
			Log::warn("Object '%s' produced no valid mesh", obj.name.c_str());
			continue;
		}

		Log::debug("Voxelizing object '%s' (%s): %d vertices, %d polygons", obj.name.c_str(), obj.type.c_str(),
				   (int)mesh.vertices.size(), (int)mesh.polygons.size());

		range.setText(obj.name.c_str());
		const int nodeId = importMesh(obj.name, sceneGraph, core::move(mesh), 0, true, &range);
		if (nodeId != InvalidNodeId) {
			scenegraph::SceneGraphNode &node = sceneGraph.node(nodeId);
			node.setProperty("type", obj.type);
			++nodesCreated;
		}
	}

	if (nodesCreated == 0) {
		Log::error("No valid voxel nodes created from GML data");
		return false;
	}

	Log::debug("Created %d voxel nodes from %d objects", nodesCreated, (int)allObjects.size());
	return true;
}

} // namespace voxelformat
