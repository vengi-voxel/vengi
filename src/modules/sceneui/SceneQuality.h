/**
 * @file
 */

#pragma once

#include "core/String.h"

namespace sceneui {

class SceneQuality {
public:
	enum Level { High, Medium, Low, RaycastLow };

	// Pass the unscaled viewport area for ray casting, zero for meshes.
	// Only preset changes return true. Query resolution() every frame.
	bool update(const core::String &mode, double seconds, double fpsCap, bool visible, int raycastPixels = 0);
	float resolution() const;
	Level level() const {
		return _level;
	}

private:
	bool updateRaycast(double seconds, double fpsCap);
	int _raycastPixels = 0;
	int _budget = 0;
	double _slowest = 0.0;
	core::String _mode;
	Level _level = High;
	double _seconds = 0.0;
	int _frames = 0;
	double _fastSeconds = 0.0;
	int _promotionWait = 10;
};

} // namespace sceneui
