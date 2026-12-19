/**
 * @file
 */

#include "AudioNodeEditor.h"
#include "scenegraph/SceneGraphNodeData.h"
#include "sceneruntime/AmbientSounds.h"
#include "video/Camera.h"
#include "ui/IMGUIEx.h"
#include "ui/IconsLucide.h"
#include "voxedit-util/SceneManager.h"

namespace voxedit {

static void spatialControls(SceneManager &sceneMgr, const scenegraph::SceneGraphNodeData &node) {
	const scenegraph::SceneGraph &graph = sceneMgr.sceneGraph();
	const core::String sourceId = node.property(scenegraph::PropAudioSource);
	const scenegraph::SceneGraphNode *source = sourceId.empty() ? &node : graph.findNodeByUUID(core::UUID(sourceId));
	const char *label = sourceId.empty() ? _("This node") : source ? source->name().c_str() : _("Missing source");
	if (ImGui::BeginCombo(_("Source"), label, ImGuiComboFlags_HeightLarge)) {
		static ImGuiTextFilter search;
		if (ImGui::IsWindowAppearing()) {
			search.Clear();
			ImGui::SetKeyboardFocusHere();
		}
		search.Draw(_("Search"));
		if (ImGui::Selectable(_("This node"), sourceId.empty()) && !sourceId.empty()) {
			sceneMgr.nodeRemoveProperty(node.uuid(), scenegraph::PropAudioSource);
		}
		for (auto it = graph.beginAll(); it != graph.end(); ++it) {
			const scenegraph::SceneGraphNode &candidate = *it;
			if (candidate.uuid() == node.uuid() || candidate.name().empty() || !search.PassFilter(candidate.name().c_str())) {
				continue;
			}
			ImGui::PushID(candidate.id());
			if (ImGui::Selectable(candidate.name().c_str(), &candidate == source)) {
				sceneMgr.nodeSetProperty(node.uuid(), scenegraph::PropAudioSource, candidate.uuid().str());
			}
			ImGui::PopID();
		}
		ImGui::EndCombo();
	}
	ImGui::SetItemTooltipUnformatted(_("Follow the position and visibility of a scene node."));
	if (!source) {
		ImGui::TextWrapped("%s", _("The source is missing. Choose another node to restore playback."));
	}
	float range = node.audioRange();
	if (ImGui::DragFloat(_("Range"), &range, 1.0f, 0.0f, 1000000.0f, "%.1f", ImGuiSliderFlags_AlwaysClamp)) {
		sceneMgr.nodeSetProperty(node.uuid(), scenegraph::PropAudioRange, core::string::toString(range));
	}
	ImGui::SetItemTooltip("%s", _("Audible distance in scene units. Zero sets non-positional playback."));
	const bool quadratic = node.property(scenegraph::PropAudioFalloff) == "quadratic";
	if (ImGui::BeginCombo(_("Falloff"), quadratic ? _("Quadratic") : _("Linear"))) {
		if (ImGui::Selectable(_("Linear"), !quadratic)) {
			sceneMgr.nodeSetProperty(node.uuid(), scenegraph::PropAudioFalloff, "linear");
		}
		if (ImGui::Selectable(_("Quadratic"), quadratic)) {
			sceneMgr.nodeSetProperty(node.uuid(), scenegraph::PropAudioFalloff, "quadratic");
		}
		ImGui::EndCombo();
	}
	ImGui::SetItemTooltip("%s", _("Attenuation curve for spatial playback."));
	const video::Camera *camera = sceneMgr.activeCamera();
	if (camera && source) {
		const scenegraph::FrameIndex frame = sceneMgr.currentFrame();
		const float gain = scenegraph::AmbientSounds::volumeAt(graph, node, frame, camera->eye());
		const math::Vec3f position = graph.transformForFrame(*source, frame).worldTranslation();
		const float distance = math::length(camera->eye() - position);
		const core::String level = core::String::format(_("At camera  %.0f%%  |  %.1f units"), gain * 100.0f, distance);
		ImGui::ProgressBar(gain, ImVec2(-1, 0), level.c_str());
		ImGui::SetItemTooltipUnformatted(_("Volume after distance falloff, before channel selection and master volume."));
	}
}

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
	ImGui::SetItemTooltipUnformatted(_("Playback speed. Ctrl-click to enter an exact value."));
	bool loop = node.audioLoop();
	if (ImGui::Checkbox(_("Loop"), &loop)) {
		if (sceneMgr.nodeSetProperty(uuid, scenegraph::PropAudioLoop, core::string::toString(loop)) &&
			sceneMgr.audioPreviewPosition(uuid) >= 0.0f) {
			sceneMgr.playAudioPreview(uuid);
		}
	}
	ImGui::SameLine();
	const core::String role = node.property(scenegraph::PropRole);
	bool ambient = role == "ambient";
	ImGui::BeginDisabled(!role.empty() && !ambient);
	if (ImGui::Checkbox(_("Ambient"), &ambient)) {
		if (ambient) {
			sceneMgr.nodeSetProperty(uuid, scenegraph::PropRole, "ambient");
		} else {
			sceneMgr.nodeRemoveProperty(uuid, scenegraph::PropRole);
		}
	}
	ImGui::EndDisabled();
	ImGui::SetItemTooltipUnformatted(_("Play automatically when the camera enters the audible range."));
	core::String channel = node.property(scenegraph::PropAudioChannel);
	if (ImGui::InputTextWithHint(_("Channel"), _("Unrestricted"), &channel,
								 ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll)) {
		sceneMgr.nodeSetProperty(uuid, scenegraph::PropAudioChannel, channel);
	}
	ImGui::SetItemTooltip("%s", _("Only one sound plays per named channel. Leave empty to allow overlap."));
	if (ambient) {
		ImGui::SeparatorText(_("Spatial audio"));
		spatialControls(sceneMgr, node);
	}
	ImGui::EndDisabled();
}

