/**
 * @file
 */

#include "SceneQuality.h"

namespace sceneui {

bool SceneQuality::update(const core::String &mode, double seconds, double fpsCap, bool visible) {
	if (_mode != mode) {
		_mode = mode;
		_level = mode == "low" ? Low : mode == "medium" ? Medium : High;
		_seconds = 0.0;
		_frames = _fastWindows = 0;
		_promotionWait = 5;
		return true;
	}
	if (mode != "auto") {
		return false;
	}
	if (!visible || seconds <= 0.0) {
		_seconds = 0.0;
		_frames = _fastWindows = 0;
		return false;
	}
	// Limit the effect of a loading hitch without ignoring persistently slow frames.
	_seconds += seconds > 0.25 ? 0.25 : seconds;
	++_frames;
	if (_seconds < 2.0) {
		return false;
	}
	const double fps = _frames / _seconds;
	const double target = fpsCap > 0.0 && fpsCap < 60.0 ? fpsCap : 60.0;
	_seconds = 0.0;
	_frames = 0;
	if (fps < target * 0.75 && _level != Low) {
		_level = _level == High ? Medium : Low;
		_fastWindows = 0;
		return true;
	}
	_fastWindows = fps >= target * 0.95 && _level != High ? _fastWindows + 1 : 0;
	if (_fastWindows < _promotionWait) {
		return false;
	}
	_level = _level == Low ? Medium : High;
	_fastWindows = 0;
	// Space out repeated probes on displays capped by vsync.
	if (_promotionWait < 20) {
		_promotionWait *= 2;
	}
	return true;
}

} // namespace sceneui
