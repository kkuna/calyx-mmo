# The ford relay

A small ring stands beside the crossing on a stone landing. A piece of the rim has slipped down its runners. A previous repair left green poles, cord and a sheet of beaten copper on the frame. When a Seeker tunes it, the runners lift the missing section over the crown. Light travels down each side, six glazed petals turn and the eye opens.

## What changes for the player

- Walk up to the small ring and press **F**. The first successful repair lights the ring for everyone. The player can tune it before taking **The Empty Cart**. The mechanic will count the discovery.
- Every other Seeker can register a lit relay with **F**. Each has a separate map and travel unlock. The three training beacons and the large ring at the Foundry passage are independent.
- **M** lets a saved Seeker return here or to Sunreach Camp from safe ground in the Reach. A machine in pursuit blocks travel. The arrival becomes the new checkpoint.

## Scene and save

[SignalPost](../Calyx/Source/Calyx/SignalPost.cpp) builds the landing and collision before navigation. The station uses the existing workshop and ring materials. The player stands near (3000, 401, −69) cm facing 94°. [CalyxJobWorld](../Calyx/Source/Calyx/CalyxJobWorld.cpp) uses this same spot to check range and sight.

[The profile component](../Calyx/Source/Calyx/CalyxProfileComponent.cpp) publishes the world repair after the save commits. On restart, opening the first saved profile loads the shared state. Present observers can see a 5.2-second repair. Later visitors see the completed ring. The moving pieces stop ticking after the repair. A headless world only needs the collision and site position.
