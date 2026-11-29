/**
 * @file
 */
#include "../ParticlePanel.h"
#include "../Viewport.h"
#include "../WindowTitles.h"
#include "TestUtil.h"
#include "app/Async.h"
#include "color/RGBA.h"
#include "io/BufferedReadWriteStream.h"
#include "io/File.h"
#include "math/Vec2i.h"
#include "math/Vec3f.h"
#include "ui/IMGUIApp.h"
#include "ui/dearimgui/imgui_internal.h"
#include "util/VarUtil.h"
#include "voxedit-util/Config.h"
#include "voxedit-util/SceneManager.h"

namespace voxedit {

namespace {

template<typename T>
struct ScopedValue {
	T &ref;
	T saved;
	explicit ScopedValue(T &target) : ref(target), saved(target) {
	}
	~ScopedValue() {
		ref = saved;
	}
};

struct ScopedPreviewCleanup {
	SceneManagerPtr sceneMgr;
	~ScopedPreviewCleanup() {
		if (sceneMgr) {
			sceneMgr->stopParticlePreview();
		}
	}
};

struct ScopedTempFile {
	core::String path;
	explicit ScopedTempFile(const core::String &p) : path(p) {
	}
	~ScopedTempFile() {
		io::Filesystem::sysRemoveFile(path);
	}
};

} // namespace

static ImGuiWindow *particleChildWindow(const char *id, const char *childName) {
	const ImGuiWindow *editor = ImGui::FindWindowByName(id);
	if (editor) {
		for (ImGuiWindow *child : editor->DC.ChildWindows) {
			if (strstr(child->Name, childName)) {
				return child;
			}
		}
	}
	return nullptr;
}

void ParticlePanel::registerUITests(ImGuiTestEngine *engine, const char *id) {
	ImGuiTest *isolatedTest = IM_REGISTER_TEST(engine, testCategory(), "isolated preview, presets, and undo");
	isolatedTest->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		ctx->Yield(3);
		IM_CHECK(focusWindow(ctx, id));
		ctx->Yield();
		const ImGuiWindow *editor = ImGui::FindWindowByName(id);
		const ImGuiWindow *sceneView = ImGui::FindWindowByName(Viewport::viewportId(0).c_str());
		const ImGuiWindow *editView = ImGui::FindWindowByName(Viewport::viewportId(1).c_str());
		IM_CHECK(editor != nullptr && editor->DockId != 0);
		IM_CHECK(sceneView != nullptr && sceneView->DockId == editor->DockId);
		IM_CHECK(editView != nullptr && editView->DockId == editor->DockId);
		const ImGuiWindow *renderView = ImGui::FindWindowByName(TITLE_RENDER);
		IM_CHECK(renderView != nullptr && renderView->DockId == editor->DockId);
		IM_CHECK(!_runtime.running());
		IM_CHECK(_runtime.particles().empty());
		ctx->MenuClick("File/Load preset/smoke");
		ctx->Yield(2);
		IM_CHECK_EQ(1u, _sceneMgr->sceneGraph().size(scenegraph::SceneGraphNodeType::ParticleEmitter));
		IM_CHECK_EQ(_settings.value(Parameter::Count), 24.0f);
		IM_CHECK((particle::Shape)(int)_settings.value(Parameter::Shape) == particle::Shape::Smoke);
		IM_CHECK(_runtime.running());
		IM_CHECK(!_runtime.particles().empty());
		IM_CHECK(_sceneMgr->undo());
		ctx->Yield(2);
		IM_CHECK_EQ(0u, _sceneMgr->sceneGraph().size(scenegraph::SceneGraphNodeType::ParticleEmitter));
		IM_CHECK(!_runtime.running());
		IM_CHECK(_runtime.particles().empty());
		ctx->MenuClick("File/New particle");
		IM_CHECK_EQ(1u, _sceneMgr->sceneGraph().size(scenegraph::SceneGraphNodeType::ParticleEmitter));
		const core::UUID uuid = _emitter;
		IM_CHECK(_sceneMgr->undo());
		IM_CHECK_EQ(0u, _sceneMgr->sceneGraph().size(scenegraph::SceneGraphNodeType::ParticleEmitter));
		IM_CHECK(_sceneMgr->redo());
		IM_CHECK(_sceneMgr->nodeActivate(uuid));
		ctx->Yield(2);
		IM_CHECK(_emitter == uuid);
		ctx->MenuClick("File/Load preset/impact");
		ctx->Yield();
		ScopedValue<bool> restorePlaying(_playing);
		ScopedValue<bool> restoreLoop(_loop);
		_playing = false;
		_loop = false;
		_settings.setValue(Parameter::Count, 12);
		_settings.setValue(Parameter::Layers, 0);
		_settings.seed = 17;
		changed();
		IM_CHECK(restart());
		const float step = (float)particle::ParticleSystem::FixedTimeStep;
		IM_CHECK_EQ(_time, step);
		IM_CHECK(!_runtime.particles().empty());
		const float age = _runtime.particles().front().age;
		ctx->ItemClick("**/###step");
		ctx->Yield();
		IM_CHECK_EQ(_time, 2 * step);
		IM_CHECK(!_runtime.particles().empty());
		IM_CHECK_EQ(_runtime.particles().front().age, 2 * age);
		IM_CHECK(restart());
		const math::Vec3f first = _runtime.particles().front().position;
		IM_CHECK(restart());
		IM_CHECK(first == _runtime.particles().front().position);
		IM_CHECK(!_sceneMgr->particlePreview().running());
		_settings.setValue(Parameter::Count, 23);
		_settings.seed = 31;
		_settings.direction = {1, 0, 0};
		changed();
		IM_CHECK(emitterNode(uuid)->count() == 23);
		IM_CHECK(_sceneMgr->undo());
		IM_CHECK(emitterNode(uuid)->count() == 12);
		ctx->Yield(2);
		IM_CHECK_EQ(_settings.seed, 17);
		IM_CHECK(_settings.direction == math::Vec3f(0, 1, 0));
		IM_CHECK(_sceneMgr->redo());
		ctx->Yield(2);
		IM_CHECK_EQ(_settings.seed, 31);
		IM_CHECK(_settings.direction == math::Vec3f(1, 0, 0));
		seek(0.2f);
		IM_CHECK(!_runtime.particles().empty());
		IM_CHECK(_sceneMgr->nodeRename(uuid, "Editor test, 01"));
		IM_CHECK(emitterNode(uuid)->name() == "Editor test, 01");
		IM_CHECK(_runtime.running());

		const size_t statesBefore = _sceneMgr->mementoHandler().stateSize();
		const ImRect countRect = ctx->ItemInfo("**/emission-section/controls/Count").RectFull;
		ctx->MouseMoveToPos(countRect.GetCenter());
		ctx->MouseDown(0);
		ctx->MouseMoveToPos(ImVec2(countRect.Max.x - 4.0f, countRect.GetCenter().y));
		ctx->Yield(2);
		ctx->MouseMoveToPos(ImVec2(countRect.Min.x + 8.0f, countRect.GetCenter().y));
		ctx->Yield(2);
		ctx->MouseUp(0);
		ctx->Yield();
		IM_CHECK_EQ(_sceneMgr->mementoHandler().stateSize(), statesBefore + 1);
	};

