/**
 * @file
 */

#include "SceneNetworkMenu.h"
#include "app/I18N.h"
#include "network/Network.h"
#include "sceneruntime/SceneRuntime.h"
#include "ui/IMGUIEx.h"
#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#endif

namespace sceneui {

#ifdef __EMSCRIPTEN__
// clang-format off
EM_JS(int, copiedRoom, (), {
	return Module["copyRoomLink"] ? (Module["copiedRoom"] || 0) : -1;
});

EM_JS(void, copyHostedRoomLink, (int room, const char *label), {
	Module["copyRoomLink"](room, UTF8ToString(label));
});
// clang-format on
#endif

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

void SceneNetworkMenu::renderControls(scenegraph::ISceneRuntime &runtime, const core::String &mode) {
	if (!network::isNetworkSupported()) {
		ImGui::TextUnformatted(_("Network unavailable"));
		return;
	}
	const bool active = _channel && _channel->active();
#ifdef __EMSCRIPTEN__
	if (_port == 0 && !_address.empty() && _address[0] == '/') {
		if (active) {
			ImGui::TextUnformatted(_(_channel->connectionState()));
		} else if (ImGui::Button(_("Join activity"))) {
			open(runtime, false, _address, 0);
		}
		if (!error().empty()) {
			ImGui::TextUnformatted(error().c_str());
		}
		return;
	}
#endif
	ImGui::BeginDisabled(active);
#ifdef __EMSCRIPTEN__
	ImGui::InputInt(_("Room code"), &_port, 1, 100, ImGuiInputTextFlags_CharsDecimal);
#else
	ImGui::InputText(_("Address"), &_address);
	ImGui::InputInt(_("Port"), &_port);
#endif
	ImGui::BeginDisabled(_address.empty() || _port < 1 || _port > UINT16_MAX);
	const bool host = mode != "join" && ImGui::Button(mode.empty() ? _("Host") : _("Create"));
	if (mode.empty()) {
		ImGui::SameLine();
	}
	const bool connect = mode != "create" && ImGui::Button(mode.empty() ? _("Connect") : _("Join"));
	ImGui::EndDisabled();
	ImGui::EndDisabled();
	if (host || connect) {
		open(runtime, host, _address, (uint16_t)_port);
	}
	if (_channel) {
		ImGui::TextUnformatted(_(_channel->connectionState()));
		if (!error().empty()) {
			ImGui::TextUnformatted(error().c_str());
		}
		if (_channel->active() && ImGui::Button(_("Close"))) {
			_channel->close();
		}
#ifdef __EMSCRIPTEN__
		if (_channel->server() && _channel->localPeer() == network::MessageChannel::HostPeer) {
			const int copied = copiedRoom();
			if (copied >= 0) {
				const char *label = _("Copy room link");
				const ImGuiStyle &style = ImGui::GetStyle();
				const float width = ImGui::CalcTextSize(label).x + style.FramePadding.x * 2;
				if (ImGui::GetItemRectSize().x + style.ItemSpacing.x + width <= ImGui::GetContentRegionAvail().x) {
					ImGui::SameLine();
				}
				if (ImGui::Button(copied == _port ? _("Link copied") : label)) {
					copyHostedRoomLink(_port, label);
				}
			}
		}
#endif
	}
}

} // namespace sceneui
