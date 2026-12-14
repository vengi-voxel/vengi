# SceneGraphNode

## Methods

| Method | Description |
| ------ | ----------- |
| `addKeyFrame(frame, interpolation)` | Add a new keyframe at the specified frame. |
| `bounds(frame)` | World bounds of model geometry under this node, including hidden models and excluding points/empty groups. |
| `children()` | Get the child node UUIDs. |
| `clearSelection()` | Clear all selection flags from the node's volume. |
| `clone()` | Create a copy of the node. |
| `createReference(parentId)` | Create a ModelReference node that instances this model. Only Model nodes are referenceable. |
| `hasKeyFrameForFrame(frame)` | Check if a keyframe exists at the specified frame. |
| `hasNormalPalette()` | Check if the node has a normal palette. |
| `hide()` | Hide the node. |
| `id()` | Get the ID of the node. |
| `isCamera()` | Check if the node is a camera node. |
| `isGroup()` | Check if the node is a group node. |
| `isLocked()` | Check if the node is locked. |
| `isModel()` | Check if the node is a model node. |
| `isParticleEmitter()` | Check if the node is a particle emitter node. |
| `isPoint()` | Check if the node is a point node. |
| `isReference()` | Check if the node is a model reference node. |
| `isVisible()` | Check if the node is visible. |
| `keyFrame(index)` | Get a keyframe by index. |
| `keyFrameForFrame(frame)` | Get the keyframe for a specific frame number. |
| `lock()` | Lock the node. |
| `name()` | Get the name of the node. |
| `normalPalette()` | Get the normal palette of the node. |
| `numKeyFrames()` | Get the number of keyframes for the current animation. |
| `palette()` | Get the palette of the node. |
| `parent()` | Get the parent node UUID. |
| `physicsBodyType(type)` | Get or set the model's physics body type. |
| `physicsBounciness(value)` | Get or set the fraction of speed reflected along the blocked axis on impact. |
| `physicsMass(value)` | Get or set the mass used to convert an impulse to a change in velocity. |
| `pivot()` | Get the normalized pivot point of the node. |
| `property(key)` | Get a custom property from the node. |
| `region()` | Get the region of the model node. |
| `removeKeyFrame(index)` | Remove a keyframe by index. |
| `removeKeyFrameForFrame(frame)` | Remove the keyframe at the specified frame. |
| `removeUnusedColors(reindex)` | Remove unused colors from the node's palette. |
| `setName(name)` | Set the name of the node. |
| `setNormalPalette(normalpalette)` | Set the normal palette of the node. |
| `setPalette(palette, remap)` | Set the palette of the node. |
| `setPivot(pivot, translate)` | Set the pivot point of the node. |
| `setProperty(key, value)` | Set a custom property on the node. |
| `show()` | Show the node. |
| `unlock()` | Unlock the node. |
| `uuid()` | Get the UUID of the node. |
| `volume()` | Get the volume of a model node. |

## Detailed Documentation

### addKeyFrame

Add a new keyframe at the specified frame.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `frame` | `integer` | The frame number. |
| `interpolation` | `integer` | Interpolation type (optional, default Linear). |

**Returns:**

| Type | Description |
| ---- | ----------- |
| [`keyframe`](keyframe.md) | The newly created keyframe. |

### bounds

World bounds of model geometry under this node, including hidden models and excluding points/empty groups.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `frame` | `integer` | Animation frame (optional, default 0). |

**Returns:**

| Type | Description |
| ---- | ----------- |
| [`vec3`](vector.md) | Lower corner, or nil if there is no model geometry. |
| [`vec3`](vector.md) | Upper corner (exclusive voxel edges). |

### children

Get the child node UUIDs.

**Returns:**

| Type | Description |
| ---- | ----------- |
| `table` | A table of child node UUID strings. |

### clearSelection

Clear all selection flags from the node's volume.

### clone

Create a copy of the node.

**Returns:**

| Type | Description |
| ---- | ----------- |
| `node` | The cloned node. |

### createReference

Create a ModelReference node that instances this model. Only Model nodes are referenceable.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `parentId` | `integer` | Optional parent node id (-1 = same parent as the source). |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `node` | The new ModelReference node. |

### hasKeyFrameForFrame

Check if a keyframe exists at the specified frame.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `frame` | `integer` | The frame number. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `boolean` | True if keyframe exists. |

### hasNormalPalette

Check if the node has a normal palette.

**Returns:**

| Type | Description |
| ---- | ----------- |
| `boolean` | True if the node has a normal palette. |

### hide

Hide the node.

### id

Get the ID of the node.

**Returns:**

| Type | Description |
| ---- | ----------- |
| `integer` | The node ID. |

### isCamera

Check if the node is a camera node.

**Returns:**