	ImGuiTest *scenePreviewTest = IM_REGISTER_TEST(engine, testCategory(), "scene preview playback and rendering");
	scenePreviewTest->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(focusWindow(ctx, id));
		ctx->MenuClick("File/New particle");
		ctx->Yield();
		const core::UUID uuid = _emitter;
		ScopedPreviewCleanup stopPreview{_sceneMgr};
		util::ScopedVarChange restoreAnimPlaying(cfg::VoxEditAnimationPlaying, 0);
		ScopedValue<bool> restoreLoop(_loop);
		_loop = false;
		_settings.setValue(Parameter::Count, 12);
		_settings.setValue(Parameter::Life, 5);
		_settings.setValue(Parameter::Speed, 0);
		_settings.setValue(Parameter::Gravity, 0);
		_settings.setValue(Parameter::Size, 2);
		_settings.setValue(Parameter::Layers, 0);
		_settings.setValue(Parameter::Auto, 0);
		changed();
		const scenegraph::FrameIndex startFrame = _sceneMgr->currentFrame();
		const ImGuiWindow *sceneView = ImGui::FindWindowByName(Viewport::viewportId(0).c_str());
		IM_CHECK(sceneView != nullptr);
		ctx->MenuClick("Scene preview/Preview in scene");
		ctx->Yield(2);
		IM_CHECK(_sceneMgr->hasParticlePreview());
		IM_CHECK(sceneView->DockNode->SelectedTabId == sceneView->TabId);
		const core::VarPtr &playing = core::getVar(cfg::VoxEditAnimationPlaying);
		IM_CHECK(playing->boolVal());
		ctx->Yield(8);
		IM_CHECK(_sceneMgr->currentFrame() > startFrame);
		playing->setVal(false);
		particle::ParticleSystem &preview = _sceneMgr->particlePreview();
		_sceneMgr->setCurrentFrame(startFrame);
		ctx->Yield(2);
		IM_CHECK(!preview.particles().empty());
		IM_CHECK(focusWindow(ctx, id));
		IM_CHECK((ctx->ItemInfo("##MenuBar/File").ItemFlags & ImGuiItemFlags_Disabled) == 0);
		ctx->ItemInputValue("**/emission-section/controls/Count", 7.0f);
		ctx->Yield(2);
		IM_CHECK_EQ(emitterNode(uuid)->count(), 7.0f);
		IM_CHECK(_sceneMgr->hasParticlePreview());
		IM_CHECK_EQ(_sceneMgr->currentFrame(), startFrame);
		IM_CHECK_EQ(preview.particles().size(), 7u);
		const float initialAge = preview.particles().front().age;
		_sceneMgr->setCurrentFrame(startFrame + 11);
		ctx->Yield(2);
		IM_CHECK(!preview.particles().empty());
		const float laterAge = preview.particles().front().age;
		IM_CHECK(laterAge > initialAge);
		ctx->Yield(2);
		IM_CHECK_EQ(preview.particles().front().age, laterAge);
		_sceneMgr->setCurrentFrame(startFrame);
		ctx->Yield(2);
		IM_CHECK(!preview.particles().empty());
		IM_CHECK_EQ(preview.particles().front().age, initialAge);
		_sceneMgr->setCurrentFrame(startFrame + 11);
		ctx->Yield(2);
		Viewport *viewport = viewportById(_app, viewportEditMode(ctx, _app));
		IM_CHECK(viewport != nullptr);
		video::Camera &camera = viewport->camera();
		ScopedValue<video::Camera> restoreCamera(camera);
		const math::Vec3f target = preview.particles().front().position;
		camera.setWorldPosition(target + math::Vec3f(0, 8, 20));
		camera.lookAt(target);
		camera.update(0);
		struct CapturedPreview {
			image::ImagePtr image, withoutGrid;
		};
		const core::SharedPtr<CapturedPreview> capture = core::make_shared<CapturedPreview>();
		auto func = [this, capture, camera]() {
			voxelrender::RenderContext context;
			voxelrender::RenderContext modifierContext;
			if (context.init(math::Vec2i(64)) && modifierContext.init(math::Vec2i(64))) {
				video::Camera renderCamera = camera;
				renderCamera.setSize(math::Vec2i(64));
				renderCamera.update(0);
				util::ScopedVarChange scopedPlane(cfg::VoxEditShowPlane, 0);
				const video::FrameBuffer &framebuffer = context.displayFrameBuffer();
				_sceneMgr->render(context, modifierContext, renderCamera);
				capture->withoutGrid = framebuffer.image("particle scene preview without grid");
				core::getVar(cfg::VoxEditShowPlane)->setVal(true);
				_sceneMgr->render(context, modifierContext, renderCamera);
				capture->image = framebuffer.image("particle scene preview");
			}
			context.shutdown();
			modifierContext.shutdown();
		};
		IM_CHECK(app::runOnMainThread(func, false));
		ctx->Yield(3);
		const image::ImagePtr &rendered = capture->image;
		IM_CHECK(rendered && rendered->isLoaded());
		IM_CHECK(capture->withoutGrid && capture->withoutGrid->isLoaded());
		int colorful = 0, gridPixels = 0;
		for (int y = 0; y < rendered->height(); ++y) {
			for (int x = 0; x < rendered->width(); ++x) {
				const color::RGBA color = rendered->colorAt(x, y);
				gridPixels += color != capture->withoutGrid->colorAt(x, y);
				if ((int)color.r > (int)color.b + 30) {
					++colorful;
				}
			}
		}
		IM_CHECK(colorful > 0);
		IM_CHECK(gridPixels > 0);
		IM_CHECK(focusWindow(ctx, id));
		ctx->MenuClick("Scene preview/Preview in scene");
		ctx->PopupCloseAll();
		ctx->Yield();
		IM_CHECK(!_sceneMgr->hasParticlePreview());

