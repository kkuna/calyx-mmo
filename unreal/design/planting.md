# What grows in the Reach

Woods, meadow, reeds and stones for the whole Emerald Reach, from the passes in the west to the Aqueduct Gate. Redrock, Frostveil and the Crater have none yet. Nothing is placed by hand and no list is saved. Rules say what grows where, and the same rules give the same plants on every PC and at every start. Only meshes the game already ships are used.

## The rules

All of them are in `ReachPlanting.inl`, in centimetres, X east and Y south.

| What decides | What it does |
| --- | --- |
| Slope | No tree over 37 degrees, or over 30 inside the walkable ground. Grass thins from 26 and stops at 47. Rock and scree begin at 24 and are thickest from 40, in falls with bare bank between them. Fern and clover are flat, so they stay under 15 and 20 |
| Water | Stands of reeds in the last 3 m, with open bank between them. Lusher grass and fern for 11 m. No tree within 3 m, nothing in the water |
| Roads | Grass keeps 1.3 m from the middle of a trail and 2.7 m from a paved road, and is trodden short beside both. Trees keep 5 and 8 m, brush 3 and 5 m, rock 7 m |
| Height and shade | Woods are likelier high up, on ground that falls away north and along the foot of the closing banks. They come in clumps about 50 m wide with glades. Pines take over with height |
| Machines | Nothing taller than a knee within 9 to 17 m of each place, more for a herd. Grass is short there. Poppies keep 15 m further off, because red is a machine's signal |
| Landmarks | No tree stands on a line listed in `Sights`, from a road to a landmark or a herd. None stands in or in front of [a built landmark](landmarks.md): `landmarks_build.py` writes those circles and views |
| Places | `Stands` asks for a wood or an open meadow where a view needs one |

**Sower Fields** is two strips of old ploughland with a hedge bank between them. Rows 2.1 m apart still show as lines of tall crop grass, thick in some stretches and gone in others.

**Flowers** mark places: larkspur and daisies by water, poppies and buttercups at the fields, larkspur in the woods, and single drifts in the open. They are rare everywhere else.

The first region keeps [its own planting](meadow.md), with one change: at the West Depot the wood stands back from the machines that live there, and the grass round them is short. The loose stones on the hill by the aqueduct now lie in clumps.

## The ground under it

`planting_check.py` writes how much shade and how much old field there is at every point of the 2 m ground. `valley_ground.py` mixes litter and straw into the ground's colours from that file, so the ground changes where the plants do. It is not a painted map: that is still to come.

**Why the banks were black.** The ground's painted colours were turned into light twice, once by the import and once in the material. Rock meant to reflect 12 percent of the light reflected 2, and dirt roads 3 instead of 16. Turf comes from a texture, so it was right, and any steep bank in shade beside it looked like a hole. The light was never at fault: with all colour taken away, the same banks are evenly lit. `paint()` now makes up for it in the Reach. Redrock, Frostveil and the Crater are still darker than their colours on the map. Mend the material itself when they get their planting.

## How it is drawn

Trees, brush and stones are placed once, at the start, as instances. Grass and flowers are not. `UReachMeadowComponent` keeps the squares of 32 m that lie within 65 m of the camera. Worker threads work out the plants, and the game thread gives them at most 0.8 ms of a frame. A square goes when it is 82 m away. No grass was ever drawn past 64 m, so nothing is missing.

| Kind | Shadow | Solid |
| --- | --- | --- |
| Oak, pine | Within 7.5 m of the walkable ground, and cached. Further up the banks none | Trunk |
| Bush, fern, clover, grass, flowers | None | No |
| Rock from 0.3 of full size | Yes, cached | Yes |
| Smaller stones | Yes, cached | No |

Every plant has lighter versions of its own for a distance, made in `reach_build.py`, `meadow_build.py` and `foundry_build.py`. Trees have four: full, from 28 m, from 70 m and from 140 m, where an oak is 250 triangles instead of 19,204. **Until 1 January 2027 the game did not use any of them.** Unreal marks each level after the first for a reduction of its own and quietly halved the full model again and again, so a far oak cost twice what ours does and lost whole sprigs of leaves. `reach_lods.py` turns that off for all 33 plants, and fails if a plant in the game has other triangle counts than ours.

Density follows the foliage setting: all of it on Epic and High, half on Medium, a third on Low. Trees, rocks and brush stay the same on every setting, because people steer by them.

