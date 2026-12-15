/**
 * @file
 */

#include "color/ColorUtil.h"
#include "core/TraceScoped.h"
#include "SceneGraphPanel.h"
#include "DragAndDropPayload.h"
#include "command/CommandHandler.h"
#include "core/Log.h"
#include "core/Optional.h"
#include "core/StringUtil.h"
#include "image/Image.h"
#include "io/BufferedReadWriteStream.h"
#include "io/File.h"
#include "io/Filesystem.h"
#include "io/FormatDescription.h"
#include "io/MemoryReadStream.h"
#include "scenegraph/SceneGraphNode.h"
#include "scenegraph/SceneGraphNodeData.h"
#include "scenegraph/SceneGraphNodeParticleEmitter.h"
#include "scenegraph/SceneGraphNodeType.h"
#include "voxel/RawVolume.h"
#include "ui/IMGUIApp.h"
#include "ui/IMGUIEx.h"
#include "ui/ScopedPanel.h"
#include "ui/Style.h"
#include "ui/IconsLucide.h"
#include "ui/ScopedStyle.h"
#include "ui/Toolbar.h"
#include "voxedit-ui/SceneGraphUtil.h"
#include "voxedit-ui/WindowTitles.h"
#include "voxedit-util/Config.h"
#include "voxedit-util/ModelNodeSettings.h"
#include "voxedit-util/SceneManager.h"
#include "voxelformat/VolumeFormat.h"
#include "voxelrender/RenderUtil.h"
#include "voxelui/DragAndDropPayload.h"
#include "math/Vec4f.h"

