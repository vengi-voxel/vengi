/**
 * @file
 */

#include "WindowedApp.h"
#include "core/TraceScoped.h"
#include "Renderer.h"
#include "app/I18N.h"
#include "command/Command.h"
#include "core/Common.h"
#include "core/Log.h"
#include "core/Platform.h"
#include "core/Singleton.h"
#include "core/StringUtil.h"
#include "core/TimeProvider.h"
#include "core/Var.h"
#include "image/Image.h"
#include "io/Filesystem.h"
#include "io/FormatDescription.h"
#include "util/CustomButtonNames.h"
#include "util/KeybindingHandler.h"
#include "video/EventHandler.h"
#include "video/Trace.h"
#include "video/DeferredDestroy.h"
#include "video/UploadRing.h"
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_hints.h>
#include <SDL3/SDL_init.h>
#include <SDL3/SDL_mouse.h>
#include <SDL3/SDL_surface.h>
#include <SDL3/SDL_video.h>
#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#include <emscripten/html5.h>
#endif
#include "math/Vec2i.h"
#include "math/Vec2f.h"

#define sdlCheckError() checkSDLError(__FILE__, __LINE__, "UNKNOWN")

namespace video {

namespace {
inline void checkSDLError(const char *file, unsigned int line, const char *function) {
	const char *error = SDL_GetError();
	if (*error != '\0') {
		Log::error("%s (%s:%i => %s)", error, file, line, function);
		SDL_ClearError();
	} else {
		Log::error("unknown error (%s:%i => %s)", file, line, function);
	}
}
} // namespace

WindowedApp::WindowedApp(const io::FilesystemPtr& filesystem, const core::TimeProviderPtr& timeProvider, size_t threadPoolSize) :
		Super(filesystem, timeProvider, threadPoolSize), _frameBufferDimension(-1), _mouseRelativePos(-1) {
	_singleWindowMode = core::isWebPlatform() || core::isMobilePlatform();
	core::registerBindingContext("ui", core::BindingContext::UI);
	core::registerBindingContext("all", core::BindingContext::All);
}

WindowedApp::~WindowedApp() {
	core::resetBindingContexts();
}

void WindowedApp::onAfterRunning() {
	core_trace_scoped(WindowedAppAfterRunning);
	if (_pinchZoomKey != 0) {
		handleKeyRelease(_pinchZoomKey, 0);
		_pinchZoomKey = 0;
	}
	uploadRingEndFrame();
	video::endFrameStats();
	video::endFrame(_window);
	video_trace_frame_end();

	const double frameStartSeconds = _timeProvider->tickSeconds();
	const double frameCurrentSeconds = _timeProvider->nowSeconds();
	const double frameDeltaSeconds = frameCurrentSeconds - frameStartSeconds;
	_fps = 1.0 / frameDeltaSeconds;
}

bool WindowedApp::handleSDLEvent(SDL_Event &event) {
	switch (event.type) {
	case SDL_EVENT_QUIT:
		// continue to handle any other following event
		return true;
	case SDL_EVENT_WINDOW_RESIZED:
		// fallthrough
	case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED: {
		SDL_Window *window = SDL_GetWindowFromID(event.window.windowID);
		if (window == _window) {
			const int w = event.window.data1;
			const int h = event.window.data2;
			int frameBufferWidth, frameBufferHeight;
			SDL_GetWindowSizeInPixels(_window, &frameBufferWidth, &frameBufferHeight);
			_aspect = (float)frameBufferWidth / (float)frameBufferHeight;
			_frameBufferDimension = math::Vec2i(frameBufferWidth, frameBufferHeight);
			_windowDimension = math::Vec2i(w, h);
			const float scaleFactor = (float)_frameBufferDimension.x / (float)_windowDimension.x;
			video::resize(w, h, scaleFactor);
			video::viewport(0, 0, _frameBufferDimension.x, _frameBufferDimension.y);
		}
		break;
	}
	case SDL_EVENT_WINDOW_MOVED: {
		SDL_Window *window = SDL_GetWindowFromID(event.window.windowID);
		SDL_RaiseWindow(window);
		break;
	}
	default: {
		core_trace_scoped(WindowedAppEventHandler);
		const bool running = core::Singleton<video::EventHandler>::getInstance().handleEvent(event);
		if (!running) {
			return true;
		}
		break;
	}
	}
	return false;
}

bool WindowedApp::recreateContext() {
	uploadRingShutdown();
	deferredDestroyFlushAll();
	video_trace_shutdown();
	video::destroyContext(_rendererContext);
	_rendererContext = video::createContext(_window);
	if (!_rendererContext) {
		return false;
	}
	const float scale = (float)_frameBufferDimension.x / (float)core_max(1, _windowDimension.x);
	if (!video::init(_windowDimension.x, _windowDimension.y, scale)) {
		return false;
	}
	video::viewport(0, 0, _frameBufferDimension.x, _frameBufferDimension.y);
	video_trace_init();
	return true;
}

bool WindowedApp::tryRecoverDevice() {
	// A repeatable driver fault must not turn into a device creation loop.
	if (nowSeconds() >= _nextDeviceRecovery) {
		video::waitDeviceIdle();
		if (recoverDevice() && !video::rendererState().deviceLost) {
			_nextDeviceRecovery = nowSeconds() + 10.0;
			Log::info("Graphics device restored");
			return true;
		}
	}
	Log::error("Graphics device recovery failed or repeated too soon");
	_exitCode = 1;
	return false;
}

app::AppState WindowedApp::onRunning() {
	video_trace_scoped(Frame);
	core_trace_scoped(WindowedAppOnRunning);
	if (video::rendererState().deviceLost && !tryRecoverDevice()) {
		return app::AppState::Cleanup;
	}
	if (isPressed(util::button::CUSTOM_SDLK_MOUSE_WHEEL_UP)) {
		handleKeyRelease(util::button::CUSTOM_SDLK_MOUSE_WHEEL_UP, 0);
	}
	if (isPressed(util::button::CUSTOM_SDLK_MOUSE_WHEEL_DOWN)) {
		handleKeyRelease(util::button::CUSTOM_SDLK_MOUSE_WHEEL_DOWN, 0);
	}
	if (isPressed(util::button::CUSTOM_SDLK_MOUSE_WHEEL_LEFT)) {
		handleKeyRelease(util::button::CUSTOM_SDLK_MOUSE_WHEEL_LEFT, 0);
	}
	if (isPressed(util::button::CUSTOM_SDLK_MOUSE_WHEEL_RIGHT)) {
		handleKeyRelease(util::button::CUSTOM_SDLK_MOUSE_WHEEL_RIGHT, 0);
	}

	// ignore the state here
	Super::onRunning();

	SDL_GetRelativeMouseState(&_mouseRelativePos.x, &_mouseRelativePos.y);
	SDL_Event event;
	bool quit = false;
	// we are checking the non headless flag here because we assume that a headless windowed
	// application is trying to e.g. render off-screen but without hidden timeouts
	//
	// On emscripten, page visibilitychange maps to SDL_WINDOW_HIDDEN/SHOWN. Entering a
	// blocking SDL_WaitEvent loop here freezes the tab: the main loop never returns, so the
	// browser cannot deliver the SHOWN event that would exit the wait (github issue #244).
	// Background tabs are already throttled via requestAnimationFrame.
	if (!core::isWebPlatform() && _powerSaveMode && _showWindow) {
		bool windowIsHidden = SDL_GetWindowFlags(_window) & (SDL_WINDOW_HIDDEN | SDL_WINDOW_MINIMIZED);
		while (windowIsHidden) {
			if (SDL_WaitEvent(&event)) {
				quit = handleSDLEvent(event);
				windowIsHidden = SDL_GetWindowFlags(_window) & (SDL_WINDOW_HIDDEN | SDL_WINDOW_MINIMIZED);
			}
		}
	}
	while (SDL_PollEvent(&event)) {
		quit |= handleSDLEvent(event);
	}

	if (quit) {
		Log::debug("Quitting the application");
		requestQuit();
		return app::AppState::Running;
	}

	core_trace_scoped(WindowedAppStartFrame);
	video::startFrame(_window, _rendererContext);
	if (video::rendererState().deviceLost) {
		if (!tryRecoverDevice()) {
			return app::AppState::Cleanup;
		}
		video::startFrame(_window, _rendererContext);
		if (video::rendererState().deviceLost) {
			_exitCode = 1;
			return app::AppState::Cleanup;
		}
	}

	return app::AppState::Running;
}

void WindowedApp::onWindowClose(void *windowHandle) {
	// if the main window is going to get closed, quit the application
	if (_window == windowHandle) {
		requestQuit();
	}
}

float WindowedApp::windowDisplayScale() const {
	return SDL_GetWindowDisplayScale(_window);
}

// https://stackoverflow.com/questions/25207077/how-to-detect-if-os-x-is-in-dark-mode
// https://wiki.archlinux.org/title/Dark_mode_switching#gsettings
bool WindowedApp::isDarkMode() const {
	const SDL_SystemTheme theme = SDL_GetSystemTheme();
	return theme == SDL_SYSTEM_THEME_DARK || theme == SDL_SYSTEM_THEME_UNKNOWN;
}

bool WindowedApp::onKeyRelease(void *windowHandle, int32_t key, int16_t modifier) {
	return handleKeyRelease(key, modifier);
}

bool WindowedApp::handleKeyRelease(int32_t key, int16_t /*modifier*/) {
	// don't use modifier here - this is the modifier that was released. But
	// we need the currently pressed modifier mask
	return _keybindingHandler.execute(key, SDL_GetModState(), false, nowSeconds());
}

bool WindowedApp::handleKeyPress(int32_t key, int16_t modifier, uint16_t count) {
	return _keybindingHandler.execute(key, modifier, true, nowSeconds(), count);
}

bool WindowedApp::onMouseWheel(void *windowHandle, float x, float y, int32_t mouseId) {
	int32_t key;
	if (y < 0.0f)
		key = util::button::CUSTOM_SDLK_MOUSE_WHEEL_UP;
	else if (y > 0.0f)
		key = util::button::CUSTOM_SDLK_MOUSE_WHEEL_DOWN;
	else if (x < 0.0f)
		key = util::button::CUSTOM_SDLK_MOUSE_WHEEL_LEFT;
	else if (x > 0.0f)
		key = util::button::CUSTOM_SDLK_MOUSE_WHEEL_RIGHT;
	else
		return false;
	const int16_t mod = SDL_GetModState();
	if (handleKeyPress(key, mod)) {
		return true;
	}
	return false;
}

void WindowedApp::onMouseButtonPress(void *windowHandle, int32_t x, int32_t y, uint8_t button, uint8_t clicks, int32_t mouseId) {
	handleKeyPress(CUSTOM_SDL_KEYCODE(button), SDL_GetModState(), clicks);
}

void WindowedApp::onMouseButtonRelease(void *windowHandle, int32_t x, int32_t y, uint8_t button, int32_t mouseId) {
	handleKeyRelease(CUSTOM_SDL_KEYCODE(button), SDL_GetModState());
}

int WindowedApp::activeTouchCount() const {
	int count = 0;
	for (const TouchPoint &point : _touchPoints) {
		if (point.active) {
			++count;
		}
	}
	return count;
}

WindowedApp::TouchPoint *WindowedApp::findTouchPoint(int64_t finger) {
	for (TouchPoint &point : _touchPoints) {
		if (point.active && point.id == finger) {
			return &point;
		}
	}
	return nullptr;
}

WindowedApp::TouchPoint *WindowedApp::addTouchPoint(int64_t finger, float x, float y) {
	if (TouchPoint *existing = findTouchPoint(finger)) {
		existing->x = x;
		existing->y = y;
		return existing;
	}
	for (TouchPoint &point : _touchPoints) {
		if (point.active) {
			continue;
		}
		point.id = finger;
		point.x = point.originX = x;
		point.y = point.originY = y;
		point.active = true;
		return &point;
	}
	return nullptr;
}

void WindowedApp::touchToPixels(float nx, float ny, float &px, float &py) const {
	float width = (float)_windowDimension.x;
	float height = (float)_windowDimension.y;
	if ((width <= 1.0f || height <= 1.0f) && _window != nullptr) {
		int iw = 0;
		int ih = 0;
		SDL_GetWindowSize(_window, &iw, &ih);
		width = (float)iw;
		height = (float)ih;
	}
	px = nx * width;
	py = ny * height;
}

float WindowedApp::touchTravelPx(const TouchPoint &point) const {
	float x0 = 0.0f;
	float y0 = 0.0f;
	float x1 = 0.0f;
	float y1 = 0.0f;
	touchToPixels(point.originX, point.originY, x0, y0);
	touchToPixels(point.x, point.y, x1, y1);
	return math::length(math::Vec2f(x1 - x0, y1 - y0));
}

bool WindowedApp::pinchSpanPx(float &distance) const {
	const TouchPoint *first = nullptr;
	const TouchPoint *second = nullptr;
	for (const TouchPoint &point : _touchPoints) {
		if (!point.active) {
			continue;
		}
		if (first == nullptr) {
			first = &point;
		} else {
			second = &point;
			break;
		}
	}
	if (first == nullptr || second == nullptr) {
		return false;
	}
	float x0 = 0.0f;
	float y0 = 0.0f;
	float x1 = 0.0f;
	float y1 = 0.0f;
	touchToPixels(first->x, first->y, x0, y0);
	touchToPixels(second->x, second->y, x1, y1);
	distance = math::length(math::Vec2f(x1 - x0, y1 - y0));
	return true;
}

void WindowedApp::releaseTouchGesture() {
	if (!_touchGesture) {
		return;
	}
	handleKeyRelease(util::button::CUSTOM_SDLK_TOUCH, 0);
	handleKeyRelease(util::button::CUSTOM_SDLK_TWO_FINGER, 0);
	_touchGesture = false;
	_pinchBaselinePx = -1.0f;
}

bool WindowedApp::onFingerPress(void *windowHandle, int64_t finger, float x, float y, float pressure, uint32_t timestamp) {
	(void)windowHandle;
	(void)pressure;
	(void)timestamp;
	if (addTouchPoint(finger, x, y) == nullptr) {
		return false;
	}
	if (activeTouchCount() >= 2) {
		handleKeyRelease(util::button::CUSTOM_SDLK_TOUCH, 0);
		handleKeyPress(util::button::CUSTOM_SDLK_TWO_FINGER, SDL_GetModState());
		_touchGesture = true;
		_pinchBaselinePx = -1.0f;
	}
	return true;
}

bool WindowedApp::onFingerRelease(void *windowHandle, int64_t finger, float x, float y, uint32_t timestamp) {
	(void)windowHandle;
	(void)timestamp;
	if (TouchPoint *point = findTouchPoint(finger)) {
		point->active = false;
		point->x = x;
		point->y = y;
	}
	const int remaining = activeTouchCount();
	if (remaining == 0) {
		releaseTouchGesture();
		return true;
	}
	if (remaining < 2) {
		handleKeyRelease(util::button::CUSTOM_SDLK_TWO_FINGER, 0);
		_pinchBaselinePx = -1.0f;
		_touchGesture = false;
		for (TouchPoint &point : _touchPoints) {
			if (!point.active) {
				continue;
			}
			point.originX = point.x;
			point.originY = point.y;
		}
	}
	return true;
}

void WindowedApp::onFingerMotion(void *windowHandle, int64_t finger, float x, float y, float dx, float dy, float pressure, uint32_t timestamp) {
	(void)windowHandle;
	(void)dx;
	(void)dy;
	(void)pressure;
	(void)timestamp;
	TouchPoint *point = findTouchPoint(finger);
	if (point == nullptr) {
		point = addTouchPoint(finger, x, y);
	}
	if (point == nullptr) {
		return;
	}
	point->x = x;
	point->y = y;

	const int count = activeTouchCount();
	if (count == 1) {
		// A short tap stays a left click. A drag is the one_finger_drag binding.
		if (!_touchGesture && touchTravelPx(*point) >= 12.0f) {
			handleKeyPress(util::button::CUSTOM_SDLK_TOUCH, SDL_GetModState());
			_touchGesture = true;
		}
		return;
	}
	if (count < 2) {
		return;
	}
	if (!_touchGesture) {
		handleKeyRelease(util::button::CUSTOM_SDLK_TOUCH, 0);
		handleKeyPress(util::button::CUSTOM_SDLK_TWO_FINGER, SDL_GetModState());
		_touchGesture = true;
	}
	float span = 0.0f;
	if (!pinchSpanPx(span)) {
		return;
	}
	if (_pinchBaselinePx < 0.0f) {
		_pinchBaselinePx = span;
		return;
	}
	const float delta = span - _pinchBaselinePx;
	if (math::abs(delta) < 40.0f) {
		return;
	}
	const int32_t zoomKey = delta > 0.0f ? util::button::CUSTOM_SDLK_MOUSE_WHEEL_UP : util::button::CUSTOM_SDLK_MOUSE_WHEEL_DOWN;
	if (_pinchZoomKey != 0 && _pinchZoomKey != zoomKey) {
		handleKeyRelease(_pinchZoomKey, 0);
	}
	handleKeyPress(zoomKey, SDL_GetModState());
	_pinchZoomKey = zoomKey;
	_pinchBaselinePx = span;
}

void WindowedApp::onPenAxis(void *windowHandle, uint32_t pen, float x, float y, PenAxis axis, float value) {
}

void WindowedApp::onPenDown(void *windowHandle, uint32_t pen, float x, float y, bool eraser) {
	handleKeyPress(eraser ? util::button::CUSTOM_SDLK_PEN_ERASER : util::button::CUSTOM_SDLK_PEN_TIP, SDL_GetModState());
}

void WindowedApp::onPenUp(void *windowHandle, uint32_t pen, float x, float y, bool eraser) {
	handleKeyRelease(eraser ? util::button::CUSTOM_SDLK_PEN_ERASER : util::button::CUSTOM_SDLK_PEN_TIP, SDL_GetModState());
}

void WindowedApp::onPenButtonDown(void *windowHandle, uint32_t pen, float x, float y, uint8_t button) {
	if (button >= 4) {
		return;
	}
	handleKeyPress(util::button::CUSTOM_SDLK_PEN_BUTTON0 + button, SDL_GetModState());
}

void WindowedApp::onPenButtonUp(void *windowHandle, uint32_t pen, float x, float y, uint8_t button) {
	if (button >= 4) {
		return;
	}
	handleKeyRelease(util::button::CUSTOM_SDLK_PEN_BUTTON0 + button, SDL_GetModState());
}

void WindowedApp::onPenProximityIn(void *windowHandle, uint32_t pen) {
}

void WindowedApp::onPenProximityOut(void *windowHandle, uint32_t pen) {
}

void WindowedApp::onPenMotion(void *windowHandle, uint32_t pen, float x, float y) {
}

bool WindowedApp::onKeyPress(void *windowHandle, int32_t key, int16_t modifier) {
	return handleKeyPress(key, modifier);
}

const core::String &WindowedApp::getKeyBindingsString(const char *cmd) const {
	return _keybindingHandler.getKeyBindingsString(cmd);
}

SDL_Window *WindowedApp::createWindow(int width, int height, int displayIndex, uint32_t flags) {
	const core::String windowName = fullAppname();
	SDL_PropertiesID props = SDL_CreateProperties();
	SDL_SetStringProperty(props, SDL_PROP_WINDOW_CREATE_TITLE_STRING, windowName.c_str());
	SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER, width);
	SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER, height);
	SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_FLAGS_NUMBER, flags);
	SDL_Window *window = SDL_CreateWindowWithProperties(props);
	SDL_DestroyProperties(props);
	return window;
}

