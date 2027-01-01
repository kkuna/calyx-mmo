# The near meadow

Finer grass and wildflowers for the first region. The rest of the Emerald Reach wears the same meshes under [its own rules](planting.md). They replace the look of six kinds of plant in [the Reach](reach.md). Everything is original and built locally.

## What changed

- **Seed heads.** One fat bulb on a straight stem became three stands: airy bent grass, slim nodding foxtail and hanging wild oat. Stems in one clump differ in height by up to two times, and the stand rises and dips every metre or so.
- **Blades.** Narrower, with a short understorey under long arching ones, a little straw and a few wisps gone to seed. Two looks.
- **Flowers.** Daisies have separate petals. Poppies have four lobed petals and range from goblet to wide open. Larkspur has small hooded florets on spires of uneven height. Heads tilt 24 to 62 degrees, so they show a face to the camera instead of an edge.
- **Where flowers grow.** In sixteen drifts, at sunny edges and by the water. Plain grass covers the rest, and it is trodden short beside paths. There are about 1,700 flowers, down from 13,000.
- **Planting.** Flowers turn to the sun, give or take 75 degrees. One plant in ten in a flower drift is a neighbour of another colour. Drift edges are looser, and the two seed drifts near the start let more green through.

Paths, wind, cull distances and material are as before. The meadow now runs 84 m west, so `meadow_check.py` budgets the plants within 64 m of a player, past which no grass is drawn: at most 80,000, and 78,000 in the thickest stretch. On the bank above Sunreach the grass is short and has no seed heads, because the camera backs into it behind the Lodge. Ferns, clover, short grass and the far hillside planting in `ReachVista.cpp` keep their Reach meshes.

## Files

| File | Job |
| --- | --- |
| `scripts/meadow_build.py` | Builds 12 meshes with three LODs each in Blender, about 2 seconds |
| `scripts/meadow_import.py` | Imports them to `/Game/Hunt/Meadow`. Run in Unreal |
| `scripts/meadow_layout.py` | Writes out every clump with its variant and colouring. Holds the LOD distances |
| `scripts/meadow_check.py` | Offline checks, under a minute |
| `scripts/meadow_preview.py` | Offline before and after at the game camera. Uses the GPU |
| `EmeraldReach.cpp` | `Variant`, `Drifts` and `MeadowCell` place plants, and `ReachMeadow.cpp` draws the squares round the camera. `Meadow` and `MeshesFor` choose meshes |

## Rules to keep

- Meshes wear `M_ReachPlant` unchanged. Vertex RGB is colour, A is how far the wind moves it, and roots stay at zero.
- `Repaint()` finds petals and straw by colour. Poppy petals keep red between 148 and 218. Nothing else may be red, because red reads as a machine signal.
- Each plant draws from its own random stream, so heads stay in place when the LOD changes.
- Flowers lean towards +X in the mesh. The layout turns +X to the sun.
- If any mesh of a kind is missing, that whole kind falls back to its Reach mesh and the log says so.

## Triangles

Meadow triangles within 64 m and in view, from `meadow_check.py`. Grass casts no shadow maps, so these are drawn once.

| View | Before | After |
| --- | --- | --- |
| Opening | 630,000 | 606,000 |
| Gate | 384,000 | 540,000 |
| Creek | 201,000 | 299,000 |

If the GPU is short of time, lower the first number for `Seed` and `Blade` in `meadow_layout.py` and import again.

## Still to judge in Unreal

Shimmer on the thinnest seeds in wind, LOD changes at 8 to 9 m, brightness of the pale seed heads in full sun, and frame time at the gate.
