/**
 * @file
 */

#include "ModelAssetPanel.h"
#include "command/CommandHandler.h"
#include "core/ArrayLength.h"
#include "core/Path.h"
#include "core/StringUtil.h"
#include "core/TraceScoped.h"
#include "image/Image.h"
#include "ui/IMGUIApp.h"
#include "ui/IMGUIEx.h"
#include "ui/IconsLucide.h"
#include "ui/ScopedPanel.h"
#include "ui/ScopedStyle.h"
#include "voxedit-util/Config.h"
#include "voxedit-util/modifier/Modifier.h"
#include "voxedit-util/modifier/brush/StampBrush.h"
#include "voxelformat/Preview.h"
#include "voxelui/DragAndDropPayload.h"
#include "voxelutil/ImageUtils.h"

// generated models
#include "aquarium.h"
#include "aquarium_png.h"
#include "chess.h"
#include "chess_png.h"
#include "chr_blacksmith.h"
#include "chr_blacksmith_png.h"
#include "chr_dwarf.h"
#include "chr_dwarf_png.h"
#include "chr_female.h"
#include "chr_female_png.h"
#include "chr_knight.h"
#include "chr_knight2.h"
#include "chr_knight2_png.h"
#include "chr_knight_png.h"
#include "bigbang.h"
#include "bigbang_png.h"
#include "chr_man.h"
#include "chr_man_png.h"
#include "chr_oldman.h"
#include "chr_oldman_png.h"
#include "hawk.h"
#include "hawk_png.h"
#include "head.h"
#include "head_png.h"
#include "locomotive.h"
#include "locomotive_png.h"
#include "river.h"
#include "river_png.h"
#include "robo.h"
#include "robo_png.h"
#include "skeleton.h"
#include "skeleton_png.h"
#include "twinsen.h"
#include "twinsen_png.h"
#include "undead.h"
#include "undead_png.h"

