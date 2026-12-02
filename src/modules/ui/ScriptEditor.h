/**
 * @file
 */

#pragma once

#include "core/Function.h"
#include "core/String.h"
#include "ui/TextEditor.h"

namespace ui {

struct ScriptEditorCallbacks {
	core::Function<void()> onReload;
	core::Function<void(const core::String &text)> onSave;
	core::Function<void(const core::String &text)> onSaveAs;
	core::String saveTooltip;
};

/**
 * @brief Reusable ImGui script editor window wrapping @c TextEditor
 */
class ScriptEditor {
private:
	TextEditor _textEditor;
	float _fontScale = 1.0f;
	bool _open = false;
	core::String _error;

	void editMenu();

public:
	void open(const core::String &text = core::String::Empty);
	void close();
	bool isOpen() const {
		return _open;
	}

	void setText(const core::String &text);
	core::String text() const;

	void setError(const core::String &error);
	const core::String &error() const {
		return _error;
	}

	TextEditor &textEditor() {
		return _textEditor;
	}
	const TextEditor &textEditor() const {
		return _textEditor;
	}

	bool update(const char *title, const char *editorId, const ScriptEditorCallbacks &callbacks = {});
};

} // namespace ui
