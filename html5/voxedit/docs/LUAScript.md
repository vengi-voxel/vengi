# Scripting api

`make lua-linter-config` regenerates the Lua Language Server and Luacheck
configuration files from the registered Lua bindings. `make lua-api` also
refreshes them when generating the API documentation.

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

A generator script defines `main(node, region, color, ...)`. The optional
`arguments()` function declares extra parameters in the order passed to `main`.
The optional `description()` function returns a short description for the UI.
Keep scene edits in `main`. The editor can load the script separately to read
its metadata without a live scene.

The selected palette index `color` starts at 0. VoxEdit uses the selected
color in the palette panel. VoxConvert uses `--scriptcolor`.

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
	local p = region:mins()
	node:volume():setVoxel(p.x, p.y + n, p.z, color)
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
	local match = node:palette():match(255, 0, 0)
	local p = region:mins()
	node:volume():setVoxel(p.x, p.y, p.z, match)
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

* `bool` accepts `true`, `false`, `1` or `0`.

Integer arguments and their bounds must fit a signed 32-bit integer. Floating-point
arguments must be finite. Numeric values are clamped to the declared range.
Each enum selection must match a listed option.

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
| [g_lsystem](lua/lsystem.md) | Generate voxels with L-systems |
| [g_noise](lua/noise.md) | Noise generation functions |
| [g_normalpalette](lua/normalpalette.md) | Create and manipulate normal palettes |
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

### Calling conventions

Use a dot for global functions such as `g_scenegraph.get(id)` and a colon for
methods such as `node:volume()`. Lua lists start at 1. Palette indices and
keyframe indices start at 0. A voxel color of -1 means air.
Pass `true` or `false` for boolean options. Omitting an option or passing `nil`
uses its default. Strings and numbers raise an argument error.

### Editing values

Both `node:addKeyFrame(frame, "Linear")` and `key:setInterpolation("Linear")`
use interpolation names. Omit the mode when adding a keyframe to use `Linear`.

`setVoxel`, `setNormal` and `setSelected` on volumes return `true` only when a
voxel changes. Repeated writes and out-of-bounds writes return `false`.

`palette:setColor` and `node:setProperty` follow the same rule. Property keys
must be nonempty. Keys and values must contain fewer than 65535 bytes and
no embedded zeros. Scene scripts and generators can set properties on any node,
including the root. Generators can also remove properties. Changing a Data
node into a Lua module requires renewed approval before it can run.

### Finding nodes

Use numeric IDs to traverse a scene. `node:parentId()` and `node:childIds()`
replace `parent()` and `children()`. A reference has a `referenceId()` pointing to
its model. Use `uuid()` and `referenceUUID()` for persistent identifiers.
Missing nodes, properties, exact keyframes and model resources return `nil`.

In both environments, `g_scenegraph.nodeIds()` lists scene nodes except the
root and embedded data. Use `g_scenegraph.modelIds()` for editable models and
`g_scenegraph.modelIds(true)` to include model references. These calls replace
the old boolean argument to `nodeIds`.

```lua
for _, id in ipairs(node:childIds()) do
	local child = g_scenegraph.get(id)
	assert(child:parentId() == node:id())
	assert(g_scenegraph.getByUUID(child:uuid()):id() == id)
end
```

### Creating nodes

Use `g_scenegraph.new(name, regionOrType, visible, parentId)`. The second
argument specifies either the model bounds or the node type. Visibility and
parent ID always occupy the third and fourth positions. The defaults are
visible and parented to the active node.

```lua
local group = g_scenegraph.new("Parts", "Group", true, node:id())
local child = g_scenegraph.new("Part", region, true, group:id())
```

### Generator example

```lua
function main(node, region, color)
	local p = region:mins()
	local detail = g_noise.fBm3(p.x, p.y, p.z, 3, 1.5, 0.25)
	local size = detail > 0 and 2 or 1
	g_shape.cube(node:volume(), p, size, size, size, color)
end
```

The noise options follow either one vector or all three coordinates.
For example, `g_noise.fBm3(g_vec3.new(x, y, z), 3, 1.5, 0.25)` uses the
same options as the scalar call above.

