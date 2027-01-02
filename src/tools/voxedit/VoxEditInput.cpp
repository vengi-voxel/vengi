/**
 * @file
 */

#include "VoxEdit.h"
#include "core/BindingContext.h"
#include "sceneruntime/SceneScriptHud.h"
#include "ui/dearimgui/backends/imgui_impl_sdl3.h"
#include "util/CustomButtonNames.h"
#include "voxedit-ui/MainWindow.h"
#include "voxedit-ui/Viewport.h"
#include "voxedit-util/modifier/Modifier.h"
#include "voxedit-util/modifier/brush/AABBBrush.h"
#include <SDL3/SDL_keyboard.h>
#include <SDL3/SDL_mouse.h>
#include <SDL3/SDL_pen.h>
#include <SDL3/SDL_touch.h>
#include <SDL3/SDL_video.h>
#include <cfloat>

#ifdef __ANDROID__
#include <jni.h>
#endif

namespace {

math::Vec2f screenPosition(SDL_Window *window, float x, float y) {
	if (ImGui::GetIO().ConfigFlags & ImGuiConfigFlags_ViewportsEnable) {
		int windowX = 0;
		int windowY = 0;
		SDL_GetWindowPosition(window, &windowX, &windowY);
		x += windowX;
		y += windowY;
	}
	return {x, y};
}

void pointerPosition(ImGuiMouseSource source, const math::Vec2f &position) {
	ImGuiIO &io = ImGui::GetIO();
	io.AddMouseSourceEvent(source);
	io.AddMousePosEvent(position.x, position.y);
}

void pointerButton(ImGuiMouseSource source, int button, bool pressed) {
	ImGuiIO &io = ImGui::GetIO();
	io.AddMouseSourceEvent(source);
	io.AddMouseButtonEvent(button, pressed);
}

#ifdef __ANDROID__
Uint32 androidPenCancelEvent() {
	static const Uint32 type = SDL_RegisterEvents(1);
	return type;
}
#endif

} // namespace

#ifdef __ANDROID__
extern "C" JNIEXPORT void JNICALL Java_io_github_vengi_1voxel_voxedit_VoxEditSurface_nativeCancelPen(JNIEnv *, jclass) {
	SDL_Event event{};
	event.type = androidPenCancelEvent();
	if (event.type != 0) {
		SDL_PushEvent(&event);
	}
}
#endif

int VoxEdit::viewportBindingContext(const voxedit::Viewport &viewport) const {
	int ctx = (int)(viewport.isSceneMode() ? core::BindingContext::Context1 : core::BindingContext::Context2);
	if (viewport.isGameMode()) {
		ctx |= (int)core::BindingContext::Context3;
	}
	if (_sceneMgr->isViewportGizmoActive()) {
		ctx |= (int)core::BindingContext::Context4;
	}
	return ctx;
}

const voxedit::Viewport *VoxEdit::sceneScriptViewport() const {
	if (_mainWindow && _sceneMgr->playScene()) {
		return _mainWindow->focusedSceneViewport();
	}
	if (!_mainWindow || !_sceneMgr->sceneScriptEnabled()) {
		return nullptr;
	}
	return _mainWindow->focusedSceneViewport();
}

