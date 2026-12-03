/**
 * @file
 */

#include "app/tests/AbstractTest.h"
#include "core/BindingContext.h"
#include "util/CustomButtonNames.h"
#include "util/KeybindingHandler.h"
#include "command/Command.h"
#include "command/CommandHandler.h"
#include "core/Log.h"
#include "core/UUID.h"
#include "io/Filesystem.h"
#include <SDL3/SDL_keycode.h>

namespace util {

namespace keybindingtest {
static const core::String CFG = R"(
w +foo foo
left_alt+w "somecommand +" foo
RIGHT_CTRL+a +bar foo
RIGHT_CTRL+a +foo foo
CTRL+w +bar foo
SHIFT+w +xyz foo
SHIFT+ctrl+ALT+w allmodscommand foo
ctrl+SHIFT+w ctrlshiftmodcommand foo
left_alt altmodcommand foo
double_left_mouse doubleleftclick foo
)";
}

class KeybindingHandlerTest : public app::AbstractTest {
protected:
	KeyBindingHandler _handler;
	bool _allmodscommand = false;
	bool _ctrlshiftmodcommand = false;
	bool _somecommand = false;
	bool _altmodcommand = false;
	bool _foo = false;
	bool _xyz = false;
	bool _doubleLeftClick = false;

	void reset() {
		_xyz = _ctrlshiftmodcommand = _somecommand = _altmodcommand = _allmodscommand = _foo = _doubleLeftClick = false;
	}

	bool onInitApp() override {
		core::registerBindingContext("all", core::BindingContext::All);
		core::registerBindingContext("foo", core::BindingContext::Context1);
		core::registerBindingContext("bar", core::BindingContext::Context2);
		KeybindingParser _parser(keybindingtest::CFG);
		if (!app::AbstractTest::onInitApp()) {
			return false;
		}
		if (_parser.invalidBindings() > 0) {
			Log::error("Not all bindings could get parsed. Invalid bindings: %i", _parser.invalidBindings());
			return false;
		}
		_handler.construct();
		if (!_handler.init()) {
			Log::error("Failed to initialize the key binding handler");
			return false;
		}
		_handler.setBindings(_parser.getBindings());
		reset();
		core::setBindingContext(core::BindingContext::Context1);
		command::Command::shutdown();
		command::Command::registerCommand("+bar").setHandler([] (const command::CommandArgs& args) {});
		command::Command::registerCommand("-bar").setHandler([] (const command::CommandArgs& args) {});
		command::Command::registerCommand("+foo").setHandler([this] (const command::CommandArgs& args) {this->_foo = true;});
		command::Command::registerCommand("-foo").setHandler([this] (const command::CommandArgs& args) {this->_foo = false;});
		command::Command::registerCommand("+xyz").setHandler([this] (const command::CommandArgs& args) {this->_xyz = true;});
		command::Command::registerCommand("-xyz").setHandler([this] (const command::CommandArgs& args) {this->_xyz = false;});
		command::Command::registerCommand("somecommand").setHandler([this] (const command::CommandArgs& args) {this->_somecommand = true;});
		command::Command::registerCommand("altmodcommand").setHandler([this] (const command::CommandArgs& args) {this->_altmodcommand = true;});
		command::Command::registerCommand("allmodscommand").setHandler([this] (const command::CommandArgs& args) {this->_allmodscommand = true;});
		command::Command::registerCommand("ctrlshiftmodcommand").setHandler([this] (const command::CommandArgs& args) {this->_ctrlshiftmodcommand = true;});
		command::Command::registerCommand("doubleleftclick").setHandler([this] (const command::CommandArgs& args) {this->_doubleLeftClick = true;});
		return true;
	}

	void onCleanupApp() override {
		app::AbstractTest::onCleanupApp();
		_handler.shutdown(0);
		core::resetBindingContexts();
	}

