/**
 * @file
 */

#pragma once

#include "AudioNodeEditor.h"
#include "ui/Panel.h"
#include "ui/ScriptEditor.h"
#include "video/Texture.h"
#include "command/CommandHandler.h"
#include "core/UUID.h"
#include "core/Var.h"
#include "core/collection/Set.h"
#include "scenegraph/SceneGraphNode.h"
#include "math/Vec3i.h"
#include "math/Vec3f.h"

namespace io {
struct FormatDescription;
}
namespace video {
class Camera;
}
namespace scenegraph {
class SceneGraph;
class SceneGraphNode;
class SceneGraphNodeCamera;
class SceneGraphNodeData;
}

namespace voxedit {

class SceneManager;
typedef core::SharedPtr<SceneManager> SceneManagerPtr;

struct ModelNodeSettings;

class SceneGraphPanel : public ui::Panel {
private:
	using Super = ui::Panel;
	core::VarPtr _animationSpeedVar;
	core::VarPtr _hideInactive;
	bool _hasFocus = false;
	bool _popupDragAndDrop = false;
	bool _scrollToActiveNode = false;
	core::UUID _dragDropSourceNodeUUID;
	core::UUID _dragDropTargetNodeUUID;
	core::UUID _lastActivedNodeUUID;
	SceneManagerPtr _sceneMgr;
	ui::ScriptEditor _luaEditor;
	AudioNodeEditor _audioEditor;
	core::UUID _luaNode;
	scenegraph::SceneGraphNodeBlobData _luaBlob;
	core::String _savedLuaText;
	bool _focusLuaEditor = false;
	core::String _dataImportError;
	core::String _imageEditError;
	core::UUID _imageNode;
	scenegraph::SceneGraphNodeBlobData _imageBlob;
	const io::FormatDescription *_imageFormat = nullptr;
	video::TexturePtr _imageTexture;
	bool _imagePreviewOpen = false;
	bool _focusImagePreview = false;

	struct DisplayNode {
		DisplayNode(int _nodeId, int _depth, bool _hasChildren) :
			nodeId(_nodeId), depth(_depth), hasChildren(_hasChildren) {
		}
		int nodeId;
		int depth;
		bool hasChildren;
	};
	core::DynamicArray<DisplayNode> _displayNodes;
	core::Set<core::UUID, 11, core::UUIDHash> _collapsedNodes;
	size_t _cachedNodeCount = 0;
	bool _displayListDirty = true;

	core::String _filterName;
	core::String _cachedFilterName;
	scenegraph::SceneGraphNodeType _filterType = scenegraph::SceneGraphNodeType::All;
	scenegraph::SceneGraphNodeType _cachedFilterType = scenegraph::SceneGraphNodeType::All;
	bool isFiltered(const scenegraph::SceneGraphNode &node) const;

	void registerPopups();
	bool loadLuaSource(const scenegraph::SceneGraphNodeData &node);
	void openLuaEditor(const scenegraph::SceneGraphNodeData &node);
	void updateLuaEditor();
	void importData();
	void updateImagePreview();
	void detailView(scenegraph::SceneGraphNode &node);
	void renderNode(video::Camera &camera, const scenegraph::SceneGraph &sceneGraph, const DisplayNode &displayNode,
					ModelNodeSettings *modelNodeSettings, command::CommandExecutionListener &listener,
					int referencedNodeId);
	void rebuildDisplayList(const scenegraph::SceneGraph &sceneGraph, int nodeId, int depth);
	void ensureDisplayList(const scenegraph::SceneGraph &sceneGraph);

	// remove nodes from collapsed list to ensure visibility of the given node
	void makeVisible(const scenegraph::SceneGraph &sceneGraph, const scenegraph::SceneGraphNode &node);

	void prepareNewModelNode(const scenegraph::SceneGraph &sceneGraph, int nodeId, ModelNodeSettings *modelNodeSettings);
	void contextMenu(video::Camera &camera, const scenegraph::SceneGraph &sceneGraph, scenegraph::SceneGraphNode &node,
					 ModelNodeSettings *modelNodeSettings, command::CommandExecutionListener &listener);
public:
	SceneGraphPanel(ui::IMGUIApp *app, const SceneManagerPtr &sceneMgr) : Super(app, "scenegraph"), _sceneMgr(sceneMgr) {
	}

	bool _popupNewModelNode = false;
	bool _popupResizeNode = false;
	bool _popupRescaleNode = false;
	int _resizeNodeId = InvalidNodeId;
	int _rescaleNodeId = InvalidNodeId;
	math::Vec3i _resizeMins {0};
	math::Vec3i _resizeMaxs {0};
	math::Vec3i _rescaleTargetSize {0};
	math::Vec3f _rescalePercent {100.0f};
	bool _rescaleMaintainAspectRatio = true;
	bool _rescaleUseVoxelSize = true;
	bool init();
	void shutdown();
	void update(video::Camera &camera, const char *id, ModelNodeSettings *modelNodeSettings,
				command::CommandExecutionListener &listener);
	bool hasFocus() const;
#ifdef IMGUI_ENABLE_TEST_ENGINE
	void registerUITests(ImGuiTestEngine *engine, const char *id) override;
#endif
};

}
