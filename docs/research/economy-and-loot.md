# Loot, shards and salvage: research and proposal

Research only. Nothing was built or run, and this is the one file written. Numbers about this game come from reading `CalyxLoot.cpp`, `CalyxGear.cpp`, `CalyxCraft.cpp` and the config files. Nothing was playtested. Lines marked **(judgment)** are my opinion, not sourced fact.

## Short answer

Give the group something to build together, and make part breaking decide what you can make. Shards and salvage then have two clear purposes: **"fix up Sunreach"** and **"make the exact thing I want from the machine I broke"**. Before that, close a few leaks in the current loot rules, mainly a shop that can be restocked by picking up two scrap piles.

## 1. What matters in a 20-friend private world

### What other games show

| Game | What it does | What to take from it |
|---|---|---|
| World of Warcraft | Sinks are either service fees (repairs) or luxuries such as mounts and pets ([Engadget][wow-sinks]). High-end repair bills still draw complaints ([PC Gamer][wow-repair]). | Luxuries are a sink people choose. Repair fees are a sink people resent. |
| WoW catch-up | Rested XP builds up while offline, with a cap ([Icy Veins][rested]). | Players who are away can be helped without slowing anyone else. |
| Guild Wars 2 | Guild members fill a shared Treasury for hall upgrades and can see what is still missing ([wiki][gw2-treasury], [upgrades][gw2-upg]). Skins unlock account-wide in a wardrobe ([ArenaNet][gw2-ward]). | A visible shared bill works as a group goal. Looks are kept separate from stats. |
| Diablo 3 | Blizzard removed the auction house because it worked against the game, and Loot 2.0 added drops tuned to the finder ([PC Gamer][d3-ah]). | Easy markets make drops feel worthless. Bias drops toward what the player can use. |
| Diablo 4 | Season 4 removed the chance of failing a masterwork upgrade after feedback ([Wowhead][d4-s4]). Tempering reroll limits have been revised more than once since ([Maxroll][d4-temper]). | Gambling on an upgrade, or being able to ruin an item, causes complaints. |
| Monster Hunter | Breaking parts adds its own reward track ([Steam thread][mh-parts], anecdotal). World's random decorations were notoriously stingy, and Wilds lets players craft key skills instead ([GamesRadar][mh-deco]). | Aim-for-a-part is a good hook. Keep a deterministic route to anything important. |
| Horizon | Upgrades cost Metal Shards plus machine parts, and the game lets you create a job that marks where to hunt the part ([GamingBolt][hfw-bench], [RealSport][hfw-jobs]). A fan retrospective says tracking many parts is confusing ([TheGamer][hzd-inv]). | Use shards plus a named part, with few part types and a "hunt this" marker. |
| Destiny 2 | Bungie added an unpopular upgrade currency and then retired it ([PC Gamer][d2-cores]). It also removed an older currency that players had stockpiled ([PC Gamer][d2-shards]). | Do not add currencies casually. A currency with nothing to buy piles up. |
| Valheim | Coins have one main outlet, the traders ([wiki][val-coins]). The Hildir update added cosmetics to buy and the response was positive ([GoDisAGeek][val-hildir], [G-Portal][val-g]). | Small worlds still enjoy spending on looks. |

I found little solid material on economies for very small servers. Section "What is different here" is mostly judgment.

### What is different here (judgment)

