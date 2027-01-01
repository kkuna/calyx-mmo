# 09 — The Whole Valley

**Proposal for discussion.** Four regions in one walkable valley, **1.4 km across**. You can cross it in about five minutes and see where you're going the whole way. Today's playable ground is the small yellow outline: 1.6 hectares of a planned 77.

![Map of the valley. The Emerald Reach is in the southwest, Redrock in the southeast, Frostveil in the north and the Signal Crater in the northeast. Roads and trails join them in a loop.](images/world-plan.png)

## Why it is laid out this way

- **Water explains the map.** Frostveil's ice melts into the river. The river feeds the Reach. The aqueduct once carried that water east to the foundry. It broke, so the Reach is green and Redrock is dry and full of dust. That is why Redrock's homes depend on the fans in [Mara's story](06-story-and-quests-draft.md).
- **Sunreach sits where the roads meet.** The river, the salvage road, the old dish and the only easy pass east are all within two minutes of the forge.
- **The valley is a loop.** West, up, across and back down. The last leg opens after the finale, so the Crater ends up a short walk from the Foundry.
- **Ridges separate the regions.** Each pass hides the next place, then opens onto it. No walls across open ground.

## The regions

| | Size | Height above Sunreach | What it feels like |
| --- | --- | --- | --- |
| **Emerald Reach** · 1–6 | 650 × 475 m | 0–20 m | River meadow, pine edges, a broken highway |
| **Redrock Ruins** · 6–12 | 545 × 515 m | 10–60 m | Stepped mesas around a half-buried city street |
| **Frostveil Ridge** · 12–17 | 730 × 415 m | 80–120 m | Snow shelf below the Titan, cut by frozen channels |
| **Signal Crater** · 17–20 | 340 × 370 m | 75–110 m | Black bowl, one way in, the transmitter at the bottom |

### Walking times from Sunreach

Measured along the drawn routes at today's jog of 5.5 m/s, on the flat and without stopping.

| To | Distance | Time |
| --- | --- | --- |
| Relay 1 | 50 m | 0:10 |
| West Depot | 130 m | 0:25 |
| Redrock border | 380 m | 1:10 |
| Sunk Street | 625 m | 1:55 |
| Snowshed Camp | 715 m | 2:10 |
| Foundry | 820 m | 2:30 |
| Forge-Vault Alpha | 1,020 m | 3:05 |
| Cradle Bunker 09 | 1,150 m | 3:30 |
| Transmitter | 1,635 m through Frostveil | 4:55 |

Restored Relays shorten every return trip. Keep something worth stopping for about every 60 m of road, or 10 seconds.

### Finding your way without the map

| Landmark | Seen from | Tells you |
| --- | --- | --- |
| **The Dish**, above town | The Reach, the High road | Home |
| **The broken ring**, Relay 1 | The Reach, the East road | The river crossing |
| **The leaning tower**, Relay 2 | The Aqueduct Gate onward | Sunk Street |
| **The Titan**, along the north crest | Almost everywhere | North |
| **The Crater beam** | High ground, and everywhere at dusk | Where the story ends |

Aqueduct piers run from the ring to the Foundry. Follow them and you can't miss Redrock. The road stays the clear route. Every region also has a slower way round with a better view or an ambush from above.

## What you do there

| Levels | Places | Hunts and work | Story |
| --- | --- | --- | --- |
| **1–3** | Sunreach, hunting ground, West Depot, Sower Fields | Scrap-Hound, Sower, first gathering | Meet Nell and Sella. Follow the cart |
| **3–6** | Surveyor's Hill, Reed Lake, Broken Overpass, Aqueduct Gate | Fanear, Alpha Scrap-Hound, Relay 1 | Act I. Find the beacon under a cart |
| **6–9** | Sunk Street, Relay 2, Raider Yard | Veil Lynx, Raiders | Act II. Reopen the road, learn what the fans do |
| **9–12** | Foundry, Forge-Vault Alpha | Bellow-Bull, group dungeon | Act III. Restore the fan, see the hunters being made |
| **12–15** | Snowshed Camp, Frozen Channel, Relay 3 | Icebreaker, corrupted Sowers | Act IV. Cross below the Titan |
| **15–17** | Bunker 09, Storm Crossing | Storm-Gull, group dungeon | Act V. Learn which pylons carry the order |
| **17–20** | Relay 4, Transmitter | Ravager-Walker, then the optional raid | Act VI. Silence the Signal |

### Where today's jobs go

| Job | Now | In the full valley |
| --- | --- | --- |
| The Empty Cart | Road and creek by town | Stays |
| The Last Shift | West Depot, cart, lookout | Stays. The depot becomes the start of the High road |
| Scrap-Hound Bounty | Hunting ground | Stays near town. The Alpha goes to the Broken Overpass |
| Quiet the Fanear | Just south of the clearing | Surveyor's Hill, so you can see what it surveys |
| One Cart, Two Signals | By town | Sower Fields |
| An Answer in Redrock | Through the ring to a yard 1.8 km away | Walk the East road. The same yard sits at the end of it |

## Build order

Each stage ends with something to play. Don't start the next one until it runs well on the user's PC.

| Stage | Build | Done when |
| --- | --- | --- |
| **1. Sunreach** | A real settlement, a new arrival point, calmer planting | A new Seeker knows where to go without the map |
| **2. New ground** | Landscape for the whole valley in rough form, with today's area set into it. Walkable, mostly bare | You can walk every road on the map, and a headless server holds 20 |
| **3. The Reach** | Dish, overpass, lake, hill, Sower Fields, Aqueduct Gate | Levels 1–6 without repeating a place |
| **4. Redrock** | Sunk Street, tower, Raider Yard. Move the Foundry to the end of the road | You walk from Nell's forge to the Bellow-Bull without loading |
| **5. Frostveil** | High road, snowshed, channels, Titan, Relay 3 | The Titan you saw at level 1 is overhead |
| **6. Crater** | Bowl, pylons, finale, Ash stair | Levels 1–20 on foot, then home the short way |

Stage 2 comes early on purpose. Walking an empty valley is the cheapest way to find out it's the wrong size.

## How we get there in Unreal

Today `EmeraldReach.cpp` creates the whole world when the level starts. One land mesh, every tree and every wall. That works for 190 m. It can't stream, can't be merged for distance and can't be edited by hand.

| Piece | Recommendation |
| --- | --- |
| **Ground** | One Landscape, 1,513 × 1,513 points at 1 m spacing, using Nanite. Shape it from the same script that draws this map. Keep today's finer mesh in a hole cut for it until the Reach is rebuilt, so the cart, stairs and ford don't shift |
| **Placed objects** | Bake the lists in `EmeraldReach.cpp` and `WestReachArt.cpp` into level actors with fixed names. After that, edit in the level |
| **Streaming** | World Partition on clients, 128 m cells, full detail to about 380 m. Landmarks are always loaded |
| **Distance** | HLOD for buildings, rocks and woods past that. One simple mesh each for the Dish, tower, Titan and beam |
| **Planting** | PCG run in the editor and saved with fixed seeds. Rules for water, slope, shade and distance to a path. Landscape grass for the ground layer |
| **Server** | Loads the whole valley's collision, with server streaming off. Twenty players will be in four places at once, and machines need ground under them |
| **Navigation** | Built ahead of time and saved per cell. Today it is generated while the game runs, which won't scale to 77 hectares. Gates and breakable walls change it locally |
| **Network** | Limit each actor by distance. A player in Redrock shouldn't receive a fight in Frostveil |

### Budget for every stage

The game is limited by the graphics card at 1440p, so each region has to fit the same budget as the last.

- At most **250 ordinary meshes casting shadows** around the player. Stage 1 has 227 in the whole playable area. Everything solid uses Nanite.
- At most one local light with shadows in view.
- Grass stays thin at eye level. Flowers mark places.
- A new region can't be slower than Sunreach at the same settings.

### Risks

| Risk | What to do |
| --- | --- |
| **The distant mountains are in the way.** Today's painted ranges stand where Redrock and Frostveil will go | Replace them one direction at a time in stage 2. Until then the view and the map disagree |
| **Landscape doesn't match the old ground** and feet, carts or machines catch on the seam | Keep the old patch whole. Walk `check_route.py` and `check_navigation.py` across the seam before removing anything |
| **Server memory and start-up** grow with full collision and navigation | Measure at stage 2 on bare ground with 20 clients before adding art |
| **Saved positions** point at ground that moved | Saves keep a safe checkpoint. Send anything outside the new ground to Sunreach |
| **Too much empty ground** | Shrink the map in stage 2. Halving a distance costs nothing then |
| **Streaming hitches** on slower drives | Test a full sprint along the East road on a second PC in stage 4 |

## Decisions to make

1. **Size.** I recommend 1.4 km. Smaller loses the walk between regions. Larger leaves 20 people unlikely to meet.
2. **Open or locked passes.** I recommend open. Tougher machines and a warning from Sella hold back a level 3 Seeker. Only the Ash stair waits for the finale.
3. **The Foundry.** I recommend moving it to the end of the road in stage 4 and keeping the ring as Relay 1. Until then the ring passage stays as it is.

The map and distances come from [world_plan_map.py](../unreal/scripts/world_plan_map.py). Move a point there and run it again. It redraws the map and prints new distances for the table.
