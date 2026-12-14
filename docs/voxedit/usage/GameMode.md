# Game mode

The **Game mode** panel has two independent controls.

- **Physics simulation** advances models marked **Physics enabled** in the Node
  Inspector. Use it in the Scene viewport with your current camera. Turning it
  off restores the models' authored transforms. Approved scene scripts can apply
  impulses during [scene simulation](../../LUAScript.md#scene-simulation).
  Set **Ground friction** on a physics-enabled model to control how quickly it
  slows down on the ground. `0` keeps horizontal speed and `1` stops it on
  sustained ground contact.
- **First-person controls** switches the active viewport to an eye camera and
  enables player collision and gravity. The settings below it control movement,
  jumping, and body size. You can still place voxels in [edit mode](SceneAndEditMode.md).

Enable both to walk through a simulated scene.
