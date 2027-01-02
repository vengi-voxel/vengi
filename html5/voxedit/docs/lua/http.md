# HTTP

Global: `g_http`

## Functions

| Function | Description |
| -------- | ----------- |
| `get(url, headers)` | Perform a synchronous HTTP GET request. Use getAsync in a browser. |
| `getAsync(url, headers)` | Start an HTTP GET without blocking. The app dispatches completion each frame. |
| `patch(url, body, headers)` | Perform a synchronous HTTP PATCH request. Use the async variant in a browser. |
| `patchAsync(url, body, headers)` | Start an HTTP PATCH without blocking. The app dispatches completion each frame. |
| `post(url, body, headers)` | Perform a synchronous HTTP POST request. Use the async variant in a browser. |
| `postAsync(url, body, headers)` | Start an HTTP POST without blocking. The app dispatches completion each frame. |

## Detailed Documentation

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

