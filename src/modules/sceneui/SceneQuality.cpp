/**
 * @file
 */

#include "SceneQuality.h"
#include "math/Scalar.h"

namespace sceneui {

static constexpr int InitialPixels = 160000;
static constexpr int MinPixels = 60000;

float SceneQuality::resolution() const {
	if (_level == RaycastLow) {
		return math::min(0.75f, math::sqrt((float)_budget / (float)_raycastPixels));
	}
	return _level == Low ? 0.75f : 1.0f;
}

bool SceneQuality::updateRaycast(double seconds, double fpsCap) {
	// Ignore one hitch per window, e.g. shader compilation or a framebuffer resize.
	_slowest = math::max(_slowest, seconds);
	_seconds += seconds;
	if (++_frames < 8) {
		return false;
	}
	const double frame = (_seconds - _slowest) / (_frames - 1);
	const double window = frame * _frames;
	_seconds = _slowest = 0.0;
	_frames = 0;

	// Leave headroom for motion. Reduce work quickly, restore detail more gradually.
	const double target = 1.0 / 25.0;
	const double cap = fpsCap > 0.0 ? 1.0 / fpsCap : 0.0;
	const int limit = math::max(MinPixels, (int)(_raycastPixels * 0.75f * 0.75f));
	_budget = math::min(_budget, limit);
	if (frame > math::max(target * 0.88, cap * 1.08)) {
		_budget = math::max(MinPixels, (int)(_budget * math::max(0.5, target * 0.72 / frame)));
		_fastSeconds = 0.0;
		return false;
	}
	if (_budget < limit) {
		_fastSeconds = frame < target * 0.65 ? _fastSeconds + window : 0.0;
		if (_fastSeconds >= 0.75) {
			_budget = math::min(limit, _budget * 5 / 4);
			_fastSeconds = 0.0;
		}
		return false;
	}
	const bool fast = frame <= math::max(1.0 / (60.0 * 0.95), cap * 1.05);
	_fastSeconds = fast ? _fastSeconds + window : 0.0;
	return _mode == "auto" && _fastSeconds >= _promotionWait;
}

bool SceneQuality::update(const core::String &mode, double seconds, double fpsCap, bool visible, int raycastPixels) {
	const bool switched = (_raycastPixels > 0) != (raycastPixels > 0);
	_raycastPixels = raycastPixels;
	if (_mode != mode || switched) {
		_mode = mode;
		_level = mode == "low" ? Low : mode == "medium" ? Medium : High;
		_seconds = _slowest = 0.0;
		_frames = 0;
		_fastSeconds = 0.0;
		_promotionWait = 10;
		if (_raycastPixels > 0 && (mode == "auto" || mode == "low")) {
			_level = RaycastLow;
			_budget = InitialPixels;
		}
		return true;
	}
	if (mode != "auto" && _level != RaycastLow) {
		return false;
	}
	if (!visible || seconds <= 0.0) {
		_seconds = _slowest = 0.0;
		_frames = 0;
		_fastSeconds = 0.0;
		return false;
	}
	if (_level == RaycastLow) {
		if (!updateRaycast(seconds, fpsCap)) {
			return false;
		}
		_level = Medium;
	} else {
		// Limit the effect of a loading hitch without ignoring persistently slow frames.
		_seconds += seconds > 0.25 ? 0.25 : seconds;
		++_frames;
		if (_seconds < 2.0) {
			return false;
		}
		const double window = _seconds;
		const double fps = _frames / window;
		const double target = fpsCap > 0.0 && fpsCap < 60.0 ? fpsCap : 60.0;
		_seconds = 0.0;
		_frames = 0;
		if (fps < target * 0.75 && _level != Low) {
			_level = _level == High ? Medium : _raycastPixels > 0 ? RaycastLow : Low;
			_budget = InitialPixels;
			_fastSeconds = 0.0;
			return true;
		}
		_fastSeconds = fps >= target * 0.95 && _level != High ? _fastSeconds + window : 0.0;
		if (_fastSeconds < _promotionWait) {
			return false;
		}
		_level = _level == Low ? Medium : High;
	}
	_fastSeconds = 0.0;
	// Space out repeated probes on displays capped by vsync.
	if (_promotionWait < 40) {
		_promotionWait *= 2;
	}
	return true;
}

} // namespace sceneui
