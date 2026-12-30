/**
 * @file
 */

#include "color/ColorUtil.h"
#include "core/TraceScoped.h"
#include "IMGUIApp.h"
#include "IMGUIInput.h"
#include "IconsLucide.h"
#include "Panel.h"
#include "ScopedID.h"
#include "ScopedStyle.h"
#include "Style.h"
#include "app/App.h"
#include "app/I18N.h"
#include "app/i18n/Language.h"
#include "font/FontResolver.h"
#include "color/Quantize.h"
#include "core/ConfigVar.h"
#include "core/collection/DynamicArray.h"
#include "dearimgui/imgui.h"
#include "dearimgui/imgui_internal.h"
#include "engine-config.h"
#include "io/File.h"
#ifdef IMGUI_ENABLE_FREETYPE
#include "dearimgui/misc/freetype/imgui_freetype.h"
#endif

#include "command/Command.h"
#include "core/BindingContext.h"
#include "color/Color.h"
#include "core/ArrayLength.h"
#include "core/Common.h"
#include "core/Log.h"
#include "core/StringUtil.h"
#include "core/TimeProvider.h"
#include "core/Var.h"
#ifdef USE_GL_RENDERER
#include "dearimgui/backends/imgui_impl_opengl3.h"
#include "video/gl/flextGL.h"
#endif
#ifdef USE_VK_RENDERER
#include "dearimgui/backends/imgui_impl_vulkan.h"
#endif
#include "dearimgui/implot.h"
#include "io/Filesystem.h"
#include "io/FormatDescription.h"
#include "util/KeybindingHandler.h"
#include "video/Renderer.h"
#include "video/TextureConfig.h"
#include "video/Types.h"

#ifdef IMGUI_ENABLE_TEST_ENGINE
#include "dearimgui/imgui_test_engine/imgui_te_ui.h"
#include "dearimgui/imgui_test_engine/imgui_te_engine.h"
#include "dearimgui/imgui_test_engine/imgui_te_context.h"
#include "dearimgui/imgui_test_engine/imgui_te_exporters.h"
#include "dearimgui/imgui_test_engine/imgui_te_coroutine.h"
#include <SDL3/SDL_thread.h>
#endif

#include "ArimoRegular.h"
#include "FileDialog.h"
#include "IMGUIEx.h"
#include "IMGUIStyle.h"

#include "FontLucide.h"

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_keyboard.h>
#include <SDL3/SDL_version.h>
#include "dearimgui/backends/imgui_impl_sdl3.h"
#include "math/Vec4f.h"
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