bool WindowedApp::setWindowIcon(SDL_Window *window, const image::ImagePtr &icon) {
	if (window == nullptr || !icon || !icon->isLoaded()) {
		return false;
	}
	if (icon->components() != 4) {
		Log::debug("Window icon '%s' must be RGBA", icon->name().c_str());
		return false;
	}
	SDL_Surface *surface = SDL_CreateSurfaceFrom(icon->width(), icon->height(), SDL_PIXELFORMAT_RGBA32,
												 (void *)icon->data(), icon->width() * 4);
	if (surface == nullptr) {
		Log::debug("Failed to create window icon surface: %s", SDL_GetError());
		return false;
	}
	const bool ok = SDL_SetWindowIcon(window, surface);
	if (!ok) {
		Log::debug("Failed to set window icon: %s", SDL_GetError());
	}
	SDL_DestroySurface(surface);
	return ok;
}

void WindowedApp::setWindowIcon() {
	const core::String iconName = _appname + "-icon.png";
	const image::ImagePtr &icon = image::loadImage(iconName);
	if (!setWindowIcon(_window, icon)) {
		Log::debug("No window icon applied for '%s'", iconName.c_str());
	}
}

app::AppState WindowedApp::onInit() {
	app::AppState state = Super::onInit();
	if (state != app::AppState::Running) {
		return state;
	}

	if (!SDL_Init(SDL_INIT_VIDEO)) {
		sdlCheckError();
		return app::AppState::InitFailure;
	}

	if (!_keybindingHandler.init()) {
		Log::error("Failed to initialize the key binding handler");
		return app::AppState::InitFailure;
	}
	if (!_keybindingHandler.load(_keybindingsVersion)) {
		Log::debug("Failed to load the keybindings");
	}

	core::Singleton<video::EventHandler>::getInstance().registerObserver(this);

	const int displayIndex = 0;

	video::setup();

#ifdef __EMSCRIPTEN__
	// SDL 3.2.4 passes the default Emscripten window sentinel to strcmp.
	SDL_SetHint(SDL_HINT_EMSCRIPTEN_KEYBOARD_ELEMENT, "body");
#endif
#ifdef SDL_HINT_VIDEO_MINIMIZE_ON_FOCUS_LOSS
	SDL_SetHint(SDL_HINT_VIDEO_MINIMIZE_ON_FOCUS_LOSS, "0");
#endif
#ifdef SDL_HINT_MOUSE_DOUBLE_CLICK_TIME
	SDL_SetHint(SDL_HINT_MOUSE_DOUBLE_CLICK_TIME, "500");
#endif
#ifdef SDL_HINT_MOUSE_DOUBLE_CLICK_RADIUS
	SDL_SetHint(SDL_HINT_MOUSE_DOUBLE_CLICK_RADIUS, "32");
#endif
#ifdef SDL_HINT_MAC_CTRL_CLICK_EMULATE_RIGHT_CLICK
	SDL_SetHint(SDL_HINT_MAC_CTRL_CLICK_EMULATE_RIGHT_CLICK, "1");
#endif
#ifdef SDL_HINT_VIDEO_ALLOW_SCREENSAVER
	SDL_SetHint(SDL_HINT_VIDEO_ALLOW_SCREENSAVER, "1");
#endif
	if (core::isAndroidPlatform()) {
		SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");
	}
	// done in application.manifest.in
	// #ifdef SDL_HINT_WINDOWS_DPI_AWARENESS
	// 	SDL_SetHint(SDL_HINT_WINDOWS_DPI_AWARENESS, "permonitorv2");
	// #endif

	const bool vulkan = video::isVulkanRenderer();
	int flags = SDL_WINDOW_RESIZABLE | (vulkan ? SDL_WINDOW_VULKAN : SDL_WINDOW_OPENGL);
#ifdef __EMSCRIPTEN__
	// SDL otherwise exits fullscreen if the user entered it on the loading page.
	EmscriptenFullscreenChangeEvent fullscreen;
	if (emscripten_get_fullscreen_status(&fullscreen) == EMSCRIPTEN_RESULT_SUCCESS && fullscreen.isFullscreen) {
		flags |= SDL_WINDOW_FULLSCREEN;
	}
#endif
	if (!_showWindow) {
		flags |= SDL_WINDOW_HIDDEN;
	}
	int width = _windowWidth;
	int height = _windowHeight;
	if (_fullScreenApplication) {
		SDL_Rect displayBounds;
		SDL_DisplayID primaryDisplay = SDL_GetPrimaryDisplay();
		if (!SDL_GetDisplayUsableBounds(primaryDisplay, &displayBounds)) {
			Log::error("Failed to query usable display bounds at %i: %s", primaryDisplay, SDL_GetError());
		} else if (core::isMobilePlatform() || core::isWebPlatform()) {
			width = core_max(width, displayBounds.w);
			height = core_max(height, displayBounds.h);
		} else {
			// Leave room for decorations and avoid automatic maximization of large windows.
			width = displayBounds.w - displayBounds.w / 5;
			height = displayBounds.h - displayBounds.h / 5;
		}
	}
	const core::VarPtr &highDPI = core::getVar(cfg::ClientWindowHighDPI);
	if (highDPI->boolVal()) {
		flags |= SDL_WINDOW_HIGH_PIXEL_DENSITY;
		Log::debug("Enable high dpi support");
	} else {
		Log::debug("Disable high dpi support");
	}

	const int videoDrivers = SDL_GetNumVideoDrivers();
	for (int i = 0; i < videoDrivers; ++i) {
		Log::debug("available driver: %s", SDL_GetVideoDriver(i));
	}

	Log::debug("driver: %s", SDL_GetCurrentVideoDriver());

	_window = createWindow(width, height, displayIndex, flags);
	if (!_window && !vulkan) {
		Log::warn("Failed to create the OpenGL window, retrying without multisampling");
		SDL_GL_SetAttribute(SDL_GL_MULTISAMPLEBUFFERS, 0);
		SDL_GL_SetAttribute(SDL_GL_MULTISAMPLESAMPLES, 0);
		_window = createWindow(width, height, displayIndex, flags);
	}
	if (!_window) {
		sdlCheckError();
		return app::AppState::InitFailure;
	}

#ifdef __EMSCRIPTEN__
	if (flags & SDL_WINDOW_FULLSCREEN) {
		// SDL missed the page's resize event while the scene was downloading.
		EM_ASM(window.dispatchEvent(new Event("resize")));
	}
#endif
	if (_fullScreenApplication && core::isAndroidPlatform()) {
		// Fullscreen asks SDL to hide the status and navigation bars. The activity
		// stays the full display, so the UI does not need a safe-area inset.
		if (!SDL_SetWindowFullscreen(_window, true)) {
			Log::warn("Failed to enter fullscreen: %s", SDL_GetError());
		}
	}

	setWindowIcon();

	_rendererContext = video::createContext(_window);
	if (_rendererContext == nullptr) {
		sdlCheckError();
		return app::AppState::InitFailure;
	}

	// some platforms may override or hardcode the resolution - so
	// we have to query it here to get the actual resolution
	int frameBufferWidth, frameBufferHeight;
	SDL_GetWindowSizeInPixels(_window, &frameBufferWidth, &frameBufferHeight);
	_aspect = (float)frameBufferWidth / (float)frameBufferHeight;
	_frameBufferDimension = math::Vec2i(frameBufferWidth, frameBufferHeight);

	int windowWidth, windowHeight;
	SDL_GetWindowSize(_window, &windowWidth, &windowHeight);
	_windowDimension = math::Vec2i(windowWidth, windowHeight);

	Log::debug("resolution (%i:%i) (pixel)", _frameBufferDimension.x, _frameBufferDimension.y);
	Log::debug("resolution (%i:%i) (screen)", _windowDimension.x, _windowDimension.y);

	const float scaleFactor = (float)_frameBufferDimension.x / (float)_windowDimension.x;
	if (!video::init(_windowDimension.x, _windowDimension.y, scaleFactor)) {
		return app::AppState::InitFailure;
	}
	video::viewport(0, 0, _frameBufferDimension.x, _frameBufferDimension.y);
	_keyboardLayout = video::detectKeyboardLayout();

	video_trace_init();

	return state;
}

