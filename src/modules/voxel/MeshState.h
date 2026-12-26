/**
 * @file
 */

#pragma once

#include "core/Common.h"
#include "core/Optional.h"
#include "core/SharedPtr.h"
#include "core/Var.h"
#include "core/collection/Array.h"
#include "core/collection/Buffer.h"
#include "core/collection/DynamicArray.h"
#include "core/collection/DynamicMap.h"
#include "core/collection/PriorityQueue.h"
#include "core/collection/Queue.h"
#include "palette/NormalPalette.h"
#include "palette/Palette.h"
#include "video/Types.h"
#include "voxel/ChunkMesh.h"
#include "voxel/Mesh.h"

#include "voxel/RawVolume.h"
#include "voxel/SurfaceExtractor.h"
#include "math/Mat4f.h"
#include "math/Vec3i.h"
#include "math/Vec3f.h"

namespace voxel {

enum MeshType { MeshType_Opaque, MeshType_Transparency, MeshType_Max };

enum class MeshAllocStrategy { FullPrealloc, SmallGrow, Max };

/**
 * @brief Handles the mesh extraction of the volumes
 *
 * @note This class doesn't own the @c voxel::RawVolume instances. It's up to the caller to inform this class about
 * deleted or added volumes.
 */
class MeshState {
public:
	typedef core::DynamicArray<voxel::Mesh *> Meshes;
	typedef core::DynamicMap<math::Vec3i, Meshes, 531, math::Vec3iHash> MeshesMap;

private:
	struct VolumeData {
		voxel::RawVolume *_rawVolume = nullptr;
		uint32_t _generation = 0;
		core::Optional<palette::Palette> _palette;
		core::Optional<palette::NormalPalette> _normalPalette;
		bool _hidden = false;
		bool _extractOnShow = false;
		bool _gray = false;
		bool _locked = false;
		float _opacity = 1.0f;
		// if all axes scale positive: cull the back face
		// if one or three axes are negative, then cull the front face
		video::Face _cullFace = video::Face::Back;
		int _reference = -1;
		math::Mat4f _model{1.0f};
		math::Vec3f _mins{0.0f};
		math::Vec3f _maxs{0.0f};
		/**
		 * @brief Applies the model matrix
		 * @note Used for sorting (for transparency)
		 */
		math::Vec3f centerPos(bool applyModel = true) const;
	};
	typedef core::DynamicArray<VolumeData> Volumes;

	struct ExtractionResult {
		ExtractionResult() {
		}
		ExtractionResult(const math::Vec3i &_mins, int _idx, voxel::ChunkMesh &&_mesh)
			: mins(_mins), idx(_idx), mesh(core::move(_mesh)) {
		}
		math::Vec3i mins{};
		int idx = -1;
		voxel::ChunkMesh mesh{0, 0, true};

		inline bool operator<(const ExtractionResult &rhs) const {
			return idx < rhs.idx;
		}
	};

	MeshesMap _meshes[MeshType_Max];
	Volumes _volumeData;
	core::Buffer<int> _activeIndices;
	core::VarPtr _meshSize;

	struct ExtractRegion {
		ExtractRegion(const voxel::Region &_region, int _idx, uint32_t _generation)
			: region(_region), idx(_idx), generation(_generation) {
		}
		ExtractRegion() {
		}
		voxel::Region region{};
		int idx = 0;
		uint32_t generation = 0;

		inline bool operator<(const ExtractRegion &rhs) const {
			return idx < rhs.idx;
		}
	};
	using RegionQueue = core::PriorityQueue<ExtractRegion>;
	RegionQueue _extractRegions;

	voxel::Region calculateExtractRegion(int x, int y, int z, const math::Vec3i &meshSize) const;
	// Queue of volume indices that need GPU buffer re-upload. Each index appears
	// at most once thanks to _pendingMeshDirty deduplication: N extracted chunks
	// for the same volume cause only ONE re-upload instead of N re-uploads of
	// increasing size (which was O(N^2) total work for large models).
	// Hidden volumes are NOT uploaded; their entries are deferred and replayed
	// when the volume becomes visible again.
	core::Queue<int> _pendingMeshes;
	core::DynamicArray<bool> _pendingMeshDirty;
	core::VarPtr _meshMode;
	core::VarPtr _meshAlloc;
	void ensureSize(int idx);
	bool deleteMeshes(const math::Vec3i &pos, int idx);
	bool runScheduledExtractions(size_t maxExtraction = 0);
	bool deleteMeshes(int idx);
	void addOrReplaceMeshes(MeshState::ExtractionResult &result, MeshType type);

public:
	MeshState();
	int maxSize() const;
	void clearMeshes();
	const MeshesMap &meshes(MeshType type) const;
	/**
	 * @brief This will transfer the extracted meshes into the mesh state and make
	 * it available to others
	 */
	int pop();
	void count(MeshType meshType, int idx, size_t &vertCount, size_t &normalsCount, size_t &indCount) const;
	const palette::Palette &palette(int idx) const;
	const palette::NormalPalette &normalsPalette(int idx) const;

