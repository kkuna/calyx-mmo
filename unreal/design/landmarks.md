# Landmarks

A landmark tells a player where they are without opening the map, and is worth standing in once they arrive. This note covers the two built by [landmarks_build.py](../scripts/landmarks_build.py): the Broken Overpass and the Aqueduct Gate. The same script builds the [old road](old-road.md) under the overpass.

Both are in the game since 2 January 2027. [CalyxLandmarks.cpp](../Calyx/Source/Calyx/CalyxLandmarks.cpp) places them from `LandmarkTable.inl`, which the build script writes. The other landmarks are still the plain blocks from `MakeMarks` in [CalyxValley.cpp](../Calyx/Source/Calyx/CalyxValley.cpp).

## Broken Overpass

**This is the reference for the Old World's look:** a modern country, abandoned, with its concrete, roads and steel still standing. [Document 13](../../docs/13-old-world-and-what-is-left.md) sets that look. Take the bridge's concrete, asphalt, rails, lamps and sign for the next pieces.

An old road bridge over the High road. Two spans still stand on three piers. A third has broken its back over a pier, and its two lengths make the ramp up. The far end hangs from its bars over a heap of rubble, which is the other way down.

| Part | Numbers |
| --- | --- |
| Deck | 10.2 m above the High road, 11 m wide, 50 m long. The girders' feet are 8.5 m above the ground at the landmark's spot |
| Piers | 24 m apart from middle to middle, about 22 m clear |
| Ramp | 23° at the top, 31° at the foot |
| Hanging end | 33° down to a lip, then a drop of 4 to 5 m on to the heap |
| Cover on the floor | Five broken slabs, two girders and five road barriers, none nearer than 9 m to where the pack rests |
| Mast | 31 m. It stood over the whole junction, and now stands over the trees |

**Rails, lamps and the mast are plain rusted steel** since the evening of 2 January 2027. They had borrowed the town's copper and enamel, which showed as orange and green stripes. `M_LandmarkRust` lies in the world, so no two pieces rust alike.

The pack of three holds the floor beside the High road. The deck is a place to shoot from, not a place to hide: the ramp is 11 m wide.

## Aqueduct Gate

**Its look is provisional.** On 2 January 2027 the owner decided that hand-cut stone does not fit a fallen modern world. The gate and the aqueduct beside Sunreach are to become a concrete water aqueduct. Where the gate stands and what is solid stays. Do not polish the stone.

The stone aqueduct beside Sunreach, where it crossed the pass to Redrock. Two great piers stand 20.2 m apart with the two ends of a broken arch over the road. The old arches run on into the hill on both sides. Ivy hangs on the Reach's side only. The stone is mossy grey there and goes to red dust on faces turned to Redrock.

People from Sunreach left two marker poles with a line of rags, long cloths on both piers, a cairn and the wrecks of three machines. The sign on the poles is three bars through a line: turn back.

The stones stand 5.5 m past the landmark's spot, towards Redrock, so the five guards keep their room in front.

## From how far they can be seen

Looked at in the game, with the player's camera, from the roads:

| From | What a player sees |
| --- | --- |
| High road, 119 m | A strip of deck between the pines |
| High road, 100 m | Deck, a pier and the road going under |
| Meadow path, 136 m | The mast, the leaning pier and part of the deck |
| Meadow path, 95 m | The whole bridge with its ramp |
| High road from the north, 98 m | The deck above the trees |
| East road, 200 m | The gate at the end of the road, with its red cloth |
| East road, 120 m | Both piers against the sky and the gap between them |
| Redrock side, 97 m | One broken half of the arch between the red banks |

**The overpass is a place you come upon, not a guide from afar.** It sits in a hollow with wooded hills behind it, and the ground itself hides the deck past about 140 m. That was accepted rather than moving it. The mast shows a little earlier.

`look` in the build script names a spot on a road and the points that must be seen from it. Only trees that stand in that line are left out. `free` names a circle where no tree may grow. Both end up between the two `landmarks` marks in `ReachPlanting.inl`. Together they left out 59 trees of 3,294.

## Sizes

| | Overpass | Gate |
| --- | --- | --- |
| Stone, concrete and steel pieces | 59 | 24 |
| Their triangles before Nanite | 345,000 | 603,000 |
| Plants, drawn as instances without shadow | 1,014 | 201 |
| Their triangles at full detail | 231,000 | 47,000 |
| Solid shapes | 77 | 47 |

The gate's count is high because it reuses the aqueduct's own arches, 17 times. The largest single model is the north pier at 67,000. Everything of stone, concrete, steel and hanging cloth is Nanite. The only ordinary meshes that cast a shadow are the five saplings on the deck, against an aim of at most 250 around the player.

**Frame time.** One round on 2 January 2027 with the finished landmarks: Shipping, 2560x1440, still views of 8 seconds, median milliseconds. Each site is measured from the road in front of it.

| View | Epic, frame / GPU | Default, frame / GPU |
| --- | --- | --- |
| Sunreach town | 9.5 / 8.3 | 6.0 / 4.7 |
| Overpass | 8.2 / 6.9 | 5.0 / 3.7 |
| Aqueduct Gate | 7.9 / 6.7 | 5.1 / 3.8 |

