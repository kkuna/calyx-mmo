# Sunreach

One lane runs from the west gate to the cart yard. New Seekers arrive inside the west gate, looking down it: the Lodge on the left, the bunkhouse on the right, the watchtower and east gate ahead. Past the gate are the ring and the aqueduct.

| Building | Job |
| --- | --- |
| Lodge hall | Seekers' meeting place, next to the job board and the stash |
| Nell's house | Up the slope between the forge and the cart yard |
| Bunkhouse | Round wicker house with a striped cloth roof. Seekers sleep here |
| Trader and dyer | Stalls across from the cart yard |
| Watchtower | Watches the road and the ford |
| Well, garden, gates | Water, food, and the two ways onto the road |

A gap in the south fence leads to the hunting ground. The loom, forge, board, stash, fire and cart road stand where they always did. The bunkhouse faces the lane from well back, which keeps the view to the gate open.

## Positions

All locations use Unreal centimeters. The arrival includes the capsule's half height and clearance. Interaction points refer to the ground under the player's feet.

| Location | World position | Function |
| --- | --- | --- |
| First arrival | (-1300, -2250, 97.6), yaw -1° | `SunreachCampSpawn(0)` |
| Twenty arrivals | Inside the west gate, X -1570 to -1210, Y -2430 to -2070 | `SunreachCampSpawn(Seat)` |
| Stash | (-120, -2665, 21), facing -112° | `SunreachStashPosition()` |
| Forge | (575, -2782, 13), facing -78° | `SunreachForgePosition()` |
| Styling | (160, -2905, 165) | `WeaverLoomPosition()` |

Saved Seekers return here after defeat in the Reach. A Foundry wipe uses its own refuge. New Seekers start here too. Guest sessions and automated checks still start at the hunting ground. Returning players resume at their last safe checkpoint when possible.

The loom supports styling. Nell tempers, retunes, crafts and sells at the forge. The strongbox marks the future shared storage. For both, allow about 130 cm around each stand and 45 cm of height. Validate distance on the server.

## The plan and its models

[SunreachTown.h](../Calyx/Source/Calyx/SunreachTown.h) holds the plan: buildings, fences, lamps and trodden ground. The terrain, the planting, the collision and the models all read it. After moving something, run these in order from `unreal`:

```
python scripts/reach_layout.py
<blender>/5.3/python/bin/python.exe scripts/reach_build.py -- land
python scripts/camp_build.py
python scripts/camp_check.py
powershell -File scripts/build.ps1
python scripts/local_runtime.py camp_import.py
```

- [camp_build.py](../scripts/camp_build.py) models the twelve town pieces and one small mesh of moving cloth and lamp glow. `camp_preview.py` renders them in Blender on the processor.
- Everything solid imports as Nanite into `/Game/Hunt/Camp`. If an asset is missing, that building isn't drawn but still blocks, so import after every rebuild.
- The older stations and the western props are still written in C++. After changing those, run the console command `Calyx.BakeCamp` or `Calyx.BakeWest` in an editor build, then import.
- The slope between the town and the sun is felled. `ShadesTown` in `EmeraldReach.cpp` decides which trees would shade the lane. If the sun moves, change its two numbers.
- Trees more than 7.5 m outside the walkable edge cast no shadow. Bushes and ivy never do. The startup log counts the ordinary meshes that do. Keep it under 250.

## Construction

[SunreachCamp.cpp](../Calyx/Source/Calyx/SunreachCamp.cpp) builds 21 static components with the same names on every machine before navigation starts. Slim posts stop players while the camera can pass. The awning and forge hood block the camera. Cloth, cords, tools and the rug have no collision.

Only a rendered client builds the decorative meshes and light. The settlement borrows materials and meshes from the loom, relay, meadow and Seeker. Dynamic cloth and flowers use material motion. A single small light at the fire casts no shadows. The generated meshes have no distance fields and rely on screen traces for indirect light. The game logs construction time and triangle count at startup.

## Layout checks

Run `python.exe scripts/camp_check.py` from the Unreal directory after moving a prop. It checks the stair, loom, shared approach, arrival points, workshop solids and access to the stash, hearth and fire. The closest prop to the route is a flowerpot 81 cm from the path center. The checker carries a copy of the workshop and route coordinates, so update those if the terrace moves. Follow with `scripts/check_navigation.py` and `scripts/check_route.py --connected --foundry --headless` to check the actual world.