namespace voxedit {

bool imageDataCombo(const scenegraph::SceneGraph &graph, const char *label, const char *preview,
					core::UUID &selected, bool allowNone, const core::UUID &exclude) {
	bool changed = false;
	if (!ImGui::BeginCombo(label, preview)) {
		return changed;
	}
	if (allowNone && ImGui::Selectable(_("None"), !selected.isValid())) {
		selected = core::UUID{};
		changed = true;
	}
	for (auto it = graph.begin(scenegraph::SceneGraphNodeType::Data); it != graph.end(); ++it) {
		const scenegraph::SceneGraphNodeData &node = scenegraph::toDataNode(*it);
		if (!node.imageDataFormat() || !node.hasBlobData() || node.uuid() == exclude) {
			continue;
		}
		core::String path = node.name();
		for (const auto *parent = graph.parentNode(node); parent && parent->id() != graph.root().id();
			 parent = graph.parentNode(*parent)) {
			path = parent->name() + "/" + path;
		}
		path += "##" + node.uuid().str();
		if (ImGui::Selectable(path.c_str(), node.uuid() == selected)) {
			selected = node.uuid();
			changed = true;
		}
		ImGui::SetItemTooltip("%s", node.uuid().str().c_str());
	}
	ImGui::EndCombo();
	return changed;
}

static void commandNodeMenu(const char *icon, const char *title, const char *command, int nodeId,
							bool enabled, command::CommandExecutionListener *listener) {
	char cmd[64];
	core::String::formatBuf(cmd, sizeof(cmd), "%s %i", command, nodeId);
	ImGui::CommandIconMenuItem(icon, title, cmd, enabled, listener);
}

void SceneGraphPanel::prepareNewModelNode(const scenegraph::SceneGraph &sceneGraph, int nodeId,
										  ModelNodeSettings *modelNodeSettings) {
	modelNodeSettings->palette.setValue(nullptr);
	scenegraph::SceneGraphNode &node = sceneGraph.node(nodeId);
	if (node.isModelNode()) {
		const voxel::Region &region = node.region();
		modelNodeSettings->position = region.getLowerCorner();
		modelNodeSettings->size = region.getDimensionsInVoxels();
		modelNodeSettings->palette.setValue(node.palette());
	}
	if (modelNodeSettings->name.empty()) {
		modelNodeSettings->name = node.name();
	}
	modelNodeSettings->parent = nodeId;
	_popupNewModelNode = true;
}

void SceneGraphPanel::contextMenu(video::Camera &camera, const scenegraph::SceneGraph &sceneGraph,
								  scenegraph::SceneGraphNode &node, ModelNodeSettings *modelNodeSettings,
								  command::CommandExecutionListener &listener) {
	const int nodeId = node.id();
	char contextMenuId[64];
	core::String::formatBuf(contextMenuId, sizeof(contextMenuId), "Edit##context-node-%i", nodeId);
	if (ImGui::BeginPopupContextItem(contextMenuId)) {
		const int validModels = (int)sceneGraph.size();
		scenegraph::SceneGraphNodeType nodeType = node.type();

		// don't access node data below this - the commands that are executed here can make the node reference invalid

		ImGui::CommandIconMenuItem(ICON_LC_TERMINAL, _("Rename"), "toggle ve_popuprenamenode", true, &listener);
		commandNodeMenu(ICON_LC_EYE, _("Show all"), "nodeshowallchildren", nodeId, true, &listener);
		commandNodeMenu(ICON_LC_EYE_OFF, _("Hide all"), "nodehideallchildren", nodeId, true, &listener);
		commandNodeMenu(ICON_LC_EYE_OFF, _("Hide others"), "nodehideothers", nodeId, validModels > 1, &listener);
		ImGui::CommandIconMenuItem(ICON_LC_LOCK, _("Lock all"), "modellockall", true, &listener);
		ImGui::CommandIconMenuItem(ICON_LC_LOCK_OPEN, _("Unlock all"), "modelunlockall", true, &listener);
		commandNodeMenu(ICON_LC_COPY, _("Duplicate"), "nodeduplicate", nodeId, true, &listener);
		commandNodeMenu(ICON_LC_TRASH, _("Delete"), "nodedelete", nodeId, true, &listener);
		commandNodeMenu(ICON_LC_MOVE, _("Bake transform"), "nodebaketransform", nodeId, true, &listener);

		if (nodeType == scenegraph::SceneGraphNodeType::Model) {
			commandNodeMenu(ICON_LC_COPY, _("Create reference"), "modelref", nodeId, true, &listener);
			const int prevNode = sceneGraph.prevModelNode(nodeId);
			commandNodeMenu(ICON_LC_GROUP, _("Merge"), "modelmerge", nodeId, prevNode != InvalidNodeId, &listener);
			ImGui::CommandIconMenuItem(ICON_LC_COPY, _("Use as stamp"), "stampbrushusenode", true, &listener);
			ImGui::CommandIconMenuItem(ICON_LC_GROUP, _("Merge all"), "modelmergeall", validModels > 1, &listener);
			ImGui::CommandIconMenuItem(ICON_LC_GROUP, _("Merge visible"), "modelmergevisible", validModels > 1, &listener);
			ImGui::CommandIconMenuItem(ICON_LC_GROUP, _("Merge locked"), "modelmergelocked", validModels > 1, &listener);
			ImGui::CommandIconMenuItem(ICON_LC_SHRINK, _("Center origin"), "center_origin", true, &listener);
			ImGui::CommandIconMenuItem(ICON_LC_SHRINK, _("Center reference"), "center_referenceposition", true, &listener);
			if (ImGui::IconMenuItem(ICON_LC_EXPAND, _("Resize"))) {
				const voxel::Region &region = node.region();
				_resizeNodeId = nodeId;
				_resizeMins = region.getLowerCorner();
				_resizeMaxs = region.getUpperCorner();
				_popupResizeNode = true;
			}
			if (ImGui::IconMenuItem(ICON_LC_SCALING, _("Rescale content"))) {
				_rescaleNodeId = nodeId;
				const voxel::Region &region = node.region();
				_rescaleTargetSize = region.getDimensionsInVoxels();
				_popupRescaleNode = true;
			}
			commandNodeMenu(ICON_LC_SAVE, _("Save"), "modelsave", nodeId, true, &listener);
		} else if (nodeType == scenegraph::SceneGraphNodeType::ModelReference) {
			ImGui::CommandIconMenuItem(ICON_LC_CODESANDBOX, _("Convert to model"), "modelunref", true, &listener);
		} else if (nodeType == scenegraph::SceneGraphNodeType::Camera) {
			commandNodeMenu(ICON_LC_CAMERA, _("Use this camera"), "camera_activate", nodeId, true, &listener);
		}
		ImGui::CommandIconMenuItem(ICON_LC_SAVE, _("Save all"), "modelssave", validModels > 1, &listener);

		if (ImGui::IconMenuItem(ICON_LC_SQUARE_PLUS, _("Add new model"))) {
			prepareNewModelNode(sceneGraph, nodeId, modelNodeSettings);
		}
		if (ImGui::IconMenuItem(ICON_LC_SQUARE_PLUS, _("Add new group"))) {
			scenegraph::SceneGraphNode groupNode(scenegraph::SceneGraphNodeType::Group);
			groupNode.setName("new group");
			_sceneMgr->moveNodeToSceneGraph(groupNode, nodeId);
		}
		if (ImGui::IconMenuItem(ICON_LC_SQUARE_PLUS, _("Add new camera"))) {
			scenegraph::SceneGraphNodeCamera cameraNode = voxelrender::toCameraNode(camera);
			_sceneMgr->moveNodeToSceneGraph(cameraNode);
		}
		if (ImGui::IconMenuItem(ICON_LC_SQUARE_PLUS, _("Add new point"))) {
			scenegraph::SceneGraphNode pointNode(scenegraph::SceneGraphNodeType::Point);
			pointNode.setName("new point");
			scenegraph::SceneGraphTransform transform;
			transform.setLocalTranslation(_sceneMgr->referencePosition());
			scenegraph::KeyFrameIndex keyFrameIdx = 0;
			pointNode.setTransform(keyFrameIdx, transform);
			_sceneMgr->moveNodeToSceneGraph(pointNode, nodeId);
		}
		if (ImGui::IconMenuItem(ICON_LC_SPARKLES, _("Add new particle emitter node"))) {
			scenegraph::SceneGraphNodeParticleEmitter emitter;
			emitter.setName(_("Particle emitter"));
			emitter.transform().setLocalTranslation(_sceneMgr->referencePosition());
			_sceneMgr->moveNodeToSceneGraph(emitter, nodeId);
		}
		commandNodeMenu(ICON_LC_LIGHTBULB, _("Add new light"), "lightadd point", nodeId, true, &listener);
		if (ImGui::IconMenuItem(ICON_LC_FILE_BOX, _("Add new Data node"), nullptr, false, !_sceneMgr->isLocked())) {
			scenegraph::SceneGraphNodeData data;
			const char *baseName = _("Data");
			core::String name = baseName;
			for (int suffix = 2; sceneGraph.findNodeByName(name); ++suffix) {
				name = core::String::format("%s %d", baseName, suffix);
			}
			data.setName(name);
			data.setProperty(scenegraph::PropMimetype, "application/octet-stream");
			const int added = _sceneMgr->moveNodeToSceneGraph(data, sceneGraph.root().id());
			if (added != InvalidNodeId) {
				_sceneMgr->nodeActivate(sceneGraph.uuid(added));
			}
		}
		if (ImGui::IconMenuItem(ICON_LC_FILE_PLUS, _("Import Data from file"), nullptr, false, !_sceneMgr->isLocked())) {
			importData();
		}
		ImGui::EndPopup();
	}
}

void SceneGraphPanel::importData() {
	const core::UUID root = _sceneMgr->sceneGraph().root().uuid();
	_dataImportError.clear();
	_app->openDialog([this, root](const core::String &path, const io::FormatDescription *) {
		const scenegraph::SceneGraph &graph = _sceneMgr->sceneGraph();
		if (graph.root().uuid() != root || _sceneMgr->isLocked()) {
			_dataImportError = _("The scene changed or is locked.");
			return;
		}
		const io::FilePtr file = _app->filesystem()->open(path, io::FileMode::SysRead);
		const long length = file->length();
		if (length <= 0 || (size_t)length > scenegraph::SceneGraphNodeData::MaxBlobBytes) {
			_dataImportError = _("Choose a readable, non-empty file up to 1 MiB.");
			return;
		}
		scenegraph::BlobData bytes((size_t)length + 1);
		if (file->read(bytes.data(), (int)bytes.size()) != length) {
			_dataImportError = _("Could not read the file.");
			return;
		}
		bytes.resize((size_t)length);
		io::MemoryReadStream stream(bytes.data(), bytes.size());
		const uint32_t magic = io::loadMagic(stream);
		const io::FormatDescription *formats[] = {io::format::images(), io::format::lua(), voxelformat::voxelFormats(),
												  io::format::videos(), io::format::fonts()};
		const io::FormatDescription *format = io::getDescription(path, magic, io::format::audio());
		if (format == io::format::audio() &&
			(bytes.size() < 12 || core_memcmp(bytes.data(), "RIFF", 4) != 0 ||
			 core_memcmp(bytes.data() + 8, "WAVE", 4) != 0)) {
			_dataImportError = _("The file does not have a WAV header.");
			return;
		}
		if (!format && io::isA(path, io::format::audio())) {
			_dataImportError = _("The file does not have an Ogg header.");
			return;
		}
		for (const io::FormatDescription *descriptions : formats) {
			if (format) {
				break;
			}
			format = io::getDescription(path, magic, descriptions);
		}
		const bool lua = format == io::format::lua();
		if (lua && core::String((const char *)bytes.data(), bytes.size()).size() != bytes.size()) {
			_dataImportError = _("Lua source contains a NUL byte.");
			return;
		}
		const core::String name = lua ? core::string::extractFilename(path) :
									   core::string::extractFilenameWithExtension(path);
		bool ambiguous;
		if (name.empty() || graph.rootDataNode(name, &ambiguous) || ambiguous) {
			_dataImportError = _("Data nodes at the scene root need a unique name.");
			return;
		}
		scenegraph::SceneGraphNodeData node;
		node.setName(name);
		node.setProperty(scenegraph::PropMimetype, format ? format->mimeType() : "application/octet-stream");
		if (lua) {
			node.setProperty(scenegraph::PropRole, "scene-module");
		}
		node.setBlobData(core::make_shared<scenegraph::BlobData>(core::move(bytes)));
		const int id = _sceneMgr->moveNodeToSceneGraph(node, graph.root().id());
		if (id == InvalidNodeId) {
			_dataImportError = _("Could not add the Data node.");
			return;
		}
		_sceneMgr->nodeActivate(graph.uuid(id));
	}, {});
}

bool SceneGraphPanel::loadLuaSource(const scenegraph::SceneGraphNodeData &node) {
	const auto &blob = node.blobData();
	const core::String source = blob ? core::String((const char *)blob->data(), blob->size()) : core::String::Empty;
	if (blob && source.size() != blob->size()) {
		return false;
	}
	_luaEditor.setText(source);
	_savedLuaText = _luaEditor.text();
	_luaBlob = blob;
	_luaEditor.setError("");
	return true;
}

void SceneGraphPanel::openLuaEditor(const scenegraph::SceneGraphNodeData &node) {
	if (_luaEditor.isOpen()) {
		_focusLuaEditor = true;
		if (_luaNode == node.uuid()) {
			return;
		}
		if (_luaEditor.text() != _savedLuaText) {
			_luaEditor.setError(_("Save or close this script before opening another."));
			return;
		}
	}
	if (!loadLuaSource(node)) {
		Log::error("Lua Data node %s contains a NUL byte", node.name().c_str());
		return;
	}
	_luaNode = node.uuid();
	_luaEditor.open();
	_focusLuaEditor = true;
}

void SceneGraphPanel::updateLuaEditor() {
	if (!_luaEditor.isOpen()) {
		_luaBlob.release();
		_savedLuaText.clear();
		return;
	}
	const scenegraph::SceneGraphNodeData *node = scenegraph::toDataNode(_sceneMgr->sceneGraphNodeByUUID(_luaNode));
	if (node && !node->isLuaDataNode()) {
		node = nullptr;
	}
	if (_focusLuaEditor) {
		ImGui::SetNextWindowFocus();
		_focusLuaEditor = false;
	}
	const char *name = node ? node->name().c_str() : _("Missing node");
	const core::String title = core::String::format(ICON_LC_FILE_CODE " %s: %s###dataLuaEditor", _("Lua Data"), name);
	ui::ScriptEditorCallbacks callbacks;
	callbacks.saveTooltip = _("Store Lua source in this Data node");
	callbacks.onReload = [&]() {
		if (!node || !loadLuaSource(*node)) {
			_luaEditor.setError(_("Could not reload Lua source from this Data node."));
		}
	};
	callbacks.onSave = [&](const core::String &text) {
		if (!node || node->blobData() != _luaBlob) {
			_luaEditor.setError(_("This Data node changed. Reload before saving."));
			return;
		}
		if (text != _savedLuaText) {
			if (!_sceneMgr->nodeSetLuaData(_luaNode, text)) {
				_luaEditor.setError(_("Could not save Lua source. Check the node lock and the 1 MiB size limit."));
				return;
			}
			_luaBlob = node->blobData();
			_savedLuaText = text;
		}
		_luaEditor.setError("");
	};
	_luaEditor.update(title.c_str(), "##dataLuaSource", callbacks);
}

void SceneGraphPanel::updateImagePreview() {
	const scenegraph::SceneGraphNodeData *node =
		_imagePreviewOpen ? scenegraph::toDataNode(_sceneMgr->sceneGraphNodeByUUID(_imageNode)) : nullptr;
	const io::FormatDescription *format = node ? node->imageDataFormat() : nullptr;
	if (!format) {
		_imagePreviewOpen = false;
		_imageFormat = nullptr;
		_imageTexture.release();
		_imageBlob.release();
		return;
	}
	const auto &blob = node->blobData();
	if (_imageFormat != format || _imageBlob != blob) {
		_imageTexture.release();
		_imageFormat = format;
		_imageBlob = blob;
		if (blob && blob->size() <= scenegraph::SceneGraphNodeData::MaxBlobBytes) {
			const core::String filename = "preview" + format->mainExtension(true);
			const image::ImagePtr image =
				image::loadImageLimited(filename, blob->data(), (int)blob->size(), image::MaxEmbeddedImageDimension);
			if (image) {
				_imageTexture = video::createTextureFromImage(image);
			}
		}
	}
	if (_focusImagePreview) {
		ImGui::SetNextWindowFocus();
		_focusImagePreview = false;
	}
	ImGui::SetNextWindowSize(ImVec2(ImGui::Size(30.0f), ImGui::Size(22.0f)), ImGuiCond_FirstUseEver);
	const core::String title =
		core::String::format(ICON_LC_FILE_IMAGE " %s: %s###dataImagePreview", _("Image Data"), node->name().c_str());
	if (ImGui::Begin(title.c_str(), &_imagePreviewOpen)) {
		core::UUID sourceUUID;
		const auto &graph = _sceneMgr->sceneGraph();
		ImGui::BeginDisabled(node->locked() || _sceneMgr->isLocked());
		if (imageDataCombo(graph, _("Copy image from"), _("Select an image"), sourceUUID, false, _imageNode)) {
			const scenegraph::SceneGraphNodeData &source = scenegraph::toDataNode(graph.node(sourceUUID));
			_imageEditError = _sceneMgr->nodeSetImageData(_imageNode, *source.imageDataFormat(), source.blobData())
								  ? "" : _("Could not replace the image.");
		}
		ImGui::EndDisabled();
		if (!_imageEditError.empty()) {
			ImGui::TextWrapped("%s", _imageEditError.c_str());
		}
		if (_imageTexture) {
			const float width = (float)_imageTexture->width();
			const float height = (float)_imageTexture->height();
			const ImVec2 avail = ImGui::GetContentRegionAvail();
			if (avail.x > 0.0f && avail.y > 0.0f && width > 0.0f && height > 0.0f) {
				const float scale = core_min(avail.x / width, avail.y / height);
				ImGui::Image(_imageTexture->handle(), ImVec2(width * scale, height * scale));
			}
		} else {
			ImGui::TextWrapped(_("Could not preview the image. Maximum size is %d pixels per side."),
							   image::MaxEmbeddedImageDimension);
		}
	}
	ImGui::End();
}

// see filterTypes array
bool SceneGraphPanel::isFiltered(const scenegraph::SceneGraphNode &node) const {
	if (_filterType != scenegraph::SceneGraphNodeType::All) {
		if (_filterType == scenegraph::SceneGraphNodeType::Model && !node.isModelNode()) {
			return true;
		}
		if (_filterType == scenegraph::SceneGraphNodeType::Group && !node.isGroupNode()) {
			return true;
		}
		if (_filterType == scenegraph::SceneGraphNodeType::Camera && !node.isCameraNode()) {
			return true;
		}
		if (_filterType == scenegraph::SceneGraphNodeType::ModelReference && !node.isReferenceNode()) {
			return true;
		}
		if (_filterType == scenegraph::SceneGraphNodeType::ParticleEmitter && !node.isParticleEmitterNode()) {
			return true;
		}
		if (_filterType == scenegraph::SceneGraphNodeType::Data && !node.isDataNode()) {
			return true;
		}
		if (_filterType == scenegraph::SceneGraphNodeType::Point && !node.isPointNode()) {
			return true;
		}
		if (_filterType == scenegraph::SceneGraphNodeType::Light && !node.isLightNode()) {
			return true;
		}
	}
	if (!_filterName.empty() && !core::string::icontains(node.name(), _filterName)) {
		return true;
	}

	return false;
}

void SceneGraphPanel::renderNode(video::Camera &camera, const scenegraph::SceneGraph &sceneGraph,
								 const DisplayNode &displayNode, ModelNodeSettings *modelNodeSettings,
								 command::CommandExecutionListener &listener, int referencedNodeId) {
	core_trace_scoped(RenderNode);
	const int nodeId = displayNode.nodeId;
	if (!sceneGraph.hasNode(nodeId)) {
		// they might have been removed by a command or action on another node
		return;
	}
	scenegraph::SceneGraphNode &node = sceneGraph.node(nodeId);
	const core::String nodeUUIDStr = node.uuid().str();
	const int activeNode = sceneGraph.activeNode();
	const bool referenceNode = node.referenceUUID() == sceneGraph.activeNodeUUID();
	const bool referencedNode = referencedNodeId == nodeId;
	const bool referenceHighlight = referenceNode || referencedNode;

	ImGui::TableNextRow();
	char idbuf[80];
	int l = core::String::formatBuf(idbuf, sizeof(idbuf), "##%sX", nodeUUIDStr.c_str());
	{ // column 1
		ImGui::TableNextColumn();
		bool visible = node.visible();
		{
			ui::ScopedStyle style;
			ImGui::BeginDisabled(_hideInactive->boolVal());
			idbuf[l - 1] = 'v';
			if (ImGui::Checkbox(idbuf, &visible)) {
				command::executeCommands("nodetogglevisible " + nodeUUIDStr, &listener);
			}
			ImGui::EndDisabled();
		}
		if (_hideInactive->boolVal()) {
			ImGui::TooltipTextUnformatted(_("Disabled because inactive nodes are hidden and the active node is always visible"));
		}
	}
	{ // column 2
		ImGui::TableNextColumn();
		bool locked = node.locked();
		idbuf[l - 1] = 'l';
		if (ImGui::Checkbox(idbuf, &locked)) {
			command::executeCommands("nodetogglelock " + nodeUUIDStr, &listener);
		}
	}
	{ // column 3
		ImGui::TableNextColumn();
		const color::RGBA color = node.color();
		const ImVec4 colvec((float)color.r / 255.0f, (float)color.g / 255.0f, (float)color.b / 255.0f,
							(float)color.a / 255.0f);
		idbuf[l - 1] = 'c';
		char popupId[80];
		core::String::formatBuf(popupId, sizeof(popupId), "##nodecolor%s", nodeUUIDStr.c_str());
		if (ImGui::ColorButton(idbuf, colvec, ImGuiColorEditFlags_NoTooltip | ImGuiColorEditFlags_NoDragDrop)) {
			ImGui::OpenPopup(popupId);
		}
		if (ImGui::BeginPopup(popupId)) {
			math::Vec4f editCol = color::fromRGBA(color);
			if (ImGui::ColorPicker4("##picker", math::value_ptr(editCol),
									ImGuiColorEditFlags_NoSidePreview | ImGuiColorEditFlags_NoSmallPreview)) {
				node.setColor(color::getRGBA(editCol));
			}
			ImGui::EndPopup();
		}
	}
	{ // column 4
		ImGui::TableNextColumn();

		const scenegraph::SceneGraphNodeData *data = scenegraph::toDataNode(&node);
		const bool luaData = data && data->isLuaDataNode();
		const bool imageData = data && data->imageDataFormat();
		const bool audioData = data && data->audioDataFormat();
		const char *icon = luaData ? ICON_LC_FILE_CODE : imageData ? ICON_LC_FILE_IMAGE :
						   audioData ? ICON_LC_FILE_AUDIO : nodeIcon(node.type());
		char name[256];
		core::String::formatBuf(name, sizeof(name), "%s##%s", node.name().c_str(), nodeUUIDStr.c_str());
		const bool selected = nodeId == activeNode;
		ImGuiTreeNodeFlags treeFlags = ImGuiTreeNodeFlags_SpanFullWidth | ImGuiTreeNodeFlags_NoTreePushOnOpen;
		if (node.isLeaf()) {
			treeFlags |= ImGuiTreeNodeFlags_Leaf;
		} else {
			treeFlags |= ImGuiTreeNodeFlags_OpenOnDoubleClick | ImGuiTreeNodeFlags_OpenOnArrow;
		}
		if (selected) {
			treeFlags |= ImGuiTreeNodeFlags_Selected;
		}

		const float indent = (float)displayNode.depth * ImGui::GetStyle().IndentSpacing;
		if (displayNode.depth > 0) {
			ImGui::Indent(indent);
		}

		bool isOpen = !_collapsedNodes.has(node.uuid());
		ImGui::SetNextItemOpen(isOpen);

		{
			ui::ScopedStyle refStyle;
			if (referenceHighlight) {
				refStyle.darker(ImGuiCol_Text);
			} else if (node.locked()) {
				refStyle.setColor(ImGuiCol_Text, ImVec4(style::color(style::ColorLockedNode)));
			}

			bool visible = ImGui::IconTreeNodeEx(icon, name, treeFlags);
			if (!node.isLeaf()) {
				if (visible != isOpen) {
					if (visible)
						_collapsedNodes.remove(node.uuid());
					else
						_collapsedNodes.insert(node.uuid());
					_displayListDirty = true;
				}
			}
		}
		if (displayNode.depth > 0) {
			ImGui::Unindent(indent);
		}

		if ((luaData || imageData || audioData) && ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
			if (_sceneMgr->nodeActivate(node.uuid())) {
				_lastActivedNodeUUID = node.uuid();
				if (luaData) {
					openLuaEditor(*data);
				} else if (audioData) {
					_audioEditor.open(*_sceneMgr.get(), node.uuid());
				} else {
					_imageNode = node.uuid();
					_imagePreviewOpen = true;
					_focusImagePreview = true;
					_imageEditError.clear();
				}
			}
		}

		if (_scrollToActiveNode && nodeId == activeNode) {
			ImGui::SetScrollHereY();
			_scrollToActiveNode = false;
		}

		if (nodeId != sceneGraph.root().id()) {
			if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceAllowNullID)) {
				ImGui::TextUnformatted(name);
				const core::UUID sourceNodeUUID = node.uuid();
				ImGui::SetDragDropPayload(dragdrop::SceneNodePayload, (const void *)&sourceNodeUUID, sizeof(core::UUID),
										  ImGuiCond_Always);
				ImGui::EndDragDropSource();
			}
		}
		if (ImGui::BeginDragDropTarget()) {
			if (const ImGuiPayload *payload = ImGui::AcceptDragDropPayload(dragdrop::SceneNodePayload)) {
				_dragDropSourceNodeUUID = *(const core::UUID *)payload->Data;
				_dragDropTargetNodeUUID = node.uuid();
				_popupDragAndDrop = true;
			}
			if (data && !node.locked() && !_sceneMgr->isLocked() &&
				(imageData || (!node.hasBlobData() && !luaData))) {
				if (const image::ImagePtr image = voxelui::dragdrop::acceptImagePayload()) {
					io::BufferedReadWriteStream png;
					const bool encoded = image->width() <= image::MaxEmbeddedImageDimension &&
										 image->height() <= image::MaxEmbeddedImageDimension && image->writePNG(png);
					if (encoded && png.size() > 0 && png.size() <= (int64_t)scenegraph::SceneGraphNodeData::MaxBlobBytes) {
						auto bytes = core::make_shared<scenegraph::BlobData>((size_t)png.size());
						core_memcpy(bytes->data(), png.getBuffer(), bytes->size());
						_dataImportError.clear();
						if (!_sceneMgr->nodeSetImageData(node.uuid(), io::format::png(), bytes)) {
							_dataImportError = _("Could not replace the image.");
						}
					} else {
						_dataImportError = _("Could not replace the image. PNG data must fit in 1 MiB.");
					}
				}
			}
			ImGui::EndDragDropTarget();
		}
		contextMenu(camera, sceneGraph, node, modelNodeSettings, listener);
		if (ImGui::IsItemActivated()) {
			_sceneMgr->nodeActivate(node.uuid());
			_lastActivedNodeUUID = node.uuid();
		}
		if (referenceNode) {
			ImGui::TooltipTextUnformatted(_("Reference Node"));
		} else if (referencedNode) {
			ImGui::TooltipTextUnformatted(_("Reference Target Node"));
		}
	}
	{ // column 5
		ImGui::TableNextColumn();
		core::String::formatBuf(idbuf, sizeof(idbuf), ICON_LC_TRASH"##delete-node-%s", nodeUUIDStr.c_str());
		if (ImGui::Button(idbuf)) {
			_sceneMgr->nodeRemove(node.uuid(), false);
		}
		ImGui::TooltipTextUnformatted(_("Delete this model"));
	}
}