		camera.setWorldPosition(math::Vec3f(0.0f, DefaultTargetY + 3.0f, 8.0f));
		camera.lookAt(math::Vec3f(0.0f, DefaultTargetY, 0.0f));
		camera.update(0);
		struct GizmoCapture {
			image::ImagePtr visible, hidden;
		};
		const core::SharedPtr<GizmoCapture> gizmoCapture = core::make_shared<GizmoCapture>();
		auto renderGizmo = [this, gizmoCapture, camera, uuid]() {
			voxelrender::RenderContext context;
			voxelrender::RenderContext modifierContext;
			context.renderMode = voxelrender::RenderMode::Scene;
			if (context.init(math::Vec2i(64)) && modifierContext.init(math::Vec2i(64))) {
				video::Camera renderCamera = camera;
				renderCamera.setSize(math::Vec2i(64));
				renderCamera.update(0);
				util::ScopedVarChange scopedPlane(cfg::VoxEditShowPlane, 0);
				util::ScopedVarChange scopedAabb(cfg::VoxEditShowaabb, 0);
				const video::FrameBuffer &framebuffer = context.displayFrameBuffer();
				_sceneMgr->nodeSetVisible(uuid, true);
				_sceneMgr->render(context, modifierContext, renderCamera);
				gizmoCapture->visible = framebuffer.image("particle gizmo visible");
				_sceneMgr->nodeSetVisible(uuid, false);
				_sceneMgr->render(context, modifierContext, renderCamera);
				gizmoCapture->hidden = framebuffer.image("particle gizmo hidden");
				_sceneMgr->nodeSetVisible(uuid, true);
			}
			context.shutdown();
			modifierContext.shutdown();
		};
		IM_CHECK(app::runOnMainThread(renderGizmo, false));
		ctx->Yield(2);
		IM_CHECK(gizmoCapture->visible && gizmoCapture->visible->isLoaded());
		IM_CHECK(gizmoCapture->hidden && gizmoCapture->hidden->isLoaded());
		int gizmoPixels = 0;
		for (int y = 0; y < gizmoCapture->visible->height(); ++y) {
			for (int x = 0; x < gizmoCapture->visible->width(); ++x) {
				gizmoPixels += gizmoCapture->visible->colorAt(x, y) != gizmoCapture->hidden->colorAt(x, y);
			}
		}
		IM_CHECK(gizmoPixels > 0);
	};

	ImGuiTest *duplicateTest = IM_REGISTER_TEST(engine, testCategory(), "switch and duplicate scene emitters");
	duplicateTest->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(focusWindow(ctx, id));
		ctx->MenuClick("File/New particle");
		const core::UUID original = _emitter;
		IM_CHECK(_sceneMgr->nodeRename(original, "Original effect"));
		ctx->ItemInputValue("**/emission-section/controls/Count", 19.0f);
		ctx->MenuClick("Edit/Duplicate");
		ctx->Yield(2);
		const core::UUID copy = _emitter;
		IM_CHECK(copy != original);
		IM_CHECK(emitterNode(copy)->count() == 19);
		ctx->ItemInputValue("**/emission-section/controls/Count", 27.0f);
		IM_CHECK(_sceneMgr->nodeActivate(original));
		ctx->Yield(2);
		IM_CHECK(_emitter == original);
		IM_CHECK_EQ(_settings.value(Parameter::Count), 19.0f);
		IM_CHECK(_sceneMgr->nodeActivate(copy));
		ctx->Yield(2);
		IM_CHECK_EQ(_settings.value(Parameter::Count), 27.0f);
	};

	ImGuiTest *swatchDropTest =
		IM_REGISTER_TEST(engine, testCategory(), "drop palette swatches onto lifetime colors");
	swatchDropTest->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		ScopedPalette restorePalette(_sceneMgr);
		palette::Palette palette;
		IM_CHECK(palette.nippon());
		IM_CHECK(_sceneMgr->setActivePalette(palette));
		IM_CHECK(focusWindow(ctx, TITLE_PALETTE));
		IM_CHECK(focusWindow(ctx, id));
		const core::UUID model = _sceneMgr->activeNodeUUID();
		ctx->MenuClick("File/New particle");
		const core::UUID emitter = _emitter;
		ctx->Yield(2);
		IM_CHECK(_sceneMgr->activeNodeUUID() == emitter);
		ImGuiWindow *settings = particleChildWindow(id, "/settings_");
		ImGuiWindow *paletteWindow = ImGui::FindWindowByName(TITLE_PALETTE);
		IM_CHECK(settings != nullptr && paletteWindow != nullptr && paletteWindow->WasActive);
		ctx->SetRef(settings);
		ctx->ItemOpen("appearance-section/Appearance");
		const float halfCell = ImGui::GetFrameHeight() * core::getVar(cfg::VoxEditPaletteColorSize)->floatVal() / 2.0f;
		const auto dropSwatch = [&](int swatchIdx, const char *targetItem, Parameter channel) {
			const ImVec2 origin = paletteWindow->ContentRegionRect.Min;
			const ImVec2 swatch(origin.x + halfCell * (1.0f + 2.0f * (float)swatchIdx), origin.y + halfCell);
			const math::Vec4f expected = color::fromRGBA(palette.color(palette.view().uiIndex(swatchIdx)));
			ctx->ScrollToItemY(targetItem);
			const ImVec2 target = ctx->ItemInfo(targetItem).RectFull.GetCenter();
			ctx->MouseMoveToPos(swatch);
			ctx->MouseDown(0);
			ctx->MouseMoveToPos(target);
			ctx->Yield(2);
			ctx->MouseUp(0);
			ctx->Yield();
			const math::Vec4f actual = _settings.color(channel);
			for (int c = 0; c < 4; ++c) {
				IM_CHECK(math::abs(actual[c] - expected[c]) < 0.000001f);
			}
			IM_CHECK(math::abs(emitterNode(emitter)->parameter(channel) - expected.x) < 0.000001f);
		};
		dropSwatch(0, "appearance-section/Birth color/##ColorButton", Parameter::Red);
		IM_CHECK(_sceneMgr->nodeActivate(model));
		ctx->Yield(2);
		dropSwatch(1, "appearance-section/Birth color/##ColorButton", Parameter::Red);
	};

	ImGuiTest *spriteTest = IM_REGISTER_TEST(engine, testCategory(), "manage embedded PNG sprites");
	spriteTest->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(focusWindow(ctx, id));
		ctx->MenuClick("File/New particle");
		ctx->Yield();
		ImGuiWindow *settings = particleChildWindow(id, "/settings_");
		IM_CHECK(settings != nullptr);
		ctx->SetRef(settings);
		ctx->ItemOpen("appearance-section/Appearance");
		_settings.setValue(Parameter::Shape, (float)particle::Shape::Sprite);
		changed();
		const uint8_t pixel[] = {255, 80, 20, 255};
		io::BufferedReadWriteStream png;
		IM_CHECK(image::Image::writePNG(png, pixel, 1, 1, 4));
		const io::FilesystemPtr &fs = _app->filesystem();
		const core::String srcPath = fs->homeWritePath("test-sprite.png");
		const core::String dstPath = fs->homeWritePath("sprite-copy.png");
		ScopedTempFile cleanupSrc(srcPath);
		ScopedTempFile cleanupDst(dstPath);
		IM_CHECK(io::Filesystem::sysWrite(srcPath, png.getBuffer(), png.size()));
		util::ScopedVarChange restoreDir(cfg::UILastDirectory, fs->homePath().str());
		ctx->Yield();
		IM_CHECK_EQ(_settings.value(Parameter::Shape), (float)particle::Shape::Sprite);
		ctx->ItemClick("appearance-section/Import or replace PNG");
		IM_CHECK(focusWindow(ctx, "Select a file"));
		ctx->ItemClick("**/test-sprite.png");
		ctx->ItemClick("Open");
		ctx->Yield(2);
		const char *name = "test-sprite.png";
		IM_CHECK_EQ(_settings.sprite, name);
		IM_CHECK_EQ(emitterNode(_emitter)->sprite(), name);
		const scenegraph::SceneGraphNodeBlobData &blobData = emitterNode(_emitter)->blobData();
		IM_CHECK((bool)blobData);
		IM_CHECK_EQ(blobData->size(), (size_t)png.size());
		IM_CHECK_EQ(core_memcmp(blobData->data(), png.getBuffer(), blobData->size()), 0);
		const uint8_t replacedPixel[] = {20, 180, 240, 255};
		io::BufferedReadWriteStream replacedPng;
		IM_CHECK(image::Image::writePNG(replacedPng, replacedPixel, 1, 1, 4));
		IM_CHECK(io::Filesystem::sysWrite(srcPath, replacedPng.getBuffer(), replacedPng.size()));
		IM_CHECK(focusWindow(ctx, id));
		ctx->SetRef(settings);
		ctx->ItemClick("appearance-section/Import or replace PNG");
		IM_CHECK(focusWindow(ctx, "Select a file"));
		ctx->ItemClick("**/test-sprite.png");
		ctx->ItemClick("Open");
		ctx->Yield(2);
		const scenegraph::SceneGraphNodeBlobData &replacedData = emitterNode(_emitter)->blobData();
		IM_CHECK((bool)replacedData);
		IM_CHECK_EQ(replacedData->size(), (size_t)replacedPng.size());
		IM_CHECK_EQ(core_memcmp(replacedData->data(), replacedPng.getBuffer(), replacedData->size()), 0);
		IM_CHECK(focusWindow(ctx, id));
		ctx->SetRef(settings);
		ctx->ItemClick("appearance-section/Export PNG");
		IM_CHECK(saveFile(ctx, "sprite-copy.png"));
		const io::FilePtr copyFile = fs->open(dstPath);
		IM_CHECK(copyFile);
		IM_CHECK_EQ(copyFile->length(), replacedPng.size());
		IM_CHECK(focusWindow(ctx, id));
		ctx->SetRef(settings);
		ctx->ItemClick("appearance-section/Remove PNG");
		IM_CHECK(!emitterNode(_emitter)->hasBlobData());
		IM_CHECK(_sceneMgr->undo());
		const scenegraph::SceneGraphNodeBlobData &restoredData = emitterNode(_emitter)->blobData();
		IM_CHECK((bool)restoredData);
		IM_CHECK_EQ(restoredData->size(), (size_t)replacedPng.size());
		IM_CHECK_EQ(core_memcmp(restoredData->data(), replacedPng.getBuffer(), restoredData->size()), 0);
	};
}

} // namespace voxedit