namespace voxedit {

// clang-format off
#define TM_ENTRY(name, id) {name, id##_data, id##_png_data, id##_size, id##_png_size}
static const struct TemplateModel {
	const char *name;
	const unsigned char *data;
	const unsigned char *imageData;
	const unsigned int size;
	const unsigned int imageSize;
} TEMPLATEMODELS[] = {
	TM_ENTRY("Aquarium", aquarium),
	TM_ENTRY("Chess", chess),
	TM_ENTRY("Dwarf", chr_dwarf),
	TM_ENTRY("Blacksmith", chr_blacksmith),
	TM_ENTRY("Female", chr_female),
	TM_ENTRY("Nerds", bigbang),
	TM_ENTRY("Man", chr_man),
	TM_ENTRY("Old man", chr_oldman),
	TM_ENTRY("Knight 2", chr_knight2),
	TM_ENTRY("Knight", chr_knight),
	TM_ENTRY("Hawk", hawk),
	TM_ENTRY("Head", head),
	TM_ENTRY("Locomotive", locomotive),
	TM_ENTRY("Robo", robo),
	TM_ENTRY("River", river),
	TM_ENTRY("undead", undead),
	TM_ENTRY("skeleton", skeleton),
	TM_ENTRY("Twinsen", twinsen)
};
#undef TM_ENTRY
// clang-format on

ModelAssetPanel::ModelAssetPanel(ui::IMGUIApp *app, const SceneManagerPtr &sceneMgr,
								 const voxelcollection::CollectionManagerPtr &collectionMgr,
								 const video::TexturePoolPtr &texturePool, const io::FilesystemPtr &filesystem)
	: Super(app, "modelasset"), _sceneMgr(sceneMgr), _collectionMgr(collectionMgr), _texturePool(texturePool),
	  _dragModel(app->timeProvider()) {
	_imageDir = filesystem->sysSpecialDir(io::FilesystemDirectories::FS_Dir_Pictures);
	if (_imageDir.empty()) {
		_imageDir = _collectionMgr->localDir();
	}
}

bool ModelAssetPanel::init() {
	for (const TemplateModel &model : TEMPLATEMODELS) {
		File file;
		file.name = model.name;
		file.fullPath = file.name + ".vengi";
		file.downloaded = true;
		_templates.push_back(file);
		_texturePool->load(model.name, model.imageData, model.imageSize);
	}
	for (const io::FormatDescription *desc = voxelformat::voxelLoad(); desc->valid(); ++desc) {
		_formats.push_back(*desc);
	}
	_formats.sort(core::Greater<io::FormatDescription>());
	io::createGroupPatterns(voxelformat::voxelLoad(), _formats);
	_formats.insert(_formats.begin(), io::ALL_SUPPORTED());
	return true;
}

void ModelAssetPanel::shutdown() {
	_formats.clear();
	_templates.clear();
	_dragImage = {};
	_dragModel.shutdown();
}

static const TemplateModel *findTemplate(const voxelcollection::VoxelFile &file) {
	if (file.source.empty()) {
		for (const TemplateModel &model : TEMPLATEMODELS) {
			if (file.name == model.name) {
				return &model;
			}
		}
	}
	return nullptr;
}

bool ModelAssetPanel::activate(const File &file, bool dock) {
	if (file.image) {
		const image::ImagePtr img = image::loadImage(file.fullPath);
		palette::Palette palette;
		if (!img || !img->isLoaded() || !palette::Palette::createPalette(img, palette)) {
			return false;
		}
		voxel::RawVolume *volume = voxelutil::importAsPlane(img, palette);
		if (!volume) {
			return false;
		}
		scenegraph::SceneGraph graph;
		scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
		node.setVolume(volume);
		node.setName(file.name);
		node.setPalette(palette);
		if (graph.emplace(core::move(node)) == InvalidNodeId) {
			return false;
		}
		return dock ? _sceneMgr->importSceneGraph(graph, file.name) : _sceneMgr->loadSceneGraph(core::move(graph));
	}
	io::FileDescription desc;
	if (const TemplateModel *model = findTemplate(file)) {
		desc.set(file.fullPath);
		return _sceneMgr->loadTemplate(desc, model->data, model->size, dock);
	}
	if (dock) {
		return _sceneMgr->import(file.targetFile());
	}
	desc.set(file.targetFile());
	return _sceneMgr->loadTemplate(desc);
}

video::TexturePtr ModelAssetPanel::thumbnail(const File &file) {
	if (file.source.empty()) {
		return _texturePool->get(file.name);
	}
	_collectionMgr->loadThumbnail(file);
	return _texturePool->get(file.id());
}

void ModelAssetPanel::contextMenu(const File &file) {
	if (!ImGui::BeginPopupContextItem()) {
		return;
	}
	if (ImGui::MenuItem(_("Add to scene"))) {
		activate(file, true);
	}
	if (!file.source.empty()) {
		if (!file.image && ImGui::MenuItem(_("Use stamp"))) {
			Modifier &modifier = _sceneMgr->modifier();
			if (modifier.stampBrush().load(file.targetFile())) {
				modifier.setBrushType(BrushType::Stamp);
			} else {
				Log::error("Failed to load stamp brush");
			}
		}
		if (!file.image && !_texturePool->has(file.id()) &&
			voxelformat::canPreviewModel(file.name, file.localSize) && ImGui::MenuItem(_("Create thumbnail"))) {
			_collectionMgr->loadThumbnail(file, true);
		}
		if (ImGui::MenuItem(_("Open target dir"))) {
			command::executeCommands("url \"file://" + core::string::extractDir(_collectionMgr->absolutePath(file)) +
									 "\"");
		}
	}
	ImGui::EndPopup();
}

void ModelAssetPanel::dragAndDrop(const File &file) {
	if (ImGui::BeginDragDropSource()) {
		if (const video::TexturePtr &texture = thumbnail(file)) {
			ImGui::Image(texture->handle(), ImVec2(50, 50));
		}
		ImGui::TextUnformatted(file.name.c_str());
		if (file.image) {
			if (!ImGui::GetDragDropPayload() || !_dragImage || _dragImage->name() != file.fullPath) {
				_dragImage = image::loadImage(file.fullPath);
			}
			voxelui::dragdrop::setImagePayload(_dragImage);
		} else {
			if (!ImGui::GetDragDropPayload()) {
				const TemplateModel *model = findTemplate(file);
				io::FileDescription desc;
				desc.set(model ? file.fullPath : file.targetFile());
				scenegraph::SceneGraph graph;
				if (_sceneMgr->loadModel(desc, graph, model ? model->data : nullptr, model ? model->size : 0)) {
					_dragModel.setSceneGraph(core::move(graph), desc.name);
				}
			}
			voxelui::dragdrop::setModelPayload(_dragModel);
		}
		ImGui::EndDragDropSource();
	}
}

void ModelAssetPanel::openFolder(ModelBrowserState &state, const core::String &relativeDir) {
	state.subdir = relativeDir;
	state.contents = state.images()		   ? _collectionMgr->imageFolder(core::string::path(_imageDir, relativeDir))
					 : relativeDir.empty() ? voxelcollection::VoxelCollection{}
										   : _collectionMgr->localFolder(relativeDir);
	state.query.clear();
	state.clearSelection();
}

void ModelAssetPanel::filters(ModelBrowserState &state) {
	const float em = ImGui::GetFontSize();
	const float width = ImGui::GetContentRegionAvail().x;
	const float gap = ImGui::GetStyle().ItemSpacing.x;
	const float button = ImGui::GetFrameHeight();
	const bool compact = width < em * 35;
	const float tools = (state.online() || state.images() ? 3 : 4) * (button + gap);
	const float sourceWidth = state.images() ? 0.0f : compact ? core_max(button, width - tools) : em * 11;
	const float folderWidth = compact || state.online() ? 0.0f : ImGui::CalcTextSize(_("Choose folder")).x + gap;
	ImGui::SetNextItemWidth(compact && !state.images() ? width : width - tools - sourceWidth - folderWidth - gap);
	if (ImGui::InputTextWithHint("##search",
								 state.images()	  ? _("Search images")
								 : state.online() ? _("Search this collection")
												  : _("Search local models"),
								 &state.query)) {
		state.clearSelection();
	}
	if (!compact || state.images()) {
		ImGui::SameLine();
	}
	const char *local[] = {_("All local models"), _("My folder"), _("Downloaded"), _("Templates")};
	if (!state.images()) {
		ImGui::SetNextItemWidth(sourceWidth);
	}
	if (state.online()) {
		if (ImGui::BeginCombo("##source", state.collection.c_str())) {
			for (const auto &source : _collectionMgr->sources()) {
				if (!source.isLocal() && ImGui::Selectable(source.name.c_str(), state.collection == source.name)) {
					state.collection = source.name;
					state.query.clear();
					state.clearSelection();
				}
			}
			ImGui::EndCombo();
		}
	} else {
		if (!state.images()) {
			if (ImGui::Combo("##source", &state.localSource, local, lengthof(local))) {
				state.clearSelection();
			}
			ImGui::SameLine();
		}
		if (ImGui::IconButton(ICON_LC_FOLDER, compact ? "##folder" : _("Choose folder"),
							  ImVec2(button + folderWidth, button))) {
			_app->directoryDialog(
				[this, &state, images = state.images()](const core::String &path, const io::FormatDescription *) {
					if (images) {
						_imageDir = path;
					} else {
						_collectionMgr->setLocalDir(path);
						state.localSource = ModelBrowserState::MyFolder;
					}
					state.baseDir.clear();
				},
				{});
		}
		ImGui::TooltipTextUnformatted(state.baseDir.c_str());
	}
	ImGui::SameLine();
	if (ImGui::Button(ICON_LC_REFRESH_CW "###reload", ImVec2(button, button))) {
		if (state.online()) {
			ImGui::OpenPopup("##reloadMenu");
		} else {
			if (!state.images() && state.subdir.empty()) {
				_collectionMgr->local();
			} else {
				openFolder(state, state.subdir);
			}
			state.clearSelection();
		}
	}
	ImGui::TooltipTextUnformatted(state.online() ? _("Reload online data") : _("Rescan folder"));
	if (ImGui::BeginPopup("##reloadMenu")) {
		if (ImGui::MenuItem(_("Reload collection"))) {
			for (const auto &source : _collectionMgr->sources()) {
				if (source.name == state.collection) {
					_collectionMgr->reload(source);
					break;
				}
			}
			state.clearSelection();
		}
		if (ImGui::MenuItem(_("Reload catalog"))) {
			_collectionMgr->reloadOnline();
			state.collection.clear();
			state.clearSelection();
		}
		ImGui::EndPopup();
	}
	if (!state.images()) {
		ImGui::SameLine();
		const bool filtered = state.format != 0 || !state.license.empty();
		if (ImGui::Button(filtered ? ICON_LC_FUNNEL_X "###filters" : ICON_LC_FUNNEL "###filters",
						  ImVec2(button, button))) {
			ImGui::OpenPopup("##filters");
		}
		ImGui::TooltipTextUnformatted(_("Filter by license or format"));
		if (ImGui::BeginPopup("##filters")) {
			if (ImGui::InputText(_("License"), &state.license)) {
				state.clearSelection();
			}
			if (ImGui::BeginCombo(_("Format"), io::convertToFilePattern(_formats[state.format]).c_str())) {
				for (int i = 0; i < (int)_formats.size(); ++i) {
					if (ImGui::Selectable(io::convertToFilePattern(_formats[i]).c_str(), state.format == i)) {
						state.format = i;
						state.clearSelection();
					}
				}
				ImGui::EndCombo();
			}
			if (ImGui::Button(_("Clear filters"))) {
				state.license.clear();
				state.format = 0;
				state.clearSelection();
			}
			ImGui::EndPopup();
		}
	}
	ImGui::SameLine();
	if (ImGui::Button(state.list ? ICON_LC_LAYOUT_GRID "###view" : ICON_LC_LIST "###view", ImVec2(button, button))) {
		state.list = !state.list;
	}
	ImGui::TooltipTextUnformatted(state.list ? _("Grid view") : _("List view"));
}

static const char *origin(const voxelcollection::VoxelFile &file) {
	if (file.source.empty()) {
		return _("Templates");
	}
	if (file.isLocal()) {
		return file.image ? _("Image") : _("My folder");
	}
	return file.downloaded ? _("Downloaded") : _("Online");
}

void ModelAssetPanel::card(ModelBrowserState &state, const File &file, float width, float height, bool dock) {
	const bool selected = state.selected.source == file.source && state.selected.fullPath == file.fullPath;
	const core::String id = file.image ? "##image-" + file.name : "##" + (file.source.empty() ? file.name : file.id());
	const bool clicked = ImGui::Button(id.c_str(), ImVec2(width, height));
	if (!ImGui::IsItemVisible()) {
		return;
	}
	if (clicked) {
		state.clearSelection();
		if (!selected) {
			state.selected = file;
		}
	}
	const ImVec2 pos = ImGui::GetItemRectMin();
	const ImVec2 end = ImGui::GetItemRectMax();
	ImDrawList *draw = ImGui::GetWindowDrawList();
	const float line = ImGui::GetTextLineHeight();
	const float pad = line * 0.35f;
	const float side = state.list ? height - 2 * pad : core_min(width - 2 * pad, height - 2 * line - 3 * pad);
	const float x = state.list ? pos.x + pad : pos.x + (width - side) * 0.5f;
	const float y = pos.y + pad;
	const ImU32 text = ImGui::GetColorU32(ImGuiCol_Text);
	const ImU32 muted = ImGui::GetColorU32(ImGuiCol_Text, 0.72f);
	const video::TexturePtr texture = thumbnail(file);
	const ImTextureID textureId = texture ? ImGui::toImTextureID(texture->handle()) : ImTextureID_Invalid;
	if (textureId != ImTextureID_Invalid) {
		const float scale = side / core_max(texture->width(), texture->height());
		const float w = texture->width() * scale;
		const float h = texture->height() * scale;
		const ImVec2 start(x + (side - w) * 0.5f, y + (side - h) * 0.5f);
		draw->AddImage(textureId, start, ImVec2(start.x + w, start.y + h));
	} else {
		draw->AddText(ImVec2(x + (side - line) * 0.5f, y + (side - line) * 0.5f), muted,
					  file.image ? ICON_LC_IMAGE : ICON_LC_BOX);
	}
	if (selected) {
		draw->AddRect(pos, end, ImGui::GetColorU32(ImGuiCol_CheckMark), ImGui::GetStyle().FrameRounding, 2.0f);
		draw->AddText(ImVec2(end.x - line - pad, y), text, ICON_LC_CHECK);
	}
	const float left = state.list ? x + side + pad : pos.x + pad;
	const float top = state.list ? y : end.y - 2 * line - pad;
	draw->PushClipRect(pos, ImVec2(end.x - pad, end.y), true);
	draw->AddText(ImVec2(left, top), text, file.name.c_str());
	core::String label = origin(file);
	if (!file.isLocal() && !file.source.empty()) {
		const core::String &detail = state.online() ? file.license : file.source;
		if (!detail.empty()) {
			label += " / " + detail;
		}
	}
	draw->AddText(ImVec2(left, top + line), muted, label.c_str());
	draw->PopClipRect();
	if (ImGui::BeginItemTooltip()) {
		ImGui::TextUnformatted(file.fullPath.c_str());
		if (file.isLocal() && !_texturePool->has(file.id())) {
			if (file.localSize > voxelformat::MaxPreviewBytes) {
				ImGui::TextUnformatted(_("File too large for preview"));
			} else if (!file.image && voxelformat::isMeshFormat(file.name, false)) {
				ImGui::TextUnformatted(_("Mesh preview not available"));
			}
		}
		if (!file.license.empty()) {
			ImGui::TextUnformatted(file.license.c_str());
		}
		ImGui::EndTooltip();
	}
	if (dock && file.downloaded) {
		if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
			activate(file, true);
		}
		dragAndDrop(file);
		contextMenu(file);
	}
}

