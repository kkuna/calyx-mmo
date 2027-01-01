# The scanned ground and rocks of the Reach

Four ground scans, a boulder and a cliff by Quixel Megascans stand over the generated ones. They are free, and they stay out of Git. [The art record](../../art/README.md#art-that-is-not-in-git) says how to get them.

Only what is drawn changes. A server, a check without a renderer and a client without the files all have the same ground, the same solid shapes and the same navigation. Without the files the Reach looks as it was generated.

## Files

| File | Job |
| --- | --- |
| `scripts/fab_world_import.py` | Reads six zips from `cache/fab-world` and makes `/Game/Hunt/LocalFab/World`: 14 textures, 5 materials and 8 meshes. About 25 seconds, and safe to run again |
| `Calyx/Source/Calyx/ReachLocalArt.cpp` | Runs last in `ACalyxClearing::BeginPlay`, on machines that draw. Finds the generated ground and boulders and puts the scans over them. Holds the places of the cliffs |
| `scripts/reach_ground_import.py` | Reimports only the drawn ground of the first region, when its colours have changed and its shape has not |

The ground is used only when all three of its materials are there, and the rocks only when all eight meshes are. The log says what was found: `Reach scans: 135 pieces of ground, 166 boulders, 17 cliffs`. The 166 are 145 boulders and 21 kerb blocks.

To compare, type `calyx.ScannedGround 0` or `calyx.ScannedRocks 0` in an editor build, or give them to `check_perf.py --sets`. `-CalyxNoScans` starts the game as if nothing had been imported.

## What decides the ground

The meshes and their vertex colours are the same as before, so every path and bank stays where it was.

| Material | Worn by | Made of |
| --- | --- | --- |
| `M_ScanGround` | `SM_ReachGround`, the first region | Uncut Grass on turf. Forest Floor under trees. Forest Path on bare earth, with Pebble Ground showing through as an old road's cobbles. Pebble Ground in the creek bed. The game's own stone on steep ground |
| `MI_ScanVerge` | The earth of West Depot and the other sites | The same, with the woods turned off |
| `M_ScanValley` | The tiles of the whole valley | The painted colour, unchanged, with a grain from a scan: grass on green land, litter on brown tracks, stone where it is steep or red. Near the Reach it turns into the same turf |

- **Woods.** The alpha of `SM_ReachGround` says how close the nearest trees are. `valley_ground.py` takes it from the planting and fades it out before the valley's tiles begin. The generated material does not read it.
- **Colour.** Each scan is scaled to the average colour of the surface it replaces. That is why the edge between converted and painted land does not show.
- **Edges.** Path and grass meet by height: the stones and chips of the path come through the grass first.
- **Repeats.** Up close a scan lies at its real 2 m, in patches turned two different ways. From 9 to 36 m it gives way to the same scan at 7.6 m, turned a third way. A slow change of brightness, 22 m and 97 m long, runs over everything.
- **Cost.** Normal maps are only read up close, and a surface that is not there is not read at all.

The scans' normal maps have green pointing up, as glTF does. The import turns it over.

## Rocks

All 145 generated boulders get one of three cuts of the same scan, each turned differently and sized to lie over the generated boulder. The two shapes stay within about 9 cm of each other on average and 32 cm at worst. What is solid is still the generated shape. A boulder's place picks its cut, so it looks the same in every session.

The 21 low kerb blocks along the western road get the boulder too, at the size of the block they cover.

The cliff stands in the steep banks that close the valley, 17 times in nine places north of the Reach. There are two cuts, one a mirror of the other. Every one is at least 2.5 m outside the walkable ground, up a bank of 54 to 69 degrees where nobody can stand, so none of them is solid. Each was fitted to its bank by trying sizes, tilts and depths against the heights in `Valley.ground`: between 37% and 62% of the face shows, its lower edge stands 22 to 33 cm off the bank on average and 89 cm at the worst point, and the foot and the open back are in the hill. If the valley's edge moves, a cliff that would stand in the open is left out.

## What it costs

Nothing that can be measured. GPU milliseconds at 2560 × 1440 on the player's PC, 1 January 2027, both looks twice in one session:

| View | Epic, without | Epic, with | New default, without | New default, with |
| --- | --- | --- | --- | --- |
| Town | 8.24, 8.28 | 8.29, 8.30 | 4.79, 4.78 | 4.81, 4.76 |
| Hunting ground | 8.85, 8.87 | 8.86, 8.90 | 5.06, 5.09 | 5.10, 5.13 |
| Western road | 8.32, 8.31 | 8.34, 8.38 | 4.50, 4.56 | 4.56, 4.50 |

The banks with the cliffs have no measured view. To see them, give the performance camera `-CalyxPerfPitch=14`: it looks 6 degrees down by default and misses most of them.

## Where it shows

The road, the town's lane, bare earth and every rock look clearly better. From the valley floor the cliffs read as a rocky crest along the northern ridge. The open meadow and the ford hardly change, because planted grass covers the ground there. Better ground alone does not fix a place that looks empty or random: past the first region the valley still has no planting.

## Rules to keep

- Nothing under `LocalFab` may be solid, or decide where anything stands.
- To make a scan solid, give the generated shape a collision first, on the server too, and rebake the navigation as [the valley note](valley.md#one-file-says-what-the-ground-is) says.
- When `M_ReachGround` or `M_ValleyGround` changes its vertex colours or patterns, change the two scan materials with it.
