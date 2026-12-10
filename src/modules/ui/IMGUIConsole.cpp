/**
 * @file
 */

#include "IMGUIConsole.h"
#include "IMGUIApp.h"
#include "IMGUIEx.h"
#include "IconsLucide.h"
#include "ScopedPanel.h"
#include "ScopedStyle.h"
#include "command/CommandHandler.h"
#include "core/BindingContext.h"
#include "core/ConfigVar.h"
#include "core/Log.h"
#include "core/Var.h"
#include "imgui.h"
#include "util/Console.h"

namespace ui {

int IMGUIConsole::inputTextCallback(ImGuiInputTextCallbackData *data) {
	IMGUIConsole *console = (IMGUIConsole *)data->UserData;
	console->_commandLine = core::String(data->Buf, (size_t)data->BufTextLen);
	if (data->EventFlag == ImGuiInputTextFlags_CallbackCompletion) {
		console->autoComplete();
	} else if (data->EventFlag == ImGuiInputTextFlags_CallbackHistory) {
		if (data->EventKey == ImGuiKey_UpArrow) {
			console->cursorUp();
		} else if (data->EventKey == ImGuiKey_DownArrow) {
			console->cursorDown();
		}
	}
	const core::String &commandLine = console->commandLine();
	if (!commandLine.equals(data->Buf)) {
		data->DeleteChars(0, data->BufTextLen);
		data->InsertChars(0, commandLine.c_str());
	}
	return 0;
}

void IMGUIConsole::addLogLine(int category, Log::Level priority, const char *message) {
	Super::addLogLine(category, priority, message);
	if (priority <= Log::Level::Info) {
		return;
	}

	int toastType;
	switch (priority) {
	case Log::Level::Trace:
	case Log::Level::Debug:
		toastType = ImGuiToastType_Debug;
		break;
	case Log::Level::Warn:
		toastType = ImGuiToastType_Warning;
		break;
	case Log::Level::Error:
		toastType = ImGuiToastType_Error;
		break;
	case Log::Level::Info:
		toastType = ImGuiToastType_Info;
		break;
	default:
		return;
	}
	const core::String &rawMsg = removeAnsiColors(message);
	_notifications.emplace_back(toastType, rawMsg);
}

void IMGUIConsole::drawString(const Message &msg) {
	ScopedStyle style;
	switch (msg.priority) {
	case Log::Level::Warn:
		style.setColor(ImGuiCol_Text, ImColor(255, 127, 0, 255));
		break;
	case Log::Level::Error:
		style.setColor(ImGuiCol_Text, ImColor(255, 0, 0, 255));
		break;
	default:
		break;
	}
	ImGui::TextUnformatted(msg.message.c_str());
}

void IMGUIConsole::drawContent(command::CommandExecutionListener &listener) {
	if (ImGui::BeginMenuBar()) {
		if (ImGui::BeginIconMenu(ICON_LC_FILE, _("File"))) {
			ImGui::CommandIconMenuItem(ICON_LC_LIST_X, _("Clear"), "con_clear", true, &listener);
			ImGui::Separator();
			if (ImGui::IconMenuItem(ICON_LC_CLIPBOARD_COPY, _("Copy"))) {
				ImGui::LogToClipboard();
				for (const Message &msg : _messages) {
					ImGui::TextUnformatted(msg.message.c_str());
				}
				ImGui::LogFinish();
				ImGui::CloseCurrentPopup();
			}
			ImGui::EndMenu();
		}
		if (ImGui::BeginIconMenu(ICON_LC_MENU, _("Options"))) {
			bool debug = (Log::Level)core::getVar(cfg::CoreLogLevel)->intVal() <= Log::Level::Debug;
			if (ImGui::Checkbox(_("Debug"), &debug)) {
				core::getVar(cfg::CoreLogLevel)->setVal(debug ? (int)Log::Level::Debug : (int)Log::Level::Info);
			}
			ImGui::TooltipTextUnformatted(_("Enable debug logging for the console"));
			ImGui::IconCheckbox(ICON_LC_LOCK, _("Auto scrolling"), &_autoScrollEnabled);
			ImGui::EndMenu();
		}
		ImGui::EndMenuBar();
	}
	const float footerHeight = ImGui::GetStyle().ItemSpacing.y + ImGui::GetFrameHeightWithSpacing();
	ImGui::BeginChild("ScrollingRegion", ImVec2(0, -footerHeight), ImGuiChildFlags_FrameStyle, ImGuiWindowFlags_HorizontalScrollbar);

	ImGuiListClipper clipper;
	clipper.Begin(_messages.size(), ImGui::GetTextLineHeightWithSpacing());
	while (clipper.Step()) {
		for (int line_no = clipper.DisplayStart; line_no < clipper.DisplayEnd; line_no++) {
			const Message &msg = _messages[line_no];
			drawString(msg);
		}
	}
	if (_autoScrollEnabled && ImGui::GetScrollY() >= ImGui::GetScrollMaxY()) {
		ImGui::SetScrollHereY(1.0f);
	}

	ImGui::EndChild();
	// Completion and history can reallocate _commandLine. Give ImGui storage that only it can resize.
	core::String input = core::move(_commandLine);
	const bool submitted = ImGui::InputText(_("Command"), &input,
		ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_EscapeClearsAll |
		ImGuiInputTextFlags_CallbackCompletion | ImGuiInputTextFlags_CallbackHistory, inputTextCallback, this);
	_commandLine = core::move(input);
	if (submitted) {
		core::ScopedBindingContext context(core::BindingContext::All);
		executeCommandLine(&listener);
		ImGui::SetKeyboardFocusHere(-1);
	}
}

bool IMGUIConsole::render(command::CommandExecutionListener &listener) {
	const ImGuiWindowFlags flags = ImGuiWindowFlags_HorizontalScrollbar | ImGuiWindowFlags_MenuBar;
	static ScopedPanel panel(cfg::UIShowConsole);
	if (!panel.isOpen()) {
		return false;
	}
	if (ScopedPanel::Scope scope = panel.begin(UI_CONSOLE_WINDOW_TITLE, flags)) {
		drawContent(listener);
	}
	return true;
}

void IMGUIConsole::renderNotifications() {
	ImGui::RenderNotifications(_notifications);
}

} // namespace ui