	void execute(int32_t key, int16_t modifier = 0, bool pressed = true, uint16_t count = 1u) {
		reset();
		EXPECT_TRUE(_handler.execute(key, modifier, pressed, 0.0, count))
				<< "Command for key '" << KeyBindingHandler::toString(key, modifier, count) << "' should be executed";
	}

	void notExecute(int32_t key, int16_t modifier = 0, bool pressed = true, uint16_t count = 1u) {
		reset();
		EXPECT_FALSE(_handler.execute(key, modifier, pressed, 0.0, count))
				<< "Command for key '" << KeyBindingHandler::toString(key, modifier, count) << "' should not be executed";
	}

	/**
	 * for +commandname bindings
	 */
	void executeActionButtonCommand(int32_t key, int16_t modifier = SDL_KMOD_NONE, bool pressed = true) {
		reset();
		execute(key, modifier, pressed);
	}
};

TEST_F(KeybindingHandlerTest, testScopedBindingsRoundtrip) {
	const auto context = core::BindingContext::Context6;
	ASSERT_TRUE(core::registerBindingContext("play", context));
	const core::String file = "test-bindings-" + core::UUID::generate().str() + ".cfg";
	const core::String otherFile = "test-bindings-" + core::UUID::generate().str() + ".cfg";
	const KeybindingParser first("space +play_switch play\nx +play_spare play\ny +play_default play");
	const KeybindingParser second("space +play_cut play");
	const core::DynamicArray<core::String> commands{"+play_switch", "+play_spare", "+play_default"};
	_handler.construct();
	_handler.setScopedBindings(context, file, first.getBindings(), commands);
	EXPECT_EQ("space", _handler.getKeyBindingsString("+play_switch"));
	ASSERT_EQ(3, command::executeCommands("unbind space play; bind e +play_switch play; unbind x play"));
	_handler.clear();
	EXPECT_EQ("e", _handler.getKeyBindingsString("+play_switch"));
	EXPECT_TRUE(_handler.getKeyBindingsString("+play_spare").empty());
	EXPECT_EQ(_handler.bindings().size() + 1, _handler.bindingsForDisplay().size());

	_handler.execute(SDLK_E, 0, true, 0.0);
	ASSERT_TRUE(_handler.isPressed(SDLK_E));
	_handler.setScopedBindings(context, otherFile, second.getBindings(), {"+play_cut"});
	EXPECT_FALSE(_handler.isPressed(SDLK_E));
	EXPECT_TRUE(_handler.getKeyBindingsString("+play_switch").empty());
	EXPECT_EQ("space", _handler.getKeyBindingsString("+play_cut"));
	const KeybindingParser edited("space +play_switch play\nx +play_spare play\nv +play_default play");
	_handler.setScopedBindings(context, file, edited.getBindings(), commands);
	EXPECT_EQ("e", _handler.getKeyBindingsString("+play_switch"));
	EXPECT_TRUE(_handler.getKeyBindingsString("+play_spare").empty());
	EXPECT_EQ("v", _handler.getKeyBindingsString("+play_default"));
	EXPECT_TRUE(_handler.getKeyBindingsString("+play_cut").empty());
	_handler.setScopedBindings(context, {});
	io::Filesystem::sysRemoveFile(_testApp->filesystem()->homeWritePath(file));
}

TEST_F(KeybindingHandlerTest, testValidCommandNoModifiers) {
	executeActionButtonCommand(SDLK_W, SDL_KMOD_NONE, true);
	EXPECT_TRUE(_foo) << "expected command wasn't executed";
	EXPECT_TRUE(_handler.isPressed(SDLK_W));
	executeActionButtonCommand(SDLK_W, SDL_KMOD_NONE, false);
	EXPECT_FALSE(_handler.isPressed(SDLK_W));
}

TEST_F(KeybindingHandlerTest, testNotBoundKey) {
	notExecute(SDLK_B);
}

