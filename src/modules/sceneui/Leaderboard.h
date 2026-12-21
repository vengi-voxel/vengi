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
	json::Json _rows;
	core::String _key;
	core::String _uuid;
	char _name[17] = {};
	bool _keyboard = false;
	bool _pending = false;
	double _nextLoad = 0.0;
	int _lastFrame = -1;
	const char *_message = nullptr;

	void request(int score);
	void keyboard();

public:
	void render(const core::String &key, int score);
};

} // namespace sceneui
