# West of Sunreach

A Scrap-Hound patrols the freight road. Last spring a crew lost their cart and got home another way. Sella wants their route for the next shift. Look for a pine with two notches beside it.

## Play The Last Shift

Choose a saved Seeker. At the Lodge board next to the stash, press **F**, select **The Last Shift** with the arrow keys and press **Enter**. The Lodge still offers the Scrap-Hound bounty. If another job is already pinned, use **J** to track this one.

Open **M**. North is up, and west is left. To make your own route, **right-click** the ground on the map. A teal pin appears on the compass. Right-click a new spot to move it, or press **Delete** on the map to clear it. Each player has a separate pin for the session. The gold job markers stay in place.

Pick a way through the valley.

| Route | What to look for |
| --- | --- |
| Freight road | Follow the old freight markers to the broken highway at West Depot. A Scrap-Hound patrols the approach. There is room to skirt it. |
| Meadow | Leave the road to the south and look for the overturned cart. A Sower grazes higher up the slope. The harness is still attached. |
| Ridge | Cut north through the pines. Climb the steps at Pine Lookout, then drop toward the depot or head back to camp. |

Press **F** at the cart harness and the depot shift board. Either order works. Check **J** if you missed what the crew left behind. Return on foot, or use **M** to travel to Sunreach Camp from safe ground outside combat. Hand in at the Lodge for **420 experience and 20 shards**, once per Seeker. Friends can take different routes, and each reads their own clues. Nothing about the job locks a path or removes the wreck for other players.

Nell's salvage cart still moves on its usual route. The wreck is older, and the crew's trail is a side job. Players can explore all three places without accepting anything. The planned Alpha at the highway depot is still ahead.

## Building the area

[WestReach.h](../Calyx/Source/Calyx/WestReach.h) holds the paths, places, gathering spots and boundary. The centreline extends 84 m west. The two rounded ends and the strip between them enclose about 15,540 m² before obstacles, compared with about 7,390 m² in the clearing. This is no longer the edge of the world: the High road and the Meadow path carry on past it into [the rest of the valley](valley.md). Rocks, ruins, trees and steep ground take some of that space. [Traversal](traversal.md) explains the collision mesh.

- Keep the first ten field IDs in order. The next eight give four patches of Sunleaf and four salvage piles. The Lodge clues have their own identifiers.
- [WestReachArt.cpp](../Calyx/Source/Calyx/WestReachArt.cpp) places the depot, cart and lookout. Its collision data works even on a headless server. When moving major groves, rocks or bridge spans, check the matching terrain illustration in [HuntJobsHUD.inl](../Calyx/Source/Calyx/HuntJobsHUD.inl).
- The depot, cart, lookout and verge draw from Nanite copies in `/Game/Hunt/Camp`. After changing their code, run `Calyx.BakeWest` in an editor build and then `camp_import.py`.
- Ground combat rings use a height texture from the live terrain. If the bounds change, match the material coordinates in `battlefx_import.py` to `CalyxBattleFx.cpp` and run `python.exe scripts/local_runtime.py battlefx_ground_import.py` before cooking.
- Run `python.exe scripts/check_wardrobe.py --west` from `unreal` after the editor build. It creates an isolated local character. It places the Seeker near the distant stops and holds **W** to cross the former western boundary and climb the broken span. It uses the game controls to accept the errand, set and clear a map pin, open the journal, read both clues, gather salvage, travel home and hand in. It then checks the closed save for one payment.

## Optional workshop props

The local Windows build uses the [five Adman meshes](../../art/README.md#workshop-prop-check) from the free [Medieval Environment Props Collection](https://www.fab.com/listings/e1ca7a68-3914-4756-aa15-b7133167b45c). The game supplies its own replacements without the collection. The road, clues, collisions and rewards are the same either way.

For a workstation with access to that collection, save the licensed FBX archive at `unreal/cache/fab-inspect/SourceArt/medievalassetpack.zip` and run `python.exe scripts/local_runtime.py workshop_props.py` from `unreal` after building the editor. This imports a crate, sack, barrel, bucket and lantern with 16 texture maps and five materials. It replaces only the designated local props on a repeat import. The source archive and `Calyx/Content/Hunt/LocalFab/` stay outside version control. No Epic login or external asset service runs in the game.