namespace ui {

#ifdef __EMSCRIPTEN__
// clang-format off
// SDL receives hardware key events, but touch keyboards need an editable DOM target.
EM_JS(void, webTextInput, (int id, int numeric, int password), {
	if (!navigator.maxTouchPoints || !Module["canvas"]) return;
	const canvas = Module["canvas"];
	const previous = canvas.vengiInput;
	if (previous && previous.field === id) return;
	if (previous) {
		canvas.removeEventListener("touchend", previous.activate);
		if (document.activeElement === previous) canvas.focus({preventScroll:true});
		previous.remove();
		canvas.vengiInput = null;
	}
	if (!id) return;
	const input = document.createElement("input");
	canvas.vengiInput = input;
	input.field = id;
	input.type = password ? "password" : "text";
	input.inputMode = numeric ? "numeric" : "text";
	input.autocomplete = "off";
	input.autocapitalize = "none";
	input.spellcheck = false;
	input.style.cssText = "position:fixed;top:0;left:0;opacity:0;pointer-events:none;width:1px;font-size:16px";
	// Keep one character so the IME can delete backwards even after a commit.
	input.value = " ";
	input.oncompositionend = input.oninput = event => {
		if (event.isComposing) return;
		if (event.inputType === "deleteContentBackward") {
			for (const type of ["keydown", "keyup"]) {
				canvas.dispatchEvent(new KeyboardEvent(type, {key:"Backspace", code:"Backspace", bubbles:true}));
			}
		} else {
			for (const key of input.value.slice(1)) {
				canvas.dispatchEvent(new KeyboardEvent("keypress", {key, bubbles:true}));
			}
		}
		input.value = " ";
	};
	input.activate = () => {
		input.focus({preventScroll:true});
		input.setSelectionRange(1, 1);
	};
	document.body.append(input);
	canvas.addEventListener("touchend", input.activate);
	input.activate();
});
// clang-format on
#endif

IMGUIApp::IMGUIApp(const io::FilesystemPtr &filesystem, const core::TimeProviderPtr &timeProvider,
				   size_t threadPoolSize, FontLoader fontLoader)
	: Super(filesystem, timeProvider, threadPoolSize), _fontLoader(fontLoader), _panels(), _fileDialog(this) {
}

IMGUIApp::~IMGUIApp() {
}

static inline void processEvent(SDL_Event &ev) {
	ImGui_ImplSDL3_ProcessEvent(&ev);
}

void IMGUIApp::onMouseMotion(void *windowHandle, int32_t x, int32_t y, int32_t relX, int32_t relY, int32_t mouseId) {
	Super::onMouseMotion(windowHandle, x, y, relX, relY, mouseId);

	SDL_Event ev{};
	ev.type = SDL_EVENT_MOUSE_MOTION;
	ev.motion.x = x;
	ev.motion.y = y;
	ev.motion.which = mouseId;
	ev.motion.windowID = SDL_GetWindowID((SDL_Window *)windowHandle);
	processEvent(ev);
}

bool IMGUIApp::onMouseWheel(void *windowHandle, float x, float y, int32_t mouseId) {
	if (!Super::onMouseWheel(windowHandle, x, y, mouseId)) {
		SDL_Event ev{};
		ev.type = SDL_EVENT_MOUSE_WHEEL;
		ev.wheel.x = x;
		ev.wheel.y = y;
		ev.wheel.which = mouseId;
		ev.wheel.windowID = SDL_GetWindowID((SDL_Window *)windowHandle);
		processEvent(ev);
	}
	return true;
}

void IMGUIApp::onMouseButtonRelease(void *windowHandle, int32_t x, int32_t y, uint8_t button, int32_t mouseId) {
	Super::onMouseButtonRelease(windowHandle, x, y, button, mouseId);
	SDL_Event ev{};
	ev.type = SDL_EVENT_MOUSE_BUTTON_UP;
	ev.button.button = button;
	ev.button.x = x;
	ev.button.y = y;
	ev.button.which = mouseId;
	ev.button.windowID = SDL_GetWindowID((SDL_Window *)windowHandle);
	processEvent(ev);
}

void IMGUIApp::onMouseButtonPress(void *windowHandle, int32_t x, int32_t y, uint8_t button, uint8_t clicks, int32_t mouseId) {
	Super::onMouseButtonPress(windowHandle, x, y, button, clicks, mouseId);
	SDL_Event ev{};
	ev.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
	ev.button.button = button;
	ev.button.clicks = clicks;
	ev.button.x = x;
	ev.button.y = y;
	ev.button.which = mouseId;
	ev.button.windowID = SDL_GetWindowID((SDL_Window *)windowHandle);
	processEvent(ev);
}

bool IMGUIApp::onTextInput(void *windowHandle, const core::String &text) {
	if (_showFileDialog) {
		_fileDialog.onTextInput(windowHandle, text);
	}
	SDL_Event ev{};
	ev.type = SDL_EVENT_TEXT_INPUT;
	ev.text.windowID = SDL_GetWindowID((SDL_Window *)windowHandle);
	ev.text.text = text.c_str();
	processEvent(ev);
	return true;
}

bool IMGUIApp::onKeyPress(void *windowHandle, int32_t key, int16_t modifier) {
	if (!Super::onKeyPress(windowHandle, key, modifier) ||
		(core::bindingContext() == core::BindingContext::UI && (key == SDLK_ESCAPE || key == SDLK_AC_BACK))) {
		SDL_Event ev{};
		ev.type = SDL_EVENT_KEY_DOWN;
		ev.key.windowID = SDL_GetWindowID((SDL_Window *)windowHandle);
		ev.key.scancode = SDL_GetScancodeFromKey(key, nullptr);
		ev.key.key = (SDL_Keycode)key;
		ev.key.mod = modifier;
		processEvent(ev);
		_keys.insert(key);
	}
	return true;
}

bool IMGUIApp::onKeyRelease(void *windowHandle, int32_t key, int16_t modifier) {
	if (!Super::onKeyRelease(windowHandle, key, modifier) || _keys.has(key)) {
		SDL_Event ev{};
		ev.type = SDL_EVENT_KEY_UP;
		ev.key.windowID = SDL_GetWindowID((SDL_Window *)windowHandle);
		ev.key.scancode = SDL_GetScancodeFromKey(key, nullptr);
		ev.key.key = (SDL_Keycode)key;
		ev.key.mod = modifier;
		processEvent(ev);
		_keys.remove(key);
	}
	return true;
}

bool IMGUIApp::handleSDLEvent(SDL_Event &event) {
	const bool state = Super::handleSDLEvent(event);
	if (event.type != SDL_EVENT_MOUSE_MOTION && event.type != SDL_EVENT_MOUSE_WHEEL && event.type != SDL_EVENT_MOUSE_BUTTON_UP &&
		event.type != SDL_EVENT_MOUSE_BUTTON_DOWN && event.type != SDL_EVENT_TEXT_INPUT && event.type != SDL_EVENT_KEY_UP &&
		event.type != SDL_EVENT_KEY_DOWN) {
		processEvent(event);
	}
	return state;
}

app::AppState IMGUIApp::onConstruct() {
	_console.registerOutputCallbacks();
	const app::AppState state = Super::onConstruct();
	_console.construct();
	_fileDialog.construct();
	_lastDirectory = core::getVar(cfg::UILastDirectory);
	_languageVar = core::getVar(cfg::CoreLanguage);
	int uiStyleDefaultValue = ImGui::StyleCorporateGrey;
	if (!isDarkMode()) {
		uiStyleDefaultValue = ImGui::StyleLight;
	}
	const core::VarDef uIStyle(cfg::UIStyle, uiStyleDefaultValue, 0, (int)ImGui::MaxStyles - 1, N_("UI style"), N_("Change the ui color theme"));
	_uistyle = core::Var::registerVar(uIStyle);
	const core::VarDef uINotifyDismissMillis(cfg::UINotifyDismissMillis, 3000, N_("Notification timeout"), N_("Timeout for notifications in millis"));
	core::Var::registerVar(uINotifyDismissMillis);
	const core::VarDef uIMultiMonitor(cfg::UIMultiMonitor, true, N_("Multi monitor"), N_("Allow multi monitor setups - requires a restart"));
	core::Var::registerVar(uIMultiMonitor);
	const core::VarDef uIShowConsole(cfg::UIShowConsole, true, N_("Console"), N_("Show the console panel"));
	core::Var::registerVar(uIShowConsole);
	const core::VarDef clientRenderUI(cfg::ClientRenderUI, true, N_("Render UI"), N_("Render the ui"));
	_renderUI = core::Var::registerVar(clientRenderUI);
#ifdef IMGUI_ENABLE_TEST_ENGINE
	const core::VarDef uIShowMetrics(cfg::UIShowMetrics, true, N_("Show metrics"), N_("Show metric and debug window"), core::CV_NOPERSIST);
	_showMetrics = core::Var::registerVar(uIShowMetrics);

	const core::VarDef uITestFilter(cfg::UITestFilter, "tests", N_("Test filter"), N_("Only run tests that match the given filter"), core::CV_NOPERSIST);
	core::Var::registerVar(uITestFilter);

	registerArg("--imgui_test_filter")
		.setDescription(
			"Only run tests that match the given filter (e.g. \"tests,-scroll,-^nav_\" : all tests (but no "
			"perfs) that do not contain \"scroll\" in their name and does not start with \"nav_\"). Special "
			"keywords: \"all\" (all tests, no matter what group they are in), \"tests\" (tests in "
			"ImGuiTestGroup_Tests group), \"perfs\" (tests in ImGuiTestGroup_Perfs group). Available modifiers: "
			"'-' prefix excludes tests matched by the term, '^' prefix anchors term matching to the start of the "
			"string, '$' suffix anchors term matching to the end of the string. This is no full regex engine, only "
			"supports the behavior of these modifiers.");
	registerArg("--imgui_list_tests").setDescription("List all available tests and exit").addFlag(ARGUMENT_FLAG_BOOL);
#else
	const core::VarDef uIShowMetrics2(cfg::UIShowMetrics, false, N_("Show metrics"), N_("Show metric and debug window"), core::CV_NOPERSIST);
	_showMetrics = core::Var::registerVar(uIShowMetrics2);
#endif
	const core::VarDef uIFontSize(cfg::UIFontSize, 14.0f, 8.0f, 100.0f, N_("Font size"), N_("Allow to change the ui font size"));
	_uiFontSize = core::Var::registerVar(uIFontSize);

	const core::VarDef uIKeyMap(cfg::UIKeyMap, 0, N_("Keymap"), N_("Which keybinding to use"));
	_uiKeyMap = core::Var::registerVar(uIKeyMap);
	core_assert(!_uiKeyMap->isDirty());
	const core::VarDef uIFileDialogLastFiles(cfg::UIFileDialogLastFiles, "", N_("Last opened files"), N_("The last opened files in the file dialog, separated by ';'"));
	_lastOpenedFiles = core::Var::registerVar(uIFileDialogLastFiles);
	loadLastOpenedFiles(_lastOpenedFiles->strVal());
	const core::VarDef uIFileDialogLastFile(cfg::UIFileDialogLastFile, core::Path(), N_("Last opened file"), N_("The last opened file in the file dialog"));
	_lastOpenedFile = core::Var::registerVar(uIFileDialogLastFile);

	command::Command::registerCommand("ui_showtextures")
		.setHandler([&](const command::CommandArgs &args) { _showTexturesDialog = true; });
	command::Command::registerCommand("ui_commandpalette")
		.setHandler([&](const command::CommandArgs &args) { showCommandPalette(); })
		.setHelp(_("Open the command palette"));
	command::Command::registerCommand("ui_close")
		.setHandler([&](const command::CommandArgs &args) { _closeModalPopup = true; });

	return state;
}

core::String IMGUIApp::windowTitle() const {
	core::String windowTitle = core::string::extractFilenameWithExtension(_lastOpenedFile->strVal());
	if (windowTitle.empty()) {
		windowTitle = fullAppname();
	} else {
		windowTitle.append(" - ");
		windowTitle.append(fullAppname());
	}
	return windowTitle;
}

void IMGUIApp::loadEmbeddedFonts(ImFontAtlas &fonts, const ImFontConfig &icons) {
	fonts.AddFontFromMemoryCompressedTTF(ArimoRegular_compressed_data, ArimoRegular_compressed_size);
	fonts.AddFontFromMemoryCompressedTTF(FontLucide_compressed_data, FontLucide_compressed_size, 0.0f, &icons);
}

void IMGUIApp::loadFonts() {
	ImGuiIO &io = ImGui::GetIO();
	io.Fonts->Clear();
	// const float fontScale = ImGui::GetStyle().FontScaleDpi;
	// const float fontSize = _uiFontSize->floatVal();
	// const float fontScaledSize = fontSize * fontScale;

	ImFontConfig fontIconCfg;
	fontIconCfg.MergeMode = true;
	// fontIconCfg.PixelSnapH = true;
	// fontIconCfg.GlyphOffset = {0.0f, 1.0f * fontScale};
	// fontIconCfg.GlyphMinAdvanceX = fontScaledSize;
	// fontIconCfg.GlyphMaxAdvanceX = fontScaledSize;
	// fontIconCfg.SizePixels = fontScaledSize;
#ifdef IMGUI_ENABLE_FREETYPE
	fontIconCfg.FontLoaderFlags = ImGuiFreeTypeLoaderFlags_LightHinting;
#endif

	_fontLoader(*io.Fonts, fontIconCfg);

	core::String language = _languageVar ? _languageVar->strVal() : core::String::Empty;
	if (language.empty()) {
		language = _dictManager.getLanguage().str();
	}

	core::DynamicArray<io::FilesystemEntry> entities;
	static const char *fontPatterns[] = {"*.ttf", "*.ttc", "*.otf"};
	for (int i = 0; i < lengthof(fontPatterns); ++i) {
		io::filesystem()->list("font", entities, fontPatterns[i]);
	}
	Log::debug("Found %i additional font files", (int)entities.size());
	bool loadedAdditionalFont = false;
	for (const io::FilesystemEntry &entry : entities) {
		const core::String &name = io::filesystem()->filePath(entry.fullPath);
		const ui::font::FontFileInfo fontInfo = ui::font::inspectFontFile(name, language);
		if (!fontInfo.valid) {
			Log::warn("Skipping invalid font file %s", name.c_str());
			continue;
		}
#ifndef IMGUI_ENABLE_FREETYPE
		if (!fontInfo.stbSupported) {
			Log::warn("Skipping unsupported font %s (requires FreeType)", name.c_str());
			continue;
		}
#endif
		Log::debug("Load additional font from %s (face %d)", name.c_str(), fontInfo.fontIndex);
		ImFontConfig fontCfg;
		fontCfg.MergeMode = true;
		fontCfg.FontNo = fontInfo.fontIndex;
		fontCfg.Flags |= ImFontFlags_NoLoadError;
		if (io.Fonts->AddFontFromFileTTF(name.c_str(), 0.0f, &fontCfg) == nullptr) {
			Log::error("Failed to load font from %s", name.c_str());
		} else {
			loadedAdditionalFont = true;
		}
	}

	if (!loadedAdditionalFont) {
		const core::DynamicArray<core::String> &systemFonts = ui::font::findSystemFonts();
		const core::DynamicArray<core::String> &fallbackFonts = ui::font::selectFallbackSystemFonts(systemFonts, language);
		for (const core::String &fontPath : fallbackFonts) {
			const ui::font::FontFileInfo fontInfo = ui::font::inspectFontFile(fontPath, language);
			if (!fontInfo.valid) {
				Log::debug("Skipping invalid system font %s", fontPath.c_str());
				continue;
			}
#ifndef IMGUI_ENABLE_FREETYPE
			if (!fontInfo.stbSupported) {
				Log::debug("Skipping unsupported system font %s (requires FreeType)", fontPath.c_str());
				continue;
			}
#endif
			Log::debug("Load system font from %s (face %d)", fontPath.c_str(), fontInfo.fontIndex);
			ImFontConfig fontCfg;
			fontCfg.MergeMode = true;
			fontCfg.FontNo = fontInfo.fontIndex;
			fontCfg.Flags |= ImFontFlags_NoLoadError;
			if (io.Fonts->AddFontFromFileTTF(fontPath.c_str(), 0.0f, &fontCfg) != nullptr) {
				break; // one system font is enough
			}
		}
	}

	_monospace = io.Fonts->AddFontDefaultVector();
}

static void *_imguiAlloc(size_t size, void *) {
	return core_malloc(size);
}

static void _imguiFree(void *mem, void *) {
	core_free(mem);
}

static void ImGui_ImplSDL3_NoShowWindow(ImGuiViewport *) {
}

#ifdef IMGUI_ENABLE_TEST_ENGINE
static ImGuiTestCoroutineHandle createSDLTestCoroutine(ImGuiTestCoroutineMainFunc *func, const char *name, void *data) {
	struct Task {
		ImGuiTestCoroutineMainFunc *func;
		void *data;
	};
	auto *start = new Task{func, data};
	return Coroutine_ImplStdThread_GetInterface()->CreateFunc([](void *opaque) {
		auto *task = (Task *)opaque;
		const Task run = *task;
		delete task;
		run.func(run.data);
		// SDL_Quit runs on the main thread after this externally created thread exits.
		SDL_CleanupTLS();
	}, name, start);
}
#endif

bool IMGUIApp::initRendererBackend() {
#ifdef USE_GL_RENDERER
	if (!video::isVulkanRenderer() && ImGui_ImplSDL3_InitForOpenGL(_window, _rendererContext)) {
		_imguiBackendInitialized = ImGui_ImplOpenGL3_Init(nullptr);
		if (_imguiBackendInitialized) {
			ImGui_ImplOpenGL3_SetClipOrigin(video::clipOriginLowerLeft() ? GL_LOWER_LEFT : GL_UPPER_LEFT);
		} else {
			ImGui_ImplSDL3_Shutdown();
		}
	}
#endif
#ifdef USE_VK_RENDERER
	if (video::isVulkanRenderer() && ImGui_ImplSDL3_InitForVulkan(_window)) {
		auto procAddr = [](const char *functionName, void *) -> PFN_vkVoidFunction {
			return (PFN_vkVoidFunction)video::getVulkanInstanceProcAddr(functionName);
		};
		if (ImGui_ImplVulkan_LoadFunctions(VK_API_VERSION_1_1, (VkDevice)video::getVulkanDevice(), procAddr)) {
			ImGui_ImplVulkan_InitInfo initInfo = {};
			initInfo.ApiVersion = VK_API_VERSION_1_1;
			initInfo.Instance = (VkInstance)video::getVulkanInstance();
			initInfo.PhysicalDevice = (VkPhysicalDevice)video::getVulkanPhysicalDevice();
			initInfo.Device = (VkDevice)video::getVulkanDevice();
			initInfo.QueueFamily = video::getVulkanDeviceQueueFamily();
			initInfo.Queue = (VkQueue)video::getVulkanDeviceQueue();
			initInfo.DescriptorPool = (VkDescriptorPool)video::getVulkanDescriptorPool();
			initInfo.PipelineInfoMain.RenderPass = (VkRenderPass)video::getVulkanRenderPass();
			initInfo.PipelineInfoMain.Subpass = 1;
			initInfo.MinImageCount = video::getVulkanMinImageCount();
			initInfo.ImageCount = video::getVulkanImageCount();
			initInfo.MinAllocationSize = 1024 * 1024;
			initInfo.CheckVkResultFn = [](VkResult err) {
				if (err != VK_SUCCESS) {
					Log::error("ImGui Vulkan error: %d", (int)err);
				}
			};
			_imguiBackendInitialized = ImGui_ImplVulkan_Init(&initInfo);
		} else {
			Log::error("Failed to load ImGui Vulkan functions");
		}
		if (!_imguiBackendInitialized) {
			ImGui_ImplSDL3_Shutdown();
		}
	}
#endif
	return _imguiBackendInitialized;
}

void IMGUIApp::shutdownRendererBackend() {
	if (_imguiBackendInitialized) {
		video::waitDeviceIdle();
#ifdef USE_VK_RENDERER
		if (video::isVulkanRenderer()) {
			ImGui_ImplVulkan_Shutdown();
		}
#endif
#ifdef USE_GL_RENDERER
		if (!video::isVulkanRenderer()) {
			ImGui_ImplOpenGL3_Shutdown();
		}
#endif
		ImGui_ImplSDL3_Shutdown();
		_imguiBackendInitialized = false;
	}
}

bool IMGUIApp::recreateUIContext() {
	shutdownRendererBackend();
	return recreateContext() && initRendererBackend();
}

app::AppState IMGUIApp::onInit() {
	const app::AppState state = Super::onInit();
	video::checkError();
	if (state != app::AppState::Running) {
		return state;
	}

	IMGUI_CHECKVERSION();
	ImGui::SetAllocatorFunctions(_imguiAlloc, _imguiFree);
	ImGui::CreateContext();
	ImPlot::CreateContext();

#ifdef IMGUI_ENABLE_TEST_ENGINE
	// Initialize Test Engine
	_imguiTestEngine = ImGuiTestEngine_CreateContext();
	ImGuiTestEngineIO& test_io = ImGuiTestEngine_GetIO(_imguiTestEngine);
	static ImGuiTestCoroutineInterface testCoroutines = [] {
		ImGuiTestCoroutineInterface coroutines = *Coroutine_ImplStdThread_GetInterface();
		coroutines.CreateFunc = createSDLTestCoroutine;
		return coroutines;
	}();
	test_io.CoroutineFuncs = &testCoroutines;
	test_io.ConfigLogToTTY = false;
	test_io.ConfigLogToFunc = [](ImGuiTestEngine* engine, ImGuiTestContext* test_ctx, ImGuiTestVerboseLevel level, const char* message, void* user_data) {
		core::String msg = message;
		if (msg.last() == '\n') {
			msg.pop();
		}
		switch (level) {
		case ImGuiTestVerboseLevel_Debug:
			Log::debug("%s", msg.c_str());
			break;
		case ImGuiTestVerboseLevel_Info:
			Log::info("%s", msg.c_str());
			break;
		case ImGuiTestVerboseLevel_Warning:
			Log::warn("%s", msg.c_str());
			break;
		case ImGuiTestVerboseLevel_Error:
			Log::error("%s", msg.c_str());
			break;
		default:
			Log::info("%s", msg.c_str());
			break;
		}
	};
	test_io.ConfigLogToFuncUserData = this;
	test_io.ConfigVerboseLevel = ImGuiTestVerboseLevel_Info;
	test_io.ConfigVerboseLevelOnError = ImGuiTestVerboseLevel_Debug;
#endif

	ImGuiIO &io = ImGui::GetIO();
	io.ConfigDragClickToInputText = true;
	io.ConfigDpiScaleFonts = true;
	io.ConfigDpiScaleViewports = true;
	io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
	if (!isSingleWindowMode() && core::getVar(cfg::UIMultiMonitor)->boolVal()) {
		io.ConfigFlags |= ImGuiConfigFlags_ViewportsEnable;
		// io.ConfigViewportsNoAutoMerge = true;
		// io.ConfigViewportsNoTaskBarIcon = true;
	}
	io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
	// test dpi related issues on linux with
	// xrandr | grep connected | grep -v disconnected | awk '{print $1}'
	// xrandr --output <screen-name> --scale 1.6x1.6

	if (_persistUISettings) {
		const core::String iniFile = core::String::format("%s-%i-imgui.ini", _appname.c_str(), _iniVersion);
		_writePathIni = _filesystem->homeWritePath(iniFile);
		io.IniFilename = _writePathIni.c_str();
	} else {
		io.IniFilename = nullptr;
	}
	const core::String logFile = _appname + "-imgui.log";
	_writePathLog = _filesystem->homeWritePath(logFile);
	io.LogFilename = _writePathLog.c_str();
	io.DisplaySize = _windowDimension;

	setColorTheme();
	loadFonts();
	_uiFontSize->markClean();
	_languageVar->markClean();

	if (!initRendererBackend()) {
		Log::error("Failed to initialize the ImGui renderer backend");
		return app::AppState::InitFailure;
	}

	ImGui::GetIO().ConfigColorEditFlags = ImGuiColorEditFlags_Float | ImGuiColorEditFlags_DisplayRGB | ImGuiColorEditFlags_InputRGB | ImGuiColorEditFlags_PickerHueBar;

	_console.init();

	Log::debug("Set up imgui");

#ifdef IMGUI_ENABLE_TEST_ENGINE
	if (registerUITests()) {
		ImGuiTestEngine_Start(_imguiTestEngine, ImGui::GetCurrentContext());
		_imguiTestEngineStarted = true;
	}
#endif
	// if we decide to hide the window, we don't want docking to show externalized windows
	if (!_showWindow) {
		ImGuiPlatformIO &platform_io = ImGui::GetPlatformIO();
		platform_io.Platform_ShowWindow = ImGui_ImplSDL3_NoShowWindow;
	}

	return state;
}

void IMGUIApp::setColorTheme() {
	// reset to default
	ImGuiStyle &style = ImGui::GetStyle();
	style = ImGuiStyle();
	style.TreeLinesFlags = ImGuiTreeNodeFlags_DrawLinesFull;
	style.FontSizeBase = _uiFontSize->floatVal();

	bool applyDefaultRounding = true;
	switch (_uistyle->intVal()) {
	case ImGui::StyleCorporateGrey:
		ImGui::StyleColorsCorporateGrey();
		break;
	case ImGui::StyleDark:
		ImGui::StyleColorsDark();
		break;
	case ImGui::StyleLight:
		ImGui::StyleColorsLight();
		break;
	case ImGui::StyleClassic:
		ImGui::StyleColorsClassic();
		break;
	case ImGui::StyleDarkPastel:
		ImGui::StyleColorsDarkPastel();
		applyDefaultRounding = false;
		break;
	case ImGui::StyleRoseQuartz:
		ImGui::StyleColorsRoseQuartz();
		applyDefaultRounding = false;
		break;
	case ImGui::StyleGruvboxHard:
		ImGui::StyleColorsGruvboxHard();
		applyDefaultRounding = false;
		break;
	case ImGui::StyleDracula:
		ImGui::StyleColorsDracula();
		applyDefaultRounding = false;
		break;
	default:
		_uistyle->setVal(ImGui::StyleCorporateGrey);
		ImGui::StyleColorsCorporateGrey();
		break;
	}

	if (applyDefaultRounding) {
		style.FrameRounding = 2.0f;
		style.ChildRounding = 4.0f;
		style.WindowRounding = 6.0f;
	}

	if (ImGui::GetIO().ConfigFlags & ImGuiConfigFlags_ViewportsEnable) {
		style.WindowRounding = 0.0f;
		style.Colors[ImGuiCol_WindowBg].w = 1.0f;
	}

	ImGui::StyleColorsNeoSequencer();
	ImGui::StyleImGuizmo();
	ImGui::StyleApplySpacing();

	const float mainScale = SDL_GetDisplayContentScale(SDL_GetPrimaryDisplay());
	style.ScaleAllSizes(mainScale);
	style.FontScaleDpi = mainScale;
}

const math::Vec4f &IMGUIApp::color(style::StyleColor color) {
	const int style = _uistyle->intVal();
	switch (color) {
	case style::ColorAxisX:
		if (style == ImGui::StyleLight) {
			return color::LightRed();
		}
		return color::DarkRed();
	case style::ColorAxisY:
		if (style == ImGui::StyleLight) {
			return color::LightGreen();
		}
		return color::DarkGreen();
	case style::ColorAxisZ:
		if (style == ImGui::StyleLight) {
			return color::LightBlue();
		}
		return color::DarkBlue();
	case style::ColorLockedNode:
		return color::Red();
	case style::ColorInactiveNode:
		return color::Gray();
	case style::ColorSliceRegion:
	case style::ColorGridBorder:
		if (style == ImGui::StyleLight) {
			return color::DarkGray();
		}
		return color::White();
	case style::ColorReferenceNode:
		return color::LightGreen();
	case style::ColorHighlightArea: {
		static const math::Vec4f c = color::alpha(color::Green(), 0.2f);
		return c;
	}
	case style::ColorUVEditor: {
		if (style == ImGui::StyleLight || style == ImGui::StyleClassic) {
			return color::DarkRed();
		}
		return color::LightRed();
	}
	case style::ColorGroupNode:
		return color::LightYellow();
	case style::ColorActiveNode:
		if (style == ImGui::StyleLight || style == ImGui::StyleClassic) {
			return color::DarkGreen();
		}
		return color::White();
	case style::ColorBone:
		return color::LightGray();
	case style::ColorActiveBrush:
		if (style == ImGui::StyleLight) {
			return color::Green();
		}
		return color::DarkGreen();
	case style::ColorChatSystem:
		if (style == ImGui::StyleLight) {
			return color::DarkGray();
		}
		return color::Gray();
	case style::ColorChatSender:
		if (style == ImGui::StyleLight) {
			return color::DarkBlue();
		}
		return color::LightBlue();
	case style::ColorWarningText:
		return color::LightRed();
	case style::ColorBrushGizmoLine:
		if (style == ImGui::StyleLight) {
			return color::Orange();
		}
		return color::Yellow();
	case style::ColorBrushGizmoPolygon: {
		static const math::Vec4f c(1.0f, 1.0f, 1.0f, 0.1f);
		return c;
	}
	case style::ColorAddNodeFaceHighlight: {
		static const math::Vec4f c = color::alpha(color::Green(), 0.45f);
		return c;
	}
	case style::ColorOSMGlobeOutline: {
		static const math::Vec4f c(144.0f / 255.0f, 158.0f / 255.0f, 170.0f / 255.0f, 1.0f);
		return c;
	}
	case style::ColorOSMCenterPin: {
		static const math::Vec4f c(242.0f / 255.0f, 122.0f / 255.0f, 79.0f / 255.0f, 1.0f);
		return c;
	}
	case style::ColorOSMMapBackground: {
		static const math::Vec4f c(202.0f / 255.0f, 196.0f / 255.0f, 177.0f / 255.0f, 1.0f);
		return c;
	}
	case style::ColorOSMSelectionOutline: {
		static const math::Vec4f c(20.0f / 255.0f, 28.0f / 255.0f, 38.0f / 255.0f, 1.0f);
		return c;
	}
	case style::ColorOSMSelectionHighlight:
		return color::White();
	case style::ColorAddNodePreview: {
		static const math::Vec4f c = color::alpha(color::LightGreen(), 0.85f);
		return c;
	}
	}
	return color::White();
}

void IMGUIApp::beforeUI() {
}

void IMGUIApp::renderBindingsDialog() {
	_bindingsDialog.render(_showBindingsDialog, _keybindingHandler, _keyboardLayout,
						   _uiKeyMaps, _uiKeyMap, _resetKeybindings, _lastExecutedCommand);
}

void IMGUIApp::closeTransientDialogs() {
	_showBindingsDialog = false;
	_showTexturesDialog = false;
	_showCvarDialog = false;
	_showFPSDialog = false;
	_showCommandDialog = false;
	_showFileDialog = false;
	_bindingsDialog.reset();
	_commandPalette.reset();
}

void IMGUIApp::renderFPSDialog() {
	if (ImGui::Begin(_("FPS"), &_showFPSDialog)) {
		static bool paused = false;
		ImGui::Checkbox(_("Pause"), &paused);

		auto getter = [](int idx, void *data) {
			IMGUIApp *app = (IMGUIApp *)data;
			return ImPlotPoint(idx, app->_fpsData[idx]);
		};

		if (ImPlot::BeginPlot("##fpsplot", ImVec2(-1, 300), ImPlotFlags_NoMenus | ImPlotFlags_Crosshairs)) {
			ImPlot::SetupAxis(ImAxis_X1, nullptr, ImPlotAxisFlags_NoLabel | ImPlotAxisFlags_NoTickLabels);
			ImPlot::SetupAxis(ImAxis_Y1, _("FPS"));
			if (!paused) {
				// Auto-fit to show latest data
				const int dataSize = (int)_fpsData.size();
				const int startIdx = dataSize > 100 ? dataSize - 100 : 0;
				ImPlot::SetupAxisLimits(ImAxis_X1, startIdx, (double)dataSize, ImGuiCond_Always);
			}
			ImPlot::SetupAxisLimits(ImAxis_Y1, 0, 200, ImGuiCond_Once);
			ImPlot::SetupAxisFormat(ImAxis_Y1, "%.0f");
			ImPlot::PlotLineG(_("FPS"), getter, this, (int)_fpsData.size());
			ImPlot::EndPlot();
		}
	}
	ImGui::End();
}

void IMGUIApp::renderCvarDialog() {
	if (ImGui::Begin(_("Configuration variables"), &_showCvarDialog, ImGuiWindowFlags_AlwaysAutoResize)) {
		static const uint32_t TableFlags = ImGuiTableFlags_Reorderable | ImGuiTableFlags_Resizable |
										   ImGuiTableFlags_Hideable | ImGuiTableFlags_BordersInner |
										   ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY;
		const ImVec2 outerSize(ImGui::Height(80.0f), ImGui::Height(25.0f));
		if (ImGui::BeginTable("##cvars", 4, TableFlags, outerSize)) {
			ImGui::TableSetupColumn(_("Name"), ImGuiTableColumnFlags_WidthFixed);
			ImGui::TableSetupColumn(_("Value"), ImGuiTableColumnFlags_WidthStretch);
			ImGui::TableSetupColumn("##reset", ImGuiTableFlags_SizingFixedFit);
			ImGui::TableSetupColumn(_("Description"), ImGuiTableColumnFlags_WidthStretch);
			ImGui::TableSetupScrollFreeze(0, 1);
			ImGui::TableHeadersRow();

			core::DynamicArray<core::Var*> vars;
			vars.reserve(core::Var::size());
			core::Var::visit([&](const core::VarPtr &var) {
				vars.push_back(var.get());
			});

			// apply filtering
			core::DynamicArray<core::Var*> filteredVars;
			if (_cvarFilter.size() >= 2u) {
				for (core::Var *var : vars) {
					const bool matchName = core::string::icontains(var->name(), _cvarFilter);
					const bool matchTitle = core::string::icontains(_(var->title().c_str()), _cvarFilter);
					const bool matchDescription = core::string::icontains(_(var->description().c_str()), _cvarFilter);
					if (matchName || matchTitle || matchDescription) {
						filteredVars.push_back(var);
					}
				}
			} else {
				filteredVars = vars;
			}

			// use clipper for efficient rendering of only visible items
			ImGuiListClipper clipper;
			clipper.Begin((int)filteredVars.size());
			while (clipper.Step()) {
				for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++) {
					core::Var *var = filteredVars[i];
					ImGui::TableNextColumn();
					ImGui::TextUnformatted(var->name().c_str());
					ImGui::TableNextColumn();
					const bool readOnly = var->getFlags() & core::CV_READONLY;
					ImGui::BeginDisabled(readOnly);
					const core::String type = "##" + var->name();
					if (var->type() == core::VarType::Boolean) {
						ImGui::CheckboxVar(var->name().c_str());
					} else if (var->type() == core::VarType::Enum && !var->validValues().empty()) {
						ImGui::ComboVar(var->name().c_str());
					} else if (var->type() == core::VarType::Int) {
						ImGui::InputVarInt(var->name().c_str());
					} else if (var->type() == core::VarType::Float) {
						ImGui::InputVarFloat(var->name().c_str());
					} else if (var->type() == core::VarType::Path) {
						ImGui::InputFileVar(var->name().c_str(), nullptr);
					} else if (var->type() == core::VarType::Directory) {
						ImGui::InputFolderVar(var->name().c_str());
					} else {
						int flags = 0;
						const bool secret = (var->getFlags() & core::CV_SECRET) != 0;
						if (secret) {
							flags |= ImGuiInputTextFlags_Password;
						}
						ImGui::InputVarString(var->name().c_str(), flags);
					}
					ImGui::EndDisabled();
					ImGui::TableNextColumn();
					if (!readOnly) {
						ScopedID id(var->name());
						if (ImGui::Button(_("Reset"))) {
							var->reset();
						}
						ImGui::TooltipTextUnformatted(_("Reset to default value"));
					}
					ImGui::TableNextColumn();
					ImGui::TextUnformatted(var->description().c_str());
				}
			}
			ImGui::EndTable();
		}
		ImGui::InputText(_("Filter"), &_cvarFilter);
		ImGui::SameLine();
		if (ImGui::IconButton(ICON_LC_X, _("Close"))) {
			_showCvarDialog = false;
		}
	}
	ImGui::End();
}

