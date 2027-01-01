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
#ifndef __EMSCRIPTEN__
		_channel->sharePlayers();
#endif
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

static core::String playerName(const network::MessageTransport::Player &player) {
	if (!player.name.empty()) {
		return player.name;
	}
	return core::String::format(C_("Lobby", "Guest #%u"), (unsigned)player.peer + 1u);
}

void SceneNetworkMenu::renderPlayers() {
	if (!_channel || _channel->players().empty()) {
		return;
	}
	const network::MessageTransport::Players &players = _channel->players();
	const int self = _channel->localPeer();
	// Leave room for the rest of the game's controls even in a full room.
	const float width = ImGui::GetContentRegionAvail().x;
	const float space = width - 2 * ImGui::GetStyle().FramePadding.x;
	core::String label;
	int remaining = (int)players.size() - 1;
	for (const auto &player : players) {
		if (player.peer == self) {
			continue;
		}
		const core::String next = label.empty() ? playerName(player) : label + ", " + playerName(player);
		if (!label.empty() && ImGui::CalcTextSize(next.c_str()).x + ImGui::CalcTextSize("  +15  >").x > space) {
			break;
		}
		label = next;
		--remaining;
	}
	if (label.empty()) {
		label = playerName(players.front()) + " (" + C_("Lobby", "You") + ")";
	}
	label += remaining > 0 ? core::String::format("  +%i", remaining) : core::String("  >");
	if (ImGui::Button((label + "###roomPlayers").c_str(), {width, 0})) {
		ImGui::OpenPopup("##roomRoster");
	}
	ImGui::SetNextWindowSizeConstraints({0, 0}, ImGui::GetIO().DisplaySize);
	if (ImGui::BeginPopup("##roomRoster")) {
		ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {8, 3});
		for (const auto &player : players) {
			ImGui::TextUnformatted(playerName(player).c_str());
			if (player.peer == network::MessageChannel::HostPeer) {
				ImGui::SameLine();
				ImGui::TextDisabled("%s", C_("Lobby", "Host"));
			}
			if (player.peer == self) {
				ImGui::SameLine();
				ImGui::TextColored({0.4f, 0.9f, 0.7f, 1.0f}, "%s", C_("Lobby", "You"));
			}
		}
		ImGui::PopStyleVar();
		if (ImGui::Button(_("Close"), {-1, 0})) {
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}
}

void SceneNetworkMenu::renderControls(scenegraph::ISceneRuntime &runtime, const core::String &mode) {
	if (mode == "players") {
		renderPlayers();
		return;
	}
	if (!network::isNetworkSupported()) {
		ImGui::TextUnformatted(_("Network unavailable"));
		return;
	}
	const bool active = _channel && _channel->active();
#ifdef __EMSCRIPTEN__
	if (_port == 0 && !_address.empty() && _address[0] == '/') {
		if (active && !_channel->players().empty()) {
			renderPlayers();
		} else if (active) {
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
	if (active && !_channel->players().empty()) {
		renderPlayers();
#ifdef __EMSCRIPTEN__
		ImGui::Text("%s: %i", _("Room code"), _port);
#else
		ImGui::Text("%s:%i", _address.c_str(), _port);
#endif
	} else {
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
		if (host || connect) {
			open(runtime, host, _address, (uint16_t)_port);
		}
		ImGui::EndDisabled();
	}
	if (_channel) {
		if (_channel->players().empty()) {
			ImGui::TextUnformatted(_(_channel->connectionState()));
		}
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
