# Virtual Economies, Market Architecture & Trading Integrity

## How this applies to Calyx

This is background written on 31 December 2026, before the engine was chosen. Where it differs from the numbered documents in [docs/](../../), those documents win.

- Calyx has personal loot, metal shards and salvage, services at Nell's forge and one shared town project. It has no player market, auction house, trade tax or real-money currency. See [loot and the economy](../../02-gameplay-systems.md#6-professions-loot--20-friend-economy).
- Taken up: gear, shard and salvage changes are written in a database transaction, with receipts and audit log rows. Shard income and spending can be reported by source.
- Not taken up: auction houses, order books, taxes and the economy health measures. Twenty friends do not need a market.
- Direct trade between players and a shared guild vault are planned and not yet built. The examples here use PostgreSQL. Calyx uses SQLite.
- For research about Calyx's own loot and spending, read [loot, shards and salvage](../economy-and-loot.md). It is a proposal. Decisions are in gameplay systems and the [to-do list](../../TODO.md).

---

> **TL;DR:** An MMORPG economy is not a side feature—it is **systemic content** that governs progression pacing, social trust, and long-term retention. Because virtual worlds mint currency out of thin air whenever a monster dies, every economy naturally decays into **mudflation** unless balanced by strong sinks, thoughtful item lifecycles, and friction-calibrated trading topologies. On the engineering side, a single duplication exploit caused by non-atomic database writes can erase years of player trust overnight; treat trading, mail, and auction houses with financial-ledger rigor.

---

## 1. Why Virtual Economies Make or Break MMOs

In 2001, economist Edward Castronova published *"Virtual Worlds: A First-Hand Account of Market and Society on the Cyberian Frontier"* (later expanded in *Synthetic Worlds*, 2005), analyzing *EverQuest*'s virtual world of Norrath as if it were a sovereign nation-state. He demonstrated that virtual worlds behave like real macroeconomies—exhibiting GDP per capita, cross-border exchange rates, labor markets, inflation, and stark wealth inequality.

For game designers and engineers, a healthy virtual economy fulfills four vital functions:

1. **Dynamic Content Generator:** Gathering, refining, hauling, speculating, and crafting convert player time into self-sustaining gameplay loops (see [Gameplay Loops & Fun](./04-gameplay-loops-and-fun.md)).
2. **Progression Pacing Valve:** Markets let casual players turn spare currency into consumables and gear, while hardcore specialists turn rare drops into liquidity—*provided* drop rates and market efficiency stay aligned.
3. **Player Trust & Time Equity:** When players spend 100 hours earning gold, hyperinflation or a dupe glitch feels equivalent to real-world theft. Once trust breaks, churn is rapid and often permanent.
4. **Anti-RMT / Anti-Bot Surface:** Every economic friction point (open trading, liquid currency, global auction houses) shapes how profitable botting and illegal Real-Money Trading (RMT) become—directly linking economy design to [Security, Anti-Cheat & Botting](./07-security-anticheat-and-botting.md).

In 2007, CCP Games formalized the discipline by hiring **Dr. Eyjólfur Guðmundsson ("Dr. Eyjo")** as the industry's first full-time resident virtual-world macroeconomist for *EVE Online*, laying the foundation for CCP's ongoing **Monthly Economic Report (MER)**.

---

## 2. Faucets vs. Sinks & Mudflation Dynamics

Real-world central banks constrain money supply via interest rates and reserve requirements. In an MMORPG, **every mob killed, quest completed, or vendor trash item sold creates brand-new money out of nothing** (*a currency faucet*). Without mechanisms that permanently delete money (*currency sinks*), supply grows indefinitely while basic goods lose value—a phenomenon coined from early MUDs as **mudflation** (MUD-inflation).

```mermaid
flowchart LR
    subgraph FAUCETS["Currency & Item Faucets (Inflows)"]
        F1["NPC Bounties / Mob Gold"]
        F2["Quest & Mission Rewards"]
        F3["Vendoring Looted Trash"]
        F4["Resource Nodes & Drops"]
    end

    subgraph CIRC["Player-to-Player Circulation (Zero-Sum)"]
        C1["Direct Trade / Barter"]
        C2["Auction House / Order Books"]
        C3["Crafting Services & Tipping"]
        C4["Guild Banks / Shared Storage"]
    end

    subgraph SINKS["Currency & Item Sinks (Permanent Outflows)"]
        S1["Market Fees & Sales Taxes"]
        S2["Repair Costs & Fast Travel"]
        S3["NPC Vendors / Prestige Mounts"]
        S4["Enhancement / Full-Loot Destruction"]
    end

    F1 & F2 & F3 -->|"New Currency"| CIRC
    F4 -->|"New Goods"| CIRC
    CIRC -->|"Fees / NPC Purchases"| S1 & S2 & S3
    CIRC -->|"Deleted / Trashed Gear"| S4
    S1 -.->|"Optional: buys & deletes items (e.g. OSRS GE Tax)"| S4
```

