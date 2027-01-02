# Calyx to-do list

The [14-part build plan](04-master-build-plan.md) is the guide. This list follows it part by part: what is left in each part, and what is being worked on now. Anything that comes up outside the plan goes under [Came up along the way](#came-up-along-the-way).

Update this file whenever something starts, finishes or is decided. Mark work in progress with **(now)**.

Last updated: 1 January 2027

## Waiting on a decision

- [ ] **Two economy numbers to check against real play.** Both come from the commissions work:
  - [ ] Is ten Bellow-Bulls an evening about right? A commission costs 30 valves, which is 1.5 to 3 evenings at that rate
  - [ ] Is a large single temper price acceptable? One press can now cover several levels: 264 shards for an Uncommon Reed Crown at level 20, 726 at the extreme
- [x] **Epic accounts: nothing wrong with them.** On 1 January 2027 the owner signed in again through the editor and compared account IDs. The editor and the website are on the same account. The editor's library search is broken: it lists one of the owner's 15 items however it is asked. It still did a day later. Downloads may go ahead for listings the owner has confirmed on the website. The record is in [art/README.md](../art/README.md#scanned-ground-and-rocks)
- [ ] **(now)** **Make Fab dependable, as the owner asked on 2 January 2027**, so its models can be used for the Old-World restyle. What the editor's own Fab code says (`Engine/Plugins/Fab/Source/FabToolset`):
  - [x] A free listing installs straight from a catalogue search without being in the library. Only a limited-time-free listing must be added to the library on the website first
  - [x] The library list is "eventually consistent": an item added on the website can take a while to appear. That fits what we saw on 1 January (1 of 15)
  - [x] A complete project cannot be installed by the editor's tools at all. It needs the Epic Games Launcher
  - [x] Asked the library again on 2 January 2027 at 01:17, a day later: still 1 of 15, asked the same twelve ways. So it is not a short delay. The answer comes from Epic's server and the editor's code passes it on unchanged, so there is nothing of ours to repair. It does not block free listings
  - [ ] Not tried yet: installing something that must be owned (limited-time free or paid). None of the 62 listings we have looked at is limited-time free. If one is wanted, the fallback is the Fab window inside the editor (My Library, then Add to Project), which the owner clicks
  - [ ] With the owner: choose what to look for on Fab for the restyle, then search, shortlist and trial it
- [ ] **Retire the research repository.** Safe to do now. Its nine documents are in `docs/research/background` and nothing in this repository links to the old one. Archive or delete `kkuna/mmorpg-research` on GitHub and remove the local folder

## Decided

Settled on 1 January 2027, all as recommended.

- **Tempering cap:** stays at item level 30. The last levels will be tied to late town upgrades.
- **Repair fee on death:** dropped.
- **Town upgrades:** they unlock recipes, and stay cheap.
- **Valley size:** 1.4 km across.
- **Passes between regions:** open, with tougher machines as the barrier. Only the Ash stair waits for the finale.
- **Redrock Foundry:** moves to the end of the road in world stage 4.
- **Gear looks:** Tripo for hard pieces (weapons, helms, plate). Soft pieces (cloth, leather, capes) stay on the existing wardrobe route.
- **Page file:** raised to 32–64 GB by the owner. Windows can now commit 65 GB, so more than one Unreal run fits in memory. Two checks may run at once when there is RAM for both; see [how runs share the PC](../unreal/design/parallel-runs.md).
- **Level gaps:** a real penalty, not numbers only. Blows glance off a machine above your level and it hits harder; two levels above means level up elsewhere first. See [Levels and experience](11-levels-and-experience.md).
- **Levelling pace:** about 30 hours to level 20 (the owner's figure; first drafted at 40). Experience from machines, jobs, and a little from crafting, gathering and discoveries. Parties share.
- **Fab listings:** the owner said on 1 January 2027 that the first batch was added to the Fab library. The account the editor is signed in to does not show them; see "Waiting on a decision".
- **Names:** "Ravager-Walker" becomes "the Walker" until it has its own name, and the "Alpha Stalker" bounty becomes a Veil Lynx bounty. Both borrowed another game's machine names. (Decided by Claude, as recommended in the roster plan.)
- **Research lives in this repository:** the nine background documents move to `docs/research/background`, cleaned of claims about the old browser architecture. All documents are being aligned with the game as it is, for new contributors.
- **Enemy roster:** all of it agreed by the owner. The Lantern Crane is in and added to the world bible. A beaten Raider drops their weapon and runs. Machines are shorter-tempered nearer the Crater and calm down after the finale.
- **Bellow-Bull's level:** 6 while it is reached through the ring in the Reach, where it ends the Reach's story. It becomes 12, as the roster plans, when the Foundry moves to the end of the road in world stage 4. (Settled by Claude.)
- **First fights:** the hunting-ground Scrap-Hound becomes level 1 and the first job's Fanear level 2, so a new Seeker does not start at reduced damage. Job markers skip machines two or more levels above the player. The Bellow-Bull comes under the level-gap rule. (Settled by Claude; they go in with the machine tuning.)
- **Boar and deer:** kept, as the owner agreed. Harmless animals that run from players and machines, added with world stage 3.
- **Main readme:** it is about the Unreal game now. The browser material, with the owner's pending edits, moved to [apps/README.md](../apps/README.md), as the owner agreed.
- **Alpha Scrap-Hound:** lives in the wreck at the West Depot. A pack holds the Broken Overpass. The world plan said the overpass; the roster, the world bible and the placement table said the depot. (Settled by Claude.)
- **Relay travel:** each Relay opens its own travel point when tuned, as the game does today. It is no longer a town tier 3 reward. (Settled by Claude.)
- **Coil sockets:** the intent stays one to three by quality. The game has one today, two on the Foundry Cuirass. (Settled by Claude.)
- **Town tiers and cores:** the later town tiers still ask for a dungeon core each. "Cheap" covers their shard and salvage price. (Settled by Claude.)
- **Glancing blows, not misses:** agreed by the owner.
- **Weapon pace:** attacks go at the weapon's pace, skills share a one-second cooldown, a bow must be drawn, and aiming slows you to a walk instead of rooting you. See [Combat pacing](12-combat-pacing.md). The owner asked for the idea to be thought through; the no-rooting choice is Claude's, say so to change it.
- **Fab downloads resume:** the account question was settled on 1 January 2027 (same account; the editor's search is at fault). A listing the owner confirms in the website library may be downloaded through the editor. (Owner and Claude.)
- **Exposed is 1.3, not 1.5:** one Seeker kept a machine Exposed for half a fight or more, so the bonus was nearly permanent. (Claude, 1 January 2027, from the tuning measurements.)
- **Machine health is set for quick players:** scripted Seekers play almost perfectly, so measured fights sit at the short end of each range and a person takes longer. (Tuning builder, agreed by Claude.)
- **The Bellow-Bull alone stays at 6,000 health for now.** It is short at 97 s, but the test wore starting gear; it is timed in level 6 gear before it changes. (Claude.)
- **Trees:** the valley keeps its present trees. Scanned trees are used only as a few accents near paths, after measuring. (Settled by Claude on 1 January 2027 from the trial's numbers.)
- **Planting before landmarks:** the Reach is planted with the plants the game already has, by rules in code, before the level is moved to placed actors and World Partition. (Settled by Claude on 1 January 2027.)
- **Landmarks are modelled by script, not bought or generated:** large structures need exact size, collision and reusable parts, so the overpass and the gate are made in Blender scripts in the style of the existing aqueduct. Tripo stays for creatures, gear and one-off props. (Claude, 2 January 2027.)
- **The Old World is a ruined modern civilization, and it must show:** concrete, asphalt, steel, cars. The owner said on 2 January 2027 that the Broken Overpass fits the theme and the town does not. The overpass is the reference piece; the stone aqueduct and timber-only Sunreach are restyled in the next iteration, on the same footprints. See [The Old World and what is left of it](13-old-world-and-what-is-left.md). (Owner; the plan is Claude's.)
- **Medieval Village sample dropped:** its buildings do not fit the Old-World direction, so nothing is taken from it. (Claude, 2 January 2027.)
- **The next iteration is planned with the owner, not before:** when the parallel-runs and landmarks helpers have reported, stop and plan the Old-World restyle together. No builder starts on it until then. (Owner, 2 January 2027.)
- **Restyle plan, agreed with the owner on 2 January 2027:**
  - **Age:** outdoors the Old World is centuries old and swallowed by forest. Sealed places (bunkers, vaults, underground) are well preserved.
  - **Sunreach:** rebuilt in place on the dish's ruined ground station. Layout and routes stay.
  - **Art:** Fab first. Claude searches the free catalogue and shows a shortlist with pictures; nothing is downloaded until the owner picks. Gaps are filled by scripted pieces and Tripo.
  - **First pass:** roads and wrecks. Old asphalt, kerbs, guard rails, signs and the first car shells along the High road and the western road, and the overpass's rails and lamps put right. The aqueduct, the dish and Sunreach follow in later passes.
- **The backstory is kept simple, on purpose:** the old world is gone, machines tend what grew over it, and nobody alive knows why. The earlier premise (an AI network built to heal a dead planet, and bunker recordings that explain it) followed *Horizon* too closely and is removed. Three replacement twists were looked at and dropped: one was close to *ARC Raiders* (its people who left for orbit), and the owner found the others too complicated. The story stays small: Mara, the transmitter, bringing the crews home. "Cradle Bunker 09" is now "Bunker 09". (Owner and Claude, 2 January 2027.)
- **The Seeker keeps its model and skeleton and gets recorded motion:** the owner found the character stiff on 2 January 2027. The cause is that nearly all motion is made by code over one jog clip. Locomotion comes from Epic's Game Animation Sample, which the owner created with the Launcher at `C:\Users\kunic\Documents\Unreal Projects\GameAnimationSample`. Weapon motion comes from Epic's free Paragon kits, animations only, starting with Sparrow for the bow. Server timing and all gameplay numbers stay. (Owner and Claude.)
- **Fab's "Allow use with AI: No" mark does not stop us using a listing:** the owner decided on 2 January 2027 that the mark is about training AI on the content, and that working with the assets through AI assistants is fine. Fab's own listing data calls the field `aiTrainingForbidden`. Of the listings in use, the Game Animation Sample and Burned-out Cars carry it. Nothing of ours trains on any asset. (Owner.)
- **Combat animations are built out for all five weapons,** after the bow, from Epic's free Paragon kits, animations only: the owner approved the downloads on 2 January 2027. (Owner.)
- **No climbing and no pull-ups:** the owner asked for vaulting, climbing and sliding on 2 January 2027, then decided the same day against a ledge pull-up as well as free climbing. Ledges are reached only by stairs, ramps and jumps, so a machine can always reach a player. (Owner.)
- **Of the recorded weapon animations only the bow stays:** the owner played all five on 2 January 2027 and found the spear, the maul and both staffs "really really bad": wrong moves for the weapon, jerky, badly timed, and the body bending unnaturally. Those four fight with the drawn poses again; their kits are parked in `unreal/cache/kits-parked` on the owner's PC. The bow worked because its clips were recorded for a bow, held as she holds it. The others were recorded for other weapons and bent to fit. The new approach, agreed with the owner the same day: clips recorded for the right weapon; the clip sets the timing and plays unstretched, and the number moves where needed; one weapon at a time, the Arc-Spear first; the owner chooses from film before anything is built in. (Owner.)
- **The Arc-Spear fights with the Mega Spear Animation Pack:** the owner chose it from four casting films on 2 January 2027. The pack is free in Fab's Personal tier only; the owner confirmed the project qualifies, as a solo developer making a non-commercial game for a group of friends. The combo and Arc Slam come from it, unstretched, and no combat number changes. The four shield moves keep their drawn poses for now (decided by Claude: every set's shield clips were slower than the server's times). (Owner.)
- **The Kinetic Shield gets bigger:** the owner asked for it on 2 January 2027 after the casting films, and chose from a picture of three sizes: about 1.7 times, 64 by 79 cm open and 20 by 79 cm folded, folded on the arm while carried and open when guarding, as today. Carried open was measured and dropped: running, the plate cuts into the cape and the left thigh at every size. (Owner, on Claude's recommendation.)
- **Tempering small pieces:** a temper never charges for a level that adds nothing. One press goes to the next level that improves a stat, at the summed price. Power is unchanged. (Decided by Claude while the owner was away; say so to change it.)

## In progress

Three helpers are working: the Mega Spear clips built into the Arc-Spear with a bigger shield; research for the interface redesign. Pictures of today's screens are done; the concept pages wait for the research. Recorded movement, the recorded bow, the slide and the vault are done. The other four weapons are back on their drawn poses and need a new approach, planned with the owner; the 12:17 build has them that way. The Fab trial for the roads is done and waits for the owner's verdict on the look. Each line below is marked **(now)** further down.

1. **Economy:** the income log, loot follow-ups and first town project are done and committed. Bull valve commissions, choose-after-you-see retuning and the temper rule are done and committed. Save format 6
2. **World stage 2:** done and committed
5. **Enemies step A:** done and committed. 32 machines in 17 places in the Reach, levels 1 to 7, packs, herds and pairs, the level-gap rule and clean name plates
6. **Fab search and trial:** done and committed. Megascans are free again; a shortlist for every region is in [art/README.md](../art/README.md#world-and-ground). Scanned ground, boulders and cliffs are in the Reach on PCs that have the art, at no measurable frame cost
8. **Combat pacing:** done and committed. Each weapon has its own pace, skills share a one-second cooldown, the bow is drawn. Damage a second at level 1: Shock-Maul 48, Hunter Bow 41, Pulse Staff 41, Arc-Spear 36, Mender's Staff 21; skills add about a third
9. **Debug menu:** done and committed. F9 opens a panel for testing: set level, give gear, travel, spawn machines, change combat numbers live
7. **Levels and experience:** done and committed. Save format 7
10. **Documents:** done. The background research is in and cleaned; documents 01 to 08, the setup guide, the art notes and 18 design notes agree with the game; [docs/README.md](README.md) is the way in; `check_links.py` found 618 links and none broken
3. **Gear looks:** done and committed for all five weapons, the helm and the pauldrons
4. **Screens and small fixes:** done and committed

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
- [x] Gear screen: World of Warcraft-style character sheet with equipped slots, a 24-cell pack, tooltips with comparison, and scrap, temper and retune controls. Wardrobe and play-loop checks pass
- [x] Gear screen follow-ups:
  - [x] A temper and a retune carried through a restart from the screen
  - [x] Double-click and right-click equipping, both ways, with refusals for combat, level too low and a full pack. Fixed: a "not during combat" message hid later refusals
  - [x] Checked at 1280×720, 1600×900, 2560×1440 and 960×540, and at interface size 1.5, where overlaps were fixed
  - [x] Icon scripts moved into the tracked scripts folder; 22 of 23 icons rebuild byte for byte and the Hunter Bow icon was regenerated
- [ ] At interface size 1.5 the character screens only grow 4% to 32%, depending on resolution. The full 50% needs the layout reworked
- [ ] Check the gear screen against a dedicated server and in the packaged game
- [x] Loot fixes from the code review:
  - [x] Signature pieces are granted once and can't be farmed by scrapping them
  - [x] A full bag no longer rerolls; the wreck is held for 120 seconds
  - [x] A Bellow-Bull kill always includes a rare or better piece
  - [x] Nothing drops above the level you can wear
  - [x] Same-type weapon swap works in the field
  - [x] The armory picks the stronger weapon
  - [x] The backup checker rejects damaged rolls
- [x] Combined build and tests of loot fixes and gear screen together: build succeeded, rules 122 of 122, Python 26 of 26
- [x] Loot follow-ups:
  - [x] A held Bull wreck says it is being held and for how long
  - [x] Job rewards depend on the best gear you own, worn or in the bag, so undressing changes nothing
- [ ] Try the 120-second wreck hold and the field weapon swap in live play
- [ ] In-game check of loot notices
- [x] Save and multiplayer checks with rolled gear: hunt save, grouped profiles and the four-player Bull save all pass. Save format is now version 5
- [ ] `check_party.py` on save format 7. The saved 20-player Bull fight passed on it, 21 of 21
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
- [x] Combat pacing, following [the rules](12-combat-pacing.md): weapon pace with hold to repeat, one-second shared skill cooldown, bow draw and snap shots, slower movement while attacking or aiming, heavy hits break a draw. Done: rules 163 of 163, hunts with 2, 4 and 20 players 13 of 13. See [the pacing note](../unreal/design/pacing.md). Not judged by a person yet
  - [ ] Both staffs barely move in the second half of their recovery; the bowstring does not meet the bow tips; the Pulse Staff lob passes 3 cm into the thigh for a moment
  - [ ] Foot sliding was judged from still pictures only, and nobody has listened to the full-draw sound
- [ ] Weapon damage report worked out from the weapon file, against the share each weapon should have
- [x] Machine tuning, measured with scripted Seekers. See [the tuning note](../unreal/design/machine-tuning.md). Not judged by a person yet
  - [x] Health and damage reset from the [fight-length targets](12-combat-pacing.md#how-long-a-fight-should-last); every measured fight is in range
  - [x] The first machines a new Seeker meets came down a level: the hunting-ground Scrap-Hound to 1 and the first job's Fanear to 2
  - [x] Job markers skip machines two or more levels above the player, so a marker never points at the Alpha
  - [x] The Bellow-Bull is level 6, comes under the level-gap rule and has health for a fight of a minute or more
  - [ ] The Bellow-Bull is short for one Seeker, 97 s against an aim of two to three minutes. Time it in level 6 gear, then set its health
  - [x] Drops take their item level from the machine's level
  - [x] Experience by tier (Alpha, Corrupted, Apex) is in the data and tested. No Corrupted or Apex machine is placed yet
  - [x] The four-player hunt test passes again, 13 of 13. The scripted hunters were putting the bow away one arrow before the jaw broke
  - [x] Exposed lowered from 1.5 to 1.3. One Seeker keeps a Scrap-Hound Exposed for 45% to 70% of a fight
  - [x] The Scrap-Hound's second Jaw Swipe lands 0.64 s after the first, with a tell in between
  - [ ] The Arc-Spear takes 35 s against a lone Fanear, five past the range; the bow and the maul take 15 s
  - [ ] The server slowed in a 20-player hunt with the valley full: 49 updates a second and 17.8 ms of work per update, against 60 and about 6 ms earlier the same evening. Planting is not the cause: four runs back to back gave 57.6 and 59.4 updates with planting, 55.7 and 59.2 without, and a headless server creates no plants. Another game was using about five cores in every run, and an empty valley with every machine asleep took 1.1 ms per update against 0.42 ms that afternoon, the same factor. Repeat once on a quiet PC to rule out machine tuning in a fight
  - [ ] Focused Pulse now counts as a heavy hit and breaks a bow draw. Decide after playing whether that is wanted
  - [ ] Skills add 35% to 38% to basic attacks, slightly over the intended third
- [ ] Mixed-role balance in larger groups and on different PCs

**Part 9 — Quests, bounties and relays.** First jobs, the journal, the map and one relay work.
- [x] Jobs pay rolled gear
- [x] Job rewards can't be rerolled by abandoning and re-accepting
- [ ] In-game check of job rewards
- [x] Levels and experience, following the [rules](11-levels-and-experience.md). Save format 7:
  - [x] New level table from the time targets (about 30 hours), saved characters keep their level
  - [x] Machine experience by level, kind and tier, scaled by the level gap; paid at the kill, not at the wreck
  - [x] Party sharing within 60 m, measured from the highest level near the kill
  - [x] Jobs re-priced in kills' worth; small experience for crafting, gathering, landmarks and Relays
  - [x] Experience log and report by source and level, like the shard one
  - [ ] Compare the pace with a real evening, using `experience_report.py`. The estimate for levels 1 to 6 is about three hours
  - [x] Corrupted and Apex machines have a payment in the data, 1.5 and 4 times an ordinary one
  - [ ] Recipes made before this change do not count as made; an older character is paid the first-time bonus again
  - [x] Section 4 of [gameplay systems](02-gameplay-systems.md) now gives the current rule and links here
- [ ] The rest of the level 1–20 campaign. Thirty hours of levels needs jobs and machines in every region
- [ ] Further routes and relays
- [ ] Full party and restart verification

**Part 10 — Gathering, crafting, vault, trade and town upgrades.** Gathering, five recipes and four skills work.
- [x] Spending at Nell's forge: temper, retune, her shelf, and scrapping
- [x] Nell's shelf restocks on a new level or every 1,000 Salvaging XP, and stays sold after scrapping
- [ ] In-game check of Nell's shelf
- [x] Temper preview: before and after values ahead of payment, at the forge and on the gear screen. Not yet looked at on the gear screen
- [x] Tempering never charges for nothing: one press goes to the next level that improves a stat, names that level, and shows the full price first. No change to power
- [x] Shard income log: every shard change records its source, and `shard_report.py` totals income and spending by source and level
- [ ] Collect a few real evenings of income, then revisit late prices. A shelf piece costs about one Bull at level 1 and about five at level 20
- [x] First town project: a notice board by the lane with "Lanterns over the lane" (4,500 shards, 150 salvage, 60 Sunleaf). Finishing it lights the lane for everyone and unlocks Kettle of Salve at Nell's forge
- [ ] Coil sockets by quality: one on Common and Uncommon, two on Rare, three on Epic. Today every piece has one, and the Foundry Cuirass two
- [ ] Town board follow-ups: a marker on the map, a check with more than two givers, a second project once real income data exists
- [x] Bellow-Bull valve commissions: each broken valve gives one Bull valve to everyone who earns loot from the kill. Nell makes any of 15 pieces for 30 valves, 40 salvage and 300 to 1,440 shards; two item levels above you, 75% Rare and 25% Epic. Save format 6
  - [ ] Not yet tested: mouse clicks on the commission page and retune buttons; the valve card at the end of a real fight
- [x] Better retuning: pay, see old and new side by side, keep one. Rare and Epic pieces can hold one stat for double the price. The choice survives a restart
- [ ] Forged weapons
- [ ] Cooking and party feasts
- [ ] Shared guild vault
- [ ] Player-to-player trade
- [ ] Town upgrade tiers 1 to 3

**Part 11 — Sunreach, zones 1 and 2, world tools and events.** The western Reach is open. The [world plan](09-world-plan.md) splits the rest into stages.
- [x] World plan for the whole valley, with a map
- [x] World stage 1: Sunreach as a real settlement with a lodge, bunkhouse, well, stalls, watchtower and two gates. New Seekers arrive inside the west gate. Navigation 19 of 19, walking routes, first job and save-restore all pass
- [ ] Sunreach follow-ups:
  - [x] The Sower now stands away from the west gate
  - [x] The painted map shows Sunreach: the lane, both gates, the Lodge, Nell's forge, the bunkhouse, the stalls, the watchtower and the well
  - [x] Relay pennants and beacon shafts fixed in the relay's own code
  - [ ] Remove the old relay workaround (`QuietTrail`) from `EmeraldReach.cpp`, and the two unused pennant models from `relay_import.py`
  - [x] Tall seed heads removed from the slope behind the Lodge
  - [x] Connected and Foundry routes pass on the new layout
  - [x] `reach_check.py` and `meadow_check.py` pass. The first check was wrong; the second had a plant budget older than the western area
- [x] World stage 2: the whole 1.4 km valley is rough walkable ground, with roads, river, lake, passes and plain shapes for landmarks ([how it works](../unreal/design/valley.md)). Every road walked (16 of 16), navigation 35 of 35, 20 players on a headless server at 60 updates a second. No slowdown at Sunreach or the western road. Walking times came within four seconds of the plan, so 1.4 km stays
- [ ] Valley follow-ups:
  - [ ] Painted map for the whole valley. Today it covers only the first region and hides players beyond it
  - [x] The whole Emerald Reach is planted from rules in code ([how it works](../unreal/design/planting.md)): woods in clumps with glades, reeds by the water, scree on steep banks, old plough rows at Sower Fields. 844 oaks, 2,450 pines, 1,448 bushes, 664,628 grass plants streamed round the camera. A headless server creates none of it. Rules 165 of 165, navigation 35 of 35, 16 roads
  - [x] The steep banks looked almost black because ground colours were converted to light twice, so rock reflected 2% instead of 12%. Corrected for the Reach
  - [x] Unreal was ignoring our lighter versions of all 33 plant models and halving the full ones. Repaired, and trees have a fourth, lighter version from 140 m. The hill view went from 12.3 to 10.8 ms (another game was open for both readings)
  - [ ] Frame times on a quiet PC. With another game open, the new views were no slower than town, but the western road averaged 0.8 to 0.9 ms slower and the 0.3 ms limit for older views could not be judged. Measure the western road first
  - [ ] The same double colour conversion is still in the ground of Redrock, Frostveil and the Crater (`M_ValleyGround`, `M_ScanValley`). Fix it, and remove the Reach's compensation, when those regions are planted
  - [ ] Grass looks silvery against the low sun and its clumps are darker than the turf; one soft change of ground tone shows where the first region ends; the waterfall is a flat white sheet
  - [ ] The 20-player check needs more time for the Scrap-Hound's new health; a 48-second run ends before it dies
  - [x] The first two landmarks are real structures, built from Blender scripts ([how](../unreal/design/landmarks.md)). Placement in `3633b0e`, notes and frame times in `65795b7`, 2 January 2027
    - [x] Broken Overpass: a 50 m concrete deck 10 m above the High road, a fallen span as the ramp, rails, lamps, a sign, ivy and rubble. It comes into view at about 119 m on the High road and 136 m on the Meadow path
    - [x] Aqueduct Gate: two piers 20.2 m apart with a broken arch, Sunreach's cloths, marker poles, a cairn and wrecks. It reads from 200 m down the East road. Its stone look is provisional and is rebuilt in concrete on the same footprint
    - [x] Checks: rules 165 of 165, navigation 35 of 35 after a new bake, 9 landmark routes walked, 16 roads, population render, links. Frame times, one round at 2560x1440 (Epic / default, ms): town 9.5 / 6.0, overpass 8.2 / 5.0, gate 7.9 / 5.1
    - [ ] Looks to fix: tall grass hides the foot of the overpass ramp; a plain stand-in pier shows behind the gate; the overpass's rails and lamp posts read as striped orange and green and as bamboo, not as rusted steel (Claude, from the pictures)
    - [ ] Not measured or tried: a second frame-time round, the view from the deck, 20 players at either site, a full fight among the piers, the look on a PC without the scanned art. The wardrobe road and west checks and the connected route ran before the gate's marker poles moved 50 cm
    - [ ] Two `check_wardrobe.py` runs started in the same second chose the same results folder and one crashed. Add the process number to the folder name
    - [ ] The waterfall, the dish, the lake and the hill are still plain shapes. The dish belongs to the Old-World restyle
  - [ ] **Next iteration: the Old-World restyle**, in the order set in [document 13](13-old-world-and-what-is-left.md#order-of-work). Footprints, routes and placements stay
    - [x] Fab trial for the first pass, started 2 January 2027. The owner picked 29 free listings from a shortlist of about 700 found: road surfaces, cracks and lane lines, guard rails, barriers and signs, loose scrap car parts, and one pack of modern burned-out car bodies. The Megascans whole car bodies were left out because their 1940s-50s shapes do not fit. The trial downloads them, inspects them and dresses one 120 to 150 m stretch of the High road at the Broken Overpass. "Cradle Bunker 09" is renamed in code with the same build
      - [x] Done on 2 January 2027 (`8ff44fd`, `ac1bd98`, `e96b838`): 130 m of the High road under the Broken Overpass is an old road. Asphalt crust over 47% of it with a flaking lane line, 16 lengths of guard rail (6 bent), three barriers, two unreadable signs, three sunken rusted car shells (two with a tree through them), loose doors, tyres and chunks. How it is built: [old-road.md](../unreal/design/old-road.md)
      - [x] The overpass's rails, lamps and mast are plain rust now. The stripes came from the town's copper and enamel textures
      - [x] "Bunker 09" is in the code, the map script and the map picture
      - [x] 27 of 29 listings downloaded, 19 used, 335 MB imported, outside Git. Two by matousekfoto skipped: only their personal tier is free. Without the Fab art every solid piece has a generated stand-in in the same place with the same collision
      - [x] Checks: editor and Shipping builds, rules 165 of 165, navigation 35 of 35 after a bake, 10 landmark routes, 16 roads, links. Frame time at the overpass unchanged (Epic 8.2 before, 8.46 and 8.13 after; default 5.0 before, 5.13 and 4.92 after)
      - [ ] **Owner to judge the look** before the roll-out along the High road and the western road
      - [ ] For the roll-out: more car models (all three wrecks come from two), rounder asphalt patch edges, the coarse asphalt reads as rubble up close, deck rails look orange in direct sun, generated cars are plain up close. Dropped listings: Asphalt Rubble, Road Marking, Worn Painted Road Marking, Stop Slow Traffic Sign, Weathered Concrete Barriers, Traffic Sign Pack, Freeway Props (4 GB; its lamp posts are good). Power Pole only if pylons are wanted (CC-BY, needs a credit)
      - [ ] Not measured: frame time by the cars and from the deck. `check_package.py` now also requires the road scans on a PC that has them; first run is the next package
      - [ ] A stray folder `C:\ow` with 24 preview pictures was left by a wrong path. Safe to delete
    - [ ] A kit of Old-World pieces taken from the overpass: pier, slab, wall panel, guard rail, lamp post, sign, kerb, road crust, rubble
    - [ ] The old road bed along the High road and the western road, with the first three car shells (Tripo, one model each)
    - [ ] The aqueduct by Sunreach and the Aqueduct Gate rebuilt in concrete on the same footprints
    - [ ] The Dish and its control block
    - [ ] Sunreach rebuilt on the dish's ground station, one building at a time, Lodge hall first
    - [ ] The Reach's named places: truck depot, farm silos, dam and pump house, mast
  - [ ] The skyline east of town is emptier without the painted cliff, and the stones on the hill by the aqueduct look evenly scattered
  - [ ] Two long, empty stretches to shorten or give a stop: the High road above the overpass (1:20) and the Ash stair (1:28)
  - [ ] Spread 20 players across the regions, and test a packaged server. Server memory rose from about 1.6 GB to 2.0 GB
  - [ ] Moving anything solid outside the first region needs a new navigation bake (under a minute)
- [ ] Before world stage 3: move placed objects from code into the level, then World Partition, simplified distant buildings, automatic planting and network updates limited by distance. Landscape was not needed; the ground is 132 Nanite meshes
- [ ] World stage 3: the Reach (dish, overpass, lake, hill, Sower Fields, Aqueduct Gate)
  - [ ] Boar and deer: harmless animals that share the Reach and run from players and machines
- [ ] World stage 4: Redrock (Sunk Street, tower, Raider Yard, Foundry at the end of the road)
- [ ] Enemies, following the [roster plan](10-enemy-roster.md):
  - [x] Step A: placement table (`Config/Placements.json`), levels and tiers as data, sleep and distance, groups. The Reach holds 32 machines in 17 places: packs where one circles behind, herds that stampede, Fanear pairs that never pulse together, a level 6 Alpha south of West Depot and a level 7 pass guard. With 20 players the server still makes 59.9 updates a second
  - [x] Level-gap rule: glancing blows and harder hits against machines above you, worked out for each player on the server, with the level coloured on the name plate
  - [ ] Not yet judged by a person: how the fights feel, and the duller "Glancing" sound. Twenty players spread over the whole valley is untested; the test puts them all at one machine
  - [x] Clean name plates, at the owner's request: level, name and health bar, with small coloured pips for states. The practice automaton's plate still carries its teaching words (DODGE / GUARD, EXPOSED, RESETTING)
  - [ ] Part rows for Nell for every machine. Commissions are in, and a new part is one row of data
  - [ ] Step B: the Alpha Scrap-Hound and the pass guard stand in the Reach already, as ordinary machines with higher numbers. Step B gives the Alpha its own moves (the anchored shear, calling packmates) and builds the fight at the Aqueduct Gate
  - [ ] Step C: projectiles and call for help, Shatter-Raiders, Lantern Crane, ordinary Bellow-Bulls
  - [ ] Step D: Veil Lynx
- [ ] Valley event schedule
- [ ] Alpha Playtest #1 with 5–20 friends

### Phase 4 — Dungeons, endgame and launch

**Part 12 — Dungeons and sparring.** Planned.
- [ ] Party-isolated dungeon spaces on the shared server
- [ ] Forge-Vault Alpha, Blank Hounds and the Forge-Warden (roster step E)
- [ ] Sparring ring duels

**Part 13 — Zones 3 and 4, Bunker 09 and the raid.** Planned.
- [ ] World stage 5: Frostveil Ridge
- [ ] Corrupted tier, Icebreaker and Storm-Gull (roster step F)
- [ ] Sentinel Prime, Apex tier and the Walker (roster step G)
- [ ] World stage 6: the Signal Crater and the finale
- [ ] Bunker 09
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
- [x] First-run default: High quality, 67% upscaling, frame rate capped three under the display's refresh rate. A player's own choices are kept
- [x] Oak shadows cached, and Epic's shadow detail, fog grid and upscaler history trimmed ([DefaultScalability.ini](../unreal/Calyx/Config/DefaultScalability.ini))
- [x] Measured at 2560×1440 ([results and method](../unreal/design/performance.md)): the western road went from 48 fps to 108 on Epic and 183 on the new default; the town from 92 to 110 and 181. No hitches over 25 ms
- [x] Screenshots compared: new Epic looks the same; High is slightly softer in grass and pines
- [x] Frame-limit row in Settings: Off, 30, 60, 120 and Display (three under the screen's rate). Greyed out while VSync is on
- [ ] Try the frame limit on a real window; so far it is checked on a simulated display and a private settings file
- [ ] Check how Medium and Low look and run (they now draw 58% and 50% of the screen)
- [ ] Check shimmer and ghosting while moving on High, not only stills
- [ ] Measure during a fight, with several players and over a long session
- [ ] Find the cause of the occasional spikes. So far they only showed up while other programs were busy
- [ ] Shader warm-up: a loading wait so first-time hitches don't happen during play

### Gear art and asset packs

- [x] Tripo test: Arc-Spear in common, rare and epic looks. About 230 credits. Quality reads well on the back, weakly in hand from behind. Not wired into loot
- [x] Arc-Spear shows its quality in real play: in hand, on the back and on the gear screen, for the wearer, friends and late joiners. Uncommon is the common spear with green bands; Rare has blue wraps; Epic has its own blade. Cues sit at both ends, where the camera looks. No credits spent
- [x] Tripo test: helm and pauldrons from a single design ([notes](../art/armor-looks.md)). About 115 credits. Fits the Seeker's look and reads at play distance. The helm doesn't clip. Not wired into gear
- [x] Shoulder rules: shoulder pieces hide the cape, and the mantle hides shoulder pieces
- [ ] Next plate shoulders: split each between collarbone and upper arm, so the shoulder isn't bared on a backswing
- [x] Helm and pauldrons are wearable gear that other players see: a Rare or Epic Forge Visor shows the helm, and a Rare or Epic Foundry Cuirass shows the pauldrons. Epic has violet and gilded trim
- [x] One look table ([CalyxGearLooks.cpp](../unreal/Calyx/Source/Calyx/CalyxGearLooks.cpp)) and a recipe for adding a weapon ([art notes](../art/README.md))
- [ ] Gear-look follow-ups:
  - [ ] The left shoulder still opens at the furthest backswing. Needs a new split of the pauldron or an extra bone
  - [ ] The quiver's arrows touch the right pauldron
  - [ ] Uncommon heavy armour looks like Common. Gloves, legs, back and the light pieces don't show quality yet
  - [ ] Helm and pauldrons on the gear screen, and with the maul and staffs, climbing and being rescued
  - [ ] Frame time with 20 players in Epic gear (about 230,000 triangles at middle distance, calculated, not measured)
- [x] Pulse Staff and Mender Staff show their quality: four looks each, built from the scripts that made the present staffs. No credits spent. A second player and a late joiner see them. The healer's stone and fan stay the same at every quality
- [x] Hunter Bow and Shock-Maul show their quality: four looks each, built from local scripts. No credits spent. All five weapons now show quality
- [ ] Bow and maul follow-ups: the bowstring stands 5 cm clear of the limb tips at full draw (the old bow did too); the character's body hides the maul head at the moment of the blow; check both on the gear screen
- [ ] Staff follow-ups: the casting pose hides the heads of both staffs; check the looks on the gear screen, at night and in other regions
- [ ] Gear models per quality for the full set, if the tests hold up
- [ ] Looks: dyes, appearance over gear, trophies
- [x] Look on Fab for free ground, trees, rocks, ruins, whole environments and world-building tools. Megascans are free again. Shortlist for all four regions in [art/README.md](../art/README.md#world-and-ground). Fit was judged from listing text, not pictures
- [x] First Fab trial in the Reach: scanned ground on the road, town lane and bare earth, the scanned boulder on all 145 boulders and 21 kerb blocks, and 17 scanned cliffs along the northern ridge. No measurable frame cost (town 8.3 ms at Epic and 4.8 ms at default, before and after). See [the scanned ground](../unreal/design/scanned-ground.md). The meadow barely changes because planted grass covers it
  - [x] Tree trial: 11 scanned trees beside the western road cost about 0.6 ms, nearly half of it shadows. The valley has 906 trees, so it is not replanted. The trial trees are not in the game
  - [ ] A few scanned pines and cork oaks near paths, with warmer leaves; no aspen. Measure 40 or more together first
  - [ ] Six cliffs in the centre and north-east were hidden in the last pictures, and the creek bed was never seen. No frame time was measured facing the cliffs
  - [ ] `check_package.py` now expects the scanned art in a package but has not been run
  - [x] Village pieces for Sunreach and the Medieval Village comparison: dropped on 2 January 2027. Sunreach is rebuilt on Old-World ruins instead; see [document 13](13-old-world-and-what-is-left.md#settlements)
  - [ ] Forest Strip (tree lines along roads and water) and Sandstorm FX (Redrock dust) are in the owner's library and not yet downloaded or looked at
- [ ] Later Fab batches: red sandstone cliffs and canyon ground for Redrock, snow and ice for Frostveil, volcanic rock for the Crater, concrete frames and pipes for the ruins and Foundry

### Interface redesign

The owner asked on 2 January 2027 to redesign the menus and most interface elements, in three steps, with the rework planned together after the review.

- [ ] **(now)** Research on menus, the screen during play and interface feel in MMORPGs and RPGs, done on the web by a Gemini Helium agent as the owner asked. Report: `docs/research/ui-and-menus.md`
- [x] Pictures of every screen the game has today, done 2 January 2027 (`8357dda`): 78 labelled pictures at 1920 by 1080 in `unreal/results/ui-now/index.html`, each with how it is reached and what is weak. The folder is not in Git; `scripts/ui_tour.py` makes them again
  - [ ] Main weaknesses found: much text about 11 to 14 px high (judged by eye); the opening menu, gear screen, Esc menu and fight display each have their own frames, and keys are drawn four ways; wearing a piece gives almost no confirmation, armor and weapons change on different pages, item cards list up to 11 comparison lines of equal weight; a level-up, a rare item, a purchase and a defeat each end in a small line of text
  - [ ] Not captured: changing a key binding and the lower part of the key list; the countdown after a display change; click-to-resume and connection-lost; the combat log; parties larger than two
  - [ ] Possible bug: the Lodge board promises Uncommon gear for The Last Shift, but the journal leaves it out of the reward
- [ ] Four or five HTML pages, each a different concept for the new interface, showing the same key screens (the screen during play, bag and character with equipping, map and journal, a vendor or forge, the menu). Original designs, not a copy of another game's interface
- [ ] With the owner: review the concepts, choose a direction, plan the rework

### Look polish

- [ ] **(now)** Real movement for the Seeker, started 2 January 2027: recorded locomotion and the recorded bow are done. The owner rejected the recorded spear, maul and staffs the same day (see Decided), so those four are open again
  - [x] Casting films for the Arc-Spear, done 2 January 2027 (`550d0be`): the reference and four candidates in `unreal/results/casting/spear/`, each clip as recorded. A is the Mega Spear Animation Pack with shield moves from Paragon's Terra and Steel; B is Terra; C is Greystone; D is a free sword-and-shield sample. The builder ranks A first: the only real spear moves, hits within 0.03 s of today's server times, and the shaft stays clear of her body. B to D are axe or sword work and land 0.2 to 0.6 s later. How to remake the films is in [battle-pose.md](../unreal/design/battle-pose.md)
  - [x] The owner picked A, the Mega Spear pack, on 2 January 2027 and confirmed its licence tier (see Decided)
  - [ ] **(now)** Build A into the spear: combo and Arc Slam from the clips, unstretched, numbers unchanged; shield moves keep their drawn poses, with clean joins; then a film of the real fight in the game, `unreal/results/casting/spear/built.mp4`, for the owner
  - [x] Picture of three shield sizes for the owner, `unreal/results/casting/spear/shield-sizes.png`; the owner picked 1.7 times (see Decided)
  - [ ] **(now)** Build the bigger Kinetic Shield after the spear: mesh, a little more distance from the arm so it clears the cape, clearance in every pose and running, the guard from the game camera looking level, up and down
  - [ ] Later, with the owner: recorded shield moves. Every set's were slower than the server (Guard 0.27 s against 0.15, Shock Lunge 0.25 against 0.15, Pulse Taunt 0.30 against 0.10, Aegis Dome 0.50 against 0.15). The game takes the back of her left hand as the shield's face; a recorded shield clip needs the recorded direction
  - [ ] Then the same for the Shock-Maul, the Pulse Staff and the Mender's Staff
  - [x] Phase 1, locomotion from the Game Animation Sample, done 2 January 2027 (`658d851`, `8468c5c`): 364 clips converted to our mannequin by `scripts/motion_import.py` and chosen by our own matcher in C++. Walk, jog, sprint, starts, stops, turns and landings are a person's; idle shifts weight; the chest stays on the aim while strafing. The clips stay out of Git, and without them the older movement plays and the log says so
  - [x] The Seeker's body holds up in the deepest poses: no pinched shoulders, elbows, hips or knees. No repainting needed
  - [x] Measured: worst planted-foot wander 1.3 cm before and 1.4 after; town frame 9.25 to 9.27 ms before and 9.27 to 9.33 after; posing one Seeker 0.11 ms typical. Twenty Seekers worked out at about 2.2 ms of processor time a frame, not run
  - [ ] Open from phase 1: a foot jumps 9.9 cm in one frame when a shield strafe turns into a step back (7.0 before); 5.3 cm slide when stopping after a dodge; a foot slides at up to 369 cm/s in a fast reversal; the sprint leans no further than the jog; twenty Seekers not actually run with the new motion
  - [x] The shoulder cape hangs and follows the arm late (`ee71539`); it copied the upper arm like a plate and folded up in a sprint. Seen in the packaged game. `check_roles.py` 10 of 10 and the staffs in hand run with the new movement
  - [x] `check_combat.py --render` failed now and then with "Aegis Dome failed to deploy": a fault in the check, not the game (`ed80adc`). It pressed Dome inside the second all skills share after Arc Slam, and never again. It waits now: 5 of 5 runs pass, 3 of 7 failed before
  - [x] Faults the owner found playing the 03:15 build on 2 January 2027, fixed the same day (`d273376`). Stills are in `unreal/results/motion-phase1/faults_*`, and `check_stride.py` now measures each
    - [x] "going back is completely broken": on an about-turn the turning side was chosen anew every frame, so she stuck and ran backward. Chest against the way she runs, forward then back: 164 degrees before, 9 now
    - [x] The jump: the running jump played a clip for stepping off a ledge, and the standing one squatted in the air. The hips rose 99 and 118 cm, now 88 and 92. After a standing jump she took 6 steps on the spot over 1.7 s; now 1 step, at rest after 0.3 s. The landing crouch is shallower
    - [x] Hands in the sprint: the hand targets lay on a path 3% too long, so the arms were pulled ahead and snapped back. Largest one-frame hand jump 19 to 25 cm before, under 3 now. Checked with spear and bow; maul and staffs not checked
    - [ ] For the owner to judge in play: the capsule's jump is still 117 cm. If it still feels too high, that number is what is left to change
    - [ ] Anyone else who has the clips runs `scripts/motion_import.py` once more to get the corrected hands
  - [x] Phase 2, the Hunter Bow from Paragon, done 2 January 2027 (`a7999f6`, `6f401a1`): Sparrow's animations, converted to our skeleton and fitted to the weapon's timing. She raises the bow, draws to the cheek and lets go; Fire, Frost, Tearblast and Volley each have their own release; it works standing, strafing, backing away and aiming up or down. Bow at most 0.4 degrees off the aim as the arrow leaves (6.2 before); largest one-frame hand jump 18 cm (37 before). The clips are in `Content/Hunt/LocalKits/Bow`, out of Git; without them the drawn poses play
  - [x] The recorded shots look right from a friend's screen, standing and strafing, with Fire, Frost and Tearblast. Volley not seen there
  - [ ] Open from the weapons: the Paragon packs' dodges and hit reactions not compared with ours; in Volley she leans back and looks up steeply for a moment; these keep their drawn poses: Guard, Shock Lunge, Pulse Taunt, Aegis Dome, the maul's charge, Whirlwind Surge, Overdrive, loading Pulse Lob, Overload Beam and Heal Beam; without their kit only the spear and the maul were run
  - [x] The Arc-Spear from Paragon: Feng Mao, done 2 January 2027 (`07a5f9f`): the left-click combo is three wide two-handed sweeps, and Arc Slam chops down from over the head. Both hands stay on the shaft. Guard, Shock Lunge, Pulse Taunt and Aegis Dome look as before, because Feng Mao carries no shield. Fight film passed for all five weapons; largest hand jump 18.1 cm (limit 24). Seen from a friend's screen, except the fourth skill. Clips in `Content/Hunt/LocalKits/Spear`, out of Git.
  - [ ] For the owner to judge in play: damage, reach and timing are unchanged, so the spear's sweeps now look wider than what the server hits
  - [x] The Shock-Maul from Paragon: Kwang, done 2 January 2027 (`41ca3fc`): two heavy swings on the left click, Charged Smash over the head into the ground, Breaker Leap ending in the same slam, Rending Cleave a wide rising sweep. Charging up, Whirlwind Surge and Overdrive keep their drawn poses. The Smash and Leap use Feng Mao's slam, because Kwang's swept past behind her; the import limits how low the hips go. Fight film passed, largest hand jump 15.4 cm (limit 24); `check_roles.py` with five players 10 of 10. The spear's Arc Slam uses the same slam and now lands in front. Clips in `Content/Hunt/LocalKits/Maul`, out of Git
  - [x] The slam no longer reads as a collapse (`ac0ae3d`): her hips stay above 74 cm instead of 62 and her back is 20 degrees straighter, with the maul's face still on the ground
  - [ ] Open from the maul: in the Leap one foot is a little off the ground when the shock appears
  - [x] The Pulse Staff from Paragon: Gideon, done 2 January 2027 (`ac0ae3d`): Pulse Bolt is two casts that take turns; Blaze Bomb and Shock Tether are quick versions of them; Pulse Lob is thrown from over the shoulder; Cryo Nova raises the staff and brings its head down to the ground. Overload Beam and loading the lob keep their drawn poses. Fight film passed: largest hand jump 18.2 cm (limit 24), feet wander 1.3 cm at most (limit 3); `check_roles.py` 10 of 10. Staff and bow seen from a friend's screen with all four skills each, Volley included. Clips in `Content/Hunt/LocalKits/Pulse`, out of Git
  - [x] The Mender's Staff from Paragon: The Fey, done 2 January 2027 (`abf3f37`): Mender Bolt is two casts that take turns; Verdant Circle and Revive Beacon lift the staff overhead; Purge Pulse and Hunter's Mark are casts to the front; Heal Beam keeps its drawn pose. She floats, so only her upper body is used on our own stance. Fight film passed, largest hand jump 13.9 cm (limit 24). Clips in `Content/Hunt/LocalKits/Mender`, out of Git
  - [x] All five weapons seen from a friend's screen with all four skills each, Volley and Overdrive included
- [x] New moves the owner asked for on 2 January 2027: slide and vault, done the same day. The record is [traversal-moves.md](../unreal/design/traversal-moves.md). Design by Claude; the numbers are starting points. The record will be `unreal/design/traversal-moves.md`
  - [x] **Slide,** done 2 January 2027 (`08ffbaf`): sprint, then Left Ctrl (can be rebound). It starts at the speed she has and never adds speed on the flat: about 1.2 s and 6 m. Downhill it is faster and longer, up to 1100 cm/s. It cannot start on a climb steeper than 10 degrees. Jump, dodge or an attack ends it; a jump keeps the speed. She is low enough to pass under things 1.1 m high. No protection from damage: the dodge stays the defensive move
  - [x] **Vault,** done 2 January 2027 (`58a4c14`): Jump toward a low obstacle (40 to 120 cm high, up to 120 cm deep) takes her over it at speed. It only goes over, to ground at about the same height, never up onto something
  - [ ] Only on the solid world, never on machines, players or the valley's invisible walls. The server decides; friends see the same move
  - [x] Slide measured by `check_traversal.py --alone`, 12 of 12: 637 cm in 1.23 s on the flat, 1260 cm in 1.92 s downhill, refused on a steep climb, passes under a 1.1 m beam, a jump out works. With 100 ms of lag and forced corrections the owner's own screen moved 0.0 cm during slides and the friend saw the same slide
  - [ ] Open from the slide: the pose is made by code until the recorded clips come
  - [ ] **An older fault in the dodge, found by the slide's lag test on 2 January 2027:** when the server corrects her position during a dodge, she is shifted by up to 133 cm on her own screen. With 100 ms of lag and one move in ten corrected by force, 11 of 24 dodges out of a plain sprint shifted by more than 5 cm, and 7 of 12 out of a slide. She ends in the same place on every screen. Likely cause, not proven: the dodge starts from its own message and not from a move, so the server can start it a few moves early or late. Measured on today's code only; that the slide did not cause it comes from reading the change. Without forced corrections it did not show, so a player sees it only when a real correction lands in a dodge. Not started
  - [ ] Also seen about once in 20 turns under forced corrections: a one-frame shift of 12 cm at a sprint
  - [x] Vault measured by `check_traversal.py`, 24 of 24 alone (12 for the vault): over a real block of the Reach in 0.5 s, 735 cm/s in and out at a sprint. Refused, with a normal jump instead: too deep, too high, too low, higher ground or a wall behind it, and the valley's invisible wall. Two players with 100 ms of lag passed: the owner moved 0.0 cm, the friend within 0.3 cm of the server. Navigation, landmarks, guests and stride checks passed with both moves in
  - [ ] Changed from the design, by the builder: the reach is 80 cm or 0.2 s of travel, whichever is further; she lands as far on as her speed needs so she does not slow down; she needs 150 cm/s and to be within 40 degrees of square
  - [x] Recorded clips for the slide and the vault, done 2 January 2027 (`841f572`): four clips from the Game Animation Sample in `Content/Hunt/LocalMotion/Moves`, brought by `scripts/move_import.py`. Without them, or with `calyx.MoveClips 0`, the code-made poses play. `check_traversal.py --alone` 25 of 25, including a run at a live Scrap-Hound: no vault, a normal jump. Her palm reads as resting on a real boulder
  - [ ] Open: the clips not yet watched in the packaged game; the slide with the bow in hand not seen in pictures; the slide's pose on a steep slope hidden by tall grass; on a rounded stone her palm may hover some centimetres; a one-frame shift of 12 cm now and then at a sprint under forced corrections, cause not found

From a checklist of rendering terms the owner shared on 1 January 2027. Most of it is already in the [craft standards](05-craft-visuals-and-game-feel.md) or comes with Unreal. These are the parts the game doesn't have yet. None is urgent.

- [ ] Subsurface scattering on skin and on leaves against the sun
- [ ] Decals: dirt and wear where buildings meet the ground, scorch marks from big hits
- [ ] A soft rim light on characters in dim places
- [ ] Depth of field behind the gear screen and the opening menu only, never in combat
- [ ] Tripo prompts: name the surface and shape cues (edge wear, weathering, panel seams, bevelled edges, silhouette). Leave lighting and camera words out, because baked light ruins a game model

### Housekeeping

- [x] Commit this round locally
- [x] New playable build, verified: loot, gear screen, new Sunreach and the lag fix together
- [x] Debug menu on F9 for testing. Character (level, experience, shards, gear, no damage, no cooldowns, damage multiplier), world (travel to 21 places, fast movement), machines (spawn by kind, level and rank; freeze, reset, remove; show state), live combat numbers, jobs and town, and readouts. Works only where the server was started with `-CalyxDebug`, which the three play launchers pass; saved changes are written to the audit log; "DEBUG" shows while a toggle is on
  - [x] Level-gap rows: the debug menu can change the level gap while you play
  - [ ] Try F9 in the next packaged build. The Shipping code compiles; the menu has not been opened in a packaged game
  - [ ] No time-of-day row: the game has one fixed sun
  - [ ] Never start a server with `-CalyxDebug` if friends reach it through a tunnel program on the host; they would count as local players. Use no flag for a hosted server
- [x] Documents for new contributors: the background research is in `docs/research/background`, cleaned; documents 01 to 08, the setup guide, the art notes and 18 design notes agree with the game; [docs/README.md](README.md) is the way in; `unreal/scripts/check_links.py` checks every link
- [ ] Second document pass when the current builds land: `valley.md` still says no machines stand past the first region, and the new notes on machine placement and the debug menu are not committed yet
- [ ] Combined build and full checks of `main`. Everything the build needs is committed as of 19:25 on 1 January 2027, and the shared folder builds with 162 of 162 rules tests. No commit has been built from a fresh copy yet
- [x] New playable build, packaged on 1 January 2027 at 22:31 from `4ed6363` and verified (272 staged files, 165 network samples). It has the town board, gear looks, valley, frame-limit row, commissions, populated Reach, level rule, combat pacing, debug menu, machine tuning, scanned ground and the planted Reach. Not in it: the shorter grass round the West Depot machines
- [x] Packaged again on 2 January 2027 at 00:03 from `89e9a54`, verified (272 staged files, 148 network samples). It adds the West Depot grass fix, the plant model repair and the far tree version
- [x] Packaged again on 2 January 2027 at 01:23 from `3633b0e`, verified (272 staged files, 138 network samples). It adds the Broken Overpass and the Aqueduct Gate as real structures, the stronger machines' reconnect check and the run-sharing scripts. The gate's stone look is provisional; see [document 13](13-old-world-and-what-is-left.md)
- [x] Packaged again on 2 January 2027 at 12:17 from `06a5eb2`, verified (736 staged files, 156 network samples). Only the bow's kit is staged; the spear, the maul and both staffs fight with the drawn poses again
- [x] Packaged again on 2 January 2027 at 06:30 from `ee71539`, verified (756 staged files, 162 network samples). It adds the recorded Mender's Staff and the hanging cape; all five weapon kits are staged
- [x] Packaged again on 2 January 2027 at 06:01 from `ac0ae3d`, verified (752 staged files, 158 network samples). It adds the recorded Pulse Staff and the straighter slam
- [x] Packaged again on 2 January 2027 at 05:47 from `41ca3fc`, verified (747 staged files, 152 network samples). It adds the recorded Shock-Maul and Arc Slam landing in front
- [x] Packaged again on 2 January 2027 at 05:37 from `841f572`, verified (741 staged files, 160 network samples). It adds the recorded Arc-Spear and the recorded slide and vault
- [x] Packaged again on 2 January 2027 at 05:04 from `58a4c14`, verified (732 staged files, 155 network samples). It adds the vault on the jump key
- [x] Packaged again on 2 January 2027 at 04:44 from `6f401a1`, verified (732 staged files, 157 network samples). It adds the three movement fixes, the slide on Left Ctrl and the recorded Hunter Bow
- [x] Packaged again on 2 January 2027 at 03:15, verified (724 staged files, 159 network samples, 1.8 GB). It adds the old road under the Broken Overpass and the first recorded movement for the Seeker (364 clips from the Game Animation Sample). It was built from `ca0671f` plus the animation builder's work before that was committed; the builder commits it next
- [ ] Try F9 in the packaged game; nobody has opened the debug menu in a packaged build yet
- [x] Let more than one Unreal run at a time, as the owner asked on 1 January 2027: two game checks at once in separate slots with their own ports and saves; builds, cooks, imports and packaging keep the machine to themselves; timed and 20-player runs ask for quiet; a run that finds no slot waits instead of failing. Designed now, switched on once tonight's two builders have finished
  - [x] Done on 2 January 2027 (last commit 479a36a). Two checks side by side, settable from one to three; builds, cooks, packaging, imports, bakes, timed runs and groups of more than four players run alone; the owner's play comes first; a check short of memory stops and starts again alone. Everyone who pulls must rebuild the editor
  - [x] Measured with VALORANT, a browser and Discord open: gear looks and valley checks took 180 s one after the other and 111 s and 174 s together, with the same results. RAM is the limit: larger pairs (forge beside machines) do not fit
  - [x] `check_return.py` fitted to the stronger machines: the fight is normal until the reconnect is verified, then the Hound is finished with the debug damage setting
  - [ ] Repeat `check_fights.py` now that navigation is baked for the landmarks. Its last run used unbaked navigation and lost one of 12 Sower herd fights
  - [ ] Not yet run since the change: a third clean pair, two drawing checks together, three slots, a real give-way-and-restart, the owner's priority with the real game, and `check_party.py`, `check_profiles.py`, `check_desktop.py`, `check_wardrobe.py`, `check_town.py` and the hunt test

## Reference

- [Economy and loot research](research/economy-and-loot.md): what shards should buy, ranked, and gaps in the loot design
- [Performance research](research/performance.md): ranked fixes to test
- Independent code review of the loot and shop code, 1 January 2027: no duplication or profit loops found; its fixes are listed under Part 6
