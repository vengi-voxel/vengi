/**
 * @file
 */

#include "command/Command.h"
#include "KeybindingHandler.h"
#include "CustomButtonNames.h"
#include "app/App.h"
#include "core/ArrayLength.h"
#include "core/Assert.h"
#include "core/BindingContext.h"
#include "core/String.h"
#include "core/StringCacheHash.h"
#include "core/Algorithm.h"
#include "core/StringUtil.h"
#include "core/collection/StringSet.h"
#include "core/Log.h"
#include "core/collection/DynamicArray.h"
#include "app/I18N.h"
#include "io/File.h"
#include "io/Filesystem.h"
#include "util/KeybindingParser.h"
#include "util/CustomButtonNames.h"
#include <SDL3/SDL_keyboard.h>

namespace util {

static inline core::String keybindingsFilename(int version) {
	return core::String::format("keybindings-%i.cfg", version);
}

static inline bool checkModifierBitMask(int16_t mask, int16_t pressedModMask, int16_t commandModMask) {
	// extract that stuff we are interested in
	const int16_t command = commandModMask & mask;
	const int16_t pressed = pressedModMask & mask;
	if (pressed == mask) {
		// both of them ... erm.. no
		return false;
	}
	if (command == mask) {
		// command is bound to left or right modifier key
		if (!(pressed & mask)) {
			// but the modifiers aren't pressed
			return false;
		}
	} else if (command != pressed) {
		// only one of the modifiers is bound - so values must be equal in order to match
		return false;
	}
	// looks like the values are matching up
	return true;
}

bool isValidForBinding(int16_t pressedModMask, int16_t commandModMask) {
	if (commandModMask == SDL_KMOD_NONE && pressedModMask != SDL_KMOD_NONE) {
		return false;
	}
	if (commandModMask != SDL_KMOD_NONE) {
		if (!checkModifierBitMask(SDL_KMOD_SHIFT, pressedModMask, commandModMask)) {
			return false;
		}
		if (!checkModifierBitMask(SDL_KMOD_ALT, pressedModMask, commandModMask)) {
			return false;
		}
		if (!checkModifierBitMask(KMOD_CONTROL, pressedModMask, commandModMask)) {
			return false;
		}
	}
	return true;
}

bool modifiersConflict(int16_t modifierA, int16_t modifierB) {
	static const int16_t bits[] = {SDL_KMOD_LSHIFT, SDL_KMOD_RSHIFT, KMOD_LCONTROL, KMOD_RCONTROL, SDL_KMOD_LALT,
								   SDL_KMOD_RALT};
	const int n = lengthof(bits);
	for (int mask = 0; mask < (1 << n); ++mask) {
		int16_t pressed = 0;
		for (int i = 0; i < n; ++i) {
			if ((mask & (1 << i)) != 0) {
				pressed = (int16_t)(pressed | bits[i]);
			}
		}
		if (isValidForBinding(pressed, modifierA) && isValidForBinding(pressed, modifierB)) {
			return true;
		}
	}
	return false;
}

/**
 * @param bindings Map of bindings
 * @param key The key that was pressed
 * @param modMask The modifier mask
 * @return @c true if the key+modifier combination lead to a command execution via
 * key bindings, @c false otherwise
 */
static bool executeCommandsForBinding(const BindMap& bindings, int32_t key, int16_t modMask, double nowSeconds, uint16_t count) {
	auto range = bindings.equal_range(key);
	const int16_t modifier = modMask & (SDL_KMOD_SHIFT | KMOD_CONTROL | SDL_KMOD_ALT);
	bool handled = false;
	for (auto i = range.first; i != range.second; ++i) {
		if (count > 0 && i->second.count != count) {
			continue;
		}
		const core::String& command = i->second.command;
		const int16_t mod = i->second.modifier;
		if (!isValidForBinding(modifier, mod)) {
			continue;
		}
		if (!core::isSuitableBindingContext(i->second.context)) {
			continue;
		}
		Log::trace("Execute the command %s for key %i", command.c_str(), key);
		if (command[0] == COMMAND_PRESSED[0]) {
			const core::String &cmd = core::String::format("%s %i %f", command.c_str(), key, nowSeconds);
			if (command::Command::execute(cmd) == 1) {
				Log::trace("The tracking command was executed");
				handled = true;
				continue;
			}
			Log::trace("Failed to execute the tracking command %s", command.c_str());
			continue;
		}
		if (command::Command::execute(command)) {
			Log::trace("The command was executed");
			handled = true;
		} else {
			Log::trace("Command wasn't executed");
		}
	}
	return handled;
}

bool KeyBindingHandler::executeCommands(int32_t key, int16_t modifier, double nowSeconds, uint16_t count) {
	// first try to find an exact match of key and current held modifiers
	if (executeCommandsForBinding(_bindings, key, modifier, nowSeconds, count)) {
		return true;
	}
	// if no such exact match was found, try to remove those modifiers that should be ignored because they e.g. have their own bound command
	// this might happen if you bound a command to e.g. shift. Having shift pressed while pressing another key combination like ctrl+w would
	// not match if that special bound key shift wouldn't get removed from the mask to check.
	if (_pressedModifierMask != 0u && executeCommandsForBinding(_bindings, key, (int16_t)((uint32_t)modifier ^ _pressedModifierMask), nowSeconds, count)) {
		return true;
	}
	// at last try to find a key that was bound without any modifier.
	if (executeCommandsForBinding(_bindings, key, 0, nowSeconds, count)) {
		return true;
	}
	return false;
}

void KeyBindingHandler::construct() {
	command::Command::registerCommand("bindlist")
		.setHandler([this] (const command::CommandArgs& args) {
			for (BindMap::const_iterator i = _bindings.begin(); i != _bindings.end(); ++i) {
				const CommandModifierPair& pair = i->second;
				const core::String& command = pair.command;
				const core::String& keyBinding = toString(i->first, i->second.modifier, pair.count);
				Log::info("%-25s %s", keyBinding.c_str(), command.c_str());
			}
		}).setHelp(_("Show all known key bindings"));

	command::Command::registerCommand("bind")
		.addArg({"key", command::ArgType::String, false, "", "Key+modifier combination"})
		.addArg({"command", command::ArgType::String, false, "", "Command to execute"})
		.addArg({"context", command::ArgType::String, false, "", "Context for the binding"})
		.setHandler([this] (const command::CommandArgs& args) {
			const core::String &key = args.str("key");
			const core::String &command = args.str("command");
			const core::String &context = args.str("context");

			KeybindingParser p(key, command, context);
			const BindMap& bindings = p.getBindings();
			for (BindMap::const_iterator i = bindings.begin(); i != bindings.end(); ++i) {
				const uint32_t keyCode = i->first;
				const CommandModifierPair& pair = i->second;
				auto range = _bindings.equal_range(keyCode);
				bool found = false;
				for (auto it = range.first; it != range.second; ++it) {
					// same key+modifier+context: replace command (do not touch other contexts)
					if (it->second.modifier == pair.modifier && it->second.count == pair.count &&
						it->second.context == pair.context) {
						it->second.command = pair.command;
						found = true;
						Log::info("Updated binding for key %s", key.c_str());
						break;
					}
				}
				if (!found) {
					_bindings.insert(keyCode, pair);
					Log::info("Added binding for key %s", key.c_str());
				}
			}
			invalidateKeyBindingStrings();
		}).setHelp(_("Bind a command to a key"));

	command::Command::registerCommand("unbind")
		.addArg({"key", command::ArgType::String, false, "", "Key+modifier combination"})
		.addArg({"context", command::ArgType::String, false, "", "Context for the binding"})
		.setHandler([this](const command::CommandArgs &args) {
			const core::String &key = args.str("key");
			const core::String &context = args.str("context");

			KeybindingParser p(key, "unbind", context);
			const BindMap &bindings = p.getBindings();
			if (bindings.empty()) {
				Log::info("Failed to delete binding for key '%s' in context '%s'", key.c_str(), context.c_str());
			}
			for (BindMap::const_iterator i = bindings.begin(); i != bindings.end(); ++i) {
				const uint32_t keyCode = i->first;
				const CommandModifierPair &pair = i->second;
				auto range = _bindings.equal_range(keyCode);
				bool found = false;
				for (auto it = range.first; it != range.second; ++it) {
					if (it->second.modifier == pair.modifier && it->second.count == pair.count &&
						it->second.context == pair.context) {
						_bindings.erase(it);
						invalidateKeyBindingStrings();
						found = true;
						Log::info("Removed binding for key '%s' in context '%s'", key.c_str(), context.c_str());
						break;
					}
				}
				if (!found) {
					Log::info("Failed to delete binding for key '%s' in context '%s'", key.c_str(), context.c_str());
				}
			}
		}).setHelp(_("Unbind a key"));
}

static void appendBinding(core::String &out, int32_t key, const CommandModifierPair &pair) {
	out += KeyBindingHandler::toString(key, pair.modifier, pair.count);
	out += " \"";
	out += pair.command;
	out += "\" ";
	out += core::bindingContextString(pair.context);
	out += "\n";
}

bool KeyBindingHandler::isScopedBinding(core::BindingContext context) const {
	return _scopedContext != core::BindingContext::All &&
		   (context & ~core::BindingContext::ContextExclusive) == _scopedContext;
}

core::String KeyBindingHandler::scopedBindingsFor(const BindMap &bindings, const core::String &command) const {
	core::String result;
	for (const auto &binding : bindings) {
		if (isScopedBinding(binding.second.context) && binding.second.command == command) {
			appendBinding(result, binding.first, binding.second);
		}
	}
	return result;
}

static core::String loadScopedBindings(const core::String &filename) {
	io::File file(io::filesystem()->homeWritePath(filename), io::FileMode::SysRead);
	return file.load();
}

void KeyBindingHandler::saveScopedBindings() const {
	if (_scopedFilename.empty()) {
		return;
	}
	core::String overrides;
	for (const core::String &command : _scopedCommands) {
		const core::String bindings = scopedBindingsFor(_bindings, command);
		if (bindings != scopedBindingsFor(_scopedDefaults, command)) {
			// A marker without a binding records an explicit unbind.
			overrides += "# override " + command + "\n" + bindings;
		}
	}
	if (!overrides.empty() || !loadScopedBindings(_scopedFilename).empty()) {
		io::filesystem()->homeWrite(_scopedFilename, overrides);
	}
}

void KeyBindingHandler::setScopedBindings(core::BindingContext context, const core::String &filename,
										  const BindMap &defaults, const core::DynamicArray<core::String> &commands) {
	saveScopedBindings();
	for (auto i = _bindings.begin(); i != _bindings.end();) {
		const auto binding = i;
		++i;
		const core::BindingContext current = binding->second.context;
		if (isScopedBinding(current) ||
			(context != core::BindingContext::All && (current & ~core::BindingContext::ContextExclusive) == context)) {
			_bindings.erase(binding);
		}
	}
	_scopedContext = context;
	_scopedFilename = filename;
	_scopedCommands = commands;
	_scopedDefaults = defaults;
	// A key down in the old scene must not be reused to complete a chord in the new scene.
	_keys.clear();
	_pressedModifierMask = 0u;
	invalidateKeyBindingStrings();
	if (_scopedFilename.empty()) {
		return;
	}

	const core::String data = loadScopedBindings(_scopedFilename);
	const KeybindingParser parser(data);
	core::DynamicArray<core::String> lines;
	core::string::splitString(data, lines, "\r\n");
	core::StringSet overridden;
	for (const core::String &line : lines) {
		if (core::string::startsWith(line, "# override ")) {
			overridden.insert(line.substr(11));
		}
	}
	for (const auto &binding : parser.getBindings()) {
		const CommandModifierPair &pair = binding.second;
		if (isScopedBinding(pair.context) && overridden.has(pair.command) &&
			core::find(_scopedCommands.begin(), _scopedCommands.end(), pair.command) != _scopedCommands.end()) {
			registerBinding(pair.command, binding.first, pair.modifier, pair.context, pair.count);
		}
	}
	for (const auto &binding : defaults) {
		const CommandModifierPair &pair = binding.second;
		if (isScopedBinding(pair.context) && !overridden.has(pair.command)) {
			registerBinding(pair.command, binding.first, pair.modifier, pair.context, pair.count);
		}
	}
}

void KeyBindingHandler::saveKeybindings(int version) {
	core::String keybindings;
	keybindings += R"(
# modifier+key command context
# get a list of bindable commands from the console by using the cmdlist command
#
# modifiers are
# * alt, right_alt, left_alt
# * shift, right_shift, left_shift
# * ctrl, right_ctrl, left_ctrl
#
# modifiers can also be used as keys on their own (e.g. "shift" for a hold command).
# generic names (shift/alt/ctrl/gui) bind both left and right keys.
#
# valid contexts are
# * all
# * model (only available in model mode)
# * scene (only available in scene mode)
# * game (only available in game mode)
# * editing (model, scene and game)
# * scenegizmo / editgizmo (while the gizmo is hovered)
# * particle (while the Particle Editor is hovered)
# * play (while a viewport has keyboard focus during scene Play)
# * prefix with ! for exclusive match (e.g. !scene is only pure scene, not scene+game)
#
# mouse related buttons
# * left_mouse
# * middle_mouse
# * right_mouse
# * double_left_mouse
# * double_middle_mouse
# * double_right_mouse
# * x1_mouse
# * x2_mouse
# * wheelup
# * wheeldown
# * one_finger_drag
# * two_finger_drag
#
)";
	for (const auto &binding : _bindings) {
		if (!isScopedBinding(binding.second.context)) {
			appendBinding(keybindings, binding.first, binding.second);
		}
	}
	Log::trace("%s", keybindings.c_str());
	if (keybindings.empty()) {
		removeApplicationKeyBindings(version);
	} else {
		io::filesystem()->homeWrite(keybindingsFilename(version), keybindings);
	}
}