## Other useful information

* `y` going upwards - see [basics](Basics.md) for further details.

## Scene scripts

Use **Scene Settings > Edit scene script** in VoxEdit to attach Lua source to a VENGI scene.

Review the source, then select **Enable scene script** to run that version. A scene loaded
from disk or received over the network starts with scripting disabled.

The generated SceneScript reference covers the
[scene graph](lua/scenegraph.md), [nodes](lua/scene-script-node.md),
[input](lua/scene-script-input.md), [viewport HUD](lua/scene-script-hud.md),
[interactive UI](lua/scene-script-ui.md),
[scene translations](lua/scene-script-i18n.md),
[HTTP and downloadable maps](lua/scene-script-http.md),
[play session messages](lua/scene-script-network.md), [volumes](lua/scene-script-volume.md)
and [palettes](lua/scene-script-palette.md).

Scene scripts can read and change existing [console variables](lua/var.md)
through `g_var`. These settings affect the whole application and can persist
after the scene closes. Scene scripts cannot create variables or read or write
variables marked `CV_SECRET`. Regular generator scripts retain full access.

### HTTP in SceneGame

SceneGame exposes [g_http](lua/scene-script-http.md) to native games and to
web scenes served from the player's origin. Only run trusted games. Same-origin
requests in the browser can use the player's session. File uploads and scenes
hosted on other origins do not get general HTTP access. Other scene hosts must
enable `SceneScriptInput::allowHttp` before the first tick. Test for
`g_http.getAsync` when supporting multiple hosts.

Use `getAsync(url, headers)`, `postAsync(url, bytes, headers)` or
`patchAsync(url, bytes, headers)` in games. Headers are optional. The browser
resolves relative URLs against the player page and enforces CORS. Use absolute
HTTP(S) URLs for portable scripts. Synchronous `get`, `post` and `patch` block
the frame and cannot run on the browser main thread.

Keep each [request](lua/httprequest.md) until it completes. Read the
[stream](lua/stream.md) as bytes, including zero bytes. To display or play
the result, create a uniquely named Data node once (up to 1 MiB per node).
For example, with `base` set to the absolute URL of your asset directory:

```lua
local requests = {}
local haveIcon = false

function init()
    if not g_http.getAsync then return end
    requests.Icon = g_http.getAsync(base .. "/icon.png")
    requests.Ping = g_http.getAsync(base .. "/ping.wav")
end

function tick()
    for name, request in pairs(requests) do
        if request:ready() then
            local stream, headers, status, ok = request:response()
            requests[name] = nil
            if ok and status == 200 and stream:size() <= 1024 * 1024 then
                local bytes = stream:readString()
                if name == "Icon" then
                    g_scenegraph.addData(name, "image/png", bytes)
                    haveIcon = true
                else
                    g_scenegraph.addData(name, "audio/wav", bytes):playSound()
                end
            end
        end
    end
    if haveIcon then g_ui.image("Icon", 64, 64, "contain", 8, 8) end
end
```

Use `getMap`, `applyMap` and `cancelMap` for validated sibling maps.
Their download slot is independent of general HTTP requests.

### SceneGame background

Set `g_scenegraph.get(0):setProperty("clear_color", "#9adde8")` to give the
SceneGame player a sky-blue background. The color fills empty space at every
camera angle and zoom level. The default background is transparent.

### World decals

Set the `decal.image` property of a Point node to the name of an embedded
image Data node under the scene root. The node's world transform places a
projection box centered on the point. Local X and Y set the width and height,
and local Z sets the projection depth. Use a shallow box to avoid marking
nearby geometry. The renderer projects onto opaque surfaces before particles
and respects the node's visibility, opacity, parent and animation.
The renderer supports up to 64 decals per frame.

A generator can place a four-unit marking on a horizontal floor like this.

```lua
local point = g_scenegraph.new("Landing zone", "Point", true, 0)
point:setProperty("decal.image", "Badge")
local frame = point:keyFrame(0)
frame:setLocalTranslation(8, 1, 8)
frame:setLocalOrientation(g_quat.rotateX(-math.pi / 2))
frame:setLocalScale(4, 4, 0.2)
```