void IMGUIApp::renderCommandDialog() {
	if (ImGui::Begin(_("Commands"), &_showCommandDialog, ImGuiWindowFlags_AlwaysAutoResize)) {
		static const uint32_t TableFlags = ImGuiTableFlags_Reorderable | ImGuiTableFlags_Resizable |
										   ImGuiTableFlags_Hideable | ImGuiTableFlags_BordersInner |
										   ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY;
		const ImVec2 outerSize(0.0f, ImGui::Height(25.0f));
		if (ImGui::BeginTable("##commands", 2, TableFlags, outerSize)) {
			ImGui::TableSetupColumn(_("Name"), ImGuiTableColumnFlags_WidthFixed);
			ImGui::TableSetupColumn(_("Description"), ImGuiTableColumnFlags_WidthStretch);
			ImGui::TableSetupScrollFreeze(0, 1);
			ImGui::TableHeadersRow();

			command::Command::visitSorted([](const command::Command &cmd) {
				ImGui::TableNextColumn();
				ImGui::TextUnformatted(cmd.name().c_str());
				ImGui::TableNextColumn();
				ImGui::TextUnformatted(cmd.help().c_str());
			});
			ImGui::EndTable();
		}
		if (ImGui::IconButton(ICON_LC_X, _("Close"))) {
			_showCommandDialog = false;
		}
	}
	ImGui::End();
}

