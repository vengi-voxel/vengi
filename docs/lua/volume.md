# Volume

## Methods

| Method | Description |
| ------ | ----------- |
| `clear()` | Clear all voxels in the volume (set to air). |
| `containsPoint(x, y, z)` | Check if a point is inside the volume's region bounds (inclusive). |
| `crop()` | Crop the volume to remove empty space around the voxels. |
| `downsampleOpaque(lod)` | Downsample opaque (non-transparent) voxels of the volume by a power-of-two factor (1 << lod). |
| `erasePlane(x, y, z, face, groundColor, thickness)` | Erase connected voxels on a plane starting from a position. |
| `extrudePlane(x, y, z, face, groundColor, newColor, thickness)` | Extrude a plane of connected voxels from a position. |
| `fill(color, overwrite)` | Fill the entire volume with the specified color index. |
| `fillHollow(color)` | Fill hollow areas in the volume with the specified voxel color. |
| `fillPlane(image, searchVoxelColor, x, y, z, face)` | Fill a plane at the given position using colors from an image. |
| `findSurfaceNear(u, v, refW, tolerance, face)` | Find the exposed surface voxel depth nearest to a reference depth in a column. |
| `flags(x, y, z)` | Get the flags of the voxel at the specified coordinates. |
| `hollow()` | Make the volume hollow by removing interior voxels. |
| `importColoredHeightmap(image, underground)` | Import a colored heightmap image into the volume. |
| `importHeightmap(image, underground, surface)` | Import a heightmap image into the volume. |
| `importImageAsVolume(texture, depthmap, palette, thickness, bothSides)` | Import an image as a 3D volume using depth information. |
| `isAir(x, y, z)` | Check if the voxel at the given position is air (empty). |
| `isEmpty(minsx, minsy, minsz, maxsx, maxsy, maxsz)` | Check if a region is empty (contains only air). |
| `isSelected(x, y, z)` | Check whether the voxel at the specified coordinates is selected (has the outline flag). |
| `isSurface(x, y, z)` | Check if a voxel is a surface voxel (solid with at least one exposed air face). |
| `isTouching(x, y, z, connectivity)` | Check if a position is touching (adjacent to) a solid voxel. |
| `lassoContains(path, pu, pv, uAxis, vAxis)` | Test whether a 2D point lies inside a polygon defined by a path of 3D positions, projected onto the given axis plane. |
| `lineDrapeSurface(ax, ay, az, bx, by, bz, face, width, callback)` | Mark voxels along a line draped over the visible surface between two endpoints. The callback is called with (x, y, z) for each selected voxel. |
| `lineMarkSolid(ax, ay, az, bx, by, bz, width, callback)` | Mark solid voxels along a straight 3D line between two endpoints within the given width. The callback is called with (x, y, z) for each selected voxel. |
| `merge(source)` | Merge another volume into this one. |
| `mirrorAxis(axis)` | Mirror the volume along the specified axis. |
| `move(x, y, z)` | Move the voxels within the volume by the specified offset. |
| `normal(x, y, z)` | Get the normal palette index of the voxel at the specified coordinates. |
| `overridePlane(x, y, z, face, color, thickness)` | Override existing voxels on a plane with a new color. |
| `paintPlane(x, y, z, face, searchColor, replaceColor)` | Paint connected voxels on a plane with a new color. |
| `pathfinder(startX, startY, startZ, endX, endY, endZ, connectivity, hBias, maxNodes)` | Find a path over existing voxels between two points using A* pathfinding. The path walks over the surface of solid voxels. |
| `region()` | Get the region of the volume. |
| `remapToPalette(oldPalette, newPalette, skipColorIndex)` | Remap all voxel colors from an old palette to a new palette. |
| `renderIsometricImage(face)` | Render an isometric view of the volume to an image. Voxels with a normal index use the node normal palette for shading. |
| `renderToImage(face)` | Render the volume to a 2D image from the given face direction. |
| `resize(w, h, d, extendMins)` | Resize the volume by the specified amounts. |
| `rotateAxis(axis)` | Rotate the volume 90 degrees around the specified axis. |
| `rotateDegrees(angleX, angleY, angleZ, pivotX, pivotY, pivotZ)` | Rotate the volume by the given angles in degrees. |
| `scale(scaleX, scaleY, scaleZ, pivotX, pivotY, pivotZ)` | Scale the volume by the given scale factors. |
| `scaleDown()` | Scale the volume down by a factor of 2, averaging the colors. |
| `scaleUp()` | Scale the volume up by a factor of 2. |
| `setNormal(x, y, z, normal)` | Set the normal index on an existing voxel at the specified coordinates. |
| `setSelected(x, y, z, selected)` | Set or clear the selection (outline flag) on a solid voxel at the specified coordinates. Air voxels cannot be selected. |
| `setVoxel(x, y, z, color, normal)` | Set a voxel at the specified coordinates. |
| `text(font, text, x, y, z, size, thickness, spacing)` | Render text into the volume using a TrueType font. |
| `translate(x, y, z)` | Translate the region of the volume without moving the voxels. |
| `visitSlopeSurface(x, y, z, face, maxDeviation, sampleDistance, callback)` | Visit all surface voxels that lie on a slope plane starting from the given position. The visitor callback is called with (x, y, z) for each accepted voxel. |
| `visitSurface(callback)` | Visit all surface voxels in the volume. Surface voxels are solid voxels that have at least one air neighbor. |
| `voxel(x, y, z)` | Get the voxel at the specified coordinates. |

