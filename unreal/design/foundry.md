# The Redrock bellows yard

Where the Alpha Bellow-Bull is fought, and the first look at Redrock. A bowl of banded red rock around a furnace hall with a round copper iris in its face. Two hide bellows the size of houses stand beside the court, one still hung, one torn. Original work, modelled in code: nothing bought, generated or downloaded.

- **From the gate** the cart tracks, the pipes and the low sun all lead to the furnace, 60 m ahead. The entry lies in the shade of the west wall, the hall in the sun.
- **In the court** the floor is trodden earth with paving, rails and wheel ruts worn level with it. Nothing stands on it, so ground telegraphs read.
- **Against the Reach:** ochre weed and straw where that had grass. Purple desert bloom only lives in cracks and wall feet.

## Calling it

```cpp
#include "FoundryYard.h"

BuildFoundryYard(*this, FVector(180000, 0, 0));   // ACalyxClearing::BeginPlay, every machine, before any dedicated or nullrhi return
FoundryYard::CourtRadius;                         // 2900
FoundryYard::ReturnDial();                        // (-2700, 0, 0) from Center
```

- Call it once. `Center` is the floor at the middle of the court. The yard is never turned or scaled: +X runs from the gate to the furnace.
- Solids are boxes named `FoundryFloor` and `FoundrySolid0…`, `BlockAll`, static and net addressable. They must be built in the same order on server and clients, which one call on each does.
- They only affect navigation where `ReachNavigation::IsAuthorityNavWorld` is true. Navigation bounds here belong to the caller. Build the yard before the clean navigation build.
- Scenery is skipped on dedicated servers and with `-nullrhi`. Missing meshes log one warning and leave the floor and walls working.
- No light, fog, tick, overlap, replication or console setting is touched.

## Ground rules

| From Center | |
| --- | --- |
| Court | flat at Z 0 to 29 m, clear of anything solid. Drawn paving is at most 2 cm proud |
| Combat | inside 26 m. No plants or stones in it |
| Arrival | (-2240, 0), looking +X |
| Return dial | (-2700, 0), flush copper and stone in front of the gate. No trigger and no light: the interaction belongs to the caller |
| Gate | at x = -3010. You can step into the cleft behind it, which ends in rock |
| Walls | every way out is stone you can see. There is no hidden fence |

Walls block the camera like any other `BlockAll` shape.

## Rebuild

From `game/unreal`, with Blender 5.3. Only the last line needs Unreal.

```
blender -b --factory-startup --python scripts/foundry_build.py -- tex land cliffs far hall bellows pipes gate ruins rocks plants
<blender>/5.3/python/bin/python.exe scripts/foundry_place.py
<blender>/5.3/python/bin/python.exe scripts/foundry_check.py
blender -b --factory-startup --python scripts/foundry_preview.py -- arrive 1280 48
python scripts/local_runtime.py foundry_import.py
```

- After rebuilding `cliffs`, `hall`, `bellows`, `pipes`, `gate`, `ruins` or `rocks`, rerun `foundry_place.py` and compile the updated tables in `Calyx/Source/Calyx/FoundryYard.cpp`.
- Unreal takes two triangles to an edge and refuses a third, which leaves a hole. `foundry_topology.py` parts such edges without moving anything. The build runs it on every mesh from `Kit.write`, and it can be run alone on the files.
- To import only some meshes: `CALYX_FOUNDRY_ONLY=Cliff0,Hall python scripts/local_runtime.py foundry_import.py`. Textures and materials stay as they are. The import stops before replacing a mesh if Unreal kept fewer triangles than the file holds.
- Preview views: `arrive high fight left right back backleft backright dial bellows torn mouth floor weeds gate boss over plan`. Add `reach` to see the Reach's ranges behind the walls, `solids` to see the boxes. The people and the bull are stand-ins.
- The import replaces `/Game/Hunt/Foundry` only: 14 textures at 1K, 6 materials and the meshes. Plants and cloth use the Reach's `M_ReachPlant`. Success ends with `FOUNDRY IMPORT COMPLETE`.

## Cost

| | |
| --- | --- |
| Scenery | 26 meshes, 1.40 M source triangles, Nanite except the cloth. The largest is the ground, 161,280 |
| Loose pieces | 9 kinds, 1,713 in all, batched. 2.08 M triangles if all were at their nearest detail at once, which never happens |
| Solids | 252 boxes, the floor included |
| Maps | 14 at 1K |
| From the Reach | nothing is drawn beyond 600 m, and the Reach is 1.8 km off |

Plants leave at 60 to 110 m and stop swaying at 26 m.

## Checked offline

`foundry_check.py` passes: mesh names against the C++ tables, a level and empty court, solids against what is drawn, and the Reach's ranges and trees from 50 eye points.

- Flood fill from the middle finds no way out.
- Solids stand at most 54 cm in front of what is drawn at chest height, in hollows between boulders, and 68 cm behind it. The median is 14 cm.
- The sunken foot of the gate's hoop has no solid, so nobody trips on it.
- About 85% of the court is in sun. The shade is at the gate end.

Not checked offline: compiling, the import, Unreal's own lighting and frame time.

## Judge these in Unreal

1. **The Reach over the west wall.** The backs of its ranges stand up to 49 degrees high from here. The wall covers them by 0.9 degrees or more, up to 6.2 m above the court floor. To raise it, edit `CROWN` in `foundry_kit.py` at bearings 150 to -150.
2. **Haze.** The Reach's fog also covers the yard. Red at 60 m should stay red.
3. **Shade at the gate.** It is meant to be cool and dark against the lit hall. If faces go black, lower `CROWN` at -138 and -118 before touching any light.
4. **Copper.** It should be worn metal with verdigris in the seams, not bright orange.
5. **Telegraphs on the floor.** The `Court` texture holds the tint of the whole floor. Lower its contrast first if a red warning is hard to see.
