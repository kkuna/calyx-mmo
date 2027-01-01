# 04 — Master Build Plan (14 Playable Parts)

> **Build Philosophy** · Every part ends with a concrete, playable desktop verification gate in `unreal/Calyx/Calyx.uproject` before the next part begins. Local development always stays runnable on one PC without external accounts, remote servers, or extra hardware.
>
> **Craft Standard** · Bake the lighting, game feel, UX, audio, and performance rules from [05-craft-visuals-and-game-feel.md](./05-craft-visuals-and-game-feel.md) directly into each part as we build it.
>
> **Current status** · The [main Unreal project](../unreal/README.md) supports local character selection and guest play in the Emerald Reach. Its shared ground, three beacons, workshop, loom and Training Automaton are playable. Parts 1–5 have passed their local gameplay checks, including a shared fight in Redrock Foundry. Part 5’s hosted check still requires a packaged dedicated server and a second PC. Part 6 saves loot, gear, appearance and progress on this PC. Part 7 adds desktop controls, display settings and a combat HUD. Part 8 adds the five weapon roles and the camp armory. Local four- and five-player groups defeated the Bull. Hosted accounts, a second PC and live desktop verification are still ahead. The paused [Three.js reference](../README.md#threejs-reference) stays available for comparisons. See the [migration notes](08-unreal-migration.md) for verified scope.
>
> **Delivery order** · Verify the player route, movement, identity and gear (Part 1), social play and return after a drop (Part 2), then the two weapon kits and their effects (Part 3). Finish machine behavior and part breaking (Part 4). Prove a packaged multiplayer build on a second PC before testing private hosting (Part 5). Preserve the remaining order through accounts, visible gear, group play and world expansion.
>
> **Desktop Keybinds** · Keep consistent bindings with zero conflicts across all parts — `E` jumps, `F` performs contextual interactions (loot, mantle claim/toggle, NPC talk, gathering, Relay activation, dungeon entry), `5` triggers the quick consumable, and `C` opens the character sheet outside the workshop or contextual loom fitting nearby.

---

```mermaid
flowchart LR
    P1["Phase 1 — Foundation & Feel<br/>Parts 1–3"] --> P2["Phase 2 — Horizon Combat & Persistence<br/>Parts 4–7"]
    P2 --> P3["Phase 3 — WoW-Lite World & Systems<br/>Parts 8–11"]
    P3 --> P4["Phase 4 — Dungeons, Endgame & Launch<br/>Parts 12–14"]
```

---

## Phase 1 — Core Foundation & Movement Feel (Parts 1–3)

### Part 1 — The Emerald Reach, Seeker and third-person camera
- **Status** · The connected route passed 29 waypoints with a loom preview, cancel, equip and all three beacons. The moving Seeker, terrain, workshop, Reedbinder, distant woods and waterfalls run in Unreal. The reversal test measured a maximum foot jump of 6.9 cm across 1,603 samples. Inspect cosmetic variations with the loom camera.
- **Goal** · Replace the flat trial floor with shared terrain collision, preserve the working Scrap-Hound patch, and recover the full walkable Emerald Reach clearing, character identity, Reedbinder, and loom fitting.
- **Scope**
  - **Shared terrain** · Keep the full ground surface and solids present on the client and headless server. The original 21 m circular fight boundary has been replaced by the 48.5 m valley rim. Check both workshop steps and the relay crossing whenever the collision mesh changes.
  - **Emerald Reach Layout** · Recover the lush creek and stepping-stone ford, terraced relay outcrop, climbable aqueduct ruins, weaver's workshop, natural vegetation, and distant ridges, matching the [visual direction](01-vision-world-and-zones.md#5-visual-direction) at normal play distance.
  - **Seeker Identity and Grounded Motion** · Preserve the inherited UE Seeker rig, lighting, foot locks, and torso motion while restoring browser-reference trait variety — facial proportions, complexion, eyes, freckles, markings, hair, and cloth palette. Inspect front, side, and back walk, jog, and sprint motion with surface footsteps and dust only where terrain or outfits change.
  - **Exploration and Loom Fitting** · Recover the local replayable three-beacon relay trail (independent of future quest saves), the peaceful creek **Reedbinder** from the [bestiary](01-vision-world-and-zones.md#4-machine-bestiary), and workshop loom fitting (`C` nearby). Turn the Seeker to inspect the reed crown and copper spool guards. Wear or cancel, then move and dodge to check that the confirmed outfit follows the body.
- **Playable Exit Gate** · Launch `unreal/Calyx/Calyx.uproject` locally. Walk, jog, sprint, jump (`E`), and dodge across the sloped creek, ford, stairs, and workshop without snagging or camera clipping while the existing Scrap-Hound stays grounded on its flat patch. Wake all three relay beacons, observe the Reedbinder pause and resume work, inspect distinct Seeker traits, and fit both loom pieces cleanly at 60+ FPS.

### Part 2 — Unreal Multiplayer Sync, Prediction, Interpolation & Chat
- **Status** · Three local clients passed chat, duplicate names, mute and a brief disconnect at 100 ms simulated round-trip delay. All 20 contributed, claimed and equipped a mantle during a separate [local hunt](07-platform-and-hosting.md#evidence-so-far). A separate two-client check restored the outfit and personal loot rights after a mid-fight drop.
- **Goal** · Up to 20 desktop clients share one authoritative Unreal server smoothly under latency with stable reconnect ownership, readable identity, and chat.
- **Scope**
  - **Authoritative Local Server Sync** · Keep one headless Unreal server for up to 20 players using `UCharacterMovementComponent` prediction, server reconciliation, and remote interpolation under simulated network lag and packet loss. Fix the 20-client claim reliability gap observed in the archived trial.
  - **Stable Identity and Reconnect Ownership** · Use stable server-assigned guest identities separate from display names (adding numeric suffixes to duplicates). Hold a player's seat, combat state, appearance, and encounter participation/claim entitlements for 12 seconds across brief disconnects so rejoins restore state without duplicate characters.
  - **Social UI and Reset** · Show visible connection states (connecting, online, reconnecting, disconnected), overhead nameplates (toggleable with `H`, hidden offscreen or behind terrain), deterministic guest traits, server-validated workshop loom outfits, a **Players** roster with session-local mute, and server-backed **Reset Trail**.
  - **Desktop Chat** · Add a translucent chat box supporting `/say` (world-wide) and `/party` with single-line sanitization, rate limiting, and bounded history. Invited party members speak to their private group. Other guests can share a channel with a matching nonempty open tag, ignoring case.
- **Playable Exit Gate** · Connect 3 desktop clients to one local Unreal server under simulated 100 ms round-trip latency. Sprint and dodge smoothly, exchange `/say` and `/party` messages, mute a peer, wear loom pieces, trigger Reset Trail, and survive a brief disconnect and reconnect with combat state, outfit, and encounter entitlements intact. Confirm 20/20 claim agreement and steady ticks in a targeted local rerun.

### Part 3 — Core Combat Engine, Weapon Swap, Melee Arcs, Bow Aim & Dodge i-Frames
- **Status** · The shield, bow, spear, eight skills, hit feedback and training target are implemented in the main Unreal project. A two-client test covers the combo, guard, shield charge, ally protection, dodge, bow draw and elements. The rendered check measured a 1.86 m Shock Lunge with one impact.
- **Goal** · Recover the complete two-weapon, eight-skill combat kit, shared Training Automaton outcomes, and usable combat HUD driven by shared data definitions.
- **Scope**
  - **Data-Driven Weapon Kits** · Keep the shared rules from `weapons.json` in [versioned native tables](../unreal/Calyx/Config/Weapons.json) for **2 contrasting weapons** — **Arc-Spear & Kinetic Shield** (3-hit thrust combo, RMB kinetic block building charge, *Shock Lunge*, *Pulse Taunt* with brief shield, charge-powered *Arc Slam* applying exposed/stagger, and *Aegis Dome* allied damage protection) and **Hunter Bow** (RMB aim zoom, draw scaling, weakpoint crit bonus, *Fire Arrow* with burn DoT, *Frost Arrow* applying exposure/chill, *Tearblast Shot* delayed sonic blast and stagger, and *Volley Rain*).
  - **Combat Feel and Sync** · Verify stamina consumption and regen, `Q` weapon swaps with visible hand-to-back stowing and shield/quiver accessories on all clients, 180 ms input buffering, dodge recovery canceling, and server-tracked dodge i-frames.
  - **Training Automaton and Usable Combat UI** · Test an active shared **Training Automaton** (replacing the pilot-only post) with a crown weakpoint, telegraphed radial hazard pulse, and nonlethal player recovery. Ship usable Part 3 combat UI alongside the systems — health and stamina bars, skill cooldowns, reticle hit markers, server-confirmed floating damage numbers (distinct crits, blocks, and misses), and offscreen damage bearing cues — with a visual polish pass scheduled for Part 7.
- **Playable Exit Gate** · Across 2 desktop clients on one local server, swap visibly between Spear with Shield and Bow, chain combos, block to empower Arc Slam, shield an ally inside Aegis Dome, trigger Frost exposure and delayed Tearblast, dodge-roll through the Training Automaton's radial pulse, and verify synchronized animations, projectiles, cooldowns, and single-event damage numbers.

---

## Phase 2 — Signature Horizon Combat & Persistence (Parts 4–7)

### Part 4 — First Machines, NavMesh AI, Weakpoints & Elemental Reactions
- **Status** · The Hound hunt passed with twenty local clients. The two-player machine test confirmed an exact single-fan break, a late join, the remaining lunge, an interrupted Sower charge, one fuel blast from two Fire Arrows and four salvage per player. Navigation passed 12 of 12 checks.
- **Goal** · Deliver signature *Horizon*-style hunts with Unreal Navigation AI on sloped terrain, elemental reactions, and replicated behavioral part breaking.
- **Scope**
  - **Slope-Safe NavMesh AI** · Move machine locomotion onto server-authoritative Unreal Navigation Mesh (`Graze/Patrol → Alert/Chase → Attack/Telegraph → Stagger/Stunned → Leash → Dead/Respawn`) so encounters traverse sloped terrain cleanly.
  - **Three Valley Machines** · Keep the **Scrap-Hound** (snapping the jaw spring shortens reach and removes the second swipe) and add the **Fanear** (tearing off a fan stops the focused pulse while leaving the close lunge) and **Sower** herd (removing the plow stops the charge and triggers retreat, exposing the fuel canister) from data-driven machine tables matching the [bestiary](01-vision-world-and-zones.md#4-machine-bestiary). Include the signal receiver as a separate breakable component if the [story proposal](06-story-and-quests-draft.md) is approved.
  - **Weakpoints, Elements, and Part Breaking** · Implement server-authoritative weakpoint colliders (1.75×–2.0× crit), **Fire / Shock / Frost** elemental buildup and reactions (Fire + Blaze Canister = AoE explosion, Shock = 3–4 s stun, Frost = Brittle +50% weapon damage), once-only bonus salvage per detached part bound to stable guest identity, matching visual and hit volumes, and accurate late-join replication of damaged state without replaying detachment.
  - **Enemy Nameplates** · Show level, health, alert state, status icons, and damaged-part feedback, fading at range, hiding behind terrain, and prioritizing the active target.
- **Playable Exit Gate** · Identify Scrap-Hound, Fanear, and Sower from a distance with the HUD off. Across 2 desktop clients, verify the Scrap-Hound loses its second swipe and reach on jaw break, knock off a Fanear fan to stop its focused pulse while dodging the remaining lunge, and strip a Sower plow to watch it retreat and ignite the exposed canister. Confirm once-only salvage, matching late-join damage state, and clean target-bar clearing on death.

### Part 5 — First Mini-Boss Encounter with Telegraphs & Party Scaling
- **Status** · A standalone Windows client runs locally. Three connected guests passed invitations, private chat, a return after a drop, a founder leaving and disbanding. A connected Seeker made a round trip through the terrace passage with both fitted pieces and all three relay lights. Solo and three-player fights passed, including a mid-fight join, a shared pressure ring, a successful revive and individual rewards. A wipe restored the Seeker at the gate and reset the Bull. In a separate [local stress check](../unreal/README.md#local-twenty-player-check), 20 simulated clients connected, defeated one scaled Bull and claimed all 20 personal rewards. The packaged dedicated server and remote 20-player check remain open.
- **Goal** · Prove a 1–20 player group boss encounter locally and then validate a packaged dedicated server on an external host and weaker PC before hosting persistence.
- **Scope**
  - **Telegraphs and Alpha Bellow-Bull** · Build standardized ground telegraphs (Red Circle smash, Red Cone sweep, Red Line charge or laser, Gold Stack/Soak ring) driven by server cast timestamps. Implement the **Alpha Bellow-Bull** with two breakable pressure valves and smooth 1–20 player HP/damage scaling (breaking a valve opens a safe side, and removing both disables the vapor sweep and forces ramming).
  - **Party Basics, Basic Threat, and Safe Respawn** · Add `/invite`, accept/decline, shared party frames, 20-second downed revive window, basic boss threat targeting (full threat tuning follows in Part 8), a temporary safe respawn point for wipe recovery, and a shared boss bar with phase and cast timer.
  - **Local Dev Check (Unblocked)** · Verify the full Alpha Bellow-Bull solo and 3–4 client party fight locally on one PC using the local editor/server workflow. Local development of Parts 6+ continues without waiting on remote hosting or extra hardware.
  - **Hosted Packaged Gate (Required Before External Hosting)** · Build the standalone Unreal dedicated server (`CalyxServer.Target.cs` via a UE 5.9 engine source build) and packaged desktop client (`Calyx` Win64). Combine a second, less powerful PC with scripted clients to reach **20 active players attacking the same boss** over a real network ([hosting criteria](07-platform-and-hosting.md)). Measure client p99 frame time, server tick duration, movement corrections, outbound traffic, and memory, then lock the target server tick rate (reconciling the current 60 Hz UE config against the 20–30 Hz budget) and hardware budget from those numbers.
- **Playable Exit Gate** · First pass the solo and 3–4 client Alpha Bellow-Bull fight locally (dodge sweep, break valve, revive ally on safe side, recover from wipe). Before opening any hosted friend server, run the packaged 20-player boss test with the weaker second PC and record passing tick, p99, traffic, correction, and memory measurements.

### Part 6 — Accounts, Character Creation, Persistence & Equipment
- **Status** · Local profiles work on this PC. A connected Seeker defeated a Scrap-Hound, equipped the mantle and kept the rewards through a server restart. Two saved Seekers passed the [multiplayer check](07-platform-and-hosting.md#local-character-saves), including a test grant of boss gear, a socketed coil and an observer who joined after the restart. The same Fire Arrow weak hit on a training target dealt 68 damage before equipping the upgrades, 78 after equipping them and 91 with the coil. A late observer saw the visor appear and disappear. A separate 20-player fight verified each saved character’s own equipment, mastery and reward receipt after shutdown. A recovery drill verified a new checkpoint on exit while still signed in. The current profiles use numbered local slots. Hosted sign-in, complete outfit checks in motion and the remote playtest are still open.
- **Goal** · Deliver durable accounts, character creation, mastery, progression, and visible modular equipment backed by server-owned persistence.
- **Scope**
  - **Persistence and Small Sunreach Camp** · Build server-owned SQLite (WAL mode) persistence (`accounts`, `sessions`, `characters`, `weapon_mastery`, `professions`, UUID `items`, `audit_log`) with Lane A 30-second periodic checkpoints and Lane B immediate `BEGIN IMMEDIATE` ACID transactions. Place a small usable **Sunreach Camp** in the valley (styling station, basic stash/forge anchor, safe respawn) to support Parts 6–10 ahead of the full Part 11 hub.
  - **User Accounts** · Support Discord sign-in, allowlist checks, session expiry, logout, and a return-to-character screen for hosted play while keeping local dev accounts runnable offline/localhost with isolated saves and recoverable sign-in errors.
  - **Create a Seeker** · On first sign-in, reserve a unique valid name and preview the rotating 3D Seeker with build, complexion, facial proportions, eyes, freckles, hair, markings, and cloth dye choices. Save appearance independently of equipment and allow cosmetic updates at the Sunreach styling station.
  - **Progression, Gear, and Mastery** · Add personal instanced loot drops (rarity beams on wrecks, claimed with `F`), Inventory grid, Equipment paperdoll (2 weapons and 5 armor slots with **Light / Medium / Heavy** armor weights), **Mod Coil socketing** (1–3 sockets restricted to weapons and chest armor), **Weapon Mastery** progression (Levels 1–20 unlocking skills and passives), XP and Level 1–20 stat curve, consumable quick-slot (`5`), and Metal Shards.
  - **Modular Visible Equipment** · Implement [piece-by-piece equipment](02-gameplay-systems.md#equipment-on-the-character) on the shared UE skeleton ([rendering equipment](03-technical-architecture.md#rendering-equipment)) with at least two visibly distinct designs per armor slot. Support rotatable preview (`C` outside workshop), stat comparison, requirement checks, full bags, consumable stacks, level-up feedback, and clean rollback on cancelled previews or failed server equips leaving both local and remote views intact.
  - **Outfit Check** · Mix headgear, chest, gloves, legs, and cloak or charm across sets one piece at a time. Confirm a second player and a late joiner see every change, weapon swap, hair restoration, hidden helmet, dye, and covered layer while running, aiming, and rolling across builds and the lowest graphics preset.
- **Playable Exit Gate** · Create two differently styled Seekers on two accounts, test duplicate name rejection, earn XP and weapon mastery, equip a boss drop, socket a Mod Coil into a weapon or chest piece, and verify cancelled preview rollback. Confirm both clients see the updated silhouette and combat reflects the stats. Log out, restart the server, and resume both accounts with appearance, gear, mastery, XP, shards, and checkpoint intact.

### Part 7 — Complete Desktop HUD & UX Polish
- **Status** · The game menu, combat HUD, saved keybindings and settings are implemented. [Desktop checks](../unreal/README.md) verified sprint and aim cancellation, click to resume, chat isolation, a saved key change and three display modes with simulated rollback. A 15-second display confirmation expired while the game was inactive. The cursor stayed free and the audio remained suspended until the resume click. A [15-minute offscreen test](07-platform-and-hosting.md#evidence-so-far) completed 97 cycles at reduced graphics. Real monitor switching, live Alt+Tab, audible output and full-quality frame times remain to be verified.
- **Goal** · Polish the desktop HUD into a clean, clutter-free interface with dependable display modes, focus behavior, and saved player settings.
- **Scope**
  - **Native Desktop HUD Pass** · Build on the existing Slate UI module (treating CommonUI as an optional future adoption choice rather than a requirement) to polish the 4-slot weapon hotbar with swap indicator and cooldown sweeps, consumable slot (`5`), HP/Stamina/XP bars, top-center Boss Bar with elemental icons, top-left Party Frames, top-right Circular Minimap with player/party/objective markers, Inventory/Equipment stat-comparison tooltips, and combat log.
  - **Character Sheet and Saved Settings** · Add the Character sheet (`C` outside workshop) with rotatable 3D outfit preview, derived stats, weapon mastery, level-up notices, and loot notices. Persist UI scale, audio volumes, remappable keybinds, mouse sensitivity, reduced camera shake, and toggles for nameplates and floating numbers.
  - **Display Modes and Focus Handling** · Implement Windowed, Borderless Fullscreen, and Exclusive Fullscreen modes, resolution controls, all **four graphics presets** from [05-craft-visuals-and-game-feel.md](./05-craft-visuals-and-game-feel.md), clean cursor capture/release for menus and chat, and safe focus-loss handling ([focused play](02-gameplay-systems.md#focused-play-and-fullscreen-part-7) — `Alt+Tab` clears held inputs, halts movement commands, releases the cursor, and suspends audio while keeping the live connection active until the player clicks to resume).
- **Playable Exit Gate** · Play a 15-minute desktop loop through login, character load, combat, menus, settings, and logout with zero debug clutter. Cycle all four graphics presets, switch display modes, `Alt+Tab` while sprinting, open chat and character sheet (`C`), and confirm zero stuck keys, clean audio suspend/resume, and smooth 60+ FPS with HUD open or hidden.

---

## Phase 3 — The WoW-Lite World & Social Loop (Parts 8–11)

### Part 8 — All 5 Weapon Archetypes, Threat/Aggro & Healing/Support
- **Status** · The [local group checks](07-platform-and-hosting.md#mixed-weapon-groups) passed with four and five Seekers. A separate armory test exercised all ten weapon pairs and restored an upgraded save. Mixed-role balance across larger groups and different PCs still needs playtesting.
- **Goal** · Complete the full 5-weapon role roster and server threat tuning so any 3–20 friends can form balanced parties without creating alternate characters.
- **Scope**
  - **Five weapon kits** · The Arc-Spear and Hunter Bow now share the [native catalogue](../unreal/Calyx/Config/Weapons.json) with the [Shock-Maul, Pulse Staff and Mender’s Staff](../unreal/design/implements.md). A saved Seeker can choose two at the Sunreach loom. Skills 1–3 start unlocked. Skill 4 opens at 120 XP in its weapon.
  - **Threat and support** · The server tracks damage, guards, taunts and effective healing. A Vanguard can turn the Bull’s attack away from allies. A Mender can earn a personal share through healing, clear a burn, mark weakpoints and help someone finish a rescue. The [gameplay guide](02-gameplay-systems.md#2-weapon-driven-role-system-swap-roles-anytime) describes eligibility.
- **Playable Exit Gate** · Run a 4-client boss fight with Vanguard (Spear + Shield), Bruiser (using all 4 abilities including Whirlwind Surge), Bow, and Mender. Confirm the tank holds aggro and turns cone attacks away while the Mender deploys healing circles, cleanses Burn, and marks weakpoints. Include a fifth player with a Pulse Staff or a second encounter that exercises Blaze Bomb, Shock Tether, Cryo Nova and Overload Beam.

### Part 9 — Quest Engine (Solo & Party), Bounty Board & Relay Towers
- **Status** · The [Sunreach jobs](../unreal/Calyx/Config/Jobs.json) connect Nell's cart to a Fanear, personal Sower salvage and a Bellow-Bull hunt in Redrock. The Lodge offers a repeatable Scrap-Hound bounty. Saved Seekers have a journal, a map and a [ford relay](../unreal/design/signal.md) with individual travel unlocks. The rest of the level 1–20 campaign, further routes and full party and restart verification remain open.
- **Goal** · Deliver simple, reliable solo and party-shared quest progression from Level 1 to 20 that respects late starters and server-wide world changes.
- **Scope**
  - **Data-Driven Quest Engine** · Build a lightweight quest system (UE DataTables / JSON definitions) supporting `kill`, `break_part`, `collect`, `interact`, `reach_zone`, `activate_relay`, and `clear_vault` across Levels 1–20 with nearby **party-shared progress** and overhead `!` / `?` NPC markers. Keep the [story and quests draft](06-story-and-quests-draft.md) marked as a proposal until its details are approved.
  - **Journal, Bounties, and Solo-Safe Progress** · Add the Quest tracker HUD, Journal (`J`), concise NPC dialogue panel, and **Hunter's Lodge Bounty Board** at Sunreach Camp. Support prerequisites, accept/decline, pin/unpin, abandon/retry, ready-to-turn-in state, reward preview, and completed history. Save objective progress per character and commit turn-in, rewards, and next-quest unlock in one immediate SQLite transaction keyed by character, quest, and run. Keep the opening hunt short and preserve **late-arrival objectives** so friends joining after a server-wide milestone still complete their own objectives.
  - **Relay Towers and Living Routines** · Implement **Relay Tower** interaction (`F`) separating **personal Relay discoveries** (unfogging your own World Map `M` and Fast Travel unlock) from **world restoration**. Add simple ordinary-life salvage cart and patrol routines along valley routes between scheduled events.
- **Playable Exit Gate** · Accept a story quest and a bounty, reconnect halfway through, continue with a friend, activate a Relay Tower, and follow or assist a road cart patrol. Confirm nearby party credit, personal map/travel unlock for a late visitor at an already restored Relay, individual turn-ins, single reward grants per completion, and persistence across a server restart.

### Part 10 — Gathering, Crafting, Shared Guild Vault, ACID Trade & Town Upgrades
- **Status** · Planned.
- **Goal** · Deliver the cooperative gathering, crafting, trading, and server-wide town-upgrade systems at Sunreach Camp.
- **Scope**
  - **Professions** · Add **Salvaging & Foraging** interactive world nodes (`F`) with respawn timers and profession XP (Levels 1–20), plus **Relic-Forging** (weapons, armor, Mod Coils) and **Brewing & Campfire Cooking** (healing draughts, elemental tonics, and deployable **Party Campfire Feasts**).
  - **Guild Vault and ACID Trade** · Add the **Shared Sunreach Guild Vault** (1–3 expandable tabs with activity log) and **Direct P2P Trade** (two-step confirmation committed inside one SQLite `BEGIN IMMEDIATE` ACID transaction).
  - **Town Upgrade Pipeline (Dev Fixture Verification)** · Build the **Server-Wide Sunreach Town Upgrade** system (Tiers 1 → 2 → 3) tracking shared contributions, Vault tab unlocks, crafting tier unlocks, and replicated town visuals. Verify the Tier 1 → Tier 2 transaction and visual swap in Part 10 using a **development fixture** for the Forge-Vault Alpha Core (the real Core drops in Part 12).
- **Playable Exit Gate** · Gather salvage and herbs (`F`), craft a weapon and consumable (`5`), trade an item between 2 clients (including a mid-trade disconnect test with zero duplication), deposit into the Guild Vault, and trigger the Tier 1 → Tier 2 upgrade cleanly via the development fixture.

### Part 11 — Sunreach, Zones 1 & 2, Editor World Tools & Dynamic Valley Events
- **Status** · Planned.
- **Goal** · Build the full Sunreach Outpost and first two zones ready for Alpha Playtest #1 with friends.
- **Scope**
  - **Unreal Editor World Authoring** · Establish data layers, spawner actors, and lightweight admin debug commands to author and version NPCs, machine spawners, gathering nodes, ruins, and landmarks cleanly.
  - **Sunreach Outpost and Zones 1–2** · Replace the Part 6 camp stub with the full **Sunreach Outpost**, **Zone 1 (*The Emerald Reach*, Lv 1–6)**, and **Zone 2 (*Redrock Ruins*, Lv 6–12)** featuring distinct palettes, landmarks, ordinary road cart/patrol routines, local inhabitants (*Reedbinder, Fanear, Sower, Scrap-Hound, Bellow-Bull, Veil Lynx, Raiders*), Acts I–III of the Main Story (per the approved story spec), and Relay Towers 1–2. Collect real salvage and Relay 1–2 contributions toward Sunreach Tier 2 (completed once the Forge-Vault Alpha Core arrives in Part 12).
  - **Dynamic Valley Event Scheduler** · Run occasional valley-wide events (~25 minutes) with sky-flares and map markers (*Orbital Supply Pod*, *Corrupted Herd Stampede*) while keeping ordinary road routines and town services running between events.
- **Playable Exit Gate** · Run **Alpha Playtest #1** with 5–20 friends. Explore Sunreach and Zones 1–2, quest from Level 1 to 12, restore Relays 1–2, bank salvage toward Sunreach Tier 2, and converge on dynamic valley events together.

---

## Phase 4 — Dungeons, Endgame & Launch Night (Parts 12–14)

### Part 12 — Instanced Dungeons, Forge-Vault Alpha & Town Sparring Duels
- **Status** · Planned.
- **Goal** · Add party-isolated 3–5 player dungeons on the shared server, unlock real Sunreach Tier 2 progression, and add opt-in town sparring.
- **Scope**
  - **Party-Isolated Dungeon Architecture** · Implement reserved, party-isolated dungeon spaces on the **same authoritative Unreal server** (avoiding `ServerTravel`, which moves all connected players) so other friends remain active in the open valley during a dungeon run. Keep any future move to a separate dungeon process explicitly gated on character ownership transfer, reconnect recovery, and a single durable database writer.
  - **Dungeon 1 — Forge-Vault Alpha (3–5p, Lv 10–12)** · Build the sleek geometric cyan/obsidian underground machine factory, laser corridors, assembly-line encounter, and the **Forge-Warden** boss dropping Rare gear and the **Forge-Vault Alpha Core**. Keep story clues accessible outside the dungeon so solo players never hit a wall. Turning in the Core alongside Relays 1–2 and salvage earns the real **Sunreach Tier 2** upgrade.
  - **Opt-In Town Duels & Sunreach Sparring Ring** · Add 1v1 and 2v2 friendly PvP inside the Sparring Ring stopping at 1 HP with automatic full heal.
- **Playable Exit Gate** · Form a 3–5 friend party, enter Forge-Vault Alpha (`F`) while another player stays active outside in Redrock Ruins, defeat the Forge-Warden, loot the Forge-Vault Alpha Core, return to Sunreach to earn the real Tier 2 town upgrade, and complete a Sparring Ring duel.

### Part 13 — Zones 3 & 4, Cradle Bunker 09 & The 8–20 Player Apex Titan Raid
- **Status** · Planned.
- **Goal** · Complete the Level 1–20 solo-or-shared story arc, earn Sunreach Tier 3 from Relays 3–4 and Bunker 09, and add Aegis-Zero as the optional Epic raid encounter.
- **Scope**
  - **Zone 3 (*Frostveil Ridge*, Lv 12–17)** · Build the alpine snowfields, frozen Titan ridge silhouette, *Icebreakers*, *Storm-Gulls*, Relay Tower 3, and **Acts IV–V** of the Main Story (retaining proposal status on [06-story-and-quests-draft.md](06-story-and-quests-draft.md) until approved). Add **Dungeon 2 — Cradle Bunker 09 (5p)** with Old-World lore holograms and the **Sentinel Prime** boss dropping the **Cradle Bunker 09 Core** while keeping story clues readable outside for solo players.
  - **Zone 4 (*The Signal Crater*, Lv 17–20) and Tier 3 Unlock** · Build the scorched obsidian crater, Relay Tower 4, and **Act VI** culminating in a **solo-or-shared transmitter finale** that late starters can also clear independently. Turning in Relays 3–4, the Cradle Bunker 09 Core, and salvage unlocks **Sunreach Tier 3** ahead of the raid.
  - **Optional Endgame Raid — Aegis-Zero (8–20p)** · Build **Aegis-Zero, the Apex Titan** as a separate optional group encounter with breakable pylons, laser sweeps, group soak rings, and Epic loot rewards.
- **Playable Exit Gate** · Complete the Level 1–20 main story arc solo and with a late-starting friend without entering a raid, earn Sunreach Tier 3 from Relays 3–4 and Cradle Bunker 09, and separately clear the optional 8–20 player Aegis-Zero raid for Epic rewards.

### Part 14 — Audio/Feel Polish, 20-Client Soak Test & Production Server Launch
- **Status** · Planned.
- **Goal** · Harden audio, long-run server stability, tested backups, Unreal telemetry, and desktop distribution for Launch Night with 20 friends.
- **Scope**
  - **Audio and Feel Polish** · Finish ambient biome soundscapes (wind, birds, creek, pine creaks above ground, low metallic hum in Forge-Vaults) and spatial combat SFX polish (bow twang, weakpoint ping, elemental bursts, dodge whoosh, voice limiting).
  - **Sustained 20-Client Soak Test** · Run a multi-hour 20-client headless soak test combining active boss combat with background zone AI and road routines, confirming stable tick duration within the Part 5 budget, flat memory usage, and zero SQLite lock stalls.
  - **Production Server, Monitoring, and Verified Backups** · Deploy the Linux dedicated server (European VPS sized from measured Part 5 and Part 14 data) with Discord OAuth2 allowlist, Unreal-compatible operational telemetry and health monitoring, crash restart supervision, a repeatable desktop client patch workflow, and automated 6-hour SQLite backups. Define the maximum recovery point window (up to 6 hours between scheduled snapshots plus clean shutdown flushes) and test a full restore directly from a backup snapshot.
- **Playable Exit Gate** · Share the packaged desktop client and server address with all 20 friends in Discord, sign in cleanly, run Launch Night with live telemetry healthy, and verify restoring a real 6-hour backup snapshot recovers characters and world state to the expected checkpoint.