bool SceneGraphPanel::init() {
	_animationSpeedVar = core::getVar(cfg::VoxEditAnimationSpeed);
	_hideInactive = core::getVar(cfg::VoxEditHideInactive);
	scenegraph::SceneGraph &sceneGraph = _sceneMgr->sceneGraph();
	_lastActivedNodeUUID = sceneGraph.activeNodeUUID();
	return true;
}

void SceneGraphPanel::shutdown() {
	_audioEditor.close(*_sceneMgr.get());
	_imageTexture.release();
	_imageBlob.release();
}

void SceneGraphPanel::rebuildDisplayList(const scenegraph::SceneGraph &sceneGraph, int nodeId, int depth) {
	core_trace_scoped(RebuildDisplayList);
	const auto &node = sceneGraph.node(nodeId);
	bool filtered = isFiltered(node);
	bool expanded = !_collapsedNodes.has(node.uuid());

	if (!filtered) {
		_displayNodes.emplace_back(nodeId, depth, !node.isLeaf());
	}

	if ((!filtered && expanded) || filtered) {
		for (const core::UUID &childUUID : node.children()) {
			const scenegraph::SceneGraphNode *child = sceneGraph.findNodeByUUID(childUUID);
			if (child != nullptr) {
				rebuildDisplayList(sceneGraph, child->id(), depth + 1);
			}
		}
	}
}

