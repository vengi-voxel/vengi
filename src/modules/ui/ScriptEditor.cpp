/**
 * @file
 */

#include "ScriptEditor.h"
#include "IMGUIEx.h"
#include "IconsLucide.h"
#include "core/TraceScoped.h"
#include "math/Scalar.h"
#include <SDL3/SDL_keyboard.h>

// Use the backend's key mapping for the current keyboard layout.
ImGuiKey ImGui_ImplSDL3_KeyEventToImGuiKey(SDL_Keycode keycode, SDL_Scancode scancode, SDL_Keymod mods);

namespace ui {

static bool zoomKeyPressed(SDL_Keycode symbol, ImGuiKey fallback, ImGuiKey keypad) {
	if (ImGui::IsKeyPressed(fallback) || ImGui::IsKeyPressed(keypad)) {
		return true;
	}
	SDL_Keymod mods = SDL_KMOD_NONE;
	const SDL_Scancode scancode = SDL_GetScancodeFromKey(symbol, &mods);
	const ImGuiKey key = ImGui_ImplSDL3_KeyEventToImGuiKey(symbol, scancode, mods);
	return key != ImGuiKey_None && ImGui::IsKeyPressed(key);
}

void ScriptEditor::open(const core::String &text) {
	_open = true;
	if (!text.empty()) {
		_textEditor.SetText(text.c_str());
	}
}

void ScriptEditor::close() {
	_open = false;
}

void ScriptEditor::setText(const core::String &text) {
	_textEditor.SetText(text.c_str());
}

core::String ScriptEditor::text() const {
	return _textEditor.GetText();
}

void ScriptEditor::setError(const core::String &error) {
	_error = error;
}

void ScriptEditor::editMenu() {
	if (ImGui::IconMenuItem(ICON_LC_UNDO, _("Undo"), nullptr, false, _textEditor.CanUndo())) {
		_textEditor.Undo();
	}
	if (ImGui::IconMenuItem(ICON_LC_REDO, _("Redo"), nullptr, false, _textEditor.CanRedo())) {
		_textEditor.Redo();
	}

	ImGui::Separator();

	if (ImGui::IconMenuItem(ICON_LC_CLIPBOARD_COPY, _("Copy"), nullptr, false, _textEditor.HasSelection())) {
		_textEditor.Copy();
	}
	if (ImGui::IconMenuItem(ICON_LC_SCISSORS, _("Cut"), nullptr, false, _textEditor.HasSelection())) {
		_textEditor.Cut();
	}
	if (ImGui::IconMenuItem(ICON_LC_DELETE, _("Delete"), nullptr, false, _textEditor.HasSelection())) {
		_textEditor.Delete();
	}
	if (ImGui::IconMenuItem(ICON_LC_CLIPBOARD_PASTE, _("Paste"), nullptr, false,
							ImGui::GetClipboardText() != nullptr)) {
		_textEditor.Paste();
	}

	ImGui::Separator();

	if (ImGui::MenuItem(_("Select all"), nullptr, nullptr)) {
		_textEditor.SelectAll();
	}
}

bool ScriptEditor::update(const char *title, const char *editorId, const ScriptEditorCallbacks &callbacks) {
	if (!_open) {
		return false;
	}
	core_trace_scoped(ScriptEditor);
	if (ImGui::Begin(title, &_open, ImGuiWindowFlags_MenuBar | ImGuiWindowFlags_HorizontalScrollbar)) {
		if (ImGui::BeginMenuBar()) {
			if (ImGui::BeginIconMenu(ICON_LC_FILE, _("File"))) {
				if (callbacks.onReload && ImGui::IconMenuItem(ICON_LC_LOADER_CIRCLE, _("Reload"))) {
					callbacks.onReload();
				}
				if (callbacks.onSave) {
					if (ImGui::IconMenuItem(ICON_LC_SAVE, _("Save"))) {
						callbacks.onSave(_textEditor.GetText());
					}
					if (!callbacks.saveTooltip.empty()) {
						ImGui::TooltipTextUnformatted(callbacks.saveTooltip.c_str());
					}
				}
				if (callbacks.onSaveAs && ImGui::IconMenuItem(ICON_LC_SAVE, _("Save as"))) {
					callbacks.onSaveAs(_textEditor.GetText());
				}
				if (ImGui::IconMenuItem(ICON_LC_X, _("Close"))) {
					_open = false;
				}
				ImGui::EndMenu();
			}
			if (ImGui::BeginIconMenu(ICON_LC_PENCIL, _("Edit"))) {
				editMenu();
				ImGui::EndMenu();
			}

			ImGui::EndMenuBar();
		}

		if (!_error.empty()) {
			ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.35f, 0.35f, 1.0f));
			ImGui::TextWrapped("%s", _error.c_str());
			ImGui::PopStyleColor();
			ImGui::Separator();
		}

		const ImGuiIO &io = ImGui::GetIO();
		if (io.KeyCtrl && !io.KeyAlt && ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows)) {
			float steps = ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) ? io.MouseWheel : 0.0f;
			steps += zoomKeyPressed(SDLK_PLUS, ImGuiKey_Equal, ImGuiKey_KeypadAdd) ? 1.0f : 0.0f;
			steps -= zoomKeyPressed(SDLK_MINUS, ImGuiKey_Minus, ImGuiKey_KeypadSubtract) ? 1.0f : 0.0f;
			_fontScale = math::clamp(_fontScale + steps * 0.1f, 0.6f, 2.5f);
		}
		ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * _fontScale);
		_textEditor.Render(editorId);
		ImGui::PopFont();
		if (ImGui::BeginPopupContextItem("##scripteditcontext")) {
			editMenu();
			ImGui::EndPopup();
		}
	}
	ImGui::End();
	return true;
}

} // namespace ui
