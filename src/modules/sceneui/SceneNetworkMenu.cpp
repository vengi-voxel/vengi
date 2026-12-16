/**
 * @file
 */

#include "SceneNetworkMenu.h"
#include "app/I18N.h"
#include "network/Network.h"
#include "sceneruntime/SceneRuntime.h"
#include "ui/IMGUIEx.h"

namespace sceneui {

bool SceneNetworkMenu::open(scenegraph::ISceneRuntime &runtime, bool host, const core::String &address, uint16_t port) {
	if (!_channel) {
		_channel = core::make_shared<network::MessageTransport>();
	}
	_address = address;
	_port = port;
	runtime.setChannel(_channel);
	return host ? _channel->host(port, _address) : _channel->connect(_address, port);
}

void SceneNetworkMenu::reset(scenegraph::ISceneRuntime &runtime) {
	if (_channel) {
		_channel->close();
		runtime.setChannel({});
		_channel = {};
	}
}

const core::String &SceneNetworkMenu::error() const {
	return _channel ? _channel->error() : core::String::Empty;
}

void SceneNetworkMenu::render(scenegraph::ISceneRuntime &runtime) {
	if (!network::isNetworkSupported() || !ImGui::BeginMenu(_("Network"))) {
		return;
	}
	renderControls(runtime);
	ImGui::EndMenu();
}

void SceneNetworkMenu::renderControls(scenegraph::ISceneRuntime &runtime) {
	if (!network::isNetworkSupported()) {
		ImGui::TextUnformatted(_("Network unavailable"));
		return;
	}
	const bool active = _channel && _channel->active();
	ImGui::BeginDisabled(active);
#ifdef __EMSCRIPTEN__
	ImGui::InputInt(_("Room code"), &_port);
#else
	ImGui::InputText(_("Address"), &_address);
	ImGui::InputInt(_("Port"), &_port);
#endif
	ImGui::BeginDisabled(_address.empty() || _port < 1 || _port > UINT16_MAX);
	const bool host = ImGui::Button(_("Host"));
	ImGui::SameLine();
	const bool connect = ImGui::Button(_("Connect"));
	ImGui::EndDisabled();
	ImGui::EndDisabled();
	if (host || connect) {
		open(runtime, host, _address, (uint16_t)_port);
	}
	if (_channel) {
		ImGui::TextUnformatted(_channel->connectionState());
		if (!error().empty()) {
			ImGui::TextUnformatted(error().c_str());
		}
		if (_channel->active() && ImGui::Button(_("Close"))) {
			_channel->close();
		}
	}
}

} // namespace sceneui
