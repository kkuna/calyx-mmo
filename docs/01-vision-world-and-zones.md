# 01 — Vision, World Bible & Zones

> **Title:** *Calyx*  
> **Genre:** Third-person desktop action MMORPG (massively multiplayer online role-playing game) for 20 friends in one shared world  
> **Creative North Star:** *Horizon Zero Dawn*. **"The world kept moving, with or without us."**

This is the vision for the finished game. Today the Emerald Reach and Sunreach are built, and the rest of the valley is bare ground you can walk. The [world plan](09-world-plan.md) has the map, distances and build stages. The [enemy roster](10-enemy-roster.md) says which machine stands where. The [to-do list](TODO.md) says what is done.

---

## 1. Core Creative Pillars

1. **Vibrant Beauty Over a Forgotten Tragedy:**  
   Never drab brown-gray apocalypse. Sunlight, turquoise water, emerald pines, terracotta canyons, snow-capped ridges, and glowing wildflowers growing right over rusted bridges, tilted vine-draped skyscrapers, and colossal half-buried war-machine skeletons.
2. **Above-Ground Primal Sunshine ↔ Underground Geometric Sci-Fi:**  
   - **Open World:** Warm frontier wood, woven cloth, campfires, sunlit vistas, and living nature.
   - **Dungeons (*Forge-Vaults* & *Old-World bunkers*):** Step through a glowing triangular blast door into sleek obsidian-metal halls lit by cyan and gold conduits where machines are made. A sealed Old-World bunker is the opposite: concrete, steel doors and rooms left as they were.
3. **Tribal Craft Meets Salvaged Tech:**  
   Gear combines braided leather, cloth, and carved timber with gleaming white/gold/cyan machine plating, lenses, and power coils.
4. **Ecological Machines, Not Random Monsters:**  
   The wilds are inhabited by animal-like **machines that tend the land**: they sow, prune, clear water and mend river banks. Each one has a job you can watch it do. Nobody alive knows who made them or why, and the game does not need to say.
5. **Built for 1–20 Friends (Never Empty, Never Overwhelming):**  
   One compact, tightly connected **Level 1–20** valley where a solo Tuesday evening (quests, gathering, crafting) and a 10–20 friend Friday raid night both feel alive and meaningful.

---

## 2. World Premise & Lore Hook

The old world is gone. Machines tend what grew over it, and nobody alive knows why. Their makers' mark is one word, **Calyx** (from Greek *kálux*, the husk around a bud), so that is what people call them. Forests came back, rivers cleared, and small frontier communities grew inside the overgrown skeletons of the Old World.

That is the whole backstory, on purpose. The owner settled it on 2 January 2027: an earlier version, with an AI network built to heal a dead planet and bunker recordings that explain it all, followed *Horizon* too closely. The story we tell is small and about people: who switched the Signal on, and why. See [the draft](06-story-and-quests-draft.md).

For generations, humans and machines existed in an uneasy truce: Seekers hunted stragglers for salvage, while grazing herds ignored settlements.

**Then the Signal woke up.**  
A rhythmic crimson-and-cyan pulse began radiating from **The Signal Crater** in the valley's northeast. Machines that used to ignore people began to attack them, underground **Forge-Vaults** began turning out armed machines nobody had seen before, and rival scavenger **Raider** bands learned to use the Signal for ambushes.

Your 20 friends are **Seekers of Sunreach** — a frontier settlement pushing out into the valley to restore dormant **Relay Towers**, upgrade the town, clear corrupted Forge-Vaults, and uncover what is broadcasting from the Crater.

---

## 3. World Map & Progression Flow (Lv 1–20)

One walkable valley, 1.4 km across. Passes between regions are open, and tougher machines are the barrier. Only the Ash stair, the short way home from the Crater, waits for the finale.

