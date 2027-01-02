# Frame rate

Target: the player's own screen, 2560x1440 at 165 Hz on an RX 7900 XTX and a 5800X3D. All numbers below were measured there on 1 January 2027, in a Shipping build, with the HUD and the whole valley loaded.

## Result

Median milliseconds, with the 99th percentile after the slash. Still views, 8 seconds each.

| View | Setting | Frame | GPU | Frames per second |
| --- | --- | --- | --- | --- |
| Town | Epic before | 10.9 / 11.7 | 9.8 / 10.6 | 92 |
| | Epic now | 9.1 / 10.0 | 8.1 / 9.0 | 110 |
| | New default | 5.5 / 6.7 | 4.6 / 5.3 | 181 |
| Hunting ground | Epic before | 12.2 / 13.1 | 11.1 / 12.1 | 82 |
| | Epic now | 9.8 / 10.6 | 8.8 / 9.6 | 102 |
| | New default | 6.0 / 7.0 | 5.0 / 5.8 | 168 |
| Western road | Epic before | 20.8 / 22.1 | 19.8 / 20.9 | 48 |
| | Epic now | 9.2 / 10.4 | 8.2 / 9.1 | 108 |
| | New default | 5.5 / 6.6 | 4.5 / 5.3 | 183 |

Turning and walking gives the same picture: 22.0 ms before, 9.7 on Epic now and 5.4 on the new default along the western road. The profiler lifts the frame limit, so the game itself stops at the limit described below.

The GPU is the limit everywhere. The game thread takes about 1.5 ms and the render thread under 3.

## What the whole valley's ground costs

Nothing that can be measured. The same build ran twice each way, on Epic at full resolution, with the new ground and with it turned off.

| View | With, frame / GPU ms | Without, frame / GPU ms |
| --- | --- | --- |
| Town | 9.23 / 8.18 and 9.24 / 8.24 | 9.05 / 8.07 and 9.10 / 8.10 |
| Hunting ground | 9.72 / 8.74 and 9.76 / 8.79 | 10.05 / 9.05 and 10.06 / 9.09 |
| Western road | 9.06 / 8.10 and 9.11 / 8.15 | 9.20 / 8.21 and 9.22 / 8.25 |

"Without" puts the old painted ranges back, so the two roughly swap places. The new regions themselves have no views here yet.

## What the planting costs

Graphics card time in milliseconds at 2560x1440, the mean of three rounds with the lowest and highest in brackets. **Another game was running the whole time**, so the numbers are about half as high again as on a quiet PC and only good for comparing with each other. "Before" is the build without [the planting of the Reach](planting.md). "Now" has it, and has the plants' own lighter versions working.

| View | Epic before | Epic now | Default before | Default now |
| --- | --- | --- | --- | --- |
| Town | 11.8 (11.1 to 12.8) | 12.3 (11.8 to 12.8) | 6.9 (6.3 to 7.4) | 6.7 (6.0 to 7.6) |
| Hunting ground | 12.6 (12.0 to 13.6) | 12.6 (12.0 to 13.3) | 7.0 (7.0 to 7.1) | 7.0 (6.2 to 8.2) |
| Western road | 11.2 (10.7 to 11.8) | 12.0 (11.2 to 12.9) | 6.0 (5.6 to 6.3) | 6.9 (6.2 to 7.6) |
| Sower Fields | 8.0 (7.9 to 8.1) | 10.7 (9.1 to 11.6) | 4.5 (4.4 to 4.6) | 5.9 (5.3 to 6.5) |
| Overpass | 8.2 (8.2 to 8.4) | 10.1 (9.8 to 10.5) | 4.4 (4.1 to 4.7) | 5.6 (5.1 to 6.4) |
| Lake | 8.5 (7.7 to 9.2) | 11.0 (10.8 to 11.2) | 4.0 (3.3 to 4.7) | 5.5 (4.8 to 6.3) |
| Hill | 12.3 (12.1 to 12.7) | 10.8 (10.7 to 10.9) | 7.7 (7.5 to 7.8) | 6.2 (5.8 to 6.6) |
| Aqueduct Gate | 8.6 (8.3 to 9.2) | 8.9 (8.5 to 9.3) | 4.7 (4.5 to 4.8) | 5.0 (4.7 to 5.2) |

