/**
 * @file
 */

#include "ScenePlay.h"
#include "core/StringUtil.h"

namespace scenegraph {

core::DynamicArray<ScenePlayAction> parseScenePlayActions(const core::String &source) {
	core::DynamicArray<ScenePlayAction> actions;
	if (source.size() > 4096) {
		return actions;
	}
	core::DynamicArray<core::String> lines;
	core::string::splitString(source, lines, "\r\n");
	for (const core::String &line : lines) {
		const size_t separator = line.find("=");
		if (separator == core::String::npos) {
			continue;
		}
		core::String name = line.substr(0, separator).trim();
		core::String key = line.substr(separator + 1).trim();
		if (name.empty() || name.size() > 48 || key.size() > 64) {
			continue;
		}
		bool valid = true;
		for (char c : name) {
			if ((c < 'a' || c > 'z') && (c < '0' || c > '9') && c != '_') {
				valid = false;
				break;
			}
		}
		if (!valid || core::string::len(key.c_str()) != key.size()) {
			continue;
		}
		for (const ScenePlayAction &action : actions) {
			if (action.name == name) {
				valid = false;
				break;
			}
		}
		if (valid) {
			actions.push_back({core::move(name), core::move(key)});
			if (actions.size() == 32) {
				break;
			}
		}
	}
	return actions;
}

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