	bool hasNormals() const {
		return hasGeneratedNormals(meshMode());
	}

	/**
	 * @brief Extracts all the pending regions
	 * @note This method is blocking
	 * @sa scheduleRegionExtraction()
	 */
	void extractAllPending();
	/**
	 * @return the amount of pending extractions
	 */
	int pendingExtractions() const;
	void clearPendingExtractions();
	int pendingMeshes() const;
	/**
	 * @brief Re-queues a pending GPU upload that was skipped (e.g. because the volume
	 * was hidden). Deduplication ensures the index is queued at most once.
	 */
	void deferPendingMesh(int idx);

	/**
	 * @sa shutdown()
	 */
	bool init();
	void construct();

	const math::Vec3f &mins(int idx) const;
	const math::Vec3f &maxs(int idx) const;
	/**
	 * @brief Applies the model matrix
	 * @note Used for sorting (for transparency)
	 */
	math::Vec3f centerPos(int idx, bool applyModel) const;
	const math::Mat4f &model(int idx) const;
	/**
	 * @return @c true if @p model already matches the stored model matrix (exact float compare).
	 */
	bool sameModelMatrix(int idx, const math::Mat4f &model) const;
	bool setModelMatrix(int idx, const math::Mat4f &model, const math::Vec3f &mins, const math::Vec3f &maxs);

	/**
	 * @return @c true if the mesh mode was changed and the consumer should be aware that all meshes should get cleaned
	 * up
	 * @sa marchingCubes()
	 */
	bool update();
	/**
	 * @sa update()
	 */
	voxel::SurfaceExtractionType meshMode() const;

	/**
	 * @brief Split the region according to the configured mesh size
	 * @note Without calling @c extractAllPending() or @c update() the mesh won't get extracted
	 * @return @c true if the mesh should get deleted in the renderer
	 */
	bool scheduleRegionExtraction(int idx, const voxel::Region &region);

	const core::Buffer<int> &activeIndices() const;

	bool sameNormalPalette(int idx, const palette::NormalPalette *palette) const;

	[[nodiscard]] voxel::RawVolume *setVolume(int idx, voxel::RawVolume *volume, palette::Palette *palette,
											  palette::NormalPalette *normalPalette, bool meshDelete,
											  bool &meshDeleted);

	/**
	 * @return the managed voxel::RawVolume instance pointer, or @c nullptr if there is none set.
	 * @note You take the ownership of the returned volume pointers. Don't forget to delete them.
	 *
	 * @sa init()
	 */
	[[nodiscard]] core::Buffer<voxel::RawVolume *> shutdown();

	[[nodiscard]] voxel::RawVolume *volume(int idx);
	[[nodiscard]] const voxel::RawVolume *volume(int idx) const;

	void hide(int idx, bool hide, bool extractOnShow = true);
	bool hidden(int idx) const;
	void gray(int idx, bool gray);
	bool grayed(int idx) const;
	void setLocked(int idx, bool locked);
	bool locked(int idx) const;
	void setOpacity(int idx, float opacity);
	float opacity(int idx) const;

	// for scaling on 1 or 3 axes negative we need to flip the face culling
	video::Face cullFace(int idx) const;
	void setCullFace(int idx, video::Face face);

	/**
	 * @brief In case of a reference - this gives us the index for the
	 * referenced object
	 */
	int resolveIdx(int idx) const;
	/**
	 * @brief Allows to render the same model with different transforms and
	 * palettes
	 */
	void setReference(int idx, int referencedIdx);
	void resetReferences();
	int reference(int idx) const;
};

using MeshStatePtr = core::SharedPtr<MeshState>;

inline const core::Buffer<int> &MeshState::activeIndices() const {
	return _activeIndices;
}

inline int MeshState::pendingExtractions() const {
	return (int)_extractRegions.size();
}

inline int MeshState::pendingMeshes() const {
	return (int)_pendingMeshes.size();
}

inline voxel::RawVolume *MeshState::volume(int idx) {
	if (idx < 0 || idx >= (int)_volumeData.size()) {
		return nullptr;
	}
	return _volumeData[idx]._rawVolume;
}

inline const voxel::RawVolume *MeshState::volume(int idx) const {
	if (idx < 0 || idx >= (int)_volumeData.size()) {
		return nullptr;
	}
	return _volumeData[idx]._rawVolume;
}

} // namespace voxel
