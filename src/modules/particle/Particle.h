/**
 * @file
 */

#pragma once

#include "core/collection/DynamicArray.h"
#include "image/Image.h"
#include "math/Vec3f.h"
#include "math/Vec4f.h"

namespace video {
class Camera;
}

namespace particle {

// Effect compositing modes; the renderer maps these to video blend factors and equations.
enum class Blend : uint8_t { Alpha, Additive, Opaque, Multiply, Subtract, Max };
enum class Shape : uint8_t { Fire, Smoke, Spark, Ring, Sprite, Voxel, Max };

constexpr size_t MaxSpriteBytes = 1024 * 1024;
constexpr size_t MaxSprites = 32;

/**
 * Simulation-independent world-space particle consumed by the GPU renderer
 */
struct Particle {
	math::Vec3f position{0};
	math::Vec3f velocity{0};
	math::Vec4f color{1};
	float size = 1;
	float rotation = 0;
	float aspect = 1;
	float emission = 0;
	float age = 0;
	float softness = 0.5f;
	float seed = 0;
	Shape shape = Shape::Fire;
	Blend blend = Blend::Alpha;
	image::ImagePtr sprite;

	bool isValid() const;
};

/** Cull invalid/behind-camera particles; depth-sort composited particles, then append additive particles. */
void prepare(const core::DynamicArray<Particle> &particles, const video::Camera &camera,
			 core::DynamicArray<Particle> &batch);

} // namespace particle
