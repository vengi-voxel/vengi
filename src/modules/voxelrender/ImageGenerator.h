/**
 * @file
 */

#pragma once

#include "core/String.h"
#include "math/Vec2i.h"
#include "math/Vec3f.h"
#include "scenegraph/SceneGraphAnimation.h"
#include "voxelrender/BuildView.h"
#include "voxelformat/FormatThumbnail.h"

namespace scenegraph {
class SceneGraph;
}

namespace voxelrender {

struct BuildVideoSettings {
	math::Vec2i size{512, 512};
	float seconds = 6.0f;
	float bounce = 0.7f;
	buildview::BuildMode mode = buildview::DefaultMode;
	scenegraph::FrameIndex frame = 0;
	/**
	 * When true, use @c cameraTarget / @c cameraYaw / @c cameraPitch /
	 * @c cameraDistance instead of the default auto-fit orbit.
	 */
	bool useCameraPose = false;
	math::Vec3f cameraTarget{0.0f, 0.0f, 0.0f};
	float cameraYaw = 0.65f;
	float cameraPitch = 0.4f;
	float cameraDistance = 80.0f;
};

image::ImagePtr volumeThumbnail(const scenegraph::SceneGraph &sceneGraph, const voxelformat::ThumbnailContext &ctx);
bool volumeTurntable(const scenegraph::SceneGraph &sceneGraph, const core::String &imageFile, voxelformat::ThumbnailContext ctx, int loops);

/**
 * Render a brick-by-brick build animation of @p sceneGraph into @p videoFile
 * (avi / mpeg / mpg / gif). Requires an active video context (@c WindowedApp,
 * e.g. thumbnailer). Do not wire this into voxconvert - that tool must stay
 * free of GL/VK linking.
 */
bool volumeBuildVideo(const scenegraph::SceneGraph &sceneGraph, const core::String &videoFile,
					  const BuildVideoSettings &settings = BuildVideoSettings());

} // namespace voxelrender
