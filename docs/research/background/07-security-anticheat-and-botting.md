# 07 — Security, Anti-Cheat, and Botting

## How this applies to Calyx

This is background written on 31 December 2026, before the engine was chosen. Where it differs from the numbered documents in [docs/](../../), those documents win. Prices are as they stood then.

- Taken up: the server decides movement, attacks, cooldowns and loot. Chat and profile requests are rate limited. Each player is sent only their own inventory and journal. See the [technical architecture](../../03-technical-architecture.md).
- Taken up: item, shard and salvage changes are written in a SQLite transaction with a receipt and an audit log row.
- Not taken up: anti-cheat software on the player's PC, bot detection, trade graphs, ban waves, bug bounties and paid attack protection. Calyx is a private world for up to 20 friends.
- There is no sign-in yet. The current server is for use on one PC, and anyone at that PC can take a free save slot. A Discord sign-in with a list of allowed players is planned before hosted play.

---

> **Series Navigation:** [01 System Architecture](./01-system-architecture.md) · [02 Engines & Tech Stacks](./02-engines-and-tech-stacks.md) · [03 Networking & Multiplayer](./03-networking-and-multiplayer.md) · [04 Gameplay Loops & Fun](./04-gameplay-loops-and-fun.md) · [05 Open-Source MMORPGs](./05-open-source-mmorpgs-reference.md) · [06 Virtual Economies & Trading](./06-virtual-economies-and-trading.md) · **07 Security, Anti-Cheat & Botting** · [08 LiveOps, Tooling & Scale](./08-liveops-tooling-and-content-scale.md) · [09 Economics, Hosting & Roadmap](./09-economics-hosting-and-indie-roadmap.md)

Security in an MMORPG is fundamentally different from security in a single-player or short-session match game. In an FPS match, a cheater ruins 20 minutes and gets kicked; in a persistent MMO, a single unpatched duplication bug or runaway bot farm can **permanently poison a player-driven economy** across thousands of accounts. Every item, coin, and resource node has real-world monetary value the moment Real-World Trading (RWT) black markets form.

This document treats MMO security as an **adversarial economics and distributed-systems problem**: assume the client is fully compromised, design server boundaries so illegal states are unrepresentable, layer behavioral detection over time, and protect operations from legal and volumetric threats.

---

## 1. The MMO Threat Model

Not every cheat requires the same defense. Before spending months integrating a kernel anti-cheat driver, map every realistic threat vector against **attacker Return on Investment (ROI)**, blast radius, and primary mitigation.

