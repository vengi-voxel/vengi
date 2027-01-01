/**
 * @file
 */

#include "Leaderboard.h"
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif
#include "app/I18N.h"
#include "core/ConfigVar.h"
#include "core/Var.h"
#include "math/Scalar.h"
#include "ui/IMGUIEx.h"

namespace sceneui {

void Leaderboard::init() {
	const core::VarDef highscoreUrl(cfg::HighscoreUrl, "https://vengi-voxel.de/api/highscore", N_("Highscore URL"),
									N_("The URL to load and publish high scores"));
	_endpoint = core::Var::registerVar(highscoreUrl)->strVal();
}

void Leaderboard::publish(const core::String &key, int score) {
#ifdef __EMSCRIPTEN__
	EM_ASM({
		if (Module["onSceneScore"]) Module["onSceneScore"](UTF8ToString($0), $1);
	}, key.c_str(), score);
#endif
	if (ImGui::GetTime() < _nextPublish) {
		return;
	}
	if (_pending) {
		_client.cancelAll();
	}
	if (_key != key) {
		_key = key;
		_payload = json::Json();
	}
	_nextPublish = ImGui::GetTime() + 1.0;
	request(score);
}

http::Request Leaderboard::buildRequest(int score) const {
	core::String url = _endpoint;
	const char *separator = url.contains("?") ? "&" : "?";
	if (_friends) {
		url += separator;
		url += "scope=friends";
		separator = "&";
	}
	if (score <= 0) {
		url += separator;
		url += "key=";
		url += _key;
		return http::Request(url, http::RequestType::GET);
	}
	url += separator;
	url += "events=1";
	http::Request req(url, http::RequestType::POST);
	json::Json data = json::Json::object();
	data.set("key", _key);
	data.set("value", score);
	req.addHeader("Content-Type", "application/json");
	req.setBody(data.dump());
	return req;
}

void Leaderboard::request(int score) {
	// Games can submit before opening a board. Check the browser session first.
	const bool publish = score > 0 && _signedIn;
	const http::Request req = buildRequest(publish ? score : 0);
	_nextLoad = ImGui::GetTime() + 1.0;
	_pending = _client.execute(req, [this, publish, score](const http::Response &response) {
		_pending = false;
		if (response.statusCode == 401 || response.statusCode == 403) {
			_signedIn = _friends = false;
			_payload = json::Json();
			_message = NC_("Leaderboard", "Sign in and choose a gamertag on vengi-voxel.de.");
			return;
		}
		if (!response.success || response.statusCode != 200) {
			_message = response.statusCode == 429 ? NC_("Leaderboard", "Please wait before retrying.")
												  : NC_("Leaderboard", "Offline. Try again.");
			return;
		}
		json::Json list = json::Json::parseStrict(response.text());
		const json::Json scores = list.get("scores");
		const json::Json &rows = publish && list.isObject() ? scores : list;
		if (!rows.isArray() || rows.size() > 10) {
			_message = NC_("Leaderboard", "Invalid leaderboard response.");
			return;
		}
		core::String player;
		_signedIn = response.headers.get("x-vengi-player", player) && player == "1";
		const json::Json events = list.get("events");
		if (publish && _signedIn && events.isArray() && events.size() <= 2) {
			core::String text;
			for (const json::Json event : events) {
				const core::String line = eventText(event);
				if (!line.empty()) {
					if (!text.empty()) {
						text += "\n";
					}
					text += line;
				}
			}
			if (!text.empty()) {
				_notice = text;
				_noticeUntil = 0.0;
			}
		}
		_payload = core::move(list);
		if (score > 0 && !publish && _signedIn) {
			request(score);
			return;
		}
		_message = publish ? NC_("Leaderboard", "Best score synced.") : nullptr;
	}) != 0;
	_message = _pending ? (publish ? NC_("Leaderboard", "Publishing...") : NC_("Leaderboard", "Loading..."))
						: NC_("Leaderboard", "Offline. Try again.");
}

core::String Leaderboard::eventText(const json::Json &event) {
	const core::String name = event.strVal("name", "");
	const int count = event.intVal("count", 0);
	if (!event.isObject() || event.size() != 3 || count < 1 || event.doubleVal("count", 0.0) != count ||
		name.size() < 3 || name.size() > 16) {
		return {};
	}
	for (char c : name) {
		if (!(c >= 'A' && c <= 'Z') && !(c >= 'a' && c <= 'z') && !(c >= '0' && c <= '9')) {
			return {};
		}
	}
	const core::String type = event.strVal("type", "");
	core::String text;
	if (type == "passed") {
		text = core::String::format(C_("Leaderboard", "You passed %s!"), name.c_str());
	} else if (type == "passed_by") {
		text = core::String::format(C_("Leaderboard", "%s passed you!"), name.c_str());
	} else {
		return {};
	}
	if (count > 1) {
		text += core::String::format(" (+%d)", count - 1);
	}
	return text;
}

bool Leaderboard::renderNotice() {
	if (_notice.empty()) {
		return false;
	}
	const bool first = _noticeUntil == 0.0;
	if (first) {
		_noticeUntil = ImGui::GetTime() + 4.0;
	} else if (ImGui::GetTime() >= _noticeUntil) {
		_notice.clear();
		return false;
	}
	const ImGuiViewport *view = ImGui::GetMainViewport();
	const float pad = ImGui::GetFontSize() * 0.65f;
	const float wrap = math::max(1.0f, view->WorkSize.x - 4.0f * pad);
	const ImVec2 size = ImGui::CalcTextSize(_notice.c_str(), nullptr, false, wrap);
	const float y = math::max(pad, view->WorkSize.y - size.y - 6.0f * pad);
	const ImVec2 pos(view->GetWorkCenter().x - size.x * 0.5f, view->WorkPos.y + y);
	ImDrawList *draw = ImGui::GetForegroundDrawList();
	const ImVec2 start(pos.x - pad, pos.y - pad);
	const ImVec2 end(pos.x + size.x + pad, pos.y + size.y + pad);
	draw->AddRectFilled(start, end, IM_COL32(13, 26, 38, 245), pad);
	draw->AddRect(start, end, IM_COL32(255, 216, 92, 180), pad);
	draw->AddText(ImGui::GetFont(), ImGui::GetFontSize(), pos, IM_COL32(255, 216, 92, 255), _notice.c_str(),
				  nullptr, wrap);
	return first;
}

core::String Leaderboard::formatScore(int score, int timeBase) {
	if (timeBase == 0) {
		return core::String::format("%d", score);
	}
	if (score < 1 || score > timeBase) {
		return "---";
	}
	const int ms = timeBase - score;
	return core::String::format("%d:%02d.%03d%s", ms / 60000, ms / 1000 % 60, ms % 1000, score == 1 ? "+" : "");
}

void Leaderboard::render(const core::String &key, int timeBase) {
	const int frame = ImGui::GetFrameCount();
	if (_lastFrame != frame - 1 || _key != key) {
		if (!_pending && ImGui::GetTime() >= _nextLoad) {
			_key = key;
			_payload = json::Json();
			request(0);
		}
	}
	_lastFrame = frame;
	if (key != _key) {
		ImGui::TextUnformatted(C_("Leaderboard", "Loading..."));
		return;
	}
	ImGui::PushID(key.c_str());
	if (_signedIn) {
		if (ImGui::Button(_friends ? C_("Leaderboard", "Show global") : C_("Leaderboard", "Show friends")) && !_pending) {
			_friends = !_friends;
			_payload = json::Json();
			request(0);
		}
		ImGui::SameLine();
	}
	if (_message) {
		ImGui::TextUnformatted(C_("Leaderboard", _message));
	} else if (!_signedIn) {
		ImGui::TextWrapped("%s", C_("Leaderboard", "Sign in and choose a gamertag on vengi-voxel.de."));
	} else {
		ImGui::TextUnformatted(_friends ? C_("Leaderboard", "Friends") : C_("Leaderboard", "Global"));
	}
	const json::Json scores = _payload.get("scores");
	const json::Json &rows = _payload.isObject() ? scores : _payload;
	if (rows.isArray()) {
		const float line = math::max(ImGui::GetTextLineHeight(), ImGui::GetContentRegionAvail().y / 10.0f);
		const float top = ImGui::GetCursorPosY();
		for (int i = 0; i < 10; ++i) {
			ImGui::SetCursorPosY(top + i * line);
			const json::Json row = rows.get(i);
			const bool empty = !row.isObject();
			const ImVec4 color = empty ? ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled)
									   : (i == 0 ? ImVec4(1, 0.8f, 0.2f, 1) : ImGui::GetStyleColorVec4(ImGuiCol_Text));
			ImGui::TextColored(color, "%02d   %s", i + 1, empty ? "---" : row.strVal("name", "").c_str());
			if (!empty) {
				const core::String value = formatScore(row.intVal("value", 0), timeBase);
				ImGui::SameLine();
				ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x -
									 ImGui::CalcTextSize(value.c_str()).x);
				ImGui::TextColored(color, "%s", value.c_str());
			}
		}
	}
	ImGui::PopID();
}

} // namespace sceneui
