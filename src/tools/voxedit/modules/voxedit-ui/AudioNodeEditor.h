/**
 * @file
 */
#pragma once

#include "core/UUID.h"
#include "scenegraph/SceneGraphNodeBlob.h"
#include "sound/SoundManager.h"

namespace scenegraph {
class SceneGraphNodeData;
}

namespace voxedit {

class SceneManager;

void audioNodeControls(SceneManager &sceneMgr, const scenegraph::SceneGraphNodeData &node);

class AudioNodeEditor {
private:
	core::UUID _node;
	scenegraph::SceneGraphNodeBlobData _blob;
	sound::Waveform _waveform;
	bool _focus = false;

public:
	void open(SceneManager &sceneMgr, const core::UUID &uuid);
	void close(SceneManager &sceneMgr);
	void draw(SceneManager &sceneMgr, const scenegraph::SceneGraphNodeData &node);
	void update(SceneManager &sceneMgr);
};

} // namespace voxedit