### The Macroeconomic Formula: Equation of Exchange

Virtual economists borrow Irving Fisher's **Equation of Exchange** to diagnose inflationary pressure:

$$M \times V = P \times Q$$

- **$M$ (Money Supply):** Total liquid currency held across all active accounts (excluding long-dormant/banned wallets).
- **$V$ (Velocity of Money):** Average number of times a unit of currency changes hands per period (e.g., per month). High velocity amplifies perceived inflation even if $M$ is constant.
- **$P$ (Price Level):** Average price of a standardized basket of core goods (consumables, crafting mats, staple gear).
- **$Q$ (Real Output / Transaction Volume):** Quantity of goods and services actively produced and traded.

Rearranging gives the price pressure driver:

$$P = \frac{M \times V}{Q}$$

**Why player count dips cause chaos:** If 30% of players take a break, active output $Q$ shrinks while veterans keep sitting on stockpiled $M$. And when bots flood in, $M$ expands far faster than genuine human $Q$ unless aggressive sinks remove excess supply.

**Net Money Supply Change:**

$$\Delta M = \sum \text{Faucets} - \sum \text{Sinks}$$

*(Important nuance: Player-to-player trades are **zero-sum** transfers, NOT faucets or sinks—only the **tax/fee** burned by the system counts as a sink.)*

### Real-World MMO Sink Case Studies

| Game | Major Currency Faucets | Major Currency & Item Sinks | Notable Economic Innovation |
| :--- | :--- | :--- | :--- |
| ***World of Warcraft*** | Quest gold, raw gold drops, vendor junk, world quests | Repair bills, **5% Auction House cut** (+ non-refundable listing deposits if expired/canceled), flight/transmog fees, **Black Market AH**, prestige vendor mounts | Ultra-high-end vanity sinks like the **Mighty Caravan Brutosaur** (**5,000,000 gold**, mobile AH/mailbox introduced in *Battle for Azeroth*, later moved to the BMAH) drain concentrated billionaire liquidity without harming casual players. |
| ***EVE Online*** | NPC bounties, mission/incursion payouts, event commodity turn-ins | **Sales Tax** (NPC station base **7.5%**, reduced by *Accounting* skill down to **3.375%** at V), **Broker Fees** (NPC base **3.0%**, reduced by *Broker Relations* & faction/corp standings to a **1.0%** floor), NPC skillbooks, industry job fees, ship loss | **Monthly Economic Report (MER):** Transparent public CSVs & charts tracking ISK faucets vs. sinks, money velocity, production, and regional trade indexes—turning macroeconomics itself into community meta-content. |
| ***Old School RuneScape*** | High Alchemy, coin drops, NPC shop sales, PvM loot tables | Death reclamation fees, construction, instance fees, **Grand Exchange (GE) Tax** | On **May 29, 2025**, Jagex doubled the **GE seller tax from 1% to 2%** (capped at **5,000,000 GP per item**, hit at 250M GP; items under 50 GP and Bonds exempt). Crucially, part of the taxed GP funds an **automated item sink** that buys curated boss drops/rares off the GE and permanently deletes them, defending item price floors. |
| ***Guild Wars 2*** | Event/dungeon gold, daily rewards, vendor trash | **15% Trading Post fee** (**5% non-refundable listing fee** + **10% exchange fee** on sale; seller nets 85%), waypoint fees, crafting vendor reagents | High percentage transaction tax scales *automatically* with inflation: as prices rise, the absolute gold removed by the 15% tax rises proportionally without manual patching. |

---

## 3. Item Lifecycle, Binding & Destruction Models

Controlling *currency* supply ($M$) solves only half the problem. If durable gear never leaves the world, **item supply saturates**: after six months, every player owns last year's sword, low-tier drops become vendor trash, and new crafters have zero market. Designers control item lifecycle through four primary models:

