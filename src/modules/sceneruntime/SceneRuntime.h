/**
 * @file
 */
#pragma once

#include "scenegraph/SceneGraph.h"
#include "SceneScriptInput.h"
#include "core/ScopedPtr.h"
#include "core/SharedPtr.h"
#include "core/collection/Buffer.h"
#include "core/collection/DynamicBitSet.h"
#include "network/MessageChannel.h"

namespace cfg {
constexpr const char *SceneScriptMaxChangedNodes = "g_scriptmaxchangednodes";
}

namespace scenegraph {

struct SceneScriptHud;
class SceneGraphScript;

struct SceneScriptNodeChanges {
	static constexpr int TileSize = 8;
	core::Buffer<math::Vec3i> editedTiles;
	core::DynamicBitSet pendingTiles;
	bool wholeVolume = false;
	voxel::Region volume = voxel::Region::InvalidRegion;
	bool palette = false;
	bool properties = false;
	bool transform = false;
	bool added = false;
	bool animations = false;
};
using SceneScriptChanges = core::DynamicMap<int, SceneScriptNodeChanges>;

struct SceneScriptEvent {
	enum class Type : uint8_t { PlaySound, EmitParticles, MetricGauge, MetricCount };
	Type type;
	int nodeId;
	FrameIndex frame = InvalidFrame;
	int value = 0;
	core::String key{};
};
using SceneScriptEvents = core::DynamicArray<SceneScriptEvent>;

class ISceneRuntime {
public:
	virtual ~ISceneRuntime() = default;
	virtual void reset() = 0;
	virtual void resetScript() = 0;
	virtual void invalidateScriptApproval(const SceneGraph &graph) = 0;
	virtual void setScriptEnabled(const SceneGraph &graph, bool enabled, const core::String &source = {}) = 0;
	virtual const core::String &sceneSource() const = 0;
	virtual bool scriptEnabled(const SceneGraph &graph) const = 0;
	virtual bool tick(SceneGraph &graph, double deltaSeconds, double nowSeconds = 0.0, FrameIndex frameIdx = 0) = 0;
	virtual void setChannel(const core::SharedPtr<network::MessageChannel> &channel) = 0;
	virtual SceneScriptInput &input() = 0;
	virtual const core::String &error() const = 0;
	virtual const SceneScriptChanges &changes() const = 0;
	virtual const SceneScriptEvents &events() const = 0;
	virtual const SceneScriptHud &hud() const = 0;
};

using SceneRuntimePtr = core::SharedPtr<ISceneRuntime>;

struct SceneAIDebugger {
	core::SharedPtr<network::MessageChannel> channel;
	core::String request;
	core::String response;
};

class SceneRuntime : public ISceneRuntime {
private:
	SceneScriptInput _input;
	core::SharedPtr<network::MessageChannel> _channel;
	SceneAIDebugger _aiDebugger;
	core::ScopedPtr<SceneGraphScript> _scriptRuntime;
	SceneScriptEvents _events;
	core::String _sceneSource;
	core::String _eventAnimation;
	FrameIndex _eventFrame = InvalidFrame;
	const SceneGraph *_graph = nullptr;
	uint64_t _simulationRevision = 0;
	uint64_t _nodeRemovalRevision = 0;
	uint64_t _scriptRevision = 0;
	bool _simulationFailed = false;
	double _simulationRemainder = 0.0;
	SceneGraphNodeBlobData _approvedScript;
	struct ApprovedModule {
		core::UUID uuid;
		core::String name;
		SceneGraphNodeBlobData source;
	};
	core::DynamicArray<ApprovedModule> _approvedModules;
	bool tickScene(SceneGraph &graph, double deltaSeconds, double nowSeconds, FrameIndex frameIdx);

public:
	explicit SceneRuntime(const core::SharedPtr<network::MessageChannel> &channel = {});
	~SceneRuntime() override;
	void reset() override;
	void resetScript() override;
	void invalidateScriptApproval(const SceneGraph &graph) override;
	void setScriptEnabled(const SceneGraph &graph, bool enabled, const core::String &source = {}) override;
	const core::String &sceneSource() const override { return _sceneSource; }
	bool scriptEnabled(const SceneGraph &graph) const override;
	bool tick(SceneGraph &graph, double deltaSeconds, double nowSeconds = 0.0, FrameIndex frameIdx = 0) override;
	void setAIDebugger(const core::SharedPtr<network::MessageChannel> &channel) {
		_aiDebugger.channel = channel;
	}
	SceneAIDebugger &aiDebugger() {
		return _aiDebugger;
	}
	void setChannel(const core::SharedPtr<network::MessageChannel> &channel) override { _channel = channel; }
	SceneScriptInput &input() override { return _input; }
	const core::String &error() const override;
	const SceneScriptChanges &changes() const override;
	const SceneScriptEvents &events() const override;
	const SceneScriptHud &hud() const override;
};

} // namespace scenegraph
