/**
 * @file
 */

#include "USDFormat.h"
#include "USDArchiveResolver.h"
#include "USDMaterial.h"
#include "color/ColorUtil.h"
#include "core/Log.h"
#include "core/StringUtil.h"
#include "io/File.h"
#include "io/FileStream.h"
#include "math/Mat4f.h"
#include "palette/Palette.h"
#include "scenegraph/SceneGraph.h"
#include "scenegraph/SceneGraphTransform.h"
#include <limits.h>
#include <pxr/base/arch/fileSystem.h>
#include <pxr/base/tf/fileUtils.h>
#include <pxr/usd/usd/primRange.h>
#include <pxr/usd/usd/stage.h>
#include <pxr/usd/usdGeom/mesh.h>
#include <pxr/usd/usdGeom/metrics.h>
#include <pxr/usd/usdGeom/primvarsAPI.h>
#include <pxr/usd/usdGeom/xform.h>
#include <pxr/usd/usdGeom/xformCache.h>
#include <pxr/usd/usdSkel/animMapper.h>
#include <pxr/usd/usdSkel/animQuery.h>
#include <pxr/usd/usdSkel/animation.h>
#include <pxr/usd/usdSkel/bindingAPI.h>
#include <pxr/usd/usdSkel/cache.h>
#include <pxr/usd/usdSkel/root.h>
#include <pxr/usd/usdSkel/skeletonQuery.h>
#include <pxr/usd/usdSkel/skinningQuery.h>
#include <pxr/usd/usdUtils/usdzPackage.h>

namespace voxelformat {
namespace {

constexpr double USD_FPS = 24.0;

class USDTempDirectory {
public:
	const core::String path{pxr::ArchMakeTmpSubdir(pxr::ArchGetTmpDir(), "vengi-usd").c_str()};

	~USDTempDirectory() {
		if (!path.empty()) {
			pxr::TfRmTree(path.c_str(), pxr::TfWalkIgnoreErrorHandler);
		}
	}
};

struct USDSkin {
	pxr::UsdSkelSkinningQuery query;
	pxr::UsdSkelSkeletonQuery skeleton;
	pxr::VtMatrix4dArray rest;
	pxr::VtTokenArray joints;

