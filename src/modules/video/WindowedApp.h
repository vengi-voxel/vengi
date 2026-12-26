/**
 * @file
 */

#pragma once

#include "app/App.h"
#include "image/ImageFwd.h"
#include "video/IEventObserver.h"
#include "util/KeybindingHandler.h"
#include "video/Types.h"
#include "video/KeyboardLayout.h"
#include "video/FileDialogOptions.h"
#include "math/Vec2i.h"
#include "math/Vec2f.h"

struct SDL_Window;
union SDL_Event;

namespace io {
struct FormatDescription;
}

namespace video {

/**
 * @brief An application with the usual lifecycle, but with a window attached to it.
 * @ingroup Video
 *
 * This application also receives input events (and others) from @c video::IEventObserver
 */
class WindowedApp: public app::App, public video::IEventObserver {
private:
	using Super = app::App;
	double _nextDeviceRecovery = 0.0;
	bool tryRecoverDevice();
protected:
	SDL_Window* _window = nullptr;
	RendererContext _rendererContext = nullptr;
	// Only applications that can rebuild all GPU resources opt in.
	virtual bool recoverDevice() { return false; }
	bool recreateContext();
	math::Vec2i _frameBufferDimension;
	math::Vec2i _windowDimension;
	float _aspect = 1.0f;
	double _fps = 0.0;
	bool _allowRelativeMouseMode = true;
	/**
	 * Allows to create hidden windows
	 */
	bool _showWindow = true;
	/**
	 * Don't allow to create new windows from without the application
	 */
	bool _singleWindowMode = false;
	/**
	 * Will block the event queue if the window is minimized of hidden
	 */
	bool _powerSaveMode = true;

	bool _fullScreenApplication = true;
	video::KeyboardLayout _keyboardLayout = video::KeyboardLayout::Max;

	int _windowWidth = 1024;
	int _windowHeight = 768;

	/**
	 * Bump this if commands have changed that would make old keybindings invalid
	 */
	int _keybindingsVersion = 0;

	util::KeyBindingHandler _keybindingHandler;
	/**
	 * @brief Delta of the mouse movement since the last frame
	 */
	math::Vec2f _mouseRelativePos;

	struct TouchPoint {
		int64_t id = 0;
		float x = 0.0f;
		float y = 0.0f;
		float originX = 0.0f;
		float originY = 0.0f;
		bool active = false;
	};
	TouchPoint _touchPoints[5]{};
	bool _touchGesture = false;
	int32_t _pinchZoomKey = 0;
	float _pinchBaselinePx = -1.0f;

	int activeTouchCount() const;
	TouchPoint *findTouchPoint(int64_t finger);
	TouchPoint *addTouchPoint(int64_t finger, float x, float y);
	void touchToPixels(float nx, float ny, float &px, float &py) const;
	float touchTravelPx(const TouchPoint &point) const;
	bool pinchSpanPx(float &distance) const;
	void releaseTouchGesture();

	WindowedApp(const io::FilesystemPtr& filesystem, const core::TimeProviderPtr& timeProvider, size_t threadPoolSize = 1);

	virtual bool handleSDLEvent(SDL_Event& event);

	inline bool isPressed(int32_t key) const { return _keybindingHandler.isPressed(key); };
	bool handleKeyPress(int32_t key, int16_t modifier, uint16_t count = 1u);
	bool handleKeyRelease(int32_t key, int16_t modifier);

	virtual ~WindowedApp();

	void showCursor(bool show);

	virtual SDL_Window *createWindow(int width, int height, int displayIndex, uint32_t flags);

	/**
	 * @brief Fallback window icon via SDL_SetWindowIcon from {appname}-icon.png
	 * On Linux, the matching .desktop file (APP_ID) is preferred; this covers X11 and
	 * compositors that support xdg-toplevel-icon, and running without an installed desktop entry.
	 */
	void setWindowIcon();

	void centerMousePosition();

	bool toggleRelativeMouseMode();

	/**
	 * @brief (Un-)Grabs the mouse
	 */
	bool setRelativeMouseMode(bool mode);

	void resetKeybindings();
	void openKeybindings();
	virtual void validateKeyBindings();

public:
	bool isRelativeMouseMode() const;
	bool isSingleWindowMode() const;
	bool touchGestureActive() const {
		return _touchGesture;
	}

	void *windowHandle();
	/**
	 * @brief OS taskbar/dock progress overlay (supported SDL builds only).
	 * @param progress01 Normalized progress in [0, 1]
	 */
	void setWindowProgress(float progress01);
	/**
	 * @brief Hide the OS taskbar/dock progress overlay.
	 */
	void clearWindowProgress();
	const util::KeyBindingHandler &keybindingHandler() const;

	bool isDarkMode() const;

	/**
	 * @brief This may differ from windowDimension() if we're rendering to a high-DPI
	 * drawable, i.e. the window was created with high-DPI support (Apple calls this
	 * "Retina").
	 */
	const math::Vec2i& frameBufferDimension() const;
	/**
	 * @brief This is the window size
	 *
	 * The window size in screen coordinates may differ from the size in pixels, if
	 * the window was created with high-dpi support (e.g. iOS or OS X). Use
	 * pixelDimension() to get the real client area size in pixels.
	 */
	const math::Vec2i& windowDimension() const;
	float windowDisplayScale() const;
	int frameBufferWidth() const;
	int frameBufferHeight() const;

