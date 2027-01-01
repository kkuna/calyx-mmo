# 03 — Calyx technical architecture

**Unreal Engine 5.9 is the desktop runtime.** Keep 20 friends together on one authoritative world server. Everyone can see the same machine lose a jaw, join in after the fight starts and receive the rewards they earned. The larger population of 150–300 active machines and NPCs is a later target to measure.

[Migration status](08-unreal-migration.md) · [Build and play](../unreal/README.md) · [Private hosting](07-platform-and-hosting.md) · [Build plan](04-master-build-plan.md)

## 1. What runs today

| Piece | Implementation | Current limit |
| --- | --- | --- |
| Desktop game | [Calyx](../unreal/Calyx/Calyx.uproject), C++ runtime module, the Reach and Foundry in one world, Unreal animation, lighting and audio | A staged Win64 Shipping client can play solo. The local server uses editor game mode. |
| World authority | [Game mode and controller](../unreal/Calyx/Source/Calyx/CalyxWorld.cpp), character movement, replicated players and machines | The launcher's solo mode runs in one process. Two local windows can connect to a headless editor process on loopback. |
| Hunt | [Scrap-Hound](../unreal/Calyx/Source/Calyx/ScrapHound.cpp), [Fanear and Sower](../unreal/Calyx/Source/Calyx/ReachMachine.cpp), breakable parts, elemental effects and [participant loot](../unreal/Calyx/Source/Calyx/HuntPlayerComponent.cpp) | The [SQLite ledger](../unreal/Calyx/Source/Calyx/CalyxHuntLedger.cpp) records each guest’s mantle and salvage claims in memory for this world. Restarting the server clears it. |
| Foundry | [Terrace passage](../unreal/Calyx/Source/Calyx/CalyxPassage.cpp), [Bull](../unreal/Calyx/Source/Calyx/BellowBull.cpp), [attack warnings](../unreal/Calyx/Source/Calyx/HuntTelegraph.cpp), [revives](../unreal/Calyx/Source/Calyx/CalyxRescue.cpp) | Players in the same world share one yard and one encounter. The server counts players in the yard for scaling. Each Seeker earns at most one share per Bull by dealing damage, rescuing a player who dealt damage, or restoring 20 missing HP in total to allies who damaged it in the 15 seconds before each heal. |
| Valley | [Shared ground and solids](../unreal/Calyx/Source/Calyx/ReachTraversal.cpp), [relay trail](../unreal/Calyx/Source/Calyx/RelayTrail.cpp), workshop, ford and a peaceful Reedbinder | The player route spans the clearing, creek and terrace. The valley rim bounds the playable area. |
| Guests | [World admission](../unreal/Calyx/Source/Calyx/CalyxGuestWorld.cpp), [roster and chat](../unreal/Calyx/Source/Calyx/CalyxSocial.cpp), [invitations](../unreal/Calyx/Source/Calyx/CalyxParty.cpp), private group chat, open tags, mute and [reconnect](../unreal/Calyx/Source/Calyx/CalyxGuestSession.cpp) | A reservation lasts 12 seconds on the same running server. The local client holds its return handle in memory. |
| Appearance | [Seeker variants](../unreal/Calyx/Source/Calyx/SeekerKin.cpp), [loom](../unreal/Calyx/Source/Calyx/CalyxFitting.cpp), shoulder drape, weapon attachments and mantle | Temporary guests get an outfit by seat. A saved Seeker uses the [wardrobe](../unreal/Calyx/Source/Calyx/SeekerWardrobe.cpp) and can restyle at Sunreach Camp. |
| Local progress | [Server-owned slots](../unreal/Calyx/Source/Calyx/CalyxProfileComponent.cpp), [item rules](../unreal/Calyx/Source/Calyx/CalyxGear.cpp), [profile store](../unreal/Calyx/Source/Calyx/CalyxProfileStore.cpp) | One Windows user can run a world with up to 20 local slots. Anyone at the machine may choose any free slot. Hosted identity is a separate milestone. |
| Combat | [Weapon simulation](../unreal/Calyx/Source/Calyx/CalyxCombatComponent.cpp), [server strikes](../unreal/Calyx/Source/Calyx/CalyxStrikes.cpp), [Training Automaton](../unreal/Calyx/Source/Calyx/CalyxTrainingDummy.cpp) and [HUD](../unreal/Calyx/Source/Calyx/HuntHUD.cpp) | [Five weapons](../unreal/Calyx/Config/Weapons.json) share two equipped slots. The server owns [threat](../unreal/Calyx/Source/Calyx/CalyxThreat.cpp) and [support](../unreal/Calyx/Source/Calyx/CalyxSupportComponent.cpp). Hit and healing feedback goes to the relevant players. |
| Deployment | [Game](../unreal/Calyx/Source/Calyx.Target.cs), [editor](../unreal/Calyx/Source/CalyxEditor.Target.cs) and [server](../unreal/Calyx/Source/CalyxServer.Target.cs) build targets | [Win64 packaging](../unreal/scripts/package.ps1) stages and tests the desktop client. The separate server target still needs an engine source build and host verification. |