void ModelAssetPanel::results(ModelBrowserState &state, bool dock) {
	state.matches = 0;
	const auto &collections = _collectionMgr->voxelFilesMap();
	const auto &sources = _collectionMgr->sources();
	if (state.online() && sources.size() <= 1u) {
		state.clearSelection();
		if (_collectionMgr->loadingCatalog()) {
			ImGui::TextUnformatted(_("Loading catalog..."));
		} else {
			ImGui::TextWrapped("%s", _("Request the list of collections from vengi-voxel.de."));
			if (ImGui::Button(_("Load catalog"))) {
				_collectionMgr->online();
			}
		}
		return;
	}
	core::DynamicArray<const core::String *> folders;
	core::DynamicArray<const File *> items;
	auto append = [&](const voxelcollection::VoxelFiles &files) {
		for (const File &file : files) {
			if (!state.query.empty() && !core::string::icontains(file.name, state.query)) {
				continue;
			}
			if (!state.license.empty() && !core::string::icontains(file.license, state.license)) {
				continue;
			}
			if (state.format &&
				!core::string::fileMatchesMultiple(file.fullPath.c_str(), _formats[state.format].wildCard().c_str())) {
				continue;
			}
			items.push_back(&file);
		}
	};
	if (state.online()) {
		for (const auto &source : sources) {
			if (source.name != state.collection) {
				continue;
			}
			if (!_collectionMgr->resolved(source)) {
				ImGui::TextWrapped("%s", _("Load the listing and available previews. Choose Download for one model or "
										   "Download all for the entire collection."));
				if (ImGui::Button(_("Load collection"))) {
					_collectionMgr->resolve(source);
				}
				return;
			}
			const auto iter = collections.find(source.name);
			if (iter == collections.end()) {
				ImGui::TextUnformatted(_("Loading collection..."));
				return;
			}
			append(iter->value.files);
			break;
		}
	} else {
		if (state.showsFolders()) {
			const voxelcollection::VoxelCollection *contents = &state.contents;
			if (!state.images() && state.subdir.empty()) {
				if (!collections.hasKey(LOCAL_SOURCE)) {
					_collectionMgr->local();
				}
				const auto iter = collections.find(LOCAL_SOURCE);
				if (iter != collections.end()) {
					contents = &iter->value;
				}
			}
			for (const core::String &folder : contents->folders) {
				if (state.query.empty() || core::string::icontains(folder, state.query)) {
					folders.push_back(&folder);
				}
			}
			append(contents->files);
		}
		const bool atRoot = state.subdir.empty();
		if (!state.images() && ((atRoot && state.localSource == ModelBrowserState::AllLocal) ||
								state.localSource == ModelBrowserState::Downloaded)) {
			append(_collectionMgr->downloads());
		}
		if (!state.images() && ((atRoot && state.localSource == ModelBrowserState::AllLocal) ||
								state.localSource == ModelBrowserState::Templates)) {
			append(_templates);
		}
	}
	state.matches = (int)items.size();
	bool found = false;
	for (const File *file : items) {
		if (file->source == state.selected.source && file->fullPath == state.selected.fullPath) {
			state.selected.downloaded = file->downloaded;
			found = true;
			break;
		}
	}
	if (!found) {
		state.clearSelection();
	}
	const int total = (int)(folders.size() + items.size());
	if (total == 0) {
		ImGui::TextDisabled("%s", state.images() ? _("No matching images") : _("No matching models"));
		return;
	}
	const float em = ImGui::GetFontSize();
	const float available = ImGui::GetContentRegionAvail().x;
	const float gap = ImGui::GetStyle().ItemSpacing.x;
	const int columns = state.list ? 1 : core_max(1, (int)((available + gap) / (10.0f * em + gap)));
	const float width = (available + gap) / columns - gap;
	const float height =
		state.list ? 2.8f * em : core_min(11.0f * em, core_max(5.0f * em, ImGui::GetContentRegionAvail().y));
	ImGuiListClipper clipper;
	clipper.Begin((total + columns - 1) / columns);
	while (clipper.Step()) {
		for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row) {
			for (int col = 0; col < columns; ++col) {
				const int index = row * columns + col;
				if (index >= total) {
					break;
				}
				if (col) {
					ImGui::SameLine();
				}
				if (index < (int)folders.size()) {
					const core::String &folder = *folders[index];
					ImGui::PushID("folders");
					const bool clicked = ImGui::IconButton(ICON_LC_FOLDER, folder.c_str(), ImVec2(width, height));
					ImGui::PopID();
					ImGui::TooltipTextUnformatted(folder.c_str());
					if (clicked) {
						openFolder(state, core::string::path(state.subdir, folder));
						ImGui::SetScrollY(0);
						return;
					}
				} else {
					card(state, *items[index - folders.size()], width, height, dock);
				}
			}
		}
	}
}

