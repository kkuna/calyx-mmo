# The vista

**The far half of this is retired.** The valley's own land now stands where the painted ranges, woods and mist began, so `SM_VistaRanges`, `SM_VistaForest` and `SM_VistaMist` are drawn only if `Valley.ground` is missing. New ranges past the valley's edge, out to 2.5 km, are one mesh made by `valley_ground.py`. See [the whole valley](valley.md). What is still in use here: the waterfall, the growth and stains on the aqueduct, and the slopes round the first region.

Ridges, woods, mist and weathering around the [Emerald Reach](reach.md). All of it is original and made locally. It is scenery only: no collision, replication, ticking or light.

## The view

- **Gap behind the ring.** The sky opens between bearings -4 and +12 degrees from the hunter. Only low, pale ridges cross it, so the ring keeps a clean outline.
- **Left of the ring.** A broken sandstone mesa 760 m away, stepping down to the gap. Its beds dip slightly and run on into its neighbours.
- **Right, through the arches.** A second massif, so each arch frames something different.
- **Valley floor.** Conifer spurs close in from both sides, with thin mist between them.
- **Near slopes.** Sandstone ledges follow the contours with talus and brush below them. They are thickest on the hill left of the ring.
- **Aqueduct.** Growth on the string course and coping, hanging ivy, shaken coping stones, damp streaks and faded patches. No two bays match.
- **Water.** A curtain that tears as it drops, with spray where it lands.

## Hooking it up

In `EmeraldReach.cpp`:

1. `#include "ReachVista.h"`
2. In `ACalyxClearing::BeginPlay`, after the dedicated-server and `nullrhi` exit: `BuildReachVista(this);`
3. In the mesh loop, before `ReachMesh(L)` is called: `if (ReachVistaReplaces(L.Mesh)) continue;`

Step 3 hides `SM_ReachMountains` and `SM_ReachFall`. Each is hidden only if its replacement has been imported, so the old scenery stays until then. Without step 3 both versions draw on top of each other.

Import with `scripts/vista_import.py`, after `reach_import.py`. It writes `/Game/Hunt/Vista` only.

## Files

| File | Job |
| --- | --- |
| `Calyx/Source/Calyx/ReachVista.cpp` | Components, stains and the baked table of placements |
| `scripts/vista_layout.py` | Reads ground height and placements from `EmeraldReach.cpp` |
| `scripts/vista_build.py` | Carves the land, makes meshes and textures, bakes the table. Run in Blender |
| `scripts/vista_import.py` | Meshes and materials. Run in Unreal |
| `scripts/vista_check.py` | Offline checks, a few seconds |
| `scripts/vista_preview.py`, `vista_look.py` | Offline renders with Unreal's fog formula |

**If the ground, creek, trees or aqueduct move:** run `vista_layout.py`, then `vista_build.py -- carve ranges forest mist dress`, then import and compile. If only objects moved, `-- carve dress` and a compile are enough. Scratch goes to `assets/vista/work`, which is ignored by Git.

## Rules to keep

- Stones in the table that stand where a Seeker can now walk are left out when the level starts, because they have no collision. Plants there stay, moved onto the new ground and kept off the roads.
- Nothing new stands on the ground inside 49 m. What hangs on the aqueduct nearer than that stays at least 9 m up. The spray is the one exception, and it sits where the old one did.
- The peaks are a list of bearing, distance and height at the top of `vista_build.py`. Keep bearings -4 to +12 under about 8 degrees, apart from the right-hand massif behind the aqueduct.
- The pines, bushes and ivy placed here cast no shadows.
- The ranges cast no shadows. Their own shade is baked into vertex colour from the sun angle in `EmeraldReach.cpp`. If the sun moves, change `SUN` and run `carve ranges forest` again.
- Only faces that can be seen from the walkable area exist. A free camera will find holes behind the ridges.

## Dials

| Where | What |
| --- | --- |
| `M_VistaMist`: `Glow`, `Amount` | Mist brightness and density. Unlit, so it must follow any exposure change |
| `M_VistaDamp`, `M_VistaFaded` | First number in each opacity line is the strength of the stain |
| `Stains` in `ReachVista.cpp` | Where the stains are |

If the GPU is short of time, lower the cull distances of the two grasses in `Kinds` first, then drop `SM_VistaMist`.
