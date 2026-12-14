/**
 * @file
 */

#include "voxelformat/FormatThumbnail.h"
#include "color/ColorUtil.h"
#include "Format.h"
#include "VolumeFormat.h"
#include "app/App.h"
#include "core/Common.h"
#include "core/ConfigVar.h"
#include "core/Log.h"
#include "core/ScopedPtr.h"
#include "core/StringUtil.h"
#include "core/Var.h"
#include "core/collection/Set.h"
#include "image/Image.h"
#include "io/Archive.h"
#include "palette/ColorPalette.h"
#include "palette/NormalPalette.h"
#include "palette/Palette.h"
#include "palette/PaletteUtil.h"
#include "scenegraph/SceneGraph.h"
#include "scenegraph/SceneGraphImage.h"
#include "scenegraph/SceneGraphNode.h"
#include "scenegraph/SceneGraphUtil.h"
#include "voxel/MaterialColor.h"
#include "voxel/RawVolume.h"
#include "voxel/Voxel.h"
#include "voxelutil/ImageUtils.h"
#include "voxelutil/VolumeVisitor.h"
#include "voxelutil/VolumeMerger.h"
#include "voxelutil/VolumeCropper.h"
#include "voxelutil/VoxelUtil.h"
#include "math/Scalar.h"
#include "math/Vec3i.h"
#include "math/Vec3f.h"

