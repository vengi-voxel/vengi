/**
 * @file
 */

#include "PalettePanel.h"
#include "core/TraceScoped.h"
#include "voxedit-util/modifier/Modifier.h"
#include "color/Color.h"
#include "color/ColorUtil.h"
#include "core/StringUtil.h"
#include "core/ArrayLength.h"
#include "io/FormatDescription.h"
#include "memento/MementoHandler.h"
#include "palette/Palette.h"
#include "palette/PaletteFormatDescription.h"
#include "palette/PaletteView.h"
#include "math/Random.h"
#include "scenegraph/SceneGraph.h"
#include "scenegraph/SceneGraphNode.h"
#include "ui/IMGUIApp.h"
#include "ui/IMGUIEx.h"
#include "ui/IconsLucide.h"
#include "ui/ScopedPanel.h"
#include "ui/dearimgui/imgui_internal.h"
#include "voxedit-ui/WindowTitles.h"
#include "voxedit-util/Config.h"
#include "voxedit-util/SceneManager.h"
#include "voxel/Voxel.h"
#include "voxelui/DragAndDropPayload.h"
#include "math/Vec4f.h"

namespace voxedit {

PalettePanel::PalettePanel(ui::IMGUIApp *app, const SceneManagerPtr &sceneMgr, palette::PaletteCache &paletteCache)
	: Super(app, "palette"), _redColor(ImGui::GetColorU32(color::Red())),
	  _yellowColor(ImGui::GetColorU32(color::Yellow())),
	  _darkRedColor(ImGui::GetColorU32(color::DarkRed())), _paletteCache(paletteCache),
	  _sceneMgr(sceneMgr), _filamentDialog(app, sceneMgr) {
	_currentSelectedPalette = palette::Palette::getDefaultPaletteName();
}

void PalettePanel::reloadAvailablePalettes() {
	_paletteCache.clear();
	_paletteCache.detectPalettes(true);
}

// only re-order the palette entries without changing the colors for the voxels
static bool dragAndDropSortColors() {
	return ImGui::IsKeyDown(ImGuiKey_LeftCtrl) || ImGui::IsKeyDown(ImGuiKey_RightCtrl);
}

core::Buffer<uint8_t> PalettePanel::selectedIndicesBuffer() const {
	core::Buffer<uint8_t> indices;
	indices.reserve(_selectedIndices.size());
	for (const auto &e : _selectedIndices) {
		indices.push_back(e->key);
	}
	return indices;
}

void PalettePanel::syncPaletteColorSelection() {
	_sceneMgr->setPaletteColorSelection(selectedIndicesBuffer());
}

void PalettePanel::pasteColor(uint8_t paletteColorIdx, scenegraph::SceneGraphNode &node, bool selection) {
	if (!_hasCopiedColor || _sceneMgr->isLocked()) {
		return;
	}
	memento::ScopedMementoGroup group(_sceneMgr->mementoHandler(), "pastecolor");
	bool changed = false;
	auto paste = [&](uint8_t index) {
		if (node.palette().color(index) != _copiedColor) {
			changed |= _sceneMgr->nodeSetColor(node.uuid(), index, _copiedColor);
		}
	};
	if (selection && _selectedIndices.has(paletteColorIdx)) {
		for (const auto &entry : _selectedIndices) {
			paste(entry->key);
		}
	} else {
		paste(paletteColorIdx);
	}
	if (changed) {
		_sceneMgr->markDirty();
	}
}

void PalettePanel::pasteMaterial(uint8_t paletteColorIdx, scenegraph::SceneGraphNode &node) {
	if (!_hasCopiedMaterial || _sceneMgr->isLocked()) {
		return;
	}
	palette::Palette &palette = node.palette();
	bool changed = false;
	auto paste = [&](uint8_t index) {
		if (palette.material(index) != _copiedMaterial) {
			palette.setMaterial(index, _copiedMaterial);
			changed = true;
		}
	};
	if (_selectedIndices.has(paletteColorIdx)) {
		for (const auto &entry : _selectedIndices) {
			paste(entry->key);
		}
	} else {
		paste(paletteColorIdx);
	}
	if (changed) {
		palette.markSave();
		_sceneMgr->mementoHandler().markPaletteChange(_sceneMgr->sceneGraph(), node);
		_sceneMgr->markDirty();
	}
}

void PalettePanel::handleContextMenu(uint8_t paletteColorIdx, scenegraph::SceneGraphNode &node,
									 command::CommandExecutionListener &listener, palette::Palette &palette) {
	const char buf[2] = {(char)paletteColorIdx, '\0'};
	if (ImGui::BeginPopupContextItem(buf)) {
		const bool existingColor = paletteColorIdx < palette.colorCount();
		const color::RGBA color = palette.color(paletteColorIdx);
		const bool usableColor = existingColor && color.a > 0;
		const bool singleSelection = _selectedIndices.size() == 1;
		const bool isCurrentInSelection = _selectedIndices.has(paletteColorIdx);
		if (existingColor) {
			if (showColorPicker(paletteColorIdx, node, listener)) {
				_colorPickerChange = true;
			} else if (_colorPickerChange) {
				_colorPickerChange = false;
				_sceneMgr->mementoHandler().markPaletteChange(_sceneMgr->sceneGraph(), node);
			}
			core::String name = palette.colorName(paletteColorIdx);
			if (ImGui::InputText(_("Name"), &name)) {
				palette.setColorName(paletteColorIdx, name);
				_sceneMgr->mementoHandler().markPaletteChange(_sceneMgr->sceneGraph(), node);
			}
		}
		if (usableColor) {
			int typeIdx = (int)palette.material(paletteColorIdx).type;
			if (typeIdx < 0 || typeIdx >= lengthof(palette::MaterialTypeNames)) {
				typeIdx = 0;
			}
			if (ImGui::BeginCombo(_("Type"), _(palette::MaterialTypeNames[typeIdx]))) {
				for (int t = 0; t < lengthof(palette::MaterialTypeNames); ++t) {
					if (ImGui::Selectable(_(palette::MaterialTypeNames[t]), t == typeIdx)) {
						memento::ScopedMementoGroup group(_sceneMgr->mementoHandler(), "changematerialtype");
						const palette::MaterialType type = (palette::MaterialType)t;
						if (isCurrentInSelection) {
							for (const auto &e : _selectedIndices) {
								_sceneMgr->nodeSetMaterialType(node.uuid(), e->key, type);
							}
						} else {
							_sceneMgr->nodeSetMaterialType(node.uuid(), paletteColorIdx, type);
						}
					}
				}
				ImGui::EndCombo();
			}
			for (int i = 0; i < (int)palette::MaterialProperty::MaterialMax; ++i) {
				if (i == palette::MaterialProperty::MaterialNone) {
					continue;
				}
				const palette::MaterialProperty prop = (palette::MaterialProperty)i;
				float value = palette.material(paletteColorIdx).value(prop);
				if (ImGui::SliderFloat(palette::MaterialPropertyName(prop), &value,
									palette::MaterialPropertyMinMax(prop).minVal,
									palette::MaterialPropertyMinMax(prop).maxVal)) {
					memento::ScopedMementoGroup group(_sceneMgr->mementoHandler(), "changematerial");
					if (isCurrentInSelection) {
						for (const auto &e : _selectedIndices) {
							_sceneMgr->nodeSetMaterial(node.uuid(), e->key, prop, value);
						}
					} else {
						_sceneMgr->nodeSetMaterial(node.uuid(), paletteColorIdx, prop, value);
					}
				}
			}
		}

		ImGui::SeparatorText(_("Color"));
		if (ImGui::IconMenuItem(ICON_LC_COPY, _("Copy color"), nullptr, false, existingColor)) {
			_copiedColor = palette.color(paletteColorIdx);
			_hasCopiedColor = true;
		}
		if (ImGui::IconMenuItem(ICON_LC_CLIPBOARD_PASTE, _("Paste color"), nullptr, false, _hasCopiedColor)) {
			pasteColor(paletteColorIdx, node, true);
		}
		if (usableColor) {
			if (color.a != 255) {
				if (ImGui::IconMenuItem(ICON_LC_ERASER, _("Remove alpha"))) {
					memento::ScopedMementoGroup group(_sceneMgr->mementoHandler(), "removealpha");
					if (isCurrentInSelection) {
						for (const auto &e : _selectedIndices) {
							_sceneMgr->nodeRemoveAlpha(node.uuid(), e->first);
						}
					} else {
						_sceneMgr->nodeRemoveAlpha(node.uuid(), paletteColorIdx);
					}
				}
			}
		}

		ImGui::SeparatorText(_("Material"));
		if (ImGui::IconMenuItem(ICON_LC_COPY, _("Copy material"), nullptr, false, existingColor)) {
			_copiedMaterial = palette.material(paletteColorIdx);
			_hasCopiedMaterial = true;
		}
		if (ImGui::IconMenuItem(ICON_LC_CLIPBOARD_PASTE, _("Paste material"), nullptr, false,
								_hasCopiedMaterial && existingColor)) {
			pasteMaterial(paletteColorIdx, node);
		}
		if (usableColor) {
			if (ImGui::IconMenuItem(ICON_LC_OCTAGON_MINUS, _("Reset material"))) {
				memento::ScopedMementoGroup group(_sceneMgr->mementoHandler(), "resetmaterial");
				if (isCurrentInSelection) {
					for (const auto &e : _selectedIndices) {
						_sceneMgr->nodeResetMaterial(node.uuid(), e->key);
					}
				} else {
					_sceneMgr->nodeResetMaterial(node.uuid(), paletteColorIdx);
				}
			}
		}

		if (usableColor) {
			ImGui::SeparatorText(_("Palette entries"));
			if (isCurrentInSelection) {
				core::String modelFromColorCmd = "colortomodel ";
				bool first = true;
				for (const auto &e : _selectedIndices) {
					if (!first) {
						modelFromColorCmd.append(",");
					}
					modelFromColorCmd.append(core::String::format("%i", (int)e->key));
					first = false;
				}
				ImGui::CommandIconMenuItem(ICON_LC_UNGROUP, _("Model from selected colors"),
										modelFromColorCmd.c_str(), true, &listener);
			} else {
				const core::String &modelFromColorCmd = core::String::format("colortomodel %i", paletteColorIdx);
				ImGui::CommandIconMenuItem(ICON_LC_UNGROUP, _("Model from color"), modelFromColorCmd.c_str(), true,
										&listener);
			}
			if (singleSelection) {
				if (palette.hasFreeSlot()) {
					if (ImGui::IconMenuItem(ICON_LC_COPY_PLUS, _("Duplicate color"))) {
						_sceneMgr->nodeDuplicateColor(node.uuid(), paletteColorIdx);
					}
				}
				if (ImGui::IconMenuItem(ICON_LC_COPY_MINUS, _("Remove color"))) {
					_sceneMgr->nodeRemoveColor(node.uuid(), paletteColorIdx);
					_selectedIndices.remove(paletteColorIdx);
					_selectedIndicesLast = -1;
					syncPaletteColorSelection();
				}
			} else {
				const core::Buffer<uint8_t> selected = selectedIndicesBuffer();
				if (ImGui::IconMenuItem(ICON_LC_COPY_MINUS, _("Reduce to clicked color"))) {
					core::Buffer<uint8_t> srcIndiced;
					srcIndiced.reserve(selected.size());
					for (uint8_t idx : selected) {
						if (idx == paletteColorIdx) {
							continue;
						}
						srcIndiced.push_back(idx);
					}
					_sceneMgr->nodeReduceColors(node.uuid(), srcIndiced, paletteColorIdx);
					_selectedIndices.clear();
					_selectedIndices.insert(paletteColorIdx);
					_selectedIndicesLast = -1;
					syncPaletteColorSelection();
				}
				ImGui::TooltipTextUnformatted(_("Merge every other selected color into the clicked slot and remaps those voxels"));
			}
		}

		ImGui::EndPopup();
	}
}

void PalettePanel::handleDragAndDrop(uint8_t paletteColorIdx, scenegraph::SceneGraphNode &node,
									 palette::Palette &palette) {
	if (ImGui::BeginDragDropTarget()) {
		if (const ImGuiPayload *payload = ImGui::AcceptDragDropPayload(voxelui::dragdrop::PaletteIndexPayload)) {
			const uint8_t dragPalIdx = *(const uint8_t *)payload->Data;
			palette::PaletteView &palView = palette.view();
			if (dragAndDropSortColors()) {
				palView.exchangeUIIndices(paletteColorIdx, dragPalIdx);
			} else {
				palette.exchange(paletteColorIdx, palView.uiIndex(dragPalIdx));
			}
			_sceneMgr->mementoHandler().markPaletteChange(_sceneMgr->sceneGraph(), node);
		}
		if (const ImGuiPayload *payload = ImGui::AcceptDragDropPayload(voxelui::dragdrop::RGBAPayload)) {
			const math::Vec4f color = *(const math::Vec4f *)payload->Data;
			_sceneMgr->nodeSetColor(node.uuid(), paletteColorIdx, color::getRGBA(color));
		}

		if (const image::ImagePtr image = voxelui::dragdrop::acceptImagePayload()) {
			_importPalette = image->name();
		}
		ImGui::EndDragDropTarget();
	}
}

void PalettePanel::addColor(ImVec2 &cursorPos, float startingPosX, float contentRegionRightEdge,
							uint8_t paletteColorIdx, uint8_t palettePanelIdx, float colorButtonSize,
							scenegraph::SceneGraphNode &node, palette::Palette &palette, uint8_t sceneColorIdx,
							uint8_t selectedColorIdx, command::CommandExecutionListener &listener) {
	core_trace_scoped(AddColor);
	const int maxPaletteEntries = palette.colorCount();
	const float borderWidth = 1.0f;
	ImDrawList *drawList = ImGui::GetWindowDrawList();

	const ImVec2 v1(cursorPos.x + borderWidth, cursorPos.y + borderWidth);
	const ImVec2 v2(cursorPos.x + colorButtonSize, cursorPos.y + colorButtonSize);

	const bool existingColor = paletteColorIdx < maxPaletteEntries;
	const color::RGBA color = existingColor ? palette.color(paletteColorIdx) : color::RGBA(0, 0, 0, 0);

	if (existingColor) {
		if (color.a != 255) {
			color::RGBA own = color;
			own.a = 127;
			color::RGBA other = color;
			other.a = 255;
			drawList->AddRectFilledMultiColor(v1, v2, own, own, own, other);
		} else {
			drawList->AddRectFilled(v1, v2, color);
		}
	} else {
		drawList->AddRect(v1, v2, color::RGBA(0, 0, 0, 255));
	}

	const bool usableColor = existingColor && color.a > 0;
	const bool editable = node.isModelNode();
	const ImRect bb(cursorPos, ImVec2(cursorPos.x + colorButtonSize, cursorPos.y + colorButtonSize));

	bool hovered = false;
	bool held = false;
	const bool isMouseHovering = bb.Contains(ImGui::GetMousePos());
	const ImGuiID activeId = ImGui::GetActiveID();
	const bool popupOpen = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId);
	if (isMouseHovering || activeId != 0 || popupOpen) {
		const ImGuiID id = ImGui::GetID((int)paletteColorIdx);
		const char popupId[2] = {(char)paletteColorIdx, '\0'};
		const bool isPopupOpen = popupOpen && ImGui::IsPopupOpen(popupId);
		if ((isMouseHovering || id == activeId || isPopupOpen) && ImGui::ItemAdd(bb, id)) {
			if (usableColor && ImGui::ButtonBehavior(bb, id, &hovered, &held) && editable) {
				if (ImGui::IsKeyDown(ImGuiKey_LeftCtrl) || ImGui::IsKeyDown(ImGuiKey_RightCtrl)) {
					if (!_selectedIndices.remove(paletteColorIdx)) {
						_selectedIndices.insert(paletteColorIdx);
					}
					_selectedIndicesLast = palettePanelIdx;
					syncPaletteColorSelection();
				} else if (ImGui::IsKeyDown(ImGuiMod_Shift) && _selectedIndicesLast != -1) {
					const int start = core_min(_selectedIndicesLast, palettePanelIdx);
					const int end = core_max(_selectedIndicesLast, palettePanelIdx);
					for (int i = start; i <= end; ++i) {
						if (palette.color(i).a > 0) {
							_selectedIndices.insert(palette.view().uiIndex(i));
						}
					}
					syncPaletteColorSelection();
				} else {
					_selectedIndicesLast = palettePanelIdx;
					_selectedIndices.clear();
					_selectedIndices.insert(paletteColorIdx);
					_sceneMgr->modifier().setCursorVoxel(voxel::createVoxel(palette, paletteColorIdx));
					syncPaletteColorSelection();
				}
			}

			if (usableColor) {
				if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceAllowNullID)) {
					const float size = ImGui::Height(1);
					const ImVec2 rectMins = ImGui::GetCursorScreenPos();
					const ImVec2 rectMaxs(rectMins.x + size, rectMins.y + size);
					ImGui::GetWindowDrawList()->AddRectFilled(rectMins, rectMaxs, ImGui::GetColorU32(color));
					ImGui::SetCursorPosX(ImGui::GetCursorPosX() + size + 5);
					if (editable) {
						if (dragAndDropSortColors()) {
							ImGui::TextUnformatted(_("Release CTRL to change the voxel color"));
						} else {
							ImGui::TextUnformatted(_("Press CTRL to re-order"));
						}
						ImGui::SetDragDropPayload(voxelui::dragdrop::PaletteIndexPayload, &paletteColorIdx,
												  sizeof(paletteColorIdx), ImGuiCond_Always);
					} else {
						ImGui::TextUnformatted(_("Drag to set a particle color."));
						const ImVec4 rgba = color::fromRGBA(color);
						ImGui::SetDragDropPayload(voxelui::dragdrop::RGBAPayload, &rgba, sizeof(rgba), ImGuiCond_Once);
					}

					ImGui::EndDragDropSource();
				}
			} else if (hovered) {
				ImGui::TooltipTextUnformatted(_("Empty color slot"));
			}

