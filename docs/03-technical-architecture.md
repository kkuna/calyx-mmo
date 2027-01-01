# 03 — Technical Architecture Specification

> **Target Scale:** ≤20 concurrent players + ~150–300 active world machines/NPCs  
> **Key Advantage:** Everything runs cleanly on **one single authoritative server process + SQLite** (<5% of 1 CPU core, <400 MB RAM, <2 Mbps total egress) — zero microservices, zero Kubernetes, zero Redis/Kafka bloat.  
> **Reference Baseline:** Informed by [mmorpg-research/01-system-architecture.md](../../mmorpg-research/01-system-architecture.md), [02-engines-and-tech-stacks.md](../../mmorpg-research/02-engines-and-tech-stacks.md), and [03-networking-and-multiplayer.md](../../mmorpg-research/03-networking-and-multiplayer.md).

---

## 1. End-to-End Runtime Topology

```mermaid
flowchart LR
    subgraph Clients["Browser Clients (1–20 Friends · Win/Mac/Linux)"]
        T3["Three.js World Renderer (WebGL2)<br/>Rapier3D Prediction · Entity Interp · VFX"]
        UI["React + Tailwind + Zustand HUD<br/>Bags · Quests · Hotbar · Chat · Minimap"]
        T3 <--> UI
    end

    subgraph VPS["Single VPS ($0–$5/mo: Hetzner CX22 / Oracle Free)"]
        CADDY["Caddy Reverse Proxy<br/>Auto-HTTPS · Static Client · /ws Proxy"]
        subgraph NodeSrv["Single Node.js 22 Process (Colyseus 0.16)"]
            AUTH["Discord OAuth2 + Allowlist<br/>(+ Localhost Dev Guest Login)"]
            WORLD["WorldRoom (20 Hz Fixed Tick)<br/>Rapier3D · Recast NavMesh · Combat/AI"]
            DUNG["DungeonRoom Instances (3–5p)<br/>Forge-Vault Alpha · Cradle Bunker 09"]
            GM["Colyseus Monitor + In-Browser GM Tools"]
        end
        DB[("SQLite (WAL Mode)<br/>Drizzle ORM · ACID Trades/Saves")]
    end

    T3 <-->|"Binary WebSocket (WSS)<br/>(+ Optional WebTransport)"| CADDY
    CADDY --> AUTH
    CADDY <--> WORLD
    CADDY <--> DUNG
    WORLD --> DB
    DUNG --> DB
    AUTH --> DB
```

---

## 2. Monorepo Workspace Layout (`game/`)

The repository uses npm workspaces. Part 1 shares a deterministic terrain mesh, collision map, and 60 Hz Rapier controller across the Vite client, server, and Node traversal check. Part 2 adds the pure TypeScript [multiplayer protocol](../packages/shared/src/protocol.ts), lazy-loaded client [session networking](../apps/client/src/net/session.ts) and [remote guests](../apps/client/src/entities/Guests.ts), and the localhost Colyseus 0.16 [world room](../apps/server/src/rooms/WorldRoom.ts). The client renders interpolated poses between 60 Hz fixed steps and publishes HUD updates at 20 Hz. [Run and test the current build](../README.md).

The tree below shows the target layout as the later parts add shared content, networking and persistence.

```text
game/
├── package.json                  # Workspace root scripts (dev, build, typecheck, test)
├── tsconfig.base.json
├── docs/                         # Planning & design docs (01–05)
├── content/                      # Data-driven JSON definitions (shared by client & server!)
│   ├── weapons.json              # 5 weapon kits, abilities, multipliers, cooldowns
│   ├── items.json                # Gear, mod coils, materials, consumables
│   ├── machines.json             # Stats, weakpoint local offsets/radii, elements, drops
│   ├── quests.json               # Story chapters & bounty templates
│   ├── recipes.json              # Relic-Forging & Brewing/Cooking recipes
│   └── zones/
│       ├── valley.json           # Spawn points, NPCs, gathering nodes, relay towers, props
│       └── vault_alpha.json      # Dungeon layout, triggers, boss arena
├── assets/                       # Source & compressed .glb models, palette textures, .navmesh
├── packages/
│   └── shared/                   # Pure TS (ZERO DOM, ZERO Node fs!)
│       ├── math/                 # Fixed-step movement, stamina, dodge, arc/ray hit math
│       ├── combat/               # Damage, weakpoint crits, elemental buildup, tear formulas
│       ├── protocol/             # Typed client->server message payloads & constants
│       └── schemas/              # Content Zod validators & shared interfaces
└── apps/
    ├── client/                   # Vite + TypeScript
    │   ├── src/engine/           # Vanilla Three.js loop, CameraRig, InputManager, Audio
    │   ├── src/world/            # Terrain/Zone loader, InstancedMesh props, VFX, Telegraphs
    │   ├── src/entities/         # LocalPlayer (Rapier prediction), RemotePlayer/Machine (interp)
    │   ├── src/net/              # Colyseus client wrapper + Zustand state bridge
    │   ├── src/ui/               # React + Tailwind MMO HUD (Hotbar, Bags, Quests, Map, Chat)
    │   └── src/editor/           # Toggleable In-Browser GM / Placement Editor
    └── server/                   # Node.js 22 + Colyseus 0.16
        ├── src/rooms/            # WorldRoom (persistent valley) & DungeonRoom (instanced)
        ├── src/sim/              # Fixed 20 Hz loop: Rapier3D physics, Combat, AI, Recast, Events
        ├── src/systems/          # Quests, Inventory, Crafting, GuildVault, Trade, TownUpgrades
        ├── src/db/               # SQLite (better-sqlite3 WAL) + Drizzle schema & migrations
        └── src/auth/             # Discord OAuth2 + Allowlist + Dev Guest Login
```

