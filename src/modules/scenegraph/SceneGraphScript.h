/**
 * @file
 */

#pragma once

#include "commonlua/LUA.h"
#include "core/String.h"
#include "core/collection/DynamicMap.h"
#include "scenegraph/SceneGraphKeyFrame.h"
#include "scenegraph/SceneGraphNodeBlob.h"
#include "voxel/Region.h"

namespace scenegraph {

class SceneGraph;

using LuaDirtyRegions = core::DynamicMap<int, voxel::Region>;

/**
 * @brief Per-SceneGraph Lua runtime supporting optional @c init() and @c tick(dt, now, frame) callbacks.
 *
 * The script source is stored in the scene graph root node's @c blobData().
 */
class SceneGraphScript {
private:
	lua::LUA _lua;
	LuaDirtyRegions _dirtyRegions;
	const BlobData *_loadedBlob = nullptr;
	core::String _error;
	bool _initialized = false;
	bool _hasTick = false;
	bool _failed = false;

	bool load(SceneGraph &sceneGraph, const SceneGraphNodeBlobData &blob);

public:
	SceneGraphScript() = default;
	~SceneGraphScript() = default;

	bool tick(SceneGraph &sceneGraph, double deltaSeconds, double nowSeconds, FrameIndex frameIdx);
	void reset();

	const core::String &error() const {
		return _error;
	}

	const LuaDirtyRegions &dirtyRegions() const {
		return _dirtyRegions;
	}
};

} // namespace scenegraph