### 1. Bind-on-Pickup (BoP) & Bind-on-Equip (BoE) — *Theme-Park Control*
- **BoP (Soulbound immediately):** Prevents best-in-slot raid loot from ever entering the market (*WoW*, *FFXIV*). Preserves raid prestige and stops wealth from bypassing group content.
- **BoE (Tradable until worn once):** Lets players buy starter/mid-tier upgrades or rare world drops while still permanently removing each worn item from future resale circulation.
- **Trade-off:** Kills secondary markets for used gear, forcing vertical power resets every patch to keep demand alive.

### 2. Durability & Repair Sinks — *Currency Tax, Not Item Removal*
Gear degrades through combat and death, requiring a repair payment at NPC vendors. This acts as a steady, predictable **currency sink** scaled to player activity time. However, unless gear can break *permanently*, durability does **not** remove items from the world—it only drains gold.

### 3. Full-Loot Destruction & *Albion Online*'s Black Market
Full-loot sandboxes (*EVE Online*, *Albion Online*) solve item saturation at the root by turning gear into **consumable ammunition**.

- **Trash Rate on Death:** When a player dies in *Albion*'s lethal Red/Black Zones, a portion of their equipped and carried items is **permanently destroyed ("trashed")** (historically centered around a **~30% base trash rate**, varying with patches, group size, and overcharge states). The remainder drops for victors.
- **The Black Market in Caerleon (Genius Closed Loop):** Unlike theme-park MMOs where dungeon bosses conjure swords out of thin air, *Albion*'s PvE loot drops come from the **Black Market**, an automated NPC buyer in Caerleon:
  1. Player crafters manufacture gear (T4–T8) and haul it through dangerous **full-loot Red Zones** surrounding Caerleon (no fast-travel shortcuts allow carrying heavy trade goods into the city).
  2. The Black Market places dynamic buy orders for gear. When open-world deaths or chest openings deplete a weapon type, its Black Market buy price automatically climbs—incentivizing crafters and risky haulers.
  3. When a player kills a mob or opens a chest anywhere in the world, the loot roll pulls a *player-crafted* item from the Black Market's inventory (while a separate internal deletion/trash rate quietly sinks excess stock).
  - **Result:** Gathering, crafting, PvP risk, hauling ambushes, and PvE dungeon loot are unified inside one self-regulating economic engine.

### 4. Salvage, Disenchant & High-Risk Enhancement Destruction
Common in Korean MMORPGs (*Black Desert Online*, *Lineage II*, *MapleStory*) and ARPG-adjacent titles:
- **Salvage / Disenchant:** Players break unwanted gear into enchanting dust, repair stones, or base materials (*WoW* disenchanting, *GW2* salvage kits), converting excess gear into consumable sinks.
- **Enhancement Destruction / Downgrade:** Upgrading gear from +15 to +20 risks destroying the item or dropping enhancement level on failure (e.g., *BDO* accessories), deleting vast quantities of both base items and silver. *Warning:* While mathematically effective as an item sink, punishing RNG failure can trigger severe player frustration—especially when cash-shop items mitigate failure risk ("pay-for-convenience / pay-to-win" backlash).

---

## 4. Trading Topologies & Market Architecture

How players *find and transact* with each other transforms game feel just as deeply as combat design.

| Topology | Exemplars | UX Convenience | Social & Gameplay Friction | Key Economic Consequence |
| :--- | :--- | :--- | :--- | :--- |
| **Global Instant Auction House** | *WoW* (regional commodities), *FFXIV* (cross-world MB via hopping), launch *Diablo III* | **Highest** (one search sees entire server/region) | **Lowest** (no hauling, minimal human interaction) | Hyper-efficient price discovery drives margins razor-thin; risks trivializing loot drops (see *Diablo III* post-mortem). |
| **Regional / Local Markets** | *EVE Online* (Jita 4-4, Amarr, Dodixie), *Albion Online* (5 Royal Cities + Caerleon) | **Low–Moderate** (prices & stock differ per hub) | **High** (physical transport, ganks, scouting, escorts) | Generates emergent logistics, regional arbitrage, hauling contracts, and strategic trade-hub politics. |
| **Order Books (Buy & Sell Orders)** | *GW2* Trading Post, *OSRS* Grand Exchange, *EVE* Market | **High** (asynchronous instant-buy or patient limit-orders) | **Low–Moderate** (rewarding spread-reading & patience) | Eliminates listing spam and auction wait-timers; natural bid-ask spreads reward market makers while providing instant liquidity for casuals. |
| **Face-to-Face Barter / Player Stalls** | Early *Ragnarok Online*, *Lineage II*, *Classic EverQuest* EC Tunnel | **Lowest** (manual discovery, AFK vendor fields) | **Highest** (haggling, community flavor, scam risk) | Strong nostalgic atmosphere & local reputations, but terrible time cost for modern players; spawns external Discord/web indexers. |

