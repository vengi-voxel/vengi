/**
 * @file
 */

#include "AnimationTimeline.h"
#include "core/TraceScoped.h"
#include "memento/MementoHandler.h"
#include "scenegraph/SceneGraph.h"
#include "scenegraph/SceneGraphAnimation.h"
#include "scenegraph/SceneGraphNode.h"
#include "ui/IMGUIEx.h"
#include "ui/IconsLucide.h"
#include "ui/ScopedPanel.h"
#include "ui/dearimgui/imgui_internal.h"
#include "ui/dearimgui/imgui_neo_sequencer.h"
#include "voxedit-ui/SceneGraphUtil.h"
#include "voxedit-util/Config.h"
#include "voxedit-util/SceneManager.h"

namespace voxedit {

void AnimationTimeline::setFPS(double fps) {
	_fps = math::isfinite(fps) ? math::clamp(fps, 1.0, 240.0) : 22.0;
	_frameTimeSeconds = 0.0;
}

void AnimationTimeline::header(scenegraph::FrameIndex currentFrame, scenegraph::FrameIndex maxFrame) {
	if (ImGui::DisabledIconButton(ICON_LC_PLUS, _("Add"), _animationPlaying->boolVal())) {
		_sceneMgr->nodeGroupAddKeyFrame(currentFrame);
	}
	ImGui::TooltipTextUnformatted(_("Add a new keyframe to the current active node"));
	ImGui::SameLine();
	if (ImGui::DisabledIconButton(ICON_LC_SQUARE_PLUS, _("Add all"), _animationPlaying->boolVal())) {
		_sceneMgr->nodeAllAddKeyFrames(currentFrame);
	}
	ImGui::TooltipTextUnformatted(_("Add a new keyframe to all nodes"));
	ImGui::SameLine();
	if (ImGui::DisabledIconButton(ICON_LC_SQUARE_MINUS, _("Delete"), _animationPlaying->boolVal())) {
		_sceneMgr->nodeGroupRemoveKeyFrame(currentFrame);
	}
	ImGui::TooltipTextUnformatted(_("Delete the current keyframe of the active nodes"));
	ImGui::SameLine();
	if (ImGui::Button(ICON_LC_ARROW_RIGHT_LEFT)) {
		_frameAll = true;
	}
	ImGui::TooltipTextUnformatted(_("Frame all (Home)"));
	ImGui::SameLine();
	if (ImGui::Button(_("Center playhead"))) {
		const int32_t span = _endFrame - _startFrame;
		_startFrame = core_max(0, currentFrame - span / 2);
		_endFrame = _startFrame + span;
	}
	ImGui::SameLine();

	if (_animationPlaying->boolVal()) {
		if (ImGui::Button(ICON_LC_PAUSE)) {
			_animationPlaying->setVal(false);
		}
	} else {
		if (ImGui::DisabledButton(ICON_LC_PLAY, maxFrame <= 0)) {
			_animationPlaying->setVal(true);
			_frameTimeSeconds = 0.0;
			if (!_loop && currentFrame >= maxFrame) {
				_sceneMgr->setCurrentFrame(0);
			}
		}
		ImGui::TooltipText(_("Max frames for this animation: %i"), maxFrame);
	}

	ImGui::SameLine();
	ImGui::Checkbox(_("Loop"), &_loop);

	ImGui::SameLine();
	ImGui::SeparatorEx(ImGuiSeparatorFlags_Vertical);

	ImGui::SameLine();
	ImGui::Text("%i/%i", currentFrame, maxFrame);

	ImGui::SameLine();
	ImGui::SetNextItemWidth(ImGui::Size(5));
	if (ImGui::InputDouble(_("FPS"), &_fps, 0.0, 0.0, "%.0f")) {
		setFPS(_fps);
	}
}

void AnimationTimeline::timelineEntry(scenegraph::FrameIndex currentFrame, core::Buffer<Selection> &selectionBuffer,
									  core::Buffer<scenegraph::FrameIndex> &selectedFrames,
									  scenegraph::SceneGraphNode &node) {
	const char *icon = nodeIcon(node.type());
	const core::String &label =
		core::String::format("%s %s###node-%s", icon, node.name().c_str(), node.uuid().str().c_str());
	scenegraph::SceneGraph &sceneGraph = _sceneMgr->sceneGraph();
	const core::UUID activeNode = sceneGraph.activeNodeUUID();
	if (ImGui::BeginNeoTimelineEx(label.c_str(), nullptr, ImGuiNeoTimelineFlags_AllowFrameChanging)) {
		bool keyFrameChanged = false;
		if (ImGui::NeoIsDraggingSelection() && ImGui::NeoHasSelection()) {
			KeyframeDragState *original = nullptr;
			for (KeyframeDragState &state : _keyframeDragStates) {
				if (state.nodeUUID == node.uuid()) {
					original = &state;
					break;
				}
			}
			if (original == nullptr) {
				_keyframeDragStates.push_back({node.uuid(), *node.keyFrames()});
			} else if (original->keyframes.size() == node.keyFrames()->size()) {
				// Rebuild every preview from the initial layout, including unselected neighbors.
				// Keep the buffer allocation: the sequencer identifies selected keys by address.
				for (size_t i = 0; i < original->keyframes.size(); ++i) {
					keyFrameChanged |= (*node.keyFrames())[i].frameIdx != original->keyframes[i].frameIdx;
					(*node.keyFrames())[i] = original->keyframes[i];
				}
			}
		}
		scenegraph::SceneGraphKeyFrames &keyframes = *node.keyFrames();
		int32_t dragOffset = 0;
		int32_t minimumOffset = INT32_MIN;
		core::Buffer<size_t> movedKeys;
		for (size_t i = 0; i < keyframes.size(); ++i) {
			scenegraph::SceneGraphKeyFrame &kf = keyframes[i];
			const int32_t oldFrame = kf.frameIdx;
			ImGui::NeoUpdateKeyframe(&kf.frameIdx);
			if (oldFrame != kf.frameIdx) {
				dragOffset = kf.frameIdx - oldFrame;
				minimumOffset = core_max(minimumOffset, (int32_t)i - oldFrame);
				movedKeys.push_back(i);
				keyFrameChanged = true;
			}
		}
		if (dragOffset < minimumOffset) {
			// Leave enough nonnegative frames for all preceding keys.
			for (size_t index : movedKeys) {
				keyframes[index].frameIdx += minimumOffset - dragOffset;
			}
			dragOffset = minimumOffset;
		}
		// The restored array is in its original order. Keep that order, pushing
		// neighbors in the drag direction rather than letting selected keys cross them.
		if (dragOffset < 0) {
			for (size_t i = keyframes.size(); i > 1; --i) {
				keyframes[i - 2].frameIdx = core_min(keyframes[i - 2].frameIdx, keyframes[i - 1].frameIdx - 1);
			}
		} else if (dragOffset > 0) {
			for (size_t i = 1; i < keyframes.size(); ++i) {
				keyframes[i].frameIdx = core_max(keyframes[i].frameIdx, keyframes[i - 1].frameIdx + 1);
			}
		}
		for (scenegraph::SceneGraphKeyFrame &kf : keyframes) {
			ImGui::NeoKeyframe(&kf.frameIdx, false);
			if (ImGui::IsNeoKeyframeHovered()) {
				ImGui::BeginTooltip();
				const char *interpolation = scenegraph::InterpolationTypeStr[(int)kf.interpolation];
				ImGui::Text(_("Keyframe %i, Interpolation: %s"), kf.frameIdx, interpolation);
				ImGui::EndTooltip();
			}
		}
		if (keyFrameChanged) {
			// Scene graph evaluation expects sorted frames after the UI preview is drawn.
			keyframes.sort([](const scenegraph::SceneGraphKeyFrame &a, const scenegraph::SceneGraphKeyFrame &b) {
				return a.frameIdx > b.frameIdx;
			});
			sceneGraph.markKeyFramesDirty(node.id());
			_keyframeDragChangedNodes.insert(node.uuid());
		}
		if (activeNode != _lastActivedNodeUUID && node.uuid() == activeNode) {
			_lastActivedNodeUUID = activeNode;
		}
		if (ImGui::IsNeoTimelineSelected(ImGuiNeoTimelineIsSelectedFlags_NewlySelected)) {
			_sceneMgr->nodeActivate(node.uuid());
			_lastActivedNodeUUID = node.uuid();
		} else if (activeNode == node.uuid()) {
			ImGui::SetSelectedTimeline(label.c_str());
		}
		uint32_t selectionCount = ImGui::GetNeoKeyframeSelectionSize();
		if (selectionCount > 0) {
			selectedFrames.clear();
			selectedFrames.resize(selectionCount);
			ImGui::GetNeoKeyframeSelection(selectedFrames.data());
			for (uint32_t i = 0; i < selectionCount; ++i) {
				selectionBuffer.push_back(Selection{selectedFrames[i], node.uuid()});
			}
		}
		ImGui::EndNeoTimeLine();
	}
}

void AnimationTimeline::recordMovedKeyFrames() {
	if (!_keyframeDragStates.empty()) {
		// Sorting the committed frames changes address-based selection identities.
		_clearSelection = true;
	}
	_keyframeDragStates.clear();
	if (_keyframeDragChangedNodes.empty()) {
		return;
	}
	memento::ScopedMementoGroup mementoGroup(_sceneMgr->mementoHandler(), "move_keyframes");
	for (const auto &entry : _keyframeDragChangedNodes) {
		_sceneMgr->nodeKeyFramesChanged(entry->key);
	}
	_keyframeDragChangedNodes.clear();
}

bool AnimationTimeline::init() {
	const scenegraph::SceneGraph &sceneGraph = _sceneMgr->sceneGraph();
	_lastActivedNodeUUID = sceneGraph.activeNodeUUID();
	_animationPlaying = core::getVar(cfg::VoxEditAnimationPlaying);
	return true;
}

static void fillDisplayNodes_r(const scenegraph::SceneGraph &sceneGraph, const scenegraph::SceneGraphNode &node, core::DynamicArray<int> &displayNodes) {
	if (!node.isRootNode()) {
		displayNodes.push_back(node.id());
	}
	for (const core::UUID &childUUID : node.children()) {
		const scenegraph::SceneGraphNode *child = sceneGraph.findNodeByUUID(childUUID);
		if (child != nullptr) {
			fillDisplayNodes_r(sceneGraph, *child, displayNodes);
		}
	}
}

void AnimationTimeline::sequencer(scenegraph::FrameIndex &currentFrame, scenegraph::FrameIndex maxFrame) {
	ImGuiNeoSequencerFlags flags = ImGuiNeoSequencerFlags_AlwaysShowHeader;
	flags |= ImGuiNeoSequencerFlags_EnableSelection;
	flags |= ImGuiNeoSequencerFlags_HideZoom;
	flags |= ImGuiNeoSequencerFlags_Navigation;
	flags |= ImGuiNeoSequencerFlags_Selection_EnableDragging;
	flags |= ImGuiNeoSequencerFlags_Selection_EnableDeletion;

	if (ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) && !ImGui::GetIO().WantTextInput &&
		ImGui::IsKeyPressed(ImGuiKey_Home)) {
		_frameAll = true;
	}
	if (_frameAll) {
		_startFrame = 0;
		_endFrame = maxFrame > 0 ? maxFrame + core_min(INT32_MAX - maxFrame, core_max(2, maxFrame / 10)) : 100;
		_frameAll = false;
	}
	const scenegraph::FrameIndex frame = currentFrame;
	if (ImGui::BeginNeoSequencer("sequencer", &currentFrame, &_startFrame, &_endFrame, {0, 0}, flags, maxFrame)) {
		core::Buffer<Selection> selectionBuffer;
		_lastKeyframeSelectionSize = 0;
		if (_clearSelection) {
			ImGui::NeoClearSelection();
			_clearSelection = false;
		}
		core::Buffer<scenegraph::FrameIndex> selectedFrames;
		const scenegraph::SceneGraph &sceneGraph = _sceneMgr->sceneGraph();
		core::DynamicArray<int> displayNodes;
		fillDisplayNodes_r(sceneGraph, sceneGraph.root(), displayNodes);
		const core::UUID activeNode = sceneGraph.activeNodeUUID();
		ImGuiListClipper clipper;
		clipper.Begin((int)displayNodes.size());
		while (clipper.Step()) {
			for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++) {
				scenegraph::SceneGraphNode &node = sceneGraph.node(displayNodes[i]);
				timelineEntry(currentFrame, selectionBuffer, selectedFrames, node);
			}
		}
		if (activeNode != _lastActivedNodeUUID) {
			for (int i = 0; i < (int)displayNodes.size(); i++) {
				if (sceneGraph.node(displayNodes[i]).uuid() == activeNode) {
					const float savedY = ImGui::GetCurrentWindow()->DC.CursorPos.y;
					clipper.SeekCursorForItem(i);
					ImGui::SetScrollHereY();
					ImGui::GetCurrentWindow()->DC.CursorPos.y = savedY;
					_lastActivedNodeUUID = activeNode;
					break;
				}
			}
		}
		_lastKeyframeSelectionSize = (uint32_t)selectionBuffer.size();
		bool selectionRightClicked = ImGui::IsNeoKeyframeSelectionRightClicked();
		const bool draggingKeyframes = ImGui::NeoIsDraggingSelection();
		// check if current frame was changed by dragging the handle
		if (frame != currentFrame) {
			_sceneMgr->setCurrentFrame(currentFrame);
		}
		if (!draggingKeyframes) {
			recordMovedKeyFrames();
		}
		ImGui::EndNeoSequencer();

