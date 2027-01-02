# Animation

> **IMPORTANT**: Animations are only saved in the `vengi` format or when exported to [formats](../Formats.md) that support animations. You should always save to `vengi` and then export from here to any other format that supports animations, too.

## Videos

* [youtu.be/5aC3-QumPcw](https://youtu.be/5aC3-QumPcw) (animation scripting via lua - see [scripts](../LUAScript.md))
* [youtu.be/NL5aEO_an1w](https://youtu.be/NL5aEO_an1w) (loading the `hmec` animation from command & conquer)
* [youtu.be/vXTOkH3HwIo](https://youtu.be/vXTOkH3HwIo) (showing the animation of a windmill)
* [youtu.be/mynzgoaoxXo](https://youtu.be/mynzgoaoxXo) (export as gltf with animations and re-import into vengi)

## Details

There is a timeline for creating keyframes and you can transform the objects with the gizmo if the editor is in scene mode.

Check out the options in the animation timeline to e.g. create keyframes automatically whenever you change something in the transform data.

Enable **Long rotation** beside the keyframe's interpolation settings in the node inspector to take the longer rotation path to the next keyframe. For example,
a 90 degree rotation becomes a 270 degree rotation in the opposite direction. Identical endpoint orientations stay still because they do not specify an axis
for a full turn; add an intermediate keyframe to animate a full turn.

**CatmullRom** interpolates translation and scale with a cubic spline through the neighboring keyframe values. Rotation still uses slerp between the two keys of the current segment. The first and last segments duplicate the endpoint when a neighbor is missing.

## IK guides

Select the last node of a limb in scene mode. In **IK Constraints**, open **Create IK chain** and
choose an ancestor as the anchor. VoxEdit places a point target at the tip, outside the limb hierarchy,
and selects it. Undo removes the entire setup in one step.

In scene mode, set **IK guides** to **Selected chain**, **All chains** or **Off** in the viewport options.
Select a tip, target or joint to reveal its chain. A diamond marks the anchor. The target crosshair
turns green when reached. A red crosshair and dashed line show the remaining distance in voxels.
Click the crosshair to select a point target and drag its translation gizmo to pose the chain. Enable auto-keyframe to key the target at the playhead.
The solver samples interpolated targets at the playhead. Key only the target to animate the limb. Previewing a pose leaves joint keys intact.
Select a joint to see the blue swing cones, white joint direction and orange twist arc. Consecutive cones connect along the shorter spherical arc.
Clear **Visible** on the tip to hide its guides without disabling the solver.

Choose **Twist axis** and enable **Hinge** to allow only rotation around that local axis.
**Set rest pose** uses the authored local rotation at the playhead as the reference for joint limits.
For a two-segment arm or leg, assign an independent point as the **Pole target** on the tip.
The purple guide controls the elbow or knee direction. Adjust **Pole angle** to rotate that plane.

**IK influence** keys the blend on the tip at the current frame. Zero uses forward kinematics (FK),
one uses the solved pose, and intermediate values blend the joint rotations.
**Bake IK** samples the selected inclusive range into local joint keys and sets the tip influence to
zero there. Undo restores the previous animation. Bake before exporting to a format without IK.

Hold **Shift** with a constrained joint selected to show drag handles. Drag the blue cone center to
aim it, or drag horizontally on the blue rim or orange roll handles to change the limits.
Release to commit one edit, or press Escape to cancel. Selecting an animated target shows its
key positions connected in time order. See [rope.lua](../LUAScript.md#ropelua) for an example.

## Scripting

You can also create animations from [scripts](../LUAScript.md). There is an example available with `animate.lua` where you can create a few character animations based on node names.
