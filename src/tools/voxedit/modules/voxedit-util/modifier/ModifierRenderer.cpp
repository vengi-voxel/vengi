/**
 * @file
 */

#include "color/ColorUtil.h"
#include "ModifierRenderer.h"
#include "../AxisUtil.h"
#include "../Config.h"
#include "core/Log.h"
#include "core/TimeProvider.h"
#include "math/Axis.h"
#include "palette/Palette.h"
#include "scenegraph/SceneUtil.h"
#include "video/Camera.h"
#include "video/ScopedPolygonMode.h"
#include "video/ScopedState.h"
#include "video/ShapeBuilder.h"
#include "video/Types.h"
#include "ui/Style.h"
#include "math/Mat4f.h"
#include "math/Vec4f.h"
#include "math/Vec3i.h"
#include "math/Vec3f.h"
#include "math/Vec2f.h"

namespace voxedit {

ModifierRenderer::ModifierRenderer(const core::TimeProviderPtr &timeProvider)
	: _meshState(core::make_shared<voxel::MeshState>()), _volumeRenderer(timeProvider) {
}

ModifierRenderer::ModifierRenderer(const core::TimeProviderPtr &timeProvider, const voxel::MeshStatePtr &meshState)
	: _meshState(meshState), _volumeRenderer(timeProvider) {
}

bool ModifierRenderer::init() {
	_showGrid = core::getVar(cfg::VoxEditShowgrid);
	_showLockedAxis = core::getVar(cfg::VoxEditShowlockedaxis);
	_showAABB = core::getVar(cfg::VoxEditShowaabb);
	_planeSize = core::getVar(cfg::VoxEditPlaneSize);
	_showPlane = core::getVar(cfg::VoxEditShowPlane);
	if (!_shapeRenderer.init()) {
		Log::error("Failed to initialize the shape renderer");
		return false;
	}
	if (!_gridRenderer.init()) {
		Log::error("Failed to initialize the grid renderer");
		return false;
	}

	_meshState->construct();
	if (!_meshState->init()) {
		Log::error("Failed to initialize the mesh state");
		return false;
	}

	_volumeRenderer.construct();
	if (!_volumeRenderer.init(_meshState->hasNormals())) {
		Log::error("Failed to initialize the volume renderer");
		return false;
	}

	_shapeBuilder.clear();
	_shapeBuilder.setColor(color::alpha(color::SteelBlue(), 0.8f));
	_shapeBuilder.sphere(8, 6, 0.5f);
	_shapeRenderer.createOrUpdate(_referencePointMesh, _shapeBuilder);

	return true;
}

void ModifierRenderer::shutdown() {
	_mirrorMeshIndex = -1;
	_highlightMesh = -1;
	for (int i = 0; i < 3; ++i) {
		_lockedAxisIndices[i] = -1;
	}
	_voxelCursorMesh = -1;
	_referencePointMesh = -1;
	for (int i = 0; i < lengthof(_aabbMeshes); ++i) {
		_aabbMeshes[i] = -1;
	}
	_gridRenderer.shutdown();
	_shapeRenderer.shutdown();
	_shapeBuilder.shutdown();
	_volumeRenderer.shutdown();
	// the volumes in this state belong to the brush
	(void)_meshState->shutdown();
}

void ModifierRenderer::updateCursor(const voxel::Voxel& voxel, voxel::FaceNames face, bool flip) {
	_shapeBuilder.clear();
	video::ShapeBuilderCube flags = video::ShapeBuilderCube::All;
	switch (face) {
	case voxel::FaceNames::PositiveX:
		if (flip) {
			flags = video::ShapeBuilderCube::Left;
		} else {
			flags = video::ShapeBuilderCube::Right;
		}
		break;
	case voxel::FaceNames::PositiveY:
		if (flip) {
			flags = video::ShapeBuilderCube::Bottom;
		} else {
			flags = video::ShapeBuilderCube::Top;
		}
		break;
	case voxel::FaceNames::PositiveZ:
		if (flip) {
			flags = video::ShapeBuilderCube::Back;
		} else {
			flags = video::ShapeBuilderCube::Front;
		}
		break;
	case voxel::FaceNames::NegativeX:
		if (flip) {
			flags = video::ShapeBuilderCube::Right;
		} else {
			flags = video::ShapeBuilderCube::Left;
		}
		break;
	case voxel::FaceNames::NegativeY:
		if (flip) {
			flags = video::ShapeBuilderCube::Top;
		} else {
			flags = video::ShapeBuilderCube::Bottom;
		}
		break;
	case voxel::FaceNames::NegativeZ:
		if (flip) {
			flags = video::ShapeBuilderCube::Front;
		} else {
			flags = video::ShapeBuilderCube::Back;
		}
		break;
	case voxel::FaceNames::Max:
		return;
	}
	_shapeBuilder.setColor(color::alpha(color::Red(), 0.6f));
	_shapeBuilder.cube(math::Vec3f(0.0f), math::Vec3f(1.0f), flags);
	_shapeRenderer.createOrUpdate(_voxelCursorMesh, _shapeBuilder);
}

void ModifierRenderer::clearBrushVolumes() {
	updateBrushVolume(0, nullptr, nullptr);
	updateBrushVolume(1, nullptr, nullptr);
	for (int i = 0; i < lengthof(_aabbMeshes); ++i) {
		_shapeRenderer.deleteMesh(_aabbMeshes[i]);
		_aabbMeshes[i] = -1;
	}
}

void ModifierRenderer::clear() {
	_volumeRenderer.clear(_meshState);
	for (int i = 0; i < lengthof(_aabbMeshes); ++i) {
		_shapeRenderer.deleteMesh(_aabbMeshes[i]);
		_aabbMeshes[i] = -1;
	}
}

void ModifierRenderer::updateBrushVolume(int idx, voxel::RawVolume *volume, palette::Palette *palette, palette::NormalPalette *normalPalette) {
	if (_meshState->volume(idx) == volume) {
		return;
	}
	// Note: We don't delete the returned old volume because ownership stays with the caller (Modifier)
	// The caller manages the volume lifetime via ScopedPtr
	(void)_volumeRenderer.setVolume(_meshState, idx, volume, palette, normalPalette, true);
	if (volume != nullptr) {
		_volumeRenderer.scheduleRegionExtraction(_meshState, idx, volume->region());
	}
}

void ModifierRenderer::updateBrushVolume(int idx, const voxel::Region &region, color::RGBA color) {
	core_assert(idx >= 0 && idx < lengthof(_aabbMeshes));
	_shapeBuilder.clear();
	_shapeBuilder.setColor(color::fromRGBA(color));
	_shapeBuilder.cube(region.getLowerCorner(), region.getUpperCorner() + 1);
	_shapeRenderer.createOrUpdate(_aabbMeshes[idx], _shapeBuilder);
}

void ModifierRenderer::updateBrushOutline(int idx, const voxel::Region &region, color::RGBA color) {
	core_assert(idx >= 0 && idx < lengthof(_aabbMeshes));
	_shapeBuilder.clear();
	_shapeBuilder.setColor(color::fromRGBA(color));
	_shapeBuilder.aabb(region.getLowerCornerf(), region.getUpperCornerf() + 1.0f, 2.0f);
	_shapeRenderer.createOrUpdate(_aabbMeshes[idx], _shapeBuilder);
}

void ModifierRenderer::updateBrushPolylineOutline(int idx, const core::Buffer<math::Vec3f> &points, color::RGBA color) {
	core_assert(idx >= 0 && idx < lengthof(_aabbMeshes));
	_shapeBuilder.clear();
	if (points.size() < 2) {
		_shapeRenderer.deleteMesh(_aabbMeshes[idx]);
		_aabbMeshes[idx] = -1;
		return;
	}
	_shapeBuilder.setColor(color::fromRGBA(color));
	// thickness <= 1 keeps real line primitives; > 1 wrongly builds cubes in ShapeBuilder::line
	for (size_t i = 0; i < points.size(); ++i) {
		const math::Vec3f &a = points[i];
		const math::Vec3f &b = points[(i + 1) % points.size()];
		_shapeBuilder.line(a, b);
	}
	_shapeRenderer.createOrUpdate(_aabbMeshes[idx], _shapeBuilder);
}

void ModifierRenderer::renderBrushVolume(voxelrender::RenderContext &renderContext, const video::Camera &camera, const math::Mat4f &model) {
	_meshState->extractAllPending();
	if (_meshState->volume(0) != nullptr) {
		_meshState->setModelMatrix(0, model, math::Vec3f(0.0f), math::Vec3f(0.0f));
	}
	if (_meshState->volume(1) != nullptr) {
		_meshState->setModelMatrix(1, model, math::Vec3f(0.0f), math::Vec3f(0.0f));
	}
	_volumeRenderer.update(_meshState);
	_volumeRenderer.render(_meshState, renderContext, camera, false);
}

void ModifierRenderer::updateMirrorPlane(math::Axis axis, const math::Vec3i &mirrorPos, const voxel::Region &region) {
	if (axis == math::Axis::None) {
		if (_mirrorMeshIndex != -1) {
			_shapeRenderer.deleteMesh(_mirrorMeshIndex);
			_mirrorMeshIndex = -1;
		}
		return;
	}

	const math::Vec4f color = color::alpha(color::LightGray(), 0.3f);
	updateShapeBuilderForPlane(_shapeBuilder, region, true, mirrorPos, axis, color);
	_shapeRenderer.createOrUpdate(_mirrorMeshIndex, _shapeBuilder);
}

void ModifierRenderer::updateLockedPlane(math::Axis lockedAxis, math::Axis axis, const math::Vec3i &cursorPosition, const voxel::Region &region) {
	if (axis == math::Axis::None) {
		return;
	}
	const int index = math::getIndexForAxis(axis);
	int32_t &meshIndex = _lockedAxisIndices[index];
	if ((lockedAxis & axis) == math::Axis::None) {
		if (meshIndex != -1) {
			_shapeRenderer.deleteMesh(meshIndex);
			meshIndex = -1;
		}
		return;
	}

	math::Vec4f color{0.0f};
	if (axis == math::Axis::X) {
		color = style::color(style::ColorAxisX);
	} else if (axis == math::Axis::Y) {
		color = style::color(style::ColorAxisY);
	} else if (axis == math::Axis::Z) {
		color = style::color(style::ColorAxisZ);
	}
	updateShapeBuilderForPlane(_shapeBuilder, region, false, cursorPosition, axis, color::alpha(color, 0.4f));
	_shapeRenderer.createOrUpdate(meshIndex, _shapeBuilder);
}

void ModifierRenderer::handleCommandBuffer() {
	core::DynamicArray<CommandEvent> cmds = popCommandBuffer();
	for (const CommandEvent &cmd : cmds) {
		switch (cmd.type) {
		case CommandType::HighlightRegion: {
			const voxel::Region region(
				math::Vec3i(cmd.highlightRegion.regionMins[0], cmd.highlightRegion.regionMins[1],
						   cmd.highlightRegion.regionMins[2]),
				math::Vec3i(cmd.highlightRegion.regionMaxs[0], cmd.highlightRegion.regionMaxs[1],
						   cmd.highlightRegion.regionMaxs[2]));
			const core::TimeProviderPtr &timeProvider = app::App::getInstance()->timeProvider();
			_highlightRegion = TimedRegion(region, timeProvider->tickNow(), cmd.highlightRegion.renderRegionMillis);
			if (_highlightMesh != -1 && (!region.isValid() || cmd.highlightRegion.renderRegionMillis == 0u)) {
				_shapeRenderer.deleteMesh(_highlightMesh);
				_highlightMesh = -1;
			}
			break;
		}
		}
	}
}

void ModifierRenderer::update(const ModifierRendererContext &ctx) {
	handleCommandBuffer();
	_previewErase = ctx.previewErase;

	if (ctx.cursorFace == voxel::FaceNames::Max) {
		_shapeRenderer.deleteMesh(_voxelCursorMesh);
		_voxelCursorMesh = -1;
	} else {
		const bool flip = voxel::isAir(ctx.voxelAtCursor.getMaterial());
		updateCursor(ctx.cursorVoxel, ctx.cursorFace, flip);
	}

	if (ctx.mirrorAxis != _lastMirrorAxis || ctx.mirrorPos != _lastMirrorPos ||
		ctx.activeRegion != _lastMirrorRegion) {
		updateMirrorPlane(ctx.mirrorAxis, ctx.mirrorPos, ctx.activeRegion);
		_lastMirrorAxis = ctx.mirrorAxis;
		_lastMirrorPos = ctx.mirrorPos;
		_lastMirrorRegion = ctx.activeRegion;
	}

	if (ctx.lockedAxis != _lastLockedAxis || ctx.cursorPosition != _cursorPosition ||
		ctx.activeRegion != _lastLockedAxisRegion) {
		updateLockedPlane(ctx.lockedAxis, math::Axis::X, ctx.cursorPosition, ctx.activeRegion);
		updateLockedPlane(ctx.lockedAxis, math::Axis::Y, ctx.cursorPosition, ctx.activeRegion);
		updateLockedPlane(ctx.lockedAxis, math::Axis::Z, ctx.cursorPosition, ctx.activeRegion);
		_lastLockedAxis = ctx.lockedAxis;
		_lastLockedAxisRegion = ctx.activeRegion;
	}

	_activeRegion = ctx.activeRegion;
	_cursorPosition = ctx.cursorPosition;
	_gridResolution = ctx.gridResolution;
	_referencePoint = math::Vec3f(ctx.referencePosition) + 0.5f;
	_gridRenderer.setRenderAABB(_showAABB->boolVal());
	_gridRenderer.setRenderGrid(_showGrid->boolVal());
	_gridRenderer.setGridResolution(_gridResolution);
	if (_activeRegion.isValid()) {
		_gridRenderer.update(scenegraph::toAABB(_activeRegion));
	}

	// Update brush preview volumes
	if (ctx.brushActive) {
		if (ctx.useSimplePreview) {
			// Simple AABB preview using shape rendering (filled)
			updateBrushVolume(0, nullptr, nullptr);
			updateBrushVolume(1, nullptr, nullptr);
			for (int i = 0; i < lengthof(_aabbMeshes); ++i) {
				_shapeRenderer.deleteMesh(_aabbMeshes[i]);
				_aabbMeshes[i] = -1;
			}
			if (ctx.simplePreviewRegion.isValid()) {
				updateBrushVolume(0, ctx.simplePreviewRegion, ctx.simplePreviewColor);
			}
			if (ctx.simpleMirrorPreviewRegion.isValid()) {
				updateBrushVolume(1, ctx.simpleMirrorPreviewRegion, ctx.simplePreviewColor);
			}
		} else {
			// Complex voxel-based preview, optionally with a surface-following radius ring
			if (ctx.showOutlinePreview && ctx.outlinePreviewPoints.size() >= 2) {
				updateBrushPolylineOutline(0, ctx.outlinePreviewPoints, ctx.outlinePreviewColor);
				if (ctx.outlineMirrorPreviewPoints.size() >= 2) {
					updateBrushPolylineOutline(1, ctx.outlineMirrorPreviewPoints, ctx.outlinePreviewColor);
				} else {
					_shapeRenderer.deleteMesh(_aabbMeshes[1]);
					_aabbMeshes[1] = -1;
				}
			} else {
				for (int i = 0; i < lengthof(_aabbMeshes); ++i) {
					_shapeRenderer.deleteMesh(_aabbMeshes[i]);
					_aabbMeshes[i] = -1;
				}
			}
			updateBrushVolume(0, ctx.previewVolume, ctx.palette, ctx.normalPalette);
			updateBrushVolume(1, ctx.previewMirrorVolume, ctx.palette, ctx.normalPalette);
		}
	} else {
		clear();
	}
}

void ModifierRenderer::renderGridPlane(const video::Camera &camera, const math::Mat4f &model,
									   const math::Vec3i &resolution) {
	if (!_showPlane->boolVal()) {
		return;
	}
	video::ScopedState depthTest(video::State::DepthTest, true);
	_gridRenderer.setColor(style::color(style::ColorGridBorder));
	_gridRenderer.setRenderPlane(true);
	_gridRenderer.setGridResolution(resolution);
	_gridRenderer.setPlaneGridSize(_planeSize->intVal());
	_gridRenderer.renderPlane(camera, model);
}

void ModifierRenderer::render(voxelrender::RenderContext &renderContext, const video::Camera &camera, const math::Mat4f &modelMatrix) {
	_gridRenderer.setColor(style::color(style::ColorGridBorder));
	video::ScopedState scopedDepth(video::State::DepthTest);
	video::depthFunc(video::CompareFunc::LessEqual);
	{
		const video::ScopedState blend(video::State::Blend, true);
		if (_activeRegion.isValid()) {
			_gridRenderer.renderForwardArrow(camera);
			renderGridPlane(camera, math::Mat4f::identity(), _gridResolution);
			_gridRenderer.render(camera, scenegraph::toAABB(_activeRegion), modelMatrix);
		}
		if (_showLockedAxis->boolVal()) {
			for (int i = 0; i < lengthof(_lockedAxisIndices); ++i) {
				_shapeRenderer.render(_lockedAxisIndices[i], camera, modelMatrix);
			}
		}
	}
	{
		const video::ScopedState depthTest(video::State::DepthTest, false);
		const video::ScopedState cullFace(video::State::CullFace, false);
		_shapeRenderer.render(_referencePointMesh, camera, math::translate(modelMatrix, _referencePoint));

		const math::Mat4f &translate = math::translate(modelMatrix, math::Vec3f(_cursorPosition));
		const math::Mat4f cursorMatrix = math::scale(translate, math::Vec3f(_gridResolution));
		_shapeRenderer.render(_voxelCursorMesh, camera, cursorMatrix);
	}

	const core::TimeProviderPtr &timeProvider = app::App::getInstance()->timeProvider();
	const uint64_t highlightMillis = _highlightRegion.remaining(timeProvider->tickNow());
	if (highlightMillis > 0u && _highlightRegion.value().isValid()) {
		video::ScopedPolygonMode solid(video::PolygonMode::Solid, math::Vec2f(1.0f, 1.0f));
		_shapeBuilder.clear();
		_shapeBuilder.setColor(style::color(style::ColorHighlightArea));
		_shapeBuilder.cube(_highlightRegion.value().getLowerCornerf(), _highlightRegion.value().getUpperCornerf() + 1.0f);
		_shapeRenderer.createOrUpdate(_highlightMesh, _shapeBuilder);
		_shapeRenderer.render(_highlightMesh, camera, modelMatrix);
		video::polygonOffset(math::Vec2f(0.0f));
	}

	const bool hasPreview = _meshState->volume(0) != nullptr || _meshState->volume(1) != nullptr ||
							_aabbMeshes[0] >= 0 || _aabbMeshes[1] >= 0;
	if (hasPreview && renderContext.surfaceOverlay.begin(renderContext.frameBuffer.dimension())) {
		const video::ScopedState depthMask(video::State::DepthMask, true);
		const video::ScopedState previewBlend(video::State::Blend, false);
		for (int i = 0; i < lengthof(_aabbMeshes); ++i) {
			_shapeRenderer.render(_aabbMeshes[i], camera, modelMatrix);
		}
		renderBrushVolume(renderContext, camera, modelMatrix);
		renderContext.surfaceOverlay.end(_previewErase ? math::Vec4f(0.95f, 0.12f, 0.08f, 0.75f) : math::Vec4f(0.0f));
	}

	const video::ScopedState blend(video::State::Blend, true);
	_shapeRenderer.render(_mirrorMeshIndex, camera, modelMatrix);
}

void ModifierRenderer::waitForPendingExtractions() {
	_meshState->extractAllPending();
}

} // namespace voxedit