		if (selectionRightClicked) {
			_selectionBuffer = selectionBuffer;
			ImGui::OpenPopup("keyframe-context-menu");
		}
		ImGuiWindowFlags popupFlags = 0;
		popupFlags |= ImGuiWindowFlags_AlwaysAutoResize;
		popupFlags |= ImGuiWindowFlags_NoTitleBar;
		popupFlags |= ImGuiWindowFlags_NoSavedSettings;
		if (ImGui::BeginPopup("keyframe-context-menu", popupFlags)) {
			if (ImGui::IconSelectable(ICON_LC_SQUARE_PLUS, _("Add"))) {
				_sceneMgr->nodeGroupAddKeyFrame(currentFrame);
				_clearSelection = true;
				ImGui::CloseCurrentPopup();
			}
			if (!_selectionBuffer.empty()) {
#if 0
				if (ImGui::IconSelectable(ICON_LC_COPY, _("Copy"))) {
					// TODO: implement copy
				}
				if (ImGui::IconSelectable(ICON_LC_PASTE, _("Paste"))) {
					// TODO: implement paste
				}
#endif
				if (ImGui::IconSelectable(ICON_LC_COPY, _("Duplicate keyframe"))) {
					memento::ScopedMementoGroup mementoGroup(_sceneMgr->mementoHandler(), "duplicate_keyframes");
					for (const Selection &sel : _selectionBuffer) {
						_sceneMgr->nodeAddKeyFrame(sel.nodeUUID, sel.frameIdx + 1);
					}
					_clearSelection = true;
					ImGui::CloseCurrentPopup();
				}
				if (ImGui::IconSelectable(ICON_LC_TRASH, _("Delete keyframes"))) {
					memento::ScopedMementoGroup mementoGroup(_sceneMgr->mementoHandler(), "delete_keyframes");
					for (const Selection &sel : _selectionBuffer) {
						_sceneMgr->nodeRemoveKeyFrame(sel.nodeUUID, sel.frameIdx);
					}
					_clearSelection = true;
					ImGui::CloseCurrentPopup();
				}
				ImGui::TooltipText(_("Delete %i keyframes"), (int)_selectionBuffer.size());
			}
			ImGui::EndPopup();
		}
	}
}

