/**
 * @file
 */
#pragma once

#include "core/String.h"
#include "core/collection/DynamicArray.h"

namespace scenegraph {
struct SceneAIDebugger;
}

namespace sceneui {

class SceneAIView {
	struct Agent {
		core::String id, name, zone, status;
		bool paused;
		int ticks;
		bool positioned;
		float x, y, z, angle;
	};
	struct Node {
		core::String uuid, number;
		int depth;
		core::String name, type, condition;
		core::String status, last, reason;
		bool breakpoint = false;
	};
	struct Value {
		core::String key, text, type;
		float low, high;
	};
	core::DynamicArray<Agent> _agents;
	core::DynamicArray<Node> _nodes;
	core::DynamicArray<Value> _values;
	core::DynamicArray<core::String> _details;
	core::String _revision;
	int _page = 1;
	int _pages = 0;
	core::String _selected;
	core::String _wanted;
	core::String _message;
	core::String _command;
	core::String _editor;
	core::String _node;
	bool _all = false;
	void read(const core::String &snapshot);
	void map();
	void tree();
	void board();

public:
	void render(scenegraph::SceneAIDebugger &debugger);
};

} // namespace sceneui
