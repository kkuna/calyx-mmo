# 04 — Master Build Plan (14 Playable Parts)

> **Build Philosophy:** Never disappear into "architecture darkness" for months. Every single part below ends with a **concrete, playable browser verification gate** you can open in Chrome/Firefox and test immediately before starting the next part.
>
> **Craft Standard:** Bake the lighting, game-feel, UX, audio, and performance rules from [05-craft-visuals-and-game-feel.md](./05-craft-visuals-and-game-feel.md) directly into each part as we build it — never treat "game feel" or "frame pacing" as an afterthought.
>
> **Current status** · [The Emerald Reach and local multiplayer](../README.md) passed the desktop browser checks for Parts 1 and 2. Combat begins in Part 3. Accounts and saved gear follow in Part 6, optional fullscreen in Part 7, and quests in Part 9. Each feature gets its first usable interface alongside its underlying system, then a second pass in Part 7.

---

```mermaid
flowchart LR
    P1["Phase 1: Foundation & Feel<br/>Parts 1–3"] --> P2["Phase 2: Horizon Combat & Persistence<br/>Parts 4–7"]
    P2 --> P3["Phase 3: WoW-Lite World & Systems<br/>Parts 8–11"]
    P3 --> P4["Phase 4: Dungeons, Endgame & Launch<br/>Parts 12–14"]
```

---

## Phase 1 — Core Foundation & Movement Feel (Parts 1–3)

