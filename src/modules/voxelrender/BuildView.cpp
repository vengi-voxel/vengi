/**
 * @file
 */

#include "BuildView.h"
#include "core/StringUtil.h"
#include "math/Easing.h"
#include "math/Scalar.h"

namespace voxelrender {
namespace buildview {

namespace {
// Drop height range in normalized units (scaled by dropScale in the renderer).
constexpr float DropHeightMin = 0.9f;
constexpr float DropHeightRange = 0.45f;
constexpr float DropTwist = 0.9f;
constexpr float FallSquashAmp = 0.1f;
constexpr float ReboundHeight = 0.32f;
constexpr float ReboundTwist = 0.2f;
constexpr float ReboundSquash = 0.22f;
constexpr float ReboundFreq = 2.0f;
constexpr float ReboundDamp = 3.2f;
constexpr float RingRadiusMin = 1.2f;
constexpr float RingRadiusRange = 0.8f;
constexpr float SpiralTurns = 2.5f;
constexpr float VortexTurns = 3.0f;
constexpr float ChaosRadiusMin = 1.4f;
constexpr float ChaosRadiusRange = 1.0f;

float approachRemain(float local) {
	const float t = math::clamp(local / FallFraction, 0.0f, 1.0f);
	return 1.0f - (float)util::easing::cubicOut(t, 0.0, 1.0);
}

PoseState settlePose(float local, float bounce, float u, float baseTwist) {
	PoseState state;
	const float t = math::clamp((local - FallFraction) / (1.0f - FallFraction), 0.0f, 1.0f);
	const float envelope = (1.0f - t) * math::exp(-ReboundDamp * t);
	const float wave = math::sin(t * ReboundFreq * math::pi);
	state.offsetY = ReboundHeight * bounce * envelope * math::abs(wave);
	state.squash = 1.0f - ReboundSquash * bounce * envelope * math::cos(t * ReboundFreq * 2.0f * math::pi);
	state.twist = baseTwist + (u - 0.5f) * ReboundTwist * bounce * envelope * wave;
	return state;
}

PoseState fallPose(float local, float bounce, float u) {
	PoseState state;
	if (local < FallFraction) {
		const float t = math::clamp(local / FallFraction, 0.0f, 1.0f);
		const float remain = 1.0f - (float)util::easing::quadIn(t, 0.0, 1.0);
		state.offsetY = remain * (DropHeightMin + u * DropHeightRange);
		state.twist = (u - 0.5f) * DropTwist * remain;
		state.squash = 1.0f + FallSquashAmp * bounce * (float)util::easing::quadOut(t, 0.0, 1.0);
		return state;
	}
	return settlePose(local, bounce, u, 0.0f);
}

PoseState risePose(float local, float bounce, float u) {
	PoseState state;
	if (local < FallFraction) {
		const float t = math::clamp(local / FallFraction, 0.0f, 1.0f);
		const float remain = 1.0f - (float)util::easing::quadIn(t, 0.0, 1.0);
		state.offsetY = -remain * (DropHeightMin + u * DropHeightRange);
		state.twist = (u - 0.5f) * DropTwist * remain;
		state.squash = 1.0f + FallSquashAmp * bounce * (float)util::easing::quadOut(t, 0.0, 1.0);
		return state;
	}
	PoseState settled = settlePose(local, bounce, u, 0.0f);
	settled.offsetY = -settled.offsetY;
	return settled;
}

PoseState circlePose(float local, int index, int voxelCount, float bounce, float u) {
	PoseState state;
	const float baseAngle = math::twoPi * ((voxelCount <= 1 ? 0.0f : (float)index / (float)(voxelCount - 1)) + u * 0.07f);
	if (local < FallFraction) {
		const float remain = approachRemain(local);
		const float radius = (RingRadiusMin + u * RingRadiusRange) * remain;
		state.offsetX = math::cos(baseAngle) * radius;
		state.offsetZ = math::sin(baseAngle) * radius;
		state.offsetY = 0.08f * bounce * remain;
		state.twist = (u - 0.5f) * 1.2f * remain;
		state.squash = 1.0f + 0.06f * bounce * (1.0f - remain);
		return state;
	}
	return settlePose(local, bounce, u, (u - 0.5f) * 0.15f);
}

PoseState spiralPose(float local, int index, int voxelCount, float bounce, float u) {
	PoseState state;
	const float base = voxelCount <= 1 ? 0.0f : (float)index / (float)(voxelCount - 1);
	if (local < FallFraction) {
		const float remain = approachRemain(local);
		const float angle = math::twoPi * (SpiralTurns * remain + base + u * 0.05f);
		const float radius = (RingRadiusMin + u * RingRadiusRange) * remain;
		state.offsetX = math::cos(angle) * radius;
		state.offsetZ = math::sin(angle) * radius;
		state.offsetY = remain * (DropHeightMin + u * DropHeightRange);
		state.twist = angle * 0.12f * remain;
		state.squash = 1.0f + FallSquashAmp * bounce * (1.0f - remain);
		return state;
	}
	return settlePose(local, bounce, u, 0.0f);
}

PoseState chaosPose(float local, int index, float bounce, float u) {
	PoseState state;
	const float ux = hash01(index, 1u);
	const float uy = hash01(index, 2u);
	const float uz = hash01(index, 3u);
	const float ut = hash01(index, 4u);
	if (local < FallFraction) {
		const float remain = approachRemain(local);
		const float radius = (ChaosRadiusMin + u * ChaosRadiusRange) * remain;
		state.offsetX = (ux - 0.5f) * 2.0f * radius;
		state.offsetY = (uy - 0.5f) * 2.0f * radius;
		state.offsetZ = (uz - 0.5f) * 2.0f * radius;
		state.twist = (ut - 0.5f) * 4.0f * remain;
		state.squash = 1.0f + 0.12f * bounce * (1.0f - remain);
		return state;
	}
	return settlePose(local, bounce, u, (ut - 0.5f) * 0.3f);
}

PoseState growPose(float local, float bounce, float u) {
	PoseState state;
	const float t = math::clamp(local, 0.0f, 1.0f);
	float scale = (float)util::easing::cubicOut(t, 0.0, 1.0);
	if (bounce > 0.0f && t > 0.7f) {
		const float over = (t - 0.7f) / 0.3f;
		scale += bounce * 0.12f * math::sin(over * math::pi) * (1.0f - over);
	}
	state.squash = math::max(0.02f, scale);
	state.twist = (u - 0.5f) * 0.35f * (1.0f - scale);
	return state;
}

PoseState vortexPose(float local, int index, int voxelCount, float bounce, float u) {
	PoseState state;
	const float base = voxelCount <= 1 ? 0.0f : (float)index / (float)(voxelCount - 1);
	if (local < FallFraction) {
		const float remain = approachRemain(local);
		const float angle = math::twoPi * (VortexTurns * remain + base + u * 0.08f);
		const float radius = (1.8f + u * 0.7f) * remain;
		state.offsetX = math::cos(angle) * radius;
		state.offsetZ = math::sin(angle) * radius;
		state.offsetY = remain * (DropHeightMin + u * DropHeightRange);
		state.twist = angle * remain;
		state.squash = 1.0f + FallSquashAmp * bounce * (1.0f - remain);
		return state;
	}
	return settlePose(local, bounce, u, 0.0f);
}
} // namespace

float hash01(int index) {
	// Hash-prospector lowbias32: independent integer mixer to [0,1).
	uint32_t x = (uint32_t)index;
	x ^= x >> 16;
	x *= 0x7feb352du;
	x ^= x >> 15;
	x *= 0x846ca68bu;
	x ^= x >> 16;
	return (float)x * (1.0f / 4294967296.0f);
}

float hash01(int index, uint32_t salt) {
	return hash01(index ^ (int)(salt * 0x85ebca6bu));
}

int visibleCount(float progress, int voxelCount) {
	if (voxelCount <= 0 || progress < LeadIn) {
		return 0;
	}
	const int last = math::max(0, voxelCount - 1);
	const int count = (int)math::floor((progress - LeadIn) / AssembleSpan * (float)last) + 1;
	return math::min(voxelCount, count);
}

PoseState poseState(float progress, int index, int voxelCount, float bounce, BuildMode mode) {
	PoseState state;
	const float stagger = voxelCount <= 1 ? 0.0f : ((float)index / (float)(voxelCount - 1)) * AssembleSpan;
	const float local = (progress - LeadIn - stagger) / ImpactWindow;
	if (local >= 1.0f) {
		return state;
	}
	const float clampedLocal = math::max(0.0f, local);
	const float u = hash01(index);
	const float b = math::clamp(bounce, 0.0f, 1.0f);
	switch (mode) {
	case BuildMode::Circle:
		return circlePose(clampedLocal, index, voxelCount, b, u);
	case BuildMode::Spiral:
		return spiralPose(clampedLocal, index, voxelCount, b, u);
	case BuildMode::Chaos:
		return chaosPose(clampedLocal, index, b, u);
	case BuildMode::Rise:
		return risePose(clampedLocal, b, u);
	case BuildMode::Grow:
		return growPose(clampedLocal, b, u);
	case BuildMode::Vortex:
		return vortexPose(clampedLocal, index, voxelCount, b, u);
	case BuildMode::Fall:
	default:
		return fallPose(clampedLocal, b, u);
	}
}

BuildMode parseBuildMode(const core::String &name) {
	for (int i = 0; i < (int)BuildMode::Max; ++i) {
		if (core::string::iequals(name, BuildModeArgs[i]) || core::string::iequals(name, BuildModeStr[i])) {
			return (BuildMode)i;
		}
	}
	return DefaultMode;
}

} // namespace buildview
} // namespace voxelrender
