/**
 * @file
 */
#pragma once

#include "core/collection/Buffer.h"
#include "video/Texture.h"
#include "voxel/MeshState.h"

namespace voxelrender {

/** Camera-relative world coverage. Physical texels are addressed by wrapping absolute cell coordinates. */
class WorldGrid {
private:
	struct Instance {
		math::Mat4f model{1.0f};
		math::Mat4f inverse{1.0f};
		math::Vec3i mins{0};
		math::Vec3i end{0};
		uint64_t palette = 0;
		int source = -1;
		bool seen = false;
	};
	core::Buffer<Instance> _instances;
	core::Buffer<uint32_t> _cache;
	core::Buffer<uint8_t> _dirty;
	video::TexturePtr _texture;
	math::Vec3i _lower{0};
	math::Vec3i _changedMin{0};
	math::Vec3i _changedMax{0};
	void mark(const math::Vec3i &start, const math::Vec3i &end);
	bool flush(const voxel::MeshState &state);

public:
	void shutdown();
	void invalidate(int source);
	void edit(int source, const voxel::Region &region);
	bool update(const voxel::MeshState &state, const math::Vec3f &center);
	const math::Vec3i &lower() const {
		return _lower;
	}
	const math::Vec3i &changedMin() const {
		return _changedMin;
	}
	const math::Vec3i &changedMax() const {
		return _changedMax;
	}
	const video::TexturePtr &texture() const {
		return _texture;
	}
};

} // namespace voxelrender
