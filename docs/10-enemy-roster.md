# 10 — Enemy Roster

What lives in the valley, what each thing asks of the player, and the order to build it in. This plan fills the [whole valley](09-world-plan.md) using the machines in the [world bible](01-vision-world-and-zones.md#4-machine-bestiary), the fights the [story draft](06-story-and-quests-draft.md) already names, and one new machine.

Status: a proposal, written 1 January 2027. Nothing here is built except the four machines listed under "Today".

## Short version

- **Four fightable machines exist and all fight the same way:** on the ground, up close. Nothing shoots, hides, flies, calls for help or fights as a group.
- **Get more from those four first.** Levels, packs, herds and one Alpha per species fill the Reach and guard the first pass with almost no new art.
- **Then add one new idea per region.** Redrock adds enemies that shoot and hide. Frostveil adds the ground and the sky as threats. The Crater combines them.
- **Eleven new things to build** over the rest of the plan: four machines, two reworked Scrap-Hounds, one set of human raiders and four bosses.
- **Three systems come before any new machine:** placing machines from a table, levels and tiers as data, and one shared way to fire a projectile.

## Today

| Machine | Level | How it fights | Part that changes the fight |
| --- | --- | --- | --- |
| **Sower** | 1 | One long charge after a slow wind-up. Flees when hurt | Shoulder plow: no more charge. Fuel cartridge: explodes with fire |
| **Scrap-Hound** | 2 | Two quick jaw swipes | Jaw spring: shorter reach, no second swipe. Shock cell: stuns it |
| **Fanear** | 3 | A pulse along a line from 7 m, then a lunge | Each fan: it turns its good side to you. Both: no pulse |
| **Bellow-Bull** | boss | Wide vapor sweeps to either side, then a ram | Each valve narrows the sweep on its side |

The Reedbinder is peaceful wildlife and the Training Automaton is practice. Each machine is one row in [Machines.json](../unreal/Calyx/Config/Machines.json) with a fixed level, and each one is placed by hand in code. Only a handful stand in the world.

## What the roster is for

1. **Three guesses from a hillside.** What does it do here, what will it do if I come close, which part do I knock off first? This is the bible's rule and every entry below answers all three.
2. **One question per machine.** A machine is worth building if it asks something no other machine asks: can you find it, can you reach it, can you get out of its way, can you choose who to hit first.
3. **A job for every weapon.** Across a region, each of the five weapons should be the best answer to something.
4. **A part worth wanting.** Every machine carries one named part that Nell can turn into a chosen piece of gear. A friend should be able to tell where you have been from what you wear.
5. **Few machines, used well.** Twenty friends will meet each machine hundreds of times. Depth comes from levels, groups and places before it comes from new models.

## What is missing

| Gap | Why it matters | Filled by |
| --- | --- | --- |
| Nothing attacks from range | The shield's block and the dodge only ever face melee. Nobody has to move toward a target | Shatter-Raiders, Veil Lynx |
| Nothing hides | You always know where the fight is | Veil Lynx |
| Nothing works as a group | A pack is three separate fights. There is never a reason to pick a target | Packs with a leader, Lantern Crane, Raider squads |
| Nothing calls for help | Sneaking and striking first are never rewarded | Lantern Crane, Raider beacons |
| Nothing is in the air | The bow and the staffs never get a target only they can reach | Storm-Gull |
| Nothing controls the ground | Where you stand matters only for a second at a time | Icebreaker, Forge-Warden |
| Nothing is many and small | The maul's wide swings and the Pulse Staff's pools have nothing to catch | Herds, Blank Hounds in the vault |
| Nothing needs cleansing | The Mender's Purge Pulse has little to purge | Corrupted machines |

## Tiers

A tier is a set of changes applied to any machine. It is data, so each tier multiplies the roster without a new model.

| Tier | Where | What changes | Cost |
| --- | --- | --- | --- |
| **Ordinary** | Everywhere | The machine as designed, at the level of its place | None |
| **Alpha** | One per species, at a fixed place | Larger, four to five times the health alone, one extra move, calls two ordinary packmates once. Always drops its named part. Returns after 15 minutes | Small: scale, plates and a new move |
| **Corrupted** | Frostveil and beyond | Crimson veins, notices you from further, does not flee. Its hits build **Corrupt** on the player | Small: a material and a status |
| **Apex** | The Crater only | Levels 18 to 20, faster wind-ups, both attacks chain | Small: numbers and a material |

**Corrupt**, proposed: while it lasts, stamina does not come back on its own. It ends after ten seconds or at once with the Mender's Purge Pulse. This gives the healer a job that is not healing.

## Levels

The full rule, with the experience side, is in [Levels and experience](11-levels-and-experience.md).

- **A machine takes the level of the place it stands in.** The same Scrap-Hound is level 1 at the hunting ground and level 7 at the Aqueduct Gate. Health and damage grow with level at the pace a player grows, so a machine of your own level is a fair fight anywhere.
- **The gap does the rest.** Against a machine above your level your blows glance and it hits harder: 90% of your damage at one level above, 55% at two, 30% at three, 10% at four or more. Two above means bring friends or level up first. Three above is not a solo fight.
- **Passes stay open.** A careful level 3 friend can slip past a level 7 pack, which is what open passes are for. They cannot fight through it.
- **Show the level.** A machine above you shows its level in a warning colour before you are close enough to wake it.

## Temper

How readily a machine attacks depends on how close it lives to the Signal.

| Region | Behaviour |
| --- | --- |
| **Emerald Reach** | About half the machines ignore you until provoked. Herds part and flee |
| **Redrock** | Most defend a territory. Hunters come looking |
| **Frostveil** | Almost everything attacks on sight and chases further |
| **Crater** | Everything attacks and nothing flees |

After the finale the Signal is silent, and ordinary machines in the Reach and Redrock calm down by one step. The valley the friends saved feels different to walk through, and late starters still find their fights at Raider ambushes and in the Crater, as the story draft already plans.

## The roster by region

Levels and places follow the world plan. "New" marks what has to be built.

### Emerald Reach · levels 1–6

| Enemy | Level | Where | The question it asks | Part for Nell |
| --- | --- | --- | --- | --- |
| **Sower herd** of 4–6, one lead animal | 1–3 | Sower Fields, meadow | Can you take one without starting a stampede? Hurt the lead and the herd runs through you | Seed comb |
| **Scrap-Hound**, alone | 1–3 | Hunting ground, wrecks | Can you time two hits? | Jaw spring |
| **Scrap-Hound pack** of 3 | 4–6 | West Depot, Broken Overpass | Who first? One circles behind while two hold your eye | Jaw spring |
| **Fanear**, alone or a pair | 2–5 | Surveyor's Hill, the river crossing | Can you break the right side while a second one lines you up? | Fan ribs |
| **Alpha Scrap-Hound** · new | 6 | West Depot, inside the wreck | The first fight built for a group, still possible alone. It anchors its rear feet and shears a line across the floor, and calls two packmates at half health | Alpha jaw spring |
| **Pass guard** at the Aqueduct Gate | 7 | The gate | A pack of three and a Fanear pair. A warning from Sella, and the first place a low-level Seeker should turn back | — |

The Reach teaches the basics in order: sidestep a charge, time a combo, read a line, choose a target.

### Redrock Ruins · levels 6–12

| Enemy | Level | Where | The question it asks | Part for Nell |
| --- | --- | --- | --- | --- |
| **Shatter-Raiders** · new | 6–10 | Raider Yard, ambushes on Sunk Street | Three kinds in squads of 3–5. A spearhand blocks from the front, so you go round or stagger them. A crossbow keeps its distance, so someone has to close. A beacon carrier plants a stolen beacon that calls a machine unless it is smashed within 20 seconds | Raider buckle (a look, not power) |
| **Veil Lynx** · new | 7–9 | Rooftops and ledges of Sunk Street | Can you find it? It vanishes, repositions and fires a dart. Frost shows its outline and a shock drops the veil for a few seconds. Tear the mantle motor and it stays visible | Mantle panel |
| **Lantern Crane** · new | 8–9 | Mesa tops, overlooking roads | Can you get to it first? It does not fight. Alarmed, it raises a mirrored mast and flashes, and every machine within 60 m comes. Break the lamp arm and it can only run | Mirror lens |
| **Scrap-Hound pack**, rust-coloured | 7–9 | Wrecks along the East road | The same pack, now near a Crane | Jaw spring |
| **Bellow-Bull**, ordinary | 10–11 | The foundry road | The Alpha's sweeps at a size one or two friends can handle | Valve |
| **Alpha Bellow-Bull** | 12, and 6 until the Foundry moves | Foundry | Exists today. It is level 6 while it is reached through the ring in the Reach, where it ends the Reach's story. It becomes level 12 when the Foundry moves to the end of the road in world stage 4 | Alpha valve |
| **Blank Hounds** · new | 10–12 | Forge-Vault Alpha only | Half-built hounds off the line, weak, in groups of 6–8. Work for the maul and the Pulse Staff | — |
| **Forge-Warden** · new boss, 3–5 players | 12 | Forge-Vault Alpha | Three element canisters on its back change what the floor does. Break them in the right order to stop the production run | Warden core (town upgrade) |

Redrock is where fights stop being in front of you. The Raiders are also the cheapest new enemy: they use the Seekers' own body, weapons and animations.

### Frostveil Ridge · levels 12–17

| Enemy | Level | Where | The question it asks | Part for Nell |
| --- | --- | --- | --- | --- |
| **Corrupted Sower herd** | 12–13 | Snowshed approach, the High road | A stampede that does not flee, and the first Corrupt to cleanse | Seed comb, blackened |
| **Icebreaker** · new | 13–15 | Frozen Channel | Can you read the ground? Two forearm wedges slam and cracks run out along the strike. Armoured in front, so someone holds its face while others work the wedges. Frost on its open hydraulics makes it brittle for longer | Wedge plate |
| **Veil Lynx**, white | 14–15 | The Ice road, under the Titan | The same hunter, harder to see against snow | Mantle panel |
| **Elite Raider outposts** | 13–16 | The passes | Larger squads with two beacon carriers | Raider buckle |
| **Storm-Gull** · new | 15–16 | Storm Crossing | Can you bring it down? It circles out of reach and plunges. Sever a grounding reel with arrows or staff bolts and it must land to recharge, which is when the spear and maul get their turn | Grounding reel |
| **Sentinel Prime** · new boss, 5 players | 17 | Cradle Bunker 09 | A military guard machine that fights from fixed posts and makes the group move between cover | Sentinel core (town upgrade) |

### Signal Crater · levels 17–20

| Enemy | Level | Where | The question it asks | Part for Nell |
| --- | --- | --- | --- | --- |
| **Apex machines** | 18–20 | The bowl | Everything you have learned, faster, in mixed groups: a Lynx over an Icebreaker, Hounds under a Crane | The same parts, for epic pieces |
| **The Walker** · new boss, story | 19 | The firing court | A turret on legs. Break the turret while using the court's walls for cover, then the two pylon feeds | Turret ring |
| **Aegis-Zero** · new raid boss, 8–20 players | 20 | The rim | The optional raid, as the bible describes it | Epic set pieces |

## A job for every weapon

| Weapon | Where it is the best answer |
| --- | --- |
| **Arc-Spear and shield** | Holding an Icebreaker's face. Blocking crossbow bolts for the group. Staggering a Raider spearhand. Keeping an Alpha off the others |
| **Shock-Maul** | Herds and Blank Hounds. Tearing wedges and valves. A grounded Storm-Gull |
| **Hunter Bow** | The Lantern Crane's lamp arm from a distance. Storm-Gull reels. A Veil Lynx on a ledge. Frost to show a hidden Lynx |
| **Pulse Staff** | Stopping a stampede or a charge with Tether. Shock to drop a Lynx's veil. Pools under a pack |
| **Mender Staff** | Cleansing Corrupt. Marking the one part that matters. Reviving behind cover in the Walker fight |

## What has to exist first

These are shared systems. Each is built once and used by everything after it.

| System | Needed by | Note |
| --- | --- | --- |
| **Placement table** | Everything | Species, level, tier, group size, territory and return time per place, as data. Today each machine is placed by hand in code. Population to aim for: about 30 alive in the Reach, 30 in Redrock, 25 in Frostveil and 15 in the Crater |
| **Levels and tiers as data** | Everything | One machine row, any level, any tier |
| **Sleep and distance** | Everything | A machine with no player within about 150 m does not think, and is not sent to players in another region. The world plan already asks for this |
| **Groups** | Packs, herds, squads | A leader, simple roles (hold, circle, run), and a shared alarm |
| **Projectiles** | Raider crossbow, Lynx dart, the Walker's turret | One visible, dodgeable, blockable shot, decided by the server |
| **Call for help** | Lantern Crane, Alphas, Raider beacons | One signal that nearby machines answer |
| **Veil** | Veil Lynx | Hidden from targeting and from the aim highlight, not only from the eye |
| **Flight** | Storm-Gull | Circling, a plunge and a landing. No free flight and no air navigation |

## Build order

| Step | With | Build | Size |
| --- | --- | --- | --- |
| **A** | Now, once the valley ground is in | Placement table, levels and tiers, sleep and distance, groups. Fill the Reach with herds, packs and pairs. Part rows for Nell | Medium. No new art |
| **B** | World stage 3, the Reach | Alpha Scrap-Hound at the West Depot. Pass guard at the Aqueduct Gate | Small |
| **C** | World stage 4, Redrock | Projectiles and call for help. Shatter-Raiders. Lantern Crane. Ordinary Bellow-Bulls | Medium |
| **D** | World stage 4, Redrock | Veil Lynx | Large: a new model and the veil |
| **E** | Part 12, the dungeon | Blank Hounds and the Forge-Warden | Large |
| **F** | World stage 5, Frostveil | Corrupted tier. Icebreaker. Storm-Gull | Large, twice |
| **G** | Part 13 | Sentinel Prime. Apex tier. The Walker. Aegis-Zero | Large, three times |

Step A is the one to start. It turns a handful of hand-placed machines into a populated region, and every later step depends on it.

### Making a new machine

- **Model:** one whole design per Tripo generation, then cleaned, rigged and split into breakable parts in Blender, as the [art notes](../art/README.md) describe. About 115 to 230 credits each. The four machines and four bosses come to roughly 1,500 to 2,500 of the 12,000 credits, allowing for retries. The Alpha and Blank Hounds are reworked from the existing hound without a new generation.
- **Motion:** the existing machines move by rule, not by recorded animation, so a new one needs a motion file of its own and no animation pack.
- **Raiders** are the exception. They use the Seeker's body and weapons, and the free weapon-swing animation packs on Fab are the first place to look.
- **Each machine ships with** its data row, its tells, its sounds, a break for every part and a check that walks through the fight.

## Decisions

1. **The Lantern Crane is in.** Decided on 1 January 2027. It was the only machine here that was not in the world bible, and has been added to its [bestiary](01-vision-world-and-zones.md#4-machine-bestiary). Nothing else rewards striking first or choosing a target, and it fits a valley whose trouble is a signal.
2. **A beaten Raider drops their weapon and runs.** Decided on 1 January 2027. These are Redrock people with a grievance, and the story ends with them and Sunreach sharing a valley.
3. **Level gaps.** Decided on 1 January 2027: a real penalty. Blows glance off a machine above your level and it hits harder, as set out in [Levels and experience](11-levels-and-experience.md).
4. **Temper follows the Signal, and calms after the finale.** Decided on 1 January 2027.
5. **Names to change.** The story draft's "Ravager-Walker" and the bounty example "Alpha Stalker" in [02](02-gameplay-systems.md) borrow names from Horizon's own machines. This plan calls the first one the Walker until it has a name of its own, and the second should become a Veil Lynx bounty.