			if (editable) {
				handleDragAndDrop(paletteColorIdx, node, palette);
				handleContextMenu(paletteColorIdx, node, listener, palette);
			}
		}
	}

	if (!_colorHovered && hovered) {
		_colorHovered = true;
		drawList->AddRect(v1, v2, _redColor, 0.0f, 2.0f);

		if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_C)) {
			_copiedColor = palette.color(paletteColorIdx);
			_hasCopiedColor = true;
		} else if (editable && ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_V)) {
			pasteColor(paletteColorIdx, node, false);
		}
	} else if (editable && existingColor && paletteColorIdx == sceneColorIdx) {
		if (color.a > 0) {
			drawList->AddRect(v1, v2, _yellowColor, 0.0f, 2.0f);
		}
	} else if (editable && existingColor && paletteColorIdx == selectedColorIdx) {
		drawList->AddRect(v1, v2, _darkRedColor, 0.0f, 4.0f);
	} else if (editable && existingColor && _selectedIndices.has(paletteColorIdx)) {
		drawList->AddRect(v1, v2, _darkRedColor, 0.0f, 2.0f);
	}

	if (existingColor && !palette.colorName(paletteColorIdx).empty()) {
		const int size = colorButtonSize / 3;
		const ImVec2 t1(v2.x - borderWidth, v1.y + borderWidth);
		const ImVec2 t2(t1.x - size, t1.y);
		const ImVec2 t3(t1.x, t1.y + size);
		const ImU32 col = ImGui::GetColorU32(ImGuiCol_Text);
		drawList->AddTriangleFilled(t1, t2, t3, col);
	}

	cursorPos.x += colorButtonSize;
	if (cursorPos.x > contentRegionRightEdge - colorButtonSize) {
		cursorPos.x = startingPosX;
		cursorPos.y += colorButtonSize;
	}
}