void ModelAssetPanel::browser(ModelBrowserState &state, float reservedHeight, bool dock) {
	ui::ScopedStyle style;
	style.setColor(ImGuiCol_TextDisabled, ImGui::ColorConvertU32ToFloat4(ImGui::GetColorU32(ImGuiCol_Text, 0.72f)));
	auto tab = [](const char *icon, const char *label, bool active) {
		const bool clicked = ImGui::IconButton(icon, label);
		if (active) {
			const ImVec2 end = ImGui::GetItemRectMax();
			ImGui::GetWindowDrawList()->AddLine(ImVec2(ImGui::GetItemRectMin().x, end.y), end,
												ImGui::GetColorU32(ImGuiCol_CheckMark), 2.0f);
		}
		return clicked;
	};
	using Tab = ModelBrowserState::Tab;
	Tab next = state.tab;
	if (tab(ICON_LC_FOLDER, _("On this device"), state.tab == Tab::Local)) {
		next = Tab::Local;
	}
	ImGui::SameLine();
	if (tab(ICON_LC_CLOUD, _("Online collections"), state.online())) {
		next = Tab::Online;
	}
	if (ImGui::GetItemRectMax().x + ImGui::CalcTextSize(_("Images")).x + 2 * ImGui::GetFrameHeight() <
		ImGui::GetWindowPos().x + ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x) {
		ImGui::SameLine();
	}
	if (tab(ICON_LC_IMAGE, _("Images"), state.images())) {
		next = Tab::Images;
	}
	if (state.matches > 0) {
		const core::String count =
			core::String::format(state.images() ? _("%i images") : _("%i models"), state.matches);
		const float x =
			ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - ImGui::CalcTextSize(count.c_str()).x;
		if (x > ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x + ImGui::GetStyle().ItemSpacing.x) {
			ImGui::SameLine(x);
			ImGui::TextDisabled("%s", count.c_str());
		}
	}
	if (next != state.tab) {
		state.tab = next;
		state.baseDir.clear();
		state.matches = 0;
		state.clearSelection();
		state.query.clear();
		state.license.clear();
		state.format = 0;
	}
	const auto &sources = _collectionMgr->sources();
	if (state.online() && sources.size() > 1u) {
		bool found = false;
		for (const auto &source : sources) {
			if (source.name == state.collection) {
				found = true;
				break;
			}
		}
		if (!found) {
			state.collection = sources[1].name;
			state.clearSelection();
		}
	}
	const core::String &base = state.images() ? _imageDir : _collectionMgr->localDir();
	if (!state.online() && state.baseDir != base) {
		state.baseDir = base;
		openFolder(state, "");
	}
	if (!state.online() || sources.size() > 1u) {
		filters(state);
	}
	if (state.showsFolders() && !state.subdir.empty()) {
		const core::Path current(state.subdir);
		if (ImGui::IconButton(ICON_LC_ARROW_UP, _("Up"))) {
			openFolder(state, current.popBack().str());
		}
		ImGui::SameLine();
		if (ImGui::Button(ICON_LC_HOUSE "###assetRoot")) {
			openFolder(state, "");
		}
		ImGui::TooltipTextUnformatted(_("Return to base folder"));
		core::Path path;
		int index = 0;
		for (const core::String &part : current.components()) {
			path = path.append(part);
			const float width = ImGui::CalcTextSize(part.c_str()).x + 2 * ImGui::GetStyle().FramePadding.x;
			if (ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + width <=
				ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x) {
				ImGui::SameLine();
			}
			ImGui::PushID(index++);
			if (ImGui::Button(part.c_str())) {
				openFolder(state, path.str());
			}
			ImGui::PopID();
		}
	}
	const float height = core_max(ImGui::GetFrameHeight(),
								  ImGui::GetContentRegionAvail().y - reservedHeight - ImGui::GetStyle().ItemSpacing.y);
	if (ImGui::BeginChild("##models", ImVec2(0, height), ImGuiChildFlags_Borders)) {
		results(state, dock);
	}
	ImGui::EndChild();
	if (state.hasSelection()) {
		if (!dock) {
			if (const video::TexturePtr &texture = thumbnail(state.selected)) {
				const float side = ImGui::GetFrameHeight();
				ImGui::Image(texture->handle(), ImVec2(side, side));
				ImGui::SameLine();
			}
		}
		if (ImGui::Button(dock ? _("Deselect") : _("Empty scene"))) {
			state.clearSelection();
		} else {
			ImGui::SameLine();
			ImGui::TextUnformatted(state.selected.name.c_str());
		}
	}
}