void IMGUIApp::renderTexturesDialog() {
	if (ImGui::Begin(_("Textures"), &_showTexturesDialog)) {
		const core::DynamicSet<video::Id> &textures = video::textures();
		const ImVec2 size(512, 512);
		int textureCnt = 0;
		for (const auto &e : textures) {
			ImGui::Image(e->first, size, ImVec2(), ImVec2(1, 1), ImVec4(1, 1, 1, 1), ImVec4(1, 1, 1, 1));
			// TODO GL_INVALID_OPERATION error generated. Target doesn't match the texture's target.
			++textureCnt;
			if (textureCnt % 2) {
				ImGui::SameLine();
			}
		}
	}
	ImGui::End();
}

static void localizeRegisterEntry(ImGuiLocKey key, const char* text) {
	const ImGuiLocEntry entry{key, text};
	ImGui::LocalizeRegisterEntries(&entry, 1);
}

void IMGUIApp::loadLastOpenedFiles(const core::String &string) {
	core::DynamicArray<core::String> tokens;
	core::string::splitString(string, tokens, ";");
	_lastOpenedFilesRingBuffer.clear();
	for (const core::String &s : tokens) {
		if (s.empty()) {
			continue;
		}
		_lastOpenedFilesRingBuffer.push_back(s);
	}
}

