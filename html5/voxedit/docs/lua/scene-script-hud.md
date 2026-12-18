# SceneScript HUD

Global: `g_hud`

## Functions

| Function | Description |
| -------- | ----------- |
| `text(position, text)` | Add a label to the HUD for this scene update. |
| `worldArrow(from, to, length, anchorTip, style)` | Draw an arrow anchored in the scene with a fixed screen length. |
| `worldLine(from, to)` | Add a world-space line segment to the HUD for this scene update. |

## Detailed Documentation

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

### worldArrow

Draw an arrow anchored in the scene with a fixed screen length.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `from` | [`g_vec3`](vector.md) | World-space anchor. |
| `to` | [`g_vec3`](vector.md) | A world-space point indicating the direction. |
| `length` | `number` | Arrow length in UI pixels. |
| `anchorTip` | `boolean` | Place the tip at the anchor instead of the tail. |
| `style` | `string` | arrow, band or marker. A band has no head and a marker draws only the head. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `boolean` | True if the arrow fits in the HUD's 256-line and arrow budget. |

### worldLine

Add a world-space line segment to the HUD for this scene update.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `from` | [`g_vec3`](vector.md) | Start of the segment in world coordinates. |
| `to` | [`g_vec3`](vector.md) | End of the segment in world coordinates. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `boolean` | True if the segment fits in the HUD's 256-line budget for this update. |