## How many

| Kind | Whole Reach |
| --- | --- |
| Oak | 811 |
| Pine | 2,424 |
| Hazel brush | 1,448 |
| Rock and scree | 1,981 |
| Meadow grass, seed heads, short grass | 458,025, 148,976 and 57,627 |
| Clover, fern | 89,728 and 76,209 |
| Daisy, larkspur, buttercup, poppy | 1,162, 797, 819 and 359 |

The grass is what the rules would plant if all of it stood at once. Only the squares round the camera exist: about 110,000 plants on Epic, and at most 65,000 within 64 m past the first region. 1,634 trunks and rocks past the first region are solid.

## What it costs

**Frame time:** on Epic every new view costs the graphics card less than Sunreach town does, in all three rounds. On the default settings one reading of the hill was 0.13 ms over town, the others were under. The bare valley was cheaper still at the fields, the overpass and the lake, by 1.9 to 2.7 ms on Epic. Whether town, the hunting ground and the western road stayed within 0.3 ms of before is **not settled**: another game was running and the rounds differ by more than that. The numbers are in [the frame rate note](performance.md#what-the-planting-costs).

**The server** creates no grass, flowers or brush and draws nothing. It gets one plain collision shape for each trunk and rock a Seeker could walk into: 1,634 past the first region, 1,008 more in all than before the planting. They cost no measurable time. The saved navigation already goes round them, so they are not registered for navigation again, which saved 16 MiB.

Twenty Seekers and the whole population for 48 seconds, on 1 January 2027, **with another game running on the PC**. `hunt.py test --no-plants` leaves the shapes out on every process.

| Pair | Updates a second, with / without | Work per update, mean | Middle | Server memory, MiB |
| --- | --- | --- | --- | --- |
| First | 57.6 / 55.7 | 13.4 / 13.8 ms | 12.6 / 12.3 ms | 2,057 / 2,015 |
| Second, order turned round, after the navigation change | 59.4 / 59.2 | 11.0 / 11.1 ms | 10.8 / 10.7 ms | 2,047 / 2,034 |

Before the planting, on a quiet PC, the same run gave 60 updates, 5.8 to 6.4 ms and 2,040 to 2,046 MiB. The other game explains the difference in time as far as we can tell: a valley with nobody in it, every machine asleep, takes 1.1 ms now and took 0.42 that afternoon. Repeat the run on a quiet PC to be sure.

**Start-up:** a server's navigation is ready after about 15 seconds on a quiet PC, as before. The client places its trees in about 0.3 seconds and the first grass in 0.1, and loads the level in 3.4 seconds against 3.3 to 3.4.

## Change a rule

1. Edit `ReachPlanting.inl`. Each grid has its own seeds: trees from 401, brush from 421, rock from 441, outcrops from 481, flower drifts from 551. Another seed gives other places under the same rules.
2. Run `python scripts/planting_check.py`. It compiles the rules without Unreal, counts, checks and draws a map to `assets/valley/work/planting.png`. It takes a few seconds.
3. Build the editor.
4. If a tree or a stone moved, run `python scripts/check_navigation.py --bake`, then without `--bake`. The server compares the two and keeps machines in the first region if they differ.
5. If woods or fields moved, bring the ground's colours along. The middle step uses Blender's Python:

```
python scripts/planting_check.py
python scripts/valley_ground.py mesh
python scripts/local_runtime.py valley_colour_import.py
```

**When a machine moves**, move its row in `Clearings` too. The rule `Calyx.Planting.Clearings` fails if a machine past the first region has less than 6 m of open ground.

**When a tree's shape changes** in `reach_build.py`, only the trees need to go in again:

```
<blender>/5.3/python/bin/python.exe scripts/reach_build.py -- trees
python scripts/local_runtime.py reach_trees_import.py
python scripts/local_runtime.py reach_lods.py
```

## Check it

| Check | What it covers |
| --- | --- |
| `planting_check.py` | Water, roads, room for machines, steepest tree, at most 65,000 plants within 64 m of a player past the first region |
| `reach_check.py`, `meadow_check.py`, `vista_check.py` | The first region and the hills |
| `check_rules.py` | Room round each machine, in the built game |
| `check_navigation.py`, `check_valley.py` | The saved navigation fits, and every road can be walked |
| `check_perf.py --views "fields;overpass;lake;hill;gate"` | Frame time at the five views past the first region |