| Threat Vector | How It Works | Attacker ROI | Impact Severity | Primary Mitigation | Secondary / Detection Layer |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **Headless / Packet Bots** | Protocol reverse-engineering (e.g., Wireshark + decompiler) to run dozens or hundreds of clients per machine with zero rendering overhead. | **Very High** — lowest CPU/RAM cost per farmed gold/hour. | **Critical** — scales horizontally to flood gathering/crafting economies. | Server-side validation, protocol signing/obfuscation, ephemeral session keys, rate limits. | IP/ASN/device correlation, headless timing-entropy & graph-clustering banwaves. |
| **Memory Readers & ESP / Radar Hacks** | Reading client process RAM (or external DMA hardware cards) to locate stealthed players, unrevealed loot, rare spawns, or bot paths. | **Medium–High** — valuable in open-world PvP, full-loot zones, and rare-spawn farming. | **High** — breaks stealth, ambush PvP, and fair competition for scarce spawns. | **Server-side Fog-of-War / Anti-ESP culling** (never transmit data the player cannot perceive). | Kernel/user-mode anti-cheat (integrity checks) + impossible reaction-time telemetry. |
| **Computer-Vision / Pixel / Input-Injection & AI Bots** | Reading screen capture / HDMI splitter output and injecting OS/HID inputs (e.g., Arduino/Raspberry Pi Pico spoofing USB mouse). | **Medium** — higher hardware/GPU cost per instance, but trivial to adapt to UI patches. | **High** — largely invisible to traditional client signature scanners. | **Behavioral & economic detection**, non-trivial dynamic gameplay design, reputation gates. | Time-series input entropy, cursor-path kinematics, session-duration clustering. |
| **Speedhacks, Flyhacks, Teleporting, Animation Canceling** | Modifying client tick speed, sending forged position/velocity packets, or chaining abilities faster than server cooldowns/GCD. | **Medium** — fast leveling, skipping dungeon trash, winning PvP duels. | **High** — destroys combat fairness and lets bots skip risk zones. | **Server-authoritative kinematics**, NavMesh/terrain bounds checks, server GCD/cooldown enforcement. | Shadow flagging on borderline violations; rubber-banding & progressive threshold kicks. |
| **Item / Currency Duplication ("Dupes")** | Race conditions, packet replay, partial transaction rollbacks during server crashes, or trade/AH/mail/transfer desyncs. | **Extreme** — infinite wealth in minutes. | **Catastrophic** — causes hyperinflation, forces trading freezes, destroys trust permanently. | **ACID database transactions**, idempotency keys, single-writer ownership locks, append-only ledgers. | Real-time economy anomaly alerts (unexpected currency delta spikes, duplicate item UUIDs). |
| **Account Takeover, Phishing & Credential Stuffing** | Reused passwords from third-party breaches, lookalike login sites, malware stealing session cookies/tokens. | **High** — monetizes established endgame characters and strips guild banks. | **High** — severe CS ticket volume and permanent churn of loyal players. | **MFA/2FA (TOTP/Passkeys)**, Argon2id hashing, device-verification emails, trade locks on new IPs. | Impossible-travel alerts, credential-stuffing rate limits (per IP & per account), HIBP checks. |
| **DDoS (Volumetric & App-Layer)** | UDP reflection/amplification floods, SYN floods, login-queue saturation, or malformed packet CPU amplification on zone nodes. | **Medium** — extortion, rival-guild warfare during sieges, streamer swatting/griefing. | **High** — takes shards offline during prime time or launch spikes. | **Dedicated game-protocol DDoS scrubbing** (e.g., OVH Game Anti-DDoS, proxy layers), stateless SYN/cookie handshakes. | Strict packet-size caps, pre-auth rate limiting, decoupled login vs. zone servers. |
| **UI / Chat Injection & Parser Exploits** | Unsanitized rich text, HTML/markup, or malformed item-link strings rendered in other players' clients. | **Low** (griefing) to **Critical** (client RCE/crash). | **Medium–Critical** — can crash entire hubs or spoof system messages. | Strict server-side allowlist parsing, structured typed payloads (never raw HTML from clients). | Client-side sandboxed UI rendering + crash telemetry. |

### Case Study: *New World* Launch Exploits (2021)

Amazon Games' September 2021 launch of *New World* is the canonical modern cautionary tale of why distributed-state hygiene and strict input sanitization are non-negotiable from day one:

1. **Character Transfer & Trade/AH Dupes:** During the first two months post-launch, *New World* suffered cascading item and coin duplication waves. A notable October 2021 exploit leveraged `Character_Persist_Failure` errors during cross-server transfers: when persistence failed after transferring wealth, the sender retained their gold while the recipient kept theirs—generating currency out of thin air. Subsequent November 2021 dupes abused rapid window-closing, packet timing, and housing/Trading Post/P2P trade desyncs.
2. **Economic Fallout:** Because *New World* relied on a **player-driven localized economy** where companies (guilds) bought and taxed territories, hyperinflation instantly distorted territory ownership. Amazon was forced to **disable all wealth transfers** (P2P trade, Trading Posts, company treasuries, and gold sending) multiple times for days at a stretch—severe community damage, yet preferable to letting duplicated currency permanently ruin the economy.
3. **HTML Chat Injection & Client-Trust Narrative:** Players discovered that unsanitized chat boxes rendered raw HTML/markup, enabling oversized blocking images and hover-to-crash links (even triggering bogus quest-completion payloads). Around the same time, window-dragging/crouching invulnerability bugs sparked widespread accusations that the game was "client-authoritative." Amazon clarified that core simulation ran server-side, but admitted that specific server logic paths waited improperly on client packet loops during window freezes—proving that **even server-authoritative architectures fail if state machines trust client pacing or lack timeout bounds.**

> **Takeaway:** Never treat "the server runs the code" as a synonym for "the game is secure." A server that skips **atomic database transactions** during cross-node transfers, forgets **idempotency keys** on trade confirmations, or **waits for client acks** inside a combat loop creates duplication and invulnerability exploits just as surely as client authority does.

