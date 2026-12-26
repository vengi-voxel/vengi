# SceneScript I18N

Global: `g_i18n`

## Functions

| Function | Description |
| -------- | ----------- |
| `register(name)` | Load a supplemental gettext PO catalog from an embedded Data node. Replaces only the current scene catalog on success. |
| `translate(msgid)` | Look up a message in the scene catalog, then the application catalog. |
| `translateCtxt(context, msgid)` | Look up a message with gettext context. |

## Detailed Documentation

### register

Load a supplemental gettext PO catalog from an embedded Data node. Replaces only the current scene catalog on success.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `name` | `string` | Unique Data node name. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `boolean` | True if the catalog was loaded. |

### translate

Look up a message in the scene catalog, then the application catalog.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `msgid` | `string` | Source message. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `string` | Translation or original message. |

### translateCtxt

Look up a message with gettext context.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `context` | `string` | Translation context. |
| `msgid` | `string` | Source message. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `string` | Translation or original message. |

