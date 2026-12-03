/**
 * @file
 */

#include "ScenePlay.h"

namespace scenegraph {

bool ScenePlay::start(const SceneGraph &source, FrameIndex frame) {
	if (_scene || !source.hasScript()) {
		return false;
	}
	auto scene = source.clone();
	if (!scene) {
		return false;
	}
	scene->setScriptEnabled(true);
	if (!scene->scriptEnabled()) {
		return false;
	}
	scene->updateTransforms();
	_scene = scene.release();
	_frame = frame;
	_time = _remainder = 0.0;
	return true;
}

void ScenePlay::stop() {
	_scene.deallocate();
}

void ScenePlay::update(double seconds, const SceneInput &input, int timeoutMillis,
					   const core::Function<void(const SceneScriptChanges &)> &onChanges) {
	if (!_scene) {
		return;
	}
	constexpr double maxCatchUpSeconds = 4.0 * Step;
	_remainder = core_min(_remainder + core_max(0.0, seconds), maxCatchUpSeconds);
	double remainingMillis = timeoutMillis;
	while (_remainder + 1e-9 >= Step && remainingMillis >= 1.0 && _scene->scriptError().empty()) {
		_remainder = core_max(0.0, _remainder - Step);
		_time += Step;
		const bool ticked = _scene->tick(Step, _time, _frame, (int)remainingMillis, &input);
		remainingMillis -= core_max(0.0, _scene->scriptLastUpdateMillis());
		if (onChanges && !_scene->scriptChanges().empty()) {
			onChanges(_scene->scriptChanges());
		}
		if (!ticked) {
			break;
		}
	}
}

} // namespace scenegraph
