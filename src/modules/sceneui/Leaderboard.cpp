/**
 * @file
 */

#include "Leaderboard.h"
#include "app/I18N.h"
#include "core/ConfigVar.h"
#include "core/MD5.h"
#include "core/StringUtil.h"
#include "core/UUID.h"
#include "core/Var.h"
#include "io/Filesystem.h"
#include "math/Scalar.h"
#include "ui/IMGUIEx.h"

namespace sceneui {

void Leaderboard::init(const core::String &source) {
	const core::VarDef highscoreUrl(cfg::HighscoreUrl, "https://vengi-voxel.de/api/highscore", N_("Highscore URL"),
									N_("The URL to load and publish high scores"));
	_endpoint = core::Var::registerVar(highscoreUrl)->strVal();
	_profile = "leaderboard-player-" + core::md5sum((const uint8_t *)source.c_str(), (uint32_t)source.size());
	// A URL override must not send a saved player identity to a different server.
	if (_endpoint != highscoreUrl.value) {
		_profile += "-" + core::md5sum((const uint8_t *)_endpoint.c_str(), (uint32_t)_endpoint.size());
	}
	const core::String saved = io::filesystem()->load(_profile);
	if (!saved.empty()) {
		const json::Json profile = json::Json::parseStrict(saved);
		_uuid = core::UUID(profile.strVal("uuid", "")).str();
		const core::String name = profile.strVal("name", "");
		core::string::strncpyz(name.c_str(), name.size(), _name, sizeof(_name));
	}
	if (_uuid.empty()) {
		_uuid = core::UUID::generate().str();
	}
}

void Leaderboard::publish(const core::String &key, int score) {
	if (!core::string::isAlphaNum(_name[0]) || ImGui::GetTime() < _nextPublish) {
		return;
	}
	if (_pending) {
		_client.cancelAll();
	}
	if (_key != key) {
		_key = key;
		_rows = json::Json();
	}
	request(score);
}

void Leaderboard::request(int score) {
	const bool publish = score > 0;
	http::Request req(publish ? _endpoint : _endpoint + (_endpoint.contains("?") ? "&key=" : "?key=") + _key,
					  publish ? http::RequestType::POST : http::RequestType::GET);
	if (publish) {
		json::Json data = json::Json::object();
		data.set("uuid", _uuid);
		data.set("name", _name);
		_nextPublish = ImGui::GetTime() + 1.0;
		data.set("key", _key);
		data.set("value", score);
		req.addHeader("Content-Type", "application/json");
		req.setBody(data.dump());
	}
	_nextLoad = ImGui::GetTime() + 1.0;
	_pending = _client.execute(req, [this, publish](const http::Response &response) {
		_pending = false;
		if (!response.success || response.statusCode != 200) {
			_message = response.statusCode == 429 ? NC_("Leaderboard", "Please wait before retrying.")
												  : NC_("Leaderboard", "Offline. Try again.");
			return;
		}
		json::Json list = json::Json::parseStrict(response.text());
		if (!list.isArray() || list.size() > 10) {
			_message = NC_("Leaderboard", "Invalid leaderboard response.");
			return;
		}
		_rows = core::move(list);
		_message = publish ? NC_("Leaderboard", "Best score synced.") : nullptr;
	}) != 0;
	_message = _pending ? (publish ? NC_("Leaderboard", "Publishing...") : NC_("Leaderboard", "Loading..."))
						: NC_("Leaderboard", "Offline. Try again.");
}

void Leaderboard::keyboard() {
	const float width = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x * 8) / 9;
	const float height =
		math::clamp(ImGui::GetContentRegionAvail().y / 5.0f - ImGui::GetStyle().ItemSpacing.y, 22.0f, 60.0f);
	for (const char *row : {"ABCDEFGHI", "JKLMNOPQR", "STUVWXYZ0", "123456789"}) {
		for (int i = 0; i < 9; ++i) {
			if (i > 0) {
				ImGui::SameLine();
			}
			const char key[] = {row[i], 0};
			if (ImGui::Button(key, {width, height})) {
				const size_t n = core::string::len(_name);
				if (n < sizeof(_name) - 1) {
					_name[n] = row[i];
					_name[n + 1] = 0;
				}
			}
		}
	}
	if (ImGui::Button(C_("Leaderboard name keyboard", "BACKSPACE"), {width * 5, height}) && _name[0]) {
		_name[core::string::len(_name) - 1] = 0;
	}
	ImGui::SameLine();
	if (ImGui::Button(C_("Leaderboard name keyboard", "DONE"), {-1, height})) {
		_keyboard = false;
	}
}

