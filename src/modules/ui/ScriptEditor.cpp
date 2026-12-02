/**
 * @file
 */

#include "ScriptEditor.h"
#include "IMGUIEx.h"
#include "IconsLucide.h"
#include "core/TraceScoped.h"

namespace ui {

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
					_textEditor.SetSelection(TextEditor::Coordinates(),
											 TextEditor::Coordinates(_textEditor.GetTotalLines(), 0));
				}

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

		_textEditor.Render(editorId);
	}
	ImGui::End();
	return true;
}

} // namespace ui