### Interactive scene UI

Use `g_ui.image("Backdrop", size.x, size.y, "cover", 0, 0)` with
`local size = g_ui.size()` to fill the viewport with an image Data node named
`Backdrop`. Inside a window, `g_ui.image("Badge", 64, 64)` reserves space
in the layout and preserves the aspect ratio. Embedded images are limited to
2048 pixels per side.

For a clickable image, use `g_ui.thumbnail("Badge", 64, 64, "select")`.
Use `g_ui.progressBar(0.6, 160, 16, "60 / 100")` for a read-only meter.

Embed a TrueType or OpenType font in a uniquely named Data node under the
scene root. Keep its license with the scene. The generator can read the font
as binary data with `file:readString(false)`.

```lua
-- In the generator
g_scenegraph.addData("Book", "font/ttf", fontBytes)

-- In tick()
g_ui.beginWindow("Notes", 20, 20, 320, 180, 0, 18, "Book")
g_ui.text("Dining car")
g_ui.endWindow()
```

The optional last argument of `beginWindow` applies to the title, text and
controls. Use `g_ui.text("Dining car", 22, "Book")` to select a face for a
single line, or pass `nil` for the size to inherit it. Use `font/otf` for
OpenType files. A missing, ambiguous, empty or incorrectly typed node is a
script error. Each view caches up to eight fonts. If the cache is full, the
file cannot be loaded or the player lacks FreeType, the current font is used.

For drag and drop, call `local x, y, pressed, down, released = g_ui.pointer(g_input.MOUSE.LEFT)`
in `tick()`. Coordinates are relative to the previous frame's canvas, even over
child panels. Cancel the drag if the pointer leaves the canvas and the call returns `nil`.

Passing both canvas coordinates to `g_ui.image` skips layout inside panels.
Use `g_ui.image("Badge", 64, 64, "contain", x, y, 0.6, true)` to draw
a translucent preview above the panels.

Build panels in `tick()` using pixel coordinates relative to the viewport.
VoxEdit and SceneGame draw the latest panel on every frame. A click or edit
reaches Lua on the next `tick()`. Store checkbox and slider values in Lua.
Keep window titles and widget IDs unique across all panels and stable between
updates. IDs cannot contain `##`. An update allows 256 UI commands, including
style changes. Strings are limited to 256 bytes.

```lua
local sound, gain = true, 0.6
function tick()
    g_ui.pushStyleVar("WindowPadding", 12, 8)
    g_ui.pushStyleColor("ChildBg", 0.08, 0.13, 0.2, 0.95)
    g_ui.beginWindow("Audio", 12, 12, 300, 180)
    sound = g_ui.checkbox("sound", "Sound", sound)
    gain = g_ui.slider("gain", "Gain", gain, 0, 1)
    g_ui.pushStyleVar("FrameRounding", 6)
    if g_ui.button("reset", "Reset") then gain = 0.6 end
    g_ui.popStyleVar()
    g_ui.endWindow()
    g_ui.popStyleColor()
    g_ui.popStyleVar()
end
```

Pop each style in the same scope where you pushed it. Panels are ImGui child
windows, so use `ChildBg`, `ChildBorderSize` and `ChildRounding` for their
appearance. Only styles used by the displayed widgets have a visible effect.
Color channels, alpha and alignment use 0 to 1. The table header angle uses
radians up to +/-50 degrees. Other style values range from 0 to 1024.

**Two-component variables**

`WindowPadding`, `WindowMinSize`, `WindowTitleAlign`, `FramePadding`, `ItemSpacing`, `ItemInnerSpacing`,
`CellPadding`, `TableAngledHeadersTextAlign`, `ButtonTextAlign`, `SelectableTextAlign`,
`SeparatorTextAlign`, `SeparatorTextPadding`.

**Single-component variables**