	bool transforms(const pxr::UsdTimeCode &time, pxr::VtMatrix4dArray &local,
					pxr::VtMatrix4dArray *skelSpace = nullptr) const {
		pxr::VtMatrix4dArray matrices;
		if (!skeleton.ComputeSkinningTransforms(&matrices, time)) {
			return false;
		}
		if (const auto &mapper = query.GetJointMapper()) {
			if (!mapper->RemapTransforms(matrices, &local)) {
				return false;
			}
		} else {
			local = matrices;
		}
		if (skelSpace) {
			*skelSpace = core::move(matrices);
		}
		return true;
	}
};

uint8_t colorByte(float value) {
	return math::isfinite(value) ? (uint8_t)(math::clamp(value, 0.0f, 1.0f) * 255.0f + 0.5f) : 0;
}

math::Mat4f toVengiMatrix(const pxr::GfMatrix4d &matrix) {
	math::Mat4f result(1.0f);
	for (int col = 0; col < 4; ++col) {
		for (int row = 0; row < 4; ++row) {
			result[col][row] = (float)matrix[col][row];
		}
	}
	return result;
}

pxr::GfMatrix4d toUsdMatrix(const math::Mat4f &matrix) {
	pxr::GfMatrix4d result(1.0);
	for (int row = 0; row < 4; ++row) {
		for (int col = 0; col < 4; ++col) {
			result[row][col] = matrix[row][col];
		}
	}
	return result;
}

void appendSampleTimes(const pxr::UsdPrim &prim, core::DynamicArray<double> &times) {
	std::vector<double> authored;
	if (const pxr::UsdGeomXformable xform{prim}; xform && xform.TransformMightBeTimeVarying()) {
		xform.GetTimeSamples(&authored);
		times.append(authored.data(), authored.size());
	}
	if (const pxr::UsdGeomImageable imageable{prim};
		imageable && imageable.GetVisibilityAttr().ValueMightBeTimeVarying()) {
		imageable.GetVisibilityAttr().GetTimeSamples(&authored);
		times.append(authored.data(), authored.size());
	}
	if (const pxr::UsdSkelAnimation animation{prim}; animation) {
		for (const pxr::UsdAttribute &attr :
			 {animation.GetTranslationsAttr(), animation.GetRotationsAttr(), animation.GetScalesAttr()}) {
			attr.GetTimeSamples(&authored);
			times.append(authored.data(), authored.size());
		}
	}
}

double firstTimeCode(const pxr::UsdStageRefPtr &stage) {
	if (stage->HasAuthoredTimeCodeRange()) {
		return stage->GetStartTimeCode();
	}
	core::DynamicArray<double> times;
	for (const pxr::UsdPrim &prim : stage->Traverse(pxr::UsdTraverseInstanceProxies())) {
		appendSampleTimes(prim, times);
	}
	if (times.empty()) {
		return 0.0;
	}
	double first = times.front();
	for (double time : times) {
		first = math::min(first, time);
	}
	return first;
}

void applyAnimation(const pxr::UsdGeomMesh &mesh, const pxr::GfMatrix4d &rest, double start, const math::Vec3f &scale,
					bool zUp, scenegraph::SceneGraphNode &node, const USDSkin &skin, size_t joint) {
	const pxr::UsdStageWeakPtr stage = mesh.GetPrim().GetStage();
	core::DynamicArray<double> times;
	for (pxr::UsdPrim prim = mesh.GetPrim(); prim && !prim.IsPseudoRoot(); prim = prim.GetParent()) {
		appendSampleTimes(prim, times);
	}
	if (skin.skeleton) {
		if (const pxr::UsdSkelAnimQuery &animation = skin.skeleton.GetAnimQuery(); animation) {
			std::vector<double> authored;
			animation.GetJointTransformTimeSamples(&authored);
			times.append(authored.data(), authored.size());
		}
		for (pxr::UsdPrim prim = skin.skeleton.GetPrim(); prim && !prim.IsPseudoRoot(); prim = prim.GetParent()) {
			appendSampleTimes(prim, times);
		}
	}
	if (times.empty()) {
		return;
	}
	times.push_back(start);
	core::sort(times.begin(), times.end(), [](double lhs, double rhs) { return lhs < rhs; });

	const math::Vec3f origin = node.transform(0).localTranslation();
	pxr::GfMatrix4d basis(1.0), importScale(1.0), translate(1.0);
	if (zUp) {
		basis = pxr::GfMatrix4d(1, 0, 0, 0, 0, 0, -1, 0, 0, 1, 0, 0, 0, 0, 0, 1);
	}
	basis *= importScale.SetScale(pxr::GfVec3d(scale.x, scale.y, scale.z));
	double determinant;
	const pxr::GfMatrix4d inverted = (rest * basis).GetInverse(&determinant, math::epsilond);
	translate.SetTranslateOnly(pxr::GfVec3d(origin.x, origin.y, origin.z));
	pxr::UsdGeomXformCache transforms;
	const bool held = stage->GetInterpolationType() == pxr::UsdInterpolationTypeHeld;
	const double fps = stage->GetTimeCodesPerSecond();
	for (size_t i = 0; i < times.size(); ++i) {
		const double sample = times[i];
		if (i > 0 && sample == times[i - 1]) {
			continue;
		}
		const double index = math::round((sample - start) * USD_FPS / fps);
		if (!math::isfinite(index) || index < 0 || index > INT_MAX) {
			continue;
		}
		const scenegraph::FrameIndex frame = (scenegraph::FrameIndex)index;
		scenegraph::KeyFrameIndex key = node.addKeyFrame(frame);
		if (key == InvalidKeyFrame) {
			key = node.keyFrameForFrame(frame);
		}
		scenegraph::SceneGraphKeyFrame &keyframe = node.keyFrame(key);
		keyframe.interpolation = held ? scenegraph::InterpolationType::Instant : scenegraph::InterpolationType::Linear;
		const pxr::UsdTimeCode time(sample);
		keyframe.visibility = mesh.ComputeVisibility(time) == pxr::UsdGeomTokens->invisible
								  ? scenegraph::KeyFrameVisibility::Hidden
								  : scenegraph::KeyFrameVisibility::Visible;
		if (frame != 0 && math::abs(determinant) > math::epsilond) {
			transforms.SetTime(time);
			pxr::GfMatrix4d world = transforms.GetLocalToWorldTransform(mesh.GetPrim());
			if (skin.skeleton) {
				pxr::VtMatrix4dArray matrices;
				if (!skin.transforms(time, matrices) || joint >= matrices.size()) {
					continue;
				}
				world = matrices[joint] * transforms.GetLocalToWorldTransform(skin.skeleton.GetPrim());
			}
			keyframe.transform().setLocalMatrix(toVengiMatrix(translate * inverted * world * basis));
		}
	}
}

bool readMesh(const pxr::UsdGeomMesh &usdMesh, const pxr::UsdTimeCode &time, pxr::UsdGeomXformCache &transforms,
			  bool zUp, USDSkin &skin, core::DynamicArray<Mesh> &parts) {
	pxr::VtVec3fArray points;
	pxr::VtIntArray counts, indices;
	if (!usdMesh.GetPointsAttr().Get(&points, time) || !usdMesh.GetFaceVertexCountsAttr().Get(&counts, time) ||
		!usdMesh.GetFaceVertexIndicesAttr().Get(&indices, time) || indices.size() > INT_MAX ||
		counts.size() > INT_MAX) {
		return false;
	}

	pxr::VtVec3fArray colors;
	pxr::VtFloatArray opacities;
	const pxr::UsdGeomPrimvar displayColor = usdMesh.GetDisplayColorPrimvar();
	const pxr::UsdGeomPrimvar displayOpacity = usdMesh.GetDisplayOpacityPrimvar();
	displayColor.ComputeFlattened(&colors, time);
	displayOpacity.ComputeFlattened(&opacities, time);
	const pxr::TfToken colorInterpolation = displayColor.GetInterpolation();
	const pxr::TfToken opacityInterpolation = displayOpacity.GetInterpolation();
	const pxr::GfVec3f baseColor(0.5f);
	core::DynamicArray<MeshMaterialIndex> faceMaterials;
	faceMaterials.resize(counts.size());
	MeshMaterialArray materials;
	core::DynamicArray<USDMaterialUV> uvs;
	if (!readUSDMaterials(usdMesh, time, faceMaterials, materials, uvs)) {
		return false;
	}

	pxr::GfMatrix4d transform = transforms.GetLocalToWorldTransform(usdMesh.GetPrim());
	pxr::VtIntArray jointIndices;
	pxr::VtFloatArray jointWeights;
	core::DynamicArray<float> jointScores;
	int influenceCount = 0;
	if (skin.skeleton) {
		const pxr::VtTokenArray skeletonOrder = skin.skeleton.GetJointOrder();
		if (!skin.query.GetJointOrder(&skin.joints)) {
			skin.joints = skeletonOrder;
		}
		pxr::VtMatrix4dArray skelSpace;
		influenceCount = skin.query.GetNumInfluencesPerComponent();
		if (influenceCount <= 0 || skin.joints.empty() ||
			!skin.query.ComputeVaryingJointInfluences(points.size(), &jointIndices, &jointWeights, time) ||
			jointIndices.size() != jointWeights.size() ||
			jointIndices.size() / (size_t)influenceCount != points.size() ||
			!skin.transforms(time, skin.rest, &skelSpace) || skin.rest.size() != skin.joints.size()) {
			return false;
		}
		for (size_t i = 0; i < jointIndices.size(); ++i) {
			if (jointIndices[i] < 0 || (size_t)jointIndices[i] >= skin.joints.size() ||
				!math::isfinite(jointWeights[i]) || jointWeights[i] < 0.0f) {
				return false;
			}
		}
		if (!skin.query.ComputeSkinnedPoints(skelSpace, &points, time)) {
			return false;
		}
		transform = transforms.GetLocalToWorldTransform(skin.skeleton.GetPrim());
		jointScores.resize(skin.joints.size());
		for (pxr::GfMatrix4d &matrix : skin.rest) {
			matrix *= transform;
		}
	}
	parts.resize(skin.skeleton ? skin.joints.size() : 1);
	for (Mesh &part : parts) {
		part.materials.append(materials.data(), materials.size());
	}

	pxr::TfToken orientation;
	usdMesh.GetOrientationAttr().Get(&orientation, time);
	const bool reverseWinding = (orientation == pxr::UsdGeomTokens->leftHanded) != transform.IsLeftHanded();
	int offset = 0;
	for (int face = 0; face < (int)counts.size(); ++face) {
		const int count = counts[face];
		if (count < 3 || count > (int)indices.size() - offset) {
			return false;
		}
		voxel::IndexArray polygon;
		polygon.reserve(count);
		size_t joint = 0;
		if (influenceCount > 0) {
			core_memset(jointScores.data(), 0, jointScores.size() * sizeof(float));
			for (int i = 0; i < count; ++i) {
				const int point = indices[offset + i];
				if (point < 0 || (size_t)point >= points.size()) {
					return false;
				}
				const size_t influence = (size_t)point * influenceCount;
				for (int j = 0; j < influenceCount; ++j) {
					jointScores[jointIndices[influence + j]] += jointWeights[influence + j];
				}
			}
			// A Vengi model transforms rigidly. Assign each face to its strongest joint.
			for (size_t j = 1; j < jointScores.size(); ++j) {
				if (jointScores[j] > jointScores[joint]) {
					joint = j;
				}
			}
		}
		Mesh &mesh = parts[joint];
		for (int i = 0; i < count; ++i) {
			const int corner = offset + (reverseWinding ? count - 1 - i : i);
			const int point = indices[corner];
			if (point < 0 || (size_t)point >= points.size()) {
				return false;
			}
			const pxr::GfVec3d pos = transform.Transform(pxr::GfVec3d(points[point]));
			MeshVertex vertex;
			vertex.pos = zUp ? math::Vec3f(pos[0], pos[2], -pos[1]) : math::Vec3f(pos[0], pos[1], pos[2]);
			if (!math::all(math::isfinite(vertex.pos))) {
				return false;
			}
			const int colorIdx = usdPrimvarIndex(colorInterpolation, face, point, corner);
			const int opacityIdx = usdPrimvarIndex(opacityInterpolation, face, point, corner);
			const pxr::GfVec3f &rgb = (size_t)colorIdx < colors.size() ? colors[colorIdx] : baseColor;
			const float opacity = (size_t)opacityIdx < opacities.size() ? opacities[opacityIdx] : 1.0f;
			vertex.color = color::RGBA(colorByte(color::linearToSrgb(rgb[0])), colorByte(color::linearToSrgb(rgb[1])),
									   colorByte(color::linearToSrgb(rgb[2])), colorByte(opacity));
			vertex.materialIdx = faceMaterials[face];
			if (vertex.materialIdx >= 0) {
				vertex.uv = uvs[vertex.materialIdx].at(face, point, corner);
			}
			polygon.push_back((voxel::IndexType)mesh.vertices.size());
			mesh.vertices.push_back(vertex);
		}
		mesh.polygons.push_back(core::move(polygon));
		offset += count;
	}
	return offset == (int)indices.size();
}

} // namespace

bool USDFormat::loadStage(const core::String &filename, const io::ArchivePtr &archive,
						  scenegraph::SceneGraph &sceneGraph, const LoadContext &ctx) {
	if (!initializeUSDArchiveResolver()) {
		return false;
	}
	const USDArchiveContext archiveContext(archive);
	const pxr::UsdStageRefPtr stage = pxr::UsdStage::Open(archiveContext.identifier(filename).c_str());
	if (!stage) {
		Log::error("Could not open USD stage '%s'", filename.c_str());
		return false;
	}

	const double start = firstTimeCode(stage);
	const pxr::UsdTimeCode time(start);
	pxr::UsdGeomXformCache transforms(time);
	const bool zUp = pxr::UsdGeomGetStageUpAxis(stage) == pxr::UsdGeomTokens->z;
	pxr::UsdSkelCache skeletons;
	bool imported = false;
	for (const pxr::UsdPrim &prim : stage->Traverse(pxr::UsdTraverseInstanceProxies())) {
		if (ctx.progressRef().cancelled()) {
			return false;
		}
		if (const pxr::UsdSkelRoot root{prim}; root) {
			skeletons.Populate(root, pxr::UsdTraverseInstanceProxies());
		}
		const pxr::UsdGeomMesh usdMesh(prim);
		if (!usdMesh) {
			continue;
		}
		USDSkin skin;
		skin.query = skeletons.GetSkinningQuery(prim);
		if (skin.query && skin.query.HasJointInfluences()) {
			skin.skeleton = skeletons.GetSkelQuery(pxr::UsdSkelBindingAPI(prim).GetInheritedSkeleton());
		}
		core::DynamicArray<Mesh> parts;
		if (!readMesh(usdMesh, time, transforms, zUp, skin, parts)) {
			Log::error("Invalid USD mesh '%s'", prim.GetPath().GetText());
			return false;
		}
		const core::String displayName(prim.GetDisplayName().c_str());
		const core::String name = displayName.empty() ? core::String(prim.GetName().GetText()) : displayName;
		for (size_t joint = 0; joint < parts.size(); ++joint) {
			Mesh &part = parts[joint];
			if (part.polygons.empty()) {
				continue;
			}
			const core::String partName = skin.skeleton ? name + " " + skin.joints[joint].GetText() : name;
			const int nodeId = importMesh(partName, sceneGraph, core::move(part), 0, true, ctx.progress);
			if (nodeId == InvalidNodeId) {
				return false;
			}
			if (!collectingInputBounds()) {
				scenegraph::SceneGraphNode &node = sceneGraph.node(nodeId);
				const pxr::GfMatrix4d rest =
					skin.skeleton ? skin.rest[joint] : transforms.GetLocalToWorldTransform(prim);
				applyAnimation(usdMesh, rest, start, sceneInputScale(), zUp, node, skin, joint);
				if (node.keyFrames()->size() == 1) {
					node.setVisible(usdMesh.ComputeVisibility(time) != pxr::UsdGeomTokens->invisible);
				}
			}
			imported = true;
		}
	}
	return imported;
}

bool USDFormat::saveStage(const scenegraph::SceneGraph &sceneGraph, const ChunkMeshes &meshes,
						  const core::String &filename, const io::ArchivePtr &archive, const math::Vec3f &scale,
						  bool withColor, bool withTexCoords) {
	if (!initializeUSDArchiveResolver()) {
		return false;
	}
	const USDTempDirectory temp;
	if (temp.path.empty()) {
		return false;
	}
	const bool packaged = io::isA(filename, packageFormat());
	const core::String extension = packaged ? core::String("usdc") : core::string::extractExtension(filename).toLower();
	const core::String layerPath = core::string::path(temp.path, "scene." + extension);
	const pxr::UsdStageRefPtr stage = pxr::UsdStage::CreateNew(layerPath.c_str());
	if (!stage || !pxr::UsdGeomSetStageUpAxis(stage, pxr::UsdGeomTokens->y) ||
		!pxr::UsdGeomSetStageMetersPerUnit(stage, pxr::UsdGeomLinearUnits::centimeters)) {
		return false;
	}
	const pxr::UsdGeomXform root = pxr::UsdGeomXform::Define(stage, pxr::SdfPath("/Scene"));
	if (!root) {
		return false;
	}
	stage->SetDefaultPrim(root.GetPrim());
	const scenegraph::FrameIndex lastFrame = sceneGraph.maxFrames();
	if (lastFrame > 0) {
		stage->SetFramesPerSecond(USD_FPS);
		stage->SetTimeCodesPerSecond(USD_FPS);
		stage->SetStartTimeCode(0.0);
		stage->SetEndTimeCode(lastFrame);
	}
	int meshNumber = 0;
	core::DynamicArray<core::String> textureFiles;
	for (const ChunkMeshExt &entry : meshes) {
		const scenegraph::SceneGraphNode &node = sceneGraph.node(entry.nodeId);
		pxr::VtVec3fArray points, colors;
		pxr::VtFloatArray opacities;
		pxr::VtIntArray indices;
		pxr::VtVec2fArray texCoords;
		USDMaterialFaces materialFaces;
		bool bakeTexture = withTexCoords && entry.texture && entry.texture->isLoaded();
		for (const voxel::Mesh &mesh : entry.mesh->mesh) {
			if (mesh.getUVVector().size() != mesh.getNoOfVertices()) {
				bakeTexture = false;
				break;
			}
		}
		for (const voxel::Mesh &mesh : entry.mesh->mesh) {
			if (mesh.isEmpty()) {
				continue;
			}
			if (mesh.getNoOfVertices() > (size_t)INT_MAX - points.size() || mesh.getNoOfIndices() % 3 != 0) {
				return false;
			}
			const int offset = (int)points.size();
			for (size_t i = 0; i < mesh.getNoOfVertices(); ++i) {
				const voxel::VoxelVertex &vertex = mesh.getRawVertexData()[i];
				const math::Vec3f &pos = vertex.position;
				points.emplace_back(pos.x, pos.y, pos.z);
				if (bakeTexture) {
					const math::Vec2f &uv = mesh.getUVVector()[i];
					texCoords.emplace_back(uv.x, uv.y);
				}
				if (withColor) {
					const color::RGBA color = node.palette().color(vertex.colorIndex);
					colors.emplace_back(color::srgbToLinear(color.r), color::srgbToLinear(color.g),
										color::srgbToLinear(color.b));
					opacities.push_back(color.a / 255.0f);
				}
			}
			for (size_t i = 0; i < mesh.getNoOfIndices(); ++i) {
				const voxel::IndexType vertex = mesh.getRawIndexData()[i];
				if (i % 3 == 0) {
					const uint8_t paletteIndex = mesh.getRawVertexData()[vertex].colorIndex;
					materialFaces[paletteIndex].push_back((int)indices.size() / 3);
				}
				indices.push_back(offset + (int)vertex);
			}
		}
		if (indices.empty()) {
			continue;
		}
		const core::String name = core::String::format("Mesh%d", ++meshNumber);
		const pxr::SdfPath path = root.GetPath().AppendChild(pxr::TfToken(name.c_str()));
		const pxr::UsdGeomMesh mesh = pxr::UsdGeomMesh::Define(stage, path);
		const pxr::VtIntArray counts(indices.size() / 3, 3);
		if (!mesh || !mesh.GetPrim().SetDisplayName(entry.name.c_str()) ||
			!mesh.CreateSubdivisionSchemeAttr().Set(pxr::UsdGeomTokens->none) || !mesh.CreatePointsAttr().Set(points) ||
			!mesh.CreateFaceVertexCountsAttr().Set(counts) || !mesh.CreateFaceVertexIndicesAttr().Set(indices)) {
			return false;
		}
		if (withColor && (!mesh.CreateDisplayColorPrimvar(pxr::UsdGeomTokens->vertex).Set(colors) ||
						  !mesh.CreateDisplayOpacityPrimvar(pxr::UsdGeomTokens->vertex).Set(opacities))) {
			return false;
		}
		core::String texture;
		if (bakeTexture) {
			const core::String stem = core::string::sanitizeFilename(core::string::extractFilename(filename));
			const core::String textureFile = core::String::format("%s_%s.png", stem.c_str(), name.c_str());
			const core::String texturePath = core::string::path(temp.path, textureFile);
			io::FileStream textureStream(core::make_shared<io::File>(texturePath.c_str(), io::FileMode::SysWrite));
			if (!textureStream.valid() || !image::writePNG(entry.texture, textureStream) ||
				!pxr::UsdGeomPrimvarsAPI(mesh)
					 .CreatePrimvar(pxr::TfToken("st"), pxr::SdfValueTypeNames->TexCoord2fArray,
									pxr::UsdGeomTokens->vertex)
					 .Set(texCoords)) {
				return false;
			}
			textureFiles.push_back(textureFile);
			texture = "./" + textureFile;
		}
		if (!writeUSDMaterials(mesh, node.palette(), materialFaces, texture, withColor)) {
			return false;
		}
		const pxr::UsdGeomXformOp xform = mesh.AddTransformOp();
		const pxr::UsdAttribute visibility = mesh.CreateVisibilityAttr();
		scenegraph::FrameIndex lastNodeFrame = 0;
		for (const scenegraph::SceneGraphNode *ancestor = &node; ancestor;
			 ancestor = sceneGraph.parentNode(*ancestor)) {
			lastNodeFrame = math::max(lastNodeFrame, ancestor->maxFrame());
		}
		for (int64_t frame = 0; frame <= lastNodeFrame; ++frame) {
			if (stopExecution()) {
				return false;
			}
			const pxr::UsdTimeCode time =
				lastNodeFrame > 0 ? pxr::UsdTimeCode((double)frame) : pxr::UsdTimeCode::Default();
			const math::Mat4f matrix =
				math::scale(scale) * sceneGraph.worldMatrix(node, (scenegraph::FrameIndex)frame, entry.applyTransform);
			if (!xform.Set(toUsdMatrix(matrix), time) ||
				!visibility.Set(sceneGraph.visibleForFrame(node, (scenegraph::FrameIndex)frame)
									? pxr::UsdGeomTokens->inherited
									: pxr::UsdGeomTokens->invisible,
								time)) {
				return false;
			}
		}
	}
	if (meshNumber == 0 || !stage->GetRootLayer()->Save()) {
		return false;
	}
	const core::String outputPath = packaged ? core::string::path(temp.path, "scene.usdz") : layerPath;
	if (packaged && !pxr::UsdUtilsCreateNewUsdzPackage(pxr::SdfAssetPath(layerPath.c_str()), outputPath.c_str())) {
		return false;
	}
	if (!packaged) {
		const core::String dir = core::string::extractDir(filename);
		for (const core::String &textureFile : textureFiles) {
			const core::String texturePath = core::string::path(temp.path, textureFile);
			io::FileStream textureStream(core::make_shared<io::File>(texturePath.c_str(), io::FileMode::SysRead));
			if (!textureStream.valid() || !archive->write(core::string::path(dir, textureFile), textureStream)) {
				return false;
			}
		}
	}
	io::FileStream stream(core::make_shared<io::File>(outputPath.c_str(), io::FileMode::SysRead));
	return stream.valid() && archive->write(filename, stream);
}

} // namespace voxelformat