void VoxEdit::collectSceneScriptMouse(const voxedit::Viewport &viewport) {
	scenegraph::SceneScriptInput &input = sceneScriptInput();
	const ImGuiIO &io = ImGui::GetIO();
	const bool mouseAvailable = !isRelativeMouseMode() && !io.AppFocusLost && io.MouseSource == ImGuiMouseSource_Mouse;
	if (_sceneScriptViewportId != viewport.id() || !mouseAvailable) {
		input.clearMouse();
	}
	_sceneScriptViewportId = viewport.id();
	if (!mouseAvailable) {
		return;
	}
	const math::Vec2f mouse(io.MousePos.x, io.MousePos.y);
	input.mouseInViewport = _mainWindow->viewportAt(mouse) == &viewport;
	input.hasViewportRay =
		input.mouseInViewport && viewport.canvasRay(mouse, input.viewportRay);
	if (input.mouseInViewport) {
		input.mousePosition = viewport.canvasPosition(mouse);
		input.mouseWheel = io.MouseWheel;
	}
	constexpr uint8_t buttons[] = {SDL_BUTTON_LEFT, SDL_BUTTON_RIGHT, SDL_BUTTON_MIDDLE, SDL_BUTTON_X1, SDL_BUTTON_X2};
	static_assert(lengthof(buttons) == ImGuiMouseButton_COUNT);
	for (int i = 0; i < lengthof(buttons); ++i) {
		const uint32_t mask = SDL_BUTTON_MASK(buttons[i]);
		if (ImGui::IsMouseClicked(i)) {
			const ImVec2 &click = io.MouseClickedPos[i];
			if (_mainWindow->viewportAt({click.x, click.y}) == &viewport) {
				input.mouseButtons |= mask;
				input.mousePressed |= mask;
			}
		}
		if ((input.mouseButtons & mask) && !ImGui::IsMouseDown(i)) {
			input.mouseButtons &= ~mask;
			if (ImGui::IsMouseReleased(i)) {
				input.mouseReleased |= mask;
			}
		}
	}
}

bool VoxEdit::handleSDLEvent(SDL_Event &event) {
	if (_sceneMgr->playScene() && event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_ESCAPE &&
		!_sceneMgr->sceneRuntime().hud().customGameMenu) {
		_stopPlayRequested = true;
		return false;
	}
#ifdef __ANDROID__
	if (event.type >= SDL_EVENT_USER && event.type == androidPenCancelEvent()) {
		if (_penId != 0) {
			endPen({}, true);
		}
		return false;
	}
#endif
	switch (event.type) {
	case SDL_EVENT_KEY_DOWN:
	case SDL_EVENT_KEY_UP:
		if (!sceneScriptViewport()) {
			sceneScriptInput().clearControls();
			break;
		}
		sceneScriptInput().modifiers = event.key.mod;
		if (event.type == SDL_EVENT_KEY_UP) {
			sceneScriptInput().keys.remove(event.key.key);
		} else if (!event.key.repeat && event.key.key != SDLK_UNKNOWN) {
			sceneScriptInput().keys.insert(event.key.key);
		}
		break;
	case SDL_EVENT_KEYMAP_CHANGED:
		sceneScriptInput().clear();
		break;
	case SDL_EVENT_FINGER_DOWN:
	case SDL_EVENT_FINGER_MOTION:
	case SDL_EVENT_FINGER_UP:
	case SDL_EVENT_FINGER_CANCELED:
		if (_mainWindow != nullptr && _penId == 0) {
			voxedit::Viewport *game = _mainWindow->gameViewport();
			if (game && _touchContacts.empty() && game->handleGameTouch(event.tfinger)) {
				return false;
			}
			handleTouch(event.tfinger);
		}
		return false;
	case SDL_EVENT_WINDOW_FOCUS_LOST:
	case SDL_EVENT_WINDOW_HIDDEN:
		sceneScriptInput().clear();
		if (_mainWindow && _mainWindow->gameViewport()) {
			_mainWindow->gameViewport()->cancelGameTouch();
		}
		if (_touchWindow == event.window.windowID) {
			cancelTouch();
		}
		if (_penId != 0 && _penWindow == event.window.windowID) {
			endPen({}, true);
		}
		if (_emulatedPenDown) {
			endEmulatedPen();
		}
		break;
	case SDL_EVENT_WILL_ENTER_BACKGROUND:
		sceneScriptInput().clear();
		if (_mainWindow && _mainWindow->gameViewport()) {
			_mainWindow->gameViewport()->cancelGameTouch();
		}
		cancelTouch();
		if (_penId != 0) {
			endPen({}, true);
		}
		break;
	default:
		break;
	}
	if (_sceneMgr->playScene()) {
		switch (event.type) {
		case SDL_EVENT_KEY_DOWN:
		case SDL_EVENT_KEY_UP:
		case SDL_EVENT_MOUSE_BUTTON_DOWN:
		case SDL_EVENT_MOUSE_BUTTON_UP:
		case SDL_EVENT_MOUSE_MOTION:
		case SDL_EVENT_MOUSE_WHEEL:
			ImGui_ImplSDL3_ProcessEvent(&event);
			return false;
		case SDL_EVENT_PEN_DOWN:
		case SDL_EVENT_PEN_UP:
		case SDL_EVENT_PEN_MOTION:
		case SDL_EVENT_PEN_BUTTON_DOWN:
		case SDL_EVENT_PEN_BUTTON_UP:
		case SDL_EVENT_PEN_PROXIMITY_IN:
		case SDL_EVENT_PEN_PROXIMITY_OUT:
		case SDL_EVENT_PEN_AXIS:
			return false;
		default:
			break;
		}
	}
	return Super::handleSDLEvent(event);
}