void IMGUIApp::addLastOpenedFile(const core::String &file) {
	if (file.empty()) {
		return;
	}
	for (const core::String &s : _lastOpenedFilesRingBuffer) {
		if (s == file) {
			return;
		}
	}
	_lastOpenedFilesRingBuffer.push_back(file);
	core::String str;
	for (const core::String &s : _lastOpenedFilesRingBuffer) {
		if (!str.empty()) {
			str.append(";");
		}
		str.append(s);
	}
	_lastOpenedFiles->setVal(str);
}

void IMGUIApp::lastOpenedMenu(const char *loadCommand) {
	if (ImGui::BeginIconMenu(ICON_LC_FILE_STACK, _("Recently opened"))) {
		int recentlyOpened = 0;
		for (const core::String &f : lastOpenedFiles()) {
			if (f.empty()) {
				break;
			}
			const core::String &item = core::String::format("%s##%i", f.c_str(), recentlyOpened);
			if (ImGui::MenuItem(item.c_str())) {
				// TODO: this doesn't show the file dialog options
				command::executeCommands(core::String::format("%s \"%s\"", loadCommand, f.c_str()), &_lastExecutedCommand);
			}
			++recentlyOpened;
		}
		ImGui::EndMenu();
	}
}

app::AppState IMGUIApp::onRunning() {
	core_trace_scoped(IMGUIAppOnRunning);
	app::AppState state = Super::onRunning();

	if (state != app::AppState::Running) {
		return state;
	}
	video::clear(video::ClearFlag::Color);
	_fpsData.push_back(_fps);

	_console.update(_deltaFrameSeconds);

	if (_lastOpenedFile->isDirty()) {
		addLastOpenedFile(_lastOpenedFile->strVal());
		_lastOpenedFile->markClean();
	}

	if (_lastOpenedFiles->isDirty()) {
		loadLastOpenedFiles(_lastOpenedFiles->strVal());
		_lastOpenedFiles->markClean();
	}

	if (_uiKeyMap->isDirty() || _resetKeybindings) {
		_keybindingHandler.clear();
		loadKeymap(_uiKeyMap->intVal());
		_uiKeyMap->markClean();
		_resetKeybindings = false;
	}

	if (_languageVar->isDirty()) {
		// IMPORTANT: ###xxx suffixes must be same in ALL languages to allow for automation.
		localizeRegisterEntry(ImGuiLocKey_TableSizeOne, _("Size column to fit###SizeOne"));
		localizeRegisterEntry(ImGuiLocKey_TableSizeAllFit, _("Size all columns to fit###SizeAll"));
		localizeRegisterEntry(ImGuiLocKey_TableSizeAllDefault, _("Size all columns to default###SizeAll"));
		localizeRegisterEntry(ImGuiLocKey_TableReset, _("Reset###Reset"));
		localizeRegisterEntry(ImGuiLocKey_TableResetOrder, _("Reset order###ResetOrder"));
		localizeRegisterEntry(ImGuiLocKey_TableResetVisibility, _("Reset visibility###ResetVisibility"));
		localizeRegisterEntry(ImGuiLocKey_TableResetSizing, _("Reset sizing###ResetSizing"));
		localizeRegisterEntry(ImGuiLocKey_WindowingMainMenuBar, _("(Main menu bar)"));
		localizeRegisterEntry(ImGuiLocKey_WindowingPopup, _("(Popup)"));
		localizeRegisterEntry(ImGuiLocKey_WindowingUntitled, _("(Untitled)"));
		localizeRegisterEntry(ImGuiLocKey_OpenLink_s, _("Open '%s'"));
		localizeRegisterEntry(ImGuiLocKey_CopyLink, _("Copy Link###CopyLink"));
		localizeRegisterEntry(ImGuiLocKey_DockingHideTabBar, _("Hide tab bar###HideTabBar"));
		localizeRegisterEntry(ImGuiLocKey_DockingHoldShiftToDock, _("Hold SHIFT to enable Docking window."));
		localizeRegisterEntry(ImGuiLocKey_DockingDragToUndockOrMoveNode,
							  _("Click and drag to move or undock whole node."));
		static_assert(ImGuiLocKey_COUNT == 16, "Please update ImGui translations");
	}

	if (_uistyle->isDirty()) {
		setColorTheme();
		_uistyle->markClean();
	}

	const float dpiScale = ImGui::GetStyle().FontScaleDpi;
	const bool reloadFonts = _languageVar->isDirty() || _uiFontSize->isDirty() || math::abs(dpiScale - _dpiScale) > 0.001f;
	if (reloadFonts) {
		loadFonts();
		_dpiScale = dpiScale;
		_uiFontSize->markClean();
		_languageVar->markClean();
	}

	// if the monitor list is empty we currently don't have any monitor available (e.g. switched off)
	// in the case we don't want imgui to trigger an error
	if (ImGui::GetPlatformIO().Monitors.empty()) {
		return app::AppState::Running;
	}

	{
		core_trace_scoped(IMGUIAppBeforeUI);
		beforeUI();
	}

#ifdef USE_VK_RENDERER
	if (video::isVulkanRenderer()) {
		ImGui_ImplVulkan_NewFrame();
	}
#endif
#ifdef USE_GL_RENDERER
	if (!video::isVulkanRenderer()) {
		ImGui_ImplOpenGL3_NewFrame();
	}
#endif
	ImGui_ImplSDL3_NewFrame();
	beginImGuiFrame();

	const bool renderUI = _renderUI->boolVal();
	if (renderUI) {
		core_trace_scoped(IMGUIAppOnRenderUI);
		ScopedStyle fontSize;
		fontSize.pushFontSize(_uiFontSize->floatVal());
		if (reloadFonts || ImGui::GetFrameCount() == 1) {
			ImFontBaked *font = ImGui::GetFontBaked();
			for (ImWchar c = 32; c < 127; ++c) {
				font->FindGlyph(c);
			}
		}
		onRenderUI();
		if (_showConsole) {
			_console.render(_lastExecutedCommand);
		}

#ifdef IMGUI_ENABLE_TEST_ENGINE
		if (_showWindow && _showTestEngine) {
			ImGuiTestEngine_ShowTestEngineWindows(_imguiTestEngine, nullptr);
		}
#endif

		if (_closeModalPopup) {
			if (ImGui::GetTopMostPopupModal() != nullptr) {
				GImGui->OpenPopupStack.resize(GImGui->OpenPopupStack.size() - 1);
			}
			_closeModalPopup = false;
		}

		if (_showTexturesDialog) {
			renderTexturesDialog();
		}

		if (_showCommandDialog) {
			renderCommandDialog();
		}

		_commandPalette.render(_lastExecutedCommand, _console);

		if (_showCvarDialog) {
			renderCvarDialog();
		}

		if (_showFPSDialog) {
			renderFPSDialog();
		}

		if (_showBindingsDialog) {
			renderBindingsDialog();
		}

		bool showMetrics = _showMetrics->boolVal();
		if (showMetrics) {
			ImGui::ShowMetricsWindow(&showMetrics);
			if (!showMetrics) {
				_showMetrics->setVal("false");
			}
		}
		_console.renderNotifications();

		core::String buf;
		const io::FormatDescription *formatDesc = nullptr;
		if (_fileDialog.showFileDialog(_fileDialogOptions, buf, _fileDialogMode, &formatDesc, _showFileDialog)) {
			if (buf[0] != '\0') {
				_fileDialogCallback(buf, formatDesc);
				if (_fileDialogMode == video::OpenFileMode::Save) {
					io::Filesystem::sysOfferDownload(buf);
				}
			}
			_showFileDialog = false;
		}

		if (ImGui::IsWindowHovered(ImGuiHoveredFlags_AnyWindow)) {
			core::setBindingContext(core::BindingContext::UI);
		} else {
			core::setBindingContext(core::BindingContext::All);
		}
	} else {
		core::setBindingContext(core::BindingContext::All);
	}

	ImGui::EndFrame();
#ifdef __EMSCRIPTEN__
	const ImGuiContext &context = *ImGui::GetCurrentContext();
	const ImGuiInputTextState &field = context.InputTextState;
	webTextInput(context.PlatformImeData.WantVisible ? field.ID : 0, field.Flags & ImGuiInputTextFlags_CharsDecimal,
				 field.Flags & ImGuiInputTextFlags_Password);
#endif
#ifdef __ANDROID__
	if (_window != nullptr && ImGui::GetCurrentContext() != nullptr) {
		const ImGuiPlatformImeData &ime = ImGui::GetCurrentContext()->PlatformImeData;
		if (!ime.WantTextInput && !ime.WantVisible && SDL_TextInputActive(_window)) {
			SDL_StopTextInput(_window);
		}
	}
#endif
	ImGui::Render();

#ifdef USE_VK_RENDERER
	if (video::isVulkanRenderer()) {
		video::nextSubpass();
		VkCommandBuffer cmd = (VkCommandBuffer)video::getVulkanCommandBuffer();
		if (cmd != VK_NULL_HANDLE) {
			ImGui_ImplVulkan_RenderDrawData(ImGui::GetDrawData(), cmd);
		}
	}
#endif
#ifdef USE_GL_RENDERER
	if (!video::isVulkanRenderer()) {
		ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
	}
#endif

	// Update and Render additional Platform Windows
	if (ImGui::GetIO().ConfigFlags & ImGuiConfigFlags_ViewportsEnable) {
		ImGui::UpdatePlatformWindows();
#ifdef USE_GL_RENDERER
		if (!video::isVulkanRenderer()) {
			// SDL creates secondary GL contexts with the default lower-left clip origin.
			ImGui_ImplOpenGL3_SetClipOrigin(GL_LOWER_LEFT);
		}
#endif
		ImGui::RenderPlatformWindowsDefault();
		video::activateContext(_window, _rendererContext);
#ifdef USE_GL_RENDERER
		if (!video::isVulkanRenderer()) {
			ImGui_ImplOpenGL3_SetClipOrigin(video::clipOriginLowerLeft() ? GL_LOWER_LEFT : GL_UPPER_LEFT);
		}
#endif
	}

#ifdef IMGUI_ENABLE_TEST_ENGINE
	ImGuiTestEngine_PostSwap(_imguiTestEngine);
#endif

	video::scissor(0, 0, _frameBufferDimension.x, _frameBufferDimension.y);

#ifdef IMGUI_ENABLE_TEST_ENGINE
	// Headless runs always execute the suite. A visible window runs it only when asked, so the
	// editor stays usable and the test engine window can show the results.
	if (!_showWindow || hasArg("--imgui_test_filter") || hasArg("--imgui_list_tests")) {
		// delay the execution of the tests a few frames to allow all tests to be registered by the app
		if (_startedFromCommandlineFrameDelay > 0) {
			_startedFromCommandlineFrameDelay--;
		}
		if (_startedFromCommandlineFrameDelay == 0) {
			if (hasArg("--imgui_list_tests")) {
				ImVector<ImGuiTest*> testList;
				ImGuiTestEngine_GetTestList(_imguiTestEngine, &testList);
				for (int i = 0; i < testList.size(); i++) {
					ImGuiTest* test = testList[i];
					Log::info("- category: %s, name: %s", test->Category, test->Name);
				}
				requestQuit();
				return app::AppState::Running;
			}
			core::String filter = getArgVal("--imgui_test_filter");
			if (filter.empty()) {
				filter = core::getVar(cfg::UITestFilter)->strVal();
			}
			ImGuiTestEngine_QueueTests(_imguiTestEngine, ImGuiTestGroup_Tests, filter.c_str(), ImGuiTestRunFlags_RunFromCommandLine);
			_startedFromCommandlineFrameDelay--;
		}

		if (_startedFromCommandlineFrameDelay == -1) {
			if (ImGuiTestEngine_IsTestQueueEmpty(_imguiTestEngine)) {
				int testedCnt = 0;
				int successCnt = 0;
				core::String testresults = _appname + "-ui-tests.xml";
				ImGuiTestEngine_ExportEx(_imguiTestEngine, ImGuiTestEngineExportFormat_JUnitXml, testresults.c_str());
				ImGuiTestEngineResultSummary summary;
				ImGuiTestEngine_GetResultSummary(_imguiTestEngine, &summary);
				testedCnt = summary.CountTested;
				successCnt = summary.CountSuccess;
				if (successCnt != testedCnt) {
					_exitCode = 1;
				}
				Log::info("Test results: %i tested, %i success", summary.CountTested, summary.CountSuccess);
				if (!_showWindow || hasArg("--imgui_list_tests")) {
					requestQuit();
				}
				--_startedFromCommandlineFrameDelay;
			}
		}
	}
#endif

	return app::AppState::Running;
}

