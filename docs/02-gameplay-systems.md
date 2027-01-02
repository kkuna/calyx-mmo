# 02 — Gameplay Systems & Design Specification

> **Design Goal:** A snappy, *Horizon*-flavored **WoW-lite** where **1–3 friends** have a rich solo/duo evening (quests, bounties, gathering, crafting) and **5–20 friends** have unforgettable group nights (Forge-Vault dungeons, dynamic valley events, and multi-phase Machine-Titan raids).

---

## Becoming a Seeker

**First visit** — Pick a free slot, choose a name, and build one Seeker for the valley. The creator shows the character under neutral light, with rotation and zoom. Pick a build, face, skin tone, hair style and color, markings, and a cloth dye. Keep the player's choices if a name is taken. Slots are local to the PC today. Signing in with an account comes with hosted play.

**Returning** — The character screen shows the current outfit, level and weapons. Select Enter to return to a safe checkpoint, or sign out to choose another slot. The loom in Sunreach lets players change appearance without resetting progression. All appearances share movement, hit volumes, equipment eligibility, and stats. Weapons define the player's role.

**Reading a fight** — The current target gets priority for name, level, HP and elemental state. Show nearby enemies' bars while engaged and give bosses a shared bar and cast timer. Distinguish normal hits, weakpoint hits, blocked damage, healing, and incoming damage through glyphs, direction, and motion as well as color. Players can reduce combat text and review recent events in the combat log.

**Getting stronger** — Compare gear before equipping it, see the resulting stats and silhouette, and use the journal to choose the next objective. Each friend retains their own quest history, equipment, discoveries, and progression when the party disbands.

---

## 1. Third-person controls and camera