## Detailed Documentation

### clear

Clear all voxels in the volume (set to air).

### containsPoint

Check if a point is inside the volume's region bounds (inclusive).

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `x` | `integer` | The x coordinate. |
| `y` | `integer` | The y coordinate. |
| `z` | `integer` | The z coordinate. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `boolean` | True if the point is inside the volume region. |

### crop

Crop the volume to remove empty space around the voxels.

### downsampleOpaque

Downsample opaque (non-transparent) voxels of the volume by a power-of-two factor (1 << lod).

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `lod` | `integer` | Level of detail shift (step = 1 << lod, valid range 0..30, optional, default: 1). |

### erasePlane

Erase connected voxels on a plane starting from a position.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `x` | `integer` | The x coordinate. |
| `y` | `integer` | The y coordinate. |
| `z` | `integer` | The z coordinate. |
| `face` | `string` | The face direction (e.g. 'positiveX', 'negativeY', 'up', 'down', etc.). |
| `groundColor` | `integer` | The color index of the voxels to erase. |
| `thickness` | `integer` | The thickness of the erase (optional, default 1). |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `integer` | The number of voxels erased. |

### extrudePlane

Extrude a plane of connected voxels from a position.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `x` | `integer` | The x coordinate. |
| `y` | `integer` | The y coordinate. |
| `z` | `integer` | The z coordinate. |
| `face` | `string` | The face direction (e.g. 'positiveX', 'negativeY', 'up', 'down', etc.). |
| `groundColor` | `integer` | The color index of the ground voxels to extrude. |
| `newColor` | `integer` | The color index for the new extruded voxels. |
| `thickness` | `integer` | The extrusion thickness (optional, default 1). |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `integer` | The number of voxels extruded. |

### fill

Fill the entire volume with the specified color index.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `color` | `integer` | The color index to fill with. |
| `overwrite` | `boolean` | If true, overwrite existing voxels. If false, only fill air voxels (optional, default true). |

### fillHollow

Fill hollow areas in the volume with the specified voxel color.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `color` | `integer` | The color index to fill with (optional, default 1). |

### fillPlane

Fill a plane at the given position using colors from an image.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `image` | [`image`](image.md) | The image to use for filling colors. |
| `searchVoxelColor` | `integer` | The color index of the voxel to search for. |
| `x` | `integer` | The x coordinate to start at. |
| `y` | `integer` | The y coordinate to start at. |
| `z` | `integer` | The z coordinate to start at. |
| `face` | `string` | The face direction (e.g. 'positiveX', 'negativeY', 'up', 'down', etc.). |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `integer` | The number of voxels filled. |

### findSurfaceNear

Find the exposed surface voxel depth nearest to a reference depth in a column.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `u` | `integer` | U coordinate of the column. |
| `v` | `integer` | V coordinate of the column. |
| `refW` | `integer` | Reference depth along the face-normal axis. |
| `tolerance` | `integer` | Maximum search distance from refW. |
| `face` | `string` | The face direction (e.g. 'up', 'positivey'). |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `integer` | The surface depth, or nil if not found. |

### flags

Get the flags of the voxel at the specified coordinates.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `x` | `integer` | The x coordinate. |
| `y` | `integer` | The y coordinate. |
| `z` | `integer` | The z coordinate. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `integer` | The flags of the voxel at the specified coordinates. |

