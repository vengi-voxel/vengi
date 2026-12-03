/**
 * @file
 */
#include "ParticlePanel.h"
#include "ScopedPanel.h"
#include "SceneGraphUtil.h"
#include "image/Image.h"
#include "color/Color.h"
#include "core/ArrayLength.h"
#include "core/StringUtil.h"
#include "core/TraceScoped.h"
#include "core/Var.h"
#include "implot.h"
#include "io/File.h"
#include "io/Filesystem.h"
#include "io/FormatDescription.h"
#include "math/Functions.h"
#include "math/Mat4f.h"
#include "math/Vec2f.h"
#include "math/Vec2i.h"
#include "math/Vec3f.h"
#include "math/Vec4f.h"
#include "memento/MementoHandler.h"
#include "scenegraph/SceneGraphNode.h"
#include "ui/IMGUIApp.h"
#include "ui/IMGUIEx.h"
#include "ui/IconsLucide.h"
#include "ui/Style.h"
#include "video/Renderer.h"
#include "video/ScopedState.h"
#include "video/ShapeBuilder.h"
#include "voxedit-util/Config.h"
#include "voxedit-util/SceneManager.h"
#include "voxedit-util/modifier/Modifier.h"
#include "voxelui/DragAndDropPayload.h"
#include <float.h>

