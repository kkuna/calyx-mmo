# The weaver's workshop

The workshop of the paused [browser build](../../README.md#threejs-reference), standing on its stone terrace behind the broken gate. Nothing was redesigned. The cloth, frame, loom and bench are `waystation.glb` as it ships. The terrace, stair, walls, columns, loose stones and ivy are cut from the ruins that `apps/client/src/world/masonry.ts` builds. All of it is original project work.

## Calls

```cpp
#include "WeaverWorkshop.h"

Super::BeginPlay();
BuildWeaverWorkshop(this);   // ACalyxClearing::BeginPlay, before the dedicated server and nullrhi return
```

- Call it once, on every machine. It builds the solid parts everywhere, then returns by itself where there is no view.
- It must follow `UReachTraversalComponent`, which owns the meadow's collision. That component runs during actor initialisation, so any place in `BeginPlay` is late enough.
- `WeaverLoomPosition()` is (160, -2905, 165): floor level, 92 cm below a standing hunter's actor location. The loom is towards -Y. A hunter there has 17 cm of clear space all round.

## Placement

| | World cm |
| --- | --- |
| Floor centre, and the origin of all four meshes | (200, -2850, 165) |
| Terrace | X -20 to 420, Y -3100 to -2600 |
| Stair | 230 wide, centred on X 250, from about Y -2365 up to Y -2600 |
| Workbench top | Z 263, from X 68 to 260 and Y -3040 to -2960 |
| Loom | on the bench at Y -3028, up to Z 425 |

Web +X is world -Y, web +Z is +X and web +Y is +Z.

The meadow lies a little lower than the web's, so the stair has a fifth step. It is the second tread turned end for end. The loose stones and the fallen drum were moved down or up to the meadow.

## Collision

33 fixed pieces named `WeaverSolid0` to `WeaverSolid32`, all boxes and capsules. They need no assets, so a server without the meshes still has them. They are net addressable and never tick.

- **Stair.** One incline through the middle of every tread, as on the web, so nothing catches the capsule. Feet are up to 15 cm off a tread's edges.
- **Posts.** The four slim poles stop hunters and arrows but not the camera, which would jump past them.
- **Shade cloth.** Fifteen thin panels stop the camera only.
- **Not solid.** Hanging cloth, yarn, ropes, the spool beside the bench, the ivy and small chips of stone. This matches the web.

## Files

| File | Job |
| --- | --- |
| `Calyx/Source/Calyx/WeaverWorkshop.cpp` | Collision tables and the builder |
| `assets/workshop/export_workshop.ts` | Runs the web builders and unpacks the GLB into `mesh/` and `src/` |
| `assets/workshop/site.json` | Meadow heights passed from the bake to the export |
| `scripts/workshop_bake.py` | Reads those heights from `Reach::Height`, fits the cloth panels, rewrites the baked block in the C++ |
| `scripts/workshop_textures.py` | WebP to PNG in Blender |
| `scripts/workshop_import.py` | Makes `/Game/Hunt/Workshop` |
| `scripts/workshop_check.py` | Offline checks |
| `scripts/workshop_preview.py` | Offline renders, with colliders in red in `solids.png` |

## First import

The prepared inputs are in place, so only these are needed. Run them from `game/unreal` with no other Calyx process open.

```powershell
python scripts/workshop_check.py                          # 3 s
.\scripts\build.ps1
python scripts/local_runtime.py workshop_import.py        # 16 s of importing, plus the editor's start
```

The import needs `/Game/Hunt/Reach/Materials/M_ReachPlant` and `/Game/Hunt/Relay/Textures/T_RelayNoise`, which already exist. It was last run on 1 January 2027 from the inputs now in `assets/workshop`. It ends with `WORKSHOP IMPORT COMPLETE: 4 meshes, 53376 triangles, 0 problems`. It also reads the aged stone shader out of `relay_import.py`, so keep the `AGED` text there.

## Rebuild

Needed after changing the terrain nearby, `arena.ts`, `masonry.ts` or the GLB.

```powershell
python scripts/workshop_bake.py                           # 2 s
cd ..; node_modules/.bin/tsx unreal/assets/workshop/export_workshop.ts; cd unreal   # 2 s
& "C:\Program Files\Blender Foundation\Blender 5.3\blender.exe" -b --factory-startup --python-exit-code 1 --python scripts/workshop_textures.py   # 2 s, only if the GLB changed
python scripts/workshop_check.py
```

Then build and import as above. If a wall, step or bench moved in `arena.ts`, change the tables in `WeaverWorkshop.cpp` too. The check compares them with the stone.

## Cost

| Mesh | Triangles | Drawn as |
| --- | --- | --- |
| Stone | 9,374 | Nanite, the relay's aged stone with the web ruins' settings |
| Frame | 31,859 | Nanite, three 1K maps |
| Cloth | 9,132 | Nanite, two sided with a little light through it, 1K x 2K colour and 512 x 1K normal |
| Vines | 3,011 | Plain mesh, `M_ReachPlant`, no shadow |

Four static components. The ivy's sway is switched off, so nothing here moves and its shadows can stay cached.

## Still to judge in Unreal

- exposure under the cloth, and how strongly the sun shows through it
- moss and lichen on the stone, which the Blender previews do not draw
- feet on the stair incline
- the camera under the cloth
