/**
 * @file
 */

#pragma once

#include "AABBBrush.h"
#include "commonlua/LUA.h"
#include "core/String.h"
#include "core/collection/DynamicArray.h"
#include "core/collection/StringSet.h"
#include "io/Filesystem.h"
#include "io/Stream.h"
#include "noise/Noise.h"
#include "voxelgenerator/LUAApi.h"
#include "math/Mat4f.h"

namespace voxedit {

/**
 * @brief A brush driven by a user-supplied Lua script
 *
 * Each LUABrush loads a single Lua script that defines brush behavior via callbacks:
 * - @c generate(node, region, color, ...) - place voxels (required)
 * - @c calcregion(cx, cy, cz, ...) - return 6 ints (minX,minY,minZ,maxX,maxY,maxZ) for preview region (optional)
 * - @c arguments() - declare parameters for the UI (optional)
 * - @c description() - return a human-readable description (optional)
 *
 * Multiple LUABrush instances can coexist, each with its own Lua state and parameters.
 *
 * @ingroup Brushes
 * @sa AABBBrush
 */
class LUABrush : public AABBBrush {
private:
	using Super = AABBBrush;

	noise::Noise _noise;
	voxelgenerator::LuaDirtyRegions _dirtyRegions;
	io::FilesystemPtr _filesystem;

	core::String _scriptFilename;
	core::String _scriptSource;
	core::String _description;
	core::String _iconName;
	bool _scriptLoaded = false;
	bool _hasCalcRegion = false;
	bool _hasGizmo = false;
	bool _hasApplyGizmo = false;
	bool _useSimplePreview = false;
	bool _previewNeedsExistingVolume = false;
	bool _wantBox = false;

	core::DynamicArray<voxelgenerator::LUAParameterDescription> _parameterDescription;
	core::DynamicArray<core::String> _parameters;

	// Lua finalizers access the resources above, so destroy the state first.
	mutable lua::LUA _lua;

	bool initLuaState();
	void recordScriptFailure(ModifierVolumeWrapper &wrapper, int nodeId);
	void generateTarget(scenegraph::SceneGraph &sceneGraph, ModifierVolumeWrapper &wrapper, const BrushContext &ctx,
						const voxel::Region &region);

	bool wantBox() const override;

protected:
	void generate(scenegraph::SceneGraph &sceneGraph, ModifierVolumeWrapper &wrapper, const BrushContext &ctx,
				  const voxel::Region &region) override;

public:
	LUABrush(const io::FilesystemPtr &filesystem);
	LUABrush(const LUABrush &other);

	/**
	 * @brief Load a brush script from the given filename
	 * @param filename Relative path within the filesystem (e.g. "brushes/sphere.lua")
	 * @return true if the script was loaded and has a generate() function
	 */
	bool loadScript(const core::String &filename);

	/**
	 * @brief Get the short name of this brush for display
	 */
	core::String scriptName() const;

	/**
	 * @brief Get the description from the script's description() callback
	 */
	const core::String &scriptDescription() const;

	/**
	 * @brief Get the parameter descriptions for the UI
	 */
	const core::DynamicArray<voxelgenerator::LUAParameterDescription> &parameterDescriptions() const;

	/**
	 * @brief Get/set the current parameter values
	 */
	core::DynamicArray<core::String> &parameters();
	const core::DynamicArray<core::String> &parameters() const;

	voxel::Region calcRegion(const BrushContext &ctx) const override;
	void update(const BrushContext &ctx, double nowSeconds) override;
	bool needsAdditionalAction(const BrushContext &ctx) const override;
	bool previewNeedsExistingVolume() const override;
	bool active() const override;
	void reset() override;
	bool init() override;
	void shutdown() override;

	void handles(const BrushContext &ctx, core::DynamicArray<BrushGizmoState> &output) const override;
	bool hasHandle(const BrushContext &ctx) const;
	void describeHandle(const BrushContext &ctx, BrushGizmoState &state) const;
	bool editHandle(uint32_t handleId, BrushContext &ctx, const math::Mat4f &matrix, const math::Mat4f &deltaMatrix,
						 uint32_t operation) override;

	/**
	 * @brief Whether the script requested simple (outline-only) preview mode
	 */
	bool isSimplePreview() const override;

	/**
	 * @brief Get the icon string for this script brush (mapped from the Lua icon() callback)
	 * @return A Lucide icon string (ICON_LC_*), or ICON_LC_SCROLL as the default
	 */
	const char *iconString() const;

	/**
	 * @brief Generate a JSON representation of the brush Lua API to a stream
	 */
	bool apiJsonToStream(io::WriteStream &stream, core::StringSet *globals = nullptr);
};

inline const core::String &LUABrush::scriptDescription() const {
	return _description;
}

inline const core::DynamicArray<voxelgenerator::LUAParameterDescription> &LUABrush::parameterDescriptions() const {
	return _parameterDescription;
}

inline core::DynamicArray<core::String> &LUABrush::parameters() {
	return _parameters;
}

inline const core::DynamicArray<core::String> &LUABrush::parameters() const {
	return _parameters;
}

inline bool LUABrush::isSimplePreview() const {
	return _useSimplePreview;
}

inline bool LUABrush::previewNeedsExistingVolume() const {
	return _previewNeedsExistingVolume;
}

} // namespace voxedit
