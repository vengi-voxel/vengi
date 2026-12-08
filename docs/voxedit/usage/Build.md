# Build

The **Build** panel plays a brick-by-brick assembly animation of the visible
scene. Open it from **View > Build** (`ve_showbuild`).

## Playback

Use the **Playback** menu to pause, restart, loop, and set animation length
(1-30 seconds), bounce strength, and assembly **Mode**. Drag the progress
slider to scrub.

| Mode | Motion |
| --- | --- |
| Fall | Drop from above with settle bounce (default) |
| Circle | Slide in from a horizontal ring |
| Spiral | Helix down while orbiting |
| Chaos | Scatter in from random 3D offsets |
| Rise | Rise from below |
| Grow | Scale up in place from zero |
| Vortex | Spin inward while dropping |

## Camera

Orbit with the right mouse button, pan with the middle mouse button, and zoom
with the scroll wheel. **Camera > Fit to model** recenters the view.

## Export video

Choose **Export video...** to write the full assemble animation as AVI, MPEG2,
or GIF. The save dialog picks the format from the filename extension. Export
uses the panel's seconds, bounce, mode, and current camera pose at 512x512. FPS
comes from the encoder (GIF 10, AVI/MPEG2 25).

Command-line export is available on `vengi-thumbnailer --build`; see
[thumbnailer usage](../../thumbnailer/Usage.md).
