# Game mode

The **Game mode** panel has two independent controls.

- **Physics simulation** advances **Kinematic** bodies in the Scene viewport
  with your current camera. Turning it off restores their authored transforms.
  In the Node Inspector, use **Physics body type** to choose **None** for models
  outside the simulation, **Static** for solid scenery, or **Kinematic** for
  bodies that move and collide. Approved scene scripts can apply impulses
  during [scene simulation](../../LUAScript.md#scene-simulation).
  Enable **Custom collider** to set the center and size in model coordinates.
  Static bodies and triggers then use a solid box. For kinematic bodies, choose
  a box, sphere or capsule. **Capsule length** measures the straight section
  along local Y. The total height includes twice the **Collider radius**.
  Disable **Custom collider** to restore automatic fitting.
  The simulation uses the center of the collider as the center of mass. The
  node pivot sets the model's origin and can be offset from that center.
  In scene mode, toggle **View > Collision shapes** independently of **Bounding box**.
  Cyan shows kinematic bodies, green shows custom static boxes and orange shows
  custom trigger boxes. Static bodies and triggers without a custom box use
  the voxels themselves and have no separate wireframe.
  Set **Ground friction** on a kinematic body to control how quickly it
  slows down on the ground. For boxes it also limits sliding on impact.
  `0` keeps horizontal speed and `1` stops it on
  sustained ground contact. **Mass** controls the change in speed from an
  impulse. **Bounciness** controls how much speed the body retains along the
  blocked axis after a collision. `0` stops it and `1` reflects the full speed
  along that axis for impacts above the low-speed cutoff. Kinematic bodies
  exchange impulses and can spin after off-center impacts. Bodies at rest on
  static voxels can sleep until a collision, impulse or change in support
  wakes them.
- **First-person controls** switches the active viewport to an eye camera and
  enables player collision and gravity. The settings below it control movement,
  jumping, and body size. You can still place voxels in [edit mode](SceneAndEditMode.md).

Enable both to walk through a simulated scene.
