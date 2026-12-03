/**
 * @file
 */

#pragma once

#include "SceneGraph.h"
#include "core/Function.h"

namespace scenegraph {

constexpr const char *ScenePlayActionsProperty = "play.actions";

struct ScenePlayAction {
	core::String name;
	core::String defaultKey;
};

/** Read action declarations of the form name=key, one per line. */
core::DynamicArray<ScenePlayAction> parseScenePlayActions(const core::String &source);

/** Runs approved scene Lua on a disposable copy at a fixed simulation step. */
class ScenePlay {
private:
	core::ScopedPtr<SceneGraph> _scene;
	FrameIndex _frame = 0;
	double _time = 0.0;
	double _remainder = 0.0;

public:
	static constexpr double Step = 1.0 / 60.0;

	bool start(const SceneGraph &source, FrameIndex frame);
	void stop();
	void update(double seconds, const SceneInput &input, int timeoutMillis,
				const core::Function<void(const SceneScriptChanges &)> &onChanges = {});

	const SceneGraph *scene() const {
		return _scene;
	}
	FrameIndex frame() const {
		return _frame;
	}
};

} // namespace scenegraph
