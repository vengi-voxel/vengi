# SceneGraphNode

## Methods

| Method | Description |
| ------ | ----------- |
| `addKeyFrame(frame, interpolation)` | Add a new keyframe at the specified frame. |
| `applyImpulse(x, y, z)` | Apply a world-space impulse to an active body. The body's mass determines the velocity change. |
| `bounds(frame)` | World bounds of model geometry under this node, including hidden models and excluding points/empty groups. |
| `childIds(role, recursive)` | List direct children in scene order, or traverse descendants level by level. |
| `clearSelection()` | Clear all selection flags from the node's volume. |
| `clone()` | Create a copy of the node. |
| `createReference(parentId)` | Create a ModelReference node that instances this model. Only Model nodes are referenceable. |
| `emitParticles()` | Request one burst using the particle emitter node's settings and world transform. |
| `hasKeyFrameForFrame(frame)` | Check if a keyframe exists at the specified frame. |
| `hasNormalPalette()` | Check if the node has a normal palette. |
| `hide()` | Hide the node. |
| `id()` | Get the node ID. |
| `ikConstraint()` | Get the inverse kinematics constraint of the node. |
| `isCamera()` | Check if the node is a camera node. |
| `isGroup()` | Check if the node is a group node. |
| `isLocked()` | Check if the node is locked. |
| `isModel()` | Check if the node is a model node. |
| `isParticleEmitter()` | Check if the node is a particle emitter node. |
| `isPoint()` | Check if the node is a point node. |
| `isReference()` | Check if the node is a model reference node. |
| `isVisible()` | Read the node visibility flag. Animation keyframes can override it. |
| `keyFrame(index)` | Get a keyframe by index. |
| `keyFrameForFrame(frame)` | Get the keyframe for a specific frame number. |
| `localOrientation()` | Get the sampled orientation relative to the parent for the current animation frame. |
| `localPosition()` | Get the sampled position relative to the parent for the current animation frame. |
| `localScale()` | Get the sampled scale relative to the parent in the current animation frame. |
| `lock()` | Lock the node. |
| `metricCount(key, delta)` | Queue a change to a counter for this node and scene. |
| `metricGauge(key, value)` | Queue the current value of a measurement for this node and scene. |
| `name()` | Get the node name. |
| `normalPalette()` | Get the normal palette of the node. |
| `numKeyFrames()` | Get the number of keyframes for the current animation. |
| `palette()` | Get the palette of the node. |
| `parentId()` | Get the numeric ID of the parent node. |
| `physicsBodyType(type)` | Get or set the body type on a model or model reference. Changes take effect at the next physics step. |
| `physicsBounciness(value)` | Get or set the fraction of speed reflected along the blocked axis on impact. |
| `physicsColliderBounds(minX, minY, minZ, maxX, maxY, maxZ)` | Get or set local collider bounds before pivot and scale. Pass nil to restore automatic fitting. A capsule uses radius r for X/Z half-size and length/2 + r for Y half-size. |
| `physicsColliderShape(shape)` | Get or set the shape of the model's kinematic collider. |
| `physicsCollisionGroup(group)` | Get or set a collision exclusion group. Bodies with the same nonzero group do not collide. |
| `physicsCollisionLayers(layers)` | Get or set which of the 16 collision layers this body belongs to. |
| `physicsCollisionMask(mask)` | Get or set which layers this body accepts. Each body's mask must include a layer of the other body. |
| `physicsContacts()` | Read the body's contacts from the last simulation step. |
| `physicsFriction(value)` | Get or set how quickly the body slows down on the ground. |
| `physicsMass(value)` | Get or set the body mass. |
| `physicsRotation()` | Read the simulated orientation and angular velocity in world space. |
| `physicsState()` | Read the simulated body state in world space. |
| `physicsStepUp(enabled)` | Get or set whether a grounded body can automatically step over low obstacles. |
| `physicsTrajectory(x, y, z, steps)` | Predict a world-space impulse using this collider and the current obstacle poses. Stop at the first new impact. |
| `pivot()` | Get the normalized pivot point of the node. |
| `playSound()` | Request one-shot playback of an audio data node using its volume and pitch. |
| `property(key)` | Read a node property. |
| `referenceId()` | Get the numeric ID of the model targeted by this reference. |
| `referenceUUID()` | Get the UUID of the model targeted by this reference. |
| `region()` | Get the region of the model node. |
| `removeIKConstraint()` | Remove the inverse kinematics constraint from the node. |
| `removeKeyFrame(index)` | Remove a keyframe by index. |
| `removeKeyFrameForFrame(frame)` | Remove the keyframe at the specified frame. |
| `removeProperty(key)` | Remove a property from a node. |
| `removeUnusedColors(reindex)` | Remove unused colors from the node's palette. |
| `resetPhysicsBody(position, orientation, velocity, angularVelocity)` | Move an active body to a free world-space position and clear its contacts. |
| `setIKConstraint(constraint)` | Set the node's inverse kinematics constraint. The end of a chain references a target node; the chain extends up to an anchor. Call g_scenegraph.updateTransforms() to solve it. |
| `setLocalOrientation(orientation)` | Set the local orientation of an unlocked node in the current animation frame. A missing keyframe starts from the sampled pose. Active physics bodies control their own orientation. SceneScript edits are undoable in VoxEdit. |
| `setLocalPosition(x, y, z)` | Set the translation of an unlocked scene node in the current animation frame. If needed, a new keyframe starts from the sampled pose. SceneScript edits are undoable in VoxEdit. Use applyImpulse to move an active kinematic body. |
| `setLocalScale(x, y, z)` | Set the local scale of an unlocked node in the current animation frame. A missing keyframe starts from the sampled pose. Active physics bodies cannot be scaled. |
| `setName(name)` | Set the name of the node. |
| `setNormalPalette(normalpalette)` | Set the normal palette of the node. |
| `setPalette(palette, remap)` | Set the palette of the node. |
| `setPivot(pivot, translate)` | Set the pivot point of the node. |
| `setProperty(key, value)` | Set a custom property on any node type. In game view, render_gray set to true displays the node and its descendants in grayscale. |
| `setVisible(visible)` | Set the node visibility flag. Animation keyframes can override it. |
| `show()` | Show the node. |
| `unlock()` | Unlock the node. |
| `uuid()` | Get the node UUID. |
| `volume()` | Get the volume of a model node. |
| `worldOrientation()` | Get the world orientation for the current animation frame, including any simulated rotation. |
| `worldPosition()` | Get the world-space position for the current animation frame, including the simulated transform when applicable. |

