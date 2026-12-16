/**
 * @file
 */

#pragma once

#include "core/collection/Buffer.h"
#include "math/OBB.h"
#include "video/Buffer.h"
#include "video/Camera.h"
#include "WireboxData.h"
#include "WireboxShader.h"

namespace render {

/** Draws a batch of oriented wire boxes from one transform and color per instance. */
class WireBoxRenderer {
	struct Instance {
		math::Vec3f origin;
		math::Vec3f axisX;
		math::Vec3f axisY;
		math::Vec3f axisZ;
		math::Vec4f color;
	};

	video::Buffer _buffer;
	core::Buffer<Instance> _instances;
	shader::WireboxShader &_shader = shader::WireboxShader::getInstance();
	shader::WireboxData _uniforms;
	int32_t _instanceBuffer = -1;
	size_t _uploadedInstances = 0;

public:
	bool init();
	void shutdown();
	bool available() const {
		return _instanceBuffer != -1;
	}

	void clear(size_t reserve);
	void add(const math::Vec3f &origin, const math::Vec3f &half, const math::Mat3f &axes, const math::Vec4f &color);
	void add(const math::OBBF &box, const math::Vec4f &color);
	bool update();
	bool render(const video::Camera &camera);
};

} // namespace render