app::AppState WindowedApp::onConstruct() {
	app::AppState state = Super::onConstruct();
	const core::VarDef clientMultiSampleBuffers(cfg::ClientMultiSampleBuffers, 0, N_("Multisample buffers"), _("Window backbuffer MSAA buffers. 0 disables window MSAA."));
	core::Var::registerVar(clientMultiSampleBuffers);
	const core::VarDef clientMultiSampleSamples(cfg::ClientMultiSampleSamples, 4, N_("Multisample samples"), _("Scene viewport sample count. Also used for the window if cl_multisamplebuffers is > 0."));
	core::Var::registerVar(clientMultiSampleSamples);
	const core::VarDef clientWindowHighDPI(cfg::ClientWindowHighDPI, true, N_("High DPI"), _("Enable high DPI mode"), core::CV_READONLY);
	core::Var::registerVar(clientWindowHighDPI);
	const core::VarDef clientShadowMap(cfg::ClientShadowMap, true, N_("Shadow map"), _("Activate shadow map"));
	core::Var::registerVar(clientShadowMap);
	const core::VarDef localShadows(cfg::ClientLocalShadows, 4, 0, 8, N_("Local shadows"),
									_("Maximum number of point and spot lights casting shadows"));
	core::Var::registerVar(localShadows);
	const core::VarDef renderCheckerBoard(cfg::RenderCheckerBoard, false, N_("Checkerboard"), _("Activate checkerboard rendering"));
	core::Var::registerVar(renderCheckerBoard);
	const core::VarDef renderCullNodes(cfg::RenderCullNodes, true, N_("Cull nodes"), _("Activate culling for scene nodes"));
	core::Var::registerVar(renderCullNodes);
	const core::VarDef renderLod(cfg::RenderLod, true, N_("Level of detail"), _("Use screen-space voxel level of detail for distant or scaled models"));
	core::Var::registerVar(renderLod);
	core::Var::registerVar(core::VarDef(cfg::RenderVoxelBVH, (int)VoxelBVHMode::Disabled,
									   (int)VoxelBVHMode::Disabled, (int)VoxelBVHMode::ForcedPages, N_("Voxel BVH"),
									   _("Voxel hierarchy for opaque and shadow passes (0 off, 1 automatic, 2 forced, 3 forced with experimental shadow pages)"), core::CV_NOPERSIST));
	const core::VarDef raycast(cfg::RenderRaycast, false, N_("Voxel ray casting"),
							   _("Trace solid cubic volumes directly from voxel data"),
							   core::isWebPlatform() ? core::CV_NOPERSIST : core::CV_NONE);
	const core::VarPtr &rays = core::Var::registerVar(raycast);
	// A browser crash must not pin the next launch to the same WebGL renderer.
	if (core::isWebPlatform() && !(rays->getFlags() & (core::CV_FROMENV | core::CV_FROMCOMMANDLINE))) {
		rays->reset();
	}
	const core::VarDef clientBloom(cfg::ClientBloom, true, N_("Bloom"), _("Activate bloom post processing"));
	core::Var::registerVar(clientBloom);
	// Must stay in sync with render::BloomRenderer::passes() / DOWNSAMPLE_PASSES (allocated FBO count).
	const core::VarDef clientBloomPasses(cfg::ClientBloomPasses, 3, 1, 5, N_("Bloom passes"),
										 _("Number of bloom downsample/upsample passes. Does not reallocate FBOs."));
	core::Var::registerVar(clientBloomPasses);
	const core::VarDef clientDebugShadow(cfg::ClientDebugShadow, false, N_("Debug shadows"), _("Activate shadow debug rendering"));
	core::Var::registerVar(clientDebugShadow);
	const core::VarDef clientShadowMapSize(cfg::ClientShadowMapSize, 1024, N_("Shadow map size"), _("The size of the shadow map"));
	core::Var::registerVar(clientShadowMapSize);
	const core::VarDef shadowCascades(cfg::ClientShadowCascades, 4, 2, 4, N_("Shadow cascades"),
									  _("Number of depth ranges used for directional shadows"));
	core::Var::registerVar(shadowCascades);
	const core::VarDef clientDebugShadowMapCascade(cfg::ClientDebugShadowMapCascade, false, N_("Debug cascades"), _("Activate cascade shadow map debug rendering"));
	core::Var::registerVar(clientDebugShadowMapCascade);
	const core::VarDef clientGamma(cfg::ClientGamma, 1.0f, 0.1f, 4.0f, N_("Gamma"), _("Gamma correction"));
	core::Var::registerVar(clientGamma);
	const core::VarDef clientWindowDisplay(cfg::ClientWindowDisplay, 0, N_("Window display"), _("The display index to create the window on"));
	core::Var::registerVar(clientWindowDisplay);
	const core::VarDef clientOpenGLVersion(cfg::ClientOpenGLVersion, "4.3", N_("OpenGL Version"), _("The OpenGL version to use"), core::CV_READONLY);
	core::Var::registerVar(clientOpenGLVersion);
	const core::VarDef renderOutline(cfg::RenderOutline, false, N_("Outlines"), _("Render voxel outline"));
	core::Var::registerVar(renderOutline);
	const core::VarDef renderSelectionTint(cfg::RenderSelectionTint, "0 1 0 0.4", N_("Selection tint"), _("Color tint applied to selected voxels (RGBA)"));
	core::Var::registerVar(renderSelectionTint);
	const core::VarDef renderNormals(cfg::RenderNormals, false, N_("Normals"), _("Render voxel normals"));
	core::Var::registerVar(renderNormals);
	const core::VarDef toneMapping(cfg::RenderToneMapping, 0, 0, 6, N_("Tone mapping"), _("None, AgX, AgX Golden, AgX Punchy, ACES, Hable, Reinhard"));
	core::Var::registerVar(toneMapping);
	const core::VarDef clientVSync(cfg::ClientVSync, true, N_("VSync"), _("Limit the framerate to the monitor refresh rate"));
	core::Var::registerVar(clientVSync);
	const core::VarDef clientDebugSeverity(cfg::ClientDebugSeverity, 0, N_("Debug severity"), _("0 disables it, 1 only highest severity, 2 medium severity, 3 everything"));
	core::Var::registerVar(clientDebugSeverity);
	const core::VarDef clientMouseRotationSpeed(cfg::ClientMouseRotationSpeed, 0.01f, N_("Rotation speed"), N_("The rotation speed when using the mouse to rotate the camera"));
	core::Var::registerVar(clientMouseRotationSpeed);
	const core::VarDef clientCameraZoomSpeed(cfg::ClientCameraZoomSpeed, 0.1f, 0.1f, 200.0f, N_("Zoom speed"), N_("The zoom speed when using the mouse to zoom the camera"));
	core::Var::registerVar(clientCameraZoomSpeed);
	const core::VarDef maxAnisotropy(cfg::RenderMaxAnisotropy, -1, N_("Max anisotropy"), _("The maximum anisotropy level for textures - -1 means use device max"), 0u);
	core::Var::registerVar(maxAnisotropy);
	const core::VarDef clientCameraMaxZoom(cfg::ClientCameraMaxZoom, 1000.0f, 1.0f, 1000.0f, N_("Max zoom"), _("The maximum zoom level for the camera"), 0u);
	core::Var::registerVar(clientCameraMaxZoom);
	const core::VarDef clientCameraMinZoom(cfg::ClientCameraMinZoom, 0.001f, 0.0001f, 1000.0f, N_("Min zoom"), _("The minimum zoom level for the camera"), 0u);
	core::Var::registerVar(clientCameraMinZoom);

	command::Command::registerCommand("minimize")
		.setHandler([&] (const command::CommandArgs& args) {
			minimize();
		}).setHelp(_("Minimize the window"));

	video::construct();

	_keybindingHandler.construct();

	return state;
}

