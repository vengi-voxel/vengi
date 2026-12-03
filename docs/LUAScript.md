# Scripting api

There is a console command (called `xs`) in [voxedit](voxedit/Index.md) and a command line parameter in [voxconvert](voxconvert/Index.md) to execute lua scripts for generating voxels. This command expects the lua script filename (`.lua` can be omitted) and the additional arguments for the `main()` method.

---

> If you are new to lua you can read more about it on [lua-users](http://lua-users.org/wiki/TutorialDirectory).

---

> **voxedit**
>
> Calling `xs <script> help` (in the script console) will print the supported arguments for the given script file in voxedit.

---

> **voxconvert**
>
> ```
> ./vengi-voxconvert --script "<script> help" --scriptcolor 1 --input in.qb --output out.qb
> ```
>
> `--scriptcolor` defines the color palette index that is given to the script as parameter.

---

By default the script files will be searched in a `scripts` folder next to where the binary is located and in the usual search paths (see [configuration](Configuration.md) for more details). You can also give the full path to the script file.

There are two or three functions in each script: `arguments`, `description` and `main`. `arguments` returns a list of parameters for the `main` function. The default parameters for `main` are `node`, `region` and `color`. `color` is the palette index starting from `0` (the selected color in the palette panel in `voxedit` or the specified color index in `voxconvert` as given by `--scriptcolor`). `description` returns a brief description of what the script is doing.

So the first few parameters are the same for each script call. And the script defines any additional parameter for the `main` function by returing values in the `arguments` function.

## Examples

### Without parameters

```lua
function main(node, region, color)
	local volume = node:volume()
	local mins = region:mins()
	local maxs = region:maxs()
	for x = mins.x, maxs.x do
		for y = mins.y, maxs.y do
			for z = mins.z, maxs.z do
				volume:setVoxel(x, y, z, color)
			end
		end
	end
end
```

Execute this via console `xs scriptfile`

### With one parameter

```lua
function arguments()
	return {
		{ name = 'n', desc = 'height level delta', type = 'int', default = '2' }
	}
end

function description()
	return 'Example'
end

function main(node, region, color, n)
	[...]
end
```

Execute this via console `xs scriptfile 1` where `1` will be the value of `n`. Omitting the `1` will add the `default` value from the argument list.

### Download a file and import it

```lua
local function basename(str)
	local name = string.gsub(str, "(.*/)(.*)", "%2")
	return name
end

function main(_, _, _)
	local url = "https://github.com/vengi-voxel/vengi/raw/9c101f32b84f949ed82f7545883e80a318760580/data/voxel/guybrush.vox"
	local filename = basename(url)
	local stream = g_http.get(url)
	g_import.scene(filename, stream)
end
```

For a frame-driven script, use `g_http.getAsync()` or `g_http.postAsync()` to
keep the application responsive. Keep the returned request alive, yield until
`request:ready()`, then read `request:response()`. See [HTTP requests](lua/http.md)
for an example and lifecycle requirements.

### Find the best palette match

```lua
function main(node, region, color)
	-- find match (palette index) for red in the current palette (RGB value)
	-- this value can be used in e.g. volume:setVoxel(x, y, z, match)
	local match = node:palette():match(255, 0, 0)
	[...]
end
```

This will find the best match in the currently used palette and return the index.

## Arguments

Supported `type`s are:

* `int`: `min`, `max` values are supported, too

* `float`: `min`, `max` values are supported, too

* `enum`: `enum` as a property specifies a list of string separated by `,`

* `enummulti`: like `enum`, but allows selecting multiple values. Selected values are passed to `main()` as a lua table. The UI shows a tag-style multi-select combobox. Values are stored comma-separated.

* `str`: string input

* `colorindex`: a color index from current palette (clamped)

* `hexcolor`: a hex RGBA color string (e.g. `#8B4513` or `#8B4513FF`) that is automatically matched to the closest color in the node's palette

* `bool`:

The `desc`ription field is just for the user interface of the script parameter list.

A `default` value can get set, too.

The order in the arguments table defines the order in which the arguments are passed over to the script.

## API Reference

The scripting API provides several global objects and types for working with voxel data.
The detailed documentation for each API is auto-generated and can be found in the linked pages below.

### Global Objects

| Global | Description |
| ------ | ----------- |
| [g_algorithm](lua/algorithm.md) | General purpose algorithms |
| [g_brushcontext](lua/brushcontext.md) | Brush script context (cursor, face, etc.) |
| [g_cmd](lua/cmd.md) | Command execution |
| [g_font](lua/font.md) | Voxel font binding |
| [g_http](lua/http.md) | HTTP request functions |
| [g_import](lua/import.md) | Import images, palettes, and scenes |
| [g_io](lua/io.md) | File I/O operations |
| [g_log](lua/log.md) | Logging functions |
| [g_lsystem](lua/lsystem.md) | Logging functions |
| [g_noise](lua/noise.md) | Noise generation functions |
| [g_normalpalette](lua/normalpalette.md) | Create and manipulate palettes |
| [g_palette](lua/palette.md) | Create and manipulate palettes |
| [g_quat](lua/quat.md) | Quaternion creation |
| [g_region](lua/region.md) | Create and work with regions |
| [g_scenegraph](lua/scenegraph.md) | Access to scene graph for creating and managing nodes |
| [g_sculpt](lua/sculpt.md) | Sculpting functions |
| [g_selectioncontext](lua/selectioncontext.md) | Selection mode script context (cursor, face, etc.) |
| [g_shape](lua/shape.md) | Shape generation functions |
| [g_sparsevolume](lua/sparsevolume.md) | Sparse volume functions |
| [g_sys](lua/sys.md) | System utilities |
| [g_var](lua/var.md) | Console variable access |
| [g_vec2, g_vec3, g_vec4, g_ivec2, g_ivec3, g_ivec4](lua/vector.md) | Vector creation |

### Types

| Type | Description |
| ---- | ----------- |
| [Keyframe](lua/keyframe.md) | Animation keyframe data |
| [Image](lua/image.md) | Image data |
| [Normal Palette](lua/normalpalette.md) | Normal palette |
| [Palette](lua/palette.md) | Color palette |
| [Region](lua/region.md) | Bounding region for volumes |
| [SceneGraphNode](lua/scenegraphnode.md) | A node in the scene graph (model, group, camera, etc.) |
| [Stream](lua/stream.md) | Data stream for reading/writing |
| [Volume](lua/volume.md) | Voxel volume data |

### Quick Access Examples

```lua
-- Access the scene graph
local node = g_scenegraph.get()

-- Create a new region
local myregion = g_region.new(0, 0, 0, 10, 10, 10)

-- Create a new palette
local pal = g_palette.new()
pal:load("built-in:minecraft")

-- Generate noise
local value = g_noise.noise3(g_vec3.new(x, y, z))

-- Create shapes
g_shape.cube(pos, width, height, depth, color)

-- HTTP requests
local stream = g_http.get("https://example.com/file.vox")
g_import.scene("model.vox", stream)
```

## Other useful information

* `y` going upwards - see [basics](Basics.md) for further details.

## Scene scripts

Use **Scene Settings > Edit scene script** in VoxEdit to attach Lua source to a VENGI scene.
Choose **File > Save** in the script editor to update the scene, then save the `.vengi` project.
The voxel generator's **Scripts** panel continues to list standalone scripts from `scripts/`.
The shared Lua modules live in `src/modules/scenegraph/lua/scripts/modules/`.
Tools install them under `scripts/modules/`, where generator scripts can load them
with their existing names such as `require("modules.volume")`.
The source is stored in a `Data` child of the scene root with `mimetype=application/x-lua` and
`role=scene-script`. Other Data nodes can store arbitrary bytes with their own MIME type.
The scene must have exactly one child with the scene script role and MIME type to run it.

Review the source, then select **Enable scene script** to run that version. A scene loaded
from disk or received over the network starts with scripting disabled. Changes to the main
script or its embedded Lua modules, and undo or redo, revoke approval. Scene Settings shows
the embedded module sources for review. In a network session the host runs the approved
script and distributes its scene edits. Approval and Lua variables stay local.

`init()` runs once after approval and `tick(dt, now, frame)` runs on each editor update.

Scene Settings shows the duration of the last script update. The
`ve_scenescripttimeoutms` CVar defaults to 100 ms. Module loading, `init()`, and
`tick()` share that time limit during an update. A timeout stops the script until
it is reset or re-enabled. Edits made before a timeout remain undoable.

`dt` and `now` are in seconds. During scene Play, `g_input.down(action)`
returns whether a named action is held for the current simulation step.
Unknown actions return `false`. Scripts running directly against the editable scene
receive no held actions.

In VoxEdit, declare the scene's action names and default keys under
**Scene settings > Play actions**. The declarations are stored in the scene
root's `play.actions` property, with one `name=key` entry per line.
For example, `interact=space` lets a script read `g_input.down("interact")`.
Use lowercase letters, digits and underscores in action names. A scene can
declare up to 32 actions, with names up to 48 characters long. Leave the key
empty to offer the action without a default binding. The first declaration for
a name wins. VoxEdit reads the declarations before Play.

Use `g_scenegraph.nodeIds()` to list model IDs, or
`g_scenegraph.nodeIds("waypoint")` to find nodes with a matching `role` property.
Use `get(id)`, `getByName(name)` or `getByUUID(uuid)` to obtain a node handle.
With no ID or with `-1`, `get()` uses the active node. All node handles expose `id()`, `name()`,
`uuid()`, `property(key)` and `isVisible()`. The visibility query reads the node's
own visibility flag. `localPosition()` and `worldPosition()` each return three
coordinates at the current animation frame. Local coordinates are relative to the parent.
`node:setLocalPosition(x, y, z)` sets that frame's local translation on an
unlocked scene node. If the frame has no keyframe, the binding starts from the
sampled pose and inserts a keyframe. In the editable scene the change is undoable.
Model handles also support `setProperty(key, value)`,
`volume():voxel(x, y, z)`, `volume():setVoxel(x, y, z, color, normal)`,
`palette():rgba(index)` and `palette():setColor(index, r, g, b, a)`.
`g_scenegraph.eraseSphere(x, y, z, radius)` clears solid voxels whose centers lie
inside a world-space sphere across all model nodes with their own volumes. It
returns the total number cleared. The radius must be positive and at most 1024.
The operation checks the per-update work and edit limits before changing any volume.
Color index `-1` writes air. Edits from each update share one undo step. If a script
raises an error, execution stops and edits it already made remain undoable.

`g_scenegraph.raycast(x0, y0, z0, x1, y1, z1[, ignoreId])` tests a world-space segment
against visible models and references with nonzero opacity. It returns the nearest node,
the fraction along the segment, the hit position as three numbers and the world-space
normal as three numbers. A miss returns `nil`. Scene queries have a shared per-update
work budget.

`node:childIds([role[, recursive]])` returns the node IDs of direct children. Pass
`true` for `recursive` to include descendants, visiting each level in scene order
before the next. A nonempty role filters the results by the `role` property.
The query counts every visited child against the work budget.

`model:moveBody(body, dt[, gravity[, sceneCollisions]])` advances a kinematic body
in the model's local voxel coordinates. Pass the body's base position as `x`, `y`,
`z` and its velocity as `vx`, `vy`, `vz`. Missing components default to zero.
Optional fields are horizontal half-widths `rx` and `rz` (0.2), `height` (0.8),
`frictionDecay` (0.01), and the previous step's `grounded` flag. Both half-widths
must be positive and at most 0.4998. Height must be positive and at most 4.

The call returns a new table with position, velocity, axis flags `collidedX`,
`collidedY`, `collidedZ`, and `grounded` when the body hits a floor. The Lua script
owns the body state. The collision model always participates. With `sceneCollisions`
set to true, other visible models and references also participate at the current
animation frame, unless their `collision` property is `false`.

Gravity defaults to 9.8 local voxel units per second squared along negative Y.
`dt` must be positive and at most 0.25 seconds. The input velocity times `dt`
must be within 8 voxel units per axis. The call subdivides fast steps and charges
collision queries against the shared per-update work budget.

### Embedded Lua modules

Double-click a Lua Data node in the Scene panel to edit its embedded source.
**File > Save** replaces the source on that node and creates an undo step.
Changing an approved module requires approving the scene script again.

**Add new Data node** in the Scene panel's context menu adds an empty Data node
at the scene root. Use **Import Data from file** in the same menu to embed a
file at the scene root. Lua files become scene modules named after the filename
without its extension. Files must be non-empty, up to 1 MiB, and use unique names
among root Data nodes. Unknown formats use `application/octet-stream`.

The voxel generator's `g_scenegraph.addData` binding can also prepare a named module.
This generator embeds a cooldown helper in the scene.

```lua
function main()
    g_scenegraph.addData("cooldowns", "application/x-lua", [[
        return {
            advance = function(remaining, dt)
                return math.max(0, remaining - dt)
            end
        }
    ]], "scene-module")
end
```

In a scene with a model, this scene script uses the helper to change a palette
color after one second of updates.

```lua
local cooldowns = g_scenegraph.module("cooldowns")
local remaining = 1

function tick(dt)
    if remaining == 0 then return end
    remaining = cooldowns.advance(remaining, dt)
    if remaining == 0 then
        local model = g_scenegraph.get(g_scenegraph.nodeIds()[1])
        model:palette():setColor(1, 48, 180, 90, 255)
    end
end
```

A module must return a table. It is evaluated once per Lua instance, and circular
imports are rejected. `g_scenegraph.data(name)` reads a
uniquely named root Data node as a binary string and MIME type, or returns `nil`
when the name is missing or ambiguous.

The scene runtime provides the Lua math, string, table and UTF-8 libraries, plus a small
set of base functions. File access, external module loading, OS commands and the generator API
are unavailable.

## Brush scripts

VoxEdit supports Lua-based brush scripts that let you create custom interactive brushes. Unlike generator scripts (which use `main()` and are executed once via the `xs` command), brush scripts define a `generate()` function that is called each time the brush is applied. They also provide an interactive preview in the viewport.

Brush scripts are placed in the `brushes/` directory and are automatically discovered when VoxEdit starts. Each script appears as its own selectable entry in the brush toolbar with a script-defined icon. Use the **Rescan** button in the brush settings panel to reload scripts after adding or modifying them.

### Brush script structure

A brush script can define the following functions:

- `generate(node, region, color, ...)` **(required)** - Called when the brush is applied. Same API as generator scripts but uses `generate` instead of `main`.
- `arguments()` - Returns parameter definitions (same format as generator scripts).
- `description()` - Returns a brief description string.
- `calcregion(cx, cy, cz, ...)` - Returns 6 integers (minX, minY, minZ, maxX, maxY, maxZ) defining the brush region for preview. The `...` receives the same extra arguments defined by `arguments()`, in the same order. The `g_brushcontext` global is available inside this function. If `calcregion` is not defined, a single voxel at the cursor is used.
- `settings()` - Returns a table with script settings. Currently supports `{ preview = "simple" }` to use outline-only preview instead of full voxel preview (useful for expensive scripts).
- `icon()` - Returns an icon name string for the brush toolbar button (e.g. `"circle"`, `"star"`, `"wand"`). If not defined, a default icon is used. Available icon names include: blend, box, boxes, brush, circle, cloud, diamond, eraser, expand, flame, footprints, grid2x2, grid3x3, group, hammer, hexagon, image, layers, mountain, move, paintbrush, palette, penline, pencil, pipette, ruler, scan, scroll, snowflake, sparkles, spray, square, stamp, star, sun, swords, target, trees, triangle, wand, waves, zap.
- `gizmo()` - Returns a table describing a 3D gizmo to display in the viewport, or `nil` for no gizmo.
- `applygizmo(translation, rotation, scale, operation)` - Called when the user interacts with the gizmo. Returns `true` if the brush state was changed by the gizmo.

The `generate()` function receives the same global objects as generator scripts (`g_noise`, `g_shape`, `g_palette`, etc.). Additionally, brush scripts have access to `g_brushcontext` which provides cursor position, reference position, face direction, and other context about the current brush action. For further details see [g_brushcontext](lua/brushcontext.md).

### Brush script examples

#### Sphere brush

```lua
local brush = require "brushes.modules.brush"

function arguments()
	return {
		{ name = 'radius', desc = 'Radius of the sphere in voxels', type = 'int', default = '3', min = '1', max = '15' }
	}
end

function description()
	return "Places a sphere of voxels at the cursor position"
end

function icon()
	return "circle"
end

function calcregion(cx, cy, cz, radius)
	return brush.sphereRegion(cx, cy, cz, radius)
end

function generate(node, region, color, radius)
	local volume = node:volume()
	local center = region:center()
	brush.fillSphere(volume, center.x, center.y, center.z, radius, color)
end
```

### Gizmo support

Brush scripts can display interactive 3D gizmos in the viewport for advanced manipulation. Define `gizmo()` and `applygizmo()` functions:

```lua
local offset = { x = 0, y = 0, z = 0 }

function gizmo()
	return {
		position = { offset.x, offset.y, offset.z },
		operations = { "translate" },  -- "translate", "rotate", "scale",
		                               -- "translatex", "translatey", "translatez",
		                               -- "bounds", "line"
		snap = 1.0,
		localMode = false
	}
end

function applygizmo(translation, rotation, scale, operation)
	offset.x = offset.x + translation.x
	offset.y = offset.y + translation.y
	offset.z = offset.z + translation.z
	return false -- return true if the gizmo operation requires a preview volume regeneration
end
```

### Brush utilities module

A shared Lua module `brushes/modules/brush.lua` provides common helper functions:

```lua
local brush = require "brushes.modules.brush"

function generate(node, region, color)
	local volume = node:volume()
	local center = region:center()
	brush.fillSphere(volume, center.x, center.y, center.z, 3, color)
end
```

Available functions:
- `brush.sphereRegion(cx, cy, cz, radius)` - returns 6 values for sphere bounds
- `brush.fillSphere(volume, cx, cy, cz, radius, color)` - fills a sphere
- `brush.fillSphericalShell(volume, cx, cy, cz, outerRadius, innerRadius, color)` - fills a hollow sphere
- `brush.fillBox(volume, region, color)` - fills a box region
- `brush.fillCylinder(volume, cx, cy, cz, radius, height, axis, color)` - fills a cylinder (axis: "x", "y", "z")
- `brush.distanceSquared(x1, y1, z1, x2, y2, z2)` - squared distance between two points

### Differences from generator scripts

| | Generator Scripts | Brush Scripts |
|---|---|---|
| Entry function | `main(node, region, color, ...)` | `generate(node, region, color, ...)` |
| Location | `scripts/` directory | `brushes/` directory |
| Invocation | `xs` command or `--script` | Selected as a brush in the toolbar |
| Preview | None | Live preview at cursor position |
| Region | Selected model region | Defined by `calcregion()` or cursor |
| Preview region | N/A | Optional `calcregion()` callback |

## Selection mode scripts

VoxEdit supports Lua-based selection mode scripts that define custom selection behaviors. These scripts extend the built-in selection modes (All, Surface, Connected, etc.) with user-defined logic.

Selection mode scripts are placed in the `selectionmodes/` directory and are automatically discovered when VoxEdit starts. Each script appears as a selectable entry in the selection mode combo box alongside the native modes. Use the **Rescan** button to reload scripts after adding or modifying them.

### Selection mode script structure

A selection mode script can define the following functions:

- `select(node, region, ...)` **(required)** - Called when the selection is applied. Use `volume:setSelected(x, y, z, true)` to select voxels.
- `arguments()` - Returns parameter definitions (same format as generator scripts).
- `description()` - Returns a brief description string.
- `icon()` - Returns an icon name string for the combo entry (e.g. `"mountain"`, `"scan"`, `"penline"`).
- `gizmo(...)` - Returns a table describing a 3D gizmo to display in the viewport while dragging, or `nil` for no gizmo. Same table format as brush scripts (`operations`, `positions`, `position`, `snap`, `localMode`). Receives the same script parameters as `select()` (after `node` and `region`). Selection mode gizmos are display-only (there is no `applygizmo` callback).

The `select()` function has access to the same global objects as generator scripts. Additionally, selection mode scripts have access to `g_selectioncontext` which provides cursor position, face direction, drag start position, and other context about the selection action. For further details see [g_selectioncontext](lua/selectioncontext.md).

For drag-based modes (line, rectangle, box, etc.) use `g_selectioncontext.aabbFirstPos()` and `g_selectioncontext.cursorPos()` to get the two corners of the drag. The `region` argument passed to `select()` is the full volume region, not the drag box. Use `g_selectioncontext.aabbFace()` for the face from the initial click and `g_selectioncontext.modifierType()` to distinguish select (`"override"`) from deselect (`"erase"`).

### Volume selection helpers

The [Volume](lua/volume.md) type provides helpers for implementing surface-based selection modes:

| Method | Description |
| ------ | ----------- |
| `volume:lineDrapeSurface(ax, ay, az, bx, by, bz, face, width, callback)` | Mark voxels along a line draped over the visible surface between two endpoints. |
| `volume:lineMarkSolid(ax, ay, az, bx, by, bz, width, callback)` | Mark solid voxels along a straight 3D line between two endpoints. |
| `volume:findSurfaceNear(u, v, refW, tolerance, face)` | Find the exposed surface depth in a column; returns the depth or `nil`. |
| `volume:visitSlopeSurface(x, y, z, face, maxDeviation, sampleDistance, callback)` | Visit surface voxels on a slope plane (used by `slope.lua`). |
| `volume:lassoContains(path, pu, pv, uAxis, vAxis)` | Test whether a 2D point lies inside a polygon projected onto an axis plane. |

Each callback receives `(x, y, z)` for every marked voxel. Typical usage:

```lua
volume:lineDrapeSurface(
    startPos.x, startPos.y, startPos.z,
    endPos.x, endPos.y, endPos.z,
    face, width,
    function(x, y, z)
        volume:setSelected(x, y, z, true)
    end
)
```

### Selection utilities module

A shared Lua module `selectionmodes/modules/selection.lua` provides helpers for face-axis math:

```lua
local sel = require("modules.selection")

local wAxis = sel.faceToAxisIndex(face)
local uAxis = (wAxis + 1) % 3
local vAxis = (wAxis + 2) % 3
local positive = sel.isPositiveFace(face)
local u = sel.getAxis(pos, uAxis)
sel.setAxis(pos, wAxis, depth)
```

Available functions:
- `sel.faceToAxisIndex(face)` - map face string to axis index (0=X, 1=Y, 2=Z)
- `sel.isPositiveFace(face)` - whether the face points in the positive axis direction
- `sel.getAxis(pos, ax)` / `sel.setAxis(pos, ax, val)` - read/write a position component by axis index
- `sel.containsPoint(rmin, rmax, x, y, z)` - point-in-AABB test
- `sel.buildPlaneOffsets(uAxis, vAxis)` - four UV-plane neighbor offsets
- `sel.forceAxis(x, y, z, wAxis, planeW)` - clamp a coordinate to a plane

### Selection mode script example

```lua
function arguments()
    return {
        { name = 'deviation', desc = 'Height deviation tolerance', type = 'int', default = '10', min = '0', max = '90' },
        { name = 'sampleDistance', desc = 'Plane bootstrap radius', type = 'int', default = '3', min = '2', max = '16' }
    }
end

function description()
    return "Select voxels along a slope plane"
end

function icon()
    return "mountain"
end

function select(node, region, deviation, sampleDistance)
    local volume = node:volume()
    local pos = g_selectioncontext.cursorPos()
    local face = g_selectioncontext.cursorFace()
    volume:visitSlopeSurface(pos.x, pos.y, pos.z, face, deviation, sampleDistance, function(x, y, z)
        volume:setSelected(x, y, z, true)
    end)
end
```

See `selectionmodes/line.lua` and `selectionmodes/rectangle.lua` for complete implementations.

### Gizmo support for selection modes

Selection mode scripts can show a viewport gizmo while the user drags (for example a line between drag corners or a closed rectangle outline). Define an optional `gizmo(...)` function returning the same table format as brush scripts. It receives the same script parameters as `select()` (after `node` and `region`). Supported `operations` values are `"translate"`, `"translatex"`, `"translatey"`, `"translatez"`, `"rotate"`, `"scale"`, `"bounds"`, and `"line"`. Use the `positions` array for multi-point gizmos (line endpoints, rectangle corners with the first point repeated to close the outline). Unlike brush scripts, selection mode gizmos are display-only; there is no `applygizmo` callback. While dragging, `select()` is also called on the preview volume to show the outline selection.

## Available scripts

### animate.lua

Add animations to an existing model if you name the nodes properly.

`xs animate.lua`

### cover.lua

Generates a new voxel on top of others with the current selected color and the specified height.

![cover](img/lua-cover.png)

`xs cover.lua 1`

### grass.lua

Generate grass on top of voxels.

![grass](img/grass.png)

`xs grass.lua`

### grid.lua

Generates a grid with given color, thickness and size.

![grid](img/lua-grid.png)

`xs grid.lua 1 1 5 5 5`

### noise.lua

Generates perlin noise with the frequency and amplitude as parameters with the current selected color.

![noise](img/lua-noise.png)

`xs noise.lua 0.3 1.0`

### pyramid.lua

Generates a pyramid with the current selected color and with each level being 3 voxels high.

![pyramid](img/lua-pyramid.png)

`xs pyramid.lua 3`

### thicken.lua

Thickens the voxel - take 1 voxel and convert to 8 voxels (creates a new node for the result).

![thickenbefore](img/lua-thicken-before.png) ![thickenafter](img/lua-thicken-after.png)

`xs thicken.lua 1`

### others

There are other scripts available [in the repository](https://github.com/vengi-voxel/vengi/blob/master/src/modules/voxelgenerator/lua/scripts/).

## Available modules

### volume.lua

This module is here to ease the process of visiting all the voxels in a volume

> Keep in mind the `-1` is an empty voxel

```lua
local vol = require "modules.volume"

function main(node, region, color, emptycnt, octaves, lacunarity, gain, threshold)
	local visitor = function (volume, x, y, z)
		local color = volume:voxel(x, y, z)
		if color == -1 then
			-- empty voxel
		else
			-- solid voxel
		end
	end

	local condition = function (volume, x, y, z)
		-- add your checks here
		return true
	end
	vol.conditionYXZ(node:volume(), region, visitor, condition)
end
```
