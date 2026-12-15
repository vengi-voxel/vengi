# SceneScript HUD

Global: `g_hud`

## Functions

| Function | Description |
| -------- | ----------- |
| `text(position, text)` | Add a label to the HUD for this scene script step. |
| `worldLine(from, to)` | Add a world-space line segment to the HUD for this scene script step. |

## Detailed Documentation

### text

Add a label to the HUD for this scene script step.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `position` | [`g_vec2`](vector.md) | UI pixels from the top left of the scene viewport. |
| `text` | `string` | Label text, up to 256 bytes. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `boolean` | True if the label fits in the HUD's 32-label budget for this step. |

### worldLine

Add a world-space line segment to the HUD for this scene script step.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `from` | [`g_vec3`](vector.md) | Start of the segment in world coordinates. |
| `to` | [`g_vec3`](vector.md) | End of the segment in world coordinates. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `boolean` | True if the segment fits in the HUD's 256-line budget for this step. |