---

## 3. Client Architecture (Three.js + React Clean Split)

**Golden Rule:** React **never** runs inside `requestAnimationFrame`. Three.js owns the 60–144 FPS loop; React subscribes only to throttled/discrete HUD state in **Zustand** (HP/stamina bars, cooldown timers, inventory, quests, chat, target info).

### Key Client Subsystems
1. **Third-Person Camera Rig (`CameraRig.ts`):**
   - Pointer-Lock yaw/pitch orbit anchored slightly over the character's right shoulder (smoothly shifts closer when holding RMB to aim bow!).
   - **Camera-Wall Collision:** Every frame, casts a Rapier sphere/ray from player pivot to desired camera position; pulls camera smoothly forward on hit so walls/cliffs never block your view.
2. **Local Player Prediction & Reconciliation:**
   - Local client runs the exact same **`@dimforge/rapier3d-compat`** `KinematicCharacterController` + shared movement/dodge math from `packages/shared`.
   - Buffers `(seq, input, predictedPos)` in a ring buffer; reconciles smoothly when server acks arrive (blending tiny <0.25m drift visually over 80 ms instead of snapping).
3. **Remote Entity Interpolation:**
   - Buffers incoming 20 Hz server snapshots for other players & machines and renders **~80–100 ms in the past** (`lerp` position, `slerp` yaw, blend walk/run/attack/dodge animations).
4. **Weakpoints, Telegraphs & VFX:**
   - Machine `.glb` rigs expose named weakpoint nodes (or JSON local offsets) rendered with high-contrast emissive shaders (`UnrealBloomPass` or selective bloom) and hidden/burst when broken.
   - Boss AoE telegraphs are lightweight custom shader meshes (growing fill-ring/cone/beam from `0% → 100%` synced to server `castEndTick`).
   - Pooled particle bursts & floating 3D→2D projected damage numbers (regular white, weakpoint gold crit, Fire orange, Shock cyan, Frost blue, Heal green).
5. **In-Browser GM / Placement Editor:**
   - Pressing a GM hotkey (`F9`, admin role only) unlocks a lightweight Three.js `TransformControls` overlay to place/move mob spawners, NPCs, gathering nodes, relay towers, and props live in the 3D world and export clean JSON straight into `content/zones/`.

---

## 4. Server Architecture (Colyseus 0.16 + Rapier3D + Recast)

