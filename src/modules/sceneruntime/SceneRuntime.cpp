/**
 * @file
 */
#include "SceneRuntime.h"
#include "scenegraph/SceneGraphNodeData.h"
#include "SceneGraphLUA.h"
#include "app/I18N.h"
#include "core/Log.h"
#include "core/Var.h"

namespace scenegraph {

SceneRuntime::SceneRuntime(const core::SharedPtr<network::MessageChannel> &channel) : _channel(channel) {
	core::registerVar(core::VarDef(cfg::SceneScriptMaxChangedNodes, 32, 1, 65536, N_("Scene script node limit"),
								   N_("Maximum number of distinct nodes a scene script can change per update")));
}

SceneRuntime::~SceneRuntime() = default;

void SceneRuntime::reset() {
	_graph = nullptr;
	_sceneSource.clear();
	_eventFrame = InvalidFrame;
	_eventAnimation.clear();
	_simulationFailed = false;
	_simulationRemainder = 0.0;
	_approvedModules.clear();
	_approvedScript.release();
	_input.clear();
	resetScript();
}

void SceneRuntime::resetScript() {
	_aiDebugger.request.clear();
	_aiDebugger.response.clear();
	_events.clear();
	_input.uiValues.clear();
	_input.clearFixedEdges();
	if (_scriptRuntime != nullptr) {
		_scriptRuntime->reset();
	}
}

bool SceneRuntime::scriptEnabled(const SceneGraph &graph) const {
	if (!_approvedScript || _graph != &graph || _scriptRevision != graph.scriptRevision() || !graph.hasNode(0)) {
		return false;
	}
	bool foundScript = false;
	size_t i = 0;
	for (const core::UUID &uuid : graph.root().children()) {
		const SceneGraphNodeData *data = toDataNode(graph.findNodeByUUID(uuid));
		if (!data) {
			continue;
		}
		if (data->isSceneScript()) {
			if (foundScript || data->blobData() != _approvedScript) {
				return false;
			}
			foundScript = true;
			continue;
		}
		if (!data->isSceneScriptModule()) {
			continue;
		}
		if (i == _approvedModules.size()) {
			return false;
		}
		const ApprovedModule &approved = _approvedModules[i++];
		if (approved.uuid != uuid || approved.name != data->name() || approved.source != data->blobData()) {
			return false;
		}
	}
	return foundScript && i == _approvedModules.size();
}

void SceneRuntime::setScriptEnabled(const SceneGraph &graph, bool enabled, const core::String &source) {
	if (_graph && _graph != &graph) {
		reset();
	}
	if (enabled && _sceneSource == source && scriptEnabled(graph)) {
		return;
	}
	_sceneSource = source;
	_approvedModules.clear();
	_approvedScript.release();
	resetScript();
	const SceneGraphNodeData *script = enabled ? graph.scriptNode() : nullptr;
	if (!script || !script->hasBlobData()) {
		return;
	}
	_graph = &graph;
	_scriptRevision = graph.scriptRevision();
	_approvedScript = script->blobData();
	for (const core::UUID &uuid : graph.root().children()) {
		const SceneGraphNodeData *module = toDataNode(graph.findNodeByUUID(uuid));
		if (module && module->isSceneScriptModule()) {
			_approvedModules.push_back({uuid, module->name(), module->blobData()});
		}
	}
}

void SceneRuntime::invalidateScriptApproval(const SceneGraph &graph) {
	if (_approvedScript && !scriptEnabled(graph)) {
		setScriptEnabled(graph, false);
	}
}

const core::String &SceneRuntime::error() const {
	if (_scriptRuntime == nullptr) {
		return core::String::Empty;
	}
	return _scriptRuntime->error();
}

const SceneScriptChanges &SceneRuntime::changes() const {
	if (_scriptRuntime == nullptr) {
		static const SceneScriptChanges empty;
		return empty;
	}
	return _scriptRuntime->changes();
}

const SceneScriptEvents &SceneRuntime::events() const {
	return _events;
}

const SceneScriptHud &SceneRuntime::hud() const {
	static const SceneScriptHud empty;
	return _scriptRuntime && !_simulationFailed ? _scriptRuntime->hud() : empty;
}

bool SceneRuntime::tick(SceneGraph &graph, double deltaSeconds, double nowSeconds, FrameIndex frameIdx) {
	if (_graph != &graph) {
		_eventFrame = InvalidFrame;
	}
	if (_channel) {
		_channel->update();
		_channel->setBatching(true);
	}
	const bool result = tickScene(graph, deltaSeconds, nowSeconds, frameIdx);
	if (_channel) {
		_channel->setBatching(false);
	}
	_events.clear();
	if (_scriptRuntime) {
		_events.append(_scriptRuntime->events());
	}
	if (_eventAnimation != graph.activeAnimation() || _eventFrame == InvalidFrame || frameIdx != _eventFrame) {
		FrameIndex first = frameIdx;
		if (_eventAnimation == graph.activeAnimation() && _eventFrame != InvalidFrame) {
			first = frameIdx > _eventFrame ? _eventFrame + 1 : 0;
		}
		for (const AnimationEvent &event : graph.animationEvents(first, frameIdx)) {
			const bool isEmitter = graph.node(event.nodeId).isParticleEmitterNode();
			const SceneScriptEvent::Type type =
				isEmitter ? SceneScriptEvent::Type::EmitParticles : SceneScriptEvent::Type::PlaySound;
			_events.push_back({type, event.nodeId, event.frame});
		}
		_eventAnimation = graph.activeAnimation();
		_eventFrame = frameIdx;
	}
	return result;
}

bool SceneRuntime::tickScene(SceneGraph &graph, double deltaSeconds, double nowSeconds, FrameIndex frameIdx) {
	invalidateScriptApproval(graph);
	ScenePhysics &physics = graph.physics();
	if (_graph != &graph || _simulationRevision != physics.revision()) {
		_graph = &graph;
		_simulationRevision = physics.revision();
		_simulationFailed = false;
		_simulationRemainder = 0.0;
		resetScript();
	}
	if (_nodeRemovalRevision != graph.nodeRemovalRevision()) {
		_nodeRemovalRevision = graph.nodeRemovalRevision();
		resetScript();
	}
	if (_approvedScript && _scriptRuntime == nullptr) {
		_scriptRuntime = new SceneGraphScript(*this);
	}
	if (_scriptRuntime) {
		_scriptRuntime->beginUpdate();
	}
	if (_simulationFailed) {
		return false;
	}
	if (physics.enabled()) {
		physics.syncBodies(frameIdx);
	}
	bool ticked = false;
	if (_approvedScript) {
		ticked = _scriptRuntime->tick(graph, _approvedScript, deltaSeconds, nowSeconds, frameIdx, &_input,
									  _channel.get(), false, &_aiDebugger);
		if (physics.enabled()) {
			_input.fixedMouseWheel += _input.mouseWheel;
			_input.fixedMousePressed |= _input.mousePressed;
			_input.fixedMouseReleased |= _input.mouseReleased;
		}
		_input.clearStep();
	}
	if (hud().pauseSimulation) {
		_simulationRemainder = 0.0;
		_input.clearFixedEdges();
		return ticked;
	}
	if (!physics.enabled()) {
		return ticked;
	}
	constexpr double Step = 1.0 / 60.0;
	// Drop backlog on long frames so the simulation cannot stall its host while catching up.
	if (deltaSeconds > 0.0) {
		_simulationRemainder = core_min(_simulationRemainder + deltaSeconds, 4.0 * Step);
	}
	while (_simulationRemainder + 1e-9 >= Step) {
		_simulationRemainder = core_max(0.0, _simulationRemainder - Step);
		if (_approvedScript) {
			_scriptRuntime->tick(graph, _approvedScript, Step, nowSeconds, frameIdx, &_input, _channel.get(), true);
			_input.clearFixedEdges();
			for (const auto *change : _scriptRuntime->changes()) {
				if (change->value.properties) {
					physics.syncBodies(frameIdx);
					break;
				}
			}
		}
		if (!physics.step(frameIdx, Step)) {
			Log::error("Scene simulation exceeded its physics work budget");
			_simulationFailed = true;
			return false;
		}
	}
	return error().empty();
}

} // namespace scenegraph