bool AnimationTimeline::update(const char *id, double deltaFrameSeconds) {
	core_trace_scoped(AnimationTimeline);
	static ui::ScopedPanel panel(cfg::VoxEditShowAnimationTimeline);
	if (!panel.isOpen()) {
		_sceneMgr->updateParticlePreview(_fps);
		_sceneMgr->updateAnimationEvents(_fps, false);
		return false;
	}
	scenegraph::FrameIndex currentFrame = _sceneMgr->currentFrame();
	const scenegraph::SceneGraph &sceneGraph = _sceneMgr->sceneGraph();
	const scenegraph::FrameIndex maxFrame = core_max(sceneGraph.maxFrames(), _sceneMgr->particlePreviewEndFrame(_fps));
	const bool wasPlaying = _animationPlaying->boolVal();

	if (_animationPlaying->boolVal()) {
		_frameTimeSeconds += deltaFrameSeconds;
		if (maxFrame <= 0) {
			_animationPlaying->setVal(false);
		} else {
			const double targetFrameDuration = 1.0 / _fps;
			if (_frameTimeSeconds > targetFrameDuration) {
				if (currentFrame >= maxFrame) {
					if (_loop) {
						currentFrame = 0;
					} else {
						currentFrame = maxFrame;
						_animationPlaying->setVal(false);
					}
				} else {
					++currentFrame;
				}
				_sceneMgr->setCurrentFrame(currentFrame);
				if (_animationPlaying->boolVal()) {
					_frameTimeSeconds -= targetFrameDuration;
				} else {
					_frameTimeSeconds = 0.0;
				}
			}
		}
	}
	const core::String &title = makeTitle(ICON_LC_TABLE, _("Animation"), id);
	if (ui::ScopedPanel::Scope scope = panel.begin(title.c_str())) {
		header(currentFrame, maxFrame);
		sequencer(currentFrame, maxFrame);
	}
	_sceneMgr->updateParticlePreview(_fps);
	_sceneMgr->updateAnimationEvents(_fps, wasPlaying || _animationPlaying->boolVal());
	return true;
}

} // namespace voxedit