```mermaid
flowchart TB
    HUB["Sunreach (Safe Hub · Grows through town projects)<br/>Forge · Apothecary · Bounty Board · Guild Vault · Sparring Ring"]

    Z1["Zone 1 (Lv 1–6): The Emerald Reach<br/>Sunlit pines, river, mossy overpass<br/>Relay Tower 1"]
    Z2["Zone 2 (Lv 6–12): Redrock Ruins<br/>Terracotta canyons + sunken skyscrapers<br/>Relay Tower 2"]
    D1["Dungeon 1 (3–5p): Forge-Vault Alpha<br/>Sleek geometric machine factory"]
    Z3["Zone 3 (Lv 12–17): Frostveil Ridge<br/>Alpine snow peaks + frozen Titan husk<br/>Relay Tower 3"]
    D2["Dungeon 2 (5p): Bunker 09<br/>Sealed Old-World military post"]
    Z4["Zone 4 (Lv 17–20): The Signal Crater<br/>Corrupted alien-tech epicenter<br/>Relay Tower 4"]
    RAID["Endgame Raid / World Boss (8–20p)<br/>Apex Corrupted Titan"]

    HUB --> Z1
    Z1 --> Z2
    Z2 --> D1
    Z2 --> Z3
    Z3 --> D2
    Z3 --> Z4
    Z4 --> RAID
```

### Hub — Sunreach (Safe Social Anchor)
A fenced settlement below a massive tilted Old-World satellite dish, overlooking the Emerald Reach. Every friend starts here, returns here to craft, trade and duel, and gives to **town upgrades** shared by all 20 players. Town upgrades unlock recipes and stay cheap. They never sell raw power.

Sunreach has two gates, Nell's forge, the loom, the Lodge, a bunkhouse, a well, market stalls and a watchtower. The town board takes gifts toward [the first project](02-gameplay-systems.md#town-projects), lanterns over the lane. The tiers below are planned and not built.

| Town Tier | Unlock Milestone (Group Contribution) | Visible World Changes & Unlocks |
| :---: | :--- | :--- |
| **Tier 2 — Outpost** | Restore Relay 1 & 2 + turn in Forge-Vault Alpha Core + salvage | Upgraded **Relic-Forge** recipes (Tier 2 Mod Coils), **Apothecary Tent**, **Sparring Arena Ring**, shared Guild Vault. |
| **Tier 3 — Bastion** | Restore Relay 3 & 4 + Bunker 09 Core + salvage | Powered Old-World dish glowing softly at dusk, **Master Relic-Forge** recipes (Tier 3 Coils), Raid Preparation Banquet Table, a larger Guild Vault. Travel between Relays is not a town reward: each Relay opens its own travel point when a player tunes it. |

---

### The 4 Biomes & Landmarks

#### Zone 1 (Lv 1–6) — The Emerald Reach
- **Palette & Vibe:** Warm golden sunlight, emerald pine forest, wildflower meadows, turquoise creek, collapsed mossy concrete highway arches.
- The creek is home to peaceful Reedbinders. Sowers travel in skittish herds through the meadows. Fanears survey the valley, and Scrap-Hounds gather at wrecks. Boar and deer share their range.
- **Activities:** Intro solo/duo story quests, first **Relay Tower** (short climb + clear guards to unfog zone & unlock fast-travel), basic ore/wreck/herb gathering, mini-boss *Alpha Scrap-Hound* in the ruined highway depot.

