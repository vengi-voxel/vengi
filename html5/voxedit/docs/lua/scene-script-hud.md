# SceneScript HUD

Global: `g_hud`

## Functions

| Function | Description |
| -------- | ----------- |
| `fogOfWar(origin, cellSize, width, depth, layers, visibility)` | Shade the scene by world-space visibility for this update. The nearest layer applies above or below the grid. |
| `text(position, text)` | Add a label to the HUD for this scene update. |
| `worldLine(from, to, color)` | Add a world-space line segment to the HUD for this scene update. |
| `worldPolygon(anchor, toward, color, a, b, c, d)` | Draw a filled, camera-facing triangle or convex quad. Supply clockwise offsets in world units at the anchor depth. Local X points toward the projected target and local Y points down when X points right. |

## Detailed Documentation

### fogOfWar

Shade the scene by world-space visibility for this update. The nearest layer applies above or below the grid.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `origin` | [`g_vec3`](vector.md) | Minimum world corner. |
| `cellSize` | [`g_vec3`](vector.md) | Positive world size of one cell, Y is the layer height. |
| `width` | `integer` | Cells along X, 1 to 256. |
| `depth` | `integer` | Cells along Z, 1 to 256. |
| `layers` | `integer` | Layers along Y, 1 to 8. |
| `visibility` | `string` | One byte per cell, X fastest, then Z, then Y. 0 unknown, 128 explored, 255 visible. |

### text

Add a label to the HUD for this scene update.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `position` | [`g_vec2`](vector.md) | UI pixels from the top left of the scene viewport. |
| `text` | `string` | Label text, up to 256 bytes. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `boolean` | True if the label fits in the HUD's 32-label budget for this update. |

### worldLine

Add a world-space line segment to the HUD for this scene update.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `from` | [`g_vec3`](vector.md) | Start of the segment in world coordinates. |
| `to` | [`g_vec3`](vector.md) | End of the segment in world coordinates. |
| `color` | [`g_vec4`](vector.md) | Optional RGBA stroke in the range 0 to 1. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `boolean` | True if the segment fits in the shared budget of 256 lines and polygons per update. |

### worldPolygon

Draw a filled, camera-facing triangle or convex quad. Supply clockwise offsets in world units at the anchor depth. Local X points toward the projected target and local Y points down when X points right.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `anchor` | [`g_vec3`](vector.md) | World position of the local origin. |
| `toward` | [`g_vec3`](vector.md) | World position defining the local X direction. |
| `color` | [`g_vec4`](vector.md) | RGBA components from 0 to 1. |
| `a` | [`g_vec2`](vector.md) | First vertex offset. |
| `b` | [`g_vec2`](vector.md) | Second vertex offset. |
| `c` | [`g_vec2`](vector.md) | Third vertex offset. |
| `d` | [`g_vec2`](vector.md) | Fourth vertex offset for a quad. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `boolean` | True if the polygon fits in the shared budget of 256 lines and polygons per update. |