void Leaderboard::render(const core::String &key, int score) {
	const int frame = ImGui::GetFrameCount();
	if (_lastFrame != frame - 1 || _key != key) {
		_keyboard = false;
		if (!_pending && ImGui::GetTime() >= _nextLoad) {
			_key = key;
			_rows = json::Json();
			request(0);
		}
	}
	_lastFrame = frame;
	if (key != _key) {
		ImGui::TextUnformatted(C_("Leaderboard", "Loading..."));
		return;
	}
	const core::String previousName(_name);
	ImGui::PushID(key.c_str());
	ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.56f);
	const auto filter = [](ImGuiInputTextCallbackData *data) {
		const int c = data->EventChar;
		return (c < 128 && (core::string::isAlphaNum(c) || c == ' ' || c == '.' || c == '_' || c == '-')) ? 0 : 1;
	};
	if (ImGui::InputTextWithHint("##name", C_("Leaderboard", "Public name"), _name, sizeof(_name),
								 ImGuiInputTextFlags_CallbackCharFilter, filter)) {
		_message = nullptr;
	}
	if (ImGui::IsItemClicked() && ImGui::GetIO().MouseSource == ImGuiMouseSource_TouchScreen) {
		_keyboard = true;
	}
	ImGui::SameLine();
	ImGui::BeginDisabled(_pending || ImGui::GetTime() < _nextPublish || score == 0 ||
						 !core::string::isAlphaNum(_name[0]));
	if (ImGui::Button(C_("Leaderboard", "PUBLISH"), {-1, 0})) {
		_keyboard = false;
		publish(key, score);
	}
	ImGui::EndDisabled();
	ImGui::TextUnformatted(_message ? C_("Leaderboard", _message)
									: (core::string::isAlphaNum(_name[0])
										   ? C_("Leaderboard", "Auto-share on. Clear to stop.")
										   : C_("Leaderboard", "Name enables auto-share.")));
	if (_keyboard) {
		keyboard();
	} else if (_rows.isArray()) {
		const float line = math::max(ImGui::GetTextLineHeight(), ImGui::GetContentRegionAvail().y / 10.0f);
		const float top = ImGui::GetCursorPosY();
		for (int i = 0; i < 10; ++i) {
			ImGui::SetCursorPosY(top + i * line);
			const json::Json row = _rows.get(i);
			const bool empty = !row.isObject();
			const ImVec4 color = empty ? ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled)
									   : (i == 0 ? ImVec4(1, 0.8f, 0.2f, 1) : ImGui::GetStyleColorVec4(ImGuiCol_Text));
			ImGui::TextColored(color, "%02d   %s", i + 1, empty ? "---" : row.strVal("name", "").c_str());
			if (!empty) {
				const core::String value = core::String::format("%d", row.intVal("value", 0));
				ImGui::SameLine();
				ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x -
									 ImGui::CalcTextSize(value.c_str()).x);
				ImGui::TextColored(color, "%s", value.c_str());
			}
		}
	}
	if (previousName != _name) {
		json::Json profile = json::Json::object();
		profile.set("uuid", _uuid);
		profile.set("name", _name);
		_message = io::filesystem()->homeWrite(_profile, profile.dump())
					   ? nullptr
					   : NC_("Leaderboard", "Cannot save player profile.");
	}
	ImGui::PopID();
}

} // namespace sceneui
