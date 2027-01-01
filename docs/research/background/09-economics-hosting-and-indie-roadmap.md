# 09 — Economics, Hosting Costs, and Indie Roadmap

## How this applies to Calyx

This is background written on 31 December 2026, before the engine was chosen. Where it differs from the numbered documents in [docs/](../../), those documents win. Prices, fees and exchange rates are as they stood then.

- No hosting service has been ordered. All tests so far ran on local hardware. See [running costs](../../07-platform-and-hosting.md#running-costs).
- The working budget is €10 to €20 a month for a first European trial. The build plan describes a Linux server on a European virtual private server (VPS), sized from measurements. The providers named here are not choices the project has made.
- Not taken up: the four-stage roadmap in section 4. Calyx follows the [14-part build plan](../../04-master-build-plan.md).
- Not taken up: the business models. The game's documents set out no price, subscription or shop. Calyx is for up to 20 friends, so the costs shown for hundreds or thousands of players do not apply.

---

> **Series Navigation:** [01 System Architecture](./01-system-architecture.md) · [02 Engines & Tech Stacks](./02-engines-and-tech-stacks.md) · [03 Networking & Multiplayer](./03-networking-and-multiplayer.md) · [04 Gameplay Loops & Fun](./04-gameplay-loops-and-fun.md) · [05 Open-Source MMORPGs](./05-open-source-mmorpgs-reference.md) · [06 Virtual Economies & Trading](./06-virtual-economies-and-trading.md) · [07 Security, Anti-Cheat & Botting](./07-security-anticheat-and-botting.md) · [08 LiveOps, Tooling & Scale](./08-liveops-tooling-and-content-scale.md) · **09 Economics, Hosting & Roadmap**

Great networking code and brilliant combat systems cannot save an MMORPG that runs out of runway before launch, bleeds **$15,000/month** on hyperscale cloud egress bills, or poisons its community with predatory monetization. Unlike single-player games—where costs end shortly after launch—an MMORPG is a **permanent SaaS utility paired with a live entertainment studio**.

This document grounds MMORPG business and infrastructure decisions in **verified 2025/2026 pricing math**, dissects why the vast majority of ambitious indie MMOs fail, and suggests a **4-stage build roadmap** with explicit kill/pivot gates.

---

## 1. Monetization Models & Ethics

Your monetization model dictates **your game design incentives**, your retention pressure, and your vulnerability to bot farms. Pick the model that aligns studio revenue with player enjoyment.

| Monetization Model | Flagship Examples | Revenue & Cash Flow Profile | Pros | Failure Modes & Risks |
| :--- | :--- | :--- | :--- | :--- |
| **Monthly Subscription (P2P)** | *World of Warcraft*, *FFXIV*, *EVE Online* (baseline) | Predictable MRR (e.g., `$12–$15/mo` gross); strong unit economics per engaged player. | Best incentive alignment (retention = quality); natural friction against throwaway bot farms; zero P2W pressure. | **Brutal retention & launch bar** — post-trial conversion typically stabilizes at **15%–25%** of box buyers; dead zones feel unacceptable when paying monthly. |
| **Buy-to-Play (B2P) + Paid Expansions / Cosmetics** | *Guild Wars 2*, *Elder Scrolls Online* (hybrid), *New World* | Big upfront box-sale cash spike (`$30–$60`), periodic annual expansion spikes (`$25–$40`). | Easy player onboarding & lower guilt than subs; high initial marketing buzz; funds launch runway quickly. | **Ongoing server bill risk** — if players buy once and play for 2,000 hours without buying cosmetics/expansions, your ARPU approaches `$0` while hosting & CS costs continue indefinitely. |
| **Free-to-Play (F2P) + Cosmetics / Battle Pass** | *Path of Exile*, *Warframe* (borderline), *Fortnite* | Lowest barrier to entry; high traffic volume; revenue concentrated in **3%–6%** lifetime paying users (0.5%–1.5% daily). | Maximizes population density (huge advantage against cold-start death spiral!); fair when strictly cosmetic. | **Extreme bot & spam pressure** (zero account creation cost); requires massive scale or strong cosmetic pipeline; strong boardroom pressure toward **hidden P2W creep**. |
| **Dual-Currency / Time-Token Hybrid** | *WoW Token*, *EVE Online* PLEX, *OSRS* Bonds | Sub fee + whale-funded tradeable game-time tokens exchanged legally for in-game currency. | Captures high-spend players legally while letting dedicated F2P/low-income players pay with time; undercuts black-market RWT. | **Blurs into legal gold-buying**; anchors game-time price to bot-driven inflation; destroys prestige in games with tradeable endgame best-in-slot gear. |
| **Aggressive F2P / Pay-for-Power** | *ArcheAge* (classic launch), *Lost Ark* (honing pressure), *BDO* (managed gray zone) | High early ARPU / whale spikes; rapid player-base collapse in Western PvP/sandbox markets. | Fast short-term cash extraction on high-hype launches. | **Trust destruction, hyper-churn, RWT magnet, unplayable PvP**; incompatible with sustainable indie reputation. |

### Exact Pay-to-Win Failure Mechanics (Case Studies)

1. **The Developer Incentive Conflict (*Diablo 3* RMAH, 2012–2014):**
   When Blizzard launched *Diablo 3*'s Real-Money Auction House (taking a cut of player trades), it created a structural conflict of interest: **for the auction house to stay active, natural monster drops had to feel unrewarding.** Act II Inferno became an infamous progression wall pushing players to browse spreadsheets instead of slaying demons. Blizzard ultimately shut both auction houses down in 2014 alongside *Reaper of Souls*, pivoting back to smart-loot/soulbound drops to save the core gameplay loop.
2. **Sandbox & PvP Annihilation (*ArcheAge*, 2014):**
   In a player-driven sandbox with finite land and open-world trade routes, *ArcheAge* monetized Labor Points and upgrade-destruction protection. Because PvP is **zero-sum**, whales didn't just "progress faster"—they systematically monopolized territory and crushed non-paying players overnight, causing rapid ghost-town collapses.
3. **The "RNG Honing Wall" (*Lost Ark*) vs. Solo Grind Absorption (*Black Desert Online*):**
   *Lost Ark* bridged real cash → Royal Crystals → Gold → honing materials for brutal RNG upgrade rates, turning endgame into a pay/time-gate that simultaneously magnetized massive industrial bot farms (deflating legitimate player effort). *Black Desert Online* survived similar "convenience" criticism largely because its core loop is a **solo/co-op PvE grind** with weekly marketplace caps on cash-shop silver—meaning whales hurt prestige less visibly than in full-loot or territorial PvP.
4. **The "Pay-for-Convenience" Gray Zone:**
   Evaluate every shop item against one brutal question: *"If a player spends 0 extra dollars, did we intentionally make their inventory, XP curve, looting, or crafting painful just to sell the cure?"* Selling **bank tabs/character slots** once (within reason, like *GW2*/*PoE*) is widely accepted in B2P/F2P games. Selling **loot-pickup pets, EXP boosters, crafting-failure shields, repair-free gear, or stash limits designed to frustrate** crosses directly into P2W when time *is* power.

> **Best Indie Monetization Starting Point:** **B2P ($20–$40) + Optional Strictly Cosmetic Store** (or a transparent **$5–$10/mo optional supporter sub** granting cosmetic perks/no combat power). Box price keeps throwaway bots expensive while funding your first 12 months of hosting.

---

## 2. Realistic Infrastructure & Hosting Cost Math (2025–2026)

Most cloud cost estimates for multiplayer games **forget internet egress bandwidth**—and egress is the silent budget killer on hyperscale clouds. Let's prove it with transparent, reproducible math using **2025/2026 list prices**.

### Step 1: Explicit Bandwidth Egress Math

Assume **730 hours/month = 2,628,000 seconds/month** and decimal billing (`1 GB = 1,000,000 KB`, `1 TB = 1,000 GB`). Let's model two realistic downstream (server → client) bandwidth profiles per active player (from [03 Networking & Multiplayer](./03-networking-and-multiplayer.md)):

- **Baseline Profile (8 KB/s = 64 kbps avg downstream):** Well-optimized tab-target or moderate-density MMO with delta compression and AoI culling.
  - Per sustained CCU slot / month: `8 KB/s × 2,628,000 s = 21.024 GB/month`
- **Heavy Action Profile (20 KB/s = 160 kbps avg downstream):** Fast action combat, 20–30 Hz tick updates, or dense city hubs/PvP sieges.
  - Per sustained CCU slot / month: `20 KB/s × 2,628,000 s = 52.56 GB/month`

*(Note: In real life, Average CCU is roughly **45%–55% of Peak CCU**, though launch weeks stay near 80%–100%. The tables below model **100, 1,000, and 10,000 Average Sustained CCU** so you never under-budget a busy launch month!)*

| Scale (Average CCU) | Peak CCU Equivalent (~2× Avg) | Monthly Egress @ 8 KB/s | Monthly Egress @ 20 KB/s | Aggregate Bandwidth @ 8 KB/s | AWS Tiered Egress Cost @ 8 KB/s | AWS Tiered Egress Cost @ 20 KB/s |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| **100 CCU** | ~200 Peak | **2.10 TB** | **5.26 TB** | 6.4 Mbps | **$180 / mo** | **$464 / mo** |
| **1,000 CCU** | ~2,000 Peak | **21.02 TB** | **52.56 TB** | 64 Mbps | **$1,828 / mo** | **$4,470 / mo** |
| **10,000 CCU** | ~20,000 Peak | **210.24 TB** | **525.60 TB** | 640 Mbps (1.6 Gbps @ 20 KB/s) | **$14,303 / mo** | **$30,071 / mo** |

**Exact AWS `us-east-1` Internet Egress Tiers Verified (2025–2026):**
- First **100 GB/month**: `$0.00` (Free Tier allowance)
- Next **9.9 TB** (up to 10 TB): **`$0.09 / GB`**
- Next **40 TB** (10–50 TB): **`$0.085 / GB`**
- Next **100 TB** (50–150 TB): **`$0.07 / GB`**
- Over **150 TB**: **`$0.05 / GB`**
- *(GCP Premium Tier is even higher: first 1 GB free, then `$0.12/GB` up to 1 TB, `$0.11/GB` for 1–10 TB, `$0.08/GB` over 10 TB for North America destinations; GCP Standard Tier is ~`$0.085/GB`.)*

Verification of the **10,000 CCU @ 8 KB/s (`210.24 TB` = `210,240 GB`)** calculation:
- `100 GB × $0.00 = $0`
- `9,900 GB × $0.09 = $891`
- `40,000 GB × $0.085 = $3,400`
- `100,000 GB × $0.07 = $7,000`
- `60,240 GB × $0.05 = $3,012`
- **Total AWS Egress = `$14,303 / month`** (just for packets leaving the EC2/NIC—*before* a single CPU core, RAM stick, or database!)

Compare with **Hetzner Dedicated (2025–2026)**:
- Default **1 Gbps port**: **Unlimited / unmetered traffic (€0 overage)**.
- Optional **10 Gbps uplink**: **20 TB/month included**, then **€1.00 / TB** (`210.24 TB → 190.24 × €1 = €190 / month`, roughly **98.5% cheaper** than AWS!).

### Step 2: Verified Compute & Storage Building Blocks (2025–2026)

*EUR→USD figures below use an illustrative `€1.00 ≈ $1.10 USD` conversion; all base prices exclude VAT/sales tax.*

**Bare-Metal / Dedicated Reference Plans:**
- **Hetzner EX44** (Intel Core i5-13500, 14c/20t, 64 GB DDR4, 2× 512 GB NVMe, 1 Gbps unmetered): **~€39–€44/mo** (`~$43–$48/mo`; note late-2026 phasing/replacement by newer EX/AX stock)
- **Hetzner AX42** (AMD Ryzen 7 PRO 8700GE, 8c/16t Zen 4, 64 GB DDR5 ECC, 2× 512 GB NVMe, 1 Gbps unmetered): **~€46–€49/mo** (`~$51–$54/mo`)
- **Hetzner AX52** (AMD Ryzen 7 7700, 8c/16t Zen 4, 64 GB DDR5, 2× 1 TB NVMe, 1 Gbps unmetered): **~€54–€64/mo** (`~$59–$70/mo`)
- **Hetzner EX101** (Intel Core i9-13900, 24c/32t, 64 GB DDR5 ECC, 2× 1.92 TB NVMe, 1 Gbps unmetered): **~€84–€93/mo** (`~$92–$102/mo`)
- **Hetzner AX102** (AMD Ryzen 9 7950X3D, 16c/32t Zen 4 V-Cache, 128 GB DDR5 ECC, 2× 1.92 TB NVMe, 1 Gbps unmetered): **~€259–€276/mo** (`~$285–$304/mo`)
- **OVHcloud Rise / Game Range** (AMD Ryzen high-single-core CPUs, 1 Gbps unmetered traffic, **bundled Game Anti-DDoS** on Game tier): starts **~$64–$75/mo** (Rise) / **~$75–$145+/mo** (Rise-Game / Game-1); Advance EPYC business range starts **~$120–$150+/mo** with 3 Gbps unmetered public bandwidth (NA/EU/CA).

**AWS `us-east-1` On-Demand Reference Plans (730 hrs/mo, Linux, excl. EBS/backups/Multi-AZ):**
- **EC2 `c7i.xlarge`** (4 vCPU, 8 GiB RAM): **`~$130/mo`** (`$0.1785/hr`)
- **EC2 `c7i.2xlarge`** (8 vCPU, 16 GiB RAM): **`~$261/mo`** (`$0.3570/hr`)
- **EC2 `r7i.xlarge`** (4 vCPU, 32 GiB RAM): **`~$193/mo`** (`$0.2646/hr`)
- **RDS `db.r6g.large`** (2 vCPU, 16 GiB RAM, Single-AZ): **`~$190/mo`** (`$0.260/hr`; ~2× for Multi-AZ HA!)
- **RDS `db.r6g.2xlarge`** (8 vCPU, 64 GiB RAM, Single-AZ): **`~$656–$759/mo`** (engine-dependent; ~2× for Multi-AZ HA!)

*(Note: AWS 1–3 year Savings Plans / Reserved Instances reduce compute roughly 30%–55%, **not** egress bandwidth.)*

### Step 3: Side-by-Side Monthly Infrastructure Totals (8 KB/s Baseline)

These totals reflect realistic **production HA-minded setups** (primary + standby DB at 1k/10k, dedicated game/zone capacity with peak-hour headroom, observability/auth node, and backups—*excluding* patch CDN, staff, and payment fees, covered next):

#### At 100 Average CCU (~200 Peak CCU · 2.10 TB/mo Egress)

| Component | Option A: Bare-Metal (Hetzner / OVH) | Option B: Hyperscale Cloud (AWS On-Demand) | Option C: Hybrid (Bare-Metal + Cloud Edge/Backups) |
| :--- | :--- | :--- | :--- |
| **Game / Zone + Auth Compute** | 1× OVH Rise-Game / Hetzner AX52 (`~$85–$120/mo`) | 2× `c7i.xlarge` (`$261/mo`) | 1× OVH Game-1 / Rise-Game w/ Game Anti-DDoS (`~$110/mo`) |
| **Database (PostgreSQL / Redis)** | Co-located NVMe RAID1 + nightly off-site backup (`$0` extra compute; `$10/mo` S3/R2 backups) | 1× RDS `db.r6g.large` Single-AZ + EBS (`~$210/mo`) | 1× Hetzner AX42 dedicated DB + WAL streaming to Cloudflare R2 (`~$65/mo`) |
| **Observability / Staging** | 1× Hetzner AX42 or small VPS (`~$55/mo`) | 1× `c7i.xlarge` / `t3.large` (`~$100/mo`) | Small cloud/VPS monitoring + auth proxy (`~$40/mo`) |
| **Game-State Egress (2.10 TB)** | **$0** (unmetered 1 Gbps) | **$180/mo** (`$464` @ 20 KB/s) | **$0** (direct unmetered from OVH) |
| **TOTAL / Month** | **~$150 – $185 / mo** | **~$750 / mo** (`~$1,035` @ 20 KB/s) | **~$215 / mo** |
| **Cost per Avg CCU / mo** | **~$1.50 – $1.85** | **~$7.50** | **~$2.15** |

#### At 1,000 Average CCU (~2,000 Peak CCU · 21.02 TB/mo Egress)

| Component | Option A: Bare-Metal (Hetzner / OVH) | Option B: Hyperscale Cloud (AWS On-Demand) | Option C: Hybrid (Bare-Metal + Cloud Edge/Backups) |
| :--- | :--- | :--- | :--- |
| **Game / Zone Nodes** | 3× OVH Rise-Game / Hetzner AX52–EX101 (`~$300–$420/mo`) | 4× `c7i.2xlarge` (`$1,042/mo`) | 3× OVH Game-1 w/ Anti-DDoS (`~$390/mo`) |
| **Database (HA Primary + Replica)** | 2× Hetzner AX52/EX101 NVMe RAID1 (`~$180/mo`) | 2× RDS `db.r6g.large` (Multi-AZ + EBS/IOPS) (`~$460/mo`) | 2× Hetzner AX52/EX101 private vRack/WireGuard (`~$180/mo`) + R2 PITR (`$30/mo`) |
| **Auth / Chat / Guild / Observability** | 2× Hetzner AX42 (`~$110/mo`) | 2× `r7i.xlarge` + ALB/NAT (`~$480/mo`) | Cloud auth API + DNS + R2/S3 backups (`~$120/mo`) |
| **Game-State Egress (21.02 TB)** | **$0** (unmetered) | **$1,828/mo** (`$4,470` @ 20 KB/s) | **$0** (direct from OVH) |
| **Cross-AZ / Internal Traffic** | **$0** (private vRack/LAN) | **~$60–$150/mo** (`$0.01/GB` each way) | **$0–$30/mo** |
| **TOTAL / Month** | **~$590 – $710 / mo** | **~$3,870 – $3,960 / mo** (`~$6,600` @ 20 KB/s) | **~$720 – $750 / mo** |
| **Cost per Avg CCU / mo** | **~$0.59 – $0.71** | **~$3.87 – $3.96** | **~$0.72 – $0.75** |

#### At 10,000 Average CCU (~20,000 Peak CCU · 210.24 TB/mo Egress)

| Component | Option A: Bare-Metal (Hetzner / OVH) | Option B: Hyperscale Cloud (AWS On-Demand) | Option C: Hybrid (Bare-Metal + Cloud Edge/Backups) |
| :--- | :--- | :--- | :--- |
| **Game / Zone Nodes** | 12–16× OVH Game / Hetzner EX101 (`~$1,600–$2,400/mo`) | 16–20× `c7i.2xlarge` + EKS control (`~$4,300–$5,300/mo`) | 14× OVH Game / regional POPs w/ Anti-DDoS (`~$2,100/mo`) |
| **Database Cluster (Sharded/HA + Read Replicas)** | 3× Hetzner AX102 (7950X3D, 128 GB DDR5) (`~$900/mo`) | RDS `db.r6g.2xlarge` Multi-AZ + 2 Read Replicas + IOPS (`~$3,000+/mo`) | 3× Hetzner AX102 / OVH Advance + R2 immutable logs (`~$1,050/mo`) |
| **Social / Auth / Telemetry (ClickHouse/Grafana)** | 4× EX101 (`~$400/mo`) | 4× `r7i.xlarge` + MSK/ElastiCache + NAT (`~$1,500/mo`) | Managed edge/auth + Cloudflare WAF + bare-metal ClickHouse (`~$750/mo`) |
| **Game-State Egress (210.24 TB)** | **$0–$210/mo** (1 Gbps unmetered; or €1/TB over 20 TB on 10G!) | **$14,303/mo** (`$30,071` @ 20 KB/s!) | **$0–$210/mo** |
| **Cross-AZ / Internal Traffic** | **$0** | **~$400–$1,000/mo** | **~$50–$150/mo** |
| **TOTAL / Month** | **~$2,900 – $3,910 / mo** | **~$23,500 – $25,100 / mo** (`~$40,000+` @ 20 KB/s) | **~$3,950 – $4,260 / mo** |
| **Cost per Avg CCU / mo** | **~$0.29 – $0.39** | **~$2.35 – $2.51** | **~$0.40 – $0.43** |

> **The Takeaway:** At 10,000 CCU, **bare-metal / hybrid saves $20,000 to $35,000 *every single month*** (`$240k–$420k/year`—enough to hire 2–3 full-time engineers!). Note that **Option C (Hybrid)** is the industry sweet spot for indie/AA MMOs: cheap, blazing single-core bare-metal CPUs (Ryzen/i9/7950X3D) run your simulation & DB with unmetered bandwidth + bundled OVH Game Anti-DDoS, while cloud services handle patch CDN, auth web edge, DNS, and immutable off-site backups.

### Step 4: The "Invisible" Non-Server Operating Costs

Infrastructure is often **under 15%** of a live MMO's total burn. Budget explicitly for:
- **Storefront & Payment Processing Cuts:**
  - **Steam:** **30%** on first `$10M` lifetime gross per game, **25%** from `$10M–$50M`, **20%** above `$50M` (calculated after refunds/chargebacks/VAT). Note: Steam keys sold on external shops carry 0% Valve fee.
  - **Direct Web Shop — Stripe (studio is Merchant of Record):** ~**1.5%–3.15% + fixed fee** per card transaction (higher for international/FX), *but you bear global VAT/sales-tax compliance and chargebacks*.
  - **Direct Web Shop — Xsolla (gaming Merchant of Record):** ~**5% headline fee** (plus payment-channel deltas); handles global VAT, 1,000+ local payment methods, fraud, and chargebacks.
- **Game Patch CDN:** **Avoid per-GB cloud egress!**
  - **AWS CloudFront** starts at **`$0.085/GB`** (first 10 TB/mo, dropping to `$0.06/GB` at 50–150 TB). Pushing a 10 GB patch to 50,000 players = **500 TB** = **`~$25,000–$30,000` on one patch day!**
  - **Cloudflare R2 + Cloudflare CDN:** **`$0.00/GB` egress**, `$0.0185/GB-mo` storage, `$4.50/M` Class A ops, `$0.36/M` Class B ops—*or distribute via Steam's free built-in patch CDN*!
- **DDoS Protection:** Bundled in OVH Game range, or enterprise contracts (`$2,000–$5,000+/mo`) for Magic Transit / Spectrum Enterprise (never use self-serve Spectrum Pro/Business at `$1.00/GB` overage for UDP game loops!).
- **Anti-Cheat:** **EAC** is `$0` via Epic Online Services; **BattlEye** requires custom enterprise licensing.
- **Customer Support (CS) & GM Moderation:** Even 1–2 dedicated moderators/CS agents cost `$4,000–$12,000/mo` combined—usually far exceeding your bare-metal server bill at 1,000 CCU!
- **Salaries & Runway (The Real Cost):** A lean 5-person indie studio burns **`$25,000–$65,000+/month`** before a single server goes online. Even a **modest live game** typically needs **15,000–30,000 deeply engaged MAU** (not 1,000!) to sustainably fund ongoing content updates, CS, and hosting.

---

## 3. Post-Mortems: Why 90%+ of Indie MMOs Fail

Across decades of failed kickstarters, shuttered AA titles, and vanished indies, the same **five fatal patterns** repeat relentlessly:

| Game (Era) | Core Pitch | Root Causes of Failure | Universal Engineering / Business Lesson |
| :--- | :--- | :--- | :--- |
| ***WildStar*** (2014–2018) | AAA sci-fi theme park, action combat, housing, hardcore 40-man raids | **Hardcore identity trap on AAA spend**: grueling attunement gates alienated the casual majority paying the bills; rushed buggy launch & weak optimization; cartoon aesthetic clashed with unforgiving endgame. | **Never build a massive budget requiring broad appeal while gating endgame behind an ultra-niche 5% hardcore audience.** |
| ***Crowfall*** (2021–2022) | Crowdfunded "throne war" sandbox MMO with destructible campaign worlds that end/reset | **Budget-to-scope mismatch + wipe psychology**: complex physics/siege tech felt clunky on indie budget; knowing worlds wiped sapped players' desire to grind; pure-PvP loop shrank market to a sliver. | **Don't break the permanence reward loop without testing demand, and never underfund combat "feel" for architectural gimmicks.** |
| ***Worlds Adrift*** (2017–2019) | Physics sky-ship survival MMO built on Improbable's **SpatialOS** | **Unproven middleware dependency + brutal griefing**: hitched entire architecture to SpatialOS bottlenecks/limits; persistent physics instability; alpha groups chased off solo/new players immediately. | **Never bet your core game architecture on unproven third-party distributed middleware, and protect new players from unmitigated griefing.** |
| ***Chronicles of Elyria*** (Unreleased) | Hyper-realistic aging/permadeath feudal MMO ("simulation of everything") | **Scope explosion & vaporware**: raised millions selling land/packages before proving a working fun vertical slice; custom ambition outran team capability; legal/community collapse in 2020. | **Zero crowd-selling of castles before a playable, fun, networked core loop exists.** Ideas are worthless without vertical execution. |
| ***Pantheon: Rise of the Fallen*** (EA 2024–2025+) | Classic *EverQuest*-inspired slow, strictly group-dependent social MMO | **Protracted dev cycle + fatal population floor**: a decade in development thinned patience; modest EA peak (<6k CCU) rapidly fell, exposing how strict group-dependency collapses when zones thin out. | **If your progression literally breaks below 5,000 players, your design has a lethal single point of failure.** |
| ***Warhammer Online*** (2008) & ***Rift*** (2011) | RvR keep sieges / dynamic zone invasions | **Unstressed launch bottlenecks (*WAR*) & Content Locust cliff (*Rift*)**: flagship RvR sieges turned into lag slideshows; *Rift* proved polish can't stop rapid 60–90 day theme-park burn-through. | **Load-test your flagship feature at 2× expected density before launch, and engineer systemic replayability over static quest bloat.** |

### The 5 Indie MMO Killers Summary
1. **Building a custom engine + custom renderer + custom netcode + custom DB layer** for 3 years before testing whether hitting a goblin feels fun.
2. **Scope explosion:** Promising housing, naval combat, political dynasties, 10 races, 12 classes, and seamless 100 km² continents with 4 developers.
3. **Underestimating netcode, persistence & tooling:** Launching without ACID transactions, load-testing bots, or GM consoles—burning all goodwill in week one.
4. **Empty launch worlds:** Splitting a small community across too many shards or continents (see [08 LiveOps, Tooling & Scale](./08-liveops-tooling-and-content-scale.md)).
5. **Running out of runway *at* launch:** Spending 100% of funding to reach Version 1.0 with zero budget left for the critical **months 1–6 post-launch LiveOps stabilization**.

---

## 4. A Suggested 4-Stage Indie MMORPG Build Roadmap

> This is a general template from the survey. It is not the Calyx plan. Calyx follows the [14-part build plan](../../04-master-build-plan.md).

Do **not** build an MMORPG in one giant leap. Build it as **four gated products**, each playable and financially/mechanically validated before funding the next stage.

```mermaid
flowchart TD
    S1["Stage 1: Single-Player Vertical Slice (Months 1-6) -- Prove Core Combat, Movement & Gathering Fun Offline"] --> G1{"Gate 1: Do 20 External Playtesters Come Back Without Asking?"}
    G1 -->|"No"| P1["Pivot Mechanics / Art / Loop (Cheap! Zero Server Cost)"]
    P1 --> S1
    G1 -->|"Yes"| S2["Stage 2: Small Co-op / Persistent Town (Months 6-14) -- 20-100 CCU Monolith + Postgres + Basic Party/Trade"]
    S2 --> G2{"Gate 2: Zero Dupes Under Chaos Tests + Strong D7 Playtest Retention?"}
    G2 -->|"No"| P2["Fix Netcode / ACID Locks / Social Loop (Or Ship as Co-op RPG!)"]
    P2 --> S2
    G2 -->|"Yes"| S3["Stage 3: Single-Shard Multi-Zone Beta (Months 14-24) -- Headless Bots (500-2k CCU), GM Tools, Economy Sinks"]
    S3 --> G3{"Gate 3: Tick p99 Stable @ 2x Hotspot Load + 0 Critical Exploits + Healthy Faucet/Sink?"}
    G3 -->|"No"| P3["Optimize AoI / DB / Content Loops / Cut Scope"]
    P3 --> S3
    G3 -->|"Yes"| S4["Stage 4: Soft Launch / Regional Season & LiveOps (Months 24+) -- Controlled Growth, Revenue & Sustainable Cadence"]
    S4 --> G4{"Gate 4: Unit Economics Positive (Net ARPU > Hosting + CS + Burn Margin)?"}
    G4 -->|"Yes"| Scale["Expand Regions, Add Dynamic Layering, Annual Expansion Rhythm"]
    G4 -->|"No"| RightSize["Consolidate Shards, Tune Content Reuse, Protect Core Community"]
```

### Stage-by-Stage Engineering Deliverables & Exit Criteria

#### Stage 1 — Single-Player Vertical Slice (Months 1–6 · Cost: `$0/mo` hosting)
- **Goal:** Prove that your **30-second core micro-loop** (movement, combat feel, telegraphing, gathering/crafting, loot excitement — see [04 Gameplay Loops & Fun](./04-gameplay-loops-and-fun.md)) is genuinely addictive **before writing a single distributed-systems microservice**.
- **Scope:** 1 greybox biome (`400 m × 400 m`), 1–2 playable archetypes, 3 enemy types, 1 mini-boss, 15 items, basic UI.
- **Tech Rule:** Structure simulation logic cleanly (headless-ready, fixed timestep) so inputs already look like intent commands—making Stage 2 networking straightforward without rewriting game rules.
- **Kill / Pivot Criterion:** If 20–50 blind playtesters don't voluntarily ask to play again or finish the 15-minute loop, **STOP.** Adding "multiplayer" to a boring game produces a boring MMO.

#### Stage 2 — Small-Scale Online Co-op / Persistent Town (Months 6–14 · Cost: `~$50–$185/mo` hosting)
- **Goal:** Transition to a **single-process server-authoritative monolith + PostgreSQL** supporting **20–100 CCU** (see [01 System Architecture](./01-system-architecture.md) and [05 Open-Source MMORPGs](./05-open-source-mmorpgs-reference.md) for proven starting patterns).
- **Scope:** 1 compact town hub + 2 connected hunting areas, authoritative movement/combat, party system, global/local chat, basic P2P trade with **ACID transactions & unique item UUIDs**, login auth + Argon2id, crash recovery.
- **Bonus Escape Hatch:** If funding dries up or MMO scope proves too heavy, a polished Stage 2 product **can ship profitably as a 4–64 player persistent co-op survival/ARPG** (e.g., *Valheim*/*V Rising*/*Core Keeper* lane) rather than dying as vaporware!
- **Gate 2 Criterion:** 100-player community playtest shows clean D7 return interest, zero item dupes under forced disconnect/kill tests, and playable ping at 120–180 ms RTT.

#### Stage 3 — Single-Shard / Multi-Zone Beta + Hardening (Months 14–24 · Cost: `~$250–$750/mo` hosting)
- **Goal:** Scale the monolith horizontally **only where profiling demands** (split into Zone Processes + decoupled Social/Chat/Mail + Auction House service + Analytics Ledger).
- **Suggested Deliverables (from [07](./07-security-anticheat-and-botting.md) & [08](./08-liveops-tooling-and-content-scale.md)):**
  - Headless swarm load-testing bots running **500–2,000 simulated CCU** in **single-hotspot stress scenarios**.
  - RBAC GM Console + immutable item-provenance audit ledger + kill-switch feature flags.
  - Hot-reloadable data pipeline + CI economy checks (no negative vendor loops!).
  - Fog-of-War culling for hidden/stealth state + rate limits + behavioral shadow-flagging.
  - Prometheus/Grafana simulation & faucet/sink dashboards + DDoS-hardened bare-metal/hybrid deployment.
- **Gate 3 Criterion:** `p99` tick time stays `<80%` of tick budget under 2× hotspot bot load; 72-hour soak test shows zero memory leaks or lost items; PTR bug bounty clears critical exploit backlog.

#### Stage 4 — Soft Launch / Regional Season & LiveOps (Months 24+ · Cost: scales with real revenue)
- **Goal:** Controlled regional launch (single shard, single tight continent, Steam Next Fest / Early Access cohort) with **6+ months of cash runway held *after* launch day**.
- **Focus:** Fast hotfix turnaround, honest developer comms, weekly economy sink/faucet tuning, bot-wave analytics, converting launch hype into repeatable quarterly/seasonal content cadence.
- **Unit Economics Check (must turn sustainable):**
  $$\text{Net Monthly Revenue} = (\text{Active Buyers} \times \text{Price} \times (1 - \text{PlatformCut})) + (\text{MTX/Sub} \times (1 - \text{Fees}))$$
  - Example sanity check (B2P `$25` on Steam → **`$17.50` net** after 30% cut, before VAT/refunds; **~`$14–$15` net cash**):
    - Selling **10,000 copies** yields `~$145k` net—enough to run **1,000 CCU on bare-metal/hybrid (`~$700/mo` hosting)** for years *on hosting alone*, **but only 2–4 months of a 5-person team!**
    - Real long-term survival therefore requires either **ultra-lean core teams (1–3 devs)**, **recurring revenue (expansions/cosmetics/optional sub)**, or reaching **50,000–100,000+ box copies / 15,000–30,000 engaged MAU**.
- **Gate 4 Criterion:** Expand into new regions/servers *only* when sustained Peak CCU exceeds single-region latency/capacity limits and net revenue comfortably exceeds `Hosting + CS + Moderation + Dev Burn`.

---

## Practical Engineering Takeaways

1. **Escape hyperscale egress traps early:** On AWS, serving `1,000–10,000` CCU costs **`$1,800–$30,000/month` in egress alone**. Bare-metal/hybrid (Hetzner/OVH Game + R2/Steam CDN) cuts infrastructure costs by **80%–90%** while delivering faster single-core game ticks.
2. **Never use Steam-blind math:** Subtract 30% storefront cut (or 5% Xsolla MoR / ~2.9% Stripe + tax overhead), VAT, refunds, CS staff, and patch CDN costs *before* modeling runway.
3. **Protect trust like a sacred asset:** Avoid P2W, auction-house revenue conflicts, and punitive convenience paywalls—once players believe your economy is rigged, they never return.
4. **Ship four small games in sequence, not one giant dream:** Every gate (`Vertical Slice → 100 CCU Co-op Monolith → Bot-Tested Beta → Single-Shard Soft Launch`) gives you real data—and a profitable exit ramp if MMO scale isn't justified yet.

---

## References & Further Reading

- [Hetzner — Dedicated Root Server Lineup & Unlimited Traffic Terms](https://www.hetzner.com/dedicated-rootserver/)
- [OVHcloud — Bare Metal Advance, Rise & Game Dedicated Servers](https://www.ovhcloud.com/en/bare-metal/games/)
- [AWS EC2 — On-Demand Instance & Data Transfer Pricing](https://aws.amazon.com/ec2/pricing/on-demand/)
- [AWS RDS — Managed Database Pricing](https://aws.amazon.com/rds/pricing/)
- [Google Cloud — VPC Network & Egress Pricing](https://cloud.google.com/vpc/network-pricing)
- [Cloudflare R2 — Zero-Egress Object Storage Pricing](https://developers.cloudflare.com/r2/pricing/)
- [Steamworks Documentation — Distribution & Revenue Share Tiers](https://partner.steamgames.com/doc/finance/payments_salesreporting)
- [Stripe — Payment Processing Pricing](https://stripe.com/pricing)
- [Xsolla — Merchant of Record & Game Commerce](https://xsolla.com/)
- [Game Developer — *Diablo 3* Auction House Closure Post-Mortem Coverage](https://www.gamedeveloper.com/business/blizzard-explains-why-it-s-killing-i-diablo-iii-i-s-auction-houses)
- [PC Gamer — *Worlds Adrift*, *SpatialOS*, and *Chronicles of Elyria* Industry Retrospectives](https://www.pcgamer.com/)