#### Zone 2 (Lv 6–12) — Redrock Ruins
- **Palette & Vibe:** Sun-baked terracotta red sandstone mesas meeting a half-sunken, vine-draped Old-World city skyline (classic *Meridian / Devil's Grief* contrast).
- Veil Lynxes ambush travelers in the ruins. Bellow-Bulls work the old foundry roads. The Redrock Foundry, home of the first group boss, will stand at the end of the road from Sunreach. Until Redrock is built you reach it through the ring by the river. Shatter-Raiders use salvaged shock spears and crossbows.
- **Dungeon 1 — Forge-Vault Alpha (3–5 players):** Hidden inside a redrock canyon seam. Dark triangular corridors, conveyor lines of half-built machines, laser-grid timing rooms, and the **Forge-Warden** boss (multi-canister elemental mechanics).

#### Zone 3 (Lv 12–17) — Frostveil Ridge
- **Palette & Vibe:** Crisp alpine snowfields, dark slate cliffs, frozen waterfalls — crowned by the **silhouette of a colossal ancient war-machine husk** draped across the mountain ridge (visible from everywhere in the valley!).
- Icebreakers patrol the frozen channels. Storm-Gulls circle overhead. Corrupted Sowers and elite Raider outposts guard the passes.
- **Dungeon 2 — Bunker 09 (5 players):** A buried Old-World military post beneath the snow. It was sealed, so it is well preserved: paint on the walls, glass in the doors, paper on the desks, lights that still come on. A display shows which pylons carry the Signal's order. Security turret gauntlets, and the **Sentinel Prime** boss.

#### Zone 4 (Lv 17–20) — The Signal Crater
- **Palette & Vibe:** High-contrast scorched obsidian rock threaded with glowing crimson corruption veins and luminous cyan Old-World conduits; swirling atmospheric dust and pulsing beacon beams.
- **Enemies:** Corrupted Apex variants of valley machines, the heavily armored *Walker* (a working name), Signal Relay Pylons.
- **Endgame Raid / World Boss (8–20 players):** **Aegis-Zero / The Corrupted Titan** — a massive Friday-night encounter with destructible turret hardpoints, elemental stun windows, group soak rings, and add phases.

---

## 4. Machine bestiary

A Seeker should be able to watch a machine from a hillside and make three guesses. What does it do here? What will it do if I approach? Which part would I want to knock off first?

The [Game8 machine index](https://game8.co/games/Horizon-Zero-Dawn/archives/353272) is a visual reference for variety at a glance. The [Grazer](https://game8.co/games/Horizon-Zero-Dawn/archives/353493) illustrates how an animal can flee or defend itself. The [Shell-Walker](https://game8.co/games/Horizon-Zero-Dawn/archives/353757), [Rockbreaker](https://game8.co/games/Horizon-Zero-Dawn/archives/353781) and [Stormbird](https://game8.co/games/Horizon-Zero-Dawn/archives/353783) show how removing equipment can change cargo, mobility or an attack. Calyx uses its own silhouettes, mechanisms and terrain-restoration jobs.

| Machine | What it does when left alone | What the player can read in motion | What changes when a part breaks |
| --- | --- | --- | --- |
| **Reedbinder** · Reach | Four stilt legs hold a copper spool above the creek. A folding neck lowers paired tines to weave reed mats over eroding banks. | The spool winds down. The head rises to inspect a visitor, then returns to work. | Peaceful wildlife. No target bar, salvage or attack. |
| **Fanear** · Valley | A low, wide surveyor presses three feet into the soil. Two pleated acoustic fans open independently to map avalanches and rockfalls. | Both fans swivel toward a sound, flatten, then snap forward to focus a blinding pulse. The animal lunges down the same line. | Tear a fan off and it turns to put the remaining sensor toward the player. The focused pulse fails. A close lunge remains. |
| **Sower** · Reach | A long, spring-legged herd animal scatters seed through a trailing comb. Its ribbed seed drum leaves stripes in the grass. | The herd parts around noise. A cornered Sower lowers its shoulder plow and paws the ground before charging. | Remove the plow to stop the charge. The animal turns to flee, exposing a small fuel cartridge underneath the drum. |
| **Scrap-Hound** · Reach and Redrock | A nose-heavy pack scavenger anchors itself by its rear feet and shears wrecks apart. | Its jaws ratchet twice before a double swipe. Packmates spread out to collect fragments. | Snap the jaw spring to shorten its reach and remove the second swipe. A shock to the rear cell stuns it. |
| **Bellow-Bull** · Redrock | A squat foundry tender pumps air through paired accordion chambers. Its copper throat heats as it clears blocked vents. | The chambers expand out to either side before it sweeps the road with hot or freezing vapor. | Each broken valve narrows the sweep on that side. With both gone it vents harmlessly and switches to ramming. |
| **Lantern Crane** · Redrock | A tall stilt-legged watcher stands on the mesa tops and turns a mirrored lamp along the roads, answering the foundry tenders below with slow flashes. | The lamp stops and holds on you. A mast slides up and the lamp arm swings out before it flashes, and every machine within 60 m turns toward the light. | Break the lamp arm before the mast is up and it cannot call. It folds and runs. It never fights. |
| **Veil Lynx** · Redrock and Frostveil | A narrow climbing frame unfolds a segmented silver mantle to inspect reflective solar collectors. | Panels ripple from tail to head before the animal disappears. A slit opens above its wrist before a dart launches. | Tear off the mantle motor to leave the panels splayed and the hunter visible. |
| **Storm-Gull** · Frostveil | A broad glider trails two weighted grounding wires through charged clouds. | The wires draw together and arc before a plunging strike. | Sever one reel to ground the discharge. The glider banks away from the damaged side and must land to recharge. |
| **Icebreaker** · Frostveil and Crater | A heavy, bear-like machine tests ice with one small probe, then drives two forearm wedges into frozen channels. | Both wedges retract with an audible clunk before a ground slam. Cracks spread in the strike direction. | Remove a wedge and only the intact side sends out a shockwave. Frost on exposed hydraulics makes the frame brittle. |
| **Aegis-Zero** · Crater raid | The Apex Titan braces against the rim with buttress legs and reroutes the Signal through twin movable pylons. | Each pylon follows its own sweep. A rising central iris warns the group to gather before the discharge. | Destroying a pylon ends its sweep on that side. Removing both exposes the chest core for the raid. |

### How to judge a machine

At **30 metres**, identify it by stance, proportion and gait with the HUD off. At **10 metres**, see which moving assembly is doing the work and which way it will strike. Up close, follow the load from a scuffed working edge through its hinge, hydraulic line and anchor to the frame. Leave open space between the parts so the player can see them move.

Use dark load-bearing frames, pale layered guards, copper around wear points and a few recessed instrument lights. Show the difference between idle, alert and committed motion in posture and sound as well as light. A damaged socket stays empty. A removed device stops animating, sounding and attacking for everyone in the encounter.

When a salvaged part becomes wearable, keep a familiar detail. For example, use a Fanear's pleated bronze ribs as a folding guard on the player's forearm. The equipment should tell a friend where the player has been.

---

## 5. Visual direction

Calyx aims for a believable, lived-in world with a clear sense of place. The five *Horizon Forbidden West* screenshots the player supplied show what matters at ordinary play distance. Use the lighting, scale and craft as references. Design original people, machines, settlements, motifs and interfaces for Calyx.

The valley is the ruin of a modern civilization: concrete, asphalt, steel and cars under centuries of growth. [The Old World and what is left of it](13-old-world-and-what-is-left.md) says how that looks and takes precedence over this section. The aqueduct below is a concrete water aqueduct, not stone arches.

| Reference view | What carries the scene | How it applies to Calyx |
| --- | --- | --- |
| Sunlit camp | Branch shadows cross a dusty trail. Cloth and salvaged hardware mark a place someone cares for. | Let a traveler recognize a safe stop from a shade canopy, a repaired brace or a patch of trampled soil. |
| Meadow | A dark figure and layered gear stand out against warm seed heads, an uneven canopy and a pale valley beyond. | Keep the Seeker large enough to read. Break up tree lines with gaps and different species. Reserve the brightest color for a few flowers, cloth details and active machinery. |
| Ruined gate | Sharp foreground material detail gives way to a shaded entrance and a bright opening beyond. | Use the aqueduct to frame a route. Show age through chipped edges, rust below fasteners, plants in joints and field repairs. |
| Snowy settlement | Overlapping roofs and people enclose a bright, walkable lane. Heavy clothing changes the whole silhouette. | In Sunreach and Frostveil, give workshops distinct tools and rooflines. Show a change in the cut, weight and coverage of cold-weather gear. |
| Sunset close-up | Light catches hair, leather edges and metal differently as the character turns. | Check faces and hands from the front as well as the shoulders and belt from behind. Make straps carry something and keep attachments steady in motion. |

**The Emerald Reach** should feel like late summer. Warm sun catches pale grasses and worn stone. Olive and pine greens cool the shade. The creek catches the sky between reflections of its banks. Repeated mountain ridges lose contrast in the distance. The broken relay remains the landmark, even with the HUD hidden.

**The Seeker** carries the history of the valley. Layer woven textiles, tied cords, weathered leather and salvaged ceramic plates over a fitted base. Keep room for the bow, quiver and the [individual equipment pieces](02-gameplay-systems.md#equipment-on-the-character) to read from behind. Give machines a recognizable purpose and a plausible way to move. Separate breakable parts from the frame.

**Desktop performance** · Preserve the thin edges of the relay, individual pieces of clothing and nearby grasses at the normal play distance. Reuse materials, instance plants and simplify distant meshes. Compare gameplay at 1080p on a second PC as well as the development machine. Use the [visual review](05-craft-visuals-and-game-feel.md#visual-review) to check clarity in motion.
