/**
 * @file
 */

#pragma once

#include "core/collection/MRUBuffer.h"
#include "ui/Panel.h"
#include "ui/ScriptEditor.h"
#include "voxelgenerator/LUAApi.h"
#include "voxelui/LUAApiWidget.h"
namespace voxelui {
class ScriptBrowserPanel;
}

namespace command {
struct CommandExecutionListener;
}

namespace voxedit {

class SceneManager;
typedef core::SharedPtr<SceneManager> SceneManagerPtr;

/**
 * @brief LUA script integration panel
 */
class ScriptPanel : public ui::Panel {
private:
	using Super = ui::Panel;
	struct ExecutorContext;
	struct MenuEntry {
		core::String category;
		core::String filename;
	};

	ui::ScriptEditor _scriptEditor;
	SceneManagerPtr _sceneMgr;
	voxelui::LUAApiWidget _luaApiWidget;
	voxelui::ScriptBrowserPanel *_scriptBrowserPanel = nullptr;
	core::String _activeScriptFilename;
	voxelgenerator::LUAScript _luaScript;
	core::DynamicArray<MenuEntry> _scriptMenuEntries;
	core::MRUBuffer<core::String> _recentScripts;
	core::String _requestedScript;

	void scriptMenuItem(const core::String &filename);

public:
	ScriptPanel(ui::IMGUIApp *app, const SceneManagerPtr &sceneMgr, voxelui::ScriptBrowserPanel *scriptBrowserPanel);
	void updateMenu();
	void update(const char *id, command::CommandExecutionListener &listener);

	bool updateEditor(const char *id);
#ifdef IMGUI_ENABLE_TEST_ENGINE
	void registerUITests(ImGuiTestEngine *engine, const char *id) override;
#endif
};

} // namespace voxedit