void VoxEdit::setTouchKey(int32_t key) {
	if (key == _touchKey) {
		return;
	}
	const core::ScopedBindingContext ctx((core::BindingContext)viewportBindingContext(*_touchViewport));
	if (_touchKey != 0) {
		handleKeyRelease(_touchKey, 0);
		_touchEditId = 0;
	}
	if (key != 0) {
		handleKeyPress(key, SDL_GetModState());
		if (key == util::button::CUSTOM_SDLK_MOUSE_LEFT && _sceneMgr->modifier().isEditActive()) {
			_touchEditId = _sceneMgr->modifier().editId();
		}
	}
	_touchKey = key;
}

void VoxEdit::cancelPointerEdit(uint64_t editId) {
	voxedit::Modifier &modifier = _sceneMgr->modifier();
	if (editId != 0 && modifier.isEditActive() && modifier.editId() == editId) {
		modifier.abort();
	}
}

void VoxEdit::cancelTouch() {
	if (_slicePointerSource == ImGuiMouseSource_TouchScreen) {
		releaseSlicePointer(true);
	}
	if (_touchContacts.empty()) {
		return;
	}
	if (_touchViewport == nullptr) {
		// Move outside the controls before releasing a canceled UI press.
		pointerPosition(ImGuiMouseSource_TouchScreen, {-FLT_MAX, -FLT_MAX});
		pointerButton(ImGuiMouseSource_TouchScreen, 0, false);
	}
	_touchGesture = {};
	cancelPointerEdit(_touchEditId);
	setTouchKey(0);
	_touchContacts.clear();
	_touchWindow = 0;
	_touchViewport = nullptr;
}

// SDL reports each finger separately. Apply both movements together before rendering.
void VoxEdit::applyTouchGesture() {
	if (_touchViewport == nullptr || _touchContacts.size() != 2 ||
		(_touchGesture.pan == math::Vec2f(0.0f) && _touchGesture.pinch == 1.0f && _touchGesture.rotation == 0.0f)) {
		return;
	}
	_touchPanRemainder += _touchGesture.pan;
	const math::Vec2f pan((int)_touchPanRemainder.x, (int)_touchPanRemainder.y);
	_touchPanRemainder -= pan;
	video::Camera &camera = _touchViewport->camera();
	const bool fixed = _touchViewport->isFixedCamera();
	_sceneMgr->applyTouchCameraInput(camera, fixed, pan, -10.0f * math::log(_touchGesture.pinch));
	if (!fixed) {
		camera.setRoll(-_touchGesture.rotation);
	}
	_touchGesture = {};
}

