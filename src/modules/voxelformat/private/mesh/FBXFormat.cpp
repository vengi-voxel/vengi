/**
 * @file
 */

#include "color/ColorUtil.h"
#include "FBXFormat.h"
#include "color/Color.h"
#include "core/Log.h"
#include "core/IProgress.h"
#include "core/ScopedPtr.h"
#include "core/StandardLib.h"
#include "core/String.h"
#include "core/StringUtil.h"
#include "core/collection/DynamicArray.h"
#include "core/collection/DynamicStringMap.h"
#include "core/collection/Map.h"
#include "engine-config.h"
#include "image/Image.h"
#include "io/Archive.h"
#include "io/MemoryReadStream.h"
#include "io/Stream.h"
#include "palette/Palette.h"
#include "scenegraph/SceneGraph.h"
#include "scenegraph/SceneGraphAnimation.h"
#include "scenegraph/SceneGraphKeyFrame.h"
#include "scenegraph/SceneGraphNode.h"
#include "scenegraph/SceneGraphNodeCamera.h"
#include "scenegraph/SceneGraphNodeLight.h"
#include "scenegraph/SceneGraphTransform.h"
#include "voxel/Mesh.h"
#include "voxel/VoxelVertex.h"
#include "voxelformat/private/mesh/MeshMaterial.h"
#include "voxelformat/private/mesh/TextureLookup.h"
#include <limits>

#define ufbx_assert core_assert
#include "voxelformat/external/ufbx.h"

#define ufbxw_assert core_assert
#include "voxelformat/external/ufbx_write.h"
#include "math/Quatf.h"
#include "math/Mat3f.h"
#include "math/Vec4f.h"
#include "math/Vec3f.h"
#include "math/Vec2f.h"
#include "math/QuatOps.h"
#include "math/Scalar.h"

