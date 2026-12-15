/**
 * @file
 */

#pragma once

#include "MeshMaterial.h"
#include "core/collection/Array.h"
#include "palette/Palette.h"
#include <pxr/usd/usdGeom/mesh.h>

namespace voxelformat {

struct USDMaterialUV {
	pxr::VtVec2fArray values;
	pxr::TfToken interpolation;
	pxr::GfVec2f scale{1.0f};
	pxr::GfVec2f translation{0.0f};
	float rotation = 0.0f;

	math::Vec2f at(int face, int point, int corner) const;
};

using USDMaterialFaces = core::Array<pxr::VtIntArray, palette::PaletteMaxColors>;

int usdPrimvarIndex(const pxr::TfToken &interpolation, int face, int point, int corner);
bool readUSDMaterials(const pxr::UsdGeomMesh &mesh, const pxr::UsdTimeCode &time,
					  core::DynamicArray<MeshMaterialIndex> &faceMaterials, MeshMaterialArray &materials,
					  core::DynamicArray<USDMaterialUV> &uvs);
bool writeUSDMaterials(const pxr::UsdGeomMesh &mesh, const palette::Palette &palette, const USDMaterialFaces &faces,
					   const core::String &texture, bool withColor);

} // namespace voxelformat
