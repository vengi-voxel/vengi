# SceneScript Network

Global: `g_net`

## Functions

| Function | Description |
| -------- | ----------- |
| `receive()` | Consume one play session event. Returns nil when the event queue is empty. |
| `send(peer, payload)` | Queue a message on the play session's channel. |
| `status()` | Read the current play session's network role and local peer ID. |

## Detailed Documentation

### receive

Consume one play session event. Returns nil when the event queue is empty.

**Returns:**

| Type | Description |
| ---- | ----------- |
| `string` | connected, disconnected or message. |
| `integer` | Transport-assigned peer ID. |
| `string` | Message text, or an empty string for connection events. |
| `string` | Disconnect reason when available, e.g. closed, handshake_timeout, invalid_frame or receive_failed. |

### send

Queue a message on the play session's channel.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `peer` | `integer` | Peer ID. The host can broadcast with g_net.BROADCAST (-1). Clients send to g_net.HOST (0). |
| `payload` | `string` | Message text, from 1 through 65536 bytes, without NUL characters. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `boolean` | True if the message was queued. |
| `string` | On failure only. invalid_payload, offline, not_connected, invalid_peer, unknown_peer, queue_full or send_failed. |

### status

Read the current play session's network role and local peer ID.

**Returns:**

| Type | Description |
| ---- | ----------- |
| `string` | offline, host or client. |
| `integer` | Local peer ID, or -1 before the handshake completes. |
| `string` | offline, listening, resolving, connecting, handshaking or connected. |

