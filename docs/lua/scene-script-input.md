# SceneScript Input

Global: `g_input`

## Functions

| Function | Description |
| -------- | ----------- |
| `down(key)` | Check whether a layout-dependent keycode from g_input.KEY is held for this callback. Without scene input, all keys read as up. |
| `hasKeyboard()` | Check for a hardware keyboard. On touch browsers this may require a key press outside a text field. |
| `hasMouse()` | Check for a mouse or trackpad. Browsers report fine pointers. |
| `hasTouch()` | Check for a touch screen, independently of the current control mode. |
| `modifiers()` | Read the held keyboard modifiers for this callback. Without scene input, the mask is zero. |
| `mouseDown(button)` | Check whether a mouse button pressed in the scene viewport is still held. |
| `mouseLook()` | Request relative mouse mode for this frame. Call once per tick during gameplay and omit in menus to release the pointer. Browsers may require a click. |
| `mousePosition()` | Read the mouse position in viewport coordinates with the origin at the top left. |
| `mousePressed(button)` | Check for a mouse press in the scene viewport since the last call to this callback. |
| `mouseReleased(button)` | Check for the release of a mouse button that was pressed in the scene viewport. |
| `mouseWheel()` | Read vertical scrolling over the viewport, including while the mouse is captured. Fixed steps receive accumulated scrolling once. |
| `touch(slot)` | Read a finger independently of mouse emulation and camera gestures in tick. The first contact must start in the viewport. |
| `touchMode()` | Check whether the player is using touch controls. |
| `viewportRay()` | Read the world-space ray through the mouse position in the focused scene viewport. |

## Detailed Documentation

### down

Check whether a layout-dependent keycode from g_input.KEY is held for this callback. Without scene input, all keys read as up.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `key` | `integer` | Keyboard keycode. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `boolean` | True while the key is held. |

### hasKeyboard

Check for a hardware keyboard. On touch browsers this may require a key press outside a text field.

**Returns:**

| Type | Description |
| ---- | ----------- |
| `boolean` | True when detected by the player. |

### hasMouse

Check for a mouse or trackpad. Browsers report fine pointers.

**Returns:**

| Type | Description |
| ---- | ----------- |
| `boolean` | True when detected by the player. |

### hasTouch

Check for a touch screen, independently of the current control mode.

**Returns:**

| Type | Description |
| ---- | ----------- |
| `boolean` | True when detected by the player. |

### modifiers

Read the held keyboard modifiers for this callback. Without scene input, the mask is zero.

**Returns:**

| Type | Description |
| ---- | ----------- |
| `integer` | Bitmask to test against g_input.MOD constants, such as SHIFT, CTRL or RSHIFT. |

### mouseDown

Check whether a mouse button pressed in the scene viewport is still held.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `button` | `integer` | Mouse button ID from g_input.MOUSE. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `boolean` | True while the button is held, including during a drag outside the viewport. |

### mouseLook

Request relative mouse mode for this frame. Call once per tick during gameplay and omit in menus to release the pointer. Browsers may require a click.

**Returns:**

| Type | Description |
| ---- | ----------- |
| `number` | Horizontal movement this frame, positive to the right. |
| `number` | Vertical movement this frame, positive down. |
| `boolean` | Whether the player has captured the mouse. |

### mousePosition

Read the mouse position in viewport coordinates with the origin at the top left.

**Returns:**

| Type | Description |
| ---- | ----------- |
| [`g_vec2`](vector.md) | Mouse position in UI pixels, or nil outside the focused scene viewport. |

### mousePressed

Check for a mouse press in the scene viewport since the last call to this callback.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `button` | `integer` | Mouse button ID from g_input.MOUSE. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `boolean` | True once each for tick and fixedTick after a press. |

### mouseReleased

Check for the release of a mouse button that was pressed in the scene viewport.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `button` | `integer` | Mouse button ID from g_input.MOUSE. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `boolean` | True once each for tick and fixedTick after a release, even if the pointer left the viewport. |

### mouseWheel

Read vertical scrolling over the viewport, including while the mouse is captured. Fixed steps receive accumulated scrolling once.

**Returns:**

| Type | Description |
| ---- | ----------- |
| `number` | Wheel delta, positive up and negative down. May be fractional. |

### touch

Read a finger independently of mouse emulation and camera gestures in tick. The first contact must start in the viewport.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `slot` | `integer` | 1 or 2. A finger keeps its slot until lifted. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| [`g_vec2`](vector.md) | Position in UI pixels relative to the viewport, or nil when inactive. |
| [`g_vec2`](vector.md) | Position where the finger first touched the screen. |
| `boolean` | True while held, false for one tick on release. |

### touchMode

Check whether the player is using touch controls.

**Returns:**

| Type | Description |
| ---- | ----------- |
| `boolean` | True after a touch in the viewport until a mouse button or key is pressed. |

### viewportRay

Read the world-space ray through the mouse position in the focused scene viewport.

**Returns:**

| Type | Description |
| ---- | ----------- |
| [`g_vec3`](vector.md) | World-space ray origin, or nil when the ray is unavailable. |
| [`g_vec3`](vector.md) | World-space ray direction, or nil when the ray is unavailable. |