uint8_t PalettePanel::currentPaletteColorIndex() const {
	return _sceneMgr->modifier().cursorVoxel().getColor();
}

uint8_t PalettePanel::currentSceneColor() const {
	return _sceneMgr->hitCursorVoxel().getColor();
}

void PalettePanel::createPopups(scenegraph::SceneGraphNode &node) {
	core_trace_scoped(CreatePopups);
	if (_popupSwitchPalette) {
		ImGui::OpenPopup(POPUP_TITLE_LOAD_PALETTE);
		_popupSwitchPalette = false;
	}

	const core::String &title = makeTitle(_("Select Palette"), POPUP_TITLE_LOAD_PALETTE);
	if (ImGui::BeginPopupModal(title.c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
		ImGui::TextUnformatted(_("Select the palette"));
		ImGui::Separator();
		if (ImGui::BeginCombo("##type", _currentSelectedPalette.c_str(), 0)) {
			for (const core::String &palette : _paletteCache.availablePalettes()) {
				if (ImGui::Selectable(palette.c_str(), palette == _currentSelectedPalette)) {
					_currentSelectedPalette = palette;
				}
			}
			ImGui::EndCombo();
		}
		ImGui::TooltipTextUnformatted(_("To add your own palettes here, put a palette-name.png into one of\n"
										"the search directories or load it into any node to appear here."));

		ImGui::Checkbox(_("Color match"), &_searchFittingColors);
		ImGui::TooltipTextUnformatted(_("Adopt the current voxels to the best fitting colors of\nthe new palette."));

		if (ImGui::OkButton()) {
			_sceneMgr->loadPalette(_currentSelectedPalette, _searchFittingColors, false);
			ImGui::CloseCurrentPopup();
		}
		ImGui::SameLine();
		if (ImGui::CancelButton()) {
			ImGui::CloseCurrentPopup();
		}
		ImGui::SetItemDefaultFocus();
		ImGui::EndPopup();
	}

	_filamentDialog.update(node);
}

void PalettePanel::onNewPaletteImport(const core::String& paletteName, bool setActive, bool searchBestColors) {
	if (!setActive) {
		reloadAvailablePalettes();
		_popupSwitchPalette = true;
		_currentSelectedPalette = paletteName;
	}
}

void PalettePanel::paletteSelectionMenu(scenegraph::SceneGraphNode &node) {
	const bool multiSelection = _selectedIndices.size() > 1;
	if (!ImGui::BeginIconMenu(ICON_LC_SQUARE_DASHED_MOUSE_POINTER, _("Selection"))) {
		return;
	}
	if (!multiSelection) {
		ImGui::TextUnformatted(_("Select two or more colors (Ctrl/Shift+click)"));
		ImGui::EndMenu();
		return;
	}

	const core::Buffer<uint8_t> selected = selectedIndicesBuffer();
	if (ImGui::IconMenuItem(ICON_LC_SHUFFLE, _("Randomize colors"))) {
		memento::ScopedMementoGroup group(_sceneMgr->mementoHandler(), "randomizecolors");
		math::Random random;
		for (uint8_t idx : selected) {
			const math::Vec4f randomColor(random.randomf(), random.randomf(), random.randomf(), 1.0f);
			_sceneMgr->nodeSetColor(node.uuid(), idx, color::getRGBA(randomColor));
		}
	}
	if (ImGui::IconMenuItem(ICON_LC_BLEND, _("Gradient"))) {
		_sceneMgr->nodeGradientColors(node.uuid(), selected);
	}
	ImGui::TooltipTextUnformatted(_("Interpolate colors between the first and last selected slots in palette order"));
	if (ImGui::BeginIconMenu(ICON_LC_SUN, _("Adjust"))) {
		if (ImGui::IconMenuItem(ICON_LC_SUN, _("Brighter"))) {
			_sceneMgr->nodeAdjustColors(node.uuid(), selected, 0.2f, 0.0f, 0, 0);
		}
		if (ImGui::IconMenuItem(ICON_LC_MOON, _("Darker"))) {
			_sceneMgr->nodeAdjustColors(node.uuid(), selected, 0.0f, 0.2f, 0, 0);
		}
		if (ImGui::IconMenuItem(ICON_LC_FLAME, _("Warmer"))) {
			_sceneMgr->nodeAdjustColors(node.uuid(), selected, 0.0f, 0.0f, 10, 0);
		}
		if (ImGui::IconMenuItem(ICON_LC_SNOWFLAKE, _("Colder"))) {
			_sceneMgr->nodeAdjustColors(node.uuid(), selected, 0.0f, 0.0f, 0, 10);
		}
		ImGui::EndMenu();
	}
	if (ImGui::BeginIconMenu(ICON_LC_MINIMIZE_2, _("Quantize"))) {
		const int maxTarget = (int)selected.size() - 1;
		if (_quantizeTargetCount > maxTarget) {
			_quantizeTargetCount = maxTarget;
		}
		ImGui::SliderInt(_("Target colors"), &_quantizeTargetCount, 1, maxTarget);
		if (ImGui::IconMenuItem(ICON_LC_CHECK, _("Apply"))) {
			_sceneMgr->nodeQuantizeColors(node.uuid(), selected, _quantizeTargetCount);
			_selectedIndices.clear();
			_selectedIndicesLast = -1;
			syncPaletteColorSelection();
		}
		ImGui::TooltipTextUnformatted(_("Merge similar selected colors, remap voxels, then clear the selection"));
		ImGui::EndMenu();
	}
	ImGui::EndMenu();
}

void PalettePanel::paletteMenuBar(scenegraph::SceneGraphNode &node, command::CommandExecutionListener &listener) {
	palette::Palette &palette = node.palette();
	if (ImGui::BeginMenuBar()) {
		if (ImGui::BeginIconMenu(ICON_LC_PALETTE, _("File"))) {
			ImGui::CommandIconMenuItem(ICON_LC_PALETTE, _("Import"), "importpalette", true, &listener);
			if (ImGui::IconMenuItem(ICON_LC_PAINTBRUSH, _("Switch"))) {
				reloadAvailablePalettes();
				_popupSwitchPalette = true;
			}
			if (ImGui::IconMenuItem(ICON_LC_SAVE, _("Export"))) {
				_app->saveDialog(
					[&](const core::String &file, const io::FormatDescription *desc) { palette.save(file.c_str()); },
					{}, palette::palettes(), "palette.png");
			}
			ImGui::TooltipTextUnformatted(_("Export the palette"));
			if (ImGui::BeginIconMenu(ICON_LC_DOWNLOAD, _("Lospec"))) {
				const char *command = "loadpalette";
				const core::String &keybinding = _app->getKeyBindingsString(command);
				ImGui::InputText(_("ID"), &_lospecID);
				if (ImGui::IconMenuItem(ICON_LC_CHECK, _("Ok"), keybinding.c_str(), false, true)) {
					core::String cmd = command;
					cmd.append(" lospec:");
					cmd.append(_lospecID);
					command::executeCommands(cmd, &listener);
				}
				ImGui::TooltipCommand(command);
				ImGui::EndMenu();
			}
			if (ImGui::IconMenuItem(ICON_LC_SPOOL, _("Filament DB..."))) {
				_filamentDialog.open();
			}
			ImGui::TooltipTextUnformatted(_("Create a palette from openfilamentdatabase.org filament colors"));
			ImGui::EndMenu();
		}
		if (ImGui::BeginIconMenu(ICON_LC_ARROW_DOWN_NARROW_WIDE, _("Sort"))) {
			ImGui::CommandIconMenuItem(ICON_LC_ARCHIVE_RESTORE, _("Original"), "palette_sort original", true, &listener);
			ImGui::CommandIconMenuItem(ICON_LC_ARROW_DOWN_0_1, _("Hue"), "palette_sort hue", true, &listener);
			ImGui::CommandIconMenuItem(ICON_LC_ARROW_DOWN_0_1, _("Saturation"), "palette_sort saturation", true, &listener);
			ImGui::CommandIconMenuItem(ICON_LC_SUN, _("Brightness"), "palette_sort brightness", true, &listener);
			ImGui::CommandIconMenuItem(ICON_LC_ARROW_DOWN_0_1, _("CIELab"), "palette_sort cielab", true, &listener);
			ImGui::EndMenu();
		}
		paletteSelectionMenu(node);
		if (ImGui::BeginMenu(_("Tools"))) {
			ImGui::CommandIconMenuItem(ICON_LC_TRASH, _("Remove unused color"), "palette_removeunused", true, &listener);
			ImGui::CommandIconMenuItem(ICON_LC_TRASH_2, _("Remove and re-create palette"), "palette_removeunused true", true, &listener);
			ImGui::CommandIconMenuItem(ICON_LC_PICKAXE, _("Model from color"), "colortomodel", true, &listener);
			ImGui::CommandIconMenuItem(ICON_LC_RULER_DIMENSION_LINE, _("Contrast stretching"), "palette_contraststretching", true, &listener);
			ImGui::CommandIconMenuItem(ICON_LC_SCALE, _("White balancing"), "palette_whitebalancing", true, &listener);
			ImGui::CommandIconMenuItem(ICON_LC_REPLACE_ALL, _("Apply to all nodes"), "palette_applyall", true, &listener);
			if (ImGui::BeginIconMenu(ICON_LC_LIGHTBULB, _("Intensity"))) {
				ImGui::SliderFloat("##intensity", &_intensityChange, -1.0f, 1.0f);
				const core::String &paletteChangeCmd = core::String::format("palette_changeintensity %f", _intensityChange);
				if (ImGui::CommandMenuItem(_("Apply"), paletteChangeCmd.c_str(), true, &listener)) {
					_intensityChange = 0.0f;
				}
				ImGui::EndMenu();
			}
			if (ImGui::BeginMenu(_("Modify"))) {
				ImGui::CommandMenuItem(_("Warmer"), "palette_warmer", true, &listener);
				ImGui::CommandMenuItem(_("Colder"), "palette_colder", true, &listener);
				ImGui::CommandMenuItem(_("Brighter"), "palette_brighter", true, &listener);
				ImGui::CommandMenuItem(_("Darker"), "palette_darker", true, &listener);
				ImGui::EndMenu();
			}

			ImGui::EndMenu();
		}
		if (ImGui::BeginIconMenu(ICON_LC_MENU, _("Options"))) {
			ImGui::SliderVarFloat(cfg::VoxEditPaletteColorSize);
			ImGui::CheckboxVar(cfg::VoxEditShowColorPicker);
			ImGui::CheckboxVar(cfg::VoxEditColorWheel);
			ImGui::EndMenu();
		}
		ImGui::EndMenuBar();
	}
}

void PalettePanel::closestColor(scenegraph::SceneGraphNode &node, command::CommandExecutionListener &listener) {
	core_trace_scoped(ClosestColor);
	palette::Palette &palette = node.palette();
	if (ImGui::ColorEdit4(_("Color closest match"), math::value_ptr(_closestColor),
						  ImGuiColorEditFlags_Uint8 | ImGuiColorEditFlags_NoInputs)) {
		const color::RGBA rgba = color::getRGBA(_closestColor);
		_closestMatchPaletteColorIdx = palette.getClosestMatch(rgba);
	}
	ImGui::TooltipTextUnformatted(_("Select a color to find the closest match in the current loaded palette"));
	ImGui::SameLine();
	char buf[256];
	core::String::formatBuf(buf, sizeof(buf), "%i##closestmatchpalpanel", _closestMatchPaletteColorIdx);
	if (ImGui::Selectable(buf) && _closestMatchPaletteColorIdx != -1) {
		_sceneMgr->modifier().setCursorVoxel(voxel::createVoxel(palette, _closestMatchPaletteColorIdx));
	}
}

void PalettePanel::update(const char *id, command::CommandExecutionListener &listener) {
	core_trace_scoped(PalettePanel);
	_hasFocus = false;
	static ui::ScopedPanel panel(cfg::VoxEditShowPalette);
	if (!panel.isOpen()) {
		return;
	}
	const scenegraph::SceneGraph &sceneGraph = _sceneMgr->sceneGraph();
	const int nodeId = sceneGraph.activeNode();
	scenegraph::SceneGraphNode &node = sceneGraph.node(nodeId);
	const bool editable = node.isModelNode();
	const bool particle = node.isParticleEmitterNode();
	const ImVec2 available = ImGui::GetContentRegionAvail();
	const float contentRegionHeight = available.y + ImGui::GetCursorPosY();
	const float frameHeight = ImGui::GetFrameHeight();
	const float colorButtonSize = frameHeight * core::getVar(cfg::VoxEditPaletteColorSize)->floatVal();
	const ImVec2 windowSize(10.0f * frameHeight, contentRegionHeight);
	ImGui::SetNextWindowSize(windowSize, ImGuiCond_FirstUseEver);
	const int sceneHoveredPaletteColorIdx = currentSceneColor();
	const int selectedPaletteColorIdx = currentPaletteColorIndex();
	_importPalette.clear();
	{
		ui::ScopedPanel::Scope scope =
			panel.begin(makeTitle(ICON_LC_PALETTE, _("Palette"), id).c_str(), editable ? ImGuiWindowFlags_MenuBar : 0);
		if (scope) {
			_hasFocus = !particle && ImGui::IsWindowHovered();
			_colorHovered = false;

			if (editable || particle) {
				if (editable) {
					paletteMenuBar(node, listener);
				}
				const ImVec2 &pos = ImGui::GetCursorScreenPos();
				const scenegraph::SceneGraphNode *paletteNode = &node;
				while (paletteNode && !paletteNode->isAnyModelNode()) {
					paletteNode = sceneGraph.parentNode(*paletteNode);
				}
				if (paletteNode && paletteNode->isReferenceNode()) {
					const scenegraph::SceneGraphNode *refNode =
						sceneGraph.findNodeByUUID(paletteNode->referenceUUID());
					paletteNode = (refNode && refNode->isModelNode()) ? refNode : nullptr;
				}
				palette::Palette &palette = paletteNode ? paletteNode->palette() : sceneGraph.firstPalette();
				const uint8_t sceneColorIdx = (uint8_t)sceneHoveredPaletteColorIdx;
				const uint8_t selectedColorIdx = (uint8_t)selectedPaletteColorIdx;

				ImDrawList *drawList = ImGui::GetWindowDrawList();
				const ImDrawFlags backupFlags = drawList->Flags;
				drawList->Flags &= ~ImDrawFlags_AALines;

				const float windowPosX = ImGui::GetWindowPos().x;
				const float contentRegionRightEdge =
					windowPosX + ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
				const float rowWidth = core_max(colorButtonSize, contentRegionRightEdge - pos.x);
				const int colorsPerRow = core_max(1, (int)(rowWidth / colorButtonSize));
				const int totalRows = (palette::PaletteMaxColors + colorsPerRow - 1) / colorsPerRow;

				ImGuiListClipper clipper;
				clipper.Begin(totalRows, colorButtonSize);
				while (clipper.Step()) {
					for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row) {
						ImVec2 cursorPos(pos.x, pos.y + (float)row * colorButtonSize);
						const int rowStart = row * colorsPerRow;
						for (int col = 0; col < colorsPerRow; ++col) {
							const int palettePanelIdx = rowStart + col;
							if (palettePanelIdx >= palette::PaletteMaxColors) {
								break;
							}
							const uint8_t paletteColorIdx = palette.view().uiIndex(palettePanelIdx);
							addColor(cursorPos, pos.x, contentRegionRightEdge, paletteColorIdx,
									 (uint8_t)palettePanelIdx, colorButtonSize, node, palette, sceneColorIdx,
									 selectedColorIdx, listener);
						}
					}
				}

				ImGui::SetCursorScreenPos(ImVec2(pos.x, pos.y + (float)totalRows * colorButtonSize));

				drawList->Flags = backupFlags;

				ImGui::Dummy(ImVec2(0, editable ? frameHeight : 0.0f));
				if (editable) {
					ImGui::Text(_("Palette index: %i (scene voxel index %i)"), selectedPaletteColorIdx,
								sceneHoveredPaletteColorIdx);

					createPopups(node);
					closestColor(node, listener);
				}
			}
		}

		if (particle) {
			_colorPickerChange = false;
		} else if (core::getVar(cfg::VoxEditShowColorPicker)->boolVal()) {
			if (showColorPicker(selectedPaletteColorIdx, node, listener)) {
				_colorPickerChange = true;
			} else if (_colorPickerChange) {
				_colorPickerChange = false;
				_sceneMgr->mementoHandler().markPaletteChange(_sceneMgr->sceneGraph(), node);
			}
		}
	}

	if (!_importPalette.empty()) {
		if (_sceneMgr->importPalette(_importPalette, true, true)) {
			core::String paletteName(core::string::extractFilename(_importPalette));
			onNewPaletteImport(paletteName, false, false);
		}
	}
}