## Detailed Documentation

### addKeyFrame

Add a new keyframe at the specified frame.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `frame` | `integer` | The frame number. |
| `interpolation` | `string` | Interpolation name as in setInterpolation (optional, default Linear). |

**Returns:**

| Type | Description |
| ---- | ----------- |
| [`keyframe`](keyframe.md) | The newly created keyframe. |

### applyImpulse

Apply a world-space impulse to an active body. The body's mass determines the velocity change.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `x` | `number` | Impulse along X, from -128 to 128. |
| `y` | `number` | Impulse along Y, from -128 to 128. |
| `z` | `number` | Impulse along Z, from -128 to 128. |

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

### childIds

List direct children in scene order, or traverse descendants level by level.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `role` | `string` | Filter by the child role property. |
| `recursive` | `boolean` | Include descendants. Defaults to false. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `table` | Array of node IDs. |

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

### emitParticles

Request one burst using the particle emitter node's settings and world transform.

**Returns:**

| Type | Description |
| ---- | ----------- |
| `boolean` | Whether the request was queued by a running scene script. |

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

Get the node ID.

**Returns:**

| Type | Description |
| ---- | ----------- |
| `integer` | Node ID. |

### ikConstraint

Get the inverse kinematics constraint of the node.

**Returns:**

| Type | Description |
| ---- | ----------- |
| `table` | Constraint fields as described by setIKConstraint, or nil if disabled. |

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

Read the node visibility flag. Animation keyframes can override it.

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
| [`keyframe`](keyframe.md) | The keyframe or nil if no exact match exists. |

### keyFrameForFrame

Get the keyframe for a specific frame number.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `frame` | `integer` | The frame number. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| [`keyframe`](keyframe.md) | The keyframe or nil if no exact match exists. |

### localOrientation

Get the sampled orientation relative to the parent for the current animation frame.

**Returns:**

| Type | Description |
| ---- | ----------- |
| [`g_quat`](quat.md) | Local orientation. |

### localPosition

Get the sampled position relative to the parent for the current animation frame.

**Returns:**

| Type | Description |
| ---- | ----------- |
| [`g_vec3`](vector.md) | Local position. |

### localScale

Get the sampled scale relative to the parent in the current animation frame.

**Returns:**

| Type | Description |
| ---- | ----------- |
| [`g_vec3`](vector.md) | Local scale factors. |

### lock

Lock the node.

### metricCount

Queue a change to a counter for this node and scene.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `key` | `string` | 1 to 32 ASCII letters, digits or underscores. |
| `delta` | `integer` | Signed 32-bit change. Defaults to 1. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `boolean` | Whether the event was queued. |

### metricGauge

Queue the current value of a measurement for this node and scene.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `key` | `string` | 1 to 32 ASCII letters, digits or underscores. |
| `value` | `integer` | Value from 0 to 2147483647. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `boolean` | Whether the event was queued. |

