# 03 — Calyx technical architecture

**Calyx runs on Unreal Engine 5.9, in C++.** One world server decides what happens for up to 20 friends. Everyone sees the same machine lose a jaw, can join in after the fight starts and receives the rewards they earned. A population of 150 to 300 active machines and people is a later target to measure.

[Where the project stands](08-unreal-migration.md) · [Build and play](../unreal/README.md) · [Private hosting](07-platform-and-hosting.md) · [Build plan](04-master-build-plan.md)

## 1. What runs today

| Piece | Where it lives | Current limit |
| --- | --- | --- |
| Desktop game | [Calyx](../unreal/Calyx/Calyx.uproject), one C++ runtime module and one map that holds the whole valley | A staged Windows Shipping client plays solo. |
| World authority | [Game mode and controller](../unreal/Calyx/Source/Calyx/CalyxWorld.cpp), character movement, replicated players and machines | Solo play runs in one process. Two local windows connect to an editor process without graphics, on the same PC. A packaged server is not built yet. |
| Machines | [Scrap-Hound](../unreal/Calyx/Source/Calyx/ScrapHound.cpp), [Fanear and Sower](../unreal/Calyx/Source/Calyx/ReachMachine.cpp), [Bellow-Bull](../unreal/Calyx/Source/Calyx/BellowBull.cpp), breakable parts and elemental effects. Numbers come from [Machines.json](../unreal/Calyx/Config/Machines.json) | Levels, groups and placing machines from a table are being built. |
| Combat | [Weapon simulation](../unreal/Calyx/Source/Calyx/CalyxCombatComponent.cpp), [server strikes](../unreal/Calyx/Source/Calyx/CalyxStrikes.cpp), [threat](../unreal/Calyx/Source/Calyx/CalyxThreat.cpp), [support](../unreal/Calyx/Source/Calyx/CalyxSupportComponent.cpp) and [attack warnings](../unreal/Calyx/Source/Calyx/HuntTelegraph.cpp). Numbers come from [Weapons.json](../unreal/Calyx/Config/Weapons.json) | Five weapons share two equipped slots. The new [weapon pace](12-combat-pacing.md) is being built. |
| Foundry | [Passage](../unreal/Calyx/Source/Calyx/CalyxPassage.cpp), [yard](../unreal/Calyx/Source/Calyx/FoundryYard.cpp), [rescues](../unreal/Calyx/Source/Calyx/CalyxRescue.cpp) | Everyone in the world shares one yard and one encounter. The server scales the Bull by the players in the yard. |
| Valley | [Shared ground and solids](../unreal/Calyx/Source/Calyx/ReachTraversal.cpp), [the wider valley](../unreal/Calyx/Source/Calyx/CalyxValley.cpp), [Sunreach](../unreal/Calyx/Source/Calyx/SunreachCamp.cpp), [relay trail](../unreal/Calyx/Source/Calyx/RelayTrail.cpp) | 1.4 km across and all loaded at once. Only the Emerald Reach is furnished. See the [world plan](09-world-plan.md#how-we-get-there-in-unreal). |
| Saved Seekers | [Server-owned slots](../unreal/Calyx/Source/Calyx/CalyxProfileComponent.cpp), [save file](../unreal/Calyx/Source/Calyx/CalyxProfileStore.cpp), [item rules](../unreal/Calyx/Source/Calyx/CalyxGear.cpp), [loot rolls](../unreal/Calyx/Source/Calyx/CalyxLoot.cpp), [crafting](../unreal/Calyx/Source/Calyx/CalyxCraft.cpp), [town projects](../unreal/Calyx/Source/Calyx/CalyxTown.cpp), [jobs](../unreal/Calyx/Source/Calyx/CalyxJobs.cpp) | A world has up to 20 local slots and anyone at the PC may pick a free one. Signing in with an account is not built. |
| Guests | [World admission](../unreal/Calyx/Source/Calyx/CalyxGuestWorld.cpp), [roster and chat](../unreal/Calyx/Source/Calyx/CalyxSocial.cpp), [invitations](../unreal/Calyx/Source/Calyx/CalyxParty.cpp) and [reconnect](../unreal/Calyx/Source/Calyx/CalyxGuestSession.cpp) | A disconnected guest's place is held for 12 seconds. Guest mantles and salvage live in an [in-memory ledger](../unreal/Calyx/Source/Calyx/CalyxHuntLedger.cpp) and end with the world. |
| Appearance | [Seeker variants](../unreal/Calyx/Source/Calyx/SeekerKin.cpp), [wardrobe](../unreal/Calyx/Source/Calyx/SeekerWardrobe.cpp), [loom](../unreal/Calyx/Source/Calyx/CalyxFitting.cpp) and weapon attachments | Guests get an outfit by seat. A saved Seeker chooses one and can restyle in Sunreach. |
| Delivery | [Game](../unreal/Calyx/Source/Calyx.Target.cs), [editor](../unreal/Calyx/Source/CalyxEditor.Target.cs) and [server](../unreal/Calyx/Source/CalyxServer.Target.cs) build targets, [Windows packaging](../unreal/scripts/package.ps1) | The server target needs an engine source build and has not been checked on a host. |

An earlier [browser build](../README.md#threejs-reference) is paused and kept as a visual and behaviour reference. Nothing in the Unreal game needs it to run.

## 2. Ownership and data flow

This is the intended private release. Local saves and short guest reconnects work today. The login service, private host and offsite backups are planned. WAL is write-ahead logging, the SQLite mode that lets reads continue during a write.

```text
Desktop client  ── sign-in ──> Private login service ── allowlisted identity
       │                                     │
       └── input and session admission ──> Unreal dedicated server ──> SQLite WAL
               <── replicated world ──────┘             │                   │
               <── private inventory and journal ──────┘              offsite backup
```

- **One simulation.** Use a single headless Unreal process for game time, movement validation, damage, AI, objectives and rewards. Parties are social groups within the same world. The person who starts a hunt can leave. Give each dungeon party its own reserved space inside this world, because [server travel](https://dev.epicgames.com/documentation/en-us/unreal-engine/travelling-in-multiplayer-in-unreal-engine) would move everyone. Test five inside and fifteen outside with both groups active.
- **Client.** Send movement and action intent. Use Unreal character movement for local prediction, server corrections and smoothing remote characters. Predict responsive animations and let the server confirm the outcome. Keep foliage, presentation, audio, hit reactions and UI on the rendering clients.
- **Server.** Validate action sequence, cooldown, resource cost, range, direction, line of sight and invulnerability against the authoritative pose and time. Drive active attacks and machine phases from server state. Carry durable outcomes in replicated properties and transient effects in events. A dropped effect must never erase a hit or reward.
- **Rates.** The [local config](../unreal/Calyx/Config/DefaultEngine.ini) asks for 60 server updates a second. Profile actual frame time, outbound traffic and corrections with 20 simultaneous players before setting production rates. Prioritize nearby enemies, party members and projectiles. Sleep distant actors where appropriate. Keep all 20 visible and relevant in the same encounter.
- **Persistence.** Give the game server one ordered writer for durable changes. Keep database and backup work off the simulation thread. Publish economic results after commit. The login service supplies identity and admission only.

## 3. Content and social rules

Use stable content IDs for weapons, parts, gear, people, jobs and zones. Weapons, machines and jobs are JSON files under [Config](../unreal/Calyx/Config). [weapon_data.py](../unreal/scripts/weapon_data.py) and [machine_data.py](../unreal/scripts/machine_data.py) turn the first two into C++ tables. Run both with `--check` after a tuning change. The game reads the job file when it starts. Keep a definition separate from the item a player owns and from a character's progress on a job.

Distances in code are Unreal centimetres with Z up. The server and the client load the same ground and solids.

Guest names and party tags are one readable line of 1 to 20 characters. Chat allows 200 characters a message, five messages in four seconds and 60 lines of history. The server routes private party messages by its own membership list. Open tags are a separate, public grouping, and a matching tag never grants entry to an invited party. A display name or outfit is never proof of identity.

## 4. Accounts, characters and persistence

Saving works today for local play. Signing in with an account is planned.

**The save.** The world uses SQLite in [WAL mode](https://www.sqlite.org/wal.html) with full synchronization. A single worker owns the connection and a second local world cannot open the same save for play. The [WinSQLite adapter](../unreal/Calyx/Source/Calyx/CalyxSql.cpp) uses the system library for disk locking and shared memory. Saves are in `%LOCALAPPDATA%\Calyx\Local\Reach.sqlite`.

Each saved character has a 30-second checkpoint and an orderly close path. Restoration checks the destination and falls back to safe ground. Every change to gear, shards, salvage, crafting, jobs or town projects runs in one immediate transaction (`BEGIN IMMEDIATE`) together with its audit entry. A grant receipt prevents a retry from awarding an item twice. An older checkpoint cannot replace later inventory progress. [The local checks](../unreal/README.md#local-checks) use fresh databases separate from the player’s save.

**Save upgrades.** The [profile store](../unreal/Calyx/Source/Calyx/CalyxProfileStore.cpp) holds the version number (`ProfileSchemaVersion`) and every upgrade step. It copies the save before upgrading. The backup sits beside it, named for the first step it needed, such as `Reach.sqlite.pre-v6.bak.sqlite`, with a number added if that name is taken. If the copy fails, the upgrade stops. An older game cannot open a newer save, so use the current client and server together.

| Table | Purpose |
| :--- | :--- |
| `accounts` | One row for each local slot, 1 to 20. Has room for a Discord identity, a role and an allowlist flag |
| `sessions` | Who holds which account now, by token digest |
| `characters` | Name, appearance, level, experience, shards, salvage, health, stamina, position and checkpoint |
| `weapon_mastery`, `professions` | Level and experience for each of the five weapons and four skills |
| `items` | Each owned piece: quality, item level, bonus stats, coils, a waiting retune, and whether it is worn or in the pack |
| `machine_parts` | Counts of parts such as Bull valves |
| `journals`, `journal_jobs` | The pinned job, map discoveries and progress on each job |
| `world_state` | Relays restored for the whole world |
| `town_projects`, `town_gifts` | What the town has collected, and who gave |
| `grant_receipts` | One receipt for each reward, so a retry never pays twice |
| `audit_log` | Every change to gear or money, with its source. Only ever added to |

**Jobs.** The server checks distance, sight and player state. The character's journal, rewards, revision and a unique turn-in receipt (`job:<id>:<run>`) commit together. A private discovery bit unlocks the ford on that Seeker's map. A separate world bit keeps the repaired ring lit for other players. The three practice beacons last for the session.

**Hosted play, planned.** Sign-in uses a Discord allowlist and the system browser. Bind a short-lived admission grant to the account and the world. Verify it on the server, authorize character ownership and keep service credentials out of the player build. The shared guild vault and trading between players also still need building. `items` already accepts a vault as an owner. Give every new transaction the same receipt and audit guarantees.

### Identity, equipment and combat replication

- Bind character selection to the signed-in account. Create the character, starter equipment and audit records together. Validate names and cosmetic IDs on the server. Keep the internal identity stable across display and appearance changes.
- Share only the selected appearance and visible parts of an outfit. Keep bag contents, item IDs, rolled stats and the journal private. Derive effective stats from server inventory and mastery data.
- Replicate authoritative health and statuses as state. Send one short-lived combat event per impact with an event ID, source, target, amount, contact point and result flags. Reconcile local marker feedback with the confirmed event so reconnecting or receiving a repeated update never doubles a number.
- Give each breakable machine component a stable part ID, model joint, collider, break threshold, affected attacks and salvage rule. Update the intact-parts mask, targetable colliders and allowed moves on the same server tick. A late joiner sees the damaged pose and missing geometry without replaying the detachment or awarding salvage again.
- Store objective progress per character. Finish a job run, grant its rewards, open the next job and record the grant in one immediate transaction.

## 5. Art, equipment and source control

### 3D asset pipeline

For new models, **Tripo Studio generates the complete design and an agent prepares it for Unreal**. Start with the [art notes](../art/README.md) to check for an existing base and preserve the scale and materials of the world. The agent can derive variants, repair existing gear and animate mechanisms locally from the same base.

1. **Prepare a whole-model reference.** Show the complete original design, head to toe or nose to tail, with room around the silhouette and gaps between moving parts. A neutral rest pose helps with rigging. Keep inspiration screenshots private.
2. **Generate the entire model in one job.** Use [Tripo Studio MCP](https://github.com/Tripo-Developer/Tripo-Studio-MCP) through OAuth. Keep job identifiers and raw exports local. Record the input, settings and cost estimate. Retrying a dropped response uses the original request key. The Studio subscription and [API balance](https://www.tripo3d.ai/help/api-plugins/tripo-studiotripo-api) are separate.
3. **Clean and rig the model in Blender.** Preserve the complete reference, then split a working copy into the base, removable equipment, rigid mechanisms and breakable parts. Build hidden surfaces and attachment points. Preserve the source units and document the conversion to Unreal centimetres, the rest pose and explicit collision shapes. Check every part through a turn, stride, jump and roll.
4. **Keep what the next artist needs.** Document measured proportions, material response, pivots, weights and repairs. Save reusable tools under `art/`. A later variation should start from that work locally.
5. **Import the optimized version.** Keep reusable Blender tools under `art/` or `unreal/scripts/`, prepared inputs under `unreal/assets/` and game packages under `unreal/Calyx/Content/`. Check material channels, texture streaming, skinning and collision at the actual camera distance. Test packaged assets on a second desktop. Players need no modeling service or account.

### Rendering equipment

The [slot rules](02-gameplay-systems.md#equipment-on-the-character) say what each slot shows. The [wardrobe](../unreal/design/wardrobe.md) and [armory](../unreal/design/armory.md) notes describe the pieces.

1. **Define each piece.** A wearable item template references a visual ID. The client catalog maps that ID to a slot, geometry, material and dye masks, covered body regions, attachment joints and simpler distant models. Validate every wearable against its slot and supported body builds at content build time.
2. **Dress one skeleton.** Bind fitted garments to the existing skeleton and attach hard plates, weapons and accessories to named joints. Swap only affected parts. Hide covered pieces of the base outfit, choose a hair variant compatible with the headgear, and fit the cloak behind the weapon harness. Recompute coverage on removal. Animation, colliders and movement stay unchanged.
3. **Preview locally.** Dress a separate preview copy with the same rendering code. Cancelling a preview or rejecting a change leaves the live model and inventory untouched.
4. **Confirm on the server.** Validate ownership, slot, level and bag capacity. Commit the inventory move, equipped item IDs and audit entry together. Derive stats and visible parts from committed equipment. A failed move changes neither.
5. **Show the outfit to the party.** On join, reconnect or zone transfer send the character's appearance, five visual armor IDs, two weapon visuals, active hand, dye choices and helmet visibility together. Send changes only on revision. Ignore late asset loads from older revisions and reuse cached meshes and materials across characters. Fall back to the clothed base for a missing piece.

Keep source art, optimized exports and engine packages separate. Project-owned binary assets are in Git LFS (Large File Storage), so install it before cloning. Restore the matching Unreal template skeleton and animations from the local 5.9 installation using [the template manifest](../unreal/scripts/mannequins.json). Raw generation jobs, paid source downloads, private images, caches, engine binaries, build products and local logs stay outside Git.

## 6. Delivery and recovery

Prepare the packaged client and [dedicated server](https://dev.epicgames.com/documentation/en-us/unreal-engine/setting-up-dedicated-servers-in-unreal-engine) from compatible source and content revisions. Package the client for Windows first. The development script builds Win64. A Linux host needs a separate toolchain and server package. Check the source-built server on the proposed host before deciding its size. Keep account and world data outside build directories. Test build mismatch handling, an update and a rollback before inviting friends.

Use the [SQLite backup API](https://www.sqlite.org/backup.html) for a consistent snapshot with a trial interval of six hours, plus a snapshot before each schema change. Store a copy away from the host. Rehearse restoring characters, item ownership and job rewards into a separate world. Measure the recovery time and possible progress loss before committing to that interval.
