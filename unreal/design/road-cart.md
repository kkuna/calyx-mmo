# Daily work at Sunreach

Follow the path through the broken gate. The Lodge board stands beside the stash. The forge, campfire and soaking tub are on the other side of the steps. Walk around the outside of the cookfire to reach the mechanic.

## A working road

The [salvage cart](../Calyx/Source/Calyx/RoadCart.cpp) starts a trip at the forge. Its hoist unloads three pieces into the tub, the cart rolls empty past the meadow beacon, loads three more at the ford and comes home. A trip takes about 139 seconds. Both stops include roughly half a minute of work. There is no player trigger.

The [mechanic and guard](../Calyx/Source/Calyx/SunreachVisitor.cpp) share the Seeker skeleton. The mechanic wears a visor, apron and tool roll, works the collar with hammer and tongs, then pauses to look around. The guard wears an indigo coat, carries a pennant and plants a staff in time with the left foot. The [pose code](../Calyx/Source/Calyx/SunreachPose.cpp) handles their tools, feet and changes of scale.

## Keeping players together

- Use `SampleRoadCart` with game-state server seconds for authoritative positions. The result gives the cart, the guard's feet, cargo fraction and stops. `RoadCartRoute::Yard()` and `Turnround()` locate the two work sites. The first call prepares the route on the game thread.
- A rendered client smooths the server clock. The guard updates after the cart and reads its displayed time, so a clock correction moves both together. The cart, its work piles and both visitors are local scenery. They do not block players, deal damage or count as party members. A headless server needs no extra skeletal meshes.
- Use `SunreachMechanicStand()` and `LodgeBoardStand()` for ground positions and `LodgeBoardSign()` above the crest for a marker. The [Lodge](../Calyx/Source/Calyx/LodgeBoard.cpp) builds collision before navigation even without a renderer. The roof stops the camera while the two posts allow it to pass. Decorative paper, lantern and banner have no collision.
- The board and mechanic are landmarks in this build. The cart can be followed, but there is no acceptance prompt, escort reward or persistent road job yet.

For a visual walk through camp use `python.exe scripts/check_route.py --camp` from the Unreal project directory. The walk waits for unloading and departure before approaching the mechanic and noticeboard.