namespace voxelformat {

void Format::cropOnLoad(voxel::RawVolume *&v) {
	if (!core::getVar(cfg::VoxelCropOnLoad)->boolVal()) {
		return;
	}
	voxel::RawVolume *cropped = voxelutil::cropVolume(v);
	if (cropped != nullptr) {
		delete v;
		v = cropped;
	}
}

bool Format::checkValidRegion(const voxel::Region &region) const {
	const size_t bytes = voxel::RawVolume::size(region);
	if (!app::App::getInstance()->hasEnoughMemory(bytes)) {
		const math::Vec3i &vdim = region.getDimensionsInVoxels();
		const core::String &neededMem = core::string::humanSize(bytes);
		Log::error("Not enough memory to create a volume of size %i:%i:%i (would need %s)", vdim.x, vdim.y, vdim.z, neededMem.c_str());
		return false;
	}
	if (bytes == 0u) {
		const math::Vec3i &vdim = region.getDimensionsInVoxels();
		Log::error("Invalid volume size %i:%i:%i", vdim.x, vdim.y, vdim.z);
		return false;
	}
	return true;
}

core::String Format::stringProperty(const scenegraph::SceneGraphNode *node, const core::String &name,
									const core::String &defaultVal) {
	if (node == nullptr) {
		return defaultVal;
	}
	if (!node->properties().hasKey(name)) {
		return defaultVal;
	}
	return node->property(name);
}

bool Format::boolProperty(const scenegraph::SceneGraphNode *node, const core::String &name, bool defaultVal) {
	if (node == nullptr) {
		return defaultVal;
	}
	if (!node->properties().hasKey(name)) {
		return defaultVal;
	}
	return core::string::toBool(node->property(name));
}

float Format::floatProperty(const scenegraph::SceneGraphNode *node, const core::String &name, float defaultVal) {
	if (node == nullptr) {
		return defaultVal;
	}
	if (!node->properties().hasKey(name)) {
		return defaultVal;
	}
	return core::string::toFloat(node->property(name));
}

// Headless thumbnail: the scene-graph renderer bakes visible models, including transforms and alpha.
image::ImagePtr SaveContext::renderToImageThumbnailCreator(const scenegraph::SceneGraph &sceneGraph,
														   const voxelformat::ThumbnailContext &ctx) {
	voxel::FaceNames frontFace = voxel::FaceNames::Front;
	if (ctx.useWorldPosition) {
		const math::Vec3f &center = sceneGraph.region().calcCenterf();
		const math::Vec3f &dir = center - ctx.worldPosition;
		// Determine dominant direction
		math::Vec3f absDir = math::abs(dir);
		if (absDir.x >= absDir.y && absDir.x >= absDir.z) {
			frontFace = dir.x > 0.0f ? voxel::FaceNames::NegativeX : voxel::FaceNames::PositiveX;
		} else if (absDir.y >= absDir.x && absDir.y >= absDir.z) {
			frontFace = dir.y > 0.0f ? voxel::FaceNames::NegativeY : voxel::FaceNames::PositiveY;
		} else {
			frontFace = dir.z > 0.0f ? voxel::FaceNames::NegativeZ : voxel::FaceNames::PositiveZ;
		}
	}
	voxelutil::ImageRenderConfig config;
	config.frontFace = frontFace;
	config.background = color::getRGBA(ctx.clearColor);
	config.imgW = ctx.outputSize.x;
	config.imgH = ctx.outputSize.y;
	config.depthFactor = ctx.depthFactor2D;
	const image::ImagePtr image = scenegraph::renderToImage(sceneGraph, config);
	if (!image || !image->isLoaded()) {
		Log::error("No valid volume in the scenegraph to create a thumbnail");
		return image::ImagePtr();
	}
	return image;
}

image::ImagePtr Format::createThumbnail(const scenegraph::SceneGraph &sceneGraph, ThumbnailCreator thumbnailCreator,
										const ThumbnailContext &ctx) {
	if (thumbnailCreator == nullptr) {
		return SaveContext::renderToImageThumbnailCreator(sceneGraph, ctx);
	}

	return thumbnailCreator(sceneGraph, ctx);
}

bool Format::isEmptyBlock(const voxel::RawVolume *v, const math::Vec3i &maxSize, int x, int y, int z) const {
	const voxel::Region region(x, y, z, x + maxSize.x - 1, y + maxSize.y - 1, z + maxSize.z - 1);
	return voxelutil::isEmpty(*v, region);
}

void Format::calcMinsMaxs(const voxel::Region &region, const math::Vec3i &maxSize, math::Vec3i &mins,
						  math::Vec3i &maxs) const {
	const math::Vec3i &lower = region.getLowerCorner();
	mins[0] = lower[0] & ~(maxSize.x - 1);
	mins[1] = lower[1] & ~(maxSize.y - 1);
	mins[2] = lower[2] & ~(maxSize.z - 1);

	const math::Vec3i &upper = region.getUpperCorner();
	maxs[0] = (upper[0] & ~(maxSize.x - 1)) + maxSize.x - 1;
	maxs[1] = (upper[1] & ~(maxSize.y - 1)) + maxSize.y - 1;
	maxs[2] = (upper[2] & ~(maxSize.z - 1)) + maxSize.z - 1;

	Log::debug("%s", region.toString().c_str());
	Log::debug("mins(%i:%i:%i)", mins.x, mins.y, mins.z);
	Log::debug("maxs(%i:%i:%i)", maxs.x, maxs.y, maxs.z);
}

size_t Format::loadPalette(const core::String &, const io::ArchivePtr &, palette::Palette &, const LoadContext &) {
	Log::error("Format doesn't have an embedded or loadable palette (or it isn't supported)");
	return 0;
}

size_t PaletteFormat::loadPalette(const core::String &filename, const io::ArchivePtr &archive,
								  palette::Palette &palette, const LoadContext &ctx) {
	scenegraph::SceneGraph sceneGraph;
	loadGroupsPalette(filename, archive, sceneGraph, palette, ctx);
	return palette.size();
}

image::ImagePtr Format::loadScreenshot(const core::String &filename, const io::ArchivePtr &, const LoadContext &) {
	Log::debug("%s doesn't have a supported embedded screenshot", filename.c_str());
	return image::ImagePtr();
}

math::Vec3i Format::maxSize() const {
	return math::Vec3i(-1);
}

math::Vec3i Format::cropSize() const {
	return math::Vec3i(-1);
}

voxel::RawVolume *Format::mergeVolumes(const scenegraph::SceneGraph &sceneGraph, const math::Vec3i &maxSize,
									   palette::Palette &palette, bool skipHidden) const {
	if (math::any(math::lessThanEqual(maxSize, math::Vec3i(0)))) {
		return nullptr;
	}
	const_cast<scenegraph::SceneGraph &>(sceneGraph).updateTransforms();
	const voxel::Region sceneBounds = sceneGraph.sceneRegion(0, skipHidden);
	if (!sceneBounds.isValid()) {
		return nullptr;
	}
	const math::Vec3i size = math::min(sceneBounds.getDimensionsInVoxels(), maxSize);
	const math::Vec3i mins = sceneBounds.getLowerCorner();
	const math::Vec3i maxs = mins + size - 1;
	const voxel::Region bounds(mins, maxs);
	if (!checkValidRegion(bounds)) {
		return nullptr;
	}
	palette = sceneGraph.mergePalettes(true);
	core::ScopedPtr<voxel::RawVolume> volume(new voxel::RawVolume(bounds));
	bool merged = true;
	// Clip each model before merging so distant chunks never enlarge the export allocation.
	sceneGraph.visitChildren(sceneGraph.root().id(), true, [&](const scenegraph::SceneGraphNode &node) {
		if (!merged || !node.isAnyModelNode() || (skipHidden && !node.visible()) ||
			!voxel::intersects(sceneGraph.sceneRegion(node, 0), bounds)) {
			return;
		}
		const voxel::RawVolume *source = sceneGraph.resolveVolume(node);
		if (source == nullptr) {
			merged = false;
			return;
		}
		core::ScopedPtr<voxel::RawVolume> transformed;
		const scenegraph::FrameTransform transform = sceneGraph.transformForFrame(node, 0);
		if (!transform.isIdentity()) {
			transformed = voxelutil::applyTransformToVolume(*source, transform.worldMatrix(), node.pivot());
			if (!transformed) {
				merged = false;
				return;
			}
			source = transformed;
		}
		voxel::Region overlap = source->region();
		if (!overlap.cropTo(bounds)) {
			return;
		}
		if (node.palette().hash() == palette.hash()) {
			voxelutil::mergeVolumes(&*volume, source, overlap, overlap);
		} else {
			voxelutil::mergeVolumes(&*volume, palette, source, node.palette(), overlap, overlap);
		}
	});
	if (!merged) {
		return nullptr;
	}
	return volume.release();
}

bool Format::singleVolume() const {
	return core::getVar(cfg::VoxformatMerge)->boolVal();
}

bool Format::supportsReferences() const {
	return false;
}

namespace {

void collectUsedColors(const scenegraph::SceneGraph &sceneGraph, palette::ColorPalette &usedColors) {
	core::Set<uint32_t, 521> seen;
	for (auto iter = sceneGraph.beginModel(); iter != sceneGraph.end(); ++iter) {
		const scenegraph::SceneGraphNode &node = *iter;
		const voxel::RawVolume *volume = node.volume();
		if (volume == nullptr) {
			continue;
		}
		const palette::Palette &pal = node.palette();
		bool used[palette::PaletteMaxColors] = {};
		voxelutil::visitVolume(*volume, [&used](int, int, int, const voxel::Voxel &voxel) {
			used[voxel.getColor()] = true;
		});
		for (int i = 0; i < pal.colorCount() && i < palette::PaletteMaxColors; ++i) {
			if (!used[i]) {
				continue;
			}
			const color::RGBA rgba = pal.color(i);
			if (rgba.a == 0 || !seen.insert(rgba.rgba)) {
				continue;
			}
			usedColors.add(rgba, pal.colorName(i), pal.material(i));
		}
	}
}

palette::Palette quantizeUsedColors(const palette::ColorPalette &usedColors, int targetColors, int emptyIdx) {
	palette::ColorPalette opaqueColors;
	palette::ColorPalette transColors;
	opaqueColors.reserve(usedColors.size());
	transColors.reserve(usedColors.size());
	for (const auto &entry : usedColors) {
		if (entry.color.a == 255) {
			opaqueColors.add(entry.color, entry.name, entry.material);
		} else if (entry.color.a > 0) {
			transColors.add(entry.color, entry.name, entry.material);
		}
	}

	palette::Palette quantized;
	if (targetColors >= 2 && opaqueColors.size() > 0u && transColors.size() > 0u) {
		const int transTarget =
			math::clamp((int)math::round((double)targetColors * (double)transColors.size() / (double)usedColors.size()),
						1, core_min((int)transColors.size(), targetColors - 1));
		const int opaqueTarget = targetColors - transTarget;
		const palette::Palette opaquePal = palette::toPaletteQuantized(opaqueColors, opaqueTarget);
		const palette::Palette transPal = palette::toPaletteQuantized(transColors, transTarget);
		quantized.setSize(opaquePal.colorCount() + transPal.colorCount());
		int dst = 0;
		for (int i = 0; i < opaquePal.colorCount() && dst < palette::PaletteMaxColors; ++i, ++dst) {
			color::RGBA c = opaquePal.color(i);
			c.a = 255;
			quantized.setColor(dst, c);
			quantized.setMaterial(dst, opaquePal.material(i));
			quantized.setColorName(dst, opaquePal.colorName(i));
		}
		for (int i = 0; i < transPal.colorCount() && dst < palette::PaletteMaxColors; ++i, ++dst) {
			quantized.setColor(dst, transPal.color(i));
			quantized.setMaterial(dst, transPal.material(i));
			quantized.setColorName(dst, transPal.colorName(i));
		}
	} else {
		quantized = palette::toPaletteQuantized(usedColors, targetColors);
	}

	if (emptyIdx >= 0 && emptyIdx < palette::PaletteMaxColors && emptyIdx < quantized.colorCount() &&
		quantized.colorCount() < palette::PaletteMaxColors) {
		quantized.changeSize(1);
		for (int i = quantized.colorCount() - 1; i > emptyIdx; --i) {
			quantized.setColor(i, quantized.color(i - 1));
			quantized.setMaterial(i, quantized.material(i - 1));
			quantized.setColorName(i, quantized.colorName(i - 1));
		}
		quantized.setColor(emptyIdx, color::RGBA(0, 0, 0, 0));
		quantized.setMaterial(emptyIdx, palette::Material{});
		quantized.setColorName(emptyIdx, "");
	}
	quantized.markDirty();
	return quantized;
}

int findClosestByOpacity(const palette::Palette &palette, color::RGBA rgba, int skipIdx) {
	const bool wantOpaque = rgba.a == 255;
	int bestIdx = -1;
	float bestDist = 1.0e30f;
	for (int i = 0; i < palette.colorCount(); ++i) {
		if (i == skipIdx) {
			continue;
		}
		const color::RGBA candidate = palette.color(i);
		if (candidate.a == 0) {
			continue;
		}
		const bool isOpaque = candidate.a == 255;
		if (isOpaque != wantOpaque) {
			continue;
		}
		const float dist = color::getDistance(rgba, candidate, color::Distance::Approximation);
		if (bestIdx < 0 || dist < bestDist) {
			bestDist = dist;
			bestIdx = i;
		}
	}
	if (bestIdx >= 0) {
		return bestIdx;
	}
	return palette.getClosestMatch(rgba, skipIdx);
}

} // namespace

palette::Palette Format::createQuantizedPalette(const scenegraph::SceneGraph &sceneGraph, int targetColors,
												int emptyIdx) {
	palette::ColorPalette usedColors;
	collectUsedColors(sceneGraph, usedColors);
	if (usedColors.size() == 0) {
		return palette::Palette();
	}
	return quantizeUsedColors(usedColors, targetColors, emptyIdx);
}

bool Format::saveGroupsQuantized(const scenegraph::SceneGraph &sceneGraph, const core::String &filename,
								 const io::ArchivePtr &archive, const SaveContext &ctx) {
	const int targetColors = core::getVar(cfg::VoxformatTargetColors)->intVal();
	if (targetColors <= 0 || targetColors >= palette::PaletteMaxColors) {
		return saveGroups(sceneGraph, filename, archive, ctx);
	}

	palette::ColorPalette usedColors;
	collectUsedColors(sceneGraph, usedColors);
	if (usedColors.size() == 0 || (int)usedColors.size() <= targetColors) {
		return saveGroups(sceneGraph, filename, archive, ctx);
	}

	const int emptyIdx = emptyPaletteIndex();
	const palette::Palette quantized = quantizeUsedColors(usedColors, targetColors, emptyIdx);
	if (quantized.colorCount() == 0) {
		return saveGroups(sceneGraph, filename, archive, ctx);
	}

	scenegraph::SceneGraph quantizedGraph;
	scenegraph::copySceneGraph(quantizedGraph, sceneGraph, 0, true);
	for (auto iter = quantizedGraph.beginModel(); iter != quantizedGraph.end(); ++iter) {
		scenegraph::SceneGraphNode &node = *iter;
		voxel::RawVolume *volume = node.volume();
		if (volume == nullptr) {
			continue;
		}
		const palette::Palette &oldPalette = node.palette();
		uint8_t remap[palette::PaletteMaxColors] = {};
		for (int i = 0; i < oldPalette.colorCount() && i < palette::PaletteMaxColors; ++i) {
			const int match = findClosestByOpacity(quantized, oldPalette.color(i), emptyIdx);
			remap[i] = match != palette::PaletteColorNotFound ? (uint8_t)match : 0;
		}
		voxelutil::visitVolume(*volume, [volume, &quantized, &remap](int x, int y, int z, const voxel::Voxel &voxel) {
			const uint8_t newIdx = remap[voxel.getColor()];
			volume->setVoxel(x, y, z,
							 voxel::createVoxel(quantized, newIdx, voxel.getNormal(), voxel.getFlags(), voxel.getBoneIdx()));
		});
		node.setPalette(quantized);
	}
	quantizedGraph.updateTransforms();
	return saveGroups(quantizedGraph, filename, archive, ctx);
}

bool Format::save(const scenegraph::SceneGraph &sceneGraph, const core::String &filename, const io::ArchivePtr &archive,
				  const SaveContext &ctx) {
	const math::Vec3i cropsize = cropSize();
	const bool crop = math::all(math::greaterThan(cropsize, math::Vec3i(0)));
	bool needsSplit = false;
	const math::Vec3i maxsize = maxSize();
	if (!crop && maxsize.x > 0 && maxsize.y > 0 && maxsize.z > 0) {
		for (auto iter = sceneGraph.beginModel(); iter != sceneGraph.end(); ++iter) {
			const scenegraph::SceneGraphNode &node = *iter;
			const voxel::Region &region = node.region();
			const math::Vec3i &maxs = region.getDimensionsInVoxels();
			if (math::all(math::lessThanEqual(maxs, maxsize))) {
				continue;
			}
			Log::debug("Need to split node %s because it exceeds the max size (%i:%i:%i)", node.name().c_str(), maxs.x,
					   maxs.y, maxs.z);
			needsSplit = true;
			break;
		}
	}

	if (needsSplit && singleVolume()) {
		Log::error("Failed to save. This format can't be used to save the scene graph");
		return false;
	}

	const bool saveVisibleOnly = core::getVar(cfg::VoxformatSaveVisibleOnly)->boolVal();
	if (crop || (singleVolume() && sceneGraph.size(scenegraph::SceneGraphNodeType::AllModels) > 1)) {
		Log::debug("Merge volumes before saving as the target format only supports one volume");
		palette::Palette palette;
		palette::NormalPalette normalPalette;
		voxel::RawVolume *volume;
		if (crop) {
			volume = mergeVolumes(sceneGraph, cropsize, palette, saveVisibleOnly);
			if (volume != nullptr) {
				normalPalette = sceneGraph.firstModelNode()->normalPalette();
			}
		} else {
			scenegraph::SceneGraph::MergeResult merged = sceneGraph.merge(saveVisibleOnly);
			volume = merged.volume();
			palette = merged.palette();
			normalPalette = merged.normalPalette();
		}
		if (volume == nullptr) {
			Log::error("Failed to merge volumes for saving");
			return false;
		}
		scenegraph::SceneGraph mergedSceneGraph;
		scenegraph::SceneGraphNode mergedNode(scenegraph::SceneGraphNodeType::Model);
		scenegraph::SceneGraphNode &rootNode = mergedSceneGraph.node(0);
		rootNode.setProperties(sceneGraph.root().properties());
		mergedNode.setVolume(volume);
		mergedNode.setPalette(palette);
		mergedNode.setNormalPalette(normalPalette);
		mergedSceneGraph.emplace(core::move(mergedNode));
		return saveGroupsQuantized(mergedSceneGraph, filename, archive, ctx);
	}

	if (needsSplit) {
		Log::debug("Split volumes before saving as the target format only supports smaller volume sizes");
		scenegraph::SceneGraph newSceneGraph;
		scenegraph::copyNode(sceneGraph.root(), newSceneGraph.node(newSceneGraph.root().id()), false);
		scenegraph::splitVolumes(sceneGraph, newSceneGraph, false, false, saveVisibleOnly, maxsize);
		return saveGroupsQuantized(newSceneGraph, filename, archive, ctx);
	}

	if (saveVisibleOnly) {
		scenegraph::SceneGraph newSceneGraph;
		scenegraph::copySceneGraph(newSceneGraph, sceneGraph, 0, false);
		core::Buffer<int> nodes;
		for (auto iter = newSceneGraph.nodes().begin(); iter != newSceneGraph.nodes().end(); ++iter) {
			const scenegraph::SceneGraphNode &node = iter->second;
			if (!node.visible()) {
				nodes.push_back(node.id());
			}
		}
		for (int nodeId : nodes) {
			newSceneGraph.removeNode(nodeId, false);
		}
		return saveGroupsQuantized(newSceneGraph, filename, archive, ctx);
	}

	if (!supportsReferences() && sceneGraph.size(scenegraph::SceneGraphNodeType::ModelReference) > 0) {
		Log::debug("Resolve model references before saving as the target format doesn't support them");
		scenegraph::SceneGraph resolvedSceneGraph;
		scenegraph::copySceneGraphResolveReferences(resolvedSceneGraph, sceneGraph, 0, false);
		return saveGroupsQuantized(resolvedSceneGraph, filename, archive, ctx);
	}

	return saveGroupsQuantized(sceneGraph, filename, archive, ctx);
}

bool Format::load(const core::String &filename, const io::ArchivePtr &archive, scenegraph::SceneGraph &sceneGraph,
				  const LoadContext &ctx) {
	if (ctx.progressRef().cancelled() || !loadGroups(filename, archive, sceneGraph, ctx) || ctx.progressRef().cancelled()) {
		return false;
	}
	if (!sceneGraph.validate()) {
		Log::warn("Failed to validate the scene graph - try to fix as much as we can");
		sceneGraph.fixErrors();
		if (!sceneGraph.validate()) {
			Log::error("Failed to validate the scene graph");
			return false;
		}
	}
	return true;
}

bool Format::stopExecution() {
	return app::App::getInstance()->shouldQuit();
}

bool PaletteFormat::loadGroups(const core::String &filename, const io::ArchivePtr &archive,
							   scenegraph::SceneGraph &sceneGraph, const LoadContext &ctx) {
	palette::Palette palette;
	if (!loadGroupsPalette(filename, archive, sceneGraph, palette, ctx)) {
		return false;
	}

	const bool createPalette = core::getVar(cfg::VoxelCreatePalette)->boolVal();
	if (!createPalette) {
		const palette::Palette &defaultPalette = voxel::getPalette();
		Log::info("Remap the palette to %s", defaultPalette.name().c_str());
		sceneGraph.nodes().for_parallel([&defaultPalette] (const scenegraph::SceneGraphNodes::key_type &k, scenegraph::SceneGraphNodes::value_type &node) {
			if (node.isAnyModelNode()) {
				node.remapToPalette(defaultPalette);
				node.setPalette(defaultPalette);
			}
		});
	}

	sceneGraph.updateTransforms();
	return true;
}

int PaletteFormat::emptyPaletteIndex() const {
	// this is only taken into account if the format doesn't force a
	// particular empty index by overriding this method.
	return core::getVar(cfg::VoxformatEmptyPaletteIndex)->intVal();
}

static void mergePalettesAndRemap(const scenegraph::SceneGraph &sceneGraph, scenegraph::SceneGraph &newSceneGraph,
								  int emptyIndex) {
	const palette::Palette &palette = sceneGraph.mergePalettes(true, emptyIndex);
	scenegraph::copySceneGraph(newSceneGraph, sceneGraph);
	for (auto iter = newSceneGraph.beginAllModels(); iter != newSceneGraph.end(); ++iter) {
		scenegraph::SceneGraphNode &node = *iter;
		node.remapToPalette(palette, emptyIndex);
		node.setPalette(palette);
	}
}

static void palettesRemap(const scenegraph::SceneGraph &sceneGraph, scenegraph::SceneGraph &newSceneGraph,
						  int emptyIndex) {
	Log::debug("Need to convert voxels to a palette that has %i as an empty slot", emptyIndex);
	scenegraph::copySceneGraph(newSceneGraph, sceneGraph);
	core::Array<bool, palette::PaletteMaxColors> usedColors;
	bool usageCollected = false;
	for (auto iter = newSceneGraph.beginModel(); iter != newSceneGraph.end(); ++iter) {
		scenegraph::SceneGraphNode &node = *iter;
		palette::Palette palette = node.palette();
		if (palette.color(emptyIndex).a > 0) {
			Log::debug("Need to replace %i", emptyIndex);
			if (palette.colorCount() < palette::PaletteMaxColors) {
				Log::debug("Shift colors in palettes to make slot %i empty", emptyIndex);
				for (int i = palette.colorCount(); i > emptyIndex; --i) {
					palette.setColor(i, palette.color(i - 1));
					palette.setMaterial(i, palette.material(i - 1));
				}
				palette.setColor(emptyIndex, color::RGBA(0, 0, 0, 0));
				palette.setMaterial(emptyIndex, palette::Material());
				if (emptyIndex <= palette.colorCount()) {
					palette.changeSize(1);
				}
				voxel::RawVolume *v = newSceneGraph.resolveVolume(node);
				auto func = [v, skip = emptyIndex, pal = node.palette()](int x, int y, int z,
																		 const voxel::Voxel &voxel) {
					if (voxel.getColor() >= skip) {
						v->setVoxel(x, y, z, voxel::createVoxel(pal, voxel.getColor() + 1));
					}
				};
				voxelutil::visitVolumeParallel(*v, func);
			} else {
				Log::debug("The palette has %i color slots defined but the target format doesn't support storing "
							"them. We need to find a replacement for %i",
							palette::PaletteMaxColors, emptyIndex);
				// A palette can be shared by several models. Only reuse slots that are unused
				// throughout the scene, so every model keeps the same palette on export.
				if (!usageCollected) {
					usedColors.fill(false);
					for (auto model = sceneGraph.beginModel(); model != sceneGraph.end(); ++model) {
						voxelutil::visitVolume(*(*model).volume(), [&usedColors](int, int, int, const voxel::Voxel &voxel) {
							usedColors[voxel.getColor()] = true;
						});
					}
					usageCollected = true;
				}
				int unusedIndex = -1;
				// Preserve the other palette entries when the reserved slot is already unused.
				if (usedColors[emptyIndex]) {
					for (int i = 0; i < palette::PaletteMaxColors; ++i) {
						if (i != emptyIndex && !usedColors[i]) {
							unusedIndex = i;
							break;
						}
					}
				}
				uint8_t replacement = (uint8_t)emptyIndex;
				if (unusedIndex >= 0) {
					replacement = (uint8_t)unusedIndex;
					palette.setColor(replacement, palette.color(emptyIndex));
					palette.setMaterial(replacement, palette.material(emptyIndex));
					palette.setColorName(replacement, palette.colorName(emptyIndex));
				} else if (usedColors[emptyIndex]) {
					replacement = palette.findReplacement(emptyIndex, color::Distance::HSB);
				}
				if (replacement != emptyIndex) {
					Log::debug("Replace %i with %i", emptyIndex, replacement);
					voxel::RawVolume *v = newSceneGraph.resolveVolume(node);
					auto func = [v, replacement, pal = palette](int x, int y, int z, const voxel::Voxel &) {
						v->setVoxel(x, y, z, voxel::createVoxel(pal, replacement));
					};
					voxelutil::visitVolumeParallel(*v, func, voxelutil::VisitVoxelColor(emptyIndex));
				}
				palette.setColor(emptyIndex, color::RGBA(0, 0, 0, 0));
				palette.setMaterial(emptyIndex, palette::Material());
			}
			node.setPalette(palette);
		} else {
			node.remapToPalette(node.palette(), emptyIndex);
		}
	}
}

bool PaletteFormat::save(const scenegraph::SceneGraph &sceneGraph, const core::String &filename,
						 const io::ArchivePtr &archive, const SaveContext &ctx) {
	int emptyIndex = this->emptyPaletteIndex();
	if (onlyOnePalette() && sceneGraph.hasMoreThanOnePalette()) {
		scenegraph::SceneGraph newSceneGraph;
		mergePalettesAndRemap(sceneGraph, newSceneGraph, emptyIndex);
		return Super::save(newSceneGraph, filename, archive, ctx);
	} else if (emptyIndex >= 0 && emptyIndex < palette::PaletteMaxColors) {
		scenegraph::SceneGraph newSceneGraph;
		palettesRemap(sceneGraph, newSceneGraph, emptyIndex);
		return Super::save(newSceneGraph, filename, archive, ctx);
	}
	return Super::save(sceneGraph, filename, archive, ctx);
}

Format::Format() {
	_flattenFactor = core::getVar(cfg::VoxformatRGBFlattenFactor)->intVal();
}

color::RGBA Format::flattenRGB(color::RGBA rgba) const {
	return color::flattenRGB(rgba.r, rgba.g, rgba.b, rgba.a, _flattenFactor);
}

color::RGBA Format::flattenRGB(uint8_t r, uint8_t g, uint8_t b, uint8_t a) const {
	return color::flattenRGB(r, g, b, a, _flattenFactor);
}

int Format::createPalette(const palette::RGBABuffer &colors, palette::Palette &palette) const {
	palette::ColorPalette colorPalette;
	colorPalette.reserve(colors.size());
	for (const auto &e : colors) {
		colorPalette.add(e->first);
	}
	const int targetColors = core::getVar(cfg::VoxformatTargetColors)->intVal();
	palette = palette::toPaletteQuantized(colorPalette, targetColors);
	return palette.colorCount();
}

int Format::createPalette(const palette::RGBAMaterialMap &colors, palette::Palette &palette) const {
	if (colors.empty()) {
		Log::debug("No colors to create a palette from");
		palette = voxel::getPalette();
		return 0;
	}
	palette::ColorPalette colorPalette;
	colorPalette.reserve(colors.size());
	for (const auto &e : colors) {
		colorPalette.add(e->first, core::String::Empty, e->second ? *e->second : palette::Material{});
	}
	const int targetColors = core::getVar(cfg::VoxformatTargetColors)->intVal();
	palette = palette::toPaletteQuantized(colorPalette, targetColors);
	return palette.colorCount();
}

bool RGBAFormat::loadGroups(const core::String &filename, const io::ArchivePtr &archive,
							scenegraph::SceneGraph &sceneGraph, const LoadContext &ctx) {
	palette::Palette palette;
	const bool createPalette = core::getVar(cfg::VoxelCreatePalette)->boolVal();
	if (createPalette) {
		if (loadPalette(filename, archive, palette, ctx) <= 0) {
			palette = voxel::getPalette();
		}
	} else {
		palette = voxel::getPalette();
	}
	if (!loadGroupsRGBA(filename, archive, sceneGraph, palette, ctx)) {
		return false;
	}
	sceneGraph.updateTransforms();
	return true;
}

int RGBASinglePaletteFormat::emptyPaletteIndex() const {
	// this is only taken into account if the format doesn't force a
	// particular empty index by overriding this method.
	return core::getVar(cfg::VoxformatEmptyPaletteIndex)->intVal();
}

bool RGBASinglePaletteFormat::save(const scenegraph::SceneGraph &sceneGraph, const core::String &filename,
								   const io::ArchivePtr &archive, const SaveContext &ctx) {
	int emptyIndex = this->emptyPaletteIndex();
	if (sceneGraph.hasMoreThanOnePalette()) {
		scenegraph::SceneGraph newSceneGraph;
		mergePalettesAndRemap(sceneGraph, newSceneGraph, emptyIndex);
		return Super::save(newSceneGraph, filename, archive, ctx);
	} else if (emptyIndex >= 0 && emptyIndex < palette::PaletteMaxColors) {
		scenegraph::SceneGraph newSceneGraph;
		palettesRemap(sceneGraph, newSceneGraph, emptyIndex);
		return Super::save(newSceneGraph, filename, archive, ctx);
	}
	return Super::save(sceneGraph, filename, archive, ctx);
}

} // namespace voxelformat
