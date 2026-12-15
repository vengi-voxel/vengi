/**
 * @file
 */

#pragma once

#include "MeshFormat.h"

namespace voxelformat {

class USDFormat final : public MeshFormat {
private:
	bool loadStage(const core::String &filename, const io::ArchivePtr &archive, scenegraph::SceneGraph &sceneGraph,
				   const LoadContext &ctx);
	bool saveStage(const scenegraph::SceneGraph &sceneGraph, const ChunkMeshes &meshes, const core::String &filename,
				   const io::ArchivePtr &archive, const math::Vec3f &scale, bool withColor, bool withTexCoords);

protected:
	bool voxelizeGroups(const core::String &filename, const io::ArchivePtr &archive, scenegraph::SceneGraph &sceneGraph,
						const LoadContext &ctx) override {
		return loadStage(filename, archive, sceneGraph, ctx);
	}

	bool saveMeshes(const core::Map<int, int> &, const scenegraph::SceneGraph &sceneGraph, const ChunkMeshes &meshes,
					const core::String &filename, const io::ArchivePtr &archive, const math::Vec3f &scale, bool,
					bool withColor, bool withTexCoords) override {
		return saveStage(sceneGraph, meshes, filename, archive, scale, withColor, withTexCoords);
	}

public:
	static const io::FormatDescription &format() {
		static const io::FormatDescription f{"Universal Scene Description",
											 "model/vnd.usd",
											 {"usd", "usda", "usdc"},
											 {},
											 VOX_FORMAT_FLAG_MESH | VOX_FORMAT_FLAG_ANIMATION | FORMAT_FLAG_SAVE};
		return f;
	}

	static const io::FormatDescription &packageFormat() {
		static const io::FormatDescription f{"Universal Scene Description Package",
											 "model/vnd.usdz+zip",
											 {"usdz"},
											 {},
											 VOX_FORMAT_FLAG_MESH | VOX_FORMAT_FLAG_ANIMATION | FORMAT_FLAG_SAVE};
		return f;
	}
};

} // namespace voxelformat