void KeyBindingHandler::shutdown(int version) {
	saveScopedBindings();
	saveKeybindings(version);
}

void KeyBindingHandler::removeApplicationKeyBindings(int version) {
	const core::String &f = keybindingsFilename(version);
	const core::String &path = io::filesystem()->homeWritePath(f);
	io::Filesystem::sysRemoveFile(path);
}

void KeyBindingHandler::reset(int version) {
	removeApplicationKeyBindings(version);
	clear();
}

void KeyBindingHandler::openKeybindings(int version) {
	const core::String &abspath = io::filesystem()->homeWritePath(keybindingsFilename(version));
	if (abspath.empty()) {
		return;
	}
	saveKeybindings(version);
	const core::String fileurl = "file://" + abspath;
	Log::debug("Open keybindings file: %s", fileurl.c_str());
	app::App::openURL(fileurl);
}

void KeyBindingHandler::invalidateKeyBindingStrings() {
	_keyBindingStrings.clear();
}

void KeyBindingHandler::clear() {
	if (_scopedFilename.empty()) {
		_bindings.clear();
	} else {
		for (auto i = _bindings.begin(); i != _bindings.end();) {
			const auto binding = i;
			++i;
			if (!isScopedBinding(binding->second.context)) {
				_bindings.erase(binding);
			}
		}
	}
	invalidateKeyBindingStrings();
}

