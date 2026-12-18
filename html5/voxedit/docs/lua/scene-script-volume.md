# SceneScript Volume

## Methods

| Method | Description |
| ------ | ----------- |
| `setVoxel(x, y, z, color, normal)` | Write one voxel. |
| `voxel(x, y, z)` | Read one voxel. |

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

