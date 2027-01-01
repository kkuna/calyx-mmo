# 03 — Networking, Protocols, Bandwidth Math & Multiplayer Architecture

## How this applies to Calyx

This is background written on 31 December 2026, before the engine was chosen. Where it differs from the numbered documents in [docs/](../../), those documents win.

- Calyx uses Unreal's built-in networking over User Datagram Protocol (UDP). It has no transport or packet format of its own. See [ownership and data flow](../../03-technical-architecture.md#2-ownership-and-data-flow).
- Taken up: the server has the final say. Each client predicts its own movement, the server corrects it, and other characters are smoothed.
- The local settings ask for 60 server updates a second. The rate for a hosted server will be chosen after measurement.
- Not taken up: WebSockets, QUIC, custom bit packing, ghost entities and handoffs between servers. One server holds the whole valley. Limiting network updates by distance is on the [to-do list](../../TODO.md) before the valley fills further.
- The server judges hits against its own current positions. It does not rewind targets to make up for a player's delay.
- Tests so far ran on one PC with up to 60 ms of simulated delay each way and 1% packet loss. A test over the real internet is still open. See the [evidence so far](../../07-platform-and-hosting.md#evidence-so-far).

---

> **Scope:** Transport protocols (TCP, Reliable UDP, QUIC/WebTransport), server tick rates and CPU budgets, exact $O(N^2)$ broadcast bandwidth math, Area of Interest (AoI) & priority-queue pipelines, latency hiding (prediction, reconciliation, interpolation, lag compensation), wire serialization & dictionary compression, cross-server border handoffs (ghost entities / server meshing), and real-world MMO case studies.
>
> **Related documents:** [01-system-architecture.md](./01-system-architecture.md) · [02-engines-and-tech-stacks.md](./02-engines-and-tech-stacks.md) · [05-open-source-mmorpgs-reference.md](./05-open-source-mmorpgs-reference.md) · [07-security-anticheat-and-botting.md](./07-security-anticheat-and-botting.md)

---

## Executive Summary

An MMO networking stack fights **three hard physical constraints** simultaneously:
1. **Speed of light / packet loss:** Round-trip times (RTT) of 30–250 ms and 0.5%–3% wireless/ISP packet loss cannot be wished away.
2. **Quadratic broadcast explosion:** Naive "send every entity to every client" scales as $O(N^2)$—at 1,000 players in a city at 20 Hz, raw egress crosses **10.47 Gbps (3.39 PB/month)** from a *single* crowd!
3. **Single-tick CPU budget:** At 20 Hz you have **50 ms** to simulate physics, AI, combat, AoI culling, serialization, and socket I/O for an entire zone; at 60 Hz you have only **16.67 ms**.

Solving all three requires pairing the **right transport** with **spatial culling (AoI)**, **frequency LOD + relevance prioritization**, **bit-packed delta compression**, and **client-side latency hiding**.

---

## 1. Transport Protocols in MMOs

### 1.1 Why Major Classic MMOs Still Use TCP

A common beginner dogma claims *"real-time games must use UDP."* Yet **World of Warcraft**, **Final Fantasy XIV**, **Old School RuneScape**, and **EVE Online** all rely on **TCP** for core gameplay.

**Why TCP works remarkably well for tab-target and tick-based MMOs:**
- **Zero Head-of-Line penalty when state must be exact:** Combat casts, inventory trades, auction bids, quest flags, and chat require strict reliability and ordering anyway. Rebuilding a bug-free congestion-controlled reliable layer on top of UDP costs months of systems engineering.
- **Generous simulation design:** Spell queues (e.g., 400 ms in WoW), GCD windows (1.5–2.5 s), 300–600 ms discrete ticks (FFXIV/OSRS), and dynamic slowdown (EVE TiDi) absorb occasional TCP retransmission spikes cleanly.
- **Firewall & NAT traversal:** Outbound TCP connections glide effortlessly through corporate/university proxies, strict residential NATs, and ISP UDP-throttling rules.
- **Kernel tuning:** Disabling Nagle's algorithm (`TCP_NODELAY`) eliminates the classic 40–200 ms delayed-ACK stall for small game packets.

**Where TCP breaks down:** **Head-of-Line (HoL) blocking.** If packet #100 (containing a chat line or distant buff icon) is dropped on a lossy Wi-Fi link, the OS kernel buffers packets #101, #102, and #103 (containing *fresh movement coordinates*) until #100 is retransmitted 1–2 RTTs later—turning a minor 1% packet loss into visible rubber-banding and freezing. For fast action combat (dodge rolls, aim-based hitboxes, physics mounts), **UDP or QUIC/WebTransport** wins decisively.

### 1.2 Reliable UDP (RUDP) Libraries

Raw UDP eliminates HoL blocking, leaving developers to implement **only the semantics each message needs** across multiplexed logical channels:
- **Unreliable / Sequenced (latest-wins):** Position/velocity snapshots, facing yaw—drop stale packets, never wait for old coordinates.
- **Reliable / Unordered:** Floating damage numbers, sound/VFX triggers, loot notifications—must arrive, order doesn't matter.
- **Reliable / Ordered:** Ability casts, chat, trade confirmations, inventory state, zone handoffs.

| Protocol / Library | Primary Niche | Congestion Control & Security | Trade-offs |
| :--- | :--- | :--- | :--- |
| **TCP (`TCP_NODELAY`)** | Tab-target, click-to-move, chat, economy, login | OS kernel (CUBIC/BBR) + optional TLS | HoL blocking under packet loss hurts twitch action combat. |
| **ENet** | Lean indie C/C++ games, Godot default | Lightweight RUDP, sequenced/reliable channels | Minimal built-in encryption/auth/NAT traversal; aging design for huge DDoS-exposed clusters. |
| **KCP** | Mobile & cross-region lossy links | Aggressive ARQ trading extra bandwidth (~10–20%) for lower tail latency | Higher bandwidth cost; still needs custom encryption & packet authentication. |
| **RakNet** | Legacy indie/AAA (formerly Oculus/Meta) | NAT punchthrough, reliable/ordered channels, RakVoice | Unmaintained upstream; superseded by Valve GNS/custom stacks for greenfield work. |
| **Valve GameNetworkingSockets (GNS)** | Modern C++ native PC/console games | Built-in AEAD encryption, QUIC-inspired ACK vectors, ICE/STUN NAT traversal, fragmentation | Larger dependency footprint; best-in-class open-source native transport today. |
| **QUIC (e.g., `quinn` in Rust, MsQuic)** | Next-gen UDP transport with independent streams | Native TLS 1.3, 0/1-RTT reconnect, **no cross-stream HoL blocking**, unstable datagram extension | Slightly higher CPU/handshake overhead than raw custom UDP headers; connection migration shines on mobile. |
| **WebSockets (TCP/TLS)** | Browser MMOs & companion apps | Standard HTTPS/WSS, passes every proxy/firewall | Inherits TCP HoL blocking; must use binary `ArrayBuffer` frames (never JSON strings!). |
| **WebTransport (HTTP/3 over QUIC)** | Modern browser action MMOs | Multiplexed reliable streams + **unreliable datagrams** inside the browser | Requires HTTPS/TLS 1.3 certs; keep WebSocket fallback for restrictive firewalls/older Safari. |

> **Hybrid pattern used in production:** Many action MMOs open **one UDP/GNS/QUIC connection** for real-time spatial snapshots/inputs and keep **HTTP/REST/gRPC or a separate TCP/TLS channel** for login, patching, cash shop, auction house, and guild chat—isolating bulk transfers from combat tick latency.

---

## 2. Server Tick Rates Across Genres

The **tick rate** ($f_{\text{tick}}$) defines how often the authoritative simulation advances world state. Its reciprocal is the **hard CPU budget per tick**:

$$T_{\text{budget}} = \frac{1000\text{ ms}}{f_{\text{tick}}}$$

| Game / Genre | Typical Tick Rate | Tick Interval / CPU Budget | Gameplay & Architectural Consequence |
| :--- | :--- | :--- | :--- |
| **EVE Online** | **1 Hz** (scales down to **0.1 Hz** in TiDi) | **1,000 ms** (up to 10,000 ms at 10% TiDi) | Massive single-shard fleet battles (thousands of ships) stay deterministic without crashing by deliberately slowing game time (*Time Dilation*). |
| **Old School RuneScape (OSRS)** | **1.67 Hz** | **600 ms** | Every action (move tile, eat, pray, attack) locks to the 0.6 s grid. This constraint *became* its iconic skill ceiling ("1-tick flicking", tick manipulation). |
| **FFXIV** | **~3.3 Hz** world/pos checks (+ 3 s DoT/regen loop) | **~300 ms** positional heartbeat | Explains FFXIV's notorious "snapshotting" feel (needing to exit AoE telegraphs early) despite smooth interpolated client animations. |
| **Classic / Modern Tab-Target (WoW / GW2)** | **~20–63 Hz** (GW2 ~25 Hz base; WoW high-freq loop reported up to ~63 Hz; periodic DoTs 1–2 s) | **~16–40 ms** | Fluid camera movement and interrupt timing; GW2 tick rate degrades dynamically under massive WvW zerg stacks ("skill lag"). |
| **Voxel / Action Indie (*Veloren*)** | **30 Hz** | **33.3 ms** | Fixed-timestep Rust simulation; exceeding 33.3 ms causes visible world stutter. |
| **Action-Combat MMOs (*New World*, *BDO*, *Tera*)** | **20–30 Hz** (up to 60 Hz in small arenas/duels) | **16.7–50 ms** | Dodge i-frames, melee arcs, and projectiles punish jitter. High-pop 50v50 wars stress physics budgets, forcing tick throttling or coarser collision checks. |
| **Competitive FPS (contrast: *Overwatch*, *Valorant*)** | **60–128 Hz** | **7.8–16.7 ms** | Viable only because matches isolate **10–12 players** inside small static maps—impossible for 500+ open-world fighters on a single zone thread. |

### Fixed-Timestep Determinism
Never tie physics or cooldown math to variable frame `deltaTime`. Use a **fixed-timestep accumulator** (`dt = 1/30 s` or `1/20 s`):
- Guarantees identical simulation results across client prediction and server authority (preventing floating-point drift).
- Simplifies server-side anti-cheat speedhack checks (each tick expects bounded displacement $v_{\max} \cdot \Delta t$).
- **Note on overload protection:** Clamp max accumulator catch-up steps (avoid the "spiral of death" where a slow 80 ms tick triggers 2× more physics steps, taking 160 ms, forever). When overloaded, **degrade gracefully**—skip distant AI ticks, reduce far-entity update frequency, or engage *EVE*-style Time Dilation rather than halting the server.

---

## 3. The $O(N^2)$ Broadcast Bottleneck & Concrete Bandwidth Math

Assume $N$ active moving players stand in the **same zone** and the server ticks at **$R = 20\text{ Hz}$**. Every client must hear about the other $N - 1$ entities, so total entity-state deliveries per second scale quadratically:

$$\text{Updates/sec} = R \times N \times (N - 1) \approx R \cdot N^2$$

### Calculation Assumptions (Explicit SI Decimal Units)
- **SI units:** $1\text{ KB} = 1{,}000\text{ B}$, $1\text{ Mbps} = 10^6\text{ bps}$, $1\text{ TB} = 10^{12}\text{ B}$, $1\text{ month} = 30\text{ days} = 2{,}592{,}000\text{ s}$.
- **Packet header overhead:** $20\text{ B}$ IPv4 + $8\text{ B}$ UDP + $4\text{ B}$ app framing = **$32\text{ B}$ per packet**.
- **MTU-safe payload cap:** $1{,}400 - 32 = \mathbf{1{,}368\text{ B}}$ per UDP datagram (avoiding IP fragmentation!).
- **Naive update size:** **$64\text{ B}$ / entity** (8B ID + 12B `float3` pos + 16B `quat4f` rot + 12B `float3` vel + 4B flags/anim + 4B HP + 8B timestamp/pad).
- **Optimized update size:** **$16\text{ B}$ / entity** (compact AoI handle + quantized delta position + smallest-three/yaw rotation + bit-packed state flags).

### Scenario A — Naive Broadcast (No AoI, No LOD, No Bit-Packing/Delta)

1. **$N = 50$ entities** ($N - 1 = 49$ per client):
   - Payload/tick/client: $49 \times 64\text{ B} = 3{,}136\text{ B}$ → $\lceil 3{,}136 / 1{,}368 \rceil = \mathbf{3\text{ packets/tick}}$ ($96\text{ B}$ headers) → **$3{,}232\text{ B/tick}$**.
   - Per client @ 20 Hz: $3{,}232 \times 20 = 64{,}640\text{ B/s} = \mathbf{64.64\text{ KB/s}}$ (**517.12 kbps**).
   - Server egress (50 clients): $50 \times 517{,}120\text{ bps} = \mathbf{25.86\text{ Mbps}}$ ($3.232\text{ MB/s}$).
   - Monthly sustained egress: $3{,}232{,}000 \times 2{,}592{,}000 = \mathbf{8.38\text{ TB/month}}$.

2. **$N = 200$ entities** ($N - 1 = 199$ per client):
   - Payload/tick/client: $199 \times 64\text{ B} = 12{,}736\text{ B}$ → $\lceil 12{,}736 / 1{,}368 \rceil = \mathbf{10\text{ packets/tick}}$ ($320\text{ B}$ headers) → **$13{,}056\text{ B/tick}$**.
   - Per client @ 20 Hz: $13{,}056 \times 20 = 261{,}120\text{ B/s} = \mathbf{261.12\text{ KB/s}}$ (**2.09 Mbps**).
   - Server egress (200 clients): $200 \times 2{,}088{,}960\text{ bps} = \mathbf{417.79\text{ Mbps}}$ ($52.224\text{ MB/s}$).
   - Monthly sustained egress: $52{,}224{,}000 \times 2{,}592{,}000 = \mathbf{135.36\text{ TB/month}}$.

3. **$N = 1{,}000$ entities** ($N - 1 = 999$ per client):
   - Payload/tick/client: $999 \times 64\text{ B} = 63{,}936\text{ B}$ → $\lceil 63{,}936 / 1{,}368 \rceil = \mathbf{47\text{ packets/tick}}$ ($1{,}504\text{ B}$ headers) → **$65{,}440\text{ B/tick}$**.
   - Per client @ 20 Hz: $65{,}440 \times 20 = 1{,}308{,}800\text{ B/s} = \mathbf{1.31\text{ MB/s}}$ (**10.47 Mbps** per player!).
   - Server egress (1,000 clients): $1{,}000 \times 10{,}470{,}400\text{ bps} = \mathbf{10.47\text{ Gbps}}$ ($1.3088\text{ GB/s}$).
   - Monthly sustained egress: $1{,}308{,}800{,}000 \times 2{,}592{,}000 = \mathbf{3.39\text{ PB/month}}$ ($3{,}392.41\text{ TB}$)!

### Scenario B — Optimized (AoI Culling + Distance LOD + Hard Cap + 16 B Quantized Deltas)

- **$N = 50$:** 25 near @ 20 Hz + 24 mid @ 5 Hz = $500 + 120 = \mathbf{620\text{ upd/s/client}}$ → $9{,}920\text{ B/s}$ payload + $20 \times 32 = 640\text{ B/s}$ headers = **$10.56\text{ KB/s}$** (**84.48 kbps/client**, 1 packet/tick!). Total egress = **4.22 Mbps** (**1.37 TB/month**).
- **$N = 200$:** 30 near @ 20 Hz + 70 mid @ 5 Hz + 99 far @ 1 Hz = $600 + 350 + 99 = \mathbf{1{,}049\text{ upd/s/client}}$ → $16{,}784\text{ B/s}$ payload + $640\text{ B/s}$ headers = **$17.42\text{ KB/s}$** (**139.39 kbps/client**, 1 packet/tick!). Total egress = **27.88 Mbps** (**9.03 TB/month**).
- **$N = 1{,}000$ (Hard visibility cap = 150):** 30 near @ 20 Hz + 50 mid @ 5 Hz + 70 far @ 1 Hz (849 culled) = $600 + 250 + 70 = \mathbf{920\text{ upd/s/client}}$ → $14{,}720\text{ B/s}$ payload + $640\text{ B/s}$ headers = **$15.36\text{ KB/s}$** (**122.88 kbps/client**, 1 packet/tick!). Total egress = **122.88 Mbps** (**39.81 TB/month**).

### Side-by-Side Comparison

| Entities ($N$) | Naive Per-Client | Naive Server Egress | Naive Monthly | Optimized Per-Client | Optimized Server Egress | Optimized Monthly | Reduction |
| :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: |
| **50** | 517.1 kbps | 25.86 Mbps | 8.38 TB | 84.5 kbps | 4.22 Mbps | 1.37 TB | **83.7% (6.1×)** |
| **200** | 2.09 Mbps | 417.79 Mbps | 135.36 TB | 139.4 kbps | 27.88 Mbps | 9.03 TB | **93.3% (15.0×)** |
| **1,000** | 10.47 Mbps | **10.47 Gbps** | **3.39 PB** | 122.9 kbps | **122.88 Mbps** | **39.81 TB** | **98.8% (85.2×)** |

> **Bonus savings in real cities:** If 50% of visible entities are idle/standing still and omitted from delta snapshots (sent only on slow keep-alive or change), real-world bandwidth drops another **30–50%**! Adding Oodle Network or zstd dictionary compression shaves an additional **25–50%** off the remaining bytes. Notice why cloud egress billing (~$0.05–$0.09/GB on hyperscalers vs. unmetered bare metal) makes this math an existential business decision—see [09-economics-hosting-and-indie-roadmap.md](./09-economics-hosting-and-indie-roadmap.md).

---

## 4. Area of Interest (AoI) & Visibility Culling Pipeline

```mermaid
flowchart LR
    Tick["Server Tick End (Dirty Entities)"] --> Spatial["Spatial Index Query (9-Cell Grid / Quadtree)"]
    Spatial --> Hyst["Hysteresis Filter (R_enter < R_exit)"]
    Hyst --> Cap["Hard Entity Cap & Relevance Score"]
    Cap --> Priority["Priority Accumulator Queue (Per Client)"]
    Priority --> Budget["MTU / Bandwidth Budget Packer (<= 1,368 B)"]
    Budget --> Delta["Delta vs. Last-ACKed Baseline + Bit-Pack"]
    Delta --> Comp["Optional Dictionary Compress (zstd / Oodle)"]
    Comp --> Net["UDP / QUIC Send Queue"]
```

### 4.1 Spatial Indexing Algorithms
- **Uniform 2D/3D Spatial Hash Grid (Tower / 9-Cell Neighborhood):** Divide the world into square cells of side $S \ge R_{\text{enter}}$. Each player subscribes only to their own cell plus the 8 adjacent cells (9 cells in 2D; 27 in 3D). **Insert/move/query = $O(1)$ amortized.** Best default for almost all MMOs.
- **Quadtrees / Octrees / KD-Trees:** Better when entity density varies wildly (empty deserts vs. dense capital cities) or verticality spans km (space sims, flying worlds). Slower incremental updates ($O(\log N)$) than flat grid hashes.
- **Dynamic / Hierarchical Grids:** Use a coarse grid for far-away bosses/siege towers and a fine grid for melee-range combat; prevents a single giant town square from stalling one cell list.

### 4.2 Hysteresis (Stopping Boundary Thrashing)
If an entity oscillates back and forth across a single cutoff radius $R$, the server repeatedly fires expensive `SPAWN` + `DESPAWN` packets (and reloads meshes/textures on the client).
- **Solution:** Two concentric radii:
  - Enter AoI when distance $d < R_{\text{enter}}$ (e.g., **80 m**).
  - Leave AoI only when distance $d > R_{\text{exit}}$ (e.g., **95 m**).
  - The 15 m dead-band eliminates 95%+ of boundary jitter thrashing.

### 4.3 Distance-Based Update Frequency LOD & Relevance Priority Queues
Not every visible entity deserves 20 Hz updates. Build a **per-client priority accumulator** (classic *Unreal / Tribes / Overwatch* technique):
1. Assign base priority multipliers by **relevance**, **not** just distance:
   - **Critical (always high):** Your current target, party/raid members, attackers actively hitting you, current raid boss, incoming telegraphed projectiles.
   - **Medium:** Nearby hostile PvP players, quest NPCs, duelists.
   - **Low:** Friendly bystanders, pets, vendors, distant mounts beyond 60 m.
2. Each tick, add `base_priority * distance_falloff` to every candidate's accumulator.
3. Sort/pick the highest-accumulated entities that fit inside this client's per-tick **byte budget** (e.g., 750–1,200 B).
4. Reset an entity's accumulator to `0` once serialized; un-sent entities **keep accumulating** so nobody ever starves indefinitely!
5. Enforce a **hard entity cap** (e.g., 80–150 visible entities in ZvZ sieges or crowded hubs) to protect both server egress and client FPS/draw calls.

---

## 5. Latency Hiding Techniques

Round-trip latency cannot be broken by software; instead, we **mask perception** with four complementary techniques running simultaneously:

```mermaid
sequenceDiagram
    participant C as Client (Input & Render)
    participant S as Authoritative Server

    Note over C: Tick 100: Player presses W
    C->>C: Client-Side Prediction (move locally at once!)
    C->>S: Send Input #100 (w=1, yaw, seq=100)
    Note over C: Tick 101–102: Predict more inputs (#101, #102)
    C->>S: Send Input #101, #102
    Note over S: Receives Input #100 (~RTT/2 later)
    S->>S: Validate & simulate Tick 100 -> Authoritative Pos A
    S-->>C: Snapshot (last_ack=100, pos=A, remote_entities)
    Note over C: Server Reconciliation (~1 RTT after press)
    C->>C: Rewind local state to Pos A, replay unacked #101 & #102
    Note over C: Smooth small error (< 15cm); snap large cheat/block error
    Note over C: Entity Interpolation: render remote entities from Snapshot Buffer delayed by 100ms (1-2 snapshots)
```

### 5.1 Client-Side Prediction (Local Player)
- On input `seq = k`, the client stores `(k, input, predicted_state)` in a ring buffer and **immediately** advances the local character without waiting for the server. Result: **0 ms perceived movement lag.**

### 5.2 Server Reconciliation (Correcting Drift)
- When the server replies with `(last_ack_seq = k, authoritative_state)`, the client compares its historical prediction for tick `k` against the server's ground truth.
- If error > threshold (e.g., knocked back by a boss, hit a wall, stunned), the client snaps to `authoritative_state` at `k` and **replays buffered unacknowledged inputs** (`k+1, k+2, ...`) locally.
- For small errors (< 0.1–0.3 m), blend visually over 50–100 ms instead of hard-snapping to eliminate jitter.

### 5.3 Entity Interpolation (Remote Entities)
- Remote players/NPCs arrive in discrete, jittery snapshots (e.g., every 50 ms). Rendering them directly causes teleport-stepping.
- Instead, render remote entities **in the past** by `interp_delay` (typically $1.5\text{–}2 \times \text{snapshot\_interval}$, e.g., **100 ms** at 20 Hz) and smoothly interpolate (`lerp` position, `slerp` rotation) between the two bracketing snapshots in the buffer.

### 5.4 Extrapolation (Dead Reckoning)
- If a packet drops and the interpolation buffer runs dry, predict forward for a short window (max **100–250 ms**) using last known velocity + heading ($p' = p + v \cdot \Delta t$).
- **Trade-off:** Prevents freezing during micro-drops, **but** causes jarring snap-backs when a player suddenly changes direction or stops behind cover. Always cap extrapolation duration and damp velocity gently.

### 5.5 Lag Compensation ("Rewind" Hitboxes) & Why MMOs Restrict It
In shooters (e.g., Valve Source Engine, *Overwatch*), when a 120 ms-ping player fires at a target on their screen, the server **rewinds enemy hitboxes** back by ~120 ms (plus interp delay) to check whether the shot *would have* connected from the shooter's perspective.

**Why full FPS-style lag compensation is restricted or capped in MMOs:**
1. **CPU + RAM history cost:** Storing per-tick transform/pose history rings for **2,000 entities** instead of 10–12 players explodes memory and rewind lookup cost.
2. **"Shot behind a wall" / melee feel:** In large PvP, generous rewind makes players with 200 ms ping kill dodging defenders *after* they rolled behind pillars or triggered invulnerability frames (i-frames).
3. **AoE & CC cascading:** Rewinding knockbacks, stuns, roots, and channeled interrupts creates paradoxical timelines ("I stunned him on tick 40, yet his cast landed on tick 41?").
- **MMO compromise:** Cap rewind strictly (e.g., **max 100–150 ms**), favor the defender on movement/i-frames in PvP, use generous melee/cone volumes instead of pixel-tight skeletal hitboxes, and apply server-authoritative position snapshots for boss AoE telegraphs.

---

## 6. Wire Serialization & Compression

### 6.1 Serialization Formats Compared

| Format | Paradigm | CPU Read Cost | Wire Size | Best MMO Use |
| :--- | :--- | :--- | :--- | :--- |
| **Custom Bit-Packing** | Manual bit-stream writer/reader | Minimal (shifts & masks) | **Smallest possible** | High-frequency entity state snapshots, movement inputs. |
| **FlatBuffers** | Zero-copy offset buffers | **Near zero** (read in-place) | Medium (alignment padding) | Larger world chunks, static definitions, structured snapshots where parsing CPU dominates. |
| **Cap'n Proto** | Zero-copy aligned streams | **Near zero** | Compact | Internal IPC / C++ & Rust server-to-server RPC. |
| **Protocol Buffers (Protobuf)** | Schema pack/unpack | Medium–High (heap allocs/parse) | Very compact (varints) | Server-to-server gRPC, login/auth, mail, guild/auction messages—**not** hot 30 Hz entity loops. |
| **JSON** | Text key-value | Very High | **Huge (3–8× larger)** | Configs, web dashboards, REST admin APIs—**never** gameplay ticks. |

### 6.2 Core Bit-Packing & Quantization Tricks (Glenn Fiedler / *Gaffer on Games*)
- **Fixed-Point Position Quantization:** If a zone is $1{,}024\text{ m} \times 1{,}024\text{ m}$ and $1\text{ cm}$ precision suffices, represent X/Z as unsigned integers spanning $[0, 102{,}400]$ → **17 bits per axis** (34 bits total vs. 64 bits for two floats!). Better yet, encode **deltas** relative to the previous ACKed position (often fits in 8–12 bits!).
- **Half-Float (16-bit) / Range-Mapped Scalars:** Health ratios, stamina, speed, and vertical offsets rarely need 32-bit IEEE 754 precision.
- **"Smallest Three" Quaternion Encoding (128 bits → 29 bits):** Because a unit quaternion obeys $x^2 + y^2 + z^2 + w^2 = 1$:
  1. Find the component with the **largest absolute value** (guaranteed magnitude $\ge 0.5$, and all other three are strictly bounded in $[-1/\sqrt{2},\, +1/\sqrt{2}] \approx [-0.7071,\, +0.7071]$).
  2. If the largest component is negative, negate the entire quaternion ($q$ and $-q$ represent the exact same rotation).
  3. Drop the largest component and send a **2-bit index** (`0–3`) plus the remaining three components quantized to **9 bits each** → $2 + 3 \times 9 = \mathbf{29\text{ bits}}$ (saving **77%** vs. 128-bit `quat4f`!).
  4. On receipt, reconstruct the dropped component as $\sqrt{1 - a^2 - b^2 - c^2}$.
- *(For grounded MMO characters that only rotate around yaw, a single **8–10 bit yaw angle** is even cheaper!)*

### 6.3 Small-Packet Dictionary Compression: Oodle Network vs. zstd
Standard gzip/zlib fails miserably on small 40–400 byte UDP packets because there isn't enough repetition inside a single packet to populate a sliding window.
- **Oodle Network Compression (RAD / Epic Games):** Trained **offline** on real captured game packet samples to build a static shared dictionary bundled with client and server. Each UDP packet compresses **independently** (a dropped packet never corrupts later packets!), regularly reaching **~2:1 to 6:1 ratios** on game traffic with microsecond latency.
- **Zstandard (`zstd --train`):** Open-source alternative supporting static pre-trained dictionaries. Reduces small structured/binary packet payloads by **~40%–70%** at ultra-fast levels (level 1–3) with zero cross-packet state corruption when invoked statelessly per datagram.

---

## 7. Cross-Server Seamless Border Handoffs & Ghost Entities

When one zone server cannot hold an entire seamless world, you partition geography across multiple **Cell/Zone servers**—pioneered by **BigWorld Technology** (`BaseApp` + `CellApp`), replicated by **KBEngine**, and modernized as **Server Meshing** (*Star Citizen*, *Ashes of Creation*).

```mermaid
stateDiagram-v2
    [*] --> RealOnA: Entity inside Server A interior
    RealOnA --> GhostOnB: Enters Border Strip (d_border < R_aoI)
    note right of GhostOnB
        Server A owns simulation ("Real")
        Server B holds read-only mirror ("Ghost")
        Players on B can see & target entity
    end note
    GhostOnB --> HandoffTx: Crosses Server A/B Border Line
    HandoffTx --> RealOnB: Authority promoted on B, demoted to Ghost on A
    RealOnB --> CleanupA: Exits Border Strip into B interior
    CleanupA --> [*]: Ghost dropped from Server A
```

### The Handoff Protocol (Zero Loading Screen)
1. **Border Strip Mirroring (Ghost Entities):** Every zone maintains a **boundary buffer strip** overlapping neighboring zones by at least $R_{\text{exit}}$ (e.g., 100 m). When an entity enters this strip, the owning server (**Real Entity**) streams lightweight read-only updates to the neighbor (**Ghost Entity**). Players standing on opposite sides of the seam see and attack one another transparently.
2. **Pre-Warming & Handoff Commit:** As the player crosses the border (plus a small **border hysteresis**, e.g., 5–10 m, so straddling the seam doesn't ping-pong authority!), Server A serializes the authoritative simulation state (position, velocity, cooldowns, buffs, aggro links, active cast) and sends a handoff transfer to Server B.
3. **Atomic Role Reversal:** Server B promotes the Ghost to **Real**, acknowledges, and Server A demotes its copy to **Ghost**. The **BaseApp / Gateway Proxy** silently updates its routing pointer so future client packets hit Server B—the client **never disconnects** or hits a loading screen.
4. **Hardest Edge Cases:**
   - **Cross-border combat/AoE:** A melee cleave or healing beam originating on Server A hitting a Real entity on Server B must forward the *intent/damage event* over low-latency internal RPC (NATS/gRPC) for Server B to apply authoritatively.
   - **Dynamic Server Meshing (*Star Citizen*, *Ashes of Creation*):** Borders themselves move dynamically as crowds gather (e.g., splitting a single busy castle siege or space station across multiple server nodes). Nested physics grids (players walking inside a moving spaceship crossing a mesh seam) multiply handoff complexity dramatically.

---

## 8. Real-World Networking Case Studies

| MMO | Transport & World Model | Signature Engineering Pattern | Known Bottleneck / Trade-off |
| :--- | :--- | :--- | :--- |
| **Guild Wars 2** | Custom TCP + **Megaserver** dynamic map instances on bare-metal blade servers (minimal virtualization) | **Macroservice** architecture (`SpawnSrv` routing by `ProgramId + GUID`), zero-downtime parallel-build deployments, party/guild/language heuristics group players into shared dynamic map instances. | Huge WvW zerg stacks drop map tick rates, causing multi-second "skill lag" when AoE boon/condition calculations spike quadratically. |
| **World of Warcraft** | TCP (`TCP_NODELAY`) + seamless continent servers + **Sharding / Phasing / Cross-Realm Zones** | Aggressive spell-queueing (masks 100–250 ms ping), high responsiveness for tab-target combat, seamless continent handoffs between zone processes behind proxy gateways. | Massive outdoor world-boss events (40v40+ in one shard) still experience server-side ability delay until sharding spreads players out. |
| **EVE Online** | TCP + **Single-Shard Cluster (*Tranquility*)** (one dedicated node per heavily loaded solar system) | **Time Dilation (TiDi)** smoothly slows simulation clock down to **10% speed** (1 real sec = 10 game sec) so thousands of ships resolve every missile, turret, and drone deterministically instead of crashing. | Extreme 10% TiDi makes 10-minute battles last 1.5–2 hours of real time; works because EVE's strategic combat tolerates stretched clocks. |
| **Old School RuneScape** | TCP + deterministic tile-based worlds | Rigid **600 ms tick heartbeat** keeps bandwidth tiny, simplifies anti-duping/economy ordering, and enabled 25+ years of uninterrupted operation including mobile/low-bandwidth play. | High-end PvM feels unresponsive to newcomers until they master tick-aligned timing; max tick resolution fundamentally caps action mechanics. |
| **New World** | AWS cloud (*EC2* **Hub** simulation nodes behind public **Remote Entry Point / REP** gateway proxies, **DynamoDB** persistence) | Strict security isolation: players never talk directly to Hub simulation servers; REPs terminate public traffic, mitigate volumetric DDoS, and route validated packets internally. | Action combat + 50v50 Wars pushed single-region Hub CPU limits hard, causing desync/rubber-banding and leading to tuned per-world player caps (~2,500+ concurrent). |

---

## Key Practical Takeaways

1. **Choose transport by combat feel, not ego.** Tab-target/tactical MMOs ship safely and reliably on binary `TCP_NODELAY` (or WebSockets on web); action/physics MMOs need Reliable UDP (Valve GNS / QUIC / WebTransport).
2. **Design AoI + Hysteresis + Hard Entity Caps before launch.** Your bandwidth bill grows as $N^2$ without them—a single 1,000-player launch-day town square can saturate 10 Gbps if you skip spatial culling.
3. **Budget packets like hardware.** Keep per-tick snapshots **under 1,368 bytes** (single unfragmented UDP datagram), use custom bit-packing + quantized deltas + smallest-three quaternions, and test with simulated **150 ms RTT + 2% packet loss** from week one.
4. **Never trust client timestamps for gameplay authority.** Pair client-side prediction/reconciliation with tight server-side validation and capped lag compensation—see [07-security-anticheat-and-botting.md](./07-security-anticheat-and-botting.md).

---

## References & Further Reading

- Glenn Fiedler — [*Gaffer on Games*: Snapshot Compression & Smallest Three Quaternions](https://gafferongames.com/post/snapshot_compression/)
- Glenn Fiedler — [*Gaffer on Games*: Snapshot Interpolation](https://gafferongames.com/post/snapshot_interpolation/)
- Valve Developer Community — [Source Multiplayer Networking (Interpolation, Prediction, Lag Compensation)](https://developer.valvesoftware.com/wiki/Source_Multiplayer_Networking)
- Valve Software — [GameNetworkingSockets (GitHub)](https://github.com/ValveSoftware/GameNetworkingSockets)
- GDC Vault — [Timothy Ford: *Overwatch* Gameplay Architecture and Netcode (GDC 2017)](https://www.gdcvault.com/presentation/2017/Gameplay-Architecture-and-Netcode)
- GDC Vault — [Stephen Clarke-Willson: *Guild Wars* Microservices and 24/7 Uptime (GDC 2017)](https://www.gdcvault.com/play/1024319/)
- AWS Architecture Blog — [How Amazon Games Built *New World* on AWS](https://aws.amazon.com/blogs/architecture/)
- EVE University Wiki — [Time Dilation (TiDi)](https://wiki.eveuniversity.org/Time_dilation)
- Old School RuneScape Wiki — [Game Tick (600 ms Loop)](https://oldschool.runescape.wiki/w/Game_tick)
- RAD Game Tools / Epic — [Oodle Network Compression](http://www.radgametools.com/oodle.htm)
- Meta / Zstandard — [Zstd Dictionary Compression (`github.com/facebook/zstd`)](https://github.com/facebook/zstd)
- Google — [FlatBuffers Zero-Copy Serialization](https://flatbuffers.dev/)
- KCP — [KCP Fast Reliable ARQ Protocol (GitHub)](https://github.com/skywind3000/kcp)
- Veloren — [Open-Source Rust Multiplayer Voxel RPG (GitHub)](https://github.com/veloren/veloren)
- Community Curated List — [`GameNetworkingResources` (GitHub)](https://github.com/methhj/GameNetworkingResources)
