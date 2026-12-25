# SceneGame performance

Track the changes on Vengi master and in the local Battle Orders scripts. Test the engine with Battle Orders, Kartfest and Clover Green using the same build and graphics settings. Keep the desktop mesh policy and the smaller WebAssembly buffers until comparisons justify a change.

- [x] 1. Reuse Lua vectors for Battle Orders HUD markers and dashed lines.
- [x] 2. Add a capacity-preserving reset to DynamicMap and reuse hot maps.
- [x] 3. Cache root data node lookups across script updates and invalidate on changes.
- [x] 4. Improve mesh buffer growth and compare both allocation strategies.
- [x] 5. Reuse the decal renderer's temporary arrays.
- [x] 6. Reserve output space before expanding includes.
- [x] 7. Reduce repeated allocation during sparse volume loading.
- [x] 8. Reduce the memory used by node properties, animations and palettes.
- [x] 9. Reduce UUID lookups and repeated frame transform work.
- [x] 10. Fix the MeshState extraction path that allocates vertex and index buffers, releases them in extractSurface and allocates them again in addVertex and addTriangle.

## Verification

Linux release build, OpenGL on RTX 3060 Ti, 1920 x 1080, shadows at 1024,
bloom enabled, VSync and frame cap off. The baseline was Vengi a2073a4123.
The Battle Orders workspace included local changes in both measurements.
The HUD change is in Battle Orders efe49df on main. Kartfest and Clover Green
used their original scripts with local test drivers.

- Battle Orders, Dry Docks, seed 1944. Three versus three, AI turn, movement
  preview, aiming and inventory.
- Kartfest, course 5. Four karts with scripted steering and item use.
- Clover Green, hole 1. Two players taking simultaneous shots with live physics.

Heaptrack counts exclude detected graphics drivers and measurement probes.
Startup ends at frame 80. Play covers the next 2590 frames. Requested bytes
include allocations subsequently freed. RSS at frame 2199 and average FPS
over frames 301 to 2700 are medians of three separate runs per game.

| Game | Startup allocations | Play allocations | Play requests (MiB) | RSS (MiB) | FPS |
|---|---:|---:|---:|---:|---:|
| Battle Orders | 298873 -> 161231 | 627694 -> 202561 | 1981 -> 614 | 563 -> 509 | 748 -> 754 |
| Kartfest | 133442 -> 78723 | 157580 -> 147394 | 2176 -> 750 | 553 -> 514 | 406 -> 404 |
| Clover Green | 54557 -> 49371 | 61043 -> 77351 | 126 -> 21 | 450 -> 446 | 703 -> 702 |

Clover Green's mouse input differed between the two runs. Mouse position,
viewport rays and vector addition and multiplication together accounted for
24 calls before and 18564 after. Excluding those sites gives 61019 and 58787
calls. FPS differences are small and do not establish a speedup.

## Findings by task

1. Battle Orders Vec3 constructor allocations fell from 409813 to 18932.
2. All three games went from 2590 allocations in changesFor to zero during
   play. The transform cache also stopped allocating during this interval.
3. Battle Orders namedData went from 10360 allocations to zero during play.
4. Both initial buffer sizes were measured on Linux. Small buffers still
   require more growth, so platform defaults are unchanged.
5. Battle Orders decal rendering went from 5180 allocations to zero in play.
6. Startup calls under handleIncludes fell from 3358 to 52 in Battle Orders
   and from 3270 to 44 in both other games.
7. Sparse loading prepares touched bricks in slabs of up to 4096 tiles.
   Larger cross sections retain streaming column writes to bound scratch space.
8. Battle Orders live allocation payload at setPalette fell from 29.7 to
   2.8 MiB. Property and animation storage fell from 106.2 to 4.0 MiB at
   the cost of 172 extra property allocations at startup.
9. Across three perf runs the Battle Orders CPU self shares for the const
   UUID lookup and buildFrameTransforms went from 5.79% and 4.80% to 3.50%
   and 2.76%. These are relative user-space cycle shares in Vengi stacks
   after filtering detected graphics drivers.
10. MeshState now reserves only on the first write to each mesh part.
    The following counts cover Mesh construction, addVertex and addTriangle
    under runScheduledExtractions through frame 2670.

| Game | Desktop buffers | Small buffers |
|---|---:|---:|
| Battle Orders | 1464 -> 488 | 2014 -> 897 |
| Kartfest | 3010 -> 982 | 5470 -> 2567 |
| Clover Green | 2172 -> 716 | 2449 -> 934 |

## Checks

657 tests passed across DynamicMap, include expansion, scenegraph,
sceneruntime, voxel, palette, VENGI format and voxelrender. Four renderer
tests were skipped in the offscreen environment. Battle Orders Lua tests,
translation checks and the scripted scene passed. Native runs covered both
mesh settings. Browser and Android builds were not measured.