namespace voxelformat {

static bool hasDirectedLight(const scenegraph::SceneGraphNode &node) {
	return node.isLightNode() && scenegraph::toLightNode(node).lightType() != scenegraph::LightType::Point;
}

static void convertFbxLightAxes(scenegraph::SceneGraphTransform &transform, bool directedLight,
								bool parentDirectedLight, bool toFbx) {
	if (!directedLight && !parentDirectedLight) {
		return;
	}
	const math::Quatf basis = math::angleAxis(toFbx ? math::halfPi : -math::halfPi, math::Vec3f(1, 0, 0));
	if (directedLight) {
		// FBX lights point down local -Y. Vengi lights point down local -Z.
		transform.setLocalOrientation(transform.localOrientation() * basis);
		const math::Vec3f scale = transform.localScale();
		transform.setLocalScale({scale.x, scale.z, scale.y});
	}
	if (parentDirectedLight) {
		const math::Quatf inverse = math::conjugate(basis);
		transform.setLocalTranslation(inverse * transform.localTranslation());
		transform.setLocalOrientation(inverse * transform.localOrientation());
	}
}

static void saveFbxLight(ufbxw_scene *scene, ufbxw_node node, const scenegraph::SceneGraphNodeLight &source,
						 bool visible, const math::Vec3f &scale) {
	const scenegraph::LightType type = source.lightType();
	const ufbxw_light light = ufbxw_create_light(scene, node);
	if (type == scenegraph::LightType::Directional) {
		ufbxw_light_set_type(scene, light, UFBXW_LIGHT_DIRECTIONAL);
	} else if (type == scenegraph::LightType::Spot) {
		ufbxw_light_set_type(scene, light, UFBXW_LIGHT_SPOT);
		ufbxw_light_set_inner_angle(scene, light, source.innerConeAngle());
		ufbxw_light_set_outer_angle(scene, light, source.coneAngle());
	} else {
		ufbxw_light_set_type(scene, light, UFBXW_LIGHT_POINT);
	}
	const math::Vec3f color = color::srgbToLinear(math::Vec3f(color::fromRGBA(source.lightColor())));
	ufbxw_light_set_color(scene, light, {color.x, color.y, color.z});
	ufbxw_light_set_intensity(scene, light, source.intensity() * 100.0);
	ufbxw_set_bool(scene, light.id, "CastLight", visible);
	if (type != scenegraph::LightType::Directional) {
		ufbxw_light_set_decay(scene, light, UFBXW_LIGHT_DECAY_QUADRATIC);
		const math::Vec3f absScale = math::abs(scale);
		const float range = source.range() * math::max(absScale.x, math::max(absScale.y, absScale.z));
		if (range > 0.0f) {
			ufbxw_set_bool(scene, light.id, "EnableFarAttenuation", true);
			ufbxw_set_real(scene, light.id, "FarAttenuationStart", range * 0.8f);
			ufbxw_set_real(scene, light.id, "FarAttenuationEnd", range);
		}
	}
}

bool FBXFormat::saveMeshes(const core::Map<int, int> &, const scenegraph::SceneGraph &sceneGraph,
						   const ChunkMeshes &meshes, const core::String &filename, const io::ArchivePtr &archive,
						   const math::Vec3f &scale, bool quad, bool withColor, bool withTexCoords) {
	core::ScopedPtr<io::SeekableWriteStream> stream(archive->writeStream(filename));
	if (!stream) {
		Log::error("Could not open file %s", filename.c_str());
		return false;
	}
	const bool ok = saveMeshesBinary(meshes, filename, *stream, scale, quad, withColor, withTexCoords, sceneGraph);
	if (ok && withTexCoords) {
		// Write palette PNG alongside the FBX file
		const core::String palPath = core::string::stripExtension(filename) + "_palette.png";
		core::ScopedPtr<io::SeekableWriteStream> palStream(archive->writeStream(palPath));
		if (palStream && !meshes.empty()) {
			// Use the first node's palette
			const scenegraph::SceneGraphNode &node = sceneGraph.node(meshes.front().nodeId);
			const palette::Palette &pal = node.palette();
			color::RGBA colors[palette::PaletteMaxColors];
			for (int i = 0; i < palette::PaletteMaxColors; i++) {
				colors[i] = pal.color(i);
			}
			image::Image palImage("palette");
			palImage.loadRGBA((const uint8_t *)colors, palette::PaletteMaxColors, 1);
			palImage.writePNG(*palStream);
		}
	}
	return ok;
}

bool FBXFormat::saveMeshesBinary(const ChunkMeshes &meshes, const core::String &filename,
								 io::SeekableWriteStream &stream, const math::Vec3f &scale, bool quad, bool withColor,
								 bool withTexCoords, const scenegraph::SceneGraph &sceneGraph) {
	ufbxw_scene_opts sceneOpts;
	core_memset(&sceneOpts, 0, sizeof(sceneOpts));
	if (quad) {
		Log::warn("FBX format does not support quads - exporting as triangles");
	}
	(void)quad;
	ufbxw_scene *ws = ufbxw_create_scene(&sceneOpts);
	if (!ws) {
		Log::error("Failed to create ufbx_write scene");
		return false;
	}

	ufbxw_scene_set_coordinate_axes(ws, {UFBXW_COORDINATE_AXIS_POSITIVE_X, UFBXW_COORDINATE_AXIS_POSITIVE_Y,
										 UFBXW_COORDINATE_AXIS_POSITIVE_Z});
	ufbxw_scene_set_unit_scale_factor(ws, 1.0);

	// Map vengi node id -> ufbxw_node
	core::Map<int, ufbxw_node> nodeMap;

	// Create animation stacks and layers
	core::DynamicStringMap<ufbxw_anim_layer> animLayerMap;
	for (const core::String &animName : sceneGraph.animations()) {
		ufbxw_anim_stack wStack = ufbxw_create_anim_stack(ws);
		ufbxw_set_name(ws, wStack.id, animName.c_str());
		ufbxw_anim_layer layer = ufbxw_create_anim_layer(ws, wStack);
		ufbxw_set_name(ws, layer.id, animName.c_str());
		animLayerMap.put(animName, layer);
	}

	// Build mesh index: nodeId -> ChunkMeshExt index
	core::Map<int, int> meshNodeMap;
	for (size_t mi = 0; mi < meshes.size(); ++mi) {
		meshNodeMap.put(meshes[mi].nodeId, (int)mi);
	}

	const int fps = 30;
	ufbxw_scene_set_time_mode(ws, UFBXW_TIME_MODE_30_FPS);
	// Keep model transforms in the hierarchy when lights can inherit them.
	const bool preserveHierarchy = !sceneGraph.empty(scenegraph::SceneGraphNodeType::Light);

	// Recursive function to create nodes
	const auto createNodes = [&](const auto &self, const scenegraph::SceneGraphNode &sgNode,
								 ufbxw_node parentWNode, bool parentDirectedLight) -> void {
		ufbxw_node wNode = ufbxw_create_node(ws);
		ufbxw_set_name(ws, wNode.id, sgNode.name().c_str());
		if (parentWNode.id != 0) {
			ufbxw_node_set_parent(ws, wNode, parentWNode);
		}
		nodeMap.put(sgNode.id(), wNode);

		// Set rest pose transform - only for non-mesh nodes or when applyTransform is false
		// (when applyTransform is true, vertices are already transformed)
		bool meshAppliesTransform = false;
		if (meshNodeMap.hasKey(sgNode.id())) {
			int mi = -1;
			meshNodeMap.get(sgNode.id(), mi);
			if (mi >= 0) {
				meshAppliesTransform = meshes[mi].applyTransform && !preserveHierarchy;
			}
		}

		const scenegraph::KeyFrameIndex kfIdx = 0;
		const scenegraph::SceneGraphTransform &transform = sgNode.transform(kfIdx);
		const bool directedLight = hasDirectedLight(sgNode);
		if (!meshAppliesTransform) {
			scenegraph::SceneGraphTransform pose = transform;
			convertFbxLightAxes(pose, directedLight, parentDirectedLight, true);
			const math::Vec3f &t = pose.localTranslation();
			const math::Quatf &r = pose.localOrientation();
			const math::Vec3f &s = pose.localScale();
			ufbxw_node_set_translation(ws, wNode, {t.x, t.y, t.z});
			ufbxw_node_set_rotation_quat(ws, wNode, {r.x, r.y, r.z, r.w}, UFBXW_ROTATION_ORDER_XYZ);
			ufbxw_node_set_scaling(ws, wNode, {s.x, s.y, s.z});
		}
		ufbxw_node_set_visibility(ws, wNode, sgNode.visible());
		if (sgNode.isLightNode()) {
			saveFbxLight(ws, wNode, scenegraph::toLightNode(sgNode), sceneGraph.visibleForFrame(sgNode, 0), scale);
		}

		// Attach mesh
		int meshIdx = -1;
		if (meshNodeMap.get(sgNode.id(), meshIdx)) {
			const ChunkMeshExt &meshExt = meshes[meshIdx];
			for (int i = 0; i < voxel::ChunkMesh::Meshes; ++i) {
				const voxel::Mesh *vmesh = &meshExt.mesh->mesh[i];
				if (vmesh->isEmpty()) {
					continue;
				}
				const int nv = (int)vmesh->getNoOfVertices();
				const int ni = (int)vmesh->getNoOfIndices();
				if (nv == 0 || ni == 0) {
					continue;
				}
				const voxel::VoxelVertex *vertices = vmesh->getRawVertexData();
				const math::Mat3f normalMatrix = preserveHierarchy ? math::Mat3f(1.0f) : meshExt.normalMatrix(transform, scale);
				const voxel::IndexType *indices = vmesh->getRawIndexData();

				ufbxw_mesh wMesh = ufbxw_create_mesh(ws);
				ufbxw_node_set_attribute(ws, wNode, wMesh.id);

				core::DynamicArray<ufbxw_vec3> verts(nv);
				for (int j = 0; j < nv; ++j) {
					math::Vec3f pos;
					if (meshAppliesTransform) {
						pos = transform.apply(vertices[j].position, meshExt.pivot * meshExt.size);
					} else if (meshExt.applyTransform) {
						pos = vertices[j].position + math::Vec3f(vmesh->getOffset()) - meshExt.pivot * meshExt.size;
					} else {
						pos = vertices[j].position;
					}
					if (!preserveHierarchy) {
						pos *= scale;
					}
					verts[j] = {pos.x, pos.y, pos.z};
				}
				ufbxw_mesh_set_vertices(ws, wMesh, ufbxw_copy_vec3_array(ws, verts.data(), nv));
				if (!vmesh->getNormalVector().empty()) {
					core::DynamicArray<ufbxw_vec3> normals(nv);
					for (int j = 0; j < nv; ++j) {
						const math::Vec3f normal = math::normalize(normalMatrix * vmesh->getNormalVector()[j]);
						normals[j] = {normal.x, normal.y, normal.z};
					}
					ufbxw_mesh_set_normals(ws, wMesh, ufbxw_copy_vec3_array(ws, normals.data(), nv), UFBXW_ATTRIBUTE_MAPPING_VERTEX);
				}

				core::DynamicArray<int32_t> triIndices(ni);
				for (int j = 0; j < ni; ++j) {
					triIndices[j] = (int32_t)indices[j];
				}
				ufbxw_mesh_set_triangles(ws, wMesh, ufbxw_copy_int_array(ws, triIndices.data(), ni));

				if (withColor) {
					const scenegraph::SceneGraphNode &graphNode = sceneGraph.node(meshExt.nodeId);
					const palette::Palette &palette = graphNode.palette();
					core::DynamicArray<ufbxw_vec4> colors(nv);
					for (int j = 0; j < nv; ++j) {
						const color::RGBA rgba = palette.color(vertices[j].colorIndex);
						colors[j] = {(double)rgba.r / 255.0, (double)rgba.g / 255.0,
									 (double)rgba.b / 255.0, (double)rgba.a / 255.0};
					}
					ufbxw_mesh_attribute_desc colorDesc;
					core_memset(&colorDesc, 0, sizeof(colorDesc));
					colorDesc.mapping = UFBXW_ATTRIBUTE_MAPPING_VERTEX;
					colorDesc.values = ufbxw_copy_vec4_array(ws, colors.data(), nv).id;
					colorDesc.generate_indices = true;
					ufbxw_mesh_set_attribute(ws, wMesh, UFBXW_MESH_ATTRIBUTE_COLOR, 0, &colorDesc);
				}

				if (withTexCoords) {
					const voxel::UVArray &uvs = vmesh->getUVVector();
					core::DynamicArray<ufbxw_vec2> uvData(nv);
					if (!uvs.empty() && meshExt.texture && meshExt.texture->isLoaded()) {
						for (int j = 0; j < nv; ++j) {
							uvData[j] = {(double)uvs[j].x, (double)(1.0f - uvs[j].y)};
						}
					} else {
						// Palette UV fallback
						for (int j = 0; j < nv; ++j) {
							const math::Vec2f uv = paletteUV(vertices[j].colorIndex);
							uvData[j] = {(double)uv.x, (double)uv.y};
						}
					}
					ufbxw_mesh_attribute_desc uvDesc;
					core_memset(&uvDesc, 0, sizeof(uvDesc));
					uvDesc.mapping = UFBXW_ATTRIBUTE_MAPPING_VERTEX;
					uvDesc.values = ufbxw_copy_vec2_array(ws, uvData.data(), nv).id;
					uvDesc.generate_indices = true;
					ufbxw_mesh_set_attribute(ws, wMesh, UFBXW_MESH_ATTRIBUTE_UV, 0, &uvDesc);
				}

				const palette::Palette &palette = sgNode.palette();
				int32_t colorToSlot[palette::PaletteMaxColors];
				core_memset(colorToSlot, -1, sizeof(colorToSlot));
				int32_t numSlots = 0;
				const int numFaces = ni / 3;
				for (int f = 0; f < numFaces; ++f) {
					const uint8_t colorIndex = vertices[indices[f * 3]].colorIndex;
					if (colorToSlot[colorIndex] == -1) {
						colorToSlot[colorIndex] = numSlots++;
					}
				}

				core::DynamicArray<uint8_t> slotToColor(numSlots);
				for (int colorIndex = 0; colorIndex < palette::PaletteMaxColors; ++colorIndex) {
					if (colorToSlot[colorIndex] != -1) {
						slotToColor[colorToSlot[colorIndex]] = (uint8_t)colorIndex;
					}
				}

				for (int slot = 0; slot < numSlots; ++slot) {
					const uint8_t colorIndex = slotToColor[slot];
					const palette::Material &palMat = palette.material(colorIndex);
					const color::RGBA rgba = palette.color(colorIndex);
					ufbxw_material wMat = ufbxw_create_material(ws, UFBXW_MATERIAL_FBX_PHONG);

					char materialName[32];
					core::String::formatBuf(materialName, sizeof(materialName), "palette_%d", (int)colorIndex);
					ufbxw_set_name(ws, wMat.id, materialName);
					ufbxw_set_vec3(ws, wMat.id, "DiffuseColor",
								   {rgba.r / 255.0, rgba.g / 255.0, rgba.b / 255.0});
					ufbxw_set_real(ws, wMat.id, "SpecularFactor",
								   palMat.has(palette::MaterialProperty::MaterialSpecular) ? palMat.specular : 0.0f);
					if (palMat.has(palette::MaterialProperty::MaterialRoughness)) {
						const double inverseRoughness = 10.0 * (1.0 - (double)palMat.roughness);
						ufbxw_set_real(ws, wMat.id, "ShininessExponent", inverseRoughness * inverseRoughness);
						ufbxw_add_real(ws, wMat.id, "roughness", UFBXW_PROP_TYPE_USER_NUMBER, palMat.roughness);
					}
					if (palMat.has(palette::MaterialProperty::MaterialMetal)) {
						ufbxw_add_real(ws, wMat.id, "metalness", UFBXW_PROP_TYPE_USER_NUMBER, palMat.metal);
					}
					if (palMat.has(palette::MaterialProperty::MaterialIndexOfRefraction)) {
						ufbxw_add_real(ws, wMat.id, "specular_IOR", UFBXW_PROP_TYPE_USER_NUMBER,
									   palMat.indexOfRefraction);
					}
					if (palMat.has(palette::MaterialProperty::MaterialEmit)) {
						ufbxw_set_real(ws, wMat.id, "EmissiveFactor", palMat.emit);
					}
					ufbxw_node_set_material(ws, wNode, (size_t)slot, wMat);
				}

				core::DynamicArray<int32_t> faceMaterials(numFaces);
				for (int f = 0; f < numFaces; ++f) {
					faceMaterials[f] = colorToSlot[vertices[indices[f * 3]].colorIndex];
				}
				ufbxw_mesh_set_face_material(ws, wMesh, ufbxw_copy_int_array(ws, faceMaterials.data(), numFaces));
			}
		}

		// Export animations
		for (const core::String &animName : sceneGraph.animations()) {
			if (!sgNode.allKeyFrames().hasKey(animName)) {
				continue;
			}
			const scenegraph::SceneGraphKeyFrames &kfs = sgNode.keyFrames(animName);
			if (kfs.size() <= 1) {
				continue;
			}
			ufbxw_anim_layer layer;
			if (!animLayerMap.get(animName, layer)) {
				continue;
			}
			ufbxw_anim_prop animT = ufbxw_node_animate_translation(ws, wNode, layer);
			ufbxw_anim_prop animR = ufbxw_node_animate_rotation(ws, wNode, layer);
			ufbxw_anim_prop animS = ufbxw_node_animate_scaling(ws, wNode, layer);
			for (const scenegraph::SceneGraphKeyFrame &kf : kfs) {
				const ufbxw_ktime time = (ufbxw_ktime)kf.frameIdx * UFBXW_KTIME_SECOND / fps;
				scenegraph::SceneGraphTransform pose = kf.transform();
				convertFbxLightAxes(pose, directedLight, parentDirectedLight, true);
				const math::Vec3f &kt = pose.localTranslation();
				ufbxw_anim_add_keyframe_vec3(ws, animT, time, {kt.x, kt.y, kt.z}, UFBXW_KEYFRAME_LINEAR);
				const math::Quatf &kr = pose.localOrientation();
				const math::Vec3f euler = math::degrees(math::eulerAngles(kr));
				ufbxw_anim_add_keyframe_vec3(ws, animR, time, {euler.x, euler.y, euler.z}, UFBXW_KEYFRAME_LINEAR);
				const math::Vec3f &ks = pose.localScale();
				ufbxw_anim_add_keyframe_vec3(ws, animS, time, {ks.x, ks.y, ks.z}, UFBXW_KEYFRAME_LINEAR);
			}
		}

		for (const core::UUID &childUUID : sgNode.children()) {
			const scenegraph::SceneGraphNode *child = sceneGraph.findNodeByUUID(childUUID);
			if (child != nullptr) {
				self(self, *child, wNode, directedLight);
			}
		}
	};

	const scenegraph::SceneGraphNode &root = sceneGraph.root();
	ufbxw_node exportRoot = ufbxw_null_node;
	if (preserveHierarchy && scale != math::Vec3f(1.0f)) {
		exportRoot = ufbxw_create_node(ws);
		ufbxw_set_name(ws, exportRoot.id, "Scene Scale");
		ufbxw_node_set_scaling(ws, exportRoot, {scale.x, scale.y, scale.z});
	}
	for (const core::UUID &childUUID : root.children()) {
		const scenegraph::SceneGraphNode *child = sceneGraph.findNodeByUUID(childUUID);
		if (child != nullptr) {
			createNodes(createNodes, *child, exportRoot, false);
		}
	}

	ufbxw_prepare_opts prepOpts = ufbxw_default_prepare_opts;
	ufbxw_prepare_scene(ws, &prepOpts);

	struct WriteCtx {
		io::SeekableWriteStream *stream;
	};
	WriteCtx wCtx;
	wCtx.stream = &stream;

	ufbxw_write_stream wStream;
	core_memset(&wStream, 0, sizeof(wStream));
	wStream.user = &wCtx;
	wStream.write_fn = [](void *user, uint64_t offset, const void *data, size_t size) -> bool {
		WriteCtx *c = (WriteCtx *)user;
		if (c->stream->seek((int64_t)offset) == -1) {
			return false;
		}
		return c->stream->write(data, size) == (int64_t)size;
	};

	ufbxw_save_opts saveOpts;
	core_memset(&saveOpts, 0, sizeof(saveOpts));
	saveOpts.format = UFBXW_SAVE_FORMAT_BINARY;

	ufbxw_error wError;
	const bool ok = ufbxw_save_stream(ws, &wStream, &saveOpts, &wError);
	if (!ok) {
		Log::error("Failed to save FBX binary: %s", wError.description);
	}

	ufbxw_free_scene(ws);
	return ok;
}

namespace priv {

static void *_ufbx_alloc(void *, size_t size) {
	return core_malloc(size);
}

static void _ufbx_free(void *, void *mem, size_t) {
	core_free(mem);
}

static void *_ufbx_realloc_fn(void *user, void *old_ptr, size_t old_size, size_t new_size) {
	return core_realloc(old_ptr, new_size);
}

static size_t _ufbx_read_fn(void *user, void *data, size_t size) {
	io::SeekableReadStream *stream = (io::SeekableReadStream *)user;
	const int ret = stream->read(data, size);
	if (ret < 0) {
		return 0;
	}
	return (size_t)ret;
}

static bool _ufbx_skip_fn(void *user, size_t size) {
	io::SeekableReadStream *stream = (io::SeekableReadStream *)user;
	return stream->skip((int64_t)size) != -1;
}

static uint64_t _ufbx_size_fn(void *user) {
	io::SeekableReadStream *stream = (io::SeekableReadStream *)user;
	return (uint64_t)stream->size();
}

static inline math::Vec2f _ufbx_to_vec2(const ufbx_vec2 &v) {
	return math::Vec2f((float)v.x, (float)v.y);
}

static inline math::Vec3f _ufbx_to_vec3(const ufbx_vec3 &v) {
	return math::Vec3f((float)v.x, (float)v.y, (float)v.z);
}

static inline math::Vec4f _ufbx_to_vec4(const ufbx_vec4 &v) {
	return math::Vec4f((float)v.x, (float)v.y, (float)v.z, (float)v.w);
}

static inline core::String _ufbx_to_string(const ufbx_string &s) {
	return core::String(s.data, s.length);
}

// Convert a ufbx_vec3 from the scene's coordinate axes into engine axes
// (assumed right=X, up=Y, front=Z). The scene provides a `ufbx_coordinate_axes`
// struct where each component is one of the `ufbx_coordinate_axis` enum values
// (eg. UFBX_COORDINATE_AXIS_POSITIVE_Z). We map components and signs
// accordingly so we don't rely on ad-hoc swaps.
static inline ufbx_vec3 _ufbx_axes_to_engine(const ufbx_vec3 &v, const ufbx_coordinate_axes &axes) {
	auto get_comp = [&](ufbx_coordinate_axis a) -> float {
		switch (a) {
		case UFBX_COORDINATE_AXIS_POSITIVE_X:
			return v.x;
		case UFBX_COORDINATE_AXIS_NEGATIVE_X:
			return -v.x;
		case UFBX_COORDINATE_AXIS_POSITIVE_Y:
			return v.y;
		case UFBX_COORDINATE_AXIS_NEGATIVE_Y:
			return -v.y;
		case UFBX_COORDINATE_AXIS_POSITIVE_Z:
			return v.z;
		case UFBX_COORDINATE_AXIS_NEGATIVE_Z:
			return -v.z;
		default:
			return 0.0f;
		}
	};
	ufbx_vec3 out;
	out.x = get_comp(axes.right);
	out.y = get_comp(axes.up);
	out.z = get_comp(axes.front);
	return out;
}

static inline math::Quatf _ufbx_to_quat(const ufbx_quat &v) {
	return math::Quatf::wxyz((float)v.w, (float)v.x, (float)v.y, (float)v.z);
}

static inline void _ufbx_to_transform(scenegraph::SceneGraphTransform &transform, const ufbx_transform &ufbxTransform,
									  const math::Vec3f &scale) {
	transform.setLocalTranslation(priv::_ufbx_to_vec3(ufbxTransform.translation) * scale);
	transform.setLocalOrientation(priv::_ufbx_to_quat(ufbxTransform.rotation));
	transform.setLocalScale(priv::_ufbx_to_vec3(ufbxTransform.scale));
}

static inline void _ufbx_to_transform(scenegraph::SceneGraphTransform &transform, const ufbx_scene *ufbxScene,
									  const ufbx_node *ufbxNode, const math::Vec3f &scale) {
	_ufbx_to_transform(transform, ufbxNode->local_transform, scale);
}

static color::RGBA _ufbx_to_rgba(const ufbx_material_map &materialMap) {
	math::Vec4f color(1.0f);
	if (materialMap.value_components == 1) {
		color = math::Vec4f(materialMap.value_real, materialMap.value_real, materialMap.value_real, 1.0f);
	} else if (materialMap.value_components == 3) {
		color = math::Vec4f(_ufbx_to_vec3(materialMap.value_vec3), 1.0f);
	} else if (materialMap.value_components == 4) {
		color = _ufbx_to_vec4(materialMap.value_vec4);
	}
	return color::getRGBA(color);
}

} // namespace priv

int FBXFormat::addMeshNode(const ufbx_scene *ufbxScene, const ufbx_node *ufbxNode, const core::String &filename,
						   const io::ArchivePtr &archive, scenegraph::SceneGraph &sceneGraph, int parent,
						   const math::Vec3f &scale, core::IProgress *progress, int meshCount, int &meshIdx) const {
	Log::debug("Add model node");
	// Keep the mesh's local origin so lights and geometry share its node transform.
	const bool preserveTransform = ufbxScene->lights.count > 0;
	ufbx_vec2 ufbxDefaultUV;
	core_memset(&ufbxDefaultUV, 0, sizeof(ufbxDefaultUV));
	const ufbx_mesh *ufbxMesh = ufbxNode->mesh;
	core_assert(ufbxMesh != nullptr);

	const size_t numTriIndices = ufbxMesh->max_face_triangles * 3;
	voxel::IndexArray triIndices(numTriIndices);

	Mesh mesh;
	mesh.vertices.reserve(numTriIndices);
	mesh.indices.reserve(numTriIndices);

	Log::debug("There are %i materials in the mesh", (int)ufbxMesh->materials.count);
	Log::debug("Vertex colors: %s", ufbxMesh->vertex_color.exists ? "true" : "false");
	Log::debug("UV coordinates: %s", ufbxMesh->vertex_uv.exists ? "true" : "false");
	Log::debug("Scene meter scale: %f", ufbxScene->settings.unit_meters);
	Log::debug("Scene original meter scale: %f", ufbxScene->settings.original_unit_meters);
	Log::debug("Scene original up axis: %i", ufbxScene->settings.original_axis_up);

	for (const ufbx_mesh_part &ufbxMeshPart : ufbxMesh->material_parts) {
		if (ufbxMeshPart.num_triangles == 0) {
			continue;
		}

		mesh.reserveAdditionalTris(ufbxMeshPart.num_triangles);

		const ufbx_material *ufbxMaterial = nullptr;
		if (ufbxMeshPart.index < ufbxMesh->materials.count) {
			ufbxMaterial = ufbxMesh->materials[ufbxMeshPart.index];
		}
		Log::debug("Faces: %i - material: %s (mesh part index: %u)", (int)ufbxMeshPart.num_faces,
				   ufbxMaterial ? "yes" : "no", ufbxMeshPart.index);

		MeshMaterialPtr mat = createMaterial("default");

		bool useUVs = ufbxMesh->vertex_uv.exists;
		if (ufbxMaterial) {
			const core::String &matname = priv::_ufbx_to_string(ufbxMaterial->name);
			if (matname.empty()) {
				Log::warn("No material name, using default");
			} else {
				mat = createMaterial(matname);
			}

			const ufbx_material_texture *ufbxMaterialTexture = nullptr;
			for (size_t i = 0; i < ufbxMaterial->textures.count; ++i) {
				ufbxMaterialTexture = &ufbxMaterial->textures[i];
				if (ufbxMaterialTexture) {
					break;
				}
			}

			const ufbx_texture *ufbxTexture = ufbxMaterialTexture ? ufbxMaterialTexture->texture : nullptr;
			if (ufbxTexture) {
				const core::String &fbxTextureFilename = priv::_ufbx_to_string(ufbxTexture->relative_filename);
				const core::String &textureName = lookupTexture(filename, fbxTextureFilename, archive);
				if (!textureName.empty()) {
					const image::ImagePtr &tex = image::loadImage(textureName);
					if (tex->isLoaded()) {
						Log::debug("Use image %s", textureName.c_str());
						mat->texture = tex;
					} else {
						useUVs = false;
					}
				} else {
					Log::debug("Failed to load image %s for material %s", fbxTextureFilename.c_str(), matname.c_str());
					useUVs = false;
				}
			} else if (useUVs) {
				Log::warn("Mesh has UV coordinates but no texture assigned in material %s", matname.c_str());
				useUVs = false;
			}
			if (ufbxMaterial->features.pbr.enabled) {
				if (ufbxMaterial->pbr.base_factor.has_value) {
					mat->baseColorFactor = (float)ufbxMaterial->pbr.base_factor.value_real;
				}
				if (ufbxMaterial->pbr.base_color.has_value) {
					mat->baseColor = priv::_ufbx_to_rgba(ufbxMaterial->pbr.base_color);
				}
				if (ufbxMaterial->pbr.metalness.has_value) {
					mat->material.setValue(palette::MaterialProperty::MaterialMetal,
										   ufbxMaterial->pbr.metalness.value_real);
				}
				if (ufbxMaterial->pbr.roughness.has_value) {
					mat->material.setValue(palette::MaterialProperty::MaterialRoughness,
										   ufbxMaterial->pbr.roughness.value_real);
				}
				if (ufbxMaterial->pbr.specular_ior.has_value) {
					mat->material.setValue(palette::MaterialProperty::MaterialIndexOfRefraction,
										   ufbxMaterial->pbr.specular_ior.value_real);
				}
				if (ufbxMaterial->pbr.opacity.has_value) {
					mat->transparency = 1.0f - ufbxMaterial->pbr.opacity.value_real;
				}
				if (ufbxMaterial->pbr.glossiness.has_value) {
					mat->material.setValue(palette::MaterialProperty::MaterialPhase,
										   ufbxMaterial->pbr.glossiness.value_real);
				}
				if (ufbxMaterial->pbr.specular_factor.has_value) {
					mat->material.setValue(palette::MaterialProperty::MaterialSpecular,
										   ufbxMaterial->pbr.specular_factor.value_real);
				}
				if (ufbxMaterial->pbr.emission_factor.has_value) {
					mat->material.setValue(palette::MaterialProperty::MaterialEmit,
										   ufbxMaterial->pbr.emission_factor.value_real);
				}
				if (ufbxMaterial->pbr.emission_color.has_value) {
					mat->emitColor = priv::_ufbx_to_rgba(ufbxMaterial->pbr.emission_color);
				}
			} else {
				// if (ufbxMaterial->fbx.diffuse_factor.has_value) {
				// 	mat->baseColorFactor = (float)ufbxMaterial->fbx.diffuse_factor.value_real;
				// }
				// if (ufbxMaterial->fbx.diffuse_color.has_value) {
				// 	mat->baseColor = priv::_ufbx_to_rgba(ufbxMaterial->fbx.diffuse_color);
				// }
				if (ufbxMaterial->fbx.specular_factor.has_value) {
					mat->material.setValue(palette::MaterialProperty::MaterialSpecular,
										   ufbxMaterial->fbx.specular_factor.value_real);
				}
				if (ufbxMaterial->fbx.specular_exponent.has_value) {
					const float exponent = (float)ufbxMaterial->fbx.specular_exponent.value_real;
					const float roughness = 1.0f - math::clamp(exponent / 100.0f, 0.0f, 1.0f);
					mat->material.setValue(palette::MaterialProperty::MaterialRoughness, roughness);
				}
				if (ufbxMaterial->fbx.reflection_factor.has_value) {
					mat->material.setValue(palette::MaterialProperty::MaterialIndexOfRefraction,
										   ufbxMaterial->fbx.reflection_factor.value_real);
				}
				if (ufbxMaterial->fbx.emission_factor.has_value) {
					mat->material.setValue(palette::MaterialProperty::MaterialEmit,
										   ufbxMaterial->fbx.emission_factor.value_real);
				}
				if (ufbxMaterial->fbx.emission_color.has_value) {
					mat->emitColor = priv::_ufbx_to_rgba(ufbxMaterial->fbx.emission_color);
				}
				// if (ufbxMaterial->fbx.transparency_factor.has_value) {
				// 	mat->transparency = 1.0f - ufbxMaterial->fbx.transparency_factor.value_real;
				// }
			}
			// FBX Phong has no standard fields for these PBR properties.
			if (ufbx_find_prop(&ufbxMaterial->props, "metalness") != nullptr) {
				mat->material.setValue(palette::MaterialProperty::MaterialMetal,
									   (float)ufbx_find_real(&ufbxMaterial->props, "metalness", 0.0));
			}
			if (ufbx_find_prop(&ufbxMaterial->props, "roughness") != nullptr) {
				mat->material.setValue(palette::MaterialProperty::MaterialRoughness,
									   (float)ufbx_find_real(&ufbxMaterial->props, "roughness", 0.0));
			}
			if (ufbx_find_prop(&ufbxMaterial->props, "specular_IOR") != nullptr) {
				mat->material.setValue(palette::MaterialProperty::MaterialIndexOfRefraction,
									   (float)ufbx_find_real(&ufbxMaterial->props, "specular_IOR", 0.0));
			}
		} else {
			Log::debug("No material assigned for mesh");
			useUVs = false;
		}
		mesh.materials.emplace_back(core::move(mat));
		const MeshMaterialIndex materialIndex = mesh.materials.size() - 1;

		for (size_t fi = 0; fi < ufbxMeshPart.num_faces; fi++) {
			const ufbx_face ufbxFace = ufbxMesh->faces[ufbxMeshPart.face_indices[fi]];
			const size_t numTris = ufbx_triangulate_face(triIndices.data(), numTriIndices, ufbxMesh, ufbxFace);

			for (size_t vi = 0; vi < numTris; vi++) {
				voxelformat::MeshTri meshTri;
				meshTri.materialIdx = materialIndex;
				const uint32_t idx0 = triIndices[vi * 3 + 0];
				const uint32_t idx1 = triIndices[vi * 3 + 1];
				const uint32_t idx2 = triIndices[vi * 3 + 2];
				ufbx_vec3 vertex0 = ufbx_get_vertex_vec3(&ufbxMesh->vertex_position, idx0);
				ufbx_vec3 vertex1 = ufbx_get_vertex_vec3(&ufbxMesh->vertex_position, idx1);
				ufbx_vec3 vertex2 = ufbx_get_vertex_vec3(&ufbxMesh->vertex_position, idx2);

				vertex0 = priv::_ufbx_axes_to_engine(vertex0, ufbxScene->settings.axes);
				vertex1 = priv::_ufbx_axes_to_engine(vertex1, ufbxScene->settings.axes);
				vertex2 = priv::_ufbx_axes_to_engine(vertex2, ufbxScene->settings.axes);

				// TODO: VOXELFORMAT: transform here - see issue
				// https://github.com/vengi-voxel/vengi/issues/447
				meshTri.setVertices(priv::_ufbx_to_vec3(vertex0), priv::_ufbx_to_vec3(vertex1),
									priv::_ufbx_to_vec3(vertex2));
				if (ufbxMesh->vertex_color.exists) {
					const ufbx_vec4 &color0 = ufbx_get_vertex_vec4(&ufbxMesh->vertex_color, idx0);
					const ufbx_vec4 &color1 = ufbx_get_vertex_vec4(&ufbxMesh->vertex_color, idx1);
					const ufbx_vec4 &color2 = ufbx_get_vertex_vec4(&ufbxMesh->vertex_color, idx2);
					meshTri.setColor(color::getRGBA(priv::_ufbx_to_vec4(color0)),
									 color::getRGBA(priv::_ufbx_to_vec4(color1)),
									 color::getRGBA(priv::_ufbx_to_vec4(color2)));
				}
				if (useUVs) {
					const ufbx_vec2 &uv0 = ufbx_get_vertex_vec2(&ufbxMesh->vertex_uv, idx0);
					const ufbx_vec2 &uv1 = ufbx_get_vertex_vec2(&ufbxMesh->vertex_uv, idx1);
					const ufbx_vec2 &uv2 = ufbx_get_vertex_vec2(&ufbxMesh->vertex_uv, idx2);
					meshTri.setUVs(priv::_ufbx_to_vec2(uv0), priv::_ufbx_to_vec2(uv1), priv::_ufbx_to_vec2(uv2));
				}
				mesh.addTriangle(meshTri);
			}
		}
	}
	const core::String &name = priv::_ufbx_to_string(ufbxNode->name);
	int nodeId;
	if (progress != nullptr && meshCount > 0) {
		core::ProgressRange range(*progress, (float)meshIdx / (float)meshCount,
								  (float)(meshIdx + 1) / (float)meshCount);
		range.setText(name.c_str());
		nodeId = importMesh(name, sceneGraph, core::move(mesh), parent, !preserveTransform, &range);
		++meshIdx;
	} else {
		nodeId = importMesh(name, sceneGraph, core::move(mesh), parent, !preserveTransform, progress);
	}
	if (nodeId < 0) {
		Log::error("Failed to voxelize node %s", name.c_str());
		return nodeId;
	}

	scenegraph::SceneGraphNode &sceneGraphNode = sceneGraph.node(nodeId);
	sceneGraphNode.setVisible(ufbxNode->visible);
	if (preserveTransform) {
		priv::_ufbx_to_transform(sceneGraphNode.transform(0), ufbxNode->local_transform, scale);
	}

	for (const ufbx_prop &ufbxProp : ufbxNode->props.props) {
		if ((ufbxProp.flags & UFBX_PROP_FLAG_NO_VALUE) != 0) {
			continue;
		}
		sceneGraphNode.setProperty(priv::_ufbx_to_string(ufbxProp.name), priv::_ufbx_to_string(ufbxProp.value_str));
	}
	return nodeId;
}

static scenegraph::FrameIndex _timeToFrame(double time, double timeBegin, int fps) {
	return core_max(0, (scenegraph::FrameIndex)((time - timeBegin) * fps + 0.5));
}

static void _insertFrameSorted(core::DynamicArray<scenegraph::FrameIndex> &frames, scenegraph::FrameIndex f) {
	for (size_t j = 0; j < frames.size(); ++j) {
		if (frames[j] == f) {
			return;
		}
		if (frames[j] > f) {
			frames.insert(frames.begin() + j, f);
			return;
		}
	}
	frames.push_back(f);
}

void FBXFormat::importAnimations(const ufbx_scene *ufbxScene, scenegraph::SceneGraph &sceneGraph,
								 const core::Map<const ufbx_node *, int> &ufbxNodeMap, const math::Vec3f &scale) const {
	const int fps = ufbxScene->settings.frames_per_second > 0 ? (int)ufbxScene->settings.frames_per_second : 30;

	for (const ufbx_anim_stack *stack : ufbxScene->anim_stacks) {
		const core::String &animId = priv::_ufbx_to_string(stack->name);

		ufbx_bake_opts bakeOpts;
		core_memset(&bakeOpts, 0, sizeof(bakeOpts));
		bakeOpts.temp_allocator.allocator.alloc_fn = priv::_ufbx_alloc;
		bakeOpts.temp_allocator.allocator.free_fn = priv::_ufbx_free;
		bakeOpts.temp_allocator.allocator.realloc_fn = priv::_ufbx_realloc_fn;
		bakeOpts.result_allocator.allocator.alloc_fn = priv::_ufbx_alloc;
		bakeOpts.result_allocator.allocator.free_fn = priv::_ufbx_free;
		bakeOpts.result_allocator.allocator.realloc_fn = priv::_ufbx_realloc_fn;
		bakeOpts.resample_rate = (double)fps;
		bakeOpts.key_reduction_enabled = true;
		bakeOpts.key_reduction_rotation = true;

		ufbx_error bakeError;
		ufbx_baked_anim *bake = ufbx_bake_anim(ufbxScene, stack->anim, &bakeOpts, &bakeError);
		if (!bake) {
			char err[512];
			ufbx_format_error(err, sizeof(err), &bakeError);
			Log::warn("Failed to bake animation '%s': %s", animId.c_str(), err);
			continue;
		}

		const double timeBegin = bake->key_time_min;
		const scenegraph::FrameIndex maxFrame = _timeToFrame(bake->key_time_max, timeBegin, fps);

		for (size_t ni = 0; ni < bake->nodes.count; ++ni) {
			const ufbx_baked_node &bakedNode = bake->nodes.data[ni];
			const ufbx_node *ufbxNode = ufbxScene->nodes.data[bakedNode.typed_id];

			int sgNodeId = InvalidNodeId;
			if (!ufbxNodeMap.get(ufbxNode, sgNodeId)) {
				continue;
			}
			if (!sceneGraph.hasNode(sgNodeId)) {
				continue;
			}
			scenegraph::SceneGraphNode &sceneGraphNode = sceneGraph.node(sgNodeId);

			if (!sceneGraphNode.setAnimation(animId)) {
				continue;
			}

			core::DynamicArray<scenegraph::FrameIndex> frames;
			for (size_t i = 0; i < bakedNode.translation_keys.count; ++i) {
				const scenegraph::FrameIndex f = _timeToFrame(bakedNode.translation_keys.data[i].time, timeBegin, fps);
				if (f <= maxFrame) {
					_insertFrameSorted(frames, f);
				}
			}
			for (size_t i = 0; i < bakedNode.rotation_keys.count; ++i) {
				const scenegraph::FrameIndex f = _timeToFrame(bakedNode.rotation_keys.data[i].time, timeBegin, fps);
				if (f <= maxFrame) {
					_insertFrameSorted(frames, f);
				}
			}
			for (size_t i = 0; i < bakedNode.scale_keys.count; ++i) {
				const scenegraph::FrameIndex f = _timeToFrame(bakedNode.scale_keys.data[i].time, timeBegin, fps);
				if (f <= maxFrame) {
					_insertFrameSorted(frames, f);
				}
			}

			if (frames.empty()) {
				continue;
			}

			Log::debug("Import %i keyframes for animation '%s' on node '%s'", (int)frames.size(), animId.c_str(),
					   sceneGraphNode.name().c_str());

			for (size_t i = 0; i < frames.size(); ++i) {
				const scenegraph::FrameIndex frameIdx = frames[i];
				const double time = timeBegin + (double)frameIdx / (double)fps;
				scenegraph::KeyFrameIndex kfIdx = sceneGraphNode.addKeyFrame(frameIdx);
				if (kfIdx == InvalidKeyFrame) {
					kfIdx = sceneGraphNode.keyFrameForFrame(frameIdx);
					if (kfIdx == InvalidKeyFrame) {
						continue;
					}
				}
				scenegraph::SceneGraphKeyFrame &kf = sceneGraphNode.keyFrame(kfIdx);
				kf.interpolation = scenegraph::InterpolationType::Linear;
				scenegraph::SceneGraphTransform &transform = kf.transform();
				const ufbx_vec3 t = ufbx_evaluate_baked_vec3(bakedNode.translation_keys, time);
				transform.setLocalTranslation(priv::_ufbx_to_vec3(t) * scale);
				const ufbx_quat r = ufbx_evaluate_baked_quat(bakedNode.rotation_keys, time);
				transform.setLocalOrientation(priv::_ufbx_to_quat(r));
				const ufbx_vec3 s = ufbx_evaluate_baked_vec3(bakedNode.scale_keys, time);
				transform.setLocalScale(priv::_ufbx_to_vec3(s));
				const auto &parent = sceneGraph.node(sceneGraph.parentId(sceneGraphNode));
				convertFbxLightAxes(transform, hasDirectedLight(sceneGraphNode), hasDirectedLight(parent), false);
			}
		}

		ufbx_free_baked_anim(bake);
	}
}

int FBXFormat::addGroupNode(const ufbx_scene *ufbxScene, const ufbx_node *ufbxNode, scenegraph::SceneGraph &sceneGraph,
							int parent, const math::Vec3f &scale) const {
	scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Group);
	node.setName(priv::_ufbx_to_string(ufbxNode->name));