---

## 2. Server-Authoritative Validation Architecture

Every message arriving from a player client must be treated as **untrusted user intent** (e.g., *"I want to move forward along vector `(x, z)`"*, *"I want to cast Ability #42 at Target UUID"*), never as an assertion of outcome (*"I am now at `(x, z)`"*, *"I dealt 450 damage"*). For the underlying tick loop and snapshot model, see [03 Networking & Multiplayer](./03-networking-and-multiplayer.md).

### Defense-in-Depth Trust Pipeline

Rather than relying on a single gate, stack independent defenses so a bypass in one layer is caught by the next:

```mermaid
flowchart TD
    Client["Untrusted Game Client"] --> Edge["Layer 1: Edge / DDoS Scrubbing (Stateless Cookie, Packet Size Caps)"]
    Edge --> Auth["Layer 2: Protocol & Auth Gateway (DTLS/TLS, Ephemeral Tokens, Token-Bucket Limits)"]
    Auth --> Sim["Layer 3: Server-Authoritative Simulation (Kinematics, NavMesh, Cooldown/Mana/LoS)"]
    Sim -->|"Accept valid state"| FoW["Layer 4: Fog-of-War & Anti-ESP Culling (Only Visible Entities/Loot)"]
    FoW --> Client
    Sim -->|"Borderline anomaly"| Flag["Shadow Flagging / Suspicion Score (Silent Log, No Instant Tell)"]
    Sim -->|"Hard invariant violation"| Reject["Reject / Clamp / Rubber-band (Log Event)"]
    Flag --> Telemetry["Layer 5: Telemetry & Analytics Pipeline (Input Entropy, Path Heatmaps, Trade Graph)"]
    Reject --> Telemetry
    Telemetry --> Economy["Atomic Ledger & Economy Guards (ACID Trades, Faucet/Sink Alerts)"]
    Economy --> Review["Layer 6: Human / GM Review & Delayed Banwave Execution"]
```

### Core Server-Side Validation Checks

1. **Movement Kinematics & Terrain/NavMesh Bounds:**
   - **Displacement check:** Over server step `Δt`, maximum legal horizontal distance is `d_max = v_allowed × Δt × (1 + ε)` where `v_allowed` includes active speed buffs, mounts, dashes, and slopes, and `ε` (typically `0.05–0.10`) absorbs floating-point rounding and minor jitter.
   - **Vertical & gravity check:** Track grounded state, jump impulse, fall duration, and water/glide states. Reject sustained positive `Δy` without an active jump/flight/climb flag.
   - **Collision & NavMesh projection:** Validate movement segments via swept ray/capsule casts against server-side simplified collision geometry (or Recast/Detour NavMesh polygons). Never allow a player to walk through closed dungeon gates, clip under terrain, or stand inside unwalkable rock volumes.
   - **Accumulated "movement credit" budget:** Rather than allowing bursty packet stacking to teleport forward, clamp client-supplied timestamps and enforce a strict sliding-window distance budget (e.g., no more than `1.2×` nominal travel over any 1-second window).

2. **Ability, Cooldown, Resource, Range & Line-of-Sight (LoS) Verification:**
   - **State preconditions:** Alive, not stunned/silenced/rooted, weapon equipped, cast bar completed (`now >= cast_start + cast_time - lag_tolerance`).
   - **Global & per-ability cooldowns:** Tracked exclusively on the server monotonic clock.
   - **Resources:** Deduct mana/stamina/ammo/consumables *before* applying effects, rejecting if insufficient.
   - **Range & facing:** Check squared Euclidean distance (`dist² <= (range + target_radius + lag_margin)²`) and facing dot-product for directional cones.
   - **Server-side Line-of-Sight:** Cast a ray against static world occlusion geometry (walls, pillars, terrain heightfield). Keep lag compensation strictly bounded (e.g., max `150–250 ms` rewind buffer in action combat; see [03 Networking & Multiplayer](./03-networking-and-multiplayer.md)) so high-ping spoofing ("lag switching") cannot shoot players around corners.

