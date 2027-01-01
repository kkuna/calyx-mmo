# 02 — Engines, Tech Stacks & Backend Infrastructure

## How this applies to Calyx

This is background written on 31 December 2026, before the engine was chosen. Where it differs from the numbered documents in [docs/](../../), those documents win. Versions, prices and licence terms are as they stood then.

- Calyx uses Unreal Engine 5.9 with C++ for both the desktop client and the server. See [moving to Unreal](../../08-unreal-migration.md).
- The game started as a browser build with a Three.js client, a Colyseus server and TypeScript. That build is paused and kept only as a reference.
- Taken up: an existing engine instead of a custom one, and a server that has the final say.
- Not taken up: a separate server in Rust, C#, Go or Java, or a framework such as SpacetimeDB, Nakama or Agones. Unreal's own server is enough for 20 friends.
- Calyx uses Unreal's standard replication, which copies game state to clients. It does not use Iris, Replication Graph or the Gameplay Ability System. World Partition, which loads a large world in pieces, is on the [to-do list](../../TODO.md) for a later world stage.
- Saves are in SQLite. Calyx uses no PostgreSQL, Redis or message service.

---

> **Scope:** Deep technical evaluation of client game engines, why major MMOs built custom engines, server-side backend programming languages, specialized MMO middleware/orchestration frameworks, and an actionable stack selection matrix.
>
> **Related documents:** [01-system-architecture.md](./01-system-architecture.md) · [03-networking-and-multiplayer.md](./03-networking-and-multiplayer.md) · [05-open-source-mmorpgs-reference.md](./05-open-source-mmorpgs-reference.md) · [09-economics-hosting-and-indie-roadmap.md](./09-economics-hosting-and-indie-roadmap.md)

---

## Executive Summary

Picking an MMO technology stack is fundamentally an exercise in **decoupling**. Off-the-shelf game engines optimize for 4–100 player sessions, rich client visuals, and fast asset authoring—not for 2,000–10,000 concurrent players sharing persistent state, tight server RAM budgets, or 15-year maintainability. Consequently, successful MMOs follow one of three patterns:

1. **Full-stack commercial engine with deep networking replacement** (e.g., *Ashes of Creation*, *Throne and Liberty*, *Dune: Awakening* on heavily customized Unreal Engine 5).
2. **Commercial client + completely decoupled custom backend** (e.g., *Albion Online* using Unity strictly as an MVC view layer over a custom server backend).
3. **Custom engine + custom server** (e.g., *World of Warcraft*, *FFXIV: A Realm Reborn*, *Black Desert Online*, *EVE Online*, *Old School RuneScape*, *Guild Wars 2*).

