# Open-Source MMORPGs, Server Emulators & Networking Frameworks Reference

## How this applies to Calyx

This is background written on 31 December 2026, before the engine was chosen. Where it differs from the numbered documents in [docs/](../../), those documents win. Star counts, versions and last push dates are as they stood then.

- Calyx is built on none of the projects listed here. It is its own Unreal C++ project. See the [technical architecture](../../03-technical-architecture.md).
- One overlap: Calyx uses Unreal's navigation for machine paths, and that is built on Recast.
- Not taken up: SpacetimeDB, Nakama, Agones, KBEngine and the networking libraries. Unreal and SQLite cover what 20 friends need.
- The licence warnings still matter. Check the licence before copying any code or art from these projects.

---

> **Snapshot Date:** `2026-12-31`  
> **Verification Method:** Every repository URL, star count, license header, primary language breakdown, default branch, archived status, and last-push timestamp below was verified live on `2026-12-31` via authenticated GitHub CLI (`gh api`), the GitLab REST API (`gitlab.com/api/v4`), and the Bitbucket REST API (`api.bitbucket.org/2.0`), supplemented by targeted web checks for legacy SourceForge-hosted projects. Where a project uses a mirror (e.g., Veloren, OpenMW, The Mana World), both upstream and mirror metadata are noted explicitly.

This catalog is a practical engineering reference for studying real, production-tested MMORPG codebases alongside the rest of this research series: [System Architecture](./01-system-architecture.md), [Engines & Tech Stacks](./02-engines-and-tech-stacks.md), [Networking & Multiplayer](./03-networking-and-multiplayer.md), [Gameplay Loops & Fun](./04-gameplay-loops-and-fun.md), [Virtual Economies & Trading](./06-virtual-economies-and-trading.md), [Security, Anti-Cheat & Botting](./07-security-anticheat-and-botting.md), [LiveOps Tooling & Content Scale](./08-liveops-tooling-and-content-scale.md), and [Economics, Hosting & Indie Roadmap](./09-economics-hosting-and-indie-roadmap.md).

---

## Legal & Licensing Primer

Before cloning, running, or borrowing patterns from any repository in this catalog, separate **three distinct legal boundaries**: (1) software license obligations, (2) asset/art/content licenses, and (3) third-party intellectual property (trademarks, game data, protocols, and proprietary clients).

### 1. Clean-Room Open Source vs. Server Emulators

| Model | Codebase Origin | Assets & Client | Legal Risk for Commercial Reuse |
| :--- | :--- | :--- | :--- |
| **Clean-room open-source MMORPG (Category A)** | Written independently with original code and original or open-licensed content | Open-licensed client + open-licensed assets (CC-BY-SA, CC-BY, CC0, FAL) | Low for IP infringement; governed solely by code copyleft (GPL/AGPL/MPL) and asset ShareAlike rules |
| **Commercial server emulator (Category B)** | Independent reimplementation of server behavior/protocol to interoperate with a commercial game | Requires a **legally obtained proprietary client & game data** (maps, models, strings, `.dbc`/`.tre`/`.mul` files) | **High if shipping a commercial game or redistributing client assets/IP.** Safe strictly for *educational architecture study* and personal research on hardware you own |
| **Engines, backends & networking frameworks (Category C)** | General-purpose libraries, databases, orchestrators, and transports | Bring your own client, world, and assets | Low to medium — check carefully whether the repo is OSI open source (MIT/Apache/BSD) or **source-available** (e.g., BSL 1.1, custom EULA) |

### 2. Software Copyleft & Source-Available Implications

- **Permissive (`MIT`, `Apache-2.0`, `BSD-3-Clause`, `ISC`, `Zlib`):** You can study, modify, link, and ship closed-source commercial games with attribution/license-notice compliance. `Apache-2.0` adds an explicit patent grant and patent-retaliation clause.
- **Weak / Library / File-Level Copyleft (`LGPL-2.1+`, `MPL-2.0`):**
  - `LGPL-2.1+` (e.g., Luanti engine): Modifications to the engine library itself must stay LGPL, while separate games/mods or dynamically linked works can use different licenses.
  - `MPL-2.0` (e.g., BrowserQuest code; Kaetram base license): File-level copyleft — modifications to existing MPL-licensed files must be published, while new separate files may be differently licensed. **Important:** Always inspect secondary license files (for example, Kaetram adds its own *Omnia Public License* [`LICENSE_OPL`] restricting AI/crypto/NFT use and requiring front-page credits and open-sourcing derivatives).
