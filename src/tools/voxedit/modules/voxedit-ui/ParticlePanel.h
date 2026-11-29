/**
 * @file
 */

#pragma once

#include "core/SharedPtr.h"
#include "core/UUID.h"
#include "math/Vec3f.h"
#include "particle/ParticleRenderer.h"
#include "particle/ParticleSystem.h"
#include "render/ShapeRenderer.h"
#include "scenegraph/SceneGraph.h"
#include "scenegraph/SceneGraphNodeParticleEmitter.h"
#include "ui/Panel.h"
#include "video/Camera.h"
#include "voxelrender/RenderContext.h"

namespace voxedit {

class SceneManager;

class ParticlePanel : public ui::Panel {
private:
	using Parameter = scenegraph::SceneGraphNodeParticleEmitter::Parameter;
	static constexpr float DefaultYaw = 0.65f;
	static constexpr float DefaultPitch = 0.4f;
	static constexpr float DefaultDistance = 65.0f;
	static constexpr float DefaultTargetY = 4.0f;

	core::SharedPtr<SceneManager> _sceneMgr;
	scenegraph::SceneGraphNodeParticleEmitter::Settings _settings;
	core::UUID _root;
	core::UUID _emitter;
	core::String _presetFilter;
	core::String _name;
	core::String _message;
	scenegraph::SceneGraph _previewScene;
	particle::ParticleSystem _runtime;
	voxelrender::RenderContext _context;
	particle::ParticleRenderer _renderer;
	render::ShapeRenderer _shapes;
	video::Camera _camera;
	int _floor = -1;
	math::Vec3f _target{0, DefaultTargetY, 0};
	float _yaw = DefaultYaw;
	float _pitch = DefaultPitch;
	float _distance = DefaultDistance;
	float _time = 0;
	float _period = 3;
	float _speed = 1;
	double _lastFrame = 0;
	bool _initialized = false;
	bool _hovered = false;
	bool _draggingCamera = false;
	bool _playing = true;
	bool _loop = true;
	bool _ground = true;
	bool _restart = false;
	bool _pendingCommit = false;
	bool _curveDragging = false;
	bool _editingName = false;
	bool _hasRuntimeError = false;
	bool _settingsSynced = false;
	uint8_t _lastMementoPos = 0;
	size_t _lastMementoSize = 0;
	const scenegraph::BlobData *_lastBlobData = nullptr;
	bool initPreview();
	bool restart();
	void seek(float time);
	const scenegraph::SceneGraphNodeParticleEmitter *emitterNode(const core::UUID &uuid) const;
	scenegraph::SceneGraphNodeParticleEmitter::Settings readSettings() const;
	void presets();
	void duplicateEmitter();
	void controls();
	void appearance();
	void spriteFiles();
	void curves();
	bool menuBar();
	void canvas();
	void timeline();
	void prepare();
	void inspector();
	bool previewInScene();
	bool addEmitter(const core::String &preset = {});
	void slider(Parameter parameter, const char *label, float minimum, float maximum, const char *tooltip,
				const char *format = "%.2f");
	void combo(Parameter parameter, const char *label, const char *const *items, int count, const char *tooltip);
	void checkbox(Parameter parameter, const char *label, const char *tooltip);
	void commitContinuous(bool edited);
	void changed();

public:
	ParticlePanel(ui::IMGUIApp *app, const core::SharedPtr<SceneManager> &sceneMgr);
	bool update(const char *id);
	bool isHovered() const {
		return _hovered;
	}
	void resetCamera();
	void shutdown();
#ifdef IMGUI_ENABLE_TEST_ENGINE
	void registerUITests(ImGuiTestEngine *engine, const char *id) override;
#endif
};

} // namespace voxedit
