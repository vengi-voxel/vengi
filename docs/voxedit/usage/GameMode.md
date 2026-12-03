# Game mode

The voxel editor has a built-in game mode that allows you to walk your scene in first person mode. You can tweak the player height, jump velocity and so on to mimic your own game behaviour - or simply enjoying walking through your own scene.

While you are in first person game mode, you can still place voxels in [edit](SceneAndEditMode.md) mode.

## Play a scripted scene

Open `data/tests/scene-play.vengi` and go to **Scene settings > Scene Script**.
Use **Edit scene script** to review the embedded Lua and **Play** to run it.
Use **Left Arrow** and **Right Arrow** to move the cutter along the platform.
Hold **Space** to cut the wall at the cutter's current position.

The actions follow keyboard focus in the viewport. Moving focus to another panel
or switching away from VoxEdit releases held actions. The default bindings use
the `play` context and can be changed in the keybinding settings
(`+play_move_left`, `+play_move_right`, `+play_cut`). A [scene script](../../LUAScript.md)
reads them with `g_input.down("move_left")`, `g_input.down("move_right")` and
`g_input.down("cut")`.

Play starts a fresh copy at the current animation frame and advances the script
in 1/60-second simulation steps. Choose **Stop** in Scene settings or in the
viewport menu to discard the copy. The editable scene and its undo history remain
available when you return. This works independently of **Enable scene script**,
which runs the approved script against the editable scene.