The table below holds the main controls. The [full list](../unreal/README.md#controls) also covers the panels, the map and the settings. Most keys can be changed in the game menu.

### Focused play and fullscreen (Part 7)

The game menu and **Display** settings offer fullscreen, and F11 or Alt+Enter switches it during play. Active play captures the mouse. Opening a menu leaves the world visible behind it and frees the pointer. Keep chat input separate from combat and movement keys.

Keep Escape and the desktop window-switching shortcuts available. On focus loss the game clears held actions, stops sending movement, releases the mouse and suspends audio. The world keeps running. When the player returns, **Click to resume** lets them choose when to capture the mouse again.

**Camera** · Use an over-the-shoulder view with relative mouse input. A spring arm pulls the camera in at walls and trees. Smooth the return to the original distance while keeping the reticle steady.

| Input | Action |
| :--- | :--- |
| `W A S D` | Move relative to camera yaw |
| `Mouse Move` | Orbit camera & aim reticle (crosshair centered slightly right of character shoulder) |
| `Left Click (LMB)` | Spear combo, bow draw and release, maul swing or staff bolt |
| `Right Click (RMB)` | Spear guard, bow zoom, charged maul smash, charged Pulse lob or Mender healing beam |
| `Space` | **Dodge** (25 of 100 stamina, a directional burst that avoids damage while it lasts) |
| `Shift` | Sprint. Drains stamina |
| `Left Ctrl` | **Slide** while sprinting. Keeps your momentum, goes further downhill and passes under low things. Press again, jump or dodge to get out ([rules](../unreal/design/traversal-moves.md)) |
| `X` | Walk |
| `1` `2` `3` `4` | The four skills of the weapon in hand |
| `Q` | **Swap weapon** (primary ↔ secondary, 0.5 s) |
| `5` | Use a Healing Salve from a saved inventory. Additional consumables are planned. |
| `E` | Jump. Running at something low, **vault** over it ([rules](../unreal/design/traversal-moves.md#vault)) |
| `F` | Interact with the nearest person, board, resource, wreck, relay or passage. Guests can also use F to toggle a claimed mantle. Saved Seekers equip it from their inventory. |
| `C` or `I` | Open the saved equipment sheet. Use `Tab` inside it to switch between Gear & Pack, Armory and Appearance. Edit your pair at the Sunreach loom outside combat. |
| `B` | Open the Workshop. Choose a recipe with the arrow keys. Press `Enter` at Nell’s forge to make one. |
| `Tab` | Free the cursor. Inventory (`I`), Character (`C`), Journal (`J`), Map (`M`) and Chat (`Enter`) also release the mouse. |

---

## 2. Weapon-Driven Role System (Swap Roles Anytime!)

A Seeker starts with the Arc-Spear and Hunter Bow. A saved character can carry any two different weapons from the five below. In the Armory, choose slot `1` or `2`, browse with the arrow keys and press `Enter` to confirm. First issue needs one free place in the pack. Benched weapons keep their fitted coils. Use `Q` in combat to switch roles. Guests keep the original pair.

Skills 1–3 start unlocked. At 120 XP in one weapon, its fourth skill opens at mastery 2. Ranks through 20 grant automatic stat improvements. Selectable talents are future work. Claim salvage with `F` to advance one mastery track. Switching weapons just before picking up the reward does not move that credit.

### Weapon pace

How fast each weapon attacks is set in [Combat pacing](12-combat-pacing.md), which has the timings, the damage shares and the reasons. The rules are being built. In short:

- **Each weapon attacks at its own pace.** Holding the button repeats the attack. Clicking faster does nothing.
- **Skills share a one-second cooldown,** on top of each skill's own. Swapping weapons starts it too. Basic attacks, dodge, block, salves and rescues are not on it.
- **A bow has to be drawn.** A full draw takes 0.9 seconds. Letting go early gives a weak snap shot with no weak-point bonus that tears no parts.
- **Attacking, drawing, casting and charging slow you; they never root you.** A dodge or a block always works.
- **A heavy hit breaks a draw, a charge or a beam.**

| Weapon Archetype | Role | LMB / RMB | 4 Active Abilities (`1`–`4`) |
| :--- | :--- | :--- | :--- |
| **Arc-Spear & Kinetic Shield** | **Tank / Vanguard** | 3-hit thrust combo / Hold Kinetic Block (reduces damage & builds charge) | `1` **Shock Lunge** (gap closer + high threat)<br>`2` **Pulse Taunt** (AoE aggro shout + brief shield)<br>`3` **Arc Slam** (cone stagger + weakpoint expose)<br>`4` **Aegis Dome** (absorbs heavy boss slam for nearby allies) |
| **Shock-Maul** | **Melee Bruiser DPS** | Wide cleave swings / Charged Overhead Smash | `1` **Rending Cleave** (wide arc + armor shred)<br>`2` **Whirlwind Surge** (spinning AoE around self)<br>`3` **Breaker Leap** (leap slam, bonus part-tear damage)<br>`4` **Overdrive** (burst attack speed + shock damage) |
| **Hunter / Sharpshot Bow** | **Ranged Precision DPS** | Hold to draw, release to loose / Hold to zoom in on a weak point | `1` **Fire Arrow** (ignites a fuel cartridge, burns over time)<br>`2` **Frost Arrow** (builds Brittle status)<br>`3` **Tearblast Shot** (sonic blast that strips machine parts & armor!)<br>`4` **Volley Rain** (fires three arrows in a spread) |
| **Pulse Staff** | **Control & AoE DPS** | Energy bolt / Charged Elemental Lob | `1` **Blaze Bomb** (fire ground pool)<br>`2` **Shock Tether** (interrupt a charge or briefly root a susceptible machine)<br>`3` **Cryo Nova** (frost burst around target)<br>`4` **Overload Beam** (channeled piercing energy beam) |
| **Mender's Staff** | **Support & Healer** | Light pulse / Targeted Heal Beam | `1` **Verdant Circle** (deployable AoE healing zone on ground)<br>`2` **Purge Pulse** (cleanses Burn/Shock/Corrupt + instant burst heal)<br>`3` **Hunter's Mark** (+20% allied weakpoint damage for 8 seconds)<br>`4` **Revive Beacon** (long-range ally shield + rapid revive boost) |

Machines of a higher level than yours take less from every one of these. See [the level gap](11-levels-and-experience.md#fighting-above-your-level).

**Support in a shared fight.** Heal, shield and mark for other public players or members of your own invited party in the same zone. The Bull can resist Tether. Someone still needs to reach a fallen teammate and use `F`. Beacon can halve that channel from three seconds to 1.5 and grant 15 more HP if it lasts through the rescue.

Damage earns a personal share. A healer can instead restore a cumulative 20 missing HP to allies who damaged the machine in the 15 seconds before each heal. A successful rescue of someone who damaged the Bull also earns a share. Self-healing, excess healing, shielding, marking and party membership alone grant none. Claim at the wreck before it resets.

### Armor Weights & Mod Coils
- **Armor slots (five):** Head, Chest, Gloves, Legs, Cloak/Charm.
  - **Heavy** (more armor and threat, slower stamina) · **Medium** (weak-point damage, faster stamina) · **Light** (frost build-up, healing, shorter skill cooldowns).
- **Coils:** Weapons and the light coat have one socket. The heavy Foundry Cuirass has two. Four coils exist: Focus (+15% weak-point damage), Frost (+20% frost build-up), Tear (+12% part damage) and Mending (+10% healing). They take the place of a large talent tree.

### Equipment on the character

**Saved Seekers.** The [character sheet](../unreal/README.md#create-a-seeker-and-keep-your-gear) supports headgear, a chest piece, gloves, legwear and a back piece. A player can combine a woven coat, Bull Gauntlets and a Hound Mantle. Previewing a piece leaves the outfit other players see unchanged. Confirming it updates that slot and its stats.

**Guests** can try a reed crown and copper spool guards at the loom. Those last for the running world and carry no stats.

| Slot | What changes on the Seeker | When removed |
| --- | --- | --- |
| Head | Headband, hood or helmet. Show an appropriate hairstyle around the piece. A hide-helmet option preserves its stats. | Restore the chosen hair and head markings. |
| Chest | Torso, upper sleeves, shoulder plates, collar and harness. Keep the belt and weapon mounts clear. | Restore the base tunic and harness. |
| Gloves | Both hands and forearms, including wraps, cuffs or articulated bracers. Keep fingers aligned to each weapon grip. | Restore the base hand wraps. |
| Legs | Hip panels below the belt, trousers, knee guards, gaiters and boots. Boots belong to this slot. | Restore the base trousers and footwear. |
| Cloak or charm | A draped mantle, a split trail cloak, or a visible pendant at the shoulder clasp. A charm keeps the back open. | Remove that outer piece. |
| Primary and secondary weapons | Show both selected models. Draw the active one and secure the other on a harness or belt. Show its matching quiver, shield or holster where applicable. | Clear that mount and its accessories. |

**Example** · A player finds a pair of plated forearm guards at the first boss. The inventory preview shows how they fit against the current sleeves from the front and back. Cancelling leaves the outfit untouched. Equipping them replaces the wraps on both wrists. A friend sees the same plates when the player raises a shield. Swapping to a bow changes the grip and where the shield is carried.

The character screen, inventory preview and live player use the same outfit. Rotate and zoom the preview, compare stats, and show conflicts before confirming. Keep the character's build, face, hair, markings and cloth dye independent of equipment. Dye colors apply to designated fabric panels. Keep leather, bare metal and machine lights recognizable. Show different shapes and materials for distinct designs even at the lowest graphics setting.

---

## 3. Signature Horizon Action Combat Mechanics

1. **Glowing Weakpoints:**  
   Machines carry glowing visual components (eyes, canisters, cores, vents). Hitting a weakpoint collider deals **1.75×–2.0× Crit Damage** with distinct metallic *ping* audio and bright damage numbers.
2. **Elemental Build-Up & Reactions (3 Core Elements — Clean & Readable):**
   - **Fire (Orange):** Burns over time. Hitting a Sower's exposed **fuel cartridge** with Fire lights a 2-second fuse, then a large explosion.
   - **Shock (Cyan):** Filling the Shock meter **stuns** the machine for 3.5 seconds and cancels its attack. Hitting a Scrap-Hound's **shock cell** with Shock stuns it at once.
   - **Frost (Ice Blue):** Filling the Frost meter applies **Brittle** for 8 seconds → **+50% damage from all weapons** (huge team synergy in boss fights!).
3. **Part Breaking (Tear):**  
   Tagged components on ordinary machines and bosses can detach. Remove the working part, expose its socket and disable the associated move for the rest of the encounter. A broken valve changes a Bellow-Bull's attack cone. A broken jaw spring shortens a Scrap-Hound's combo. Keep the visual cue, hit volume, animation and sound in sync. Award bonus salvage once per detached part.
4. **Standardized Boss Telegraph Visual Language:**
   - **Red Circle** → Smash / explosion (dodge out or i-frame).
   - **Red Cone** → Frontal sweep / breath (side-step or tank-face away).
   - **Red Line** → High-speed charge or piercing laser beam.
   - **Golden/Cyan Ring** → **Stack / Soak** (multiple friends stand inside to split damage or power a vault terminal!).
5. **Machines live together:**
   - **Packs, herds and pairs.** Two Scrap-Hounds hold your eye while the third runs round behind. A Sower herd parts around a noise, and stampedes through you if you hurt the lead animal. Two Fanears never pulse in the same instant. One alarm wakes the whole group.
   - **Temper.** Many machines leave you alone until you hurt them. Packs and guards do not.
   - **Levels and tiers.** Any machine can stand at any level. Its plate shows the level in a warning colour when it is above yours, and your reduced blows say "Glancing". An **Alpha** is larger, has four times the health and always drops its named part. Corrupted and Apex machines are planned.
   - **Far from everyone they sleep** and cost the server almost nothing. They keep their return time.

   Where each one lives, and how to add more, is in [the machines of the valley](../unreal/design/population.md).
6. **Latency Fairness:**  
   Predict movement and give immediate swing and arrow feedback on the client. The server validates the hit and runs at up to 60 ticks per second. Tune validation using measured latency, including a candidate grace window of about 100 ms. Keep the aiming highlight consistent with the actual weakpoint.

---

## 4. Leveling Curve, Scaling & Pacing (Level 1–20)

The rules and every number are in [Levels and experience](11-levels-and-experience.md). They are being built. In short:

- **Level 20 takes about 30 hours.** Early levels take 15 to 55 minutes each, the last ones two and a half to three hours.
- **A machine above your level is a real barrier.** Your blows glance off it and it hits harder. Two levels above means bring friends or level up elsewhere first.
- **Experience comes mostly from machines and jobs,** with a little from crafting, gathering and discoveries. Machines far below you pay almost nothing.
- **A party shares experience.** Every member within 60 m of the kill is paid, and the share shrinks a little with size. The payment is measured from the highest level near the kill.
- **Loot is personal.** Everyone who contributed rolls their own, so nobody can take a friend's drop.
- **Party scaling:**
  - Ordinary machines gain health for each extra player in the fight.
  - **Forge-Vault dungeons** (planned) scale for **3, 4, or 5 players**.
  - **Group bosses** · The Alpha Bellow-Bull scales from **1 to 20 players**. Design the optional Aegis-Zero raid for **8–20**. A smaller group can still progress through valley hunts.

---

## 5. Quests (Solo + Party Shared Progress)

**A living valley.** Give people and machines visible daily work even when nobody has accepted a quest. A supply cart leaves the gate, loads at a wreck and returns to the same market. Trouble can change its route. Players can intervene halfway, help a friend at a different stage, or watch the patrol handle it. Keep ordinary life going between major events.

**Keep the story easy to follow.** Each region needs one problem a group can see and tackle together. Let a hunt, a change in machine behavior or a newly working forge tell the story. Keep dialogue short and extra lore optional. Friends should never wait on another player's conversation choice or miss a signature fight because someone cleared it yesterday. [The Rescue Call](06-story-and-quests-draft.md) is a working example for discussion.

The [job catalogue](../unreal/Calyx/Config/Jobs.json) has six jobs: four from Nell, and two at the Lodge, of which the Scrap-Hound hunt repeats. The server credits kills and part breaks to contributors and eligible party members within 30 metres. Each player checks the cart, tunes a Relay, claims their own Sower salvage and hands in their job. Repairing the ford Relay changes its appearance for the whole world. A friend who joins later can tune the restored station to unlock personal travel.

**Wider campaign plan**

1. **Main Story Arc (6 Acts, Lv 1–20):**  
   Guides players naturally from Sunreach → Emerald Reach → Redrock Ruins → Forge-Vault Alpha → Frostveil Ridge → Bunker 09 → Signal Crater, finding out who switched the Signal on and why, through what people say and what the group sees. Where the machines came from stays unexplained.
2. **Hunter's Lodge Bounty Board (Repeatable):**  
   Refreshes rotating solo and group contracts (*"Blow up 3 fuel cartridges"*, *"Hunt a Veil Lynx"*, *"Salvage 10 mirror lenses"*) that pay shards and XP.
3. **Relay Towers (4 Valley Landmarks):**  
   Each zone has a towering Old-World Relay guarded by machines (plus light platforming/pathing up). Activating it **unfogs that zone's map**, opens a **Fast-Travel Beacon**, and unlocks local side quests.
4. **Dynamic Valley Events (Every ~25 min):**  
   Server broadcasts a visual sky-flare + map marker (e.g., *Orbital Supply Pod Crash*, *Corrupted Herd Stampede*, *Relay Under Siege*). Anyone online converges for 5 minutes of chaotic group fun and bonus salvage.

---

## 6. Professions, Loot & 20-Friend Economy

### Gathering and recipes

Each Seeker can gather from nine stands of Sunleaf and nine scrap piles. A stand yields up to two leaves and a pile yields one salvage. Each location becomes available to that Seeker again after 90 seconds. Signing out preserves the timer while the world runs. Restarting the world resets the timers. Supplies, crafted items and skill progress persist.

| Recipe at Nell’s forge | Cost | Skill gain |
| --- | --- | --- |
| Healing Salve | 2 Sunleaf | 50 Brewing XP |
| Tear Coil | 2 salvage and 20 shards | 75 Forging XP |
| Focus Coil | 3 salvage and 35 shards | 90 Forging XP |
| Foundry Cuirass | Level 2, 4 salvage and 65 shards | 150 Forging XP |
| Kettle of Salve (three salves) | 1 salvage and 4 Sunleaf, once [the lane is lit](#town-projects) | 100 Brewing XP |

Skill XP is separate from character experience. Foraging and Salvaging each award 50 XP per field pickup. Salvaging a machine other than the Bellow-Bull grants 25 Salvaging XP. The Workshop points out nearby supplies and shows the four skills. You can carry up to 30 Sunleaf and 10 salves. A coil already fitted into equipment still counts as owned.

### Gear drops and shards

Every machine rolls loot separately for each contributor. Rolled gear has a quality, an item level and up to three bonus stats.

| Quality | Ordinary machine odds | Base stats | Bonus stats |
| --- | --- | --- | --- |
| Common | 58% | 100% | 0 |
| Uncommon | 30% | 112% | 1 |
| Rare | 10% | 126% | 2 |
| Epic | 2% | 145% | 3 |

- The first kill of each machine type gives its signature piece. After that a Sower drops gear 45% of the time, a Fanear 50% and a Scrap-Hound 55%. Each broken part adds 15 points and improves the quality odds.
- A Bellow-Bull drops two pieces, never common.
- A piece has the level of the machine it came from, whoever claims it. So a level 5 pack drops level 5 gear for a level 3 and a level 9 alike.
- Each item level adds 7% to base stats. A piece needs a character level two below its item level.
- Jobs 1, 2 and 6 pay an uncommon piece, and jobs 4 and 5 a rare one. The reward favors the armor slot where the best piece you own, worn or in the bag, is weakest, so undressing before the hand-in changes nothing. The repeatable hunt pays shards and XP only.
- A full bag blocks the claim or hand-in, so nothing is lost. A Bellow-Bull waits up to two minutes for somebody with a full bag, and the screen says so and counts down.

Shards and salvage come from machines, jobs, scrap piles and unwanted gear. Nell takes them for:

| Service | Effect |
| --- | --- |
| Temper | Takes a piece to the next item level that raises its armor or power, up to 30. The forge and the gear sheet show the level, the numbers before and after, and the whole price before you pay |
| Retune | Rolls new bonus stats for an uncommon or better piece. You see the old and the new set side by side and keep one. On a Rare or Epic piece you can hold one stat for double the price |
| Nell's shelf | Four rolled pieces, one of them for a weapon you carry. The stock changes as you level up and salvage machines |
| Valve commission | Makes one piece of your choosing, Rare or Epic, from Bellow-Bull valves, salvage and shards. See below |
| Recipes | The table above |

Scrapping returns less than a piece costs to buy or temper. The plain weapons given out by the armory scrap for nothing. Travel, housing and dyes are candidates for later shard costs. They are not built.

Armor and power are whole numbers, so some item levels would add nothing to a small piece. One press of Temper passes over those and costs what the passed levels cost together. When no level up to 30 would help, the button says so and takes nothing.

Tempering stays capped at item level 30. The last levels will later depend on late town upgrades. That link is not built.

### Retuning: see both, keep one

The price is paid when Nell rolls, whichever set you keep. Nobody sees a roll without paying for it. The roll is made by the server and saved with the payment, so leaving, losing the connection or a server restart brings back the same two sets.

- Until you choose, the piece cannot be tempered, retuned again or scrapped. It can still be worn, with its old stats. The gear sheet opens on it, and the choice can be made anywhere outside a fight.
- **Holding a stat.** On a piece with two or three bonus stats, one of them can be held before you pay. It stays exactly as it is and the others are rolled. Shards and salvage double.

### Commissions: pieces made from machine parts

Breaking a Bellow-Bull's valve in the fight cuts it loose. Everyone who earns loot from that Bull also gets one Bull valve for each valve that was broken, two at most. A card at the kill names the part, how many you have and what it is for. Valves are a count, not items. They take no bag space and cannot be scrapped by mistake.

At the forge, **Valve commission** stands under Temper in Nell's Workshop. You choose any of the fifteen weapons and armor pieces you are high enough to wear. Before you pay, the page shows the item level, the armor and power at each quality, the odds, what you wear now and the whole price.

| Part | Parts | Salvage | Shards | Result |
| --- | --- | --- | --- | --- |
| Bull valve | 30 | 40 | 120 + 60 for each item level: 300 at character level 1, 1,440 at level 20 | The chosen piece, two item levels above you, so you can wear it at once. 75% Rare, 25% Epic, bonus stats rolled |

- **How the price was set.** Nell's shelf charges the same formula for a random piece, at about 5.25 times the base for the same mix of Rare and Epic. A commission charges 6 times, so choosing costs a small premium in shards. The valves are the real price. Thirty valves are 15 Bulls with both valves broken, or 30 with one. At the ten Bulls an evening assumed below, that is one and a half to three evenings.
- **No profit loop.** The best result scraps for 216 shards and 2 salvage. That is less than half of what it cost at every level.
- **Spent once.** The parts, the payment and the new piece are one database transaction with a receipt and an audit row. The save refuses any other action that adds or removes parts.
- **More machines later.** A part is one row in `CalyxCommission.cpp` (the machine, which of its parts count, the names) and a commission is another (the part, how many, the price, the odds).

Every change to shards or salvage is written to the save's `audit_log` with its source and the amounts before and after. `python scripts/shard_report.py <save>` adds them up by source and by character level.

### Town projects

The town board stands beside the lane in Sunreach. It shows one thing the settlement wants to build, its bill, how much has been given, and everyone who gave. Any Seeker can give shards, salvage or Sunleaf there, in any amount up to what is still needed. The world shares one tally, and it survives a restart.

| Project | Bill | What changes | Unlocks |
| --- | --- | --- | --- |
| Lanterns over the lane | 4,500 shards, 150 salvage and 60 Sunleaf | Strings of lit lanterns hang over the lane from the west gate to the cart yard | Kettle of Salve at Nell's forge |

- A gift leaves the giver and reaches the board in one database transaction, with a receipt and an audit row. A repeated press counts once. If a friend pays the last of something first, the late gift stays with its owner.
- A finished project takes nothing more.
- Town projects unlock recipes and stay cheap. They never sell raw power and never lock anything a solo player needs for the story.

**How the bill was set.** In the rules simulation a Bellow-Bull pays about 142 shards and 3.7 salvage per player, and the smaller machines 32 to 51 shards and 1.8 salvage. If one evening means ten Bulls and twenty smaller machines each, a player earns roughly 2,200 shards and 70 salvage. Giving a third of that, three friends finish in about two evenings, two in about three, and one alone in about six. The evening is an assumption; replace it with a `shard_report.py` table from real play before pricing the next project. Sixty Sunleaf is two full bags.

### Still to build

The longer-term plan centers on cooperative specialization and direct trading among the 20 friends. The four skills exist and level up. The wider materials, forged weapons, cooking, the shared vault and trading below are planned for Part 10.

### 4 Tight Professions (Lv 1–20)
1. **Salvaging (Gathering):** Harvest machine wrecks, ore veins, and Old-World scrap piles for **Metal Shards, Alloys, Lenses, and Power Cores**.
2. **Foraging (Gathering):** Pick wild medicinal herbs, frost-berries, and fire-blossoms across the 4 biomes.
3. **Relic-Forging (Crafting):** Craft & upgrade all 5 weapon archetypes, 3 armor weights, and **Mod Coils** using salvaged machine parts (highest-tier blueprints unlocked by clearing Forge-Vaults & upgrading Sunreach!).
4. **Brewing & Campfire Cooking (Crafting):** Craft Healing Draughts, Elemental Resist Tonics, and **Shareable Party Feast Platters** (set down a campfire meal before a boss pull for +10% HP/Stamina!).

### Loot & Trading Rules
- **Personal Instanced Loot Drops** (no loot ninja drama!) with rarity tiers: **Common (White) → Uncommon (Green) → Rare (Blue) → Epic (Purple)**.
- **Shared Sunreach Guild Vault:** 1–3 tabs (expanded via Town Upgrades) with an activity log so friends can drop spare cores, herbs, coils, and crafted gear for each other.
- **Direct Player-to-Player Trade:** Simple two-step confirm window backed by a single **SQLite ACID transaction** (impossible to dupe).
- **Primary Currency:** **Metal Shards** (earned from quests, bounties, and scrapping spare gear; sunk into crafting, tempering, retuning, Nell's shelf and town projects).

---

## 7. PvP & Death Rules

- **PvP:** Pure PvE co-op in the open world and dungeons — **zero griefing**. In Sunreach, players can issue **opt-in 1v1 Duels** or step into the **Sparring Arena Ring** for friendly 1v1 / 2v2 / free-for-all practice (auto-heals to 100% when someone hits 1 HP).
- **Death Penalty (Forgiving & Zero Rage-Quit):**
  - In Redrock Foundry, standing teammates have up to **20 seconds** to help a downed Seeker. Move within 2.4 m, keep a clear line of sight and press **F**. After three uninterrupted seconds, the Seeker stands up at 45 HP with three seconds of protection. Taking damage, dodging or pressing **F** cancels the rescue. Reviving someone who damaged the Bull earns personal salvage, even if the helper landed no hits.
  - A full wipe shortens the downed timer to four seconds. The Bull returns to full health with fresh valves, and Seekers return to the sheltered arrival point. Start a rescue within an active Mender’s Beacon to halve the time to 1.5 seconds. If the Beacon still covers the rescue when it finishes, the revived player returns with 15 extra HP.
  - In the rest of the valley a defeated Seeker wakes in Sunreach after a moment, with three seconds of protection. The plan is to wake at the **nearest restored Relay** once more of them stand.
  - Dying costs nothing. There is no repair fee, and you never lose gear, loot or experience.
