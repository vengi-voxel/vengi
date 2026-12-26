/**
 * @file
 */

#pragma once

#include "core/String.h"

namespace sceneui {

class SceneQuality {
public:
	enum Level { High, Medium, Low };

	// Returns true only when the player needs to apply a preset.
	bool update(const core::String &mode, double seconds, double fpsCap, bool visible);
	Level level() const { return _level; }

private:
	core::String _mode;
	Level _level = High;
	double _seconds = 0.0;
	int _frames = 0;
	int _fastWindows = 0;
	int _promotionWait = 5;
};

} // namespace sceneui
