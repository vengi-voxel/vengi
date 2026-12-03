# Game mode

The voxel editor has a built-in game mode that allows you to walk your scene in first person mode. You can tweak the player height, jump velocity and so on to mimic your own game behaviour - or simply enjoying walking through your own scene.

While you are in first person game mode, you can still place voxels in [edit](SceneAndEditMode.md) mode.

## Play a scripted scene

Open `data/tests/scene-play.vengi` and go to **Scene settings > Scene Script**.
Use **Edit scene script** to review the embedded Lua and **Play** to run it.
The cutter moves along the platform and carves a slot through the wall.

Play starts a fresh copy at the current animation frame and advances the script
in 1/60-second simulation steps. Choose **Stop** in Scene settings or in the
viewport menu to discard the copy. The editable scene and its undo history remain
available when you return. This works independently of **Enable scene script**,
which runs the approved script against the editable scene.
