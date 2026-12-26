# SceneScript Palette

## Methods

| Method | Description |
| ------ | ----------- |
| `rgba(index)` | Read the color at a palette index. |
| `setColor(index, r, g, b, a)` | Set a color in the palette. |

## Detailed Documentation

### rgba

Read the color at a palette index.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `index` | `integer` | Palette index. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `integer` | Red component. |
| `integer` | Green component. |
| `integer` | Blue component. |
| `integer` | Alpha component. |

### setColor

Set a color in the palette.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `index` | `integer` | The color index (0-255). |
| `r` | `integer` | Red component (0-255). |
| `g` | `integer` | Green component (0-255). |
| `b` | `integer` | Blue component (0-255). |
| `a` | `integer` | Alpha component (0-255, default 255). |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `boolean` | True if the palette changed. |