### Case Study: The *Diablo III* Auction House Post-Mortem

Blizzard's launch *Diablo III* (2012) remains the textbook cautionary tale on **over-efficient global markets**:
- **Original Intent:** Prevent shady third-party RMT sites by offering both a Gold Auction House (GAH) and a Real-Money Auction House (RMAH), assuming only a tiny minority of players would use them.
- **What Actually Happened:** At GDC 2013, original Game Director **Jay Wilson** candidly admitted the Auction House **"really hurt the game"**—nearly **half the player base** used it regularly.
- **The Drop-Rate Death Spiral:** Because items were traded frictionlessly across a massive global pool, Blizzard tuned drop rates around global market efficiency. Finding a personal upgrade via monster slaying became statistically improbable (as successor director **Josh Mosqueira** later emphasized, players could log 100+ hours without seeing a usable self-found upgrade).
- **The Psychological Shift:** The optimal way to get strong stopped being *"kill monsters"* and became *"flip underpriced gloves in a spreadsheet UI."*
- **The Fix (GDC 2015, *"Against the Burning Hells"*):** Mosqueira's team—alongside itemization designers like **Travis Day** and **Wyatt Cheng**—completely removed both Auction Houses and shipped **Loot 2.0** (Smart Drops tailored to the player's class, plus tighter trading restrictions). Player sentiment recovered almost overnight.

> **Core Lesson:** Never add a hyper-efficient global market *without* adjusting loot binding, drop rates, or item sinks to match. Efficiency without friction destroys the emotional thrill of finding items in the world.

---

## 5. Dual-Currency & Legalized RMT Bridges

Most mature MMORPGs eventually accept that players with more money than time *will* try to buy in-game currency, and players with more time than money *will* happily trade currency for subscription access. Legalized bridges intercept that demand **inside** the studio's rules rather than handing it to criminal bot farms.

| System | Real-Money Input | In-Game Market Mechanism | Player Redemption Output | Closed-Loop? / Key Safeguard |
| :--- | :--- | :--- | :--- | :--- |
| ***EVE Online* PLEX** | Player buys **PLEX** for cash (split **1-to-500** in Spring 2017 so micro-purchases and skins could use smaller fractions) | Traded freely on regional player markets (especially Jita 4-4) subject to standard broker/sales fees | 500 PLEX = 30 days Omega game time, skins, extractors, services | **Strictly closed loop:** CCP prints *zero* ISK—players transfer existing ISK; no real-world cash-out. |
| ***WoW* Token** | Player buys Token in shop (**$20 USD** fixed) | Listed on Blizzard's region-wide Token exchange at an **algorithmically regulated gold price** (no player undercutting; **no 5% AH cut** on token gold) | Redeemed for **30 days game time** or **$15 USD Battle.net Balance** (usable across Blizzard ecosystem) | **Strictly closed loop:** Blizzard pockets the **$5 spread** as its bridge fee; no new gold minted; Battle.net Balance cannot convert back to fiat. |
| ***Guild Wars 2* Gems-to-Gold** | Player buys **Gems** for cash | Automated **Currency Exchange** inside the Black Lion Trading Company dynamically floats Gems ↔ Gold based on supply/demand | Cash-shop cosmetics, bag slots, expansions, account upgrades | **Built-in spread/tax:** Immediate round-trip conversion (Gold → Gems → Gold) loses substantial value, discouraging currency-flipping arbitrage. |

### Closed-Loop vs. Currency-Minting Risk

- **Safe (Zero-Sum Closed Loop):** Studio sells a *time/service token*; Player A transfers *existing* currency to Player B. Total money supply $M$ does **not** inflate.
- **Dangerous (Direct Minting):** Studio sells raw gold or currency packs directly for cash. This acts as an **uncapped faucet** tied to whale spending, triggering runaway mudflation and destroying player trust.
- **Caveat:** Even closed-loop tokens do *not* magically eliminate third-party RMT. If unauthorized gold sellers undercut the official token price by 40–60% using hacked cards and bot farms, price-sensitive buyers will still risk illicit markets unless paired with enforcement (see [Security, Anti-Cheat & Botting](./07-security-anticheat-and-botting.md)).

