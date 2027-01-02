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

Select the clip to see the **Sound** section of the Node Inspector, or
double-click it in the Scene panel to open the Audio Data editor. Both views
show the waveform, playback position, duration and sample rate. Stereo clips
have one waveform per channel. Click or drag in the waveform to audition
a section. **Play sound** starts at the beginning and **Stop sound** ends the preview.

Adjust **Volume** and **Pitch** while listening. A pitch of 1 plays at the
original rate. **Loop** repeats the clip. Preview uses the clip's volume
independently of camera distance.

Enable **Ambient** to play the sound automatically in Game View. Under
**Source**, choose **This node** to use the speaker's own position, or
search for a moving node to follow. **Range** sets the audible distance
in scene units. Zero disables distance attenuation. **Falloff** selects
linear or quadratic attenuation. The camera meter shows the resulting
level before channel selection and master volume.

Give several clips the same **Channel** name and press Enter to play at most
one at a time. For example, assign `boat-engine` to several ambient motors.
The loudest motor at the camera plays. Triggered sounds skip a busy channel.
Leave **Channel** empty to allow simultaneous playback.

The playback settings are also available in **Node Properties**.
