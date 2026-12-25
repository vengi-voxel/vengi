# SceneGraph

Global: `g_scenegraph`

## Functions

| Function | Description |
| -------- | ----------- |
| `activeAnimation()` | Get the name of the active animation. |
| `addAnimation(name)` | Add a new animation to the scene graph. |
| `addData(name, mime, bytes, role)` | Add a uniquely named Data node under the scene root. Save as VENGI to keep it in the scene. |
| `align(padding)` | Align all nodes in the scene graph. |
| `animations()` | Get all animation names. |
| `data(name)` | Read a uniquely named embedded Data node. |
| `detectBodyPartSide(name)` | Detect left/right from a node name. |
| `duplicateAnimation(source, target)` | Duplicate an existing animation. |
| `get(id)` | Get a scene node by ID, or use the active node when the ID is omitted. |
| `getByName(name)` | Find a scene node by name. |
| `getByUUID(uuid)` | Find a scene node by UUID. |
| `getSetting(key)` | Read a local setting for this scene outside fixedTick. Updates at the same location keep their settings. |
| `hasAnimation(name)` | Check if an animation exists. |
| `identifyBodyPart(name)` | Map a node name to an animate.lua body-part key, or nil if unrecognized. |
| `identifyBodyPartSkipMessage()` | Message shown when a node name is not a recognized body part. |
| `loadState()` | Load the local save for this scene. Updates at the same location keep their save. |
| `modelIds(includeReferences)` | List models, optionally including model references. |
| `module(name)` | Load a uniquely named embedded Lua module. Scene scripts can also load built-in ai.* modules for behaviour trees. See SceneAI.md. |
| `new(name, regionOrType, visible, parentId)` | Create a model from a region or another node from its type name. Use addData for data and model:createReference for references in generators. |
| `nodeIds()` | List scene nodes excluding the root and embedded data. |
| `physicsTriggerEvents()` | Read the trigger events from the preceding physics step. The list is empty outside fixedTick. |
| `queryAABB(minX, minY, minZ, maxX, maxY, maxZ)` | Find visible models and references whose world-space bounding boxes touch or overlap a box. Empty voxels are included. |
| `querySphere(x, y, z, radius)` | Find visible models and references whose world-space bounding boxes touch or overlap a sphere. Empty voxels are included. |
| `raycast(x0, y0, z0, x1, y1, z1, ignoreId)` | Find the nearest solid voxel on a world-space segment. Coordinates are bounded to +/- 1048576. A ray starting inside a solid voxel hits at fraction zero with a zero normal. |
| `removeAnimation(name)` | Remove an animation and invalidate its keyframe handles. Removing the active animation selects the first remaining animation. Removing the last restores the default animation. Generator scripts only. |
| `saveState(data)` | Atomically replace this scene's local save in the player write path. |
| `setAnimation(name)` | Set the active animation. |
| `setSetting(key, value)` | Store a local setting outside fixedTick. Settings are separate from saveState and limited to 64 KiB per scene. |
| `simulationEnabled()` | Check whether scene simulation is enabled. |
| `updateTransforms()` | Update all transforms in the scene graph. |

## Detailed Documentation

### activeAnimation

Get the name of the active animation.

**Returns:**

| Type | Description |
| ---- | ----------- |
| `string` | The active animation name. |

### addAnimation

Add a new animation to the scene graph.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `name` | `string` | The animation name. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `boolean` | True if animation was added successfully. |

### addData

Add a uniquely named Data node under the scene root. Save as VENGI to keep it in the scene.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `name` | `string` | Name of the Data node. |
| `mime` | `string` | MIME type of the bytes. |
| `bytes` | `string` | Binary data, up to 1 MiB. |
| `role` | `string` | Optional Data node role. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `node` | The embedded Data node. |

### align

Align all nodes in the scene graph.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `padding` | `integer` | Padding between nodes (optional, default 2). |

### animations

Get all animation names.

**Returns:**

| Type | Description |
| ---- | ----------- |
| `table` | A table of animation names. |

### data

Read a uniquely named embedded Data node.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `name` | `string` | Data node name. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `string` | Embedded bytes, or nil. |
| `string` | MIME type on success. |

### detectBodyPartSide

Detect left/right from a node name.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `name` | `string` | The node name. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `string` | 'left', 'right', or nil. |

### duplicateAnimation

Duplicate an existing animation.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `source` | `string` | The source animation name. |
| `target` | `string` | The new animation name. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `boolean` | True if animation was duplicated successfully. |

### get

Get a scene node by ID, or use the active node when the ID is omitted.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `id` | `integer` | Scene node ID. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `node` | Matching node, or nil. |

### getByName

Find a scene node by name.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `name` | `string` | Exact node name. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `node` | Matching node, or nil. |

### getByUUID

Find a scene node by UUID.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `uuid` | `string` | Node UUID. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `node` | Matching node, or nil. |

### getSetting

