/**
 * @file
 */

#pragma once

#include "palette/Palette.h"
#include "render/ShapeRenderer.h"
#include "scenegraph/SceneGraph.h"
#include "testcore/TestApp.h"
#include "voxel/MeshState.h"
#include "voxelrender/RawVolumeRenderer.h"
#include "voxelrender/RenderContext.h"
#include "math/Mat4f.h"

class TestVolumeRenderer : public TestApp {
private:
	using Super = TestApp;
	voxelrender::RawVolumeRenderer _renderer;
	voxel::MeshStatePtr _meshState;
	voxelrender::RenderContext _renderContext;
	palette::Palette _palette;
	scenegraph::SceneGraph _sceneGraph;
	bool _ownsVolumes = true;
	render::ShapeRenderer _previewShapes;
	int _editFrame = 0;
	int32_t _previewMesh = -1;

	void doRender() override;
	bool createMaterialScene();
	bool createLSystemScene(const core::String &name);
	bool loadScene(const core::String &filename);
	bool addVolume(int idx, voxel::RawVolume *volume, palette::Palette *palette, const math::Mat4f &worldMatrix);
	void addReferenceInstances(int count);
	void configureRendererFeatures();
	void flushMeshes();
	void presentFrameBuffer();

public:
	TestVolumeRenderer(const io::FilesystemPtr &filesystem, const core::TimeProviderPtr &timeProvider);

	app::AppState onConstruct() override;
	app::AppState onInit() override;
	app::AppState onCleanup() override;
	void onWindowResize(void *windowHandle, int windowWidth, int windowHeight) override;
};
