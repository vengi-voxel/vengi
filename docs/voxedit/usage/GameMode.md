# Game mode

The voxel editor has a built-in game mode that allows you to walk your scene in first person mode. You can tweak the player height, jump velocity and so on to mimic your own game behaviour - or simply enjoying walking through your own scene.

While you are in first person game mode, you can still place voxels in [edit](SceneAndEditMode.md) mode.

## Play a scripted scene

Open `data/tests/scene-play.vengi` and go to **Scene settings > Scene Script**.
Use **Edit scene script** to review the embedded Lua and **Play** to run it.
Use **Left Arrow** and **Right Arrow** to move the cutter along the platform.
Hold **Space** to cut the wall at the cutter's current position.

Open `data/tests/scene-play-switch.vengi` and press **Space** in Play to
toggle a voxel door. The cutter scene declares `move_left`, `move_right` and
`cut`. The door scene declares `interact`.

Edit **Scene settings > Play actions** to declare actions and their default keys,
one `action=key` per line. **Ctrl+Enter** applies the changes. The scene stores
these declarations and its Lua reads the action names with `g_input.down(action)`.

VoxEdit lists the loaded scene's actions in **Edit > Bindings** under the `play`
context. Double-click a row to rebind it before starting Play. The default comes
from the scene and your changes are saved in your local settings for that scene.
The actions follow keyboard focus in the viewport. Moving focus to another panel,
switching away from VoxEdit, or replacing the scene releases held actions.

Play starts a fresh copy at the current animation frame and advances the script
in 1/60-second simulation steps. Choose **Stop** in Scene settings or in the
viewport menu to discard the copy. The editable scene and its undo history remain
available when you return. This works independently of **Enable scene script**,
which runs the approved script against the editable scene.