3. **Token-Bucket Rate Limiting:**
   Every network message opcode receives its own token bucket per connection (and sometimes per account/IP):
   - Movement inputs: e.g., steady `30 tokens/s`, burst `45`.
   - Ability requests: e.g., steady `10 tokens/s`, burst `15`.
   - Chat / whisper / mail: strict low limits (`1–2/s`, burst `5`) + escalating cooldowns.
   - Auction House / inventory queries: e.g., `4/s`, burst `10` (stops market-scraping bots and DB DoS).

4. **Transactional Integrity for Items & Currency (Zero-Dupe Engineering):**
   - Assign every unique/non-stackable item a **globally unique 64-bit Snowflake/UUIDv7 ID** tracked in an append-only ownership ledger (see [08 LiveOps, Tooling & Scale](./08-liveops-tooling-and-content-scale.md)).
   - Execute P2P trades, Auction House purchases, crafting, and mail attachments as **single atomic ACID database transactions** using **optimistic concurrency control** (row version numbers) or **explicit item locks**—never "credit buyer in memory, debit seller later."
   - Use **idempotency keys** on every cross-service RPC (e.g., zone-to-transfer, cash-shop fulfillment, mail claim) so network retries never double-grant items.

5. **Shadow Flagging vs. Instant Disconnect:**
   Naive servers kick or ban the instant a player triggers a check—which causes two disasters: (a) innocent players on flaky Wi-Fi get kicked mid-raid, and (b) cheat developers get a fast oracle to probe your exact thresholds. Instead, maintain a **decaying suspicion score** per session:

   ```text
   // Illustrative Server Suspicion Scoring (decays cleanly for normal jitter)
   on_validation_event(player, event_type, severity):
     if event_type == HARD_EXPLOIT (e.g., impossible item UUID, negative trade qty):
       reject_action()
       freeze_transaction_state()
       alert_security_ops(severity=CRITICAL)
       shadow_flag(player, reason=event_type, score=+100)
     else if event_type == KINEMATIC_SOFT_VIOLATION (e.g., 1.12x speed over 500ms):
       rubber_band_or_clamp_position()
       player.suspicion += severity * 1.0
       // Decay slowly during clean play (e.g., -0.5/min) so lag spikes heal automatically
       if player.suspicion >= 25:
         enable_high_resolution_telemetry(player)  // Record raw ticks for GM/ML review
       if player.suspicion >= 100:
         enqueue_for_banwave_review(player)        // Do NOT tip off the cheater immediately
   ```

---

## 3. Server-Side Fog-of-War & Anti-ESP Culling

The single most effective anti-ESP / anti-radar measure ever invented is **never sending data the client has no legitimate reason to know.** If a packet contains an enemy rogue's coordinates while stealthed, **the cheat has already won**—no client obfuscation or memory encryption stops a player with physical DMA hardware or a second PC reading the wire.

### What Must Be Culled Server-Side

| Hidden Game Data | Bad (Naive Replication) | Good (Server-Side Fog-of-War) |
| :--- | :--- | :--- |
| **Stealthed / Invisible Players** | Send entity position with `is_stealthed = true` flag; client hides mesh. | Omit entity entirely from AoI updates until server confirms reveal condition (proximity, flare, break stealth). Send a *destroy/despawn* packet immediately upon stealthing. |
| **Unopened Loot / Chest Contents** | Send chest drop table on spawn so UI previews or animates faster. | Roll loot **only when opened** (or strictly on server after looting completes). Never replicate unrevealed contents or container rarities beyond visual tier. |
| **Line-of-Sight Occluded Enemies (PvP/Extraction)** | Send all players within 150 m sphere regardless of walls. | Combine spatial grid AoI with coarse **Potentially Visible Set (PVS)** or portal/cell visibility masks; optionally drop updates for completely occluded distant enemies. |
| **Distant Resource Nodes / Rare Spawns** | Broadcast entire zone's active ore/herb/boss table to client minimap. | Only replicate nodes within visual/sensor radius (`~60–120 m` depending on game). Randomize spawn coordinates across candidate anchors (see Section 5). |
| **Target Exact HP / Cooldowns / Hidden Buffs** | Replicate full internal component struct to everyone nearby. | Send **filtered public projections** only (e.g., quantized HP %, visible VFX aura IDs; omit internal threat tables, exact gold, inventory contents, and enemy private cooldowns). |