- **Inflation hardly matters.** There is no market and NPC prices are fixed, so extra shards cannot raise prices. The real risk is **running out of things to want**. Textbook faucet and sink balancing (as in the [earlier economy research](https://github.com/kkuna/mmorpg-research/blob/main/06-virtual-economies-and-trading.md)) is more than this game needs. Taxes, listing fees and an auction house would add friction for nothing.
- **Hoarding is the failure to watch.** A friend with 40,000 shards and nothing to buy stops caring about drops. Every surplus needs an outlet that never closes, ideally a shared one.
- **Catch-up is social.** The friend who plays two evenings a month should arrive to a better town, not a wider gap. Town upgrades help them automatically. Spare gear from friends helps too.
- **Trading is gifting.** Friends will hand things over without prices. Let them give gear and materials once trade is built. The existing level requirement already limits twinking. Do not add shard transfers at first: let people pay into shared projects instead.
- **Bad luck protection matters more.** With no market, an unlucky player cannot buy the missing piece. The game has to supply a fixed route.
- **Shared sessions mean shared costs and shared moments.** Prefer "we finished the forge tonight" over private totals.

## 2. Ranked spending list

Cost: S is a few days of one system, M touches save data and UI, L needs new content and art. Ranking is judgment.

| # | Spend on | Real sink? | Fit | Cost |
|---|---|---|---|---|
| 1 | Sunreach town projects (shared) | Yes, large | Excellent | M |
| 2 | Nell's commissions: machine parts + shards | Yes, repeating | Excellent | M |
| 3 | Better retuning: choose or lock | Yes, unlimited | Good | S |
| 4 | Looks: dyes, appearance override, trophies | Yes, one-time each | Very good | S to M |
| 5 | Expedition supplies and shared feast | Yes, repeating | Very good | S to M |
| 6 | Tempering to 30, made visible | Yes, long but finite | Good | S |
| 7 | Visiting caravan with rare stock | Yes, periodic | Very good | S to M |
| 8 | Convenience: bag rows, stash tab | One-time, small | Fair | S |

### 1. Town projects
- **Gets:** Anyone pays shards and salvage into a board in Sunreach. Finished projects change the town for everyone: lanterns, the repaired fan, a second forge bench, an apothecary, a higher shop quality, vault tabs. Names of contributors go on the board.
- **Why satisfying:** It is visible, permanent and shared. It gives a reason to hunt even when your own gear is fine.
- **Economy:** A true sink. Size each project at about one group evening, then grow the cost per tier. Prices are fixed, not scaled to player count. Keep optional cosmetic projects at the end so there is always an open bill.
- **Fit:** Already the plan (`01` town tiers, `06` "Keep what the server earned"). Relays and vault cores stay as the story gates. Shards and salvage are the bulk cost.
- **Cost:** M. A one-row `world_state` table already exists for relays. This needs a contribution ledger, a transaction across character and world, a panel and one or two visible town changes per project.
- **Cap:** Do not let a project lock anything a solo player needs for the story.

### 2. Nell's commissions (part breaking pays off)
- **Gets:** Breaking a part can yield a named material: Hound jaw spring, Fanear fan rib, Sower plow blade, Bull valve. Nell turns a few of them plus shards into a chosen piece, coil or appearance, with one bonus stat guaranteed.
- **Why satisfying:** You look at a machine and decide what to shoot off. It also matches `01`: "equipment should tell a friend where the player has been."
- **Economy:** Repeating sink for shards and parts. It is also the main bad luck protection.
- **Fit:** The core fantasy of the world.
- **Cost:** M. Recipes, part-break detection and receipts exist. New: a few material counters, per-contributor award of parts, a recipe list and a "hunt this" marker. Start with the Bull only. Note that `CanMake` currently refuses a second copy of non-stacking items, so repeat crafting of gear needs that rule changed.
- **Limit:** Four part types at first. Every contributor present when a part breaks should get it, not only whoever shot it.

### 3. Better retuning
- **Gets:** Pay more to lock one bonus stat, or see the new roll and keep old or new.
- **Why:** Today a retune replaces all stats and can make the piece worse. With 8 stats, a Rare has a 25% chance to show a particular stat, and an Epic has a 1 in 56 chance of a particular three.
- **Economy:** Unlimited sink that no longer feels like a trap. Raise the price slightly per retune of the same piece if it proves too strong.
- **Cost:** S. `Retune` already rolls from a seed. Needs a pending choice or a lock flag.

### 4. Looks
- **Gets:** Extra dyes, a "wear this appearance over that gear" option, machine-plate ornaments, trophies over the forge from first boss kills.
- **Why:** Lets people keep good stats without looking mismatched. Friends notice.
- **Economy:** Sink that adds no power, so it cannot unbalance fights or widen the catch-up gap. One-time per item, so add more over time.
- **Cost:** S for dyes (a dye value already exists in the character's look). M for appearance override. There are only two designs per armor slot, so the override is thin until art grows.

### 5. Expedition supplies
- **Gets:** A campfire feast or beacon charge placed before a Bull or vault run, helping everyone nearby.
- **Why:** One person buys, the whole group benefits.
- **Economy:** The best repeating consumable sink. Keep the bonus modest so it is never required.
- **Fit:** Feast platters are already designed in `02`. Healing Salve costs only Sunleaf today, so no consumable drains shards or salvage.
- **Cost:** S to M. Brewing and consumables exist. A placed, shared buff is new.

### 6. Tempering to 30
- **Gets:** A known, no-fail upgrade path after level 20.
- **Why:** Already built and already deterministic.
- **Economy:** Bigger than it looks. At level 20, taking one Epic from item level 23 to 30 costs 2,695 shards and 40 salvage. All seven pieces cost about 18,900 shards and 280 salvage (Rare: about 11,900 shards).
- **Cost:** S. Show the total and the gain. See gap 5 for whether 30 is intended.

### 7. Visiting caravan
- **Gets:** Once per real week or after a valley event, a trader with a few appearances and one targeted item.
- **Why:** A reason to log in and tell friends. Gives savers something to save for.
- **Cost:** S to M. Shelf code can be reused. Do not make power only available from it.

### 8. Convenience
- **Gets:** More bag space or a personal stash.
- **Economy:** Small one-time sink. Do **not** charge for fast travel between friends, and do not sell relief from a problem the game created. **(judgment)**
- **Cost:** S, though the 24-slot limit is checked in state validation.

### Not recommended (judgment)
- **Repair fees on death** (planned in `02` section 7): they punish the friends who struggle most and make learning a boss cost money.
- **Auction house or trade tax:** 20 friends do not need a market.
- **Upgrade failure or item destruction.**
- **A third currency** such as "Town Upgrade Tokens" (listed for the bounty board in `02`). Let bounties pay shards and salvage.

## 3. Gaps and risks in the current loot design

**Rough income (estimate).** A repeat Hound kill pays about 48 to 58 shards intact, before scrapping drops. A repeat Bull pays about 135 to 170. Machines reset after 25 seconds. If a Hound takes about a minute per cycle, that is around 3,000 shards an hour per player. Measure this before setting project prices.

| # | Gap | Why it matters | Suggested change |
|---|---|---|---|
| 1 | **The shop restocks too easily.** Stock changes every 100 Salvaging XP. Each scrap pile gives 50, so two piles give a new shelf. | Players can reroll for a wanted Epic. Shelf Epic odds (7%) and item level (level +1 to +2) also beat most machine drops. | Restock on a new level, a Bull kill or once a day. Cap at one Epic offer. Lower shelf level to at most level +1. |
| 2 | **A scrapped shelf item can be bought again.** "Sold" means "you still own it". | Buy, scrap, rebuy the same roll. Shards turn into salvage at will, and a retuned piece can be reset. | Store bought shelf IDs, or a sold bitmask per restock. |
| 3 | **A full bag can lose loot.** The claim is refused and the wreck resets in 25 seconds. A Bull can need three or more free places. | "Nothing is lost" holds only if the player clears space in time. Worst right after a boss. | Send overflow to a "Nell is holding this" box, or auto-scrap commons with a notice. |
| 4 | **Boss loot can feel flat.** Two pieces, no guaranteed Rare. With valves intact, about 30% of kills give two Uncommons. After the first kills the signature pieces become shards. Coils run out after four. | The biggest fight can pay like a side hunt. | Guarantee one Rare or better. Add the Bull valve material (idea 2) and a trophy appearance. First kill each week gives a bonus roll. |
| 5 | **The level cap does not cap item level.** `RequiredLevel` is clamped to 20, so a level 20 player can temper to 30, though `02` says a piece needs a level two below its item level. | It may be a good long-term sink or an accidental +19% or so in base stats over Bull drops. | Decide. I would keep it **(judgment)**, but tie levels 26 to 30 to Tier 3 town and a boss material, and balance fights to it. |
| 6 | **Boss drops can be unwearable.** Random Bull drops roll up to level +4, which needs level +2. Signature pieces are limited to level +2. | About a third of Bull drops below level 20 must wait. | Clamp random drops to level +2 as well. |
| 7 | **Item level follows the player, not the place.** Machines differ by only 0 to 3 levels. | Farming the easiest machine at 20 is nearly as good as hunting harder ones. | When new zones arrive, give machines their own level band and cap drops to it. |
| 8 | **Weak duplicate protection on random drops.** Only first kills and coils are protected. Pools repeat entries. | Long dry streaks for one slot, which is 1 of 7. | Bias toward the weakest slot (the `RollReward` logic already exists), and add commissions. |
| 9 | **No pity for quality.** Ordinary Epic odds are 2%, 4% with two broken parts. | Some friends will see none for a whole campaign. | Add a hidden counter that raises odds after each miss and guarantees one within about 40 drops. |
| 10 | **Temper does not raise bonus stats.** Only base stats scale. | Old rolls fall behind, and "retune after temper" becomes the hidden best order. | Scale bonus values with item level on temper, or say so in the panel. |
| 11 | **Scrap values.** Scrapping returns far less than buying, which is right. Common scraps give no salvage. | Commons are clutter for little return. | Add "scrap all commons". Keep the values. |
| 12 | **Recipes are one-time.** Coil and cuirass recipes refuse owned items. | Crafting stops being a sink early, and one Focus Coil cannot serve two weapons. | Allow repeat coils at a rising price, once commissions exist. |
| 13 | **Nobody can see the economy.** | Prices are guesses. | Log shards and salvage in and out by source to `audit_log`, and review after each group night. |

## 4. Next three steps

1. **Close the leaks (small).** Slow the shop restock, remember sold items, hold overflow loot, guarantee one Rare from the Bull, clamp boss drop level, and log income and spending by source. Check: two scrap piles no longer change the shelf, and a full bag loses nothing.
2. **First town project (medium).** One board, one project with one visible change (for example lanterns and the Redrock fan, or a second forge service), contributions in shards and salvage, names listed, saved with the world. Price it from step 1's log, roughly one group evening. Check: two characters contribute, restart, progress and visual remain.
3. **Bull valve commissions (medium).** A broken valve gives every contributor a valve part. Nell offers two or three choices for valves plus shards, with one bonus stat guaranteed. Check: break a valve, collect on two characters, commission a piece. If it is fun, extend to Hound, Fanear and Sower.

Better retuning (idea 3) is a good small filler between steps.

### Decisions for the owner
- Is tempering past item level 22 intended (gap 5)?
- Should the planned death repair fee be dropped?
- Should town upgrades ever gate crafting power, as `01` proposes, or mainly change looks and convenience? I would keep the planned gates but keep them cheap, so a quiet week does not stall the group **(judgment)**.

## Sources

Several are guides or player threads rather than developer statements, and are labelled where it matters.

[wow-sinks]: https://www.engadget.com/2012-07-06-wow-archivist-an-expensive-history-of-gold-sinks.html
[wow-repair]: https://pcgamer.com/games/world-of-warcraft/wow-midnights-hardcore-raiders-are-on-a-gold-treadmill-with-a-first-time-clear-of-mythic-midnight-falls-costing-around-87-750-gold-in-repairs-alone
[rested]: https://www.icy-veins.com/wow/rested-xp-a-detailed-overview
[gw2-treasury]: https://wiki.guildwars2.com/wiki/Treasury
[gw2-upg]: https://wiki.guildwars2.com/wiki/Guild_upgrade
[gw2-ward]: https://www.guildwars2.com/en/news/introducing-the-wardrobe-system/
[d3-ah]: https://pcgamer.com/diablo-3-reaper-of-souls-loot-system-designed-to-cut-the-legs-out-from-the-auction-house
[d4-s4]: https://www.wowhead.com/diablo-4/news/diablo-4-season-4-loot-reborn-developer-update-livestream-summary-339150
[d4-temper]: https://maxroll.gg/d4/resources/tempering-guide
[mh-parts]: https://steamcommunity.com/app/582010/discussions/0/1735510154209138156
[mh-deco]: https://gamesradar.com/games/monster-hunter/monster-hunter-wilds-lead-was-also-crushed-by-monster-hunter-worlds-brutal-decoration-rng-i-ended-up-finishing-the-game-without-having-completed-my-build
[hfw-bench]: https://gamingbolt.com/horizon-forbidden-west-guide-how-to-upgrade-weapons-and-outfits-with-the-workbench
[hfw-jobs]: https://realsport101.com/article/horizon-forbidden-west-jobs-track-create-guide
[hzd-inv]: https://www.thegamer.com/horizon-zero-dawn-fix-inventory-animal-hunting-gear-progression-sequel/
[d2-cores]: https://www.pcgamer.com/games/fps/bungie-executes-spectacular-u-turn-by-removing-new-currency-it-just-added-to-destiny-2-desperately-bestows-777-777-unstable-cores-on-all-players-for-the-apology-tour
[d2-shards]: https://pcgamer.com/destiny-2-is-going-to-delete-one-of-its-main-currencies-because-players-used-exploits-to-stockpile-too-much
[val-coins]: https://valheim.fandom.com/wiki/Coins
[val-hildir]: https://godisageek.com/2023/06/valheim-gets-new-update-featuring-hildir-the-merchant/
[val-g]: https://g-portal.com/en/blog/patch-valheim-hildir-new-trader
