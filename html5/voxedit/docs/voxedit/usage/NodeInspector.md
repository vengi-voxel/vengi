# Node Inspector

![voxedit-nodeinspector-edit](../../img/voxedit-nodeinspector-edit.png)

The node inspector in edit mode can change the size and the position of the voxel volume. Usually you don't want to modify the position of the volume in edit mode, but in scene mode. See below.

![voxedit-nodeinspector-scene](../../img/voxedit-nodeinspector-scene.png)

The node inspector in scene mode allows one to change the transforms of the scene graph node. You can rotate, scale and move the node in the world to arrange your objects in your scene.

Double-click an embedded image Data node in the Scene panel to preview it. VoxEdit
uses the MIME type to identify the image, so a PNG sprite can be previewed even
when its node name has no file extension. Images up to 2048 pixels per side can
be previewed. The Data node stays selected for the Scene View gizmo.

Drop an image from [Asset browser > Images](Assets.md#images) onto an image Data node or an empty Data
node to store the image as a PNG. **Copy image from** in the preview copies the
contents of an existing image Data node into the selected node. Both operations
keep the target's UUID and support Undo. Any emitter referencing that UUID sees
the replacement.

## Audio Data nodes

Use **Import Data from file** in the Scene panel to embed a WAV or Ogg Vorbis
clip up to 1 MiB in a VENGI scene. In Scene Mode, click its speaker marker to
select it or use the Scene panel. Move it with the Scene View gizmo.

Double-click the clip in the Scene panel to open the Audio Data editor. It shows
the clip's waveform, duration and sample rate. Stereo clips have one waveform per
channel. **Play sound** and **Stop sound** audition the clip.

**Volume** sets the level, **Pitch** sets the playback rate (1 is the original
pitch), and **Loop** repeats the clip. **Range** and **Falloff** store the
distance and attenuation curve for spatial playback. Zero range is
non-positional. The audition plays at the set volume regardless of camera position.
The same settings are available in **Node Properties**.