bool KeyBindingHandler::init() {
	return true;
}

bool KeyBindingHandler::load(int version) {
	io::FilePtr file = io::filesystem()->open(keybindingsFilename(version));
	core::String bindings = file->load();
	if (bindings.empty()) {
		file->close();
		// read the file that comes with the application - and skip the user settings
		Log::debug("Use the default key bindings - %s wasn't found or was empty", file->name().c_str());
		file = io::filesystem()->open("keybindings.cfg", io::FileMode::ReadNoHome);
		bindings = file->load();
	}
	if (bindings.empty()) {
		Log::debug("Failed to load key bindings from '%s' - file is empty", file->name().c_str());
		return false;
	}
	Log::debug("Load key bindings from '%s'", file->name().c_str());
	return loadBindings(bindings);
}

bool KeyBindingHandler::registerBinding(const core::String &keys, const core::String &command, core::BindingContext context) {
	KeybindingParser p(keys, command, "");
	const BindMap &bindings = p.getBindings();
	if (bindings.empty()) {
		return false;
	}
	bool ok = true;
	for (const auto &entry : bindings) {
		// generic modifier names like "shift" expand to left+right keycodes
		ok &= registerBinding(command, entry.first, entry.second.modifier, context, entry.second.count);
	}
	return ok;
}