### Practical Engineering Constraints
- **Pop-in mitigation:** Because network round-trips add `30–100 ms` latency, use a slightly generous **visibility hysteresis margin** (e.g., enter AoI at `100 m`, exit at `110 m`, and send stealthed players slightly before reveal threshold if their speed allows rounding a corner within 1 RTT) without leaking hidden campers across the map.
- **CPU budget:** Exact per-entity raycast LoS between `N` players is `O(N²)`. In hubs or large RvR fights, skip expensive LoS culling for visible faction allies and non-stealthed crowds; reserve full PVS/occlusion culling for **stealth, instanced arenas, and high-value extraction/PvP zones**.

---

## 4. Client-Side Anti-Cheat Tradeoffs

Once server authority and Fog-of-War eliminate protocol exploits, speedhacks, dupes, and ESP, the remaining threats are **client-side automation** (bots), **input-assist / pixel-aim**, and **reverse-engineering**. Teams face a sharp architectural fork:

| Dimension | Kernel-Level Anti-Cheat (EAC, BattlEye, Vanguard) | User-Mode Anti-Cheat (Custom / VAC-style / Lightweight Integrity) | Zero Client Anti-Cheat (Pure Server Authority) |
| :--- | :--- | :--- | :--- |
| **Examples** | **Easy Anti-Cheat (EAC)**, **BattlEye**, **Riot Vanguard** (boot-time, internal only) | Process/window enumeration, DLL hash checks, debugger detection, memory signing | Pure server validation + behavioral/graph ML (common in classic/open-source/web MMOs) |
| **What It Stops Well** | Known memory injectors, public cheats, unsigned kernel drivers, multibox hook tools | Basic Cheat Engine edits, naive injectors, unmasked overlays | Speed/fly/teleport, dupes, ESP of culled data, packet abuse, systemic bot rings |
| **What It Fails to Stop** | Hardware DMA cards, **external HDMI/computer-vision AI bots**, compromised OS firmware | Dedicated cheat devs running ring-0 drivers or custom hypervisors | Sophisticated human-like pixel bots unless caught by server telemetry |
| **Cost / Licensing (2025–2026)** | **EAC:** Free via Epic Online Services (EOS). **BattlEye:** Custom commercial B2B license. **Vanguard:** Proprietary (not for sale). | Internal engineering cost (ongoing maintenance every OS/patch cycle) | Zero licensing fee; investment goes into telemetry, server engineers & GM/analytics tooling |
| **Linux / Steam Deck / Proton** | **EAC & BattlEye:** Optional opt-in Proton/Wine user-mode bridge (weaker guarantees on open kernels). **Vanguard:** Completely blocked (0% Linux support). | Usually works under Proton if API hooks avoid Windows-only undocumented internals | **100% Native** (Linux, Steam Deck, macOS, ARM, mobile, browser all work equally) |
| **Privacy & PR Risk** | **High** — players strongly scrutinize ring-0 drivers (especially always-on boot drivers like Vanguard); false-positive BSODs/bans cause viral backlash | Low–Medium — limited strictly to game process scope | **None** — zero invasive client scanning; strongest GDPR/trust posture |
| **Best Fit For** | High-stakes competitive PvP MMOs, full-loot extraction/survival MMOs, large-budget Windows-first launches | Small/mid-size B2P or Co-op MMOs balancing light deterrence with wide OS support | Indie MMOs, cross-platform/Steam Deck-first titles, browser/open-source MMOs, PvE-focused worlds |

### The Strategic Indie Recommendation
For an indie or small-team MMORPG (under 15 developers):
1. **Do NOT treat kernel anti-cheat as a substitute for server authority.** Even if you integrate free **EAC via Epic Online Services**, assume an attacker on Linux/Proton or using a dual-PC pixel bot can bypass client checks.
2. **Respect Steam Deck / Linux.** If your audience leans indie, sandbox, or cozy/social MMO, blocking Linux costs meaningful early-adopter sales and community goodwill.
3. **Invest your security budget in server-side logging, transactional safety, and behavioral detection first**—those defenses work across *every* OS forever and cannot be defeated by a BIOS setting or HDMI capture card.

---

## 5. Behavioral, Graph & Economic Bot Detection

