# SceneScript Volume

## Methods

| Method | Description |
| ------ | ----------- |
| `setVoxel(x, y, z, color, normal)` | Write one voxel. |
| `trace(x0, y0, z0, x1, y1, z1)` | Trace a model-space segment against this volume, even when hidden. |
| `visibilityMask(x, y, z, ...)` | Trace from one model-space point to multiple targets against this volume, even when hidden. Each ray costs the same query work as trace. |
| `voxel(x, y, z)` | Read one voxel. |
| `walkPath(start, goal, height, radius, occupied, budget, stepCost, queryLimit)` | Find a supported eight-direction A* path in model space. Diagonals require both adjacent footprints to be clear on the same level. Single-cell walkers can climb one voxel on straight steps. |

## Detailed Documentation

### setVoxel

Write one voxel.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `x` | `integer` | Voxel X coordinate. |
| `y` | `integer` | Voxel Y coordinate. |
| `z` | `integer` | Voxel Z coordinate. |
| `color` | `integer` | Palette index or -1 for air. Defaults to 1. |
| `normal` | `integer` | Normal index. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `boolean` | True if the voxel changed. |

### trace

Trace a model-space segment against this volume, even when hidden.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `x0` | `number` | Start X. |
| `y0` | `number` | Start Y. |
| `z0` | `number` | Start Z. |
| `x1` | `number` | End X. |
| `y1` | `number` | End Y. |
| `z1` | `number` | End Z. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| [`ivec3`](vector.md) | First blocked cell, or nil. |

### visibilityMask

Trace from one model-space point to multiple targets against this volume, even when hidden. Each ray costs the same query work as trace.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `x` | `number` | Start X. |
| `y` | `number` | Start Y. |
| `z` | `number` | Start Z. |
| `...` | `number` | One or more target X, Y, Z triples. Up to 63 targets with 64-bit Lua integers. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `integer` | One bit per unobstructed ray. Bit 0 represents the first target. |

### voxel

Read one voxel.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `x` | `integer` | Voxel X coordinate. |
| `y` | `integer` | Voxel Y coordinate. |
| `z` | `integer` | Voxel Z coordinate. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `integer` | Palette index, or -1 for air. |

### walkPath

Find a supported eight-direction A* path in model space. Diagonals require both adjacent footprints to be clear on the same level. Single-cell walkers can climb one voxel on straight steps.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `start` | [`ivec3`](vector.md) | First free cell above the ground. |
| `goal` | [`ivec3`](vector.md) | Destination foot cell. |
| `height` | `integer` | Required clearance from 1 to 8 cells. |
| `radius` | `integer` | 0 for a walker, 1 to 3 for a flat square footprint of side 2 * radius + 1. |
| `occupied` | `table` | Array of up to 128 unavailable foot cells. |
| `budget` | `integer` | Optional maximum path cost from 0 to 65535. Without either cost parameter, use geometric distance. |
| `stepCost` | `integer` | Straight step cost from 1 to 255, default 1. Diagonal steps cost one more. |
| `queryLimit` | `integer` | Optional work limit for this search, 1 to 65536. Return nil when reached. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `table` | Array of cells including both endpoints, or nil if no path is found within 2048 nodes. |