bool KeyBindingHandler::registerBinding(const core::String &keys, const core::String &command, const core::String &context) {
	KeybindingParser p(keys, command, context);
	const BindMap &bindings = p.getBindings();
	if (bindings.empty()) {
		return false;
	}
	bool ok = true;
	for (const auto &entry : bindings) {
		// generic modifier names like "shift" expand to left+right keycodes
		ok &= registerBinding(command, entry.first, entry.second.modifier, entry.second.context, entry.second.count);
	}
	return ok;
}

bool KeyBindingHandler::registerBinding(const core::String &command, int32_t key, int16_t modifier,
										core::BindingContext context, uint16_t count) {
	auto range = _bindings.equal_range(key);
	for (auto i = range.first; i != range.second; ++i) {
		if (i->second.command == command && i->second.modifier == modifier && i->second.count == count &&
			i->second.context == context) {
			// don't add the same binding more than once
			return true;
		}
		if (i->second.context != context || i->second.count != count) {
			continue;
		}
		if (!modifiersConflict(i->second.modifier, modifier)) {
			continue;
		}
		const core::String &desc = toString(key, modifier, count);
		Log::error("There is already a binding for %s in context %s: %s conflicts with %s", desc.c_str(),
				   core::bindingContextString(context).c_str(), i->second.command.c_str(), command.c_str());
		return false;
	}
	_bindings.insert(key, CommandModifierPair{command, modifier, count, context});
	invalidateKeyBindingStrings();
	return true;
}

