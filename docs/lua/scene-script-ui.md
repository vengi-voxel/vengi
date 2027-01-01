# SceneScript UI

Global: `g_ui`

## Functions

| Function | Description |
| -------- | ----------- |
| `beginWindow(title, x, y, width, height, titleSize, fontSize, font)` | Start a viewport panel. Window and widget IDs must be unique per update. Up to 256 commands per update. |
| `button(id, label, width, height)` | Report a click once on the next tick. |
| `checkbox(id, label, value)` | Return the edited or current checkbox state. |
| `closeNetwork()` | Ask the player to close its active game connection. |
| `endWindow()` | Close the current panel. Pop styles pushed inside it first. |
| `frameCamera(node, follow, yaw, pitch, keyboardPan, orbitSeconds)` | Frame a model or group with the default Game View camera when the target or viewport size changes. Set the target each tick. |
| `image(name, width, height, fit, x, y, opacity, overlay)` | Draw an embedded image in the current window layout or at canvas coordinates without reserving layout space. |
| `leaderboard(key, legacyScore, timeBase)` | Show the public top ten and signed-in friend rankings in a Scene Player window. |
| `leaveGame()` | Ask the standalone player to quit or VoxEdit to leave Game View. |
| `levelResult(level, won)` | Report a completed level attempt to the host without publishing a score. |
| `metricsSettings(description)` | Offer the player metrics checkbox unless the host manages consent. |
| `networkPlayers()` | Show room members without the connection controls. Tap the names for the full list. |
| `networkSetup(mode)` | Draw connection controls and the current room members inside the scene UI window. |
| `pauseSimulation()` | Skip physics and fixedTick for this update. Call again each tick until play resumes. |
| `pointer(button)` | Read the last rendered UI pointer in tick, including over child panels. Returns nil outside the canvas. |
| `popStyleColor()` | Restore the previous style color. |
| `popStyleVar()` | Restore the previous style variable. |
| `progressBar(fraction, width, height, label)` | Display a read-only bar using the PlotHistogram and FrameBg colors. |
| `publishScore(key, value)` | Send the current result at game end if signed in with a gamertag. No window is required. |
| `pushStyleColor(name, r, g, b, a)` | Push a color by name without the ImGuiCol_ prefix. Components are in [0, 1]. Alpha defaults to 1. |
| `pushStyleVar(name, x, y)` | Push an ImGui style variable by name without the ImGuiStyleVar_ prefix. Supply y only for vector variables. |
| `sameLine()` | Place the next widget on the same line. |
| `separator()` | Draw a separator. |
| `setViewport(x, y, width, height)` | Place the 3D view inside the player or Game View for this tick. The default fills the available area. |
| `size()` | Read the full scene UI area in the player or Game View. Returns zero dimensions when unavailable. |
| `slider(id, label, value, min, max)` | Return the edited or current slider value within the given range. |
| `text(text, size, font)` | Display unformatted text, up to 256 bytes. |
| `thumbnail(node, width, height, id, selected, tooltip)` | Show an embedded image by name or a preview of a model or group at frame zero, including hidden models. |
| `useGameMenu(playing)` | Use script menus for this tick. Escape is passed to the script and the host network menu is hidden. |

## Detailed Documentation

### beginWindow

Start a viewport panel. Window and widget IDs must be unique per update. Up to 256 commands per update.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `title` | `string` |  |
| `x` | `number` |  |
| `y` | `number` |  |
| `width` | `number` |  |
| `height` | `number` |  |
| `titleSize` | `integer` | Title font size in UI pixels, from 8 to 64. Use 0 to hide the title and separator while keeping the window ID. |
| `fontSize` | `integer` | Text and control font size in UI pixels, from 8 to 64. |
| `font` | `string` | Root Data node (font/ttf or font/otf) for this window, including title and controls. Uses the current font if FreeType is unavailable or loading fails. |

### button

Report a click once on the next tick.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `id` | `string` |  |
| `label` | `string` |  |
| `width` | `number` | Button width in UI pixels. Zero uses the label width. |
| `height` | `number` | Button height in UI pixels. Zero uses the label height. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `boolean` |  |

### checkbox

Return the edited or current checkbox state.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `id` | `string` |  |
| `label` | `string` |  |
| `value` | `boolean` |  |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `boolean` |  |

### closeNetwork

Ask the player to close its active game connection.

### endWindow

Close the current panel. Pop styles pushed inside it first.

### frameCamera

Frame a model or group with the default Game View camera when the target or viewport size changes. Set the target each tick.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `node` | [`scene-script-node`](scene-script-node.md) | Model or group to frame. Omit to frame the visible scene. |
| `follow` | [`scene-script-node`](scene-script-node.md) | Translate the camera with this node after framing. |
| `yaw` | `number` | Initial orbit angle in radians from +Z towards +X. Defaults to 0.65. |
| `pitch` | `number` | Initial elevation in radians, strictly between -pi/2 and pi/2. Defaults to 0.87. |
| `keyboardPan` | `boolean` | Allow WASD to pan the camera on the horizontal plane relative to the view. Defaults to false. |
| `orbitSeconds` | `number` | Ease from the current view angles to yaw and pitch when changing targets or enabling the orbit. Defaults to zero for an immediate turn. |

