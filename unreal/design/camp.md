# Sunreach Camp

The settlement sits around the weaver's terrace. Looking through the broken gate, the loom is straight ahead up the stair. A hammer-and-anvil banner hangs on the right over the forge. A strongbox banner marks the awning to the left. Firelight, a kettle, a bedroll and tools on the rack show that people use the place.

## Positions

All locations use Unreal centimeters. The arrival includes the capsule's half height and clearance. Interaction points refer to the ground under the player's feet.

| Location | World position | Function |
| --- | --- | --- |
| First arrival | (300, -2240, 95.8), yaw -98° | `SunreachCampSpawn(0)` |
| Twenty arrivals | Three rows, X 30 to 570, Y -2240 to -2060 | `SunreachCampSpawn(Seat)` |
| Stash | (-120, -2665, 21), facing -112° | `SunreachStashPosition()` |
| Forge | (575, -2782, 13), facing -78° | `SunreachForgePosition()` |
| Styling | (160, -2905, 165) | `WeaverLoomPosition()` |

Saved Seekers return here after defeat in the Reach. The first arrival is 22 m from the Scrap-Hound's home, beyond its 15.5 m leash. A Foundry wipe uses its own refuge. New players still get the original view through the aqueduct. Returning players resume at their last safe checkpoint when possible.

The loom supports styling. The forge and strongbox mark the future crafting and storage stations. For those interactions, allow about 130 cm around each stand and 45 cm of height. Validate distance on the server.

## Construction

[SunreachCamp.cpp](../Calyx/Source/Calyx/SunreachCamp.cpp) builds 21 static components with the same names on every machine before navigation starts. Slim posts stop players while the camera can pass. The awning and forge hood block the camera. Cloth, cords, tools and the rug have no collision.

Only a rendered client builds the decorative meshes and light. The settlement borrows materials and meshes from the loom, relay, meadow and Seeker. Dynamic cloth and flowers use material motion. A single small light at the fire casts no shadows. The generated meshes have no distance fields and rely on screen traces for indirect light. The game logs construction time and triangle count at startup.

## Layout checks

Run `python.exe scripts/camp_check.py` from the Unreal directory after moving a prop. It checks the stair, loom, shared approach, arrival points, workshop solids and access to the stash, hearth and fire. The closest prop to the route is a flowerpot 81 cm from the path center. The checker carries a copy of the workshop and route coordinates, so update those if the terrace moves. Follow with `scripts/check_navigation.py` and `scripts/check_route.py --connected --foundry --headless` to check the actual world.
