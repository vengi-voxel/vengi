/**
 * @file
 */

#include "AudioNodeEditor.h"
#include "scenegraph/SceneGraphNodeData.h"
#include "ui/IMGUIEx.h"
#include "ui/IconsLucide.h"
#include "voxedit-util/SceneManager.h"

namespace voxedit {

void audioNodeControls(SceneManager &sceneMgr, const scenegraph::SceneGraphNodeData &node) {
	const core::UUID &uuid = node.uuid();
	if (ImGui::Button(_("Play sound")) && !sceneMgr.playAudioPreview(uuid)) {
		ImGui::OpenPopup(_("Sound preview"));
	}
	ImGui::SameLine();
	if (ImGui::Button(_("Stop sound"))) {
		sceneMgr.stopAudioPreview(uuid);
	}
	if (ImGui::BeginPopup(_("Sound preview"))) {
		ImGui::TextUnformatted(_("Could not play this sound. Check that sound is enabled and the clip is valid."));
		ImGui::EndPopup();
	}

	ImGui::BeginDisabled(node.locked() || sceneMgr.isLocked());
	float volume = node.audioVolume() * 100.0f;
	if (ImGui::SliderFloat(_("Volume"), &volume, 0.0f, 100.0f, "%.0f%%", ImGuiSliderFlags_AlwaysClamp)) {
		sceneMgr.nodeSetProperty(uuid, scenegraph::PropAudioVolume, core::string::toString(volume / 100.0f));
	}
	float pitch = node.audioPitch();
	if (ImGui::DragFloat(_("Pitch"), &pitch, 0.01f, 0.125f, 8.0f, "%.3f", ImGuiSliderFlags_AlwaysClamp)) {
		sceneMgr.nodeSetProperty(uuid, scenegraph::PropAudioPitch, core::string::toString(pitch));
	}
	bool loop = node.audioLoop();
	if (ImGui::Checkbox(_("Loop"), &loop)) {
		sceneMgr.nodeSetProperty(uuid, scenegraph::PropAudioLoop, core::string::toString(loop));
	}
	float range = node.audioRange();
	if (ImGui::DragFloat(_("Range"), &range, 1.0f, 0.0f, 1000000.0f, "%.1f", ImGuiSliderFlags_AlwaysClamp)) {
		sceneMgr.nodeSetProperty(uuid, scenegraph::PropAudioRange, core::string::toString(range));
	}
	ImGui::SetItemTooltip("%s", _("Audible distance in scene units. Zero sets non-positional playback."));
	const bool quadratic = node.property(scenegraph::PropAudioFalloff) == "quadratic";
	if (ImGui::BeginCombo(_("Falloff"), quadratic ? _("Quadratic") : _("Linear"))) {
		if (ImGui::Selectable(_("Linear"), !quadratic)) {
			sceneMgr.nodeSetProperty(uuid, scenegraph::PropAudioFalloff, "linear");
		}
		if (ImGui::Selectable(_("Quadratic"), quadratic)) {
			sceneMgr.nodeSetProperty(uuid, scenegraph::PropAudioFalloff, "quadratic");
		}
		ImGui::EndCombo();
	}
	ImGui::SetItemTooltip("%s", _("Attenuation curve for spatial playback."));
	ImGui::EndDisabled();
}

static void drawWaveform(const sound::Waveform &waveform) {
	const float width = ImGui::GetContentRegionAvail().x;
	if (width <= 0.0f) {
		return;
	}
	const float height = ImGui::GetTextLineHeight() * 4.0f;
	ImDrawList *draw = ImGui::GetWindowDrawList();
	for (int channel = 0; channel < waveform.channelCount; ++channel) {
		const auto &peaks = waveform.channels[channel];
		const ImVec2 origin = ImGui::GetCursorScreenPos();
		const ImVec2 end(origin.x + width, origin.y + height);
		ImGui::Dummy(ImVec2(width, height));
		if (!ImGui::IsItemVisible()) {
			continue;
		}
		const float middle = origin.y + height * 0.5f;
		const float radius = height * 0.5f - 1.0f;
		draw->AddRectFilled(origin, end, ImGui::GetColorU32(ImGuiCol_FrameBg));
		draw->AddLine(ImVec2(origin.x, middle), ImVec2(end.x, middle), ImGui::GetColorU32(ImGuiCol_Border));
		const ImU32 color = ImGui::GetColorU32(ImGuiCol_PlotLines);
		const float step = width / (float)peaks.size();
		for (size_t i = 0; i < peaks.size(); ++i) {
			const auto &peak = peaks[i];
			const float x = origin.x + ((float)i + 0.5f) * step;
			const float top = middle - peak.maximum * radius;
			const float bottom = middle - peak.minimum * radius;
			draw->AddLine(ImVec2(x, top), ImVec2(x, core_max(top + 1.0f, bottom)), color);
		}
	}
}

void AudioNodeEditor::open(SceneManager &sceneMgr, const core::UUID &uuid) {
	if (_node != uuid) {
		close(sceneMgr);
		_node = uuid;
	}
	_focus = true;
}

void AudioNodeEditor::close(SceneManager &sceneMgr) {
	if (_node.isValid()) {
		sceneMgr.stopAudioPreview(_node);
	}
	_node = core::UUID{};
	_blob.release();
	_waveform = {};
	_focus = false;
}

void AudioNodeEditor::update(SceneManager &sceneMgr) {
	if (!_node.isValid()) {
		return;
	}
	const scenegraph::SceneGraphNodeData *node = scenegraph::toDataNode(sceneMgr.sceneGraphNodeByUUID(_node));
	if (!node || !node->audioDataFormat()) {
		close(sceneMgr);
		return;
	}
	const auto &blob = node->blobData();
	if (_blob != blob) {
		if (_blob) {
			sceneMgr.stopAudioPreview(_node);
		}
		_blob = blob;
		if (blob) {
			sound::buildWaveform(blob->data(), blob->size(), _waveform);
		} else {
			_waveform = {};
		}
	}
	if (_focus) {
		ImGui::SetNextWindowFocus();
		_focus = false;
	}
	ImGui::SetNextWindowSize(ImVec2(ImGui::Size(32.0f), ImGui::Size(22.0f)), ImGuiCond_FirstUseEver);
	const auto title =
		core::String::format(ICON_LC_FILE_AUDIO " %s: %s###dataAudioEditor", _("Audio Data"), node->name().c_str());
	bool opened = true;
	if (ImGui::Begin(title.c_str(), &opened)) {
		if (_waveform.channelCount > 0) {
			ImGui::Text(_("%.2f s  |  %d Hz  |  %s"), _waveform.duration, _waveform.sampleRate,
						_waveform.channelCount == 1 ? _("Mono") : _("Stereo"));
			drawWaveform(_waveform);
		} else {
			ImGui::TextUnformatted(_("No waveform available for this clip."));
		}
		audioNodeControls(sceneMgr, *node);
	}
	ImGui::End();
	if (!opened) {
		close(sceneMgr);
	}
}

} // namespace voxedit
