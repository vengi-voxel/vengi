/**
 * @file
 */

#pragma once

#include "app/I18NMarkers.h"
#include "core/ArrayLength.h"
#include "core/String.h"
#include "core/collection/DynamicArray.h"
#include "math/AABB.h"
#include "math/Vec4f.h"
#include <stdint.h>

namespace voxelrender {
namespace buildview {

/** Soft cap on instanced bricks (power of two). */
static constexpr int MaxVoxels = 262144;

struct Instance {
	math::Vec4f center;
	math::Vec4f color;
};

struct Preview {
	core::DynamicArray<Instance> instances;
	math::AABB<float> bounds;
	bool truncated = false;
};

/** Normalized timeline pause before the first brick starts falling. */
static constexpr float LeadIn = 0.05f;
/** Fraction of the timeline used to stagger brick start times. */
static constexpr float AssembleSpan = 0.70f;
/** Per-brick fall + settle window length in normalized time. */
static constexpr float ImpactWindow = 0.25f;
/** Share of ImpactWindow spent in free-fall before contact. */
static constexpr float FallFraction = 0.55f;

static constexpr float DefaultSeconds = 6.0f;
static constexpr float DefaultBounce = 0.7f;
static constexpr float MinSeconds = 1.0f;
static constexpr float MaxSeconds = 30.0f;

/**
 * Assembly motion style. Keep CPU pose math and shaders/buildview.vert in sync.
 */
enum class BuildMode : uint8_t {
	Fall = 0,	 /**< Drop from above with settle bounce (default). */
	Circle = 1,	 /**< Slide in from a horizontal ring. */
	Spiral = 2,	 /**< Helix down from above while orbiting. */
	Chaos = 3,	 /**< Scatter from random 3D offsets. */
	Rise = 4,	 /**< Rise from below with settle bounce. */
	Grow = 5,	 /**< Scale up in place from zero. */
	Vortex = 6,	 /**< Spin inward while dropping. */
	Max
};

// I18N: Display labels for the Build panel combo.
static constexpr const char *BuildModeStr[] = {N_("Fall"),	 N_("Circle"), N_("Spiral"), N_("Chaos"),
											   N_("Rise"),	 N_("Grow"),   N_("Vortex")};
static_assert(lengthof(BuildModeStr) == (int)BuildMode::Max, "BuildModeStr size mismatch");

// Lowercase CLI / config values matching BuildMode order.
static constexpr const char *BuildModeArgs[] = {"fall", "circle", "spiral", "chaos", "rise", "grow", "vortex"};
static_assert(lengthof(BuildModeArgs) == (int)BuildMode::Max, "BuildModeArgs size mismatch");

static constexpr BuildMode DefaultMode = BuildMode::Fall;

struct PoseState {
	float offsetX = 0.0f;
	float offsetY = 0.0f;
	float offsetZ = 0.0f;
	float twist = 0.0f;
	float squash = 1.0f;
};

/** Deterministic 0..1 hash used to vary drop height / twist per brick index. */
float hash01(int index);

/** Salted variant for independent per-axis chaos / angles. */
float hash01(int index, uint32_t salt);

/**
 * How many of @p voxelCount bricks should already have started moving at
 * normalized timeline progress @p progress (0..1).
 */
int visibleCount(float progress, int voxelCount);

/**
 * Per-brick pose at timeline @p progress for brick index @p index of
 * @p voxelCount. @p bounce scales rebound / squash / overshoot (0..1).
 *
 * Keep in sync with shaders/buildview.vert.
 */
PoseState poseState(float progress, int index, int voxelCount, float bounce, BuildMode mode = DefaultMode);

/** Parse a CLI/config mode string (case-insensitive). Invalid values yield @c DefaultMode. */
BuildMode parseBuildMode(const core::String &name);

} // namespace buildview
} // namespace voxelrender