	scenegraph::KeyFrameIndex keyFrameIdx = 0;
	scenegraph::SceneGraphTransform &transform = node.keyFrame(keyFrameIdx).transform();
	priv::_ufbx_to_transform(transform, ufbxScene, ufbxNode, scale);
	node.setTransform(keyFrameIdx, transform);

	return sceneGraph.emplace(core::move(node), parent);
}

int FBXFormat::addCameraNode(const ufbx_scene *ufbxScene, const ufbx_node *ufbxNode, scenegraph::SceneGraph &sceneGraph,
							 int parent, const math::Vec3f &scale) const {
	Log::debug("Add camera node");
	const ufbx_camera *ufbxCamera = ufbxNode->camera;
	core_assert(ufbxCamera != nullptr);

	scenegraph::SceneGraphNodeCamera camNode;
	camNode.setName(priv::_ufbx_to_string(ufbxNode->name));
	camNode.setAspectRatio((float)ufbxCamera->aspect_ratio);
	camNode.setNearPlane((float)ufbxCamera->near_plane);
	camNode.setFarPlane((float)ufbxCamera->far_plane);
	if (ufbxCamera->projection_mode == UFBX_PROJECTION_MODE_PERSPECTIVE) {
		camNode.setPerspective();
		camNode.setFieldOfView((int)ufbxCamera->field_of_view_deg.x);
	} else if (ufbxCamera->projection_mode == UFBX_PROJECTION_MODE_ORTHOGRAPHIC) {
		camNode.setOrthographic();
		camNode.setWidth((int)ufbxCamera->orthographic_size.x);
		camNode.setHeight((int)ufbxCamera->orthographic_size.y);
	}
	scenegraph::SceneGraphTransform transform;
	priv::_ufbx_to_transform(transform, ufbxScene, ufbxNode, scale);
	scenegraph::KeyFrameIndex keyFrameIdx = 0;
	camNode.setTransform(keyFrameIdx, transform);

	return sceneGraph.emplace(core::move(camNode), parent);
}