void SceneGraphPanel::ensureDisplayList(const scenegraph::SceneGraph &sceneGraph) {
	const size_t nodeCount = sceneGraph.nodeSize();
	if (!_displayListDirty && nodeCount == _cachedNodeCount && _filterName == _cachedFilterName &&
		_filterType == _cachedFilterType) {
		return;
	}
	_displayNodes.clear();
	_displayNodes.reserve(nodeCount);
	rebuildDisplayList(sceneGraph, sceneGraph.root().id(), 0);
	_cachedNodeCount = nodeCount;
	_cachedFilterName = _filterName;
	_cachedFilterType = _filterType;
	_displayListDirty = false;
}

void SceneGraphPanel::makeVisible(const scenegraph::SceneGraph &sceneGraph, const scenegraph::SceneGraphNode &node) {
	const scenegraph::SceneGraphNode *parent = sceneGraph.parentNode(node);
	while (parent != nullptr) {
		_collapsedNodes.remove(parent->uuid());
		parent = sceneGraph.parentNode(*parent);
	}
	_displayListDirty = true;
}

void SceneGraphPanel::update(video::Camera& camera, const char *id, ModelNodeSettings* modelNodeSettings, command::CommandExecutionListener &listener) {
	core_trace_scoped(SceneGraphPanel);
	_hasFocus = false;

	// TODO handle dragdrop::ModelPayload with the correct parent node

	static ui::ScopedPanel panel(cfg::VoxEditShowScene);
	if (panel.isOpen()) {
		if (ui::ScopedPanel::Scope scope =
				panel.begin(makeTitle(ICON_LC_WORKFLOW, _("Scene"), id).c_str(), ImGuiWindowFlags_NoFocusOnAppearing)) {
			_hasFocus = ImGui::IsWindowHovered();
			const scenegraph::SceneGraph &sceneGraph = _sceneMgr->sceneGraph();
			const bool onlyOneModel = sceneGraph.size(scenegraph::SceneGraphNodeType::Model) <= 1;
			ui::Toolbar toolbar("toolbar");

			toolbar.button(ICON_LC_SQUARE_PLUS, _("Add a new model node"), [&sceneGraph, this, modelNodeSettings]() {
				prepareNewModelNode(sceneGraph, sceneGraph.activeNode(), modelNodeSettings);
			});

			toolbar.button(ICON_LC_BOX, _("Toggle add node by face in scene view"), [this]() {
				_sceneMgr->toggleAddNodeMode();
			});

			toolbar.button(ICON_LC_GROUP, _("Add a new group"), [&sceneGraph, this]() {
				scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Group);
			node.setName("new group");
			_sceneMgr->moveNodeToSceneGraph(node, sceneGraph.activeNode());
		});

		toolbar.button(ICON_LC_TRASH, _("Remove the active node with all its children"), [&sceneGraph, this]() {
			_sceneMgr->nodeRemove(sceneGraph.activeNodeUUID(), true);
		});

		toolbar.button([onlyOneModel, &listener, this](const ImVec2 &buttonSize) {
			if (ImGui::DisabledButton(ICON_LC_PLAY, onlyOneModel, buttonSize)) {
				if (_sceneMgr->frameAnimationActive()) {
					command::executeCommands("animate 0", &listener);
				} else {
					const core::String &cmd = core::String::format("animate %f", _animationSpeedVar->floatVal());
					command::executeCommands(cmd.c_str(), &listener);
				}
			}
			ImGui::TooltipCommand("animate");
		});
		toolbar.commandButton(ICON_LC_EYE, "showall");
		toolbar.commandButton(ICON_LC_EYE_OFF, "hideall");
		toolbar.commandButton(ICON_LC_LIGHTBULB, "lightadd");
		toolbar.end();

		if (!_dataImportError.empty()) {
			ImGui::TextWrapped("%s", _dataImportError.c_str());
		}

		if (sceneGraph.nodes().size() > 10) {
			ImGui::SetNextItemWidth(ImGui::Size(12.0f));
			ImGui::InputText(_("Filter"), &_filterName);
			ImGui::SameLine();
			const scenegraph::SceneGraphNodeType filterTypes[] = {scenegraph::SceneGraphNodeType::All,
																  scenegraph::SceneGraphNodeType::Model,
																  scenegraph::SceneGraphNodeType::Group,
																  scenegraph::SceneGraphNodeType::Camera,
																  scenegraph::SceneGraphNodeType::ModelReference,
																  scenegraph::SceneGraphNodeType::Point,
																  scenegraph::SceneGraphNodeType::ParticleEmitter,
																  scenegraph::SceneGraphNodeType::Light,
																  scenegraph::SceneGraphNodeType::Data};
			const float modeMaxWidth = ImGui::CalcComboWidth(_(scenegraph::SceneGraphNodeTypeStr[(int)_filterType]));
			ImGui::SetNextItemWidth(modeMaxWidth);
			if (ImGui::BeginCombo("##filtertype", _(scenegraph::SceneGraphNodeTypeStr[(int)_filterType]))) {
				for (int i = 0; i < lengthof(filterTypes); i++) {
					const bool selected = filterTypes[i] == _filterType;
					if (ImGui::Selectable(_(scenegraph::SceneGraphNodeTypeStr[(int)filterTypes[i]]), selected)) {
						_filterType = filterTypes[i];
					}
					if (selected) {
						ImGui::SetItemDefaultFocus();
					}
				}
				ImGui::EndCombo();
			}
		} else {
			if (!_filterName.empty() || _filterType != scenegraph::SceneGraphNodeType::All) {
				_filterName = "";
				_filterType = scenegraph::SceneGraphNodeType::All;
			}
		}

		static const uint32_t tableFlags = ImGuiTableFlags_Reorderable | ImGuiTableFlags_Resizable |
										   ImGuiTableFlags_ScrollX | ImGuiTableFlags_ScrollY |
										   ImGuiTableFlags_BordersInner | ImGuiTableFlags_RowBg |
										   ImGuiTableFlags_NoSavedSettings;
		if (ImGui::BeginTable("##nodelist", 5, tableFlags)) {
			const uint32_t colFlags = ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_NoResize |
									  ImGuiTableColumnFlags_NoReorder | ImGuiTableColumnFlags_NoHide;

			ImGui::TableSetupScrollFreeze(0, 1);
			// TODO: UI: this space is here to align the icon a little bit - maybe there is a better way to do this
			ImGui::TableSetupColumn(" " ICON_LC_EYE "##visiblenode", colFlags);
			ImGui::TableSetupColumn(" " ICON_LC_LOCK "##lockednode", colFlags);
			ImGui::TableSetupColumn("##nodecolor", colFlags);
			ImGui::TableSetupColumn(_("Name"), ImGuiTableColumnFlags_WidthStretch);
			ImGui::TableSetupColumn("##nodedelete", colFlags);
			ImGui::TableHeadersRow();

			int referencedNode = InvalidNodeId;
			const scenegraph::SceneGraphNode &activeNode = sceneGraph.node(sceneGraph.activeNodeUUID());
			if (activeNode.type() == scenegraph::SceneGraphNodeType::ModelReference) {
				const scenegraph::SceneGraphNode *referenced = sceneGraph.findNodeByUUID(activeNode.referenceUUID());
				if (referenced != nullptr) {
					referencedNode = referenced->id();
				}
			}

			if (_lastActivedNodeUUID != sceneGraph.activeNodeUUID()) {
				_lastActivedNodeUUID = sceneGraph.activeNodeUUID();
				_scrollToActiveNode = true;
				makeVisible(sceneGraph, activeNode);
			}

			ensureDisplayList(sceneGraph);

			ImGuiListClipper clipper;
			clipper.Begin((int)_displayNodes.size());
			if (_scrollToActiveNode) {
				const int activeNodeId = sceneGraph.activeNode();
				for (int i = 0; i < (int)_displayNodes.size(); i++) {
					if (_displayNodes[i].nodeId == activeNodeId) {
						clipper.IncludeItemByIndex(i);
						break;
					}
				}
			}
			while (clipper.Step()) {
				for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++) {
					const DisplayNode &displayNode = _displayNodes[i];
					renderNode(camera, sceneGraph, displayNode, modelNodeSettings, listener, referencedNode);
				}
			}
			ImGui::EndTable();
		}
		}

		if (_popupDragAndDrop) {
			ImGui::OpenPopup(POPUP_TITLE_SCENEGRAPHDRAGANDDROP);
			_popupDragAndDrop = false;
		}
	}

	registerPopups();
	updateLuaEditor();
	updateImagePreview();
	_audioEditor.update(*_sceneMgr.get());
}