### hollow

Make the volume hollow by removing interior voxels.

### importColoredHeightmap

Import a colored heightmap image into the volume.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `image` | `string` | Path to the colored heightmap image. |
| `underground` | `integer` | Color index for underground voxels (optional). |

### importHeightmap

Import a heightmap image into the volume.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `image` | `string` | Path to the heightmap image. |
| `underground` | `integer` | Color index for underground voxels (optional). |
| `surface` | `integer` | Color index for surface voxels (optional). |

### importImageAsVolume

Import an image as a 3D volume using depth information.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `texture` | `string` | Path to the texture image. |
| `depthmap` | `string` | Path to the depth map image (optional). |
| `palette` | [`palette`](palette.md) | Palette to use (optional). |
| `thickness` | `integer` | Thickness of the volume (optional, default 8). |
| `bothSides` | `boolean` | Create voxels on both sides (optional, default false). |

### isAir

Check if the voxel at the given position is air (empty).

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `x` | `integer` | The x coordinate. |
| `y` | `integer` | The y coordinate. |
| `z` | `integer` | The z coordinate. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `boolean` | True if the voxel is air. |

### isEmpty

Check if a region is empty (contains only air).

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `minsx` | `integer` | Minimum x coordinate (optional, defaults to volume region). |
| `minsy` | `integer` | Minimum y coordinate (optional). |
| `minsz` | `integer` | Minimum z coordinate (optional). |
| `maxsx` | `integer` | Maximum x coordinate (optional). |
| `maxsy` | `integer` | Maximum y coordinate (optional). |
| `maxsz` | `integer` | Maximum z coordinate (optional). |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `boolean` | True if the region is empty. |

### isSelected

Check whether the voxel at the specified coordinates is selected (has the outline flag).

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `x` | `integer` | The x coordinate. |
| `y` | `integer` | The y coordinate. |
| `z` | `integer` | The z coordinate. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `boolean` | True if the voxel is selected, false otherwise. |

### isSurface

Check if a voxel is a surface voxel (solid with at least one exposed air face).

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `x` | `integer` | The x coordinate. |
| `y` | `integer` | The y coordinate. |
| `z` | `integer` | The z coordinate. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `boolean` | True if the voxel is on the surface. |

### isTouching

Check if a position is touching (adjacent to) a solid voxel.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `x` | `integer` | The x coordinate. |
| `y` | `integer` | The y coordinate. |
| `z` | `integer` | The z coordinate. |
| `connectivity` | `string` | Connectivity type: '6' (faces), '18' (faces+edges), '26' (faces+edges+corners) (optional, default '6'). |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `boolean` | True if the position is adjacent to a solid voxel. |

### lassoContains

Test whether a 2D point lies inside a polygon defined by a path of 3D positions, projected onto the given axis plane.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `path` | `table` | Array of {x, y, z} tables forming the polygon. |
| `pu` | `integer` | The U coordinate of the test point. |
| `pv` | `integer` | The V coordinate of the test point. |
| `uAxis` | `integer` | Axis index for U (0=X, 1=Y, 2=Z). |
| `vAxis` | `integer` | Axis index for V (0=X, 1=Y, 2=Z). |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `boolean` | True if the point is inside the polygon. |

### lineDrapeSurface

Mark voxels along a line draped over the visible surface between two endpoints. The callback is called with (x, y, z) for each selected voxel.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `ax` | `integer` | Start x coordinate. |
| `ay` | `integer` | Start y coordinate. |
| `az` | `integer` | Start z coordinate. |
| `bx` | `integer` | End x coordinate. |
| `by` | `integer` | End y coordinate. |
| `bz` | `integer` | End z coordinate. |
| `face` | `string` | The face direction (e.g. 'up', 'positivey'). |
| `width` | `integer` | Line thickness in voxels. |
| `callback` | `function` | Called with (x, y, z) for each marked voxel. |

### lineMarkSolid

Mark solid voxels along a straight 3D line between two endpoints within the given width. The callback is called with (x, y, z) for each selected voxel.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `ax` | `integer` | Start x coordinate. |
| `ay` | `integer` | Start y coordinate. |
| `az` | `integer` | Start z coordinate. |
| `bx` | `integer` | End x coordinate. |
| `by` | `integer` | End y coordinate. |
| `bz` | `integer` | End z coordinate. |
| `width` | `integer` | Line thickness in voxels. |
| `callback` | `function` | Called with (x, y, z) for each marked voxel. |

