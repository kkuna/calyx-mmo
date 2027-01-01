# The Alpha Bellow-Bull

A foundry tender built like a bison: a firebrick hump over a low iron trunk, a hide air chamber on each flank and a copper throat that heats before it blows. Original project work, modelled in code. This is the body only: authority, AI, damage, telegraphs and hit tests belong to the actor.

- **From 30 m** it is a hump, a lowered anvil of a head with wide horns, and two striped boards far out on its sides.
- **From 10 m** it says what comes next. Chambers swell and the throat glows: vapor. Brow drops and a hoof scrapes: the ram. Front lifts: the smash.
- **Up close** the chambers really fold, rams slide in their barrels, hooves splay under load, and each valve has a lamp that shows whether it still holds.

## Calls

```cpp
#include "BullVisualComponent.h"        // includes BullPose.h, which needs FanearMotion.h for its vectors

Visual = CreateDefaultSubobject<UBullVisualComponent>(TEXT("Visual"));

Bull::FInput In;                        // fill once, use for both
In.Speed = ...; In.Turn = ...; In.Time = ServerTime; In.Alert = ...; In.Charge = ...;

// Server, every tick. One FPoser for each bull; it carries the weight between ticks.
Poser.Update(In, Dt, &UBullVisualComponent::Ground, Visual);
const Bull::FVolumes V = Poser.Volumes();   // V.Centre, V.Valve[0 left, 1 right].Centre, V.At[...]

// Client, every rendered frame.
Visual->Present(Dt, In);
```

The actor's pivot is on the ground with +X forward and scale 1. If it is higher, set `PivotHeight` to how far. The component builds itself on the first `Present` and never on a dedicated server or with `-nullrhi`. `Ground` works on the server without anything built. Without its assets the component logs one warning and draws nothing.

| `FInput` | How to drive it | Suggested time |
| --- | --- | --- |
| `Speed`, `Turn` | cm/s, and degrees a second, positive to the right | walk 130, chase 320 |
| `Time` | The synchronised clock, seconds | |
| `Alert` | 0 at work, 1 has a target | ramp 0.4 s |
| `Charge` | 0 to 1 while it draws breath, then 0 as `Vent` starts | 1.6 s |
| `Vent` | 0 to 1 through the sweep, then 0 | 2.4 s |
| `Brace` | 0 to 1: brow down, two scrapes, coil | 1.2 s |
| `Rush` | 0 to 1 through the ram. It tosses its head from 0.8 | up to 1.6 s, 900 cm/s |
| `Heave` | 0 to 1: the front lifts and hangs | 1.1 s |
| `Smash` | 0 to 1. Hooves land at `SmashLands`, 0.25 | 0.9 s |
| `Hurt` | Jumps to 1, runs down | 0.5 s |
| `Stagger` | Held at 1 while it is on its knees | 3.2 s |
| `Down` | Climbs to 1 and stays | 2.6 s |
| `Broken` | bit 1 left valve (-Y), bit 2 right valve (+Y) | |
| `bCold` | Freezing vapor instead of hot | |

## Vapor

`SweepArc(Broken)` gives the bearings a sweep covers and `SweepYaw(Vent, Broken)` where it points now, in degrees from straight ahead, positive to the right. The nozzle is drawn from the same numbers.

| Valves | Arc |
| --- | --- |
| both | -55 to +55 |
| left broken | 0 to +55 |
| right broken | -55 to 0 |
| none | none: the chambers clap and it only coughs |

`IsVenting(In)` is true while vapor leaves the nozzle. The jet is drawn to about 11 m and 9 degrees either side. Vapor hangs where the nozzle has already passed for about a second; only the bearing it points at now should hurt. Reach, damage and the ground warning are the game's.

## Hit detection

`BullPose.h` is plain C++ with no engine types. All shapes are in the actor's space, in centimetres. `Specs[I]` holds each shape's form, part and size, which never change, so query shapes can be made once. `V.At[I]` says where it is now.

| Shape | Part | Form and half size |
| --- | --- | --- |
| 0 chest, 1 hump, 2 haunches, 3 skull | body, -1 | boxes 84 x 50 x 62, 66 x 40 x 26, 72 x 50 x 52, 46 x 33 x 32 |
| 4 neck | body | capsule, radius 34, half length 58 |
| 5 throat | 2 | capsule, radius 21, half length 46 |
| 6 to 9 chambers, inner and outer half, left then right | body | boxes 62 x 28 x 52 |
| 10 to 13 legs | body | capsules, radius 19, half length 74 in front, 72 behind |
| 14 left valve, 15 right valve | 0, 1 | balls, radius 25 |