- **Strong Copyleft (`GPL-2.0`, `GPL-3.0`, `GPL-3.0-or-later`):** Distributing modified binaries (such as a custom game client) triggers the requirement to release corresponding source code under the same GPL license. Historically, unmodified GPLv2/v3 *server-only* binaries were not considered "distributed" when players only connected over the network — **which is why AGPL exists.**
- **Network Copyleft (`AGPL-3.0`):** Used by **Ryzom Core**, **Reia**, **SWGEmu Core3**, and dual-licensed in **tmwAthena**. Under AGPL-3.0 Section 13, modifying the server software and allowing users to interact with it over a network **counts as distribution**: you must offer the complete corresponding source code of your modified server to every player connecting to it. That makes AGPL great for community transparency and tricky for commercial closed-source forks (see Ryzom's history noted in its profile below).
- **Source-Available (Not OSI Open Source):**
  - **SpacetimeDB (`BSL 1.1`):** Read the actual `LICENSE.txt` carefully — it is *not* MIT or Apache. As of version `2.19.1`, Clockwork Labs allows production use with **no more than one SpacetimeDB instance** and prohibits offering a competing multi-tenant "Database Service." It converts to `AGPL-3.0 with a linking exception` on **2031-12-17**.
  - **KBEngine (custom Comblock® Engine EULA):** Although older articles describe KBEngine as LGPL, the current `LICENSE.txt` on `master` (last updated `2018-04-26`) is a custom source-available agreement in Chinese from Hangzhou YOLO Technology Co., Ltd. restricting source redistribution outside YOLO's GitHub network and capping public code snippets at 30 lines. Treat it as **study-only unless you sign a commercial license** or verify an older LGPL tag with counsel.

### 3. Art Asset Licenses (`CC-BY-SA`, `CC-BY`, `CC0`, `FAL`)

Code and art in open-source MMOs almost always carry **separate licenses**:

- **`CC-BY-SA 3.0 / 4.0` (ShareAlike):** Used across Veloren (mixed assets tracked in `assets/credits.ron`), Ryzom Core (dual-licensed with **Free Art License 1.3**), Kaetram, BrowserQuest, Luanti, and Stendhal. Derivative artworks must keep the same ShareAlike license and provide attribution.
- **`CC-BY` / `OGA-BY`:** Requires credit/attribution; derivatives can be relicensed more restrictively (preferred by projects like Stendhal for flexibility).
- **`CC0` (Public Domain Dedication):** Free to use, remix, and ship commercially without restriction.
- **Proprietary / Mixed Legacy Assets:** Some open-source engine projects (e.g., **Daimonin**) keep maps, quests, and graphics under separate artistic/proprietary terms even though the C engine is GPLv2. Never bundle assets from Category A/B repos into a commercial project without auditing every asset manifest.

### 4. Studying Architecture Without Copying Code

You can legally learn **ideas, data structures, wire-protocol trade-offs, spatial-grid designs, tick-loop patterns, and operational topologies** from any public repository without acquiring license obligations, provided you practice clean-room discipline:

1. Read to understand *principles and trade-offs* (e.g., "how does TrinityCore avoid locking all maps on a single thread?" or "how does Lost City isolate a 600 ms game tick?").
2. Close the reference repository and **write your own specification and implementation from scratch** in your own codebase/language.
3. Never copy-paste snippets from GPL/AGPL, BSL, proprietary-EULA, or emulator repositories into a commercial permissive codebase.
4. Keep research clones in a separate folder outside your production monorepo so build systems and AI coding assistants cannot accidentally ingest copyleft code.

---

## Which Repo Should You Study First?

Use this decision tree to jump straight to the most relevant codebase(s) for your target genre, stack, and architectural question.

```mermaid
flowchart TD
    Start["Start: What do you want to learn or build?"]
    Goal{"Primary Goal"}

    Start --> Goal

    Goal -->|"Complete open-source MMO (Client + Server + Assets)"| CatA["Category A: Clean-Room MMOs"]
    Goal -->|"Production-scale MMO game systems (Combat, Zones, Economies)"| CatB["Category B: Server Emulators (Study Only)"]
    Goal -->|"Reusable server stack, netcode, or infra"| CatC["Category C: Engines & Frameworks"]

    CatA --> A1{"Preferred Stack?"}
    A1 -->|"Rust / ECS / Voxel"| Vel["Veloren (veloren/veloren)"]
    A1 -->|"TypeScript / Browser 2D"| Kae["Kaetram-Open + BrowserQuest (archived)"]
    A1 -->|"Godot 4 + Rust / GDScript"| Reia["Reia (AGPL) or godot-tiny-mmo (MIT)"]
    A1 -->|"C++ / Enterprise Shards"| Ryz["Ryzom Core (NeL engine)"]
    A1 -->|"Java / Classic 2D"| Sten["Stendhal (Arianne/Marauroa)"]

    CatB --> B1{"Target Gameplay Style?"}
    B1 -->|"Tab-target Themepark (Spells, Raids, AH)"| WoW["TrinityCore / AzerothCore (C++)"]
    B1 -->|"Deterministic Tick Combat & Economy"| OSRS["LostCityRS/Engine-TS (TS) or RSMod (Kotlin)"]
    B1 -->|"Sandbox Housing, Crafting & Persistent World"| Sand["ModernUO (C#) or SWGEmu Core3 (C++/Lua)"]
    B1 -->|"Classic 2D/3D Data-Driven Scripts"| Script["rAthena (C++) or LandSandBoat (C++/Lua)"]

    CatC --> C1{"Layer Needed?"}
    C1 -->|"All-in-one DB + Server State"| STDB["SpacetimeDB (BSL 1.1) or Nakama (Apache-2.0)"]
    C1 -->|"Distributed Shards / Orchestration"| Dist["Agones (K8s) / Pitaya (Go) / KBEngine (study)"]
    C1 -->|"Engine Netcode / UDP Transport"| Net["Lightyear (Bevy) / FishNet or Mirror (Unity) / GNS / ENet"]
```

---

## Category A: Complete Clean-Room Open-Source MMORPGs (Client + Server + Open Assets)

These projects ship end-to-end clients, servers, tools, and (with two explicitly flagged engine/platform exceptions at the bottom) open-licensed game assets. They are the safest starting point for reading full vertical slices — from input prediction on the client down to persistence and terrain streaming on the server.

### Master Comparison Table — Category A

| Project & Verified Repo URL | Code / Asset License | Languages / Stack | Stars (`2026-12-31`) | Last Push / Status | World & Arch Pattern | Best Subsystem to Study |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| **[Veloren](https://gitlab.com/veloren/veloren)** (primary)<br>[GitHub mirror](https://github.com/veloren/veloren) | `GPL-3.0-or-later` / CC-BY-SA & mixed open assets (`assets/credits.ron`) | Rust 74.7%, Fluent 23.6%, GLSL 1.6%; Specs ECS, wgpu, Quinn (QUIC), Tokio | GitLab: `2,409`<br>GitHub mirror: `7,797` | `2026-12-31` (Active, v0.18.0) | Seamless procedural voxel world; authoritative ECS server + live `rtsim` world sim | ECS-driven simulation, voxel chunk streaming, QUIC networking, `rtsim` NPC economy |
| **[Ryzom Core](https://github.com/ryzom/ryzomcore)** | `AGPL-3.0` / `CC-BY-SA 3.0` & `FAL 1.3` dual-licensed art | C++ 82.0%, Lua 3.8%, C 3.5%, PHP 3.1%; NeL engine | `493` | `2026-12-26` (Active, `core4` branch) | Multi-service shard architecture (AI, entities, view, frontend, backup services) | Production multi-process shard topology & decoupled NeL services |
| **[Kaetram-Open](https://github.com/Kaetram/Kaetram-Open)** | `MPL-2.0` + `LICENSE_OPL` (Omnia Public License) / `CC-BY-SA 3.0` art | TypeScript 91.9%, Astro 4.4%, SCSS 3.4%; Node.js + HTML5 Canvas | `767` | `2026-10-13` (Active, `develop` branch) | Monorepo (`client`, `server`, `hub`, `common`, `admin`); 2D tile region grid over WebSockets | Browser 2D MMO region-based AoI, multi-world `hub` coordination, admin tooling |
| **[Reia](https://github.com/Quaint-Studios/Reia)** | `AGPL-3.0` (REUSE-tracked `LICENSES/`) | GDScript 93.4%, Rust 3.0%, GDShader 0.6%; Godot 4 + custom [Sustenet](https://github.com/Quaint-Studios/Sustenet) | `1,042` | `2026-12-31` (Active) | Action-adventure 3D MMO using Godot 4 frontend/server + Rust GDExtension | Modern Godot 4 + Rust (`gdext`) integration and multi-server netcode ambitions |
| **[Stendhal](https://github.com/arianne/stendhal)** | `GPL-2.0` / `CC-BY-SA`, `CC-BY`, `OGA-BY`, `CC0` | Java 92.1%, TypeScript 5.9%, HTML 1.0%; Marauroa (Arianne) engine | `715` | `2026-12-24` (Active) | Classic 2D persistent RP-object MMO; single authoritative Java server + Java/web clients | Long-lived quest/NPC scripting, RP-object delta synchronization, community maintainability |
| **[The Mana World (`tmwa`)](https://github.com/themanaworld/tmwa)** (mirror of `git.themanaworld.org`) | `GPL-3.0+` & `AGPL-3.0+` (Sec. 13 dual); data repo [`tmwa-server-data`](https://github.com/themanaworld/tmwa-server-data) `GPL-2.0` | C++ 88.0%, Python 11.6% (server); C++ clients [`mana`](https://github.com/mana/mana) / [`ManaPlus`](https://github.com/ManaPlus/ManaPlus) (`GPL-2.0`) | `tmwa`: `73`<br>`mana`: `80`<br>`ManaPlus`: `74` | `tmwa`: `2026-12-26` (Active)<br>`ManaPlus`: `2024-08-15` | Classic Athena-derived 2D MMO (`login`/`char`/`map` split) with open pixel art | Lightweight eAthena/Hercules lineage adapted to clean-room open assets |
| **[godot-tiny-mmo](https://github.com/SlayHorizon/godot-tiny-mmo)** | `MIT` | GDScript; Godot 4 | `306` | `2026-07-23` (Active) | Compact cross-platform 2D/3D starter MMO in Godot 4 | Minimal permissive-licensed Godot 4 MMO client/server skeleton |
| **[BrowserQuest](https://github.com/mozilla/BrowserQuest)** | `MPL-2.0` code / `CC-BY-SA 3.0` content | JavaScript 99.9%; Node.js + HTML5 Canvas + WebSockets | `9,365` | `2023-07-14` (**Archived / Deprecated**) | Minimal single-process Node server + 2D tile map + spatial groups | Historic minimal WebSocket MMO protocol — readable in one afternoon |
| **[Luanti](https://github.com/luanti-org/luanti)** *(platform exception)* | `LGPL-2.1+` engine / `CC-BY-SA 3.0` & `4.0` base media | C++ 80.5%, Lua 9.7%, C 5.5%, Java 2.0% | `14,041` | `2026-12-30` (Active) | Client/server voxel game-creation engine with server-pushed assets & Lua modding | Server-authoritative Lua mod API, voxel block compression & network sync |
| **[OpenMW](https://gitlab.com/OpenMW/openmw)** + **[TES3MP](https://github.com/TES3MP/TES3MP)** *(proprietary-data exception)* | `GPL-3.0-or-later` (requires proprietary Morrowind data) | C++ 93.1%, Lua 4.0% (OpenMW); C++ (TES3MP fork) | OpenMW GL: `968` / GH: `6,902`<br>TES3MP: `882` | OpenMW: `2026-12-31` (Active)<br>TES3MP: `2024-05-14` (`0.8.1` branch) | Open-source RPG engine reimplementation + RakNet-based multiplayer fork | Retrofitting multiplayer world state, quests, and cell sync onto a single-player engine |

> **Legacy SourceForge Classics (Verified, Non-GitHub Primary Hosting):**  
> - **Crossfire** ([sourceforge.net/projects/crossfire](https://sourceforge.net/projects/crossfire/), `GPL-2.0`, C): Multi-decade cooperative tile RPG with separate `crossfire-server`, `crossfire-client`, maps, and archetypes repos. Great for studying ultra-compact ASCII/tile network protocols.  
> - **Daimonin** ([sourceforge.net/projects/daimonin](https://sourceforge.net/projects/daimonin/), `GPL-2.0` code / **separate proprietary & artistic asset licenses**, C): Crossfire fork with isometric rendering and scripted quests; do **not** assume assets are GPL.  
> - **PlaneShift** ([sourceforge.net/projects/planeshift](https://sourceforge.net/projects/planeshift/), legacy SVN `GPL-2.0`, C++): Historically notable open-source 3D MMO. **Important status note:** the *current* Unreal Engine 5 rewrite is **closed source** because it incorporates proprietary Unreal Marketplace assets.  
> - **Emerging Rust/Unity references to watch:** [`developerz-ai/open-mmorpg`](https://github.com/developerz-ai/open-mmorpg) (`26` stars, Rust, `MIT`, pushed `2026-12-25`) and [`open-mmorpg/OpenMMORPG`](https://github.com/open-mmorpg/OpenMMORPG) (`14` stars, C#/Unity, `MIT`, pushed `2026-12-31`) — small, early-stage projects worth tracking but not yet battle-tested references.

---

### Deep-Dive Architecture Profiles — Category A

#### 1. Veloren (`veloren/veloren` — GitLab Primary)
- **Why it matters:** Veloren is the gold standard for modern, clean-room, community-built 3D multiplayer RPG engineering in Rust. It uses a single Cargo workspace (Rust Edition 2024, `v0.18.0`) combining `specs` (`0.20`) ECS, `tokio` async runtimes, `quinn` (`0.11`) QUIC transport, and `wgpu` rendering, and ships real cross-platform builds with zero proprietary assets.
- **Verified Directory Layout & Entry Points:**
  - `common/` (`ecs/`, `net/`, `state/`, `systems/`, `assets/`, `i18n/`, `query_server/`): Deterministic simulation logic, component definitions, and wire message types shared identically by server and client.
  - `network/` & `network/protocol/`: Low-level transport abstraction over QUIC streams with channel priorities and compression.
  - `world/`: Procedural terrain, biome, city, and dungeon generation.
  - `rtsim/`: Off-line/background *real-time simulation* of persistent NPCs, caravans, airships, and regional ecology so the world stays alive outside loaded player chunks.
  - `server/` (`agent/`, `src/`) & `server-cli/`: Authoritative tick loop, player synchronization, chunk streaming, persistence, and AI agents.
  - `client/` & `voxygen/` (`anim/`, `egui/`, `src/`): Client state reconciliation and `wgpu` voxel renderer.
  - `plugin/` & `assets/credits.ron`: WASM plugin experimentation and machine-readable Creative Commons attribution manifest.
- **Strengths & Caveats:** Exceptional modularity and clean-room discipline; `common/` makes client/server drift nearly impossible. Caveat: It targets tens-to-hundreds of concurrent players per server shard rather than WoW-scale sharded thousands, and `specs` (`0.20`) is in maintenance mode relative to newer ECS crates like `bevy_ecs`.

#### 2. Ryzom Core (`ryzom/ryzomcore`)
- **Why it matters:** One of the very few **formerly commercial, AAA-ambition MMORPGs** whose full C++ engine (NeL — Nevrax Library), multi-service server cluster, client, and 3D art assets were released under open licenses.
- **Verified Directory Layout & Entry Points:**
  - `nel/` (`include/`, `src/`, `tools/`, `samples/`): The underlying NeL 3D/networking/service engine.
  - `ryzom/server/src/`: True microservice-style MMO daemon split — `ai_service/`, `ai_data_service/`, `entities_game_service/`, `entity_view_service/`, `frontend_service/`, `dynamic_scenario_service/`, `backup_service/`, `gpm_service/`, `logger_service/`, `mail_forum_service/`, `admin_modules/`.
  - `ryzom/client/`, `ryzom/common/`, `ryzom/tools/`: Client renderer, shared gameplay structures, and build/data pipelines.
  - `docker/` & `docker-compose.yaml`: Containerized local shard bring-up.
- **Strengths & Caveats:** Studying `ryzom/server/src/` teaches classic enterprise service separation (decoupling client connections in `frontend_service` from authoritative simulation in `entities_game_service` and spatial filtering in `entity_view_service`). Caveat: Heavy legacy C++ codebase and `AGPL-3.0` licensing; as documented in its own `README.md`, commercial-to-community governance friction led the community to maintain `ryzom/ryzomcore` independently from Winch Gate Ltd.'s closed extensions.

#### 3. Kaetram-Open (`Kaetram/Kaetram-Open`)
- **Why it matters:** Started in 2017 as a full TypeScript rewrite and expansion of BrowserQuest, Kaetram-Open is the cleanest active reference for building a full-stack **2D browser MMORPG** with modern tooling, persistent accounts, quests, skills, and multi-world support.
- **Verified Directory Layout & Entry Points:**
  - `packages/common/`: Shared packet definitions, constants, interfaces, and types.
  - `packages/server/`: Authoritative Node.js game server, region-based spatial AoI, combat, shops, quests, and MongoDB persistence.
  - `packages/client/`: HTML5 Canvas renderer, input handling, and UI.
  - `packages/hub/`: Cross-world coordination server (global chat, friend lists, multi-server discovery).
  - `packages/admin/`, `packages/tools/`, `packages/e2e/`: Operator tooling and end-to-end tests.
- **Strengths & Caveats:** Very approachable TypeScript monorepo — ideal for web engineers transitioning to game servers. Caveat: You **must** read both `LICENSE` (`MPL-2.0`) and `LICENSE_OPL` (*Omnia Public License*) before reusing code — running Kaetram even requires toggling `ACCEPT_LICENSE`, and the OPL explicitly prohibits AI, crypto, or NFT use without permission.

#### 4. Reia (`Quaint-Studios/Reia`)
- **Why it matters:** The highest-starred active **Godot 4 + Rust** open-source action-adventure MMO prototype (`1,042` stars, actively pushed on `2026-12-31`), illustrating how modern indie teams combine Godot's visual editor and scene tree with a Rust GDExtension layer (`rust/` + `godot/reia.gdextension`) and custom scaling-oriented netcode (`Quaint-Studios/Sustenet`, `MIT`, Zig/Rust).
- **Verified Directory Layout & Entry Points:**
  - `godot/` (`client/`, `server/`, `shared/`, `shared_nodes/`, `core/`, `gyms/`, `tests/`): Single Godot 4 project cleanly separating client, server, and shared scenes.
  - `rust/` (`Cargo.toml`, `src/`): Rust GDExtension crate compiled into Godot.
  - `Dockerfile`, `compose.yaml`, `REUSE.toml`, `LICENSES/`: Containerized server workflow and exemplary SPDX license hygiene.
- **Strengths & Caveats:** Shows real-world Godot 4 MMO organization, Git LFS asset handling, and `gdext` interop. Caveat: `AGPL-3.0`, still actively in development rather than finished commercial production, and relies on LFS + submodules for setup.

#### 5. BrowserQuest (`mozilla/BrowserQuest`) — Archived Historical Reference
- **Why it matters:** Even though archived and deprecated (`pushed_at: 2023-07-14`), BrowserQuest's `9,365` stars reflect its unmatched pedagogical clarity. With `shared/`, `server/`, `client/`, and `tools/` in plain JavaScript, an engineer can read the **entire WebSocket protocol, spatial group interest management, and message batching** in a single sitting before jumping to Kaetram or Lost City.

---

## Category B: Open-Source Commercial Server Emulators (Server Architecture Study Only — Proprietary Client Required)

> **Warning:** Every project in Category B emulates a commercial MMORPG owned by a third party (Blizzard, Electronic Arts/Broadsword, Webzen, Gravity, Square Enix, Jagex, NCSoft). They require legally obtained proprietary clients/assets to run and **cannot** be used to ship a commercial clone. Study them purely as open-book textbooks on **battle-tested server engineering** — spell systems, tick loops, anti-cheat boundaries, zone partitioning, loot tables, and economies.

### Master Comparison Table — Category B

| Project & Verified Repo URL | License | Languages / Runtime | Stars (`2026-12-31`) | Last Push / Status | Target Game & Arch Pattern | Best Subsystem to Study |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| **[TrinityCore](https://github.com/TrinityCore/TrinityCore)** | `GPL-2.0` | C++ 88.3%, C 11.1%; MySQL/MariaDB | `10,967` | `2026-12-31` (Active; `master` = Retail, `3.3.5` = WotLK) | World of Warcraft; `bnetserver` + `worldserver`, threaded map instances, spatial grids | Authoritative spell/aura/buff engine, phasing, Recast/Detour pathfinding, dungeon instancing |
| **[AzerothCore](https://github.com/azerothcore/azerothcore-wotlk)** | `GPL-2.0` | C++ 92.1%, C 3.1%, Go 2.9% | `9,279` | `2026-12-31` (Active, WotLK 3.3.5a) | World of Warcraft (modular MaNGOS/TC lineage); pluggable `modules/` framework | Clean C++ modular plugin architecture, Docker/devcontainer LiveOps & CI testing |
| **[CMaNGOS](https://github.com/cmangos/mangos-classic)** | `GPL-2.0` | C++ | Classic: `1,107`<br>TBC: `532` · WotLK: `563` | `2026-12-29` (Active) | World of Warcraft Classic/TBC/WotLK; classic MaNGOS lineage | Historically accurate vanilla creature AI, packet timing, and raid scripting |
| **[rAthena](https://github.com/rathena/rathena)** | `GPL-3.0` | C++ 98.4%, Perl 0.5%; SQL | `3,714` | `2026-12-31` (Active) | Ragnarok Online; classic `login` / `char` / `map` + `web` server split | Ultra-lean C++ multi-daemon architecture & data-driven YAML/scripted NPCs/vending |
| **[MUnique/OpenMU](https://github.com/MUnique/OpenMU)** | `MIT` | C# (.NET); Docker/Dapr/EF Core | `1,380` | `2026-12-30` (Active) | MU Online; clean modern microservice split (`Connect`, `Login`, `Game`, `Chat`, `Guild`, `Friend`) | Cleanest modern C#/.NET MMO codebase (source generators, plugin system, observability) |
| **[ServUO](https://github.com/ServUO/ServUO)** | `GPL-2.0` | C# (.NET) | `772` | `2026-10-06` (Active, `pub57` branch) | Ultima Online; RunUO-descended sandbox world emulator | Mature sandbox item/mobile/housing persistence & massive community script library |
| **[ModernUO](https://github.com/modernuo/ModernUO)** | `GPL-3.0` | C# 99.6% (.NET modern runtime) | `380` | `2026-12-30` (Active) | Ultima Online; zero-allocation-focused rewrite of RunUO/ServUO | High-performance C# networking, buffer pooling, custom serialization, GC-free hot paths |
| **[LandSandBoat](https://github.com/LandSandBoat/server)** | `GPL-3.0` | Lua 65.3%, C++ 26.0%, C 7.5% | `538` | `2026-12-31` (Active, `base` branch) | Final Fantasy XI; `login` / `map` / `search` / `world` C++ core + Lua gameplay | C++/Lua scripting boundary, cross-zone `world` messaging, separate auction `search` server |
| **[LostCityRS (`Engine-TS`)](https://github.com/LostCityRS/Engine-TS)**<br>(setup: [`Server`](https://github.com/LostCityRS/Server) · [`Client-TS`](https://github.com/LostCityRS/Client-TS) · [`Content`](https://github.com/LostCityRS/Content)) | `MIT` | TypeScript 95.1% (Node.js) | `Server`: `347`<br>`Engine-TS`: `44`<br>*(old [`2004Scape/Server`](https://github.com/2004Scape/Server) archived: `389`)* | `2026-12-23` (Active; `289` branch) | RuneScape 2 (2004); single-threaded **600 ms deterministic tick** + RuneScript VM | Deterministic 600 ms tick engine, priority queues, tile pathfinding, custom scripting DSL |
| **[RSMod](https://github.com/rsmod/rsmod)** | `ISC` | Kotlin 100.0% (JVM) | `196` | `2025-10-01` (Maintained / Educational) | Old School RuneScape; modular coroutine-driven JVM engine | Coroutine-based tick scheduling, plugin event buses, clean transactional inventory ops |
| **[SWGEmu Core3](https://github.com/swgemu/Core3)** | `AGPL-3.0` | Lua 75.4%, JS 12.8%, C++ 10.9% | `196` | `2026-10-18` (Active, `unstable` branch) | Star Wars Galaxies (pre-CU sandbox); Engine3 distributed object database (`odb/`) | Complex crafting resource stats, player-placed housing/cities, object persistence |
| **[L2J Server](https://bitbucket.org/l2jserver/l2j-server-game)**<br>([login](https://bitbucket.org/l2jserver/l2j-server-login) · [datapack](https://bitbucket.org/l2jserver/l2j-server-datapack)) | `GPL-3.0` | Java | N/A (Bitbucket) | `2026-11-18` (Active on Bitbucket) | Lineage II; classic JVM `login` + `game` + external `datapack` split | JVM MMO concurrency, geodata/line-of-sight grids, castle siege & clan state machines |

---

### Deep-Dive Architecture Profiles — Category B

#### 1. TrinityCore (`TrinityCore/TrinityCore`) & AzerothCore (`azerothcore/azerothcore-wotlk`)
- **Why they matter:** Together, these represent the deepest public engineering artifacts on **themepark MMORPG simulation** in existence — refined over nearly two decades by thousands of contributors.
- **Verified Directory Layout & Entry Points:**
  - `TrinityCore`: `src/server/` (`bnetserver/`, `worldserver/`, `database/`, `proto/`, `shared/`, `scripts/`, `game/`). Inside `src/server/game/`: `Spells/`, `Combat/`, `Maps/`, `Grids/`, `Instances/`, `Phasing/`, `Movement/`, `AuctionHouse/`, `BlackMarket/`, `Guilds/`, `Groups/`, `Battlegrounds/`, `AI/`, `Conditions/`, `DataStores/`, `Loot/`, `Quests/`.
  - `AzerothCore`: `src/server/` (`apps/`, `database/`, `game/`, `scripts/`, `shared/`) plus top-level **`modules/`** (`ModulesLoader.cpp.in.cmake`, `ModulesScriptLoader.h`, `create_module.sh`, `how_to_make_a_module.md`) and `acore.sh` / `.devcontainer/`.
- **TrinityCore vs. AzerothCore:** Study **TrinityCore** when you want modern WoW systems (phasing, scenarios, Battle.net protobuf auth, up-to-date C++ patterns). Study **AzerothCore** when you want to see how to refactor a monolithic C++ MMO core around a **hook-based module system** so custom gameplay features live outside core engine files without merge-conflict hell.
- **Caveats:** Huge codebases (hundreds of thousands of LOC), tightly shaped by Blizzard's wire protocol and `.dbc`/`.db2` client files. Read subsystems in isolation rather than trying to read linearly.

#### 2. LostCityRS (`LostCityRS/Engine-TS`) & RSMod (`rsmod/rsmod`)
- **Why they matter:** Note the repo move verified on `2026-12-31`: **`2004Scape/Server` is archived** and moved to the **`LostCityRS`** org (`Server`, `Engine-TS`, `Client-TS`, `Content`). Both LostCityRS and RSMod are unmatched textbooks on **deterministic, fixed-tick MMOs** (600 ms game cycle) — proving you don't need 60 Hz UDP physics to build deep combat, skilling, quests, and high-trust economies.
- **Verified Directory Layout & Entry Points:**
  - `LostCityRS/Engine-TS`: `src/engine/` (`World.ts`, `WorldQueue.ts`, `GameMap.ts`, `CoordGrid.ts`, `Inventory.ts`, `OnDemand.ts`, `entity/`, `routefinder/`, `script/`, `zone/`), plus `src/network/`, `src/server/`, `src/cache/`, `src/db/`, `prisma/`.
  - `rsmod/rsmod`: `engine/` (`coroutine/`, `events/`, `game/`, `interact/`, `map/`, `objtx/`, `plugin/`, `routefinder/`), `api/` (`combat/`, `combat-accuracy/`, `combat-maxhit/`, `death/`, `hunt/`, `invtx/`, `market/`, `net/`, `pw-hash/`, `totp/`, `script/`), `content/`, `server/`.
- **Strengths & Caveats:** RSMod's `objtx/` and `invtx/` (transactional inventory/object operations) and coroutine-per-interaction model are extraordinarily clean anti-dupe design patterns (see [Virtual Economies & Trading](./06-virtual-economies-and-trading.md) and [Security, Anti-Cheat & Botting](./07-security-anticheat-and-botting.md)). Both require care around Jagex IP; stick strictly to architectural patterns.

#### 3. ModernUO (`modernuo/ModernUO`) & SWGEmu Core3 (`swgemu/Core3`)
- **Why they matter:** Two very different, deeply informative **sandbox MMO** architectures:
  - **ModernUO** re-engineers Ultima Online's classic RunUO/ServUO server on modern .NET with obsessive attention to **low-allocation hot paths** (`Projects/Server/Buffers/`, `EventLoopTasks.cs`, `Collections/`, `Compression/`, `Client/`), paired with `Projects/UOContent/`, `Server.Tests/`, and `UOContent.Tests/`. Read it to see how C#/.NET handles high-player-density, single-shard sandbox persistence without GC pauses.
  - **SWGEmu Core3** (`MMOCoreORB/src/`) models one of the most ambitious sandbox economies ever shipped — variable-stat spawned resources, player-run cities, customizable housing, and open-world terrain — using `odb/` (distributed object database), `terrain/`, `pathfinding/`, `tre3/`, and `server/` (`login/`, `zone/`, `chat/`, `db/`, `metrics/`, `web/`). Note that `swgemu/Core3` uses `AGPL-3.0` and is 75.4% Lua scripts by byte count wrapping a C++ core.

#### 4. MUnique/OpenMU (`MUnique/OpenMU`)
- **Why it matters:** Unusually clean, **MIT-licensed** C#/.NET MMO emulator designed from the ground up with modern software engineering practices rather than early-2000s C++ baggage.
- **Verified Directory Layout & Entry Points:** `src/` cleanly splits `ConnectServer/`, `LoginServer/`, `GameServer/`, `GameLogic/`, `ChatServer/`, `GuildServer/`, `FriendServer/`, `AttributeSystem/`, `Network/`, `Pathfinding/`, `Persistence/`, `Persistence.Generators/`, `PlugIns/`, `PlugIns.Generators/`, `Dapr/`, `Telemetry/`, and `Web/`.
- **Strengths & Caveats:** One of the best single repos to study **clean microservice decomposition** (chat, guild, friend, login, connect, game), **Roslyn source generators** for plugin/persistence boilerplate, and OpenTelemetry observability in a game server.

#### 5. LandSandBoat (`LandSandBoat/server`) & rAthena (`rathena/rathena`)
- **LandSandBoat** (FFXI) cleanly demonstrates a **multi-daemon C++ core (`src/login/`, `map/`, `world/`, `search/`, `common/`) driving Lua gameplay scripts (`scripts/actions/`, `combat/`, `effects/`, `items/`, `missions/`, `mixins/`, `quests/`, `zones/`)** — including isolating the Auction House/search workload into its own `search/` process so heavy queries never stall combat ticks.
- **rAthena** (Ragnarok Online) is the ancestor of half the indie 2D MMOs on the internet (`src/login/`, `char/`, `map/`, `web/`, `common/`). Inspect `src/map/` (`battle.cpp`, `buyingstore.cpp`, `atcommand.cpp`, `achievement.cpp`, `battleground.cpp`) to see a tight, battle-tested C++ loop with minimal abstraction overhead.

---

## Category C: Open-Source MMO Engines, Backends & Networking Frameworks

These are reusable building blocks you can actually adopt (subject to each license — **pay close attention to SpacetimeDB BSL 1.1 and KBEngine's custom EULA!**) when building an original MMORPG or multiplayer game.

### Master Comparison Table — Category C

| Project & Verified Repo URL | License | Languages / Target | Stars (`2026-12-31`) | Last Push / Status | Architectural Role | Best Subsystem to Study / Use |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| **[SpacetimeDB](https://github.com/clockworklabs/SpacetimeDB)** | **`BSL 1.1`** *(not OSI! Converts to `AGPL-3.0` w/ linking exc. on `2031-12-17`)* | Rust 45.9%, TS 36.7%, C++ 7.1%, C# 6.4% | `25,634` | `2026-12-31` (Active, v2.19.1) | In-memory DB + WASM/native server logic co-located in one runtime; auto client sync | State-centric DB+server fusion, commit-log durability, reactive subscription delta sync |
| **[Nakama](https://github.com/heroiclabs/nakama)** | `Apache-2.0` | Go 95.1%, Lua 4.0% (+ JS/TS/Go runtime) | `13,993` | `2026-12-19` (Active) | Social/meta backend: auth, chat, groups/guilds, parties, leaderboards, storage, RPC, matchmaking | Production guild/party/chat/storage/auth APIs & Go server plugin runtime |
| **[Agones](https://github.com/agones-dev/agones)** *(ex-`googleforgames/agones`)* | `Apache-2.0` | Go 39.9%, C++ 31.7%, JS 16.4%; Kubernetes | `7,132` | `2026-12-31` (Active) | Dedicated game server orchestration, fleets, autoscalers, & allocation on K8s | K8s CRD lifecycle for zone/instance pods, warm-pool autoscaling, SDK health checks |
| **[KBEngine](https://github.com/kbengine/kbengine)** | **Custom Comblock® Engine EULA** *(Chinese source-available — NOT LGPL on `master`)* | C 45.6%, Python 25.7%, C++ 11.2% | `5,693` | `2022-12-13` (Stale / Study only) | BigWorld-style distributed server (`loginapp`, `baseapp`, `cellapp`, `dbmgr`, `machine`) | Classic CellApp/BaseApp entity-ghosting & seamless cross-node handoff architecture |
| **[Pitaya](https://github.com/topfreegames/pitaya)** | `MIT` | Go 99.0% (+ C SDK for Unity/mobile) | `2,871` | `2026-12-04` (Active) | Distributed clustered game server framework (Pomelo-inspired) | Go RPC clustering, etcd/NATS service discovery, frontend/backend server routing |
| **[Mirror](https://github.com/MirrorNetworking/Mirror)** | `MIT` | C# 99.6%; Unity | `6,498` | `2026-11-18` (Active) | High-level Unity networking library (UNet successor) | Easy Unity prototyping, pluggable transports (KCP/Telepathy), spatial hashing interest mgmt |
| **[FishNet](https://github.com/FirstGearGames/FishNet)** | `Apache-2.0` *(free repo; `LICENSE.Pro.md` is separate Pro tier)* | C# 100.0%; Unity | `2,117` | `2026-12-17` (Active) | Performance-oriented Unity networking with prediction & scene stacking | Unity client-side prediction/reconciliation, lag compensation, interest observers |
| **[GameNetworkingSockets](https://github.com/ValveSoftware/GameNetworkingSockets)** | `BSD-3-Clause` | C++ 91.7%, Python 2.7% | `10,177` | `2026-12-05` (Active) | Production reliable/unreliable UDP transport (Valve/Steam lineage) | Encrypted framed UDP, fragmentation/reassembly, pacing, NAT traversal & relay patterns |
| **[ENet](https://github.com/lsalzman/enet)** | `MIT` | C | `3,330` | `2026-12-22` (Active) | Minimal, battle-tested reliable UDP transport library | Compact multi-channel sequencing, packet coalescing, zero-bloat C protocol code |
| **[Lightyear](https://github.com/cBournhonesque/lightyear)** | `Apache-2.0` *(dual Apache/MIT in repo)* | Rust 99.6%; Bevy ECS | `1,276` | `2026-12-31` (Active) | Full ECS replication, client prediction, rollback & transport library for Bevy | Modern Rust/ECS replication, deterministic inputs, snapshot interpolation & prediction |

#### Companion Verified Building Blocks (Worth Knowing Alongside Category C)

| Project & Verified Repo URL | License | Language | Stars (`2026-12-31`) | Last Push | What It Solves |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **[Bevy](https://github.com/bevyengine/bevy)** | `Apache-2.0` | Rust | `51,049` | `2026-12-30` | Data-driven Rust ECS game engine frequently paired with Lightyear for custom clients/headless servers |
| **[KCP (`skywind3000/kcp`)](https://github.com/skywind3000/kcp)** | `MIT` | C | `17,001` | `2026-06-23` | Ultra-fast reliable ARQ protocol over UDP (popular in Asian MMOs & Mirror/Unity transports) |
| **[Skynet (`cloudwu/skynet`)](https://github.com/cloudwu/skynet)** | `MIT` | C / Lua | `14,231` | `2026-12-31` | Lightweight actor-model online game server framework powering many commercial Asian online games |
| **[Recast Navigation](https://github.com/recastnavigation/recastnavigation)** | `Zlib` | C++ | `9,103` | `2026-12-28` | Industry-standard navmesh generation & Detour pathfinding (used by TrinityCore, Unreal, Unity, etc.) |
| **[Nano (`lonng/nano`)](https://github.com/lonng/nano)** | `MIT` | Go | `3,231` | `2026-12-31` | Lightweight Go component-based game server framework (sibling design lineage to Pitaya) |

---

### Deep-Dive Architecture Profiles — Category C

#### 1. SpacetimeDB (`clockworklabs/SpacetimeDB`)
- **Why it matters:** Challenges the classic "stateless game server ↔ separate Postgres/Redis" split by running **game logic directly inside an in-memory relational database** with a commit log and automatic SQL-like client subscription streaming.
- **Verified Directory Layout & Entry Points:** `crates/` (`core/`, `datastore/`, `commitlog/`, `durability/`, `engine/`, `execution/`, `client-api/`, `auth/`, `bindings/`, `bindings-typescript/`, `bindings-csharp/`, `bindings-cpp/`, `dst/`).
- **License Caution:** `LICENSE.txt` is **BSL 1.1**, allowing free production use with **at most one SpacetimeDB instance** (and prohibiting offering a third-party "Database Service"). Multi-instance production clustering or SaaS hosting requires a commercial license until the **2031-12-17** conversion to `AGPL-3.0 with a linking exception`.

#### 2. Nakama (`heroiclabs/nakama`) & Agones (`agones-dev/agones`)
- **Why they pair so well:** Rather than reinventing social backends and container orchestration inside your real-time simulation loop, many indie teams combine **Agones** (to run authoritative C++/Rust/Unity/Godot zone & dungeon server pods via `pkg/fleets/`, `fleetautoscalers/`, `allocation/`, `sdkserver/`) with **Nakama** (`server/api_account.go`, `api_channel.go`, `api_group.go`, `api_party.go`, `api_matchmaker.go`, `api_storage.go`, `api_leaderboard.go`, `api_purchase.go`) for everything asynchronous and social.
- **Strengths & Caveats:** Both are `Apache-2.0` and actively maintained (`2026-12-19` / `2026-12-31`). Note Agones' Kubernetes operational complexity — overkill for a single-VPS indie alpha (see [Economics, Hosting & Indie Roadmap](./09-economics-hosting-and-indie-roadmap.md)), great once you run multi-region instanced fleets.

#### 3. KBEngine (`kbengine/kbengine`)
- **Why it matters:** Even though last pushed on `2022-12-13` and now under a restrictive Chinese source-available EULA on `master`, its `kbe/src/server/` directory remains the clearest public blueprint of the legendary **BigWorld MMO topology**:
  - `loginapp/`: Authentication & gateway handoff.
  - `baseapp/` & `baseappmgr/`: Persistent entity state ("Base"), DB saves, chat/party routing, independent of spatial simulation.
  - `cellapp/` & `cellappmgr/`: Spatial 3D world partitions ("Cells") with dynamic load balancing, ghost entities across boundaries, and AoI broadcasting.
  - `dbmgr/` & `machine/`: Database persistence broker and process supervision.
- **Rule of Thumb:** **Read the architecture concepts, do NOT build new commercial products on it.**

#### 4. Lightyear (`cBournhonesque/lightyear`) & Valve `GameNetworkingSockets`
- **Lightyear** (`crates/replication/`, `connection/`, `deterministic/`, `inputs/`, `transport/`) demonstrates cutting-edge **ECS-native multiplayer** in Rust (client-side prediction, rollback, interpolation, pluggable transports) for teams building headless Bevy servers.
- **GameNetworkingSockets** (`src/`, `include/`, `README_P2P.md`) gives you Valve's battle-tested framing, encryption, reliable/unreliable lane multiplexing, and NAT traversal in `BSD-3-Clause` C++ — far safer than hand-rolling raw UDP sockets.

---

## Code Reading Guide: "If You Want to Learn X, Read Repo Y"

| # | Engineering Challenge | Best Repo & Verified Path to Read First | Related Guide Doc |
| :--- | :--- | :--- | :--- |
| 1 | **Authoritative spell, buff, aura & combat engine** | **TrinityCore** — `src/server/game/Spells/` and `src/server/game/Combat/` | [Gameplay Loops & Fun](./04-gameplay-loops-and-fun.md) |
| 2 | **600 ms tick-based deterministic combat & interaction queues** | **LostCityRS/Engine-TS** — `src/engine/World.ts`, `WorldQueue.ts`, `script/`; **RSMod** — `engine/coroutine/`, `api/combat/` | [System Architecture](./01-system-architecture.md) |
| 3 | **Spatial Area-of-Interest (AoI) grid & region filtering** | **Kaetram-Open** — `packages/server/` (regions); **TrinityCore** — `src/server/game/Grids/`; **BrowserQuest** — `server/` (smallest starter) | [Networking & Multiplayer](./03-networking-and-multiplayer.md) |
| 4 | **Cross-server CellApp / BaseApp entity handoffs & ghosting** | **KBEngine** — `kbe/src/server/cellapp/`, `baseapp/`, `cellappmgr/`, `baseappmgr/` (concepts only) | [System Architecture](./01-system-architecture.md) |
| 5 | **Multi-service enterprise shard topology** | **Ryzom Core** — `ryzom/server/src/` (`frontend_service`, `entities_game_service`, `entity_view_service`, `ai_service`) | [System Architecture](./01-system-architecture.md) |
| 6 | **Sandbox persistent world state, crafting stats & housing** | **ModernUO** — `Projects/Server/` + `Projects/UOContent/`; **SWGEmu Core3** — `MMOCoreORB/src/odb/`, `terrain/`, `server/zone/` | [Virtual Economies & Trading](./06-virtual-economies-and-trading.md) |
| 7 | **Transactional anti-dupe inventory & item operations** | **RSMod** — `engine/objtx/` and `api/invtx/`; **LandSandBoat** — `src/map/` + `src/search/` (AH isolation) | [Virtual Economies & Trading](./06-virtual-economies-and-trading.md) |
| 8 | **HTML5 WebSocket browser MMO (client + server + hub)** | **Kaetram-Open** — `packages/common/`, `packages/server/`, `packages/client/`, `packages/hub/` | [Engines & Tech Stacks](./02-engines-and-tech-stacks.md) |
| 9 | **ECS-based voxel chunk streaming & QUIC networking** | **Veloren** — `common/ecs/`, `common/net/`, `network/protocol/`, `world/`, `rtsim/` | [Engines & Tech Stacks](./02-engines-and-tech-stacks.md) |
| 10 | **Distributed DB-integrated MMO backend** | **SpacetimeDB** — `crates/datastore/`, `crates/commitlog/`, `crates/execution/`, `crates/client-api/` | [System Architecture](./01-system-architecture.md) |
| 11 | **Guild, party, chat, auth & auction/social microservices** | **Nakama** — `server/api_group.go`, `api_party.go`, `api_channel.go`, `api_storage.go`; **MUnique/OpenMU** — `src/GuildServer/`, `ChatServer/`, `FriendServer/` | [LiveOps Tooling & Content Scale](./08-liveops-tooling-and-content-scale.md) |
| 12 | **Modular plugin / hook architecture for live content** | **AzerothCore** — `modules/ModulesLoader.cpp.in.cmake` & `how_to_make_a_module.md`; **MUnique/OpenMU** — `src/PlugIns/` & `PlugIns.Generators/` | [LiveOps Tooling & Content Scale](./08-liveops-tooling-and-content-scale.md) |
| 13 | **Low-allocation C# networking & UDP reliability** | **ModernUO** — `Projects/Server/Buffers/`; **GameNetworkingSockets** — `src/`; **ENet** — `lsalzman/enet` | [Networking & Multiplayer](./03-networking-and-multiplayer.md) |
| 14 | **Server-side movement validation, pathfinding & anti-cheat boundaries** | **TrinityCore** — `src/server/game/Movement/` (+ `recastnavigation`); **LostCityRS/Engine-TS** — `src/engine/routefinder/`; **RSMod** — `api/cheat/`, `api/pw-hash/`, `api/totp/` | [Security, Anti-Cheat & Botting](./07-security-anticheat-and-botting.md) |
| 15 | **Kubernetes dedicated game server fleet autoscaling** | **Agones** — `pkg/fleets/`, `pkg/fleetautoscalers/`, `pkg/allocation/`, `pkg/sdkserver/` | [Economics, Hosting & Indie Roadmap](./09-economics-hosting-and-indie-roadmap.md) |

---

## How to Safely Study & Run These Repositories Locally

1. **Isolate study clones:** Put reference repos in a dedicated directory (e.g., `~/mmorpg-study/`) completely outside any commercial project repository so neither developers nor automated tools accidentally copy copyleft code.
2. **Use shallow clones for massive monorepos:** Projects like Veloren, TrinityCore, Ryzom Core, and SpacetimeDB have huge Git histories — use `git clone --depth 1 <url>` when reading architecture.
3. **Prefer Docker / devcontainers for multi-service stacks:** **Ryzom Core** (`docker-compose.yaml`), **AzerothCore** (`.devcontainer/` + `acore.sh`), **Reia** (`compose.yaml`), **MUnique/OpenMU** (`deploy/` + `dev.sh`), and **Nakama** (`docker-compose.yml`) include local container setups that avoid polluting your host database or toolchain.
4. **Respect proprietary asset & emulator boundaries:** Never download pirated clients, repackaged `.dbc`/`.tre`/`.mul` archives, or cracked binaries. Only run Category B emulators locally if you personally own a legitimate license for the corresponding commercial client, and bind all test servers to `127.0.0.1` — **never** expose private emulators to the public internet.
5. **Track license obligations before adopting Category A/C code:** Audit both the root `LICENSE` file *and* secondary files (`LICENSE_OPL`, `assets/credits.ron`, `COPYING.LESSER`, `REUSE.toml`, `LICENSE.Pro.md`). Check whether the license is OSI open source or source-available (BSL 1.1, custom EULA), and confirm asset ShareAlike (`CC-BY-SA`) rules before shipping any derived art.
6. **Take architectural notes, not snippets:** Summarize state machines, packet layouts, lock hierarchies, and tick budgets as Markdown/Mermaid specs in your own words. That keeps your own game IP clean and legally defensible.

---

## References & Further Reading

### Category A — Clean-Room Open-Source MMOs & Engines
- Veloren (GitLab primary & GitHub mirror): <https://gitlab.com/veloren/veloren> · <https://github.com/veloren/veloren> · <https://veloren.net>
- Ryzom Core: <https://github.com/ryzom/ryzomcore> · <https://wiki.ryzom.dev>
- Kaetram-Open (`MPL-2.0` + `LICENSE_OPL`): <https://github.com/Kaetram/Kaetram-Open>
- Reia & Sustenet: <https://github.com/Quaint-Studios/Reia> · <https://github.com/Quaint-Studios/Sustenet>
- Stendhal / Arianne: <https://github.com/arianne/stendhal> · <https://arianne-project.org>
- The Mana World (`tmwa`, data, `mana`, `ManaPlus`): <https://github.com/themanaworld/tmwa> · <https://github.com/themanaworld/tmwa-server-data> · <https://github.com/mana/mana> · <https://github.com/ManaPlus/ManaPlus>
- godot-tiny-mmo: <https://github.com/SlayHorizon/godot-tiny-mmo>
- BrowserQuest (archived): <https://github.com/mozilla/BrowserQuest>
- Luanti (formerly Minetest): <https://github.com/luanti-org/luanti> · <https://www.luanti.org>
- OpenMW & TES3MP: <https://gitlab.com/OpenMW/openmw> · <https://github.com/OpenMW/openmw> · <https://github.com/TES3MP/TES3MP>
- Legacy SourceForge Projects: Crossfire (<https://sourceforge.net/projects/crossfire/>) · Daimonin (<https://sourceforge.net/projects/daimonin/>) · PlaneShift (<https://sourceforge.net/projects/planeshift/>)

### Category B — Commercial Server Emulators (Study Only)
- TrinityCore: <https://github.com/TrinityCore/TrinityCore>
- AzerothCore: <https://github.com/azerothcore/azerothcore-wotlk>
- CMaNGOS (`classic` / `tbc` / `wotlk`): <https://github.com/cmangos/mangos-classic> · <https://github.com/cmangos/mangos-tbc> · <https://github.com/cmangos/mangos-wotlk>
- rAthena: <https://github.com/rathena/rathena>
- MUnique/OpenMU: <https://github.com/MUnique/OpenMU>
- ServUO & ModernUO: <https://github.com/ServUO/ServUO> · <https://github.com/modernuo/ModernUO>
- LandSandBoat: <https://github.com/LandSandBoat/server>
- LostCityRS (current) & 2004Scape (archived): <https://github.com/LostCityRS/Server> · <https://github.com/LostCityRS/Engine-TS> · <https://github.com/LostCityRS/Client-TS> · <https://github.com/LostCityRS/Content> · <https://github.com/2004Scape/Server>
- RSMod: <https://github.com/rsmod/rsmod>
- SWGEmu Core3: <https://github.com/swgemu/Core3>
- L2J Server (Bitbucket): <https://bitbucket.org/l2jserver/l2j-server-game> · <https://bitbucket.org/l2jserver/l2j-server-login> · <https://bitbucket.org/l2jserver/l2j-server-datapack>

### Category C — Engines, Backends, Orchestrators & Networking
- SpacetimeDB (`BSL 1.1`): <https://github.com/clockworklabs/SpacetimeDB>
- Nakama: <https://github.com/heroiclabs/nakama>
- Agones: <https://github.com/agones-dev/agones>
- KBEngine (custom Comblock® Engine EULA on `master`): <https://github.com/kbengine/kbengine>
- Pitaya: <https://github.com/topfreegames/pitaya>
- Mirror & FishNet (Unity): <https://github.com/MirrorNetworking/Mirror> · <https://github.com/FirstGearGames/FishNet>
- Valve GameNetworkingSockets & ENet: <https://github.com/ValveSoftware/GameNetworkingSockets> · <https://github.com/lsalzman/enet>
- Lightyear & Bevy: <https://github.com/cBournhonesque/lightyear> · <https://github.com/bevyengine/bevy>
- Companion Libraries: KCP (<https://github.com/skywind3000/kcp>) · Skynet (<https://github.com/cloudwu/skynet>) · Recast Navigation (<https://github.com/recastnavigation/recastnavigation>) · Nano (<https://github.com/lonng/nano>)