A modern MMO bot farm rarely runs one obvious robot chopping oak trees for 72 hours straight. It runs a **distributed economic pipeline**: fresh throwaway harvester accounts → mid-tier crafter/refiner accounts → mule/storage accounts → auction-house wash trades → RWT buyer accounts.

At scale, the numbers are staggering: Jagex publicly disclosed banning **over 6.9 million *Old School RuneScape* (OSRS) accounts in a single year** (roughly **67,000+ OSRS accounts per week** during 2024 disclosures), stripping hundreds of billions of GP from the game economy.

### 1. Time-Series & Kinematic Behavioral Signals
Instead of binary rules (`if clicks_exact_pixel`), compute statistical distributions over rolling windows (hours and days):
- **Inter-action timing entropy:** Humans produce skewed log-normal reaction-time distributions with fatigue drift and micro-pauses. Bots—even with naive `random.uniform(a, b)` jitter—show suspiciously flat histograms, periodic Fourier spikes, or unnaturally low variance after hour 4.
- **Cursor/path kinematics:** Compare straight-line vs. spline smoothness, overshoot/correction rates, and waypoint clustering. Plot **pathing heatmaps** per zone: real players wander, check maps, and respond socially; bots converge onto identical NavMesh corridors or exact pixel interaction angles.
- **Session topology:** Flag accounts with **>16–20 hours/day uptime** over consecutive days, synchronized login/logout schedules across IP/HWID clusters, or zero social graph engagement (no whispers, guilds, varied quests, or deaths).
- **Focus ratio (entropy of activities):** Legitimate players occasionally check mail, reorganize bags, die, stand AFK in town, or try side activities. Pure-profit bots stay on the single highest-GP/hour loop with near-100% uptime efficiency.

### 2. Trade-Graph Clustering (Finding Mules & RWT Hubs)
Represent every value transfer (P2P trade, mail with attachment/gold, asymmetric guild-bank withdrawal, overpriced Auction House buyout) as a **directed weighted edge** `(sender → receiver, value_gp, timestamp)`.

```mermaid
flowchart LR
    B1["Bot Harvester #1"] -->|"120k GP ore"| M1["Mule Account A"]
    B2["Bot Harvester #2"] -->|"115k GP ore"| M1
    B3["Bot Harvester #3"] -->|"130k GP ore"| M2["Mule Account B"]
    M1 -->|"One-way dump"| Hub["Storage / Bank Hub"]
    M2 -->|"One-way dump"| Hub
    Hub -->|"Overpriced trash item on AH"| Buyer["RWT Gold Buyer"]
    Hub -->|"Direct zero-value trade"| Buyer2["RWT Gold Buyer"]
```

Key graph features that expose hidden rings even if every harvester uses residential proxies:
- **High fan-in / low reciprocity:** Mule accounts receive continuous one-way value from dozens of unrelated low-social-score accounts and emit almost nothing back.
- **Auction House wash-trade detection:** Flag purchases of low-value/common items at prices `>10×` the rolling median market price—especially when buyer and seller share IP/HWID history or prior mule hops.
- **Community detection (Louvain / connected components):** Periodically run graph clustering over 7–30 day transaction windows. Once a single harvester cluster is confirmed via behavioral scores, compute **taint propagation** (distance-weighted risk score) across its mule hubs to identify the banker accounts holding the farm's treasury.

### 3. Why MMOs Ban in Delayed Waves (Not Instantly)
Players constantly ask studios why obvious bots remain visible for weeks. The delay—popularized by **Jagex (OSRS)**, **Blizzard (WoW)**, and **Valve (VAC)**—is deliberate game theory:

1. **Denying bot developers a fast feedback oracle:** Instant bans let a script author run an A/B test in 5 minutes (*"Did changing click jitter fix it? Yes."*). Staggered waves delayed by **7–45 days** break the causal link between script update and detection trigger.
2. **Mapping the full RWT supply chain:** Instant bans catch only the disposable level-1 harvester. Letting flagged bots run under observation lets analysts trace gold upward into **mid-tier mules, storage hubs, and paying RWT buyers** so the entire ring—and its accumulated wealth—is wiped simultaneously.
3. **Maximizing financial damage to botters:** Killing a fresh free-to-play account costs the botter seconds. Banning an account after **60+ hours of leveling, quest unlocks, and subscription/bond spend** destroys their unit economics and capital buffer.
4. **Reducing false positives:** Longer observation windows separate genuine extreme grinders (e.g., sleep-deprived raid racers) from statistical bots, and allow human GM spot-checks before pulling the trigger.

