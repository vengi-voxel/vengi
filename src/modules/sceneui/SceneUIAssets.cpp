/**
 * @file
 */

#include "SceneUIAssets.h"
#include "app/App.h"
#include "core/MD5.h"
#include "image/Image.h"
#include "io/BufferedReadWriteStream.h"
#include "io/Filesystem.h"
#include "palette/NormalPalette.h"
#include "palette/Palette.h"
#include "scenegraph/SceneGraph.h"
#include "scenegraph/SceneGraphImage.h"
#include "scenegraph/SceneGraphNodeData.h"
#include "ui/dearimgui/imgui.h"
#include "voxel/RawVolume.h"
#include "voxelformat/FormatThumbnail.h"
#include "voxelrender/ImageGenerator.h"

namespace sceneui {

static constexpr math::Vec2i ThumbnailSize(128, 128);
static constexpr int64_t MaxThumbnailVoxels = 16 * 1024 * 1024;
static constexpr size_t MaxThumbnails = 128;

static image::ImagePtr loadThumbnail(const scenegraph::SceneGraph &graph, const scenegraph::SceneGraphNode &root) {
	if (const scenegraph::SceneGraphNodeData *data = scenegraph::toDataNode(&root)) {
		return scenegraph::loadEmbeddedImage(*data);
	}
	scenegraph::SceneGraph preview;
	io::BufferedReadWriteStream signature;
	int64_t remainingVoxels = MaxThumbnailVoxels;
	bool valid = true;
	const auto addModel = [&](const scenegraph::SceneGraphNode &node) {
		if (!valid || !node.isAnyModelNode()) {
			return;
		}
		const voxel::RawVolume *volume = graph.resolveVolume(node);
		if (volume == nullptr) {
			return;
		}
		const voxel::Region &region = volume->region();
		const int64_t count = region.voxels();
		if (count <= 0 || count > remainingVoxels) {
			valid = false;
			return;
		}
		remainingVoxels -= count;
		scenegraph::SceneGraphNode model(scenegraph::SceneGraphNodeType::Model);
		if (volume->isSparse()) {
			model.setVolume(new voxel::RawVolume(volume));
		} else {
			model.setUnownedVolume(volume);
		}
		model.setPalette(graph.resolvePalette(node));
		const scenegraph::SceneGraphNode *source =
			node.isReferenceNode() ? graph.findNodeByUUID(node.referenceUUID()) : &node;
		if (source != nullptr && source->hasNormalPalette()) {
			model.setNormalPalette(source->normalPalette());
		}
		model.setVisible(true);
		model.setPivot(node.pivot());
		const math::Mat4f matrix = graph.transformForFrame(node, 0).worldMatrix();
		model.transform(0).setLocalMatrix(matrix);

		const uint8_t *data = model.volume()->data();
		if (data == nullptr) {
			valid = false;
			return;
		}
		const core::String hash = core::md5sum(data, (uint32_t)(count * sizeof(voxel::Voxel)));
		signature.writeString(hash, false);
		for (int axis = 0; axis < 3; ++axis) {
			signature.writeInt32(region.getLowerCorner()[axis]);
			signature.writeInt32(region.getUpperCorner()[axis]);
			signature.writeFloat(node.pivot()[axis]);
		}
		signature.write(math::value_ptr(matrix), sizeof(float) * 16);
		signature.writeUInt64(model.palette().hash());
		signature.writeUInt32(model.normalPalette().hash());
		valid = preview.emplace(core::move(model)) != InvalidNodeId;
	};
	addModel(root);
	graph.visitChildren(root.id(), true, addModel);
	if (!valid || preview.empty()) {
		return {};
	}

	const io::FilesystemPtr filesystem = io::filesystem();
	const core::String key = core::md5sum(signature.getBuffer(), (uint32_t)signature.size());
	const core::String cached = "cache/scene-thumbnails/v1-" + key + ".png";
	const core::String path = filesystem->homeWritePath(cached);
	if (!path.empty() && io::Filesystem::sysExists(path)) {
		const image::ImagePtr image = image::loadImage(filesystem->open(path, io::FileMode::SysRead));
		if (image && image->isLoaded() && image->width() == ThumbnailSize.x && image->height() == ThumbnailSize.y) {
			image->setName(cached);
			return image;
		}
	}

	preview.updateTransforms();
	voxelformat::ThumbnailContext context;
	context.outputSize = ThumbnailSize;
	context.clearColor = math::Vec4f(0.0f);
	context.cameraMode = "top";
	const image::ImagePtr image = voxelrender::volumeThumbnail(preview, context);
	if (!image || !image->isLoaded()) {
		return {};
	}
	image->setName(cached);
	io::BufferedReadWriteStream png;
	if (!path.empty() && image->writePNG(png)) {
		const core::String temporary = cached + "." + core::UUID::generate().str() + ".tmp";
		const core::String temporaryPath = filesystem->homeWritePath(temporary);
		if (!filesystem->homeWrite(temporary, png.getBuffer(), (size_t)png.size()) ||
			!io::Filesystem::sysRenamePath(temporaryPath, path)) {
			io::Filesystem::sysRemoveFile(temporaryPath);
		}
	}
	return image;
}

// The app rebuilds the atlas on DPI and language changes. Never cache raw font pointers.
ImFont *SceneUIAssets::Font::find() const {
	if (fontId != 0 && ImGui::GetCurrentContext()) {
		for (ImFont *font : ImGui::GetIO().Fonts->Fonts) {
			if (font->FontId == fontId && !font->Sources.empty() && font->Sources[0]->FontData == data->data()) {
				return font;
			}
		}
	}
	return nullptr;
}

void SceneUIAssets::Font::clear() {
	if (ImFont *font = find()) {
		ImGui::GetIO().Fonts->RemoveFont(font);
	}
	*this = Font{};
}

void SceneUIAssets::beginFrame(const scenegraph::SceneGraph &graph) {
	if (_keys.size() >= MaxThumbnails) {
		_textures.clear();
		_keys.clear();
	}
	for (Font &entry : _fonts) {
		if (entry.data && (!graph.hasNode(entry.nodeId) || graph.node(entry.nodeId).blobData() != entry.data)) {
			entry.clear();
		}
	}
	_loadedThisFrame = false;
}

void SceneUIAssets::clear() {
	for (Font &entry : _fonts) {
		entry.clear();
	}
	_textures.clear();
	_keys.clear();
}

ImFont *SceneUIAssets::font(const scenegraph::SceneGraph &graph, int nodeId) {
#ifdef IMGUI_ENABLE_FREETYPE
	// stb_truetype does not bounds-check untrusted font data.
	if (nodeId == InvalidNodeId || !graph.hasNode(nodeId)) {
		return nullptr;
	}
	const scenegraph::SceneGraphNodeData *node = scenegraph::toDataNode(&graph.node(nodeId));
	// AddFontFromMemoryTTF asserts on inputs of 100 bytes or less.
	if (!node || !node->fontDataFormat() || !node->hasBlobData() || node->blobData()->size() <= 100) {
		return nullptr;
	}
	Font *slot = nullptr;
	for (Font &entry : _fonts) {
		if (entry.data == node->blobData()) {
			ImFont *loaded = entry.find();
			if (loaded || entry.fontId == 0) {
				return loaded;
			}
			slot = &entry;
			break;
		}
		if (!entry.data) {
			slot = &entry;
		}
	}
	ImFontAtlas *atlas = ImGui::GetIO().Fonts;
	if (!slot || atlas->Locked) {
		return nullptr;
	}
	slot->data = node->blobData();
	slot->nodeId = nodeId;
	ImFontConfig config;
	config.FontDataOwnedByAtlas = false;
	ImFont *font = atlas->AddFontFromMemoryTTF((void *)slot->data->data(), (int)slot->data->size(), 0.0f, &config);
	slot->fontId = font ? font->FontId : 0;
	return font;
#else
	return nullptr;
#endif
}

video::TexturePtr SceneUIAssets::image(const scenegraph::SceneGraph &graph, int nodeId) {
	if (!graph.hasNode(nodeId)) {
		return {};
	}
	const scenegraph::SceneGraphNode &node = graph.node(nodeId);
	const auto entry = _keys.find(node.uuid());
	if (entry != _keys.end()) {
		return _textures.get(entry->value);
	}
	if (_loadedThisFrame) {
		return {};
	}
	_loadedThisFrame = true;
	const image::ImagePtr image = loadThumbnail(graph, node);
	if (!image) {
		_keys.put(node.uuid(), {});
		return {};
	}
	_keys.put(node.uuid(), image->name());
	return _textures.addImage(image);
}

} // namespace sceneui