TEST_F(KeybindingHandlerTest, testLeftAltModifier) {
	execute(SDLK_W, SDL_KMOD_LALT);
	EXPECT_TRUE(_somecommand) << "expected command wasn't executed";
	EXPECT_FALSE(_allmodscommand) << "unexpected command was executed";
}

TEST_F(KeybindingHandlerTest, testRightAltModifier) {
	execute(SDLK_W, SDL_KMOD_RALT);
	EXPECT_TRUE(_foo) << "expected command wasn't executed - there is no right_alt+w bound, just w";
	EXPECT_FALSE(_somecommand) << "unexpected command was executed";
}

TEST_F(KeybindingHandlerTest, testAltKey) {
	execute(SDLK_LALT, SDL_KMOD_NONE);
	EXPECT_TRUE(_altmodcommand) << "expected command wasn't executed";
}

TEST_F(KeybindingHandlerTest, testLeftShiftModifier) {
	execute(SDLK_W, SDL_KMOD_LSHIFT);
	EXPECT_TRUE(_xyz) << "expected command wasn't executed";
}

TEST_F(KeybindingHandlerTest, testAllValidModifier) {
	execute(SDLK_W, SDL_KMOD_LSHIFT | KMOD_LCONTROL | SDL_KMOD_LALT);
	EXPECT_TRUE(_allmodscommand) << "expected command wasn't executed";
}

TEST_F(KeybindingHandlerTest, testAllValidModifier2) {
	execute(SDLK_W, SDL_KMOD_RSHIFT | KMOD_LCONTROL | SDL_KMOD_RALT);
	EXPECT_TRUE(_allmodscommand) << "expected command wasn't executed";
}

TEST_F(KeybindingHandlerTest, testCtrlShiftModifier) {
	execute(SDLK_W, SDL_KMOD_LSHIFT | KMOD_LCONTROL);
	EXPECT_TRUE(_ctrlshiftmodcommand) << "expected command wasn't executed";
}

TEST_F(KeybindingHandlerTest, testLShiftRCtrlModifier) {
	execute(SDLK_W, SDL_KMOD_LSHIFT | KMOD_RCONTROL);
	EXPECT_TRUE(_ctrlshiftmodcommand) << "expected command wasn't executed";
}

TEST_F(KeybindingHandlerTest, testRightShiftModifier) {
	execute(SDLK_W, SDL_KMOD_RSHIFT);
	EXPECT_TRUE(_xyz) << "expected command wasn't executed";
}

TEST_F(KeybindingHandlerTest, testRightShiftModifierWrongContext) {
	core::setBindingContext(core::BindingContext::Context2);
	notExecute(SDLK_W, SDL_KMOD_RSHIFT);
	core::setBindingContext(core::BindingContext::Context1);
}

TEST_F(KeybindingHandlerTest, testShiftModifier) {
	execute(SDLK_W, SDL_KMOD_LSHIFT);
	EXPECT_TRUE(_xyz) << "expected command wasn't executed";
}

TEST_F(KeybindingHandlerTest, testDoubleLeftClick) {
	notExecute(button::CUSTOM_SDLK_MOUSE_LEFT, 0, true, 1);
	EXPECT_FALSE(_doubleLeftClick) << "the command should not get executed on single click events";
	execute(button::CUSTOM_SDLK_MOUSE_LEFT, 0, true, 2);
	EXPECT_TRUE(_doubleLeftClick) << "the command should get executed on double click events";
	notExecute(button::CUSTOM_SDLK_MOUSE_LEFT, 0, true, 1);
	EXPECT_FALSE(_doubleLeftClick) << "the command should not get executed on single click events";
}

TEST_F(KeybindingHandlerTest, testCtrlModifierA) {
	executeActionButtonCommand(SDLK_A, KMOD_RCONTROL);
}

TEST_F(KeybindingHandlerTest, testCtrlModifierAWrongModifierPressed) {
	notExecute(SDLK_A, KMOD_LCONTROL);
}

