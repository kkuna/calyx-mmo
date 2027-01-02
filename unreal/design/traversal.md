# Walking the Reach

This is the first region. The ground past it is in [the whole valley](valley.md), and the slide and the vault in [traversal moves](traversal-moves.md).

Players can leave the hunting ground. They can wade or ford the creek, climb to the broken relay, walk through the old gate to the workshop, and climb a stack of fallen blocks to a ledge above the plunge pool. The [western route](west-reach.md) adds 84 m toward the highway depot. A 48.5 m radius swept along that extension encloses a valley 181 m long and 97 m wide.

## Files

| File | Job |
| --- | --- |
| `Calyx/Source/Calyx/EmeraldReach.cpp` | Places everything, and lists what is solid in `ReachSolids()` |
| `Calyx/Source/Calyx/ReachTraversal.cpp` | `UReachTraversalComponent`: makes the list, the ground and the rim solid |
| `scripts/traversal_import.py` | Makes the collision meshes in `/Game/Hunt/Reach/Collision` |

## How it works

- **Ground.** `SM_WalkGround` has all the triangles of `SM_ReachGround`, used directly as collision. The rest of the valley carries on exactly where it ends. It is a separate mesh because the visible one is Nanite, whose collision comes from a simplified copy.
- **One source.** `Scene()` places everything except the meadow. The drawing code and `ReachSolids()` both read it, so a moved stone moves its collision too.
- **Every machine.** The component builds during actor initialisation on servers, clients and `-nullrhi` runs. Piece names follow the list order and are net addressable. A build with a changed layout must not join an older server.
- **Shapes.** Masonry and blocks are boxes, boulders and rubble are single convex hulls, and trunks are capsules. Hazel, grass and boulders under 0.3 scale are not solid.
- **Rim.** The line in `WestReach.h` is open now. Boulders and hazel still mark it, and the roads go through. Invisible walls stand round the whole valley instead. If `Valley.ground` is missing, the old rim comes back.

## Places, in world cm

| Place | Where |
| --- | --- |
| Ford | Four blocks from (2829, 198) to (3146, 300), tops at Z -68. Water is at -95 and the bed at -190 |
| Relay stair | From (3200, 318) up to the plinth. Six steps of 27 cm, 187 cm wide |
| Plinth | Top at Z 120. The dais inside the ring rises to 140, then 172 |
| Back stair | Leaves the plinth at about (4330, 340) |
| Aqueduct steps | From (4546, 551) up to a ledge at Z 292, about (4240, 1060) |
| Gate | Open between its piers at (330, -1810), 236 cm wide |
| Workshop | Clear from X -330 to 730 and Y -3400 to -2170. Its own collision belongs to the workshop |
| Overturned cart | (-6650, 1960) on the low trail |
| West Depot | (-10700, -350) at the shift board |
| Pine Lookout | (-7630, -3180) on the high trail |
| Reedbinder | No stones within 4.2 m of (3330, -1100) |

## Rules to keep

- Nothing solid stands within 14 m of the centre. The hand-placed stones there kept their old boxes, except the gate.
- Each step rises 32 cm or less. The character can step 45 cm.
- The character can walk up slopes of up to 44.7 degrees. Keep the roads and nearby shortcuts clear of the steeper rock shoulders along the rim.
- After moving the relay, its pennants or its beacons in `RelayLandmark.cpp`, update the matching numbers at the end of `ReachSolids()`.
- After changing the terrain, follow the steps in [the valley note](valley.md).

## Still to judge in Unreal

These have only been worked out on paper:

- wading depth, which reaches the waist in mid-creek
- feet on the block stairs
- whether the packed stone hides the gap under the plinth's front
- the look of the rim
- load time and server cost with the added pieces
