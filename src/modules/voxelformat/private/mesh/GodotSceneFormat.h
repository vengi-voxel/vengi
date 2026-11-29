/**
 * @file
 */

#pragma once

#include "voxelformat/Format.h"
#include "voxelformat/private/mesh/MeshFormat.h"
#include "math/Vec3f.h"

namespace voxelformat {

/**
 * @brief Godot 4.x text scene importer and exporter
 *
 * @li https://docs.godotengine.org/en/stable/engine_details/file_formats/tscn.html
 *
 * @ingroup Formats
 */
class GodotSceneFormat : public MeshFormat {
protected:
	enum class WriterStage : uint8_t { SUB_RESOURCE, NODES };

	bool voxelizeGroups(const core::String &filename, const io::ArchivePtr &archive, scenegraph::SceneGraph &sceneGraph,
						const LoadContext &ctx) override;

	bool saveNode(const core::Map<int, int> &meshIdxNodeMap, const scenegraph::SceneGraph &sceneGraph,
				  const scenegraph::SceneGraphNode &node, io::SeekableWriteStream &stream, const ChunkMeshes &meshes,
				  int &subResourceId, WriterStage stage, const math::Vec3f &scale,
				  const core::Map<int, core::String> &paths, const core::Map<int, bool> &particleSprites) const;

	bool saveMeshes(const core::Map<int, int> &meshIdxNodeMap, const scenegraph::SceneGraph &sceneGraph,
					const ChunkMeshes &meshes, const core::String &filename, const io::ArchivePtr &archive,
					const math::Vec3f &scale = math::Vec3f(1.0f), bool quad = false, bool withColor = true,
					bool withTexCoords = true) override;

public:
	static const io::FormatDescription &format() {
		static io::FormatDescription f{"Godot Scene",
									   "application/x-godot-scene",
									   {"escn", "tscn"},
									   {"[gd_"},
									   VOX_FORMAT_FLAG_MESH | VOX_FORMAT_FLAG_ANIMATION | FORMAT_FLAG_SAVE};
		return f;
	}
};

} // namespace voxelformat