app::AppState WindowedApp::onCleanup() {
	if (_rendererContext != nullptr) {
		deferredDestroyFlushAll();
		uploadRingShutdown();
	}
	core::Singleton<video::EventHandler>::getInstance().removeObserver(this);
	video::destroyContext(_rendererContext);
	if (_window != nullptr) {
		SDL_DestroyWindow(_window);
		_window = nullptr;
	}
	video_trace_shutdown();

	_keybindingHandler.shutdown(_keybindingsVersion);

	return Super::onCleanup();
}

void WindowedApp::resetKeybindings() {
	_keybindingHandler.reset(_keybindingsVersion);
}

void WindowedApp::openKeybindings() {
	_keybindingHandler.openKeybindings(_keybindingsVersion);
}

void WindowedApp::validateKeyBindings() {
	_keybindingHandler.validateBindings();
}

void WindowedApp::showCursor(bool show) {
	if (show) {
		SDL_ShowCursor();
	} else {
		SDL_HideCursor();
	}
}

void WindowedApp::centerMousePosition() {
	SDL_WarpMouseInWindow(_window, frameBufferWidth() / 2.0f, frameBufferHeight() / 2.0f);
}

bool WindowedApp::isRelativeMouseMode() const {
	return SDL_GetWindowRelativeMouseMode(_window);
}

