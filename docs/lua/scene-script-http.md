# SceneScript HTTP

Global: `g_http`

## Functions

| Function | Description |
| -------- | ----------- |
| `applyMap(target)` | Consume the ready map, copying only its voxels and palette into a model of the same region. |
| `cancelMap()` | Discard a pending, failed or ready map before requesting another. |
| `getMap(id)` | Poll for a sibling `scene--id.vengi`. SceneGame uses same-origin HTTP on the web and local files on desktop. The map must contain one model with map_id and layout properties. |

## Detailed Documentation

### applyMap

Consume the ready map, copying only its voxels and palette into a model of the same region.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `target` | `SceneGraphNode` | Destination model. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `boolean` | True on success. |

### cancelMap

Discard a pending, failed or ready map before requesting another.

### getMap

Poll for a sibling `scene--id.vengi`. SceneGame uses same-origin HTTP on the web and local files on desktop. The map must contain one model with map_id and layout properties.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `id` | `string` | 1-64 lowercase ASCII letters, digits, underscores or hyphens. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `string` | Layout to validate or nil. |
| `string` | pending, ready, failed, busy, invalid or unavailable. |