### merge

Merge another volume into this one.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `source` | [`volume`](volume.md) | The source volume to merge from. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `integer` | The number of voxels merged. |

### mirrorAxis

Mirror the volume along the specified axis.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `axis` | `string` | The axis to mirror along: 'x', 'y', or 'z' (default 'y'). |

### move

Move the voxels within the volume by the specified offset.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `x` | `integer` | The x offset. |
| `y` | `integer` | The y offset (optional, default 0). |
| `z` | `integer` | The z offset (optional, default 0). |

### normal

Get the normal palette index of the voxel at the specified coordinates.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `x` | `integer` | The x coordinate. |
| `y` | `integer` | The y coordinate. |
| `z` | `integer` | The z coordinate. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `integer` | The normal palette index of the voxel (0 means no normal). |

### overridePlane

Override existing voxels on a plane with a new color.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `x` | `integer` | The x coordinate. |
| `y` | `integer` | The y coordinate. |
| `z` | `integer` | The z coordinate. |
| `face` | `string` | The face direction (e.g. 'positiveX', 'negativeY', 'up', 'down', etc.). |
| `color` | `integer` | The replacement color index. |
| `thickness` | `integer` | The override thickness (optional, default 1). |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `integer` | The number of voxels overridden. |

### paintPlane

Paint connected voxels on a plane with a new color.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `x` | `integer` | The x coordinate. |
| `y` | `integer` | The y coordinate. |
| `z` | `integer` | The z coordinate. |
| `face` | `string` | The face direction (e.g. 'positiveX', 'negativeY', 'up', 'down', etc.). |
| `searchColor` | `integer` | The color index to search for. |
| `replaceColor` | `integer` | The color index to replace with. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `integer` | The number of voxels painted. |

### pathfinder

Find a path over existing voxels between two points using A* pathfinding. The path walks over the surface of solid voxels.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `startX` | `integer` | The x coordinate of the start position. |
| `startY` | `integer` | The y coordinate of the start position. |
| `startZ` | `integer` | The z coordinate of the start position. |
| `endX` | `integer` | The x coordinate of the end position. |
| `endY` | `integer` | The y coordinate of the end position. |
| `endZ` | `integer` | The z coordinate of the end position. |
| `connectivity` | `string` | Connectivity type: '6' (faces), '18' (faces+edges), '26' (faces+edges+corners) (optional, default '18'). |
| `hBias` | `number` | Heuristic bias for pathfinding. Higher values find paths faster but may be less optimal (optional, default 4.0). |
| `maxNodes` | `integer` | Maximum number of nodes to explore before giving up (optional, default 10000). |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `table` | An array of tables with x, y, z fields representing the path positions, or nil if no path was found. |

### region

Get the region of the volume.

**Returns:**

| Type | Description |
| ---- | ----------- |
| [`region`](region.md) | The region of the volume. |

### remapToPalette

Remap all voxel colors from an old palette to a new palette.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `oldPalette` | [`palette`](palette.md) | The old palette used by the current voxels. |
| `newPalette` | [`palette`](palette.md) | The new palette to remap the colors to. |
| `skipColorIndex` | `integer` | An optional color index to skip during remapping (default: -1). |

### renderIsometricImage

Render an isometric view of the volume to an image. Voxels with a normal index use the node normal palette for shading.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `face` | `string` | The front face for the isometric view, e.g. 'front', 'back', 'left', 'right', 'up', 'down'. Optional, default: 'front'. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| [`image`](image.md) | The rendered isometric image. |

### renderToImage

Render the volume to a 2D image from the given face direction.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `face` | `string` | The face to render from, e.g. 'front', 'back', 'left', 'right', 'up', 'down'. Optional, default: 'front'. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| [`image`](image.md) | The rendered image. |

### resize

Resize the volume by the specified amounts.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `w` | `integer` | Width change. |
| `h` | `integer` | Height change (optional, default 0). |
| `d` | `integer` | Depth change (optional, default 0). |
| `extendMins` | `boolean` | Extend the minimum corner (optional, default false). |

### rotateAxis

Rotate the volume 90 degrees around the specified axis.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `axis` | `string` | The axis to rotate around: 'x', 'y', or 'z' (default 'y'). |

### rotateDegrees