TEST_F(KeybindingHandlerTest, testCtrlModifier) {
	executeActionButtonCommand(SDLK_W, KMOD_LCONTROL);
}

TEST_F(KeybindingHandlerTest, testModifierMasksAltSimple) {
	EXPECT_TRUE(isValidForBinding(SDL_KMOD_LALT, SDL_KMOD_ALT)) << "lalt pressed - alt bound";
	EXPECT_TRUE(isValidForBinding(SDL_KMOD_RALT, SDL_KMOD_ALT)) << "ralt pressed - alt bound";

	EXPECT_TRUE(isValidForBinding(SDL_KMOD_LALT, SDL_KMOD_LALT)) << "lalt pressed - lalt bound";
	EXPECT_FALSE(isValidForBinding(SDL_KMOD_RALT, SDL_KMOD_LALT)) << "ralt pressed - lalt bound";
}

TEST_F(KeybindingHandlerTest, testModifierMasksShiftSimple) {
	EXPECT_TRUE(isValidForBinding(SDL_KMOD_LSHIFT, SDL_KMOD_SHIFT)) << "lshift pressed - shift bound";
	EXPECT_TRUE(isValidForBinding(SDL_KMOD_RSHIFT, SDL_KMOD_SHIFT)) << "rshift pressed - shift bound";

	EXPECT_TRUE(isValidForBinding(SDL_KMOD_LSHIFT, SDL_KMOD_LSHIFT)) << "lshift pressed - lshift bound";
	EXPECT_FALSE(isValidForBinding(SDL_KMOD_RSHIFT, SDL_KMOD_LSHIFT)) << "rshift pressed - lshift bound";
}

TEST_F(KeybindingHandlerTest, testModifierMasksCtrlSimple) {
	EXPECT_TRUE(isValidForBinding(KMOD_LCONTROL, KMOD_CONTROL)) << "lctrl pressed - ctrl bound";
	EXPECT_TRUE(isValidForBinding(KMOD_RCONTROL, KMOD_CONTROL)) << "rctrl pressed - ctrl bound";

	EXPECT_TRUE(isValidForBinding(KMOD_LCONTROL, KMOD_LCONTROL)) << "lctrl pressed - lctrl bound";
	EXPECT_FALSE(isValidForBinding(KMOD_RCONTROL, KMOD_LCONTROL)) << "rctrl pressed - lctrl bound";
}

TEST_F(KeybindingHandlerTest, testModifierMasksInvalidModifiers) {
	EXPECT_TRUE(isValidForBinding(SDL_KMOD_LALT | SDL_KMOD_NUM, SDL_KMOD_ALT)) << "lalt pressed - alt bound";
	EXPECT_TRUE(isValidForBinding(SDL_KMOD_RALT | SDL_KMOD_NUM, SDL_KMOD_ALT)) << "ralt pressed - alt bound";

	EXPECT_TRUE(isValidForBinding(SDL_KMOD_LALT | SDL_KMOD_NUM, SDL_KMOD_LALT)) << "lalt pressed - lalt bound";
	EXPECT_FALSE(isValidForBinding(SDL_KMOD_RALT | SDL_KMOD_NUM, SDL_KMOD_LALT)) << "ralt pressed - lalt bound";
}

TEST_F(KeybindingHandlerTest, testModifiersConflict) {
	EXPECT_TRUE(modifiersConflict(SDL_KMOD_SHIFT, SDL_KMOD_LSHIFT));
	EXPECT_FALSE(modifiersConflict(SDL_KMOD_LSHIFT, SDL_KMOD_RSHIFT));
	EXPECT_FALSE(modifiersConflict(SDL_KMOD_NONE, SDL_KMOD_SHIFT));
	EXPECT_TRUE(modifiersConflict(SDL_KMOD_NONE, SDL_KMOD_NONE));
}

