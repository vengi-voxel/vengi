/**
 * @file
 */

#pragma once

#include "app/App.h"
#include "command/CommandHandler.h"
#include "core/SharedPtr.h"
#include "ui/Panel.h"
#include "ui/ScriptEditor.h"
#include "voxedit-util/ShadingMode.h"

namespace voxedit {

class SceneManager;
typedef core::SharedPtr<SceneManager> SceneManagerPtr;

class SceneSettingsPanel : public ui::Panel {
private:
	using Super = ui::Panel;
	SceneManagerPtr _sceneMgr;
	core::VarPtr _rendershadow;
	core::VarPtr _shadingMode;
	ui::ScriptEditor _sceneScriptEditor;
	void sceneColors(ShadingMode shadingMode);

public:
	SceneSettingsPanel(ui::IMGUIApp *app, const SceneManagerPtr &sceneMgr);
	void init();
	void update(const char *id, command::CommandExecutionListener &listener);
	bool updateEditor(const char *id);
#ifdef IMGUI_ENABLE_TEST_ENGINE
	void registerUITests(ImGuiTestEngine *engine, const char *id) override;
#endif
};

} // namespace voxedit