bool WindowedApp::toggleRelativeMouseMode() {
	const bool current = isRelativeMouseMode();
	return setRelativeMouseMode(current ? false : true);
}

bool WindowedApp::setRelativeMouseMode(bool mode) {
	if (mode && !_allowRelativeMouseMode) {
		mode = false;
	}
	SDL_SetWindowRelativeMouseMode(_window, mode);
	return mode;
}

void WindowedApp::setWindowProgress(float progress01) {
	if (_window == nullptr) {
		return;
	}
#ifdef SDL_PROGRESS_STATE_NORMAL
	progress01 = math::clamp(progress01, 0.0f, 1.0f);
	SDL_SetWindowProgressState(_window, SDL_PROGRESS_STATE_NORMAL);
	SDL_SetWindowProgressValue(_window, progress01);
#else
	(void)progress01;
#endif
}

void WindowedApp::clearWindowProgress() {
	if (_window == nullptr) {
		return;
	}
#ifdef SDL_PROGRESS_STATE_NORMAL
	if (SDL_GetWindowProgressState(_window) != SDL_PROGRESS_STATE_NONE) {
		SDL_SetWindowProgressState(_window, SDL_PROGRESS_STATE_NONE);
		SDL_SetWindowProgressValue(_window, 0.0f);
	}
#endif
}

void WindowedApp::fileDialog(const FileDialogSelectionCallback& callback, const FileDialogOptions& options, OpenFileMode mode, const io::FormatDescription* formats, const core::String &filename) {
	Log::warn("This is not implemented in the base windowed application");
}

void WindowedApp::minimize() {
	SDL_MinimizeWindow(_window);
}

WindowedApp *WindowedApp::getInstance() {
	return (WindowedApp *)Super::getInstance();
}

} // namespace video