`Alpha`, `DisabledAlpha`, `WindowRounding`, `WindowBorderSize`, `ChildRounding`, `ChildBorderSize`,
`PopupRounding`, `PopupBorderSize`, `FrameRounding`, `FrameBorderSize`, `IndentSpacing`,
`ScrollbarSize`, `ScrollbarRounding`, `ScrollbarPadding`, `GrabMinSize`, `GrabRounding`,
`ImageRounding`, `ImageBorderSize`, `TabRounding`, `TabBorderSize`, `TabMinWidthBase`,
`TabMinWidthShrink`, `TabBarBorderSize`, `TabBarOverlineSize`, `TableAngledHeadersAngle`,
`TreeLinesSize`, `TreeLinesRounding`, `MenuItemRounding`, `SelectableRounding`,
`DragDropTargetRounding`, `SeparatorSize`, `SeparatorTextBorderSize`, `DockingSeparatorSize`.

**Colors**

`Text`, `TextDisabled`, `WindowBg`, `ChildBg`, `PopupBg`, `Border`, `BorderShadow`, `FrameBg`,
`FrameBgHovered`, `FrameBgActive`, `TitleBg`, `TitleBgActive`, `TitleBgCollapsed`, `MenuBarBg`,
`ScrollbarBg`, `ScrollbarGrab`, `ScrollbarGrabHovered`, `ScrollbarGrabActive`, `CheckMark`,
`CheckboxSelectedBg`, `SliderGrab`, `SliderGrabActive`, `Button`, `ButtonHovered`, `ButtonActive`,
`Header`, `HeaderHovered`, `HeaderActive`, `Separator`, `SeparatorHovered`, `SeparatorActive`,
`ResizeGrip`, `ResizeGripHovered`, `ResizeGripActive`, `InputTextCursor`, `TabHovered`, `Tab`,
`TabSelected`, `TabSelectedOverline`, `TabDimmed`, `TabDimmedSelected`, `TabDimmedSelectedOverline`,
`DockingPreview`, `DockingEmptyBg`, `PlotLines`, `PlotLinesHovered`, `PlotHistogram`,
`PlotHistogramHovered`, `TableHeaderBg`, `TableBorderStrong`, `TableBorderLight`, `TableRowBg`,
`TableRowBgAlt`, `TextLink`, `TextSelectedBg`, `TreeLines`, `DragDropTarget`, `DragDropTargetBg`,
`UnsavedMarker`, `NavCursor`, `NavWindowingHighlight`, `NavWindowingDimBg`, `ModalWindowDimBg`.

### Play session networking

In the desktop Game View or standalone scene player, open **Network**. Choose **Host** with a local IPv4
address and port, or **Connect** with the host's address or name and the same
port. The default address `127.0.0.1` keeps play on one machine. Use a trusted
network for remote play. The TCP connection has no authentication or encryption.
**Close** disconnects without stopping play. Stopping play closes the connection.

Lua can exchange messages only on the channel selected by the user. Check the
third return value of `g_net.status()` before sending. A client can send to
`g_net.HOST` once connected. A listening host can reply to the peer ID from
`g_net.receive()` or send to `g_net.BROADCAST`. A successful send queues the
message. On failure, the second return value explains why. If the receive queue
fills, reading pauses until the script consumes events.

### Scene simulation