| Type | Description |
| ---- | ----------- |
| `boolean` | True if this is a camera node. |

### isGroup

Check if the node is a group node.

**Returns:**

| Type | Description |
| ---- | ----------- |
| `boolean` | True if this is a group node. |

### isLocked

Check if the node is locked.

**Returns:**

| Type | Description |
| ---- | ----------- |
| `boolean` | True if node is locked. |

### isModel

Check if the node is a model node.

**Returns:**

| Type | Description |
| ---- | ----------- |
| `boolean` | True if this is a model node. |

### isParticleEmitter

Check if the node is a particle emitter node.

**Returns:**

| Type | Description |
| ---- | ----------- |
| `boolean` | True if this is a particle emitter node. |

### isPoint

Check if the node is a point node.

**Returns:**

| Type | Description |
| ---- | ----------- |
| `boolean` | True if this is a point node. |

### isReference

Check if the node is a model reference node.

**Returns:**

| Type | Description |
| ---- | ----------- |
| `boolean` | True if this is a reference node. |

### isVisible

Check if the node is visible.

**Returns:**

| Type | Description |
| ---- | ----------- |
| `boolean` | True if node is visible. |

### keyFrame

Get a keyframe by index.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `index` | `integer` | The keyframe index. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| [`keyframe`](keyframe.md) | The keyframe. |

### keyFrameForFrame

Get the keyframe for a specific frame number.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `frame` | `integer` | The frame number. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| [`keyframe`](keyframe.md) | The keyframe. |

### lock

Lock the node.

### name

Get the name of the node.

**Returns:**

| Type | Description |
| ---- | ----------- |
| `string` | The node name. |

### normalPalette

Get the normal palette of the node.

**Returns:**

| Type | Description |
| ---- | ----------- |
| [`normalpalette`](normalpalette.md) | The node's normal palette. |

### numKeyFrames

Get the number of keyframes for the current animation.

**Returns:**

| Type | Description |
| ---- | ----------- |
| `integer` | The number of keyframes. |

### palette

Get the palette of the node.

**Returns:**

| Type | Description |
| ---- | ----------- |
| [`palette`](palette.md) | The node's palette. |

### parent

Get the parent node UUID.

**Returns:**

| Type | Description |
| ---- | ----------- |
| `string` | The parent node UUID, or empty if the node has no parent. |

### physicsBodyType

Get or set the model's physics body type.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `type` | `string` | Optional body type: none, static or kinematic. The default is none. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `string` | The node's physics body type. |

### physicsBounciness

Get or set the fraction of speed reflected along the blocked axis on impact.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `value` | `number` | Optional bounciness between 0 and 1. The default is 0. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `number` | The node's bounciness. |

### physicsMass

Get or set the mass used to convert an impulse to a change in velocity.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `value` | `number` | Optional mass between 0.01 and 1000. The default is 1. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `number` | The node's mass. |

### pivot

Get the normalized pivot point of the node.

**Returns:**

| Type | Description |
| ---- | ----------- |
| [`vec3`](vector.md) | The pivot point (normalized 0-1 range). |

### property

Get a custom property from the node.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `key` | `string` | The property key. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `string` | The property value. |

### region

Get the region of the model node.

**Returns:**

| Type | Description |
| ---- | ----------- |
| [`region`](region.md) | The node's region. |

### removeKeyFrame

Remove a keyframe by index.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `index` | `integer` | The keyframe index. |

### removeKeyFrameForFrame

Remove the keyframe at the specified frame.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `frame` | `integer` | The frame number. |

### removeUnusedColors

Remove unused colors from the node's palette.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `reindex` | `boolean` | Compact the palette and remap voxel color indices (optional, default true). |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `boolean` | True if unused colors were removed. |

### setName

Set the name of the node.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `name` | `string` | The new name. |

### setNormalPalette

Set the normal palette of the node.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `normalpalette` | [`normalpalette`](normalpalette.md) | The new normal palette. |

### setPalette

Set the palette of the node.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `palette` | [`palette`](palette.md) | The new palette. |
| `remap` | `boolean` | Remap existing colors (optional, default false). |

### setPivot

Set the pivot point of the node.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `pivot` | [`vec3`](vector.md) | The new pivot point. |
| `translate` | `boolean` | Whether to compensate the translation when changing the pivot. Default is true. |

### setProperty

Set a custom property on the node.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `key` | `string` | The property key. |
| `value` | `string` | The property value. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `boolean` | True if property was set successfully. |

### show

Show the node.

### unlock

Unlock the node.

### uuid

Get the UUID of the node.

**Returns:**

| Type | Description |
| ---- | ----------- |
| `string` | The node UUID. |

### volume

Get the volume of a model node.

**Returns:**

| Type | Description |
| ---- | ----------- |
| [`volume`](volume.md) | The volume. |

