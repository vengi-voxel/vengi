/**
 * @file
 */

#include "OpenFilamentDialog.h"
#include "ScopedID.h"
#include "WindowTitles.h"
#include "app/Async.h"
#include "app/I18N.h"
#include "color/ColorUtil.h"
#include "core/StringUtil.h"
#include "io/FilesystemArchive.h"
#include "math/Vec4f.h"
#include "palette/PaletteFormatDescription.h"
#include "palette/PaletteUtil.h"
#include "scenegraph/SceneGraphNode.h"
#include "ui/IMGUIApp.h"
#include "ui/IMGUIEx.h"
#include "ui/IconsLucide.h"
#include "voxedit-util/SceneManager.h"

namespace voxedit {

OpenFilamentDialog::OpenFilamentDialog(ui::IMGUIApp *app, const SceneManagerPtr &sceneMgr)
	: _app(app), _sceneMgr(sceneMgr) {
	_state = core::make_shared<AsyncState>();
	_archive = io::openFilesystemArchive(_app->filesystem(), "", false);
}

core::String OpenFilamentDialog::variantKey(const palette::OFDVariant &v) {
	return core::String::format("%s:%s:%s:%s", v.brandSlug.c_str(), v.material.c_str(), v.filamentSlug.c_str(),
								v.slug.c_str());
}

int OpenFilamentDialog::findSelectedIndex(const core::String &key) const {
	for (int i = 0; i < (int)_selected.size(); ++i) {
		if (_selected[i].key == key) {
			return i;
		}
	}
	return -1;
}

bool OpenFilamentDialog::multipleBrandsSelected() const {
	if (_selected.size() <= 1u) {
		return false;
	}
	const core::String &firstBrand = _selected[0].variant.brandSlug;
	for (size_t i = 1; i < _selected.size(); ++i) {
		if (_selected[i].variant.brandSlug != firstBrand) {
			return true;
		}
	}
	return false;
}

palette::Palette OpenFilamentDialog::buildPalette() const {
	core::DynamicArray<palette::OFDVariant> chosen;
	chosen.reserve(_selected.size());
	for (const SelectedEntry &e : _selected) {
		chosen.push_back(e.variant);
	}
	const bool includeBrand = multipleBrandsSelected();
	const core::String palName =
		(!includeBrand && !chosen.empty()) ? chosen[0].brandSlug : core::String("openfilamentdb");
	palette::ColorPalette cp;
	palette::buildPaletteFromOFDVariants(chosen, palName, cp, includeBrand);
	return palette::toPalette(cp);
}

void OpenFilamentDialog::startFetchBrands(bool force) {
	uint32_t gen = 0;
	{
		core::ScopedLock lock(_state->lock);
		if (!force && (_state->brandsLoading || _state->brandsLoaded)) {
			return;
		}
		_state->brandsLoading = true;
		_state->error.clear();
		gen = ++_state->brandsGen;
	}

	const core::SharedPtr<AsyncState> state = _state;
	const io::ArchivePtr archive = _archive;
	app::async([state, archive, gen, force]() {
		core::DynamicArray<palette::OFDBrand> brands;
		const bool ok = palette::fetchOFDBrands(archive, brands, force);
		core::ScopedLock lock(state->lock);
		if (gen != state->brandsGen) {
			return;
		}
		state->brandsLoading = false;
		if (ok) {
			state->brands = core::move(brands);
			state->brandsLoaded = true;
		} else {
			state->error = _("Failed to load vendors from openfilamentdatabase.org");
		}
	});
}

void OpenFilamentDialog::startFetchMaterials(const core::String &brandSlug, bool force) {
	if (brandSlug.empty()) {
		return;
	}
	uint32_t gen = 0;
	{
		core::ScopedLock lock(_state->lock);
		_state->materialsLoading = true;
		_state->variantsLoading = false;
		_state->materials.clear();
		_state->variants.clear();
		_state->loadedBrandSlug = brandSlug;
		_state->loadedMaterialSlug.clear();
		_state->error.clear();
		gen = ++_state->materialsGen;
		++_state->variantsGen;
	}

	const core::SharedPtr<AsyncState> state = _state;
	const io::ArchivePtr archive = _archive;
	app::async([state, archive, brandSlug, gen, force]() {
		core::DynamicArray<palette::OFDMaterial> materials;
		const bool ok = palette::fetchOFDMaterials(archive, brandSlug, materials, nullptr, force);
		core::ScopedLock lock(state->lock);
		if (gen != state->materialsGen) {
			return;
		}
		state->materialsLoading = false;
		if (ok) {
			state->materials = core::move(materials);
		} else {
			state->error = core::String::format(_("Failed to load materials for %s"), brandSlug.c_str());
		}
	});
}

void OpenFilamentDialog::startFetchVariants(const core::String &brandSlug, const core::String &materialSlug, bool force) {
	if (brandSlug.empty()) {
		return;
	}
	uint32_t gen = 0;
	{
		core::ScopedLock lock(_state->lock);
		_state->variantsLoading = true;
		_state->variants.clear();
		_state->loadedMaterialSlug = materialSlug;
		_state->error.clear();
		gen = ++_state->variantsGen;
	}

	const core::SharedPtr<AsyncState> state = _state;
	const io::ArchivePtr archive = _archive;
	app::async([state, archive, brandSlug, materialSlug, gen, force]() {
		core::DynamicArray<palette::OFDVariant> variants;
		const bool ok = palette::fetchOFDVariants(archive, brandSlug, materialSlug, variants, force);
		core::ScopedLock lock(state->lock);
		if (gen != state->variantsGen) {
			return;
		}
		state->variantsLoading = false;
		if (ok) {
			state->variants = core::move(variants);
		} else {
			state->error = core::String::format(_("Failed to load filaments for %s"), brandSlug.c_str());
		}
	});
}

void OpenFilamentDialog::open() {
	_openPopup = true;
	_open = true;
	startFetchBrands(false);
}

void OpenFilamentDialog::update(scenegraph::SceneGraphNode &node) {
	if (_openPopup) {
		ImGui::OpenPopup(POPUP_TITLE_FILAMENT_DB);
		_openPopup = false;
	}

	const core::String title = core::String::format("%s%s", _("Open Filament Database"), POPUP_TITLE_FILAMENT_DB);
	const float fontSize = ImGui::GetFontSize();
	ImGui::SetNextWindowSize(ImVec2(fontSize * 46.0f, fontSize * 34.0f), ImGuiCond_FirstUseEver);
	if (!ImGui::BeginPopupModal(title.c_str(), &_open)) {
		return;
	}

	core::DynamicArray<palette::OFDBrand> brands;
	core::DynamicArray<palette::OFDMaterial> materials;
	core::DynamicArray<palette::OFDVariant> variants;
	bool brandsLoading = false;
	bool materialsLoading = false;
	bool variantsLoading = false;
	bool brandsLoaded = false;
	core::String error;
	{
		core::ScopedLock lock(_state->lock);
		brands = _state->brands;
		materials = _state->materials;
		variants = _state->variants;
		brandsLoading = _state->brandsLoading;
		materialsLoading = _state->materialsLoading;
		variantsLoading = _state->variantsLoading;
		brandsLoaded = _state->brandsLoaded;
		error = _state->error;
	}

	// Auto-select Bambu Lab (or first brand) once brands finish loading
	if (brandsLoaded && !brands.empty() && _selectedBrandSlug.empty()) {
		int defaultIdx = 0;
		for (int i = 0; i < (int)brands.size(); ++i) {
			if (brands[i].slug == "bambu_lab") {
				defaultIdx = i;
				break;
			}
		}
		_selectedBrandSlug = brands[defaultIdx].slug;
		_selectedBrandName = brands[defaultIdx].name;
		_selectedMaterialSlug.clear();
		_pendingAutoSelectMaterial = true;
		startFetchMaterials(_selectedBrandSlug, false);
		materialsLoading = true;
		materials.clear();
		variants.clear();
	}

	// Auto-fetch variants once materials arrive for the newly selected brand
	if (!materialsLoading && !materials.empty() && _pendingAutoSelectMaterial) {
		_pendingAutoSelectMaterial = false;
		_selectedMaterialSlug = materials[0].slug;
		for (const palette::OFDMaterial &m : materials) {
			if (core::string::iequals(m.slug, "PLA")) {
				_selectedMaterialSlug = m.slug;
				break;
			}
		}
		startFetchVariants(_selectedBrandSlug, _selectedMaterialSlug, false);
		variantsLoading = true;
	}

	ImGui::TextWrappedUnformatted(
		_("Browse filament colors from openfilamentdatabase.org and select swatches for your palette."));
	ImGui::Separator();

	// Vendor and material filter row
	const float filterWidth = fontSize * 12.0f;
	ImGui::SetNextItemWidth(filterWidth);
	ImGui::InputTextWithHint("##ofd_brand_filter", _("Filter vendors..."), &_brandFilter);
	ImGui::SameLine();

	const core::String brandLabel =
		_selectedBrandName.empty() ? core::String(_("<Select vendor>"))
								   : core::String::format("%s (%s)", _selectedBrandName.c_str(), _selectedBrandSlug.c_str());
	ImGui::SetNextItemWidth(fontSize * 16.0f);
	if (ImGui::BeginCombo(_("Vendor"), brandLabel.c_str())) {
		for (const palette::OFDBrand &b : brands) {
			if (!_brandFilter.empty() && !core::string::icontains(b.name, _brandFilter) &&
				!core::string::icontains(b.slug, _brandFilter)) {
				continue;
			}
			const bool isSelected = (b.slug == _selectedBrandSlug);
			const core::String itemLabel =
				core::String::format("%s (%s)##%s", b.name.c_str(), b.slug.c_str(), b.slug.c_str());
			if (ImGui::Selectable(itemLabel.c_str(), isSelected)) {
				_selectedBrandSlug = b.slug;
				_selectedBrandName = b.name;
				_selectedMaterialSlug.clear();
				_pendingAutoSelectMaterial = true;
				startFetchMaterials(_selectedBrandSlug, false);
			}
			if (isSelected) {
				ImGui::SetItemDefaultFocus();
			}
		}
		ImGui::EndCombo();
	}
	ImGui::SameLine();
	if (ImGui::IconButton(ICON_LC_REFRESH_CW, _("Refresh"))) {
		if (_selectedBrandSlug.empty()) {
			startFetchBrands(true);
		} else {
			_pendingAutoSelectMaterial = true;
			startFetchMaterials(_selectedBrandSlug, true);
		}
	}
	ImGui::TooltipTextUnformatted(_("Re-download Open Filament Database data and update the local cache"));

	const core::String matLabel = _selectedMaterialSlug.empty() ? core::String(_("All")) : _selectedMaterialSlug;
	ImGui::SetNextItemWidth(filterWidth);
	ImGui::BeginDisabled(materials.empty());
	if (ImGui::BeginCombo(_("Material"), matLabel.c_str())) {
		if (ImGui::Selectable(_("All"), _selectedMaterialSlug.empty())) {
			_selectedMaterialSlug.clear();
			_pendingAutoSelectMaterial = false;
			startFetchVariants(_selectedBrandSlug, "", false);
		}
		for (const palette::OFDMaterial &m : materials) {
			const bool isSelected = (_selectedMaterialSlug == m.slug);
			const core::String itemLabel = core::String::format("%s (%i)", m.slug.c_str(), m.filamentCount);
			if (ImGui::Selectable(itemLabel.c_str(), isSelected)) {
				_selectedMaterialSlug = m.slug;
				_pendingAutoSelectMaterial = false;
				startFetchVariants(_selectedBrandSlug, _selectedMaterialSlug, false);
			}
			if (isSelected) {
				ImGui::SetItemDefaultFocus();
			}
		}
		ImGui::EndCombo();
	}
	ImGui::EndDisabled();
	ImGui::SameLine();
	ImGui::SetNextItemWidth(fontSize * 15.0f);
	ImGui::InputTextWithHint("##ofd_variant_filter", _("Filter filaments or colors..."), &_variantFilter);

	if (!error.empty()) {
		ImGui::TextColored(ImVec4(1.0f, 0.35f, 0.35f, 1.0f), "%s", error.c_str());
	} else if (brandsLoading) {
		ImGui::TextUnformatted(_("Loading vendors..."));
	} else if (materialsLoading) {
		ImGui::TextUnformatted(_("Loading materials..."));
	} else if (variantsLoading) {
		ImGui::TextUnformatted(_("Loading filament colors..."));
	} else {
		ImGui::Text(_("%i filaments loaded"), (int)variants.size());
	}

	// Build filtered list indices
	core::DynamicArray<int> visibleIndices;
	visibleIndices.reserve(variants.size());
	for (int i = 0; i < (int)variants.size(); ++i) {
		const palette::OFDVariant &v = variants[i];
		if (!_variantFilter.empty() && !core::string::icontains(v.name, _variantFilter) &&
			!core::string::icontains(v.slug, _variantFilter) &&
			!core::string::icontains(v.filamentName, _variantFilter) &&
			!core::string::icontains(v.colorHex, _variantFilter)) {
			continue;
		}
		visibleIndices.push_back(i);
	}

	if (ImGui::Button(_("Select visible"))) {
		for (int vi : visibleIndices) {
			if ((int)_selected.size() >= palette::PaletteMaxColors) {
				break;
			}
			const palette::OFDVariant &v = variants[vi];
			const core::String key = variantKey(v);
			if (findSelectedIndex(key) < 0) {
				_selected.push_back(SelectedEntry{key, v});
			}
		}
	}
	ImGui::SameLine();
	if (ImGui::Button(_("Clear visible"))) {
		for (int vi : visibleIndices) {
			const core::String key = variantKey(variants[vi]);
			const int selIdx = findSelectedIndex(key);
			if (selIdx >= 0) {
				_selected.erase(selIdx);
			}
		}
	}

	const float tableHeight = ImGui::GetFrameHeight() * 11.0f;
	if (ImGui::BeginTable("##ofd_variants_table", 5,
						  ImGuiTableFlags_ScrollY | ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH |
							  ImGuiTableFlags_Resizable | ImGuiTableFlags_SizingStretchProp,
						  ImVec2(0.0f, tableHeight))) {
		ImGui::TableSetupColumn("##pick", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFrameHeight() * 1.4f);
		ImGui::TableSetupColumn("##swatch", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFrameHeight() * 1.6f);
		ImGui::TableSetupColumn(_("Color"), ImGuiTableColumnFlags_WidthStretch, 1.4f);
		ImGui::TableSetupColumn(_("Filament"), ImGuiTableColumnFlags_WidthStretch, 1.2f);
		ImGui::TableSetupColumn(_("Hex"), ImGuiTableColumnFlags_WidthFixed, fontSize * 5.0f);
		ImGui::TableHeadersRow();

		for (int row = 0; row < (int)visibleIndices.size(); ++row) {
			const palette::OFDVariant &v = variants[visibleIndices[row]];
			const core::String key = variantKey(v);
			ui::ScopedID rowId(key.c_str());

			ImGui::TableNextRow();
			ImGui::TableSetColumnIndex(0);
			int selIdx = findSelectedIndex(key);
			bool checked = (selIdx >= 0);
			const bool atLimit = !checked && (int)_selected.size() >= palette::PaletteMaxColors;
			ImGui::BeginDisabled(atLimit);
			if (ImGui::Checkbox("##sel", &checked)) {
				if (checked && !atLimit) {
					_selected.push_back(SelectedEntry{key, v});
				} else if (!checked && selIdx >= 0) {
					_selected.erase(selIdx);
				}
			}
			ImGui::EndDisabled();

			ImGui::TableSetColumnIndex(1);
			const math::Vec4f c = color::fromRGBA(v.color);
			ImGui::ColorButton("##swatch", ImVec4(c.r, c.g, c.b, c.a), ImGuiColorEditFlags_NoTooltip);

			ImGui::TableSetColumnIndex(2);
			if (ImGui::Selectable(v.name.c_str(), checked)) {
				if (checked && selIdx >= 0) {
					_selected.erase(selIdx);
				} else if (!checked && !atLimit) {
					_selected.push_back(SelectedEntry{key, v});
				}
			}

			ImGui::TableSetColumnIndex(3);
			if (!v.material.empty() && !core::string::icontains(v.filamentName, v.material)) {
				ImGui::Text("%s %s", v.material.c_str(), v.filamentName.c_str());
			} else {
				ImGui::TextUnformatted(v.filamentName.c_str());
			}

			ImGui::TableSetColumnIndex(4);
			ImGui::TextUnformatted(v.colorHex.c_str());
		}
		ImGui::EndTable();
	}

	ImGui::Separator();
	ImGui::Text(_("Selected colors (%i / %i)"), (int)_selected.size(), palette::PaletteMaxColors);
	ImGui::SameLine();
	if (ImGui::SmallButton(_("Clear all"))) {
		_selected.clear();
	}

	if (ImGui::BeginChild("##ofd_selected_list", ImVec2(0.0f, ImGui::GetFrameHeight() * 4.5f),
						  ImGuiChildFlags_Borders)) {
		const bool showBrand = multipleBrandsSelected();
		for (int i = 0; i < (int)_selected.size(); ++i) {
			const palette::OFDVariant &v = _selected[i].variant;
			ui::ScopedID selId(_selected[i].key.c_str());
			const math::Vec4f c = color::fromRGBA(v.color);
			ImGui::ColorButton("##c", ImVec4(c.r, c.g, c.b, c.a), ImGuiColorEditFlags_NoTooltip);
			ImGui::SameLine();
			const core::String label = palette::formatOFDColorName(v, showBrand);
			ImGui::TextUnformatted(label.c_str());
			ImGui::SameLine();
			if (ImGui::SmallButton(ICON_LC_X)) {
				_selected.erase(i);
				--i;
			}
		}
	}
	ImGui::EndChild();

	ImGui::Checkbox(_("Color match"), &_searchFittingColors);
	ImGui::TooltipTextUnformatted(_("Adopt the current voxels to the best fitting colors of\nthe new palette."));

	const bool emptySel = _selected.empty();
	if (ImGui::DisabledIconButton(ICON_LC_CHECK, _("Replace Palette"), emptySel)) {
		const palette::Palette pal = buildPalette();
		_sceneMgr->setActivePalette(pal, _searchFittingColors);
		_open = false;
		ImGui::CloseCurrentPopup();
	}
	ImGui::SameLine();
	if (ImGui::DisabledIconButton(ICON_LC_PLUS, _("Append to Palette"), emptySel)) {
		palette::Palette pal = node.palette();
		const bool showBrand = multipleBrandsSelected();
		for (const SelectedEntry &e : _selected) {
			int slot = -1;
			if (pal.colorCount() < palette::PaletteMaxColors) {
				slot = pal.colorCount();
				pal.setSize(slot + 1);
			} else {
				for (int i = 0; i < palette::PaletteMaxColors; ++i) {
					if (pal.color(i).a == 0) {
						slot = i;
						break;
					}
				}
			}
			if (slot < 0) {
				break;
			}
			pal.setColor((uint8_t)slot, e.variant.color);
			pal.setColorName((uint8_t)slot, palette::formatOFDColorName(e.variant, showBrand));
		}
		_sceneMgr->setActivePalette(pal, false);
		_open = false;
		ImGui::CloseCurrentPopup();
	}
	ImGui::SameLine();
	if (ImGui::DisabledIconButton(ICON_LC_SAVE, _("Export"), emptySel)) {
		const palette::Palette pal = buildPalette();
		_app->saveDialog(
			[pal](const core::String &file, const io::FormatDescription *desc) { pal.save(file.c_str()); }, {},
			palette::palettes(), "filaments.gpl");
	}
	ImGui::SameLine();
	if (ImGui::CancelButton()) {
		_open = false;
		ImGui::CloseCurrentPopup();
	}
	ImGui::EndPopup();
}

} // namespace voxedit