int KeyBindingHandler::validateBindings() const {
	struct BindingEntry {
		int32_t key;
		CommandModifierPair pair;
	};
	core::DynamicArray<BindingEntry> entries;
	entries.reserve(_bindings.size());
	for (const auto &binding : _bindings) {
		entries.push_back(BindingEntry{binding.first, binding.second});
	}

	int conflicts = 0;
	for (size_t i = 0; i < entries.size(); ++i) {
		for (size_t j = i + 1; j < entries.size(); ++j) {
			const BindingEntry &a = entries[i];
			const BindingEntry &b = entries[j];
			if (a.key != b.key || a.pair.count != b.pair.count || a.pair.context != b.pair.context) {
				continue;
			}
			if (a.pair.command == b.pair.command && a.pair.modifier == b.pair.modifier) {
				continue;
			}
			if (!modifiersConflict(a.pair.modifier, b.pair.modifier)) {
				continue;
			}
			const core::String &desc = toString(a.key, a.pair.modifier, a.pair.count);
			Log::error("Duplicate key binding for %s in context %s: '%s' vs '%s'", desc.c_str(),
					   core::bindingContextString(a.pair.context).c_str(), a.pair.command.c_str(),
					   b.pair.command.c_str());
			++conflicts;
		}
	}
	if (conflicts > 0) {
		Log::warn("Found %i duplicate key binding pair(s) within the same context", conflicts);
	} else {
		Log::debug("Key binding validation passed (%u bindings)", (unsigned int)entries.size());
	}
	return conflicts;
}

