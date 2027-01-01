# The Emerald Reach

A late-summer valley crossed by a broken aqueduct. Everything is original and generated locally.

## The view

New Seekers arrive in [Sunreach](camp.md). Guests and automated checks start here, at X -1000 facing +X. The machine at X +300 stands against a gap of open valley.

- **Foreground:** flagstones in the trail, ankle-high meadow, and daisies and violet spires in drifts.
- **Edge of the fight, 15 to 21 m out:** a broken gate, low walls, boulders and brush. The far side stays low.
- **Landmark, 40 to 100 m out:** 24 m high masonry. Two bays have fallen, and the channel spills into a pool.
- **Beyond:** pine slopes, then three mountain ranges that fade with distance. The main peak shows through the break.

The sun sits behind the hunter's left shoulder. It lights the near faces of the arches, and the trees on that side throw dappled shade. No tree shades the machine. Poppies stay out of the hunting ground so their red cannot be mistaken for a signal.

## Files

| File | Job |
| --- | --- |
| `Calyx/Source/Calyx/EmeraldReach.cpp` | `ACalyxClearing::BeginPlay`: layout, light, haze and solid stones |
| `scripts/reach_layout.py` | Compiles the layout block alone and writes out heights and placements |
| `scripts/reach_build.py` | Builds meshes and textures in Blender, apart from the ground and the creek |
| `scripts/valley_ground.py` | Makes the ground and the creek, because they have to meet the rest of the valley |
| `scripts/reach_import.py` | Imports to `/Game/Hunt/Reach`. Run in Unreal |
| `scripts/reach_trees_import.py` | Imports only the four trees. Run in Unreal |
| `scripts/reach_lods.py` | Makes the game use our own lighter versions of every plant, and checks it. Run in Unreal |
| `scripts/reach_check.py` | Offline checks, about 5 seconds |
| `scripts/reach_preview.py` | Offline renders. Uses the GPU |

The layout block in the C++ file is the only source of placement, and of terrain height within 50 m of the line in `WestReach.h`. Past that the ground belongs to [the whole valley](valley.md). After editing the block, run `reach_layout.py`. If the terrain or creek moved, follow the steps in the valley note. `SM_ReachMountains` is no longer drawn.

## Rules to keep

- Ground is flat at Z 0 inside 21 m, matching the collision floor.
- Nothing solid stands within 14 m of the centre. The nearest is at 15.2 m.
- Solid stones are created before the dedicated-server exit, with fixed names, so server and clients agree on them.
- [Scans](scanned-ground.md) may replace how the ground and boulders look, never what is solid.
- Masonry, rock and land use Nanite. Plants and trees use authored LODs, which Unreal replaces with its own unless [`reach_lods.py`](planting.md#how-it-is-drawn) says not to. Meadow plants cast contact shadows only. Bushes, ivy and trees well outside the walkable edge cast none.
- Vertex colours carry data. Stone: R shade, G moss, B tone. Ground: R bare earth, G rock, B wet, A close to trees, which only [the scanned ground](scanned-ground.md) reads. Plants: RGB colour, A wind.

## Still to judge in Unreal

Exposure, haze density, water, the falling sheet and frame time have only been checked as code. Tune light and haze in `BeginPlay`. If the GPU is short of time, first turn off volumetric fog, then raise `Cell` in the meadow loop.