> **Exception to the wave rule:** Always block **acute economic exploits** (dupes, server-crash packets, chat-crash exploits) *immediately*. Delayed banwaves apply strictly to **reverse-engineerable behavioral/client detections**—never leave an open duplication faucet running just to map exploiters.

### 4. Game-Design Anti-Bot Levers (Preventing Botting Through Mechanics)
Security engineers cannot solve bad economy design alone. As explored in [06 Virtual Economies & Trading](./06-virtual-economies-and-trading.md) and [04 Gameplay Loops & Fun](./04-gameplay-loops-and-fun.md), you can make botting structurally unprofitable:
- **Dynamic & randomized resource spawns:** Never place high-value nodes at static coordinates on fixed respawn timers; bots camp them 24/7 while humans get zero.
- **Skill/attention-gated rewards:** Replace monotonous single-click harvesting with interactive procs, risk-reward timing, or non-deterministic combat hazards (patrolling elites, environmental hazards) that raise bot failure/death rates.
- **Progressive account trust & trade friction:** Newly created accounts face daily trade/AH/mail caps, delayed mail delivery for high-value transfers, or minimum playtime/milestone gates before using the global market (just as *New World* and *OSRS* restrict brand-new accounts).
- **Avoid trivial infinitely farmable raw gold faucets:** Shift value toward variable crafting demand and group-coordinated encounters rather than static low-level mob coin drops (which invite infinite headless farming).
- **Skip intrusive CAPTCHAs in combat:** Hard pop-up CAPTCHAs frustrate real players and are trivially outsourced to `$1–2 per 1,000` human solver APIs. Prefer subtle, diegetic friction and server telemetry.

---

## 6. Legal, Operational & Infrastructure Security

Engineering security is incomplete without legal compliance, cryptography hygiene, and operational readiness.

### Cryptography & Authentication Hygiene
- **Transport encryption:** Encrypt TCP control/login/chat channels with **TLS 1.3** and real-time UDP game traffic with **DTLS 1.3** or **AEAD per-packet encryption** (e.g., ChaCha20-Poly1305 / AES-GCM via Noise/QUIC/libsodium) with monotonic sequence numbers and a sliding replay-protection window (typically 64–128 bits) to eliminate packet replay and MITM tampering.
- **Ephemeral auth tokens:** Login gateway validates credentials (hashed with **Argon2id**), enforces optional **MFA (TOTP/Passkeys)**, and mints a short-lived signed session token (e.g., 60-second TTL single-use handoff nonce) for connecting to a specific Zone Server—so Zone Servers never touch user passwords or long-lived session secrets.
- **Least-privilege service separation:** Game zone processes should never hold DDL database permissions, payment-processor API keys, or unrestricted S3 admin credentials.