bool KeyBindingHandler::loadBindings(const core::String &bindings) {
	const KeybindingParser p(bindings);
	for (const auto& entry : p.getBindings()) {
		if (!isScopedBinding(entry.second.context)) {
			registerBinding(entry.second.command, entry.first, entry.second.modifier, entry.second.context,
							entry.second.count);
		}
	}
	return !_bindings.empty();
}

BindMap KeyBindingHandler::bindingsForDisplay() const {
	BindMap result = _bindings;
	for (const core::String &command : _scopedCommands) {
		if (scopedBindingsFor(_bindings, command).empty()) {
			result.insert(0, {command, 0, 1, _scopedContext});
		}
	}
	return result;
}

void KeyBindingHandler::setBindings(const BindMap &bindings) {
	_bindings = bindings;
	invalidateKeyBindingStrings();
}

core::String KeyBindingHandler::toString(int32_t key, int16_t modifier, uint16_t count) {
	const core::String& name = getKeyName(key, count);
	if (modifier <= 0) {
		return name;
	}
	const char *modifierName = getModifierName(modifier);
	core_assert(modifierName != nullptr);
	core::String str(modifierName);
	str.append("+");
	str.append(name);
	return str;
}

const core::String &KeyBindingHandler::getKeyBindingsString(const char *cmd) const {
	if (cmd == nullptr || cmd[0] == '\0') {
		return core::String::Empty;
	}
	const core::StringCacheHash cacheKey(cmd);
	auto i = _keyBindingStrings.find(cacheKey);
	if (i != _keyBindingStrings.end()) {
		return i->value;
	}

	int16_t modifier;
	int32_t key;
	uint16_t count;
	core::String label;
	if (resolveKeyBindings(cmd, &modifier, &key, &count)) {
		label = toString(key, modifier, count);
	}
	_keyBindingStrings.put(cacheKey, label);
	i = _keyBindingStrings.find(cacheKey);
	core_assert(i != _keyBindingStrings.end());
	return i->value;
}

bool KeyBindingHandler::resolveKeyBindings(const char *cmd, int16_t* modifier, int32_t* key, uint16_t *count) const {
	const char *match = SDL_strchr(cmd, ' ');
	for (const auto& b : _bindings) {
		const CommandModifierPair& pair = b.second;
		if (!SDL_strcmp(pair.command.c_str(), cmd)) {
			if (modifier != nullptr) {
				*modifier = pair.modifier;
			}
			if (count != nullptr) {
				*count = pair.count;
			}
			if (key != nullptr) {
				*key = b.first;
			}
			return true;
		}
	}
	const size_t size = match != nullptr ? (size_t)(intptr_t)(match - cmd) : SDL_strlen(cmd);
	for (const auto& b : _bindings) {
		const CommandModifierPair& pair = b.second;
		if (!SDL_strncmp(pair.command.c_str(), cmd, size)) {
			if (modifier != nullptr) {
				*modifier = pair.modifier;
			}
			if (count != nullptr) {
				*count = pair.count;
			}
			if (key != nullptr) {
				*key = b.first;
			}
			return true;
		}
	}
	return false;
}

core::String KeyBindingHandler::getKeyName(int32_t key, uint16_t count) {
	for (int i = 0; i < lengthof(button::CUSTOMBUTTONMAPPING); ++i) {
		if (button::CUSTOMBUTTONMAPPING[i].key == key && button::CUSTOMBUTTONMAPPING[i].count == count) {
			return button::CUSTOMBUTTONMAPPING[i].name;
		}
	}
	const char*keyBinding = SDL_GetKeyName((SDL_Keycode)key);
	const core::String lower(keyBinding);
	core::String l = lower.toLower();
	core::string::replaceAllChars(l, ' ', '_');
	return l;
}

const char* KeyBindingHandler::getModifierName(int16_t modifier) {
	if (modifier == 0) {
		return nullptr;
	}
	for (int i = 0; i < lengthof(button::MODIFIERMAPPING); ++i) {
		if (button::MODIFIERMAPPING[i].modifier == modifier) {
			return button::MODIFIERMAPPING[i].name;
		}
	}
	return "<unknown>";
}

