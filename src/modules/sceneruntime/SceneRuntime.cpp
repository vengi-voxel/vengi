/**
 * @file
 */
#include "SceneRuntime.h"
#include "scenegraph/SceneGraphNodeData.h"
#include "SceneGraphLUA.h"
#include "core/Log.h"

namespace scenegraph {

SceneRuntime::SceneRuntime(const core::SharedPtr<network::MessageChannel> &channel) : _channel(channel) {
}

SceneRuntime::~SceneRuntime() = default;

void SceneRuntime::reset() {
	_graph = nullptr;
	_simulationFailed = false;
	_simulationTime = _simulationRemainder = 0.0;
	_approvedModules.clear();
	_approvedScript.release();
	_input.clear();
	resetScript();
}

void SceneRuntime::resetScript() {
	if (_scriptRuntime != nullptr) {
		_scriptRuntime->reset();
	}
}

bool SceneRuntime::scriptEnabled(const SceneGraph &graph) const {
	if (!_approvedScript || _graph != &graph || _scriptRevision != graph.scriptRevision()) {
		return false;
	}
	const SceneGraphNodeData *script = graph.scriptNode();
	if (!script || script->blobData() != _approvedScript) {
		return false;
	}
	size_t i = 0;
	for (const core::UUID &uuid : graph.root().children()) {
		const SceneGraphNodeData *module = toDataNode(graph.findNodeByUUID(uuid));
		if (!module || !module->isSceneScriptModule()) {
			continue;
		}
		if (i == _approvedModules.size()) {
			return false;
		}
		const ApprovedModule &approved = _approvedModules[i++];
		if (approved.uuid != uuid || approved.name != module->name() || approved.source != module->blobData()) {
			return false;
		}
	}
	return i == _approvedModules.size();
}

void SceneRuntime::setScriptEnabled(const SceneGraph &graph, bool enabled) {
	if (_graph && _graph != &graph) {
		reset();
	}
	if (enabled && scriptEnabled(graph)) {
		return;
	}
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
	static const SceneScriptEvents empty;
	return _scriptRuntime ? _scriptRuntime->events() : empty;
}

const SceneScriptHud &SceneRuntime::hud() const {
	static const SceneScriptHud empty;
	return _scriptRuntime && !_simulationFailed ? _scriptRuntime->hud() : empty;
}

bool SceneRuntime::tick(SceneGraph &graph, double deltaSeconds, double nowSeconds, FrameIndex frameIdx) {
	if (_channel) {
		_channel->update();
	}
	invalidateScriptApproval(graph);
	ScenePhysics &physics = graph.physics();
	if (_graph != &graph || _simulationRevision != physics.revision()) {
		_graph = &graph;
		_simulationRevision = physics.revision();
		_simulationFailed = false;
		_simulationTime = _simulationRemainder = 0.0;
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
	if (!physics.enabled()) {
		if (!_approvedScript) {
			return false;
		}
		const bool result =
			_scriptRuntime->tick(graph, _approvedScript, deltaSeconds, nowSeconds, frameIdx, &_input, _channel.get());
		_input.clearMouseEdges();
		return result;
	}
	if (_simulationFailed) {
		return false;
	}
	constexpr double Step = 1.0 / 60.0;
	// Drop backlog on long frames so the simulation cannot stall its host while catching up.
	if (deltaSeconds > 0.0) {
		_simulationRemainder = core_min(_simulationRemainder + deltaSeconds, 4.0 * Step);
	}
	while (_simulationRemainder + 1e-9 >= Step) {
		_simulationRemainder = core_max(0.0, _simulationRemainder - Step);
		_simulationTime += Step;
		physics.syncBodies(frameIdx);
		if (_approvedScript) {
			_scriptRuntime->tick(graph, _approvedScript, Step, _simulationTime, frameIdx, &_input, _channel.get());
			_input.clearMouseEdges();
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