### Part 1 — The Emerald Reach, Seeker and third-person camera
- **Status** · Complete.
- Walk, sprint and dodge through a sunlit clearing with a responsive shoulder camera. Use the [five reference views](01-vision-world-and-zones.md#5-visual-direction) to judge the result from normal play distance.
- **Deliverables:**
  - Root workspace setup (`packages/shared`, `apps/client`, `apps/server`) + Vite + TypeScript + Tailwind.
  - A Three.js valley with directional sunlight, atmospheric depth, natural vegetation, weathered ruins, a shallow creek and a layered Seeker outfit. Keep the weapon harness, forearms and boots visible from behind. Use efficient geometry, instancing and distance-based detail.
  - `@dimforge/rapier3d-compat` integrated in `packages/shared` + client `KinematicCharacterController`.
  - Third-person over-the-shoulder **Pointer-Lock Camera** with smooth **wall-collision spring-arm** and `Tab`/`Esc` cursor toggle.
  - A short, replayable trail through three relay beacons for testing traversal. Trail progress lasts for the current run and has no effect on future quest saves.
  - A peaceful Reedbinder at the creek as the first visual test of [machine anatomy and behavior](01-vision-world-and-zones.md#4-machine-bestiary). Approach it from the bank, walk around it and watch it resume work. The first combat encounters come in Part 4.
  - Three travel speeds on a shared rig. Inspect walk, jog and sprint from the front, side and back. Match planted feet to ground travel and trigger each surface sound and dust effect from the same foot contact.
  - A weaver’s workshop with a fitting at the loom. Try on the crown and guards individually and together. Turn, wear, cancel and check both parts while moving and dodging. Saved ownership and item stats arrive in Part 6.
- **Playable Exit Gate:** Run around, jump/slide cleanly off walls and rocks, spin the camera near obstacles without clipping, and hold 60+ FPS in the browser.
- **Verification** · The [run guide](../README.md#verify-the-build) covers both browsers, the headless walk and sprint routes, full camera orbits near obstacles, and a repeatable frame-time test. Record the browser, GPU, resolution and graphics preset with each performance result.

### Part 2 — Colyseus 0.16 Multiplayer Sync, Prediction, Interpolation & Chat
- **Status** · Passed in Chrome and Firefox. The plain URL opens the offline solo clearing. Guests share a local world.
- **Goal** · Multiple desktop browser tabs see and interact with each other cleanly in real time.
- **Deliverables**
  - Localhost Colyseus 0.16 `WorldRoom` (`127.0.0.1`, default port `2567` via `PORT`, up to 20 guests) running a fixed **20 Hz** authoritative simulation and schema patch loop with server-side Rapier3D movement validation consuming up to 3 `60 Hz` input frames per tick.
  - Client-side 60 Hz movement prediction with server reconciliation and replay on material drift, 100 ms snapshot interpolation for remote Seekers, and dev/test `&lag=100` simulated round-trip latency.
  - Floating overhead DOM nameplates (hidden with `H`, offscreen, or behind the camera), deterministic cloth tints, server-checked cosmetic loom outfits (reed crown and spool guards), opt-in guest URLs (`?guest=Name` and optional `&party=Name`, or **Join friends** from solo), and a translucent React/Tailwind chat box (`/say` room-wide and `/party` scoped by matching case-insensitive tag).
  - Opaque server session IDs separate from displayed names (with numeric suffixes for duplicates), connecting/online/reconnecting/disconnected status with a 12-second reconnection window to rejoin without duplicate characters, a **Players** roster with session-local mute controls, and server-backed **Reset Trail**.
- **Playable Exit Gate** · Open 3 desktop browser tabs simultaneously, sprint and dodge around each other smoothly under simulated 100 ms latency, exchange `/say` and `/party` messages, and reconnect without duplicates.
- **Verification** · Three guest sessions passed the movement, chat, mute and reconnect checks in each desktop browser with 100 ms simulated round-trip latency. A separate local load check sustained 20 server updates per second with 20 simulated guests and no input queue resets. See the [run guide](../README.md#verify-the-build).

### Part 3 — Core Combat Engine: Weapon Swap, Melee Arcs, Bow Aim & Dodge i-Frames
- **Goal:** Make pressing buttons feel *genuinely great* (the 3-second Micro Loop!).
- **Deliverables:**
  - Data-driven `content/weapons.json` starting with **2 contrasting weapons**: **Arc-Spear & Kinetic Shield** (melee combo + shield block + 4 skills) and **Hunter Bow** (RMB aim zoom + aimed projectile + elemental arrows + 4 skills).
  - `Q` weapon-swap system, stamina bar, `Space` dodge roll with server-tracked `iFramesUntilTick`.
  - Show a swap on the character. Move the selected weapon from its mount into the correct grip, stow the previous weapon and show its accessories. Verify both views in a second client while walking and rolling.
  - Client visual/audio polish: glowing cyan sword/spear swing arcs, arrow trails, hitstop/screen-shake micro-juice, and a **Training Dummy** in the test clearing showing floating damage numbers.
  - Show immediate reticle hit markers, server-confirmed damage, distinct critical hits, blocks and misses. Add the player's health bar and a directional cue when damage comes from offscreen. Treat a predicted hit and its confirmation as one event.
- **Playable Exit Gate:** Swap seamlessly between Spear+Shield and Bow, draw & shoot arrows with crisp aiming, dodge-roll through test hazards using i-frames, and see synchronized swings/arrows across 2 browser tabs.

---

## Phase 2 — Signature Horizon Combat & Persistence (Parts 4–7)

### Part 4 — First Machines, Recast NavMesh AI, Weakpoints & Elemental Reactions
- **Goal:** Prove the signature *Horizon* combat magic (weakpoints + elemental blasts + part breaking).
- **Deliverables:**
  - `recast-navigation-js` server-side navmesh loading & machine AI state machine (`Graze/Patrol → Aggro → Attack/Telegraph → Stunned → Leash`).
  - First two hostile encounters from `content/machines.json`. A **Fanear** surveys the terrain with paired folding fans. A herd of **Sowers** lays seed in visible rows. Give each a working routine, alert posture, attack cue and damaged state from the [bestiary](01-vision-world-and-zones.md#4-machine-bestiary).
  - Server-authoritative weakpoint hit spheres (2× crit), **Fire / Shock / Frost** elemental buildup meters (Fire + Blaze Canister = AoE explosion; Shock = 4s stun; Frost = Brittle +50% damage), and visual **Part Breaking**.
  - Enemy nameplates show level, health, alert state, and status icons on target or in combat. Give damaged parts separate feedback. Fade labels at range, hide them behind terrain, and prioritize the current target in a crowd.
- **Playable Exit Gate** · Identify both machines from a distance with the HUD off. In two tabs, knock off a fan, verify the focused pulse stops and dodge the remaining lunge. Remove a Sower's plow, observe its retreat and ignite the exposed canister. Compare HP, hit feedback, missing parts and changed attacks on both clients and after reconnect. Verify the target bar clears on death.

### Part 5 — First Mini-Boss Encounter with Telegraphs & Party Scaling
- **Goal:** Validate the group boss-fight fantasy (the exact scene from our concept mockup!).
- **Deliverables:**
  - Standardized ground telegraph shader system (Red Circle smash, Red Cone sweep, Red Line laser, Gold Stack/Soak ring) driven by server `castEndTick`.
  - An **Alpha Bellow-Bull** with two breakable pressure valves and dynamic HP scaling for 1–20 players. Breaking a valve opens a safe side. Losing both disables the vapor sweep and forces a charge.
  - Party system (`/invite`, accept/decline, shared party frames, downed 20s revive window, soft Relay respawn).
  - Show a shared boss health bar, phase and cast timer, threat indicator, party health, downed countdown, and revive progress. Let the party recover from a wipe and retry.
- **Playable Exit Gate** · Fight the boss solo and with a party in 3–4 browser tabs. Dodge the sweep, break one valve, use the safe side to revive a teammate and finish the fight.

### Part 6 — Accounts, Character Creation, Persistence & Equipment
- **Goal:** Real persistent MMO progression that survives server restarts with zero dupe bugs.
- **Deliverables:**
  - SQLite (WAL) + Drizzle ORM schema (`accounts`, `characters`, `items`, `weapon_mastery`, `audit_log`), Lane A periodic checkpointing (30s) + Lane B immediate ACID transactions.
  - **User accounts** with Discord sign-in, allowlist, session expiry, logout, and a return-to-character screen. Keep development guests on localhost with separate saves. Make cancelled sign-in and denied access recoverable.
  - **Create a Seeker** on first sign-in. Reserve a valid name, preview the rotating 3D character with body, skin tone, face, hair, markings, and cloth color choices, then confirm. Save appearance independently of equipment. Returning players can inspect their character and resume. Let them revisit cosmetics in Sunreach.
  - Personal instanced loot drops (glowing rarity beams on machine wrecks), Inventory grid, Equipment paperdoll (2 weapons + 5 armor slots), **Mod Coil socketing**, XP & Level 1–20 stat curve, and Metal Shards.
  - Implement [piece-by-piece equipment](02-gameplay-systems.md#equipment-on-the-character) on the [shared skeleton](03-technical-architecture.md#rendering-equipment). Provide at least two visibly different designs per armor slot for mixing. Let players rotate the equipped and candidate outfits, compare stats, check requirements, cancel, equip or remove a piece. Handle full bags, consumable stacks and level-up feedback.
  - **Outfit check** · Mix headgear, chest, gloves, legs and cloak or charm across sets. Change one at a time. A second player and a late joiner must see each change, including weapon swaps. Check hair restoration, hidden helmets, dye and covered layers while running, aiming and rolling. Repeat on different builds and on low graphics. A cancelled preview or failed equip leaves both players' views intact.
- **Playable Exit Gate:** Create two differently styled Seekers on two accounts. Check duplicate name handling, equip a boss drop and socket a coil. Verify both players see the new appearance and combat reflects the stats. Log out, restart the server, and resume each account with its own appearance, gear, XP, shards, and last checkpoint intact.

### Part 7 — Complete Web-MMO HUD & UX Polish
- **Goal:** Bring the interface up to the clean look of our concept mockup.
- **Deliverables:**
  - Crisp React + Tailwind HUD: 4-slot weapon hotbar + swap indicator + cooldown sweeps, HP/Stamina/XP bars, Top-Center Boss Bar with elemental status icons, Top-Left Party Frames, Top-Right Circular Minimap with player/party/objective markers, Inventory/Equipment tooltips with stat comparisons, and keybind/sensitivity settings panel.
  - Character sheet with a rotatable preview of the equipped outfit, derived stats and weapon mastery, recent combat log, level-up and loot notices. Save UI scale, sound, keybinds, reduced shake, and visibility options for nameplates and floating numbers. Check the full login → creation → play → settings → logout flow with keyboard and mouse.
  - **Optional fullscreen** with [focused play](02-gameplay-systems.md#focused-play-and-fullscreen-part-7). Include the canvas, HUD, chat and menus. Treat fullscreen, focus and pointer capture as independent states. Follow the browser's [Fullscreen API](https://developer.mozilla.org/en-US/docs/Web/API/Element/requestFullscreen) and [Pointer Lock API](https://developer.mozilla.org/en-US/docs/Web/API/Element/requestPointerLock) events so the controls reflect the actual state.
  - Verify in desktop Chrome and Firefox. Enter from the start screen, open inventory, type in chat, switch windows while sprinting, return, resume, then exit with Escape or the display control. Check for a stuck key, background audio, accidental recapture, or a missing HUD. Test declined fullscreen and pointer capture separately.
- **Playable Exit Gate:** Play a 15-minute loop entirely comfortably with zero debug clutter, clean pointer-lock toggling for every menu, and smooth 60+ FPS with HUD open/closed.

---

## Phase 3 — The WoW-Lite World & Social Loop (Parts 8–11)

### Part 8 — All 5 Weapon Archetypes, Threat/Aggro & Healing/Support
- **Goal:** Complete the full flexible role roster so any 3–20 friends can form balanced parties effortlessly.
- **Deliverables:**
  - Add the remaining 3 weapon kits to `content/weapons.json` + client VFX:
    - **Shock-Maul / Heavy Blade** (Bruiser cleaves, leap slam, armor shred)
    - **Elemental Sling / Pulse-Staff** (elemental ground pools, **Shock Tether** root trap, piercing beam)
    - **Mender's Staff / Nanite Beacon** (Verdant healing circle, cleanse, Hunter's Mark weakpoint buff, Revive Beacon)
  - Proper server-side **Threat/Aggro Table** (tanks hold boss facing; healers pull manageable healing threat; threat-meter hint on HUD).
- **Playable Exit Gate:** Run a 4-tab boss fight with Tank + Bruiser + Bow + Mender — tank holds aggro and faces red cones away while Mender drops healing circles and cleanses Burn.

### Part 9 — Quest Engine (Solo & Party), Bounty Board & Relay Towers
- **Goal:** Give players clear direction every time they log in — solo or grouped.
- **Deliverables:**
  - Data-driven quest engine (`content/quests.json`) supporting `kill`, `break_part`, `collect`, `interact`, `activate_relay`, and `clear_vault` with **party-shared progress** and overhead `!` / `?` NPC markers.
  - Quest tracker HUD, Journal (`J`), NPC dialogue panel, and the **Hunter's Lodge Bounty Board** (rotating repeatable contracts).
  - Quest prerequisites, accept/decline, pin/unpin, abandon and retry, ready-to-turn-in state, reward preview, and completed history. Save each player's objectives and grant rewards exactly once in the same transaction as turn-in. Introduce the first hunt with short tasks for moving, dodging, aiming, and equipping the reward.
  - **Relay Tower** interaction (clear/climb → dramatic pulse VFX → unfogs zone on World Map `M` + unlocks Fast Travel!).
- **Playable Exit Gate:** Accept a story quest and a bounty. Reconnect halfway through, continue with a friend, activate a Relay Tower and return to town. Verify nearby party credit, individual turn-ins, a single reward per completion, and the next quest unlocking.

### Part 10 — Gathering, Crafting, Shared Guild Vault, ACID Trade & Town Upgrades
- **Goal:** Deliver the addictive *WoW-lite* social & crafting economy for 20 friends.
- **Deliverables:**
  - **Salvaging & Foraging** interactive world nodes with respawn timers & profession XP (Lv 1–20).
  - **Relic-Forging** (craft weapons, armor, Mod Coils) & **Brewing/Cooking** (potions, tonics, deployable **Party Campfire Feasts**!).
  - **Shared Sunreach Guild Vault** (multi-tab shared stash + activity log) and **Direct P2P Trade** (two-step confirm in one SQLite ACID transaction).
  - **Server-Wide Sunreach Town Upgrades (Tiers 1 → 2 → 3):** Group turn-in board that visibly upgrades town props, lighting, crafting tiers, and Vault tabs for all 20 players.
- **Playable Exit Gate:** Gather ore/herbs/cores, craft a weapon, trade an item between 2 tabs (test mid-trade disconnect = zero dupes!), deposit into the Guild Vault, and trigger Sunreach Tier 1 → Tier 2 visibly in real time.

### Part 11 — World Building: Sunreach + Zones 1 & 2, GM Editor & Dynamic Valley Events
- **Goal:** Turn the test clearing into a real, gorgeous, explorable world worth inviting friends into for Alpha Playtest #1!
- **Deliverables:**
  - Toggleable **In-Browser GM Placement Editor (`F9`)** for placing spawners, NPCs, gathering nodes, ruins, and landmarks directly into `content/zones/*.json`.
  - Build **Sunreach Outpost**, **Zone 1 (*The Emerald Reach*, Lv 1–6)**, and **Zone 2 (*Redrock Ruins*, Lv 6–12)** with distinct palettes, landmarks, local inhabitants (*Reedbinder, Fanear, Sower, Scrap-Hound, Bellow-Bull, Veil Lynx, Raiders*), Acts 1–3 of the Main Story, and 2 Relay Towers.
  - **Dynamic Valley Event Scheduler** (every ~25 min: sky-flare + server announcement for *Orbital Supply Pod* or *Corrupted Herd Stampede*).
- **Playable Exit Gate:** **First Real Friend Playtest (5–20 friends)!** Explore Sunreach + 2 full zones, quest from Lv 1 → 12, upgrade Sunreach to Tier 2, and chase dynamic valley events together.

---

## Phase 4 — Dungeons, Endgame & Launch Night (Parts 12–14)

### Part 12 — Instanced Dungeons, Forge-Vault Alpha & Town Sparring Duels
- **Goal:** Add true *WoW* 3–5 player dungeon runs + friendly PvP bragging rights.
- **Deliverables:**
  - Colyseus `DungeonRoom` instancing + clean party transfer & return handoff back to `WorldRoom`.
  - **Dungeon 1: Forge-Vault Alpha (3–5p, Lv 10–12)** — sleek geometric cyan/obsidian underground machine factory, laser corridors, assembly-line encounter, and the **Forge-Warden** boss dropping Tier 2 Vault Cores & Rare gear.
  - **Opt-In Town Duels & Sunreach Sparring Ring** (1v1 / 2v2 friendly PvP with 1 HP stop + auto-heal).
- **Playable Exit Gate:** Form a 3–5 friend party, enter Forge-Vault Alpha from Redrock Ruins, clear the boss cleanly, loot a Vault Core, return seamlessly to Sunreach, and settle a duel in the Sparring Ring.

### Part 13 — Zones 3 & 4, Cradle Bunker 09 & The 8–20 Player Apex Titan Raid
- **Goal:** Complete the full Level 1–20 arc and Friday-night endgame raid!
- **Deliverables:**
  - **Zone 3 (*Frostveil Ridge*, Lv 12–17)** with the frozen ancient Titan silhouette on the ridge, *Icebreakers* and *Storm-Gulls*, Relay Tower 3, and **Dungeon 2: Cradle Bunker 09 (5p)** with Old-World lore holograms.
  - **Zone 4 (*The Signal Crater*, Lv 17–20)** with Relay Tower 4, Acts 4–6 of the Main Story, and **Aegis-Zero, the Apex Titan** (8–20 player multi-phase raid boss with breakable pylons, laser sweeps, group soak rings, Epic loot and the Sunreach Tier 3 unlock).
- **Playable Exit Gate:** Full Lv 1 → 20 playthrough possible with both dungeons and a full-guild raid night boss kill.

### Part 14 — Audio/Feel Polish, 20-Bot Soak Test & Production VPS Launch
- **Goal:** Harden everything so Launch Night with all 20 friends in Discord is buttery smooth.
- **Deliverables:**
  - Ambient biome soundscapes (wind/birds/pine creaks above ground, low metallic hum in Forge-Vaults), crisp combat SFX (bow twang, weakpoint metallic ping, elemental burst, dodge whoosh).
  - Lightweight **20-headless-bot stress script** verifying 20 simulated players + active boss fight stay well under 50% of the 50 ms tick budget with zero memory leaks or DB lock stalls.
  - Production deployment on Hetzner CX22 / Oracle Free Tier + Caddy auto-HTTPS + Discord OAuth2 + automated 6-hour SQLite backup cron + `@colyseus/monitor` GM panel.
- **Playable Exit Gate:** Drop `https://your-domain.com` in Discord, watch all 20 friends log in with one click, and run your first live launch night!
