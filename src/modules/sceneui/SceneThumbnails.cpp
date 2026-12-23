/**
 * @file
 */

#include "SceneThumbnails.h"
#include "app/App.h"
#include "core/MD5.h"
#include "image/Image.h"
#include "io/BufferedReadWriteStream.h"
#include "io/Filesystem.h"
#include "io/FormatDescription.h"
#include "palette/NormalPalette.h"
#include "palette/Palette.h"
#include "scenegraph/SceneGraph.h"
#include "scenegraph/SceneGraphNodeData.h"
#include "voxel/RawVolume.h"
#include "voxelformat/FormatThumbnail.h"
#include "voxelrender/ImageGenerator.h"

namespace sceneui {

static constexpr math::Vec2i ThumbnailSize(128, 128);
static constexpr int64_t MaxThumbnailVoxels = 16 * 1024 * 1024;
static constexpr size_t MaxThumbnails = 128;

static image::ImagePtr loadThumbnail(const scenegraph::SceneGraph &graph, const scenegraph::SceneGraphNode &root) {
	if (const scenegraph::SceneGraphNodeData *data = scenegraph::toDataNode(&root)) {
		const io::FormatDescription *format = data->imageDataFormat();
		const scenegraph::SceneGraphNodeBlobData &blob = data->blobData();
		if (!format || !blob || blob->size() > scenegraph::SceneGraphNodeData::MaxBlobBytes) {
			return {};
		}
		const core::String name = root.uuid().str() + format->mainExtension(true);
		return image::loadImageLimited(name, blob->data(), (int)blob->size(), image::MaxEmbeddedImageDimension);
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

void SceneThumbnails::beginFrame() {
	if (_keys.size() >= MaxThumbnails) {
		clear();
	}
	_loadedThisFrame = false;
}

void SceneThumbnails::clear() {
	_textures.clear();
	_keys.clear();
}

video::TexturePtr SceneThumbnails::get(const scenegraph::SceneGraph &graph, int nodeId) {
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
