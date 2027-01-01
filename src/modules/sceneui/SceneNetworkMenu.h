/**
 * @file
 */
#pragma once

#include "core/SharedPtr.h"
#include "core/String.h"
#include "network/MessageTransport.h"

namespace scenegraph {
class ISceneRuntime;
}

namespace sceneui {

class SceneNetworkMenu {
private:
	core::SharedPtr<network::MessageTransport> _channel;
	core::String _address = "127.0.0.1";
	int _port = 14000;

	void renderPlayers();

public:
	bool open(scenegraph::ISceneRuntime &runtime, bool host, const core::String &address, uint16_t port);
	void reset(scenegraph::ISceneRuntime &runtime);
	const core::String &error() const;
	void render(scenegraph::ISceneRuntime &runtime);
	void renderControls(scenegraph::ISceneRuntime &runtime, const core::String &mode = core::String::Empty);
};

} // namespace sceneui