static scenegraph::LightType fbxLightType(const ufbx_light *light) {
	if (light == nullptr) {
		return scenegraph::LightType::Max;
	}
	switch (light->type) {
	case UFBX_LIGHT_POINT:
		return scenegraph::LightType::Point;
	case UFBX_LIGHT_SPOT:
		return scenegraph::LightType::Spot;
	case UFBX_LIGHT_DIRECTIONAL:
		return scenegraph::LightType::Directional;
	default:
		return scenegraph::LightType::Max;
	}
}

static int addFbxLight(const ufbx_node &node, scenegraph::LightType type, scenegraph::SceneGraph &graph,
					   int parent, const math::Vec3f &scale) {
	const ufbx_light &source = *node.light;
	scenegraph::SceneGraphNodeLight light;
	light.setName(priv::_ufbx_to_string(node.name));
	light.setLightType(type);
	light.setIntensity((float)source.intensity);
	light.setVisible(node.visible && source.cast_light);
	const math::Vec3f linear = priv::_ufbx_to_vec3(source.color);
	if (math::all(math::isfinite(linear))) {
		light.setLightColor(color::getRGBA(math::Vec4f(color::linearToSrgb(math::clamp(linear, 0.0f, 1.0f)), 1.0f)));
	}
	if (type != scenegraph::LightType::Directional) {
		const bool finiteRange = ufbx_find_bool(&source.props, "EnableFarAttenuation", false);
		const float range = finiteRange ? (float)ufbx_find_real(&source.props, "FarAttenuationEnd", 0.0) : 0.0f;
		const math::Vec3f absScale = math::abs(scale);
		light.setRange(range * math::max(absScale.x, math::max(absScale.y, absScale.z)));
	}
	if (type == scenegraph::LightType::Spot) {
		light.setConeAngle((float)source.outer_angle);
		light.setInnerConeAngle((float)source.inner_angle);
	}
	priv::_ufbx_to_transform(light.transform(0), node.local_transform, scale);
	return graph.emplace(core::move(light), parent);
}

