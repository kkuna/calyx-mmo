# 01 — MMORPG System Architecture

## How this applies to Calyx

This is background written on 31 December 2026, before the engine was chosen. Where it differs from the numbered documents in [docs/](../../), those documents win.

- Calyx has one Unreal world that has the final say, for up to 20 friends. Solo play runs it inside the game. Shared play today uses a server run from the Unreal editor on one PC. A packaged dedicated server and a private host are still to be verified. See the [technical architecture](../../03-technical-architecture.md).
- Taken up: clients send what they want to do and the server decides what happens. A saved character is checkpointed every 30 seconds. Loot, gear and other valuable changes are written at once in a database transaction, with a receipt and an audit log row. One worker owns the database connection.
- Not taken up: PostgreSQL. Calyx saves to SQLite, a database kept in one file on the host. One friends' server does not need a separate database service.
- Not taken up: gateways, separate services, sharding, layering, server meshing and fencing tokens. Twenty friends share one server, so no character moves between processes. Planned dungeons are reserved areas inside the same world.
- There is no accounts service yet. Anyone at the host PC can pick a free save slot. A private sign-in with Discord and a list of allowed players is planned.

---

An MMORPG backend is a stateful, soft-real-time distributed system operating under adversarial clients, skewed spatial demand, and a persistent virtual economy where a single concurrency bug can destroy months of player trust. Unlike stateless web services—where any request can hit any replica and errors are localized—an MMORPG must continuously simulate thousands of interacting entities inside shared memory at fixed tick rates while durably guaranteeing that currency, items, and character state cannot be duplicated, rolled back, or lost.

This document is a reference guide to how production MMORPGs are architected end-to-end: simulation ownership, process and service topologies, world partitioning models, database persistence and fencing, fault tolerance and zero-downtime patching, and concrete blueprints scaled from a solo indie prototype to a global live-service cluster.

For companion deep dives, see:
- [Engines & Tech Stacks](./02-engines-and-tech-stacks.md)
- [Networking & Multiplayer](./03-networking-and-multiplayer.md)
- [Gameplay Loops & Fun](./04-gameplay-loops-and-fun.md)
- [Open-Source MMORPGs Reference](./05-open-source-mmorpgs-reference.md)
- [Virtual Economies & Trading](./06-virtual-economies-and-trading.md)
- [Security, Anti-Cheat & Botting](./07-security-anticheat-and-botting.md)
- [LiveOps, Tooling & Content Scale](./08-liveops-tooling-and-content-scale.md)
- [Economics, Hosting & Indie Roadmap](./09-economics-hosting-and-indie-roadmap.md)

---

## 1. The Authoritative Client-Server Model & Simulation Ownership

Every serious MMORPG is built on one non-negotiable security and consistency rule: **never trust the client**. The client is an input collector and a rendering terminal; the server owns the canonical simulation state. This principle—documented in foundational references such as Gabriel Gambetta's *Client-Server Game Architecture* series, Glenn Fiedler's *Gaffer On Games*, and Valve's *Source Multiplayer Networking*—becomes existential in MMORPGs because progression and virtual goods are persistent across years and carry real-world economic value (see [Security, Anti-Cheat & Botting](./07-security-anticheat-and-botting.md)).

### 1.1 Simulation Ownership: Client vs. Server

| Concern | Client Owns | Server Owns | Why |
| :--- | :--- | :--- | :--- |
| **Raw Input Capture** | Keyboard, mouse, controller, camera pitch/yaw | Validation of command rate, sequence, and legality | Clients must read hardware locally; server rejects impossible inputs or packet floods. |
| **Movement & Physics** | Local prediction, animation blending, ragdolls, cosmetic cloth/particles | Authoritative position, velocity, collision against world geometry, navigation mesh | Prevents teleportation, speed hacks, fly hacks, and noclipping through locked doors or terrain. |
| **Combat & Hit Resolution** | Target selection UI, telegraph rendering, VFX/SFX triggers, damage numbers | Cooldowns, resource costs (mana/stamina), line-of-sight, range checks, hit/crit/mitigation math, lag compensation history | Prevents instant-kill packets, cooldown bypasses, and desynced deaths. |
| **AI & World Ecology** | Ambient critters, decorative NPCs, client-side audio ambience | Enemy aggro tables, pathfinding, patrol routes, spawn timers, world-event state machines | Keeps all observers seeing the same threats and prevents loot-farming manipulation. |
| **Visibility & Fog of War** | Camera frustum culling, LOD, shader occlusion | Area-of-interest (AOI) filtering, stealth/invisibility gating, hidden quest NPC gating | Prevents wallhacks and ESP cheats—never transmit data the player is not authorized to know. |
| **Economy & Inventory** | UI layout, drag-and-drop preview, optimistic tooltip display | Loot table rolls, item creation/destruction, currency balances, trade escrow, auction house state | Guarantees scarcity and prevents item/gold generation via memory editing. |
| **Audio, UI & Localization** | Rendering, audio mixing, UI layout, input bindings, accessibility | Chat filtering, localized error keys, server-side permission checks | Keeps presentation bandwidth near zero while preserving single-source-of-truth rules. |

### 1.2 Why Peer-to-Peer (P2P) Fails for MMORPGs

Peer-to-peer topologies (including deterministic lockstep and host-migration relay meshes) succeed in small-lobby games (2–8 players) such as RTS titles and fighting games, where matches are short, player counts are bounded, and trust boundaries are softer. They collapse completely for MMORPGs for five structural reasons:

1. **Quadratic Bandwidth & Connection Explosion:** In a full mesh of $N$ peers, total edge connections grow as $O(N^2)$—specifically $N(N - 1)/2$. With 100 players in a city hub, that is 4,950 peer links; with 500 players in a raid or siege, 124,750 links. Even with relay servers, consumer residential uplinks cannot sustain broadcasting authoritative state deltas to hundreds of nearby observers.
2. **Lowest-Common-Denominator Lockstep:** Deterministic lockstep runs only as fast as the slowest, highest-latency peer. In a persistent world with players on fiber, Wi-Fi, and mobile networks across continents, one packet drop stalls every player in sight.
3. **Host Authority = Guaranteed Cheating & Item Forgery:** If any client acts as host for a zone, combat encounter, or loot roll, that player can inspect memory (revealing stealth players and rare spawns), drop arbitrary packets (lag-switching), or forge loot drops. In a persistent economy, one compromised host corrupts the entire global market.
4. **IP Exposure & DDoS Liability:** Direct P2P leaks every player's public IP address to strangers, enabling trivial targeted DDoS attacks during competitive PvP or guild territory wars.
5. **No Persistent World Without Players Online:** A persistent world requires AI, resource timers, mail delivery, auction house expirations, and offline progression to run 24/7 with zero nearby players. P2P has no durable anchor for headless state or ACID transaction enforcement.