namespace voxedit {

static constexpr float PreviewMinimum = 8.0f;
// The built-in explosion spawns its shockwave at y = -4 in the preview.
static constexpr float PreviewGroundY = -5.0f;

static math::Vec2i previewPixelSize(const ImVec2 &size) {
	const ImVec2 &scale = ImGui::GetWindowViewport()->FramebufferScale;
	return math::Vec2i(math::max(1, (int)(size.x * scale.x)), math::max(1, (int)(size.y * scale.y)));
}

ParticlePanel::ParticlePanel(ui::IMGUIApp *app, const core::SharedPtr<SceneManager> &sceneMgr)
	: ui::Panel(app, "particles"), _sceneMgr(sceneMgr) {
}

void ParticlePanel::changed() {
	if (emitterNode(_emitter) && _sceneMgr->nodeSetProperties(_emitter, _settings.properties())) {
		_restart = true;
	}
}

void ParticlePanel::commitContinuous(bool edited) {
	if (edited) {
		_restart = true;
		_pendingCommit = true;
	}
	if (_pendingCommit && (ImGui::IsItemDeactivatedAfterEdit() || (edited && !ImGui::IsItemActive()))) {
		_pendingCommit = false;
		changed();
	}
}

void ParticlePanel::slider(Parameter parameter, const char *label, float minimum, float maximum, const char *tooltip,
						   const char *format) {
	float value = _settings.value(parameter);
	const bool edited = ImGui::SliderFloat(label, &value, minimum, maximum, format);
	if (edited) {
		_settings.setValue(parameter, value);
	}
	ImGui::SetItemTooltipUnformatted(tooltip);
	commitContinuous(edited);
}

void ParticlePanel::combo(Parameter parameter, const char *label, const char *const *items, int count,
						  const char *tooltip) {
	int value = math::clamp((int)_settings.value(parameter), 0, count - 1);
	if (ImGui::Combo(label, &value, items, count)) {
		_settings.setValue(parameter, (float)value);
		changed();
	}
	ImGui::SetItemTooltipUnformatted(tooltip);
}

void ParticlePanel::checkbox(Parameter parameter, const char *label, const char *tooltip) {
	bool value = _settings.value(parameter) == 1.0f;
	if (ImGui::Checkbox(label, &value)) {
		_settings.setValue(parameter, value ? 1.0f : 0.0f);
		changed();
	}
	ImGui::SetItemTooltipUnformatted(tooltip);
}

bool ParticlePanel::initPreview() {
	if (_initialized) {
		return true;
	}
	const float minimum = ImGui::Size(PreviewMinimum);
	if (!_context.init(previewPixelSize(ImVec2(minimum, minimum))) || !_renderer.init() || !_shapes.init()) {
		_shapes.shutdown();
		_renderer.shutdown();
		_context.shutdown();
		return false;
	}
	video::ShapeBuilder builder;
	builder.setColor(math::Vec4f(0.12f, 0.15f, 0.18f, 1));
	builder.cube(math::Vec3f(-64, PreviewGroundY - 1.0f, -64), math::Vec3f(64, PreviewGroundY, 64));
	_floor = _shapes.create(builder);
	_camera.setNearPlane(0.1f);
	_camera.setFarPlane(500);
	_camera.setFieldOfView(48);
	_initialized = true;
	return true;
}

void ParticlePanel::shutdown() {
	_runtime.stop();
	if (_initialized) {
		_context.shutdown();
		_renderer.shutdown();
		_shapes.shutdown();
	}
	_initialized = false;
}

const scenegraph::SceneGraphNodeParticleEmitter *ParticlePanel::emitterNode(const core::UUID &uuid) const {
	const scenegraph::SceneGraphNode *node = _sceneMgr->sceneGraph().findNodeByUUID(uuid);
	if (node == nullptr || !node->isParticleEmitterNode()) {
		return nullptr;
	}
	return &scenegraph::toParticleEmitterNode(*node);
}

scenegraph::SceneGraphNodeParticleEmitter::Settings ParticlePanel::readSettings() const {
	const scenegraph::SceneGraphNodeParticleEmitter *source = emitterNode(_emitter);
	if (!source) {
		return {};
	}
	return source->settings();
}

void ParticlePanel::duplicateEmitter() {
	const scenegraph::SceneGraphNodeParticleEmitter *emitter = emitterNode(_emitter);
	if (!emitter) {
		return;
	}
	const core::String name = emitter->name() + " copy";
	memento::ScopedMementoGroup group(_sceneMgr->mementoHandler(), "Duplicate particle emitter");
	core::UUID copy;
	if (_sceneMgr->nodeDuplicate(_emitter, &copy)) {
		_sceneMgr->nodeRename(copy, name);
		_sceneMgr->nodeActivate(copy);
	}
}

void ParticlePanel::resetCamera() {
	_yaw = DefaultYaw;
	_pitch = DefaultPitch;
	if (_runtime.particles().empty()) {
		_target = math::Vec3f(0, DefaultTargetY, 0);
		_distance = DefaultDistance;
		return;
	}
	math::Vec3f lower(FLT_MAX);
	math::Vec3f upper(-FLT_MAX);
	for (const particle::Particle &particle : _runtime.particles()) {
		const math::Vec3f extent(particle.size * math::max(1.0f, particle.aspect));
		lower = math::min(lower, particle.position - extent);
		upper = math::max(upper, particle.position + extent);
	}
	_target = (lower + upper) * 0.5f;
	_distance = math::clamp(math::length(upper - lower) * 1.2f, 12.0f, 200.0f);
}

void ParticlePanel::presets() {
	const scenegraph::SceneGraphNodeParticleEmitter *emitter = emitterNode(_emitter);
	if (ImGui::BeginIconMenu(ICON_LC_BOOK_OPEN, _("Load preset"))) {
		ImGui::SetNextItemWidth(ImGui::Size(20.0f));
		ImGui::InputTextWithHint("##preset-filter", _("Search presets"), &_presetFilter);
		ImGui::Separator();
		const core::String filter = _presetFilter.toLower();
		const core::DynamicArray<core::String> builtins = scenegraph::SceneGraphNodeParticleEmitter::builtinPresets();
		for (const core::String &name : builtins) {
			if (!filter.empty() && !name.toLower().contains(filter)) {
				continue;
			}
			if (ImGui::MenuItem(name.c_str())) {
				if (emitter != nullptr) {
					scenegraph::SceneGraphNodeParticleEmitter::Settings loaded;
					scenegraph::SceneGraphNodeParticleEmitter::builtinPresetSettings(name, loaded);
					loaded.seed = _settings.seed;
					loaded.direction = _settings.direction;
					loaded.sprite = _settings.sprite;
					loaded.spriteUUID = _settings.spriteUUID;
					_settings = loaded;
					changed();
				} else {
					addEmitter(name);
				}
			}
		}
		ImGui::EndMenu();
	}
	ImGui::SetItemTooltipUnformatted(emitter ? _("Apply a preset to the current particle.")
											 : _("Create a new particle emitter from a preset."));
}

bool ParticlePanel::restart() {
	_restart = false;
	_runtime.stop();
	_previewScene.clear();
	const scenegraph::SceneGraphNodeParticleEmitter *source = emitterNode(_emitter);
	if (!source) {
		_time = 0;
		return false;
	}
	scenegraph::SceneGraphNodeParticleEmitter point(source->uuid());
	point.setName("Preview emitter");
	point.setTranslation(math::Vec3f(0, DefaultTargetY, 0));
	const int emitter = _previewScene.emplace(core::move(point));
	scenegraph::SceneGraphNode &previewNode = _previewScene.node(emitter);
	if (!_runtime.start(_previewScene, 0, &_sceneMgr->sceneGraph())) {
		_message = _runtime.error();
		_hasRuntimeError = true;
		return false;
	}
	if (!_pendingCommit) {
		_settings = readSettings();
		const memento::MementoHandler &history = _sceneMgr->mementoHandler();
		_lastMementoPos = history.statePosition();
		_lastMementoSize = history.stateSize();
		_lastBlobData = source->blobData().get();
		_settingsSynced = true;
	}
	previewNode.addProperties(_settings.properties());
	previewNode.setBlobData(source->blobData());
	if (source) {
		previewNode.transform().setLocalOrientation(source->transform().worldOrientation());
		previewNode.transform().setLocalScale(source->transform().worldScale());
		const auto copyLayers = [&](const auto &self, const scenegraph::SceneGraphNode &parent,
									int copyParent) -> void {
			for (const core::UUID &uuid : parent.children()) {
				const scenegraph::SceneGraphNodeParticleEmitter *child = emitterNode(uuid);
				if (!child) {
					continue;
				}
				scenegraph::SceneGraphNode copy(child->type(), child->uuid());
				copy.setName(child->name());
				copy.properties() = child->properties();
				copy.setBlobData(child->blobData());
				copy.transform().setLocalMatrix(child->transform().localMatrix());
				const int id = _previewScene.emplace(core::move(copy), copyParent);
				self(self, *child, id);
			}
		};
		copyLayers(copyLayers, *source, emitter);
	}
	_previewScene.updateTransforms();
	if (!_runtime.emit(emitter) || !_runtime.update(particle::ParticleSystem::FixedTimeStep)) {
		_message = _runtime.error();
		_hasRuntimeError = true;
		return false;
	}
	_time = (float)particle::ParticleSystem::FixedTimeStep;
	if (_hasRuntimeError) {
		_message.clear();
		_hasRuntimeError = false;
	}
	return true;
}

void ParticlePanel::seek(float time) {
	if (!restart()) {
		return;
	}
	while (_time + 0.00001f < time) {
		if (!_runtime.update(particle::ParticleSystem::FixedTimeStep)) {
			_message = _runtime.error();
			_hasRuntimeError = true;
			break;
		}
		_time += (float)particle::ParticleSystem::FixedTimeStep;
	}
	_playing = false;
}

bool ParticlePanel::addEmitter(const core::String &preset) {
	if (_sceneMgr->isLocked()) {
		_message = _("Wait for the active scene operation before applying changes.");
		_hasRuntimeError = false;
		return false;
	}
	scenegraph::SceneGraph &scene = _sceneMgr->sceneGraph();
	const scenegraph::SceneGraphNode *source = scene.findNodeByUUID(_emitter);
	const math::Vec3f position = source ? source->transform().worldTranslation() : math::Vec3f(0, DefaultTargetY, 0);
	int parentId = scene.activeNode();
	if (scene.hasNode(parentId)) {
		const scenegraph::SceneGraphNode &parentNode = scene.node(parentId);
		if (parentNode.isPointNode() || parentNode.isParticleEmitterNode()) {
			const scenegraph::SceneGraphNode *parent = scene.parentNode(parentNode);
			parentId = parent ? parent->id() : 0;
		}
	}
	if (!scene.hasNode(parentId)) {
		parentId = 0;
	}
	scenegraph::SceneGraphNodeParticleEmitter node;
	node.setName(preset.empty() ? _("Particle emitter") : preset);
	if (!preset.empty()) {
		scenegraph::SceneGraphNodeParticleEmitter::Settings loaded;
		scenegraph::SceneGraphNodeParticleEmitter::builtinPresetSettings(preset, loaded);
		node.applySettings(loaded);
	}
	node.transform().setWorldTranslation(position);
	const int id = _sceneMgr->moveNodeToSceneGraph(node, parentId);
	if (id < 0) {
		return false;
	}
	_emitter = scene.node(id).uuid();
	_sceneMgr->nodeActivate(_emitter);
	_settingsSynced = false;
	_restart = true;
	_message.clear();
	_hasRuntimeError = false;
	return true;
}

void ParticlePanel::controls() {
	slider(Parameter::Count, _("Count"), 0, 256, _("Number of particles spawned in each burst."), "%.0f");
	slider(Parameter::Life, _("Lifetime"), 0.02f, 10, _("Maximum lifetime of each particle in seconds."));
	slider(Parameter::LifeVariation, _("Lifetime variation"), 0, 0.9f,
		   _("Maximum fraction by which random variation can shorten a particle's lifetime."));
	slider(Parameter::Size, _("Base size"), 0.02f, 32,
		   _("Base particle size in scene units, before random variation and the lifetime curve."));
	const char *distributions[] = {C_("Particle distribution", "Point"), C_("Particle distribution", "Sphere"),
								   C_("Particle distribution", "Box"), C_("Particle distribution", "Disc")};
	combo(Parameter::Distribution, _("Distribution"), distributions, lengthof(distributions),
		  _("Choose the shape of the area where particles spawn."));
	slider(Parameter::Radius, _("Radius"), 0, 32,
		   _("Size of the spawn area in scene units. Point distribution ignores it."));
	const bool directionEdited = ImGui::DragFloat3(_("Local direction"), &_settings.direction.x, 0.01f, -1, 1);
	ImGui::SetItemTooltipUnformatted(_("Emission direction relative to the emitter's local axes."));
	commitContinuous(directionEdited);
	if (ImGui::InputInt(_("Seed"), &_settings.seed)) {
		_settings.seed = math::max(1, _settings.seed);
		changed();
	}
	ImGui::SetItemTooltipUnformatted(_("Reuse the same seed to reproduce the random particle pattern."));
	checkbox(Parameter::Auto, _("Emit automatically"),
			 _("Repeat bursts over time while the effect is playing."));
	slider(Parameter::Rate, _("Bursts per second"), 0.1f, 30,
		   _("Set the burst frequency when automatic emission is enabled."));
	checkbox(Parameter::Layers, _("Explosion layers"),
			 _("Add built-in smoke, sparks, and a shockwave to each burst."));
}

void ParticlePanel::spriteFiles() {
	static const io::FormatDescription pngFormat[] = {io::format::png(), io::FormatDescription::END};
	const scenegraph::SceneGraph &graph = _sceneMgr->sceneGraph();
	const core::UUID root = graph.root().uuid();
	const core::UUID emitter = _emitter;
	const auto *node = emitterNode(emitter);
	if (!node) {
		return;
	}
	const auto *source = node->spriteSource(graph);
	const core::String preview = source ? source->name() :
								 _settings.spriteUUID.isValid() ? _("Missing sprite image") : _("None");
	const auto selectSprite = [this, emitter](const core::UUID &uuid) {
		if (_sceneMgr->nodeSetParticleSprite(emitter, uuid)) {
			if (_emitter == emitter) {
				_settings.spriteUUID = uuid;
				_settings.sprite.clear();
				_restart = true;
			}
			_message.clear();
		} else {
			_message = _("Could not assign the sprite image.");
		}
		_hasRuntimeError = false;
	};

	ImGui::BeginDisabled(_sceneMgr->isLoading() || _sceneMgr->isLocked() || node->locked());
	core::UUID selected = _settings.spriteUUID;
	if (imageDataCombo(graph, _("Sprite image"), preview.c_str(), selected, true, {})) {
		selectSprite(selected);
	}
	if (ImGui::Button(_("Import PNG"))) {
		_app->openDialog(
			[this, root, emitter, selectSprite](const core::String &path, const io::FormatDescription *) {
				const scenegraph::SceneGraph &scene = _sceneMgr->sceneGraph();
				const auto *target = emitterNode(emitter);
				_hasRuntimeError = false;
				if (scene.root().uuid() != root || !target || target->locked() || _sceneMgr->isLocked()) {
					_message = _("The particle emitter changed while choosing a sprite.");
					return;
				}
				const io::FilePtr file = _app->filesystem()->open(path, io::FileMode::SysRead);
				const long size = file->length();
				if (size <= 0 || (size_t)size > particle::MaxSpriteBytes) {
					_message = _("Choose a PNG file up to 1 MiB.");
					return;
				}
				scenegraph::BlobData bytes((size_t)size + 1);
				if (file->read(bytes.data(), (int)bytes.size()) != size) {
					_message = _("Could not read the PNG sprite.");
					return;
				}
				bytes.resize((size_t)size);
				const io::Magic &signature = pngFormat[0].magics[0];
				if (bytes.size() < (size_t)signature.size() ||
					core_memcmp(bytes.data(), signature.data.u8, signature.size()) != 0 ||
					!particle::ParticleSystem::loadSprite("sprite.png", bytes)) {
					_message = _("Could not load the PNG sprite.");
					return;
				}
				scenegraph::SceneGraphNode image(scenegraph::SceneGraphNodeType::Data);
				const core::String basename = core::string::extractFilename(path);
				core::String name = basename + ".png";
				for (int suffix = 2; scene.findNodeByName(name); ++suffix) {
					name = core::String::format("%s %d.png", basename.c_str(), suffix);
				}
				image.setName(name);
				image.setProperty("mimetype", pngFormat[0].mimeType());
				image.setBlobData(core::make_shared<scenegraph::BlobData>(core::move(bytes)));
				memento::ScopedMementoGroup group(_sceneMgr->mementoHandler(), "Import particle sprite");
				const int id = _sceneMgr->moveNodeToSceneGraph(image, scene.root().id());
				if (id == InvalidNodeId) {
					_message = _("Could not add the sprite image to the scene.");
					return;
				}
				selectSprite(scene.uuid(id));
			},
			{}, pngFormat);
	}
	ImGui::SetItemTooltipUnformatted(_("Import a new image Data node and assign it to this emitter."));

	ImGui::BeginDisabled(!source);
	if (ImGui::Button(_("Export PNG")) && source) {
		const auto blob = source->blobData();
		const io::FormatDescription *format = source->imageDataFormat();
		const core::String name = (format ? core::string::extractFilename(source->name())
										: core::string::extractFilename(node->sprite())) + ".png";
		_app->saveDialog(
			[this, blob, format](const core::String &path, const io::FormatDescription *) {
				const bool png = !format || format->mimetype == pngFormat[0].mimetype;
				bool saved;
				if (png) {
					saved = io::Filesystem::sysWrite(path, blob->data(), blob->size());
				} else {
					const image::ImagePtr image = image::loadImageLimited(
						"sprite" + format->mainExtension(true), blob->data(), (int)blob->size(),
						image::MaxEmbeddedImageDimension);
					saved = image && image::writeImage(image, path);
				}
				_message = saved ? "" : _("Could not export the sprite as PNG.");
				_hasRuntimeError = false;
			},
			{}, pngFormat, name);
	}
	ImGui::EndDisabled();
	ImGui::EndDisabled();
}

void ParticlePanel::appearance() {
	const char *shapes[] = {C_("Shape", "Flame"), C_("Shape", "Smoke"), C_("Shape", "Spark"),
							C_("Shape", "Shockwave"), C_("Shape", "Custom sprite")};
	combo(Parameter::Shape, _("Shape"), shapes, lengthof(shapes),
		  _("Choose the shape or custom sprite drawn for each particle."));
	if ((particle::Shape)(int)_settings.value(Parameter::Shape) == particle::Shape::Sprite) {
		spriteFiles();
	}
	const char *blends[] = {C_("Blend", "Alpha"), C_("Blend", "Additive"), C_("Blend", "Opaque"),
							C_("Blend", "Multiply"), C_("Blend", "Subtract")};
	combo(Parameter::Blend, _("Blend"), blends, lengthof(blends),
		  _("Choose how particle colors combine with the scene behind them."));
	slider(Parameter::Aspect, _("Aspect"), 0.05f, 20, _("Ratio of particle width to height."));
	slider(Parameter::Emission, _("Emission"), 0, 8, _("Strength of the particle's contribution to bloom."));
	slider(Parameter::Softness, _("Intersection softness"), 0, 8,
		   _("Distance over which a particle fades where it intersects scene geometry."));
	const ImGuiColorEditFlags flags =
		ImGuiColorEditFlags_Float | ImGuiColorEditFlags_HDR | ImGuiColorEditFlags_NoTooltip;
	const auto colorEdit = [&](const char *label, Parameter parameter, const char *tooltip) {
		math::Vec4f color = _settings.color(parameter);
		const bool edited = ImGui::ColorEdit4(label, &color.x, flags);
		if (edited) {
			_settings.setColor(parameter, color);
		}
		bool droppedIndex = false;
		if (ImGui::BeginDragDropTarget()) {
			const ImGuiPayload *payload = ImGui::AcceptDragDropPayload(voxelui::dragdrop::PaletteIndexPayload);
			if (payload && payload->DataSize == sizeof(uint8_t)) {
				const uint8_t index = *(const uint8_t *)payload->Data;
				const palette::Palette &palette = _sceneMgr->activePalette();
				if (index < palette.colorCount()) {
					_settings.setColor(parameter, color::fromRGBA(palette.color(index)));
					droppedIndex = true;
				}
			}
			ImGui::EndDragDropTarget();
		}
		if (droppedIndex) {
			_pendingCommit = false;
			changed();
		} else {
			commitContinuous(edited);
		}
		ImGui::SetItemTooltipUnformatted(tooltip);
	};
	colorEdit(_("Birth color"), Parameter::Red,
			  _("Color and opacity at spawn. Drop a swatch from the Palette panel to set them."));
	colorEdit(_("Middle color"), Parameter::RedMid,
			  _("Color and opacity at Middle time. Drop a swatch from the Palette panel to set them."));
	colorEdit(_("End color"), Parameter::RedEnd,
			  _("Color and opacity at the end of life. Drop a swatch from the Palette panel to set them."));
	ImGui::TextWrappedUnformatted(
		_("RGB values above one contribute to bloom. Alpha and size follow editable lifetime curves."));
}

void ParticlePanel::curves() {
	slider(Parameter::MidTime, _("Middle time"), 0.05f, 0.95f,
		   _("Fraction of the particle's lifetime when it reaches the middle color, size, and opacity."));
	const auto curve = [&](const char *title, const char *tooltip, Parameter a, Parameter b, Parameter c,
						   float maximum) {
		float x[] = {0, _settings.value(Parameter::MidTime), 1};
		float y[] = {_settings.value(a), _settings.value(b), _settings.value(c)};
		if (ImPlot::BeginPlot(title, ImVec2(-1, ImGui::Height(8.0f)), ImPlotFlags_NoLegend | ImPlotFlags_NoMenus)) {
			ImPlot::SetupAxes(_("Lifetime"), nullptr, ImPlotAxisFlags_Lock, ImPlotAxisFlags_Lock);
			ImPlot::SetupAxesLimits(0, 1, 0, maximum, ImGuiCond_Always);
			ImPlot::PlotLine(title, x, y, lengthof(x));
			bool edited = false;
			bool anyHeld = false;
			for (int i = 0; i < lengthof(x); ++i) {
				double px = x[i];
				double py = y[i];
				bool held = false;
				if (ImPlot::DragPoint(i, &px, &py, style::color(style::ColorBrushGizmoLine), ImGui::Size(0.75f), 0,
									  nullptr, nullptr, &held)) {
					edited = true;
					x[i] = (float)px;
					y[i] = (float)py;
				}
				anyHeld |= held;
			}
			if (edited) {
				_settings.setValue(a, math::clamp(y[0], 0.0f, maximum));
				_settings.setValue(b, math::clamp(y[1], 0.0f, maximum));
				_settings.setValue(c, math::clamp(y[2], 0.0f, maximum));
				_settings.setValue(Parameter::MidTime, math::clamp(x[1], 0.05f, 0.95f));
				_restart = true;
				_pendingCommit = true;
				if (anyHeld) {
					_curveDragging = true;
				} else {
					_curveDragging = false;
					_pendingCommit = false;
					changed();
				}
			} else if (_curveDragging && !anyHeld) {
				_curveDragging = false;
				_pendingCommit = false;
				changed();
			}
			ImPlot::EndPlot();
			ImGui::SetItemTooltipUnformatted(tooltip);
		}
	};
	curve(_("Size over lifetime"), _("Drag the points to set the size multiplier over the particle's life."),
		  Parameter::SizeStart, Parameter::SizeMid, Parameter::SizeEnd, 6);
	curve(_("Alpha over lifetime"), _("Drag the points to set particle opacity over its life."), Parameter::Alpha,
		  Parameter::AlphaMid, Parameter::AlphaEnd, 1);
}

bool ParticlePanel::menuBar() {
	if (!ImGui::BeginMenuBar()) {
		return false;
	}
	const bool scenePreview = _sceneMgr->hasParticlePreview();
	const bool hasEmitter = emitterNode(_emitter) != nullptr;
	const bool locked = _sceneMgr->isLocked();
	if (ImGui::BeginIconMenu(ICON_LC_FILE, _("File"))) {
		ImGui::BeginDisabled(locked);
		if (ImGui::IconMenuItem(ICON_LC_FILE_PLUS, _("New particle"))) {
			addEmitter();
		}
		ImGui::SetItemTooltipUnformatted(_("Create a particle emitter in the scene."));
		presets();
		ImGui::EndDisabled();
		ImGui::Separator();
		ImGui::CommandIconMenuItem(ICON_LC_SAVE, _("Save"), "save", true, &_app->commandListener());
		ImGui::EndMenu();
	}
	if (ImGui::BeginIconMenu(ICON_LC_MENU, _("Edit"))) {
		if (ImGui::IconMenuItem(ICON_LC_COPY, _("Duplicate"), nullptr, false, hasEmitter && !locked)) {
			duplicateEmitter();
		}
		ImGui::SetItemTooltipUnformatted(_("Make a copy of the selected emitter."));
		ImGui::EndMenu();
	}
	bool previewStarted = false;
	if (ImGui::BeginIconMenu(ICON_LC_MONITOR_PLAY, _("Scene preview"))) {
		bool enabled = scenePreview;
		ImGui::BeginDisabled(!scenePreview && !emitterNode(_emitter));
		if (ImGui::Checkbox(_("Preview in scene"), &enabled)) {
			if (enabled) {
				previewStarted = previewInScene();
				if (previewStarted) {
					ImGui::CloseCurrentPopup();
				}
			} else {
				_sceneMgr->stopParticlePreview();
				core::getVar(cfg::VoxEditAnimationPlaying)->setVal(false);
			}
		}
		ImGui::SetItemTooltipUnformatted(scenePreview ? _("Stop the effect and pause scene animation.")
													  : _("Play the emitter in the scene viewport."));
		ImGui::EndDisabled();
		ImGui::Separator();
		ImGui::Checkbox(_("Ground"), &_ground);
		ImGui::SetItemTooltipUnformatted(_("Show the ground in the particle preview."));
		ImGui::EndMenu();
	}
	ImGui::EndMenuBar();
	return previewStarted;
}

void ParticlePanel::timeline() {
	const bool hasEmitter = emitterNode(_emitter) != nullptr;
	ImGui::BeginDisabled(!hasEmitter);
	const char *playbackHelp = _playing ? _("Pause the particle preview.") : _("Resume the particle preview.");
	if (ImGui::Button(_playing ? ICON_LC_PAUSE "###playback" : ICON_LC_PLAY "###playback")) {
		_playing = !_playing;
	}
	ImGui::SetItemTooltipUnformatted(playbackHelp);
	ImGui::SameLine();
	if (ImGui::Button(ICON_LC_ROTATE_CCW "###restart")) {
		_restart = true;
	}
	ImGui::SetItemTooltipUnformatted(_("Restart the particle preview from the beginning."));
	ImGui::SameLine();
	if (ImGui::Button(ICON_LC_STEP_FORWARD "###step")) {
		if (_runtime.running()) {
			if (_runtime.update(particle::ParticleSystem::FixedTimeStep)) {
				_time += (float)particle::ParticleSystem::FixedTimeStep;
			} else {
				_message = _runtime.error();
				_hasRuntimeError = true;
			}
		}
		_playing = false;
	}
	ImGui::SetItemTooltipUnformatted(_("Pause and advance the preview by one simulation step."));
	ImGui::EndDisabled();
	ImGui::SameLine();
	if (ImGui::Button(ICON_LC_VIDEO "###reset-camera")) {
		resetCamera();
	}
	ImGui::SetItemTooltipUnformatted(_("Reset camera to the default angle and fit the current particles."));
	ImGui::SameLine();
	ImGui::BeginDisabled(!hasEmitter);
	ImGui::Checkbox(_("Loop"), &_loop);
	ImGui::SetItemTooltipUnformatted(_("Repeat the preview using the loop period."));
	ImGui::SameLine();
	ImGui::SetNextItemWidth(ImGui::Size(9.0f));
	ImGui::SliderFloat(_("Speed"), &_speed, 0.1f, 2, "%.1fx");
	ImGui::SetItemTooltipUnformatted(_("Set how fast the particle preview plays."));
	ImGui::SameLine();
	ImGui::SetNextItemWidth(ImGui::Size(9.0f));
	ImGui::SliderFloat(_("Loop period"), &_period, 0.1f, 10, "%.1f s");
	ImGui::SetItemTooltipUnformatted(_("Set how often the preview restarts when Loop is on."));
	float time = _time;
	const char *label = _("Timeline");
	ImGui::SetNextItemWidth(-ImGui::CalcTextSize(label).x - ImGui::GetStyle().ItemInnerSpacing.x);
	if (ImGui::SliderFloat(label, &time, 0, math::max(_period, 10.0f), "%.2f s")) {
		seek(time);
	}
	ImGui::SetItemTooltipUnformatted(_("Scrub to a point in the preview and pause there."));
	ImGui::EndDisabled();
}

void ParticlePanel::canvas() {
	const ImVec2 available = ImGui::GetContentRegionAvail();
	const float minimum = ImGui::Size(PreviewMinimum);
	const ImVec2 size(math::max(minimum, available.x), math::max(minimum, available.y));
	const math::Vec2i pixelSize = previewPixelSize(size);
	_context.enableBloom = core::getVar(cfg::ClientBloom)->boolVal();
	_context.updateMultisampling();
	if (!_context.resize(pixelSize)) {
		ImGui::TextUnformatted(_("Particle preview resize failed."));
		return;
	}
	_camera.setSize(pixelSize);
	math::Vec3f worldPos = _target + math::Vec3f(math::sin(_yaw) * math::cos(_pitch), math::sin(_pitch),
												 math::cos(_yaw) * math::cos(_pitch)) *
										 _distance;
	_camera.setWorldPosition(worldPos);
	_camera.lookAt(_target);
	_camera.update(0);
	const video::FrameBuffer &target = _context.displayFrameBuffer();
	const math::Vec4f old = video::currentClearColor();
	video::clearColor(color::Clear());
	{
		video::ScopedState depth(video::State::DepthTest, true);
		video::ScopedState mask(video::State::DepthMask, true);
		video::ScopedState cull(video::State::CullFace, false);
		_context.beginFrame();
		const video::FrameBufferAttachment color[] = {video::FrameBufferAttachment::Color0};
		video::drawBuffers(1, color);
		if (_ground) {
			_shapes.render(_floor, _camera);
			// Lift the grid above the floor in world units to avoid z-fighting.
			constexpr float GridOverlayHeight = 0.02f;
			_sceneMgr->modifier().renderGridPlane(
				_camera, math::translate(math::Vec3f(0, PreviewGroundY + GridOverlayHeight, 0)));
		}
		_context.resolveMultisampling();
		_context.sceneHasGlow =
			_renderer.render(_runtime.particles(), _camera, target) && _renderer.stats().visible > 0;
		_context.applyBloom();
		_context.beginOverlays();
		_context.endFrame();
	}
	video::clearColor(old);
	const math::Vec4f uv = target.uv();
	ImGui::Image(target.texture()->handle(), size, math::Vec2f(uv.x, uv.y), math::Vec2f(uv.z, uv.w));
	const bool hovered = ImGui::IsItemHovered();
	if (hovered) {
		_distance = math::clamp(_distance * math::pow(0.85f, ImGui::GetIO().MouseWheel), 8.0f, 200.0f);
		if (ImGui::IsMouseClicked(ImGuiMouseButton_Middle) || ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
			_draggingCamera = true;
		}
	}
	if (!ImGui::IsMouseDown(ImGuiMouseButton_Middle) && !ImGui::IsMouseDown(ImGuiMouseButton_Right)) {
		_draggingCamera = false;
	}
	if (hovered || _draggingCamera) {
		if (ImGui::IsMouseDragging(ImGuiMouseButton_Middle)) {
			const ImVec2 delta = ImGui::GetIO().MouseDelta;
			_target += (_camera.up() * delta.y - _camera.right() * delta.x) * _distance * 0.002f;
		}
		if (ImGui::IsMouseDragging(ImGuiMouseButton_Right)) {
			_yaw -= ImGui::GetIO().MouseDelta.x * 0.008f;
			_pitch = math::clamp(_pitch + ImGui::GetIO().MouseDelta.y * 0.006f, 0.05f, 1.5f);
		}
	}
}

void ParticlePanel::inspector() {
	if (!_message.empty()) {
		ImGui::TextWrappedUnformatted(_message.c_str());
	}
	const scenegraph::SceneGraphNodeParticleEmitter *emitter = emitterNode(_emitter);
	if (!emitter) {
		ImGui::TextWrappedUnformatted(
			_("Select a particle emitter, or choose New particle or Load preset in the File menu."));
		return;
	}
	ImGui::BeginDisabled(_sceneMgr->isLocked());
	if (!_editingName) {
		_name = emitter->name();
	}
	ImGui::InputText(_("Name"), &_name);
	_editingName = ImGui::IsItemActive();
	if (ImGui::IsItemDeactivatedAfterEdit()) {
		_sceneMgr->nodeRename(_emitter, _name);
		_editingName = false;
	}
	ImGui::SetItemTooltipUnformatted(_("Name used for the emitter in the scene."));
	ImGui::PushID("emission-section");
	if (ImGui::CollapsingHeader(_("Emission"), ImGuiTreeNodeFlags_DefaultOpen)) {
		ImGui::PushID("controls");
		controls();
		ImGui::PopID();
	}
	ImGui::PopID();
	ImGui::PushID("motion-section");
	if (ImGui::CollapsingHeader(_("Motion"))) {
		slider(Parameter::Speed, _("Speed"), 0, 100, _("Initial particle speed in scene units per second."));
		slider(Parameter::SpeedVariation, _("Speed variation"), 0, 1,
			   _("Fraction of the initial speed that can vary randomly between particles."));
		slider(Parameter::Spread, _("Cone angle"), 0, 360,
			   _("Angle in degrees over which particles spread around the emission direction."));
		slider(Parameter::Gravity, _("Gravity"), -50, 50,
			   _("Vertical acceleration. Positive values pull down and negative values pull up."));
		slider(Parameter::Drag, _("Drag"), 0, 10, _("How quickly particles lose speed as they travel."));
		slider(Parameter::Spin, _("Spin"), -20, 20,
			   _("Maximum rate at which each particle rotates, in radians per second."));
	}
	ImGui::PopID();
	ImGui::PushID("appearance-section");
	if (ImGui::CollapsingHeader(_("Appearance"), ImGuiTreeNodeFlags_DefaultOpen)) {
		appearance();
	}
	ImGui::PopID();
	ImGui::PushID("curves-section");
	if (ImGui::CollapsingHeader(_("Lifetime curves"))) {
		curves();
	}
	ImGui::PopID();
	ImGui::EndDisabled();
}

bool ParticlePanel::previewInScene() {
	if (!_sceneMgr->startParticlePreview(_emitter)) {
		_message = _sceneMgr->particlePreview().error();
		if (_message.empty()) {
			_message = _("Wait for the active scene operation before starting the preview.");
			_hasRuntimeError = false;
		} else {
			_hasRuntimeError = true;
		}
		return false;
	}
	_message = _("Particle preview is running in the scene.");
	_hasRuntimeError = false;
	return true;
}

void ParticlePanel::prepare() {
	const scenegraph::SceneGraph &scene = _sceneMgr->sceneGraph();
	if (_root != scene.root().uuid()) {
		_root = scene.root().uuid();
		_runtime.stop();
		_previewScene.clear();
		_time = 0;
		_emitter = core::UUID{};
		_lastBlobData = nullptr;
		_pendingCommit = false;
		_curveDragging = false;
		_editingName = false;
		_settingsSynced = false;
		_restart = false;
	}
	const core::UUID active = scene.activeNodeUUID();
	if (!emitterNode(_emitter)) {
		_emitter = core::UUID{};
		_lastBlobData = nullptr;
		_pendingCommit = false;
		_curveDragging = false;
		_editingName = false;
		_settingsSynced = false;
		if (_runtime.running() || !_runtime.particles().empty() || _restart) {
			_runtime.stop();
			_previewScene.clear();
			_time = 0;
			_restart = false;
		}
	}
	if (emitterNode(active) && active != _emitter) {
		_emitter = active;
		_lastBlobData = nullptr;
		_pendingCommit = false;
		_curveDragging = false;
		_editingName = false;
		_settingsSynced = false;
		_restart = true;
	}
	const double now = _app->nowSeconds();
	const double delta = _lastFrame > 0 ? math::clamp(now - _lastFrame, 0.0, 0.1) : 0;
	_lastFrame = now;
	const scenegraph::SceneGraphNodeParticleEmitter *currentEmitter = emitterNode(_emitter);
	if (!currentEmitter) {
		return;
	}
	if (!_pendingCommit) {
		const memento::MementoHandler &history = _sceneMgr->mementoHandler();
		const uint8_t mementoPos = history.statePosition();
		const size_t mementoSize = history.stateSize();
		if (!_settingsSynced || _lastMementoPos != mementoPos || _lastMementoSize != mementoSize) {
			const scenegraph::SceneGraphNodeParticleEmitter::Settings currentSettings = readSettings();
			const scenegraph::BlobData *currentBlobData = currentEmitter->blobData().get();
			_restart |= !(_settings == currentSettings) || _lastBlobData != currentBlobData;
			for (auto it = _previewScene.begin(scenegraph::SceneGraphNodeType::ParticleEmitter);
				 !_restart && it != _previewScene.end(); ++it) {
				const auto &cached = scenegraph::toParticleEmitterNode(*it);
				if (cached.uuid() == _emitter) {
					continue;
				}
				const auto *layer = emitterNode(cached.uuid());
				_restart = !layer || cached.spriteUUID() != layer->spriteUUID() ||
						   cached.blobData() != layer->blobData() ||
						   cached.shape() != layer->shape();
			}
			_settings = currentSettings;
			_lastMementoPos = mementoPos;
			_lastMementoSize = mementoSize;
			_lastBlobData = currentBlobData;
			_settingsSynced = true;
		}
	}
	if (_runtime.spriteResourcesChanged()) {
		_restart = true;
	}
	if (_restart || (_loop && _playing && _time >= _period)) {
		restart();
	}
	if (_playing && _runtime.running()) {
		if (_runtime.update(delta * _speed)) {
			_time += (float)(delta * _speed);
		} else {
			_message = _runtime.error();
			_hasRuntimeError = true;
		}
	}
}

bool ParticlePanel::update(const char *id) {
	core_trace_scoped(ParticlePanel);
	static ui::ScopedPanel panel(cfg::VoxEditShowParticleEditor);
	if (!panel.isOpen()) {
		return false;
	}
	const core::String &title = makeTitle(ICON_LC_SPARKLES, _("Particle Editor"), id);
	bool previewStarted = false;
	_hovered = false;
	if (ImGui::Begin(title.c_str(), nullptr, ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_MenuBar)) {
		_hovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows);
		if (!initPreview()) {
			ImGui::TextUnformatted(_("Particle preview initialization failed."));
			ImGui::End();
			return false;
		}
		prepare();
		previewStarted = menuBar();
		if (ImGui::BeginTable("particle-workspace", 2, ImGuiTableFlags_Resizable | ImGuiTableFlags_BordersInnerV)) {
			ImGui::TableSetupColumn("Preview", ImGuiTableColumnFlags_WidthStretch, 0.58f);
			ImGui::TableSetupColumn("Inspector", ImGuiTableColumnFlags_WidthStretch, 0.42f);
			ImGui::TableNextRow();
			ImGui::TableNextColumn();
			if (ImGui::BeginChild("preview")) {
				const float timelineHeight = 2.0f * ImGui::GetFrameHeightWithSpacing();
				const ImGuiWindowFlags canvasFlags = ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
				if (ImGui::BeginChild("canvas", ImVec2(0, -timelineHeight), ImGuiChildFlags_None, canvasFlags)) {
					canvas();
				}
				ImGui::EndChild();
				timeline();
			}
			ImGui::EndChild();
			ImGui::TableNextColumn();
			if (ImGui::BeginChild("settings")) {
				inspector();
			}
			ImGui::EndChild();
			ImGui::EndTable();
		}
	}
	ImGui::End();
	return previewStarted;
}

} // namespace voxedit