### Rooms & Simulation Loop
- **`WorldRoom` (1 persistent singleton room):** Holds Sunreach + all 4 valley zones in one seamless coordinate space (e.g., `1,200 m × 1,200 m`), ticking at a **fixed 20 Hz (`dt = 50 ms`)** — easily upgraded to 30 Hz if profiling shows ample headroom.
- **`DungeonRoom` (on-demand instanced rooms):** Spawned when a 3–5 player party enters *Forge-Vault Alpha* or *Cradle Bunker 09*; auto-disposes cleanly after completion/exit and transfers characters back to `WorldRoom` via a signed handoff token.
- **State Sync (`@colyseus/schema` + `StateView`):**
  - Public player state includes position, yaw, animation, active weapon, HP, buffs and the [visible outfit](#rendering-equipment). Other public state includes machine positions, health, elements, breakable parts, telegraphs, loot orbs, town tier and dynamic events.
  - Private per-client state (`StateView`): full inventory, equipped gear & coils, quest progress, cooldowns, shards, guild vault sync.
- **Authoritative Physics & AI:**
  - Server loads the exact same simplified collision meshes into **`@dimforge/rapier3d-compat`** for player movement validation, line-of-sight checks, projectile raycasts, and weakpoint sphere checks.
  - **`recast-navigation-js`** loads pre-baked `.navmesh` files per zone/dungeon so machines path cleanly around rocks, ruins, and vault pillars, maintain aggro/leash radii, and run clean behavior state machines (`Idle/Graze → Alert → Combat/Telegraph → Stunned → Leash/Return`).
- **Two-Lane Persistence (Crash-Safe & Dupe-Free):**
  - **Lane A (Periodic Dirty Checkpoints — every 30s + clean disconnect):** Character `(x, y, z)`, HP/stamina, XP, quest progress.
  - **Lane B (Immediate SQLite `BEGIN IMMEDIATE` ACID Transactions):** Loot pickup, P2P trade, Guild Vault deposit/withdraw, Relic-Forging craft, Town Upgrade turn-in, Relay Tower unlock. Every unique gear/coil item has a stable UUID (`item_uid`) logged in `audit_log`.

### Part 2 localhost world room

The current Part 2 implementation runs [the localhost server](../apps/server/src/server.ts) on `127.0.0.1` (`PORT`, default `2567`) using `@colyseus/ws-transport` and registers the `world` room type (`WorldRoom`) capped at 20 guests per room across spaced overlook spawn slots. Opening the plain client URL keeps the build in offline solo mode and skips loading multiplayer chunks. Opting in with `?guest=Name` (and optional `&party=Name`) connects to `VITE_WORLD_URL` (default `ws://127.0.0.1:2567`) for desktop keyboard and mouse play, with no combat, accounts, or SQLite persistence yet.

- **Rates and movement authority** · The client predicts locally at 60 Hz and sends batches of 3 input frames per world tick. `WorldRoom` simulates and patches `@colyseus/schema` state at 20 Hz (50 ms ticks), validates finite movement axes, contiguous sequence numbers, and bounded queues (up to 12 frames per batch and 30 queued frames), consumes up to 3 frames per tick, and sends private `self` checkpoints each tick. After 4 empty ticks, idle guests settle gently to rest. On material drift, the client restores the checkpoint and replays unacknowledged frames, smoothing minor offsets and snapping on resets, rejoins, or displacements past 2.5 m. Remote peers interpolate 100 ms behind received snapshots and clamp at the latest state. Development and test builds accept `&lag=ms` (capped at 2000 ms RTT, split evenly across inbound and outbound gameplay traffic).
- **Session identity, reconnect, and chat** · Each tab gets an opaque server `sessionId` separate from its display name. Guest and party names allow 1 to 20 plain single-line characters, with numeric suffixes assigned to duplicate guest names. Brief drops mark the guest away and hold their identity, pose, and outfit for 12 seconds (`allowReconnection`) while the client retries its reconnection token before offering manual reconnect. Chat accepts plain single-line messages up to 200 characters, rate-limited to 5 messages per 4 seconds and capped at 60 HUD lines. `/say` broadcasts to all online guests, `/party` scopes delivery to online guests with a matching non-empty case-insensitive party tag, and per-player chat mute lives in memory for the current tab keyed by session ID.
- **Loom outfits and reset** · Confirmed loom choices send a `wear` message that the server validates against workshop terrace proximity before replicating cosmetic crown and spool guard flags across guests. Sending `reset` returns the guest to their spawn slot with default outfit and increments the input epoch. Trail beacons, Reedbinder reactions, and browser preferences remain local per tab, and remote guests emit no audio.

---

## 5. SQLite (WAL) + Drizzle Database Schema (Core Tables)

| Table | Purpose |
| :--- | :--- |
| `accounts` | `id`, `discord_id` (unique), `display_name`, `avatar_url`, `role` (`player` / `gm`), `allowlisted`, `preferences_json` |
| `sessions` | `token_digest`, `account_id`, `issued_at`, `expires_at`, `revoked_at` |
| `characters` | `id`, `account_id` (unique for the first release), `name`, `name_key` (normalized, unique), `appearance_version`, `appearance_json`, `level`, `xp`, `shards`, `zone_id`, `pos_x/y/z`, `primary_weapon_uid`, `secondary_weapon_uid`, `armor_slots_json` |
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

### 3D asset pipeline

Start with the [art notes](../art/README.md). The existing Seeker rig, workshop building tools and machine parts give artists and agents a local starting point. Reuse a compatible mesh, derive a variant or build in Blender when the design is already understood. Reserve Tripo Studio for a new design whose form is difficult to establish locally.

1. **Prepare a whole-model reference.** Show the complete original design, head to toe or nose to tail, with room around the silhouette and gaps between moving parts. A neutral rest pose helps with rigging. Keep inspiration screenshots private.
2. **Generate the entire model in one job.** Use [Tripo Studio MCP](https://github.com/Tripo-Developer/Tripo-Studio-MCP) through OAuth. Keep job identifiers and raw exports local. Record the input, settings and cost estimate. Retrying a dropped response uses the original request key. The Studio subscription and [API balance](https://www.tripo3d.ai/help/api-plugins/tripo-studiotripo-api) are separate.
3. **Separate and fit in Blender.** Preserve the complete reference, then split a working copy into the base, removable equipment, rigid mechanisms and breakable parts. Build hidden surfaces and attachment points. Use metres, the existing rest pose and explicit collision shapes. Check every part through a turn, stride, jump and roll.
4. **Keep what the next artist needs.** Document measured proportions, material response, pivots, weights and repairs. Save reusable tools under `art/`. A later variation should start from that work locally.
5. **Ship locally.** Put optimized models under `apps/client/public/models/`. Include all textures in the asset or its local manifest. Check both desktop browsers, the real third-person camera and the production download budget. Players need no modeling service or account.

### Rendering equipment

The [slot rules](02-gameplay-systems.md#equipment-on-the-character) guide the Part 6 equipment system. The [Part 1 fitting](../apps/client/src/engine/fitting.ts) keeps worn and preview choices separate, binding the reed crown and spool guards to the Seeker's existing joints. A cancelled preview restores the previous pieces, a confirmed one lasts for the current run, and in Part 2 guest sessions the server checks loom proximity before replicating those cosmetic flags to other tabs without changing colliders or stats.

1. **Define each piece.** A wearable item template references a visual ID. The client catalog maps that ID to a slot, geometry, material and dye masks, covered body regions, attachment joints and simpler distant models. Validate every wearable against its slot and supported body builds at content build time.
2. **Dress one skeleton.** Bind fitted garments to the existing skeleton and attach hard plates, weapons and accessories to named joints. Swap only affected parts. Hide covered pieces of the base outfit, choose a hair variant compatible with the headgear, and fit the cloak behind the weapon harness. Recompute coverage on removal. Animation, colliders and movement stay unchanged.
3. **Preview locally.** Dress a separate preview copy with the same rendering code. Cancelling a preview or rejecting a change leaves the live model and inventory untouched.
4. **Confirm on the server.** Validate ownership, slot, level and bag capacity. Commit the inventory move, equipped item IDs and audit entry together in a SQLite `BEGIN IMMEDIATE` transaction. Derive stats and visible parts from committed equipment. A failed move changes neither.
5. **Show the outfit to the party.** On join, reconnect or room transfer send the character's appearance, five visual armor IDs, two weapon visuals, active hand, dye choices and helmet visibility together. Send changes only on revision. Ignore late asset loads from older revisions and reuse cached meshes and materials across characters. Fall back to the clothed base for a missing piece.

---

## 6. Auth, Hosting & Zero-Friction Ops (~$0–$5/mo)

- **Auth:**
  - **Production:** Discord OAuth2 (`identify` scope) checked against a simple `ALLOWLIST_DISCORD_IDS` env list (or Discord server role). Zero passwords to manage or reset.
  - **Local Dev** · Opt-in `?guest=Alice` and optional `&party=Reach` guest URLs (or the HUD **Join friends** dialog) connect to the localhost `127.0.0.1:2567` world server in Part 2, while the plain URL remains offline solo.
- **Hosting:**
  - **1× Hetzner Cloud CX22** (~€4.35/mo: 2 vCPU, 4 GB RAM, 40 GB NVMe, 20 TB traffic) — or **Oracle Cloud Always Free ARM** ($0/mo).
  - **Caddy** handles automatic Let's Encrypt HTTPS/WSS and serves the static Vite client from disk.
  - **Backups:** Cron runs `sqlite3 game.db ".backup ..."` every 6 hours and uploads compressed snapshots off-box (Cloudflare R2 free tier or encrypted local backup).
- **Patching Workflow:**  
  `git push` → build & graceful restart (flushes all dirty Lane A positions in <1s) → friends hit **F5** in Chrome/Firefox/Edge and immediately load the new patch.