void SceneGraphPanel::registerPopups() {
	ImGuiWindowFlags popupFlags = ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoSavedSettings;
	if (ImGui::BeginPopup(POPUP_TITLE_SCENEGRAPHDRAGANDDROP, popupFlags)) {
		const scenegraph::SceneGraph &sceneGraph = _sceneMgr->sceneGraph();
		const scenegraph::SceneGraphNode *sourceNode = _sceneMgr->sceneGraphNodeByUUID(_dragDropSourceNodeUUID);
		const scenegraph::SceneGraphNode *targetNode = _sceneMgr->sceneGraphNodeByUUID(_dragDropTargetNodeUUID);

		const bool canChangeParent =
			sourceNode != nullptr && targetNode != nullptr &&
			sceneGraph.canChangeParent(*sourceNode, targetNode->id());
		if (sourceNode && targetNode) {
			if (sourceNode->isModelNode() && targetNode->isModelNode()) {
				if (ImGui::IconButton(ICON_LC_LINK, _("Merge onto"))) {
					_sceneMgr->mergeNodes(targetNode->uuid(), sourceNode->uuid());
					_displayListDirty = true;
					ImGui::CloseCurrentPopup();
				}
				ImGui::TooltipText(_("Merge %s onto %s"), sourceNode->name().c_str(), targetNode->name().c_str());
			}
		}
		if (canChangeParent) {
			scenegraph::NodeMoveFlag flags = scenegraph::NodeMoveFlag::None;
			if (ImGui::IconButton(ICON_LC_LIST_INDENT_INCREASE, C_("Scene graph panel node move", "Move below"))) {
				flags = scenegraph::NodeMoveFlag::UpdateTransform;
			}
			if (ImGui::IconButton(ICON_LC_LIST_INDENT_INCREASE, C_("Scene graph panel node move", "Move below but keep position"))) {
				flags = scenegraph::NodeMoveFlag::KeepWorldTransform;
			}
			if (flags != scenegraph::NodeMoveFlag::None) {
				if (!_sceneMgr->nodeMove(_dragDropSourceNodeUUID, _dragDropTargetNodeUUID, flags)) {
					Log::error("Failed to move node");
				}
				_displayListDirty = true;
				ImGui::CloseCurrentPopup();
			}
		}

		ImGui::EndPopup();
	}
}

bool SceneGraphPanel::hasFocus() const {
	return _hasFocus;
}

} // namespace voxedit