- Skip a valve's shape once `V.Valve[I].bOn` is false. Its `Centre` stays valid, for effects.
- Shots that cross both a valve and its chamber met the valve first at least 95% of the time, sampled from in front, beside and behind. Taking the nearest shape is fair.
- The two boxes of an empty chamber overlap. They slide apart as it fills.
- Leg capsules follow the stance, not each step. Near a walk they are close; in a gallop a leg can be a stride away from its capsule.
- Blockers: upright capsules at X +70, radius 110, and X -100, radius 100. Navigation radius 110, with 300 cm clear ahead and behind.

| Footprint | |
| --- | --- |
| Length | 541 cm, horns and nozzle to tail |
| Width | 330 cm at rest, about 370 over the valves with full chambers |
| Height | 297 cm, 333 to the stacks when it rears |

## Breaking

A valve leaves the instant its bit appears: sparks, a lurch, a blast from the torn socket. It lies in the road for 18 s and sinks. The chamber on that side hangs slack, its lamp is out, the socket weeps whenever the bull tries to draw breath, and the sweep loses that half.

Somebody who joins late gets the torn socket and no burst. Clearing the bits gives both valves back. Call `ResetPose()` on a respawn so that the new animal does not ease up out of the old one's pose. `GetLandings()` goes up by one each time a smash hits the ground on this screen: shake the camera and play the sound when it changes.

## Checked offline

`python scripts/bull_check.py` plays thirteen short scenes on sloping ground.

| | |
| --- | --- |
| Server's valves to the drawn ones, 30 Hz against 60 Hz | 10 cm at worst |
| Server's chest to the drawn one | 8 cm at worst |
| Nozzle to `SweepYaw` | 3 degrees at worst, never past the arc |
| Front hooves when `Smash` passes 0.25 | within 5 cm of the ground |
| 30, 60 and 120 Hz | within 7 cm of each other |
| All twelve rams and both feed pipes | stay in their barrels |
| Motion and pose | 7 to 9 microseconds a frame for a viewer, about 1 for a server, before ground traces |

## Cost

| | |
| --- | --- |
| Mesh | one skinned mesh, 87 moving bones, one material |
| Triangles | 166,600 near, 36,600 from about 18 m, 14,800 from about 50 m. All three are built, not reduced |
| Files | FBX 9.9, 2.3 and 1.1 MB |
| Ground traces | four a tick on the server; about a dozen a frame on a client, more while hooves are in the air |
| Lights | one at the throat, 650 cm, no shadows |
| Vapor and dust | up to 120 translucent cards, sorted, hidden when idle. The sweep seen from inside it is the worst case for overdraw |

Nothing has been measured inside Unreal.

## Files

| File | Job |
| --- | --- |
| `BullPose.h` | Rig, pose, gait, vapor, breaking, hit shapes |
| `BullVisualComponent.h/.cpp` | Draws it |
| `assets/bull/model.ts`, `kit.ts`, `export_bull.ts` | The model, at three levels of detail |
| `scripts/bull_build.py` | Blender: to `import/SKM_Bull*.fbx`, read back and compared |
| `scripts/bull_import.py` | Makes `/Game/Hunt/Bull`. Safe to run again |
| `scripts/bull_check.py` | Offline checks. `--shader` compiles the material text, `--cpp` parses the component |
| `scripts/bull_view.py` | Blender renders of any pose, for looking at |

The checked-in code under `Calyx/Source/Calyx` drives both the game and the offline pose checks.

To rebuild after changing the model or the rest pose, from `unreal`:

```sh
python scripts/bull_check.py --rest --poses
(cd .. && node_modules/.bin/tsx unreal/assets/bull/export_bull.ts)
blender -b --factory-startup --python-exit-code 1 --python scripts/bull_build.py
python scripts/bull_check.py --shader --cpp
```

Then run `bull_import.py` in the editor or its commandlet. It reads the modelling kit in `apps/client/src/entities/reedbinder/` and the Reedbinder's wear map, and changes neither.

## Look at this in Unreal

- **Import log**: `BULL IMPORT COMPLETE` with 0 problems and two `BULL level` lines.
- **Brightness** was set without seeing it. `Light` in `M_Bull` scales throat, lamps, eyes and embers together. The throat should be plain in full sun at `Charge` 0.6.
- **Vapor** in `M_BullPuff`: thickness against the real sky, and how it clears when the camera is in the jet.
- **Level changes** at about 18 and 50 m.
- **Hooves** on the steepest part of the road.