### name

Get the node name.

**Returns:**

| Type | Description |
| ---- | ----------- |
| `string` | Node name. |

### normalPalette

Get the normal palette of the node.

**Returns:**

| Type | Description |
| ---- | ----------- |
| [`normalpalette`](normalpalette.md) | Normal palette, or nil if unavailable. |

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
| [`palette`](palette.md) | Palette, or nil for non-model nodes and references. |

### parentId

Get the numeric ID of the parent node.

**Returns:**

| Type | Description |
| ---- | ----------- |
| `integer` | Parent ID, or nil for the root. |

### physicsBodyType

Get or set the body type on a model or model reference. Changes take effect at the next physics step.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `type` | `string` | none, static, kinematic or trigger. Triggers detect kinematic bodies without blocking them, even when hidden. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `string` | Current body type. |

### physicsBounciness

Get or set the fraction of speed reflected along the blocked axis on impact.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `value` | `number` | Bounciness between 0 and 1. Defaults to 0. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `number` | Current bounciness. |

### physicsColliderBounds

Get or set local collider bounds before pivot and scale. Pass nil to restore automatic fitting. A capsule uses radius r for X/Z half-size and length/2 + r for Y half-size.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `minX` | `number` | Minimum X, or nil to reset. |
| `minY` | `number` | Minimum Y. |
| `minZ` | `number` | Minimum Z. |
| `maxX` | `number` | Maximum X. |
| `maxY` | `number` | Maximum Y. |
| `maxZ` | `number` | Maximum Z. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `number` | Minimum X, or nil for automatic fitting. |
| `number` | Minimum Y. |
| `number` | Minimum Z. |
| `number` | Maximum X. |
| `number` | Maximum Y. |
| `number` | Maximum Z. |

### physicsColliderShape

Get or set the shape of the model's kinematic collider.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `shape` | `string` | box, sphere or capsule. A sphere uses half of the largest collider dimension. A capsule extends along local Y and uses half of the larger X/Z dimension as its radius. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `string` | Current collider shape. |

### physicsCollisionGroup

Get or set a collision exclusion group. Bodies with the same nonzero group do not collide.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `group` | `integer` | Optional group ID in [0, 65535]. Zero applies no group exclusion. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `integer` | Current collision group. |

### physicsCollisionLayers

Get or set which of the 16 collision layers this body belongs to.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `layers` | `integer` | Layer bits in [0, 65535]. Defaults to 1. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `integer` | Current layer bits. |

### physicsCollisionMask

Get or set which layers this body accepts. Each body's mask must include a layer of the other body.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `mask` | `integer` | Accepted layer bits in [0, 65535]. Defaults to 65535. Zero disables contacts. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `integer` | Current mask bits. |

### physicsContacts

Read the body's contacts from the last simulation step.

**Returns:**

| Type | Description |
| ---- | ----------- |
| `boolean` | Contact along world X, or nil without an active body. |
| `boolean` | Contact along world Y. |
| `boolean` | Contact along world Z. |
| `boolean` | Whether the body exchanged an impulse with another body during the step. |

### physicsFriction

Get or set how quickly the body slows down on the ground.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `value` | `number` | Ground friction from 0 to 1. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `number` | Current ground friction. |

### physicsMass

Get or set the body mass.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `value` | `number` | Mass between 0.01 and 1000. Defaults to 1. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `number` | Current mass. |

### physicsRotation

Read the simulated orientation and angular velocity in world space.

**Returns:**

| Type | Description |
| ---- | ----------- |
| [`g_quat`](quat.md) | World orientation, or nil without an active body. |
| [`g_vec3`](vector.md) | World angular velocity in radians per second. |

### physicsState

Read the simulated body state in world space.

**Returns:**

| Type | Description |
| ---- | ----------- |
| `number` | X position, or nil without an active body. |
| `number` | Y position. |
| `number` | Z position. |
| `number` | X velocity. |
| `number` | Y velocity. |
| `number` | Z velocity. |
| `boolean` | Whether the body is grounded. |

### physicsStepUp

Get or set whether a grounded body can automatically step over low obstacles.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `enabled` | `boolean` | Allow automatic stepping. Enabled by default. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `boolean` | Current automatic stepping setting. |

### physicsTrajectory

Predict a world-space impulse using this collider and the current obstacle poses. Stop at the first new impact.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `x` | `number` | World impulse along X, from -128 to 128. |
| `y` | `number` | World impulse along Y, from -128 to 128. |
| `z` | `number` | World impulse along Z, from -128 to 128. |
| `steps` | `integer` | Number of 60 Hz simulation steps, from 1 to 180. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `table` | World-space g_vec3 positions from the launch point to the impact or horizon, or nil if no collider can be sampled. |

### pivot