int FBXFormat::addNode_r(const ufbx_scene *ufbxScene, const ufbx_node *ufbxNode, const core::String &filename,
						 const io::ArchivePtr &archive, scenegraph::SceneGraph &sceneGraph, int parent,
						 const math::Vec3f &scale, core::Map<const ufbx_node *, int> &ufbxNodeMap,
						 core::IProgress *progress, int meshCount, int &meshIdx) const {
	int nodeId = parent;
	const scenegraph::LightType lightType = fbxLightType(ufbxNode->light);
	if (ufbxNode->attrib_type == UFBX_ELEMENT_MESH) {
		nodeId = addMeshNode(ufbxScene, ufbxNode, filename, archive, sceneGraph, parent, scale, progress, meshCount, meshIdx);
	} else if (ufbxNode->attrib_type == UFBX_ELEMENT_CAMERA) {
		nodeId = addCameraNode(ufbxScene, ufbxNode, sceneGraph, parent, scale);
	} else if (lightType != scenegraph::LightType::Max) {
		nodeId = addFbxLight(*ufbxNode, lightType, sceneGraph, parent, scale);
	} else {
		nodeId = addGroupNode(ufbxScene, ufbxNode, sceneGraph, parent, scale);
	}
	if (nodeId == InvalidNodeId) {
		Log::error("Failed to add node with parent %i", parent);
		return nodeId;
	}

	if (nodeId != parent) {
		auto &node = sceneGraph.node(nodeId);
		convertFbxLightAxes(node.transform(0), hasDirectedLight(node), hasDirectedLight(sceneGraph.node(parent)), false);
	}
	ufbxNodeMap.put(ufbxNode, nodeId);

	for (const ufbx_node *ufbxChildNode : ufbxNode->children) {
		const int newNodeId = addNode_r(ufbxScene, ufbxChildNode, filename, archive, sceneGraph, nodeId, scale,
									   ufbxNodeMap, progress, meshCount, meshIdx);
		if (newNodeId == InvalidNodeId) {
			const core::String name = priv::_ufbx_to_string(ufbxChildNode->name);
			Log::warn("Failed to add child node '%s', skipping", name.c_str());
		}
	}
	return nodeId;
}