### DDoS Protection Reality Check
MMORPGs are prime DDoS targets (launch-day extortion, angry banned players, rival guilds trying to drop a shard during a territory siege). Choose your scrubbing layer carefully:
- **Never expose raw origin IPs of your database, auth API, or admin console.** Place all HTTP APIs/web shops behind a standard L7 WAF/CDN.
- **Beware retail L4 proxy pricing on game UDP traffic:** For example, **Cloudflare Spectrum** on self-serve Pro ($20–$25/mo) and Business ($200–$250/mo) plans includes only **5 GB/month** of non-HTTP traffic and bills **$1.00/GB** thereafter—making a modest 100 CCU server (~2 TB/mo) cost **~$2,000/month** just for proxy bandwidth! Self-serve Spectrum is unsuitable for sustained UDP game loops; production games negotiate bulk **Enterprise/Magic Transit** contracts or use hosting providers with **bundled Game Anti-DDoS** (such as OVHcloud's Game range, or dedicated game-proxy vendors). See [09 Economics, Hosting & Roadmap](./09-economics-hosting-and-indie-roadmap.md) for the exact bandwidth math.
- **Pre-authentication stateless cookies:** On UDP handshakes, respond with a lightweight HMAC stateless cookie (like QUIC retry tokens or DTLS HelloVerifyRequest) before allocating *any* per-client memory or database lookup—defeating spoofed-source reflection floods cheaply.

### Privacy, GDPR & Data Minimization
- **Collect only what anti-cheat needs:** Kernel drivers, HWID hashes, and IP logs often qualify as **personal data** under GDPR (EU) and CCPA/CPRA (California). Publish a clear privacy policy detailing retention periods (e.g., raw packet/IP logs purged or pseudonymized after 30–90 days; hash HWID components with server-side salted HMACs rather than storing raw motherboard serials).
- **Right to erasure vs. anti-fraud retention:** Under GDPR Article 17(3), retaining minimal banned-account identifiers to prevent fraud/abuse is generally defensible under legitimate interest—confirm exact wording with legal counsel before launch.
- **Immutable GM access logs:** Never allow arbitrary staff to read private whispers or billing records; require ticket-linked access audits (detailed in [08 LiveOps, Tooling & Scale](./08-liveops-tooling-and-content-scale.md)).

### Vulnerability Disclosure & Bug Bounty Programs
Players *will* find dupes before your QA team does. Give ethical finders a safer, more rewarding path than selling the exploit on a black-market Discord:
- Publish a clear **`/.well-known/security.txt`** and dedicated disclosure portal (HackerOne, Bugcrowd, or encrypted email).
- Offer tiered **real-world bounties** (or substantial non-transferable in-game prestige rewards during early indie alphas) for critical issues: duplication bugs, auth bypasses, RCE, server crashes, and payment exploits.
- Guarantee **safe harbor**: good-faith reporters who disclose an exploit without profiting from or broadcasting it are thanked—never banned.

---

## Practical Engineering Takeaways

1. **Assume every client is modified:** Design server handlers as if players interact via raw `curl`/Python scripts rather than your UI.
2. **Eliminate dupes structurally:** Globally unique item IDs + atomic ACID DB transactions + RPC idempotency keys + append-only ledgers prevent catastrophic launch wipes like *New World*'s 2021 crisis.
3. **Ship Fog-of-War culling before client anti-cheat:** Never send stealthed positions, unrevealed loot, or distant resource tables to the wire.
4. **Match anti-cheat invasiveness to your platform & team size:** Free EAC via EOS is attractive, but pure server authority + Steam Deck compatibility + behavioral analytics is often strictly superior for indie/cross-platform MMOs.
5. **Pair delayed banwaves with immediate exploit fixes:** Patch hard dupes instantly; delay reverse-engineerable bot bans so you map entire mule networks and deny bot authors rapid feedback.

---

## References & Further Reading

- [Epic Online Services — Easy Anti-Cheat Documentation](https://dev.epicgames.com/docs/game-services/anti-cheat)
- [Valve Partner Documentation — Steam Deck & Proton Anti-Cheat Support](https://partner.steamgames.com/doc/steamdeck/compat)
- [Cloudflare Spectrum — Pricing & Data Transfer Docs](https://developers.cloudflare.com/spectrum/about/pricing/)
- [OVHcloud — Game Dedicated Servers & Anti-DDoS](https://www.ovhcloud.com/en/bare-metal/games/)
- [RuneScape / Jagex — Official Anti-Cheating & Bot Ban Reports](https://secure.runescape.com/m=news/archive)
- [PC Gamer — *New World* Duplication Exploits & Server Transfer Post-Launch Coverage](https://www.pcgamer.com/new-world-disables-all-wealth-transfers-again-after-another-gold-dupe-exploit/)
- [Eurogamer — *New World* Trading Post Freezes & Anti-Dupe Remediation](https://www.eurogamer.net/amazon-disables-all-forms-of-wealth-transfer-in-new-world-after-item-duplication-bug)
- [PC Gamer — *New World* "Client-Authoritative" Invulnerability Controversy & AGS Response](https://www.pcgamer.com/new-world-devs-deny-game-is-client-authoritative-following-invulnerability-exploit/)
- [Riot Games Engineering — Vanguard & Anti-Cheat Technical Blogs](https://technology.riotgames.com/)
- [OWASP — Cheat Sheet Series (Authentication, Input Validation, Password Storage)](https://cheatsheetseries.owasp.org/)
- [Glenn Fiedler — *Gaffer On Games* (Networking & Packet Reliability)](https://gafferongames.com/)