bool ModelAssetPanel::action(ModelBrowserState &state, bool dock) {
	const File &file = state.selected;
	const bool download = state.hasSelection() && !file.downloaded;
	const int total = _collectionMgr->batchTotal();
	const bool busy = total > 0 || !_collectionMgr->downloading().empty();
	if (state.online()) {
		const int count = _collectionMgr->collectionSize(state.collection);
		if (total > 0) {
			const core::String stop = core::String::format(_("Stop (%i/%i)"), _collectionMgr->batchDone(), total);
			if (ImGui::Button((stop + "###stopDownloads").c_str())) {
				_collectionMgr->stopDownloads();
			}
			ImGui::TooltipText(_("Stop downloading %s after the current item"), _collectionMgr->batchSource().c_str());
			ImGui::SameLine();
		} else if (count > 0) {
			const core::String all = core::String::format(_("Download all (%i)"), count);
			if (ImGui::DisabledButton((all + "###downloadAll").c_str(), busy)) {
				_collectionMgr->downloadAll(state.collection);
			}
			ImGui::TooltipTextUnformatted(
				_("Download the entire collection, including filtered items, and cache previews."));
			ImGui::SameLine();
		}
	}
	const char *label = download			   ? (busy ? _("Downloading...") : _("Download"))
						: dock				   ? (state.images() ? _("Import as plane") : _("Import model"))
						: state.hasSelection() ? (state.images() ? _("Create from image") : _("Create from model"))
											   : _("Create empty scene");
	const core::String button = core::String(label) + "###Ok";
	const float right =
		ImGui::GetContentRegionAvail().x - ImGui::CalcTextSize(label).x - 2 * ImGui::GetStyle().FramePadding.x;
	if (right > 0) {
		ImGui::SetCursorPosX(ImGui::GetCursorPosX() + right);
	}
	const bool enabled = (!dock || state.hasSelection()) && !(download && (busy || _collectionMgr->batchTotal() > 0));
	const bool pressed = ImGui::DisabledButton(button.c_str(), !enabled);
	if (!dock) {
		ImGui::SetItemDefaultFocus();
	}
	if (pressed) {
		if (download) {
			_collectionMgr->startDownload(file);
		} else if (!state.hasSelection() || activate(file, dock)) {
			return true;
		} else {
			state.error = file.image ? _("Failed to load image") : _("Failed to load model");
		}
	}
	if (state.online() && _collectionMgr->batchFailed() > 0) {
		ImGui::Text(_("%i downloads failed"), _collectionMgr->batchFailed());
	} else if (download && _collectionMgr->failedDownload() == file.id()) {
		ImGui::TextUnformatted(_("Download failed. Try again."));
	} else if (!state.error.empty()) {
		ImGui::TextUnformatted(state.error.c_str());
	}
	return false;
}

void ModelAssetPanel::update(const char *id, command::CommandExecutionListener &listener) {
	core_trace_scoped(ModelAssetPanel);
	if (!ImGui::GetDragDropPayload() && !_dragModel.empty()) {
		_dragModel.clear();
	}
	(void)listener;
	static ui::ScopedPanel panel(cfg::VoxEditShowAssets);
	if (!panel.isOpen()) {
		return;
	}
	const core::String &title = makeTitle(ICON_LC_LAYOUT_GRID, _("Asset browser"), id);
	if (ui::ScopedPanel::Scope scope = panel.begin(title.c_str(), ImGuiWindowFlags_NoFocusOnAppearing)) {
		browser(_state, ImGui::GetFrameHeightWithSpacing() * 2, true);
		action(_state, true);
	}
}

} // namespace voxedit