void VoxEdit::handleTouch(const SDL_TouchFingerEvent &event) {
	if (event.touchID == SDL_PEN_TOUCHID || event.touchID == SDL_MOUSE_TOUCHID) {
		return;
	}
	const SDL_TouchDeviceType deviceType = SDL_GetTouchDeviceType(event.touchID);
	if (deviceType == SDL_TOUCH_DEVICE_INDIRECT_ABSOLUTE || deviceType == SDL_TOUCH_DEVICE_INDIRECT_RELATIVE) {
		return;
	}
	if (!_touchContacts.empty() && (_touchWindow != event.windowID || _touchDevice != event.touchID)) {
		return;
	}
	SDL_Window *window = SDL_GetWindowFromID(event.windowID);
	if (window == nullptr) {
		return;
	}
	int width = 0;
	int height = 0;
	SDL_GetWindowSize(window, &width, &height);
	const math::Vec2f position = screenPosition(window, event.x * width, event.y * height);
	core::DynamicArray<TouchContact>::iterator contact = _touchContacts.begin();
	for (; contact != _touchContacts.end() && contact->id != event.fingerID; ++contact) {
	}
	if (event.type == SDL_EVENT_FINGER_DOWN) {
		if (contact != _touchContacts.end()) {
			return;
		}
		if (_touchContacts.empty()) {
			_touchWindow = event.windowID;
			_touchDevice = event.touchID;
			_touchViewport = _sceneMgr->playScene() ? nullptr : _mainWindow->viewportAt(position);
			_touchOrigin = position;
			_touchPanRemainder = math::Vec2f(0.0f);
			_touchMultiple = false;
			pointerPosition(ImGuiMouseSource_TouchScreen, position);
			if (_touchViewport == nullptr) {
				pointerButton(ImGuiMouseSource_TouchScreen, 0, true);
			}
		}
		applyTouchGesture();
		_touchContacts.push_back({event.fingerID, position});
		if (_touchContacts.size() == 2) {
			_touchMultiple = true;
			if (_touchViewport != nullptr) {
				setTouchKey(util::button::CUSTOM_SDLK_TWO_FINGER);
			}
		}
		return;
	}
	if (contact == _touchContacts.end()) {
		return;
	}
	if (event.type == SDL_EVENT_FINGER_CANCELED) {
		cancelTouch();
		return;
	}
	const bool primary = contact == _touchContacts.begin();
	const float slop = 12.0f * math::max(1.0f, SDL_GetWindowDisplayScale(window));
	if (event.type == SDL_EVENT_FINGER_UP) {
		applyTouchGesture();
		if (_touchViewport == nullptr && primary) {
			pointerPosition(ImGuiMouseSource_TouchScreen, position);
			pointerButton(ImGuiMouseSource_TouchScreen, 0, false);
			_touchContacts.clear();
			_touchWindow = 0;
		} else if (_touchKey == util::button::CUSTOM_SDLK_MOUSE_LEFT &&
				   _mainWindow->viewportAt(position) == _touchViewport) {
			_touchViewport->updateCanvasInput(position);
		} else if (_touchViewport != nullptr && !_touchMultiple && _touchKey == 0 &&
				   math::length(position - _touchOrigin) < slop && _mainWindow->viewportAt(position) == _touchViewport) {
			// Resolve the voxel under the tap before executing the mouse binding.
			_touchViewport->updateCanvasInput(position);
			const core::ScopedBindingContext ctx((core::BindingContext)viewportBindingContext(*_touchViewport));
			handleKeyPress(CUSTOM_SDL_KEYCODE(SDL_BUTTON_LEFT), SDL_GetModState());
			handleKeyRelease(CUSTOM_SDL_KEYCODE(SDL_BUTTON_LEFT), 0);
			pointerPosition(ImGuiMouseSource_TouchScreen, position);
			pointerButton(ImGuiMouseSource_TouchScreen, 0, true);
			pointerButton(ImGuiMouseSource_TouchScreen, 0, false);
		}
		if (!_touchContacts.empty()) {
			_touchContacts.erase(contact);
		}
		if (_touchContacts.size() < 2) {
			setTouchKey(0);
		}
		if (_touchContacts.empty()) {
			_touchWindow = 0;
			_touchViewport = nullptr;
		}
		return;
	}

	const math::Vec2f previous = contact->position;
	contact->position = position;
	if (_touchViewport == nullptr) {
		if (primary) {
			pointerPosition(ImGuiMouseSource_TouchScreen, position);
		}
		return;
	}
	if (!_touchViewport->isVisible()) {
		cancelTouch();
		return;
	}

	if (_touchContacts.size() == 1 && !_touchMultiple) {
		if (_touchKey == 0) {
			if (math::length(position - _touchOrigin) < slop) {
				return;
			}
			if (_touchDraw->boolVal() && !_touchViewport->isSceneMode()) {
				_touchViewport->updateCanvasInput(_touchOrigin);
				setTouchKey(util::button::CUSTOM_SDLK_MOUSE_LEFT);
			} else {
				setTouchKey(util::button::CUSTOM_SDLK_TOUCH);
			}
		}
		if (_touchKey == util::button::CUSTOM_SDLK_MOUSE_LEFT) {
			if (_mainWindow->viewportAt(position) == _touchViewport) {
				_touchViewport->updateCanvasInput(position);
				pointerPosition(ImGuiMouseSource_TouchScreen, position);
			}
			return;
		}
		_sceneMgr->applyTouchCameraInput(_touchViewport->camera(), _touchViewport->isFixedCamera(), position - previous,
										 0.0f);
	} else if (_touchContacts.size() == 2) {
		_touchGesture.move(previous, position, _touchContacts[primary ? 1 : 0].position, slop);
	}
}

