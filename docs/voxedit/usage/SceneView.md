# Scene View

![voxedit-scene](../../img/voxedit-scene.png)

Here you can see all the nodes and their hierarchy in the scene. You can change the parents by using drag and drop and use a actions from the context menu for each nodes.

You can hide or show nodes from the viewport or lock them to execute some actions on all locked nodes at the same time.

It's also possible to use the play button to loop through all nodes in your scene. Make sure to check out the `Model animation speed` in the options menu to change the animation speed.

Next to these options you can create new nodes - e.g. __model__, __camera__ or __group__ nodes here.

## Lights

New scenes start with a directional **Sun**. Select it in the Inspector to edit its color, intensity, elevation, or azimuth. The **Noon**, **Evening**, and **Morning** presets rotate the selected directional light. The direction is part of the node transform and can be animated.

Scene Mode and Edit Mode share the same ambient color, light nodes, and shadow settings. Both use assigned voxel normals for lighting and use face normals on cubic voxels with no assigned normal. The path tracer shades from voxel geometry at frame zero and computes light-node shadows and illumination from emissive voxels. Both renderers use up to 32 visible light nodes.

For a night scene, lower **Ambient intensity** in **Scene settings** and dim the Sun in the Inspector. At zero ambient intensity, the forward viewport lights geometry only with scene light nodes. Ambient color and intensity are stored with the scene. Scenes without a saved ambient color start with a neutral gray. The path tracer uses its sky intensity for environmental light.

Point and spot lights get weaker with distance. **Range** sets a cutoff, and zero removes the cutoff. The spot's inner cone is fully lit and the outer cone marks the edge of its falloff. Choose a filmic or Reinhard tone mapper to retain detail in bright areas. **None** clips values above the display range.

With `cl_shadowmap` enabled, the real-time renderer can cast shadows from one directional light and up to eight point or spot lights. Set `cl_localshadows` to choose the local light limit (default 4). Zero keeps directional shadows only. Local lights need a **Range** above 0.1. Place the light outside the solid voxels of its fixture. Light sources inside the camera frustum take priority, with brighter lights near the camera target ranked first. Spare slots go to lights outside the frame whose range reaches into view.

## Particle Editor

Use **File -> New particle** or **File -> Load preset** to add an emitter to the scene, or select an existing emitter in the Scene Graph. The preview stays empty until an emitter is created or selected, and changes apply to the emitter as you edit using the scene's global undo/redo history. **File -> Save** saves the scene to disk.

Use **File -> Load preset** to copy a built-in preset's values into the selected emitter, or create a new emitter with those values when none is selected yet. Use **Edit -> Duplicate** to clone an existing customized emitter. Drag swatches from the Palette panel onto **Birth color**, **Middle color**, or **End color** to set the particle's color and opacity at that point in its life.

With an emitter selected, the Palette panel shows swatches from its closest model ancestor, or the scene's first model when there is no model ancestor. In a scene without models it shows the default palette.

Choose **Voxel** under **Shape** to emit temporary 3D blocks. Size controls the half-height and aspect scales both horizontal axes. With zero spin the blocks stay aligned to the world axes. Gravity, lifetime and color curves work as for other particles. The blocks leave the scene's editable volumes intact.

In lit scene views and the scene player, particles receive scene lighting and shadows. Voxel particles use the normal of each face. Additive effects and particles with positive emission keep their own brightness. The standalone Particle Editor preview uses fixed lighting.

To layer an effect, add a particle emitter under another emitter in the Scene Graph. When the parent fires, its child emitters fire with it.

For a custom sprite, choose an embedded Data node from **Sprite image** under
**Appearance**. Each emitter in a layered effect can choose its own image.
The same scene image can be shared by multiple emitters. **Import PNG** creates
an image Data node at the scene root and assigns it to the selected emitter.
Choose **None** to clear the assignment while keeping the Data node in the scene.

Use the timeline below the preview to play, step through, or scrub the effect, and set the playback speed and loop period. **Reset camera** restores the preview angle and fits the current particles.

**View -> Grid** toggles the preview grid using the same setting as the viewport. The **Scene preview** menu controls playback in the scene viewport. A running scene preview picks up emitter settings without resetting the playhead.
