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
| Landmarks | No tree stands on a line listed in `Sights`, from a road to a landmark or a herd |
| Places | `Stands` asks for a wood or an open meadow where a view needs one |

**Sower Fields** is two strips of old ploughland with a hedge bank between them. Rows 2.1 m apart still show as lines of tall crop grass, thick in some stretches and gone in others.

**Flowers** mark places: larkspur and daisies by water, poppies and buttercups at the fields, larkspur in the woods, and single drifts in the open. They are rare everywhere else.

The first region keeps [its own planting](meadow.md), with one change: the wood at the West Depot stands back from the pack that lives there. The loose stones on the hill by the aqueduct now lie in clumps.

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

Density follows the foliage setting: all of it on Epic and High, half on Medium, a third on Low. Trees, rocks and brush stay the same on every setting, because people steer by them.

## How many

| Kind | Whole Reach |
| --- | --- |
| Oak | 844 |
| Pine | 2,450 |
| Hazel brush | 1,448 |
| Rock and scree | 1,981 |
| Meadow grass, seed heads, short grass | 456,744, 150,257 and 57,627 |
| Clover, fern | 89,728 and 76,209 |
| Daisy, larkspur, buttercup, poppy | 1,162, 797, 819 and 359 |

The grass is what the rules would plant if all of it stood at once. Only the squares round the camera exist: about 110,000 plants on Epic, and at most 65,000 within 64 m past the first region. 1,693 trunks and rocks past the first region are solid.

## What it costs

Frame time and start-up time are being measured. The numbers go here and in [the frame rate note](performance.md).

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

## Check it

| Check | What it covers |
| --- | --- |
| `planting_check.py` | Water, roads, room for machines, steepest tree, at most 65,000 plants within 64 m of a player past the first region |
| `reach_check.py`, `meadow_check.py`, `vista_check.py` | The first region and the hills |
| `check_rules.py` | Room round each machine, in the built game |
| `check_navigation.py`, `check_valley.py` | The saved navigation fits, and every road can be walked |
| `check_perf.py --views "fields;overpass;lake;hill;gate"` | Frame time at the five views past the first region |
