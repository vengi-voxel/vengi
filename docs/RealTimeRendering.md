# Real-time rendering

VoxEdit's scene viewport and the Scene Player use meshes by default.
For still images with the **Render** viewport, see [Path tracer](PathTracer.md).

## Scene Player quality

Start with **Options > Quality > Auto**. The player adjusts quality to keep
the frame rate up. For a fixed preset, use the same menu or set `cl_quality`.

| Preset | What changes |
| --- | --- |
| High | Full resolution, detailed shadows, bloom and smoother edges. |
| Medium | Full resolution, fewer local shadows and no multisampling. |
| Low | Reduced 3D resolution, no shadows or bloom. |

The interface stays at full resolution. VoxEdit does not adjust quality automatically.

## Voxel ray casting

For reflections and indirect lighting in game scenes, enable **Voxel ray casting**
under **Options** in the Scene Player or **Options > Rendering** in VoxEdit.
In the Scene Player, choose **Medium** or **High** to see these effects.
In VoxEdit, use **Game View** to preview the lighting and run the scene script.

Ray casting works with solid cubic voxels. Wireframe, points and smooth surfaces
use meshes. Switching back to meshes can briefly pause large scenes.

In the web player, the setting resets on reload. If the player fails to start,
remove `r_raycast=true` from the [URL](Configuration.md#browser-urls).

## Experimental voxel BVH

If a large, detailed scene runs slowly, try `r_voxelbvh 1`. The renderer
automatically chooses between meshes and a bounding volume hierarchy (BVH).
Regular voxel ray casting takes precedence, so turn it off first.

```sh
vengi-scenegame -set r_raycast false -set r_voxelbvh 1 --scene level.vengi
```

The BVH uses extra memory and can change the appearance of edges and shadows.
Set `r_voxelbvh 0` to disable it (the default) or `r_voxelbvh 2` to force it
where supported. The setting lasts for one session.

For scenes with expensive sun shadows, try `r_voxelbvh 3`. This mode forces
the BVH and traces only the shadow map pages requested by visible opaque
surfaces each frame. It needs about 29 MiB of extra GPU memory at 1280x720
with four 1024x1024 cascades. It falls back to direct shadow rays when
fragment shader storage is unavailable.
