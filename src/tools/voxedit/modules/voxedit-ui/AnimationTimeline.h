/**
 * @file
 */

#pragma once

#include "app/App.h"
#include "core/SharedPtr.h"
#include "core/UUID.h"
#include "core/Var.h"
#include "core/collection/Buffer.h"
#include "core/collection/DynamicArray.h"
#include "core/collection/Set.h"
#include "scenegraph/SceneGraphAnimation.h"
#include "scenegraph/SceneGraphNode.h"
#include "ui/Panel.h"

namespace scenegraph {
class SceneGraphNode;
}

namespace voxedit {

class SceneManager;
typedef core::SharedPtr<SceneManager> SceneManagerPtr;

class AnimationTimeline : public ui::Panel {
private:
	using Super = ui::Panel;

	core::VarPtr _animationPlaying;
	// modifications on the keyframes would result in incorrect selection in neo-sequencer - so let's ensure to reset
	// the selection after a modification
	bool _clearSelection = false;
	bool _loop = true;
	double _frameTimeSeconds = 0.0;
	double _fps = 22.0;
	int32_t _startFrame = 0;
	int32_t _endFrame = 100;
	bool _frameAll = true;
	core::UUID _lastActivedNodeUUID;
	struct Selection {
		scenegraph::FrameIndex frameIdx;
		core::UUID nodeUUID;
	};
	core::Buffer<Selection> _selectionBuffer;
	uint32_t _lastKeyframeSelectionSize = 0;
	struct KeyframeDragState {
		core::UUID nodeUUID;
		scenegraph::SceneGraphKeyFrames keyframes;
	};
	core::DynamicArray<KeyframeDragState> _keyframeDragStates;
	core::Set<core::UUID, 11, core::UUIDHash> _keyframeDragChangedNodes;
	SceneManagerPtr _sceneMgr;

	void header(scenegraph::FrameIndex currentFrame, scenegraph::FrameIndex maxFrame);
	void timelineEntry(scenegraph::FrameIndex currentFrame, core::Buffer<Selection> &selectionBuffer,
					   core::Buffer<scenegraph::FrameIndex> &selectedFrames,
					   scenegraph::SceneGraphNode &node);
	void sequencer(scenegraph::FrameIndex &currentFrame, scenegraph::FrameIndex maxFrame);
	void recordMovedKeyFrames();

public:
	AnimationTimeline(ui::IMGUIApp *app, const SceneManagerPtr &sceneMgr)
		: Super(app, "animationtimeline"), _sceneMgr(sceneMgr) {
	}
	bool init();
	bool update(const char *id, double deltaFrameSeconds);
	void setFPS(double fps);
	void resetFrames();
#ifdef IMGUI_ENABLE_TEST_ENGINE
	void registerUITests(ImGuiTestEngine *engine, const char *id) override;
#endif
};

inline void AnimationTimeline::resetFrames() {
	_startFrame = 0;
	_frameAll = true;
}

} // namespace voxedit
