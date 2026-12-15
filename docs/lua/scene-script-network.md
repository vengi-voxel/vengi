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

### send

Queue a message on the play session's channel.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `peer` | `integer` | Peer ID. The host can broadcast with -1. Clients send to 0. |
| `payload` | `string` | Message text, from 1 through 65536 bytes, without NUL characters. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `boolean` | True if the message was queued. |

### status

Read the current play session's network role and local peer ID.

**Returns:**

| Type | Description |
| ---- | ----------- |
| `string` | offline, host or client. |
| `integer` | Local peer ID, or -1 while disconnected. |