bool KeyBindingHandler::execute(int32_t key, int16_t modifier, bool pressed, double nowSeconds, uint16_t count) {
	int16_t code = 0;
	switch (key) {
	case SDLK_LCTRL:
		code = SDL_KMOD_LCTRL;
		break;
	case SDLK_RCTRL:
		code = SDL_KMOD_RCTRL;
		break;
	case SDLK_LSHIFT:
		code = SDL_KMOD_LSHIFT;
		break;
	case SDLK_RSHIFT:
		code = SDL_KMOD_RSHIFT;
		break;
	case SDLK_LALT:
		code = SDL_KMOD_LALT;
		break;
	case SDLK_RALT:
		code = SDL_KMOD_RALT;
		break;
	}

	if (pressed) {
		_keys.insert(key);

		if (code != 0) {
			// this is the case where a binding that needs a modifier should get executed, but
			// a key was pressed in the order: "key and then modifier".
			core::Set<int32_t> recheck;
			for (auto& b : _bindings) {
				const CommandModifierPair& pair = b.second;
				if (pair.count != count) {
					continue;
				}
				const int32_t commandKey = b.first;
				if (pair.command[0] != COMMAND_PRESSED[0]) {
					// no action button command
					continue;
				}
				if (pair.modifier == 0) {
					continue;
				}
				if (!isPressed(commandKey)) {
					continue;
				}
				if (!isValidForBinding(modifier, pair.modifier)) {
					continue;
				}
				if (!core::isSuitableBindingContext(pair.context)) {
					Log::debug("No suitable context for key %i with command %s", commandKey, pair.command.c_str());
					continue;
				}
				Log::debug("Execute the command %s for key %i", pair.command.c_str(), commandKey);
				const core::String &cmd = core::String::format("%s %i %f", pair.command.c_str(), commandKey, nowSeconds);
				command::Command::execute(cmd);
				recheck.insert(commandKey);
			}
			// for those keys that were activated because only a modifier was pressed (bound to e.g. left_shift),
			// we have to disable the old action button that was just bound to the key without the modifier.
			for (auto checkKey : recheck) {
				auto range = _bindings.equal_range(checkKey->key);
				for (auto i = range.first; i != range.second; ++i) {
					const CommandModifierPair& pair = i->second;
					if (pair.modifier != 0) {
						continue;
					}
					const core::String &cmd = core::String::format(COMMAND_RELEASED "%s %i %f", &(pair.command.c_str()[1]), checkKey->key, nowSeconds);
					command::Command::execute(cmd);
				}
			}
		}
		const bool retVal = executeCommands(key, modifier, nowSeconds, count);
		if (retVal) {
			_pressedModifierMask |= (uint32_t)code;
		}
		return retVal;
	}
	bool handled = false;
	if (code != 0) {
		for (auto& b : _bindings) {
			const CommandModifierPair& pair = b.second;
			const int32_t commandKey = b.first;
			if (pair.command[0] != COMMAND_PRESSED[0]) {
				// no action button command
				continue;
			}
			if (!isValidForBinding(code, pair.modifier)) {
				continue;
			}
			if (!isPressed(commandKey)) {
				continue;
			}
			const core::String &cmd = core::String::format(COMMAND_RELEASED "%s %i %f", &(pair.command.c_str()[1]), commandKey, nowSeconds);
			command::Command::execute(cmd);
			executeCommands(commandKey, modifier, nowSeconds, 0u);
		}
		_pressedModifierMask &= ~(uint32_t)code;
	}
	auto range = _bindings.equal_range(key);
	for (auto i = range.first; i != range.second; ++i) {
		const CommandModifierPair& pair = i->second;
		const core::String& command = pair.command;
		if (command[0] == COMMAND_PRESSED[0]) {
			const core::String &cmd = core::String::format(COMMAND_RELEASED "%s %i %f", &(command.c_str()[1]), key, nowSeconds);
			handled = command::Command::execute(cmd) > 0;
		}
	}
	_keys.remove(key);
	return handled;
}

}
