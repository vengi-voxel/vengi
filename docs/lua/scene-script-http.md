# SceneScript HTTP

Global: `g_http`

## Functions

| Function | Description |
| -------- | ----------- |
| `applyMap(target)` | Consume the ready map, copying only its voxels and palette into a model of the same region. |
| `cancelMap()` | Discard a pending, failed or ready map before requesting another. |
| `get(url, headers)` | Perform a synchronous HTTP GET request. Use getAsync in a browser. |
| `getAsync(url, headers)` | Start an HTTP GET without blocking. The app dispatches completion each frame. |
| `getMap(id)` | Poll for a sibling `scene--id.vengi`. SceneGame uses same-origin HTTP on the web and local files on desktop. The map must contain one model with map_id and layout properties. |
| `patch(url, body, headers)` | Perform a synchronous HTTP PATCH request. Use the async variant in a browser. |
| `patchAsync(url, body, headers)` | Start an HTTP PATCH without blocking. The app dispatches completion each frame. |
| `post(url, body, headers)` | Perform a synchronous HTTP POST request. Use the async variant in a browser. |
| `postAsync(url, body, headers)` | Start an HTTP POST without blocking. The app dispatches completion each frame. |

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

### get

Perform a synchronous HTTP GET request. Use getAsync in a browser.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `url` | `string` | The URL to request. |
| `headers` | `table` | Optional headers table. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| [`stream`](stream.md) | Response body as stream. |
| `table` | Response headers. |

### getAsync

Start an HTTP GET without blocking. The app dispatches completion each frame.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `url` | `string` | The URL to request. |
| `headers` | `table` | Optional request headers. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| [`httpRequest`](httprequest.md) | Use ready() and response(). Collection cancels the request. |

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

### patch

Perform a synchronous HTTP PATCH request. Use the async variant in a browser.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `url` | `string` | The URL to request. |
| `body` | `string` | Request body bytes. |
| `headers` | `table` | Optional request headers. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| [`stream`](stream.md) | Response body as stream. |
| `table` | Response headers. |

### patchAsync

Start an HTTP PATCH without blocking. The app dispatches completion each frame.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `url` | `string` | The URL to request. |
| `body` | `string` | Request body bytes. |
| `headers` | `table` | Optional request headers. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| [`httpRequest`](httprequest.md) | Use ready() and response(). Collection cancels the request. |

### post

Perform a synchronous HTTP POST request. Use the async variant in a browser.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `url` | `string` | The URL to request. |
| `body` | `string` | Request body bytes. |
| `headers` | `table` | Optional request headers. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| [`stream`](stream.md) | Response body as stream. |
| `table` | Response headers. |

### postAsync

Start an HTTP POST without blocking. The app dispatches completion each frame.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `url` | `string` | The URL to request. |
| `body` | `string` | Request body bytes. |
| `headers` | `table` | Optional request headers. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| [`httpRequest`](httprequest.md) | Use ready() and response(). Collection cancels the request. |

