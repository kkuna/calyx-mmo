# The Reedbinder

A peaceful creek machine, at work beside the relay path. It is the same machine as in the paused [browser build](../../README.md#threejs-reference): its `model.ts` and `rig.ts` build it, and the result is exported. Everything is original project work. It has no health, no loot and no quest.

It stands 95 cm deep in the creek, binding reeds into a floating mat with copper thread. Three stitches, then it turns to the reeds on its left, chooses one, tugs it free, carries it back and pats it into the seam. Walk up and it lifts its bill from the water, swings round and looks you in the face. Come close and it bends out towards you. After a while it goes back to work.

## Calls

```cpp
#include "Reedbinder.h"

BuildReedbinder(this);   // ACalyxClearing::BeginPlay, before the dedicated server and nullrhi return
```

Call it once, on every machine. It makes the solid everywhere, then returns by itself where there is no view. Without its assets it logs a warning and leaves only the solid.

## Placement

| | |
| --- | --- |
| Site | world (3330, -1100), water at -95, bed at -190 |
| Facing | yaw 195, towards hunters coming up the path |
| Scale | 1.45 on the web model. Its feet reach the bed at this size only |
| Solid | `ReedbinderSolid`, one net addressable box of 354 x 180 x 421 cm round body, spool and legs |
| Reeds it cuts | near (3070, -915) |
| Reed beds | twelve clumps: a screen behind it, two groups on the near bank, one beside the reeds it cuts |

The solid stops characters only. Arrows, sight lines and the camera pass. The boom, mat and reeds are not solid.

The mesh swaps the web model's left and right, so the flank with the charm and the worked side face the path.

## What everyone agrees on

Nothing is replicated and the server simulates nothing.

- **Work** is read straight from `GetServerWorldTimeSeconds()`. A stitch or a harvest takes 11 s and the round repeats every 44 s. Small clock corrections are absorbed by running up to half as fast or slow again. An error over 1.5 s snaps.
- **Attention** follows the characters each machine already has. The choice between several people comes from the clock and their player ids.

The offline check runs three machines at 144, 60 and 31 fps with clocks up to 70 ms apart, one joining late, among twenty people. Their heads are 1 cm apart on average and they look at the same person 99% of the time. The gap is widest, about a metre for a moment, when somebody crosses the edge of its notice.

| It does this | When |
| --- | --- |
| Looks up at somebody new | within 11 m of its bill or shoulder, for 12 s |
| Gives them longer | within 5.7 m, for 20 s |
| Looks up again at whoever is about | once a round, between stitches, within 22 m |
| Bends down and out | within about 8 m |
| Rears back a little | within about 3 m of its shoulder |

If it looks up while holding a reed it keeps hold, and drops it in the creek if the moment to lay it has passed.

## Files

| File | Job |
| --- | --- |
| `Calyx/Source/Calyx/ReedbinderMotion.h` | The rig, the working day, attention and the creek, in plain C++ with no engine types |
| `Calyx/Source/Calyx/Reedbinder.h/.cpp` | Placement, the solid, the component that poses and draws |
| `assets/reedbinder/export_reedbinder.ts` | Runs the web builders; adds the three reeds and the beds |
| `scripts/reedbinder_build.py` | Blender: the export to `import/SKM_Reedbinder.fbx`, read back and compared |
| `scripts/reedbinder_import.py` | Makes `/Game/Hunt/Reedbinder` |
| `scripts/reedbinder_check.py` | Offline checks, about 6 s |
| `scripts/reedbinder_view.py` | Offline renders of the poses in plain colours |

## First import

The prepared inputs are in place. From `game/unreal`, with no other Calyx process open:

```powershell
python scripts/reedbinder_check.py
.\scripts\build.ps1
python scripts/local_runtime.py reedbinder_import.py
```

It needs `/Game/Hunt/Reach/Materials/M_ReachPlant`, which exists. It checks every bone and the mesh's size and facing, and ends with `REEDBINDER IMPORT COMPLETE: 1 machine, 4 pieces, 3 materials, 0 problems`.

## Rebuild

After changing the web model, `REACH` or `BEARING`, or `MachineScale`:

```powershell
cd ..; node_modules/.bin/tsx unreal/assets/reedbinder/export_reedbinder.ts; cd unreal
& "C:\Program Files\Blender Foundation\Blender 5.3\blender.exe" -b --factory-startup --python-exit-code 1 --python scripts/reedbinder_build.py
python scripts/reedbinder_check.py
```

Changes to timing, poses or behaviour only need the C++ build. To look at poses first, run `reedbinder_check.py --poses`, then `reedbinder_view.py`.

## Cost

| | |
| --- | --- |
| Machine | 158,582 triangles, 59 bones, one material, one skinned mesh, no lower detail levels |
| Water | 28 rings and 48 drops in two instanced draws |
| Beds | 14,144 triangles in two instanced draws. Their shadows stay still |
| Game thread | one component tick. Bones and instances are only sent while it is on screen |

Not yet measured in Unreal. If the skinned mesh is too heavy, give it a reduced level of detail on import: the small bolts and stitching are most of it.

## Still to judge in Unreal

- the glaze, wear and tide mark under the real sun, and the status lights against the exposure
- the rings on the opaque creek: strength is the `.12 + .4` in `M_ReedbinderRing`
- the beds against the far bank
- frame time beside it