---

## 6. RMT, Botting & Economic Distortion

Bots and illicit RMT farms are not merely a fairness annoyance—they are **macroeconomic shock events**:

1. **Supply Collapse on Raw Materials:** Because bots run 24/7 with near-zero labor cost, gatherable ores, herbs, and fish crash toward vendor floor prices. Legitimate new players can no longer fund gear through gathering.
2. **Hyperinflation of Rare / Chase Goods:** Bots farm raw-gold faucets nonstop (dungeons, vendor trash, pickpocketing), pumping $M$ while rare raid mounts, crafting reagents, and Tokens skyrocket in price—locking out honest players.
3. **Feedback Loop With Player-Driven Trading:** High-efficiency global AHs make *laundering* and *liquidating* botted goods effortless. Conversely, heavy listing deposits, non-refundable taxes, account trade restrictions on brand-new accounts, and delayed payout holds increase friction for mules and mule networks.

For deep coverage of server-side behavioral detection, mule graph clustering, honeypots, and chargeback/fraud defense, see [Security, Anti-Cheat & Botting](./07-security-anticheat-and-botting.md).

---

## 7. Transactional Integrity for Trading, Mail & Auction Houses

Every item or currency transfer across players is a **financial ledger problem**. An MMORPG server crash, network partition, or concurrent double-click during a trade must *never* duplicate or vanish assets.

### Golden Rules of MMO Ledger Engineering

1. **Server-Authoritative Persistence:** Clients only send *intent* (`RequestAddItem(slot_id, qty)`). Item ownership and balances live solely in the authoritative database / transactional ledger (see [System Architecture](./01-system-architecture.md)).
2. **Single Atomic Database Transaction (ACID):** Never split *"remove sword from Alice"* and *"give sword to Bob"* across two separate game-server memory commits or two uncoordinated RPCs. Both sides must succeed or roll back together.
3. **Escrow / Serialized Lock Ordering:** When two players trade across zones or threads, acquire row locks in **deterministic ascending `account_id` / `item_uuid` order** to prevent deadlocks, and transition items to `LOCKED_IN_ESCROW` state so neither player can simultaneously vendor, mail, equip, or list the same item.
4. **Optimistic Locking & Idempotency Keys:** Every trade, AH bid, and mail claim carries a unique `idempotency_key` (UUID) with a `UNIQUE` constraint and a `version` column. Retried packets after timeouts return the already-committed receipt instead of executing twice.
5. **Immutable Audit Ledger:** Append every transfer to an append-only ledger table (`tx_id, from_owner, to_owner, asset_id, qty, reason, timestamp`). When a dupe bug inevitably surfaces at 3 AM, you can trace every single illicit item hop and perform surgical rollbacks instead of wiping the whole server.
6. **Two-Phase Mail / AH Claims:** When an AH sale completes, atomically move `item` → buyer mailbox (or escrow claim queue) and `gold - tax` → seller mailbox in **one** transaction. Claiming from mail executes an atomic `UPDATE mail SET claimed = true WHERE id = ? AND claimed = false` *inside* the same DB transaction that grants the gold.

### Atomic Player-to-Player Trade Sequence (Crash-Safe)

```mermaid
sequenceDiagram
    autonumber
    actor Alice
    actor Bob
    participant GW as "Game Server / Trade Service"
    participant DB as "Transactional DB (ACID Ledger)"

    Alice->>GW: "Propose Trade (item_uuid_A, 500g)"
    Bob->>GW: "Propose Trade (item_uuid_B, 0g)"
    GW->>Alice: "Offer Snapshot v1"
    GW->>Bob: "Offer Snapshot v1"
    Note over Alice,Bob: "Any edit increments snapshot version and resets both Ready flags"

    Alice->>GW: "Confirm (trade_id, version=1, idem_A)"
    Bob->>GW: "Confirm (trade_id, version=1, idem_B)"
    GW->>DB: "BEGIN TRANSACTION"
    GW->>DB: "Check idempotency_key UNIQUE (no duplicate commit)"
    GW->>DB: "SELECT FOR UPDATE ordered by owner_id, item_uuid"
    Note over GW,DB: "Verify Alice still owns item_A & >= 500g; Bob still owns item_B; trade_status == OPEN"
    alt "Validation Fails or Crash Before Commit"
        DB-->>GW: "ROLLBACK (zero items lost or duplicated)"
        GW-->>Alice: "Trade Aborted"
        GW-->>Bob: "Trade Aborted"
    else "All Checks Pass"
        GW->>DB: "Swap owner_id on item_A & item_B; update wallets; mark trade COMMITTED"
        GW->>DB: "INSERT immutable audit_ledger rows"
        DB-->>GW: "COMMIT OK"
        GW-->>Alice: "Trade Complete (push refreshed inventory)"
        GW-->>Bob: "Trade Complete (push refreshed inventory)"
    end
```