static void configureUFBXOpts(ufbx_load_opts &ufbxOpts, const core::String &filename) {
	core_memset(&ufbxOpts, 0, sizeof(ufbxOpts));

	ufbxOpts.temp_allocator.allocator.alloc_fn = priv::_ufbx_alloc;
	ufbxOpts.temp_allocator.allocator.free_fn = priv::_ufbx_free;
	ufbxOpts.temp_allocator.allocator.realloc_fn = priv::_ufbx_realloc_fn;

	ufbxOpts.result_allocator.allocator.alloc_fn = priv::_ufbx_alloc;
	ufbxOpts.result_allocator.allocator.free_fn = priv::_ufbx_free;
	ufbxOpts.result_allocator.allocator.realloc_fn = priv::_ufbx_realloc_fn;

	ufbxOpts.path_separator = '/';

	// TODO: VOXELFORMAT: see issue https://github.com/vengi-voxel/vengi/issues/227
	ufbxOpts.target_axes = ufbx_axes_right_handed_y_up;
	ufbxOpts.target_camera_axes = ufbxOpts.target_axes;
	ufbxOpts.space_conversion = UFBX_SPACE_CONVERSION_MODIFY_GEOMETRY;
	ufbxOpts.geometry_transform_handling = UFBX_GEOMETRY_TRANSFORM_HANDLING_MODIFY_GEOMETRY_NO_FALLBACK;
	ufbxOpts.inherit_mode_handling = UFBX_INHERIT_MODE_HANDLING_IGNORE;
	ufbxOpts.pivot_handling = UFBX_PIVOT_HANDLING_ADJUST_TO_PIVOT;
	ufbxOpts.generate_missing_normals = false; // we don't load them yet but generate them with the Tri class

	ufbxOpts.raw_filename.data = filename.c_str();
	ufbxOpts.raw_filename.size = filename.size();
}

