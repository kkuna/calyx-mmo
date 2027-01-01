# Calyx to-do list

The [14-part build plan](04-master-build-plan.md) is the guide. This list follows it part by part: what is left in each part, and what is being worked on now. Anything that comes up outside the plan goes under [Came up along the way](#came-up-along-the-way).

Update this file whenever something starts, finishes or is decided. Mark work in progress with **(now)**.

Last updated: 1 January 2027

## Waiting on a decision

- [ ] **Page file.** Raise it to 32–64 GB so more than one Unreal run fits in memory at a time.
- [ ] **Tripo gear test.** One spear in three quality looks, plus a helmet and a shoulder piece. Uses Tripo credits.
- [ ] **Tempering cap.** Keep item level 30 or cap at 22? Recommended: keep it, and tie the last levels to late town upgrades.
- [ ] **Repair fee on death.** Recommended: drop it.
- [ ] **Town upgrades.** Unlock crafting power, or mainly looks and convenience? Recommended: unlock recipes, but keep them cheap.
- [ ] **Valley size.** Recommended: 1.4 km across.
- [ ] **Passes between regions.** Recommended: open, with tougher machines as the barrier.
- [ ] **Redrock Foundry.** Recommended: move it to the end of the road in world stage 4.

## The plan, part by part

### Phase 1 — Foundation and feel

**Part 1 — Emerald Reach, Seeker and camera.** Passed its local check.
- [ ] Inspect cosmetic variations with the loom camera

**Part 2 — Multiplayer sync and chat.** Passed its local check. Nothing open.

**Part 3 — Core combat, two weapons.** Passed its local check. Nothing open.

### Phase 2 — Horizon combat and persistence

**Part 4 — First machines and part breaking.** Passed its local check. Nothing open.

**Part 5 — First mini-boss and parties.** Passed locally. The hosted gate is open.
- [ ] Packaged dedicated server
- [ ] 20-player boss test with a second, weaker PC

**Part 6 — Accounts, persistence and equipment.** Local saves work. Loot and the gear screen are this round's work.
- [x] Randomized loot: four qualities, item levels, up to three bonus stats
- [x] Save upgrade to the new item format, with an automatic backup
- [ ] **(now)** Gear screen: World of Warcraft-style character sheet with equipped slots, bag, tooltips with comparison, and scrap, temper and retune controls. Built, not yet seen running in the game
- [ ] **(now)** Loot fixes from the code review:
  - [ ] Signature pieces can't be farmed by scrapping them
  - [ ] A full bag no longer rerolls or loses loot
  - [ ] A Bellow-Bull kill always includes a rare or better piece
  - [ ] Nothing drops above the level you can wear
  - [ ] Same-type weapon swap works in the field
  - [ ] The armory picks the stronger weapon
  - [ ] The backup checker rejects damaged rolls
- [ ] In-game check of loot notices
- [ ] Save and multiplayer checks with rolled gear
- [ ] Outfit checks in motion, seen by a second player and a late joiner
- [ ] Hosted sign-in with Discord and an allowlist
- [ ] Remote playtest

**Part 7 — Desktop HUD and settings.** Implemented. Live checks are open.
- [ ] Full-quality frame times (see [Performance](#performance))
- [ ] Real monitor switching
- [ ] Live Alt+Tab
- [ ] Audible output

### Phase 3 — World and social loop

**Part 8 — Five weapon roles, threat and healing.** Passed local group checks.
- [ ] Mixed-role balance in larger groups and on different PCs

**Part 9 — Quests, bounties and relays.** First jobs, the journal, the map and one relay work.
- [x] Jobs pay rolled gear
- [ ] **(now)** Job rewards can't be rerolled by abandoning and re-accepting
- [ ] In-game check of job rewards
- [ ] The rest of the level 1–20 campaign
- [ ] Further routes and relays
- [ ] Full party and restart verification

**Part 10 — Gathering, crafting, vault, trade and town upgrades.** Gathering, four recipes and four skills work.
- [x] Spending at Nell's forge: temper, retune, her shelf, and scrapping
- [ ] **(now)** Nell's shelf restocks less easily
- [ ] In-game check of Nell's shelf
- [ ] Temper preview: show before and after values ahead of payment
- [ ] Shard income log, so prices rest on real numbers
- [ ] First town project: one board, one shared bill, one visible change to Sunreach
- [ ] Bellow-Bull valve commissions: a broken valve gives a named part, and Nell makes a chosen piece from it
- [ ] Better retuning: lock one stat, or choose between the old and new roll
- [ ] Forged weapons
- [ ] Cooking and party feasts
- [ ] Shared guild vault
- [ ] Player-to-player trade
- [ ] Town upgrade tiers 1 to 3

**Part 11 — Sunreach, zones 1 and 2, world tools and events.** The western Reach is open. The [world plan](09-world-plan.md) splits the rest into stages.
- [x] World plan for the whole valley, with a map
- [x] World stage 1: Sunreach as a real settlement with a lodge, bunkhouse, well, stalls, watchtower and two gates. New Seekers arrive inside the west gate. Navigation 19 of 19, walking routes, first job and save-restore all pass
- [ ] Sunreach follow-ups:
  - [ ] Move the Sower that grazes right beside the west gate
  - [ ] Show the lane and buildings on the painted map
  - [ ] Tidy the relay pennants and beacon shafts at their source
  - [ ] Tall seed heads can fill the camera on the slope behind the Lodge
  - [ ] Run the connected and Foundry routes on the new layout
  - [ ] `reach_check.py` and `meadow_check.py` fail; both also failed before this round
- [ ] World stage 2: rough ground for the whole valley, walkable and mostly bare, with a 20-player server check
- [ ] World stage 3: the Reach (dish, overpass, lake, hill, Sower Fields, Aqueduct Gate)
- [ ] World stage 4: Redrock (Sunk Street, tower, Raider Yard, Foundry at the end of the road)
- [ ] Alpha encounter
- [ ] Valley event schedule
- [ ] Alpha Playtest #1 with 5–20 friends

### Phase 4 — Dungeons, endgame and launch

**Part 12 — Dungeons and sparring.** Planned.
- [ ] Party-isolated dungeon spaces on the shared server
- [ ] Forge-Vault Alpha and the Forge-Warden
- [ ] Sparring ring duels

**Part 13 — Zones 3 and 4, Bunker 09 and the raid.** Planned.
- [ ] World stage 5: Frostveil Ridge
- [ ] World stage 6: the Signal Crater and the finale
- [ ] Cradle Bunker 09
- [ ] Aegis-Zero raid for 8–20 players

**Part 14 — Polish, soak test and launch.** Planned.
- [ ] Audio and feel polish
- [ ] Multi-hour 20-client soak test
- [ ] Production server, monitoring and verified backups
- [ ] Launch night

## Came up along the way

Work that isn't a line in the build plan. Add new items here as they appear.

### Performance

The game lagged at 2560×1440 on Epic. Measured cause: the graphics card is the limit, and Epic at full resolution with no frame cap is too heavy.

- [x] Profiler that runs on a private copy of the game
- [x] First measurements and [research into what costs GPU time](research/performance.md)
- [ ] **(now)** First-run default: High quality, 67% upscaling, frame rate capped at the display's refresh rate. Compiles; being tested
- [ ] **(now)** Profiler records the slowest frames, over a longer window
- [ ] **(now)** Test fog detail, shadow resolution, upscaler history and cached oak shadows at 1440p
- [ ] **(now)** Keep what measures well as the game's own quality presets
- [ ] **(now)** Compare screenshots so High still looks right
- [ ] **(now)** Measure the western road, where the shadow overflow warning still fires
- [ ] Shader warm-up: a loading wait so first-time hitches don't happen during play

### Gear art and asset packs

- [ ] Gear models per quality with Tripo, if the test is approved and holds up
- [ ] Looks: dyes, appearance over gear, trophies
- [ ] Look on Fab for Nanite pines and oaks (trees are most of the remaining shadow cost), a timber village kit, sandstone cliffs for Redrock, and snow and ice rocks for Frostveil

### Housekeeping

- [ ] Commit this round locally
- [ ] New playable build, verified

## Reference

- [Economy and loot research](research/economy-and-loot.md): what shards should buy, ranked, and gaps in the loot design
- [Performance research](research/performance.md): ranked fixes to test
- Independent code review of the loot and shop code, 1 January 2027: no duplication or profit loops found; its fixes are listed under Part 6