void VoxEdit::updateSlicePointer() {
	const ImGuiMouseSource source = ImGui::GetIO().MouseSource;
	if (_slicePointerSource != ImGuiMouseSource_Mouse && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
		releaseSlicePointer(false);
	}
	if (_slicePointerSource == ImGuiMouseSource_Mouse && source != ImGuiMouseSource_Mouse &&
		_mainWindow->isSlicePanelHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
		const core::ScopedBindingContext ctx(core::BindingContext::Context2);
		handleKeyPress(util::button::CUSTOM_SDLK_MOUSE_LEFT, SDL_GetModState());
		_slicePointerSource = source;
		if (_sceneMgr->modifier().isEditActive()) {
			_sliceEditId = _sceneMgr->modifier().editId();
		}
	}
}

void VoxEdit::releaseSlicePointer(bool canceled) {
	if (canceled) {
		cancelPointerEdit(_sliceEditId);
	}
	const core::ScopedBindingContext ctx(core::BindingContext::Context2);
	handleKeyRelease(util::button::CUSTOM_SDLK_MOUSE_LEFT, 0);
	_slicePointerSource = ImGuiMouseSource_Mouse;
	_sliceEditId = 0;
}

void VoxEdit::beginPenBrush(bool eraser) {
	voxedit::Modifier &modifier = _sceneMgr->modifier();
	if (eraser && _penEraserSwitchesMode->boolVal()) {
		_penPrevModifierType = modifier.modifierType();
		modifier.setModifierType(ModifierType::Erase);
		_penEraserActive = true;
	}
	if (_penPressureAffectsRadius->boolVal()) {
		if (const voxedit::AABBBrush *brush = modifier.currentAABBBrush(); brush != nullptr && brush->anyStrokeMode()) {
			_penBrushId = modifier.registry().id(*brush);
		}
	}
}

void VoxEdit::applyPenPressure(float pressure) {
	voxedit::Modifier &modifier = _sceneMgr->modifier();
	if (_penBrushId.empty() || modifier.toolId() != _penBrushId ||
		!_penPressureAffectsRadius->boolVal() || !math::isfinite(pressure)) {
		return;
	}
	if (voxedit::AABBBrush *brush = modifier.currentAABBBrush()) {
		const int a = _penRadiusMin->intVal();
		const int b = _penRadiusMax->intVal();
		const int minRadius = math::min(a, b);
		const int maxRadius = math::max(a, b);
		const int radius = minRadius + (int)((maxRadius - minRadius) * math::clamp(pressure, 0.0f, 1.0f));
		brush->setPressureRadius(math::max(1, radius));
	}
}

void VoxEdit::endPenBrush() {
	voxedit::Modifier &modifier = _sceneMgr->modifier();
	if (!_penBrushId.empty()) {
		voxedit::Brush *brush = modifier.registry().find(_penBrushId);
		if (brush != nullptr && brush->aabb() != nullptr) {
			brush->aabb()->setPressureRadius(-1);
		}
		_penBrushId.clear();
	}
	if (_penEraserActive) {
		modifier.setModifierType(_penPrevModifierType);
		_penEraserActive = false;
	}
}