	const core::String &getKeyBindingsString(const char *cmd) const;

	/**
	 * @brief Opens a file dialog
	 * @param[in] mode @c OpenFileMode
	 * @param[in] formats nullptr terminated list of formats that are used to filter the entries
	 */
	virtual void fileDialog(const FileDialogSelectionCallback& callback, const FileDialogOptions& options, OpenFileMode mode, const io::FormatDescription* formats = nullptr, const core::String &filename = "");

	/**
	 * @brief Wrapper method for @c fileDialog()
	 * @param[in] formats nullptr terminated list of formats that are used to filter the entries
	 */
	void saveDialog(const FileDialogSelectionCallback& callback, const FileDialogOptions& options, const io::FormatDescription* formats = nullptr, const core::String &filename = "");
	/**
	 * @brief Wrapper method for @c fileDialog()
	 * @param[in] formats nullptr terminated list of formats that are used to filter the entries
	 */
	void openDialog(const FileDialogSelectionCallback& callback, const FileDialogOptions& options, const io::FormatDescription* formats = nullptr);
	/**
	 * @brief Wrapper method for @c fileDialog()
	 */
	void directoryDialog(const FileDialogSelectionCallback& callback, const FileDialogOptions& options);

	app::AppState onRunning() override;
	void onAfterRunning() override;
	bool onMouseWheel(void *windowHandle, float x, float y, int32_t mouseId) override;
	void onMouseButtonPress(void *windowHandle, int32_t x, int32_t y, uint8_t button, uint8_t clicks, int32_t mouseId) override;
	void onMouseButtonRelease(void *windowHandle, int32_t x, int32_t y, uint8_t button, int32_t mouseId) override;
	bool onKeyRelease(void *windowHandle, int32_t key, int16_t modifier) override;
	bool onKeyPress(void *windowHandle, int32_t key, int16_t modifier) override;
	bool onFingerPress(void *windowHandle, int64_t finger, float x, float y, float pressure, uint32_t timestamp) override;
	bool onFingerRelease(void *windowHandle, int64_t finger, float x, float y, uint32_t timestamp) override;
	void onFingerMotion(void *windowHandle, int64_t finger, float x, float y, float dx, float dy, float pressure, uint32_t timestamp) override;

	void onPenAxis(void *windowHandle, uint32_t pen, float x, float y, PenAxis axis, float value) override;
	void onPenDown(void *windowHandle, uint32_t pen, float x, float y, bool eraser) override;
	void onPenUp(void *windowHandle, uint32_t pen, float x, float y, bool eraser) override;
	void onPenButtonDown(void *windowHandle, uint32_t pen, float x, float y, uint8_t button) override;
	void onPenButtonUp(void *windowHandle, uint32_t pen, float x, float y, uint8_t button) override;
	void onPenProximityIn(void *windowHandle, uint32_t pen) override;
	void onPenProximityOut(void *windowHandle, uint32_t pen) override;
	void onPenMotion(void *windowHandle, uint32_t pen, float x, float y) override;

	app::AppState onConstruct() override;
	app::AppState onInit() override;
	app::AppState onCleanup() override;
	void onWindowClose(void *windowHandle) override;

	/**
	 * Minimize the application window but continue running
	 */
	void minimize();

	static double fps() {
		return getInstance()->_fps;
	}
	static WindowedApp* getInstance();

	/**
	 * @brief Apply a loaded RGBA image as the window icon
	 * @return @c true if the icon was set
	 */
	static bool setWindowIcon(SDL_Window *window, const image::ImagePtr &icon);
};

inline const util::KeyBindingHandler &WindowedApp::keybindingHandler() const {
	return _keybindingHandler;
}

inline void* WindowedApp::windowHandle() {
	return _window;
}

inline bool WindowedApp::isSingleWindowMode() const {
	return _singleWindowMode;
}

inline const math::Vec2i& WindowedApp::frameBufferDimension() const {
	return _frameBufferDimension;
}

inline const math::Vec2i& WindowedApp::windowDimension() const {
	return _windowDimension;
}

inline int WindowedApp::frameBufferWidth() const {
	return _frameBufferDimension.x;
}

inline int WindowedApp::frameBufferHeight() const {
	return _frameBufferDimension.y;
}

inline void WindowedApp::saveDialog(const FileDialogSelectionCallback& callback, const FileDialogOptions& options, const io::FormatDescription* formats, const core::String &filename) {
	fileDialog(callback, options, OpenFileMode::Save, formats, filename);
}

inline void WindowedApp::openDialog(const FileDialogSelectionCallback& callback, const FileDialogOptions& options, const io::FormatDescription* formats) {
	fileDialog(callback, options, OpenFileMode::Open, formats);
}

inline void WindowedApp::directoryDialog(const FileDialogSelectionCallback& callback, const FileDialogOptions& options) {
	fileDialog(callback, options, OpenFileMode::Directory);
}

}
