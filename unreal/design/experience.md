# Experience

How the game pays experience and remembers what it paid. The rules, the numbers and the reasons are in [Levels and experience](../../docs/11-levels-and-experience.md). This note says where each of them lives and what to watch when you change one.

| What | Where |
| --- | --- |
| Experience for each level | `LevelXpTable` in [CalyxGear.cpp](../Calyx/Source/Calyx/CalyxGear.cpp). A test reads the numbers out of the document and compares them. |
| What a kill, a job, a craft or a find pays | [CalyxExperience.cpp](../Calyx/Source/Calyx/CalyxExperience.cpp). Plain functions without a world, so every row of the rules has a test. |
| Level and tier of a machine | Its place in [Placements.json](../Calyx/Config/Placements.json) |
| Weight of a species (`xpWeight`) and of a tier (`xp`) | [Machines.json](../Calyx/Config/Machines.json). Run `python scripts/machine_data.py` after an edit. |
| Reward and level of a job (`xp`, `level`) | [Jobs.json](../Calyx/Config/Jobs.json) |

## From a kill to the save

1. A machine dies on the server. `CalyxJobWorld::Credit` weighs it and asks `CalyxExperience::Share` who is paid.
2. Each of them gets a `FCalGain` through `UCalyxProfileComponent::ServerGain`. It carries a source, an amount and a key. For a kill the key names this life of this machine.
3. The gain rides on the next save of that Seeker. Usually that is a save of its own straight away.
4. `FCalyxProfileStore` adds it inside the `BEGIN IMMEDIATE` transaction, writes a receipt for the key in `grant_receipts` and a line in `audit_log`. A key that already has a receipt pays nothing.
5. The player's own screen shows "+66 experience" for a moment.

**The store adds experience, and nobody else.** It ignores the total in the state it is asked to save and starts from the one on disk. An older copy of a Seeker can therefore never take experience back or add it twice. Only actions that begin with `debug_` may set the total.

To pay for something new, build a `FCalGain` and call `ServerGain`. Give it a key if it should pay once in a Seeker's life, such as `landmark:dish`. A gain with an empty key gets a fresh one and pays once for each call.

## Who is paid for a kill

- Everyone within 60 m who struck the machine or is in a party with somebody who did. Someone who struck it counts as near at any distance, so an archer is never left out.
- The party's share falls with the number of members near: 100%, 85%, 75%, 70%, and 65% from five on.
- The level gap is measured from the highest level among those members.
- A helper outside the party is paid as if alone, by their own level. Somebody who only stands by gets nothing.
- The Bellow-Bull pays 8 kills' worth at its level, with nothing extra for broken parts. Share and gap still apply.

Steps toward a job still ask for 30 m. Salvage, shards, gear and weapon mastery still wait at the wreck and pay each contributor in full.

## Small sources

| Source | Pays | Remembered as |
| --- | --- | --- |
| A recipe for the first time | 2 kills at the product's level | `recipe:<id>` |
| The same recipe again, a temper, a retune, a commission | A tenth of a kill at the recipe's or the item's level | |
| Sunleaf or a scrap pile | A twentieth of a kill at level 3 | |
| The Dish, the Broken Overpass, Surveyor's Hill, the Aqueduct Gate, the Sower Fields | 2 kills at level 3, when you come within 25 to 30 m | `landmark:<id>` |
| Waking the Ford Relay | 3 kills at level 3 | `relay:ford` |

The Reach holds machines of level 1 to 6 and has no level of its own in the data. Level 3 stands for it (`ReachLevel`). Choosing between the old and new stats after a retune pays nothing, because the retune already did.

## Saves

Version 7 moved every Seeker to the longer table. `FromFirstTable` keeps the level and the share of the way to the next one. The save is copied to `Reach.sqlite.pre-v7.bak.sqlite` first, and the whole step is one transaction, so a failure leaves version 6 and can be tried again. Each Seeker gets an `experience_rescale` line in the log. Recipes they made before no longer count as a first time.

**Change the table again and you need another step like it.** The save holds the total and not the level.

Salvaging, Foraging, Forging and Brewing keep the first table, now called `SkillXpTable`. Weapon mastery has its own table, which did not change.

## The log and the report

Each gain adds `gain:<source>:<level of the source>:<level of the Seeker>:<amount>` to the `summary` of its `audit_log` row. Sources are `kill.hound`, `kill.sower`, `kill.fanear`, `kill.bellow_bull`, `job.<id>`, `recipe.<id>`, `temper`, `retune`, `commission`, `gather.sunleaf`, `gather.scrap`, `landmark.<id>` and `relay.ford`. The row also says `xp:<before>:<after>`.

`python scripts/experience_report.py <save>` adds them up by source and by level and gives experience an hour. It lists every change that no gain explains. `python scripts/check_experience.py` plays a kill alone and one in a party of two on a real server and compares the amounts.
