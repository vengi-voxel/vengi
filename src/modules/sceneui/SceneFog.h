/**
 * @file
 */
#pragma once

#include "ScenefogData.h"
#include "ScenefogShader.h"
#include "sceneruntime/SceneScriptHud.h"
#include "video/Buffer.h"
#include "video/FrameBuffer.h"

namespace video {
class Camera;
}

namespace sceneui {

class SceneFog {
private:
	shader::ScenefogShader _shader;
	shader::ScenefogData _data;
	video::Buffer _quad;
	video::FrameBuffer _output;
	video::FrameBuffer _depth;
	video::Texture _mask{video::createDefaultTextureConfig()};
	core::DynamicArray<uint32_t> _pixels;
	bool _ready = false;

public:
	const video::FrameBuffer &render(const video::FrameBuffer &scene, const video::Camera &camera,
									 const scenegraph::SceneScriptHud::FogOfWar &fog);
	void shutdown();
};

} // namespace sceneui