Rotate the volume by the given angles in degrees.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `angleX` | `integer` | The rotation angle around the x axis in degrees (must be a multiple of 90). |
| `angleY` | `integer` | The rotation angle around the y axis in degrees (must be a multiple of 90). (optional, default: 0) |
| `angleZ` | `integer` | The rotation angle around the z axis in degrees (must be a multiple of 90). (optional, default: 0) |
| `pivotX` | `number` | The normalized x pivot point (optional, default: 0.5). |
| `pivotY` | `number` | The normalized y pivot point (optional, default: 0.5). |
| `pivotZ` | `number` | The normalized z pivot point (optional, default: 0.5). |

### scale

Scale the volume by the given scale factors.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `scaleX` | `number` | The scale factor for the x axis. |
| `scaleY` | `number` | The scale factor for the y axis (optional, defaults to scaleX). |
| `scaleZ` | `number` | The scale factor for the z axis (optional, defaults to scaleX). |
| `pivotX` | `number` | The normalized x pivot point (optional, default: 0). |
| `pivotY` | `number` | The normalized y pivot point (optional, default: 0). |
| `pivotZ` | `number` | The normalized z pivot point (optional, default: 0). |

### scaleDown

Scale the volume down by a factor of 2, averaging the colors.

### scaleUp

Scale the volume up by a factor of 2.

### setNormal

Set the normal index on an existing voxel at the specified coordinates.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `x` | `integer` | The x coordinate. |
| `y` | `integer` | The y coordinate. |
| `z` | `integer` | The z coordinate. |
| `normal` | `integer` | The normal palette index. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `boolean` | True if the voxel was updated, false if the voxel is air or outside the region. |

### setSelected

Set or clear the selection (outline flag) on a solid voxel at the specified coordinates. Air voxels cannot be selected.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `x` | `integer` | The x coordinate. |
| `y` | `integer` | The y coordinate. |
| `z` | `integer` | The z coordinate. |
| `selected` | `boolean` | True to select, false to deselect (optional, default true). |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `boolean` | True if the voxel was inside the region and not air, false otherwise. |

### setVoxel

Set a voxel at the specified coordinates.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `x` | `integer` | The x coordinate. |
| `y` | `integer` | The y coordinate. |
| `z` | `integer` | The z coordinate. |
| `color` | `integer` | The color index to set, or -1 for air (optional, default 1). |
| `normal` | `integer` | The normal palette index (optional, default NO_NORMAL). |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `boolean` | True if the voxel was set within the region, false otherwise. |

### text

Render text into the volume using a TrueType font.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `font` | `string` | Path to the TrueType font file. |
| `text` | `string` | The text to render. |
| `x` | `integer` | The x position (optional, default region lower x). |
| `y` | `integer` | The y position (optional, default region lower y). |
| `z` | `integer` | The z position (optional, default region lower z). |
| `size` | `integer` | Font size (optional, default 16). |
| `thickness` | `integer` | Voxel thickness (optional, default 1). |
| `spacing` | `integer` | Character spacing (optional, default 0). |

### translate

Translate the region of the volume without moving the voxels.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `x` | `integer` | The x translation. |
| `y` | `integer` | The y translation (optional, default 0). |
| `z` | `integer` | The z translation (optional, default 0). |

### visitSlopeSurface

Visit all surface voxels that lie on a slope plane starting from the given position. The visitor callback is called with (x, y, z) for each accepted voxel.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `x` | `integer` | The x coordinate of the seed voxel. |
| `y` | `integer` | The y coordinate of the seed voxel. |
| `z` | `integer` | The z coordinate of the seed voxel. |
| `face` | `string` | The face direction (e.g. 'up', 'positivey'). |
| `maxDeviation` | `integer` | Maximum height deviation from the slope plane. |
| `sampleDistance` | `integer` | Grid spacing for slope plane computation. |
| `callback` | `function` | Called with (x, y, z) for each slope surface voxel. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `integer` | The number of voxels visited. |

### visitSurface

Visit all surface voxels in the volume. Surface voxels are solid voxels that have at least one air neighbor.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `callback` | `function` | Called with (x, y, z) for each surface voxel. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `integer` | The number of surface voxels visited. |

### voxel

Get the voxel at the specified coordinates.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `x` | `integer` | The x coordinate. |
| `y` | `integer` | The y coordinate. |
| `z` | `integer` | The z coordinate. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `integer` | The color index of the voxel at the specified coordinates, or -1 if the voxel is air. |