- The new views stay under town in every round on Epic. On the default the hill was 0.13 ms over town once.
- The first planted build failed this: the hill cost 2 to 3.5 ms more than town. The cause was [lighter versions of the plants that the game never used](planting.md#how-it-is-drawn). With them the hill is 1.5 ms cheaper than before there was any planting.
- **To repeat on a quiet PC:** whether the three older views are within 0.3 ms of before. The rounds disagree by up to 2.8 ms. The western road was 0.8 to 0.9 slower on average, so look there first.

Both builds are kept on the PC they were measured on: `check_perf.py --kept perfstage-before --quiet` and the same with `perfstage-after`.

## What the landmarks cost

The Broken Overpass and the Aqueduct Gate both stay under town, on Epic and on the default. [The numbers](landmarks.md#sizes). To repeat them:

```
python scripts/check_perf.py --build --cook --views "town;overpass;gate" --sets "epic@;def@sg.All=2,sg.ResolutionQuality=67"
```

## What the scanned ground costs

Nothing that can be measured either, on Epic or on the new default. See [the scanned ground](scanned-ground.md#what-it-costs). To repeat it: `--sets "plain@calyx.ScannedGround=0,calyx.ScannedRocks=0;scans@calyx.ScannedGround=1,calyx.ScannedRocks=1"`.

## What was decided

| Change | Where | GPU time saved on Epic |
| --- | --- | --- |
| Oak shadows keep their cache while the leaves sway | `EmeraldReach.cpp` | 0.6 to 1.0 ms, and 10.2 on the western road |
| Sun shadow detail bias -0.5 instead of -1.5 | `DefaultScalability.ini`, Epic | 0.5 ms, and 10.2 on the western road while the camera moves |
| Coarser fog grid | Epic | 0.4 to 0.6 ms |
| TSR history at 100 percent instead of 200 | Epic | 0.4 to 0.6 ms |
| High gets Epic's close-range occlusion and foliage reflections back | High | costs 0.3 ms |
| New players start on High at 67 percent, with a frame limit | `CalyxScreen.cpp` | a further 3.5 to 3.8 ms |

- **The two shadow changes need each other.** With only the cache, the western road drops back to 20 ms as soon as the player walks. With only the bias, the swaying oaks still cost 2 to 3 ms.
- **What it costs to look at:** the dappled shade under the oaks holds still while the leaves above it move. Epic otherwise looks the same as before. High is slightly softer in the grass and pines, and the shaded tussocks beside the western road are a little paler at the base.
- **High needed a repair.** The engine's own High turns shaded grass and pine flat grey in this lighting. Medium and Low were not looked at.
- **Tried and left alone:** coarser Lumen probes on Epic (0.3 to 0.7 ms, a visible risk for little), and distance field shadows, contact shadows, backface tracing and translucency volumes (nothing).

## The starting settings

`CalyxScreen.cpp` tunes saved settings once and then writes `Tuning=1` under `[Calyx.Graphics]` in `GameUserSettings.ini`.

- Quality changes only if it is still plain Epic at full resolution, or a fresh install. It becomes High at 67 percent.
- A frame limit is set only if there is none and VSync is off. It sits three under the refresh rate the desktop is running at, which keeps a FreeSync or G-Sync screen inside its range: 162 on the player's 165 Hz monitor.
- Resolution, window mode and anything the player picks later are left alone.
- The player changes the limit under Settings, Display: Off, 30, 60, 120 or Display. The choice is stored as `FrameCap` in the same section (-1 means Display), and Display is worked out again at each start, so it follows a new screen. With VSync on the row is switched off and no limit is added.
- Raise `TuningVersion` to tune everyone again. Do that only for a change players would thank us for.

## Measuring

```
python scripts/check_perf.py --build --cook                    # private copy in cache/perfstage, then the three views
python scripts/check_perf.py --quiet --views "west:move"       # turn and walk, once other programs are calm
python scripts/check_perf.py --sets "base@;fog@r.VolumetricFog=0" --views "town;west"
python scripts/check_perf.py -- -CalyxNoValley                 # the same build without the valley's ground
python scripts/check_perf.py --start player                    # what the first launch does to saved settings
```

- Comparisons run inside one session, and the first set is the reference. Two identical sets differ by 1 to 2 percent in median GPU time. Repeat anything closer than 10 percent.
- `--read` prints the values a set really had. A misspelt console variable does nothing and looks like "no effect".
- A run stops if the player opens a game, because both share the graphics card. `--alongside` measures anyway and says so. Then run the two builds right after each other, and turn the order round.
- To redo the old Epic, use the set in `OLD_EPIC` below.
- **Spikes come from other programs first.** With Blender, a compiler or the virus scanner busy, the same view shows hitches of 25 to 40 ms. The script warns when that happened. Ignore p99 and hitches from such a run.
- The profiler is compiled into Shipping only for the private copy. `CALYX_PERF_IN_SHIPPING` stays 0 in the source.

```
OLD_EPIC: r.Shadow.Virtual.ResolutionLodBiasDirectional=-1.5,r.Shadow.Virtual.ResolutionLodBiasDirectionalMoving=-1.5,r.VolumetricFog.GridPixelSize=8,r.VolumetricFog.GridSizeZ=128,r.TSR.History.ScreenPercentage=200,calyx.ShadowLive=Oak
```

## Not measured

First launch after an update, when shaders compile. Sessions longer than a few minutes. Fights, and more than one player. Any other graphics card.