void IMGUIApp::loadKeymap(int keymap) {
	_keybindingHandler.registerBinding("escape", "ui_close", "ui");
	// F1 is the VS Code / Visual Studio shortcut for the command palette and avoids
	// MagicaVoxel's ctrl+shift+p (nodeduplicate) conflict.
	_keybindingHandler.registerBinding("f1", "ui_commandpalette", "all");
}

void IMGUIApp::languageOption() {
	core::String currentLanguage = _languageVar->strVal();
	if (ImGui::BeginCombo(_("Language"), _languageVar->strVal().c_str())) {
		const app::Languages &languages = _dictManager.getLanguages();
		app::Language currentLang = app::Language::fromEnv(currentLanguage);
		for (const auto &lang : languages) {
			bool isSelected = lang == currentLang;
			if (ImGui::Selectable(lang.str().c_str(), isSelected)) {
				_languageVar->setVal(lang.str());
				setLanguage(lang.str());
			}
			if (isSelected) {
				ImGui::SetItemDefaultFocus();
			}
		}
		ImGui::EndCombo();
	}
	ImGui::TooltipTextUnformatted(_("To change the language everywhere restart the application"));
}

bool IMGUIApp::keyMapOption() {
	if (_uiKeyMaps.empty()) {
		return false;
	}
	return ImGui::ComboVar(_uiKeyMap, _uiKeyMaps);
}