### image

Draw an embedded image in the current window layout or at canvas coordinates without reserving layout space.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `name` | `string` | Image Data node under the scene root. |
| `width` | `number` | Width in UI pixels. |
| `height` | `number` | Height in UI pixels. |
| `fit` | `string` | contain (default), cover (center crop) or stretch. |
| `x` | `number` | Left pixel position. Required outside windows only. |
| `y` | `number` | Top pixel position. Required outside windows only. |
| `opacity` | `number` | Positioned image opacity from 0 to 1. |
| `overlay` | `boolean` | Draw above panels, clipped to the canvas. |

### leaderboard

Show the public top ten and signed-in friend rankings in a Scene Player window.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `key` | `string` | Board ID of 1 to 32 lowercase ASCII letters, digits or underscores. |
| `legacyScore` | `integer` | Ignored for compatibility. Pass nil. |
| `timeBase` | `integer` | Display a race time in milliseconds as timeBase minus score. Score 1 is the lower bound for clamped scores. |

### leaveGame

Ask the standalone player to quit or VoxEdit to leave Game View.

### levelResult

Report a completed level attempt to the host without publishing a score.

| Parameter | Type | Description |
| --- | --- | --- |
| `level` | `integer` | Level number from 1 to 999. |
| `won` | `boolean` | True if the player cleared the level. |

### metricsSettings

Offer the player metrics checkbox unless the host manages consent.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `description` | `string` | Explain the game metrics below the checkbox. |

### networkPlayers

Show room members without the connection controls. Tap the names for the full list.

### networkSetup

Draw connection controls and the current room members inside the scene UI window.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `mode` | `string` | Show only create or join. Omit for both. |

### pauseSimulation

Skip physics and fixedTick for this update. Call again each tick until play resumes.

### pointer

Read the last rendered UI pointer in tick, including over child panels. Returns nil outside the canvas.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `button` | `integer` | Left, middle or right from g_input.MOUSE. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `number` | Canvas X. |
| `number` | Canvas Y. |
| `boolean` | Pressed. |
| `boolean` | Down. |
| `boolean` | Released. |

### popStyleColor

Restore the previous style color.

### popStyleVar

Restore the previous style variable.

### progressBar

Display a read-only bar using the PlotHistogram and FrameBg colors.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `fraction` | `number` | Value between 0 and 1. |
| `width` | `number` | Width in UI pixels. |
| `height` | `number` | Height in UI pixels. |
| `label` | `string` | Optional overlay text. |

### publishScore

Send the current result at game end if signed in with a gamertag. No window is required.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `key` | `string` | Board ID used by leaderboard. |
| `value` | `integer` | Round score from 1 to 2147483647. |

### pushStyleColor

Push a color by name without the ImGuiCol_ prefix. Components are in [0, 1]. Alpha defaults to 1.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `name` | `string` |  |
| `r` | `number` |  |
| `g` | `number` |  |
| `b` | `number` |  |
| `a` | `number` |  |

### pushStyleVar

Push an ImGui style variable by name without the ImGuiStyleVar_ prefix. Supply y only for vector variables.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `name` | `string` |  |
| `x` | `number` |  |
| `y` | `number` |  |

### sameLine

Place the next widget on the same line.

### separator

Draw a separator.

### setViewport

Place the 3D view inside the player or Game View for this tick. The default fills the available area.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `x` | `number` | Left position in UI pixels. |
| `y` | `number` | Top position in UI pixels. |
| `width` | `number` | Width in UI pixels. |
| `height` | `number` | Height in UI pixels. |

### size

Read the full scene UI area in the player or Game View. Returns zero dimensions when unavailable.

**Returns:**

| Type | Description |
| ---- | ----------- |
| [`g_vec2`](vector.md) | Width and height in UI pixels. |

### slider

Return the edited or current slider value within the given range.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `id` | `string` |  |
| `label` | `string` |  |
| `value` | `number` |  |
| `min` | `number` |  |
| `max` | `number` |  |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `number` |  |

### text

Display unformatted text, up to 256 bytes.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `text` | `string` |  |
| `size` | `integer` | Font size in UI pixels, from 8 to 64. |
| `font` | `string` | Root Data node (font/ttf or font/otf) for this text only. Omit to inherit the window font. |

### thumbnail

Show an embedded image by name or a preview of a model or group at frame zero, including hidden models.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `node` | `scene-script-node or string` |  |
| `width` | `number` | Width in UI pixels. |
| `height` | `number` | Height in UI pixels. |
| `id` | `string` | Optional unique widget ID to make the preview clickable. |
| `selected` | `boolean` | Outline a selected preview using the CheckMark style color. Defaults to false. |
| `tooltip` | `string` | Text shown on hover, including for previews without a widget ID. |

**Returns:**

| Type | Description |
| ---- | ----------- |
| `boolean` | With an ID, report a click once on the next tick. Without an ID, return no values. |

### useGameMenu

Use script menus for this tick. Escape is passed to the script and the host network menu is hidden.

**Parameters:**

| Name | Type | Description |
| ---- | ---- | ----------- |
| `playing` | `boolean` | Mark active play for frame statistics. Defaults to false for menus, loading and pauses. |

