/**
 * @file
 */

#pragma once

#include "voxelformat/Format.h"
#include "core/collection/Set.h"
#include "math/Vec3i.h"

struct ogt_vox_scene;

namespace voxelformat {

struct FroxelVoxData;
struct MVSceneContext;
struct MVModelToNode;

/**
 * @brief MagicaVoxel vox format load and save functions
 *
 * MagicaVoxel keeps axis-aligned models and places them with nTRN transform nodes
 * (signed-permutation rotation + translation around floor(size/2)).
 *
 * By default (@c cfg::VoxformatMVApplyTransform = true) transforms are baked into voxels
 * (pivot 0, translation = AABB lower corner) for compatibility with other formats.
 * Disable the cvar to keep shared ModelReference nodes and node TRS instead.
 *
 * z is pointing upwards in MagicaVoxel; volumes are converted to vengi Y-up on load.
 *
 * Unknown MagicaVoxel chunks are delivered through ogt custom-chunk callbacks.
 * Froxel private chunks (MVRG bones, MVAN clips, MVSC scripts) and Teardown
 * TDCZ models are parsed in vengi.
 *
 * @li https://github.com/ephtracy/voxel-model.git
 * @li https://github.com/ephtracy/voxel-model/blob/master/MagicaVoxel-file-format-vox-extension.txt
 * @li https://ephtracy.github.io/
 *
 * @ingroup Formats
 */
class VoxFormat : public PaletteFormat {
protected:
	math::Vec3i maxSize() const override;
	int emptyPaletteIndex() const override;
	bool supportsReferences() const override {
		return true;
	}

private:
	void saveInstance(const scenegraph::SceneGraph &sceneGraph, const scenegraph::SceneGraphNode &node, MVSceneContext &ctx,
					  uint32_t parentGroupIdx, uint32_t layerIdx, uint32_t modelIdx);
	uint32_t saveModel(const scenegraph::SceneGraph &sceneGraph, const scenegraph::SceneGraphNode &node, MVSceneContext &ctx);
	bool loadScene(const ogt_vox_scene *scene, scenegraph::SceneGraph &sceneGraph, const palette::Palette &palette,
				   const LoadContext &ctx, const FroxelVoxData &froxel);
	bool loadInstance(const ogt_vox_scene *scene, uint32_t ogt_instanceIdx, scenegraph::SceneGraph &sceneGraph,
					  int parent, core::DynamicArray<MVModelToNode> &models, const palette::Palette &palette,
					  core::DynamicArray<int> &instanceNodeIds);
	bool loadGroup(const ogt_vox_scene *scene, uint32_t ogt_parentGroupIdx, scenegraph::SceneGraph &sceneGraph,
				   int parent, core::DynamicArray<MVModelToNode> &models, core::Set<uint32_t> &addedInstances,
				   const palette::Palette &palette, core::DynamicArray<int> &instanceNodeIds, const LoadContext &ctx,
				   int &loadedInstances, int totalInstances);
	bool loadGroupsPalette(const core::String &filename, const io::ArchivePtr &archive,
						   scenegraph::SceneGraph &sceneGraph, palette::Palette &palette,
						   const LoadContext &ctx) override;

	void saveNode(const scenegraph::SceneGraph &sceneGraph, const scenegraph::SceneGraphNode &node, MVSceneContext &ctx,
				  uint32_t parentGroupIdx, uint32_t layerIdx);
	bool saveGroups(const scenegraph::SceneGraph &sceneGraph, const core::String &filename,
					const io::ArchivePtr &archive, const SaveContext &ctx) override;

public:
	VoxFormat();
	size_t loadPalette(const core::String &filename, const io::ArchivePtr &archive, palette::Palette &palette,
					   const LoadContext &ctx) override;

	static const io::FormatDescription &format() {
		static io::FormatDescription f{"MagicaVoxel",
									   "",
									   {"vox"},
									   {"VOX "},
									   VOX_FORMAT_FLAG_PALETTE_EMBEDDED | VOX_FORMAT_FLAG_ANIMATION | FORMAT_FLAG_SAVE};
		return f;
	}
};

} // namespace voxelformat