void IMGUIApp::colorReductionOptions() {
	const core::VarPtr &colorReduction = core::getVar(cfg::CoreColorReduction);
	if (ImGui::BeginCombo(_("Color reduction"), colorReduction->strVal().c_str(), ImGuiComboFlags_None)) {
		color::ColorReductionType type = color::toColorReductionType(colorReduction->strVal().c_str());
		for (int i = 0; i < (int)color::ColorReductionType::Max; ++i) {
			const bool selected = i == (int)type;
			const char *str = color::toColorReductionTypeString((color::ColorReductionType)i);
			if (ImGui::Selectable(str, selected)) {
				colorReduction->setVal(str);
			}
			if (selected) {
				ImGui::SetItemDefaultFocus();
			}
		}
		ImGui::EndCombo();
	}
	ImGui::TooltipTextUnformatted(
		_("The color reduction algorithm that is used when importing RGBA colors from images or rgba formats"));
}

app::AppState IMGUIApp::onCleanup() {
#ifdef IMGUI_ENABLE_TEST_ENGINE
	if (_imguiTestEngine != nullptr) {
		if (_imguiTestEngineStarted) {
			ImGuiTestEngine_Stop(_imguiTestEngine);
			_imguiTestEngineStarted = false;
		}
		_fileDialog.unregisterUITests(_imguiTestEngine);
	}
#endif
	shutdownRendererBackend();
	if (ImGui::GetCurrentContext() != nullptr) {
		ImPlot::DestroyContext();
		ImGui::DestroyPlatformWindows();
		ImGui::DestroyContext();
	}
#ifdef IMGUI_ENABLE_TEST_ENGINE
	if (_imguiTestEngine != nullptr) {
		ImGuiTestEngine_DestroyContext(_imguiTestEngine);
		_imguiTestEngine = nullptr;
	}
#endif
	_console.shutdown();
	return Super::onCleanup();
}

