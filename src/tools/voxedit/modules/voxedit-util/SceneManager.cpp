/**
 * @file
 */

#include "SceneManager.h"
#include "core/TraceScoped.h"
#include "modifier/Modifier.h"
#include "modifier/brush/PaintBrush.h"
#include "modifier/brush/SelectBrush.h"
#include "voxedit-util/AddNodePreview.h"
#include "voxedit-util/ShadingMode.h"
#include "sound/SoundManager.h"
#include "voxelrender/BuildViewRenderer.h"
#include "voxelrender/CameraMovement.h"

#include "app/Async.h"
#include "command/Alias.h"
#include "command/CommandHandler.h"
#include "core/ConfigVar.h"
#include "app/I18N.h"
#include "app/I18NMarkers.h"
#include "color/ColorUtil.h"
#include "color/Quantize.h"
#include "command/Command.h"
#include "command/CommandCompleter.h"
#include "core/ArrayLength.h"
#include "core/Common.h"
#include "core/Hash.h"
#include "core/IProgress.h"
#include "core/ProgressScope.h"
#include "core/Log.h"
#include "core/String.h"
#include "core/StringUtil.h"
#include "core/TimeProvider.h"
#include "core/UUID.h"
#include "core/collection/Buffer.h"
#include "core/collection/DynamicArray.h"
#include "gis/OSMSelection.h"
#include "io/Archive.h"
#include "io/File.h"
#include "io/Filesystem.h"
#include "io/FilesystemArchive.h"
#include "io/FormatDescription.h"
#include "io/MemoryArchive.h"
#include "math/Axis.h"
#include "math/Ray.h"
#include "memento/MementoHandler.h"
#include "palette/Material.h"
#include "palette/NormalPalette.h"
#include "palette/Palette.h"
#include "palette/PaletteCompleter.h"
#include "palette/PaletteLookup.h"
#include "palette/PaletteView.h"
#include "scenegraph/FrameTransform.h"
#include "scenegraph/SceneGraph.h"
#include "sceneruntime/SceneRuntime.h"
#include "scenegraph/SceneGraphAnimation.h"
#include "scenegraph/SceneGraphKeyFrame.h"
#include "scenegraph/SceneGraphNode.h"
#include "scenegraph/SceneGraphNodeCamera.h"
#include "scenegraph/SceneGraphNodeData.h"
#include "scenegraph/SceneGraphNodeLight.h"
#include "scenegraph/SceneGraphNodeParticleEmitter.h"
#include "scenegraph/SceneGraphTransform.h"
#include "scenegraph/SceneGraphUtil.h"
#include "scenegraph/SceneUtil.h"
#include "util/CustomButtonNames.h"
#include "video/Camera.h"
#include "video/RendererInterface.h"
#include "video/Types.h"
#include "voxedit-util/modifier/SceneModifiedFlags.h"
#include "voxedit-util/network/protocol/SceneStateMessage.h"
#include "voxedit-util/network/ServerNetwork.h"
#include "voxel/ClipboardData.h"
#include "voxel/Connectivity.h"
#include "voxel/MaterialColor.h"
#include "voxel/RawVolume.h"
#include "voxel/RawVolumeWrapper.h"
#include "voxel/Voxel.h"
#include "voxel/VoxelNormalUtil.h"
#include "voxelformat/Format.h"
#include "voxelformat/FormatConfig.h"
#include "voxelpathtracer/PathTracerConfig.h"
#include "voxelpathtracer/PathTracerState.h"
#include "voxelformat/VolumeFormat.h"
#include "voxelformat/private/vengi/VENGIFormat.h"
#include "voxelgenerator/LSystem.h"
#include "voxelgenerator/LUAApi.h"
#include "voxelrender/ImageGenerator.h"
#include "voxelrender/RenderContext.h"
#include "voxelrender/RenderUtil.h"
#include "voxelutil/FillHollow.h"
#include <float.h>
#include "voxelutil/Hollow.h"
#include "voxelutil/Picking.h"
#include "voxelutil/Raycast.h"
#include "voxelutil/VolumeCropper.h"
#include "voxelutil/VolumeRescaler.h"
#include "voxelutil/VolumeResizer.h"
#include "voxelutil/VolumeRotator.h"
#include "voxelutil/VolumeSplitter.h"
#include "voxelutil/VolumeVisitor.h"
#include "voxelutil/VolumeMerger.h"
#include "voxelutil/VoxelUtil.h"

#include "Config.h"
#include "CommandCompleter.h"
#include "math/Quatf.h"
#include "math/QuatOps.h"
#include "math/Mat4f.h"
#include "math/Mat3f.h"
#include "math/Vec4f.h"
#include "math/Vec3i.h"
#include "math/Vec3f.h"
#include "scenegraph/IKSolver.h"
#include "math/Mat4Ops.h"

namespace voxedit {

namespace {
constexpr double ParticlePreviewDuration = 10.0;
constexpr size_t MaxSceneScriptSounds = 8;
}

struct LSystemRuntime {
	voxelgenerator::lsystem::LSystemConfig config;
	voxelgenerator::lsystem::LSystemState state;
	voxelgenerator::lsystem::LSystemExecutionState execState;
	int nodeId = InvalidNodeId;
	voxel::Voxel voxel;
};


CreateReferenceButton::CreateReferenceButton(SceneManager *sceneMgr) : _sceneMgr(sceneMgr) {
}

bool CreateReferenceButton::handleDown(int32_t key, double pressedDownSeconds) {
	const bool initialDown = Super::handleDown(key, pressedDownSeconds);
	if (initialDown && key == util::button::CUSTOM_SDLK_MOUSE_LEFT) {
		_sceneMgr->createReferenceFromGizmo();
	}
	return initialDown;
}

SceneManager::SceneManager(const core::TimeProviderPtr &timeProvider, const io::FilesystemPtr &filesystem,
						   const SceneRendererPtr &sceneRenderer, const ModifierRendererPtr &modifierRenderer,
						   const scenegraph::SceneRuntimePtr &runtime, const scenegraph::SceneRuntimePtr &playRuntime)
	: _camMovement(new voxelrender::CameraMovement()), _mementoHandler(new memento::MementoHandler()),
	  _timeProvider(timeProvider), _sceneRenderer(sceneRenderer), _runtime(runtime), _playRuntime(playRuntime),
	  _modifier(new Modifier(this, modifierRenderer)), _luaApi(new voxelgenerator::LUAApi(filesystem)),
	  _luaApiListener(this, *_mementoHandler, _sceneGraph), _filesystem(filesystem), _server(_luaApi, this),
	  _client(this), _recorder(this), _player(this), _soundManager(new sound::SoundManager()),
	  _lsystem(new LSystemRuntime()), _createReference(this), _result(new voxelutil::PickResult()),
	  _addNodePreview(new AddNodePreview()) {
	server().setState(&_sceneGraph);
	_sceneGraph.registerListener(this);
}

SceneManager::~SceneManager() {
	core_assert_msg(_initialized == 0, "SceneManager was not properly shut down");
	_sceneGraph.unregisterListener(this);
	delete _modifier;
	_modifier = nullptr;
	delete _luaApi;
	_luaApi = nullptr;
	delete _camMovement;
	_camMovement = nullptr;
	delete _soundManager;
	_soundManager = nullptr;
	delete _lsystem;
	_lsystem = nullptr;
	delete _mementoHandler;
	_mementoHandler = nullptr;
	delete _result;
	_result = nullptr;
	delete _addNodePreview;
	_addNodePreview = nullptr;
}

bool SceneManager::loadPalette(const core::String& paletteName, bool searchBestColors, bool save) {
	beforeSceneMutation();
	if (isLocked()) {
		return false;
	}
	palette::Palette palette;

	const bool isNodePalette = core::string::startsWith(paletteName, NODE_PALETTE_PREFIX);
	if (isNodePalette) {
		const size_t nodeDetails = paletteName.rfind("##");
		if (nodeDetails != core::String::npos) {
			const int nodeId = core::string::toInt(paletteName.substr(nodeDetails + 2, paletteName.size()));
			if (_sceneGraph.hasNode(nodeId)) {
				palette = _sceneGraph.node(nodeId).palette();
			} else {
				Log::warn("Couldn't find palette for node %i", nodeId);
			}
		}
	}

	if (palette.colorCount() == 0 && !palette.load(paletteName.c_str())) {
		return false;
	}
	if (!setActivePalette(palette, searchBestColors)) {
		return false;
	}
	core::getVar(cfg::VoxEditLastPalette)->setVal(paletteName);

	if (save && !isNodePalette && !palette.isBuiltIn()) {
		const core::String filename = core::string::extractFilename(palette.name());
		const core::String &paletteFilename = core::String::format("palette-%s.png", filename.c_str());
		const core::String &pngFile = _filesystem->homeWritePath(paletteFilename);
		palette.save(pngFile.c_str());
	}

	return true;
}

bool SceneManager::importPalette(const core::String& file, bool setActive, bool searchBestColors) {
	if (isLocked()) {
		return false;
	}
	palette::Palette palette;
	if (!voxelformat::importPalette(file, palette)) {
		Log::warn("Failed to import a palette from file '%s'", file.c_str());
		return false;
	}

	const core::String paletteName(core::string::extractFilename(file));
	const core::String &paletteFilename = core::String::format("palette-%s.png", paletteName.c_str());
	const core::String &pngFile = _filesystem->homeWritePath(paletteFilename);
	if (palette.save(pngFile.c_str())) {
		core::getVar(cfg::VoxEditLastPalette)->setVal(paletteName);
	}

	if (!setActive) {
		return true;
	}
	return setActivePalette(palette, searchBestColors);
}

void SceneManager::nodeGroupCalulateNormals(voxel::Connectivity connectivity, bool recalcAll, bool fillAndHollow) {
	if (isLocked()) {
		return;
	}
	nodeForeachGroup([&](const core::UUID &nodeUUID) {
		nodeCalculateNormals(nodeUUID, connectivity, recalcAll, fillAndHollow);
	});
}

bool SceneManager::nodeCalculateNormals(int nodeId, voxel::Connectivity connectivity, bool recalcAll, bool fillAndHollow) {
	beforeSceneMutation();
	if (isLocked()) {
		return false;
	}
	if (scenegraph::SceneGraphNode *node = sceneGraphModelNode(nodeId)) {
		if (!node->hasNormalPalette()) {
			Log::warn("Node %i has no normal palette", nodeId);
			return false;
		}
		voxel::RawVolumeWrapper wrapper = _modifier->createRawVolumeWrapper(node->volume());
		if (fillAndHollow) {
			voxelutil::fillHollow(wrapper, _modifier->cursorVoxel());
		}
		const palette::NormalPalette &normalPalette = node->normalPalette();
		voxelutil::visitSurfaceVolumeParallel(*node->volume(), [&] (int x, int y, int z, const voxel::Voxel &voxel) {
			if (!recalcAll && voxel.getNormal() != NO_NORMAL) {
				return;
			}
			voxel::RawVolume::Sampler sampler(wrapper.volume());
			sampler.setPosition(x, y, z);
			const math::Vec3f &normal = voxel::calculateNormal(sampler, connectivity);
			int normalPaletteIndex = normalPalette.getClosestMatch(normal);
			if (normalPaletteIndex == palette::PaletteNormalNotFound) {
				normalPaletteIndex = NO_NORMAL;
			} else {
				normalPaletteIndex += NORMAL_PALETTE_OFFSET;
			}
			const voxel::Voxel newVoxel = voxel::createVoxel(voxel.getMaterial(), voxel.getColor(), normalPaletteIndex, voxel.getFlags());
			wrapper.setVoxel(x, y, z, newVoxel);
		});
		if (fillAndHollow) {
			voxelutil::hollow(wrapper);
		}
		modified(nodeId, wrapper.dirtyRegion(), SceneModifiedFlags::NoResetTrace);
		return true;
	}

	return false;
}

core::String SceneManager::autosaveFilename() const {
	const core::String extension = voxelformat::VENGIFormat::format().mainExtension(true);
	if (_sceneFile.empty()) {
		return _filesystem->homeWritePath("autosave-noname" + extension);
	}
	core::String stem = core::string::extractFilename(getSuggestedFilename());
	if (stem.size() > 180) {
		stem = "scene";
	}
	const core::String pathHash = core::string::toString(core::hash(_sceneFile.c_str()));
	return _filesystem->homeWritePath("autosave-" + stem + "-" + pathHash + extension);
}

void SceneManager::autosave() {
	if (!_needAutoSave || isLoading() || isLocked()) {
		return;
	}
	const int delay = _autoSaveSecondsDelay->intVal();
	if (delay <= 0 || _lastAutoSave + (double)delay > _timeProvider->tickSeconds()) {
		return;
	}
	const core::String path = autosaveFilename();
	if (path.empty()) {
		_lastAutoSave = _timeProvider->tickSeconds();
		return;
	}
	const io::FormatDescription &format = voxelformat::VENGIFormat::format();
	io::FileDescription temporary;
	// Publish the snapshot only after the writer closes it successfully.
	const core::String temporaryName = ".autosave-" + core::UUID::generate().str() + ".tmp" + format.mainExtension(true);
	temporary.set(_filesystem->homeWritePath(temporaryName), &format);
	if (!temporary.empty() && writeScene(temporary) && io::Filesystem::sysRenamePath(temporary.name, path)) {
		_needAutoSave = false;
		Log::info("Autosave file %s", path.c_str());
	} else {
		if (!temporary.empty() && io::Filesystem::sysExists(temporary.name)) {
			io::Filesystem::sysRemoveFile(temporary.name);
		}
		Log::warn("Failed to autosave");
	}
	_lastAutoSave = _timeProvider->tickSeconds();
}

bool SceneManager::nodeSave(int nodeId, const core::String& file) {
	const scenegraph::SceneGraphNode *node = sceneGraphNode(nodeId);
	if (node == nullptr) {
		Log::warn("Node with id %i wasn't found", nodeId);
		return true;
	}
	if (!node->isAnyModelNode()) {
		Log::warn("Given node is no model node");
		return false;
	}
	scenegraph::SceneGraph newSceneGraph;
	scenegraph::SceneGraphNode newNode(scenegraph::SceneGraphNodeType::Model);
	scenegraph::copyNode(*node, newNode, false);
	if (node->isReferenceNode()) {
		newNode.setUnownedVolume(_sceneGraph.resolveVolume(*node));
	}
	newSceneGraph.emplace(core::move(newNode));
	voxelformat::SaveContext saveCtx;
	saveCtx.thumbnailCreator = voxelrender::volumeThumbnail;
	const io::ArchivePtr &archive = io::openFilesystemArchive(_filesystem);
	if (voxelformat::saveFormat(newSceneGraph, file, &_sceneFile.desc, archive, saveCtx)) {
		Log::info("Saved node %i to %s", nodeId, file.c_str());
		return true;
	}
	Log::warn("Failed to save node %i to %s", nodeId, file.c_str());
	return false;
}

void SceneManager::nodeGroupFillHollow() {
	nodeForeachGroup([&](scenegraph::SceneGraphNode &node) {
		if (!node.isModelNode()) {
			return;
		}
		voxel::RawVolume *v = node.volume();
		if (v == nullptr) {
			return;
		}
		voxel::RawVolumeWrapper wrapper = _modifier->createRawVolumeWrapper(v);
		voxelutil::fillHollow(wrapper, _modifier->cursorVoxel());
		modified(node.uuid(), wrapper.dirtyRegion());
	});
}

void SceneManager::nodeGroupFill() {
	nodeForeachGroup([&](scenegraph::SceneGraphNode &node) {
		if (!node.isModelNode()) {
			return;
		}
		voxel::RawVolume *v = node.volume();
		if (v == nullptr) {
			return;
		}
		voxel::RawVolumeWrapper wrapper = _modifier->createRawVolumeWrapper(v);
		voxelutil::fill(wrapper, _modifier->cursorVoxel(), _modifier->isMode(ModifierType::Override));
		modified(node.uuid(), wrapper.dirtyRegion());
	});
}

void SceneManager::nodeGroupClear() {
	nodeForeachGroup([&](scenegraph::SceneGraphNode &node) {
		if (!node.isModelNode()) {
			return;
		}
		voxel::RawVolume *v = node.volume();
		if (v == nullptr) {
			return;
		}
		voxel::RawVolumeWrapper wrapper = _modifier->createRawVolumeWrapper(v);
		voxelutil::clear(wrapper);
		modified(node.uuid(), wrapper.dirtyRegion());
	});
}

void SceneManager::nodeGroupDeleteSelected() {
	nodeForeachGroup([&](scenegraph::SceneGraphNode &node) {
		if (!node.isModelNode()) {
			return;
		}
		voxel::RawVolume *v = node.volume();
		if (v == nullptr) {
			return;
		}
		const voxel::Region selRegion = selectionCalculateRegion(node);
		if (!selRegion.isValid()) {
			return;
		}
		voxel::RawVolumeWrapper wrapper = _modifier->createRawVolumeWrapper(v);
		voxelutil::visitVolume(*v, selRegion, [&](int x, int y, int z, const voxel::Voxel &voxel) {
			wrapper.setVoxel(x, y, z, voxel::Voxel());
		}, voxelutil::VisitSolidOutline());
		modified(node.uuid(), wrapper.dirtyRegion());
	});
}

void SceneManager::nodeGroupColorSelected(uint8_t colorIndex) {
	nodeForeachGroup([&](scenegraph::SceneGraphNode &node) {
		if (!node.isModelNode()) {
			return;
		}
		voxel::RawVolume *v = node.volume();
		if (v == nullptr) {
			return;
		}
		const voxel::Region selRegion = selectionCalculateRegion(node);
		if (!selRegion.isValid()) {
			return;
		}
		voxel::RawVolumeWrapper wrapper = _modifier->createRawVolumeWrapper(v);
		voxelutil::recolorSelected(wrapper, *v, selRegion, colorIndex);
		modified(node.uuid(), wrapper.dirtyRegion());
	});
}

void SceneManager::nodeGroupFilterSelection(uint8_t colorIndex, bool deselectMatching) {
	core::Buffer<uint8_t> indices;
	indices.push_back(colorIndex);
	nodeGroupFilterSelection(indices, deselectMatching);
}

void SceneManager::nodeGroupFilterSelection(const core::Buffer<uint8_t> &colorIndices, bool deselectMatching) {
	if (colorIndices.empty()) {
		return;
	}
	nodeForeachGroup([&](scenegraph::SceneGraphNode &node) {
		if (!node.isModelNode()) {
			return;
		}
		const voxel::Region selRegion = selectionCalculateRegion(node);
		if (!selRegion.isValid()) {
			return;
		}
		voxel::RawVolume *v = node.volume();
		if (v == nullptr) {
			return;
		}
		voxelutil::visitVolume(*v, selRegion, [&](int x, int y, int z, const voxel::Voxel &voxel) {
			bool matches = false;
			for (uint8_t colorIndex : colorIndices) {
				if (voxel.getColor() == colorIndex) {
					matches = true;
					break;
				}
			}
			if (matches == deselectMatching) {
				voxel::Voxel updated = voxel;
				updated.setFlags(voxel.getFlags() & ~voxel::FlagOutline);
				v->setVoxel(x, y, z, updated);
			}
		}, voxelutil::VisitSolidOutline());
		modified(node.uuid(), selRegion, SceneModifiedFlags::NoUndo);
	});
}

void SceneManager::nodeGroupDeselectColor(uint8_t colorIndex) {
	nodeGroupFilterSelection(colorIndex, true);
}

void SceneManager::nodeGroupDeselectColors(const core::Buffer<uint8_t> &colorIndices) {
	nodeGroupFilterSelection(colorIndices, true);
}

void SceneManager::nodeGroupSelectOnlyColor(uint8_t colorIndex) {
	nodeGroupFilterSelection(colorIndex, false);
}

void SceneManager::nodeGroupSelectOnlyColors(const core::Buffer<uint8_t> &colorIndices) {
	nodeGroupFilterSelection(colorIndices, false);
}

void SceneManager::nodeGroupSelectColors(const core::Buffer<uint8_t> &colorIndices) {
	if (colorIndices.empty()) {
		return;
	}
	nodeForeachGroup([&](scenegraph::SceneGraphNode &node) {
		if (!node.isModelNode()) {
			return;
		}
		voxel::RawVolume *v = node.volume();
		if (v == nullptr) {
			return;
		}
		const voxel::Region &region = v->region();
		node.clearSelection();
		voxelutil::visitVolume(*v, region, [&](int x, int y, int z, const voxel::Voxel &voxel) {
			for (uint8_t colorIndex : colorIndices) {
				if (voxel.getColor() == colorIndex) {
					voxel::Voxel updated = voxel;
					updated.setFlags(voxel.getFlags() | voxel::FlagOutline);
					v->setVoxel(x, y, z, updated);
					break;
				}
			}
		}, voxelutil::VisitSolid());
		modified(node.uuid(), region, SceneModifiedFlags::NoUndo);
	});
}

void SceneManager::nodeGroupDeleteColors(const core::Buffer<uint8_t> &colorIndices) {
	if (colorIndices.empty()) {
		return;
	}
	// Group multi-node deletes into one undo step (same intent as other destructive edits).
	memento::ScopedMementoGroup mementoGroup(*_mementoHandler, "deletecolors");
	nodeForeachGroup([&](scenegraph::SceneGraphNode &node) {
		if (!node.isModelNode()) {
			return;
		}
		voxel::RawVolume *v = node.volume();
		if (v == nullptr) {
			return;
		}
		voxel::RawVolumeWrapper wrapper = _modifier->createRawVolumeWrapper(v);
		auto func = [&wrapper, &colorIndices](int x, int y, int z, const voxel::Voxel &voxel) {
			for (uint8_t colorIndex : colorIndices) {
				if (voxel.getColor() == colorIndex) {
					wrapper.setVoxel(x, y, z, voxel::Voxel());
					break;
				}
			}
		};
		voxelutil::visitVolumeParallel(wrapper, func);
		if (wrapper.dirtyRegion().isValid()) {
			modified(node.uuid(), wrapper.dirtyRegion());
		}
	});
}

void SceneManager::nodeGroupSelectByAirAxes(int minAxes) {
	nodeForeachGroup([&](scenegraph::SceneGraphNode &node) {
		if (!node.isModelNode()) {
			return;
		}
		const voxel::Region selRegion = selectionCalculateRegion(node);
		if (!selRegion.isValid()) {
			return;
		}
		voxel::RawVolume *v = node.volume();
		if (v == nullptr) {
			return;
		}
		const voxel::Region &volRegion = v->region();
		voxelutil::visitVolume(*v, selRegion, [&](int x, int y, int z, const voxel::Voxel &voxel) {
			int axesWithAir = 0;
			for (const math::Vec3i &offset : voxel::arrayPathfinderFaces) {
				const math::Vec3i neighbor(x + offset.x, y + offset.y, z + offset.z);
				if (!volRegion.containsPoint(neighbor) || !voxel::isBlocked(v->voxel(neighbor).getMaterial())) {
					if (offset.x != 0) {
						axesWithAir |= 1;
					} else if (offset.y != 0) {
						axesWithAir |= 2;
					} else {
						axesWithAir |= 4;
					}
				}
			}
			const int axisCount = (axesWithAir & 1) + ((axesWithAir >> 1) & 1) + ((axesWithAir >> 2) & 1);
			if (axisCount < minAxes) {
				voxel::Voxel updated = voxel;
				updated.setFlags(voxel.getFlags() & ~voxel::FlagOutline);
				v->setVoxel(x, y, z, updated);
			}
		}, voxelutil::VisitSolidOutline());
		modified(node.uuid(), selRegion, SceneModifiedFlags::NoUndo);
	});
}

void SceneManager::nodeGroupSelectOnlyEdges() {
	nodeGroupSelectByAirAxes(2);
}

void SceneManager::nodeGroupSelectOnlyCorners() {
	nodeGroupSelectByAirAxes(3);
}

void SceneManager::nodeGroupSelectOnlyWallEdges() {
	// Ring neighbors in each perpendicular plane (8 neighbors per axis)
	static constexpr math::Vec3i ringY[] = {
		{1, 0, 0}, {-1, 0, 0}, {0, 0, 1}, {0, 0, -1},
		{1, 0, 1}, {1, 0, -1}, {-1, 0, 1}, {-1, 0, -1}
	};
	static constexpr math::Vec3i ringX[] = {
		{0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1},
		{0, 1, 1}, {0, 1, -1}, {0, -1, 1}, {0, -1, -1}
	};
	static constexpr math::Vec3i ringZ[] = {
		{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0},
		{1, 1, 0}, {1, -1, 0}, {-1, 1, 0}, {-1, -1, 0}
	};

	nodeForeachGroup([&](scenegraph::SceneGraphNode &node) {
		if (!node.isModelNode()) {
			return;
		}
		const voxel::Region selRegion = selectionCalculateRegion(node);
		if (!selRegion.isValid()) {
			return;
		}
		voxel::RawVolume *v = node.volume();
		if (v == nullptr) {
			return;
		}
		const voxel::Region &volRegion = v->region();
		voxelutil::visitVolume(*v, selRegion, [&](int x, int y, int z, const voxel::Voxel &voxel) {
			const math::Vec3i pos(x, y, z);
			bool isWallEdge = false;
			static constexpr int ringSize = lengthof(ringX);
			const math::Vec3i *rings[] = {ringX, ringY, ringZ};
			static constexpr int maxSolidNeighbors = 1;
			for (int axis = 0; axis < lengthof(rings); ++axis) {
				int solidCount = 0;
				for (int i = 0; i < ringSize; ++i) {
					const math::Vec3i neighbor = pos + rings[axis][i];
					if (volRegion.containsPoint(neighbor) && voxel::isBlocked(v->voxel(neighbor).getMaterial())) {
						++solidCount;
					}
				}
				if (solidCount <= maxSolidNeighbors) {
					isWallEdge = true;
					break;
				}
			}
			if (!isWallEdge) {
				voxel::Voxel updated = voxel;
				updated.setFlags(voxel.getFlags() & ~voxel::FlagOutline);
				v->setVoxel(x, y, z, updated);
			}
		}, voxelutil::VisitSolidOutline());
		modified(node.uuid(), selRegion, SceneModifiedFlags::NoUndo);
	});
}

void SceneManager::nodeGroupSelectionGrow() {
	nodeForeachGroup([&](scenegraph::SceneGraphNode &node) {
		if (!node.isModelNode()) {
			return;
		}
		voxel::RawVolume *v = node.volume();
		if (v == nullptr) {
			return;
		}
		const voxel::Region selRegion = selectionCalculateRegion(node);
		if (!selRegion.isValid()) {
			return;
		}
		const voxel::Region &volRegion = v->region();

		// expand selection region by 1 voxel in each direction, clamped to volume
		const math::Vec3i expandedMins = math::max(selRegion.getLowerCorner() - 1, volRegion.getLowerCorner());
		const math::Vec3i expandedMaxs = math::min(selRegion.getUpperCorner() + 1, volRegion.getUpperCorner());
		const voxel::Region expandedRegion(expandedMins, expandedMaxs);

		// iterate the expanded shell: for each unselected solid voxel, check if
		// any of its 26 neighbors (within original selRegion) is selected.
		// This avoids collecting source positions and produces no duplicates.
		core::DynamicArray<math::Vec3i> toSelect;
		voxelutil::visitVolume(*v, expandedRegion, [&](int x, int y, int z, const voxel::Voxel &voxel) {
			if ((voxel.getFlags() & voxel::FlagOutline) != 0) {
				return;
			}
			auto hasSelectedNeighbor = [&](const math::Vec3i *offsets, int count) {
				for (int idx = 0; idx < count; ++idx) {
					const math::Vec3i neighbor(x + offsets[idx].x, y + offsets[idx].y, z + offsets[idx].z);
					if (!selRegion.containsPoint(neighbor)) {
						continue;
					}
					const voxel::Voxel &nv = v->voxel(neighbor);
					if ((nv.getFlags() & voxel::FlagOutline) != 0) {
						return true;
					}
				}
				return false;
			};
			if (hasSelectedNeighbor(voxel::arrayPathfinderFaces, 6) ||
				hasSelectedNeighbor(voxel::arrayPathfinderEdges, 12) ||
				hasSelectedNeighbor(voxel::arrayPathfinderCorners, 8)) {
				toSelect.push_back(math::Vec3i(x, y, z));
			}
		}, voxelutil::VisitSolid());

		if (toSelect.empty()) {
			return;
		}

		// apply selection flags from the destination list
		voxel::Region dirtyRegion = selRegion;
		for (const math::Vec3i &pos : toSelect) {
			voxel::Voxel updated = v->voxel(pos);
			updated.setFlags(updated.getFlags() | voxel::FlagOutline);
			v->setVoxel(pos, updated);
			dirtyRegion.accumulate(pos);
		}

		modified(node.uuid(), dirtyRegion);
	});
}

void SceneManager::nodeGroupHollow() {
	nodeForeachGroup([&](scenegraph::SceneGraphNode &node) {
		if (!node.isModelNode()) {
			return;
		}
		voxel::RawVolume *v = node.volume();
		if (v == nullptr) {
			return;
		}
		voxel::RawVolumeWrapper wrapper = _modifier->createRawVolumeWrapper(v);
		voxelutil::hollow(wrapper);
		modified(node.uuid(), wrapper.dirtyRegion());
	});
}

void SceneManager::fillPlane(const image::ImagePtr &image) {
	beforeSceneMutation();
	if (isLocked()) {
		return;
	}
	if (!image || !image->isLoaded()) {
		Log::error("No image for fill plane operation");
		return;
	}
	const int nodeId = activeNode();
	if (nodeId == InvalidNodeId) {
		Log::error("No active node for fill plane operation");
		return;
	}
	voxel::RawVolume *v = volume(nodeId);
	if (v == nullptr) {
		Log::error("No volume for active node %i", nodeId);
		return;
	}
	voxel::RawVolumeWrapper wrapper = _modifier->createRawVolumeWrapper(v);
	const math::Vec3i &pos = _modifier->cursorPosition();
	const voxel::FaceNames face = _modifier->cursorFace();
	if (face == voxel::FaceNames::Max) {
		Log::debug("No cursor face for fill plane operation");
		return;
	}
	const voxel::Voxel hitVoxel/* = hitCursorVoxel()*/; // TODO: should be an option
	voxelutil::fillPlane(wrapper, image, hitVoxel, pos, face);
	modified(nodeId, wrapper.dirtyRegion());
}

void SceneManager::nodeUpdateVoxelType(int nodeId, uint8_t palIdx, voxel::VoxelType newType) {
	beforeSceneMutation();
	if (isLocked()) {
		return;
	}
	voxel::RawVolume *v = volume(nodeId);
	if (v == nullptr) {
		return;
	}
	voxel::RawVolumeWrapper wrapper = _modifier->createRawVolumeWrapper(v);
	auto func = [&wrapper, palIdx, newType](int x, int y, int z, const voxel::Voxel &) {
		wrapper.setVoxel(x, y, z, voxel::createVoxel(newType, palIdx));
	};
	voxelutil::visitVolumeParallel(wrapper, func, voxelutil::VisitVoxelColor(palIdx));
	modified(nodeId, wrapper.dirtyRegion());
}

bool SceneManager::saveModels(const core::String& dir) {
	if (dir.empty()) {
		Log::warn("No directory given for model saving");
		return false;
	}
	bool state = false;
	const core::String &suggestedFilename = getSuggestedFilename();
	core::String extension = core::string::extractExtension(suggestedFilename);
	if (extension.empty()) {
		extension = voxelformat::VENGIFormat::format().mainExtension();
	}
	for (auto iter = _sceneGraph.beginAllModels(); iter != _sceneGraph.end(); ++iter) {
		const scenegraph::SceneGraphNode &node = *iter;
		const core::String filename = core::string::path(dir, node.name() + "." + extension);
		state |= nodeSave(node.id(), filename);
	}
	return state;
}

void SceneManager::setShadingMode(ShadingMode mode, bool dirty) {
	if (const auto shadingMode = core::findVar(cfg::VoxEditShadingMode)) {
		shadingMode->setVal((int)mode);
	}
	if (const auto renderShadow = core::findVar(cfg::VoxEditRendershadow)) {
		renderShadow->setVal(usesSunShadows(mode));
	}
	if (dirty) {
		markDirty();
	}
}

static bool hasDirectionalLight(const scenegraph::SceneGraph &graph) {
	for (auto it = graph.begin(scenegraph::SceneGraphNodeType::Light); it != graph.end(); ++it) {
		if (scenegraph::toLightNode(*it).lightType() == scenegraph::LightType::Directional) {
			return true;
		}
	}
	return false;
}

static void addSun(scenegraph::SceneGraph &graph) {
	const auto &settings = graph.root();
	math::Vec3f defaultAngles(35.0f, 135.0f, 0.0f);
	math::Vec3f defaultColor(0.7f);
	if (const auto var = core::findVar(cfg::VoxEditSunAngle)) {
		var->vec3Val(&defaultAngles[0]);
	}
	if (const auto var = core::findVar(cfg::VoxEditDiffuseColor)) {
		var->vec3Val(&defaultColor[0]);
	}
	const auto number = [&](const char *key, float fallback) {
		const float v = settings.property(key).empty() ? fallback : settings.propertyf(key);
		return math::isfinite(v) ? v : fallback;
	};
	const voxelpathtracer::PathTracerParams defaults;
	const math::Vec2f angles(math::clamp(number(scenegraph::PropSunElevation, defaultAngles.x), -90.0f, 90.0f),
							math::mod(number(scenegraph::PropSunAzimuth, defaultAngles.y), 360.0f));
	const core::String &storedColor = settings.property(scenegraph::PropSunColor);
	scenegraph::SceneGraphNodeLight sun;
	sun.setName(_("Sun"));
	sun.setLightType(scenegraph::LightType::Directional);
	sun.setLightColor(storedColor.empty() ? color::getRGBA(math::Vec4f(defaultColor, 1.0f))
										 : color::fromHex(storedColor.c_str()));
	sun.setIntensity(number(scenegraph::PropSunIntensity, defaults.sunIntensity));
	sun.setAngularRadius(number(scenegraph::PropSunArea, defaults.sunSoftness));
	sun.transform(0).setLocalOrientation(scenegraph::SceneGraphNodeLight::orientationForAngles(angles));
	const voxel::Region region = graph.sceneRegion();
	if (region.isValid()) {
		math::Vec3f position(region.getCenter());
		position.y = region.getUpperY() + 2.0f;
		sun.transform(0).setLocalTranslation(position);
	}
	if (graph.emplace(core::move(sun)) != InvalidNodeId) {
		graph.updateTransforms();
	}
}

static void convertLegacySun(scenegraph::SceneGraph &graph, bool addDefault) {
	const scenegraph::SceneGraphNode &root = graph.root();
	const int rootId = root.id();
	constexpr const char *legacyKeys[] = {scenegraph::PropSunElevation, scenegraph::PropSunAzimuth,
										  scenegraph::PropSunColor, scenegraph::PropSunIntensity, scenegraph::PropSunArea};
	bool legacy = false;
	for (const char *key : legacyKeys) {
		legacy |= !root.property(key).empty();
	}
	if ((legacy || addDefault) && !hasDirectionalLight(graph)) {
		addSun(graph);
	}
	if (legacy && hasDirectionalLight(graph)) {
		scenegraph::SceneGraphNode &rootNode = graph.node(rootId);
		for (const char *key : legacyKeys) {
			rootNode.removeProperty(key);
		}
	}
}

bool SceneManager::save(const io::FileDescription &file, SceneSaveMode mode) {
	const io::FormatDescription &nativeFormat = voxelformat::VENGIFormat::format();
	const bool native = io::isA(file.name, nativeFormat);
	if (mode == SceneSaveMode::Project && !native) {
		Log::warn("Project filename must end in %s", nativeFormat.mainExtension(true).c_str());
		return false;
	}
	if (isLoading() || isLocked() || _modifier->applyDraft().failed()) {
		return false;
	}
	io::FileDescription output = file;
	if (native) {
		output.desc = nativeFormat;
	}
	if (!writeScene(output)) {
		return false;
	}
	if (native && mode != SceneSaveMode::Export) {
		_sceneFile = core::move(output);
		_dirty = false;
		_needAutoSave = false;
		core::getVar(cfg::UIFileDialogLastFile)->setVal(_sceneFile.name);
	}
	return true;
}

bool SceneManager::writeScene(const io::FileDescription &file) {
	if (isLoading() || isLocked()) {
		return false;
	}
	if (_sceneGraph.empty()) {
		Log::debug("No volumes for saving found");
		return false;
	}

	if (file.empty()) {
		Log::debug("No filename given for saving");
		return false;
	}
	if (const auto shadingMode = core::findVar(cfg::VoxEditShadingMode)) {
		const ShadingMode mode = shadingModeFromValue(shadingMode->intVal());
		_sceneGraph.node(_sceneGraph.root().id()).setProperty(SceneShadingModeProperty, (uint32_t)mode);
	}
	voxelformat::SaveContext saveCtx;
	saveCtx.thumbnailCreator = voxelrender::volumeThumbnail;
	const io::ArchivePtr &archive = io::openFilesystemArchive(_filesystem);
	if (voxelformat::saveFormat(_sceneGraph, file.name, &file.desc, archive, saveCtx)) {
		return true;
	}
	Log::warn("Failed to save to desired format (%s)", file.c_str());
	return false;
}

bool SceneManager::import(const core::String& file) {
	if (isLocked()) {
		return false;
	}
	if (file.empty()) {
		Log::error("Can't import model: No file given");
		return false;
	}
	io::FileDescription desc;
	desc.set(file);
	return loadTemplate(desc, nullptr, 0, true);
}

bool SceneManager::startOSMImport(const core::String &json, const gis::OSMSelection &selection) {
	if (isLocked() || isLoading() || json.empty() || !selection.valid()) {
		return false;
	}
	const float metersPerVoxel = core::getVar(cfg::VoxformatOSMMetersPerVoxel)->floatVal();
	const bool mergeTerrain = core::getVar(cfg::VoxformatOSMMergeTerrain)->boolVal();
	const core::UUID targetScene = _sceneGraph.root().uuid();
	core::SharedProgress *progress = &_sceneJobProgress;
	core::Future<SceneJobResult> future = app::async([json, selection, metersPerVoxel, mergeTerrain, targetScene, progress]() {
		SceneJobResult result;
		result.type = SceneJobType::ImportOSM;
		result.nodeUUID = targetScene;
		io::FileDescription file;
		file.set("selection.osm.json");
		const io::MemoryArchivePtr archive = io::openMemoryArchive();
		if (progress->cancelled()) {
			return result;
		}
		if (archive->add(file.name, (const uint8_t *)json.c_str(), json.size())) {
			voxelformat::LoadContext ctx;
			ctx.progress = progress;
			ctx.osmSelection = &selection;
			ctx.osmMetersPerVoxel = metersPerVoxel;
			ctx.osmMergeTerrain = &mergeTerrain;
			result.importedScene = core::make_shared<scenegraph::SceneGraph>();
			result.success = voxelformat::loadFormat(file, archive, *result.importedScene.get(), ctx);
		}
		if (!result.success && !progress->cancelled()) {
			result.error = _("Could not import the OpenStreetMap selection.");
		}
		return result;
	});
	return startActiveSceneJob(SceneJobType::ImportOSM, voxedit::sceneJobText(SceneJobType::ImportOSM), core::move(future));
}

bool SceneManager::importSceneGraph(scenegraph::SceneGraph &newSceneGraph, const core::String &name) {
	const voxel::Region &region = newSceneGraph.sceneRegion();
	const math::Vec3i centerOffset = region.isValid() ? region.getDimensionsInVoxels() / 2 : math::Vec3i(0);
	return importSceneGraph(newSceneGraph, name, {activeNode(), referencePosition() - centerOffset});
}

bool SceneManager::importSceneGraph(scenegraph::SceneGraph &newSceneGraph, const core::String &name,
									const ModelPlacement &placement) {
	if (isLocked() || newSceneGraph.root().children().empty()) {
		return false;
	}
	beforeSceneMutation();
	memento::ScopedMementoGroup mementoGroup(*_mementoHandler, "import");
	scenegraph::SceneGraphNode groupNode(scenegraph::SceneGraphNodeType::Group);
	groupNode.setName(name);
	groupNode.transform(0).setLocalTranslation(placement.translation);
	int importGroupNodeId = _sceneGraph.emplace(core::move(groupNode), placement.parent);
	if (importGroupNodeId == InvalidNodeId) {
		return false;
	}
	onNewNodeAdded(importGroupNodeId, false);
	const size_t previousSize = _sceneGraph.nodes().size();
	scenegraph::addSceneGraphNodes(_sceneGraph, newSceneGraph, importGroupNodeId, [this](int nodeId) {
		// Recompute cached world transforms under the import group, including on a quick drop.
		_sceneGraph.node(nodeId).transform().markDirtyParent();
		onNewNodeAdded(nodeId, false);
	});
	return _sceneGraph.nodes().size() > previousSize;
}

bool SceneManager::importDirectory(const core::String& directory, const io::FormatDescription *format, int depth) {
	if (isLocked()) {
		return false;
	}
	if (directory.empty()) {
		return false;
	}
	const io::ArchivePtr &archive = io::openFilesystemArchive(_filesystem, directory);
	io::ArchiveFiles entities;
	archive->list("", entities, "");
	if (entities.empty()) {
		Log::info("Could not find any model in %s", directory.c_str());
		return false;
	}

	memento::ScopedMementoGroup mementoGroup(*_mementoHandler, "importdirectory");
	bool state = false;
	scenegraph::SceneGraphNode groupNode(scenegraph::SceneGraphNodeType::Group);
	groupNode.setName(core::string::extractFilename(directory));
	int importGroupNodeId = _sceneGraph.emplace(core::move(groupNode), activeNode());

	for (const auto &e : entities) {
		if (format == nullptr && !voxelformat::isModelFormat(e.name)) {
			continue;
		}
		scenegraph::SceneGraph newSceneGraph;
		voxelformat::LoadContext loadCtx;
		io::FileDescription fileDesc;
		fileDesc.set(e.fullPath, format);
		if (!voxelformat::loadFormat(fileDesc, archive, newSceneGraph, loadCtx)) {
			Log::error("Failed to load %s", e.fullPath.c_str());
		} else {
			state |= scenegraph::addSceneGraphNodes(_sceneGraph, newSceneGraph, importGroupNodeId, [this] (int nodeId) {
				onNewNodeAdded(nodeId, false);
			}) > 0;
		}
	}
	return state;
}

bool SceneManager::load(const io::FileDescription& file) {
	if (file.empty()) {
		return false;
	}
	if (isLoading()) {
		Log::error("Failed to load '%s' - still loading another model", file.c_str());
		return false;
	}
	_loadingProgress.reset();
	_loadingProgress.setText(_("Loading"));
	const io::ArchivePtr &archive = io::openFilesystemArchive(_filesystem);
	core::SharedProgress *progress = &_loadingProgress;
	_loadingFuture = app::async([archive, file, progress] () {
		SceneLoadResult result;
		voxelformat::LoadContext loadCtx;
		loadCtx.progress = progress;
		if (voxelformat::loadFormat(file, archive, result.graph, loadCtx, &result.file.desc)) {
			result.file.name = file.name;
		}
		return result;
	});
	return true;
}

bool SceneManager::loadModel(const io::FileDescription &file, scenegraph::SceneGraph &graph, const uint8_t *data,
							 size_t size) const {
	io::ArchivePtr archive;
	if (data) {
		io::MemoryArchivePtr memory = io::openMemoryArchive();
		if (!memory->add(file.name, data, size)) {
			return false;
		}
		archive = memory;
	} else {
		archive = io::openFilesystemArchive(_filesystem);
	}
	voxelformat::LoadContext loadCtx;
	return voxelformat::loadFormat(file, archive, graph, loadCtx);
}

bool SceneManager::loadTemplate(const io::FileDescription &file, const uint8_t *data, size_t size, bool addToScene) {
	scenegraph::SceneGraph newSceneGraph;
	if (isLocked() || isLoading() || !loadModel(file, newSceneGraph, data, size)) {
		return false;
	}
	if (addToScene) {
		return importSceneGraph(newSceneGraph, core::string::extractFilename(file.name));
	}
	convertLegacySun(newSceneGraph, true);
	return loadSceneGraph(core::move(newSceneGraph));
}

void SceneManager::setMousePos(int x, int y) {
	if (_mouseLookActive) {
		// In mouselook mode, delta comes from relative mouse input via setMouseDelta().
		// Still update the cursor position so ray casting / brush placement works.
		_mouseCursor.x = x;
		_mouseCursor.y = y;
		_traceViaMouse = true;
		return;
	}
	if (_mouseCursor.x == x && _mouseCursor.y == y) {
		_mouseCursorDelta.x = 0;
		_mouseCursorDelta.y = 0;
		return;
	}
	_mouseCursorDelta.x = x - _mouseCursor.x;
	_mouseCursorDelta.y = y - _mouseCursor.y;
	_mouseCursor.x = x;
	_mouseCursor.y = y;
	// moving the mouse would trigger mouse tracing again
	// TODO: maybe only do this if a mouse button was pressed?
	_traceViaMouse = true;
}

void SceneManager::setMouseLook(bool active) {
	_mouseLookActive = active;
	if (active) {
		if (_camera != nullptr) {
			_preMouselookRotationType = (uint8_t)_camera->rotationType();
			_camera->setRotationType(video::CameraRotationType::Eye);
		}
	} else {
		if (_camera != nullptr) {
			if ((video::CameraRotationType)_preMouselookRotationType == video::CameraRotationType::Target) {
				const math::Vec3f newTarget = _camera->worldPosition() + _camera->forward() * _camera->targetDistance();
				_camera->setTarget(newTarget);
			}
			_camera->setRotationType((video::CameraRotationType)_preMouselookRotationType);
		}
		_mouseCursorDelta = {0, 0};
	}
}

void SceneManager::setMouseDelta(int dx, int dy) {
	_mouseCursorDelta.x = dx;
	_mouseCursorDelta.y = dy;
}

void SceneManager::applyTouchCameraInput(video::Camera &camera, bool fixedCamera, const math::Vec2f &delta, float zoom) {
	if (_pan.pressed()) {
		_camMovement->pan(camera, (int)delta.x, (int)delta.y);
	}
	if (_rotate.pressed() && !fixedCamera) {
		_camMovement->rotate(camera, delta.x, delta.y);
	}
	if (zoom != 0.0f) {
		_camMovement->zoom(camera, zoom);
	}
}

math::Mat4f SceneManager::worldMatrix(scenegraph::FrameIndex frameIdx, bool applyTransforms) const {
	const int nodeId = _sceneGraph.activeNode();
	const scenegraph::SceneGraphNode &node = _sceneGraph.node(nodeId);
	return _sceneGraph.worldMatrix(node, frameIdx, applyTransforms);
}

void SceneManager::modified(int nodeId, const voxel::Region& modifiedRegion, SceneModifiedFlags flags, uint64_t renderRegionMillis) {
	++_volumeEditSerial;
	const bool markUndo = (flags & SceneModifiedFlags::MarkUndo) == SceneModifiedFlags::MarkUndo;
	Log::debug("Modified node %i, record undo state: %s", nodeId, markUndo ? "true" : "false");
	voxel::logRegion("Modified", modifiedRegion);
	if (markUndo) {
		const scenegraph::SceneGraphNode &node = _sceneGraph.node(nodeId);
		_mementoHandler->markModification(_sceneGraph, node, modifiedRegion);
	}
	const bool updateRegion = (flags & SceneModifiedFlags::UpdateRendererRegion) == SceneModifiedFlags::UpdateRendererRegion;
	if (updateRegion && modifiedRegion.isValid()) {
		Log::debug("Modify region for nodeid %i", nodeId);
		_sceneRenderer->updateNodeRegion(_sceneGraph.node(nodeId).uuid(), modifiedRegion);
		_modifier->setHighlightRegion(modifiedRegion, renderRegionMillis);
	}
	const bool invalidateNodeCache = (flags & SceneModifiedFlags::InvalidateNodeCache) == SceneModifiedFlags::InvalidateNodeCache;
	if (invalidateNodeCache) {
		// TODO: SELECTION: TODO: PERF this invalidates the cache too often - if nothing regarding selection was changed, we should keep the cache.
		_selectionRegionCache.invalidate(_sceneGraph.node(nodeId).uuid());
	}
	markDirty();
	const bool resetTrace = (flags & SceneModifiedFlags::ResetTrace) == SceneModifiedFlags::ResetTrace;
	if (resetTrace) {
		resetLastTrace();
	}
}

void SceneManager::modified(const core::UUID &nodeUUID, const voxel::Region &modifiedRegion, SceneModifiedFlags flags,
							uint64_t renderRegionMillis) {
	if (const scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(nodeUUID)) {
		modified(node->id(), modifiedRegion, flags, renderRegionMillis);
	}
}

int SceneManager::nodeColorToNewNode(const voxel::Voxel voxelColor) {
	beforeSceneMutation();
	const int nodeId = _sceneGraph.activeNode();
	return nodeColorToNewNode(nodeId, voxelColor);
}

int SceneManager::nodeColorToNewNode(int nodeId, const voxel::Voxel voxelColor) {
	beforeSceneMutation();
	scenegraph::SceneGraphNode &node = _sceneGraph.node(nodeId);
	voxel::RawVolume *v = _sceneGraph.resolveVolume(node);
	if (v == nullptr) {
		return InvalidNodeId;
	}
	const voxel::Region &region = v->region();
	voxel::RawVolume* newVolume = new voxel::RawVolume(region);
	voxel::RawVolumeWrapper wrapper = _modifier->createRawVolumeWrapper(v);
	auto func = [&] (int32_t x, int32_t y, int32_t z, const voxel::Voxel& voxel) {
		newVolume->setVoxel(x, y, z, voxel);
		wrapper.setVoxel(x, y, z, voxel::Voxel());
	};
	voxelutil::visitVolumeParallel(wrapper, func, voxelutil::VisitVoxelColor(voxelColor.getColor()));
	modified(nodeId, wrapper.dirtyRegion());
	scenegraph::SceneGraphNode newNode(scenegraph::SceneGraphNodeType::Model);
	copyNode(node, newNode, false, true);
	newNode.setVolume(newVolume);
	newNode.setName(core::String::format("color: %i", (int)voxelColor.getColor()));
	return moveNodeToSceneGraph(newNode, _sceneGraph.parentId(node));
}

int SceneManager::nodeColorToNewNode(int nodeId, const core::Buffer<uint8_t> &paletteIndices) {
	beforeSceneMutation();
	if (paletteIndices.empty()) {
		return InvalidNodeId;
	}
	if (paletteIndices.size() == 1u) {
		return nodeColorToNewNode(nodeId, voxel::createVoxel(_sceneGraph.node(nodeId).palette(), paletteIndices[0]));
	}
	scenegraph::SceneGraphNode &node = _sceneGraph.node(nodeId);
	voxel::RawVolume *v = _sceneGraph.resolveVolume(node);
	if (v == nullptr) {
		return InvalidNodeId;
	}
	core::BitSet<palette::PaletteMaxColors> wanted;
	core::String nameSuffix;
	for (uint8_t idx : paletteIndices) {
		wanted.set(idx, true);
		if (!nameSuffix.empty()) {
			nameSuffix.append(",");
		}
		nameSuffix.append(core::String::format("%i", (int)idx));
	}
	const voxel::Region &region = v->region();
	voxel::RawVolume *newVolume = new voxel::RawVolume(region);
	voxel::RawVolumeWrapper wrapper = _modifier->createRawVolumeWrapper(v);
	auto func = [&](int32_t x, int32_t y, int32_t z, const voxel::Voxel &voxel) {
		newVolume->setVoxel(x, y, z, voxel);
		wrapper.setVoxel(x, y, z, voxel::Voxel());
	};
	auto condition = [&wanted](const auto &sampler) {
		const voxel::Voxel &voxel = sampler.voxel();
		if (voxel::isAir(voxel.getMaterial())) {
			return false;
		}
		return wanted[voxel.getColor()];
	};
	voxelutil::visitVolumeParallel(wrapper, func, condition);
	modified(nodeId, wrapper.dirtyRegion());
	scenegraph::SceneGraphNode newNode(scenegraph::SceneGraphNodeType::Model);
	copyNode(node, newNode, false, true);
	newNode.setVolume(newVolume);
	newNode.setName(core::String::format("colors: %s", nameSuffix.c_str()));
	return moveNodeToSceneGraph(newNode, _sceneGraph.parentId(node));
}

void SceneManager::nodeScaleUp(int nodeId) {
	beforeSceneMutation();
	voxel::RawVolume* v = volume(nodeId);
	if (v == nullptr) {
		return;
	}
	voxel::RawVolume *destVolume = voxelutil::scaleUp(*v);
	if (destVolume == nullptr) {
		return;
	}
	if (!setNewVolume(nodeId, destVolume, true)) {
		delete destVolume;
		return;
	}
	modified(nodeId, destVolume->region());
}

void SceneManager::nodeScaleDown(int nodeId) {
	beforeSceneMutation();
	voxel::RawVolume* v = volume(nodeId);
	if (v == nullptr) {
		return;
	}
	const voxel::Region srcRegion = v->region();
	const math::Vec3i& targetDimensionsHalf = (srcRegion.getDimensionsInVoxels() / 2) - 1;
	if (targetDimensionsHalf.x < 0 || targetDimensionsHalf.y < 0 || targetDimensionsHalf.z < 0) {
		Log::debug("Can't scale anymore");
		return;
	}
	const voxel::Region destRegion(srcRegion.getLowerCorner(), srcRegion.getLowerCorner() + targetDimensionsHalf);
	voxel::RawVolume* destVolume = new voxel::RawVolume(destRegion);
	voxelutil::scaleDown(*v, _sceneGraph.node(nodeId).palette(), *destVolume);
	if (!setNewVolume(nodeId, destVolume, true)) {
		delete destVolume;
		return;
	}
	modified(nodeId, srcRegion);
}

void SceneManager::nodeSplitObjects(int nodeId) {
	beforeSceneMutation();
	scenegraph::SceneGraphNode* node = sceneGraphModelNode(nodeId);
	if (node == nullptr) {
		return;
	}
	core::Buffer<voxel::RawVolume *> volumes = voxelutil::splitObjects(node->volume());
	if (volumes.empty()) {
		return;
	}

	for (voxel::RawVolume *newVolume : volumes) {
		scenegraph::SceneGraphNode newNode(scenegraph::SceneGraphNodeType::Model);
		newNode.setVolume(newVolume);
		newNode.setName(node->name());
		newNode.setPalette(node->palette());
		moveNodeToSceneGraph(newNode, nodeId);
	}
}

void SceneManager::nodeCrop(int nodeId) {
	beforeSceneMutation();
	scenegraph::SceneGraphNode* node = sceneGraphModelNode(nodeId);
	if (node == nullptr) {
		return;
	}
	voxel::RawVolume* newVolume = voxelutil::cropVolume(node->volume());
	if (newVolume == nullptr) {
		return;
	}
	if (!setNewVolume(nodeId, newVolume, true)) {
		delete newVolume;
		return;
	}
	modified(nodeId, newVolume->region());
}

bool SceneManager::startCropSceneJob(const core::UUID &nodeUUID, const core::String &text) {
	scenegraph::SceneGraphNode *node = sceneGraphModelNodeByUUID(nodeUUID);
	if (node == nullptr || node->volume() == nullptr) {
		return false;
	}

	voxel::RawVolume *snapshot = new voxel::RawVolume(*node->volume());
	core::SharedProgress *progress = &_sceneJobProgress;
	core::Future<SceneJobResult> future = app::async([nodeUUID, snapshot, progress]() {
		core::ProgressScope scope(*progress);
		SceneJobResult result;
		result.type = SceneJobType::CropVolume;
		result.nodeUUID = nodeUUID;

		progress->setProgress(0.0f);
		voxel::RawVolume *newVolume = voxelutil::cropVolume(snapshot);
		delete snapshot;
		if (newVolume == nullptr) {
			result.error = "Failed to crop volume";
			return result;
		}
		progress->setProgress(1.0f);
		result.volume = newVolume;
		result.modifiedRegion = newVolume->region();
		result.success = true;
		return result;
	});
	return startActiveSceneJob(SceneJobType::CropVolume, text, core::move(future));
}

bool SceneManager::startScaleUpSceneJob(const core::UUID &nodeUUID, const core::String &text) {
	scenegraph::SceneGraphNode *node = sceneGraphModelNodeByUUID(nodeUUID);
	if (node == nullptr || node->volume() == nullptr) {
		return false;
	}

	voxel::RawVolume *snapshot = new voxel::RawVolume(*node->volume());
	core::SharedProgress *progress = &_sceneJobProgress;
	core::Future<SceneJobResult> future = app::async([nodeUUID, snapshot, progress]() {
		core::ProgressScope scope(*progress);
		SceneJobResult result;
		result.type = SceneJobType::ScaleUpVolume;
		result.nodeUUID = nodeUUID;

		progress->setProgress(0.0f);
		voxel::RawVolume *newVolume = voxelutil::scaleUp(*snapshot);
		delete snapshot;
		if (newVolume == nullptr) {
			result.error = "Failed to scale up volume";
			return result;
		}
		progress->setProgress(1.0f);
		result.volume = newVolume;
		result.modifiedRegion = newVolume->region();
		result.success = true;
		return result;
	});
	return startActiveSceneJob(SceneJobType::ScaleUpVolume, text, core::move(future));
}

bool SceneManager::startScaleDownSceneJob(const core::UUID &nodeUUID, const core::String &text) {
	scenegraph::SceneGraphNode *node = sceneGraphModelNodeByUUID(nodeUUID);
	if (node == nullptr || node->volume() == nullptr) {
		return false;
	}

	const voxel::Region srcRegion = node->volume()->region();
	const math::Vec3i &targetDimensionsHalf = (srcRegion.getDimensionsInVoxels() / 2) - 1;
	if (targetDimensionsHalf.x < 0 || targetDimensionsHalf.y < 0 || targetDimensionsHalf.z < 0) {
		Log::debug("Can't scale anymore");
		return false;
	}
	const palette::Palette palette = node->palette();
	voxel::RawVolume *snapshot = new voxel::RawVolume(*node->volume());
	core::SharedProgress *progress = &_sceneJobProgress;
	core::Future<SceneJobResult> future = app::async([nodeUUID, snapshot, srcRegion, targetDimensionsHalf, palette, progress]() {
		core::ProgressScope scope(*progress);
		SceneJobResult result;
		result.type = SceneJobType::ScaleDownVolume;
		result.nodeUUID = nodeUUID;

		progress->setProgress(0.0f);
		const voxel::Region destRegion(srcRegion.getLowerCorner(), srcRegion.getLowerCorner() + targetDimensionsHalf);
		voxel::RawVolume *newVolume = new voxel::RawVolume(destRegion);
		voxelutil::scaleDown(*snapshot, palette, *newVolume);
		delete snapshot;
		progress->setProgress(1.0f);
		result.volume = newVolume;
		result.modifiedRegion = srcRegion;
		result.success = true;
		return result;
	});
	return startActiveSceneJob(SceneJobType::ScaleDownVolume, text, core::move(future));
}

bool SceneManager::startResizeSceneJob(const SceneJobRequest &request) {
	scenegraph::SceneGraphNode *node = sceneGraphModelNodeByUUID(request.nodeUUID);
	if (node == nullptr || node->volume() == nullptr || !request.region.isValid()) {
		return false;
	}

	const voxel::Region oldRegion = node->volume()->region();
	const voxel::Region newRegion = request.region;
	voxel::RawVolume *snapshot = new voxel::RawVolume(*node->volume());
	core::SharedProgress *progress = &_sceneJobProgress;
	core::Future<SceneJobResult> future = app::async([nodeUUID = request.nodeUUID, snapshot, oldRegion, newRegion, progress]() {
		core::ProgressScope scope(*progress);
		SceneJobResult result;
		result.type = SceneJobType::ResizeVolume;
		result.nodeUUID = nodeUUID;

		progress->setProgress(0.0f);
		voxel::RawVolume *newVolume = voxelutil::resize(snapshot, newRegion);
		delete snapshot;
		if (newVolume == nullptr) {
			result.error = "Failed to resize volume";
			return result;
		}
		progress->setProgress(1.0f);
		result.volume = newVolume;
		result.modifiedRegion = sceneJobModifiedRegionForResize(oldRegion, newRegion);
		result.success = true;
		return result;
	});
	return startActiveSceneJob(SceneJobType::ResizeVolume, request.text, core::move(future));
}

bool SceneManager::startVolumeOperationSceneJob(const SceneJobRequest &request) {
	beforeSceneMutation();
	scenegraph::SceneGraphNode *node = sceneGraphModelNodeByUUID(request.nodeUUID);
	if (node == nullptr || node->volume() == nullptr) {
		return false;
	}
	voxel::Region selectionRegion = voxel::Region::InvalidRegion;
	if (request.type == SceneJobType::DeleteSelectedVolume) {
		selectionRegion = selectionCalculateRegion(*node);
		if (!selectionRegion.isValid()) {
			return false;
		}
	}

	voxel::RawVolume *snapshot = new voxel::RawVolume(*node->volume());
	core::SharedProgress *progress = &_sceneJobProgress;
	core::Future<SceneJobResult> future = app::async([request, snapshot, selectionRegion, progress]() {
		core::ProgressScope scope(*progress);
		return makeVolumeOperationSceneJobResult(request.type, request.nodeUUID, snapshot, selectionRegion,
												 request.voxel, request.overrideVoxels);
	});
	return startActiveSceneJob(request.type, request.text, core::move(future));
}

bool SceneManager::startSplitObjectsSceneJob(const core::UUID &nodeUUID, const core::String &text) {
	scenegraph::SceneGraphNode *node = sceneGraphModelNodeByUUID(nodeUUID);
	if (node == nullptr || node->volume() == nullptr) {
		return false;
	}

	const core::UUID parentNodeUUID = node->uuid();
	const core::String name = node->name();
	const palette::Palette palette = node->palette();
	voxel::RawVolume *snapshot = new voxel::RawVolume(*node->volume());
	core::SharedProgress *progress = &_sceneJobProgress;
	core::Future<SceneJobResult> future = app::async([nodeUUID, parentNodeUUID, name, palette, snapshot, progress]() {
		core::ProgressScope scope(*progress);
		SceneJobResult result;
		result.type = SceneJobType::SplitObjects;
		result.nodeUUID = nodeUUID;

		progress->setProgress(0.0f);
		core::Buffer<voxel::RawVolume *> volumes = voxelutil::splitObjects(snapshot);
		delete snapshot;
		if (volumes.empty()) {
			result.error = "No objects to split";
			return result;
		}
		const int volumeCount = (int)volumes.size();
		for (int i = 0; i < volumeCount; ++i) {
			voxel::RawVolume *volume = volumes[i];
			SceneJobNewNode newNode;
			newNode.sourceNodeUUID = nodeUUID;
			newNode.parentNodeUUID = parentNodeUUID;
			newNode.name = name;
			newNode.palette = palette;
			newNode.volume = volume;
			result.newNodes.push_back(core::move(newNode));
			progress->setProgress(((float)(i + 1)) / (float)volumeCount);
		}
		result.success = true;
		return result;
	});
	return startActiveSceneJob(SceneJobType::SplitObjects, text, core::move(future));
}

bool SceneManager::startColorToModelSceneJob(const SceneJobRequest &request) {
	scenegraph::SceneGraphNode *node = sceneGraphModelNodeByUUID(request.nodeUUID);
	if (node == nullptr || node->volume() == nullptr || request.paletteIndices.empty()) {
		return false;
	}

	core::UUID parentNodeUUID;
	if (scenegraph::SceneGraphNode *parentNode = sceneGraphNode(_sceneGraph.parentId(*node))) {
		parentNodeUUID = parentNode->uuid();
	}
	const palette::Palette palette = node->palette();
	core::String nameSuffix;
	for (uint8_t idx : request.paletteIndices) {
		if (!nameSuffix.empty()) {
			nameSuffix.append(",");
		}
		nameSuffix.append(core::String::format("%i", (int)idx));
	}
	core::BitSet<palette::PaletteMaxColors> wanted;
	for (uint8_t idx : request.paletteIndices) {
		wanted.set(idx, true);
	}

	voxel::RawVolume *snapshot = new voxel::RawVolume(*node->volume());
	core::SharedProgress *progress = &_sceneJobProgress;
	core::Future<SceneJobResult> future =
		app::async([request, parentNodeUUID, palette, nameSuffix, wanted, snapshot, progress]() {
		core::ProgressScope scope(*progress);
		SceneJobResult result;
		result.type = SceneJobType::ColorToModel;
		result.nodeUUID = request.nodeUUID;

		progress->setProgress(0.0f);
		const voxel::Region region = snapshot->region();
		voxel::RawVolume *newVolume = new voxel::RawVolume(region);
		voxel::RawVolumeWrapper wrapper(snapshot);
		auto func = [&](int32_t x, int32_t y, int32_t z, const voxel::Voxel &voxel) {
			newVolume->setVoxel(x, y, z, voxel);
			wrapper.setVoxel(x, y, z, voxel::Voxel());
		};
		auto condition = [&wanted](const auto &sampler) {
			const voxel::Voxel &voxel = sampler.voxel();
			if (voxel::isAir(voxel.getMaterial())) {
				return false;
			}
			return wanted[voxel.getColor()];
		};
		voxelutil::visitVolumeParallel(wrapper, func, condition);
		progress->setProgress(0.8f);
		if (!wrapper.dirtyRegion().isValid()) {
			delete snapshot;
			delete newVolume;
			result.error = "No matching colors found";
			return result;
		}

		result.volume = snapshot;
		result.modifiedRegion = wrapper.dirtyRegion();
		SceneJobNewNode newNode;
		newNode.sourceNodeUUID = request.nodeUUID;
		newNode.parentNodeUUID = parentNodeUUID;
		newNode.name = core::String::format("colors: %s", nameSuffix.c_str());
		newNode.palette = palette;
		newNode.volume = newVolume;
		result.newNodes.push_back(core::move(newNode));
		progress->setProgress(1.0f);
		result.success = true;
		return result;
	});
	return startActiveSceneJob(SceneJobType::ColorToModel, request.text, core::move(future));
}

bool SceneManager::startSplatMergeSceneJob(const core::UUID &nodeUUID, const core::String &text) {
	scenegraph::SceneGraphNode *sourceNode = sceneGraphModelNodeByUUID(nodeUUID);
	if (sourceNode == nullptr) {
		Log::warn("splatmerge: no valid source node");
		return false;
	}
	const voxel::RawVolume *sourceVolume = _sceneGraph.resolveVolume(*sourceNode);
	if (sourceVolume == nullptr) {
		Log::warn("splatmerge: source node has no volume");
		return false;
	}

	const scenegraph::FrameTransform &srcTransform = _sceneGraph.transformForFrame(*sourceNode, _currentFrameIdx);
	const math::Mat4f sourceWorldMatrix = srcTransform.worldMatrix();
	const math::Vec3f sourcePivot = sourceNode->pivot();
	const bool transformSource = !srcTransform.isIdentity();
	const palette::Palette sourcePalette = sourceNode->palette();
	voxel::RawVolume *sourceSnapshot = new voxel::RawVolume(*sourceVolume);

	core::DynamicArray<SceneJobSplatTarget> targets;
	for (auto iter = _sceneGraph.beginModel(); iter != _sceneGraph.end(); ++iter) {
		scenegraph::SceneGraphNode &targetNode = *iter;
		if (targetNode.uuid() == nodeUUID || !targetNode.isModelNode() || targetNode.volume() == nullptr) {
			continue;
		}
		const voxel::Region targetWorldRegion = _sceneGraph.sceneRegion(targetNode, _currentFrameIdx);
		if (!targetWorldRegion.isValid()) {
			continue;
		}
		SceneJobSplatTarget target;
		target.nodeUUID = targetNode.uuid();
		target.volume = new voxel::RawVolume(*targetNode.volume());
		target.palette = targetNode.palette();
		target.worldRegion = targetWorldRegion;
		targets.push_back(core::move(target));
	}
	if (targets.empty()) {
		delete sourceSnapshot;
		return false;
	}

	core::SharedProgress *progress = &_sceneJobProgress;
	core::Future<SceneJobResult> future = app::async([nodeUUID, sourceSnapshot, sourcePalette, sourceWorldMatrix, sourcePivot,
													 transformSource, targets = core::move(targets), progress]() mutable {
		core::ProgressScope scope(*progress);
		SceneJobResult result;
		result.type = SceneJobType::SplatMerge;
		result.nodeUUID = nodeUUID;

		progress->setProgress(0.0f);
		core::ScopedPtr<voxel::RawVolume> bakedSource;
		const voxel::RawVolume *worldSource = sourceSnapshot;
		if (transformSource) {
			bakedSource = voxelutil::applyTransformToVolume(*sourceSnapshot, sourceWorldMatrix, sourcePivot);
			worldSource = &(*bakedSource);
		}
		if (worldSource == nullptr) {
			delete sourceSnapshot;
			result.error = "Failed to transform source volume";
			return result;
		}
		const voxel::Region &sourceWorldRegion = worldSource->region();
		int mergedCount = 0;
		const int targetCount = (int)targets.size();
		core::StepProgress steps(*progress, core_max(1, targetCount));
		for (int i = 0; i < targetCount; ++i) {
			SceneJobSplatTarget &target = targets[i];
			steps.report(i, 0.0f);
			if (!voxel::intersects(sourceWorldRegion, target.worldRegion)) {
				steps.report(i, 1.0f);
				continue;
			}
			voxel::Region worldOverlap = sourceWorldRegion;
			worldOverlap.cropTo(target.worldRegion);
			const math::Vec3i worldToLocal =
				target.volume->region().getLowerCorner() - target.worldRegion.getLowerCorner();
			const voxel::Region targetLocalOverlap(worldOverlap.getLowerCorner() + worldToLocal,
												   worldOverlap.getUpperCorner() + worldToLocal);
			const int count = voxelutil::mergeVolumes(target.volume, target.palette, worldSource, sourcePalette,
													  targetLocalOverlap, worldOverlap);
			if (count <= 0) {
				steps.report(i, 1.0f);
				continue;
			}
			SceneJobVolumeResult volumeResult;
			volumeResult.nodeUUID = target.nodeUUID;
			volumeResult.volume = target.volume;
			volumeResult.modifiedRegion = targetLocalOverlap;
			target.volume = nullptr;
			result.volumes.push_back(core::move(volumeResult));
			mergedCount += count;
			steps.report(i, 1.0f);
		}
		delete sourceSnapshot;
		if (mergedCount == 0) {
			result.error = "No overlapping nodes found";
			return result;
		}
		progress->setProgress(1.0f);
		result.removeSourceNode = true;
		result.success = true;
		return result;
	});
	return startActiveSceneJob(SceneJobType::SplatMerge, text, core::move(future));
}

// TODO: not yet working for reference nodes
void SceneManager::nodeBakeTransform(int nodeId) {
	beforeSceneMutation();
	if (isLocked()) {
		return;
	}
	scenegraph::SceneGraphNode *node = sceneGraphModelNode(nodeId);
	if (node == nullptr) {
		return;
	}
	const scenegraph::FrameTransform &transform = _sceneGraph.transformForFrame(*node, _currentFrameIdx);
	voxel::RawVolume *newVolume =
		voxelutil::applyTransformToVolume(_sceneGraph.resolveVolume(*node), transform.worldMatrix(), node->pivot());
	if (newVolume == nullptr) {
		return;
	}
	memento::ScopedMementoGroup mementoGroup(*_mementoHandler, "applytransform");
	if (!setNewVolume(nodeId, newVolume, true)) {
		delete newVolume;
		return;
	}
	scenegraph::KeyFrameIndex keyFrameIdx = node->keyFrameForFrame(_currentFrameIdx);
	scenegraph::SceneGraphTransform &nodeTransform = node->transform(keyFrameIdx);
	nodeTransform.setWorldMatrix(math::Mat4f(1.0f));
	node->setPivot(math::Vec3f(0.0f));
	if (nodeTransform.dirty()) {
		nodeTransform.update(_sceneGraph, *node, _currentFrameIdx, false);
		nodeKeyFramesChanged(*node);
	}
	modified(nodeId, newVolume->region());
}

void SceneManager::nodeResize(int nodeId, const math::Vec3i& size) {
	beforeSceneMutation();
	if (isLocked()) {
		return;
	}
	voxel::RawVolume* v = volume(nodeId);
	if (v == nullptr) {
		return;
	}
	voxel::Region region = v->region();
	region.shiftUpperCorner(size);
	nodeResize(nodeId, region);
}

void SceneManager::nodeResize(int nodeId, const voxel::Region &region) {
	beforeSceneMutation();
	if (isLocked()) {
		return;
	}
	if (!region.isValid()) {
		return;
	}
	voxel::RawVolume* v = volume(nodeId);
	if (v == nullptr) {
		Log::error("Failed to lookup volume for node %i", nodeId);
		return;
	}
	const voxel::Region oldRegion = v->region();
	Log::debug("Resize volume from %s to %s", oldRegion.toString().c_str(), region.toString().c_str());
	voxel::RawVolume* newVolume = voxelutil::resize(v, region);
	if (newVolume == nullptr) {
		return;
	}
	if (!setNewVolume(nodeId, newVolume, false)) {
		delete newVolume;
		return;
	}
	// Use the enclosing region of old and new to ensure the memento captures all changes
	// and the undo/redo can properly restore the volume in both directions
	const voxel::Region modifiedRegion(
		math::min(oldRegion.getLowerCorner(), region.getLowerCorner()),
		math::max(oldRegion.getUpperCorner(), region.getUpperCorner())
	);
	const math::Vec3i oldMins = oldRegion.getLowerCorner();
	const math::Vec3i oldMaxs = oldRegion.getUpperCorner();
	const math::Vec3i mins = region.getLowerCorner();
	const math::Vec3i maxs = region.getUpperCorner();
	if (math::all(math::greaterThanEqual(maxs, oldMaxs)) && math::all(math::lessThanEqual(mins, oldMins))) {
		// No re-extraction needed if only new empty voxels were added, but still
		// record the memento state with a valid region for undo/redo and network
		modified(nodeId, modifiedRegion, SceneModifiedFlags::NoRegionUpdate);
	} else {
		modified(nodeId, modifiedRegion);
	}

	if (activeNode() == nodeId) {
		const math::Vec3i &refPos = referencePosition();
		if (!region.containsPoint(refPos)) {
			setReferencePosition(region.getCenter());
		}
	}
}

void SceneManager::nodeRescaleContent(int nodeId, const math::Vec3i &targetSize) {
	beforeSceneMutation();
	if (isLocked()) {
		return;
	}
	voxel::RawVolume *vol = volume(nodeId);
	if (vol == nullptr) {
		Log::error("Failed to lookup volume for node %i", nodeId);
		return;
	}
	const math::Vec3i currentSize = vol->region().getDimensionsInVoxels();
	if (targetSize.x <= 0 || targetSize.y <= 0 || targetSize.z <= 0) {
		Log::warn("Invalid target size for rescale");
		return;
	}
	const math::Vec3f scale = math::Vec3f(targetSize) / math::Vec3f(currentSize);
	voxel::RawVolume *scaledVolume = voxelutil::scaleVolume(vol, scale);
	if (scaledVolume == nullptr) {
		Log::error("Failed to rescale volume for node %i", nodeId);
		return;
	}
	if (!setNewVolume(nodeId, scaledVolume, false)) {
		delete scaledVolume;
		return;
	}
	modified(nodeId, scaledVolume->region());
}

void SceneManager::nodeGroupResize(const math::Vec3i& size) {
	nodeForeachGroup([&](const core::UUID &nodeUUID) {
		nodeResize(nodeUUID, size);
	});
}

voxel::RawVolume* SceneManager::volume(int nodeId) {
	if (nodeId == InvalidNodeId) {
		return nullptr;
	}
	if (scenegraph::SceneGraphNode* node = sceneGraphNode(nodeId)) {
		return _sceneGraph.resolveVolume(*node);
	}
	return nullptr;
}

voxel::RawVolume *SceneManager::volume(const core::UUID &nodeUUID) {
	if (scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(nodeUUID)) {
		return volume(node->id());
	}
	return nullptr;
}

const voxel::RawVolume* SceneManager::volume(int nodeId) const {
	const scenegraph::SceneGraphNode* node = sceneGraphNode(nodeId);
	core_assert_msg(node != nullptr, "Node with id %i wasn't found in the scene graph", nodeId);
	if (node == nullptr) {
		return nullptr;
	}
	return _sceneGraph.resolveVolume(*node);
}

const voxel::RawVolume *SceneManager::volume(const core::UUID &nodeUUID) const {
	const scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(nodeUUID);
	if (node == nullptr) {
		return nullptr;
	}
	return _sceneGraph.resolveVolume(*node);
}

int SceneManager::activeNode() const {
	return _sceneGraph.activeNode();
}

const core::UUID &SceneManager::activeNodeUUID() const {
	return _sceneGraph.activeNodeUUID();
}

scenegraph::SceneGraphNodeCamera *SceneManager::activeCameraNode() {
	return _sceneGraph.activeCameraNode();
}

palette::Palette &SceneManager::activePalette() const {
	const int nodeId = activeNode();
	if (!_sceneGraph.hasNode(nodeId)) {
		return _sceneGraph.firstPalette();
	}
	return _sceneGraph.node(nodeId).palette();
}

void SceneManager::setPaletteColorSelection(const core::Buffer<uint8_t> &indices) {
	_paletteColorSelection = indices;
	if (_modifier == nullptr) {
		return;
	}
	PaintBrush &paintBrush = _modifier->paintBrush();
	if (indices.size() > 1) {
		paintBrush.setColorPool(indices);
	} else {
		paintBrush.clearColorPool();
	}
}

const core::Buffer<uint8_t> &SceneManager::paletteColorSelection() const {
	return _paletteColorSelection;
}

bool SceneManager::hasPaletteColorMultiSelection() const {
	return _paletteColorSelection.size() > 1;
}

bool SceneManager::setActivePalette(const palette::Palette &palette, bool searchBestColors) {
	beforeSceneMutation();
	if (isLocked()) {
		return false;
	}
	const int nodeId = activeNode();
	if (!_sceneGraph.hasNode(nodeId)) {
		Log::warn("Failed to set the active palette - node with id %i not found", nodeId);
		return false;
	}
	scenegraph::SceneGraphNode &node = _sceneGraph.node(nodeId);
	if (node.type() != scenegraph::SceneGraphNodeType::Model) {
		Log::warn("Failed to set the active palette - node with id %i is no model node", nodeId);
		return false;
	}
	memento::ScopedMementoGroup mementoGroup(*_mementoHandler, "palette");
	if (searchBestColors) {
		const voxel::Region dirtyRegion = node.remapToPalette(palette);
		if (!dirtyRegion.isValid()) {
			Log::warn("Remapping palette indices failed");
			return false;
		}
		modified(nodeId, dirtyRegion);
	}
	node.setPalette(palette);
	_mementoHandler->markPaletteChange(_sceneGraph, node);
	return true;
}

voxel::RawVolume* SceneManager::activeVolume() {
	const int nodeId = activeNode();
	if (nodeId == InvalidNodeId) {
		Log::error("No active node in scene graph");
		return nullptr;
	}
	return volume(nodeId);
}

bool SceneManager::mementoRename(const memento::MementoState& s) {
	const core::String &uuidStr = s.nodeUUID.str();
	Log::debug("Memento: rename of node %s (%s)", uuidStr.c_str(), s.name.c_str());
	if (scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(s.nodeUUID)) {
		return nodeRename(*node, s.name);
	}
	Log::warn("Failed to handle memento state - node id %s not found (%s)", uuidStr.c_str(), s.name.c_str());
	return false;
}

bool SceneManager::mementoProperties(const memento::MementoState& s) {
	const core::String &uuidStr = s.nodeUUID.str();
	Log::debug("Memento: properties of node %s (%s)", uuidStr.c_str(), s.name.c_str());
	if (scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(s.nodeUUID)) {
		nodeReplaceProperties(*node, s.properties, s.blobData);
		return true;
	}
	return false;
}

bool SceneManager::mementoIKConstraint(const memento::MementoState& s) {
	const core::String &uuidStr = s.nodeUUID.str();
	Log::debug("Memento: IK constraint of node %s (%s)", uuidStr.c_str(), s.name.c_str());
	if (scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(s.nodeUUID)) {
		if (s.ikConstraint.hasValue()) {
			node->setIkConstraint(*s.ikConstraint.value());
		} else {
			node->removeIkConstraint();
		}
		_mementoHandler->markIKConstraintChange(_sceneGraph, *node);
		return true;
	}
	return false;
}

bool SceneManager::mementoAnimations(const memento::MementoState &s) {
	Log::debug("Memento: animations for scene");
	core_assert(s.stringList.hasValue());
	const core::DynamicArray<core::String> *animations = s.stringList.value();
	if (animations == nullptr) {
		return false;
	}
	if (!_sceneGraph.setAnimations(*animations)) {
		return false;
	}
	_mementoHandler->markAnimationAdded(_sceneGraph, "");
	return true;
}

bool SceneManager::mementoKeyFrames(const memento::MementoState& s) {
	const core::String &uuidStr = s.nodeUUID.str();
	Log::debug("Memento: keyframes of node %s (%s)", uuidStr.c_str(), s.name.c_str());
	if (scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(s.nodeUUID)) {
		_sceneGraph.setAllKeyFramesForNode(*node, s.keyFrames);
		node->setPivot(s.pivot);
		_sceneGraph.updateTransforms();
		_mementoHandler->markKeyFramesChange(_sceneGraph, *node);
		return true;
	}
	return false;
}

bool SceneManager::mementoPaletteChange(const memento::MementoState &s) {
	const core::String &uuidStr = s.nodeUUID.str();
	Log::debug("Memento: palette change of node %s to %s", uuidStr.c_str(), s.name.c_str());
	if (scenegraph::SceneGraphNode* node = sceneGraphNodeByUUID(s.nodeUUID)) {
		node->setPalette(s.palette);
		_mementoHandler->markPaletteChange(_sceneGraph, *node);
		return true;
	}
	return false;
}

bool SceneManager::mementoNormalPaletteChange(const memento::MementoState &s) {
	const core::String &uuidStr = s.nodeUUID.str();
	Log::debug("Memento: normal palette change of node %s to %s", uuidStr.c_str(), s.name.c_str());
	if (scenegraph::SceneGraphNode* node = sceneGraphNodeByUUID(s.nodeUUID)) {
		node->setNormalPalette(s.normalPalette);
		_mementoHandler->markNormalPaletteChange(_sceneGraph, *node);
		return true;
	}
	return false;
}

bool SceneManager::mementoModification(const memento::MementoState& s) {
	const core::String &uuidStr = s.nodeUUID.str();
	Log::debug("Memento: modification in volume of node %s (%s)", uuidStr.c_str(), s.name.c_str());
	if (scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(s.nodeUUID)) {
		if (node->type() == scenegraph::SceneGraphNodeType::Model && s.nodeType == scenegraph::SceneGraphNodeType::ModelReference) {
			if (scenegraph::SceneGraphNode* referenceNode = sceneGraphNodeByUUID(s.referenceUUID)) {
				if (!node->setReference(*referenceNode, true)) {
					const core::String &refUUIDStr = s.referenceUUID.str();
					Log::warn("Failed to handle memento state - reference node %s is not a Model", refUUIDStr.c_str());
				}
			} else {
				const core::String &refUUIDStr = s.referenceUUID.str();
				Log::warn("Failed to handle memento state - reference node id %s not found", refUUIDStr.c_str());
			}
		} else {
			if (node->type() == scenegraph::SceneGraphNodeType::ModelReference && s.nodeType == scenegraph::SceneGraphNodeType::Model) {
				scenegraph::SceneGraphNode *referencedNode = _sceneGraph.findNodeByUUID(node->referenceUUID());
				if (referencedNode == nullptr || !node->unreferenceModelNode(*referencedNode)) {
					Log::warn("Failed to unreference model node %s", uuidStr.c_str());
				}
			}
			if (node->region() != s.volumeRegion()) {
				voxel::RawVolume *v = new voxel::RawVolume(s.volumeRegion());
				if (!setSceneGraphNodeVolume(*node, v)) {
					delete v;
				}
			}
			if (s.hasVolumeData()) {
				_mementoHandler->extractVolumeRegion(node->volume(), s);
			}
		}
		node->setName(s.name);
		node->setPalette(s.palette);
		modified(node->id(), s.data.modifiedRegion());
		return true;
	}
	Log::warn("Failed to handle memento state - node id %s not found (%s)", uuidStr.c_str(), s.name.c_str());
	return false;
}

bool SceneManager::mementoStateToNode(const memento::MementoState &s) {
	core_assert(s.nodeType != scenegraph::SceneGraphNodeType::Max);
	if (scenegraph::SceneGraphNode *existing = sceneGraphNodeByUUID(s.nodeUUID)) {
		// Idempotent restore: node survived (e.g. merge failed to delete a ModelReference).
		// Still re-bind references so integer ids match freshly restored Models.
		if (existing->isReferenceNode() && s.referenceUUID.isValid()) {
			if (scenegraph::SceneGraphNode *referenceNode = sceneGraphNodeByUUID(s.referenceUUID)) {
				existing->setReference(*referenceNode);
			}
		}
		return true;
	}
	scenegraph::SceneGraphNode newNode(s.nodeType, s.nodeUUID);
	if (newNode.isModelNode()) {
		newNode.createVolume(s.volumeRegion());
		if (s.hasVolumeData()) {
			memento::MementoData::toVolume(newNode.volume(), s.data, s.data.dataRegion());
		}
	}
	newNode.setPalette(s.palette);
	_sceneGraph.setAllKeyFramesForNode(newNode, s.keyFrames);
	newNode.setProperties(s.properties);
	if (s.ikConstraint.hasValue()) {
		newNode.setIkConstraint(*s.ikConstraint.value());
	}
	if (s.blobData && newNode.isDataNode()) {
		scenegraph::toDataNode(newNode).setBlobData(s.blobData);
	}
	newNode.setPivot(s.pivot);
	newNode.setName(s.name);
	// Bind the reference after restoring the remaining node state.
	if (newNode.isReferenceNode()) {
		if (scenegraph::SceneGraphNode *referenceNode = sceneGraphNodeByUUID(s.referenceUUID)) {
			if (!newNode.setReference(*referenceNode)) {
				const core::String &refUUIDStr = s.referenceUUID.str();
				Log::warn("Failed to handle memento state - reference node %s is not a Model", refUUIDStr.c_str());
			}
		} else {
			const core::String &refUUIDStr = s.referenceUUID.str();
			Log::warn("Failed to handle memento state - reference node id %s not found", refUUIDStr.c_str());
		}
	}
	int parentNodeId = 0;
	if (scenegraph::SceneGraphNode* parentNode = sceneGraphNodeByUUID(s.parentUUID)) {
		parentNodeId = parentNode->id();
	}
	const int newNodeId = moveNodeToSceneGraph(newNode, parentNodeId);
	_sceneGraph.updateTransforms();
	return newNodeId != InvalidNodeId;
}

bool SceneManager::mementoStateExecute(const memento::MementoState &s, bool isRedo) {
	core_assert(s.valid());
	memento::ScopedMementoHandlerLock lock(*_mementoHandler);
	if (s.type == memento::MementoType::SceneNodeRenamed) {
		return mementoRename(s);
	}
	if (s.type == memento::MementoType::SceneNodeKeyFrames) {
		return mementoKeyFrames(s);
	}
	if (s.type == memento::MementoType::SceneNodeProperties) {
		return mementoProperties(s);
	}
	if (s.type == memento::MementoType::SceneNodeIKConstraint) {
		return mementoIKConstraint(s);
	}
	if (s.type == memento::MementoType::SceneGraphAnimation) {
		return mementoAnimations(s);
	}
	if (s.type == memento::MementoType::SceneNodePaletteChanged) {
		return mementoPaletteChange(s);
	}
	if (s.type == memento::MementoType::SceneNodeNormalPaletteChanged) {
		return mementoNormalPaletteChange(s);
	}
	if (s.type == memento::MementoType::SceneNodeMove) {
		const core::String &uuidStr = s.nodeUUID.str();
		const core::String &parentUUIDStr = s.parentUUID.str();
		Log::debug("Memento: move of node %s (%s) (new parent %s)", uuidStr.c_str(), s.name.c_str(), parentUUIDStr.c_str());
		scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(s.nodeUUID);
		scenegraph::SceneGraphNode *nodeParent = sceneGraphNodeByUUID(s.parentUUID);
		if (node && nodeParent) {
			if (nodeMove(node->id(), nodeParent->id(), scenegraph::NodeMoveFlag::None)) {
				const core::String animation = sceneGraph().activeAnimation();
				node->setAllKeyFrames(s.keyFrames, animation);
				return true;
			}
			return false;
		}
		Log::warn("Failed to handle memento move state - node id %s not found (%s)", uuidStr.c_str(), s.name.c_str());
		return false;
	}
	if (s.type == memento::MementoType::Modification) {
		return mementoModification(s);
	}
	if (isRedo) {
		if (s.type == memento::MementoType::SceneNodeRemoved) {
			const core::String &uuidStr = s.nodeUUID.str();
			const core::String &parentUUIDStr = s.parentUUID.str();
			Log::debug("Memento: remove of node %s (%s) from parent %s", uuidStr.c_str(), s.name.c_str(), parentUUIDStr.c_str());
			if (scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(s.nodeUUID)) {
				return nodeRemove(*node, false);
			}
			// Idempotent: cascade deletes from earlier Model removals may already have dropped this node.
			Log::debug("Memento: node %s (%s) already removed", uuidStr.c_str(), s.name.c_str());
			return true;
		}
		if (s.type == memento::MementoType::SceneNodeAdded) {
			const core::String &parentUUIDStr = s.parentUUID.str();
			Log::debug("Memento: add node (%s) to parent %s", s.name.c_str(), parentUUIDStr.c_str());
			return mementoStateToNode(s);
		}
	} else {
		if (s.type == memento::MementoType::SceneNodeRemoved) {
			const core::String &parentUUIDStr = s.parentUUID.str();
			Log::debug("Memento: remove of node (%s) from parent %s", s.name.c_str(), parentUUIDStr.c_str());
			return mementoStateToNode(s);
		}
		if (s.type == memento::MementoType::SceneNodeAdded) {
			const core::String &parentUUIDStr = s.parentUUID.str();
			Log::debug("Memento: add node (%s) to parent %s", s.name.c_str(), parentUUIDStr.c_str());
			if (scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(s.nodeUUID)) {
				return nodeRemove(*node, false);
			}
			const core::String &uuidStr = s.nodeUUID.str();
			Log::warn("Failed to handle undo memento add state - node id %s not found (%s)", uuidStr.c_str(), s.name.c_str());
		}
	}
	return true;
}

void SceneManager::beforeSceneMutation(bool keepParticlePreview) {
	if (!keepParticlePreview) {
		stopParticlePreview();
	}
	if (!_modifier || _resolvingEdit) {
		return;
	}
	_resolvingEdit = true;
	_modifier->finishEdit(BrushEditFinishReason::ExternalInvalidate);
	_modifier->cancelDraft();
	_resolvingEdit = false;
}

bool SceneManager::undo(int n) {
	if (isLocked()) {
		return false;
	}
	beforeSceneMutation();
	Log::debug("undo %i steps", n);
	for (int i = 0; i < n; ++i) {
		if (!doUndo()) {
			return false;
		}
	}
	_modifier->onSceneChange();
	return true;
}

bool SceneManager::redo(int n) {
	if (isLocked()) {
		return false;
	}
	beforeSceneMutation();
	Log::debug("redo %i steps", n);
	for (int i = 0; i < n; ++i) {
		if (!doRedo()) {
			return false;
		}
	}
	_modifier->onSceneChange();
	return true;
}

bool SceneManager::doUndo() {
	if (!mementoHandler().canUndo()) {
		Log::debug("Nothing to undo");
		return false;
	}

	const memento::MementoStateGroup& group = _mementoHandler->undo();
	if (group.states.empty()) {
		Log::debug("Nothing to undo");
		return false;
	}
	const int n = (int)group.states.size() - 1;

	_runtime->setScriptEnabled(_sceneGraph, false);
	markDirty();
	core::DynamicArray<const memento::MementoState*> parentFixupStates;
	parentFixupStates.reserve(n);

	for (int i = n; i >= 0; --i) {
		const memento::MementoState& s = group.states[i];
		if (s.type == memento::MementoType::SceneNodeRemoved) {
			parentFixupStates.push_back(&s);
		}
		if (!mementoStateExecute(s, false)) {
			Log::error("Failed to undo memento state %i", (int)s.type);
			return false;
		}
	}
	// When nodes are removed, scene graph re-parents their children, corrupting parent relationships.
	// During undo, nodes may be restored before their parents, defaulting to root.
	// Fix parent connections after all nodes are restored.
	for (const memento::MementoState* state : parentFixupStates) {
		scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(state->nodeUUID);
		scenegraph::SceneGraphNode *parentNode = sceneGraphNodeByUUID(state->parentUUID);
		if (node && parentNode && node->parentUUID() != parentNode->uuid()) {
			_sceneGraph.changeParent(node->id(), parentNode->id(), scenegraph::NodeMoveFlag::None);
		}
	}
	// Models may come back under new integer ids; references already retain their target UUID.
	for (const memento::MementoState &s : group.states) {
		if (s.nodeType != scenegraph::SceneGraphNodeType::ModelReference || !s.referenceUUID.isValid()) {
			continue;
		}
		scenegraph::SceneGraphNode *refNode = sceneGraphNodeByUUID(s.nodeUUID);
		scenegraph::SceneGraphNode *target = sceneGraphNodeByUUID(s.referenceUUID);
		if (refNode != nullptr && target != nullptr && refNode->isReferenceNode()) {
			refNode->setReference(*target);
		}
	}
	return true;
}

bool SceneManager::doRedo() {
	if (!mementoHandler().canRedo()) {
		Log::debug("Nothing to redo");
		return false;
	}

	_runtime->setScriptEnabled(_sceneGraph, false);
	markDirty();
	const memento::MementoStateGroup& group = _mementoHandler->redo();
	for (const memento::MementoState& s : group.states) {
		if (!mementoStateExecute(s, true)) {
			Log::error("Failed to redo memento state %i", (int)s.type);
			return false;
		}
	}
	return true;
}

voxel::ClipboardData SceneManager::nodeClipboardCopy(scenegraph::SceneGraphNode &node) {
	voxel::Region selectionRegion = selectionCalculateRegion(node);
	if (!selectionRegion.isValid()) {
		Log::debug("No selection to copy for node %i", node.id());
		return voxel::ClipboardData();
	}

	// Create a new volume with the selected voxels
	voxel::RawVolume *v = new voxel::RawVolume(selectionRegion);
	const math::Vec3i &selMins = selectionRegion.getLowerCorner();
	const math::Vec3i &selMaxs = selectionRegion.getUpperCorner();

	// TODO: PERF: use a sampler
	for (int32_t z = selMins.z; z <= selMaxs.z; ++z) {
		for (int32_t y = selMins.y; y <= selMaxs.y; ++y) {
			for (int32_t x = selMins.x; x <= selMaxs.x; ++x) {
				const voxel::Voxel &voxel = node.volume()->voxel(x, y, z);
				if ((voxel.getFlags() & voxel::FlagOutline) != 0) {
					// Copy voxel without the outline flag
					voxel::Voxel copiedVoxel = voxel::createVoxel(voxel.getMaterial(), voxel.getColor(),
																  voxel.getNormal(), 0, voxel.getBoneIdx());
					v->setVoxel(x, y, z, copiedVoxel);
				}
			}
		}
	}
	return voxel::ClipboardData(v, node.palette(), true);
}

bool SceneManager::saveSelection(const io::FileDescription& file) {
	if (isLocked()) {
		return false;
	}
	const int nodeId = activeNode();
	scenegraph::SceneGraphNode *node = sceneGraphModelNode(nodeId);
	if (node == nullptr) {
		Log::warn("Node with id %i wasn't found", nodeId);
		return true;
	}

	voxelformat::SaveContext saveCtx;
	saveCtx.thumbnailCreator = voxelrender::volumeThumbnail;

	const io::ArchivePtr &archive = io::openFilesystemArchive(_filesystem);

	voxel::ClipboardData clipboardData = nodeClipboardCopy(*node);
	if (!clipboardData) {
		Log::warn("Failed to copy selection for node %i", nodeId);
		return false;
	}

	scenegraph::SceneGraph newSceneGraph;
	scenegraph::SceneGraphNode newNode(scenegraph::SceneGraphNodeType::Model);
	scenegraph::copyNode(*node, newNode, false);
	newNode.setVolume(new voxel::RawVolume(*clipboardData.volume));
	newNode.setPalette(*clipboardData.palette);
	newSceneGraph.emplace(core::move(newNode));
	if (!voxelformat::saveFormat(newSceneGraph, file.name, &file.desc, archive, saveCtx)) {
		Log::warn("Failed to save node %i to %s", nodeId, file.name.c_str());
		return false;
	}
	Log::info("Saved node %i to %s", nodeId, file.name.c_str());
	return true;
}

bool SceneManager::nodeCopy(int nodeId) {
	if (isLocked()) {
		return false;
	}
	scenegraph::SceneGraphNode *node = sceneGraphModelNode(nodeId);
	if (node == nullptr) {
		return false;
	}
	const voxel::ClipboardData &copyClipboardData = nodeClipboardCopy(*node);
	if (!copyClipboardData) {
		return false;
	}
	_copy = copyClipboardData;
	return _copy;
}

bool SceneManager::nodePasteAsNewNode(int nodeId) {
	beforeSceneMutation();
	if (isLocked()) {
		return false;
	}
	if (!_copy) {
		Log::debug("Nothing copied yet - failed to paste");
		return false;
	}
	scenegraph::SceneGraphNode *node = sceneGraphModelNode(nodeId);
	if (node == nullptr) {
		return false;
	}
	scenegraph::SceneGraphNode newNode(scenegraph::SceneGraphNodeType::Model);
	scenegraph::copyNode(*node, newNode, false);
	newNode.setVolume(new voxel::RawVolume(*_copy.volume));
	newNode.setPalette(*_copy.palette);
	return moveNodeToSceneGraph(newNode, _sceneGraph.parentId(*node)) != InvalidNodeId;
}

void SceneManager::autoSelectSolidVoxels(scenegraph::SceneGraphNode *node, const voxel::Region &region) {
	beforeSceneMutation();
	if (node == nullptr) {
		return;
	}
	if (!core::getVar(cfg::VoxEditAutoSelect)->boolVal()) {
		return;
	}
	node->clearSelection();
	voxel::RawVolume *volume = node->volume();
	voxelutil::visitVolumeParallel(*volume, region,
		[volume](int x, int y, int z, const voxel::Voxel &srcVoxel) {
			voxel::Voxel selected = srcVoxel;
			selected.setFlags(selected.getFlags() | voxel::FlagOutline);
			volume->setVoxel(x, y, z, selected);
		},
		voxelutil::VisitSolid());
}

bool SceneManager::loadGlobalClipboard(voxel::ClipboardData &clipData) {
	const core::String clipboardFile = _filesystem->homeWritePath("globalclipboard.vengi");
	const io::ArchivePtr &archive = io::openFilesystemArchive(_filesystem);
	scenegraph::SceneGraph loadedSceneGraph;
	voxelformat::LoadContext loadCtx;
	io::FileDescription fileDesc;
	fileDesc.set(clipboardFile);
	if (!voxelformat::loadFormat(fileDesc, archive, loadedSceneGraph, loadCtx)) {
		Log::warn("Failed to read global clipboard from %s", clipboardFile.c_str());
		return false;
	}
	for (auto iter = loadedSceneGraph.beginModel(); iter != loadedSceneGraph.end(); ++iter) {
		scenegraph::SceneGraphNode &srcNode = *iter;
		if (srcNode.volume() == nullptr) {
			continue;
		}
		clipData = voxel::ClipboardData(new voxel::RawVolume(*srcNode.volume()), srcNode.palette(), true);
		return true;
	}
	Log::warn("Global clipboard file contained no model data");
	return false;
}

bool SceneManager::paste(const math::Vec3i& pos) {
	if (isLocked()) {
		return false;
	}
	const int nodeId = activeNode();
	return nodePaste(nodeId, pos);
}

bool SceneManager::nodePaste(int nodeId, const math::Vec3i& pos) {
	beforeSceneMutation();
	if (isLocked()) {
		return false;
	}
	if (!_copy) {
		Log::debug("Nothing copied yet - failed to paste");
		return false;
	}
	scenegraph::SceneGraphNode *node = sceneGraphModelNode(nodeId);
	if (node == nullptr) {
		Log::warn("paste: no active model node");
		return false;
	}
	const voxel::Region &destRegion = node->region();
	Log::debug("paste: clipboard region %s, cursor pos %i:%i:%i, dest volume region %s",
			  _copy.volume->region().toString().c_str(), pos.x, pos.y, pos.z,
			  destRegion.toString().c_str());
	voxel::Region modifiedRegion;
	voxel::Region region = _copy.volume->region();
	region.shift(-region.getLowerCorner());
	region.shift(pos);
	modifiedRegion = region;
	voxelutil::mergeVolumes(node->volume(), node->palette(), _copy.volume, *_copy.palette, region, _copy.volume->region());
	Log::debug("Pasted %s", modifiedRegion.toString().c_str());
	if (!modifiedRegion.isValid()) {
		Log::warn("paste: modifiedRegion is invalid after paste");
		return false;
	}
	if (!voxel::intersects(modifiedRegion, destRegion)) {
		Log::warn("paste: modified region %s does not intersect destination volume %s - voxels out of bounds",
				  modifiedRegion.toString().c_str(), destRegion.toString().c_str());
	}
	autoSelectSolidVoxels(node, modifiedRegion);
	const int64_t dismissMillis = core::getVar(cfg::VoxEditModificationDismissMillis)->intVal();
	modified(nodeId, modifiedRegion, SceneModifiedFlags::All, dismissMillis);
	return true;
}

bool SceneManager::nodeCut(int nodeId) {
	beforeSceneMutation();
	if (isLocked()) {
		return false;
	}
	voxel::Region selectionRegion = selectionCalculateRegion(_sceneGraph.uuid(nodeId));
	if (!selectionRegion.isValid()) {
		Log::debug("Cut failed: no selected voxels found");
		return false;
	}
	scenegraph::SceneGraphNode *node = sceneGraphModelNode(nodeId);
	voxel::RawVolume *volume = node->volume();
	if (volume == nullptr) {
		Log::debug("Cut failed: no voxel data");
		return false;
	}

	voxel::RawVolume *v = new voxel::RawVolume(selectionRegion);
	const math::Vec3i &selMins = selectionRegion.getLowerCorner();
	const math::Vec3i &selMaxs = selectionRegion.getUpperCorner();

	// TODO: PERF: use a sampler
	for (int32_t z = selMins.z; z <= selMaxs.z; ++z) {
		for (int32_t y = selMins.y; y <= selMaxs.y; ++y) {
			for (int32_t x = selMins.x; x <= selMaxs.x; ++x) {
				voxel::Voxel voxel = volume->voxel(x, y, z);
				if ((voxel.getFlags() & voxel::FlagOutline) != 0) {
					voxel::Voxel copiedVoxel = voxel::createVoxel(voxel.getMaterial(), voxel.getColor(),
																  voxel.getNormal(), 0, voxel.getBoneIdx());
					v->setVoxel(x, y, z, copiedVoxel);
					volume->setVoxel(x, y, z, voxel::Voxel());
				}
			}
		}
	}

	voxel::Region modifiedRegion;
	if (modifiedRegion.isValid()) {
		modifiedRegion.accumulate(v->region());
	} else {
		modifiedRegion = v->region();
	}
	_copy = {v, node->palette(), true};
	if (!_copy) {
		Log::debug("Failed to cut");
		return false;
	}
	if (!modifiedRegion.isValid()) {
		Log::debug("Failed to cut");
		_copy = {};
		return false;
	}
	if (nodeId == activeNode()) {
		_modifier->selectBrush().box3D().setSelectionRegion(voxel::Region::InvalidRegion);
	}
	const int64_t dismissMillis = core::getVar(cfg::VoxEditModificationDismissMillis)->intVal();
	modified(nodeId, modifiedRegion, SceneModifiedFlags::All, dismissMillis);
	return true;
}

bool SceneManager::globalCopy() {
	if (isLocked()) {
		return false;
	}
	// Always try to capture the current selection first.
	// copy() only updates _copy when a selection exists; if there is no
	// selection it leaves _copy unchanged, so a previously copied region
	// is still used as a fallback.
	const int nodeId = activeNode();
	return nodeGlobalCopy(nodeId);
}

bool SceneManager::nodeGlobalCopy(int nodeId) {
	if (isLocked()) {
		return false;
	}
	nodeCopy(nodeId);
	if (!_copy) {
		Log::warn("globalcopy: nothing to copy - make a selection first");
		return false;
	}
	scenegraph::SceneGraph newSceneGraph;
	scenegraph::SceneGraphNode newNode(scenegraph::SceneGraphNodeType::Model);
	newNode.setVolume(new voxel::RawVolume(*_copy.volume));
	newNode.setPalette(*_copy.palette);
	newSceneGraph.emplace(core::move(newNode));
	const core::String clipboardFile = _filesystem->homeWritePath("globalclipboard.vengi");
	const io::ArchivePtr &archive = io::openFilesystemArchive(_filesystem);
	voxelformat::SaveContext saveCtx;
	if (!voxelformat::saveFormat(newSceneGraph, clipboardFile, nullptr, archive, saveCtx)) {
		Log::warn("Failed to write global clipboard to %s", clipboardFile.c_str());
		return false;
	}
	Log::debug("Global clipboard written to %s", clipboardFile.c_str());
	return true;
}

bool SceneManager::globalCopyVisible() {
	if (isLocked()) {
		return false;
	}
	const scenegraph::SceneGraph::MergeResult &merged = _sceneGraph.merge(true);
	if (!merged.hasVolume()) {
		Log::warn("globalcopyvisible: no visible model nodes to copy");
		return false;
	}
	scenegraph::SceneGraph newSceneGraph;
	scenegraph::SceneGraphNode newNode(scenegraph::SceneGraphNodeType::Model);
	newNode.setVolume(merged.volume());
	newNode.setPalette(merged.palette());
	newSceneGraph.emplace(core::move(newNode));
	const core::String clipboardFile = _filesystem->homeWritePath("globalclipboard.vengi");
	const io::ArchivePtr &archive = io::openFilesystemArchive(_filesystem);
	voxelformat::SaveContext saveCtx;
	if (!voxelformat::saveFormat(newSceneGraph, clipboardFile, nullptr, archive, saveCtx)) {
		Log::warn("Failed to write global clipboard to %s", clipboardFile.c_str());
		return false;
	}
	Log::debug("Global clipboard (visible nodes) written to %s", clipboardFile.c_str());
	return true;
}

bool SceneManager::globalPaste(const math::Vec3i &pos) {
	if (isLocked()) {
		return false;
	}
	const int nodeId = activeNode();
	return nodeGlobalPaste(nodeId, pos);
}

bool SceneManager::nodeGlobalPaste(int nodeId, const math::Vec3i &pos) {
	beforeSceneMutation();
	if (isLocked()) {
		return false;
	}
	if (!loadGlobalClipboard(_copy)) {
		return false;
	}
	scenegraph::SceneGraphNode *node = sceneGraphModelNode(nodeId);
	if (node != nullptr) {
		const math::Vec3i dims = _copy.volume->region().getDimensionsInVoxels();
		const voxel::Region pasteRegion(pos, pos + dims - 1);
		if (node->region().containsRegion(pasteRegion)) {
			Log::debug("globalPaste: merging into active node at %i:%i:%i", pos.x, pos.y, pos.z);
			return paste(pos);
		}
	}

	// Active node can't fit the clipboard at pos - create a new node translated to cursor
	voxel::RawVolume *vol = new voxel::RawVolume(*_copy.volume);
	vol->translate(pos - vol->region().getLowerCorner());
	Log::debug("globalPaste: creating new node at %i:%i:%i (region %s)", pos.x, pos.y, pos.z,
			  vol->region().toString().c_str());
	scenegraph::SceneGraphNode newNode(scenegraph::SceneGraphNodeType::Model);
	newNode.setName("clipboard");
	newNode.setVolume(vol);
	newNode.setPalette(*_copy.palette);
	const int newNodeId = moveNodeToSceneGraph(newNode);
	if (newNodeId == InvalidNodeId) {
		Log::warn("globalPaste: failed to create node from clipboard");
		return false;
	}
	scenegraph::SceneGraphNode *addedNode = sceneGraphModelNode(newNodeId);
	autoSelectSolidVoxels(addedNode, vol->region());
	return true;
}

bool SceneManager::globalPasteNode(const math::Vec3i &pos) {
	if (isLocked()) {
		return false;
	}
	voxel::ClipboardData clipData;
	if (!loadGlobalClipboard(clipData)) {
		return false;
	}

	voxel::RawVolume *vol = new voxel::RawVolume(*clipData.volume);
	vol->translate(pos - vol->region().getLowerCorner());
	Log::debug("globalPasteNode: creating new node at %i:%i:%i (region %s)", pos.x, pos.y, pos.z,
			  vol->region().toString().c_str());
	scenegraph::SceneGraphNode newNode(scenegraph::SceneGraphNodeType::Model);
	newNode.setName("clipboard");
	newNode.setVolume(vol);
	newNode.setPalette(*clipData.palette);
	const int newNodeId = moveNodeToSceneGraph(newNode);
	if (newNodeId == InvalidNodeId) {
		Log::warn("globalPasteNode: failed to create node from clipboard");
		return false;
	}
	autoSelectSolidVoxels(sceneGraphModelNode(newNodeId), vol->region());
	return true;
}

bool SceneManager::splatMerge(int sourceNodeId) {
	if (isLocked()) {
		return false;
	}
	scenegraph::SceneGraphNode *sourceNode = sceneGraphModelNode(sourceNodeId);
	if (sourceNode == nullptr) {
		Log::warn("splatmerge: no valid source node");
		return false;
	}
	const voxel::RawVolume *sourceVolume = _sceneGraph.resolveVolume(*sourceNode);
	if (sourceVolume == nullptr) {
		Log::warn("splatmerge: source node has no volume");
		return false;
	}

	// Bake source into world space (apply scene graph transform if any)
	const scenegraph::FrameTransform &srcTransform =
		_sceneGraph.transformForFrame(*sourceNode, _currentFrameIdx);
	core::ScopedPtr<voxel::RawVolume> bakedSource;
	const voxel::RawVolume *worldSource = sourceVolume;
	if (!srcTransform.isIdentity()) {
		bakedSource = voxelutil::applyTransformToVolume(
			*sourceVolume, srcTransform.worldMatrix(), sourceNode->pivot());
		worldSource = &(*bakedSource);
	}
	const voxel::Region &sourceWorldRegion = worldSource->region();
	const palette::Palette &sourcePalette = sourceNode->palette();

	memento::ScopedMementoGroup mementoGroup(*_mementoHandler, "splatmerge");

	int mergedCount = 0;
	for (auto iter = _sceneGraph.beginModel(); iter != _sceneGraph.end(); ++iter) {
		scenegraph::SceneGraphNode &targetNode = *iter;
		if (targetNode.id() == sourceNodeId) {
			continue;
		}
		if (!targetNode.isModelNode()) {
			continue;
		}
		voxel::RawVolume *targetVolume = targetNode.volume();
		if (targetVolume == nullptr) {
			continue;
		}

		// Get the target's world-space region (accounts for scene graph transforms)
		const voxel::Region targetWorldRegion =
			_sceneGraph.sceneRegion(targetNode, _currentFrameIdx);
		if (!targetWorldRegion.isValid()) {
			continue;
		}
		if (!voxel::intersects(sourceWorldRegion, targetWorldRegion)) {
			continue;
		}

		// Compute the overlapping region in world coordinates
		voxel::Region worldOverlap = sourceWorldRegion;
		worldOverlap.cropTo(targetWorldRegion);

		// Map world overlap back to target local coordinates
		const math::Vec3i worldToLocal =
			targetVolume->region().getLowerCorner() - targetWorldRegion.getLowerCorner();
		const voxel::Region targetLocalOverlap(
			worldOverlap.getLowerCorner() + worldToLocal,
			worldOverlap.getUpperCorner() + worldToLocal);

		const int count = voxelutil::mergeVolumes(targetVolume, targetNode.palette(),
			worldSource, sourcePalette, targetLocalOverlap, worldOverlap);
		if (count > 0) {
			modified(targetNode.id(), targetLocalOverlap, SceneModifiedFlags::All);
			mergedCount += count;
		}
	}

	if (mergedCount == 0) {
		Log::warn("splatmerge: no overlapping nodes found for source node %i", sourceNodeId);
		return false;
	}

	Log::info("splatmerge: merged %i voxels into overlapping nodes", mergedCount);
	nodeRemove(sourceNodeId, false);
	return true;
}

bool SceneManager::mergeActiveToBackground() {
	beforeSceneMutation();
	if (isLocked()) {
		return false;
	}
	const int sourceNodeId = activeNode();
	scenegraph::SceneGraphNode *sourceNode = sceneGraphModelNode(sourceNodeId);
	if (sourceNode == nullptr) {
		Log::warn("mergeactivetobackground: no valid active node");
		return false;
	}
	const voxel::RawVolume *sourceVolume = _sceneGraph.resolveVolume(*sourceNode);
	if (sourceVolume == nullptr) {
		Log::warn("mergeactivetobackground: active node has no volume");
		return false;
	}

	const scenegraph::FrameTransform &srcTransform =
		_sceneGraph.transformForFrame(*sourceNode, _currentFrameIdx);
	core::ScopedPtr<voxel::RawVolume> bakedSource;
	const voxel::RawVolume *worldSource = sourceVolume;
	if (!srcTransform.isIdentity()) {
		bakedSource = voxelutil::applyTransformToVolume(
			*sourceVolume, srcTransform.worldMatrix(), sourceNode->pivot());
		worldSource = &(*bakedSource);
	}
	const voxel::Region &sourceWorldRegion = worldSource->region();
	const palette::Palette &sourcePalette = sourceNode->palette();

	// Detect grid parameters from existing background nodes
	const int chunkSize = _maxSuggestedVolumeSize->intVal();
	math::Vec3i gridOffset(0);
	int backgroundParentId = _sceneGraph.root().id();
	for (auto iter = _sceneGraph.beginModel(); iter != _sceneGraph.end(); ++iter) {
		const scenegraph::SceneGraphNode &node = *iter;
		if (node.id() == sourceNodeId || !node.isModelNode()) {
			continue;
		}
		const voxel::Region wr = _sceneGraph.sceneRegion(node, _currentFrameIdx);
		if (!wr.isValid()) {
			continue;
		}
		// Grid offset: lower corner modulo chunkSize (handle negative coords)
		const math::Vec3i &lc = wr.getLowerCorner();
		gridOffset = ((lc % chunkSize) + math::Vec3i(chunkSize)) % math::Vec3i(chunkSize);
		backgroundParentId = _sceneGraph.parentId(node);
		break;
	}

	// Floor division helper for grid cell origin (handles negative coordinates)
	auto gridCellOrigin = [&](const math::Vec3i &pos) -> math::Vec3i {
		const math::Vec3i shifted = pos - gridOffset;
		math::Vec3i cell;
		for (int i = 0; i < 3; ++i) {
			cell[i] = (shifted[i] >= 0)
				? (shifted[i] / chunkSize)
				: ((shifted[i] - chunkSize + 1) / chunkSize);
		}
		return cell * chunkSize + gridOffset;
	};

	// Enumerate all grid cells the source overlaps
	struct GridCell {
		math::Vec3i origin;
		voxel::Region cellRegion;
		int existingNodeId;
	};
	const math::Vec3i firstCell = gridCellOrigin(sourceWorldRegion.getLowerCorner());
	const math::Vec3i lastCell = gridCellOrigin(sourceWorldRegion.getUpperCorner());
	core::DynamicArray<GridCell> neededCells;
	for (int y = firstCell.y; y <= lastCell.y; y += chunkSize) {
		for (int z = firstCell.z; z <= lastCell.z; z += chunkSize) {
			for (int x = firstCell.x; x <= lastCell.x; x += chunkSize) {
				const math::Vec3i origin(x, y, z);
				const voxel::Region cellRegion(origin, origin + math::Vec3i(chunkSize - 1));
				if (!voxel::intersects(sourceWorldRegion, cellRegion)) {
					continue;
				}
				neededCells.push_back({origin, cellRegion, InvalidNodeId});
			}
		}
	}

	// Match existing background nodes to grid cells
	for (auto iter = _sceneGraph.beginModel(); iter != _sceneGraph.end(); ++iter) {
		const scenegraph::SceneGraphNode &node = *iter;
		if (node.id() == sourceNodeId || !node.isModelNode()) {
			continue;
		}
		const voxel::Region wr = _sceneGraph.sceneRegion(node, _currentFrameIdx);
		if (!wr.isValid()) {
			continue;
		}
		const math::Vec3i nodeCell = gridCellOrigin(wr.getLowerCorner());
		for (GridCell &cell : neededCells) {
			if (cell.origin == nodeCell && cell.existingNodeId == InvalidNodeId) {
				cell.existingNodeId = node.id();
				break;
			}
		}
	}

	memento::ScopedMementoGroup mementoGroup(*_mementoHandler, "mergeactivetobackground");

	struct StampedNode {
		int nodeId;
		voxel::Region region;
	};
	core::DynamicArray<StampedNode> stampedNodes;
	stampedNodes.reserve(neededCells.size());
	int stampedCount = 0;

	for (const GridCell &cell : neededCells) {
		// Compute the overlap of the source with this grid cell (in world coords)
		voxel::Region cellSourceOverlap = sourceWorldRegion;
		cellSourceOverlap.cropTo(cell.cellRegion);

		if (cell.existingNodeId != InvalidNodeId) {
			// Existing node: expand if needed, then stamp
			scenegraph::SceneGraphNode &targetNode = _sceneGraph.node(cell.existingNodeId);
			voxel::RawVolume *targetVolume = targetNode.volume();
			if (targetVolume == nullptr) {
				continue;
			}

			const voxel::Region targetWorldRegion =
				_sceneGraph.sceneRegion(targetNode, _currentFrameIdx);
			const math::Vec3i worldToLocal =
				targetVolume->region().getLowerCorner() - targetWorldRegion.getLowerCorner();

			// The local region we need to write into
			const voxel::Region neededLocalRegion(
				cellSourceOverlap.getLowerCorner() + worldToLocal,
				cellSourceOverlap.getUpperCorner() + worldToLocal);

			// Expand the volume if it doesn't contain the needed region
			const voxel::Region currentLocalRegion = targetVolume->region();
			if (!currentLocalRegion.containsRegion(neededLocalRegion)) {
				const voxel::Region expandedRegion(
					math::min(currentLocalRegion.getLowerCorner(), neededLocalRegion.getLowerCorner()),
					math::max(currentLocalRegion.getUpperCorner(), neededLocalRegion.getUpperCorner()));
				voxel::RawVolume *newVolume = voxelutil::resize(targetVolume, expandedRegion);
				if (newVolume == nullptr) {
					Log::warn("mergeactivetobackground: failed to expand node %i", cell.existingNodeId);
					continue;
				}
				_sceneGraph.setNodeVolume(targetNode, newVolume);
				targetVolume = newVolume;
			}

			// Add missing source colors to the target palette before mapping
			palette::Palette &destPalette = targetNode.palette();
			bool paletteChanged = false;
			for (int i = 0; i < sourcePalette.colorCount(); ++i) {
				if (destPalette.tryAdd(sourcePalette.color(i), false)) {
					paletteChanged = true;
				}
			}
			if (paletteChanged) {
				destPalette.markDirty();
			}
			palette::PaletteLookup palLookup(destPalette);

			// Stamp all voxels including air (overwrite destination in overlap)
			int count = 0;
			const math::Vec3i &srcLower = cellSourceOverlap.getLowerCorner();
			const math::Vec3i &dstLower = neededLocalRegion.getLowerCorner();
			const int32_t overlapW = cellSourceOverlap.getWidthInVoxels();
			const int32_t overlapH = cellSourceOverlap.getHeightInVoxels();
			const int32_t overlapD = cellSourceOverlap.getDepthInVoxels();
			for (int32_t z = 0; z < overlapD; ++z) {
				for (int32_t y = 0; y < overlapH; ++y) {
					for (int32_t x = 0; x < overlapW; ++x) {
						const voxel::Voxel srcVoxel = worldSource->voxel(
							srcLower.x + x, srcLower.y + y, srcLower.z + z);
						voxel::Voxel destVoxel;
						if (voxel::isAir(srcVoxel.getMaterial())) {
							destVoxel = voxel::Voxel();
						} else {
							const int idx = palLookup.findClosestIndex(
								sourcePalette.color(srcVoxel.getColor()));
							destVoxel = voxel::createVoxel(destPalette,
								idx == palette::PaletteColorNotFound ? 0 : idx);
						}
						targetVolume->setVoxel(
							dstLower.x + x, dstLower.y + y, dstLower.z + z, destVoxel);
						++count;
					}
				}
			}
			if (count > 0) {
				stampedNodes.push_back(StampedNode{cell.existingNodeId, neededLocalRegion});
				stampedCount += count;
			}
		} else {
			// No existing node for this grid cell: create a new one
			// Single pass: stamp non-air source voxels into a new volume
			voxel::RawVolume *newVolume = new voxel::RawVolume(cell.cellRegion);
			palette::PaletteLookup palLookup(sourcePalette);

			const math::Vec3i &srcLower = cellSourceOverlap.getLowerCorner();
			const int32_t overlapW = cellSourceOverlap.getWidthInVoxels();
			const int32_t overlapH = cellSourceOverlap.getHeightInVoxels();
			const int32_t overlapD = cellSourceOverlap.getDepthInVoxels();
			int count = 0;
			for (int32_t z = 0; z < overlapD; ++z) {
				for (int32_t y = 0; y < overlapH; ++y) {
					for (int32_t x = 0; x < overlapW; ++x) {
						const voxel::Voxel srcVoxel = worldSource->voxel(
							srcLower.x + x, srcLower.y + y, srcLower.z + z);
						if (voxel::isAir(srcVoxel.getMaterial())) {
							continue;
						}
						const int idx = palLookup.findClosestIndex(
							sourcePalette.color(srcVoxel.getColor()));
						const voxel::Voxel destVoxel = voxel::createVoxel(sourcePalette,
							idx == palette::PaletteColorNotFound ? 0 : idx);
						newVolume->setVoxel(srcLower.x + x, srcLower.y + y, srcLower.z + z,
							destVoxel);
						++count;
					}
				}
			}

			if (count == 0) {
				delete newVolume;
				continue;
			}

			scenegraph::SceneGraphNode newNode(scenegraph::SceneGraphNodeType::Model);
			newNode.setVolume(newVolume);
			newNode.setPalette(sourcePalette);
			newNode.setName("merged");
			const int newNodeId = moveNodeToSceneGraph(newNode, backgroundParentId);
			if (newNodeId != InvalidNodeId) {
				stampedNodes.push_back(StampedNode{newNodeId, cellSourceOverlap});
				stampedCount += count;
			}
		}
	}

	if (stampedCount == 0) {
		Log::warn("mergeactivetobackground: no voxels stamped for active node %i", sourceNodeId);
		return false;
	}

	// Show all hidden model nodes and unhide them in the mesh state so that
	// scheduleRegionExtraction does not skip extraction for hidden volumes
	for (auto iter = _sceneGraph.beginModel(); iter != _sceneGraph.end(); ++iter) {
		scenegraph::SceneGraphNode &node = *iter;
		if (node.id() != sourceNodeId && !node.visible()) {
			nodeSetVisible(node.id(), true);
			_sceneRenderer->unhideNode(node.uuid());
		}
	}

	// Mark modified after nodes are visible so renderer processes the mesh updates
	for (const StampedNode &entry : stampedNodes) {
		modified(entry.nodeId, entry.region, SceneModifiedFlags::All);
	}

	nodeRemove(sourceNodeId, false);
	return true;
}

int SceneManager::mergeVisibleToTemp() {
	if (isLocked()) {
		return InvalidNodeId;
	}
	core::Buffer<int> visibleNodeIds;
	visibleNodeIds.reserve(_sceneGraph.size());
	for (auto iter = _sceneGraph.beginModel(); iter != _sceneGraph.end(); ++iter) {
		const scenegraph::SceneGraphNode &node = *iter;
		if (node.visible() && node.isModelNode()) {
			visibleNodeIds.push_back(node.id());
		}
	}

	if (visibleNodeIds.size() <= 1) {
		Log::warn("mergevisibletotemp: need at least 2 visible model nodes");
		return InvalidNodeId;
	}

	// Bake all visible nodes into world space and merge
	// The merged node will be placed under the root, so we need transforms
	// relative to the root to avoid double-application of the root's transform
	math::Mat4f rootWorldMatrix(1.0f);
	{
		const scenegraph::FrameTransform &rootTransform = _sceneGraph.transformForFrame(_sceneGraph.root(), _currentFrameIdx);
		rootWorldMatrix = rootTransform.worldMatrix();
	}
	const math::Mat4f invRootWorldMatrix = math::inverse(rootWorldMatrix);

	scenegraph::SceneGraph tempSceneGraph;
	for (int nodeId : visibleNodeIds) {
		const scenegraph::SceneGraphNode *node = sceneGraphNode(nodeId);
		if (node == nullptr) {
			continue;
		}
		const scenegraph::FrameTransform &transform =
			_sceneGraph.transformForFrame(*node, _currentFrameIdx);
		const math::Mat4f relativeMatrix = invRootWorldMatrix * transform.worldMatrix();
		const voxel::RawVolume *srcVolume = _sceneGraph.resolveVolume(*node);
		voxel::RawVolume *bakedVolume =
			voxelutil::applyTransformToVolume(*srcVolume, relativeMatrix, node->pivot());
		if (bakedVolume == nullptr) {
			continue;
		}
		scenegraph::SceneGraphNode copiedNode(scenegraph::SceneGraphNodeType::Model);
		scenegraph::copyNode(*node, copiedNode, false, false);
		copiedNode.setVolume(bakedVolume);
		tempSceneGraph.emplace(core::move(copiedNode));
	}
	const scenegraph::SceneGraph::MergeResult &merged = tempSceneGraph.merge();
	if (!merged.hasVolume()) {
		Log::warn("mergevisibletotemp: merge produced no volume");
		return InvalidNodeId;
	}

	memento::ScopedMementoGroup mementoGroup(*_mementoHandler, "mergevisibletotemp");

	// Hide all source nodes
	for (int nodeId : visibleNodeIds) {
		nodeSetVisible(nodeId, false);
	}

	// Create the merged temporary node
	scenegraph::SceneGraphNode newNode(scenegraph::SceneGraphNodeType::Model);
	newNode.setVolume(merged.volume());
	newNode.setPalette(merged.palette());
	newNode.setNormalPalette(merged.normalPalette());
	newNode.setName(C_("Temporary merged scene graph node name", "merged_temp"));
	newNode.setVisible(true);

	const int newNodeId = moveNodeToSceneGraph(newNode);
	if (newNodeId == InvalidNodeId) {
		// Restore visibility on failure
		for (int nodeId : visibleNodeIds) {
			nodeSetVisible(nodeId, true);
		}
		Log::warn("mergevisibletotemp: failed to create merged node");
		return InvalidNodeId;
	}

	nodeActivate(newNodeId);
	return newNodeId;
}

void SceneManager::selectionInvert(const core::UUID &nodeUUID) {
	beforeSceneMutation();
	if (isLocked()) {
		return;
	}
	scenegraph::SceneGraphNode *node = sceneGraphModelNodeByUUID(nodeUUID);
	if (node == nullptr) {
		return;
	}
	// TODO: SELECTION: Box3D selection region is not updated here - and should we? there is no single region anymore
	// for inverting a box3d region. Maybe we should switch from box3d to another selection mode once invert was triggered in box3d mode?
	node->invertSelection();
	// Mark mesh dirty to trigger re-extraction with updated FlagOutline
	modified(nodeUUID, node->region(), SceneModifiedFlags::NoUndo);
}

void SceneManager::selectionUnselect(const core::UUID &nodeUUID) {
	beforeSceneMutation();
	if (isLocked()) {
		return;
	}
	scenegraph::SceneGraphNode *node = sceneGraphModelNodeByUUID(nodeUUID);
	if (node == nullptr) {
		return;
	}
	// Only re-extract where voxels actually had FlagOutline set
	const voxel::Region dirtyRegion = selectionCalculateRegion(*node);
	node->clearSelection();
	_modifier->selectBrush().box3D().setSelectionRegion(voxel::Region::InvalidRegion);
	modified(nodeUUID, dirtyRegion.isValid() ? dirtyRegion : node->region(), SceneModifiedFlags::NoUndo);
}

void SceneManager::selectionSelectAll(const core::UUID &nodeUUID) {
	beforeSceneMutation();
	if (isLocked()) {
		return;
	}
	scenegraph::SceneGraphNode *node = sceneGraphModelNodeByUUID(nodeUUID);
	if (node == nullptr) {
		return;
	}
	voxel::RawVolume *volume = node->volume();
	if (volume == nullptr) {
		return;
	}
	node->select(volume->region());
	if (_modifier->selectBrush().selectMode() == SelectMode::Box3D) {
		_modifier->selectBrush().box3D().setSelectionRegion(volume->region());
	}
	// Mark mesh dirty to trigger re-extraction with updated FlagOutline
	modified(nodeUUID, node->region(), SceneModifiedFlags::NoUndo);
}

bool SceneManager::hasSelection(const core::UUID &nodeUUID) const {
	return selectionCalculateRegion(nodeUUID).isValid();
}

bool SceneManager::isSelected(const core::UUID &nodeUUID, const math::Vec3i &pos) const {
	const scenegraph::SceneGraphNode *node = sceneGraphModelNodeByUUID(nodeUUID);
	if (node == nullptr) {
		return false;
	}
	const voxel::RawVolume *volume = node->volume();
	if (volume == nullptr) {
		return false;
	}
	const voxel::Voxel &voxel = volume->voxel(pos);
	return (voxel.getFlags() & voxel::FlagOutline) != 0;
}

voxel::Region SceneManager::selectionCalculateRegion(const scenegraph::SceneGraphNode &node) const {
	if (_selectionRegionCache.valid(node.uuid())) {
		return *_selectionRegionCache.value(node.uuid());
	}
	const voxel::RawVolume *volume = node.volume();
	if (volume == nullptr) {
		return voxel::Region::InvalidRegion;
	}
	const voxel::Region &region = volume->regionForFlag(voxel::FlagOutline);
	_selectionRegionCache.set(node.uuid(), region);
	return region;
}

voxel::Region SceneManager::selectionCalculateRegion(const core::UUID &nodeUUID) const {
	const scenegraph::SceneGraphNode *node = sceneGraphModelNodeByUUID(nodeUUID);
	if (node == nullptr) {
		return voxel::Region::InvalidRegion;
	}
	return selectionCalculateRegion(*node);
}

void SceneManager::selectionSetBounds(const core::UUID &nodeUUID, const voxel::Region &region) {
	beforeSceneMutation();
	if (isLocked()) {
		return;
	}
	scenegraph::SceneGraphNode *node = sceneGraphModelNodeByUUID(nodeUUID);
	if (node == nullptr) {
		return;
	}
	const voxel::Region &vol = node->region();
	const voxel::Region clamped(math::max(region.getLowerCorner(), vol.getLowerCorner()),
								math::min(region.getUpperCorner(), vol.getUpperCorner()));
	if (!clamped.isValid()) {
		return;
	}
	// Only re-extract the union of old + new selection: those are the only voxels
	// whose FlagOutline bit changes. Everything outside is unchanged, so no mesh
	// re-extraction is needed there.
	voxel::Region dirtyRegion = clamped;
	const voxel::Region oldRegion = selectionCalculateRegion(*node);
	if (oldRegion.isValid()) {
		dirtyRegion.accumulate(oldRegion);
	}
	node->clearSelection();
	node->select(clamped);
	SelectBrush &selectBrush = _modifier->selectBrush();
	if (selectBrush.selectMode() == SelectMode::Box3D) {
		selectBrush.box3D().setSelectionRegion(clamped);
	}
	modified(nodeUUID, dirtyRegion, SceneModifiedFlags::NoUndo);
}

void SceneManager::selectionSetEllipse(const core::UUID &nodeUUID) {
	beforeSceneMutation();
	if (isLocked()) {
		return;
	}
	scenegraph::SceneGraphNode *node = sceneGraphModelNodeByUUID(nodeUUID);
	if (node == nullptr) {
		return;
	}
	SelectBrush &brush = _modifier->selectBrush();
	if (!brush.circle().valid()) {
		return;
	}
	const math::Vec3i &center = brush.circle().center();
	const int radiusU = brush.circle().radiusU();
	const int radiusV = brush.circle().radiusV();
	const int depth = brush.circle().depth();
	const voxel::FaceNames face = brush.circle().face();
	int uAxis;
	int vAxis;
	select::Circle::ellipseAxes(face, uAxis, vAxis);
	const int faceAxisIdx = math::getIndexForAxis(voxel::faceToAxis(face));
	const bool is3D = brush.circle().is3D();
	const bool positiveNormal = voxel::isPositiveFace(face);

	// Calculate the bounding region of the new ellipse
	const voxel::Region &vol = node->region();
	math::Vec3i mins = center;
	math::Vec3i maxs = center;
	mins[uAxis] -= radiusU;
	maxs[uAxis] += radiusU;
	mins[vAxis] -= radiusV;
	maxs[vAxis] += radiusV;
	if (positiveNormal) {
		mins[faceAxisIdx] -= depth;
	} else {
		maxs[faceAxisIdx] += depth;
	}
	voxel::Region ellipseRegion(mins, maxs);
	ellipseRegion.cropTo(vol);

	voxel::RawVolume *volume = node->volume();

	// Clear only the positions flagged by the previous ellipse (not all selections)
	voxel::Region dirtyRegion = ellipseRegion;
	core::DynamicArray<math::Vec3i> &history = brush.circle().history();
	for (const math::Vec3i &pos : history) {
		const voxel::Voxel &v = volume->voxel(pos);
		if (!voxel::isAir(v.getMaterial())) {
			voxel::Voxel modified = v;
			modified.setFlags(modified.getFlags() & ~voxel::FlagOutline);
			volume->setVoxel(pos, modified);
			dirtyRegion.accumulate(pos);
		}
	}
	history.clear();

	// Apply the new ellipse selection and record positions
	auto selectFunc = [&](int x, int y, int z, const voxel::Voxel &v) {
		const math::Vec3i pos(x, y, z);
		if (select::Circle::insideSelection(pos, center, radiusU, radiusV, depth, is3D,
										  uAxis, vAxis, faceAxisIdx, positiveNormal)) {
			voxel::Voxel modified = v;
			modified.setFlags(modified.getFlags() | voxel::FlagOutline);
			volume->setVoxel(x, y, z, modified);
			history.push_back(pos);
		}
	};
	if (depth > 1) {
		voxelutil::VisitSolid condition;
		voxelutil::visitVolume(*volume, ellipseRegion, selectFunc, condition);
	} else {
		voxelutil::visitSurfaceVolume(*volume, selectFunc);
	}

	modified(nodeUUID, dirtyRegion, SceneModifiedFlags::NoUndo);
}

void SceneManager::resetLastTrace() {
	if (!_traceViaMouse) {
		return;
	}
	_lastRaytraceX = _lastRaytraceY = -1;
}

static bool shouldGetMerged(const scenegraph::SceneGraphNode &node, NodeMergeFlags flags) {
	bool add = false;
	if ((flags & NodeMergeFlags::Visible) == NodeMergeFlags::Visible) {
		add = node.visible();
	} else if ((flags & NodeMergeFlags::Invisible) == NodeMergeFlags::Invisible) {
		add = !node.visible();
	} else if ((flags & NodeMergeFlags::Locked) == NodeMergeFlags::Locked) {
		add = node.locked();
	} else if ((flags & NodeMergeFlags::All) == NodeMergeFlags::All) {
		add = true;
	}
	return add;
}

int SceneManager::mergeNodes(const core::Buffer<int>& nodeIds) {
	beforeSceneMutation();
	int parent = 0;
	const scenegraph::SceneGraphNode* firstNode = sceneGraphNode(nodeIds.front());
	if (firstNode) {
		parent = _sceneGraph.parentId(*firstNode);
	}

	// compute the target parent's world transform so we can bake transforms
	// relative to it - otherwise the parent's transform would be applied twice
	// (once baked into voxels, once via the parent chain during rendering)
	math::Mat4f parentWorldMatrix(1.0f);
	if (parent != InvalidNodeId && _sceneGraph.hasNode(parent)) {
		const scenegraph::SceneGraphNode &parentNode = _sceneGraph.node(parent);
		const scenegraph::FrameTransform &parentTransform = _sceneGraph.transformForFrame(parentNode, _currentFrameIdx);
		parentWorldMatrix = parentTransform.worldMatrix();
	}
	const math::Mat4f invParentWorldMatrix = math::inverse(parentWorldMatrix);

	scenegraph::SceneGraph newSceneGraph;
	for (int nodeId : nodeIds) {
		const scenegraph::SceneGraphNode *node = sceneGraphNode(nodeId);
		if (node == nullptr || !node->isAnyModelNode()) {
			continue;
		}
		const scenegraph::FrameTransform &transform = _sceneGraph.transformForFrame(*node, _currentFrameIdx);
		const math::Mat4f relativeMatrix = invParentWorldMatrix * transform.worldMatrix();
		const voxel::RawVolume *srcVolume = _sceneGraph.resolveVolume(*node);
		if (srcVolume == nullptr) {
			Log::error("Skip merge for node %i ('%s'): could not resolve volume", nodeId, node->name().c_str());
			continue;
		}
		voxel::RawVolume *bakedVolume =
			voxelutil::applyTransformToVolume(*srcVolume, relativeMatrix, node->pivot());
		if (bakedVolume == nullptr) {
			continue;
		}
		scenegraph::SceneGraphNode copiedNode(scenegraph::SceneGraphNodeType::Model);
		scenegraph::copyNode(*node, copiedNode, false, false);
		copiedNode.setVolume(bakedVolume);
		copiedNode.setPalette(_sceneGraph.resolvePalette(*node));
		newSceneGraph.emplace(core::move(copiedNode));
	}
	const scenegraph::SceneGraph::MergeResult &merged = newSceneGraph.merge();
	if (!merged.hasVolume()) {
		return InvalidNodeId;
	}

	memento::ScopedMementoGroup mementoGroup(*_mementoHandler, "merge");
	scenegraph::SceneGraphNode newNode(scenegraph::SceneGraphNodeType::Model);
	newNode.setVolume(merged.volume());
	newNode.setPalette(merged.palette());
	newNode.setNormalPalette(merged.normalPalette());
	if (firstNode) {
		newNode.setName(firstNode->name());
		newNode.setVisible(firstNode->visible());
		newNode.setLocked(firstNode->locked());
		newNode.setColor(firstNode->color());
		newNode.addProperties(firstNode->properties());
	}

	int newNodeId = moveNodeToSceneGraph(newNode, parent);
	if (newNodeId == InvalidNodeId) {
		return newNodeId;
	}
	// Drop ModelReferences before the Models they point at so removeNode does not refuse
	// deletion of still-referenced sources (and so we never leave dangling refs in the scene).
	core::Buffer<int> removeOrder;
	removeOrder.reserve(nodeIds.size());
	for (int nodeId : nodeIds) {
		if (const scenegraph::SceneGraphNode *node = sceneGraphNode(nodeId)) {
			if (node->isReferenceNode()) {
				removeOrder.push_back(nodeId);
			}
		}
	}
	for (int nodeId : nodeIds) {
		if (const scenegraph::SceneGraphNode *node = sceneGraphNode(nodeId)) {
			if (node->isModelNode()) {
				removeOrder.push_back(nodeId);
			}
		}
	}
	for (int nodeId : removeOrder) {
		if (scenegraph::SceneGraphNode *node = sceneGraphNode(nodeId)) {
			_mementoHandler->markNodeRemove(_sceneGraph, *node);
		}
	}
	for (int nodeId : removeOrder) {
		if (!_sceneGraph.removeNode(nodeId, false)) {
			Log::error("Failed to remove node %i during merge", nodeId);
		}
	}
	return newNodeId;
}

int SceneManager::mergeNodes(NodeMergeFlags flags) {
	beforeSceneMutation();
	if (isLocked()) {
		return InvalidNodeId;
	}
	core::Buffer<int> nodeIds;
	nodeIds.reserve(_sceneGraph.size(scenegraph::SceneGraphNodeType::AllModels));
	// Include ModelReferences so their transforms are baked and they are removed with the merge.
	// beginModel() alone would delete source Models and leave dangling references (crash on AABB).
	for (auto iter = _sceneGraph.beginAllModels(); iter != _sceneGraph.end(); ++iter) {
		const scenegraph::SceneGraphNode &node = *iter;
		if (!shouldGetMerged(node, flags)) {
			continue;
		}
		nodeIds.push_back(node.id());
	}

	if (nodeIds.size() <= 1) {
		return InvalidNodeId;
	}

	return mergeNodes(nodeIds);
}

int SceneManager::mergeNodes(int nodeId1, int nodeId2) {
	beforeSceneMutation();
	if (isLocked()) {
		return InvalidNodeId;
	}
	if (!_sceneGraph.hasNode(nodeId1) || !_sceneGraph.hasNode(nodeId2)) {
		return InvalidNodeId;
	}
	voxel::RawVolume *volume1 = volume(nodeId1);
	if (volume1 == nullptr) {
		return InvalidNodeId;
	}
	voxel::RawVolume *volume2 = volume(nodeId2);
	if (volume2 == nullptr) {
		return InvalidNodeId;
	}
	core::Buffer<int> nodeIds(2);
	nodeIds[0] = nodeId1;
	nodeIds[1] = nodeId2;
	return mergeNodes(nodeIds);
}

void SceneManager::resetSceneState() {
	core_trace_scoped(ResetSceneState);
	setFallingPartsEnabled(false);
	// this also resets the cursor voxel - but nodeActivate() will set it to the first usable index
	// that's why this call must happen before the nodeActivate() call.
	_modifier->reset();
	int nodeId = (*_sceneGraph.beginModel()).id();
	for (const auto &entry : _sceneGraph.nodes()) {
		const scenegraph::SceneGraphNode &node = entry->second;
		if (node.isModelNode() && node.visible()) {
			nodeId = node.id();
			break;
		}
	}
	_selectionRegionCache.invalidate();
	scenegraph::SceneGraphNode &node = _sceneGraph.node(nodeId);
	// ensure that the first model node is active and re-select the first model node.
	// therefore we first "select" the root node, then switch back to the first model node.
	_sceneGraph.setActiveNode(_sceneGraph.root().id());
	{
		core_trace_scoped(ResetSceneNodeActivate);
		nodeActivate(nodeId);
	}
	setCurrentFrame(0);
	{
		core_trace_scoped(MementoClearStates);
		_mementoHandler->clearStates();
	}
	Log::debug("New volume for node %i", nodeId);
	_mementoHandler->markInitialSceneState(_sceneGraph);
	_dirty = false;
	*_result = voxelutil::PickResult();
	_modifier->setCursorVoxel(voxel::createVoxel(node.palette(), 0));
	{
		// TODO: happens in nodeActivate already
		setCursorPosition(cursorPosition(), voxel::FaceNames::Max, true);
		setReferencePosition(node.region().getCenter());
		resetLastTrace();
	}
	if (server().isRunning()) {
		core_trace_scoped(ResetSceneBroadcastState);
		SceneStateMessage msg(_sceneGraph);
		server().network().broadcast(msg, 0);
	}
}

void SceneManager::onNewNodeAdded(int newNodeId, bool isChildren) {
	if (newNodeId == InvalidNodeId) {
		return;
	}

	if (!isChildren) {
		_sceneGraph.updateTransforms();
	}

	if (scenegraph::SceneGraphNode *node = sceneGraphNode(newNodeId)) {
		const core::String &name = node->name();
		const scenegraph::SceneGraphNodeType type = node->type();
		const core::String &uuidStr = node->uuid().str();
		Log::debug("Adding node %i with name %s (type: %s, uuid: %s)", newNodeId, name.c_str(),
				   scenegraph::SceneGraphNodeTypeStr[(int)type], uuidStr.c_str());

		_mementoHandler->markNodeAdded(_sceneGraph, *node);

		for (const core::UUID &childUUID : node->children()) {
			scenegraph::SceneGraphNode *child = _sceneGraph.findNodeByUUID(childUUID);
			if (child != nullptr) {
				onNewNodeAdded(child->id(), true);
			}
		}

		markDirty();

		Log::debug("Add node %i to scene graph", newNodeId);
		if (type == scenegraph::SceneGraphNodeType::Model) {
			const voxel::Region &region = node->region();
			// update the whole volume
			_sceneRenderer->updateNodeRegion(node->uuid(), region);

			*_result = voxelutil::PickResult();
			if (!isChildren) {
				nodeActivate(newNodeId);
			}
		} else if (!isChildren &&
				   (node->isPointNode() || node->isParticleEmitterNode() || node->isCameraNode() || node->isLightNode())) {
			nodeActivate(newNodeId);
		}
	}
}

int SceneManager::moveNodeToSceneGraph(scenegraph::SceneGraphNode &node, int parent) {
	beforeSceneMutation();
	if (isLocked()) {
		return InvalidNodeId;
	}
	const int newNodeId = scenegraph::moveNodeToSceneGraph(_sceneGraph, node, parent);
	onNewNodeAdded(newNodeId, false);
	return newNodeId;
}

bool SceneManager::loadSceneGraph(scenegraph::SceneGraph&& sceneGraph, bool disconnect) {
	if (!replaceSceneGraph(core::move(sceneGraph), disconnect)) {
		return false;
	}
	if (_sceneGraph.size() > 1u && !_sceneGraph.empty(scenegraph::SceneGraphNodeType::Group)) {
		nodeActivate(_sceneGraph.root().id());
	}
	_sceneFile.clear();
	_needAutoSave = false;
	return true;
}

bool SceneManager::replaceSceneGraph(scenegraph::SceneGraph &&sceneGraph, bool disconnect) {
	beforeSceneMutation();
	core_trace_scoped(LoadSceneGraph);
	stopAudioPreview();
	stopSceneScriptSounds();
	_sceneScriptParticles.stop();

	if (disconnect && client().isConnected() && !server().isRunning()) {
		disconnectFromServer();
	}

	{
		core_trace_scoped(LoadSceneGraphAssign);
		_runtime->reset();
		_sceneGraph = core::move(sceneGraph);
	}
	convertLegacySun(_sceneGraph, false);
	const auto &root = _sceneGraph.root();
	const core::String &storedMode = root.property(SceneShadingModeProperty);
	const int mode = storedMode.toInt();
	if (!storedMode.empty() && mode >= 0 && mode <= LegacyShadowsAndLightsMode) {
		setShadingMode(shadingModeFromValue(mode), false);
	} else if (!root.property(scenegraph::PropSunShadows).empty()) {
		setShadingMode(root.property(scenegraph::PropSunShadows) == "true" ? ShadingMode::Shadows : ShadingMode::Lit,
					   false);
	}
	{
		core_trace_scoped(LoadSceneGraphRendererClear);
		_sceneRenderer->clear();
	}
	// stop any running animation
	core::getVar(cfg::VoxEditAnimationPlaying)->setVal(false);
	command::executeCommands("animate 0");

	const size_t nodesAdded = _sceneGraph.size();
	const bool hasParticleEmitters = !_sceneGraph.empty(scenegraph::SceneGraphNodeType::ParticleEmitter);
	if (nodesAdded == 0) {
		const int modelSize = 128;
		if (_sceneGraph.empty(scenegraph::SceneGraphNodeType::Point) && !hasParticleEmitters &&
			_sceneGraph.empty(scenegraph::SceneGraphNodeType::Light) &&
			_sceneGraph.empty(scenegraph::SceneGraphNodeType::Data)) {
			Log::warn("Failed to load any model volumes");
			const voxel::Region &region = voxel::Region::fromSize(modelSize);
			newScene(true, "", region);
			return false;
		} else {
			// The editor needs a model even when the file only contains non-model nodes.
			addModelChild("", modelSize, modelSize, modelSize);
		}
	}
	resetSceneState();
	if (nodesAdded == 0 && hasParticleEmitters) {
		nodeActivate((*_sceneGraph.begin(scenegraph::SceneGraphNodeType::ParticleEmitter)).id());
	}
	return true;
}

bool SceneManager::splitVolumes() {
	beforeSceneMutation();
	if (isLocked()) {
		return false;
	}
	const int splitSize = _maxSuggestedVolumeSize->intVal();
	const math::Vec3i maxSize(splitSize);
	scenegraph::SceneGraph newSceneGraph;
	if (scenegraph::splitVolumes(_sceneGraph, newSceneGraph, false, false, false, maxSize)) {
		return replaceSceneGraph(core::move(newSceneGraph), true);
	}

	scenegraph::SceneGraph newSceneGraph2;
	if (scenegraph::splitVolumes(_sceneGraph, newSceneGraph2, false, true, false, maxSize)) {
		return replaceSceneGraph(core::move(newSceneGraph2), true);
	}
	return false;
}

const scenegraph::SceneGraphNode *SceneManager::sceneGraphModelNode(int nodeId) const {
	const scenegraph::SceneGraphNode *node = sceneGraphNode(nodeId);
	if (node == nullptr || node->type() != scenegraph::SceneGraphNodeType::Model) {
		return nullptr;
	}
	return node;
}

scenegraph::SceneGraphNode *SceneManager::sceneGraphModelNode(int nodeId) {
	scenegraph::SceneGraphNode *node = sceneGraphNode(nodeId);
	if (node == nullptr || node->type() != scenegraph::SceneGraphNodeType::Model) {
		return nullptr;
	}
	return node;
}

scenegraph::SceneGraphNode *SceneManager::sceneGraphNode(int nodeId) {
	if (_sceneGraph.hasNode(nodeId)) {
		return &_sceneGraph.node(nodeId);
	}
	return nullptr;
}

scenegraph::SceneGraphNode *SceneManager::sceneGraphNodeByUUID(const core::UUID &uuid) {
	return _sceneGraph.findNodeByUUID(uuid);
}

const scenegraph::SceneGraphNode *SceneManager::sceneGraphNodeByUUID(const core::UUID &uuid) const {
	return _sceneGraph.findNodeByUUID(uuid);
}

scenegraph::SceneGraphNode *SceneManager::sceneGraphModelNodeByUUID(const core::UUID &uuid) {
	scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(uuid);
	if (node == nullptr || node->type() != scenegraph::SceneGraphNodeType::Model) {
		return nullptr;
	}
	return node;
}

const scenegraph::SceneGraphNode *SceneManager::sceneGraphModelNodeByUUID(const core::UUID &uuid) const {
	const scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(uuid);
	if (node == nullptr || node->type() != scenegraph::SceneGraphNodeType::Model) {
		return nullptr;
	}
	return node;
}

const scenegraph::SceneGraphNode *SceneManager::sceneGraphNode(int nodeId) const {
	if (_sceneGraph.hasNode(nodeId)) {
		return &_sceneGraph.node(nodeId);
	}
	return nullptr;
}

const scenegraph::SceneGraph &SceneManager::sceneGraph() const {
	return _sceneGraph;
}

scenegraph::SceneGraph &SceneManager::sceneGraph() {
	return _sceneGraph;
}

uint64_t SceneManager::calculateHash() const {
	uint64_t stamp = 14695981039346656037ull;
	auto mix = [&](uint64_t v) {
		stamp ^= v + 0x9e3779b97f4a7c15ull + (stamp << 6u) + (stamp >> 2u);
	};
	mix((uint64_t)_mementoHandler->stateSize());
	mix((uint64_t)_mementoHandler->statePosition());
	mix(_volumeEditSerial);
	mix((uint64_t)_sceneGraph.size());
	const voxel::Region region = _sceneGraph.sceneRegion();
	if (region.isValid()) {
		const math::Vec3i &mins = region.getLowerCorner();
		const math::Vec3i &maxs = region.getUpperCorner();
		mix((uint64_t)(uint32_t)mins.x);
		mix((uint64_t)(uint32_t)mins.y);
		mix((uint64_t)(uint32_t)mins.z);
		mix((uint64_t)(uint32_t)maxs.x);
		mix((uint64_t)(uint32_t)maxs.y);
		mix((uint64_t)(uint32_t)maxs.z);
	}
	for (const auto &e : _sceneGraph.nodes()) {
		const scenegraph::SceneGraphNode &node = e->value;
		if (node.isLightNode()) {
			if (_sceneGraph.visibleForFrame(node, 0)) {
				mix((uint64_t)node.id());
				const auto world = _sceneGraph.worldMatrix(node);
				mix(core::hash(math::value_ptr(world), sizeof(world)));
				for (const auto &property : node.properties()) {
					mix(core::hash(property->key.c_str()));
					mix(core::hash(property->value.c_str()));
				}
			}
			continue;
		}
		if (!node.isAnyModelNode() || !node.visible()) {
			continue;
		}
		mix((uint64_t)node.id());
		const voxel::RawVolume *volume = _sceneGraph.resolveVolume(node);
		mix((uint64_t)(uintptr_t)volume);
		if (volume != nullptr) {
			mix((uint64_t)volume->region().voxels());
		}
		mix(_sceneGraph.resolvePalette(node).hash());
	}
	return stamp;
}

bool SceneManager::setAnimation(const core::String &animation) {
	beforeSceneMutation();
	if (isLocked()) {
		return false;
	}
	return _sceneGraph.setAnimation(animation);
}

bool SceneManager::addAnimation(const core::String &animation) {
	beforeSceneMutation();
	if (isLocked()) {
		return false;
	}
	if (_sceneGraph.addAnimation(animation)) {
		_mementoHandler->markAnimationAdded(_sceneGraph, animation);
		return true;
	}
	return false;
}

bool SceneManager::duplicateAnimation(const core::String &animation, const core::String &newName) {
	beforeSceneMutation();
	if (isLocked()) {
		return false;
	}
	if (_sceneGraph.duplicateAnimation(animation, newName)) {
		_mementoHandler->markAnimationAdded(_sceneGraph, animation);
		return true;
	}
	return false;
}

bool SceneManager::removeAnimation(const core::String &animation) {
	beforeSceneMutation();
	if (isLocked()) {
		return false;
	}
	if (_sceneGraph.removeAnimation(animation)) {
		_mementoHandler->markAnimationRemoved(_sceneGraph, animation);
		return true;
	}
	return false;
}

bool SceneManager::setNewVolume(int nodeId, voxel::RawVolume* volume, bool deleteMesh) {
	core_trace_scoped(SetNewVolume);
	scenegraph::SceneGraphNode* node = sceneGraphNode(nodeId);
	if (node == nullptr) {
		return false;
	}
	return setSceneGraphNodeVolume(*node, volume);
}

bool SceneManager::setSceneGraphNodeVolume(scenegraph::SceneGraphNode &node, voxel::RawVolume* volume) {
	if (node.type() != scenegraph::SceneGraphNodeType::Model) {
		return false;
	}
	if (node.volume() == volume) {
		return true;
	}

	_modifier->cancelDraft();
	_modifier->finishEdit(BrushEditFinishReason::ExternalInvalidate);
	++_volumeEditSerial;
	_sceneGraph.setNodeVolume(node, volume);

	const voxel::Region& region = volume->region();

	_dirty = false; // TODO: why is this not dirty? should it be dirty when the volume changes?
	*_result = voxelutil::PickResult();
	setCursorPosition(cursorPosition(), _modifier->cursorFace(), true);
	setReferencePosition(region.getLowerCenter());
	resetLastTrace();
	return true;
}

bool SceneManager::newScene(bool force, const core::String &name, voxel::RawVolume *v) {
	if (isLocked()) {
		return false;
	}
	beforeSceneMutation();
	stopSceneScriptSounds();
	_sceneScriptParticles.stop();
	_runtime->reset();
	_sceneGraph.clear();
	_sceneRenderer->clear();

	scenegraph::SceneGraphNode newNode(scenegraph::SceneGraphNodeType::Model);
	newNode.setVolume(v);
	if (name.empty()) {
		newNode.setName("unnamed");
	} else {
		newNode.setName(name);
	}
	palette::Palette palette;
	const core::String &paletteName = core::getVar(cfg::VoxEditLastPalette)->strVal();
	if (!palette.load(paletteName.c_str())) {
		palette = voxel::getPalette();
	}
	newNode.setPalette(palette);
	const int nodeId = scenegraph::moveNodeToSceneGraph(_sceneGraph, newNode, 0);
	if (nodeId == InvalidNodeId) {
		Log::error("Failed to add empty volume to new scene graph");
		return false;
	}
	addSun(_sceneGraph);
	setReferencePosition(v->region().getLowerCenter());
	resetSceneState();
	_sceneFile.clear();
	_needAutoSave = false;
	return true;
}

bool SceneManager::newScene(bool force, const core::String& name, const voxel::Region& region) {
	if (isLocked()) {
		return false;
	}
	if (dirty() && !force) {
		return false;
	}
	const size_t bytes = voxel::RawVolume::size(region);
	if (!app::App::getInstance()->hasEnoughMemory(bytes)) {
		const core::String &humanReadableSize = core::string::humanSize(bytes);
		Log::error("Not enough memory to create new scene with region %s (need %s)", region.toString().c_str(),
				   humanReadableSize.c_str());
		return false;
	}
	voxel::RawVolume *v = new voxel::RawVolume(region);
	return newScene(force, name, v);
}

void SceneManager::nodeGroupRotate(math::Axis axis) {
	nodeForeachGroup([&](scenegraph::SceneGraphNode &node) {
		const voxel::RawVolume *v = node.volume();
		if (v == nullptr) {
			return;
		}
		voxel::RawVolume *newVolume = voxelutil::rotateAxis(v, axis);
		if (newVolume == nullptr) {
			return;
		}
		math::Vec3f pivot = node.pivot();
		voxel::Region r = newVolume->region();
		r.accumulate(v->region());
		setSceneGraphNodeVolume(node, newVolume);
		modified(node.uuid(), r);
		for (auto *kfAnim : node.allKeyFrames()) {
			for (auto &kf : kfAnim->value) {
				scenegraph::SceneGraphTransform &transform = kf.transform();
				transform.rotate(axis);
			}
		}
		_sceneGraph.updateTransforms();
		const int idx1 = (math::getIndexForAxis(axis) + 1) % 3;
		const int idx2 = (idx1 + 1) % 3;
		core::exchange(pivot[idx1], pivot[idx2]);
		node.setPivot(pivot);
		_mementoHandler->markKeyFramesChange(_sceneGraph, node);
	});
}

static math::Vec3f rotateVec3AroundPivot(const math::Vec3f &pos, const math::Vec3f &pivot, math::Axis axis) {
	const math::Vec3f rel = pos - pivot;
	math::Vec3f result = pos;
	if (axis == math::Axis::Y) {
		// CCW in XZ plane - matches voxelutil::rotateAxis(Y) voxel mapping
		result.x = pivot.x - rel.z;
		result.z = pivot.z + rel.x;
	} else if (axis == math::Axis::X) {
		// CW in YZ plane - matches voxelutil::rotateAxis(X) voxel mapping
		result.y = pivot.y + rel.z;
		result.z = pivot.z - rel.y;
	} else {
		// CW in XY plane - matches voxelutil::rotateAxis(Z) voxel mapping
		result.x = pivot.x + rel.y;
		result.y = pivot.y - rel.x;
	}
	return result;
}

void SceneManager::nodeRotateAll(math::Axis axis) {
	const voxel::Region sceneReg = _sceneGraph.sceneRegion(_currentFrameIdx);
	if (!sceneReg.isValid()) {
		return;
	}
	const math::Vec3f scenePivot = sceneReg.calcCenterf();

	for (auto *e : _sceneGraph.nodes()) {
		scenegraph::SceneGraphNode &node = e->value;
		if (!node.isModelNode()) {
			continue;
		}
		const voxel::RawVolume *v = node.volume();
		if (v == nullptr) {
			continue;
		}
		voxel::RawVolume *newVolume = voxelutil::rotateAxis(v, axis);
		if (newVolume == nullptr) {
			continue;
		}
		const math::Vec3f oldRegionCenter = v->region().calcCenterf();
		const math::Vec3f newRegionCenter = newVolume->region().calcCenterf();

		math::Vec3f pivot = node.pivot();
		voxel::Region r = newVolume->region();
		r.accumulate(v->region());
		setSceneGraphNodeVolume(node, newVolume);
		modified(node.id(), r);

		for (auto *kfAnim : node.allKeyFrames()) {
			for (auto &kf : kfAnim->value) {
				scenegraph::SceneGraphTransform &transform = kf.transform();
				// Rotate the volume's world-space center around the scene pivot,
				// then back-compute the new translation so the center lands correctly.
				const math::Vec3f worldCenter = transform.worldTranslation() + oldRegionCenter;
				const math::Vec3f newWorldCenter = rotateVec3AroundPivot(worldCenter, scenePivot, axis);
				transform.setWorldTranslation(newWorldCenter - newRegionCenter);
			}
		}
		_sceneGraph.updateTransforms();

		const int idx1 = (math::getIndexForAxis(axis) + 1) % 3;
		const int idx2 = (idx1 + 1) % 3;
		core::exchange(pivot[idx1], pivot[idx2]);
		node.setPivot(pivot);
		_mementoHandler->markKeyFramesChange(_sceneGraph, node);
	}
}

void SceneManager::nodeMoveVoxels(int nodeId, const math::Vec3i& m) {
	beforeSceneMutation();
	if (isLocked()) {
		return;
	}
	voxel::RawVolume* v = volume(nodeId);
	if (v == nullptr) {
		return;
	}
	if (hasSelection(_sceneGraph.uuid(nodeId))) {
		// Move only the selected voxels (those with FlagOutline set)
		const voxel::Region &region = v->region();
		const math::Vec3i &mins = region.getLowerCorner();
		const math::Vec3i &maxs = region.getUpperCorner();

		// First pass: collect selected voxels and clear them
		core::DynamicArray<math::Vec3i> positions;
		core::DynamicArray<voxel::Voxel> voxels;
		for (int32_t z = mins.z; z <= maxs.z; ++z) {
			for (int32_t y = mins.y; y <= maxs.y; ++y) {
				for (int32_t x = mins.x; x <= maxs.x; ++x) {
					const voxel::Voxel &voxel = v->voxel(x, y, z);
					if ((voxel.getFlags() & voxel::FlagOutline) != 0) {
						positions.push_back(math::Vec3i(x, y, z));
						voxels.push_back(voxel);
						v->setVoxel(x, y, z, voxel::Voxel());
					}
				}
			}
		}

		// Second pass: place voxels at new positions
		for (size_t i = 0; i < positions.size(); ++i) {
			const math::Vec3i newPos = positions[i] + m;
			if (region.containsPoint(newPos)) {
				v->setVoxel(newPos, voxels[i]);
			}
		}
	} else {
		v->move(m);
	}
	modified(nodeId, v->region());
}

void SceneManager::nodeGroupMoveVoxels(int x, int y, int z) {
	if (isLocked()) {
		return;
	}
	const math::Vec3i v(x, y, z);
	nodeForeachGroup([&](const core::UUID &nodeUUID) {
		nodeMoveVoxels(nodeUUID, v);
	});
}

void SceneManager::nodeShift(int nodeId, const math::Vec3i& m) {
	beforeSceneMutation();
	if (isLocked()) {
		return;
	}
	scenegraph::SceneGraphNode* node = sceneGraphNode(nodeId);
	if (node == nullptr) {
		return;
	}
	voxel::RawVolume *v = node->volume();
	if (v == nullptr) {
		return;
	}
	voxel::Region region = v->region();
	v->translate(m);
	region.accumulate(v->region());
	modified(nodeId, region);
}

void SceneManager::nodeGroupShift(int x, int y, int z) {
	if (isLocked()) {
		return;
	}
	const math::Vec3i v(x, y, z);
	nodeForeachGroup([&](const core::UUID &nodeUUID) {
		nodeShift(nodeUUID, v);
	});
}

bool SceneManager::setGridResolution(const math::Vec3i &resolution) {
	if (isLocked()) {
		return false;
	}
	if (_modifier->gridResolution() == resolution) {
		return false;
	}
	_modifier->setGridResolution(resolution);
	setCursorPosition(cursorPosition(), _modifier->cursorFace(), true);
	return true;
}

bool SceneManager::setGridResolution(int resolution) {
	return setGridResolution(math::Vec3i(resolution));
}

void SceneManager::releasePreview(const scenegraph::SceneGraph &view) {
	_sceneRenderer->waitForPendingExtractions();
	for (auto entry : view.nodes()) {
		const auto &node = entry->value;
		const auto *original = _sceneGraph.findNodeByUUID(node.uuid());
		if (node.isModelNode() && (!original || node.volume() != original->volume())) {
			_sceneRenderer->removeNode(node.uuid());
		}
	}
	// Detach renderer pointers before the session frees draft volumes and palettes.
	_sceneRenderer->update();
}

void SceneManager::render(voxelrender::RenderContext &renderContext, voxelrender::RenderContext &modifierRenderContext, const video::Camera& camera, uint8_t renderMask) {
	{
		core_trace_scoped(RenderContextBeginFrame);
		renderContext.beginFrame();
	}
	renderContext.frame = _currentFrameIdx;
	const bool particlePreview = hasParticlePreview();
	const auto previousMode = renderContext.renderMode;
	if (particlePreview) {
		renderContext.renderMode = voxelrender::RenderMode::Scene;
	}
	renderContext.sceneGraph = renderContext.isEditMode() ? &_modifier->renderSceneGraph() : &previewScene();

	const bool renderScene = (renderMask & RenderScene) != 0u;
	if (renderScene) {
		_sceneRenderer->renderScene(renderContext, camera);
	}

	{
		core_trace_scoped(ResolveMultisampling);
		// Bloom the volume before overlays so grid, cursor, and gizmos stay unbloomed.
		renderContext.resolveMultisampling();
	}
	if (renderScene) {
		renderContext.renderDecals(camera);
		const core::DynamicArray<particle::Particle> &preview = _particlePreview.particles();
		const core::DynamicArray<particle::Particle> &script = sceneScriptParticles();
		if (script.empty() || !renderContext.isSceneMode()) {
			_sceneRenderer->renderParticles(renderContext, camera, preview);
		} else if (preview.empty()) {
			_sceneRenderer->renderParticles(renderContext, camera, script);
		} else {
			core::DynamicArray<particle::Particle> particles;
			particles.reserve(preview.size() + script.size());
			particles.append(preview);
			particles.append(script);
			_sceneRenderer->renderParticles(renderContext, camera, particles);
		}
	}
	renderContext.applyBloom();
	renderContext.beginOverlays();

	const bool renderUI = (renderMask & RenderUI) != 0u;
	if (renderUI && renderContext.isSceneMode() && !renderContext.onlyModels &&
		core::getVar(cfg::VoxEditShowPlane)->boolVal()) {
		_modifier->renderGridPlane(camera);
	}
	if (renderUI && !particlePreview) {
		_sceneRenderer->setAddNodePreview(*_addNodePreview);
		_sceneRenderer->renderUI(renderContext, camera);
		const scenegraph::SceneGraphNode *active = _sceneGraph.findNodeByUUID(_sceneGraph.activeNodeUUID());
		if (renderContext.isEditMode() && active != nullptr && active->isAnyModelNode()) {
			core_trace_scoped(ModifierRender);
			const math::Mat4f &mat = worldMatrix(renderContext.frame, renderContext.applyTransforms());
			_modifier->render(modifierRenderContext, camera, activePalette(), mat);
		}
	}

	{
		core_trace_scoped(RenderContextEndFrame);
		renderContext.endFrame();
	}
	renderContext.renderMode = previousMode;
}

int SceneManager::toNodeId(const command::CommandArgs& args, int defaultVal, const core::String &name) const {
	if (!args.has(name)) {
		return defaultVal;
	}
	const core::String &nodeId = args.str(name);
	core::UUID uuid(nodeId);
	if (uuid.isValid()) {
		const scenegraph::SceneGraphNode* node = _sceneGraph.findNodeByUUID(uuid);
		if (node != nullptr) {
			return node->id();
		}
	}
	return args.intVal(name, defaultVal);
}

core::UUID SceneManager::toNodeUUID(const command::CommandArgs &args, const core::UUID &defaultVal,
									const core::String &name) const {
	if (!args.has(name)) {
		return defaultVal;
	}
	const core::String &nodeId = args.str(name);
	core::UUID uuid(nodeId);
	if (uuid.isValid() && _sceneGraph.findNodeByUUID(uuid) != nullptr) {
		return uuid;
	}
	const int id = args.intVal(name, InvalidNodeId);
	if (id != InvalidNodeId && _sceneGraph.hasNode(id)) {
		return _sceneGraph.node(id).uuid();
	}
	return defaultVal;
}

void SceneManager::construct() {
	const core::VarDef voxEditPaletteColorSize(cfg::VoxEditPaletteColorSize, 1.0f, 0.5f, 4.0f, N_("Palette color size"), N_("Palette color cell size relative to the UI frame height"));
	core::Var::registerVar(voxEditPaletteColorSize);
	const core::VarDef voxEditColorWheel(cfg::VoxEditColorWheel, false, N_("Color wheel"), N_("Use the color wheel in the palette color editing"));
	core::Var::registerVar(voxEditColorWheel);
	const core::VarDef voxEditShowColorPicker(cfg::VoxEditShowColorPicker, false, N_("Color picker"), N_("Always show the color picker below the palette"));
	core::Var::registerVar(voxEditShowColorPicker);
	const core::VarDef voxEditModificationDismissMillis(cfg::VoxEditModificationDismissMillis, 1500, N_("Modification highlight"), N_("Milliseconds that a region should get highlighted in a few situations"));
	core::Var::registerVar(voxEditModificationDismissMillis);
	const core::VarDef voxEditRegionSizes(cfg::VoxEditRegionSizes, "", N_("Region sizes"), N_("Show fixed region sizes in the volume inspector"));
	core::Var::registerVar(voxEditRegionSizes);
	const core::VarDef voxEditLocalSpace(cfg::VoxEditLocalSpace, true, N_("Local transforms"), N_("Use local space for transforms"));
	core::Var::registerVar(voxEditLocalSpace);
	const core::VarDef voxEditShowgrid(cfg::VoxEditShowgrid, true, N_("Grid"), N_("Show the grid"));
	core::Var::registerVar(voxEditShowgrid);
	const core::VarDef voxEditShowlockedaxis(cfg::VoxEditShowlockedaxis, true, N_("Show locked axis"), N_("Show the currently locked axis"));
	core::Var::registerVar(voxEditShowlockedaxis);
	const core::VarDef voxEditShowaabb(cfg::VoxEditShowaabb, true, N_("Bounding box"), N_("Show the axis aligned bounding box"));
	core::Var::registerVar(voxEditShowaabb);
	core::Var::registerVar(core::VarDef(cfg::VoxEditShowColliders, false, N_("Collision shapes"),
										N_("Show physics collision shapes in scene mode")));
	core::Var::registerVar(core::VarDef(cfg::VoxEditShowIK, 1, 0, 2, N_("IK guides"), N_("Show IK chains and targets")));
	const core::VarDef voxEditShowBones(cfg::VoxEditShowBones, false, N_("Bones"), N_("Show the bones in scene mode"));
	core::Var::registerVar(voxEditShowBones);
	const core::VarDef voxEditRendershadow(cfg::VoxEditRendershadow, false, N_("Render shadows"), N_("Render with shadows - make sure to set the scene lighting up properly"));
	core::Var::registerVar(voxEditRendershadow);
	const core::VarDef voxEditShadingMode(cfg::VoxEditShadingMode, 1, 0, (int)ShadingMode::Max - 1, N_("Shading mode"),
										  N_("Shading mode: 0=Unlit, 1=Lit, 2=Shadows, 3=Shadows + Lights"));
	core::Var::registerVar(voxEditShadingMode);
	const core::VarDef voxEditAnimationSpeed(cfg::VoxEditAnimationSpeed, 100, N_("Model animation speed"), N_("Millisecond delay between frames hide/unhide when using the scene graph panel play button to animate the models in the scene"));
	core::Var::registerVar(voxEditAnimationSpeed);
	const core::VarDef voxEditAutoNormalMode(cfg::VoxEditAutoNormalMode, 0, 0, 2, N_("Auto normal mode"), "Flat, Smooth, Smoother", core::CV_NOPERSIST);
	core::Var::registerVar(voxEditAutoNormalMode);
	const core::VarDef voxEditGridsize(cfg::VoxEditGridsize, "1", N_("Grid size"), N_("The size of the voxel grid per axis (e.g. 1 or 1 2 3)"));
	core::Var::registerVar(voxEditGridsize);
	const core::VarDef voxEditPlaneSize(cfg::VoxEditPlaneSize, 100, 1, 1000, N_("Plane size"), N_("The size of the plane"));
	core::Var::registerVar(voxEditPlaneSize);
	const core::VarDef voxEditShowPlane(cfg::VoxEditShowPlane, true, N_("Plane"), N_("Show the plane"));
	core::Var::registerVar(voxEditShowPlane);
	const core::VarDef voxEditGrayInactive(cfg::VoxEditGrayInactive, false, N_("Grayscale"), N_("Render the inactive nodes in gray scale mode"));
	core::Var::registerVar(voxEditGrayInactive);
	const core::VarDef voxEditHideInactive(cfg::VoxEditHideInactive, false, N_("Only active"), N_("Hide the inactive nodes"));
	core::Var::registerVar(voxEditHideInactive);
	const core::VarDef voxEditSceneMode(cfg::VoxEditSceneMode, false, N_("Scene mode"), N_("Start in scene mode"));
	core::Var::registerVar(voxEditSceneMode);
	const core::VarDef voxEditAddNode(cfg::VoxEditAddNode, false, N_("Add node by face"),
									  N_("Place new nodes adjacent to the active node face in scene view"));
	_addNodeMode = core::Var::registerVar(voxEditAddNode);
	const core::VarDef voxEditAddNodeIgnoreOverlap(cfg::VoxEditAddNodeIgnoreOverlap, false, N_("Allow overlap"),
												   N_("Allow placing adjacent nodes even if the region overlaps other nodes"));
	_addNodeIgnoreOverlap = core::Var::registerVar(voxEditAddNodeIgnoreOverlap);
	const core::VarDef voxEditAddNodeCloneVoxels(cfg::VoxEditAddNodeCloneVoxels, false, N_("Clone voxels"),
												 N_("Copy voxels when adding a node by face"));
	_addNodeCloneVoxels = core::Var::registerVar(voxEditAddNodeCloneVoxels);
	const core::VarDef voxEditViewdistance(cfg::VoxEditViewdistance, 5000, 10, 5000, N_("View distance"), N_("Far plane for the camera"));
	core::Var::registerVar(voxEditViewdistance);
	const core::VarDef voxEditShowaxis(cfg::VoxEditShowaxis, true, N_("Show gizmo"), N_("Show the axis"));
	core::Var::registerVar(voxEditShowaxis);
	const core::VarDef voxEditCursorDetails(cfg::VoxEditCursorDetails, 1, 0, 3, N_("Cursor details"), N_("Print cursor details in edit mode - measure distance to reference position in mode 3"));
	core::Var::registerVar(voxEditCursorDetails);
	const core::VarDef voxEditShapeFaceCursor(cfg::VoxEditShapeFaceCursor, true, N_("Face cursor for single voxel"),
											  N_("Use the red face cursor instead of a full cube preview when the shape brush radius is 0"));
	core::Var::registerVar(voxEditShapeFaceCursor);
	const core::VarDef voxEditAutoKeyFrame(cfg::VoxEditAutoKeyFrame, true, N_("Auto Keyframe"), N_("Automatically create keyframes when changing transforms"));
	core::Var::registerVar(voxEditAutoKeyFrame);
	const core::VarDef voxEditGizmoOperations(cfg::VoxEditGizmoOperations, 3, N_("Gizmo operations"), N_("Bitmask of gizmo operations in scene mode"));
	core::Var::registerVar(voxEditGizmoOperations);
	const core::VarDef voxEditGizmoPivot(cfg::VoxEditGizmoPivot, false, N_("Pivot"), N_("Activate the pivot mode for the gizmo in scene mode"), core::CV_NOPERSIST);
	core::Var::registerVar(voxEditGizmoPivot);
	const core::VarDef voxEditGizmoAllowAxisFlip(cfg::VoxEditGizmoAllowAxisFlip, true, N_("Flip axis"), N_("Flip axis or stay along the positive world/local axis"));
	core::Var::registerVar(voxEditGizmoAllowAxisFlip);
	const core::VarDef voxEditGizmoSnap(cfg::VoxEditGizmoSnap, true, N_("Snap to grid"), N_("Use the grid size for snap"));
	core::Var::registerVar(voxEditGizmoSnap);
	const core::VarDef voxEditModelGizmo(cfg::VoxEditModelGizmo, false, N_("Model gizmo"), N_("Show the gizmo to also translate the region"));
	core::Var::registerVar(voxEditModelGizmo);
	const core::VarDef voxEditBrushGizmo(cfg::VoxEditBrushGizmo, true, N_("Brush gizmo"), N_("Show the gizmo for brushes that support it"));
	core::Var::registerVar(voxEditBrushGizmo);
	const core::VarDef voxEditViewportHud(cfg::VoxEditViewportHud, true, N_("Viewport HUD"),
										  N_("Show status and hints in the viewport"));
	core::Var::registerVar(voxEditViewportHud);
	const core::VarDef voxEditLastPalette(cfg::VoxEditLastPalette, palette::Palette::builtIn[0], N_("Last palette"), N_("The last used palette"));
	core::Var::registerVar(voxEditLastPalette);
	const core::VarDef voxEditViewports(cfg::VoxEditViewports, 2, 1, cfg::MaxViewports, N_("Viewports"), N_("The amount of viewports (not in simple ui mode)"));
	core::Var::registerVar(voxEditViewports);
	const core::VarDef voxEditMaxSuggestedVolumeSize(cfg::VoxEditMaxSuggestedVolumeSize, 128, 32, 4096, N_("Max volume size"), N_("The maximum size of a volume before a few features are disabled (e.g. undo, autosave, isometric preview, 2D editing)"));
	core::Var::registerVar(voxEditMaxSuggestedVolumeSize);
	const core::VarDef voxEditViewMode(cfg::VoxEditViewMode, "default", N_("View mode"), N_("Configure the editor view mode"));
	core::Var::registerVar(voxEditViewMode);
	const core::VarDef voxEditShowPalette(cfg::VoxEditShowPalette, true, N_("Palette"), N_("Show the palette panel"));
	core::Var::registerVar(voxEditShowPalette);
	const core::VarDef voxEditShowNormalPalette(cfg::VoxEditShowNormalPalette, false, N_("Normal palette"), N_("Show the normal palette panel"));
	core::Var::registerVar(voxEditShowNormalPalette);
	const core::VarDef voxEditShowMemento(cfg::VoxEditShowMemento, true, N_("Memento"), N_("Show the memento panel"));
	core::Var::registerVar(voxEditShowMemento);
	const core::VarDef voxEditShowSlices(cfg::VoxEditShowSlices, false, N_("2D Views"), N_("Show editable back, right and top slices of the selected model"));
	core::Var::registerVar(voxEditShowSlices);
	const core::VarDef voxEditShowCamera(cfg::VoxEditShowCamera, true, N_("Camera"), N_("Show the camera panel"));
	core::Var::registerVar(voxEditShowCamera);
	const core::VarDef voxEditShowLSystem(cfg::VoxEditShowLSystem, true, N_("L-System"), N_("Show the L-System panel"));
	core::Var::registerVar(voxEditShowLSystem);
	const core::VarDef voxEditShowScript(cfg::VoxEditShowScript, true, N_("Script"), N_("Show the script panel"));
	core::Var::registerVar(voxEditShowScript);
	const core::VarDef voxEditShowNetwork(cfg::VoxEditShowNetwork, true, N_("Network"), N_("Show the network panel"));
	core::Var::registerVar(voxEditShowNetwork);
	const core::VarDef voxEditShowGameMode(cfg::VoxEditShowGameMode, true, N_("Game mode"), N_("Show the game mode panel"));
	core::Var::registerVar(voxEditShowGameMode);
	const core::VarDef voxEditShowAssets(cfg::VoxEditShowAssets, true, N_("Asset browser"),
										 N_("Show the asset browser"));
	core::Var::registerVar(voxEditShowAssets);
	const core::VarDef voxEditShowParticleEditor(cfg::VoxEditShowParticleEditor, false, N_("Particle Editor"), N_("Show the particle editor panel"));
	core::Var::registerVar(voxEditShowParticleEditor);
	const core::VarDef voxEditShowRender(cfg::VoxEditShowRender, true, N_("Render"), N_("Show the render panel"));
	core::Var::registerVar(voxEditShowRender);
	const core::VarDef voxEditShowBuild(cfg::VoxEditShowBuild, false, N_("Build"), N_("Show the brick-by-brick build panel"));
	core::Var::registerVar(voxEditShowBuild);
	const core::VarDef voxEditShowAnimationSettings(cfg::VoxEditShowAnimationSettings, true, N_("Animation"), N_("Show the animation settings panel"));
	core::Var::registerVar(voxEditShowAnimationSettings);
	const core::VarDef voxEditShowAnimationTimeline(cfg::VoxEditShowAnimationTimeline, true, N_("Animation timeline"), N_("Show the animation timeline panel"));
	core::Var::registerVar(voxEditShowAnimationTimeline);
	const core::VarDef voxEditShowScene(cfg::VoxEditShowScene, true, N_("Scene"), N_("Show the scene panel"));
	core::Var::registerVar(voxEditShowScene);
	const core::VarDef voxEditShowTools(cfg::VoxEditShowTools, true, N_("Tools"), N_("Show the tools panel"));
	core::Var::registerVar(voxEditShowTools);
	const core::VarDef voxEditShowSceneSettings(cfg::VoxEditShowSceneSettings, true, N_("Scene settings"), N_("Show the scene settings panel"));
	core::Var::registerVar(voxEditShowSceneSettings);
	const core::VarDef voxEditShowHelp(cfg::VoxEditShowHelp, true, N_("Help"), N_("Show the help panel"));
	core::Var::registerVar(voxEditShowHelp);
	const core::VarDef voxEditShowNodeProperties(cfg::VoxEditShowNodeProperties, false, N_("Node properties"), N_("Show the node properties panel"));
	core::Var::registerVar(voxEditShowNodeProperties);
	const core::VarDef voxEditShowNodeInspector(cfg::VoxEditShowNodeInspector, true, N_("Volume inspector"), N_("Show the volume/node inspector panel"));
	core::Var::registerVar(voxEditShowNodeInspector);
	const core::VarDef voxEditShowBrushes(cfg::VoxEditShowBrushes, true, N_("Brushes"), N_("Show the brushes and brush settings panels"));
	core::Var::registerVar(voxEditShowBrushes);
	const core::VarDef voxEditShowPixelArt(cfg::VoxEditShowPixelArt, false, N_("Pixel art"), N_("Show the pixel art preview panel"));
	core::Var::registerVar(voxEditShowPixelArt);
	const core::VarDef voxEditTipOftheDay(cfg::VoxEditTipOftheDay, true, N_("Tip of the day"), N_("Show the tip of the day on startup"));
	core::Var::registerVar(voxEditTipOftheDay);
	const core::VarDef voxEditPopupTipOfTheDay(cfg::VoxEditPopupTipOfTheDay, false, N_("Tip of the day popup"), N_("Trigger opening of opup"), core::CV_NOPERSIST);
	core::Var::registerVar(voxEditPopupTipOfTheDay);
	const core::VarDef voxEditPopupWelcome(cfg::VoxEditPopupWelcome, false, N_("Welcome popup"), N_("Trigger opening of popup"), core::CV_NOPERSIST);
	core::Var::registerVar(voxEditPopupWelcome);
	const core::VarDef voxEditPopupMinecraftMapping(cfg::VoxEditPopupMinecraftMapping, false, N_("Minecraft mapping popup"), N_("Trigger opening of popup"), core::CV_NOPERSIST);
	core::Var::registerVar(voxEditPopupMinecraftMapping);
	const core::VarDef voxEditPopupAbout(cfg::VoxEditPopupAbout, false, N_("About popup"), N_("Trigger opening of popup"), core::CV_NOPERSIST);
	core::Var::registerVar(voxEditPopupAbout);
	const core::VarDef voxEditPopupRenameNode(cfg::VoxEditPopupRenameNode, false, N_("Rename node popup"), N_("Trigger opening of popup"), core::CV_NOPERSIST);
	core::Var::registerVar(voxEditPopupRenameNode);
	const core::VarDef voxEditPopupCreateAnimation(cfg::VoxEditPopupCreateAnimation, false, N_("Create animation popup"), N_("Trigger opening of popup"), core::CV_NOPERSIST);
	core::Var::registerVar(voxEditPopupCreateAnimation);

	const core::VarDef voxEditAnimationPlaying(cfg::VoxEditAnimationPlaying, false, N_("Animation playing"), N_("Update the children of a node when the transform of the node changes"), core::CV_NOPERSIST);
	core::Var::registerVar(voxEditAnimationPlaying);
	const core::VarDef voxEditAutoSaveSeconds(cfg::VoxEditAutoSaveSeconds, 180, N_("Autosave delay in seconds"), N_("Delay in second between autosaves - 0 disables autosaves"));
	_autoSaveSecondsDelay = core::Var::registerVar(voxEditAutoSaveSeconds);
	const core::VarDef voxEditTransformUpdateChildren(cfg::VoxEditTransformUpdateChildren, true, N_("Update children"), N_("Update the children of a node when the transform of the node changes"));
	_transformUpdateChildren = core::Var::registerVar(voxEditTransformUpdateChildren);
	_maxSuggestedVolumeSize = core::getVar(cfg::VoxEditMaxSuggestedVolumeSize);
	_lastDirectory = core::getVar(cfg::UILastDirectory);

	voxelformat::FormatConfig::init();
	voxelpathtracer::PathTracerConfig::init();

	_modifier->construct();
	_mementoHandler->construct();
	_sceneRenderer->construct();
	_camMovement->construct();
	_server.construct();
	_client.construct();
	_soundManager->construct();

	command::Command::registerCommand("resizetoselection")
		.addArg({"nodeid", command::ArgType::String, true, "", "Node ID or UUID to resize"})
		.setHandler([&](const command::CommandArgs &args) {
			const core::UUID nodeUUID = toNodeUUID(args, activeNodeUUID());
			scenegraph::SceneGraphNode *node = sceneGraphModelNodeByUUID(nodeUUID);
			if (node == nullptr) {
				return;
			}
			const voxel::Region &region = selectionCalculateRegion(*node);
			nodeResizeAsync(nodeUUID, region);
		}).setHelp(_("Resize the volume to the current selection"));

	command::Command::registerCommand("xs")
		.addArg({"script", command::ArgType::String, false, "", "Lua generator script filename"})
		.addArg({"args", command::ArgType::String, true, "", "Script arguments"})
		.setHandler([&] (const command::CommandArgs& args) {
			const core::String &script = args.str("script");
			const core::String luaCode = _luaApi->load(script);
			if (luaCode.empty()) {
				Log::error("Failed to load %s", script.c_str());
				return;
			}

			core::DynamicArray<core::String> luaArgs;
			const core::String &scriptArgs = args.str("args");
			if (!scriptArgs.empty()) {
				luaArgs.push_back(scriptArgs);
			}

			if (!runScript(luaCode, luaArgs)) {
				Log::error("Failed to execute %s", script.c_str());
			} else {
				Log::info("Executed script %s", script.c_str());
			}
		}).setHelp(_("Executes a lua script"))
			.setArgumentCompleter(voxelgenerator::scriptCompleter(_filesystem));

	command::Command::registerCommand("scenesetscript")
		.addArg({"file", command::ArgType::String, false, "", "Path to a Lua source file on the VoxEdit host"})
		.setHandler([&](const command::CommandArgs &args) {
			const core::String &path = args.str("file");
			const io::FilePtr file = _filesystem->open(path, io::FileMode::SysRead);
			const long length = file->length();
			if (length <= 0 || (size_t)length > scenegraph::SceneGraphNodeData::MaxBlobBytes) {
				Log::error("Scene script file must be readable, non-empty and at most %zu bytes: %s",
						   scenegraph::SceneGraphNodeData::MaxBlobBytes, path.c_str());
				return;
			}
			core::Buffer<char> bytes(length + 1);
			if (file->read(bytes.data(), (int)bytes.size()) != length) {
				Log::error("Failed to read scene script file: %s", path.c_str());
				return;
			}
			const core::String source(bytes.data(), (size_t)length);
			if (source.size() != (size_t)length) {
				Log::error("Scene script file contains a NUL byte: %s", path.c_str());
				return;
			}
			if (!setSceneScript(source)) {
				Log::error("Failed to set the scene script from %s", path.c_str());
				return;
			}
			Log::info("Imported scene script from %s", path.c_str());
		}).setHelp(_("Import Lua source into the active scene"));

	for (int i = 0; i < lengthof(DIRECTIONS); ++i) {
		command::Command::registerActionButton(
				core::String::format("movecursor%s", DIRECTIONS[i].postfix),
				_move[i], _("Move the cursor by keys, not by viewport mouse trace"));
	}
	command::Command::registerActionButton("addnode_mode", _toggleNodeAdd,
										   _("Hold to toggle add-node-by-face mode in scene view"));
	command::Command::registerActionButton("createreference", _createReference,
										   _("Hold shift over the scene gizmo and click to create a reference node"));
	command::Command::registerCommand("palette_changeintensity")
		.addArg({"value", command::ArgType::Float, false, "", "Intensity scale value"})
		.addArg({"nodeid", command::ArgType::String, true, "", "Node ID or UUID to apply the intensity change to"})
		.setHandler([&] (const command::CommandArgs& args) {
			const float scale = args.floatVal("value");
			const int nodeId = toNodeId(args, activeNode());
			scenegraph::SceneGraphNode &node = _sceneGraph.node(nodeId);
			palette::Palette &pal = node.palette();
			pal.changeIntensity(scale);
			_mementoHandler->markPaletteChange(_sceneGraph, node);
		}).setHelp(_("Change intensity by scaling the rgb values of the palette"));

	command::Command::registerCommand("palette_warmer")
		.addArg({"value", command::ArgType::Int, true, "10", "Warmth adjustment value"})
		.addArg({"nodeid", command::ArgType::String, true, "", "Node ID or UUID to apply the warmth to"})
		.setHandler([&] (const command::CommandArgs& args) {
			const int nodeId = toNodeId(args, activeNode());
			scenegraph::SceneGraphNode &node = _sceneGraph.node(nodeId);
			palette::Palette &pal = node.palette();
			const uint8_t val = (uint8_t)args.intVal("value", 10);
			pal.changeWarmer(val);
			_mementoHandler->markPaletteChange(_sceneGraph, node);
		}).setHelp(_("Make the palette colors warmer"));

	command::Command::registerCommand("palette_colder")
		.addArg({"value", command::ArgType::Int, true, "10", "Coldness adjustment value"})
		.addArg({"nodeid", command::ArgType::String, true, "", "Node ID or UUID to apply the coldness to"})
		.setHandler([&] (const command::CommandArgs& args) {
			const int nodeId = toNodeId(args, activeNode());
			scenegraph::SceneGraphNode &node = _sceneGraph.node(nodeId);
			palette::Palette &pal = node.palette();
			const uint8_t val = (uint8_t)args.intVal("value", 10);
			pal.changeColder(val);
			_mementoHandler->markPaletteChange(_sceneGraph, node);
		}).setHelp(_("Make the palette colors colder"));

	command::Command::registerCommand("palette_brighter")
		.addArg({"value", command::ArgType::Float, true, "0.2", "Brightness adjustment value"})
		.addArg({"nodeid", command::ArgType::String, true, "", "Node ID or UUID to apply the brightness to"})
		.setHandler([&] (const command::CommandArgs& args) {
			const int nodeId = toNodeId(args, activeNode());
			scenegraph::SceneGraphNode &node = _sceneGraph.node(nodeId);
			palette::Palette &pal = node.palette();
			const float val = args.floatVal("value", 0.2f);
			pal.changeBrighter(val);
			_mementoHandler->markPaletteChange(_sceneGraph, node);
		}).setHelp(_("Make the palette colors brighter"));

	command::Command::registerCommand("palette_darker")
		.addArg({"value", command::ArgType::Float, true, "0.2", "Darkness adjustment value"})
		.addArg({"nodeid", command::ArgType::String, true, "", "Node ID or UUID to apply the darkness to"})
		.setHandler([&] (const command::CommandArgs& args) {
			const int nodeId = toNodeId(args, activeNode());
			scenegraph::SceneGraphNode &node = _sceneGraph.node(nodeId);
			palette::Palette &pal = node.palette();
			const float val = args.floatVal("value", 0.2f);
			pal.changeDarker(val);
			_mementoHandler->markPaletteChange(_sceneGraph, node);
		}).setHelp(_("Make the palette colors darker"));

	command::Command::registerCommand("palette_addcolor")
		.addArg({"color", command::ArgType::String, false, "", "Color value (e.g. #FF0000, #FF0000AA, argb:AARRGGBB, \"255 0 0\", \"255,0,0,128\", \"rgba(255,0,0,128)\")"})
		.setHandler([&] (const command::CommandArgs& args) {
			const core::String colorStr = args.str("color");
			if (colorStr.empty()) {
				Log::warn("palette_addcolor: no color value given");
				return;
			}
			color::RGBA rgba;
			if (!color::parseColor(colorStr, rgba)) {
				Log::warn("palette_addcolor: could not parse color '%s'", colorStr.c_str());
				return;
			}
			const int nodeId = activeNode();
			scenegraph::SceneGraphNode *node = sceneGraphModelNode(nodeId);
			if (node == nullptr) {
				Log::warn("palette_addcolor: no active model node");
				return;
			}
			palette::Palette &pal = node->palette();
			uint8_t index = 0;
			if (!pal.tryAdd(rgba, false, &index)) {
				if (pal.hasColor(rgba)) {
					Log::info("palette_addcolor: color already exists at index %u", index);
				} else {
					Log::warn("palette_addcolor: palette is full");
				}
				return;
			}
			pal.markSave();
			pal.markDirty();
			_mementoHandler->markPaletteChange(_sceneGraph, *node);
			Log::info("Added color (%u, %u, %u, %u) at palette index %u", rgba.r, rgba.g, rgba.b, rgba.a, index);
		}).setHelp(_("Add a color to the active node's palette. Supports: #RRGGBB, #RRGGBBAA, argb:AARRGGBB, \"R G B [A]\", \"R,G,B[,A]\", \"rgb(R,G,B)\", \"rgba(R,G,B,A)\""));

	command::Command::registerCommand("palette_removeunused")
		.addArg({"updatevoxels", command::ArgType::Bool, true, "false", "Update voxel colors"})
		.addArg({"nodeid", command::ArgType::String, true, "", "Node ID or UUID to remove unused colors from"})
		.setHandler([&] (const command::CommandArgs& args) {
			const bool updateVoxels = args.boolVal("updatevoxels", false);
			const int nodeId = toNodeId(args, activeNode());
			nodeRemoveUnusedColors(nodeId, updateVoxels);
		}).setHelp(_("Remove unused colors from palette"));

	command::Command::registerCommand("palette_whitebalancing")
		.addArg({"nodeid", command::ArgType::String, true, "", "Node ID or UUID to apply the white balance to"})
		.setHandler([&] (const command::CommandArgs& args) {
			const int nodeId = toNodeId(args, activeNode());
			scenegraph::SceneGraphNode &node = _sceneGraph.node(nodeId);
			palette::Palette currentPal = node.palette();
			currentPal.whiteBalance();
			node.setPalette(currentPal);
			_mementoHandler->markPaletteChange(_sceneGraph, node);
		}).setHelp(_("Apply white balance to the current palette"));

	command::Command::registerCommand("palette_contraststretching")
		.addArg({"nodeid", command::ArgType::String, true, "", "Node ID or UUID to apply the contrast stretching to"})
		.setHandler([&] (const command::CommandArgs& args) {
			const int nodeId = toNodeId(args, activeNode());
			scenegraph::SceneGraphNode &node = _sceneGraph.node(nodeId);
			palette::Palette currentPal = node.palette();
			currentPal.constrastStretching();
			node.setPalette(currentPal);
			_mementoHandler->markPaletteChange(_sceneGraph, node);
		}).setHelp(_("Apply color stretching to the current palette"));

	command::Command::registerCommand("palette_applyall")
		.addArg({"nodeid", command::ArgType::String, true, "", "Node ID or UUID to apply the palette from"})
		.setHandler([&] (const command::CommandArgs& args) {
			const int nodeId = toNodeId(args, activeNode());
			const scenegraph::SceneGraphNode &currentNode = _sceneGraph.node(nodeId);
			const palette::Palette &currentPal = currentNode.palette();
			memento::ScopedMementoGroup mementoGroup(*_mementoHandler, "palette_applyall");
			for (const auto &entry : _sceneGraph.nodes()) {
				scenegraph::SceneGraphNode &node = entry->value;
				if (!node.isAnyModelNode()) {
					continue;
				}
				node.setPalette(currentPal);
				_mementoHandler->markPaletteChange(_sceneGraph, node);
			}
		}).setHelp(_("Apply the current palette to all model nodes"));

	command::Command::registerCommand("palette_sort")
		.addArg({"type", command::ArgType::String, false, "", "Sort type: hue|saturation|brightness|cielab|original"})
		.addArg({"nodeid", command::ArgType::String, true, "", "Node ID or UUID to apply the sort to"})
		.setHandler([&] (const command::CommandArgs& args) {
			const core::String &type = args.str("type");
			const int nodeId = toNodeId(args, activeNode());
			scenegraph::SceneGraphNode &node = _sceneGraph.node(nodeId);
			palette::Palette &pal = node.palette();
			palette::PaletteView &palView = pal.view();
			if (type == "hue") {
				palView.sortHue();
			} else if (type == "brightness") {
				palView.sortBrightness();
			} else if (type == "cielab") {
				palView.sortCIELab();
			} else if (type == "saturation") {
				palView.sortSaturation();
			} else if (type == "original") {
				palView.sortOriginal();
			}
			_mementoHandler->markPaletteChange(_sceneGraph, node);
		}).setHelp(_("Change intensity by scaling the rgb values of the palette")).
			setArgumentCompleter(command::valueCompleter({"hue", "saturation", "brightness", "cielab", "original"}));

	command::Command::registerCommand("normpalette_removenormals")
		.addArg({"nodeid", command::ArgType::String, true, "", "Node ID or UUID to remove the normals from"})
		.setHandler([&] (const command::CommandArgs& args) {
			const int nodeId = toNodeId(args, InvalidNodeId);
			if (nodeId == InvalidNodeId) {
				nodeGroupRemoveNormals();
				return;
			}
			nodeRemoveNormals(nodeId);
		}).setHelp(_("Remove normal information from the palette"));

	command::Command::registerActionButton("zoom_in", _zoomIn, "Zoom in");
	command::Command::registerActionButton("zoom_out", _zoomOut, "Zoom out");
	command::Command::registerActionButton("camera_rotate", _rotate, "Rotate the camera");
	command::Command::registerActionButton("camera_pan", _pan, "Pan the camera");
	command::Command::registerCommand("mouse_scene")
		.setHandler([&] (const command::CommandArgs&) {
			if (blocksSceneMouseInteraction()) {
				return;
			}
			if (isAddNodeModeActive() && _addNodePreview->previewValid &&
				_addNodePreview->hoverFace != voxel::FaceNames::Max) {
				addModelAdjacent(_addNodePreview->sourceNodeId, _addNodePreview->hoverFace);
				return;
			}
			if (_camera == nullptr) {
				return;
			}
			const bool addNode = isAddNodeModeActive();
			const int nodeId = traceScene(_camera->mouseRay(_mouseCursor), _camera->farPlane(), !addNode, addNode);
			if (nodeId != InvalidNodeId) {
				Log::debug("switch active node to hovered from scene graph mode: %i", nodeId);
				nodeActivate(nodeId);
			}
		}).setHelp(_("Scene view interaction: add node by face or activate hovered node"));

	command::Command::registerCommand("mouse_node_lock")
		.setHandler([&] (const command::CommandArgs&) {
			if (_camera == nullptr) {
				return;
			}
			const math::Ray &ray = _camera->mouseRay(_mouseCursor);
			const float rayLength = _camera->farPlane();

			struct OBBHit {
				int nodeId;
				float distance;
			};
			core::DynamicArray<OBBHit> hits;
			hits.reserve(_sceneGraph.size());

			for (auto entry : _sceneGraph.nodes()) {
				const scenegraph::SceneGraphNode &node = entry->second;
				if (!node.isAnyModelNode() || !node.visible()) {
					continue;
				}
				float distance = 0.0f;
				const voxel::Region &region = _sceneGraph.resolveRegion(node);
				const math::Vec3f pivot = node.pivot();
				const scenegraph::FrameTransform &transform = _sceneGraph.transformForFrame(node, _currentFrameIdx);
				const math::OBBF &obb = scenegraph::toOBB(true, region, pivot, transform);
				if (obb.intersect(ray.origin, ray.direction, distance)) {
					hits.push_back({node.id(), distance});
				}
			}

			hits.sort([] (const OBBHit &a, const OBBHit &b) {
				return a.distance > b.distance;
			});

			for (const OBBHit &hit : hits) {
				const scenegraph::SceneGraphNode &node = _sceneGraph.node(hit.nodeId);
				const voxel::RawVolume *v = _sceneRenderer->volumeForNode(node);
				if (v == nullptr) {
					continue;
				}
				const math::Mat4f model = _sceneGraph.worldMatrix(node, _currentFrameIdx, true);
				const math::Mat4f invModel = math::inverse(model);
				const math::Vec3f localOrigin = math::Vec3f(invModel * math::Vec4f(ray.origin, 1.0f));
				const math::Vec3f localDir = math::normalize(math::Vec3f(invModel * math::Vec4f(ray.direction, 0.0f)));
				static constexpr voxel::Voxel air;
				bool didHit = false;
				voxelutil::raycastWithEndpoints(v, localOrigin - voxelutil::RaycastOffset, localOrigin + localDir * rayLength - voxelutil::RaycastOffset, [&] (voxel::RawVolume::Sampler &sampler) {
					if (!sampler.voxel().isSameType(air)) {
						didHit = true;
						return false;
					}
					return true;
				});
				if (didHit) {
					scenegraph::SceneGraphNode &hitNode = _sceneGraph.node(hit.nodeId);
					nodeSetLocked(hit.nodeId, !hitNode.locked());
					return;
				}
			}
		}).setHelp(_("Toggle lock on the hovered node"));

	command::Command::registerCommand("select")
		.addArg({"type", command::ArgType::String, false, "", "Selection type: all|none|invert"})
		.addArg({"nodeid", command::ArgType::String, true, "", "Node ID or UUID to apply the selection to"})
		.setHandler([&] (const command::CommandArgs& args) {
			const int nodeId = toNodeId(args, activeNode());
			const core::String &type = args.str("type");
			if (type == "none") {
				selectionUnselect(_sceneGraph.uuid(nodeId));
			} else if (type == "all") {
				selectionSelectAll(_sceneGraph.uuid(nodeId));
			} else if (type == "invert") {
				selectionInvert(_sceneGraph.uuid(nodeId));
			}
		}).setHelp(_("Select all, nothing or invert")).setArgumentCompleter(command::valueCompleter({"all", "none", "invert"}));

	// Built-in aliases (user .aliases can override these after construct)
	command::Alias::set("presentation", "hideall; animate 2000 true true",
						_("Cycle through all scene objects"));
	// Unselect before pastenewnode - that command activates the new node
	command::Alias::set("selectiontonewnode", "copy; select none; pastenewnode",
						_("Create a new model node from the current selection"));

	command::Command::registerCommand("align")
		.setHandler([this] (const command::CommandArgs& args) {
			_sceneGraph.align();
			_sceneRenderer->clear();
			for (const auto &entry : _sceneGraph.nodes()) {
				const scenegraph::SceneGraphNode &node = entry->second;
				if (!node.isModelNode()) {
					continue;
				}
				modified(node.id(), _sceneGraph.resolveRegion(node));
			}
		}).setHelp(_("Allow to align all nodes on the floor next to each other without overlapping"));

	command::Command::registerCommand("modelssave")
		.addArg({"dir", command::ArgType::String, true, "", "Directory to save models to"})
		.setHandler([&] (const command::CommandArgs& args) {
			core::String dir = args.str("dir");
			if (dir.empty()) {
				dir = core::string::extractDir(getSuggestedFilename());
			}
			if (dir.empty()) {
				dir = _filesystem->homePath().str();
			}
			if (!saveModels(dir)) {
				Log::error("Failed to save models to dir: %s", dir.c_str());
			}
		}).setHelp(_("Save all model nodes into filenames represented by their node names")).setArgumentCompleter(command::dirCompleter(_filesystem, _lastDirectory));

	command::Command::registerCommand("modelsave")
		.addArg({"nodeid", command::ArgType::String, false, "", "Node ID or UUID to save"})
		.addArg({"file", command::ArgType::String, true, "", "File path to save to"})
		.setHandler([&] (const command::CommandArgs& args) {
			const int nodeId = toNodeId(args, activeNode());
			core::String file = args.str("file");
			if (file.empty()) {
				file = core::String::format("node%i.vengi", nodeId);
			}
			if (!nodeSave(nodeId, file)) {
				Log::error("Failed to save node %i to file: %s", nodeId, file.c_str());
			}
		}).setHelp(_("Save a single node to the given path with their node names")).setArgumentCompleter(nodeCompleter(_sceneGraph));

	command::Command::registerCommand("newscene")
		.addArg({"name", command::ArgType::String, true, "", "Scene name"})
		.addArg({"width", command::ArgType::Int, true, "64", "Width"})
		.addArg({"height", command::ArgType::Int, true, "64", "Height"})
		.addArg({"depth", command::ArgType::Int, true, "64", "Depth"})
		.setHandler([&] (const command::CommandArgs& args) {
			const core::String &name = args.str("name");
			const int iw = args.intVal("width", 64) - 1;
			const int ih = args.intVal("height", 64) - 1;
			const int id = args.intVal("depth", 64) - 1;
			const voxel::Region region(math::Vec3i(0), math::Vec3i(iw, ih, id));
			if (!region.isValid()) {
				Log::warn("Invalid size provided (%i:%i:%i)", iw, ih, id);
				return;
			}
			if (!newScene(true, name, region)) {
				Log::warn("Could not create new scene");
			}
		}).setHelp(_("Create a new scene (with a given name and width, height, depth)"));

	command::Command::registerCommand("crop")
		.addArg({"nodeid", command::ArgType::String, true, "", "Node ID or UUID to crop"})
		.setHandler([&] (const command::CommandArgs& args) {
			const int nodeId = toNodeId(args, activeNode());
			startSceneJob(SceneJobType::CropVolume, nodeId);
		}).setHelp(_("Crop the given node to the voxel boundaries"));

	command::Command::registerCommand("splitobjects")
		.addArg({"nodeid", command::ArgType::String, true, "", "Node ID or UUID to split"})
		.setHandler([&] (const command::CommandArgs& args) {
			const int nodeId = toNodeId(args, activeNode());
			startSceneJob(SceneJobType::SplitObjects, nodeId);
		}).setHelp(_("Split the given node into multiple nodes"));

	command::Command::registerCommand("scaledown")
		.addArg({"nodeid", command::ArgType::String, true, "", "Node ID or UUID to scale"})
		.setHandler([&] (const command::CommandArgs& args) {
			const int nodeId = toNodeId(args, activeNode());
			startSceneJob(SceneJobType::ScaleDownVolume, nodeId);
		}).setHelp(_("Scale the given node down")).setArgumentCompleter(nodeCompleter(_sceneGraph));

	command::Command::registerCommand("scaleup")
		.addArg({"nodeid", command::ArgType::String, true, "", "Node ID or UUID to scale"})
		.setHandler([&] (const command::CommandArgs& args) {
			const int nodeId = toNodeId(args, activeNode());
			startSceneJob(SceneJobType::ScaleUpVolume, nodeId);
		}).setHelp(_("Scale the given node up")).setArgumentCompleter(nodeCompleter(_sceneGraph));

	command::Command::registerCommand("colortomodel")
		.addArg({"index", command::ArgType::String, true, "", "Palette color index, or a comma-separated list of indices"})
		.addArg({"nodeid", command::ArgType::String, true, "", "Node ID or UUID to create"})
		.setHandler([&] (const command::CommandArgs& args) {
			const int nodeId = toNodeId(args, activeNode());
			if (args.has("index")) {
				const core::String &indexArg = args.str("index");
				core::DynamicArray<core::String> tokens;
				core::string::splitString(indexArg, tokens, ",");
				core::Buffer<uint8_t> indices;
				indices.reserve(tokens.size());
				for (const core::String &token : tokens) {
					const core::String trimmed = core::string::trim(token);
					if (trimmed.empty()) {
						continue;
					}
					indices.push_back((uint8_t)trimmed.toInt());
				}
				if (indices.empty()) {
					Log::warn("No valid palette index given for colortomodel");
					return;
				}
				nodeColorToNewNodeAsync(_sceneGraph.uuid(nodeId), indices);
			} else {
				const voxel::Voxel voxel = _modifier->cursorVoxel();
				core::Buffer<uint8_t> indices;
				indices.push_back(voxel.getColor());
				nodeColorToNewNodeAsync(_sceneGraph.uuid(nodeId), indices);
			}
		}).setHelp(_("Move the voxels of the current selected palette index, the given index or a comma-separated list of indices into a new node"));

	command::Command::registerCommand("abortaction")
		.setHandler([&] (const command::CommandArgs& args) {
			if (isAddNodeModeActive()) {
				setAddNodeModeActive(false);
				return;
			}
			_modifier->abort();
		}).setHelp(_("Aborts the current modifier action or add-node mode"));

	command::Command::registerCommand("brushapply")
		.setHandler([&] (const command::CommandArgs& args) {
			_modifier->brushApply();
		}).setHelp(_("Apply pending brush changes without switching brushes"));

	command::Command::registerCommand("fillhollow")
		.setHandler([&] (const command::CommandArgs& args) {
			queueSceneJobForGroup(SceneJobType::FillHollowVolume);
		}).setHelp(_("Fill the inner parts of closed models"));

	command::Command::registerCommand("hollow")
		.setHandler([&] (const command::CommandArgs& args) {
			queueSceneJobForGroup(SceneJobType::HollowVolume);
		}).setHelp(_("Remove non visible voxels"));

	command::Command::registerCommand("fill")
		.setHandler([&] (const command::CommandArgs& args) {
			queueSceneJobForGroup(SceneJobType::FillVolume);
		}).setHelp(_("Fill voxels in the current selection"));

	command::Command::registerCommand("clear")
		.setHandler([&] (const command::CommandArgs& args) {
			queueSceneJobForGroup(SceneJobType::ClearVolume);
		}).setHelp(_("Remove all voxels in the current selection"));

	command::Command::registerCommand("deleteselected")
		.setHandler([&] (const command::CommandArgs& args) {
			queueSceneJobForGroup(SceneJobType::DeleteSelectedVolume);
		}).setHelp(_("Remove selected voxels"));

	command::Command::registerCommand("colorselected")
		.setHandler([&] (const command::CommandArgs& args) {
			nodeGroupColorSelected(_modifier->cursorVoxel().getColor());
		}).setHelp(_("Recolor selected voxels with the active palette color"));

	command::Command::registerCommand("deselectcolor")
		.setHandler([&] (const command::CommandArgs& args) {
			if (hasPaletteColorMultiSelection()) {
				nodeGroupDeselectColors(_paletteColorSelection);
			} else {
				nodeGroupDeselectColor(_modifier->cursorVoxel().getColor());
			}
		}).setHelp(_("Deselect all voxels matching the active palette color, or any multi-selected palette colors"));

	command::Command::registerCommand("selectonlycolor")
		.setHandler([&] (const command::CommandArgs& args) {
			if (hasPaletteColorMultiSelection()) {
				nodeGroupSelectOnlyColors(_paletteColorSelection);
			} else {
				nodeGroupSelectOnlyColor(_modifier->cursorVoxel().getColor());
			}
		}).setHelp(_("Deselect all voxels not matching the active palette color, or keep voxels matching any multi-selected palette colors"));

	command::Command::registerCommand("selectcolors")
		.setHandler([&] (const command::CommandArgs& args) {
			if (hasPaletteColorMultiSelection()) {
				nodeGroupSelectColors(_paletteColorSelection);
			} else {
				core::Buffer<uint8_t> indices;
				indices.push_back(_modifier->cursorVoxel().getColor());
				nodeGroupSelectColors(indices);
			}
		}).setHelp(_("Select all voxels matching the active palette color, or any multi-selected palette colors"));

	command::Command::registerCommand("deletecolors")
		.setHandler([&] (const command::CommandArgs& args) {
			if (hasPaletteColorMultiSelection()) {
				nodeGroupDeleteColors(_paletteColorSelection);
			} else {
				core::Buffer<uint8_t> indices;
				indices.push_back(_modifier->cursorVoxel().getColor());
				nodeGroupDeleteColors(indices);
			}
		}).setHelp(_("Delete all voxels matching the active palette color, or any multi-selected palette colors"));

	command::Command::registerCommand("selectonlyedges")
		.setHandler([&] (const command::CommandArgs& args) {
			nodeGroupSelectOnlyEdges();
		}).setHelp(_("Filter selection to only keep edge voxels where two or more faces meet"));

	command::Command::registerCommand("selectonlycorners")
		.setHandler([&] (const command::CommandArgs& args) {
			nodeGroupSelectOnlyCorners();
		}).setHelp(_("Filter selection to only keep corner voxels where three faces meet"));

	command::Command::registerCommand("selectonlywalledges")
		.setHandler([&] (const command::CommandArgs& args) {
			nodeGroupSelectOnlyWallEdges();
		}).setHelp(_("Filter selection to only keep wall edge voxels with at most one solid neighbor in a perpendicular ring"));

	command::Command::registerCommand("selectiongrow")
		.setHandler([&] (const command::CommandArgs& args) {
			nodeGroupSelectionGrow();
		}).setHelp(_("Expand the selection by one voxel in all directions"));

	command::Command::registerCommand("setreferenceposition")
		.addArg({"x", command::ArgType::Int, false, "", "X coordinate"})
		.addArg({"y", command::ArgType::Int, false, "", "Y coordinate"})
		.addArg({"z", command::ArgType::Int, false, "", "Z coordinate"})
		.setHandler([&] (const command::CommandArgs& args) {
			const int x = args.intVal("x");
			const int y = args.intVal("y");
			const int z = args.intVal("z");
			setReferencePosition(math::Vec3i(x, y, z));
		}).setHelp(_("Set the reference position to the specified position"));

	command::Command::registerCommand("movecursor")
		.addArg({"x", command::ArgType::Int, false, "", "X offset"})
		.addArg({"y", command::ArgType::Int, false, "", "Y offset"})
		.addArg({"z", command::ArgType::Int, false, "", "Z offset"})
		.setHandler([this] (const command::CommandArgs& args) {
			const int x = args.intVal("x");
			const int y = args.intVal("y");
			const int z = args.intVal("z");
			moveCursor(x, y, z);
		}).setHelp(_("Move the cursor by the specified offsets"));

	command::Command::registerCommand("loadnormalpalette")
		.addArg({"name", command::ArgType::String, false, "", "Normal palette name"})
		.addArg({"nodeid", command::ArgType::String, true, "", "Node ID or UUID to change"})
		.setHandler([this] (const command::CommandArgs& args) {
			const int nodeId = toNodeId(args, activeNode());
			scenegraph::SceneGraphNode *node = sceneGraphNode(nodeId);
			if (node == nullptr || !node->isModelNode()) {
				return;
			}
			const core::String &name = args.str("name");
			palette::NormalPalette normalPalette;
			if (!normalPalette.load(name.c_str())) {
				return;
			}
			memento::ScopedMementoGroup mementoGroup(*_mementoHandler, "normal palette");
			voxel::RawVolumeWrapper wrapper(node->volume());
			if (node->hasNormalPalette()) {
				uint8_t remap[palette::NormalPaletteMaxNormals];
				node->normalPalette().createRemap(normalPalette, remap);
				voxelutil::visitVolumeParallel(wrapper, [&](int x, int y, int z, voxel::Voxel voxel) {
					if (voxel.getNormal() == NO_NORMAL) {
						return;
					}
					const uint8_t index = remap[voxel.getNormal() - NORMAL_PALETTE_OFFSET];
					if (index == palette::NO_NORMAL_REMAP_FOUND) {
						voxel.setNormal(NO_NORMAL);
						voxel.setNormalReset();
					} else {
						voxel.setNormal(index + NORMAL_PALETTE_OFFSET);
					}
					wrapper.setVoxel(x, y, z, voxel);
				});
			}
			if (wrapper.dirtyRegion().isValid()) {
				modified(nodeId, wrapper.dirtyRegion());
			}
			node->setNormalPalette(normalPalette);
			_mementoHandler->markNormalPaletteChange(sceneGraph(), *node);
			markDirty();
		}).setHelp(_("Change the normal palette"));

	command::Command::registerCommand("loadpalette")
		.addArg({"name", command::ArgType::String, false, "", "Palette name (e.g. 'built-in:nippon' or 'lospec:id')"})
		.addArg({"searchbestcolors", command::ArgType::Bool, true, "false", "Search best matching colors"})
		.setHandler([this] (const command::CommandArgs& args) {
			const bool searchBestColors = args.boolVal("searchbestcolors", false);
			loadPalette(args.str("name"), searchBestColors, true);
		}).setHelp(_("Load a palette by name. E.g. 'built-in:nippon' or 'lospec:id'")).setArgumentCompleter(palette::paletteCompleter());

	command::Command::registerCommand("cursor")
		.addArg({"x", command::ArgType::Int, false, "", "X coordinate"})
		.addArg({"y", command::ArgType::Int, false, "", "Y coordinate"})
		.addArg({"z", command::ArgType::Int, false, "", "Z coordinate"})
		.setHandler([this] (const command::CommandArgs& args) {
			const int x = args.intVal("x");
			const int y = args.intVal("y");
			const int z = args.intVal("z");
			setCursorPosition(math::Vec3i(x, y, z), _modifier->cursorFace(), true);
			_traceViaMouse = false;
		}).setHelp(_("Set the cursor to the specified position"));

	command::Command::registerCommand("setreferencepositiontocursor")
		.setHandler([&] (const command::CommandArgs& args) {
			setReferencePosition(cursorPosition());
		}).setHelp(_("Set the reference position to the current cursor position"));

	command::Command::registerCommand("modelsize")
		.addArg({"x", command::ArgType::Int, true, "", "X size"})
		.addArg({"y", command::ArgType::Int, true, "", "Y size"})
		.addArg({"z", command::ArgType::Int, true, "", "Z size"})
		.addArg({"nodeid", command::ArgType::String, true, "", "Node ID or UUID to resize"})
		.setHandler([this] (const command::CommandArgs& args) {
			const int x = args.intVal("x", 1);
			const int y = args.intVal("y", x);
			const int z = args.intVal("z", y);
			const int nodeId = toNodeId(args, activeNode());
			nodeResizeAsync(_sceneGraph.uuid(nodeId), math::Vec3i(x, y, z));
		}).setHelp(_("Resize your current model node by the specified size"));

	command::Command::registerCommand("rescalecontent")
		.addArg({"x", command::ArgType::Int, false, "", "Target X size"})
		.addArg({"y", command::ArgType::Int, true, "", "Target Y size (defaults to X)"})
		.addArg({"z", command::ArgType::Int, true, "", "Target Z size (defaults to Y)"})
		.addArg({"nodeid", command::ArgType::String, true, "", "Node ID or UUID to rescale"})
		.setHandler([this] (const command::CommandArgs& args) {
			const int x = args.intVal("x", 1);
			const int y = args.intVal("y", x);
			const int z = args.intVal("z", y);
			const int nodeId = toNodeId(args, activeNode());
			nodeRescaleContent(nodeId, math::Vec3i(x, y, z));
		}).setHelp(_("Rescale the content of a model node to the specified target size"));

	command::Command::registerCommand("shift")
		.addArg({"x", command::ArgType::Int, false, "", "X shift value"})
		.addArg({"y", command::ArgType::Int, false, "", "Y shift value"})
		.addArg({"z", command::ArgType::Int, false, "", "Z shift value"})
		.setHandler([&] (const command::CommandArgs& args) {
			const int x = args.intVal("x");
			const int y = args.intVal("y");
			const int z = args.intVal("z");
			nodeGroupShift(x, y, z);
		}).setHelp(_("Shift the volume by the given values"));

	command::Command::registerCommand("center_referenceposition")
		.setHandler([&] (const command::CommandArgs& args) {
			const math::Vec3i& refPos = referencePosition();
			nodeForeachGroup([&](const core::UUID &nodeUUID) {
				const voxel::RawVolume *v = volume(nodeUUID);
				if (v == nullptr) {
					return;
				}
				const voxel::Region& region = v->region();
				const math::Vec3i& center = region.getCenter();
				const math::Vec3i& delta = refPos - center;
				nodeShift(nodeUUID, delta);
			});
		}).setHelp(_("Center the current active nodes at the reference position"));

	command::Command::registerCommand("center_origin")
		.setHandler([&](const command::CommandArgs &args) {
			nodeForeachGroup([&](const core::UUID &nodeUUID) {
				const voxel::RawVolume *v = volume(nodeUUID);
				if (v == nullptr) {
					return;
				}
				const voxel::Region& region = v->region();
				const math::Vec3i& delta = -region.getCenter();
				nodeShift(nodeUUID, delta);
			});
			setReferencePosition(math::Vec3i(0));
		}).setHelp(_("Center the current active nodes at the origin"));

	command::Command::registerCommand("move")
		.addArg({"x", command::ArgType::Int, false, "", "X move value"})
		.addArg({"y", command::ArgType::Int, false, "", "Y move value"})
		.addArg({"z", command::ArgType::Int, false, "", "Z move value"})
		.setHandler([&] (const command::CommandArgs& args) {
			const int x = args.intVal("x");
			const int y = args.intVal("y");
			const int z = args.intVal("z");
			nodeGroupMoveVoxels(x, y, z);
		}).setHelp(_("Move the voxels inside the volume by the given values without changing the volume bounds"));

	command::Command::registerCommand("copy")
		.addArg({"nodeid", command::ArgType::String, true, "", "Node ID or UUID to copy from"})
		.setHandler([&] (const command::CommandArgs& args) {
			nodeCopy(toNodeId(args, activeNode()));
		}).setHelp(_("Copy selection"));

	command::Command::registerCommand("paste")
		.setHandler([&] (const command::CommandArgs& args) {
			const int nodeId = activeNode();
			const voxel::Region &region = selectionCalculateRegion(_sceneGraph.uuid(nodeId));
			if (region.isValid()) {
				paste(region.getLowerCorner());
			} else {
				paste(referencePosition());
			}
		}).setHelp(_("Paste clipboard to current selection or reference position"));

	command::Command::registerCommand("pastecursor")
		.setHandler([&] (const command::CommandArgs& args) {
			paste(cursorPosition());
		}).setHelp(_("Paste clipboard to current cursor position"));

	command::Command::registerCommand("pastenewnode")
		.addArg({"nodeid", command::ArgType::String, true, "", "Parent node ID or UUID"})
		.setHandler([&] (const command::CommandArgs& args) {
			nodePasteAsNewNode(toNodeId(args, activeNode()));
		}).setHelp(_("Paste clipboard as a new node"));

	command::Command::registerCommand("cut")
		.addArg({"nodeid", command::ArgType::String, true, "", "Node ID or UUID to cut from"})
		.setHandler([&] (const command::CommandArgs& args) {
			nodeCut(toNodeId(args, activeNode()));
		}).setHelp(_("Cut selection"));

	command::Command::registerCommand("globalcopy")
		.setHandler([&] (const command::CommandArgs&) {
			globalCopy();
		}).setHelp(_("Copy selection to a file-based clipboard shared across editor instances"));

	command::Command::registerCommand("globalcopyvisible")
		.setHandler([&] (const command::CommandArgs&) {
			globalCopyVisible();
		}).setHelp(_("Merge all visible nodes and copy to the file-based clipboard"));

	command::Command::registerCommand("globalpaste")
		.setHandler([&] (const command::CommandArgs&) {
			globalPaste(cursorPosition());
		}).setHelp(_("Paste from the file-based clipboard shared across editor instances to the cursor position"));

	command::Command::registerCommand("globalpastetoref")
		.setHandler([&] (const command::CommandArgs&) {
			globalPaste(referencePosition());
		}).setHelp(_("Paste from the file-based clipboard shared across editor instances to the reference position"));

	command::Command::registerCommand("globalpastenode")
		.setHandler([&] (const command::CommandArgs&) {
			globalPasteNode(cursorPosition());
		}).setHelp(_("Paste from the file-based clipboard as a new node at the cursor position"));

	command::Command::registerCommand("splatmerge")
		.setHandler([&] (const command::CommandArgs&) {
			startSceneJob(SceneJobType::SplatMerge, activeNode());
		}).setHelp(_("Merge active node voxels into all overlapping nodes and remove the source node"));

	command::Command::registerCommand("mergeactivetobackground")
		.setHandler([&] (const command::CommandArgs&) {
			mergeActiveToBackground();
		}).setHelp(_("Stamp active node onto all other nodes, overwriting their content in overlapping regions"));

	command::Command::registerCommand("mergevisibletotemp")
		.setHandler([&] (const command::CommandArgs&) {
			mergeVisibleToTemp();
		}).setHelp(_("Merge all visible nodes into a temporary editable node, hiding the originals"));

	command::Command::registerCommand("undo")
		.setHandler([&] (const command::CommandArgs& args) {
			undo();
		}).setHelp(_("Undo your last step"));

	command::Command::registerCommand("redo")
		.setHandler([&] (const command::CommandArgs& args) {
			redo();
		}).setHelp(_("Redo your last step"));

	// Normalize rotation amount: accepts degree multiples of 90 or raw counts (1-4).
	// Negative values wrap around. Values > 4 (after conversion) return 0 (no-op).
	auto normalizeRotationAmount = [](int n) -> int {
		if (n != 0 && n % 90 == 0) {
			n = n / 90;
		}
		if (n < 0) {
			n = ((n % 4) + 4) % 4;
		}
		if (n > 4) {
			return 0;
		}
		return n;
	};

	command::Command::registerCommand("rotate")
		.addArg({"axis", command::ArgType::String, false, "", "Axis to rotate around: x|y|z"})
		.addArg({"amount", command::ArgType::Int, true, "1", "Number of 90-degree rotations"})
		.setHandler([&, normalizeRotationAmount] (const command::CommandArgs& args) {
			const math::Axis axis = math::toAxis(args.str("axis"));
			const int n = normalizeRotationAmount(args.intVal("amount", 1));
			memento::ScopedMementoGroup group(*_mementoHandler, "rotate");
			for (int i = 0; i < n; ++i) {
				nodeGroupRotate(axis);
			}
		}).setHelp(_("Rotate active nodes around the given axis"));

	command::Command::registerCommand("rotateall")
		.addArg({"axis", command::ArgType::String, false, "", "Axis to rotate around: x|y|z"})
		.addArg({"amount", command::ArgType::Int, true, "1", "Number of 90-degree rotations"})
		.setHandler([&, normalizeRotationAmount] (const command::CommandArgs& args) {
			const math::Axis axis = math::toAxis(args.str("axis"));
			const int n = normalizeRotationAmount(args.intVal("amount", 1));
			memento::ScopedMementoGroup group(*_mementoHandler, "rotateall");
			for (int i = 0; i < n; ++i) {
				nodeRotateAll(axis);
			}
		}).setHelp(_("Rotate all model nodes around the given axis, preserving their relative positions"));

	command::Command::registerCommand("modelmerge")
		.addArg({"nodeid1", command::ArgType::String, true, "", "First node ID or UUID"})
		.addArg({"nodeid2", command::ArgType::String, true, "", "Second node ID or UUID"})
		.setHandler([&] (const command::CommandArgs& args) {
			int nodeId1;
			int nodeId2;
			if (args.has("nodeid1") && !args.has("nodeid2")) {
				nodeId2 = toNodeId(args, InvalidNodeId, "nodeid2");
				nodeId1 = _sceneGraph.prevModelNode(nodeId2);
			} else if (args.has("nodeid1") && args.has("nodeid2")) {
				nodeId1 = toNodeId(args, InvalidNodeId, "nodeid1");
				nodeId2 = toNodeId(args, InvalidNodeId, "nodeid2");
			} else {
				nodeId2 = activeNode();
				nodeId1 = _sceneGraph.prevModelNode(nodeId2);
			}
			mergeNodes(nodeId1, nodeId2);
		}).setHelp(_("Merge two given nodes or active model node with the next one")).setArgumentCompleter(nodeCompleter(_sceneGraph));

	command::Command::registerCommand("modelmergeall")
		.setHandler([&] (const command::CommandArgs& args) {
			mergeNodes(NodeMergeFlags::All);
		}).setHelp(_("Merge all nodes"));

	command::Command::registerCommand("modelmergevisible")
		.setHandler([&] (const command::CommandArgs& args) {
			mergeNodes(NodeMergeFlags::Visible);
		}).setHelp(_("Merge all visible nodes"));

	command::Command::registerCommand("modelmergelocked")
		.setHandler([&] (const command::CommandArgs& args) {
			mergeNodes(NodeMergeFlags::Locked);
		}).setHelp(_("Merge all locked nodes"));

	command::Command::registerCommand("animate")
		.addArg({"nodedelaymillis", command::ArgType::Int, false, "", "Delay between frames in milliseconds (0 to stop)"})
		.addArg({"enable", command::ArgType::Bool, true, "true", "Enable animation"})
		.addArg({"resetcamera", command::ArgType::Bool, true, "false", "Reset camera between frames"})
		.setHandler([&] (const command::CommandArgs& args) {
			const int delayMs = args.intVal("nodedelaymillis");
			const bool enable = args.boolVal("enable", true);
			_animationResetCamera = args.boolVal("resetcamera", false);
			if (!enable) {
				_frameAnimationSpeed = 0.0;
				return;
			}
			_frameAnimationSpeed = (double)delayMs / 1000.0;
		}).setHelp(_("Animate all nodes with the given delay in millis between the frames"));

	command::Command::registerCommand("setcolor")
		.addArg({"index", command::ArgType::Int, false, "", "Palette color index"})
		.setHandler([&] (const command::CommandArgs& args) {
			const uint8_t index = (uint8_t)args.intVal("index");
			const voxel::Voxel voxel = voxel::createVoxel(activePalette(), index);
			_modifier->setCursorVoxel(voxel);
		}).setHelp(_("Use the given index to select the color from the current palette"));

	command::Command::registerCommand("setcolorrgb")
		.addArg({"red", command::ArgType::Int, false, "", "Red component (0-255)"})
		.addArg({"green", command::ArgType::Int, false, "", "Green component (0-255)"})
		.addArg({"blue", command::ArgType::Int, false, "", "Blue component (0-255)"})
		.setHandler([&] (const command::CommandArgs& args) {
			const uint8_t red = (uint8_t)args.intVal("red");
			const uint8_t green = (uint8_t)args.intVal("green");
			const uint8_t blue = (uint8_t)args.intVal("blue");
			const color::RGBA color(red, green, blue);
			const int index = activePalette().getClosestMatch(color);
			const voxel::Voxel voxel = voxel::createVoxel(activePalette(), index);
			_modifier->setCursorVoxel(voxel);
		}).setHelp(_("Set the current selected color by finding the closest rgb match in the palette"));

	command::Command::registerCommand("pickcolor")
		.setHandler([&] (const command::CommandArgs& args) {
			// during mouse movement, the current cursor position might be at an air voxel (this
			// depends on the mode you are editing in), thus we should use the cursor voxel in
			// that case
			if (_traceViaMouse && !voxel::isAir(hitCursorVoxel().getMaterial())) {
				_modifier->setCursorVoxel(hitCursorVoxel());
				return;
			}
			// resolve the voxel via cursor position. This allows to use also get the proper
			// result if we moved the cursor via keys (and thus might have skipped tracing)
			if (const voxel::RawVolume *v = activeVolume()) {
				const voxel::Voxel& voxel = v->voxel(cursorPosition());
				_modifier->setCursorVoxel(voxel);
			}
		}).setHelp(_("Pick the current selected color from current cursor voxel"));

	command::Command::registerCommand("pickmaterial")
		.setHandler([&] (const command::CommandArgs& args) {
			if (_traceViaMouse && !voxel::isAir(hitCursorVoxel().getMaterial())) {
				const voxel::Voxel& voxel = hitCursorVoxel();
				if (voxel.getColor() == _modifier->cursorVoxel().getColor()) {
					return;
				}
				palette::Palette &palette = activePalette();
				const palette::Material &material = palette.material(voxel.getColor());
				palette.setMaterial(_modifier->cursorVoxel().getColor(), material);
				return;
			}
		}).setHelp(_("Pick the current selected material from current cursor voxel"));

	command::Command::registerCommand("flip")
		.addArg({"axis", command::ArgType::String, false, "", "Axis to flip around: x|y|z"})
		.setHandler([&] (const command::CommandArgs& args) {
			const math::Axis axis = math::toAxis(args.str("axis"));
			nodeGroupFlip(axis);
		}).setHelp(_("Flip the selected nodes around the given axis")).setArgumentCompleter(command::valueCompleter({"x", "y", "z"}));

	command::Command::registerCommand("transformreset")
		.addArg({"nodeid", command::ArgType::String, true, "", "Node ID or UUID"})
		.setHandler([&] (const command::CommandArgs& args) {
			const int nodeId = toNodeId(args, activeNode());
			if (nodeId == InvalidNodeId) {
				nodeGroupResetTransform(InvalidKeyFrame);
				return;
			}
			nodeResetTransform(nodeId, InvalidKeyFrame);
		}).setHelp(_("Reset the transform of the current node and keyframe to the default transform"));

	command::Command::registerCommand("transformmirror")
		.addArg({"axis", command::ArgType::String, false, "", "Axis to mirror: x|y|z"})
		.addArg({"nodeid", command::ArgType::String, true, "", "Node ID or UUID"})
		.setHandler([&] (const command::CommandArgs& args) {
			const math::Axis axis = math::toAxis(args.str("axis"));
			const int nodeId = toNodeId(args, activeNode());
			nodeTransformMirror(nodeId, InvalidKeyFrame, axis);
		}).setHelp(_("Mirrors the transform at the given axes for the given node"));

	command::Command::registerCommand("modeladd")
		.addArg({"name", command::ArgType::String, true, "", "Model name"})
		.addArg({"width", command::ArgType::Int, true, "64", "Width of the volume"})
		.addArg({"height", command::ArgType::Int, true, "64", "Height of the volume"})
		.addArg({"depth", command::ArgType::Int, true, "64", "Depth of the volume"})
		.setHandler([&] (const command::CommandArgs& args) {
			const core::String &name = args.str("name");
			const int iw = args.intVal("width", 64);
			const int ih = args.intVal("height", iw);
			const int id = args.intVal("depth", ih);
			addModelChild(name, iw, ih, id);
		}).setHelp(_("Add a new model node to the current active node (with a given name and width, height, depth)"));

	command::Command::registerCommand("lightadd")
		.addArg({"type", command::ArgType::String, true, "point", "Light type: point, spot, or directional"})
		.addArg({"nodeid", command::ArgType::String, true, "", "Parent node ID or UUID"})
		.addArg({"name", command::ArgType::String, true, "", "Light name"})
		.setHandler([this](const command::CommandArgs &args) {
			using scenegraph::LightType;
			using scenegraph::SceneGraphNodeLight;
			const core::String &typeName = args.str("type");
			LightType type = LightType::Max;
			for (int i = 0; i < lengthof(SceneGraphNodeLight::TypeNames); ++i) {
				if (typeName == SceneGraphNodeLight::TypeNames[i]) {
					type = (LightType)i;
					break;
				}
			}
			if (type == LightType::Max) {
				Log::error("Unknown light type '%s'", typeName.c_str());
				return;
			}
			SceneGraphNodeLight light;
			light.setLightType(type);
			light.setName(args.str("name").empty() ? _("Light") : args.str("name").c_str());
			const int parent = toNodeId(args, activeNode());
			const scenegraph::SceneGraphNode *parentNode = sceneGraphNode(parent);
			if (parentNode == nullptr) {
				return;
			}
			const math::Mat4f parentWorld = _sceneGraph.transformForFrame(*parentNode, _currentFrameIdx).worldMatrix();
			const float determinant = math::determinant(math::Mat3f(parentWorld));
			if (!math::isfinite(determinant) || math::abs(determinant) <= 1.0e-12f) {
				Log::warn("Could not place a light under a node with a singular transform");
				return;
			}
			const math::Mat4f toParent = math::inverse(parentWorld);
			const math::Vec3i &reference = referencePosition();
			math::Vec3f target = math::Vec3f(reference) + math::Vec3f(0.5f, 0.0f, 0.5f);
			const scenegraph::SceneGraphNode *referenceNode = sceneGraphNode(activeNode());
			while (referenceNode != nullptr && !referenceNode->isAnyModelNode()) {
				referenceNode = _sceneGraph.parentNode(*referenceNode);
			}
			if (referenceNode != nullptr) {
				const voxel::RawVolume *volume = _sceneGraph.resolveVolume(*referenceNode);
				if (volume != nullptr) {
					const voxel::Region &region = volume->region();
					for (int64_t y = region.getUpperY(); y >= math::max(region.getLowerY(), reference.y); --y) {
						if (!voxel::isAir(volume->voxel(reference.x, (int)y, reference.z).getMaterial())) {
							target.y = y + 1.0f;
							break;
						}
					}
				}
				target = math::Vec3f(_sceneGraph.worldMatrix(*referenceNode, _currentFrameIdx) * math::Vec4f(target, 1.0f));
			}
			const math::Vec3f position = target + math::Vec3f(0.0f, 4.0f, 0.0f);
			const math::Vec3f up = math::normalize(math::Vec3f(toParent * math::Vec4f(0.0f, 1.0f, 0.0f, 0.0f)));
			light.transform().setLocalTranslation(math::Vec3f(toParent * math::Vec4f(position, 1.0f)));
			light.transform().setLocalOrientation(math::rotation(math::Vec3f(0.0f, 0.0f, 1.0f), up));
			moveNodeToSceneGraph(light, parent);
		}).setHelp(_("Add a light above the surface at the reference position"));

	command::Command::registerCommand("modeladd_face")
		.setHandler([&] (const command::CommandArgs& args) {
			if (!_addNodePreview->previewValid || _addNodePreview->hoverFace == voxel::FaceNames::Max) {
				return;
			}
			addModelAdjacent(_addNodePreview->sourceNodeId, _addNodePreview->hoverFace);
		}).setHelp(_("Add a new model node adjacent to the hovered face of the active node"));

	command::Command::registerCommand("nodebaketransform")
		.addArg({"nodeid", command::ArgType::String, true, "", "Node ID or UUID"})
		.setHandler([&] (const command::CommandArgs& args) {
			const int nodeId = toNodeId(args, InvalidNodeId);
			if (nodeId == InvalidNodeId) {
				nodeForeachGroup([&](const core::UUID &nodeUUID) {
		nodeBakeTransform(nodeUUID);
	});
			} else {
				nodeBakeTransform(nodeId);
			}
		}).setHelp(_("Bake the current transform into the voxel data for a particular node by id - or the current active one")).setArgumentCompleter(nodeCompleter(_sceneGraph));

	command::Command::registerCommand("nodedelete")
		.addArg({"nodeid", command::ArgType::String, true, "", "Node ID or UUID to delete"})
		.setHandler([&] (const command::CommandArgs& args) {
			const int nodeId = toNodeId(args, activeNode());
			if (scenegraph::SceneGraphNode* node = sceneGraphNode(nodeId)) {
				nodeRemove(*node, false);
			}
		}).setHelp(_("Delete a particular node by id - or the current active one")).setArgumentCompleter(nodeCompleter(_sceneGraph));

	command::Command::registerCommand("nodelock")
		.addArg({"nodeid", command::ArgType::String, true, "", "Node ID or UUID to lock"})
		.setHandler([&] (const command::CommandArgs& args) {
			nodeSetLocked(toNodeId(args, activeNode()), true);
		}).setHelp(_("Lock a particular node by id - or the current active one")).setArgumentCompleter(nodeCompleter(_sceneGraph));

	command::Command::registerCommand("nodetogglelock")
		.addArg({"nodeid", command::ArgType::String, true, "", "Node ID or UUID"})
		.setHandler([&] (const command::CommandArgs& args) {
			const int nodeId = toNodeId(args, activeNode());
			if (const scenegraph::SceneGraphNode* node = sceneGraphNode(nodeId)) {
				nodeSetLocked(nodeId, !node->locked());
			}
		}).setHelp(_("Toggle the lock state of a particular node by id - or the current active one")).setArgumentCompleter(nodeCompleter(_sceneGraph));

	command::Command::registerCommand("nodeunlock")
		.addArg({"nodeid", command::ArgType::String, true, "", "Node ID or UUID to unlock"})
		.setHandler([&] (const command::CommandArgs& args) {
			nodeSetLocked(toNodeId(args, activeNode()), false);
		}).setHelp(_("Unlock a particular node by id - or the current active one")).setArgumentCompleter(nodeCompleter(_sceneGraph));

	command::Command::registerCommand("nodeactivate")
		.addArg({"nodeid", command::ArgType::String, true, "", "Node ID or UUID to activate"})
		.setHandler([&] (const command::CommandArgs& args) {
			if (!args.has("nodeid")) {
				Log::info("Active node: %i (%s)", activeNode(), activeNodeUUID().str().c_str());
				return;
			}
			const int nodeId = toNodeId(args, activeNode());
			nodeActivate(nodeId);
		}).setHelp(_("Set or print the current active node")).setArgumentCompleter(nodeCompleter(_sceneGraph));

	command::Command::registerCommand("nodetogglevisible")
		.addArg({"nodeid", command::ArgType::String, true, "", "Node ID or UUID"})
		.setHandler([&](const command::CommandArgs &args) {
			const int nodeId = toNodeId(args, activeNode());
			if (scenegraph::SceneGraphNode *node = sceneGraphNode(nodeId)) {
				nodeSetVisible(nodeId, !node->visible());
			}
		}).setHelp(_("Toggle the visible state of a node")).setArgumentCompleter(nodeCompleter(_sceneGraph));

	command::Command::registerCommand("showall")
		.setHandler([&] (const command::CommandArgs& args) {
			for (auto iter = _sceneGraph.beginAll(); iter != _sceneGraph.end(); ++iter) {
				scenegraph::SceneGraphNode &node = *iter;
				nodeSetVisible(node.id(), true);
			}
		}).setHelp(_("Show all nodes"));

	command::Command::registerCommand("hideall")
		.setHandler([&](const command::CommandArgs &args) {
			for (auto iter = _sceneGraph.beginAll(); iter != _sceneGraph.end(); ++iter) {
				scenegraph::SceneGraphNode &node = *iter;
				nodeSetVisible(node.id(), false);
			}
		}).setHelp(_("Hide all nodes"));

	command::Command::registerCommand("nodeshowallchildren")
		.addArg({"nodeid", command::ArgType::String, true, "", "Node ID or UUID"})
		.setHandler([&] (const command::CommandArgs& args) {
			const int nodeId = toNodeId(args, activeNode());
			_sceneGraph.visitChildren(nodeId, true, [&] (scenegraph::SceneGraphNode &node) {
				nodeSetVisible(node.id(), true);
			});
			if (scenegraph::SceneGraphNode *node = sceneGraphNode(nodeId)) {
				nodeSetVisible(node->id(), true);
			}
		}).setHelp(_("Show all children nodes"));

	command::Command::registerCommand("nodehideallchildren")
		.addArg({"nodeid", command::ArgType::String, true, "", "Node ID or UUID"})
		.setHandler([&](const command::CommandArgs &args) {
			const int nodeId = toNodeId(args, activeNode());
			_sceneGraph.visitChildren(nodeId, true, [&] (scenegraph::SceneGraphNode &node) {
				nodeSetVisible(node.id(), false);
			});
			if (scenegraph::SceneGraphNode *node = sceneGraphNode(nodeId)) {
				nodeSetVisible(node->id(), false);
			}
		}).setHelp(_("Hide all children nodes"));

	command::Command::registerCommand("nodehideothers")
		.addArg({"nodeid", command::ArgType::String, true, "", "Node ID or UUID to keep visible"})
		.setHandler([&] (const command::CommandArgs& args) {
			const int nodeId = toNodeId(args, activeNode());
			if (!_sceneGraph.hasNode(nodeId)) {
				return;
			}
			// Hide everything first, then reveal the target subtree. Doing this in a single
			// id-ordered pass would re-hide children (e.g. ModelReferences) that were made
			// visible via nodeSetVisible() on a group parent with a lower node id.
			for (auto iter = _sceneGraph.beginAll(); iter != _sceneGraph.end(); ++iter) {
				(*iter).setVisible(false);
			}
			_sceneGraph.node(nodeId).setVisible(true);
			_sceneGraph.visitChildren(nodeId, true, [](scenegraph::SceneGraphNode &child) {
				child.setVisible(true);
			});
			markDirty();
		}).setHelp(_("Hide all nodes except the given one and its children")).setArgumentCompleter(nodeCompleter(_sceneGraph));

	command::Command::registerCommand("modellockall")
		.setHandler([&](const command::CommandArgs &args) {
			for (auto iter = _sceneGraph.beginModel(); iter != _sceneGraph.end(); ++iter) {
				scenegraph::SceneGraphNode &node = *iter;
				nodeSetLocked(node.id(), true);
			}
		}).setHelp(_("Lock all nodes"));

	command::Command::registerCommand("modelunlockall")
		.setHandler([&] (const command::CommandArgs& args) {
			for (auto iter = _sceneGraph.beginModel(); iter != _sceneGraph.end(); ++iter) {
				scenegraph::SceneGraphNode &node = *iter;
				nodeSetLocked(node.id(), false);
			}
		}).setHelp(_("Unlock all nodes"));

	command::Command::registerCommand("nodesetpivot")
		.addArg({"nodeid", command::ArgType::String, false, "", "Node ID or UUID"})
		.addArg({"x", command::ArgType::Float, false, "", "X coordinate of the pivot"})
		.addArg({"y", command::ArgType::Float, false, "", "Y coordinate of the pivot"})
		.addArg({"z", command::ArgType::Float, false, "", "Z coordinate of the pivot"})
		.setHandler([&](const command::CommandArgs& args) {
			const int nodeId = toNodeId(args, activeNode());
			const float x = args.floatVal("x");
			const float y = args.floatVal("y");
			const float z = args.floatVal("z");
			nodeUpdatePivot(nodeId, math::Vec3f(x, y, z));
		}).setHelp(_("Set the pivot point for a node")).setArgumentCompleter(nodeCompleter(_sceneGraph));

	command::Command::registerCommand("noderename")
		.addArg({"nodeid", command::ArgType::String, false, "", "Node ID or UUID"})
		.addArg({"newname", command::ArgType::String, true, "", "New name"})
		.setHandler([&] (const command::CommandArgs& args) {
			// Two args: first is node ID, second is name
			const int nodeId = toNodeId(args, activeNode());
			const core::String &newName = args.str("newname");
			if (scenegraph::SceneGraphNode *node = sceneGraphNode(nodeId)) {
				nodeRename(*node, newName);
			}
		}).setHelp(_("Change the name of a node")).setArgumentCompleter(nodeCompleter(_sceneGraph));

	command::Command::registerCommand("noderepeat")
		.addArg({"nodeid", command::ArgType::String, false, "", "Node ID or UUID to repeat"})
		.addArg({"x", command::ArgType::Int, false, "", "Total number of tiles along local X"})
		.addArg({"y", command::ArgType::Int, false, "", "Total number of tiles along local Y"})
		.addArg({"z", command::ArgType::Int, false, "", "Total number of tiles along local Z"})
		.setHandler([&](const command::CommandArgs &args) {
			nodeRepeat(toNodeId(args, InvalidNodeId), math::Vec3i(args.intVal("x"), args.intVal("y"), args.intVal("z")));
		}).setHelp(_("Repeat a volume along its transformed axes; positive counts include the original (maximum 1024 tiles)"))
		.setArgumentCompleter(nodeCompleter(_sceneGraph));

	command::Command::registerCommand("selectionrepeat")
		.addArg({"x", command::ArgType::Int, false, "", "Total number of tiles along X"})
		.addArg({"y", command::ArgType::Int, false, "", "Total number of tiles along Y"})
		.addArg({"z", command::ArgType::Int, false, "", "Total number of tiles along Z"})
		.setHandler([&](const command::CommandArgs &args) {
			selectionRepeat(math::Vec3i(args.intVal("x"), args.intVal("y"), args.intVal("z")));
		}).setHelp(_("Repeat selected voxels by their bounds inside the active volume; positive counts include the original"));

	command::Command::registerCommand("nodeduplicate")
		.addArg({"nodeid", command::ArgType::String, true, "", "Node ID or UUID to duplicate"})
		.setHandler([&] (const command::CommandArgs& args) {
			const int nodeId = toNodeId(args, activeNode());
			if (scenegraph::SceneGraphNode *node = sceneGraphNode(nodeId)) {
				nodeDuplicate(*node);
			}
		}).setHelp(_("Duplicates the current node or the given node id")).setArgumentCompleter(nodeCompleter(_sceneGraph));

	command::Command::registerCommand("modelref")
		.addArg({"nodeid", command::ArgType::String, true, "", "Node ID or UUID to reference"})
		.setHandler([&] (const command::CommandArgs& args) {
			const int nodeId = toNodeId(args, activeNode());
			if (scenegraph::SceneGraphNode *node = sceneGraphNode(nodeId)) {
				nodeReference(*node);
			}
		}).setHelp(_("Create a node reference for the given node id")).setArgumentCompleter(nodeCompleter(_sceneGraph));

	command::Command::registerCommand("modelunref")
		.addArg({"nodeid", command::ArgType::String, true, "", "Node ID or UUID to unreference"})
		.setHandler([&] (const command::CommandArgs& args) {
			const int nodeId = toNodeId(args, activeNode());
			if (scenegraph::SceneGraphNode *node = sceneGraphNode(nodeId)) {
				nodeUnreference(*node);
			}
		}).setHelp(_("Unreference from model and allow to edit the voxels for this node"));

	command::Command::registerCommand("camera_activate")
		.addArg({"nodeid", command::ArgType::String, true, "", "Camera node ID or UUID"})
		.setHandler([&] (const command::CommandArgs& args) {
			video::Camera *camera = activeCamera();
			if (camera == nullptr) {
				Log::error("No active camera found");
				return;
			}
			const scenegraph::SceneGraphNodeCamera *cameraNode;
			if (!args.has("nodeid")) {
				cameraNode = _sceneGraph.activeCameraNode();
			} else {
				const int nodeId = toNodeId(args, InvalidNodeId);
				const scenegraph::SceneGraphNode &node = _sceneGraph.node(nodeId);
				if (!node.isCameraNode()) {
					Log::error("The node %i (%s) is not a camera node", nodeId, node.name().c_str());
					return;
				}
				cameraNode = &scenegraph::toCameraNode(node);
			}
			if (cameraNode == nullptr) {
				Log::error("No active camera node found");
				return;
			}
			video::Camera nodeCamera = voxelrender::toCamera(_camera->size(), sceneGraph(), *cameraNode, currentFrame());
			camera->lerp(nodeCamera);
		}).setHelp(_("Interpolate to the camera node position and orientation"));

	command::Command::registerCommand("camera_rotation")
		.addArg({"mode", command::ArgType::String, true, "", "Rotation mode: target|eye (toggles if not specified)"})
		.setHandler([&] (const command::CommandArgs& args) {
			video::Camera *camera = activeCamera();
			if (camera == nullptr) {
				Log::error("No active camera found");
				return;
			}
			if (!args.has("mode")) {
				if (camera->rotationType() == video::CameraRotationType::Target) {
					camera->setRotationType(video::CameraRotationType::Eye);
				} else {
					camera->setRotationType(video::CameraRotationType::Target);
				}
				return;
			}
			const core::String &modeStr = args.str("mode");
			if (modeStr == "target") {
				camera->setRotationType(video::CameraRotationType::Target);
			} else if (modeStr == "eye") {
				camera->setRotationType(video::CameraRotationType::Eye);
			} else {
				Log::error("Unknown camera mode: %s (valid are: target, eye)", modeStr.c_str());
			}
		}).setHelp(_("Set or toggle the camera rotation mode (target or eye)")).setArgumentCompleter(command::valueCompleter({"target", "eye"}));

	command::Command::registerCommand("camera_target_reference")
		.setHandler([&] (const command::CommandArgs& args) {
			video::Camera *camera = activeCamera();
			if (camera == nullptr) {
				Log::error("No active camera found");
				return;
			}
			const math::Vec3f refPos = math::Vec3f(referencePosition());
			camera->setTarget(refPos);
			camera->setRotationType(video::CameraRotationType::Target);
		}).setHelp(_("Set the camera orbit target to the reference point position"));

	command::Command::registerCommand("camera_position")
		.addArg({"x", command::ArgType::Float, false, "", "X position"})
		.addArg({"y", command::ArgType::Float, false, "", "Y position"})
		.addArg({"z", command::ArgType::Float, false, "", "Z position"})
		.setHandler([&] (const command::CommandArgs& args) {
			video::Camera *camera = activeCamera();
			if (camera == nullptr) {
				Log::error("No active camera found");
				return;
			}
			const math::Vec3f pos(args.floatVal("x"), args.floatVal("y"), args.floatVal("z"));
			camera->setWorldPosition(pos);
		}).setHelp(_("Set the camera world position"));

	command::Command::registerCommand("camera_target")
		.addArg({"x", command::ArgType::Float, false, "", "X target position"})
		.addArg({"y", command::ArgType::Float, false, "", "Y target position"})
		.addArg({"z", command::ArgType::Float, false, "", "Z target position"})
		.setHandler([&] (const command::CommandArgs& args) {
			video::Camera *camera = activeCamera();
			if (camera == nullptr) {
				Log::error("No active camera found");
				return;
			}
			const math::Vec3f target(args.floatVal("x"), args.floatVal("y"), args.floatVal("z"));
			camera->setTarget(target);
			camera->setRotationType(video::CameraRotationType::Target);
		}).setHelp(_("Set the camera orbit target position"));

	command::Command::registerCommand("camera_projection")
		.addArg({"mode", command::ArgType::String, true, "", "Projection mode: perspective|orthogonal|isometric (cycles if not specified)"})
		.setHandler([&] (const command::CommandArgs& args) {
			video::Camera *camera = activeCamera();
			if (camera == nullptr) {
				Log::error("No active camera found");
				return;
			}
			if (!args.has("mode")) {
				if (camera->mode() == video::CameraMode::Perspective) {
					camera->setMode(video::CameraMode::Orthogonal);
				} else if (camera->mode() == video::CameraMode::Orthogonal) {
					camera->setMode(video::CameraMode::Isometric);
				} else {
					camera->setMode(video::CameraMode::Perspective);
				}
				return;
			}
			const core::String &modeStr = args.str("mode");
			if (modeStr == "perspective") {
				camera->setMode(video::CameraMode::Perspective);
			} else if (modeStr == "orthogonal") {
				camera->setMode(video::CameraMode::Orthogonal);
			} else if (modeStr == "isometric") {
				camera->setMode(video::CameraMode::Isometric);
			} else {
				Log::error("Unknown projection mode: %s (valid are: perspective, orthogonal, isometric)", modeStr.c_str());
			}
		}).setHelp(_("Set or cycle the camera projection mode (perspective, orthogonal or isometric)"))
			.setArgumentCompleter(command::valueCompleter({"perspective", "orthogonal", "isometric"}));

	command::Command::registerCommand("net_server_start")
		.addArg({"port", command::ArgType::Int, true, "", "Port to listen on (default: ve_netport cvar)"})
		.addArg({"iface", command::ArgType::String, true, "", "Interface IP to bind (default: ve_netserverinterface cvar)"})
		.setHandler([this](const command::CommandArgs &args) {
			const int port = args.intVal("port", core::getVar(cfg::VoxEditNetPort)->intVal());
			const core::String iface = args.str("iface", core::getVar(cfg::VoxEditNetServerInterface)->strVal());
			startLocalServer(port, iface);
		}).setHelp(_("Start the local voxedit server"));

	command::Command::registerCommand("net_server_stop")
		.setHandler([this](const command::CommandArgs &) {
			stopLocalServer();
		}).setHelp(_("Stop the local voxedit server"));

	command::Command::registerCommand("net_server_kick")
		.addArg({"clientid", command::ArgType::Int, false, "", "Client ID to kick from the server"})
		.setHandler([this](const command::CommandArgs &args) {
			const network::ClientId clientId = (network::ClientId)args.intVal("clientid");
			server().markForDisconnect(clientId);
		}).setHelp(_("Kick a client from the server"));

	command::Command::registerCommand("net_client_connect")
		.addArg({"host", command::ArgType::String, true, "", "Server hostname (default: ve_nethostname cvar)"})
		.addArg({"port", command::ArgType::Int, true, "", "Server port (default: ve_netport cvar)"})
		.setHandler([this](const command::CommandArgs &args) {
			const core::String host = args.str("host", core::getVar(cfg::VoxEditNetHostname)->strVal());
			const int port = args.intVal("port", core::getVar(cfg::VoxEditNetPort)->intVal());
			connectToServer(host, port);
		}).setHelp(_("Connect to a voxedit server"));

	command::Command::registerCommand("net_client_disconnect")
		.setHandler([this](const command::CommandArgs &) {
			disconnectFromServer();
		}).setHelp(_("Disconnect from the current voxedit server"));
}

void SceneManager::nodeRemoveUnusedColors(int nodeId, bool reindexPalette) {
	beforeSceneMutation();
	if (isLocked()) {
		return;
	}
	scenegraph::SceneGraphNode &node = _sceneGraph.node(nodeId);
	node.removeUnusedColors(reindexPalette);
	if (reindexPalette) {
		memento::ScopedMementoGroup mementoGroup(*_mementoHandler, "removeunusedcolors");
		_mementoHandler->markPaletteChange(_sceneGraph, node);
		modified(nodeId, _sceneGraph.resolveRegion(node));
	} else {
		_mementoHandler->markPaletteChange(_sceneGraph, node);
	}
}

int SceneManager::addPointChild(const core::String& name, const math::Vec3i& position, const math::Quatf& orientation, const core::UUID &uuid) {
	if (isLocked()) {
		return InvalidNodeId;
	}
	scenegraph::SceneGraphNode newNode(scenegraph::SceneGraphNodeType::Point, uuid);
	scenegraph::SceneGraphTransform transform;
	transform.setWorldTranslation(position);
	transform.setWorldOrientation(orientation);
	scenegraph::KeyFrameIndex keyFrameIdx = 0;
	newNode.setTransform(keyFrameIdx, transform);
	newNode.setName(name);
	int parentId = activeNode();
	if (parentId == InvalidNodeId) {
		parentId = _sceneGraph.root().id();
	}
	const int nodeId = moveNodeToSceneGraph(newNode, parentId);
	if (nodeId == InvalidNodeId) {
		Log::error("Failed to add point child node '%s' at position %i:%i:%i", name.c_str(), position.x, position.y, position.z);
		return InvalidNodeId;
	}
	return nodeId;
}

int SceneManager::addModelChild(const core::String& name, int width, int height, int depth, const core::UUID &uuid) {
	if (isLocked()) {
		return InvalidNodeId;
	}
	const voxel::Region region(0, 0, 0, width - 1, height - 1, depth - 1);
	if (!region.isValid()) {
		Log::warn("Invalid size provided (%i:%i:%i)", width, height, depth);
		return InvalidNodeId;
	}
	scenegraph::SceneGraphNode newNode(scenegraph::SceneGraphNodeType::Model, uuid);
	newNode.createVolume(region);
	newNode.setName(name);
	int parentId = activeNode();
	if (parentId == InvalidNodeId) {
		parentId = _sceneGraph.root().id();
	}
	const int nodeId = moveNodeToSceneGraph(newNode, parentId);
	return nodeId;
}

int SceneManager::addModelAdjacent(int sourceNodeId, voxel::FaceNames face) {
	if (isLocked()) {
		return InvalidNodeId;
	}
	if (face == voxel::FaceNames::Max) {
		return InvalidNodeId;
	}
	scenegraph::SceneGraphNode *source = sceneGraphModelNode(sourceNodeId);
	if (source == nullptr || !source->isAnyModelNode()) {
		return InvalidNodeId;
	}
	const voxel::Region &sourceRegion = _sceneGraph.resolveRegion(*source);
	if (!sourceRegion.isValid()) {
		return InvalidNodeId;
	}
	const math::Vec3i dims = sourceRegion.getDimensionsInVoxels();
	const scenegraph::FrameTransform &frameTransform = _sceneGraph.transformForFrame(*source, _currentFrameIdx);
	const math::OBBF sourceObb = scenegraph::toOBB(true, sourceRegion, source->pivot(), frameTransform);
	const math::Vec3f newExtents = scenegraph::calculateExtents(math::Vec3f(dims));
	const math::OBBF adjacentObb = scenegraph::calcAdjacentObb(sourceObb, face, newExtents);
	const voxel::Region targetWorld = scenegraph::toRegion(adjacentObb);
	if (!targetWorld.isValid()) {
		return InvalidNodeId;
	}
	if (!_addNodeIgnoreOverlap->boolVal()) {
		for (auto entry : _sceneGraph.nodes()) {
			const scenegraph::SceneGraphNode &node = entry->second;
			if (!node.isAnyModelNode()) {
				continue;
			}
			if (node.id() == sourceNodeId) {
				continue;
			}
			const voxel::Region nodeWorld = _sceneGraph.sceneRegion(node, _currentFrameIdx);
			if (nodeWorld.isValid() && voxel::intersects(nodeWorld, targetWorld)) {
				Log::warn("Cannot add node - region overlaps with node %i", node.id());
				return InvalidNodeId;
			}
		}
	}
	scenegraph::SceneGraphNode newNode(scenegraph::SceneGraphNodeType::Model);
	if (_addNodeCloneVoxels->boolVal()) {
		newNode.setVolume(new voxel::RawVolume(source->volume()));
	} else {
		newNode.createVolume(sourceRegion);
	}
	newNode.setName(core::String::format("%s+", source->name().c_str()));
	newNode.setPalette(source->palette());
	newNode.setPivot(source->pivot());
	newNode.setAllKeyFrames(source->allKeyFrames(), DEFAULT_ANIMATION);
	const math::Vec3f delta = adjacentObb.origin() - sourceObb.origin();
	scenegraph::offsetNodeWorldTransforms(newNode, delta);
	int parentId = _sceneGraph.parentId(*source);
	if (parentId == InvalidNodeId) {
		parentId = _sceneGraph.root().id();
	}
	return moveNodeToSceneGraph(newNode, parentId);
}

bool SceneManager::isAddNodeModeActive() const {
	return _addNodeMode->boolVal();
}

void SceneManager::setAddNodeModeActive(bool active) {
	if (_addNodeMode->boolVal() == active) {
		return;
	}
	_addNodeMode->setVal(active);
	if (!active) {
		_addNodePreview->reset();
	} else {
		_addNodePreview->active = true;
		_addNodePreview->previewValid = false;
		_sceneRenderer->markDirty();
	}
}

void SceneManager::toggleAddNodeMode() {
	setAddNodeModeActive(!isAddNodeModeActive());
}

bool SceneManager::isCreateReferencePressed() const {
	return _createReference.pressed();
}

void SceneManager::createReferenceFromGizmo() {
	const int nodeId = activeNode();
	scenegraph::SceneGraphNode *node = sceneGraphNode(nodeId);
	if (node == nullptr || !node->isModelNode()) {
		return;
	}
	// gizmo interaction may have locked memento while transforming
	memento::ScopedMementoHandlerUnlock scopedUnlock(*_mementoHandler);
	const int newNodeId = nodeReference(nodeId);
	if (newNodeId != InvalidNodeId) {
		nodeActivate(newNodeId);
	}
}

void SceneManager::updateAddNodeHover(scenegraph::FrameIndex frameIdx) {
	if (!isAddNodeModeActive() || _camera == nullptr) {
		if (_addNodePreview->active) {
			_addNodePreview->reset();
			_sceneRenderer->markDirty();
		}
		return;
	}
	_addNodePreview->active = true;
	_addNodePreview->previewValid = false;
	_addNodePreview->hoverFace = voxel::FaceNames::Max;

	const int sourceNodeId = activeNode();
	scenegraph::SceneGraphNode *source = sceneGraphModelNode(sourceNodeId);
	if (source == nullptr || !source->visible()) {
		return;
	}
	const voxel::Region &sourceRegion = _sceneGraph.resolveRegion(*source);
	if (!sourceRegion.isValid()) {
		return;
	}
	const scenegraph::FrameTransform &transform = _sceneGraph.transformForFrame(*source, frameIdx);
	const math::OBBF obb = scenegraph::toOBB(true, sourceRegion, source->pivot(), transform);
	const math::Ray ray = _camera->mouseRay(_mouseCursor);
	const scenegraph::ObbFaceHit hit = scenegraph::traceObbFace(obb, ray);
	if (hit.face == voxel::FaceNames::Max) {
		return;
	}
	const math::Vec3i dims = sourceRegion.getDimensionsInVoxels();
	const math::Vec3f newExtents = scenegraph::calculateExtents(math::Vec3f(dims));
	const math::OBBF adjacentObb = scenegraph::calcAdjacentObb(obb, hit.face, newExtents);
	if (!scenegraph::toRegion(adjacentObb).isValid()) {
		return;
	}
	_addNodePreview->sourceNodeId = sourceNodeId;
	_addNodePreview->hoverFace = hit.face;
	_addNodePreview->highlightObb = obb;
	_addNodePreview->previewObb = adjacentObb;
	_addNodePreview->previewRegion = scenegraph::toRegion(adjacentObb);
	_addNodePreview->previewValid = true;
}

const AddNodePreview &SceneManager::addNodePreview() const {
	return *_addNodePreview;
}

bool SceneManager::blocksSceneMouseInteraction() const {
	return _viewportGizmoActive || _viewportHudHovered;
}

void SceneManager::resetViewportMouseBlock() {
	_viewportGizmoActive = false;
	_viewportHudHovered = false;
}

bool SceneManager::isViewportGizmoActive() const {
	return _viewportGizmoActive;
}

void SceneManager::setViewportGizmoActive(bool active) {
	if (active) {
		_viewportGizmoActive = true;
	}
}

void SceneManager::setViewportHudHovered(bool hovered) {
	if (hovered) {
		_viewportHudHovered = true;
	}
}

void SceneManager::nodeGroupFlip(math::Axis axis) {
	nodeForeachGroup([&](const core::UUID &nodeUUID) {
		voxel::RawVolume *v = volume(nodeUUID);
		if (v == nullptr) {
			return;
		}
		voxel::RawVolume* newVolume = voxelutil::mirrorAxis(v, axis);
		voxel::Region r = newVolume->region();
		r.accumulate(v->region());
		if (!setNewVolume(nodeUUID, newVolume)) {
			delete newVolume;
			return;
		}
		modified(nodeUUID, r);
	});
}

bool SceneManager::init() {
	++_initialized;
	if (_initialized > 1) {
		Log::debug("Already initialized");
		return true;
	}

	if (!_server.init()) {
		Log::error("Failed to initialize the server");
		return false;
	}
	if (!_client.init()) {
		Log::error("Failed to initialize the client");
		return false;
	}
	if (_soundManager->init()) {
		_chatSound = _soundManager->loadSound("chat-ping.wav");
	} else {
		Log::warn("Failed to initialize the sound manager");
	}
	if (!_mementoHandler->init()) {
		Log::error("Failed to initialize the memento handler");
		return false;
	}
	if (!_sceneRenderer->init()) {
		Log::error("Failed to initialize the scene renderer");
		return false;
	}
	if (!_modifier->init()) {
		Log::error("Failed to initialize the modifier");
		return false;
	}
	if (!_camMovement->init()) {
		Log::error("Failed to initialize the movement controller");
		return false;
	}
	if (!_luaApi->init()) {
		Log::error("Failed to initialize the lua api");
		return false;
	}

	_gridSize = core::getVar(cfg::VoxEditGridsize);
	_lastAutoSave = _timeProvider->tickSeconds();
	_modifier->setLockedAxis(math::Axis::None, true);
	return true;
}

bool SceneManager::isScriptRunning() const {
	return _luaApi->scriptStillRunning();
}

bool SceneManager::runScript(const core::String& luaCode, const core::DynamicArray<core::String>& args) {
	beforeSceneMutation();
	if (isLocked()) {
		return false;
	}
	if (luaCode.empty()) {
		Log::warn("No script selected");
		return false;
	}
	const int nodeId = _sceneGraph.activeNode();
	const scenegraph::SceneGraphNode &node = _sceneGraph.node(nodeId);
	if (!node.isAnyModelNode()) {
		Log::warn("The given node (%s:%i) is not a model node", node.name().c_str(), nodeId);
		return false;
	}
	const voxel::Region &region = _sceneGraph.resolveRegion(node);
	_mementoHandler->beginGroup("lua script");
	// TODO: MEMENTO: there are still no memento states for direct node modifications during the script run
	//                we can e.g. set or modify the transforms, properties and so on of a node.
	_sceneGraph.registerListener(&_luaApiListener);
	if (!_luaApi->exec(luaCode, _sceneGraph, nodeId, region, _modifier->cursorVoxel(), args)) {
		_sceneGraph.unregisterListener(&_luaApiListener);
		_mementoHandler->endGroup();
		return false;
	}
	return true;
}

bool SceneManager::runScriptSync(const core::String &luaCode, const core::DynamicArray<core::String> &args) {
	if (!runScript(luaCode, args)) {
		return false;
	}

	voxelgenerator::ScriptState state;
	do {
		state = _luaApi->update(0.0);
	} while (state == voxelgenerator::ScriptState::Running);
	if (state == voxelgenerator::ScriptState::Finished) {
		finishScript();
		return true;
	}
	_sceneGraph.unregisterListener(&_luaApiListener);
	_mementoHandler->endGroup();
	return false;
}

void SceneManager::finishScript() {
	if (_sceneGraph.dirty()) {
		markDirty();
		_sceneGraph.markClean();
	}
	_runtime->invalidateScriptApproval(_sceneGraph);
	_mementoHandler->captureAddedNodeState(_sceneGraph);
	for (const auto &entry : _luaApi->dirtyRegions()) {
		if (entry->value.isValid() && _sceneGraph.hasNode(entry->key)) {
			modified(entry->key, entry->value);
		}
	}
	_sceneGraph.unregisterListener(&_luaApiListener);
	_mementoHandler->endGroup();
}

bool SceneManager::frameAnimationActive() const {
	return _frameAnimationSpeed > 0.0;
}

void SceneManager::animateFrames(double nowSeconds) {
	if (!frameAnimationActive()) {
		return;
	}
	if (_nextFrameSwitch > nowSeconds) {
		return;
	}
	_nextFrameSwitch = nowSeconds + _frameAnimationSpeed;

	if (_frameAnimationNodeId == InvalidNodeId) {
		_frameAnimationNodeId = (*_sceneGraph.beginModel()).id();
	}

	scenegraph::SceneGraphNode &prev = _sceneGraph.node(_frameAnimationNodeId);
	if (prev.isAnyModelNode()) {
		prev.setVisible(false);
	}

	_frameAnimationNodeId = _sceneGraph.nextModelNode(_frameAnimationNodeId);
	if (_frameAnimationNodeId == InvalidNodeId) {
		if (const auto *node = _sceneGraph.firstModelNode()) {
			_frameAnimationNodeId = node->id();
		} else {
			_frameAnimationSpeed = 0.0f;
		}
	}
	scenegraph::SceneGraphNode &node = _sceneGraph.node(_frameAnimationNodeId);
	if (node.isAnyModelNode()) {
		node.setVisible(true);
	}
	if (_animationResetCamera) {
		command::Command::execute("camera_reset");
	}
}

bool SceneManager::isLoading() const {
	return _loadingFuture.valid();
}

float SceneManager::loadingProgress() const {
	return _loadingProgress.progress();
}

core::String SceneManager::loadingProgressText() const {
	return _loadingProgress.text();
}

bool SceneManager::isLocked() const {
	if (isSceneJobRunning()) {
		return true;
	}
	return false;
}

bool SceneManager::isCommandRunning() const {
	return isSceneJobRunning();
}

bool SceneManager::isSceneJobRunning() const {
	return _sceneJobFuture.valid();
}

bool SceneManager::isOSMImportRunning() const {
	return _sceneJobType == SceneJobType::ImportOSM;
}

bool SceneManager::isBuildViewJobRunning() const {
	return _sceneJobType == SceneJobType::BuildView;
}

bool SceneManager::startBuildViewJob() {
	if (isSceneJobRunning() || isLoading()) {
		return false;
	}
	_buildPreview = nullptr;
	auto sources = voxelrender::BuildViewRenderer::snapshot(_modifier->renderSceneGraph(), currentFrame());
	if (!sources) {
		return false;
	}
	const core::UUID root = _sceneGraph.root().uuid();
	core::SharedProgress *progress = &_sceneJobProgress;
	auto future = app::async([sources, root, progress]() {
		SceneJobResult result;
		result.type = SceneJobType::BuildView;
		result.nodeUUID = root;
		result.buildPreview = voxelrender::BuildViewRenderer::prepare(*sources.get(), *progress);
		result.success = result.buildPreview != nullptr;
		return result;
	});
	return startActiveSceneJob(SceneJobType::BuildView, voxedit::sceneJobText(SceneJobType::BuildView), core::move(future));
}

core::SharedPtr<voxelrender::buildview::Preview> SceneManager::takeBuildViewPreview() {
	return core::move(_buildPreview);
}

const core::String &SceneManager::sceneJobText() const {
	return _sceneJobText;
}

float SceneManager::sceneJobProgress() const {
	return _sceneJobProgress.progress();
}

core::String SceneManager::sceneJobProgressText() const {
	if (_sceneJobProgress.cancelled()) {
		return _sceneJobText;
	}
	const core::String text = _sceneJobProgress.text();
	if (!text.empty()) {
		return text;
	}
	return _sceneJobText;
}

bool SceneManager::cancelSceneJob() {
	if (!isSceneJobRunning()) {
		return false;
	}
	_sceneJobProgress.cancel();
	_sceneJobText = _("Cancelling");
	_sceneJobProgress.setText(_("Cancelling"));
	return true;
}

bool SceneManager::cancelPendingSceneJob(int index) {
	if (index < 0 || index >= (int)_sceneJobQueue.size()) {
		return false;
	}
	_sceneJobQueue.erase(_sceneJobQueue.begin() + index);
	return true;
}

void SceneManager::clearPendingSceneJobs() {
	_sceneJobQueue.clear();
}

int SceneManager::pendingSceneJobs() const {
	return (int)_sceneJobQueue.size();
}

const core::String &SceneManager::pendingSceneJobText(int index) const {
	if (index < 0 || index >= (int)_sceneJobQueue.size()) {
		return core::String::Empty;
	}
	return _sceneJobQueue[index].text;
}

bool SceneManager::startSceneJob(SceneJobType type, int nodeId) {
	scenegraph::SceneGraphNode *node = sceneGraphModelNode(nodeId);
	if (node == nullptr) {
		return false;
	}
	return startSceneJob(type, node->uuid());
}

bool SceneManager::startSceneJob(SceneJobRequest &&request) {
	if (isLoading()) {
		Log::warn("Scene is loading - can't schedule background task");
		return false;
	}
	request.text = voxedit::sceneJobText(request.type);
	if (isSceneJobRunning()) {
		_sceneJobQueue.push_back(core::move(request));
		return true;
	}

	switch (request.type) {
	case SceneJobType::CropVolume:
		return startCropSceneJob(request.nodeUUID, request.text);
	case SceneJobType::ScaleUpVolume:
		return startScaleUpSceneJob(request.nodeUUID, request.text);
	case SceneJobType::ScaleDownVolume:
		return startScaleDownSceneJob(request.nodeUUID, request.text);
	case SceneJobType::ResizeVolume:
		return startResizeSceneJob(request);
	// These jobs all snapshot one volume and select the concrete edit by request.type.
	case SceneJobType::FillVolume:
	case SceneJobType::ClearVolume:
	case SceneJobType::DeleteSelectedVolume:
	case SceneJobType::HollowVolume:
	case SceneJobType::FillHollowVolume:
		return startVolumeOperationSceneJob(request);
	case SceneJobType::SplitObjects:
		return startSplitObjectsSceneJob(request.nodeUUID, request.text);
	case SceneJobType::ColorToModel:
		return startColorToModelSceneJob(request);
	case SceneJobType::SplatMerge:
		return startSplatMergeSceneJob(request.nodeUUID, request.text);
	case SceneJobType::ImportOSM:
	case SceneJobType::BuildView:
	case SceneJobType::None:
	case SceneJobType::Max:
		break;
	}
	return false;
}

bool SceneManager::startActiveSceneJob(SceneJobType type, const core::String &text, core::Future<SceneJobResult> &&future) {
	if (isSceneJobRunning() || isLoading()) {
		Log::warn("Another background task is already running");
		return false;
	}
	_sceneJobType = type;
	_sceneJobText = text;
	_sceneJobProgress.reset();
	_sceneJobProgress.setText(text.c_str());
	_sceneJobProgress.setProgress(0.0f);
	_sceneJobFuture = core::move(future);
	return true;
}

void SceneManager::startNextQueuedSceneJob() {
	while (!_sceneJobQueue.empty() && !isSceneJobRunning()) {
		SceneJobRequest request = core::move(_sceneJobQueue.front());
		_sceneJobQueue.erase(_sceneJobQueue.begin());
		if (!startSceneJob(core::move(request))) {
			Log::warn("Failed to start pending background scene job");
		}
	}
}

bool SceneManager::applySceneJobResult(SceneJobResult &&result) {
	if (!result.success) {
		Log::warn("Background scene job failed: %s", result.error.c_str());
		return false;
	}

	switch (result.type) {
	case SceneJobType::CropVolume:
	case SceneJobType::ScaleUpVolume:
	case SceneJobType::ScaleDownVolume:
	case SceneJobType::FillVolume:
	case SceneJobType::ClearVolume:
	case SceneJobType::DeleteSelectedVolume:
	case SceneJobType::HollowVolume:
	case SceneJobType::FillHollowVolume: {
		scenegraph::SceneGraphNode *node = sceneGraphModelNodeByUUID(result.nodeUUID);
		if (node == nullptr) {
			Log::warn("Can't apply background scene job result - node %s no longer exists", result.nodeUUID.str().c_str());
			return false;
		}
		voxel::RawVolume *newVolume = result.releaseVolume();
		if (!setNewVolume(node->id(), newVolume, true)) {
			delete newVolume;
			return false;
		}
		modified(result.nodeUUID, result.modifiedRegion);
		return true;
	}
	case SceneJobType::ResizeVolume: {
		scenegraph::SceneGraphNode *node = sceneGraphModelNodeByUUID(result.nodeUUID);
		if (node == nullptr) {
			Log::warn("Can't apply background scene job result - node %s no longer exists", result.nodeUUID.str().c_str());
			return false;
		}
		const voxel::Region oldRegion = node->region();
		voxel::RawVolume *newVolume = result.releaseVolume();
		if (!setNewVolume(node->id(), newVolume, false)) {
			delete newVolume;
			return false;
		}
		const voxel::Region &newRegion = newVolume->region();
		const math::Vec3i oldMins = oldRegion.getLowerCorner();
		const math::Vec3i oldMaxs = oldRegion.getUpperCorner();
		const math::Vec3i mins = newRegion.getLowerCorner();
		const math::Vec3i maxs = newRegion.getUpperCorner();
		if (math::all(math::greaterThanEqual(maxs, oldMaxs)) && math::all(math::lessThanEqual(mins, oldMins))) {
			modified(result.nodeUUID, result.modifiedRegion, SceneModifiedFlags::NoRegionUpdate);
		} else {
			modified(result.nodeUUID, result.modifiedRegion);
		}
		if (activeNode() == node->id()) {
			const math::Vec3i &refPos = referencePosition();
			if (!newRegion.containsPoint(refPos)) {
				setReferencePosition(newRegion.getCenter());
			}
		}
		return true;
	}
	case SceneJobType::SplitObjects:
	case SceneJobType::ColorToModel: {
		memento::ScopedMementoGroup mementoGroup(*_mementoHandler, "scenejob");
		if (result.volume != nullptr) {
			scenegraph::SceneGraphNode *node = sceneGraphModelNodeByUUID(result.nodeUUID);
			if (node == nullptr) {
				Log::warn("Can't apply background scene job result - node %s no longer exists", result.nodeUUID.str().c_str());
				return false;
			}
			voxel::RawVolume *newVolume = result.releaseVolume();
			if (!setNewVolume(node->id(), newVolume, true)) {
				delete newVolume;
				return false;
			}
			modified(result.nodeUUID, result.modifiedRegion);
		}
		for (SceneJobNewNode &newNodeResult : result.newNodes) {
			scenegraph::SceneGraphNode *sourceNode = sceneGraphModelNodeByUUID(newNodeResult.sourceNodeUUID);
			scenegraph::SceneGraphNode *parentNode = sceneGraphNodeByUUID(newNodeResult.parentNodeUUID);
			if (sourceNode == nullptr || parentNode == nullptr) {
				Log::warn("Can't apply background scene job result - source or parent node no longer exists");
				return false;
			}
			scenegraph::SceneGraphNode newNode(scenegraph::SceneGraphNodeType::Model);
			scenegraph::copyNode(*sourceNode, newNode, false, true);
			newNode.setName(newNodeResult.name);
			newNode.setPalette(newNodeResult.palette);
			newNode.setVolume(newNodeResult.releaseVolume());
			moveNodeToSceneGraph(newNode, parentNode->id());
		}
		return true;
	}
	case SceneJobType::SplatMerge: {
		memento::ScopedMementoGroup mementoGroup(*_mementoHandler, "splatmerge");
		for (SceneJobVolumeResult &volumeResult : result.volumes) {
			scenegraph::SceneGraphNode *node = sceneGraphModelNodeByUUID(volumeResult.nodeUUID);
			if (node == nullptr) {
				Log::warn("Can't apply background scene job result - target node %s no longer exists",
						  volumeResult.nodeUUID.str().c_str());
				continue;
			}
			voxel::RawVolume *newVolume = volumeResult.releaseVolume();
			if (!setNewVolume(node->id(), newVolume, true)) {
				delete newVolume;
				continue;
			}
			modified(volumeResult.nodeUUID, volumeResult.modifiedRegion, SceneModifiedFlags::All);
		}
		if (result.removeSourceNode) {
			if (!nodeRemove(result.nodeUUID, false)) {
				Log::warn("Can't remove background scene job source node %s - it no longer exists",
						  result.nodeUUID.str().c_str());
			}
		}
		return !result.volumes.empty();
	}
	case SceneJobType::ImportOSM:
		if (result.nodeUUID != _sceneGraph.root().uuid()) {
			Log::warn("Could not apply OpenStreetMap import because the scene changed");
			return false;
		}
		return importSceneGraph(*result.importedScene.get(), "OpenStreetMap");
	case SceneJobType::BuildView:
		if (result.nodeUUID != _sceneGraph.root().uuid()) {
			return false;
		}
		_buildPreview = core::move(result.buildPreview);
		return true;
	case SceneJobType::None:
	case SceneJobType::Max:
		break;
	}
	return false;
}

bool SceneManager::queueSceneJobForGroup(SceneJobType type) {
	bool queued = false;
	_sceneGraph.foreachGroup([&](scenegraph::SceneGraphNode &node) {
		if (!node.isModelNode() || node.volume() == nullptr) {
			return;
		}
		SceneJobRequest request;
		request.type = type;
		request.nodeUUID = node.uuid();
		request.voxel = _modifier->cursorVoxel();
		request.overrideVoxels = _modifier->isMode(ModifierType::Override);
		queued |= startSceneJob(core::move(request));
	});
	return queued;
}

void SceneManager::updateSceneJob() {
	if (!_sceneJobFuture.ready()) {
		return;
	}

	SceneJobResult result = _sceneJobFuture.get();
	_sceneJobFuture = {};
	const bool cancelled = _sceneJobProgress.cancelled();
	_sceneJobType = SceneJobType::None;
	_sceneJobProgress.reset();
	_sceneJobText = "";

	if (cancelled) {
		Log::debug("Discarded cancelled background scene job result");
		startNextQueuedSceneJob();
		return;
	}
	if (applySceneJobResult(core::move(result))) {
		Log::debug("Applied background scene job");
	}
	startNextQueuedSceneJob();
}

void SceneManager::stopLocalServer() {
	disconnectFromServer();
	server().stop();
}

void SceneManager::startLocalServer(int port, const core::String &iface) {
	_mementoHandler->registerListener(&_client);
	client().disconnect();
	server().start(port, iface);
	client().connect("localhost", port, true);
}

bool SceneManager::connectToServer(const core::String &host, int port) {
	_runtime->setScriptEnabled(_sceneGraph, false);
	_mementoHandler->registerListener(&_client);
	server().stop();
	client().disconnect();
	return client().connect(host, port, false);
}

void SceneManager::disconnectFromServer() {
	_mementoHandler->unregisterListener(&_client);
	client().disconnect();
}

bool SceneManager::startRecording(const core::String &filename) {
	stopPlayback();
	_mementoHandler->registerListener(&_recorder);
	if (!_recorder.startRecording(filename)) {
		_mementoHandler->unregisterListener(&_recorder);
		return false;
	}
	return true;
}

void SceneManager::stopRecording() {
	_mementoHandler->unregisterListener(&_recorder);
	_recorder.stopRecording();
}

bool SceneManager::isRecording() const {
	return _recorder.isRecording();
}

bool SceneManager::startPlayback(const core::String &filename) {
	stopRecording();
	return _player.startPlayback(filename);
}

void SceneManager::stopPlayback() {
	_player.stopPlayback();
}

bool SceneManager::isPlaying() const {
	return _player.isPlaying();
}

bool SceneManager::isPlaybackPaused() const {
	return _player.isPaused();
}

void SceneManager::setPlaybackPaused(bool paused) {
	_player.setPaused(paused);
}

float SceneManager::playbackSpeed() const {
	return _player.speed();
}

void SceneManager::setPlaybackSpeed(float speed) {
	_player.setSpeed(speed);
}

bool SceneManager::startParticlePreview(const core::UUID &emitter) {
	stopParticlePreview();
	const scenegraph::SceneGraphNode *node = _sceneGraph.findNodeByUUID(emitter);
	if (!node || !node->isParticleEmitterNode() || isLoading() || isLocked() ||
		_luaApi->scriptStillRunning() || _sceneJobFuture.valid()) {
		return false;
	}
	if (!_particlePreview.start(_sceneGraph, _currentFrameIdx) || !_particlePreview.emit(node->id()) ||
		!_particlePreview.update(particle::ParticleSystem::FixedTimeStep)) {
		return false;
	}
	_particlePreviewNode = node->id();
	_particlePreviewStart = _currentFrameIdx;
	_particlePreviewTicks = 1;
	_particlePreviewFps = 0;
	return true;
}

void SceneManager::stopParticlePreview() {
	_particlePreview.stop();
	_particlePreviewNode = InvalidNodeId;
	_animationEventFrame = InvalidFrame;
	_animationEventPlaying = false;
}

scenegraph::FrameIndex SceneManager::particlePreviewEndFrame(double fps) const {
	if (!hasParticlePreview() || fps <= 0.0) {
		return 0;
	}
	const int64_t endFrame = (int64_t)_particlePreviewStart + (int64_t)ceil(ParticlePreviewDuration * fps);
	return (scenegraph::FrameIndex)core_min((int64_t)INT32_MAX, endFrame);
}

void SceneManager::updateParticlePreview(double fps) {
	if (!hasParticlePreview() || fps <= 0.0) {
		return;
	}
	const double seconds = ((double)_currentFrameIdx - _particlePreviewStart) / fps;
	if (seconds < 0 || _currentFrameIdx > particlePreviewEndFrame(fps)) {
		if (_particlePreview.running()) {
			_particlePreview.stop();
		}
		return;
	}
	constexpr double step = particle::ParticleSystem::FixedTimeStep;
	const int ticks = 1 + (int)(core_min(seconds, ParticlePreviewDuration) / step + 1e-9);
	if (!_particlePreview.running() || ticks < _particlePreviewTicks ||
		(_particlePreviewFps > 0 && fps != _particlePreviewFps)) {
		if (!_particlePreview.start(_sceneGraph, _particlePreviewStart) ||
			!_particlePreview.emit(_particlePreviewNode)) {
			stopParticlePreview();
			return;
		}
		_particlePreviewTicks = 0;
	}
	_particlePreviewFps = fps;
	while (_particlePreviewTicks < ticks) {
		const int animationOffset = (int)(_particlePreviewTicks * step * fps + 1e-9);
		const scenegraph::FrameIndex offset = core_min(animationOffset, _currentFrameIdx - _particlePreviewStart);
		_particlePreview.setSceneFrame(_particlePreviewStart + offset);
		if (!_particlePreview.update(step)) {
			stopParticlePreview();
			return;
		}
		++_particlePreviewTicks;
	}
}

void SceneManager::updateAnimationEvents(double fps, bool playing) {
	if (hasParticlePreview() || !math::isfinite(fps) || fps <= 0.0 || _playScene) {
		return;
	}
	const scenegraph::FrameIndex frame = currentFrame();
	const bool sameAnimation = _animationEventAnimation == _sceneGraph.activeAnimation() && _animationEventFps == fps;
	const bool forward = sameAnimation && _animationEventFrame != InvalidFrame && frame > _animationEventFrame;
	const bool changed = !sameAnimation || frame != _animationEventFrame;
	const bool starting = playing && !_animationEventPlaying;
	if (!changed && !starting) {
		_animationEventPlaying = playing;
		return;
	}
	const scenegraph::FrameIndex history = (scenegraph::FrameIndex)ceil(particle::ParticleSystem::MaxLifetime * fps);
	const scenegraph::FrameIndex first = core_max(0, frame - history);
	const bool replay = changed && (!forward || frame - _animationEventFrame > history);
	if (replay) {
		_particlePreview.stop();
	}
	const scenegraph::FrameIndex from = replay ? first : (forward ? _animationEventFrame + 1 : frame);
	scenegraph::FrameIndex cursor = replay ? first : (forward ? _animationEventFrame : frame);
	const auto advance = [&](scenegraph::FrameIndex target) {
		double elapsed = (target - cursor) / fps;
		while (_particlePreview.running() && elapsed > 0.0) {
			const double step = core_min(elapsed, 0.25);
			_particlePreview.update(step, false);
			elapsed -= step;
		}
		cursor = target;
	};
	for (const scenegraph::AnimationEvent &event : _sceneGraph.animationEvents(from, frame)) {
		const scenegraph::SceneGraphNode &node = _sceneGraph.node(event.nodeId);
		if (node.isParticleEmitterNode()) {
			if (!changed) {
				continue;
			}
			advance(event.frame);
			if (!_particlePreview.running()) {
				_particlePreview.start(_sceneGraph, event.frame);
			}
			_particlePreview.setSceneFrame(event.frame);
			if (!_particlePreview.emit(event.nodeId, true)) {
				Log::warn("Failed to emit animation event for node %i: %s", event.nodeId,
						  _particlePreview.error().c_str());
			}
		} else if (playing && (event.frame == frame || (!replay && forward))) {
			const scenegraph::SceneGraphNodeData *audio = scenegraph::toDataNode(&node);
			if (audio && _sceneScriptSounds.size() < MaxSceneScriptSounds) {
				if (sound::SoundHandle handle = playNodeSound(*audio, false)) {
					_sceneScriptSounds.push_back(handle);
				}
			}
		}
	}
	if (changed) {
		advance(frame);
	}
	_animationEventAnimation = _sceneGraph.activeAnimation();
	_animationEventFrame = frame;
	_animationEventFps = fps;
	_animationEventPlaying = playing;
}

void SceneManager::clearFallingPartsPreview() {
	if (!_fallingPartsScene) {
		return;
	}
	// Release renderer references before deleting the preview volumes.
	_sceneRenderer->clear();
	_sceneRenderer->update();
	_playRuntime->reset();
	_fallingPartsScene.deallocate();
	_fallingPartsSkipped = false;
}

void SceneManager::setFallingPartsEnabled(bool enabled) {
	_fallingPartsEnabled = enabled && _sceneGraph.physics().enabled() && !sceneScriptEnabled();
	if (!_fallingPartsEnabled) {
		clearFallingPartsPreview();
	}
}

void SceneManager::updateFallingPartsPreview(double nowSeconds) {
	if (_fallingPartsDirty || (_fallingPartsScene && _fallingPartsScene->activeAnimation() != _sceneGraph.activeAnimation())) {
		clearFallingPartsPreview();
		_fallingPartsDirty = false;
	}
	if (!_fallingPartsScene) {
		_fallingPartsScene = new scenegraph::SceneGraph(_sceneGraph.snapshot());
		scenegraph::ScenePhysics &physics = _fallingPartsScene->physics();
		physics.setEnabled(true);
		core::DynamicArray<int> pieces;
		// Traverse the original graph because the split adds nodes to the preview.
		for (auto iter = _sceneGraph.beginModel(); iter != _sceneGraph.end(); ++iter) {
			const scenegraph::SceneGraphNode &node = *iter;
			if (node.physicsBodyType() != scenegraph::PhysicsBodyType::Static ||
				!_sceneGraph.visibleForFrame(node, currentFrame())) {
				continue;
			}
			if (!physics.detachUnsupported(node.id(), pieces)) {
				_fallingPartsSkipped = true;
			}
		}
	}
	_fallingPartsScene->setActiveNode(_sceneGraph.activeNode());
	_playRuntime->tick(*_fallingPartsScene, deltaSeconds(), nowSeconds, currentFrame());
}

bool SceneManager::startPlay(bool approveScript) {
	if (_playScene || isLoading() || isLocked() || _lsystemRunning || _luaApi->scriptStillRunning() ||
		client().isConnected() || server().isRunning() || isPlaying() || isRecording() || _modifier->isEditActive() ||
		_modifier->hasDraft()) {
		return false;
	}
	if (_sceneGraph.hasScript() && !approveScript && !_runtime->scriptEnabled(_sceneGraph)) {
		return false;
	}
	clearFallingPartsPreview();
	_playScene = new scenegraph::SceneGraph(_sceneGraph.snapshot());
	_playFrame = currentFrame();
	_playRuntime->setScriptEnabled(*_playScene, true, _sceneFile.name);
	_playScene->physics().setEnabled(true);
	stopParticlePreview();
	stopAudioPreview();
	stopSceneScriptSounds();
	_sceneScriptParticles.stop();
	_sceneRenderer->clear();
	_sceneRenderer->update();
	return true;
}

void SceneManager::stopPlay() {
	if (!_playScene) {
		return;
	}
	_sceneScriptParticles.stop();
	stopSceneScriptSounds();
	_sceneRenderer->clear();
	_sceneRenderer->update();
	_playRuntime->reset();
	_playScene.deallocate();
}

void SceneManager::updatePlay(double nowSeconds) {
	if (!_playScene) {
		return;
	}
	updateDelta(nowSeconds);
	_soundManager->update(nowSeconds);
	updateSceneScriptSounds();
	_playRuntime->tick(*_playScene, deltaSeconds(), nowSeconds, _playFrame);
	handleSceneScriptEvents(*_playScene, *_playRuntime.get(), _playFrame, true);
	for (const auto *entry : _playRuntime->changes()) {
		const scenegraph::SceneGraphNode &node = _playScene->node(entry->key);
		if (entry->value.volume.isValid()) {
			_sceneRenderer->updateNodeRegion(node.uuid(), entry->value.volume);
		}
	}
	_playScene->updateTransforms();
	if (_sceneScriptParticles.running()) {
		_sceneScriptParticles.update(deltaSeconds(), false);
	}
	_sceneRenderer->update();
}

void SceneManager::renderPlay(voxelrender::RenderContext &context, const video::Camera &camera) {
	_ambientSounds.update(*_soundManager, *_playScene, _playFrame, camera.eye());
	context.sceneGraph = _playScene;
	context.frame = _playFrame;
	context.gameView = true;
	context.markLocked = false;
	context.beginFrame();
	_sceneRenderer->renderScene(context, camera);
	context.resolveMultisampling();
	context.renderDecals(camera);
	_sceneRenderer->renderParticles(context, camera, _sceneScriptParticles.particles());
	context.applyBloom();
	context.beginOverlays();
	context.endFrame();
}

bool SceneManager::update(double nowSeconds) {
	core_trace_scoped(SceneManagerUpdate);
	if (_lsystemRunning) {
		stepLSystem();
	}
	updateDelta(nowSeconds);
	_server.update(nowSeconds);
	_client.update(nowSeconds);
	_soundManager->update(nowSeconds);
	if (_audioPreview) {
		const scenegraph::SceneGraphNodeData *clip = scenegraph::toDataNode(sceneGraphNodeByUUID(_audioPreviewNode));
		if (!clip || !_soundManager->isSoundPlaying(_audioPreview) ||
			!_soundManager->setSoundParameters(_audioPreview, clip->audioVolume(), clip->audioPitch())) {
			stopAudioPreview();
		}
	}
	_player.update(deltaSeconds());
	bool loadedNewScene = false;
	if (_loadingFuture.ready()) {
		SceneLoadResult result = _loadingFuture.get();
		_loadingFuture = {};
		if (!result.file.empty() && loadSceneGraph(core::move(result.graph))) {
			_sceneFile = core::move(result.file);
			core::getVar(cfg::UIFileDialogLastFile)->setVal(_sceneFile.name);
			loadedNewScene = true;
		}
		_loadingProgress.reset();
	}

	updateSceneJob();

	const voxelgenerator::ScriptState state = _luaApi->update(nowSeconds);
	if (state == voxelgenerator::ScriptState::Error) {
		_runtime->invalidateScriptApproval(_sceneGraph);
		_sceneGraph.unregisterListener(&_luaApiListener);
		_mementoHandler->endGroup();
	} else if (state == voxelgenerator::ScriptState::Finished) {
		finishScript();
	}
	updateSceneScriptSounds();
	if (_fallingPartsEnabled && (!_sceneGraph.physics().enabled() || sceneScriptEnabled())) {
		setFallingPartsEnabled(false);
	}
	const bool canSimulate = canRunSceneScript() && !isLocked() && state != voxelgenerator::ScriptState::Running &&
							 !_lsystemRunning && !_modifier->isEditActive() && !_modifier->hasDraft();
	if (_fallingPartsEnabled && canSimulate && !_playScene) {
		updateFallingPartsPreview(nowSeconds);
	} else if ((_sceneGraph.physics().enabled() || sceneScriptEnabled()) && canSimulate) {
		_runtime->tick(_sceneGraph, deltaSeconds(), nowSeconds, currentFrame());
		handleSceneScriptEvents(_sceneGraph, *_runtime.get(), currentFrame());
		if (_sceneGraph.dirty()) {
			markDirty();
			_sceneGraph.markClean();
		}
		const auto &changes = _runtime->changes();
		if (!changes.empty()) {
			memento::ScopedMementoGroup group(*_mementoHandler, "scene script");
			for (const auto &entry : changes) {
				scenegraph::SceneGraphNode &node = _sceneGraph.node(entry->key);
				const auto &change = entry->value;
				if (change.added) {
					const auto parentChange = changes.find(_sceneGraph.parentId(node));
					if (parentChange == changes.end() || !parentChange->value.added) {
						onNewNodeAdded(node.id());
					}
					continue;
				}
				if (change.animations) {
					_mementoHandler->markAnimationAdded(_sceneGraph, _sceneGraph.activeAnimation());
					markDirty();
				}
				if (change.palette) {
					_mementoHandler->markPaletteChange(_sceneGraph, node);
					markDirty();
				}
				if (change.volume.isValid()) {
					modified(node.id(), change.volume);
				}
				if (change.properties) {
					_mementoHandler->markNodePropertyChange(_sceneGraph, node);
					markDirty();
				}
				if (change.transform) {
					_mementoHandler->markKeyFramesChange(_sceneGraph, node);
					markDirty();
				}
			}
		}
	}
	video::Camera *camera = activeCamera();
	scenegraph::FrameIndex frameIdx = currentFrame();
	// TODO: Set to InvalidFrameIndex if transforms should not get applied
	_camMovement->update(_nowSeconds, camera, previewScene(), frameIdx);
	_modifier->update(nowSeconds, camera);

	_sceneGraph.updateTransforms();
	if (_sceneScriptParticles.running()) {
		_sceneScriptParticles.update(deltaSeconds(), false);
	}
	updateDirtyRendererStates();

	// Resolve pending edit-session or draft work before mesh extraction so the
	// renderer does not read a volume that is about to change.
	_modifier->flushPendingBrushChanges();

	_sceneRenderer->update();
	setGridResolution(parseGridResolution(_gridSize->strVal()));
	for (int i = 0; i < lengthof(DIRECTIONS); ++i) {
		if (!_move[i].pressed()) {
			continue;
		}
		_move[i].execute(nowSeconds, 0.125, [&] () {
			const Direction& dir = DIRECTIONS[i];
			moveCursor(dir.x, dir.y, dir.z);
		});
	}
	_toggleNodeAdd.executeToggle([&]() {
		toggleAddNodeMode();
	});
	if (_zoomIn.pressed()) {
		_zoomIn.execute(nowSeconds, 0.02, [&] () {
			if (_camera != nullptr) {
				_camMovement->zoom(*_camera, 1.0f);
			}
		});
	} else if (_zoomOut.pressed()) {
		_zoomOut.execute(nowSeconds, 0.02, [&] () {
			if (_camera != nullptr) {
				_camMovement->zoom(*_camera, -1.0f);
			}
		});
	}
	if (_pan.pressed() && _camera != nullptr) {
		_pan.execute(nowSeconds, 0.0, [&] () {
			_camMovement->pan(*_camera, _mouseCursorDelta.x, _mouseCursorDelta.y);
		});
	}
	if (_rotate.pressed() && _camera != nullptr && !_fixedCamera) {
		_rotate.execute(nowSeconds, 0.0, [&] () {
			_camMovement->rotate(*_camera, (float)_mouseCursorDelta.x, (float)_mouseCursorDelta.y);
		});
	} else if (_mouseLookActive && _camera != nullptr && !_fixedCamera) {
		_camMovement->rotate(*_camera, (float)_mouseCursorDelta.x, (float)_mouseCursorDelta.y);
	}

	animateFrames(nowSeconds);
	autosave();
	return loadedNewScene;
}

void SceneManager::shutdown() {
	stopPlay();
	clearFallingPartsPreview();
	stopParticlePreview();
	if (_initialized > 0) {
		--_initialized;
	}
	if (_initialized != 0) {
		return;
	}

	if (_loadingFuture.valid()) {
		_loadingFuture.wait();
		_loadingFuture = {};
		_loadingProgress.reset();
	}
	if (_sceneJobFuture.valid()) {
		_sceneJobProgress.cancel();
		_sceneJobFuture.wait();
		_sceneJobFuture = {};
		_sceneJobQueue.clear();
		_sceneJobType = SceneJobType::None;
		_sceneJobText.clear();
		_sceneJobProgress.reset();
	}

	autosave();

	_luaApi->shutdown();

	_modifier->cancelDraft();
	_sceneRenderer->shutdown();
	if (_sceneGraph.isRegistered(&_luaApiListener)) {
		Log::error("Lua api listener still registered");
		_sceneGraph.unregisterListener(&_luaApiListener);
	}
	_selectionRegionCache.invalidate();
	_runtime->reset();
	_sceneGraph.clear();

	_camMovement->shutdown();
	_modifier->shutdown();
	_mementoHandler->unregisterListener(&_client);
	_mementoHandler->unregisterListener(&_recorder);
	_mementoHandler->shutdown();
	_recorder.stopRecording();
	_player.stopPlayback();
	_server.shutdown();
	_client.shutdown();
	stopAudioPreview();
	stopSceneScriptSounds();
	_sceneScriptParticles.stop();
	_soundManager->freeSound(_chatSound);
	_chatSound = nullptr;
	_soundManager->shutdown();

	command::Command::unregisterActionButton("zoom_in");
	command::Command::unregisterActionButton("zoom_out");
	command::Command::unregisterActionButton("camera_rotate");
	command::Command::unregisterActionButton("camera_pan");
	command::Command::unregisterActionButton("addnode_mode");
	command::Command::unregisterActionButton("createreference");
}

void SceneManager::lsystemAbort() {
	if (isLocked()) {
		return;
	}
	if (_lsystemRunning) {
		_mementoHandler->endGroup();
		_lsystemRunning = false;
	}
	_lsystem->execState = {};
	_lsystem->nodeId = InvalidNodeId;
}

void SceneManager::lsystem(const voxelgenerator::lsystem::LSystemConfig &conf) {
	if (isLocked()) {
		return;
	}
	lsystemAbort();
	_lsystem->config = conf;
	_lsystem->nodeId = activeNode();
	voxel::RawVolume *v = volume(_lsystem->nodeId);
	if (v == nullptr) {
		return;
	}
	_lsystem->voxel = _modifier->cursorVoxel();
	_mementoHandler->beginGroup("LSystem generation");
	const voxel::Region needed = voxelgenerator::lsystem::evaluateRegion(_lsystem->config, _lsystem->voxel);
	if (needed.isValid() && !v->region().containsRegion(needed)) {
		voxel::Region expanded = v->region();
		expanded.accumulate(needed);
		nodeResize(_lsystem->nodeId, expanded);
		v = volume(_lsystem->nodeId);
		if (v == nullptr) {
			_lsystemRunning = false;
			_mementoHandler->endGroup();
			return;
		}
	}
	voxelgenerator::lsystem::prepareState(_lsystem->config, _lsystem->state);
	_lsystemRunning = true;
}

void SceneManager::stepLSystem() {
	if (!_lsystemRunning) {
		return;
	}
	voxel::RawVolume *v = volume(_lsystem->nodeId);
	if (v == nullptr) {
		_lsystemRunning = false;
		_mementoHandler->endGroup();
		return;
	}
	voxel::RawVolumeWrapper wrapper = _modifier->createRawVolumeWrapper(v);
	if (!voxelgenerator::lsystem::step(wrapper, _lsystem->voxel, _lsystem->state, _lsystem->execState)) {
		_lsystemRunning = false;
		_mementoHandler->endGroup();
	}
	modified(_lsystem->nodeId, wrapper.dirtyRegion());
}

float SceneManager::lsystemProgress() const {
	if (!_lsystemRunning || _lsystem->state.sentence.empty()) {
		return 0.0f;
	}
	return (float)_lsystem->execState.index / (float)_lsystem->state.sentence.size();
}

void SceneManager::setReferencePosition(const math::Vec3i& pos) {
	_modifier->setReferencePosition(pos);
}

void SceneManager::moveCursor(int x, int y, int z) {
	math::Vec3i p = cursorPosition();
	const math::Vec3i &res = _modifier->gridResolution();
	p.x += x * res.x;
	p.y += y * res.y;
	p.z += z * res.z;
	setCursorPosition(p, _modifier->cursorFace(), true);
	_traceViaMouse = false;
	if (const voxel::RawVolume *v = activeVolume()) {
		const voxel::Voxel &voxel = v->voxel(cursorPosition());
		_modifier->setHitCursorVoxel(voxel);
	}
}

void SceneManager::setCursorPosition(math::Vec3i pos, voxel::FaceNames hitFace, bool force) {
	const voxel::RawVolume* v = activeVolume();
	if (v == nullptr) {
		return;
	}

	const math::Vec3i &res = _modifier->gridResolution();
	const voxel::Region& region = v->region();
	const math::Vec3i& mins = region.getLowerCorner();
	const math::Vec3i delta = pos - mins;
	if (res.x > 0 && delta.x % res.x != 0) {
		pos.x = mins.x + (delta.x / res.x) * res.x;
	}
	if (res.y > 0 && delta.y % res.y != 0) {
		pos.y = mins.y + (delta.y / res.y) * res.y;
	}
	if (res.z > 0 && delta.z % res.z != 0) {
		pos.z = mins.z + (delta.z / res.z) * res.z;
	}

	const math::Axis lockedAxis = _modifier->lockedAxis();

	// make a copy here - no reference - otherwise the comparison below won't
	// do anything else than comparing the same values.
	const math::Vec3i oldCursorPos = cursorPosition();
	if (!force) {
		if ((lockedAxis & math::Axis::X) != math::Axis::None) {
			pos.x = oldCursorPos.x;
		}
		if ((lockedAxis & math::Axis::Y) != math::Axis::None) {
			pos.y = oldCursorPos.y;
		}
		if ((lockedAxis & math::Axis::Z) != math::Axis::None) {
			pos.z = oldCursorPos.z;
		}
	}

	if (!region.containsPoint(pos)) {
		pos = region.moveInto(pos.x, pos.y, pos.z);
	}
	_modifier->setCursorPosition(pos, hitFace);
	if (oldCursorPos == pos) {
		return;
	}

}

void SceneManager::updateDirtyRendererStates() {
}

bool SceneManager::trace(bool sceneMode, bool force) {
	// Modifier shortcuts must retrace in the same coordinate space as the viewport.
	return trace(sceneMode, force, _lastTraceInvModel);
}

bool SceneManager::trace(bool sceneMode, bool force, const math::Mat4f &invModel) {
	if (_modifier->isLocked()) {
		return false;
	}
	if (sceneMode) {
		return true;
	}
	if (_rotate.pressed()) {
		return false;
	}

	return mouseRayTrace(force, invModel);
}

int SceneManager::traceScene(const math::Ray &ray, float maxDistance, bool skipActiveNode, bool modelsOnly) const {
	const int previousNodeId = activeNode();
	const bool hideInactive = core::getVar(cfg::VoxEditHideInactive)->boolVal();
	int nodeId = InvalidNodeId;
	core_trace_scoped(EditorSceneOnProcessUpdateRay);
	float intersectDist = maxDistance;
	for (auto entry : _sceneGraph.nodes()) {
		const scenegraph::SceneGraphNode &node = entry->second;
		if (skipActiveNode && previousNodeId == node.id()) {
			continue;
		}
		float distance = 0.0f;
		bool hit = false;
		if (node.isAnyModelNode()) {
			if (!node.visible() || !_sceneRenderer->isVisible(node.uuid(), false)) {
				continue;
			}
			hit = _sceneGraph.sceneOBB(node, _currentFrameIdx).intersect(ray.origin, ray.direction, distance);
		} else if (!modelsOnly && (node.isLightNode() || node.isDataNode() || node.isCameraNode())) {
			if ((hideInactive && !node.isCameraNode() && node.id() != previousNodeId) ||
				!_sceneGraph.visibleForFrame(node, _currentFrameIdx)) {
				continue;
			}
			const math::Vec3f position(_sceneGraph.worldMatrix(node, _currentFrameIdx)[3]);
			if (!math::all(math::isfinite(position))) {
				continue;
			}
			const math::OBBF marker(position - math::Vec3f(1.0f, 1.65f, 1.0f), position + math::Vec3f(1.0f));
			hit = marker.intersect(ray.origin, ray.direction, distance);
		}
		if (hit && distance < intersectDist) {
			intersectDist = distance;
			nodeId = node.id();
		}
	}
	Log::debug("Hovered node: %i", nodeId);
	return nodeId;
}

ModelPlacement SceneManager::modelPlacement(const math::Ray &ray, float maxDistance, bool sceneMode,
											bool applyTransforms, const voxel::Region &bounds) const {
	const math::Vec3f half = math::Vec3f(bounds.getDimensionsInVoxels()) * 0.5f;
	const ModelPlacement fallback{activeNode(), math::Vec3f(referencePosition()) - math::floor(half)};
	const int parent = sceneMode ? traceScene(ray, maxDistance, false, true) : activeNode();
	const scenegraph::SceneGraphNode *node = sceneGraphNode(parent);
	if (!node || !node->isAnyModelNode()) {
		return fallback;
	}
	math::Mat4f inv;
	if (!scenegraph::inverseCollisionTransform(_sceneGraph.worldMatrix(*node, _currentFrameIdx, applyTransforms), inv)) {
		return fallback;
	}
	// Child transforms are relative to the parent pivot. The ray hits voxel coordinates.
	const math::Vec3f pivot = node->pivot() * math::Vec3f(_sceneGraph.resolveRegion(*node).getDimensionsInVoxels());
	math::Vec3f point;
	math::Vec3f normal;
	if (sceneMode) {
		const scenegraph::ObbFaceHit hit = scenegraph::traceObbFace(_sceneGraph.sceneOBB(*node, _currentFrameIdx), ray);
		if (hit.face == voxel::FaceNames::Max) {
			return fallback;
		}
		point = math::Vec3f(inv * math::Vec4f(hit.hitPoint, 1.0f));
		normal = voxel::faceNormal(hit.face);
	} else {
		const voxel::RawVolume *volume = _sceneRenderer->volumeForNode(*node);
		if (!volume || !node->visible()) {
			return fallback;
		}
		const math::Vec3f origin(inv * math::Vec4f(ray.origin, 1.0f));
		const math::Vec3f delta(inv * math::Vec4f(ray.direction * maxDistance, 0.0f));
		const voxelutil::RaycastResult hit = voxelutil::raycastWithDirection(volume, origin, delta,
			[](voxel::RawVolume::Sampler &s) { return voxel::isAir(s.voxel().getMaterial()); });
		if (!hit.isInterrupted() || hit.isSolidStart()) {
			return fallback;
		}
		point = origin + delta * hit.fract;
		normal = math::Vec3f(hit.normal);
	}
	return {parent, math::round(point + normal * half - bounds.calcCenterf()) - pivot};
}

void SceneManager::updateCursor() {
	voxel::FaceNames hitFace = _result->hitFace;
	if (_modifier->modifierTypeRequiresExistingVoxel()) {
		if (_result->didHit) {
			setCursorPosition(_result->hitVoxel, hitFace);
		} else if (_result->validPreviousPosition) {
			setCursorPosition(_result->previousPosition, hitFace);
		}
	} else if (_result->validPreviousPosition) {
		setCursorPosition(_result->previousPosition, hitFace);
	} else if (_result->didHit) {
		setCursorPosition(_result->hitVoxel, hitFace);
	}

	const voxel::RawVolume *v = activeVolume();
	if (_result->didHit && v != nullptr) {
		_modifier->setHitCursorVoxel(v->voxel(_result->hitVoxel));
	} else {
		_modifier->setHitCursorVoxel(voxel::Voxel());
	}
	if (v) {
		_modifier->setVoxelAtCursor(v->voxel(_modifier->cursorPosition()));
	}
}

bool SceneManager::mouseRayTrace(bool force, const math::Mat4f &invModel) {
	// mouse tracing is disabled - e.g. because the voxel cursor was moved by keyboard
	// shortcuts. In this case the execution of the modifier would result in a
	// re-execution of the trace. And that would move the voxel cursor to the mouse pos
	if (!_traceViaMouse) {
		return false;
	}
	// if the trace is not forced, and the mouse cursor position did not change, don't
	// re-execute the trace.
	if (_lastRaytraceX == _mouseCursor.x && _lastRaytraceY == _mouseCursor.y && !force) {
		return false;
	}
	const video::Camera *camera = activeCamera();
	if (camera == nullptr) {
		return false;
	}
	const int nodeId = activeNode();
	const scenegraph::SceneGraphNode *node = sceneGraphNode(nodeId);
	if (node == nullptr) {
		return false;
	}
	const voxel::RawVolume* v = _sceneRenderer->volumeForNode(*node);
	if (v == nullptr) {
		return false;
	}
	math::Ray ray = camera->mouseRay(_mouseCursor);
	_lastTraceInvModel = invModel;
	ray.origin = math::Vec3f(invModel * math::Vec4f(ray.origin, 1.0f));
	ray.direction = math::normalize(math::Vec3f(invModel * math::Vec4f(ray.direction, 0.0f)));
	const float rayLength = camera->farPlane();

	const math::Vec3f& dirWithLength = ray.direction * rayLength;
	static constexpr voxel::Voxel air;

	Log::trace("Execute new trace for %i:%i (%i:%i)",
			_mouseCursor.x, _mouseCursor.y, _lastRaytraceX, _lastRaytraceY);

	core_trace_scoped(EditorSceneOnProcessUpdateRay);
	_lastRaytraceX = _mouseCursor.x;
	_lastRaytraceY = _mouseCursor.y;

	if (const Brush *brush = _modifier->currentBrush()) {
		math::Vec3i position;
		if (brush->projectCursor(ray, position)) {
			setCursorPosition(position, _modifier->cursorFace());
			_modifier->setVoxelAtCursor(v->voxel(_modifier->cursorPosition()));
			return true;
		}
	}

	*_result = {};
	_result->direction = ray.direction;

	const math::Axis lockedAxis = _modifier->lockedAxis();
	// TODO: we could optionally limit the raycast to the selection

	const float offset = voxelutil::RaycastOffset;
	voxelutil::raycastWithEndpoints(v, ray.origin - offset, ray.origin + dirWithLength - offset, [&] (voxel::RawVolume::Sampler& sampler) {
		if (!_result->firstValidPosition && sampler.currentPositionValid()) {
			_result->firstPosition = sampler.position();
			_result->firstValidPosition = true;
		}

		if (!sampler.voxel().isSameType(air)) {
			_result->didHit = true;
			_result->hitVoxel = sampler.position();
			_result->hitFace = voxelutil::raycastFaceDetection(ray.origin, ray.direction, _result->hitVoxel, 0.0f, 1.0f).face;
			Log::debug("Raycast face hit: %i", (int)_result->hitFace);
			return false;
		}
		if (sampler.currentPositionValid()) {
			// while having an axis locked, we should end the trace if the ray leaves the
			// locked plane - but allow the ray to arrive at and travel along the plane so
			// that side faces of voxels on the plane can be selected
			if (lockedAxis != math::Axis::None && _result->validPreviousPosition) {
				const math::Vec3i& cursorPos = cursorPosition();
				bool currOnPlane = false;
				bool prevOnPlane = false;
				if ((lockedAxis & math::Axis::X) != math::Axis::None) {
					currOnPlane |= sampler.position()[0] == cursorPos[0];
					prevOnPlane |= _result->previousPosition[0] == cursorPos[0];
				}
				if ((lockedAxis & math::Axis::Y) != math::Axis::None) {
					currOnPlane |= sampler.position()[1] == cursorPos[1];
					prevOnPlane |= _result->previousPosition[1] == cursorPos[1];
				}
				if ((lockedAxis & math::Axis::Z) != math::Axis::None) {
					currOnPlane |= sampler.position()[2] == cursorPos[2];
					prevOnPlane |= _result->previousPosition[2] == cursorPos[2];
				}
				if (prevOnPlane && !currOnPlane) {
					// ray is leaving the locked plane - stop the trace and use the
					// last on-plane position that is already in _result->previousPosition.
					// use the locked axis to determine the face - the ray approaches the
					// plane from one side, so the face is the plane surface facing the ray
					if ((lockedAxis & math::Axis::X) != math::Axis::None) {
						_result->hitFace = ray.direction.x > 0.0f ? voxel::FaceNames::NegativeX : voxel::FaceNames::PositiveX;
					} else if ((lockedAxis & math::Axis::Y) != math::Axis::None) {
						_result->hitFace = ray.direction.y > 0.0f ? voxel::FaceNames::NegativeY : voxel::FaceNames::PositiveY;
					} else if ((lockedAxis & math::Axis::Z) != math::Axis::None) {
						_result->hitFace = ray.direction.z > 0.0f ? voxel::FaceNames::NegativeZ : voxel::FaceNames::PositiveZ;
					}
					return false;
				}
			}

			_result->validPreviousPosition = true;
			_result->previousPosition = sampler.position();
		} else if (_result->firstValidPosition && !_result->firstInvalidPosition) {
			_result->firstInvalidPosition = true;
			_result->hitVoxel = sampler.position();
			return false;
		}
		return true;
	});

	if (_result->firstInvalidPosition) {
		if (lockedAxis != math::Axis::None && !_result->didHit) {
			// ray exited the volume while on the locked plane without hitting a solid voxel
			if ((lockedAxis & math::Axis::X) != math::Axis::None) {
				_result->hitFace = ray.direction.x > 0.0f ? voxel::FaceNames::NegativeX : voxel::FaceNames::PositiveX;
			} else if ((lockedAxis & math::Axis::Y) != math::Axis::None) {
				_result->hitFace = ray.direction.y > 0.0f ? voxel::FaceNames::NegativeY : voxel::FaceNames::PositiveY;
			} else if ((lockedAxis & math::Axis::Z) != math::Axis::None) {
				_result->hitFace = ray.direction.z > 0.0f ? voxel::FaceNames::NegativeZ : voxel::FaceNames::PositiveZ;
			}
		} else {
			_result->hitFace = voxelutil::raycastFaceDetection(ray.origin, ray.direction, _result->hitVoxel, 0.0f, 1.0f).face;
		}
		Log::debug("Raycast face hit: %i", (int)_result->hitFace);
	}

	updateCursor();

	return true;
}

bool SceneManager::nodeUpdatePivot(scenegraph::SceneGraphNode &node, const math::Vec3f &pivot) {
	beforeSceneMutation();
	nodeSetPivot(node, pivot);
	_sceneGraph.updateTransforms(_transformUpdateChildren->boolVal());
	markDirty();
	_mementoHandler->markKeyFramesChange(_sceneGraph, node);
	return true;
}

bool SceneManager::nodeGroupUpdatePivot(const math::Vec3f &pivot) {
	if (isLocked()) {
		return false;
	}
	nodeForeachGroup([&](scenegraph::SceneGraphNode &node) {
		nodeUpdatePivot(node, pivot);
	});
	return true;
}

bool SceneManager::nodeUpdatePivot(int nodeId, const math::Vec3f &pivot) {
	beforeSceneMutation();
	if (isLocked()) {
		return false;
	}
	if (scenegraph::SceneGraphNode *node = sceneGraphNode(nodeId)) {
		return nodeUpdatePivot(*node, pivot);
	}
	return false;
}

bool SceneManager::nodeUpdateKeyFrameInterpolation(scenegraph::SceneGraphNode &node,
												   scenegraph::KeyFrameIndex keyFrameIdx,
												   scenegraph::InterpolationType interpolation) {
	beforeSceneMutation();
	if (node.keyFrames()->size() <= (size_t)keyFrameIdx) {
		Log::warn("Keyframe %i does not exist", (int)keyFrameIdx);
		return false;
	}
	node.keyFrame(keyFrameIdx).interpolation = interpolation;
	_sceneGraph.markKeyFramesDirty(node.id());
	_mementoHandler->markKeyFramesChange(_sceneGraph, node);
	markDirty();
	return true;
}

bool SceneManager::nodeUpdateKeyFrameInterpolation(int nodeId, scenegraph::KeyFrameIndex keyFrameIdx, scenegraph::InterpolationType interpolation) {
	beforeSceneMutation();
	if (isLocked()) {
		return false;
	}
	if (nodeId == InvalidNodeId) {
		return false;
	}
	if (scenegraph::SceneGraphNode *node = sceneGraphNode(nodeId)) {
		return nodeUpdateKeyFrameInterpolation(*node, keyFrameIdx, interpolation);
	}
	return false;
}

bool SceneManager::nodeTransformMirror(scenegraph::SceneGraphNode &node, scenegraph::KeyFrameIndex keyFrameIdx,
									   math::Axis axis) {
	beforeSceneMutation();
	if (keyFrameIdx == InvalidKeyFrame) {
		scenegraph::FrameIndex frameIdx = currentFrame();
		keyFrameIdx = node.keyFrameForFrame(frameIdx);
	}
	scenegraph::SceneGraphKeyFrame &keyFrame = node.keyFrame(keyFrameIdx);
	scenegraph::SceneGraphTransform &transform = keyFrame.transform();
	if (axis == math::Axis::X) {
		transform.mirrorX();
	} else if ((axis & (math::Axis::X | math::Axis::Z)) == (math::Axis::X | math::Axis::Z)) {
		transform.mirrorXZ();
	} else if ((axis & (math::Axis::X | math::Axis::Y | math::Axis::Z)) ==
			   (math::Axis::X | math::Axis::Y | math::Axis::Z)) {
		transform.mirrorXYZ();
	} else {
		return false;
	}
	if (transform.dirty()) {
		transform.update(_sceneGraph, node, keyFrame.frameIdx, _transformUpdateChildren->boolVal());
		nodeKeyFramesChanged(node);
	}
	return true;
}

bool SceneManager::nodeTransformMirror(int nodeId, scenegraph::KeyFrameIndex keyFrameIdx, math::Axis axis) {
	beforeSceneMutation();
	if (isLocked()) {
		return false;
	}
	if (scenegraph::SceneGraphNode *node = sceneGraphNode(nodeId)) {
		return nodeTransformMirror(*node, keyFrameIdx, axis);
	}
	return false;
}

bool SceneManager::nodeGroupUpdateTransform(const math::Vec3f &angles, const math::Vec3f &scale, const math::Vec3f &translation,
											scenegraph::FrameIndex frameIdx, bool local) {
	if (isLocked()) {
		return false;
	}
	nodeForeachGroup([&](scenegraph::SceneGraphNode &node) {
		const scenegraph::KeyFrameIndex keyFrameIdx = node.keyFrameForFrame(frameIdx);
		if (keyFrameIdx != InvalidKeyFrame) {
			nodeUpdateTransform(node, angles, scale, translation, keyFrameIdx, local);
		}
	});
	return true;
}

void SceneManager::nodeUpdatePartialVolume(scenegraph::SceneGraphNode &node, const voxel::RawVolume &volume) {
	beforeSceneMutation();
	if (isLocked()) {
		return;
	}
	if (!node.isAnyModelNode()) {
		return;
	}
	if (voxel::RawVolume *v = node.volume()) {
		v->copyInto(volume);
		modified(node.id(), volume.region());
	}
}

bool SceneManager::nodeUpdateTransform(int nodeId, const math::Vec3f &angles, const math::Vec3f &scale, const math::Vec3f &translation,
							 scenegraph::KeyFrameIndex keyFrameIdx, bool local) {
	beforeSceneMutation();
	if (isLocked()) {
		return false;
	}
	if (scenegraph::SceneGraphNode *node = sceneGraphNode(nodeId)) {
		return nodeUpdateTransform(*node, angles, scale, translation, keyFrameIdx, local);
	}
	return false;
}

bool SceneManager::nodeUpdateTransform(int nodeId, const math::Mat4f &matrix,
									   scenegraph::KeyFrameIndex keyFrameIdx, bool local) {
	beforeSceneMutation();
	if (scenegraph::SceneGraphNode *node = sceneGraphNode(nodeId)) {
		return nodeUpdateTransform(*node, matrix, keyFrameIdx, local);
	}
	return false;
}

void SceneManager::nodeGroupResetTransform(scenegraph::KeyFrameIndex keyFrameIdx) {
	if (isLocked()) {
		return;
	}
	nodeForeachGroup([&](scenegraph::SceneGraphNode &node) {
		nodeResetTransform(node, keyFrameIdx);
	});
}

bool SceneManager::nodeResetTransform(int nodeId, scenegraph::KeyFrameIndex keyFrameIdx) {
	beforeSceneMutation();
	if (isLocked()) {
		return false;
	}
	if (scenegraph::SceneGraphNode *node = sceneGraphNode(nodeId)) {
		return nodeResetTransform(*node, keyFrameIdx);
	}
	return false;
}

bool SceneManager::nodeAddKeyframe(scenegraph::SceneGraphNode &node, scenegraph::FrameIndex frameIdx) {
	beforeSceneMutation();
	const float ikInfluence = node.hasIKConstraint() ? scenegraph::IKSolver::influence(node, frameIdx) : 1.0f;
	const scenegraph::KeyFrameIndex newKeyFrameIdx = node.addKeyFrame(frameIdx);
	if (newKeyFrameIdx == InvalidKeyFrame) {
		Log::warn("Failed to add keyframe for frame %i", (int)frameIdx);
		return false;
	}
	Log::debug("node has %i keyframes", (int)node.keyFrames()->size());
	for (const auto& kf : *node.keyFrames()) {
		Log::debug("- keyframe %i", (int)kf.frameIdx);
	}
	if (newKeyFrameIdx > 0) {
		scenegraph::SceneGraphTransform copyFromTransform;
		if (node.isCameraNode() && activeCamera() != nullptr) {
			Log::debug("New keyframe for camera node %i at frame %i", node.id(), (int)frameIdx);
			if (video::Camera* camera = activeCamera()) {
				copyFromTransform.setWorldTranslation(camera->eye());
				copyFromTransform.setWorldOrientation(camera->quaternion());
			}
		} else {
			scenegraph::KeyFrameIndex copyFromKeyFrameIdx = node.previousKeyFrameForFrame(frameIdx);
			core_assert(copyFromKeyFrameIdx != newKeyFrameIdx);
			copyFromTransform = node.keyFrame(copyFromKeyFrameIdx).transform();
			Log::debug("Assign transform from key frame %d to frame %d", (int)copyFromKeyFrameIdx, (int)frameIdx);
		}
		scenegraph::SceneGraphKeyFrame &copyToKeyFrame = node.keyFrame(newKeyFrameIdx);
		copyToKeyFrame.ikInfluence = ikInfluence;
		copyToKeyFrame.setTransform(copyFromTransform);
		_sceneGraph.updateTransforms();
		core_assert_msg(copyToKeyFrame.frameIdx == frameIdx, "Expected frame idx %d, got %d", (int)frameIdx, (int)copyToKeyFrame.frameIdx);
		_mementoHandler->markKeyFramesChange(_sceneGraph, node);
		markDirty();
		return true;
	}
	return false;
}

void SceneManager::nodeGroupAddKeyFrame(scenegraph::FrameIndex frameIdx) {
	if (isLocked()) {
		return;
	}
	nodeForeachGroup([&](scenegraph::SceneGraphNode &node) {
		nodeAddKeyframe(node, frameIdx);
	});
}

bool SceneManager::nodeAddKeyFrame(int nodeId, scenegraph::FrameIndex frameIdx) {
	beforeSceneMutation();
	if (isLocked()) {
		return false;
	}
	if (scenegraph::SceneGraphNode *node = sceneGraphNode(nodeId)) {
		return nodeAddKeyframe(*node, frameIdx);
	}
	return false;
}

bool SceneManager::nodeMoveKeyFrame(scenegraph::SceneGraphNode &node, scenegraph::FrameIndex fromFrameIdx,
									scenegraph::FrameIndex toFrameIdx) {
	beforeSceneMutation();
	if (!node.moveKeyFrame(fromFrameIdx, toFrameIdx)) {
		return false;
	}
	nodeKeyFramesChanged(node);
	return true;
}

bool SceneManager::nodeMoveKeyFrame(int nodeId, scenegraph::FrameIndex fromFrameIdx,
									scenegraph::FrameIndex toFrameIdx) {
	beforeSceneMutation();
	if (isLocked()) {
		return false;
	}
	if (scenegraph::SceneGraphNode *node = sceneGraphNode(nodeId)) {
		return nodeMoveKeyFrame(*node, fromFrameIdx, toFrameIdx);
	}
	return false;
}

bool SceneManager::nodeKeyFramesChanged(int nodeId) {
	beforeSceneMutation();
	if (isLocked()) {
		return false;
	}
	if (scenegraph::SceneGraphNode *node = sceneGraphNode(nodeId)) {
		nodeKeyFramesChanged(*node);
		return true;
	}
	return false;
}

bool SceneManager::nodeAllAddKeyFrames(scenegraph::FrameIndex frameIdx) {
	if (isLocked()) {
		return false;
	}
	for (auto iter = sceneGraph().beginAllModels(); iter != sceneGraph().end(); ++iter) {
		scenegraph::SceneGraphNode &node = *iter;
		if (!node.hasKeyFrame(frameIdx)) {
			nodeAddKeyframe(node, frameIdx);
		}
	}
	return true;
}

void SceneManager::nodeGroupRemoveKeyFrame(scenegraph::FrameIndex frameIdx) {
	if (isLocked()) {
		return;
	}
	nodeForeachGroup([&](scenegraph::SceneGraphNode &node) {
		nodeRemoveKeyFrame(node, frameIdx);
	});
}

bool SceneManager::nodeRemoveKeyFrame(int nodeId, scenegraph::FrameIndex frameIdx) {
	beforeSceneMutation();
	if (isLocked()) {
		return false;
	}
	if (scenegraph::SceneGraphNode *node = sceneGraphNode(nodeId)) {
		return nodeRemoveKeyFrame(*node, frameIdx);
	}
	return false;
}

bool SceneManager::nodeRemoveKeyFrameByIndex(int nodeId, scenegraph::KeyFrameIndex keyFrameIdx) {
	beforeSceneMutation();
	if (isLocked()) {
		return false;
	}
	if (scenegraph::SceneGraphNode *node = sceneGraphNode(nodeId)) {
		return nodeRemoveKeyFrameByIndex(*node, keyFrameIdx);
	}
	return false;
}

bool SceneManager::nodeRemoveKeyFrame(scenegraph::SceneGraphNode &node, scenegraph::FrameIndex frameIdx) {
	beforeSceneMutation();
	if (node.removeKeyFrame(frameIdx)) {
		nodeKeyFramesChanged(node);
		return true;
	}
	return false;
}

bool SceneManager::nodeRemoveKeyFrameByIndex(scenegraph::SceneGraphNode &node, scenegraph::KeyFrameIndex keyFrameIdx) {
	beforeSceneMutation();
	if (node.removeKeyFrameByIndex(keyFrameIdx)) {
		nodeKeyFramesChanged(node);
		return true;
	}
	return false;
}

void SceneManager::nodeKeyFramesChanged(scenegraph::SceneGraphNode &node) {
	beforeSceneMutation();
	_sceneGraph.markKeyFramesDirty(node.id());
	_mementoHandler->markKeyFramesChange(_sceneGraph, node);
	markDirty();
}

bool SceneManager::nodeShiftAllKeyframes(scenegraph::SceneGraphNode &node, const math::Vec3f &shift) {
	beforeSceneMutation();
	if (node.keyFrames() == nullptr) {
		return false;
	}
	for (auto &kf : *node.keyFrames()) {
		scenegraph::SceneGraphTransform &transform = kf.transform();
		const math::Vec3f &newLocalTranslation = transform.localTranslation() + shift;
		transform.setLocalTranslation(newLocalTranslation);
		transform.update(_sceneGraph, node, kf.frameIdx, false);
	}
	nodeKeyFramesChanged(node);
	return true;
}

bool SceneManager::nodeShiftAllKeyframes(int nodeId, const math::Vec3f &shift) {
	beforeSceneMutation();
	if (isLocked()) {
		return false;
	}
	if (scenegraph::SceneGraphNode *node = sceneGraphNode(nodeId)) {
		return nodeShiftAllKeyframes(*node, shift);
	}
	return false;
}

bool SceneManager::nodeUpdateTransform(scenegraph::SceneGraphNode &node, const math::Vec3f &angles,
									   const math::Vec3f &scale, const math::Vec3f &translation,
									   scenegraph::KeyFrameIndex keyFrameIdx, bool local) {
	beforeSceneMutation();
	scenegraph::SceneGraphKeyFrame &keyFrame = node.keyFrame(keyFrameIdx);
	scenegraph::SceneGraphTransform &transform = keyFrame.transform();
	const math::Quatf rot(math::radians(angles));
	if (local) {
		transform.setLocalOrientation(rot);
		transform.setLocalScale(scale);
		transform.setLocalTranslation(translation);
	} else {
		transform.setWorldOrientation(rot);
		transform.setWorldScale(scale);
		transform.setWorldTranslation(translation);
	}
	if (transform.dirty()) {
		transform.update(_sceneGraph, node, keyFrame.frameIdx, _transformUpdateChildren->boolVal());
		nodeKeyFramesChanged(node);
	}
	return true;
}

bool SceneManager::nodeUpdateTransform(scenegraph::SceneGraphNode &node, const math::Mat4f &matrix,
									   scenegraph::KeyFrameIndex keyFrameIdx, bool local) {
	beforeSceneMutation();
	scenegraph::SceneGraphKeyFrame &keyFrame = node.keyFrame(keyFrameIdx);
	scenegraph::SceneGraphTransform &transform = keyFrame.transform();
	if (local) {
		transform.setLocalMatrix(matrix);
	} else {
		transform.setWorldMatrix(matrix);
	}
	if (transform.dirty()) {
		transform.update(_sceneGraph, node, keyFrame.frameIdx, _transformUpdateChildren->boolVal());
		nodeKeyFramesChanged(node);
	}

	return true;
}

void SceneManager::nodeSetPivot(scenegraph::SceneGraphNode &node, const math::Vec3f &pivot) {
	beforeSceneMutation();
	Log::debug("Set the pivot of node %i to %f:%f:%f", node.id(), pivot.x, pivot.y, pivot.z);
	// no memento states in here - this is just a helper
	const math::Vec3f oldPivot = node.pivot();
	if (node.setPivot(pivot)) {
		const math::Vec3f deltaPivot = pivot - oldPivot;
		const math::Vec3f size = node.region().getDimensionsInVoxels();
		const math::Vec3f dp = deltaPivot * size;
		// Compensate the pivot change in each keyframe's local translation to keep the
		// node visually at the same position. The compensation must account for the
		// keyframe's own rotation and scale (the upper-left 3x3 of the local matrix).
		for (auto *keyFrames : node.allKeyFrames()) {
			for (scenegraph::SceneGraphKeyFrame &keyFrame : keyFrames->value) {
				scenegraph::SceneGraphTransform &transform = keyFrame.transform();
				const math::Mat3f rs(transform.localMatrix());
				transform.setLocalTranslation(transform.localTranslation() + rs * dp);
			}
		}
	}
}

bool SceneManager::nodeResetTransform(scenegraph::SceneGraphNode &node, scenegraph::KeyFrameIndex keyFrameIdx) {
	beforeSceneMutation();
	nodeSetPivot(node, {0.0f, 0.0f, 0.0f});
	if (keyFrameIdx == InvalidKeyFrame) {
		scenegraph::FrameIndex frameIdx = currentFrame();
		keyFrameIdx = node.keyFrameForFrame(frameIdx);
	}
	scenegraph::SceneGraphKeyFrame &keyFrame = node.keyFrame(keyFrameIdx);
	scenegraph::SceneGraphTransform &transform = keyFrame.transform();
	transform.setLocalMatrix(math::Mat4f(1.0f));
	_sceneGraph.updateTransforms();
	_sceneGraph.markKeyFramesDirty(node.id());
	markDirty();
	_mementoHandler->markKeyFramesChange(_sceneGraph, node);
	return true;
}

int SceneManager::nodeReference(int nodeId) {
	beforeSceneMutation();
	if (isLocked()) {
		return InvalidNodeId;
	}
	if (scenegraph::SceneGraphNode *node = sceneGraphNode(nodeId)) {
		if (node->isReferenceNode()) {
			const scenegraph::SceneGraphNode *referencedNode = _sceneGraph.findNodeByUUID(node->referenceUUID());
			return referencedNode != nullptr ? nodeReference(*referencedNode) : InvalidNodeId;
		}
		return nodeReference(*node);
	}
	return InvalidNodeId;
}

int SceneManager::nodeReference(const core::UUID &nodeUUID) {
	if (scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(nodeUUID)) {
		return nodeReference(node->id());
	}
	return InvalidNodeId;
}

bool SceneManager::nodeDuplicate(int nodeId, int *newNodeId) {
	beforeSceneMutation();
	if (isLocked()) {
		return false;
	}
	if (nodeId == InvalidNodeId) {
		return false;
	}
	if (scenegraph::SceneGraphNode *node = sceneGraphNode(nodeId)) {
		nodeDuplicate(*node, newNodeId);
		return true;
	}
	return false;
}

bool SceneManager::nodeDuplicate(const core::UUID &nodeUUID, core::UUID *newNodeUUID) {
	beforeSceneMutation();
	scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(nodeUUID);
	if (node == nullptr) {
		return false;
	}
	int newNodeId = InvalidNodeId;
	if (!nodeDuplicate(node->id(), &newNodeId)) {
		return false;
	}
	if (newNodeUUID != nullptr && newNodeId != InvalidNodeId) {
		*newNodeUUID = _sceneGraph.node(newNodeId).uuid();
	}
	return true;
}

bool SceneManager::nodeMove(int sourceNodeId, int targetNodeId, scenegraph::NodeMoveFlag flags) {
	beforeSceneMutation();
	if (isLocked()) {
		return false;
	}
	if (_sceneGraph.changeParent(sourceNodeId, targetNodeId, flags)) {
		scenegraph::SceneGraphNode *node = sceneGraphNode(sourceNodeId);
		core_assert(node != nullptr);
		_mementoHandler->markNodeMoved(_sceneGraph, *node);
		markDirty();
		return true;
	}
	return false;
}

bool SceneManager::nodeMove(const core::UUID &sourceNodeUUID, const core::UUID &targetNodeUUID,
							 scenegraph::NodeMoveFlag flags) {
	beforeSceneMutation();
	if (isLocked()) {
		return false;
	}
	scenegraph::SceneGraphNode *source = sceneGraphNodeByUUID(sourceNodeUUID);
	if (source == nullptr) {
		return false;
	}
	if (!_sceneGraph.changeParent(sourceNodeUUID, targetNodeUUID, flags)) {
		return false;
	}
	_mementoHandler->markNodeMoved(_sceneGraph, *source);
	markDirty();
	return true;
}

bool SceneManager::nodeSetProperty(int nodeId, const core::String &key, const core::String &value) {
	const scenegraph::SceneGraphNode *target = sceneGraphNode(nodeId);
	const bool particle = target && target->isParticleEmitterNode();
	beforeSceneMutation(particle);
	if (isLocked()) {
		return false;
	}
	if (scenegraph::SceneGraphNode *node = sceneGraphNode(nodeId)) {
		if (node->setProperty(key, value)) {
			_runtime->invalidateScriptApproval(_sceneGraph);
			if (particle) {
				// Keep the preview timeline and rebuild the simulation at its current frame.
				_particlePreview.stop();
				_animationEventFrame = InvalidFrame;
			}
			_mementoHandler->markNodePropertyChange(_sceneGraph, *node);
			markDirty();
			return true;
		}
	}
	return false;
}

bool SceneManager::nodeSetProperty(const core::UUID &nodeUUID, const core::String &key, const core::String &value) {
	if (scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(nodeUUID)) {
		return nodeSetProperty(node->id(), key, value);
	}
	return false;
}

bool SceneManager::nodeSetProperties(const core::UUID &nodeUUID, const scenegraph::SceneGraphNodeProperties &properties) {
	const scenegraph::SceneGraphNode *target = sceneGraphNodeByUUID(nodeUUID);
	const bool particle = target && target->isParticleEmitterNode();
	beforeSceneMutation(particle);
	scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(nodeUUID);
	if (!node || isLocked()) {
		return false;
	}
	bool changed = false;
	for (const auto *entry : properties) {
		changed |= node->setProperty(entry->key, entry->value);
	}
	if (changed) {
		_runtime->invalidateScriptApproval(_sceneGraph);
		if (particle) {
			// Keep the preview timeline and rebuild the simulation at its current frame.
			_particlePreview.stop();
			_animationEventFrame = InvalidFrame;
		}
		_mementoHandler->markNodePropertyChange(_sceneGraph, *node);
		markDirty();
	}
	return true;
}

void SceneManager::nodeReplaceProperties(scenegraph::SceneGraphNode &node,
										 const scenegraph::SceneGraphNodeProperties &properties,
										 const scenegraph::SceneGraphNodeBlobData &blobData) {
	node.setProperties(properties);
	if (node.isDataNode()) {
		scenegraph::toDataNode(node).setBlobData(blobData);
	}
	_runtime->invalidateScriptApproval(_sceneGraph);
	if (node.isParticleEmitterNode() || node.isDataNode()) {
		_particlePreview.stop();
		_animationEventFrame = InvalidFrame;
	}
	_mementoHandler->markNodePropertyChange(_sceneGraph, node);
	markDirty();
}

bool SceneManager::nodeSetParticleSprite(const core::UUID &nodeUUID, const core::UUID &spriteUUID) {
	beforeSceneMutation(true);
	scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(nodeUUID);
	if (!node || !node->isParticleEmitterNode() || node->locked() || isLocked()) {
		return false;
	}
	if (spriteUUID.isValid()) {
		const scenegraph::SceneGraphNodeData *image = scenegraph::toDataNode(sceneGraphNodeByUUID(spriteUUID));
		if (!image || !image->imageDataFormat() || !image->hasBlobData()) {
			return false;
		}
	}
	scenegraph::SceneGraphNodeParticleEmitter &emitter = scenegraph::toParticleEmitterNode(*node);
	if (emitter.setSpriteUUID(spriteUUID)) {
		_particlePreview.stop();
		_animationEventFrame = InvalidFrame;
		_mementoHandler->markNodePropertyChange(_sceneGraph, *node);
		markDirty();
	}
	return true;
}

bool SceneManager::nodeSetImageData(const core::UUID &nodeUUID, const io::FormatDescription &format,
								   const scenegraph::SceneGraphNodeBlobData &blobData) {
	if (!blobData || blobData->empty() || blobData->size() > scenegraph::SceneGraphNodeData::MaxBlobBytes) {
		return false;
	}
	beforeSceneMutation(true);
	scenegraph::SceneGraphNodeData *node = scenegraph::toDataNode(sceneGraphNodeByUUID(nodeUUID));
	if (!node || node->locked() || isLocked()) {
		return false;
	}
	const auto *currentFormat = node->imageDataFormat();
	if (!currentFormat && (node->hasBlobData() || node->isLuaDataNode())) {
		return false;
	}
	const auto &currentBlob = node->blobData();
	const core::String mime = format.mimeType();
	if (node->property(scenegraph::PropMimetype) == mime && currentBlob && currentBlob->size() == blobData->size() &&
		core_memcmp(currentBlob->data(), blobData->data(), blobData->size()) == 0) {
		return true;
	}
	auto properties = node->properties();
	properties.put(scenegraph::PropMimetype, mime);
	nodeReplaceProperties(*node, properties, blobData);
	return true;
}

bool SceneManager::nodeRemoveProperty(int nodeId, const core::String &key) {
	beforeSceneMutation();
	if (isLocked()) {
		return false;
	}
	if (scenegraph::SceneGraphNode *node = sceneGraphNode(nodeId)) {
		if (node->removeProperty(key)) {
			_runtime->invalidateScriptApproval(_sceneGraph);
			_mementoHandler->markNodePropertyChange(_sceneGraph, *node);
			markDirty();
			return true;
		}
	}
	return false;
}

bool SceneManager::nodeRemoveProperty(const core::UUID &nodeUUID, const core::String &key) {
	if (scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(nodeUUID)) {
		return nodeRemoveProperty(node->id(), key);
	}
	return false;
}

core::String SceneManager::sceneScript() const {
	return _sceneGraph.script();
}

bool SceneManager::hasSceneScript() const {
	return _sceneGraph.hasScript();
}

bool SceneManager::setSceneScript(const core::String &script) {
	beforeSceneMutation();
	if (isLocked()) {
		return false;
	}
	bool ambiguous;
	const scenegraph::SceneGraphNodeData *previous = _sceneGraph.scriptNode(&ambiguous);
	if (ambiguous) {
		return false;
	}
	if (script.empty()) {
		return !previous || nodeRemove(previous->uuid(), false);
	}
	if (_sceneGraph.script() == script) {
		return true;
	}
	const bool adding = previous == nullptr;
	if (!_sceneGraph.setScript(script)) {
		return false;
	}
	_runtime->invalidateScriptApproval(_sceneGraph);
	const scenegraph::SceneGraphNodeData &node = *_sceneGraph.scriptNode();
	if (adding) {
		onNewNodeAdded(node.id(), false);
	} else {
		_mementoHandler->markNodePropertyChange(_sceneGraph, node);
		markDirty();
	}
	return true;
}

bool SceneManager::nodeSetLuaData(const core::UUID &nodeUUID, const core::String &source) {
	if (source.size() > scenegraph::SceneGraphNodeData::MaxBlobBytes) {
		return false;
	}
	beforeSceneMutation();
	scenegraph::SceneGraphNodeData *node = scenegraph::toDataNode(sceneGraphNodeByUUID(nodeUUID));
	if (isLocked() || !node || !node->isLuaDataNode() || node->locked()) {
		return false;
	}
	const auto &blob = node->blobData();
	if (!blob ? source.empty() : blob->size() == source.size() &&
								 core_memcmp(blob->data(), source.c_str(), source.size()) == 0) {
		return true;
	}
	if (!node->setBlobData(source.c_str(), source.size())) {
		return false;
	}
	_runtime->invalidateScriptApproval(_sceneGraph);
	_mementoHandler->markNodePropertyChange(_sceneGraph, *node);
	markDirty();
	return true;
}

void SceneManager::resetSceneScript() {
	_runtime->resetScript();
}

bool SceneManager::sceneScriptEnabled() const {
	return _runtime->scriptEnabled(_sceneGraph);
}

bool SceneManager::canRunSceneScript() const {
	return (!_client.isConnected() || _server.isRunning()) && (_sceneGraph.physics().enabled() || !isPlaying());
}

void SceneManager::setSceneScriptEnabled(bool enabled) {
	_runtime->setScriptEnabled(_sceneGraph, enabled && canRunSceneScript(), _sceneFile.name);
}

const core::String &SceneManager::sceneScriptError() const {
	return _runtime->error();
}

bool SceneManager::setIKInfluence(const core::UUID &tip, int frame, float weight) {
	beforeSceneMutation();
	scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(tip);
	if (!node || !node->hasIKConstraint() || isLocked() || frame < 0 || !(weight >= 0 && weight <= 1)) {
		return false;
	}
	scenegraph::KeyFrameIndex index;
	if (!node->hasKeyFrameForFrame(frame, &index)) {
		const scenegraph::SceneGraphTransform sampled = scenegraph::sampleLocalTransform(*node->keyFrames(), frame);
		index = node->addKeyFrame(frame);
		if (index == InvalidKeyFrame) {
			return false;
		}
		node->keyFrame(index).setTransform(sampled);
	}
	node->keyFrame(index).ikInfluence = weight;
	nodeKeyFramesChanged(*node);
	return true;
}

bool SceneManager::bakeIK(const core::UUID &tip, int first, int last) {
	beforeSceneMutation();
	scenegraph::SceneGraphNode *end = sceneGraphNodeByUUID(tip);
	if (!end || !end->hasIKConstraint() || !end->ikConstraint()->hasEffector() || first < 0 || first > last ||
		last >= INT_MAX - 1 || isLocked()) {
		return false;
	}
	_sceneGraph.updateTransforms();
	const scenegraph::IKSolveStatus status = scenegraph::IKSolver::solve(_sceneGraph, *end, first).status;
	if (status == scenegraph::IKSolveStatus::InvalidChain || status == scenegraph::IKSolveStatus::InvalidTarget) {
		return false;
	}
	core::DynamicArray<scenegraph::SceneGraphNode *> chain;
	for (scenegraph::SceneGraphNode *n = end; n && !n->isRootNode(); n = _sceneGraph.parentNode(*n)) {
		chain.push_back(n);
		if (n != end && n->isIKAnchor()) {
			break;
		}
	}
	// Include the neighboring FK samples to isolate a partial bake.
	const int start = core_max(0, first - 1);
	const int stop = last < _sceneGraph.maxFrames() ? last + 1 : last;
	struct Sample {
		math::Mat4f local;
		float influence;
	};
	core::DynamicArray<Sample> samples;
	for (int frame = start; frame <= stop; ++frame) {
		const bool bake = frame >= first && frame <= last;
		if (bake) {
			_sceneGraph.buildFrameTransforms(frame);
		}
		for (const scenegraph::SceneGraphNode *joint : chain) {
			Sample sample;
			sample.influence = joint == end && bake ? 0.0f : scenegraph::IKSolver::influence(*joint, frame);
			if (bake) {
				const scenegraph::SceneGraphNode *parent = _sceneGraph.parentNode(*joint);
				const math::Mat4f world = _sceneGraph.transformForFrame(*parent, frame).worldMatrix();
				if (math::abs(math::determinant(world)) < 1e-8f) {
					return false;
				}
				sample.local = math::inverse(world) * _sceneGraph.transformForFrame(*joint, frame).worldMatrix();
			} else {
				sample.local = scenegraph::sampleLocalTransform(joint->keyFrames(), frame).calculateLocalMatrix();
			}
			samples.push_back(sample);
		}
	}
	memento::ScopedMementoGroup group(*_mementoHandler, "bake IK");
	for (size_t i = 0; i < chain.size(); ++i) {
		scenegraph::SceneGraphNode &joint = *chain[i];
		const scenegraph::SceneGraphKeyFrames &old = *joint.keyFrames();
		scenegraph::SceneGraphKeyFrames keys;
		size_t next = 0;
		while (next < old.size() && old[next].frameIdx < start) {
			keys.push_back(old[next++]);
		}
		for (int frame = start; frame <= stop; ++frame) {
			scenegraph::SceneGraphKeyFrame key;
			if (next < old.size() && old[next].frameIdx == frame) {
				key = old[next++];
			}
			const Sample &sample = samples[(frame - start) * chain.size() + i];
			key.frameIdx = frame;
			key.transform().setLocalMatrix(sample.local);
			key.ikInfluence = sample.influence;
			keys.push_back(key);
		}
		while (next < old.size()) {
			keys.push_back(old[next++]);
		}
		joint.setKeyFrames(keys);
		nodeKeyFramesChanged(joint);
	}
	_sceneGraph.updateTransforms();
	return true;
}

bool SceneManager::createIKChain(core::UUID tip, core::UUID anchor) {
	beforeSceneMutation();
	const scenegraph::SceneGraphNode *end = sceneGraphNodeByUUID(tip);
	if (!end || isLocked() || (end->hasIKConstraint() && end->ikConstraint()->hasEffector())) {
		return false;
	}
	const scenegraph::SceneGraphNode *joint = _sceneGraph.parentNode(*end);
	while (joint && joint->uuid() != anchor && !joint->isIKAnchor()) {
		joint = _sceneGraph.parentNode(*joint);
	}
	if (!joint || joint->uuid() != anchor || joint->isRootNode()) {
		return false;
	}
	scenegraph::IKConstraint rootIK = joint->hasIKConstraint() ? *joint->ikConstraint() : scenegraph::IKConstraint();
	scenegraph::IKConstraint tipIK = end->hasIKConstraint() ? *end->ikConstraint() : scenegraph::IKConstraint();
	rootIK.anchor = true;
	scenegraph::SceneGraphNode target(scenegraph::SceneGraphNodeType::Point);
	target.setName(end->name() + " Target");
	target.transform(0).setWorldTranslation(_sceneGraph.transformForFrame(*end, currentFrame()).worldTranslation());
	memento::ScopedMementoGroup group(*_mementoHandler, "create IK chain");
	const int id = moveNodeToSceneGraph(target, _sceneGraph.root().id());
	if (id == InvalidNodeId) {
		return false;
	}
	tipIK.effectorUUID = _sceneGraph.uuid(id);
	return nodeSetIKConstraint(anchor, rootIK) && nodeSetIKConstraint(tip, tipIK);
}

bool SceneManager::nodeSetIKConstraint(int nodeId, const scenegraph::IKConstraint &constraint) {
	beforeSceneMutation();
	if (isLocked()) {
		return false;
	}
	if (scenegraph::SceneGraphNode *node = sceneGraphNode(nodeId)) {
		node->setIkConstraint(constraint);
		_mementoHandler->markIKConstraintChange(_sceneGraph, *node);
		markDirty();
		return true;
	}
	return false;
}

bool SceneManager::nodeSetIKConstraint(const core::UUID &nodeUUID, const scenegraph::IKConstraint &constraint) {
	if (scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(nodeUUID)) {
		return nodeSetIKConstraint(node->id(), constraint);
	}
	return false;
}

bool SceneManager::nodeRemoveIKConstraint(int nodeId) {
	beforeSceneMutation();
	if (isLocked()) {
		return false;
	}
	if (scenegraph::SceneGraphNode *node = sceneGraphNode(nodeId)) {
		if (!node->hasIKConstraint()) {
			return false;
		}
		node->removeIkConstraint();
		_mementoHandler->markIKConstraintChange(_sceneGraph, *node);
		markDirty();
		return true;
	}
	return false;
}

bool SceneManager::nodeRemoveIKConstraint(const core::UUID &nodeUUID) {
	if (scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(nodeUUID)) {
		return nodeRemoveIKConstraint(node->id());
	}
	return false;
}

bool SceneManager::nodeRename(int nodeId, const core::String &name) {
	if (isLocked()) {
		return false;
	}
	if (scenegraph::SceneGraphNode *node = sceneGraphNode(nodeId)) {
		return nodeRename(*node, name);
	}
	return false;
}

bool SceneManager::nodeRename(const core::UUID &nodeUUID, const core::String &name) {
	if (scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(nodeUUID)) {
		return nodeRename(node->id(), name);
	}
	return false;
}

bool SceneManager::nodeRemoveChildrenByType(scenegraph::SceneGraphNode &node, scenegraph::SceneGraphNodeType type) {
	core::Buffer<int> removeChildren;
	for (const core::UUID &childUUID : node.children()) {
		const scenegraph::SceneGraphNode *child = _sceneGraph.findNodeByUUID(childUUID);
		if (child != nullptr && child->type() == type) {
			removeChildren.push_back(child->id());
		}
	}
	memento::ScopedMementoGroup mementoGroup(*_mementoHandler, "noderemovebytype");
	for (int childId : removeChildren) {
		if (!nodeRemove(childId, true)) {
			Log::error("Failed to remove child node %i", childId);
			return false;
		}
	}
	return true;
}

bool SceneManager::nodeRename(scenegraph::SceneGraphNode &node, const core::String &name) {
	beforeSceneMutation(node.isParticleEmitterNode());
	if (node.name() == name) {
		return true;
	}
	node.setName(name);
	if (node.isDataNode()) {
		_runtime->invalidateScriptApproval(_sceneGraph);
	}
	_mementoHandler->markNodeRenamed(_sceneGraph, node);
	markDirty();
	return true;
}

bool SceneManager::nodeSetVisible(int nodeId, bool visible) {
	beforeSceneMutation();
	if (isLocked()) {
		return false;
	}
	if (scenegraph::SceneGraphNode *node = sceneGraphNode(nodeId)) {
		node->setVisible(visible);
		if (node->type() == scenegraph::SceneGraphNodeType::Group) {
			_sceneGraph.visitChildren(nodeId, true, [visible] (scenegraph::SceneGraphNode &childNode) {
				childNode.setVisible(visible);
			});
		}
		markDirty();
		return true;
	}
	return false;
}

bool SceneManager::nodeSetVisible(const core::UUID &nodeUUID, bool visible) {
	if (scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(nodeUUID)) {
		return nodeSetVisible(node->id(), visible);
	}
	return false;
}

bool SceneManager::nodeSetLocked(int nodeId, bool locked) {
	beforeSceneMutation();
	if (isLocked()) {
		return false;
	}
	if (scenegraph::SceneGraphNode *node = sceneGraphNode(nodeId)) {
		node->setLocked(locked);
		markDirty();
		return true;
	}
	return false;
}

bool SceneManager::nodeSetLocked(const core::UUID &nodeUUID, bool locked) {
	if (scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(nodeUUID)) {
		return nodeSetLocked(node->id(), locked);
	}
	return false;
}

bool SceneManager::nodeSetOpacity(int nodeId, float opacity) {
	beforeSceneMutation();
	if (isLocked()) {
		return false;
	}
	if (scenegraph::SceneGraphNode *node = sceneGraphNode(nodeId)) {
		node->setOpacity(opacity);
		markDirty();
		return true;
	}
	return false;
}

bool SceneManager::nodeSetOpacity(const core::UUID &nodeUUID, float opacity) {
	if (scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(nodeUUID)) {
		return nodeSetOpacity(node->id(), opacity);
	}
	return false;
}

bool SceneManager::nodeRemove(int nodeId, bool recursive) {
	beforeSceneMutation();
	if (isLocked()) {
		return false;
	}
	if (scenegraph::SceneGraphNode* node = sceneGraphNode(nodeId)) {
		return nodeRemove(*node, recursive);
	}
	return false;
}

bool SceneManager::nodeRemove(const core::UUID &nodeUUID, bool recursive) {
	if (scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(nodeUUID)) {
		return nodeRemove(node->id(), recursive);
	}
	return false;
}

bool SceneManager::exceedsMaxSuggestedVolumeSize() const {
	const voxel::Region &region = _sceneGraph.maxRegion();
	return exceedsMaxSuggestedVolumeSize(region);
}

bool SceneManager::exceedsMaxSuggestedVolumeSize(const voxel::Region &region) const {
	return exceedsMaxSuggestedVolumeSize((double)region.voxels());
}

bool SceneManager::exceedsMaxSuggestedVolumeSize(double estimatedVoxels) const {
	const double maxDim = _maxSuggestedVolumeSize->intVal();
	return estimatedVoxels > maxDim * maxDim * maxDim;
}

void SceneManager::markDirty() {
	if (isLocked()) {
		return;
	}
	_fallingPartsDirty = _fallingPartsEnabled;
	_sceneGraph.markMaxFramesDirty();
	// we only autosave if the volumes in the scene graph are not exceeding the
	// max suggested voxel count
	_needAutoSave = !exceedsMaxSuggestedVolumeSize();
	_dirty = true;
	_sceneRenderer->markDirty();
}

void SceneManager::onNodeRemove(int nodeId) {
	_runtime->resetScript();
	const core::UUID uuid = _sceneGraph.uuid(nodeId);
	stopAudioPreview(uuid);
	_sceneRenderer->removeNode(uuid);
}

void SceneManager::onNodeVolumeChanged(int nodeId) {
	_sceneRenderer->removeNode(_sceneGraph.uuid(nodeId));
}

bool SceneManager::nodeRemove(scenegraph::SceneGraphNode &node, bool recursive) {
	beforeSceneMutation();
	_modifier->cancelDraft();
	_modifier->finishEdit(BrushEditFinishReason::ExternalInvalidate);
	const int nodeId = node.id();
	const core::UUID nodeUUID = node.uuid();
	core::String name = node.name();
	Log::debug("Delete node %i with name %s", nodeId, name.c_str());
	core::Buffer<int> removeReferenceNodes;
	for (auto iter = _sceneGraph.begin(scenegraph::SceneGraphNodeType::ModelReference); iter != _sceneGraph.end(); ++iter) {
		if ((*iter).referenceUUID() == nodeUUID) {
			removeReferenceNodes.push_back((*iter).id());
		}
	}
	memento::ScopedMementoGroup mementoGroup(*_mementoHandler, "noderemove");
	for (int refNodeId : removeReferenceNodes) {
		nodeRemove(_sceneGraph.node(refNodeId), recursive);
	}
	if (recursive) {
		// create a copy to prevent concurrent modification errors
		scenegraph::SceneGraphNodeChildren childrenCopy = node.children();
		for (const core::UUID &childUUID : childrenCopy) {
			scenegraph::SceneGraphNode *child = _sceneGraph.findNodeByUUID(childUUID);
			if (child == nullptr) {
				continue;
			}
			if (!nodeRemove(child->id(), recursive)) {
				Log::error("Failed to remove child node %i", child->id());
				return false;
			}
		}
	}
	_mementoHandler->markNodeRemove(_sceneGraph, node);
	if (!_sceneGraph.removeNode(nodeId, false)) {
		Log::error("Failed to remove node with id %i", nodeId);
		return false;
	}
	if (_sceneGraph.empty()) {
		const voxel::Region &region = voxel::Region::fromSize(32);
		scenegraph::SceneGraphNode newNode(scenegraph::SceneGraphNodeType::Model);
		newNode.createVolume(region);
		if (name.empty()) {
			newNode.setName("unnamed");
		} else {
			newNode.setName(name);
		}
		moveNodeToSceneGraph(newNode);
	} else {
		markDirty();
	}
	return true;
}

bool SceneManager::nodeRepeat(int nodeId, const math::Vec3i &counts) {
	beforeSceneMutation();
	if (isLocked() || counts.x < 1 || counts.y < 1 || counts.z < 1) {
		return false;
	}
	// Bound the amount of work before allocating volumes or starting an undo group.
	if (counts.x > 1024 || counts.y > 1024 || counts.z > 1024 ||
		(int64_t)counts.x * counts.y * counts.z > 1024) {
		Log::warn("repeat: at most 1024 tiles are supported");
		return false;
	}
	scenegraph::SceneGraphNode *source = sceneGraphNode(nodeId);
	if (source == nullptr || !source->isAnyModelNode()) {
		return false;
	}
	const voxel::RawVolume *volume = _sceneGraph.resolveVolume(*source);
	if (volume == nullptr) {
		return false;
	}
	if (counts == math::Vec3i(1)) {
		return true;
	}
	const voxel::Region &region = volume->region();
	const int activeId = activeNode();
	const int parentId = _sceneGraph.parentId(*source);
	const math::Vec3f dimensions(region.getDimensionsInVoxels());
	scenegraph::SceneGraphNode pattern(scenegraph::SceneGraphNodeType::Model);
	pattern.setName(source->name());
	pattern.setPalette(_sceneGraph.resolvePalette(*source));
	pattern.setNormalPalette(source->normalPalette());
	pattern.setAllKeyFrames(source->allKeyFrames(), DEFAULT_ANIMATION);
	pattern.setPivot(source->pivot());
	pattern.setVisible(source->visible());
	pattern.setLocked(source->locked());
	pattern.setOpacity(source->opacity());
	pattern.setColor(source->color());
	pattern.addProperties(source->properties());
	pattern.createVolume(region);
	const math::Vec3i &mins = region.getLowerCorner();
	const math::Vec3i &maxs = region.getUpperCorner();
	for (int z = mins.z; z <= maxs.z; ++z) {
		for (int y = mins.y; y <= maxs.y; ++y) {
			for (int x = mins.x; x <= maxs.x; ++x) {
				voxel::Voxel v = volume->voxel(x, y, z);
				v.setFlags(0);
				pattern.volume()->setVoxel(x, y, z, v);
			}
		}
	}
	memento::ScopedMementoGroup group(*_mementoHandler, "noderepeat");
	for (int z = 0; z < counts.z; ++z) {
		for (int y = 0; y < counts.y; ++y) {
			for (int x = 0; x < counts.x; ++x) {
				if (x == 0 && y == 0 && z == 0) {
					continue;
				}
				scenegraph::SceneGraphNode tile(scenegraph::SceneGraphNodeType::Model);
				scenegraph::copyNode(pattern, tile, true);
				const math::Vec3f offset = math::Vec3f(x, y, z) * dimensions;
				// Offset in parent space to preserve rotation and nonuniform parent scale.
				for (const auto &entry : tile.allKeyFrames()) {
					for (scenegraph::SceneGraphKeyFrame &keyFrame : entry->value) {
						scenegraph::SceneGraphTransform &transform = keyFrame.transform();
						const math::Vec3f delta = math::Mat3f(transform.localMatrix()) * offset;
						transform.setLocalTranslation(transform.localTranslation() + delta);
					}
				}
				if (moveNodeToSceneGraph(tile, parentId) == InvalidNodeId) {
					return false;
				}
			}
		}
	}
	nodeActivate(activeId);
	return true;
}

bool SceneManager::selectionRepeat(const math::Vec3i &counts) {
	beforeSceneMutation();
	if (isLocked() || counts.x < 1 || counts.y < 1 || counts.z < 1) {
		return false;
	}
	scenegraph::SceneGraphNode *node = sceneGraphModelNode(activeNode());
	if (node == nullptr || node->volume() == nullptr || node->locked()) {
		return false;
	}
	const voxel::Region region = selectionCalculateRegion(*node);
	if (!region.isValid()) {
		return false;
	}
	voxel::RawVolume *volume = node->volume();
	const voxel::Region &bounds = volume->region();
	const math::Vec3i dimensions = region.getDimensionsInVoxels();
	// Snapshot the source so copies cannot become input for later tiles.
	const voxel::RawVolume pattern(*volume, region);
	const math::Vec3i &mins = region.getLowerCorner();
	const math::Vec3i &maxs = region.getUpperCorner();
	const math::Vec3i available = bounds.getUpperCorner() - mins;
	const math::Vec3i tiles = math::min(counts, available / dimensions + 1);
	voxel::Region dirty = voxel::Region::InvalidRegion;
	for (int z = 0; z < tiles.z; ++z) {
		for (int y = 0; y < tiles.y; ++y) {
			for (int x = 0; x < tiles.x; ++x) {
				if (x == 0 && y == 0 && z == 0) {
					continue;
				}
				const math::Vec3i offset = math::Vec3i(x, y, z) * dimensions;
				const math::Vec3i end = math::min(maxs, bounds.getUpperCorner() - offset);
				for (int sz = mins.z; sz <= end.z; ++sz) {
					for (int sy = mins.y; sy <= end.y; ++sy) {
						for (int sx = mins.x; sx <= end.x; ++sx) {
							voxel::Voxel v = pattern.voxel(sx, sy, sz);
							if ((v.getFlags() & voxel::FlagOutline) == 0) {
								continue;
							}
							v.setFlags(0);
							const math::Vec3i pos = math::Vec3i(sx, sy, sz) + offset;
							if (volume->setVoxel(pos, v)) {
								if (dirty.isValid()) {
									dirty.accumulate(pos);
								} else {
									dirty = voxel::Region(pos, pos);
								}
							}
						}
					}
				}
			}
		}
	}
	if (dirty.isValid()) {
		modified(node->id(), dirty);
	}
	return true;
}

void SceneManager::nodeDuplicate(const scenegraph::SceneGraphNode &node, int *newNodeId) {
	beforeSceneMutation();
	memento::ScopedMementoGroup mementoGroup(*_mementoHandler, "nodeduplicate");
	const int nodeId = scenegraph::copyNodeToSceneGraph(_sceneGraph, node, _sceneGraph.parentId(node), true);
	onNewNodeAdded(nodeId, false);
	if (newNodeId) {
		*newNodeId = nodeId;
	}
}

int SceneManager::nodeReference(const scenegraph::SceneGraphNode &node) {
	beforeSceneMutation();
	memento::ScopedMementoGroup mementoGroup(*_mementoHandler, "nodereference");
	const int newNodeId = scenegraph::createNodeReference(_sceneGraph, node);
	onNewNodeAdded(newNodeId, false);
	return newNodeId;
}

bool SceneManager::isValidReferenceNode(const scenegraph::SceneGraphNode &node) const {
	if (node.type() != scenegraph::SceneGraphNodeType::ModelReference) {
		Log::error("Node %i is not a reference model", node.id());
		return false;
	}
	if (_sceneGraph.findNodeByUUID(node.referenceUUID()) == nullptr) {
		Log::error("Node %i is not valid anymore - referenced node doesn't exist", node.id());
		return false;
	}
	return true;
}

bool SceneManager::nodeUnreference(scenegraph::SceneGraphNode &node) {
	beforeSceneMutation();
	if (!isValidReferenceNode(node)) {
		return false;
	}
	if (scenegraph::SceneGraphNode *referencedNode = _sceneGraph.findNodeByUUID(node.referenceUUID())) {
		if (referencedNode->type() != scenegraph::SceneGraphNodeType::Model) {
			Log::error("Referenced node is no model node - failed to unreference");
			return false;
		}
		if (!node.unreferenceModelNode(*referencedNode)) {
			return false;
		}
		modified(node.id(), node.volume()->region());
		return true;
	}
	Log::error("Referenced node is wasn't found - failed to unreference");
	return false;
}

bool SceneManager::nodeUnreference(int nodeId) {
	beforeSceneMutation();
	if (isLocked()) {
		return false;
	}
	if (scenegraph::SceneGraphNode* node = sceneGraphNode(nodeId)) {
		return nodeUnreference(*node);
	}
	return false;
}

bool SceneManager::nodeUnreference(const core::UUID &nodeUUID) {
	if (scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(nodeUUID)) {
		return nodeUnreference(node->id());
	}
	return false;
}

bool SceneManager::nodeReduceColors(scenegraph::SceneGraphNode &node, const core::Buffer<uint8_t> &srcPalIdx, uint8_t targetPalIdx) {
	beforeSceneMutation();
	voxel::RawVolume *v = _sceneGraph.resolveVolume(node);
	if (v == nullptr) {
		return false;
	}
	palette::Palette &palette = node.palette();
	const voxel::Voxel replacementVoxel = voxel::createVoxel(palette, targetPalIdx);
	voxel::RawVolumeWrapper wrapper = _modifier->createRawVolumeWrapper(v);
	auto func = [&wrapper, &srcPalIdx, replacementVoxel](int x, int y, int z, const voxel::Voxel &voxel) {
		for (uint8_t srcPal : srcPalIdx) {
			if (voxel.getColor() == srcPal) {
				wrapper.setVoxel(x, y, z, replacementVoxel);
				break;
			}
		}
	};
	voxelutil::visitVolumeParallel(wrapper, func);
	modified(node.id(), wrapper.dirtyRegion());
	return true;
}

bool SceneManager::nodeRemoveColor(scenegraph::SceneGraphNode &node, uint8_t palIdx) {
	beforeSceneMutation();
	voxel::RawVolume *v = _sceneGraph.resolveVolume(node);
	if (v == nullptr) {
		return false;
	}
	palette::Palette &palette = node.palette();
	const uint8_t replacement = palette.findReplacement(palIdx);
	if (replacement != palIdx && palette.removeColor(palIdx)) {
		memento::ScopedMementoGroup mementoGroup(*_mementoHandler, "removecolor");
		palette.markSave();
		const voxel::Voxel replacementVoxel = voxel::createVoxel(palette, replacement);
		_mementoHandler->markPaletteChange(_sceneGraph, node);
		voxel::RawVolumeWrapper wrapper = _modifier->createRawVolumeWrapper(v);
		auto func = [&wrapper, replacementVoxel](int x, int y, int z, const voxel::Voxel &) {
			wrapper.setVoxel(x, y, z, replacementVoxel);
		};
		voxelutil::visitVolumeParallel(wrapper, func, voxelutil::VisitVoxelColor(palIdx));
		modified(node.id(), wrapper.dirtyRegion());
		if (_modifier->cursorVoxel().getColor() == palIdx) {
			_modifier->setCursorVoxel(replacementVoxel);
		}
		return true;
	}
	return false;
}

bool SceneManager::nodeReduceColors(int nodeId, const core::Buffer<uint8_t> &srcPalIdx, uint8_t targetPalIdx) {
	beforeSceneMutation();
	if (isLocked()) {
		return false;
	}
	if (scenegraph::SceneGraphNode *node = sceneGraphNode(nodeId)) {
		return nodeReduceColors(*node, srcPalIdx, targetPalIdx);
	}
	return false;
}

bool SceneManager::nodeQuantizeColors(scenegraph::SceneGraphNode &node, const core::Buffer<uint8_t> &selectedIndices, int targetColorCount) {
	beforeSceneMutation();
	const int selectedCount = (int)selectedIndices.size();
	if (selectedCount <= 1 || targetColorCount <= 0 || targetColorCount >= selectedCount) {
		return false;
	}

	voxel::RawVolume *v = _sceneGraph.resolveVolume(node);
	if (v == nullptr) {
		return false;
	}

	palette::Palette &palette = node.palette();
	memento::ScopedMementoGroup mementoGroup(*_mementoHandler, "quantizecolors");
	_mementoHandler->markPaletteChange(_sceneGraph, node);

	// collect the RGBA colors for the selected indices
	color::RGBA inputColors[palette::PaletteMaxColors];
	for (int i = 0; i < selectedCount; ++i) {
		inputColors[i] = palette.color(selectedIndices[i]);
	}

	// quantize to target count
	color::RGBA quantizedColors[palette::PaletteMaxColors];
	const core::VarPtr &var = core::getVar(cfg::CoreColorReduction);
	const color::ColorReductionType reductionType = color::toColorReductionType(var->strVal().c_str());
	if (reductionType == color::ColorReductionType::Max) {
		Log::warn("Invalid color reduction type '%s'", var->strVal().c_str());
		return false;
	}
	const int quantizedCount = color::quantize(quantizedColors, (size_t)targetColorCount, inputColors, (size_t)selectedCount, reductionType);
	if (quantizedCount <= 0) {
		return false;
	}

	// for each selected palette index, find the closest quantized color
	// group[i] = index into quantizedColors that this selected index maps to
	int mapping[palette::PaletteMaxColors];
	for (int i = 0; i < selectedCount; ++i) {
		float minDist = FLT_MAX;
		int bestMatch = 0;
		const color::RGBA c = inputColors[i];
		for (int q = 0; q < quantizedCount; ++q) {
			const float dist = color::getDistance(c, quantizedColors[q], color::Distance::Approximation);
			if (dist < minDist) {
				minDist = dist;
				bestMatch = q;
			}
		}
		mapping[i] = bestMatch;
	}

	// for each quantized color group, pick the first selected index as the "keeper",
	// remap voxels from all other indices in the group to the keeper, then clear them
	for (int q = 0; q < quantizedCount; ++q) {
		int keeperSelectedIdx = -1;
		core::Buffer<uint8_t> srcPalIdx;
		for (int i = 0; i < selectedCount; ++i) {
			if (mapping[i] != q) {
				continue;
			}
			if (keeperSelectedIdx == -1) {
				keeperSelectedIdx = i;
			} else {
				srcPalIdx.push_back(selectedIndices[i]);
			}
		}
		if (keeperSelectedIdx == -1) {
			continue;
		}
		const uint8_t keeperPalIdx = selectedIndices[keeperSelectedIdx];
		// set the keeper to the quantized color
		palette.setColor(keeperPalIdx, quantizedColors[q]);

		if (!srcPalIdx.empty()) {
			// remap voxels from the other indices to the keeper
			const voxel::Voxel replacementVoxel = voxel::createVoxel(palette, keeperPalIdx);
			voxel::RawVolumeWrapper wrapper = _modifier->createRawVolumeWrapper(v);
			auto func = [&wrapper, &srcPalIdx, replacementVoxel](int x, int y, int z, const voxel::Voxel &voxel) {
				for (uint8_t srcPal : srcPalIdx) {
					if (voxel.getColor() == srcPal) {
						wrapper.setVoxel(x, y, z, replacementVoxel);
						break;
					}
				}
			};
			voxelutil::visitVolumeParallel(wrapper, func);
			modified(node.id(), wrapper.dirtyRegion());

			// clear the colors that were quantized away
			for (uint8_t idx : srcPalIdx) {
				palette.setColor(idx, color::RGBA(0, 0, 0, 0));
			}
		}
	}

	palette.markSave();
	palette.markDirty();
	return true;
}

bool SceneManager::nodeQuantizeColors(int nodeId, const core::Buffer<uint8_t> &selectedIndices, int targetColorCount) {
	beforeSceneMutation();
	if (isLocked()) {
		return false;
	}
	if (scenegraph::SceneGraphNode *node = sceneGraphNode(nodeId)) {
		return nodeQuantizeColors(*node, selectedIndices, targetColorCount);
	}
	return false;
}

bool SceneManager::nodeAdjustColors(const core::UUID &nodeUUID, const core::Buffer<uint8_t> &indices, float brighterFactor,
									float darkerFactor, int warmer, int colder) {
	beforeSceneMutation();
	if (isLocked() || indices.empty()) {
		return false;
	}
	scenegraph::SceneGraphNode *node = sceneGraphModelNodeByUUID(nodeUUID);
	if (node == nullptr) {
		return false;
	}
	palette::Palette &palette = node->palette();
	bool changed = false;
	for (uint8_t idx : indices) {
		if (idx >= palette.colorCount()) {
			continue;
		}
		color::RGBA rgba = palette.color(idx);
		if (rgba.a == 0) {
			continue;
		}
		if (brighterFactor > 0.0f) {
			rgba = color::brighter(rgba, brighterFactor);
		}
		if (darkerFactor > 0.0f) {
			rgba = color::darker(rgba, darkerFactor);
		}
		if (warmer > 0) {
			rgba.r = (uint8_t)core_min(255, (int)rgba.r + warmer);
			rgba.b = (uint8_t)core_max(0, (int)rgba.b - warmer);
		}
		if (colder > 0) {
			rgba.r = (uint8_t)core_max(0, (int)rgba.r - colder);
			rgba.b = (uint8_t)core_min(255, (int)rgba.b + colder);
		}
		if (rgba == palette.color(idx)) {
			continue;
		}
		palette.setColor(idx, rgba);
		changed = true;
	}
	if (!changed) {
		return false;
	}
	// Snapshot after the edit: undo resolves the previous palette from earlier states,
	// redo reapplies this stored post-change palette.
	memento::ScopedMementoGroup mementoGroup(*_mementoHandler, "adjustcolors");
	palette.markSave();
	palette.markDirty();
	_mementoHandler->markPaletteChange(_sceneGraph, *node);
	return true;
}

bool SceneManager::nodeGradientColors(const core::UUID &nodeUUID, const core::Buffer<uint8_t> &indices) {
	beforeSceneMutation();
	if (isLocked() || indices.size() < 2) {
		return false;
	}
	scenegraph::SceneGraphNode *node = sceneGraphModelNodeByUUID(nodeUUID);
	if (node == nullptr) {
		return false;
	}
	palette::Palette &palette = node->palette();
	core::Buffer<uint8_t> ordered;
	ordered.reserve(indices.size());
	// Keep the visual/UI order so the gradient follows how artists see the slots.
	for (int ui = 0; ui < palette.colorCount(); ++ui) {
		const uint8_t palIdx = palette.view().uiIndex((uint8_t)ui);
		for (uint8_t selected : indices) {
			if (selected == palIdx) {
				ordered.push_back(palIdx);
				break;
			}
		}
	}
	if (ordered.size() < 2) {
		return false;
	}
	const color::RGBA first = palette.color(ordered[0]);
	const color::RGBA last = palette.color(ordered[ordered.size() - 1]);
	if (first.a == 0 || last.a == 0) {
		return false;
	}
	const int steps = (int)ordered.size() - 1;
	for (int i = 0; i < (int)ordered.size(); ++i) {
		const float t = steps == 0 ? 0.0f : (float)i / (float)steps;
		palette.setColor(ordered[i], color::RGBA::mix(first, last, t));
	}
	// Snapshot after the edit so redo restores the gradient result.
	memento::ScopedMementoGroup mementoGroup(*_mementoHandler, "gradientcolors");
	palette.markSave();
	palette.markDirty();
	_mementoHandler->markPaletteChange(_sceneGraph, *node);
	return true;
}

bool SceneManager::nodeRemoveColor(int nodeId, uint8_t palIdx) {
	beforeSceneMutation();
	if (isLocked()) {
		return false;
	}
	if (scenegraph::SceneGraphNode *node = sceneGraphNode(nodeId)) {
		return nodeRemoveColor(*node, palIdx);
	}
	return false;
}

bool SceneManager::nodeDuplicateColor(scenegraph::SceneGraphNode &node, uint8_t palIdx) {
	beforeSceneMutation();
	palette::Palette &palette = node.palette();
	palette.duplicateColor(palIdx);
	palette.markSave();
	_mementoHandler->markPaletteChange(_sceneGraph, node);
	return true;
}

bool SceneManager::nodeDuplicateColor(int nodeId, uint8_t palIdx) {
	beforeSceneMutation();
	if (isLocked()) {
		return false;
	}
	if (scenegraph::SceneGraphNode *node = sceneGraphNode(nodeId)) {
		return nodeDuplicateColor(*node, palIdx);
	}
	return false;
}

bool SceneManager::nodeRemoveAlpha(scenegraph::SceneGraphNode &node, uint8_t palIdx) {
	beforeSceneMutation();
	palette::Palette &palette = node.palette();
	color::RGBA c = palette.color(palIdx);
	if (c.a == 255) {
		return false;
	}
	c.a = 255;
	palette.setColor(palIdx, c);
	palette.markSave();
	_mementoHandler->markPaletteChange(_sceneGraph, node);
	nodeUpdateVoxelType(node.id(), palIdx, voxel::VoxelType::Generic);
	return true;
}

bool SceneManager::nodeSetNormal(const core::UUID &nodeUUID, uint8_t index, const color::RGBA &normal) {
	beforeSceneMutation();
	if (isLocked() || index >= palette::NormalPaletteMaxNormals || normal.a == 0) {
		return false;
	}
	scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(nodeUUID);
	if (node == nullptr || !node->isModelNode()) {
		return false;
	}
	palette::NormalPalette &palette = node->normalPalette();
	if (index < palette.size() && palette.normal(index) == normal) {
		return true;
	}
	palette.setNormal(index, normal);
	palette.markSave();
	_mementoHandler->markNormalPaletteChange(_sceneGraph, *node);
	markDirty();
	return true;
}

bool SceneManager::nodeSwapNormals(const core::UUID &nodeUUID, uint8_t first, uint8_t second) {
	beforeSceneMutation();
	if (isLocked() || first >= palette::NormalPaletteMaxNormals || second >= palette::NormalPaletteMaxNormals ||
		first == second) {
		return false;
	}
	scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(nodeUUID);
	if (node == nullptr || !node->isModelNode()) {
		return false;
	}
	palette::NormalPalette &palette = node->normalPalette();
	const color::RGBA a = palette.normal(first);
	const color::RGBA b = palette.normal(second);
	if (a.a == 0 && b.a == 0) {
		return false;
	}
	memento::ScopedMementoGroup group(*_mementoHandler, "swap normals");
	voxel::RawVolumeWrapper wrapper(node->volume());
	voxelutil::visitVolumeParallel(wrapper, [&](int x, int y, int z, voxel::Voxel voxel) {
		if (voxel.getNormal() == first + NORMAL_PALETTE_OFFSET) {
			voxel.setNormal(second + NORMAL_PALETTE_OFFSET);
		} else if (voxel.getNormal() == second + NORMAL_PALETTE_OFFSET) {
			voxel.setNormal(first + NORMAL_PALETTE_OFFSET);
		} else {
			return;
		}
		wrapper.setVoxel(x, y, z, voxel);
	});
	if (wrapper.dirtyRegion().isValid()) {
		modified(node->id(), wrapper.dirtyRegion());
	}
	palette.setNormal(first, b);
	palette.setNormal(second, a);
	palette.markSave();
	_mementoHandler->markNormalPaletteChange(_sceneGraph, *node);
	markDirty();
	return true;
}

bool SceneManager::nodeResetMaterial(scenegraph::SceneGraphNode &node, uint8_t palIdx) {
	beforeSceneMutation();
	palette::Palette &palette = node.palette();
	palette.setMaterial(palIdx, {});
	palette.markSave();
	_mementoHandler->markPaletteChange(_sceneGraph, node);
	return true;
}

bool SceneManager::nodeResetMaterial(int nodeId, uint8_t palIdx) {
	beforeSceneMutation();
	if (isLocked()) {
		return false;
	}
	if (scenegraph::SceneGraphNode *node = sceneGraphNode(nodeId)) {
		return nodeResetMaterial(*node, palIdx);
	}
	return false;
}

bool SceneManager::nodeRemoveAlpha(int nodeId, uint8_t palIdx) {
	beforeSceneMutation();
	if (isLocked()) {
		return false;
	}
	if (scenegraph::SceneGraphNode *node = sceneGraphNode(nodeId)) {
		return nodeRemoveAlpha(*node, palIdx);
	}
	return false;
}

bool SceneManager::nodeSetMaterial(scenegraph::SceneGraphNode &node, uint8_t palIdx, palette::MaterialProperty material, float value) {
	beforeSceneMutation();
	palette::Palette &palette = node.palette();
	palette.setMaterialValue(palIdx, material, value);
	palette.markSave();
	_mementoHandler->markPaletteChange(_sceneGraph, node);
	return true;
}

bool SceneManager::nodeSetMaterialType(scenegraph::SceneGraphNode &node, uint8_t palIdx, palette::MaterialType type) {
	beforeSceneMutation();
	palette::Palette &palette = node.palette();
	palette.setMaterialType(palIdx, type);
	palette.markSave();
	_mementoHandler->markPaletteChange(_sceneGraph, node);
	return true;
}

bool SceneManager::nodeSetMaterial(int nodeId, uint8_t palIdx, palette::MaterialProperty material, float value) {
	beforeSceneMutation();
	if (isLocked()) {
		return false;
	}
	if (scenegraph::SceneGraphNode *node = sceneGraphNode(nodeId)) {
		return nodeSetMaterial(*node, palIdx, material, value);
	}
	return false;
}

bool SceneManager::nodeSetMaterialType(int nodeId, uint8_t palIdx, palette::MaterialType type) {
	beforeSceneMutation();
	if (isLocked()) {
		return false;
	}
	if (scenegraph::SceneGraphNode *node = sceneGraphNode(nodeId)) {
		return nodeSetMaterialType(*node, palIdx, type);
	}
	return false;
}

bool SceneManager::nodeSetColor(scenegraph::SceneGraphNode &node, uint8_t palIdx, const color::RGBA &color) {
	beforeSceneMutation();
	palette::Palette &palette = node.palette();
	const bool existingColor = palIdx < palette.colorCount();
	const bool oldHasAlpha = palette.color(palIdx).a != 255;
	const bool newHasAlpha = color.a != 255;
	if (existingColor) {
		if (oldHasAlpha && !newHasAlpha) {
			nodeUpdateVoxelType(node.id(), palIdx, voxel::VoxelType::Generic);
		} else if (!oldHasAlpha && newHasAlpha) {
			nodeUpdateVoxelType(node.id(), palIdx, voxel::VoxelType::Transparent);
		}
	}
	// Volume undo snapshots must keep the previous palette until alpha conversion is recorded.
	palette.setColor(palIdx, color);
	palette.markSave();
	_mementoHandler->markPaletteChange(_sceneGraph, node);
	return true;
}

bool SceneManager::nodeSetColor(int nodeId, uint8_t palIdx, const color::RGBA &color) {
	beforeSceneMutation();
	if (isLocked()) {
		return false;
	}
	if (scenegraph::SceneGraphNode *node = sceneGraphNode(nodeId)) {
		return nodeSetColor(*node, palIdx, color);
	}
	return false;
}

void SceneManager::nodeGroupRemoveNormals() {
	if (isLocked()) {
		return;
	}
	nodeForeachGroup([&](const core::UUID &nodeUUID) {
		nodeRemoveNormals(nodeUUID);
	});
}

bool SceneManager::nodeRemoveNormals(int nodeId) {
	beforeSceneMutation();
	if (isLocked()) {
		return false;
	}
	if (scenegraph::SceneGraphNode *node = sceneGraphNode(nodeId)) {
		if (!node->isAnyModelNode()) {
			return false;
		}
		voxel::RawVolume *v = _sceneGraph.resolveVolume(*node);
		if (v == nullptr) {
			return false;
		}
		voxel::RawVolumeWrapper wrapper = _modifier->createRawVolumeWrapper(v);
		auto func = [&wrapper](int x, int y, int z, const voxel::Voxel &voxel) {
			if (voxel.getNormal() == NO_NORMAL) {
				return;
			}
			voxel::Voxel newVoxel = voxel::createVoxel(voxel.getMaterial(), voxel.getColor(), NO_NORMAL, voxel.getFlags());
			newVoxel.setNormalReset();
			wrapper.setVoxel(x, y, z, newVoxel);
		};
		voxelutil::visitVolumeParallel(wrapper, func);
		modified(node->id(), wrapper.dirtyRegion(), SceneModifiedFlags::NoResetTrace);
		return true;
	}
	return false;
}

bool SceneManager::nodeActivate(int nodeId) {
	if (isLocked()) {
		return false;
	}
	if (nodeId == InvalidNodeId) {
		return false;
	}
	if (!_sceneGraph.hasNode(nodeId)) {
		Log::warn("Given node id %i doesn't exist", nodeId);
		return false;
	}
	if (_sceneGraph.activeNode() == nodeId) {
		return true;
	}
	Log::debug("Activate node %i", nodeId);
	stopAudioPreview();
	// cancel any in-progress brush operation before switching nodes
	_modifier->abort();
	const scenegraph::SceneGraphNode &node = _sceneGraph.node(nodeId);
	// a node switch will disable the locked axis as the positions might have changed anyway
	modifier().setLockedAxis(math::Axis::X | math::Axis::Y | math::Axis::Z, true);
	_sceneGraph.setActiveNode(nodeId);
	const palette::Palette &palette = node.palette();
	for (int i = 0; i < palette.colorCount(); ++i) {
		if (palette.color(i).a > 0) {
			_modifier->setCursorVoxel(voxel::createVoxel(palette, i));
			break;
		}
	}

	if (node.isModelNode()) {
		const voxel::Region& region = node.region();
		if (!region.containsPoint(referencePosition())) {
			const math::Vec3i pivot = region.getLowerCorner() + math::Vec3i(node.pivot() * math::Vec3f(region.getDimensionsInVoxels()));
			setReferencePosition(math::Vec3i(pivot));
		}
		if (!region.containsPoint(cursorPosition())) {
			setCursorPosition(region.getCenter(), voxel::FaceNames::Max);
		}
		resetLastTrace();
	}
	return true;
}

bool SceneManager::nodeActivate(const core::UUID &nodeUUID) {
	if (scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(nodeUUID)) {
		return nodeActivate(node->id());
	}
	return false;
}

bool SceneManager::nodeAddKeyFrame(const core::UUID &nodeUUID, scenegraph::FrameIndex frameIdx) {
	if (scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(nodeUUID)) {
		return nodeAddKeyFrame(node->id(), frameIdx);
	}
	return false;
}

bool SceneManager::nodeMoveKeyFrame(const core::UUID &nodeUUID, scenegraph::FrameIndex fromFrameIdx,
									scenegraph::FrameIndex toFrameIdx) {
	if (scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(nodeUUID)) {
		return nodeMoveKeyFrame(node->id(), fromFrameIdx, toFrameIdx);
	}
	return false;
}

bool SceneManager::nodeKeyFramesChanged(const core::UUID &nodeUUID) {
	if (scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(nodeUUID)) {
		return nodeKeyFramesChanged(node->id());
	}
	return false;
}

bool SceneManager::nodeRemoveKeyFrame(const core::UUID &nodeUUID, scenegraph::FrameIndex frameIdx) {
	if (scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(nodeUUID)) {
		return nodeRemoveKeyFrame(node->id(), frameIdx);
	}
	return false;
}

bool SceneManager::nodeRemoveKeyFrameByIndex(const core::UUID &nodeUUID, scenegraph::KeyFrameIndex keyFrameIdx) {
	if (scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(nodeUUID)) {
		return nodeRemoveKeyFrameByIndex(node->id(), keyFrameIdx);
	}
	return false;
}

bool SceneManager::nodeUpdateTransform(const core::UUID &nodeUUID, const math::Vec3f &angles, const math::Vec3f &scale,
										const math::Vec3f &translation, scenegraph::KeyFrameIndex keyFrameIdx, bool local) {
	if (scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(nodeUUID)) {
		return nodeUpdateTransform(node->id(), angles, scale, translation, keyFrameIdx, local);
	}
	return false;
}

bool SceneManager::nodeUpdateTransform(const core::UUID &nodeUUID, const math::Mat4f &matrix,
										scenegraph::KeyFrameIndex keyFrameIdx, bool local) {
	if (scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(nodeUUID)) {
		return nodeUpdateTransform(node->id(), matrix, keyFrameIdx, local);
	}
	return false;
}

bool SceneManager::nodeResetTransform(const core::UUID &nodeUUID, scenegraph::KeyFrameIndex keyFrameIdx) {
	if (scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(nodeUUID)) {
		return nodeResetTransform(node->id(), keyFrameIdx);
	}
	return false;
}

bool SceneManager::nodeTransformMirror(const core::UUID &nodeUUID, scenegraph::KeyFrameIndex keyFrameIdx, math::Axis axis) {
	if (scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(nodeUUID)) {
		return nodeTransformMirror(node->id(), keyFrameIdx, axis);
	}
	return false;
}

bool SceneManager::nodeUpdateKeyFrameLongRotation(const core::UUID &nodeUUID, scenegraph::KeyFrameIndex keyFrameIdx,
												  bool enabled) {
	if (isLocked()) {
		return false;
	}
	scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(nodeUUID);
	if (node == nullptr || keyFrameIdx < 0 || (size_t)keyFrameIdx >= node->keyFrames()->size()) {
		return false;
	}
	scenegraph::SceneGraphKeyFrame &keyFrame = node->keyFrame(keyFrameIdx);
	if (keyFrame.longRotation == enabled) {
		return true;
	}
	keyFrame.longRotation = enabled;
	_sceneGraph.markKeyFramesDirty(node->id());
	_mementoHandler->markKeyFramesChange(_sceneGraph, *node);
	markDirty();
	return true;
}

bool SceneManager::nodeUpdateKeyFrameEvent(const core::UUID &nodeUUID, scenegraph::KeyFrameIndex keyFrameIdx,
										   bool enabled) {
	if (isLocked()) {
		return false;
	}
	scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(nodeUUID);
	if (!node || !scenegraph::SceneGraph::supportsAnimationEvents(*node) || keyFrameIdx < 0 ||
		(size_t)keyFrameIdx >= node->keyFrames()->size()) {
		return false;
	}
	scenegraph::SceneGraphKeyFrame &keyframe = node->keyFrame(keyFrameIdx);
	if (keyframe.triggerEvent != enabled) {
		keyframe.triggerEvent = enabled;
		nodeKeyFramesChanged(*node);
	}
	return true;
}

bool SceneManager::nodeUpdateKeyFrameInterpolation(const core::UUID &nodeUUID, scenegraph::KeyFrameIndex keyFrameIdx,
													scenegraph::InterpolationType interpolation) {
	if (scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(nodeUUID)) {
		return nodeUpdateKeyFrameInterpolation(node->id(), keyFrameIdx, interpolation);
	}
	return false;
}

bool SceneManager::nodeUpdatePivot(const core::UUID &nodeUUID, const math::Vec3f &pivot) {
	if (scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(nodeUUID)) {
		return nodeUpdatePivot(node->id(), pivot);
	}
	return false;
}

bool SceneManager::nodeShiftAllKeyframes(const core::UUID &nodeUUID, const math::Vec3f &shift) {
	if (scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(nodeUUID)) {
		return nodeShiftAllKeyframes(node->id(), shift);
	}
	return false;
}

bool SceneManager::nodeCalculateNormals(const core::UUID &nodeUUID, voxel::Connectivity connectivity, bool recalcAll,
										bool fillAndHollow) {
	if (scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(nodeUUID)) {
		return nodeCalculateNormals(node->id(), connectivity, recalcAll, fillAndHollow);
	}
	return false;
}

bool SceneManager::nodePasteAsNewNode(const core::UUID &nodeUUID) {
	if (scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(nodeUUID)) {
		return nodePasteAsNewNode(node->id());
	}
	return false;
}

bool SceneManager::nodeCut(const core::UUID &nodeUUID) {
	if (scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(nodeUUID)) {
		return nodeCut(node->id());
	}
	return false;
}

bool SceneManager::nodeRemoveNormals(const core::UUID &nodeUUID) {
	if (scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(nodeUUID)) {
		return nodeRemoveNormals(node->id());
	}
	return false;
}

bool SceneManager::nodeDuplicateColor(const core::UUID &nodeUUID, uint8_t palIdx) {
	if (scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(nodeUUID)) {
		return nodeDuplicateColor(node->id(), palIdx);
	}
	return false;
}

bool SceneManager::nodeRemoveColor(const core::UUID &nodeUUID, uint8_t palIdx) {
	if (scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(nodeUUID)) {
		return nodeRemoveColor(node->id(), palIdx);
	}
	return false;
}

bool SceneManager::nodeSetMaterial(const core::UUID &nodeUUID, uint8_t palIdx, palette::MaterialProperty material,
								   float value) {
	if (scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(nodeUUID)) {
		return nodeSetMaterial(node->id(), palIdx, material, value);
	}
	return false;
}

bool SceneManager::nodeSetMaterialType(const core::UUID &nodeUUID, uint8_t palIdx, palette::MaterialType type) {
	if (scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(nodeUUID)) {
		return nodeSetMaterialType(node->id(), palIdx, type);
	}
	return false;
}

bool SceneManager::nodeSetColor(const core::UUID &nodeUUID, uint8_t palIdx, const color::RGBA &color) {
	if (scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(nodeUUID)) {
		return nodeSetColor(node->id(), palIdx, color);
	}
	return false;
}

void SceneManager::nodeResize(const core::UUID &nodeUUID, const voxel::Region &region) {
	if (scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(nodeUUID)) {
		nodeResize(node->id(), region);
	}
}

void SceneManager::nodeResize(const core::UUID &nodeUUID, const math::Vec3i &size) {
	if (scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(nodeUUID)) {
		nodeResize(node->id(), size);
	}
}

void SceneManager::nodeRescaleContent(const core::UUID &nodeUUID, const math::Vec3i &targetSize) {
	if (scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(nodeUUID)) {
		nodeRescaleContent(node->id(), targetSize);
	}
}

void SceneManager::nodeBakeTransform(const core::UUID &nodeUUID) {
	if (scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(nodeUUID)) {
		nodeBakeTransform(node->id());
	}
}

bool SceneManager::empty() const {
	return _sceneGraph.empty();
}

void SceneManager::setActiveCamera(video::Camera *camera, bool fixedCamera) {
	_fixedCamera = fixedCamera;
	if (_camera == camera) {
		return;
	}
	_camera = camera;
	resetLastTrace();
}

const io::FileDescription &SceneManager::filename() const {
	return _sceneFile;
}

core::String SceneManager::projectFilename() const {
	const io::FormatDescription &nativeFormat = voxelformat::VENGIFormat::format();
	if (_sceneFile.desc == nativeFormat && io::isA(_sceneFile.name, nativeFormat)) {
		return _sceneFile.name;
	}
	return {};
}

core::String SceneManager::getSuggestedFilename(const core::String &extension) const {
	if (extension.first() == '.') {
		return getSuggestedFilename(extension.substr(1));
	}
	if (extension.empty()) {
		const core::String project = projectFilename();
		if (!project.empty()) {
			return project;
		}
	}
	const core::String ext = extension.empty() ? voxelformat::VENGIFormat::format().mainExtension() : extension;
	if (_sceneFile.empty()) {
		return "scene." + ext;
	}
	const core::String filename = core::string::extractFilenameWithExtension(_sceneFile.name);
	const core::String sourceExt = io::getFormatExtension(filename, voxelformat::voxelLoad());
	const core::String stem = sourceExt.empty() ? core::string::stripExtension(filename)
										   : filename.substr(0, filename.size() - sourceExt.size() - 1);
	return core::string::extractDir(_sceneFile.name) + stem + "." + ext;
}

const voxel::Region &SceneManager::sliceRegion() const {
	return _sceneRenderer->sliceRegion();
}

void SceneManager::setSliceRegion(const voxel::Region &region) {
	_sceneRenderer->setSliceRegion(region);
}

bool SceneManager::isSliceModeActive() const {
	return _sceneRenderer->isSliceModeActive();
}


const voxel::Voxel &SceneManager::hitCursorVoxel() const {
	return _modifier->hitCursorVoxel();
}

const math::Vec3i &SceneManager::cursorPosition() const {
	return _modifier->cursorPosition();
}

const math::Vec3i &SceneManager::referencePosition() const {
	return _modifier->referencePosition();
}

const Modifier &SceneManager::modifier() const {
	return *_modifier;
}

Modifier &SceneManager::modifier() {
	return *_modifier;
}

voxelgenerator::LUAApi &SceneManager::luaApi() {
	return *_luaApi;
}


const voxelrender::CameraMovement &SceneManager::cameraMovement() const {
	return *_camMovement;
}

voxelrender::CameraMovement &SceneManager::cameraMovement() {
	return *_camMovement;
}

float SceneManager::audioPreviewPosition(const core::UUID &nodeUUID) const {
	if (_audioPreviewNode != nodeUUID || !_soundManager->isSoundPlaying(_audioPreview)) {
		return -1.0f;
	}
	return _soundManager->playbackPosition(_audioPreview);
}

bool SceneManager::playAudioPreview(const core::UUID &nodeUUID, float position) {
	const scenegraph::SceneGraphNodeData *node = scenegraph::toDataNode(sceneGraphNodeByUUID(nodeUUID));
	if (!node || !node->audioDataFormat() || !node->hasBlobData()) {
		return false;
	}
	if (position > 0.0f && _audioPreviewNode == nodeUUID && _soundManager->isSoundPlaying(_audioPreview)) {
		return _soundManager->seekSound(_audioPreview, position);
	}
	stopAudioPreview();
	_audioPreview = playNodeSound(*node, node->audioLoop());
	if (_audioPreview && position != 0.0f && !_soundManager->seekSound(_audioPreview, position)) {
		stopAudioPreview();
	}
	if (_audioPreview) {
		_audioPreviewNode = nodeUUID;
		return true;
	}
	return false;
}

sound::SoundHandle SceneManager::playNodeSound(const scenegraph::SceneGraphNodeData &node, bool loop) {
	const scenegraph::SceneGraphNodeBlobData &blob = node.blobData();
	if (!blob) {
		return nullptr;
	}
	sound::SoundHandle handle = _soundManager->loadSound(blob->data(), blob->size(), true);
	if (_soundManager->playSound(handle, node.audioVolume(), node.audioPitch(), loop,
								 node.property(scenegraph::PropAudioChannel))) {
		return handle;
	}
	_soundManager->freeSound(handle);
	return nullptr;
}

void SceneManager::updateSceneScriptSounds() {
	for (size_t i = _sceneScriptSounds.size(); i > 0; --i) {
		sound::SoundHandle handle = _sceneScriptSounds[i - 1];
		if (!_soundManager->isSoundPlaying(handle)) {
			_soundManager->freeSound(handle);
			_sceneScriptSounds.erase(i - 1);
		}
	}
}

void SceneManager::stopSceneScriptSounds() {
	_ambientSounds.stop(*_soundManager);
	for (sound::SoundHandle handle : _sceneScriptSounds) {
		_soundManager->freeSound(handle);
	}
	_sceneScriptSounds.clear();
}

void SceneManager::handleSceneScriptEvents(const scenegraph::SceneGraph &graph,
										   const scenegraph::ISceneRuntime &runtime, scenegraph::FrameIndex frame,
										   bool animationEvents) {
	for (const scenegraph::SceneScriptEvent &event : runtime.events()) {
		if (event.frame != InvalidFrame && !animationEvents) {
			continue;
		}
		if (!graph.hasNode(event.nodeId)) {
			continue;
		}
		switch (event.type) {
		case scenegraph::SceneScriptEvent::Type::PlaySound: {
			const scenegraph::SceneGraphNodeData *audio = scenegraph::toDataNode(&graph.node(event.nodeId));
			if (audio && _sceneScriptSounds.size() < MaxSceneScriptSounds) {
				if (sound::SoundHandle handle = playNodeSound(*audio, false)) {
					_sceneScriptSounds.push_back(handle);
				}
			}
			break;
		}
		case scenegraph::SceneScriptEvent::Type::MetricGauge:
		case scenegraph::SceneScriptEvent::Type::MetricCount:
			break;
		case scenegraph::SceneScriptEvent::Type::EmitParticles:
			if (!_sceneScriptParticles.running()) {
				_sceneScriptParticles.start(graph);
			}
			_sceneScriptParticles.setSceneFrame(event.frame == InvalidFrame ? frame : event.frame);
			_sceneScriptParticles.emit(event.nodeId, event.frame != InvalidFrame);
			break;
		}
	}
}

void SceneManager::stopAudioPreview() {
	_soundManager->freeSound(_audioPreview);
	_audioPreview = nullptr;
	_audioPreviewNode = core::UUID{};
}

void SceneManager::stopAudioPreview(const core::UUID &nodeUUID) {
	if (_audioPreviewNode == nodeUUID) {
		stopAudioPreview();
	}
}

sound::SoundManager &SceneManager::soundManager() {
	return *_soundManager;
}


const memento::MementoHandler &SceneManager::mementoHandler() const {
	return *_mementoHandler;
}

memento::MementoHandler &SceneManager::mementoHandler() {
	return *_mementoHandler;
}

bool SceneManager::setNewVolume(const core::UUID &nodeUUID, voxel::RawVolume *volume, bool deleteMesh) {
	if (scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(nodeUUID)) {
		return setNewVolume(node->id(), volume, deleteMesh);
	}
	return false;
}

bool SceneManager::startSceneJob(SceneJobType type, const core::UUID &nodeUUID) {
	if (sceneGraphModelNodeByUUID(nodeUUID) == nullptr) {
		return false;
	}
	SceneJobRequest request;
	request.type = type;
	request.nodeUUID = nodeUUID;
	return startSceneJob(core::move(request));
}

bool SceneManager::nodeSave(const core::UUID &nodeUUID, const core::String &file) {
	if (const scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(nodeUUID)) {
		return nodeSave(node->id(), file);
	}
	return false;
}

int SceneManager::nodeColorToNewNode(const core::UUID &nodeUUID, const voxel::Voxel voxelColor) {
	if (scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(nodeUUID)) {
		return nodeColorToNewNode(node->id(), voxelColor);
	}
	return InvalidNodeId;
}

int SceneManager::nodeColorToNewNode(const core::UUID &nodeUUID, const core::Buffer<uint8_t> &paletteIndices) {
	if (scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(nodeUUID)) {
		return nodeColorToNewNode(node->id(), paletteIndices);
	}
	return InvalidNodeId;
}

void SceneManager::nodeCrop(const core::UUID &nodeUUID) {
	if (scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(nodeUUID)) {
		nodeCrop(node->id());
	}
}

void SceneManager::nodeSplitObjects(const core::UUID &nodeUUID) {
	if (scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(nodeUUID)) {
		nodeSplitObjects(node->id());
	}
}

void SceneManager::nodeScaleDown(const core::UUID &nodeUUID) {
	if (scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(nodeUUID)) {
		nodeScaleDown(node->id());
	}
}

void SceneManager::nodeScaleUp(const core::UUID &nodeUUID) {
	if (scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(nodeUUID)) {
		nodeScaleUp(node->id());
	}
}

bool SceneManager::nodeResizeAsync(const core::UUID &nodeUUID, const voxel::Region &region) {
	if (sceneGraphNodeByUUID(nodeUUID) == nullptr) {
		return false;
	}
	SceneJobRequest request;
	request.type = SceneJobType::ResizeVolume;
	request.nodeUUID = nodeUUID;
	request.region = region;
	return startSceneJob(core::move(request));
}

bool SceneManager::nodeResizeAsync(const core::UUID &nodeUUID, const math::Vec3i &size) {
	voxel::RawVolume *v = volume(nodeUUID);
	if (v == nullptr) {
		return false;
	}
	voxel::Region region = v->region();
	region.shiftUpperCorner(size);
	return nodeResizeAsync(nodeUUID, region);
}

bool SceneManager::nodeColorToNewNodeAsync(const core::UUID &nodeUUID, const core::Buffer<uint8_t> &paletteIndices) {
	if (sceneGraphNodeByUUID(nodeUUID) == nullptr) {
		return false;
	}
	SceneJobRequest request;
	request.type = SceneJobType::ColorToModel;
	request.nodeUUID = nodeUUID;
	request.paletteIndices = paletteIndices;
	return startSceneJob(core::move(request));
}

bool SceneManager::nodeCopy(const core::UUID &nodeUUID) {
	if (scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(nodeUUID)) {
		return nodeCopy(node->id());
	}
	return false;
}

bool SceneManager::nodePaste(const core::UUID &nodeUUID, const math::Vec3i &pos) {
	if (scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(nodeUUID)) {
		return nodePaste(node->id(), pos);
	}
	return false;
}

bool SceneManager::nodeGlobalCopy(const core::UUID &nodeUUID) {
	if (scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(nodeUUID)) {
		return nodeGlobalCopy(node->id());
	}
	return false;
}

bool SceneManager::nodeGlobalPaste(const core::UUID &nodeUUID, const math::Vec3i &pos) {
	if (scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(nodeUUID)) {
		return nodeGlobalPaste(node->id(), pos);
	}
	return false;
}

int SceneManager::mergeNodes(const core::UUID &nodeUUID1, const core::UUID &nodeUUID2) {
	const scenegraph::SceneGraphNode *node1 = sceneGraphNodeByUUID(nodeUUID1);
	const scenegraph::SceneGraphNode *node2 = sceneGraphNodeByUUID(nodeUUID2);
	if (node1 == nullptr || node2 == nullptr) {
		return InvalidNodeId;
	}
	return mergeNodes(node1->id(), node2->id());
}

bool SceneManager::splatMerge(const core::UUID &sourceNodeUUID) {
	if (scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(sourceNodeUUID)) {
		return splatMerge(node->id());
	}
	return false;
}

int SceneManager::addModelAdjacent(const core::UUID &sourceNodeUUID, voxel::FaceNames face) {
	if (scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(sourceNodeUUID)) {
		return addModelAdjacent(node->id(), face);
	}
	return InvalidNodeId;
}

void SceneManager::nodeUpdateVoxelType(const core::UUID &nodeUUID, uint8_t palIdx, voxel::VoxelType newType) {
	if (scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(nodeUUID)) {
		nodeUpdateVoxelType(node->id(), palIdx, newType);
	}
}

void SceneManager::nodeMoveVoxels(const core::UUID &nodeUUID, const math::Vec3i &m) {
	if (scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(nodeUUID)) {
		nodeMoveVoxels(node->id(), m);
	}
}

void SceneManager::nodeShift(const core::UUID &nodeUUID, const math::Vec3i &m) {
	if (scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(nodeUUID)) {
		nodeShift(node->id(), m);
	}
}

void SceneManager::nodeRemoveUnusedColors(const core::UUID &nodeUUID, bool reindexPalette) {
	if (scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(nodeUUID)) {
		nodeRemoveUnusedColors(node->id(), reindexPalette);
	}
}

bool SceneManager::nodeReduceColors(const core::UUID &nodeUUID, const core::Buffer<uint8_t> &srcPalIdx,
									uint8_t targetPalIdx) {
	if (scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(nodeUUID)) {
		return nodeReduceColors(*node, srcPalIdx, targetPalIdx);
	}
	return false;
}

bool SceneManager::nodeQuantizeColors(const core::UUID &nodeUUID, const core::Buffer<uint8_t> &selectedIndices,
									  int targetColorCount) {
	if (scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(nodeUUID)) {
		return nodeQuantizeColors(*node, selectedIndices, targetColorCount);
	}
	return false;
}

bool SceneManager::nodeRemoveAlpha(const core::UUID &nodeUUID, uint8_t palIdx) {
	if (scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(nodeUUID)) {
		return nodeRemoveAlpha(*node, palIdx);
	}
	return false;
}

bool SceneManager::nodeResetMaterial(const core::UUID &nodeUUID, uint8_t palIdx) {
	if (scenegraph::SceneGraphNode *node = sceneGraphNodeByUUID(nodeUUID)) {
		return nodeResetMaterial(*node, palIdx);
	}
	return false;
}

} // namespace voxedit