void VoxEdit::onPenAxis(void *windowHandle, uint32_t pen, float x, float y, video::PenAxis axis, float value) {
	if (axis != video::PenAxis::Pressure || !math::isfinite(value)) {
		return;
	}
	_pressurePen = pen;
	_penPressure = value;
	// SDL may report zero pressure immediately before reporting tip-up.
	if (_penId == pen && _penViewport != nullptr && value > 0.0f) {
		applyPenPressure(value);
	}
}

void VoxEdit::onPenDown(void *windowHandle, uint32_t pen, float x, float y, bool eraser) {
	if (windowHandle == nullptr || _mainWindow == nullptr || _penId != 0) {
		return;
	}
	cancelTouch();
	if (_emulatedPenDown) {
		endEmulatedPen();
	}
	SDL_Window *window = (SDL_Window *)windowHandle;
	_penId = pen;
	_penWindow = SDL_GetWindowID(window);
	const math::Vec2f position = screenPosition(window, x, y);
	_penViewport = _mainWindow->viewportAt(position);
	if (_penViewport != nullptr) {
		if (!_penViewport->isSceneMode()) {
			beginPenBrush(eraser);
			if (_pressurePen == pen && _penPressure > 0.0f) {
				applyPenPressure(_penPressure);
			}
		}
		_penViewport->updateCanvasInput(position);
	}
	const core::ScopedBindingContext ctx(_penViewport != nullptr
		? (core::BindingContext)viewportBindingContext(*_penViewport) : core::BindingContext::UI);
	const int32_t key = eraser ? util::button::CUSTOM_SDLK_PEN_ERASER : util::button::CUSTOM_SDLK_PEN_TIP;
	if (handleKeyPress(key, SDL_GetModState())) {
		_penKey = key;
	} else if (_penViewport != nullptr) {
		_penKey = CUSTOM_SDL_KEYCODE(SDL_BUTTON_LEFT);
		handleKeyPress(_penKey, SDL_GetModState());
	}
	if (_penViewport != nullptr && _sceneMgr->modifier().isEditActive()) {
		_penEditId = _sceneMgr->modifier().editId();
	}
	pointerPosition(ImGuiMouseSource_Pen, position);
	pointerButton(ImGuiMouseSource_Pen, 0, true);
}

void VoxEdit::onPenMotion(void *windowHandle, uint32_t pen, float x, float y) {
	if (windowHandle == nullptr || _mainWindow == nullptr ||
		(_penId != 0 && pen != _penId) || !_touchContacts.empty()) {
		return;
	}
	const math::Vec2f position = screenPosition((SDL_Window *)windowHandle, x, y);
	pointerPosition(ImGuiMouseSource_Pen, position);
}

void VoxEdit::endPen(const math::Vec2f &position, bool canceled) {
	const bool viewportActive = _penViewport != nullptr && _penViewport->isVisible();
	const core::ScopedBindingContext ctx(viewportActive
		? (core::BindingContext)viewportBindingContext(*_penViewport) : core::BindingContext::UI);
	if (canceled || !viewportActive) {
		cancelPointerEdit(_penEditId);
	} else if (_mainWindow->viewportAt(position) == _penViewport) {
		_penViewport->updateCanvasInput(position);
	}
	if (_slicePointerSource == ImGuiMouseSource_Pen && canceled) {
		releaseSlicePointer(true);
	}
	if (_penKey != 0) {
		handleKeyRelease(_penKey, 0);
	}
	endPenBrush();
	pointerPosition(ImGuiMouseSource_Pen, canceled ? math::Vec2f(-FLT_MAX) : position);
	pointerButton(ImGuiMouseSource_Pen, 0, false);
	_penKey = 0;
	_penEditId = 0;
	_penViewport = nullptr;
	_penWindow = 0;
	_penId = 0;
}

void VoxEdit::onPenUp(void *windowHandle, uint32_t pen, float x, float y, bool eraser) {
	if (_penId == pen) {
		endPen(windowHandle != nullptr ? screenPosition((SDL_Window *)windowHandle, x, y) : math::Vec2f(0.0f),
			   windowHandle == nullptr);
	}
}

