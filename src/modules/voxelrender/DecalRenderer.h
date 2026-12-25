/**
 * @file
 */
#pragma once

#include "DecalData.h"
#include "DecalShader.h"
#include "scenegraph/SceneGraphAnimation.h"
#include "scenegraph/SceneGraphNodeBlob.h"
#include "video/Buffer.h"
#include "video/FrameBuffer.h"

namespace video {
class Camera;
}
namespace scenegraph {
class SceneGraph;
}

namespace voxelrender {

class DecalRenderer {
private:
	struct Entry {
		scenegraph::SceneGraphNodeBlobData blob;
		video::TexturePtr texture;
	};
	struct Projection {
		math::Mat4f transform;
		video::TexturePtr texture;
		float opacity;
	};
	core::DynamicArray<Projection> _decals;
	core::DynamicArray<Entry> _activeImages;
	core::DynamicArray<Entry> _images;
	shader::DecalShader _shader;
	shader::DecalData _data;
	video::Buffer _quad;
	video::FrameBuffer _depth;
	bool _ready = false;

	bool init();

public:
	void render(const scenegraph::SceneGraph &graph, scenegraph::FrameIndex frame, const video::Camera &camera,
				const video::FrameBuffer &target);
	void shutdown();
};

} // namespace voxelrender
