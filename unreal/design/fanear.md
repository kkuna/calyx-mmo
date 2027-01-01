# The Fanear

A low, wide surveyor on three feet. It presses them into the soil to listen and turns two pleated fans, each on its own, towards whatever it hears. Original project work, modelled in code. This is the body only: authority, AI, damage and hit tests belong to the actor.

- **From 30 m** it is two amber half discs over a low body on three splayed legs, the front ones banded like ranging poles.
- **From 10 m** the fans say what comes next. Apart and wandering: listening. Both forward: it has seen you. Flat back: get moving. Snapped into a dish: the pulse is next.
- **Up close** each fan is sixteen stiff leaves that really fold. Ribs run to a hub, the hub nods on a ram, the mast turns on a ring. Plaited cable, a cable drum and marking pins are salvage it has collected.

## Calls

```cpp
#include "FanearVisualComponent.h"      // includes FanearMotion.h

Visual = CreateDefaultSubobject<UFanearVisualComponent>(TEXT("Visual"));
Visual->Present(Dt, Speed, Alert, Focus01, Lunge01, Hurt01, Down01, BrokenMask, Turn, ServerTime);  // every rendered frame
```

The actor's pivot is on the ground with +X forward and scale 1. If the pivot is higher, set `PivotHeight` to how far. The component builds itself on the first call and never on a dedicated server or with `-nullrhi`. Without its assets it logs one warning and draws nothing.

| Value | How to drive it |
| --- | --- |
| `Alert` | 0 surveying, 1 has a target. Ramp over about 0.3 s |
| `Focus01` | Rises evenly to 1 over the 1.45 s windup. Hold 1 until the pulse leaves, then drop to 0 **in one step** |
| `Lunge01` | 0 to 1 over 0.55 s, then 0. The blade is furthest forward at about 0.5. Feet leave the ground only if the actor really moves |
| `Hurt01` | Jumps to 1, runs down over about 0.5 s |
| `Down01` | Climbs to 1 over about 0.9 s and stays |
| `BrokenMask` | 1 left fan (-Y), 2 right fan (+Y) |
| `ServerTime` | The synchronised clock. The survey routine comes from it, so everyone sees the same bearings |

| `Focus01` | Time | What it does |
| --- | --- | --- |
| 0 to 0.25 | 0.36 s | both fans swing to you, the lens goes amber |
| 0.25 to 0.58 | 0.84 s | fans fold flat along the back, the body gathers |
| 0.70 to 0.83 | 1.2 s | they snap open into one dish |
| 0.83 to 1 | 1.45 s | held, humming, filling with light |
| falls from above 0.9 to below 0.1 | | the pulse leaves: flash, rings, recoil |

A fall from lower is a cancel and shows nothing. So does any fall with a fan missing, dead or staggered. The rings travel about 9 m and are decoration: the real beam, its length and its damage are the game's.

## Breaking

A fan leaves the instant its bit appears: sparks, a lurch to that side, the whole fan tumbles off, lies in the grass for 16 s and sinks. Bent ribs and rags stay on the hub and that hub's lamp goes out. The bare hub keeps trying to aim.

With one fan left the body leans under it, turns that shoulder towards you, and the fan hunts from side to side. In the windup it still opens but never fills with light. With both gone it sways its head instead. The lunge always works.

Somebody who joins late, or sees it for the first time, gets the stub and no fan, sparks or noise. Clearing the mask gives the fan back, so a respawn needs nothing else.

## Hit detection

`FanearMotion.h` is plain C++ with no engine types and no state. It answers on a headless server with the values above.

```cpp
Fanear::FInput In;  In.Alert = Alert;  In.Focus = Focus01;  /* Lunge, Hurt, Down, Turn, Time, Broken */
const Fanear::FVolumes V = Fanear::Volumes(In);               // actor space, centimetres
double Along;
if (Fanear::TouchesFan(In, 0, From, To, ArrowRadius, Along))  // actor space; exact against the folded pleats
```