Read a local setting for this scene outside fixedTick. Updates at the same location keep their settings.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `key` | `string` | Setting name, 1 to 64 bytes. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `string` | Saved value or nil if missing. |
| `string` | read_failed if the settings could not be read. |

### hasAnimation

Check if an animation exists.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `name` | `string` | The animation name. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `boolean` | True if animation exists. |

### identifyBodyPart

Map a node name to an animate.lua body-part key, or nil if unrecognized.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `name` | `string` | The node name. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `string` | Body-part key (torso, head, left_arm, ...) or nil. |

### identifyBodyPartSkipMessage

Message shown when a node name is not a recognized body part.

**Returns:**

| Type | Description |
| ---- | ----------- |
| `string` | The skip/error message. |

### loadState

Load the local save for this scene. Updates at the same location keep their save.

**Returns:**

| Type | Description |
| ---- | ----------- |
| `string` | Saved bytes. Returns nil if there is no save. |
| `string` | read_failed if an existing save could not be read. |

### modelIds

List models, optionally including model references.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `includeReferences` | `boolean` | Include references (default false). |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `table` | Array of numeric node IDs. |

### module

Load a uniquely named embedded Lua module. Scene scripts can also load built-in ai.* modules for behaviour trees. See SceneAI.md.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `name` | `string` | Scene module name. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `table` | Module exports. |

### new

Create a model from a region or another node from its type name. Use addData for data and model:createReference for references in generators.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `name` | `string` | Node name. |
| `regionOrType` | `region or string` | Model bounds or a node type such as Group (default), Camera, Point, Light or ParticleEmitter. |
| `visible` | `boolean` | Whether the node is visible (default true). |
| `parentId` | `integer` | Numeric parent ID (default active node). |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `node` | The newly created node. |

### nodeIds

List scene nodes excluding the root and embedded data.

**Returns:**

| Type | Description |
| ---- | ----------- |
| `table` | Array of numeric node IDs. |

### physicsTriggerEvents

Read the trigger events from the preceding physics step. The list is empty outside fixedTick.

**Returns:**

| Type | Description |
| ---- | ----------- |
| `table` | Events with type (begin or end), trigger (node ID) and body (node ID). A removed node may appear in an end event. |

### queryAABB

Find visible models and references whose world-space bounding boxes touch or overlap a box. Empty voxels are included.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `minX` | `number` | Minimum X. |
| `minY` | `number` | Minimum Y. |
| `minZ` | `number` | Minimum Z. |
| `maxX` | `number` | Maximum X. |
| `maxY` | `number` | Maximum Y. |
| `maxZ` | `number` | Maximum Z. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `table` | Array of node IDs in unspecified order. |

### querySphere

Find visible models and references whose world-space bounding boxes touch or overlap a sphere. Empty voxels are included.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `x` | `number` | Center X. |
| `y` | `number` | Center Y. |
| `z` | `number` | Center Z. |
| `radius` | `number` | Radius from 0 to 1048576. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `table` | Array of node IDs in unspecified order. |

### raycast

Find the nearest solid voxel on a world-space segment. Coordinates are bounded to +/- 1048576. A ray starting inside a solid voxel hits at fraction zero with a zero normal.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `x0` | `number` | Start X coordinate. |
| `y0` | `number` | Start Y coordinate. |
| `z0` | `number` | Start Z coordinate. |
| `x1` | `number` | End X coordinate. |
| `y1` | `number` | End Y coordinate. |
| `z1` | `number` | End Z coordinate. |
| `ignoreId` | `integer` | Node ID to exclude. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `integer` | Hit node ID, or nil on a miss. |
| `number` | Segment fraction from 0 to 1. |
| `number` | World-space X coordinate. |
| `number` | World-space Y coordinate. |
| `number` | World-space Z coordinate. |
| `number` | Unit normal X component. |
| `number` | Unit normal Y component. |
| `number` | Unit normal Z component. |

### removeAnimation

Remove an animation and invalidate its keyframe handles. Removing the active animation selects the first remaining animation. Removing the last restores the default animation. Generator scripts only.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `name` | `string` | Animation name. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `boolean` | True if the animation existed and was removed. |

### saveState

Atomically replace this scene's local save in the player write path.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `data` | `string` | 1 to 65536 bytes to save. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `boolean` | True if the save was written. |

### setAnimation

Set the active animation.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `name` | `string` | The animation name. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `boolean` | True if animation was set successfully. |

### setSetting

Store a local setting outside fixedTick. Settings are separate from saveState and limited to 64 KiB per scene.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `key` | `string` | Setting name, 1 to 64 bytes. |
| `value` | `string` | Text up to 1024 bytes. Numbers are stored as text. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `boolean` | True if the setting was saved. |

### simulationEnabled

Check whether scene simulation is enabled.

**Returns:**

| Type | Description |
| ---- | ----------- |
| `boolean` | Current simulation mode. |

### updateTransforms

Update all transforms in the scene graph.