### Reference SQL Pattern (PostgreSQL-Style)

```sql
-- Simplified atomic swap inside a single transaction (run with idempotency_key)
BEGIN;

-- 1. Reject duplicate execution from retried packets / double clicks
INSERT INTO trade_commits (trade_id, idempotency_key, committed_at)
VALUES ($1, $2, NOW())
ON CONFLICT (idempotency_key) DO NOTHING;

-- If rowcount == 0, return previously committed result and EXIT.

-- 2. Lock wallets in deterministic ascending account_id order (prevents deadlocks)
SELECT account_id, gold
FROM wallets
WHERE account_id IN ($alice_id, $bob_id)
ORDER BY account_id ASC
FOR UPDATE;

-- 3. Lock & verify item ownership + version (prevents parallel AH/mail/vendor race)
SELECT item_uuid, owner_id, version
FROM items
WHERE item_uuid IN ($item_a, $item_b)
ORDER BY item_uuid ASC
FOR UPDATE;

-- App checks: alice owns $item_a & gold >= $gold_a; bob owns $item_b; state == 'OPEN'.
-- Otherwise ROLLBACK.

-- 4. Perform atomic updates + burn optional trade tax
UPDATE wallets SET gold = gold - $gold_a WHERE account_id = $alice_id;
UPDATE wallets SET gold = gold + ($gold_a - $tax) WHERE account_id = $bob_id;
UPDATE items SET owner_id = $bob_id,   version = version + 1 WHERE item_uuid = $item_a;
UPDATE items SET owner_id = $alice_id, version = version + 1 WHERE item_uuid = $item_b;

-- 5. Append immutable audit trail
INSERT INTO audit_ledger (tx_id, from_id, to_id, asset_type, asset_id, delta, reason)
VALUES
  ($1, $alice_id, $bob_id,   'ITEM', $item_a, 1, 'P2P_TRADE'),
  ($1, $bob_id,   $alice_id, 'ITEM', $item_b, 1, 'P2P_TRADE'),
  ($1, $alice_id, $bob_id,   'GOLD', 'GOLD',  $gold_a - $tax, 'P2P_TRADE'),
  ($1, $alice_id, 0,         'GOLD', 'GOLD',  $tax, 'P2P_TAX_SINK');

COMMIT;
```

> **Cross-Shard / Zone-Transfer Rule:** Never let two game-zone processes cache mutable item ownership independently during a transfer. Mark the player's inventory as `SAVING/LOCKED`, flush and commit the zone transfer lease atomically, *then* let the destination zone load the authoritative snapshot (see [System Architecture](./01-system-architecture.md)).

---

## 8. Economy Telemetry & Health KPIs

You cannot manage an MMO economy by gut feel or forum complaints. Instrument these metrics from Day 1 of closed beta:

| KPI | Definition / Formula | What It Diagnoses | Healthy Target / Warning Signal |
| :--- | :--- | :--- | :--- |
| **Faucet : Sink Ratio** | $\frac{\sum \text{Faucets}}{\sum \text{Sinks}}$ (tracked daily/weekly by source) | Net expansion or contraction of currency supply $M$ | Healthy mature economy typically hovers near **1.00–1.05** (mild growth absorbs new players); sustained **>1.20** signals looming mudflation. |
| **Active Money Supply ($M_{\text{active}}$)** | Total liquid currency held by accounts active in the past 30 days | Distinguishes real inflation pressure from dormant hoards | Compare against total supply to avoid over-taxing active players for retired billionaires' stashes. |
| **CPI Basket Index** | Weighted average price of a fixed basket of staple consumables, raw mats & mid-tier gear | Player-perceived inflation independent of single-item patch spikes | Track rolling 30/90-day % change; sudden drops in raw mat prices often flag **gathering bots**. |
| **Velocity of Money ($V$)** | $\frac{\text{Total Trade Volume (period)}}{M_{\text{active}}}$ | Whether currency is circulating healthily or being hoarded | Plunging $V$ indicates hoarding, anticipation of nerfs, or dead trading UX; spiking $V$ can indicate panic-buying or wash-trading. |
| **Gini Coefficient** | Inequality index from **0.0** (equal) to **1.0** (one player owns everything), computed from Lorenz curve | Wealth concentration & newcomer accessibility | Real-world countries range ~0.25–0.65; virtual worlds routinely exceed **0.80–0.90+** (extreme Pareto skew). Track trend over time rather than chasing 0.50. |
| **Item Stock-to-Flow** | $\frac{\text{Total Existing Copies}}{\text{Net New Copies Created per Day}}$ | Item saturation & drop-table longevity | Low ratio on consumable gear = vibrant crafting market; soaring stock with zero destruction = collapsing resale prices. |
| **Active Trade Participation** | % of active accounts buying or selling at least once per week | Whether the economy serves the broader base or just 1% AH goblins | Healthy sandboxes/sandparks see broad engagement; falling participation warns of hyper-concentrated wealth or broken UX. |

---

## 9. Practical Engineering & Design Takeaways

- [ ] **Start every economy design with a faucet/sink spreadsheet** modeling expected gold/hr at casual, average, and hardcore playstyles—then assume bots and optimizers will earn **5–10× your estimate**.
- [ ] **Prefer proportional percentage sinks** (market taxes, repair percentages, scaling craft fees) over fixed flat-fee sinks so inflation-fighting power grows automatically with prices.
- [ ] **Couple loot binding and market efficiency:** if your game uses a frictionless global AH/order book, either restrict high-end gear (BoP/BoE) or enforce strong item destruction/sinks (*Albion* Black Market, *OSRS* GE item sink).
- [ ] **Never ship non-atomic inventory swaps.** Every trade, mail claim, AH fill, and guild bank withdrawal belongs inside an ACID transaction with deterministic lock order, idempotency keys, and an append-only audit ledger.
- [ ] **Publish transparent economic health summaries** (or internal dashboards modeled after *EVE*'s MER) so balance adjustments are data-driven rather than reactive knee-jerks.

---

## References & Further Reading

- Edward Castronova (2001), *"Virtual Worlds: A First-Hand Account of Market and Society on the Cyberian Frontier,"* CESifo Working Paper / SSRN — [http://papers.ssrn.com/sol3/papers.cfm?abstract_id=294828](http://papers.ssrn.com/sol3/papers.cfm?abstract_id=294828)
- Edward Castronova (2005), *Synthetic Worlds: The Business and Culture of Online Games* (University of Chicago Press)
- CCP Games, *EVE Online Monthly Economic Report — March 2017* (PLEX 1-to-500 split announcement) — [https://www.eveonline.com/news/view/monthly-economic-report-march-2017](https://www.eveonline.com/news/view/monthly-economic-report-march-2017)
- CCP Games, *EVE Online Monthly Economic Report — May 2017* (post-PLEX-split report) — [https://www.eveonline.com/news/view/monthly-economic-report-may-2017](https://www.eveonline.com/news/view/monthly-economic-report-may-2017)
- Old School RuneScape Wiki, *Grand Exchange* (including 2% tax & item sink rules updated May 29, 2025) — [https://oldschool.runescape.wiki/w/Grand_Exchange](https://oldschool.runescape.wiki/w/Grand_Exchange)
- Josh Mosqueira (GDC 2015), *"Against the Burning Hells: Diablo III's Road to Redemption with Reaper of Souls"* — [http://www.gdcvault.com/play/1021777/Against-the-Burning-Hells-Diablo](http://www.gdcvault.com/play/1021777/Against-the-Burning-Hells-Diablo)
- Blizzard Support, *Using a WoW Token* — [https://support.blizzard.com/article/000025964](https://support.blizzard.com/article/000025964)
- Blizzard Support, *Trade a WoW Token for Battle.net Balance* — [https://support.blizzard.com/article/000109214](https://support.blizzard.com/article/000109214)
- *Guild Wars 2* Official Site & Trading Post Documentation (Black Lion Trading Company / Currency Exchange) — [https://www.guildwars2.com/](https://www.guildwars2.com/)