void IMGUIApp::fileDialog(const video::FileDialogSelectionCallback &callback, const video::FileDialogOptions &options,
						  video::OpenFileMode mode, const io::FormatDescription *formats,
						  const core::String &filename) {
	_showFileDialog = true;
	_fileDialogCallback = callback;
	_fileDialogOptions = options;
	_fileDialogMode = mode;
	_fileDialog.openDir(mode, formats, filename);
}

void IMGUIApp::addPanel(Panel *panel) {
	core_assert(panel != nullptr);
	_panels.push_back(panel);
}

void IMGUIApp::removePanel(Panel *panel) {
	auto iter = core::find(_panels.begin(), _panels.end(), panel);
	if (iter != _panels.end()) {
		_panels.erase(iter);
	}
}

Panel* IMGUIApp::findPanel(const core::String &title) {
	for (Panel *panel : _panels) {
		if (panel->_title == title) {
			return panel;
		}
	}
	return nullptr;
}

Panel* IMGUIApp::getPanel(const core::String &title) {
	Panel *panel = findPanel(title);
	if (panel == nullptr) {
		Log::error("Panel '%s' not found - available are:", title.c_str());
		for (Panel *p : _panels) {
			Log::error("- %s", p->_title.c_str());
		}
	}
	return panel;
}

} // namespace ui