TEST_F(KeybindingHandlerTest, testValidateBindingsDetectsSameContextConflict) {
	KeyBindingHandler handler;
	ASSERT_TRUE(handler.registerBinding("w", "+foo", "foo"));
	ASSERT_FALSE(handler.registerBinding("w", "+bar", "foo"));
	BindMap map;
	map.insert((int32_t)SDLK_W, CommandModifierPair("+foo", 0, 1u, core::BindingContext::Context1));
	map.insert((int32_t)SDLK_W, CommandModifierPair("+bar", 0, 1u, core::BindingContext::Context1));
	handler.setBindings(map);
	EXPECT_EQ(1, handler.validateBindings());
}

TEST_F(KeybindingHandlerTest, testValidateBindingsIgnoresDifferentContexts) {
	KeyBindingHandler handler;
	ASSERT_TRUE(handler.registerBinding("w", "+foo", "foo"));
	ASSERT_TRUE(handler.registerBinding("w", "+bar", "bar"));
	EXPECT_EQ(0, handler.validateBindings());
}

TEST_F(KeybindingHandlerTest, testBareShiftKeyAndShiftCombo) {
	bool addNodeMode = false;
	bool brushPaint = false;
	command::Command::registerCommand("+addnode_mode").setHandler([&](const command::CommandArgs &) { addNodeMode = true; });
	command::Command::registerCommand("-addnode_mode").setHandler([&](const command::CommandArgs &) { addNodeMode = false; });
	command::Command::registerCommand("brushpaint").setHandler([&](const command::CommandArgs &) { brushPaint = true; });

	KeyBindingHandler handler;
	ASSERT_TRUE(handler.registerBinding("shift", "+addnode_mode", "foo"));
	ASSERT_TRUE(handler.registerBinding("shift+c", "brushpaint", "foo"));

	// bare shift (with its own modifier bit set, as SDL reports on key down) starts the hold command
	EXPECT_TRUE(handler.execute(SDLK_LSHIFT, SDL_KMOD_LSHIFT, true, 0.0));
	EXPECT_TRUE(addNodeMode);
	EXPECT_FALSE(brushPaint);

	// pressing c while shift is held prefers the more specific combo
	brushPaint = false;
	EXPECT_TRUE(handler.execute(SDLK_C, SDL_KMOD_LSHIFT, true, 0.0));
	EXPECT_TRUE(brushPaint);

	handler.execute(SDLK_C, SDL_KMOD_LSHIFT, false, 0.0);
	EXPECT_TRUE(handler.execute(SDLK_LSHIFT, SDL_KMOD_NONE, false, 0.0));
	EXPECT_FALSE(addNodeMode);
}

TEST_F(KeybindingHandlerTest, testBindDoesNotOverwriteOtherContext) {
	_handler.construct(); // re-register bind after Command::shutdown() in onInitApp
	_handler.clear();
	ASSERT_TRUE(_handler.registerBinding("left_shift", "+sprint", "bar"));
	ASSERT_TRUE(_handler.registerBinding("left_shift", "+addnode_mode", "foo"));

	// rebinding the same key in foo must not replace the bar-context sprint binding
	EXPECT_EQ(1, command::executeCommands("bind \"left_shift\" \"+addnode_mode\" foo"));

	int sprintBindings = 0;
	int addNodeBindings = 0;
	for (const auto &binding : _handler.bindings()) {
		if (binding.first != (int32_t)SDLK_LSHIFT) {
			continue;
		}
		if (binding.second.command == "+sprint") {
			EXPECT_EQ(core::BindingContext::Context2, binding.second.context);
			++sprintBindings;
		} else if (binding.second.command == "+addnode_mode") {
			EXPECT_EQ(core::BindingContext::Context1, binding.second.context);
			++addNodeBindings;
		}
	}
	EXPECT_EQ(1, sprintBindings);
	EXPECT_EQ(1, addNodeBindings);
}

}