void VoxEdit::onPenProximityOut(void *windowHandle, uint32_t pen) {
	if (_penId == pen) {
		endPen({}, true);
	}
	if (_pressurePen == pen) {
		_pressurePen = 0;
	}
}

void VoxEdit::onPenButtonDown(void *windowHandle, uint32_t pen, float x, float y, uint8_t button) {
	if (windowHandle == nullptr || _mainWindow == nullptr || !_touchContacts.empty()) {
		return;
	}
	const math::Vec2f position = screenPosition((SDL_Window *)windowHandle, x, y);
	voxedit::Viewport *viewport = _mainWindow->viewportAt(position);
	const core::ScopedBindingContext ctx(viewport != nullptr
		? (core::BindingContext)viewportBindingContext(*viewport) : core::BindingContext::UI);
	Super::onPenButtonDown(windowHandle, pen, x, y, button);
	if (button == 1 || button == 2) {
		pointerPosition(ImGuiMouseSource_Pen, position);
		pointerButton(ImGuiMouseSource_Pen, button, true);
	}
}

void VoxEdit::onPenButtonUp(void *windowHandle, uint32_t pen, float x, float y, uint8_t button) {
	Super::onPenButtonUp(windowHandle, pen, x, y, button);
	if (button == 1 || button == 2) {
		pointerButton(ImGuiMouseSource_Pen, button, false);
	}
}

bool VoxEdit::emulatePenActive(int32_t mouseId) const {
	if (_emulatePen == nullptr || !_emulatePen->boolVal()) {
		return false;
	}
	if (mouseId == (int32_t)SDL_PEN_MOUSEID || mouseId == (int32_t)SDL_TOUCH_MOUSEID ||
		_penId != 0 || !_touchContacts.empty()) {
		return false;
	}
	return core::bindingContext() == core::BindingContext::Context2;
}

float VoxEdit::emulatedPenPressure(int relX, int relY) {
	const float travel = math::abs((float)relX) + math::abs((float)relY);
	return math::clamp(1.0f - travel / 48.0f, 0.15f, 1.0f);
}

void VoxEdit::endEmulatedPen() {
	if (_emulatedPenMoved) {
		endPenBrush();
	}
	_emulatedPenDown = false;
	_emulatedPenMoved = false;
	_emulatedPenTravel = 0;
}

void VoxEdit::onMouseButtonPress(void *windowHandle, int32_t x, int32_t y, uint8_t button, uint8_t clicks, int32_t mouseId) {
	if (button == SDL_BUTTON_LEFT && emulatePenActive(mouseId)) {
		_emulatedPenDown = true;
		_emulatedPenMoved = false;
		_emulatedPenTravel = 0;
	}
	Super::onMouseButtonPress(windowHandle, x, y, button, clicks, mouseId);
}

void VoxEdit::onMouseButtonRelease(void *windowHandle, int32_t x, int32_t y, uint8_t button, int32_t mouseId) {
	Super::onMouseButtonRelease(windowHandle, x, y, button, mouseId);
	if (button == SDL_BUTTON_LEFT && _emulatedPenDown) {
		endEmulatedPen();
	}
}

void VoxEdit::onMouseMotion(void *windowHandle, int32_t x, int32_t y, int32_t relX, int32_t relY, int32_t mouseId) {
	Super::onMouseMotion(windowHandle, x, y, relX, relY, mouseId);
	if (!_emulatedPenDown) {
		return;
	}
	if (!emulatePenActive(mouseId)) {
		endEmulatedPen();
		return;
	}
	_emulatedPenTravel += math::abs(relX) + math::abs(relY);
	// A click must not resize the brush. Pressure starts once the pointer actually moves.
	if (_emulatedPenTravel < 6) {
		return;
	}
	if (!_emulatedPenMoved) {
		_emulatedPenMoved = true;
		beginPenBrush(false);
	}
	applyPenPressure(emulatedPenPressure(relX, relY));
}
