# Landmarks

A landmark tells a player where they are without opening the map, and is worth standing in once they arrive. This note covers the two built by [landmarks_build.py](../scripts/landmarks_build.py): the Broken Overpass and the Aqueduct Gate.

**State on 2 January 2027:** the models, textures and placing are made and have been looked at in Blender. Nothing is in the game yet. It still draws the plain blocks from `MakeMarks` in [CalyxValley.cpp](../Calyx/Source/Calyx/CalyxValley.cpp).

## Broken Overpass

An old road bridge over the High road. Two spans still stand on three piers. A third has broken its back over a pier, and its two lengths make the ramp up. The far end hangs from its bars over a heap of rubble, which is the other way down.

| Part | Numbers |
| --- | --- |
| Deck | 10.2 m above the High road, 11 m wide, 50 m long. The girders' feet are 8.5 m above the ground at the landmark's spot |
| Piers | 24 m apart from middle to middle, about 22 m clear |
| Ramp | 23° at the top, 31° at the foot |
| Hanging end | 33° down to a lip, then a drop of 4 to 5 m on to the heap |
| Cover on the floor | Five broken slabs, two girders and five road barriers, none nearer than 9 m to where the pack rests |
| Mast | 31 m. It stood over the whole junction, and now stands over the trees |

The pack of three holds the floor beside the High road. The deck is a place to shoot from, not a place to hide: the ramp is 11 m wide.

## Aqueduct Gate

The stone aqueduct beside Sunreach, where it crossed the pass to Redrock. Two great piers stand 20.2 m apart with the two ends of a broken arch over the road. The old arches run on into the hill on both sides. Ivy hangs on the Reach's side only. The stone is mossy grey there and goes to red dust on faces turned to Redrock.

People from Sunreach left two marker poles with a line of rags, long cloths on both piers, a cairn and the wrecks of three machines. The sign on the poles is three bars through a line: turn back.

The stones stand 5.5 m past the landmark's spot, towards Redrock, so the five guards keep their room in front.

## From how far they can be seen

Measured over the valley's own ground with the trees of the current planting, from a Seeker's camera on the roads:

| | Overpass | Gate |
| --- | --- | --- |
| 50–150 m | 90% of road points | 87% |
| 150–300 m | 6% | 29% |
| 300–450 m | 2%, the mast only | 11% |

This counted trees as solid cylinders and already leaves out the ones that grow where the landmark clears them. It came before the views below were cut.

The gate stands against the sky and reads from 340 m and 380 m in the renders. **The overpass does not read from 300 m.** It sits in a hollow with wooded hills behind it, so the land hides the deck from most places past 200 m, and the mast alone is too thin to notice. Two openings in the trees show the deck from about 170 m: one from the east and one from the south-east.

`look` in the build script names a spot on a road and the points that must be seen from it. Only trees that stand in that line are left out, so the woods stay whole. `free` names a circle where no tree may grow. In the renders the two sites together leave out 63 trees.

## Sizes

| | Overpass | Gate |
| --- | --- | --- |
| Stone, concrete and steel pieces | 59 | 24 |
| Their triangles before Nanite | 345,000 | 603,000 |
| Plants, drawn as instances without shadow | 1,014 | 201 |
| Their triangles at full detail | 231,000 | 47,000 |
| Solid shapes | 77 | 47 |

The gate's count is high because it reuses the aqueduct's own arches, 17 times. The largest single model is the north pier at 67,000. The aim is at most 250 ordinary shadow-casting meshes around the player, and no view slower than Sunreach at the same settings. Neither has been measured yet.

Solid shapes are plain boxes and upright posts from the same calls that place the models, so the two cannot drift apart. Two heaps use the existing rubble shape. Guard rails stop a Seeker and let the camera through.

## Build it again

From `unreal`, with Blender 5.3. The first three lines do not depend on each other, so run them side by side. Each takes under 20 seconds.

```
blender -b --factory-startup --python-exit-code 1 --python scripts/landmarks_build.py -- tex
blender -b --factory-startup --python-exit-code 1 --python scripts/landmarks_build.py -- overpass
blender -b --factory-startup --python-exit-code 1 --python scripts/landmarks_build.py -- gate
blender -b --factory-startup --python-exit-code 1 --python scripts/landmarks_build.py -- table
blender -b --factory-startup --python-exit-code 1 --python scripts/landmarks_preview.py -- over-road over-deck
```

`table` writes where everything stands. Add `draft` to keep that in `assets/landmarks/work`, away from the game's source. The preview draws on the processor, one landmark at a time, into `assets/landmarks/preview`. Add `solid` to see what blocks a Seeker. Its light and plants only come near the game's.

## Add the next one

1. Give it a `Site` with the same numbers as its `FSite` in CalyxValley.cpp. X runs along its direction, Y to the right, Z up from the ground.
2. Write one function that calls `put` for what is seen and `box` or `post` for what is solid, next to each other.
3. Keep solid shapes off the road and 9 m from where machines rest. Their spots are in `Placements.json`.
4. Add `free` circles and one or two `look` lines, then render it from the road before importing anything.
