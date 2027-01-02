# The whole valley, in rough form

The ground for all four regions of [the plan](../../docs/09-world-plan.md), 1,440 by 1,360 m. You can walk every road on the map from Sunreach. [Woods, meadow and reeds](planting.md) cover the Emerald Reach, [machines](population.md) live in it, and [two of its landmarks](landmarks.md) are built. Redrock, Frostveil and the Crater are still bare. Plain shapes stand where the other landmarks will be, at their real size, so distances and sightlines can be judged before anyone builds art.

## Walk it

Leave Sunreach by the west gate for the High road and Frostveil, or by the east gate for the East road and Redrock. The roads are a worn track on the ground.

| Landmark | Stand-in |
| --- | --- |
| The Dish, Surveyor's Hill | A tipped pale disc above town. A rust-red mast on the hill |
| Aqueduct | Stone piers from the arches by the ring to the Foundry. One in five has fallen. None within 45 m of the built gate |
| Sunk Street, Relay 2 | Two rows of blocks along the road. A leaning rust tower with a teal band, 46 m |
| Raider Yard, Forge-Vault, Foundry | A palisade. A dark block with a red door. A hall and three stacks |
| Frostveil | Sheds, a mast with a teal head, blocks of ice, a low bunker, eight pylons |
| The Titan | A figure 300 m long on the north crest, feet to the west |
| Transmitter | A dark cone 78 m high with a red beam 420 m tall |

The Ash stair has a gate at each end until the finale. The Foundry you can fight in is still through the ring. The hall at the end of the road only marks the spot.

## One file says what the ground is

`Content/Hunt/Valley/Valley.ground` (2 MB) holds a height every 2 m, how far each spot is from the edge and from a road, the roads themselves and the walls. `valley_ground.py` works it out from the points in `world_plan_map.py`, so the map, the ground, the collision and the server cannot disagree.

| File | Job |
| --- | --- |
| `scripts/valley_ground.py` | `ground` writes that file. `mesh` cuts the meshes |
| `scripts/valley_import.py` | Makes `/Game/Hunt/Valley`, and the first region's ground where the two meet |
| `Calyx/Source/Calyx/CalyxValley.cpp` | Loads the file, lists the landmarks, draws the land |
| `Calyx/Source/Calyx/ReachTraversal.cpp` | Collision for the ground, and the invisible walls |
| `Calyx/Source/Calyx/ReachNavigation.cpp` | Lays the ready-made navigation |
| `scripts/check_valley.py` | Walks every road and times it. `--shots` takes 18 pictures |

After changing the plan's points or anything in `valley_ground.py`, from `unreal`, with Blender's Python for the steps marked *:

```
python scripts/reach_layout.py --old            # the first region's own heights
python scripts/valley_ground.py ground          # * prints each road's slope and room
python scripts/reach_layout.py                  # where the two grounds meet
python scripts/planting_check.py                # where the woods and old fields are, for the ground's colours
python scripts/valley_ground.py mesh            # *
python scripts/local_runtime.py valley_import.py
python scripts/check_navigation.py --bake       # under a minute
python scripts/check_navigation.py
python scripts/check_valley.py
```

Moving a solid object anywhere outside the first region needs the last three. The server compares what stands there with what the navigation was built round. If they differ it logs an error and machines stay in the first region. Players can still walk everywhere.

If only the colours of the first region's ground changed, run `reach_ground_import.py` instead of `valley_import.py`. If only the colours of the valley's pieces changed, run `valley_colour_import.py`. Neither touches anything solid. [The scanned ground](scanned-ground.md) is drawn over all of this on machines that have it.

## Where the old ground meets the new

- Inside 50 m of the line in `WestReach.h` nothing changed. Over the next 6 m the old hills turn into the valley's.
- The fine ground, with 75 cm cells, fills a box from 140 m west to 60 m east and 60 m to either side. The 2 m ground begins at its sides. `Reach::Surface` gives the height of whichever mesh is there, on its own triangles.
- Cracks where the two grids meet are hidden by a 70 cm apron hanging from every open side.
- The box edge is never closer than 4 m to the old boundary, so the old boulders and brush still mark it. Half of them went, and none stand on a road.

## Collision

Each piece of land is 128 m wide and there are two meshes of it: a Nanite one to draw, and a plain one to walk on. Pieces nobody can reach have no second mesh. The walls stand 5 m up the bank that closes the valley. They stop Seekers and machines, never arrows or the camera.

A saved position outside those walls is not used, and the Seeker wakes at Sunreach. `Valley::Contains` decides.

## Navigation

The server still builds the first region itself, 253 tiles, because helpers and quests change what stands there. Around it go about 9,300 tiles saved in `ValleyNav.bin` (1.3 MB). Building all of them at every start would take five minutes at the pace the game allows itself.

## What it costs

| | Without | With |
| --- | --- | --- |
| Server ready, navigation included | 14 to 15 s | 14.5 s |
| Server memory, uncooked | 1,608 MB | 2,010 MB |
| The same with 20 players | not measured | 2,038 MB, 60 updates a second |
| Frame time | | [no difference](performance.md#what-the-whole-valleys-ground-costs) |

Nearly all of the extra memory arrives while the server loads the 93 collision pieces, about 4 MB each. The engine's own list of objects counts far less than that, so a cooked server may need less. Start anything with `-CalyxNoValley` to compare.

## Rules to keep

- Roads climb at most 18 percent and trails 30. `valley_ground.py` cuts and fills until they do.
- Every pass is at least 20 m wide.
- New landmarks go in `MakeMarks` in `CalyxValley.cpp` until they have art. Built ones go in [the landmarks' own file](landmarks.md#add-the-next-one). The Ash stair's gates stay last in that list, so that no other solid changes its network name when they open.
- The combat ground texture and the painted map still stop at the first region. The planting covers the Emerald Reach and stops at the passes.