Get the normalized pivot point of the node.

**Returns:**

| Type | Description |
| ---- | ----------- |
| [`vec3`](vector.md) | The pivot point (normalized 0-1 range). |

### playSound

Request one-shot playback of an audio data node using its volume and pitch.

**Returns:**

| Type | Description |
| ---- | ----------- |
| `boolean` | Whether the request was queued by a running scene script. |

### property

Read a node property.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `key` | `string` | Property name. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `string` | Property value, or nil if absent. |

### referenceId

Get the numeric ID of the model targeted by this reference.

**Returns:**

| Type | Description |
| ---- | ----------- |
| `integer` | Target ID, or nil if no target exists. |

### referenceUUID

Get the UUID of the model targeted by this reference.

**Returns:**

| Type | Description |
| ---- | ----------- |
| `string` | Target UUID for g_scenegraph.getByUUID, or nil for other node types. |

### region

Get the region of the model node.

**Returns:**

| Type | Description |
| ---- | ----------- |
| [`region`](region.md) | Region, or nil for non-model nodes and references. |

### removeIKConstraint

Remove the inverse kinematics constraint from the node.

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

### removeProperty

Remove a property from a node.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `key` | `string` | Property name. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `boolean` | True if the property existed and was removed. |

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

### resetPhysicsBody

Move an active body to a free world-space position and clear its contacts.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `position` | [`g_vec3`](vector.md) | World position of the model origin, as returned by worldPosition(). The destination must be clear of obstacles. |
| `orientation` | [`g_quat`](quat.md) | World orientation. Defaults to the current orientation. |
| `velocity` | [`g_vec3`](vector.md) | World linear velocity, with components from -128 to 128. Defaults to zero. |
| `angularVelocity` | [`g_vec3`](vector.md) | World angular velocity, up to 30 radians per second. Defaults to zero. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `boolean` | Whether an active body was reset to a valid position. |

### setIKConstraint

Set the node's inverse kinematics constraint. The end of a chain references a target node; the chain extends up to an anchor. Call g_scenegraph.updateTransforms() to solve it.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `constraint` | `table` | Optional fields: effector (target node ID, -1 for no target), anchor (boolean), visible (boolean), rollMin and rollMax (radians), swingLimits (array of tables with yaw, pitch and radius in radians). |

### setLocalOrientation

Set the local orientation of an unlocked node in the current animation frame. A missing keyframe starts from the sampled pose. Active physics bodies control their own orientation. SceneScript edits are undoable in VoxEdit.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `orientation` | [`g_quat`](quat.md) | Finite, nonzero quaternion. It is normalized before use. |

### setLocalPosition

Set the translation of an unlocked scene node in the current animation frame. If needed, a new keyframe starts from the sampled pose. SceneScript edits are undoable in VoxEdit. Use applyImpulse to move an active kinematic body.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `x` | `number` | Local X coordinate, bounded to +/- 1048576. |
| `y` | `number` | Local Y coordinate, bounded to +/- 1048576. |
| `z` | `number` | Local Z coordinate, bounded to +/- 1048576. |

### setLocalScale

Set the local scale of an unlocked node in the current animation frame. A missing keyframe starts from the sampled pose. Active physics bodies cannot be scaled.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `x` | `number` | Positive X scale up to 1048576. |
| `y` | `number` | Positive Y scale up to 1048576. |
| `z` | `number` | Positive Z scale up to 1048576. |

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
| `pivot` | [`vec3`](vector.md) | The new pivot point as a vec3 or three coordinates x, y, z. |
| `translate` | `boolean` | Whether to compensate the translation when changing the pivot. Default is true. |

### setProperty

Set a custom property on any node type. In game view, render_gray set to true displays the node and its descendants in grayscale.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `key` | `string` | The property key. |
| `value` | `string` | The property value. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `boolean` | True if the property changed. |

### setVisible

Set the node visibility flag. Animation keyframes can override it.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `visible` | `boolean` | Whether the node should be visible. |

### show

Show the node.

### unlock

Unlock the node.

### uuid

Get the node UUID.

**Returns:**

| Type | Description |
| ---- | ----------- |
| `string` | Node UUID. |

### volume

Get the volume of a model node.

**Returns:**

| Type | Description |
| ---- | ----------- |
| [`volume`](volume.md) | Volume, or nil for non-model nodes and references. |

### worldOrientation

Get the world orientation for the current animation frame, including any simulated rotation.

**Returns:**

| Type | Description |
| ---- | ----------- |
| [`g_quat`](quat.md) | World orientation. |

### worldPosition

Get the world-space position for the current animation frame, including the simulated transform when applicable.

**Returns:**

| Type | Description |
| ---- | ----------- |
| [`g_vec3`](vector.md) | World-space position. |