| Part | Shape in actor space |
| --- | --- |
| Movement blocker | upright capsule or cylinder, radius 90, half height 90, centre Z 90 |
| Torso `V.Torso` | box, half 88 x 58 x 27. Modelled at (-6, 0, 60), it rides 4 to 10 cm lower alive |
| Lens `V.Eye` | sphere, radius 14, modelled at (92, 0, 58) |
| Fan hubs `V.Hubs` | modelled at (0, -46, 80) and (0, 46, 80) |
| Fans `V.Fans` | one box each: axes, centre, half extents. `V.bFan` is false once it is off |
| Feet | near (74, -102), (74, 102), (-108, 0). To look at only |

| Right fan box | Centre X | Centre Y | Centre Z | Half: thick, across, outwards |
| --- | --- | --- | --- | --- |
| surveying | -45 to 17 | 64 to 97 | 97 to 111 | up to 15, 102, 52 |
| alert | -5 to 3 | 90 | 114 | 13, 98, 51 |
| folded flat | -63 | 85 | 67 | 12, 31, 47 |
| dished | 54 | 77 | 102 | 26, 87, 50 |

- A box round a half disc has large empty corners. In the check only two thirds of the shots that crossed a box touched the fan. Use the box to reject, then `TouchesFan`.
- Volumes are where the animal is heading; the drawn one has weight and follows. The drawn fan was within 10 cm of its box at least 95% of the time in every act. It is furthest out, up to 91 cm, in the moment after a stagger or a release, when the input itself jumps.
- `Volumes` does not know about slopes. The drawn body tilts with its feet.
- Give `Volumes` and `Present` the same numbers.

## Cost

| | |
| --- | --- |
| Motion and pose | 4 microseconds per animal per frame, 1.5 for `Volumes`, measured offline on this computer |
| Mesh | one skinned mesh, 66 moving bones, one material |
| Triangles | 89,000 near, 20,500 from about 12 m, 11,000 from about 35 m. All three are built, not reduced |
| Ground traces | one per airborne foot per motion step while walking. None standing |
| Lights | one, 420 cm, no shadows |
| Extra draws | sparks and rings, hidden when idle |

Off screen it keeps its place in the walk but sends no bones to the GPU. The cost inside Unreal has not been measured. If several are close together and shadows show up in a profile, let levels 1 and 2 take over sooner.

## Files

| File | Job |
| --- | --- |
| `Calyx/Source/Calyx/FanearMotion.h` | Rig, pose, gait, folding, breaking, volumes |
| `Calyx/Source/Calyx/FanearVisualComponent.h/.cpp` | Draws it |
| `assets/fanear/model.ts`, `export_fanear.ts` | The model, at three levels of detail |
| `scripts/fanear_build.py` | Blender: to `import/SKM_Fanear*.fbx`, read back and compared |
| `scripts/fanear_import.py` | Makes `/Game/Hunt/Fanear`. Safe to run again |
| `scripts/fanear_check.py` | Offline checks, about 5 s |
| `scripts/fanear_view.py` | Blender renders of any pose, for looking at |

To rebuild after changing the model or the rest pose:

```sh
python scripts/fanear_check.py --rest --poses
(cd .. && node_modules/.bin/tsx unreal/assets/fanear/export_fanear.ts)
blender -b --factory-startup --python-exit-code 1 --python scripts/fanear_build.py
python scripts/fanear_check.py
```

Then run `fanear_import.py` in the editor. It borrows the modelling kit in `apps/client/src/entities/reedbinder/` and the Reedbinder's wear map, both read only.

## Look at this in Unreal

- **Import log**: `FANEAR IMPORT COMPLETE` with 0 problems and three `FANEAR level` lines. Further levels are imported with Interchange switched off for a moment, then back on. A level that comes in turned is removed and reported.
- **Membranes** let the sun through, using the sky atmosphere's own sun. Walk round so the sun is behind a fan. If they glow too much, lower the `.3` after `through` in `fanear_import.py`.
- **Brightness** of the charge, the flash and the lens was set without seeing it. `Light` in `M_Fanear` scales the first and last; the flash is in `DrawEffects`.
- **Level changes** at about 12 and 35 m.
- **Feet** on the steepest ground it will walk.