VoxEdit's **Game mode > Physics simulation** starts scene simulation. A scene host can also
enable it through `graph.physics().setEnabled(true)`. Use a separate
`scenegraph::SceneRuntime` for each scene. After reviewing the script and its modules,
call `runtime.setScriptEnabled(graph, true)`. Each update, fill `runtime.input()` and
call `runtime.tick(graph, dt, now, frame)`. The runtime
advances kinematic models and model references at 60 Hz, even in scenes
without a Lua script. Set **Physics body type** in VoxEdit's Node Inspector or use
[`node:physicsBodyType(type)`](lua/scene-script-node.md#physicsbodytype) in a SceneScript.

- `"none"` excludes the model from simulation and is the default.
- `"static"` uses the model's solid voxels as a collider at its scene transform.
- `"kinematic"` creates a body that responds to gravity, impulses and collisions.

The root node's `physics_gravity` property sets downward acceleration for both
simulation and trajectory previews in world units per second squared. Values
from 0 to 100 are valid. Missing or invalid values default to 9.8.

Use [physicsColliderBounds](lua/scene-script-node.md#physicscolliderbounds) to override the
automatic collider in model coordinates. A static body or trigger uses a solid box
instead of individual voxels. For a kinematic capsule centered at the origin with
radius 0.5 and a straight section of length 2, use the following settings.

```lua
node:physicsColliderShape("capsule")
node:physicsColliderBounds(-0.5, -1.5, -0.5, 0.5, 1.5, 0.5)
```

Call `node:physicsColliderBounds(nil)` to restore automatic fitting.

For destructible buildings, put the foundation in the bottom Y layer of one
unshared static model. Call [detachUnsupported](lua/scene-script-node.md#detachunsupported)
once after a batch of voxel edits. A path through shared voxel faces to any
foundation voxel keeps a section in place. Edges and corners alone give no
support.

```lua
local wall = g_scenegraph.getByName("Wall")
wall:physicsBodyType("static")
wall:volume():setVoxel(1, 1, 1, -1)
local pieces = wall:detachUnsupported()
```

Each returned ID identifies a cropped kinematic child that starts at its
original world position and falls on the next physics step. The moving
collider is a box, so it spans gaps in irregular fragments. The source keeps
voxel collision. An empty table means everything is supported. A locked or
referenced model, a custom collider box or insufficient edit capacity returns
`nil` and leaves the earlier edits intact. The scan consumes script query work.
A successful split counts the source volume and each cropped volume against
the voxel edit limit.

Use [scene behaviour trees](SceneAI.md) to control agents from Lua and debug
them remotely in the native Scene Player.

Approved scene scripts support three optional callbacks.

- `init()` runs once when the script starts or resets.
- `tick(dt, now, frame)` runs once per host update, even without physics.
  It receives the elapsed seconds, host time in seconds and animation frame.
  Use it for input, UI, HUD and other work that should run once per update.
- `fixedTick(dt)` runs immediately before each physics step, after the update's
  `tick()`. With physics enabled, it runs zero to four times per update with
  `dt = 1/60` seconds. It never runs with physics disabled.

Move logic that depends on a fixed timestep, such as a recurring impulse,
from `tick()` to `fixedTick()`. Use `g_scenegraph.simulationEnabled()` to
check whether physics is active. Only one callback needs to be defined.

In native builds with Tracy, connect the profiler to the Scene Player to
record Lua calls inside these callbacks. The **Scene script query work**
plot measures the work charged against the script budget per update or
physics step. A high count can explain a budget error even in a short
update. Recording every call adds overhead, especially in tight loops.

Store small preferences with `g_scenegraph.setSetting("volume", 42)`.
Read the text back with `tonumber(g_scenegraph.getSetting("volume")) or 10`.
For binary data use `g_scenegraph.saveState(bytes)` and
`g_scenegraph.loadState()`. These stores are separate and local. The Scene
Player uses the absolute file path or the resolved scene URL without its
query string and fragment. Updating the script or modules at that location
keeps both stores. Keep setting keys stable and version your binary save format.
Web saves belong to the browser profile and player origin. Files opened with
the browser file picker use their file name. Hosts without a scene location
use a slot derived from the script and its embedded modules.

Call `g_ui.metricsSettings(description)` inside an opening menu window to
let users choose whether to share the scene filename and metrics. The
optional translated description explains which events the game sends.
When the web host manages consent, the player hides both the checkbox
and its description. Scripts cannot change the preference.

From `tick()`, use `node:metricGauge("distance", meters)` to report a current
value or `node:metricCount("visits")` to count one event. Pass a signed
delta to count several events or subtract from a counter, for example
`node:metricCount("items", -2)`.

Both methods return whether the script queued the event. When sharing is
enabled, the Scene Player sends at most one script metric every five seconds
across both methods and drops additional events. The editor ignores these
events. Keep local saves independent of the return value.

To offer a public leaderboard, call `g_ui.leaderboard("example")`
inside a window when users open the rankings. The Scene Player fetches the
top ten for that key. Use a stable, distinct key for each board and draw
only one board per frame. Opening the leaderboard never submits a score.
For timed races that store `math.max(1, 1000000 - elapsedMilliseconds)`,
use `g_ui.leaderboard("example", nil, 1000000)` to display minutes, seconds
and milliseconds. A trailing plus indicates a time at or beyond the score cap.

Call `g_ui.publishScore("example", score)` once for each eligible round with
its positive score, even if a different player set a higher local record.
The API keeps the highest result for each account and board. Never submit
a previous player's saved record. This works outside a window. Only one leaderboard
command is allowed per frame. The Scene Player sends at most one score per
second. Sign in on the website and choose a gamertag to share scores.
The same-origin browser session identifies the account. The player sends
only the board key and score. Friends mode filters the board to the player
and accepted friends. Guests and native clients can read public rankings.
Resetting local scores leaves online entries intact. The hosted player handles
friend overtake notices and sound automatically on registered boards. Lua
cannot specify messages or recipients.

The host CVar `g_scriptmaxchangednodes` limits how many distinct nodes a scene
script can change or create per update. It defaults to 32 and accepts values
from 1 to 65536. For example, start the native player with
`vengi-scenegame -set g_scriptmaxchangednodes 64 --scene christmas.vengi`.
Repeated edits to the same node count once across all callbacks in an update.
Visibility changes do not count. The separate query and voxel edit budgets
still apply.

While a scene viewport has focus, held keys and buttons are available to
both callbacks. Mouse presses and releases are reported once to each callback.
A press between physics steps remains pending for the next `fixedTick()`.
Handle a one-shot action in just one callback to avoid applying it twice.

For two-finger controls, read `local pos, origin, down = g_input.touch(slot)`
in `tick()` for slots 1 and 2. Positions are relative to the scene viewport.
The first finger must start inside it. Each finger keeps its slot until lifted,
even if the other lifts first. A tap between frames is reported for one tick
with `down == false`. An inactive or canceled contact returns no values.

```lua
function init()
    if g_scenegraph.simulationEnabled() then
        local model = g_scenegraph.get()
        model:applyImpulse(4, 3, 0)
    end
end
```

Bodies start at the model's world-space position and orientation, including
parent transforms. The collision box is fitted to the solid voxel bounds at
spawn using the model's scale and pivot. Kinematic
bodies exchange normal impulses based on their masses and bounciness.
Off-center impacts can spin a body, and its collision box expands to enclose
the rotated shape. A tilted body can rock on a level static surface as it
settles. Static voxels stay at their sampled scene transforms, including
parents and pivots.

A body resting on static voxels can sleep after half a second below the
linear and angular speed thresholds. Sleeping bodies still block other
bodies. An impulse, an impact or a change to the supporting voxels or their
transform wakes them.

Simulated positions and rotations are temporary and also move the model's descendants.
Leaving simulation discards the bodies and restores the authored transforms.
The world raycast sees simulated positions. Both physics and the raycast skip
hidden colliders, fully transparent colliders and nodes with `collision=false`.
Voxel queries also skip non-invertible collider transforms. Work limits bound
collision sampling and raycasts.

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

### Inverse kinematics in generators

Set IK parameters on a joint with `node:setIKConstraint(table)`. The anchor marks the start of
an IK chain. On its final point node, specify the ID of an independent target as the `effector`.
The solver rotates the joints to reach that target while respecting the roll and swing limits.
All angles are in radians. Call `g_scenegraph.updateTransforms()` after moving the target.

```lua
joint:setIKConstraint({anchor=true, rollMin=0, rollMax=0,
    swingLimits={{yaw=0, pitch=0, radius=math.rad(35)}}})
tip:setIKConstraint({effector=target:id()})
g_scenegraph.updateTransforms()
```

Use `node:ikConstraint()` to inspect the settings and `node:removeIKConstraint()` to remove them.

### rope.lua

Create an articulated voxel rope in the selected color. Select **Rope Target** in scene mode and
drag the translation gizmo. The first link anchors the rope. Each link has a swing limit and locked
twist. The rope follows its target without gravity or collision simulation.

`xs rope.lua 12 3 2 35 60` creates twelve links, three voxels long and two voxels wide, with
35 degrees of bend per joint and a 60-frame swing. Set the last argument to zero for a static pose.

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