For indie and mid-size teams, the highest-leverage architecture in 2025–2026 is almost never "build a custom 3D engine from scratch." Instead, pair a **productive client renderer** (Unreal, Unity, Godot 4, or Web/Pixi/Three/Babylon) with a **memory-safe, predictable, headless authoritative server** (C#/.NET + Orleans, Rust, Go, or SpacetimeDB depending on combat pacing and team skills).

---

## 1. Client Engines & Commercial / Open Stacks

### 1.1 Unreal Engine 5 (UE5)

Unreal Engine 5 is the dominant commercial choice for AAA and AA 3D MMORPGs because of its C++ source access, high-fidelity rendering (Nanite/Lumen), mature authoring pipelines, and next-generation networking stack.

#### Key MMO-Relevant Subsystems

| Subsystem | Role in an MMO | Production Reality & Gotchas |
| :--- | :--- | :--- |
| **Legacy Replication** | Default property polling & `AActor::ReplicateSubobjects` | Fails rapidly at MMO scale: evaluating $P$ clients $\times A$ actors every tick produces $O(P \cdot A)$ checks (e.g., $100 \times 5{,}000 = 500{,}000$ checks/frame). |
| **Replication Graph** | Cached graph nodes (built for *Fortnite*, ~100 players, ~50k actors) | Proven workhorse on UE4/early UE5, avoids polling every actor/client pair, **but** does not mesh natively with dynamic **World Partition** streaming. |
| **Iris Replication System** | Next-gen opt-in replication (`net.Iris.UseIrisReplication=1`) | **Push-based** dirty tracking instead of per-frame polling, custom `NetSerializer`s, dedicated filtering & prioritization stages, registered subobject lists (`RegisterReplicationFragments`), built to scale with open worlds and multi-server architectures. |
| **World Partition** | Grid-based open world with One File Per Actor (OFPA) | Eliminates manual sublevel merge conflicts. Dedicated servers **must** enable **server-side streaming** (`wp.Runtime.EnableServerStreaming=1`) so a 64 km² map does not fill server RAM. |
| **Gameplay Ability System (GAS)** | `AbilitySystemComponent` (ASC), `UAttributeSet`, `GameplayEffects`, prediction keys | Battle-tested for complex MMO skills, buffs, cooldowns, and attribute math. Requires careful placement (typically on `PlayerState` or character) and awareness of Iris `FastArraySerializer` edge cases when mixing local/replicated specs. |

#### Dedicated Server Overhead & Limits
- A compiled Linux UE5 headless dedicated server still carries substantial engine machinery (`UObject` reflection, garbage collector, Chaos physics, animation state stubs unless stripped, and asset headers).
- Typical baseline footprints range from **~500 MB to several GB of RAM** per zone server process before players load in (rising rapidly with World Partition cells, navmeshes, and actor counts), plus high per-tick CPU overhead if replicating `ACharacter` / `UCharacterMovementComponent` at scale without Iris filtering or MassEntity substitution.
- **Workaround used in practice:** Many UE5 MMOs do **not** run 1,000 full `ACharacter` + GAS actors simultaneously on one unmodified server thread. They either strip down actor replication, adopt **Mass Entity / custom ECS**, or run a **custom headless zone server** (in C++/Rust) while using UE5 only on the client.

#### Licensing & Cost
- **Free** to download and develop.
- **5% royalty** on lifetime gross revenue **after the first $1 million USD** per product (Epic Games Store revenue is royalty-free).
- **"Launch Everywhere with Epic"**: reduced **3.5% royalty** for games launching simultaneously on EGS from day one.
- Enterprise / non-game seat licenses ($1,850/seat/year above revenue threshold) do not apply to standard runtime games.
- Source access allows deep C++ modifications (and recent EULA revisions eased sharing custom forks under compliance terms).

#### Real-World MMO Examples
- ***Throne and Liberty* (NCSOFT):** Unreal-based with heavily customized networking, aggressive packet compression, relevancy filtering, and mass-entity optimization for castle sieges with hundreds/thousands of participants.
- ***Ashes of Creation* (Intrepid Studios):** Heavily modified UE5 combining custom spatial networking layers, server meshing across zone seams, and aggressive crowd culling for large node sieges.
- ***Dune: Awakening* (Funcom):** UE5 survival-MMO synchronizing persistent base-building, deformable sand interactions, and vehicles (ornithopters, sandcrawlers) across server-authoritative shards.
- ***Chrono Odyssey* (NPIXEL):** Action-combat UE5 MMORPG prioritizing client-side prediction and low-latency reconciliation for dodge/hit responsiveness.

#### Pros & Cons
- **Pros:** Unrivaled visual pipeline, full C++ source access, GAS handles RPG combat complexity well, strong hiring pool, zero upfront seat cost for indies.
- **Cons:** Heavy dedicated server RAM/CPU footprint, steep C++ & build-time complexity, Iris + World Partition server streaming still requires engine-level engineering for true MMO density, 3.5%–5% gross revenue cut matters for high-margin live-service games over 10+ years.

---

### 1.2 Unity

Unity excels at **cross-platform reach** (PC, Mac, mobile, tablet, WebGL), rapid iteration in C#, and a massive ecosystem of networking libraries. After the **complete cancellation of the controversial Unity Runtime Fee**, Unity returned strictly to predictable seat-based subscriptions.

#### Networking Options Compared

| Stack / Library | Architecture | Strengths | MMO Limitations |
| :--- | :--- | :--- | :--- |
| **Netcode for GameObjects (NGO)** | High-level `MonoBehaviour` sync | Easy setup, tight UGS integration | Too heavy/GC-allocating for hundreds of concurrent entities per shard. |
| **Netcode for Entities (DOTS)** | ECS + C# Job System + Burst Compiler | Cache-friendly, multi-threaded, handles thousands of simulated entities with minimal GC | Steep learning curve; smaller asset ecosystem; partial feature parity with GameObjects workflows. |
| **Mirror** | Community open-source UNET successor | Simple, battle-tested, great docs, free | Designed for room/session counts (tens to ~100–200 players); lacks native seamless zoning/AoI sharding. |
| **FishNet (Fish-Networking)** | High-performance GameObject networking | Built-in client-side prediction, observer/scene stacking, lower bandwidth than Mirror | Still bound to `MonoBehaviour`/single-threaded scene tree limits for extreme density without custom backend decoupling. |
| **Photon Fusion** | Commercial state-sync & prediction SDK | Solid tick-accurate client prediction, rollback, managed cloud relay | Commercial CCU pricing scales sharply for persistent MMOs; best for instanced combat rooms. |
| **Photon Quantum** | Deterministic lockstep ECS engine | Tiny bandwidth, deterministic replay across clients | Unsuitable for massive open-world MMOs with arbitrary join-in-progress and hidden server state (e.g., loot/anti-cheat). |

#### Dedicated Server Footprint & Architecture Reality
- A Unity headless Linux server (`-batchmode -nographics`) is significantly lighter than UE5—often **80–300 MB baseline RAM** depending on loaded scene assets and Mono/IL2CPP runtime—though **still** far heavier than a pure C#/Rust console server that contains no scene graph or physics assets it doesn't need.
- **Classic Unity MMO pattern:** Do **not** run your MMO world inside Unity's headless scene graph. Run an authoritative **pure .NET / Rust / Go / Java** server, and treat Unity strictly as an **MVC client frontend** (rendering, UI, animation, input, audio).

#### Licensing & Cost (Post-Runtime Fee Cancellation)
- **Runtime Fee completely cancelled** — zero per-install fees.
- **Unity Personal (Free):** Available up to **$200,000 USD** annual revenue/funding; optional splash screen.
- **Unity Pro & Enterprise:** Traditional seat-based subscriptions (with modest ~5%–25% list-price adjustments after scrapping the Runtime Fee), predictable regardless of player count or gross revenue.

#### Real-World MMO Examples
- ***Albion Online* (Sandbox Interactive):** Built in Unity strictly as a cross-platform client frontend (Windows, macOS, Linux, iOS, Android). Core world simulation, combat, inventory, and economy run on a decoupled authoritative C# backend (historically using Photon's low-level transport layer plus persistent backends like Apache Cassandra).
- ***Pantheon: Rise of the Fallen* (Visionary Realms):** Unity client and world authoring paired with a custom low-level socket transport (**ViNL**) engineered with Unity's Job System and Burst Compiler to handle high packet serialization throughput.

#### Pros & Cons
- **Pros:** Best PC+mobile cross-platform MMO story, fast C# iteration, strong DOTS/Burst path for client crowd rendering, predictable seat-based pricing (no revenue share!).
- **Cons:** No built-in MMO backend/sharding, fragmented networking ecosystem (must evaluate 5+ libraries), Garbage Collection spikes if `MonoBehaviour` allocations aren't controlled, source code requires expensive Enterprise licenses.

---

### 1.3 Godot 4

Godot 4 is MIT-licensed (zero royalties, zero seat fees, full C++ source access), lightweight (~100 MB editor), and increasingly popular for indie online RPGs and 2D/stylized 3D MMOs.

#### Built-in Networking Layers
Godot 4 decouples transport (`MultiplayerPeer`) from logic (`SceneMultiplayer` / `MultiplayerAPI`):
- **`SceneMultiplayer`:** Drives `@rpc` calls, `MultiplayerSpawner`, and `MultiplayerSynchronizer`.
- **`ENetMultiplayerPeer` (UDP):** Default choice for native desktop/mobile; supports reliable/unreliable/sequenced channels.
- **`WebSocketMultiplayerPeer` (TCP):** Required for browser exports where raw UDP is blocked; inherits TCP Head-of-Line blocking.
- **`WebRTCMultiplayerPeer` (UDP/ICE):** Useful for P2P/browser lobbies, unsuitable as a full-mesh MMO topology ($O(N^2)$ bandwidth).

#### Languages: GDScript vs. C# vs. GDExtension (Rust/C++)
- **GDScript:** Fast to prototype client UI, cutscenes, and tools, **too slow** for authoritative server-side pathfinding, spatial hashes, and custom bit-packed serialization at MMO scale.
- **C# (.NET):** Strong server option (`--headless` export). Grants access to async sockets, `System.Threading`, zero-allocation `Span<byte>` serialization, and shared DTO assemblies between client and server.
- **GDExtension (Rust via `gdext` / C++):** Lets you keep Godot purely for rendering while moving hot-path networking, packet parsing, and binary serialization into native code—or run a completely standalone Rust/Tokio server daemon outside Godot.

#### Current MMO Viability & Limitations
1. **`MultiplayerSynchronizer` bottleneck:** Performs broad property polling without MMO-grade delta compression or custom bit-packing. Community benchmarks routinely hit bandwidth/CPU walls around **80–100+ active entities** in a single localized area.
2. **Single-threaded Scene Tree:** Physics, processing, and synchronizer loops contend on the main thread.
3. **No native AoI, sharding, or prediction:** You must build your own spatial culling layer, border handoffs, and client-side prediction/reconciliation (or use community addons like `netfox` for smaller-scale rollback).
4. **Verdict:** **Viable today** as a *client* for indie 2D/stylized-3D MMOs (especially paired with a standalone C# or Rust server and raw binary packets). **Not viable out-of-the-box** using high-level `@rpc` + `MultiplayerSynchronizer` for massive open-world fights.

---

### 1.4 Web / Browser & 2D Stacks

Zero-install browser MMOs dramatically reduce player acquisition friction (crucial for indie survival—see [09-economics-hosting-and-indie-roadmap.md](./09-economics-hosting-and-indie-roadmap.md)).

| Library / Engine | Dimension | Rendering Backend | Best MMO Use Case |
| :--- | :--- | :--- | :--- |
| **Phaser** (v3/v4) | 2D | WebGL / Canvas | Full-featured 2D top-down/side-scrolling RPGs, tilemaps, sprite animations, input handling. |
| **PixiJS** | 2D | WebGL / WebGPU | Pure high-throughput 2D renderer when you need thousands of sprites/particles in crowded cities/bullet-hell MMOs (e.g., *RotMG*-style). |
| **Three.js** | 3D | WebGL2 / WebGPU | Lightweight, maximally flexible 3D browser clients; huge ecosystem (including React Three Fiber). |
| **Babylon.js** | 3D | WebGL2 / WebGPU | "Batteries-included" 3D engine (built-in Havok WASM physics, Node Material Editor, GUI, Inspector). |

#### Browser Transport: WebSockets vs. WebTransport
- **WebSockets (TCP/TLS):** Universal support (100% of browsers/proxies/corporate firewalls). Suffers from TCP Head-of-Line (HoL) blocking on packet loss—fine for tab-target, click-to-move, or tile-based browser MMOs.
- **WebTransport (QUIC / HTTP/3 over UDP):** Supports multiplexed reliable streams **and** unreliable datagrams directly in browsers, eliminating HoL blocking for movement updates. Catch: requires HTTPS/TLS 1.3 certificates, newer browser engines (Safari support historically lagged Chromium/Firefox), and fallback to WebSockets for restrictive corporate NATs/firewalls.
- **Pairing pattern:** Browser client (`PixiJS` / `Three.js` / `Babylon.js`) + `WebSockets` (with optional `WebTransport` upgrade) talking binary buffers to **Colyseus** (fast indie prototyping), **SpacetimeDB**, or a custom **Rust (Tokio)** / **Go** / **C#** server.

---

### 1.5 Systems & Lightweight Indie Engines

| Stack | Language | Core Strengths | Trade-offs for MMOs |
| :--- | :--- | :--- | :--- |
| **Bevy** | Rust | Modern data-driven ECS, clean parallelism, compiles to native & WASM (WebGPU/WebGL2), natural code-sharing between headless server (`MinimalPlugins`) and client. | Fast-moving API (breaking changes across releases), smaller WYSIWYG editor/asset tooling compared to Unity/UE5. |
| **MonoGame / FNA** | C# | Battle-tested XNA descendants (used for *Stardew Valley*, *Terraria*, *Celeste*), ultra-thin overhead, easy C# client/server shared code. | 2D/stylized 3D focus; you write your own UI, networking, and tooling pipelines. |
| **Raylib** | C (bindings everywhere) | Zero bloat, tiny binaries, bindings for Zig/Go/Rust/C#/Python, great for custom isometric or retro 3D prototypes. | Strictly a rendering/windowing/audio library—no scene editor, asset pipeline, or networking layer. |

*Real-world proof point:* ***Veloren*** (see [05-open-source-mmorpgs-reference.md](./05-open-source-mmorpgs-reference.md)) is a full open-source multiplayer voxel RPG written entirely in **Rust** (custom ECS + `specs`/`tokio`), demonstrating that a pure-Rust headless server targeting 30 Hz ticks and cross-platform native clients is completely viable.

---

## 2. Why Major MMOs Built Custom Engines

Almost every enduring titan in the genre runs a proprietary engine rather than unmodified Unity or Unreal. Understanding *why* prevents both premature custom-engine hubris and naive off-the-shelf assumptions.

| Game | Engine | Key Architectural Motivation |
| :--- | :--- | :--- |
| **World of Warcraft** | Proprietary (*WoW Engine*, evolved from *Warcraft III* RTS roots) | Seamless continent streaming, custom data formats, deterministic terrain/navmesh layout, and 20+ years of continuous modernization (DX12, multi-threading, volumetric fog, model upgrades) without third-party breaking changes. |
| **FFXIV: A Realm Reborn** | Purpose-built proprietary engine (rebuilt after *Crystal Tools* failed in 1.0) | **Cautionary tale:** *Crystal Tools* (built for single-player *FFXIII*) choked on open-world MMO crowd counts, memory limits, and tile streaming—forcing Square Enix to shut down 1.0 and build a lean custom engine optimized for MMO memory/draw-call budgets and PS3/PS4/PC parity. |
| **Guild Wars 2** | Proprietary (*Guild Wars Engine*) | CPU-efficient painterly rendering, background patching/streaming while playing, and extreme dynamic event density (world bosses, 3-way WvW sieges) using aggressive client-side culling and multi-threading. |
| **The Elder Scrolls Online** | Heavily rewritten *HeroEngine* hybrid (effectively proprietary) | Licensed HeroEngine for rapid prototyping, then rewrote virtually the entire runtime/rendering/networking stack to survive Cyrodiil massive PvP scale while preserving HeroEngine-style collaborative world-building heritage. |
| **Black Desert Online** | Proprietary (*Black Desert Engine*, Pearl Abyss) | High-fidelity real-time action combat physics, seamless zero-loading-screen world, dynamic weather/day-night, and massive castle siege Wars with custom LOD and particle/animation instancing. |
| **EVE Online** | *Carbon* framework + *Trinity* renderer (CCP Games) | Tight coupling to CCP's Python/Stackless single-shard backend ("Tranquility"), thousands of intricate ship hulls with reflection/particle LODs, and clean separation of simulation vs. rendering pipeline. |
| **Old School RuneScape** | *RuneTek* (Java legacy → modern C++ client + RS3) | Originated as a **browser-embedded Java applet** requiring sub-megabyte streaming downloads, deterministic 600 ms tile simulation, and extreme longevity (25+ years of uninterrupted evolution). |

### The 5 Structural Reasons Custom Engines Dominate at AAA MMO Scale

1. **Crowd Draw Calls & Skeletal Animation Instancing:** Commercial engines excel at rendering 10–30 ultra-detailed hero characters. An MMO city or siege puts **200–1,000 animated characters** with modular armor, cloaks, VFX, and nameplates on screen simultaneously. Custom engines aggressively batch skinned meshes, drop distant bone updates to 10–15 Hz or baked VATs (Vertex Animation Textures), and cull transparent spell particles dynamically.
2. **Headless Server Memory Footprint:** Stripping out rendering, audio, shaders, editor metadata, and UI lets a custom zone server consume **10–50× less RAM per entity** than a naive commercial engine server—allowing more players per physical box and cutting cloud/bare-metal bills dramatically.
3. **15–25 Year Maintainability & Licensing Independence:** An MMO is a decade-plus service. Paying 5% gross revenue for 20 years on a $100M/year MMO equals **$100M in royalties**. Worse, upgrading major commercial engine versions mid-live-service risks breaking thousands of quests, assets, and custom patches.
4. **Seamless World & Background Asset Streaming:** WoW, GW2, and OSRS pioneered streaming assets *while players keep playing* (progressive patching, zero-loading-screen borders, background terrain LOD loading) tightly matched to their server cell grids.
5. **Designer-Tailored Tooling:** MMO content production is a massive factory (see [08-liveops-tooling-and-content-scale.md](./08-liveops-tooling-and-content-scale.md)). Custom quest editors, encounter timelines, terrain-to-navmesh bakers, and live hot-reload pipelines save thousands of designer hours per expansion.

> **Reality check for small teams:** *FFXIV 1.0* proves even a giant publisher can stumble badly trying to bend the wrong engine into an MMO. Unless you have dedicated graphics + engine veterans and multi-year runway, use an existing client engine and put your "custom" engineering budget into the **headless authoritative server and networking layer**.

---

## 3. Server / Backend Programming Languages

Standard web benchmarks (HTTP JSON RPS) **mislead** for MMO backends. MMO servers care about **long-lived stateful connections, P99/P99.9 tail latency, tick stability, cache locality, memory per player, and hot-path allocation rate**.

### Comprehensive Comparison Table

| Language / Runtime | Performance & Tail Latency | Concurrency Model | GC / Memory Behavior | Dev Velocity | Best MMO Role |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **C++** | ★★★★★ (Peak, deterministic) | OS threads, fiber pools, async (`io_uring`/epoll/IOCP) | Manual (zero GC, risk of UAF/leaks/crashes) | ★★☆☆☆ | AAA zone servers, custom physics/navmesh, engines sharing code with UE5 clients. |
| **Rust** | ★★★★★ (Near-C++, zero GC) | Async (`tokio`) + data-parallel (`rayon`) + safe ECS | Deterministic RAII/borrow checker (no GC, memory-safe) | ★★★☆☆ | Modern indie/AA authoritative zone servers, gateways, packet proxies, *Veloren*-style stacks. |
| **C# / .NET (+ Orleans)** | ★★★★☆ (Very high; rivals C++ in I/O) | `async`/`await`, Tasks, **Orleans Virtual Actors** | Generational Server GC (tunable; watch heap allocs on hot paths via `Span<T>`/pooling) | ★★★★★ | Sweet spot for teams using Unity/Godot clients, distributed world state via Orleans. |
| **Go** | ★★★☆☆ (Strong I/O, moderate SIMD) | Lightweight goroutines + channels | Low-latency concurrent GC (occasional micro-pauses under high packet churn) | ★★★★★ | Login/auth gateways, matchmaking, chat, guild/party services, Nakama/Pitaya microservices. |
| **Erlang / Elixir (BEAM)** | ★★☆☆☆ (Weak raw math/3D physics) | Preemptive actor processes (KB each), supervision trees | Per-process GC (no global stop-the-world pause!) | ★★★★☆ | Chat, presence, guild hubs, turn-based/strategy MMOs, fault-tolerant control planes (NIFs for math). |
| **Java / Kotlin (Netty / JVM)** | ★★★★☆ (JIT-optimized high throughput) | Netty event loops + Virtual Threads (Project Loom) | ZGC / Shenandoah minimize pauses (high baseline RAM footprint) | ★★★★☆ | High-scale backend services, Minecraft/OSRS/Lineage-style servers, auction/economy services. |
| **TypeScript / Node.js** | ★★☆☆☆ (Single-thread CPU ceiling) | Single-threaded event loop (`libuv`) | V8 GC pauses; heavy CPU blocks **all** connected clients on thread | ★★★★★ | Turn-based/idle/card MMOs, web control panels, low-density 2D rooms (Colyseus), prototyping. |

### Deep-Dive Highlights

- **Microsoft Orleans (C# Virtual Actors):** Originated in Microsoft Research to power *Halo* cloud backends. Instead of manually managing mutexes, actor lifetimes, and node IP mappings, every player, guild, market listing, or zone shard is modeled as a **Grain** (virtual actor) with a stable ID. Orleans automatically activates grains on demand across a cluster, persists state, guarantees single-threaded execution *per grain* (eliminating race conditions inside an actor), and recovers seamlessly if a node crashes.
- **Rust (`tokio` + ECS):** Eliminates both GC tail-latency spikes *and* memory-corruption exploits (a huge security bonus against packet-crafting crashes—see [07-security-anticheat-and-botting.md](./07-security-anticheat-and-botting.md)). Its downside is slower gameplay iteration when designers want fast scriptable quests or hot-reloading, often solved by embedding Lua (`mlua`), Rhai, or WASM scripting.
- **Why Node.js / TypeScript Hits a Wall:** V8's single event loop handles thousands of *idle* WebSockets well, **not** authoritative 20–60 Hz collision grids, line-of-sight raycasts, or AoI diffs for hundreds of active fighters. One 40 ms GC sweep or spatial query stalls packet delivery for every player in that process. Use Node/TS for rapid prototyping, web APIs, or low-tick browser games—or split compute off into Rust/C#/Go workers.

---

## 4. MMO Backends, Frameworks & Infrastructure Middleware

Rather than reinventing cluster discovery, persistence, matchmaking, and container lifecycles, modern stacks compose specialized layers:

```mermaid
flowchart TB
    subgraph ClientLayer["Client Layer"]
        C1["Game Client (UE5 / Unity / Godot / Web)"]
    end

    subgraph EdgeLayer["Edge / Entry & BaaS"]
        GW["Gateway / Proxy / Auth"]
        BaaS["Social / Identity / Economy BaaS (Nakama / PlayFab / UGS / EOS)"]
    end

    subgraph ComputeLayer["Stateful Simulation & Orchestration"]
        Zone["Authoritative Zone / Shard Servers"]
        Agones["Agones (Kubernetes Game Server Lifecycle)"]
        Orch["Alternative All-in-One: SpacetimeDB / KBEngine / Pitaya"]
    end

    subgraph BusLayer["Messaging & Fast State"]
        NATS["NATS (Sub-ms RPC / Ephemeral Pub-Sub)"]
        Kafka["Kafka (Durable Event Stream / Telemetry / Audit)"]
        Redis["Redis (Sessions / Leaderboards / Hot Cache)"]
    end

    subgraph DBLayer["Persistent Storage"]
        PG["PostgreSQL (ACID Economy / Guilds / Accounts)"]
        Scylla["ScyllaDB (High-Throughput Logs / Chat / World Data)"]
    end

    C1 --> GW
    C1 -. "Login / Matchmaking / Store" .-> BaaS
    GW --> Zone
    Agones -. "Schedule / Allocate / Scale" .-> Zone
    GW -. "Alternative Path" .-> Orch
    Zone <--> NATS
    Zone <--> Redis
    Zone --> Kafka
    Zone --> PG
    BaaS --> PG
    Kafka --> Scylla
```

### 4.1 All-in-One / Stateful Game Server Frameworks

| Technology | Paradigm | Language / Scripting | Key Strength | Trade-offs |
| :--- | :--- | :--- | :--- | :--- |
| **SpacetimeDB** *(powers BitCraft)* | Database **is** the server *(BSL 1.1 — max 1 prod instance; converts to AGPL-3.0 w/ linking exc. on `2031-12-17`)* | Rust, C#, C++, TS modules (reducers) | Clients connect directly to the DB via WebSockets; **reducers** run transactionally in-memory + commit log, and SQL subscriptions reactively push deltas to clients. Eliminates separate app-server/ORM/cache layers. | Novel mental model; **source-available (`BSL 1.1`), not OSI open source**; heavy 3D physics/raycasting still less natural than a dedicated C++/UE server; multi-instance production requires a commercial license. |
| **Nakama** *(Heroic Labs)* | Open-source distributed social/realtime server (`Apache-2.0`) | Go core; Go, Lua, TS/JS runtimes | Production-ready auth, friends, chat, guilds, leaderboards, matchmaking, storage, plus authoritative match loops over CockroachDB/PostgreSQL. | Great for instanced/room loops & social backbone; less suited to seamless massive open-world spatial AoI grids without pairing with custom zone servers. |
| **KBEngine** | Source-available *BigWorld* clone *(custom Comblock® Engine EULA on `master`, **not** LGPL)* | C++ core; Python entity scripts | Built specifically for seamless 3D MMORPGs: `BaseApp` / `CellApp` split, Ghost Entities, native AoI, load balancing, client SDKs (Unity, UE, Godot, HTML5). | Stale (`master` last pushed `2022-12-13`), restrictive Chinese source-available EULA (treat as **study-only** unless commercially licensed), aging docs, Python hot-path discipline required. |
| **Pitaya / Pomelo** | Distributed connector + backend clusters | **Pitaya:** Go (gRPC + NATS/etcd) · **Pomelo:** Node.js (NetEase legacy) | Clean horizontal split between stateless frontend **Connectors** (terminating TCP/WS) and stateful backend **Logic/Area** servers. | Infrastructure skeleton only—you still build AoI, physics, persistence schemas, and client prediction yourself. |
| **Photon** | Commercial managed networking cloud | C# SDKs (Fusion / Quantum / Realtime) | Managed global relays, fast prototyping, battle-tested NAT traversal. | Metered CCU billing becomes expensive for high-population persistent MMOs compared to bare-metal/cloud VMs. |

### 4.2 Managed Backend-as-a-Service (BaaS) & Server Orchestration

| Platform | Primary Role | Pricing Model | Best Fit |
| :--- | :--- | :--- | :--- |
| **Azure PlayFab** | Full LiveOps BaaS (Economy v2, Inventory, CloudScript) + MPS dedicated server hosting | Metered Azure VM core-hours + tiered egress (~$0.05–$0.16/GB depending on region); small free eval tier | Cross-platform commercial games wanting turnkey LiveOps & economies without dedicated backend ops. |
| **Unity Gaming Services (UGS)** | Modular Auth, Lobby, Relay, Cloud Save, Economy, **Multiplay** hosting | Compute time (per-second/hour) + egress; intro credits available | Unity-first studios wanting unified dashboards and Vivox voice integration. |
| **Epic Online Services (EOS)** | Cross-platform identity, friends, lobbies, matchmaking, achievements, voice, anti-cheat (EAC) | **Free** core services; **no** built-in dedicated server hosting (BYO servers / Edgegap / AWS) | Indie/AA studios maximizing cost efficiency by combining free EOS social/EAC with cheap unmanaged servers (Hetzner/OVH/AWS). |
| **Agones** *(Google Cloud + Ubisoft)* | Open-source **Kubernetes** orchestrator for stateful game servers (`Ready`/`Allocated`/`Shutdown` lifecycles) | **Free (`Apache-2.0`)**; pay only raw cloud or bare-metal infra | Studios with Kubernetes/DevOps expertise running containerized instanced/sharded servers at scale without vendor markup. |

### 4.3 Core Data & Messaging Infrastructure

- **Redis:** In-memory Swiss Army knife—session-to-connector lookup tables, distributed locks, fast leaderboards (`ZSET`), temporary party/match queues, and lightweight pub/sub. Never treat un-persisted Redis as your sole source of truth for player inventories/currency.
- **NATS:** Ultra-low-latency (sub-millisecond) internal message bus for request/reply and pub/sub between zone servers, chat routers, and gateways. Simpler to operate than Kafka for transient real-time signals (e.g., "player whispered across shards", "guild member logged in").
- **Apache Kafka (or Redpanda):** Durable, partitioned event log for asynchronous, replayable pipelines—economy audit trails (anti-duping forensics), telemetry/analytics, anti-cheat anomaly detection, and decoupling heavy writes from the simulation tick.
- **PostgreSQL:** Default choice for **strongly consistent ACID** state (accounts, characters, bank inventories, auction house trades, guild permissions—see [06-virtual-economies-and-trading.md](./06-virtual-economies-and-trading.md)). Scales comfortably for most indie/mid-size MMOs with proper indexing, connection pooling (PgBouncer), and partitioning.
- **ScyllaDB:** C++ shard-per-core Cassandra-compatible wide-column database (no JVM GC pauses). Famous for Discord's migration of trillions of messages—ideal for massive write-heavy workloads like global chat history, combat logs, mail archives, and persistent world telemetry when single-node Postgres write throughput saturates.

---

## 5. Decision Tree & Stack Selection Matrix

### 5.1 Decision Flowchart

```mermaid
flowchart TD
    Start["Start: Define Your MMO Target"] --> Q1{"Browser-first zero-install client?"}
    Q1 -- "Yes" --> Q1a{"2D or 3D?"}
    Q1a -- "2D" --> W2D["PixiJS / Phaser + TS + WebSockets (or WebTransport) + Colyseus / Rust / SpacetimeDB"]
    Q1a -- "3D" --> W3D["Babylon.js / Three.js (WebGPU) + Binary WS/WebTransport + Rust / Go / SpacetimeDB"]

    Q1 -- "No (Native PC / Mobile / Console)" --> Q2{"Team size & visual target?"}
    Q2 -- "AAA / AA (30+ devs, high-fidelity 3D)" --> Q2a{"Custom engine veterans + 10yr funding?"}
    Q2a -- "Yes" --> Custom["Custom C++ Client & Headless Server (or heavily modified UE5 + custom mesh)"]
    Q2a -- "No" --> UE5Stack["UE5 (Iris + World Partition + GAS) + C++ / Agones + Postgres / NATS"]

    Q2 -- "Small / Indie (1–15 devs)" --> Q3{"Target Combat Pacing & Scale?"}
    Q3 -- "Tick-based / Social / Sandbox / Survival-light" --> IndieCalm["Unity or Godot 4 Client + SpacetimeDB OR C#/.NET (Orleans) + Postgres"]
    Q3 -- "Cross-platform PC + Mobile (Albion-style)" --> IndieMobile["Unity (MVC Client) + Decoupled C#/.NET or Go/Rust Server + Nakama/EOS + Postgres"]
    Q3 -- "Action-combat / High-density Open World" --> IndieAction["UE5 / Unity / Bevy Client + Authoritative Rust (Tokio) or C# Server + Binary UDP + Postgres + Redis"]
```

### 5.2 Stack Matrix by Team Size, Genre & Target Scale

| Profile | Team Size | Target CCU | Recommended Client | Recommended Server & Middleware | Typical Failure Mode to Avoid |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **Browser 2D Co-op / Sandbox** | 1–3 | 100–2,000 | Phaser / PixiJS | TypeScript (Colyseus) or SpacetimeDB + Postgres | Sending JSON blobs every frame over WebSockets instead of binary deltas. |
| **Indie Stylized 3D / Tab-Target** | 2–8 | 500–5,000 | Godot 4 (C#) or Unity | Standalone C#/.NET (or Orleans) or Rust + EOS (free social) + Postgres | Putting game simulation inside Godot's SceneTree or Unity `MonoBehaviour`s. |
| **Cross-Platform PC+Mobile MMO** | 8–25 | 2,000–25,000 | Unity (strict MVC client) | C#/.NET zone servers + Nakama/PlayFab + Redis + Postgres | Coupling Unity physics/UI to server authority; paying per-CCU relay fees forever. |
| **Action-Combat Indie/AA** | 10–40 | 5,000–50,000 | UE5 (or Bevy/Unity) | Custom Rust (`tokio`) or C++ UDP zone servers + Agones + NATS + Postgres | Running unmodified UE5 legacy replication for 100+ fighting players in one zone. |
| **AAA Seamless Open-World** | 100+ | 100,000+ | Custom C++ or heavily forked UE5 (Iris) | Custom C++ cell/mesh servers + NATS/Kafka + ScyllaDB + Postgres | Choosing a rigid single-player engine (*Crystal Tools* lesson) without streaming/crowd profiling. |

---

## Key Practical Takeaways

1. **Separate client rendering from server authority on day one.** Even when using Unity or UE5, resist binding persistent world state to engine scene objects.
2. **Tail latency beats average throughput.** A Rust or tuned C#/.NET server with zero GC stalls beats a language that averages slightly higher HTTP RPS but freezes for 120 ms during Gen2 collections.
3. **Start with boring persistence.** PostgreSQL + Redis + NATS handles far more concurrent MMO players than most indie games ever achieve; adopt Kafka/ScyllaDB only when measured write/audit bottlenecks justify the ops burden.
4. **Exploit free ecosystem leverage early.** EOS (free cross-platform identity/voice/EAC) and permissively licensed tools (Godot `MIT`, Bevy `MIT`/`Apache-2.0`, Agones `Apache-2.0`, Nakama `Apache-2.0`) drastically lower pre-revenue burn compared to proprietary BaaS suites. Always audit source-available licenses like SpacetimeDB (`BSL 1.1`) before committing—see [05-open-source-mmorpgs-reference.md](./05-open-source-mmorpgs-reference.md).

---

## References & Further Reading

- Epic Games — [Unreal Engine Iris Replication System Documentation](https://dev.epicgames.com/documentation/en-us/unreal-engine/iris-replication-system-in-unreal-engine)
- Epic Games — [Unreal Engine Licensing & Pricing](https://www.unrealengine.com/en-US/license)
- Unity — [A Message to Our Community (Cancellation of the Runtime Fee)](https://unity.com/blog/unity-is-canceling-the-runtime-fee)
- Godot Engine — [High-Level Multiplayer Documentation](https://docs.godotengine.org/en/stable/tutorials/networking/high_level_multiplayer.html)
- Clockwork Labs — [SpacetimeDB Documentation & BitCraft Architecture](https://spacetimedb.com/docs) · [GitHub](https://github.com/clockworklabs/SpacetimeDB)
- Heroic Labs — [Nakama Open-Source Game Server](https://heroiclabs.com/nakama/) · [GitHub](https://github.com/heroiclabs/nakama)
- KBEngine — [Source-Available MMORPG Server Engine (study only)](https://github.com/kbengine/kbengine)
- Top Free Games — [Pitaya Scalable Game Server Framework (Go)](https://github.com/topfreegames/pitaya)
- NetEase — [Pomelo Distributed Game Server Framework](https://github.com/NetEase/pomelo)
- Microsoft — [Orleans Virtual Actor Framework Documentation](https://learn.microsoft.com/en-us/dotnet/orleans/)
- Google Cloud / Ubisoft — [Agones Kubernetes Game Server Orchestration](https://agones.dev/site/)
- Epic Games — [Epic Online Services (EOS)](https://dev.epicgames.com/en-US/services)
- Microsoft — [Azure PlayFab Multiplayer Servers Pricing](https://learn.microsoft.com/en-us/gaming/playfab/features/multiplayer/servers/multiplayer-servers-billing-summary)
- Bevy Engine — [Bevy Data-Driven Rust Engine](https://bevy.org/)
- Veloren — [Open-Source Rust Multiplayer Voxel RPG](https://github.com/veloren/veloren)
- Discord Engineering — [How Discord Stores Trillions of Messages (ScyllaDB)](https://discord.com/blog/how-discord-stores-trillions-of-messages)
- PixiJS — [PixiJS 2D WebGL/WebGPU Renderer](https://pixijs.com/) · Babylon.js — [Babylon.js](https://www.babylonjs.com/)
- GDC Vault — [ArenaNet: *Guild Wars* Microservices and 24/7 Uptime](https://www.gdcvault.com/play/1024319/)
