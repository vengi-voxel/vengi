/**
 * @file
 */

#include "LUA.h"
#include "core/Assert.h"
#include "core/Log.h"
#include "core/StandardLib.h"
#include "core/StringUtil.h"
#include "LUAFunctions.h"
#include "Trace.h"

namespace lua {

namespace {

int panicCB(lua_State *L) {
	const char *error = lua_isnil(L, -1) ? "" : lua_tostring(L, -1);
	Log::error("Lua panic. Error message: %s", error);
	return 0;
}

void debugHook(lua_State *L, lua_Debug *ar) {
	if (!lua_getinfo(L, "Sn", ar)) {
		return;
	}

	Log::info("LUADBG: %s %s %s %i",
			(ar->namewhat != nullptr) ? ar->namewhat : "",
			(ar->name != nullptr) ? ar->name : "",
			ar->short_src,
			ar->currentline);
}

#ifdef TRACY_ENABLE
void tracyDebugHook(lua_State *L, lua_Debug *ar) {
	tracy::LuaHook(L, ar);
	debugHook(L, ar);
}
#endif
}

#ifdef DEBUG
#define checkStack() StackChecker(this->_state)
#else
#define checkStack()
#endif

LUA::LUA(lua_State *state) :
		_state(state), _destroy(false), _debug(false) {
}

LUA::LUA(bool debug, Libraries libraries) :
		_destroy(true), _debug(debug), _libraries(libraries) {
	openState();
}

LUA::~LUA() {
	closeState();
}

static int clua_print(lua_State *L) {
	int nargs = lua_gettop(L);
	for (int i = 1; i <= nargs; i++) {
		if (lua_isstring(L, i)) {
			const char* str = lua_tostring(L, i);
			Log::info("%s", str);
		}
	}

	return 0;
}

void *LUA::allocate(void *owner, void *pointer, size_t oldSize, size_t newSize) {
	LUA &self = *(LUA *)owner;
	const size_t previous = pointer ? oldSize : 0;
	if (newSize == 0) {
		core_free(pointer);
		self._memoryUsage = previous > self._memoryUsage ? 0 : self._memoryUsage - previous;
		return nullptr;
	}
	const size_t base = previous > self._memoryUsage ? 0 : self._memoryUsage - previous;
	if (newSize > SIZE_MAX - base || (self._memoryLimit && base + newSize > self._memoryLimit)) {
		return nullptr;
	}
	void *result = core_realloc(pointer, newSize);
	if (!result) {
		return nullptr;
	}
	self._memoryUsage = base + newSize;
	if (self._memoryUsage > self._memoryPeak) {
		self._memoryPeak = self._memoryUsage;
	}
	return result;
}

bool LUA::setMemoryLimit(size_t bytes) {
	if (!_destroy || (bytes && bytes < _memoryUsage)) {
		return false;
	}
	_memoryLimit = bytes;
	return true;
}

void LUA::shutdown() {
	closeState();
}

void LUA::openState() {
	_error.clear();

	_state = lua_newstate(allocate, this);
	if (!_state) {
		_error = "Could not allocate a Lua state";
		return;
	}

	lua_atpanic(_state, panicCB);
	if (_libraries == Libraries::None) {
		return;
	}
	luaL_openlibs(_state);

	// Remove deprecated Lua 5.3 compat functions that may be provided by
	// system Lua builds (e.g. compiled with LUA_COMPAT_5_3). This ensures
	// consistent behavior across all platforms.
	luaL_dostring(_state,
		"math.atan2 = nil "
		"math.cosh = nil "
		"math.sinh = nil "
		"math.tanh = nil "
		"math.pow = nil "
		"math.frexp = nil "
		"math.ldexp = nil "
		"math.log10 = nil"
	);

	clua_register(_state);

	static const struct luaL_Reg printlib[] = {
		{"print", clua_print},
		{nullptr, nullptr}
	};
	lua_getglobal(_state, "_G");
	luaL_setfuncs(_state, printlib, 0);
	lua_pop(_state, 1);

	lua_register(_state, "ioloader", clua_ioloader);
	const char* str = "table.insert(package.searchers, 2, ioloader) \n";
	luaL_dostring(_state, str);

	clua_registertrace(_state);

#ifdef TRACY_ENABLE
	if (_debug) {
		lua_sethook(_state, tracyDebugHook, LUA_MASKCALL | LUA_MASKRET | LUA_MASKLINE, 0);
	} else {
		lua_sethook(_state, tracy::LuaHook, LUA_MASKCALL | LUA_MASKRET, 0);
	}
#else
	int mask = 0;
	if (_debug) {
		mask |= LUA_MASKCALL;
		mask |= LUA_MASKRET;
		mask |= LUA_MASKLINE;
	}
	lua_sethook(_state, debugHook, mask, 0);
#endif
}

void LUA::closeState() {
	if (_destroy && _state) {
		lua_close(_state);
		_state = nullptr;
	}
}

bool LUA::resetState() {
	// externally managed
	if (!_destroy) {
		return false;
	}

	closeState();
	openState();
	return _state != nullptr;
}

bool LUA::load(const core::String& luaString, int returnValues) {
	if (!_state) {
		_error = "Lua state is closed";
		return false;
	}
	if (luaL_loadbufferx(_state, luaString.c_str(), luaString.size(), "", nullptr) || lua_pcall(_state, 0, returnValues, 0)) {
		setError(lua_tostring(_state, -1));
		pop(1);
		return false;
	}

	return true;
}

bool LUA::execute(const core::String &function, int returnValues) {
	lua_getglobal(_state, function.c_str());
	if (lua_isnil(_state, -1)) {
		setError("Function " + function + " wasn't found");
		return false;
	}
	const int nargs = 0;
	/* calculate stack position for message handler */
	//const int hpos = lua_gettop(_state) - nargs;
	/* push custom error message handler */
	//lua_pushcfunction(_state, clua_errorhandler);
	/* move it before function and arguments */
	//lua_insert(_state, hpos);
	/* call lua_pcall function with custom handler */
	const int ret = lua_pcall(_state, nargs, returnValues, 0 /* hpos*/);
	/* remove custom error message handler from stack */
	//lua_remove(_state, hpos);
	/* pass return value of lua_pcall */
	if (ret != LUA_OK) {
		setError(lua_tostring(_state, -1));
		return false;
	}

	return true;
}

core::String LUA::string(const core::String& expr, const core::String& defaultValue) {
	checkStack();
	const char* r = defaultValue.c_str();
	/* Assign the Lua expression to a Lua global variable. */
	const core::String buf("evalExpr=" + expr);
	if (!luaL_dostring(_state, buf.c_str())) {
		/* Get the value of the global variable */
		lua_getglobal(_state, "evalExpr");
		if (lua_isstring(_state, -1)) {
			r = lua_tostring(_state, -1);
		} else if (lua_isboolean(_state, -1)) {
			r = lua_toboolean(_state, -1) ? "true" : "false";
		}
		/* remove lua_getglobal value */
		lua_pop(_state, 1);
	}
	return r;
}

int LUA::intValue(const core::String& path, int defaultValue) {
	const core::String& str = string(path);
	if (str.empty()) {
		return defaultValue;
	}
	return core::string::toInt(str);
}

float LUA::floatValue(const core::String& path, float defaultValue) {
	const core::String& str = string(path);
	if (str.empty()) {
		return defaultValue;
	}
	return core::string::toFloat(str);
}

void LUA::pop(int amount) {
	lua_pop(_state, amount);
}

} // namespace lua
