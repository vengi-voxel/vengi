/**
 * @file
 */
#pragma once

#include "http/Client.h"
#include "json/JSON.h"

namespace sceneui {

class Leaderboard {
private:
	http::Client _client;
	json::Json _payload;
	core::String _notice;
	double _noticeUntil = 0.0;
	core::String _key;
	core::String _endpoint;
	bool _friends = false;
	bool _signedIn = false;
	bool _pending = false;
	double _nextLoad = 0.0;
	double _nextPublish = 0.0;
	int _lastFrame = -1;
	const char *_message = nullptr;

	static core::String eventText(const json::Json &event);
	static core::String formatScore(int score, int timeBase);
	void request(int score);
	http::Request buildRequest(int score) const;
	friend class LeaderboardTest;

public:
	void init();
	bool renderNotice();
	void publish(const core::String &key, int score);
	void render(const core::String &key, int timeBase = 0);
};

} // namespace sceneui