static void drawWaveform(const sound::Waveform &waveform, SceneManager &sceneMgr, const core::UUID &uuid) {
	const float width = ImGui::GetContentRegionAvail().x;
	if (width <= 0.0f) {
		return;
	}
	const float height = ImGui::GetTextLineHeight() * 4.0f;
	const float progress = sceneMgr.audioPreviewPosition(uuid);
	ImDrawList *draw = ImGui::GetWindowDrawList();
	for (int channel = 0; channel < waveform.channelCount; ++channel) {
		const auto &peaks = waveform.channels[channel];
		const ImVec2 origin = ImGui::GetCursorScreenPos();
		const ImVec2 end(origin.x + width, origin.y + height);
		ImGui::InvisibleButton(channel == 0 ? "##waveform" : "##waveformRight", ImVec2(width, height));
		if (ImGui::IsItemHovered() || ImGui::IsItemActive()) {
			const float fraction = core_min(0.99999f, core_max(0.0f, (ImGui::GetMousePos().x - origin.x) / width));
			ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
			ImGui::SetTooltip(_("Play from %.2f s"), fraction * waveform.duration);
			if (ImGui::IsItemClicked() || (ImGui::IsItemActive() && ImGui::GetIO().MouseDelta.x != 0.0f)) {
				sceneMgr.playAudioPreview(uuid, fraction);
			}
		}
		if (!ImGui::IsItemVisible()) {
			continue;
		}
		const float middle = origin.y + height * 0.5f;
		const float radius = height * 0.5f - 1.0f;
		draw->AddRectFilled(origin, end, ImGui::GetColorU32(ImGuiCol_FrameBg));
		const ImU32 grid = ImGui::GetColorU32(ImGuiCol_Border);
		draw->AddLine(ImVec2(origin.x, middle), ImVec2(end.x, middle), grid);
		for (int i = 1; i < 4; ++i) {
			const float x = origin.x + width * i / 4.0f;
			draw->AddLine(ImVec2(x, origin.y), ImVec2(x, end.y), grid);
		}
		const ImU32 color = ImGui::GetColorU32(ImGuiCol_PlotLines);
		const ImU32 played = ImGui::GetColorU32(ImGuiCol_PlotHistogram);
		const float cursor = origin.x + width * progress;
		const float step = width / (float)peaks.size();
		for (size_t i = 0; i < peaks.size(); ++i) {
			const auto &peak = peaks[i];
			const float x = origin.x + ((float)i + 0.5f) * step;
			const float top = middle - peak.maximum * radius;
			const float bottom = middle - peak.minimum * radius;
			draw->AddLine(ImVec2(x, top), ImVec2(x, core_max(top + 1.0f, bottom)), x < cursor ? played : color);
		}
		if (progress >= 0.0f) {
			draw->AddLine(ImVec2(cursor, origin.y), ImVec2(cursor, end.y), ImGui::GetColorU32(ImGuiCol_Text), 2.0f);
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

void AudioNodeEditor::draw(SceneManager &sceneMgr, const scenegraph::SceneGraphNodeData &node) {
	const scenegraph::SceneGraphNodeBlobData &blob = node.blobData();
	if (_blob != blob) {
		if (_blob && _node == node.uuid()) {
			sceneMgr.stopAudioPreview(_node);
		}
		_blob = blob;
		_waveform = {};
		if (blob) {
			sound::buildWaveform(blob->data(), blob->size(), _waveform);
		}
	}
	if (_waveform.channelCount > 0) {
		const float progress = sceneMgr.audioPreviewPosition(node.uuid());
		ImGui::Text(_("%.2f / %.2f s  |  %d Hz  |  %s"), core_max(progress, 0.0f) * _waveform.duration,
					_waveform.duration, _waveform.sampleRate, _waveform.channelCount == 1 ? _("Mono") : _("Stereo"));
		drawWaveform(_waveform, sceneMgr, node.uuid());
	} else {
		ImGui::TextWrapped("%s", _("No waveform available for this clip."));
	}
	ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x * 0.62f);
	audioNodeControls(sceneMgr, node);
	ImGui::PopItemWidth();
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
	if (_focus) {
		ImGui::SetNextWindowFocus();
		_focus = false;
	}
	const float row = ImGui::GetFrameHeightWithSpacing();
	ImGui::SetNextWindowSize(ImVec2(ImGui::GetFontSize() * 28.0f, row * 17.0f), ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowSizeConstraints(ImVec2(ImGui::GetFontSize() * 20.0f, row * 9.0f), ImVec2(FLT_MAX, FLT_MAX));
	const auto title =
		core::String::format(ICON_LC_FILE_AUDIO " %s: %s###dataAudioEditor", _("Audio Data"), node->name().c_str());
	bool opened = true;
	if (ImGui::Begin(title.c_str(), &opened)) {
		draw(sceneMgr, *node);
	}
	ImGui::End();
	if (!opened) {
		close(sceneMgr);
	}
}

} // namespace voxedit
