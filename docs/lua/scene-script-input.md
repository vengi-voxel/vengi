# SceneScript Input

Global: `g_input`

## Functions

| Function | Description |
| -------- | ----------- |
| `down(key)` | Check whether a layout-dependent keycode from g_input.KEY is held for this simulation step. Without scene input, all keys read as up. |
| `modifiers()` | Read the held keyboard modifiers for this simulation step. Without scene input, the mask is zero. |

## Detailed Documentation

### down

Check whether a layout-dependent keycode from g_input.KEY is held for this simulation step. Without scene input, all keys read as up.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `key` | `integer` | Keyboard keycode. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `boolean` | True while the key is held. |

### modifiers

Read the held keyboard modifiers for this simulation step. Without scene input, the mask is zero.

**Returns:**

| Type | Description |
| ---- | ----------- |
| `integer` | Bitmask to test against g_input.MOD constants, such as SHIFT, CTRL or RSHIFT. |