The [Three.js client](../apps/client/src/main.ts), [Colyseus world](../apps/server/src/rooms/WorldRoom.ts) and [shared simulation](../packages/shared/src/index.ts) remain a playable reference. The Unreal launcher works independently of the browser server and Node. Use a second client to check what another player sees.

## 2. Ownership and data flow

The following describes the intended private release. Local saves and short guest reconnects work today. The login service, private host and offsite backups remain planned.

```text
Desktop client  ── sign-in ──> Private login service ── allowlisted identity
       │                                     │
       └── input and session admission ──> Unreal dedicated server ──> SQLite WAL
               <── replicated world ──────┘             │                   │
               <── private inventory and journal ──────┘              offsite backup
```

- **One simulation.** Use a single headless Unreal process for game time, movement validation, damage, AI, objectives and rewards. Parties are social groups within the same world. The person who starts a hunt can leave. Reserve party-isolated dungeon areas in this world. [Server travel](https://dev.epicgames.com/documentation/en-us/unreal-engine/travelling-in-multiplayer-in-unreal-engine) would move everyone. Test five inside and fifteen outside with both groups active.
- **Client.** Send movement and action intent. Use Unreal character movement for local prediction, server corrections and smoothing remote characters. Predict responsive animations and let the server confirm the outcome. Keep foliage, presentation, audio, hit reactions and UI on the rendering clients.
- **Server.** Validate action sequence, cooldown, resource cost, range, direction, line of sight and invulnerability against the authoritative pose and time. Drive active attacks and machine phases from server state. Carry durable outcomes in replicated properties and transient effects in events. A dropped effect must never erase a hit or reward.
- **Rates.** The [local config](../unreal/Calyx/Config/DefaultEngine.ini) requests a 60 Hz server tick. Profile actual frame time, outbound traffic and corrections with 20 simultaneous players before setting production rates. Prioritize nearby enemies, party members and projectiles. Sleep distant actors where appropriate. Keep all 20 visible and relevant in the same encounter.
- **Persistence.** Give the game server one ordered writer for durable changes. Keep database and backup I/O off the simulation thread. Publish economic results after commit. The login service supplies identity and admission only.

## 3. Migrating gameplay

| Existing design and evidence | Unreal implementation and check |
| --- | --- |
| [Valley layout and relay coordinates](../packages/shared/src/arena.ts) | Landmarks use Unreal centimetres and Z up. Both ends load the same ground and physical solids. The [connected route](../unreal/scripts/check_route.py) traverses the workshop stairs, creek crossing and relay terrace. |
| [Movement rules](../packages/shared/src/movement.ts) | Tune the [character](../unreal/Calyx/Source/Calyx/CalyxCharacter.cpp) and [animation](../unreal/Calyx/Source/Calyx/CalyxAnim.cpp) together. Check starts, stops, reversals, slope contact, dodge distance and aim from both cameras. |
| [Weapon tuning](../packages/shared/src/content/weapons.json) and [combat simulation](../packages/shared/src/combat/simulation.ts) | A [versioned catalog](../unreal/Calyx/Config/Weapons.json) generates native tuning for 30 actions across five weapons, plus the idle value `None`. Compare the baseline with [weapon_data.py](../unreal/scripts/weapon_data.py) and check the live fight with [check_combat.py](../unreal/scripts/check_combat.py). |
| [Guest sessions](../apps/server/src/rooms/WorldRoom.ts) | The server assigns a guest ID independent of the seat and display name. A returning guest reclaims the held pawn, including its equipment, position and combat state. The client keeps recent messages and mutes. [Short-disconnect test](../unreal/scripts/check_guests.py). |
| [Fitting](../apps/client/src/engine/fitting.ts) | Only the wearer sees the preview. The server checks proximity and item choices, then replicates the confirmed crown and guards. The saved inventory additionally checks item ownership, level and available space. |
| [Local audio library](../unreal/assets/sound/CREDITS.md) | Reuse the recordings, align footfalls with planted feet and prioritize nearby warnings over remote footsteps. See [craft targets](05-craft-visuals-and-game-feel.md). |

Use stable content IDs for weapons, parts, gear, NPCs, quests and zones. Weapon and machine definitions are versioned JSON that generate immutable C++ tables. Run both generators with `--check` after a tuning change. Separate definitions from individual item IDs and per-character quest runs. Exchange gameplay outcomes in tests across engines, leaving timing and wire formats specific to each implementation.

Keep guest names and party tags readable and single-line (1–20 characters). Preserve the browser chat limits of 200 characters, five messages per four seconds and 60 lines of history. Route private party messages by the server’s membership list. Open tags are a separate, intentionally public grouping. A matching tag never grants entry to an invited party. A display name or outfit is never proof of identity.

## 4. Accounts, characters and persistence

Private release sign-in uses the planned Discord allowlist and a system browser. Bind a short-lived admission grant to the account and the world. Verify it on the server, authorize character ownership and keep service credentials out of the player build. Guests stay local during development.

**Local implementation.** The Windows world uses SQLite in [WAL mode](https://www.sqlite.org/wal.html) with full synchronization. A single worker owns the connection and a second local world cannot open the same save for play. The [WinSQLite adapter](../unreal/Calyx/Source/Calyx/CalyxSql.cpp) uses the system library for disk locking and shared memory. The editor’s bundled file system returned `delete` when asked for WAL. Guest-only salvage uses a separate in-memory ledger.

Each saved character has a 30-second checkpoint and an orderly close path. Restoration checks the destination and falls back to safe ground. Loot, equipment, sockets, salves and cosmetics commit with their audit entries. A grant receipt prevents a retry from awarding an item twice. An older checkpoint cannot replace later inventory progress. [The local checks](../unreal/README.md#local-checks) use fresh databases separate from the player’s save.

**Local save upgrade.** The [profile store](../unreal/Calyx/Source/Calyx/CalyxProfileStore.cpp) takes a snapshot before upgrading. The sibling backup uses `Reach.sqlite.pre-v2.bak.sqlite` for two-weapon saves and `Reach.sqlite.pre-v3.bak.sqlite` for five-weapon saves, with a numbered fallback. Failure to make the backup stops the upgrade. Both paths end at version 3. The first preserves spear and bow mastery and adds three tracks starting at zero XP. Existing characters receive an empty private journal. Use the current client and server together.

**Road jobs.** The server checks distance, sight and player state. The character's journal, rewards, revision and a unique turn-in receipt (`job:<id>:<run>`) commit together. A private discovery bit unlocks the ford on that Seeker's map. A separate world bit keeps the repaired ring lit for other players and loads when the first profile opens. The three practice beacons remain session-only.

**Hosted design.** The following table outlines the intended service. The current [schema](../unreal/Calyx/Source/Calyx/CalyxProfileStore.cpp) uses local slot numbers. Discord identities, a shared vault, quests and town upgrades still need their own migrations. Give new durable transactions the same receipt and audit guarantees.

| Table | Purpose |
| :--- | :--- |
| `accounts` | `id`, `discord_id` (unique), `display_name`, `avatar_url`, `role` (`player` / `gm`), `allowlisted`, `preferences_json` |
| `sessions` | `token_digest`, `account_id`, `issued_at`, `expires_at`, `revoked_at` |
| `characters` | `id`, `account_id` (unique for the first release), `name`, `name_key` (normalized, unique), `appearance_version`, `appearance_json`, `level`, `xp`, `shards`, `hp`, `stamina`, `zone_id`, `pos_x/y/z`, `safe_zone`, `safe_pos_x/y/z`, `checkpoint_revision`, `primary_weapon_uid`, `secondary_weapon_uid`, `armor_slots_json` |
| `weapon_mastery` | `(character_id, weapon_type)` → `level`, `xp` |
| `professions` | `(character_id, profession_type)` → `level`, `xp` |
| `items` | `uid` (UUID), `owner_type` (`inventory` / `equipped` / `guild_vault`), `owner_id`, `template_id`, `rarity`, `quantity`, `coils_json`, `slot_index` |
| `character_quests` | `(character_id, quest_id, run_id)` → `status`, `progress_json`, `completed_at`, `rewarded_at` |
| `world_state` | Singleton/KV for `town_tier`, `town_contributions_json`, `unlocked_relays_json` |
| `audit_log` | Append-only ledger of trades, vault moves, boss drops, crafts, and GM actions |

### Identity, equipment and combat replication

- Bind character selection to the signed-in account. Create the character, starter equipment and audit records together. Validate names and cosmetic IDs on the server. Keep the internal identity stable across display and appearance changes.
- Share only the selected appearance and visible parts of an outfit. Keep bag contents, item instance IDs, coil rolls and journal private. Derive effective stats from server inventory and mastery data.
- Replicate authoritative health and statuses as state. Send one short-lived combat event per impact with an event ID, source, target, amount, contact point and result flags. Reconcile local marker feedback with the confirmed event so reconnecting or receiving a repeated update never doubles a number.
- Give each breakable machine component a stable part ID, model joint, collider, break threshold, affected attacks and salvage rule. Update the intact-parts mask, targetable colliders and allowed moves on the same server tick. A late joiner sees the damaged pose and missing geometry without replaying the detachment or awarding salvage again.
- Store objective progress per character. Complete a quest run, grant its rewards, unlock the next objective, and record the grant in one immediate transaction keyed by character, quest and run.

## 5. Art, equipment and source control

### 3D asset pipeline

For new models, **Tripo Studio generates the complete design and Claude Opus 5.6 High prepares it for Unreal**. Start with the [art notes](../art/README.md) to check for an existing base and preserve the scale and materials of the world. Claude can derive variants, repair existing gear and animate mechanisms locally from the same base.

1. **Prepare a whole-model reference.** Show the complete original design, head to toe or nose to tail, with room around the silhouette and gaps between moving parts. A neutral rest pose helps with rigging. Keep inspiration screenshots private.
2. **Generate the entire model in one job.** Use [Tripo Studio MCP](https://github.com/Tripo-Developer/Tripo-Studio-MCP) through OAuth. Keep job identifiers and raw exports local. Record the input, settings and cost estimate. Retrying a dropped response uses the original request key. The Studio subscription and [API balance](https://www.tripo3d.ai/help/api-plugins/tripo-studiotripo-api) are separate.
3. **Claude cleans and rigs the model in Blender.** Preserve the complete reference, then split a working copy into the base, removable equipment, rigid mechanisms and breakable parts. Build hidden surfaces and attachment points. Preserve the source units and document the conversion to Unreal centimetres, the rest pose and explicit collision shapes. Check every part through a turn, stride, jump and roll.
4. **Keep what the next artist needs.** Document measured proportions, material response, pivots, weights and repairs. Save reusable tools under `art/`. A later variation should start from that work locally.
5. **Import the optimized version.** Keep reusable Blender tools under `art/` or `unreal/scripts/`, prepared inputs under `unreal/assets/` and game packages under `unreal/Calyx/Content/`. Check material channels, texture streaming, skinning and collision at the actual camera distance. Test packaged assets on a second desktop. Players need no modeling service or account.

### Rendering equipment

The [slot rules](02-gameplay-systems.md#equipment-on-the-character) guide the Part 6 equipment system. The [browser fitting](../apps/client/src/engine/fitting.ts) keeps worn and preview choices separate, binding the reed crown and spool guards to the Seeker's existing joints. A cancelled preview restores the previous pieces, a confirmed one lasts for the current run, and in Part 2 guest sessions the server checks loom proximity before replicating those cosmetic flags to other tabs without changing colliders or stats.

1. **Define each piece.** A wearable item template references a visual ID. The client catalog maps that ID to a slot, geometry, material and dye masks, covered body regions, attachment joints and simpler distant models. Validate every wearable against its slot and supported body builds at content build time.
2. **Dress one skeleton.** Bind fitted garments to the existing skeleton and attach hard plates, weapons and accessories to named joints. Swap only affected parts. Hide covered pieces of the base outfit, choose a hair variant compatible with the headgear, and fit the cloak behind the weapon harness. Recompute coverage on removal. Animation, colliders and movement stay unchanged.
3. **Preview locally.** Dress a separate preview copy with the same rendering code. Cancelling a preview or rejecting a change leaves the live model and inventory untouched.
4. **Confirm on the server.** Validate ownership, slot, level and bag capacity. Commit the inventory move, equipped item IDs and audit entry together in a SQLite `BEGIN IMMEDIATE` transaction. Derive stats and visible parts from committed equipment. A failed move changes neither.
5. **Show the outfit to the party.** On join, reconnect or zone transfer send the character's appearance, five visual armor IDs, two weapon visuals, active hand, dye choices and helmet visibility together. Send changes only on revision. Ignore late asset loads from older revisions and reuse cached meshes and materials across characters. Fall back to the clothed base for a missing piece.

Keep source art, optimized exports and engine packages separate. Track project-owned binary assets with Git LFS. Restore the matching Unreal template skeleton and animations from the local 5.9 installation using [the template manifest](../unreal/scripts/mannequins.json). Raw generation jobs, paid source downloads, private images, caches, engine binaries, build products and local logs stay outside Git.

## 6. Delivery and recovery

Prepare the packaged client and [dedicated server](https://dev.epicgames.com/documentation/en-us/unreal-engine/setting-up-dedicated-servers-in-unreal-engine) from compatible source and content revisions. Package the client for Windows first. The development script builds Win64. A Linux host would require a separate toolchain and server package. Check the source-built server on the proposed host before deciding its size. Keep account and world data outside build directories. Test build mismatch handling, an update and a rollback before inviting friends.

Use the [SQLite backup API](https://www.sqlite.org/backup.html) for a consistent snapshot with a trial interval of six hours, plus a snapshot before each schema change. Store a copy away from the host. Rehearse restoring characters, item ownership and quest rewards into a separate world. Measure the recovery time and possible progress loss before committing to that interval.