static void configureUFBXStream(core::ScopedPtr<io::SeekableReadStream> &stream, ufbx_stream &ufbxStream) {
	core_memset(&ufbxStream, 0, sizeof(ufbxStream));
	ufbxStream.user = stream;
	ufbxStream.read_fn = priv::_ufbx_read_fn;
	ufbxStream.skip_fn = priv::_ufbx_skip_fn;
	ufbxStream.size_fn = priv::_ufbx_size_fn;
	ufbxStream.close_fn = nullptr;
}

bool FBXFormat::voxelizeGroups(const core::String &filename, const io::ArchivePtr &archive,
							   scenegraph::SceneGraph &sceneGraph, const LoadContext &ctx) {
	core::ScopedPtr<io::SeekableReadStream> stream(archive->readStream(filename));
	if (!stream) {
		Log::error("Could not load file %s", filename.c_str());
		return false;
	}
	ufbx_stream ufbxStream;
	configureUFBXStream(stream, ufbxStream);

	ufbx_load_opts ufbxOpts;
	configureUFBXOpts(ufbxOpts, filename);

	ufbx_error ufbxError;

	ufbx_scene *ufbxScene = ufbx_load_stream(&ufbxStream, &ufbxOpts, &ufbxError);
	if (ufbxError.type != UFBX_ERROR_NONE) {
		char err[4096];
		ufbx_format_error(err, sizeof(err), &ufbxError);
		Log::error("Error while loading fbx: %s", err);
	}
	if (!ufbxScene) {
		Log::error("Failed to load fbx scene: %s", ufbxError.description.data);
		return false;
	}

	Log::debug("right: %i, up: %i, front: %i", ufbxScene->settings.axes.right, ufbxScene->settings.axes.up,
			   ufbxScene->settings.axes.front);

	for (const ufbx_anim_stack *stack : ufbxScene->anim_stacks) {
		sceneGraph.addAnimation(priv::_ufbx_to_string(stack->name));
	}

	math::Vec3f sceneMins{std::numeric_limits<float>::max()};
	math::Vec3f sceneMaxs{std::numeric_limits<float>::lowest()};
	for (size_t mi = 0; mi < ufbxScene->meshes.count; ++mi) {
		const ufbx_mesh *ufbxMesh = ufbxScene->meshes[mi];
		for (size_t vi = 0; vi < ufbxMesh->vertex_position.values.count; ++vi) {
			const ufbx_vec3 v = priv::_ufbx_axes_to_engine(ufbxMesh->vertex_position.values[vi], ufbxScene->settings.axes);
			const math::Vec3f gv = priv::_ufbx_to_vec3(v);
			sceneMins = math::min(sceneMins, gv);
			sceneMaxs = math::max(sceneMaxs, gv);
		}
	}
	const math::Vec3f scale = getInputScale(sceneMins, sceneMaxs);

	const int nodeMapCapacity = core_max(2, (int)ufbxScene->nodes.count);
	core::Map<const ufbx_node *, int> ufbxNodeMap(nodeMapCapacity);
	const int meshCount = (int)ufbxScene->meshes.count;
	int meshIdx = 0;
	if (addNode_r(ufbxScene, ufbxScene->root_node, filename, archive, sceneGraph, sceneGraph.root().id(), scale,
				  ufbxNodeMap, ctx.progress, meshCount, meshIdx) < 0) {
		Log::error("Failed to add root child node");
		ufbx_free_scene(ufbxScene);
		return false;
	}

	importAnimations(ufbxScene, sceneGraph, ufbxNodeMap, scale);

	// Use skin deformers to parent mesh nodes under their primary bone.
	// This makes the bone animation propagate to the mesh nodes.
	sceneGraph.updateTransforms();
	for (size_t mi = 0; mi < ufbxScene->meshes.count; ++mi) {
		const ufbx_mesh *ufbxMesh = ufbxScene->meshes[mi];
		if (ufbxMesh->skin_deformers.count == 0) {
			continue;
		}
		// Find the mesh's ufbx_node
		const ufbx_node *meshNode = nullptr;
		if (ufbxMesh->instances.count > 0) {
			meshNode = ufbxMesh->instances[0];
		}
		if (!meshNode) {
			continue;
		}
		// Find the vengi node for this mesh using the ufbx_node-to-nodeId map
		int meshNodeId = InvalidNodeId;
		if (!ufbxNodeMap.get(meshNode, meshNodeId)) {
			continue;
		}

		// Find the primary bone (highest total weight) from the first skin deformer
		const ufbx_skin_deformer *skin = ufbxMesh->skin_deformers[0];
		const ufbx_node *bestBone = nullptr;
		size_t bestCount = 0;
		for (const ufbx_skin_cluster *cluster : skin->clusters) {
			if (cluster->bone_node && cluster->num_weights > bestCount) {
				bestCount = cluster->num_weights;
				bestBone = cluster->bone_node;
			}
		}
		if (!bestBone) {
			continue;
		}

		// Find the vengi node for this bone using the ufbx_node-to-nodeId map
		int boneNodeId = InvalidNodeId;
		if (!ufbxNodeMap.get(bestBone, boneNodeId)) {
			continue;
		}

		const core::String meshName = priv::_ufbx_to_string(meshNode->name);
		const core::String boneName = priv::_ufbx_to_string(bestBone->name);
		Log::debug("Re-parenting mesh '%s' under bone '%s'", meshName.c_str(), boneName.c_str());
		sceneGraph.changeParent(meshNodeId, boneNodeId, scenegraph::NodeMoveFlag::KeepWorldTransform);

		// Copy Default keyframes to all other animations so the mesh stays at the
		// correct relative position regardless of which animation is active
		scenegraph::SceneGraphNode &meshSgNode = sceneGraph.node(meshNodeId);
		if (meshSgNode.allKeyFrames().hasKey(DEFAULT_ANIMATION)) {
			const scenegraph::SceneGraphKeyFrames defaultKfs = meshSgNode.keyFrames(DEFAULT_ANIMATION);
			for (const core::String &animName : sceneGraph.animations()) {
				if (animName == DEFAULT_ANIMATION) {
					continue;
				}
				meshSgNode.setAnimation(animName);
				meshSgNode.setKeyFrames(defaultKfs);
			}
			meshSgNode.setAnimation(DEFAULT_ANIMATION);
		}
	}

	sceneGraph.updateTransforms();
	sceneGraph.setAnimation(DEFAULT_ANIMATION);

	ufbx_free_scene(ufbxScene);
	return !sceneGraph.empty() || !sceneGraph.empty(scenegraph::SceneGraphNodeType::Light);
}