Both stay under town by 0.8 ms of graphics card time or more. Other programs used 2.5 processor cores, and another game may have been open in the background, so the slowest frames say nothing. Town came out within 0.5 ms of [the quiet-PC numbers](performance.md#result). A second round and the view from the deck are still to do.

Solid shapes are plain boxes and upright posts from the same calls that place the models, so the two cannot drift apart. Two heaps use the existing rubble shape. Guard rails stop a Seeker and let the camera through.

Cloth, rail, lamp and sign use copies of the workshop's and the relay's materials, `M_LandmarkFrame` and its neighbours. The originals may not be drawn as instances: Unreal quietly puts its grey default in their place. Run `landmarks_import.py` again after changing those.

## Build it again

From `unreal`, with Blender 5.3. The first four lines do not depend on each other, so run them side by side. Each takes under 20 seconds.

```
blender -b --factory-startup --python-exit-code 1 --python scripts/landmarks_build.py -- tex
blender -b --factory-startup --python-exit-code 1 --python scripts/landmarks_build.py -- overpass
blender -b --factory-startup --python-exit-code 1 --python scripts/landmarks_build.py -- gate
blender -b --factory-startup --python-exit-code 1 --python scripts/landmarks_build.py -- road
blender -b --factory-startup --python-exit-code 1 --python scripts/landmarks_build.py -- table
blender -b --factory-startup --python-exit-code 1 --python scripts/landmarks_preview.py -- over-road over-deck
python scripts/local_runtime.py landmarks_import.py
```

Set `LANDMARKS_ONLY=OldRoad` for the import to bring in only meshes with that in their name. `table` writes where everything stands, and which trees are left out. Add `draft` to keep that in `assets/landmarks/work`, away from the game's source. The preview draws on the processor, one landmark at a time, into `assets/landmarks/preview`. Add `solid` to see what blocks a Seeker. Its light and plants only come near the game's.

After a new table, build the editor. If anything solid or any tree moved, also:

```
python scripts/check_navigation.py --bake
python scripts/check_navigation.py
```

If trees moved, [bring the ground's colours along](planting.md#change-a-rule).

## Check it

| Check | What it covers |
| --- | --- |
| `check_landmarks.py` | Walks ten routes with the player's own movement: up the ramp, round the deck, down the hanging end, under the deck, along the old road and through the gate. Fails on a snag, a stumble or a wrong height. Half a minute |
| `check_landmarks.py --shots` | 33 pictures with the player's camera, some from the deck. `--shots gate` takes only the views with that in their name. Add `--plain` for the game without [the scans](../../art/README.md#roads-and-wrecks) |
| `check_valley.py` | The High road and the East road still pass |
| `check_perf.py --views "town;overpass;gate"` | Frame time against Sunreach |

Routes and views are two lists at the top of `CalyxLandmarkCheck.cpp`, in the landmark's own frame.

## Give one a new look on the same footprint

The gate is the first to need this: [document 13](../../docs/13-old-world-and-what-is-left.md) has it rebuilt in concrete.

What is seen and what is solid are two separate lists in `LandmarkTable.inl`: `GatePieces` and `GateBlocks`. The solid one is plain boxes for piers, spans, plinths and rubble, and knows nothing of stone. The navigation and the walking checks only know that list.

**What changes**

1. In `landmarks_build.py`, the functions that model the meshes (`SM_GateNorth`, `SM_GateSouth`, `SM_GateStones`) and the `put` lines that place them. The arches past the piers are the aqueduct's own meshes, so those lines go too. Leave everything that calls `box`, `post`, `solid`, `free` or `look` as it is, also where it shares a line with a `put`.
2. In `landmarks_import.py`, which material each mesh gets. `GATE` at the top of the materials names the ones in stone. `M_LandmarkConcrete` is ready to use.
3. In `CalyxLandmarks.cpp`, `GateStone` is laid over the borrowed arches. It can go with them.
4. Then run `gate`, `table` and `landmarks_import.py`, and build the editor.

**The new shape has to fill the old boxes.** Each pier is 7.1 m wide and 5.2 m deep up to 17 m, with a plinth 7.4 m by 7.3 m. The opening is 20.2 m. The spans beyond stand on legs every 11 m. `landmarks_preview.py` with `solid` draws the boxes over the model.

| | |
| --- | --- |
| **Proof that nothing solid moved** | `git diff` of `LandmarkTable.inl` shows no changed line under `GateBlocks`, and `ReachPlanting.inl` is unchanged |
| **Run again** | `check_landmarks.py --shots gate` and look at every picture. `check_perf.py --views "town;gate"`. The Shipping compile, as for any change in code |
| **Worth a minute** | `check_landmarks.py`, to hear it from the game |
| **Not needed** | `check_navigation.py`, with or without `--bake`. `check_valley.py`, `check_population.py`, the route checks, `planting_check.py` and the ground's colours |

If a box has to move after all, it is a new footprint: bake and run everything.

## Add the next one

1. Give it a `Site` with the same numbers as its `FSite` in CalyxValley.cpp. X runs along its direction, Y to the right, Z up from the ground.
2. Write one function that calls `put` for what is seen and `box` or `post` for what is solid, next to each other.
3. Keep solid shapes off the road and 9 m from where machines rest. Their spots are in `Placements.json`. `check_rules.py` fails if a `post` stands within 6 m of any machine of a group.
4. Add `free` circles and one or two `look` lines, then render it from the road before importing anything.
5. Add it to `All` in `CalyxLandmarks.cpp`, and take its blocks out of `MakeMarks`.
6. Give it routes and views in `CalyxLandmarkCheck.cpp`, then follow "Build it again".