bool PalettePanel::showColorPicker(uint8_t paletteColorIdx, scenegraph::SceneGraphNode &node,
								   command::CommandExecutionListener &listener) {
	core_trace_scoped(ShowColorPicker);
	palette::Palette &palette = node.palette();
	ImGuiColorEditFlags flags =
		ImGuiColorEditFlags_Uint8 | ImGuiColorEditFlags_DisplayRGB | ImGuiColorEditFlags_InputRGB;
	flags |= ImGuiColorEditFlags_NoSidePreview | ImGuiColorEditFlags_NoLabel | ImGuiColorEditFlags_AlphaBar;
	if (core::getVar(cfg::VoxEditColorWheel)->boolVal()) {
		flags |= ImGuiColorEditFlags_PickerHueWheel;
	} else {
		flags |= ImGuiColorEditFlags_PickerHueBar;
	}
	math::Vec4f color = color::fromRGBA(palette.color(paletteColorIdx));
	const int maxPaletteEntries = palette.colorCount();
	const bool existingColor = paletteColorIdx < maxPaletteEntries;

	if (ImGui::ColorPicker4(_("Color"), math::value_ptr(color), flags)) {
		const bool hasAlpha = palette.color(paletteColorIdx).a != 255;
		palette.setColor(paletteColorIdx, color::getRGBA(color));
		if (existingColor) {
			if (hasAlpha && palette.color(paletteColorIdx).a == 255) {
				_sceneMgr->nodeUpdateVoxelType(node.uuid(), paletteColorIdx, voxel::VoxelType::Generic);
			} else if (!hasAlpha && palette.color(paletteColorIdx).a != 255) {
				_sceneMgr->nodeUpdateVoxelType(node.uuid(), paletteColorIdx, voxel::VoxelType::Transparent);
			}
			_sceneMgr->modifier().setCursorVoxel(voxel::createVoxel(palette, paletteColorIdx));
		}
		palette.markSave();
		return true;
	}
	return false;
}

bool PalettePanel::hasFocus() const {
	return _hasFocus;
}

} // namespace voxedit