image::ImagePtr FBXFormat::loadScreenshot(const core::String &filename, const io::ArchivePtr &archive,
										  const LoadContext &ctx) {
	core::ScopedPtr<io::SeekableReadStream> stream(archive->readStream(filename));
	if (!stream) {
		Log::error("Could not load file %s", filename.c_str());
		return image::ImagePtr();
	}
	ufbx_stream ufbxStream;
	configureUFBXStream(stream, ufbxStream);

	ufbx_load_opts ufbxOpts;
	configureUFBXOpts(ufbxOpts, filename);

	ufbxOpts.raw_filename.data = filename.c_str();
	ufbxOpts.raw_filename.size = filename.size();

	ufbx_error ufbxError;

	ufbx_scene *ufbxScene = ufbx_load_stream(&ufbxStream, &ufbxOpts, &ufbxError);
	if (ufbxError.type != UFBX_ERROR_NONE) {
		char err[4096];
		ufbx_format_error(err, sizeof(err), &ufbxError);
		ufbx_free_scene(ufbxScene);
		Log::error("Error while loading fbx file %s: %s", filename.c_str(), err);
		return image::ImagePtr();
	}
	if (!ufbxScene) {
		Log::error("Failed to load fbx scene: %s", filename.c_str());
		return image::ImagePtr();
	}
	if (ufbxScene->metadata.thumbnail.width <= 0 || ufbxScene->metadata.thumbnail.height <= 0 ||
		ufbxScene->metadata.thumbnail.data.size <= 0) {
		Log::debug("Invalid thumbnail data in fbx file %s", filename.c_str());
		ufbx_free_scene(ufbxScene);
		return image::ImagePtr();
	}

	const int w = (int)ufbxScene->metadata.thumbnail.width;
	const int h = (int)ufbxScene->metadata.thumbnail.height;
	Log::debug("Found thumbnail in fbx file %s with size %ix%i", filename.c_str(), w, h);
	const int bpp = (int)ufbxScene->metadata.thumbnail.format == UFBX_THUMBNAIL_FORMAT_RGBA_32 ? 4 : 3;
	const int rowStride = w * bpp;
	image::ImagePtr img(image::createEmptyImage("screenshot"));
	img->resize(w, h);
	const uint8_t *src = (const uint8_t *)ufbxScene->metadata.thumbnail.data.data;
	for (int y = 0; y < h; ++y) {
		const uint8_t *s = src + (size_t)(h - 1 - y) * rowStride;
		io::MemoryReadStream rowStream(s, rowStride);
		for (int x = 0; x < w; ++x) {
			uint8_t r = 0, g = 0, b = 0, a = 255;
			if (bpp == 4) {
				rowStream.readUInt8(r);
				rowStream.readUInt8(g);
				rowStream.readUInt8(b);
				rowStream.readUInt8(a);
			} else {
				rowStream.readUInt8(r);
				rowStream.readUInt8(g);
				rowStream.readUInt8(b);
			}
			img->setColor(x, y, color::RGBA(r, g, b, a));
		}
	}
	img->markLoaded();
	ufbx_free_scene(ufbxScene);
	return img;
}

} // namespace voxelformat
