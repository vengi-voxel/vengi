/**
 * @file
 */

#include "JsonExporter.h"
#include "core/StringUtil.h"
#include "scenegraph/SceneGraph.h"
#include "core/Var.h"
#include "palette/Material.h"
#include "palette/Palette.h"
#include "scenegraph/SceneGraphNodeCamera.h"
#include "scenegraph/SceneGraphNodeParticleEmitter.h"
#include "voxel/ChunkMesh.h"
#include "voxel/RawVolume.h"
#include "voxel/SurfaceExtractor.h"
#include "voxelutil/VolumeVisitor.h"
#include "math/Quatf.h"
#include "math/Vec3f.h"
#include "math/QuatOps.h"
#include "math/Scalar.h"

namespace scenegraph {

NodeStats NodeStats::operator+(const NodeStats &other) const {
	NodeStats result;
	result.voxels = voxels + other.voxels;
	result.volumeBytes = volumeBytes + other.volumeBytes;
	result.vertices = vertices + other.vertices;
	result.indices = indices + other.indices;
	return result;
}

NodeStats &NodeStats::operator+=(const NodeStats &other) {
	voxels += other.voxels;
	volumeBytes += other.volumeBytes;
	vertices += other.vertices;
	indices += other.indices;
	return *this;
}

static NodeStats writeNodeJson(const scenegraph::SceneGraph &sceneGraph, int nodeId, io::WriteStream &stream,
							 uint32_t flags, voxel::ChunkMesh &mesh) {
	const scenegraph::SceneGraphNode &node = sceneGraph.node(nodeId);

	const scenegraph::SceneGraphNodeType type = node.type();

	stream.writeStringFormat(false, "{");
	stream.writeStringFormat(false, "\"id\":%i,", nodeId);
	stream.writeStringFormat(false, "\"uuid\":\"%s\",", node.uuid().str().c_str());
	stream.writeStringFormat(false, "\"parent\":\"%s\",", node.parentUUID().str().c_str());
	stream.writeStringFormat(false, "\"name\":\"%s\",", node.name().c_str());
	stream.writeStringFormat(false, "\"type\":\"%s\",", scenegraph::SceneGraphNodeTypeStr[core::enumVal(type)]);
	const math::Vec3f &pivot = node.pivot();
	stream.writeStringFormat(false, "\"pivot\":\"%f:%f:%f\"", pivot.x, pivot.y, pivot.z);
	if ((flags & JSONEXPORTER_PALETTE) && node.hasPalette()) {
		stream.writeStringFormat(false, ",\"palette\":{\n");
		const palette::Palette &palette = node.palette();
		stream.writeStringFormat(false, "\"name\":\"%s\"", palette.name().c_str());
		stream.writeStringFormat(false, ",\"color_count\":%i", palette.colorCount());
		stream.writeStringFormat(false, ",\"colors\":[");
		for (size_t i = 0; i < palette.size(); ++i) {
			if (i > 0) {
				stream.writeStringFormat(false, ",");
			}
			const color::RGBA &color = palette.color(i);
			stream.writeStringFormat(false, "{");
			stream.writeStringFormat(false, "\"r\":%i", color.r);
			stream.writeStringFormat(false, ",\"g\":%i", color.g);
			stream.writeStringFormat(false, ",\"b\":%i", color.b);
			stream.writeStringFormat(false, ",\"a\":%i", color.a);
			if (!palette.colorName(i).empty()) {
				stream.writeStringFormat(false, ",\"name\":\"%s\"", palette.colorName(i).c_str());
			}
			if ((flags & JSONEXPORTER_PALETTEMATERIALS)) {
				const palette::Material &mat = palette.material(i);
				stream.writeStringFormat(false, ",\"material\":{");
				stream.writeStringFormat(false, "\"type\":\"%i\"", (int)mat.type);
				for (int m = 0; m < (int)palette::MaterialProperty::MaterialMax; ++m) {
					if (m == palette::MaterialProperty::MaterialNone) {
						continue;
					}
					palette::MaterialProperty prop = (palette::MaterialProperty)m;
					if (!mat.has(prop)) {
						continue;
					}
					const float value = mat.value(prop);
					stream.writeStringFormat(false, ",\"%s\":%f", palette::MaterialPropertyName(prop), value);
				}
				stream.writeStringFormat(false, "}");
			}
			stream.writeStringFormat(false, "}");
		}
		stream.writeStringFormat(false, "]");
		stream.writeStringFormat(false, "}");
	}
	NodeStats stats;
	if (flags & JSONEXPORTER_NODEDETAILS) {
		if (type == scenegraph::SceneGraphNodeType::Model) {
			const voxel::RawVolume *v = node.volume();
			const voxel::Region &region = node.region();
			stream.writeStringFormat(false, ",\"volume\":{");
			stream.writeStringFormat(false, "\"region\":{");
			stream.writeStringFormat(false, "\"mins\":\"%i:%i:%i\",", region.getLowerX(), region.getLowerY(),
									 region.getLowerZ());
			stream.writeStringFormat(false, "\"maxs\":\"%i:%i:%i\",", region.getUpperX(), region.getUpperY(),
									 region.getUpperZ());
			stream.writeStringFormat(false, "\"size\":\"%i:%i:%i\"", region.getWidthInVoxels(),
									 region.getHeightInVoxels(), region.getDepthInVoxels());
			stream.writeStringFormat(false, "},");
			if (v) {
				stats.voxels = voxelutil::countVoxels(*v);
				stats.volumeBytes = (uint64_t)v->allocatedBytes();
			}
			stream.writeStringFormat(false, "\"voxels\":%i", stats.voxels);
			stream.writeStringFormat(false, ",\"bytes\":%" PRIu64, stats.volumeBytes);
			stream.writeStringFormat(false, "}");
		} else if (type == scenegraph::SceneGraphNodeType::Camera) {
			const scenegraph::SceneGraphNodeCamera &cameraNode = scenegraph::toCameraNode(node);
			stream.writeStringFormat(false, ",\"camera\":{");
			stream.writeStringFormat(false, "\"field_of_view\":%i,", cameraNode.fieldOfView());
			stream.writeStringFormat(false, "\"nearplane\":%f,", cameraNode.nearPlane());
			stream.writeStringFormat(false, "\"farplane\":%f,", cameraNode.farPlane());
			stream.writeStringFormat(false, "\"mode\":\"%s\"", cameraNode.isOrthographic() ? "ortho" : "perspective");
			stream.writeStringFormat(false, "}");
		} else if (type == scenegraph::SceneGraphNodeType::ParticleEmitter) {
			using Emitter = scenegraph::SceneGraphNodeParticleEmitter;
			using Param = Emitter::Parameter;
			const Emitter &emitter = scenegraph::toParticleEmitterNode(node);
			const Emitter::Settings settings = emitter.settings();
			stream.writeStringFormat(false, ",\"particle\":{");
			stream.writeStringFormat(false, "\"sprite_uuid\":\"%s\",", settings.spriteUUID.str().c_str());
			stream.writeStringFormat(false, "\"seed\":%i,", settings.seed);
			stream.writeStringFormat(false, "\"direction\":[%f,%f,%f],", settings.direction.x, settings.direction.y,
									 settings.direction.z);
			stream.writeStringFormat(false, "\"count\":%f,", settings.value(Param::Count));
			stream.writeStringFormat(false, "\"life\":%f,", settings.value(Param::Life));
			stream.writeStringFormat(false, "\"shape\":%i,", (int)settings.value(Param::Shape));
			stream.writeStringFormat(false, "\"auto\":%s,", settings.value(Param::Auto) == 1.0f ? "true" : "false");
			stream.writeStringFormat(false, "\"rate\":%f", settings.value(Param::Rate));
			stream.writeStringFormat(false, "}");
		}
		if (!node.properties().empty()) {
			stream.writeStringFormat(false, ",\"properties\":{");
			auto piter = node.properties().begin();
			for (size_t i = 0; i < node.properties().size(); ++i) {
				const auto &entry = *piter;
				stream.writeStringFormat(false, "\"%s\":\"%s\"", entry->key.c_str(), entry->value.c_str());
				if (i + 1 < node.properties().size()) {
					stream.writeStringFormat(false, ",");
				}
				++piter;
			}
			stream.writeStringFormat(false, "}");
		}

		if ((flags & JSONEXPORTER_MESHDETAILS) && node.isModelNode()) {
			const bool mergeQuads = core::getVar(cfg::VoxformatMergequads)->boolVal();
			const bool reuseVertices = core::getVar(cfg::VoxformatReusevertices)->boolVal();
			const bool ambientOcclusion = core::getVar(cfg::VoxformatAmbientocclusion)->boolVal();
			const voxel::SurfaceExtractionType meshType =
				(voxel::SurfaceExtractionType)core::getVar(cfg::VoxformatMeshMode)->intVal();
			voxel::Region region = node.region();
			if (meshType == voxel::SurfaceExtractionType::DualContouring) {
				region.shiftUpperCorner(1, 1, 1);
			}
			voxel::SurfaceExtractionContext ctx =
				voxel::createContext(meshType, node.volume(), region, node.palette(), mesh, {0, 0, 0},
									 mergeQuads, reuseVertices, ambientOcclusion);

			ctx.reuseMeshBuffers = true;
			voxel::extractSurface(ctx);
			const size_t vertices = mesh.mesh[0].getNoOfVertices() + mesh.mesh[1].getNoOfVertices();
			const size_t indices = mesh.mesh[0].getNoOfIndices() + mesh.mesh[1].getNoOfIndices();
			stream.writeStringFormat(false, ",\"mesh\":{");
			stream.writeStringFormat(false, "\"vertices\":%i,", (int)vertices);
			stream.writeStringFormat(false, "\"indices\":%i", (int)indices);
			stream.writeStringFormat(false, "}");
			stats.vertices += (int)vertices;
			stats.indices += (int)indices;
		}
	}
	if (flags & JSONEXPORTER_ANIMATIONS) {
		stream.writeStringFormat(false, ",\"animations\":[");
		for (size_t a = 0; a < sceneGraph.animations().size(); ++a) {
			stream.writeStringFormat(false, "{");
			stream.writeStringFormat(false, "\"name\":\"%s\",", sceneGraph.animations()[a].c_str());
			stream.writeStringFormat(false, "\"keyframes\":[");
			const scenegraph::SceneGraphKeyFrames &animKeyFrames = node.keyFrames(sceneGraph.animations()[a]);
			for (size_t i = 0; i < animKeyFrames.size(); ++i) {
				const scenegraph::SceneGraphKeyFrame &kf = animKeyFrames[i];
				stream.writeStringFormat(false, "{");
				stream.writeStringFormat(false, "\"id\":%i,", kf.frameIdx);
				stream.writeStringFormat(false, "\"long_rotation\":%s,", kf.longRotation ? "true" : "false");
				if (kf.triggerEvent) {
					stream.writeStringFormat(false, "\"trigger_event\":true,");
				}
				stream.writeStringFormat(false, "\"interpolation\":\"%s\",",
										 scenegraph::InterpolationTypeStr[core::enumVal(kf.interpolation)]);
				stream.writeStringFormat(false, "\"transform\":{");
				const scenegraph::SceneGraphTransform &transform = kf.transform();
				const math::Vec3f &tr = transform.worldTranslation();
				stream.writeStringFormat(false, "\"world_translation\":{");
				stream.writeStringFormat(false, "\"x\":%f,", tr.x);
				stream.writeStringFormat(false, "\"y\":%f,", tr.y);
				stream.writeStringFormat(false, "\"z\":%f", tr.z);
				stream.writeStringFormat(false, "},");
				const math::Vec3f &ltr = transform.localTranslation();
				stream.writeStringFormat(false, "\"local_translation\":{");
				stream.writeStringFormat(false, "\"x\":%f,", ltr.x);
				stream.writeStringFormat(false, "\"y\":%f,", ltr.y);
				stream.writeStringFormat(false, "\"z\":%f", ltr.z);
				stream.writeStringFormat(false, "},");
				const math::Quatf &rt = transform.worldOrientation();
				const math::Vec3f &rtEuler = math::degrees(math::eulerAngles(rt));
				stream.writeStringFormat(false, "\"world_orientation\":{");
				stream.writeStringFormat(false, "\"x\":%f,", rt.x);
				stream.writeStringFormat(false, "\"y\":%f,", rt.y);
				stream.writeStringFormat(false, "\"z\":%f,", rt.z);
				stream.writeStringFormat(false, "\"w\":%f", rt.w);
				stream.writeStringFormat(false, "},");
				stream.writeStringFormat(false, "\"world_euler\":{");
				stream.writeStringFormat(false, "\"x\":%f,", rtEuler.x);
				stream.writeStringFormat(false, "\"y\":%f,", rtEuler.y);
				stream.writeStringFormat(false, "\"z\":%f", rtEuler.z);
				stream.writeStringFormat(false, "},");
				const math::Quatf &lrt = transform.localOrientation();
				const math::Vec3f &lrtEuler = math::degrees(math::eulerAngles(lrt));
				stream.writeStringFormat(false, "\"local_orientation\":{");
				stream.writeStringFormat(false, "\"x\":%f,", lrt.x);
				stream.writeStringFormat(false, "\"y\":%f,", lrt.y);
				stream.writeStringFormat(false, "\"z\":%f,", lrt.z);
				stream.writeStringFormat(false, "\"w\":%f", lrt.w);
				stream.writeStringFormat(false, "},");
				stream.writeStringFormat(false, "\"local_euler\":{");
				stream.writeStringFormat(false, "\"x\":%f,", lrtEuler.x);
				stream.writeStringFormat(false, "\"y\":%f,", lrtEuler.y);
				stream.writeStringFormat(false, "\"z\":%f", lrtEuler.z);
				stream.writeStringFormat(false, "},");
				const math::Vec3f &sc = transform.worldScale();
				stream.writeStringFormat(false, "\"world_scale\":{");
				stream.writeStringFormat(false, "\"x\":%f,", sc.x);
				stream.writeStringFormat(false, "\"y\":%f,", sc.y);
				stream.writeStringFormat(false, "\"z\":%f", sc.z);
				stream.writeStringFormat(false, "},");
				const math::Vec3f &lsc = transform.localScale();
				stream.writeStringFormat(false, "\"local_scale\":{");
				stream.writeStringFormat(false, "\"x\":%f,", lsc.x);
				stream.writeStringFormat(false, "\"y\":%f,", lsc.y);
				stream.writeStringFormat(false, "\"z\":%f", lsc.z);
				stream.writeStringFormat(false, "}");
				stream.writeStringFormat(false, "}"); // transform
				stream.writeStringFormat(false, "}"); // keyframe
				if (i + 1 < animKeyFrames.size()) {
					stream.writeStringFormat(false, ",");
				}
			}
			stream.writeStringFormat(false, "]"); // keyframes
			stream.writeStringFormat(false, "}"); // animation
			if (a + 1 < sceneGraph.animations().size()) {
				stream.writeStringFormat(false, ",");
			}
		}
		stream.writeStringFormat(false, "]"); // animations
	}
	if ((flags & JSONEXPORTER_CHILDREN) && !node.children().empty()) {
		stream.writeStringFormat(false, ",\"children\":[");
		bool firstChild = true;
		for (size_t i = 0; i < node.children().size(); ++i) {
			const scenegraph::SceneGraphNode *child = sceneGraph.findNodeByUUID(node.children()[i]);
			if (child == nullptr) {
				continue;
			}
			if (!firstChild) {
				stream.writeStringFormat(false, ",");
			}
			firstChild = false;
			stats += writeNodeJson(sceneGraph, child->id(), stream, flags, mesh);
		}
		stream.writeStringFormat(false, "]");
	}
	stream.writeStringFormat(false, "}");
	return stats;
}

NodeStats sceneGraphNodeJson(const scenegraph::SceneGraph &sceneGraph, int nodeId, io::WriteStream &stream,
							 uint32_t flags) {
	voxel::ChunkMesh mesh(voxel::Mesh::Growth{128, 128});
	return writeNodeJson(sceneGraph, nodeId, stream, flags, mesh);
}

void sceneGraphNodeStatsJson(const NodeStats &stats, io::WriteStream &stream, uint32_t flags) {
	stream.writeStringFormat(false, "{");
	bool first = true;
	if (flags & JSONEXPORTER_NODEDETAILS) {
		stream.writeStringFormat(false, "\"voxel_count\":%i", stats.voxels);
		stream.writeStringFormat(false, ",\"volume_bytes\":%" PRIu64, stats.volumeBytes);
		first = false;
	}
	if (flags & JSONEXPORTER_MESHDETAILS) {
		if (!first) {
			stream.writeStringFormat(false, ",");
		}
		stream.writeStringFormat(false, "\"vertex_count\":%i", stats.vertices);
		stream.writeStringFormat(false, ",\"index_count\":%i", stats.indices);
	}
	stream.writeStringFormat(false, "}");
}

void sceneGraphJson(const scenegraph::SceneGraph &sceneGraph, io::WriteStream &stream, uint32_t flags,
					const core::DynamicArray<io::FileDescription> &inputs) {
	stream.writeStringFormat(false, "{");
	if (!inputs.empty()) {
		stream.writeString("\"inputs\":[", false);
		for (size_t i = 0; i < inputs.size(); ++i) {
			const io::FileDescription &input = inputs[i];
			const core::String &filename = core::string::extractFilenameWithExtension(input.name);
			stream.writeStringFormat(false, "%s{\"filename\":\"%s\",\"format\":\"%s\",\"mimetype\":\"%s\"}",
									 i == 0 ? "" : ",", core::string::escape(filename).c_str(),
									 core::string::escape(input.desc.name).c_str(), input.desc.mimeType().c_str());
		}
		stream.writeString("],", false);
	}
	stream.writeStringFormat(false, "\"root\":");
	NodeStats stats = sceneGraphNodeJson(sceneGraph, sceneGraph.root().id(), stream, flags);
	if ((flags & (JSONEXPORTER_NODEDETAILS | JSONEXPORTER_MESHDETAILS)) != 0u) {
		stream.writeStringFormat(false, ",\"stats\":");
		sceneGraphNodeStatsJson(stats, stream, flags);
	}
	stream.writeStringFormat(false, "}");
}

} // namespace scenegraph