> **Practical nuance (predicted presentation vs. authoritative truth):** Strict server authority does *not* mean sluggish "wait for round-trip" feel. Action and tab-target MMORPGs hide round-trip time (RTT) via **client-side prediction** and **server reconciliation** for local movement, **entity interpolation** for remote players, and bounded **lag compensation** for targeted/skillshot abilities (see [Networking & Multiplayer](./03-networking-and-multiplayer.md)). What stays inviolable is *who commits state changes*: the client proposes *intent* ("move forward at tick 418", "cast Fireball at target `GUID_92f`"), never *outcome* ("I am now at `(x,y,z)`", "target took 5,000 damage").

---

## 2. Microservice & Process Topology

Production MMORPGs separate real-time, stateful spatial simulation from stateless or transaction-oriented backend services. As ArenaNet famously proved starting with the original *Guild Wars* in 2005 (and later expanded for *Guild Wars 2* and documented in GDC talks like *Guild Wars' Microservices and 24/7 Uptime*), splitting concerns into isolated processes provides **fault isolation**, **independent scaling**, and **zero-downtime updates**. Crucially, ArenaNet draws a useful distinction between **microservices** (small, fast, horizontally scalable services like chat, login, and trading) and **macroservices** (large, long-lived, stateful map/zone simulation processes that can stay alive in memory for weeks).

### 2.1 Core Service Breakdown

| Service / Process | Statefulness | Primary Protocol | Scaling Axis | Failure Blast Radius |
| :--- | :--- | :--- | :--- | :--- |
| **Auth / Login & Lobby** | Stateless + Redis/DB token store | HTTPS / TLS / gRPC | Concurrent login spikes (launch-day bursts) | New logins stall; already-connected players keep playing. |
| **Gateway / Proxy / Connection Manager** | Semi-stateful (socket table, session routing, rate limits) | UDP/QUIC or TCP to client; internal gRPC/binary RPC to world | Total CCU, packet-per-second (PPS) fanout, DDoS shielding | Players on that gateway drop and reconnect via failover gateway; world simulation survives. |
| **World / Zone Simulation** | Heavily stateful (in-memory entities, physics, AI, combat) | Internal binary RPC / gRPC / message bus | Spatial density (players × entities per zone/sector) | Local zone restarts or rolls back to last checkpoint (or recovers from replication layer). |
| **Instance / Dungeon Manager** | Control plane + ephemeral pod fleet (e.g., Agones/Kubernetes) | gRPC / REST allocation API; direct or proxied game UDP | Active party/raid runs (elastic scale-to-zero) | Only the single dungeon/raid run drops; open world unaffected. |
| **Chat / Social / Guild / Party** | Stateful routing + pub/sub channels + durable history | WebSocket/TCP via Gateway; Redis/NATS pub/sub internally | Messages/sec, guild roster size, global channel fanout | Chat or guild UI degrades temporarily; combat and movement continue. |
| **Economy / Auction House / Mail** | Strongly consistent ACID service + append-only ledger | gRPC / transactional REST; internal command queue | Trades/sec, search queries/sec (read/write separated) | Market/mail pauses cleanly via circuit breaker; prevents dupes during DB faults. |
| **Telemetry / Analytics / Audit** | Stateless ingestion collectors → append-only stream | Kafka / Kinesis / NATS JetStream; batch Parquet/OLAP | Events/sec (movement samples, combat logs, economy deltas) | Zero gameplay impact; buffered locally or shed under pressure. |
| **Control Plane / Orchestration** | Consensus store (etcd/Consul) + shard/fleet manager | gRPC, Kubernetes API, health probes | Total nodes, builds deployed, auto-scaling velocity | Existing sessions keep running; new spawns/handoffs/failovers pause. |

### 2.2 Reference Service Topology Diagram

```mermaid
flowchart TB
    subgraph Clients["Game Clients"]
        C1["Client A (Input and Render)"]
        C2["Client B (Input and Render)"]
    end

    subgraph Edge["Edge and Admission Layer"]
        LB["L4/L7 Load Balancer and DDoS Shield"]
        AUTH["Auth / Login Service (OIDC, Queue, Session Token)"]
        GW1["Gateway / Proxy 1 (TLS, UDP/QUIC, Routing, Crypto)"]
        GW2["Gateway / Proxy 2 (TLS, UDP/QUIC, Routing, Crypto)"]
    end

    subgraph Sim["Stateful Simulation Layer"]
        Z1["Zone Sim Process A (Open World Sector 1)"]
        Z2["Zone Sim Process B (Open World Sector 2)"]
        INST["Ephemeral Instance Fleet (Dungeons / Raids / Arenas)"]
    end

    subgraph Domain["Backend Domain Services (Decoupled)"]
        SOC["Chat / Social / Party / Guild Service"]
        ECON["Economy / Auction House / Mail Service"]
        PERS["Persistence Worker / State Broker (Fenced Writes)"]
    end

    subgraph Control["Control Plane and Orchestration"]
        COORD["Shard & Session Coordinator (etcd / Leases / Fencing)"]
        ORCH["Instance Manager (Agones / K8s / Open Match)"]
        REG["Service Registry and Build Router"]
    end

    subgraph Data["Storage and Event Backbone"]
        CACHE["In-Memory Cache & Pub/Sub (Redis / NATS)"]
        DB["Primary ACID Database (Sharded PostgreSQL / SQL)"]
        LEDGER["Append-Only Event Log (Kafka / Kinesis)"]
        OLAP["Telemetry / Anti-Cheat / OLAP Warehouse"]
    end

    C1 -->|"HTTPS Login"| LB
    C2 -->|"HTTPS Login"| LB
    LB --> AUTH
    AUTH -->|"JWT / Session Ticket"| C1
    AUTH -->|"JWT / Session Ticket"| C2
    AUTH -->|"Create Session Lease"| COORD

    C1 -->|"Encrypted UDP/QUIC"| GW1
    C2 -->|"Encrypted UDP/QUIC"| GW2

    GW1 -->|"Internal RPC (Entity Inputs)"| Z1
    GW1 -->|"Internal RPC"| Z2
    GW2 -->|"Internal RPC"| Z2
    GW2 -->|"Internal RPC"| INST

    GW1 -->|"gRPC"| SOC
    GW2 -->|"gRPC"| SOC

    Z1 <-->|"Border Handoff / Ghost Sync"| Z2
    Z1 -->|"ACID Trade / AH / Mail RPC"| ECON
    Z2 -->|"ACID Trade / AH / Mail RPC"| ECON
    INST -->|"Loot / Completion Commit"| ECON

    Z1 -->|"Dirty-State Checkpoints (Token)"| PERS
    Z2 -->|"Dirty-State Checkpoints (Token)"| PERS
    INST -->|"End-of-Run Snapshot"| PERS

    Z1 -->|"Dungeon Queue Request"| ORCH
    ORCH -->|"Allocate Warm Pod"| INST
    COORD <-->|"Lease Renewal & Fencing Token"| Z1
    COORD <-->|"Lease Renewal & Fencing Token"| Z2
    REG -.->|"Route New Builds"| GW1
    REG -.->|"Route New Builds"| GW2
    REG -.->|"Spawn Versioned Nodes"| ORCH

    SOC <--> CACHE
    ECON -->|"SERIALIZABLE / Row Locks"| DB
    PERS -->|"Fenced Batch Writes"| DB
    ECON -->|"Immutable Item/Currency Events"| LEDGER
    Z1 -.->|"Async Telemetry"| LEDGER
    Z2 -.->|"Async Telemetry"| LEDGER
    LEDGER --> OLAP
```

### 2.3 Key Architectural Invariants of This Topology

1. **Identity Decoupled from Socket Location:** As ArenaNet implemented in *Guild Wars 2*, clients and internal services must route by **logical IDs / GUIDs** (account GUID, character GUID, party GUID, program ID) rather than hardcoded IP:port pairs or transient entity integers. That single decision unlocks zero-downtime server migration, transparent gateway reconnects, and concurrent dual-build deployments.
2. **Gateway Termination:** Clients never open direct TCP/UDP sockets to internal microservices, database servers, or neighbor zone processes. Gateways terminate encryption, enforce per-account rate limits, translate external packet framing into internal RPCs, and multiplex a single client connection across World, Chat, and secondary gRPC streams. (Notably, CCP Games' *Quasar* platform introduced direct gRPC channels from the client to independent microservices for non-combat features like Skill Plans and Corporation Projects precisely to bypass the main *Tranquility* Python simulation loop and its Global Interpreter Lock.)
3. **Read/Write Separation on Peripheral Systems:** Auction House search, leaderboards, and guild roster lookups are heavily read-biased and tolerate seconds of staleness; route them to read replicas or materialized caches while isolating balance deductions and item escrows on the primary transactional writer.
4. **Never Let Auxiliary Queues Block the Simulation Tick:** A zone simulation thread running at 10–30 Hz (33–100 ms tick budget) must **never** perform synchronous blocking SQL queries, HTTP calls, or disk I/O. All persistence, economy RPCs, and telemetry calls are dispatched asynchronously to worker queues with completion callbacks applied cleanly at the start of a subsequent tick.

### 2.4 Real-World Lesson: Login Queue Bottlenecks (*FFXIV: Endwalker*)

Separating Auth/Login does not automatically guarantee launch stability if the **queue capacity itself** is centrally bound. During *Final Fantasy XIV: Endwalker*'s December 2021 launch, login requests were funneled through a centralized lobby server per Logical Data Center (e.g., Aether, Primal, Chaos) with a hardcoded safety cap of roughly **17,000 queued players** to protect the lobby server from memory exhaustion and cascading crashes. When peak concurrency blew past that limit, players received **Error 2002** and were ejected from the launcher—even when individual worlds or instance servers had headroom. Square Enix mitigated the crisis by optimizing lobby memory, raising queue caps, and adding **Error 2002 grace periods** (holding a player's queue slot briefly on packet loss so they wouldn't lose hours of wait time). The lesson for architects: **your admission queue needs its own horizontal scaling, slot-reservation grace window, and load-shedding backpressure independent of your world servers.**

---

## 3. World Partitioning Topologies

Because a single CPU core can only simulate a bounded number of interacting entities per tick—dominated by $O(N^2)$ proximity checks, collision, and AOI fanout (which scales with both entity density and observer count)—every MMORPG must partition its world along some combination of **space**, **population**, and **narrative state**.

### 3.1 Taxonomy & Comparison Table

| Topology | Max CCU per Contiguous Area | Handoff / Latency Complexity | Social Cohesion | Infrastructure Cost Profile | Real-World Examples |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **Classic Realms / Shards** | ~2,000–3,500 per realm (~150–400 per hotspot before lag) | Low (static realm DB; optional continent handoff) | Very high *inside* a realm; zero *between* realms (friends split, dead realms) | Predictable fixed cost per realm; wasteful on low-pop realms | Early *World of Warcraft* (2004), *EverQuest*, *New World* (2,000–2,500 world cap) |
| **Zone / Map / Channel Servers** | ~100–500 per map channel (tunable hard cap) | Low (explicit loading screen on zone/channel swap) | Medium (fragmented by channel selection; chat/AH shared across realm) | Good elasticity; spin down empty channels, scale hot zones | *Final Fantasy XIV* zones, *Ragnarok Online*, *MapleStory*, *Lost Ark* |
| **Megaservers, Sharding & Layering** | ~100–300 per shard/map copy; unlimited *virtual* region CCU | Medium (invisible cross-shard phasing or map hop; social-graph router) | High at guild/region level; immersion quirks when friends vanish at shard borders | High utilization efficiency; pay for active demand, not empty maps | *Guild Wars 2*, *Elder Scrolls Online*, *WoW* Retail Sharding & Classic Layering |
| **Seamless Single-Shard (Static & Cluster)** | ~500–4,000+ (with TiDi or spatial culling / density caps) | High (continuous border handoffs, ghost entities, or cluster transitions) | Maximum (shared history, economy, territory wars, unified world) | High peak compute for hotspot reinforcement; moderate average cost | *EVE Online* (Tranquility + TiDi), *Albion Online* (region single-shard clusters) |
| **Dynamic Server Meshing** | Theoretically elastic (limited by client render/AOI and cross-node edge bandwidth) | Very High (dynamic boundary splits, detached Replication Layer, multi-node entity ownership) | Maximum (no hard realm walls; seamless transitions across space/POIs) | Complex orchestration overhead; potential high cross-AZ network egress | *Star Citizen* (Static Mesh in Alpha 4.0 → Dynamic Mesh roadmap) |

### 3.2 Topology Deep Dives

#### Classic Realms / Shards
Each "server" (realm/world) is an isolated copy of the entire game world with its own economy, guilds, and character database.
- **Strengths:** Simple mental model; strong local community identity and server reputation; zero cross-shard economic contagion; straightforward world merges later if needed.
- **Weaknesses:** Extreme population skew. Launch hype creates multi-hour queues (forcing studios to spin up emergency realms), and post-launch churn leaves behind "dead servers" where raiding and territory warfare break. *New World* illustrates this clearly: Amazon Games ran each world set on AWS (EC2 Remote Entry Points + Hub simulation nodes + DynamoDB + Kinesis) with strict **2,000–2,500 concurrent player caps** tuned for its resource scarcity and territory-control design, then had to execute repeated **world merges** once launch populations normalized.
- **WoW's Seamless Continents:** Even inside a single classic realm, 2004 *World of Warcraft* differentiated itself from *EverQuest* by eliminating loading screens inside continents—streaming terrain on the client while running each continent/cluster on dedicated server blades. When hundreds of players converged at Tarren Mill or a world boss, that single process CPU saturated, producing severe "world lag."

#### Zone / Map / Channel Servers
The world is divided by discrete maps separated by portals/loading screens, and popular maps can spawn numbered **channels** (Channel 1, Channel 2, etc.) sharing the same backend economy and chat.
- **Strengths:** Trivial horizontal scaling; clean blast-radius isolation (one crashing map doesn't kill the continent); loading screens hide database handoffs and session lease transfers completely—eliminating an entire class of seamless-border dupe bugs.
- **Weaknesses:** Breaks seamless exploration feel; manual channel selection can fracture spontaneous open-world encounters (though party teleporting mitigates it). *Final Fantasy XIV* pairs discrete zone maps with cross-world instanced duties and data-center travel, keeping world tick costs tightly bounded.

#### Megaservers, Sharding, Layering & Phasing
Rather than asking players to pick a realm and risk landing on an empty world, megaservers pool everyone in a region (e.g., NA, EU) behind a single logical entry point and dynamically spin map copies up or down.
- **ArenaNet's *Guild Wars 2* Megaserver (2014):** Uses a **social-graph heuristic** (party, guild, language preference, home world, population density) to route players arriving on a map into the most socially relevant active instance, dynamically closing empty copies.
- **ZeniMax's *Elder Scrolls Online* Megaserver:** Eliminated server-select entirely per region/platform (laying the groundwork for *One Tamriel*), sharing a single unified economy/database per region while reserving specialized high-capacity instances for massive open-world Alliance War PvP in Cyrodiil.
- **Sharding vs. Layering vs. Phasing (*World of Warcraft*):** These three terms are frequently conflated but serve distinct architectural purposes:
  - **Sharding** is *zone-level / local-area* dynamic load balancing (including cross-realm pooling). It efficiently prevents lag during expansion launches but creates the "sharding paradox" where players pop in and out of existence at invisible coordinate borders.
  - **Layering** is *continent-wide* duplication created for *WoW Classic* to support tens of thousands of players on realms whose vanilla geography was tuned for ~2,500 CCU. Layers preserve macro-continuity across an entire continent so players don't abruptly phase between adjacent zones, and are intended to be collapsed back down once populations spread out. (Blizzard engineers have candidly described layering as sharding wrapped in continent-scoped routing rules.)
  - **Phasing** is *narrative/quest-state* partitioning—not a load-balancing tool. Two players at the exact same `(x, y, z)` coordinates see different towns, NPCs, or enemies based on individual quest completion flags.

#### Seamless Single-Shard Worlds
All players in a region (or the entire globe) inhabit one shared economy, one shared political map, and one continuous world. Two distinct engineering solutions dominate production today:

1. **Cluster-Per-Solar-System + Time Dilation (*EVE Online*):**
   CCP Games' single-shard *Tranquility* cluster (originally built in 2003 on customized **Stackless Python** micro-threads called *tasklets* and the **MachoNet** distributed object RPC layer, later boosted by **CarbonIO** IOCP networking in 2011 and decoupled via **Quasar** gRPC microservices starting in 2021) assigns solar systems to cluster nodes. Popular systems (like Jita) or anticipated fleet battles are reinforced onto dedicated bare-metal nodes. Because Python's **GIL** and single-process simulation still impose a hard CPU ceiling when thousands of players dogpile one grid, CCP introduced **Time Dilation (TiDi)** in 2012. When CPU load exceeds 100%, TiDi dynamically slows the local simulation clock down to as low as **10% real time** (`0.1x` speed, i.e., 10× slower). Players trade real-time responsiveness for **total tactical determinism and connection stability**—avoiding dropped commands and server crashes during historic multi-thousand-player fleet wars.
2. **Spatial Zone Clusters (*Albion Online*):**
   Sandbox Interactive presents a "One World" single-shard experience per region where every city, open-world zone, and dungeon is a discrete cluster hosted on C# game servers built atop Exit Games' **Photon Server** (native C++ socket core running managed C# gameplay logic shared with the Unity client, backed by **Apache Cassandra** for high-write-throughput persistence and **PostgreSQL** for query-heavy relational workloads). Moving between zones triggers a fast, transparent border handoff orchestrated by world/master services.
3. **Detached Replication Layer & Server Meshing (*Star Citizen*):**
   Cloud Imperium Games (CIG) separated **authoritative state storage** from **physics/AI compute**. The **Replication Layer** holds the master entity graph (seeded via Persistent Entity Streaming in Alpha 3.18), while Dedicated Game Servers (DGS) effectively *rent* the authority to simulate bounded volumes of space.
   - In **Static Server Meshing** (shipped in Alpha 4.0 preview), spatial boundaries are fixed ahead of time (e.g., separate nodes for Stanton vs. Pyro, or planets vs. orbital space). Crossing a border transfers entity authority smoothly, and a DGS crash no longer disconnects clients—the Replication Layer simply routes them to a replacement node.
   - **Dynamic Server Meshing** (the target architecture) allows the Shard Manager to shrink a hot node's spatial volume in real time, spin up an adjacent DGS, offload part of a station or fleet battle, and collapse back down afterward.

### 3.3 Post-Mortem Lessons from SpatialOS / Improbable

In the mid-2010s, Improbable pitched **SpatialOS** as a turnkey distributed operating system that would abstract away world partitioning entirely: developers would write game logic against a giant unified entity database sharded dynamically across heterogeneous cloud workers (physics workers, AI workers, client workers) crossing fluid boundaries in real time. The subsequent realities of flagship projects—including Bossa Studios' ***Worlds Adrift*** (shut down July 2019), Automaton's ***Mavericks: Proving Grounds*** (studio entered administration before shipping its promised 1,000-player battle royale), and Midwinter's ***Scavengers*** (match-based pivot that later wound down)—plus Improbable's own 2022–2023 pivot toward **MSquared (M2)** / Project Morpheus metaverse events (selling Inflexion Games to Tencent and raising $150M for Web3/event spaces), revealed four hard architectural truths:

1. **Cross-Worker Serialization & Boundary Thrashing:** Tightly coupled simulations—especially rigid-body physics like colliding airships and falling debris in *Worlds Adrift*—do *not* partition cleanly across network links. When objects straddle worker boundaries, every tick generates heavy inter-process serialization, IPC latency, and cross-node consensus overhead, producing rubber-banding and physics explosions precisely when action peaks.
2. **Debugging Blindness ("Distributed Black Box"):** Tracing a single desync or frame hitch across game engine code (Unity/Unreal), the SpatialOS SDK, worker authority flips, and cloud routing multiplied engineering triage time dramatically compared to an owned process boundary.
3. **Unfavorable Cloud Unit Economics:** Keeping continuous persistent cloud worker fleets running for AI ecosystems, physics, and world persistence created a severe baseline burn rate. When Early Access player counts didn't scale into the millions, infrastructure cost outpaced revenue. As Bossa co-founder Henrique Olifiers candidly reflected, too much team bandwidth went into *"making the game work rather than making it the experience we wanted it to be."*
4. **Existential Middleware Lock-In:** The public 2019 licensing dispute between Improbable and Unity exposed the danger of coupling core game architecture to a third-party cloud runtime. When *Worlds Adrift* closed, players asked for self-hosted community servers—impossible without a massive rewrite to strip deeply embedded proprietary SDKs.

> **Architectural takeaway:** Prefer **explicit, coarse-grained partitioning** (zones, instanced dungeons, or owned spatial meshes with explicit ghost/handoff contracts) over transparent fine-grained entity sharding across cloud workers. The network boundary is *not* free, and hiding it usually makes performance unpredictable and debugging brutal.

---

## 4. Database & Persistence Architecture

An MMORPG database must satisfy two conflicting workloads simultaneously:
- **High-frequency ephemeral mutation:** Player positions, HP/MP ticks, buffs, AI cooldowns, and movement vectors change 10–30 times per second for thousands of players.
- **High-integrity durable mutation:** Currency transfers, auction house sales, loot drops, mail attachments, crafting results, and item deletions must be **strictly durable, atomic, and auditable**—a single race condition creates an economy-destroying dupe.

### 4.1 Hot In-Memory World State vs. Durable Cold Storage

The world simulation process **is** the hot primary cache for active players and zones. Writing positions or combat ticks directly to PostgreSQL/MySQL/DynamoDB on every tick destroys throughput and tail latency. Instead, production architectures split state into tiers:

| Tier | Contents | Backing Store | Durability / Recovery Target |
| :--- | :--- | :--- | :--- |
| **L0 — Hot Simulation RAM** | Active entities, physics transforms, aggro tables, active buffs, combat cooldowns, transient projectiles | Zone process heap / ECS arrays | Rebuilt or rolled back on process crash (seconds of volatile progress acceptable *if* economy is ACID) |
| **L1 — Fast Shared Coordination** | Active session leases, party/guild presence, AH read caches, rate limits, cross-zone routing tables | Redis / Valkey / etcd (leases) | Reconstructible from DB + heartbeats |
| **L2 — Durable OLTP Store** | Character profiles, inventories, bank vaults, quests, guild banks, auction listings, mail, housing | PostgreSQL (sharded), MySQL, CockroachDB, or DynamoDB/Cassandra (where workload fits) | Zero silent corruption; RPO ≈ 0 for economic transactions |
| **L3 — Immutable Audit & Event Log** | Every item mint/burn/transfer, currency faucet/sink, trade receipt, GM action, ban/appeal trail | Kafka / Kinesis → S3 Parquet / ClickHouse / BigQuery | Forensic replay, dupe detection, inflation dashboards, rollback auditing |

### 4.2 Write-Behind Checkpointing vs. Immediate ACID Transactions

Use a **two-lane persistence strategy**—never treat XP ticks and rare-item trades identically:

- **Lane A — Write-Behind Checkpointing & Dirty-Flag Batching (Low-Value / High-Frequency State):**
  - Covers: character position, HP/MP, non-critical buff timers, exploration fog, minor XP accumulation, cosmetic presets.
  - Mechanism: Each mutable subsystem maintains a **dirty flag** (or bitmask). Every $T$ seconds (typically 15–120 s, plus on clean logout/zone transition), a background persistence worker snapshots dirty entities, batches updates into compressed bulk upserts, and flushes asynchronously to L2.
  - **Crash rollback risk:** If a zone process crashes hard (`SIGKILL` / kernel panic), players lose up to $T$ seconds of *Lane A* progress (e.g., walking 40 meters back, regaining a sliver of XP).
  - **Mixed-lane hazard (CRITICAL):** If a player trades an item (Lane B, committed immediately) and then the zone crashes before Lane A flushes the sender's position or quest flag, *asymmetry* occurs! Worse: if inventory removal happens in RAM (Lane A) while recipient mail insertion commits immediately (Lane B), a crash **duplicates the item**. Therefore, **every ownership transfer must execute both sides inside the same atomic Lane B boundary** (never split across dirty-flag RAM and immediate DB).

- **Lane B — Immediate ACID Transactions (High-Value / Economic State):**
  - Covers: player-to-player trades, auction house buy/list/cancel, mail with attachments, vendor buy/sell, boss/container loot rolls, currency exchanges, guild bank withdrawals, real-money cash shop fulfillment.
  - Mechanism: Execute immediately inside a database transaction (`READ COMMITTED` with explicit `SELECT ... FOR UPDATE` row locks ordered canonically by `entity_id` to prevent deadlocks, or `SERIALIZABLE` with bounded retry), **idempotency keys** (`tx_id UUID PRIMARY KEY`), and commit acknowledgement before telling the client the trade succeeded.
  - See [Virtual Economies & Trading](./06-virtual-economies-and-trading.md) for trade escrow designs and faucet/sink accounting.

### 4.3 Event Sourcing, WAL & Append-Only Ledgers for Provenance

Mutable database rows (`UPDATE inventory SET qty = qty + 1`) tell you *what* exists now, never *how* it got there. When players report a dupe or a bot network launders illicit gold through 40 mule accounts and an auction house, mutable tables leave you blind.

Production MMORPGs pair current-state OLTP tables with an **append-only item/currency ledger** (often implemented using the **transactional outbox pattern** so the state update and ledger row commit in the exact same DB transaction, then stream to Kafka/OLAP asynchronously):

- Every unique high-value item carries a permanent globally unique **`item_uid` (UUIDv7 / Snowflake ID)** rather than just a template ID (`sword_of_fire`).
- Every mutation appends an immutable record: `(event_id, tx_id, timestamp, source_actor, dest_actor, item_uid, template_id, qty_delta, reason_code, zone_id, server_build, fencing_token)`.
- **Why this pays for itself:**
  1. **Automated Dupe Detection:** A streaming job flags any `item_uid` existing simultaneously in two active inventories/mails/containers, or alerts when net `SUM(qty_delta)` diverges from expected faucet curves.
  2. **Surgical Rollbacks:** Instead of rolling back the entire realm 6 hours after an exploit, operations can trace the exact transaction DAG from `item_uid` creation through every laundered trade and remove tainted currency/items precisely.
  3. **Dispute Resolution:** Customer support verifies lost-item tickets against cryptographically ordered history rather than guessing.

### 4.4 Session Leasing, Distributed Locks & Fencing Tokens

The classic MMORPG **split-brain item-duplication exploit** works like this:
1. Zone A experiences a stop-the-world GC pause, VM freeze, or transient network partition.
2. The coordinator assumes Zone A died, expires its lease on Player `P`, and lets Player `P` log in on Zone B.
3. Player `P` trades their Sword to an accomplice on Zone B (DB commits immediately).
4. Zone A wakes up from its pause—*unaware its lease expired*—and flushes its stale write-behind snapshot of Player `P` (which still contains the Sword) to the database.
5. **Result:** Both Player `P` and the accomplice now own the Sword.

As distributed systems researcher **Martin Kleppmann** demonstrated in his landmark critique of naive lease-based locks (*How to do distributed locking*, 2016), checking *"do I still hold the lock?"* inside Zone A before writing is fundamentally broken—a pause can strike *between* the check and the write. Time-based **session leases** provide *liveness* (preventing a dead zone from locking a player forever), but only **monotonically increasing fencing tokens** provide *safety*.

#### How Fencing Tokens Work
Every time a zone acquires authority over a character (on login or zone handoff), the linearizable coordination store (e.g., PostgreSQL sequence/row, etcd, or ZooKeeper—*not* unsynchronized multi-node timers) increments and returns a strictly monotonic integer **`fencing_token`** (e.g., `33 → 34`). Every write-behind flush or economic mutation from that zone **must** carry its token, and the database itself enforces rejection of stale writes:

```sql
-- Database-enforced fencing guard (final line of defense against zombie nodes)
UPDATE characters
SET
    zone_id     = $1,
    position    = $2,
    hp          = $3,
    inventory   = $4,
    updated_at  = NOW()
WHERE
    character_id = $5
    AND fencing_token = $6;  -- Rejects 0 rows if token was superseded!
```

When issuing a new lease during login or handoff:

```sql
-- Atomic lease transfer + token bump inside coordinator/DB transaction
UPDATE character_leases
SET
    owner_node    = $1,
    fencing_token = fencing_token + 1,
    lease_expires = NOW() + INTERVAL '30 seconds'
WHERE
    character_id = $2
    AND (owner_node = $3 OR lease_expires < NOW())
RETURNING fencing_token;
```

If a stalled Zone A (`token = 33`) later wakes up and attempts to flush Player `P`, the `WHERE fencing_token = 33` clause affects **0 rows** because Zone B already bumped the row to `34`. Zone A logs a critical alert, evicts its stale local copy of Player `P`, and refuses further mutations.

### 4.5 Safe Zone-to-Zone Handoff Sequence Diagram

```mermaid
sequenceDiagram
    participant C as "Game Client"
    participant GW as "Gateway / Proxy"
    participant ZA as "Source Zone A (token=33)"
    participant DB as "ACID DB / Lease Store"
    participant ZB as "Target Zone B"

    C->>GW: "Move across Zone A->B border"
    GW->>ZA: "Input (crossing trigger)"
    Note over ZA: "1. Freeze mutations (no new trades/loot/drops)"
    ZA->>ZA: "Mark player state as TRANSFERRING"
    ZA->>DB: "2. Final Checkpoint (character_id, state, WHERE token=33)"
    DB-->>ZA: "Commit OK (1 row updated)"

    ZA->>ZB: "3. Request Handoff (character_id, expected_token=33)"
    ZB->>DB: "4. Acquire Lease (bump token 33 -> 34)"
    DB-->>ZB: "Lease Granted (owner=ZB, fencing_token=34)"
    ZB->>DB: "5. Load authoritative committed state"
    DB-->>ZB: "State Snapshot (token=34)"

    Note over ZA,ZB: "Zombie safety: any delayed write from ZA with token=33 now updates 0 rows"
    ZB-->>ZA: "Handoff Ready (token=34)"
    ZA->>ZA: "Evict player entity from memory"
    ZB->>GW: "6. Update Route (character_id -> ZB)"
    GW-->>C: "Zone Transition Ready / Seamless Stream Switch"
    C->>GW: "Resume Inputs"
    GW->>ZB: "Forward Inputs to Target Zone B"
```

---

## 5. Fault Tolerance, Graceful Degradation & Zero-Downtime Patching

Traditional server architecture assumes you can take the world offline for 4–8 hours every Tuesday morning to deploy binaries, run schema migrations, and flush leaky caches. Modern global MMORPGs serve players across every timezone simultaneously—any fixed maintenance window lands squarely in someone's prime evening hours.

### 5.1 Zero-Downtime Patching: Guild Wars 2's Dual-Build Pattern

ArenaNet's *Guild Wars 2* is the gold standard for live MMORPG patching, achieving virtually continuous uptime across more than a decade (and even completing a live, zero-downtime migration from on-premises data centers in Dallas and Frankfurt to AWS):

1. **Concurrent Versioned Builds:** Backend orchestration (historically `SpawnSrv` and service directories) supports running **multiple game builds simultaneously**—for example, `Build 1234` and newly deployed `Build 1235`.
2. **Forward-Compatible Schema & Wire Contracts:** Database migrations follow the **expand-and-contract** pattern (add nullable columns/new tables first → deploy new code writing both → backfill → retire old code → drop legacy columns in a later release) so `Build 1234` and `Build 1235` read and write the same persistent database safely.
3. **New Traffic Routing & Graceful Drain:** When a patch launches, newly spawned map instances and newly patched clients are routed exclusively to `Build 1235`. Existing `Build 1234` maps are **not killed**; players finish their active world bosses or dungeons uninterrupted (receiving a polite countdown banner to restart and patch when ready, typically within 1–2 hours). Once player count on a `Build 1234` instance reaches zero, the process drains and exits cleanly.
4. **In-Place Microservice Rolling Restarts:** Stateless/semi-stateful services (chat, trading post, auth) restart behind health checks with connection draining and automatic client retry.

### 5.2 Daily Downtime vs. Rolling Restarts (*EVE Online* Evolution)

For contrast, *EVE Online*'s single-shard *Tranquility* cluster historically required a mandatory **daily downtime** (around 11:00 UTC) to reset accumulated memory leaks, run legacy database scripts, respawn asteroid belts, and apply patches. CCP compressed this window over years down to roughly 3–4 minutes and ran live **"No Downtime" experiments** (e.g., 48 hours continuous in December 2019 and further tests in September 2021). Those tests uncovered deeply buried legacy assumptions—such as resource spawners starving after 24+ hours and subtle clock drift between proxy and simulation nodes—proving that **24/7 continuous operation must be designed in from day one**, not bolted on a decade later. Simultaneously, moving new features onto **Quasar** gRPC microservices let CCP hot-swap and patch non-core systems with zero *Tranquility* downtime.

### 5.3 Circuit Breakers, Bulkheads & Graceful Degradation Matrix

Never let a slow or failing peripheral service take down the core combat loop via thread-pool starvation or cascading retry storms. Wrap every cross-service dependency in **explicit timeouts, bounded queues, exponential backoff with jitter, and circuit breakers**:

| Failing Subsystem | Desired Degradation Behavior | What Keeps Running |
| :--- | :--- | :--- |
| **Auction House / Marketplace** | Circuit opens after threshold errors; UI displays *"Market temporarily unavailable"*; listings/gold stay locked safely in DB | Open world, combat, dungeons, chat, guilds |
| **Chat / Voice / Mail** | Drop non-critical global chat channels first; preserve party/raid critical comms; queue outbound mail writes | Movement, combat, loot, trading |
| **Instance / Dungeon Allocator** | Pause new queue pops with honest ETA banner; keep already-allocated dungeon pods untouched | Existing dungeons, all open-world zones |
| **Telemetry / Analytics Pipeline** | Drop low-priority movement samples; buffer critical economy events locally to disk ring buffer; alert ops | 100% of player-facing gameplay |
| **Persistence Worker / DB Latency Spike** | Shed non-critical Lane A checkpoints (lengthen dirty-flush interval); temporarily disable player-to-player trades and AH commits once latency exceeds SLO | Read-only exploration & combat (if safe); halts economy before dupes/timeouts occur |
| **Single Zone Process Crash** | Gateway holds client socket open briefly (reconnect grace window); coordinator bumps fencing tokens and respawns zone from last checkpoint | Every other zone, all dungeons, global chat & AH |

> **Kill-switch rule (LiveOps discipline):** Build server-side feature flags from day one to freeze *trading*, *auction house*, *mail attachments*, and *specific loot tables/skills* independently within seconds—without restarting a single zone server. In a live-economy exploit, a 30-second trade kill-switch saves the game (see [LiveOps, Tooling & Content Scale](./08-liveops-tooling-and-content-scale.md)).

---

## 6. Practical Architecture Blueprints for 3 Scales

Over-engineering kills far more indie MMORPGs than under-engineering. Match your operational complexity strictly to your team size, budget, and validated CCU (see [Economics, Hosting & Indie Roadmap](./09-economics-hosting-and-indie-roadmap.md) and [Open-Source MMORPGs Reference](./05-open-source-mmorpgs-reference.md)).

### 6.1 Scale 1 — Solo / Small Indie (100–1,000 CCU)

**Philosophy:** *Modular monolith.* Keep strict logical module boundaries in code (Auth, Gateway, Zone, Economy, Chat, Persistence), but deploy them inside **one authoritative server process** backed by a single managed PostgreSQL database. Zero Kubernetes, zero Kafka, zero distributed locks.

```mermaid
flowchart LR
    C["Game Clients"] -->|"TLS / UDP (QUIC or ENet)"| MONO["Single Authoritative Game Server Process (Modules: Auth, Gateway, Zones, Chat, Trade, Dirty-Flush)"]
    MONO -->|"ACID Tx + Append-Only Ledger Table"| PG["Managed PostgreSQL (Primary + Daily PITR Backups)"]
    MONO -.->|"Structured Logs / Metrics"| OBS["Grafana / Prometheus / Sentry"]
```

- **Suggested choices:**
  - Use **PostgreSQL** as *both* OLTP store and append-only ledger (`item_ledger` table with `BIGSERIAL` + `tx_id UUID`).
  - Isolate heavy database queries on an async worker thread pool so the 20 Hz simulation loop never blocks.
  - Partition maps internally as independent tick loops/threads/green-threads (`tokio`, goroutines, or worker threads) with message-passing queues—making future extraction into separate processes painless.
  - Implement **zero cross-node fencing bugs by construction**: one authoritative writer owns all players in memory! Still use `tx_id` idempotency keys and `SELECT ... FOR UPDATE` on trades so splitting later doesn't require rewriting economy code.
  - **Typical Hosting Footprint:** 1 high-clock bare-metal/VPS node (8–16 cores, 32–64 GB RAM) + managed Postgres + automated off-box WAL/PITR backups.
  - **Patching Strategy:** Scheduled short rolling restart (30–90 seconds) during off-peak hours with graceful pre-shutdown dirty-state flush.

### 6.2 Scale 2 — Mid-Size Studio (1,000–25,000 CCU)

**Philosophy:** *Clean process separation without over-abstracting.* Split edge connections, spatial simulation, and ephemeral instances so a single crashing map doesn't kick everyone offline and popular zones can run on dedicated CPU cores.

```mermaid
flowchart TB
    C["Game Clients"] -->|"HTTPS"| AUTH["Auth / Queue Service"]
    C -->|"UDP / QUIC"| GW["Gateway Fleet (2-4 Nodes)"]
    GW <--> Z["Zone Server Fleet (Dedicated Cores per Map/Channel)"]
    GW <--> I["Instance Fleet (Dungeons / Arenas)"]
    Z <--> NATS["Redis / NATS (Pub/Sub, Cache, Presence)"]
    Z --> ECON["Economy / AH / Mail Service"]
    ECON --> PG["PostgreSQL Primary + Read Replica"]
    Z -->|"Fenced Write-Behind"| PG
    Z -.->|"Async Events"| STREAM["NATS JetStream -> ClickHouse / S3"]
```

- **Suggested choices:**
  - **2–4 Stateless/Semi-stateful Gateways** absorb DDoS bursts, terminate TLS/encryption, and preserve client connections across zone transitions.
  - **Zone Processes** run discrete maps/channels (optional overflow channels when a zone hits target CCU, e.g., 250–400 players). Use explicit portals or quick cluster handoffs rather than complex dynamic border meshing.
  - **Redis / NATS** handles global chat pub/sub, guild presence, session routing lookup, and party matchmaking queues.
  - **Fencing Tokens Enforced in PostgreSQL:** Add the `character_leases` table (`owner_node`, `fencing_token`, `lease_expires`) from Section 4.4 before deploying multi-node zones.
  - **Dual-Build Lite:** Support graceful instance drain for dungeons/hot zones even if global patches still use a brief maintenance window.
  - **Economy Service Isolation:** Extract Auction House, Mail, and real-money store fulfillment into a dedicated process with circuit breakers and kill-switches.

### 6.3 Scale 3 — Large-Scale Global Live Service (25,000–500,000+ CCU)

**Philosophy:** *Elastic regional megaservers or dynamic spatial meshing, fully decoupled control plane, horizontally sharded persistence, immutable event backbone, and zero-downtime multi-build operations.*

- **Suggested choices:**
  - **Global Edge & Anycast / Regional Gateways:** Multi-region PoPs terminating UDP/QUIC close to players, routing over private cloud/backbone links with automated L4 DDoS scrubbing.
  - **Detached Replication / Dynamic Mesh or Megaserver Layer:**
    - For *theme-park / instance-heavy* games: *GW2*-style megaserver social-graph router + **Agones + Open Match** on Kubernetes maintaining warm pools of ephemeral dungeon/raid pods per region and build version.
    - For *seamless open-world / sandbox* games: dedicated Shard Manager + detached Replication Layer separating state ownership from physics/AI compute workers, with explicit ghost-entity border replication and graceful overload shedding (or TiDi fallback).
  - **Sharded Durable Persistence:** Horizontally sharded PostgreSQL (Citus / Vitess-style routing by `account_id` / `guild_id`) or NewSQL (CockroachDB / Spanner) for ACID global economies; wide-column stores (Cassandra / DynamoDB / ScyllaDB) strictly for high-write key-value blobs where eventual consistency or single-partition CAS is acceptable.
  - **Immutable Event Backbone:** **Kafka / Kinesis** consuming transactional-outbox rows from every economy mutation, combat telemetry stream, and login audit → feeding real-time anti-cheat/dupe detectors, BI/OLAP warehouses (ClickHouse/BigQuery), and S3 Parquet cold archives.
  - **Full Zero-Downtime Dual-Build Delivery:** Expand-and-contract schema migrations, versioned fleet pools routed by Build ID, automated canary rollouts (1% → 10% → 100% of new map spawns), and instant feature-flag kill-switches.
  - **Consensus Control Plane:** Multi-AZ **etcd** / Consul (or Raft-backed coordinator) issuing strictly monotonic fencing tokens for zone/character leases.

### 6.4 Migration Checklist: When to Graduate Scales

| Signal You Have Outgrown Your Current Scale | Target Architectural Step |
| :--- | :--- |
| Single zone/city tick consistently exceeds 50–70% of frame budget during peak events | Split hot zones onto dedicated processes (Scale 1 → 2) or enable dynamic zone channels/shards |
| A single map bug or OOM crashes and disconnects all players across unrelated zones | Extract Gateway + independent Zone processes (Scale 1 → 2) |
| Synchronous or batched writes saturate primary DB IOPS / p99 commit latency > 20 ms | Separate Lane A write-behind cadence, add read replicas for AH/search, then shard by `account_id` |
| Scheduled maintenance windows alienate major regional prime-time populations | Implement expand-and-contract migrations + dual-build map drain routing (Scale 2 → 3) |
| Launch/expansion bursts cause login failures before world servers are full | Isolate Auth/Lobby queue service with horizontally scaled slot buffers and disconnect grace windows |

---

## References & Further Reading

- **Client-Server Authority & Netcode Foundations:**
  - Glenn Fiedler, *What Every Programmer Needs To Know About Game Networking* — [gafferongames.com](https://gafferongames.com/post/what_every_programmer_needs_to_know_about_game_networking/)
  - Gabriel Gambetta, *Fast-Paced Multiplayer (Part I): Client-Server Game Architecture* — [gabrielgambetta.com](https://www.gabrielgambetta.com/client-server-game-architecture.html)
  - Valve Developer Community, *Source Multiplayer Networking* — [developer.valvesoftware.com](https://developer.valvesoftware.com/wiki/Source_Multiplayer_Networking)
- **Distributed Locking, Fencing Tokens & Persistence Safety:**
  - Martin Kleppmann, *How to do distributed locking* (Feb 2016) — [martin.kleppmann.com](https://martin.kleppmann.com/2016/02/08/how-to-do-distributed-locking.html)
- **Guild Wars 2 / ArenaNet (Microservices, Megaserver, Zero-Downtime Cloud Migration):**
  - ArenaNet, *The Megaserver System: World Building* — [guildwars2.com](https://www.guildwars2.com/en/news/the-megaserver-system-world-building/)
  - AWS Compute Blog, *How ArenaNet moved Guild Wars to the cloud: An MMORPG migration story* — [aws.amazon.com](https://aws.amazon.com/blogs/compute/how-arenanet-moved-guild-wars-to-the-cloud-an-mmorpg-migration-story/)
  - Patrick Wyatt, *Code of Honor* (ArenaNet co-founder retrospectives on *Guild Wars* backend services) — [codeofhonor.com](https://codeofhonor.com)
  - GDC Vault (search *Guild Wars Microservices and 24/7 Uptime*, Dr. Stephen Clarke-Willson / Glen Knowles) — [gdcvault.com](https://www.gdcvault.com)
- **EVE Online (Stackless Python, MachoNet, Time Dilation, Quasar):**
  - CCP Veritas, *Introducing Time Dilation (TiDi)* (April 2011) — [eveonline.com](https://www.eveonline.com/news/view/introducing-time-dilation-tidi)
  - CCP Veritas, *Time Dilation – How's That Going?* (February 2012) — [eveonline.com](https://www.eveonline.com/news/view/time-dilation-hows-that-going)
  - CCP Games, *Introducing Quasar* (October 2021, gRPC & Project Sanguine) — [eveonline.com](https://www.eveonline.com/news/view/introducing-quasar)
- **Albion Online & Star Citizen Server Meshing:**
  - David Salz (Sandbox Interactive CTO), *Albion Online* technical presentations (Photon, C#, Apache Cassandra) — [davidsalz.de](https://davidsalz.de)
  - *Unofficial Road to Dynamic Server Meshing* (Star Citizen Replication Layer, Static vs. Dynamic Mesh reference) — [sc-server-meshing.info](https://sc-server-meshing.info)
- **SpatialOS Post-Mortem:**
  - GamesIndustry.biz, *Bossa Studios to close Worlds Adrift in July* (May 2019) — [gamesindustry.biz](https://www.gamesindustry.biz/bossa-studios-worlds-adrift-shutting-down)
- **Modern Cloud-Native Instance Orchestration:**
  - Agones (Kubernetes dedicated game server orchestration) — [agones.dev](https://agones.dev)
  - Open Match (extensible open-source matchmaking framework) — [open-match.dev](https://open-match.dev)
  - AWS Architecture Blog (New World re:Invent & game backend patterns) — [aws.amazon.com](https://aws.amazon.com/blogs/architecture/)
