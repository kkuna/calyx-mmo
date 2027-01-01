# One world for 20 friends

**What has to work** · A friend logs in during an ongoing hunt, sees the same damaged machine and helps finish it. Everyone can meet in the same clearing. The person who started the hunt can leave without ending the session. The server remembers the crew's progress after a restart.

The desktop client and the world run on **Unreal Engine 5.9**. Everything below has run on one PC only. Hosting and accounts are planned. The group size means players in one encounter at the same time. A party is a social group inside the world, and there can be more saved accounts than active players.

## Who decides what happened

One Unreal server without graphics decides movement, attacks, cooldowns, loot and shared world state. Each client predicts its own movement so play feels immediate. Keep access control, saved characters and backup policy independent of the client. See the [architecture](03-technical-architecture.md).

Today the local world server uses the editor runtime. Two [packaged Windows clients](../unreal/scripts/package.ps1) have reached character selection together on it. Shared combat and save recovery were checked with development clients. The [server target](../unreal/Calyx/Source/CalyxServer.Target.cs) describes a standalone server. Epic's [dedicated server guide](https://dev.epicgames.com/documentation/en-us/unreal-engine/setting-up-dedicated-servers-in-unreal-engine) calls for C++ and an engine source build. A packaged server and a private host are still to be verified.

## Evidence so far

Dated records from 1 January 2027, all on one PC. The codes name local run folders, which are not in Git. Most runs came before the wider valley was added and before the new [weapon pace](12-combat-pacing.md), so repeat them before relying on a number. "Ticks" are server updates. The 99th percentile (p99) is the value that 99 of 100 samples stay under.

**The whole valley.** With the 1.4 km valley loaded, a server without graphics held 20 players at 60 updates a second in 2.0 GB of memory and was ready in 14 seconds. Before the valley it used 1.6 GB. See the [world plan](09-world-plan.md#risks).

**Desktop play loop.** The [15-minute input check](../unreal/scripts/check_loop_play.py) (`loop-play-20270101-085125`) completed 97 cycles in 902.5 seconds with 97 confirmed hits on the Training Automaton. It exercised sign-in, movement, weapon swaps, inventory, settings, chat, focus recovery and sign-out. During steady play the HUD-on samples averaged 89.3 fps with a 99th percentile frame time of 14.06 ms. HUD-hidden samples averaged 89.0 fps with a 99th percentile of 16.11 ms. One frame with a panel open took 3.83 seconds. The functional test passed, but that stall still needs investigation.

The editor ran one standalone character offscreen at 1600 × 900 with a 90 fps cap. After a full-size render hit the Windows memory guard, the successful run used the compact preview settings (76% screen percentage and reduced lighting and reflections). The 388 quality changes, display switches and focus events used the test adapter. Audio was disabled. This leaves native graphics performance, physical display changes, actual Alt+Tab and audible sound to check on a desktop.

**The Foundry encounter.** On 1 January, one connected Seeker dodged a vapor sweep, broke the left valve and avoided the next sweep on that side. In `bull-group-20270101-072202`, a third player arrived after the valve broke. The Bull grew from 2,150 to 2,900 maximum HP while the proportion of damage was preserved. The third player revived a teammate to 45 HP without landing an attack. Each of the three collected two salvage. Two players shared the first pressure ring and all three shared a later one. The [test](../unreal/scripts/check_bull.py) used 50 ms of simulated delay each way. A separate wipe run checked the return to safety and a fresh Bull at 1,400 HP. All processes ran on one PC.

**Twenty connections in the same arena.** On 1 January, all 20 simulated players in `redrock-group20-claim-a` saw the group, landed at least 12 hits each and defeated one Bull with 18,050 HP. Breaking both valves gave each player three salvage. The server recorded 20 distinct claims and the players received all 60 salvage. This [Foundry check](../unreal/README.md#local-twenty-player-check) used guest progress on one PC, with an editor server and 20 headless client worlds in a second process. With 60 ms simulated delay per direction and 1% loss, the server averaged 59.81 ticks/s with a 99th percentile interval of 18.7 ms. The network driver measured 237 KiB/s outbound and 39 KiB/s inbound across 15.46 seconds after joining. Peak private memory reached 1,501 MiB on the server and 1,832 MiB in the combined client process. Long sessions and performance over an actual network still need separate tests.

**Twenty at the Scrap-Hound.** All 13 hunt checks passed in `reach-group20-a`. All 20 players contributed damage. They saw the jaw break, the kill and all 20 mantle changes. Each participant claimed one mantle, took it off and put it back on. The server and clients agreed after the Hound respawned. Simulated conditions were 60 ms of delay each way and 1% packet loss.

This used three headless client processes holding 7, 7 and 6 independent game worlds, with 20 distinct UDP connections to one headless server on the same PC.

A repeat on the newer combat build (`reach-group20-e`) passed the same 13 checks with the same simulated network conditions. One headless client process contained all 20 worlds, each with its own connection. The server recorded 2,811 intervals at 59.82 Hz on average, 16.7 ms median and 18.2 ms p99. One interval reached 38.7 ms. Peak sampled private memory was 1,501 MiB on the server and 1,793 MiB in the combined client process. These are local process measurements. They do not estimate twenty rendered clients or server cost per player.

[The hunt test](../unreal/scripts/hunt.py) drives normal movement and combat inputs. It starts the group together and skips the guest handshake. The [three-guest check](../unreal/scripts/check_guests.py) covers identity, chat, mute, away status and return. The [mid-fight return test](../unreal/scripts/check_return.py) verifies a reconnect before claiming a personal reward.

### Local character saves

**Twenty saved Seekers.** In `redrock-saved20-a`, all 20 players created characters through the normal server calls. The test moved them to the arena together. They defeated one full-strength Bull, broke both valves and each claimed Bull Gauntlets, a Focus Coil, 320 XP, 220 Bow XP, 85 shards and three salvage. After shutdown the [checker](../unreal/scripts/check_bull_save.py) found all 200 unique item IDs, 20 reward receipts, 40 audit entries and no open sessions. It also checked that each client received only its own inventory. A local backup and a separate restore matched in full. This run used the same two-process setup, 60 ms each way and 1% loss. The server averaged 59.95 ticks/s, with 99% of intervals at or below 18.2 ms. During the 15-second sample, mean outbound traffic was 273 KiB/s and inbound was 46 KiB/s. These numbers include the post-fight claim window.

A second run (`redrock-saved20-b`) checked the order of each save. All 20 clients received a claim after their own database write completed. The server took a median 3.02 ms from accepting a reward to processing the save callback and a maximum of 4.34 ms. This includes queuing and scheduling on the game thread. Across 380 observer pairs, each client received only its own private progress. The Bull took 241 hits in 10.29 seconds. Each player landed at least 11 hits. This short scripted fight tests simultaneous actions and writes. Longer encounters and real players are needed to judge difficulty.

In `huntsave-20270101-083643` a connected Seeker broke the Scrap-Hound’s jaw, salvaged the wreck and equipped the mantle. A second server process loaded the same character with 130 XP, 100 Bow XP, 34 shards, two salvage and the equipped mantle. The [hunt test](../unreal/scripts/check_hunt_save.py) used 50 ms simulated delay in each direction. The [recovery drill](../unreal/scripts/profile_backup.py) restored a backup into an isolated database. The Seeker walked 1.57 m and closed the game while signed in, before the regular 30-second checkpoint. A third process loaded the new position, the same equipment and one reward receipt. All sessions closed.

In `profiles-20270101-083549` the [profile test](../unreal/scripts/check_profiles.py) exercised simultaneous slot selection, duplicate name rejection, a cancelled preview, equipping a mantle and gauntlets, socketing a coil and signing back in. For this test, the server granted machine rewards directly. Firing real Fire Arrows at the training target raised weak-point damage from 68 to 78 with gear and then to 91 after socketing the coil. Both Seekers’ saved state matched on restart, including item identifiers, both active weapons and checkpoint positions. A third connection then joined and saw both outfits and live changes. The test ran a headless editor server and independent client worlds in a second process. It checked replicated state. Inspect the rendered outfits separately.

### Mixed weapon groups

The [role check](../unreal/scripts/check_roles.py) runs one local Unreal development server and four or five client worlds inside a second process without graphics. The test creates a separate saved character for each player in one temporary world database. The test grants 120 weapon XP, uses the camp armory and moves the group into the arena. After staging, scripted keyboard and mouse inputs drive the fight. The Bull causes the injuries and burn. The run checks the server events, each player's observations and the resulting database.

| Group | Vanguard | Mender | Result |
| --- | --- | --- | --- |
| 4 Seekers · `roles-4p-20270101-095320` | Held attention for 186 of 186 samples and turned a cone away from the group. | Restored 32 HP with Circle, 89 with Beam and 3 with Purge. | All four claimed personal rewards. |
| 5 Seekers · `roles-5p-20270101-095519` | Held attention for 193 of 193 samples and turned a cone away from the group. | Restored 29 HP with Circle, 54 with Beam and 3 with Purge. | All five claimed personal rewards. Pulse landed all four skills. |

We repeated the five-player fight with 50 ms simulated delay each way (`roles-5p-20270101-095601`). The Vanguard held the Bull’s attention for all 166 samples. The Mender restored 96 HP to allies, including 23 HP from Purge, without dealing damage. All five players received their own reward.

All three runs included a guard and taunt, all four maul skills, a bow swap, marked weakpoint hits, a cleansed burn and an allied shield. The Mender earned a share with zero outgoing damage. The checks require actual allied HP restored by each healing spell and a cone turned away while the tank has aggro. A separate [rules test](../unreal/Calyx/Source/Calyx/CalyxSupportTests.cpp) covers Beacon timing. These short fights do not establish long-term balance or progression speed.

The [armory check](../unreal/scripts/check_armory.py) exercised all ten pairs on a legacy fixture, inspected the pre-upgrade backup and restored a separate five-track snapshot. In `huntsave-20270101-092415`, a Seeker killed the Hound with the bow, held a spear when claiming the wreck and received 100 bow XP and zero spear XP. The Hound Mantle, five mastery tracks and 157 cm of movement survived restore and a fresh server start.

A larger regression (`redrock-saved20-c`) ran on the five-weapon build with the original starter pairs. All 20 clients used bows. They landed 253 hits and defeated one Bull in 11.48 seconds with 60 ms each way and 1% packet loss. The saved profiles contained all five mastery tracks each, with 220 XP in the bow and zero in the other four. Every recipient saw their own claim after the database write. No private progress appeared in the 380 other-player observations. The server averaged 59.64 ticks/s with 99% of intervals at or below 18.2 ms over the short local sample. A 20-person group with mixed weapons remains untested.

These runs show that 20 connections can share a local fight and that twenty saved characters each get their own rewards. Internet play across 20 PCs, long sessions and rendering the full crowd still need separate tests.

## Running costs

Planning figures checked 1 January 2027. All tests so far used local hardware. No hosting service has been ordered.

| Example monthly cost | What it includes |
| --- | --- |
| €0 extra hosting | Local development while the host PC is on. Electricity and internet are separate. |
| From €7.21 before VAT | [OVHcloud VPS-2, European example](https://www.ovhcloud.com/en-ie/vps/), 4 virtual cores, 8 GB RAM, 75 GB NVMe, weekly backup and unlimited traffic. Verify location, term, renewal price and availability at ordering time. |
| $57.60 before tax or overages | [DigitalOcean Basic bundled pricing](https://www.digitalocean.com/pricing/droplets) with 4 shared virtual CPUs, 8 GiB RAM and 5,000 GiB transfer for $48, plus [20% for weekly backups](https://docs.digitalocean.com/products/backups/details/pricing/). |

**Allow €10–20 per month for the first European hosting trial** if the smaller server passes. This is a working budget for one private world, independent of the number of saved accounts. The server simulates the game without drawing the world. Offsite save backups, extra storage, patch downloads, a domain, art purchases and production time are separate. Weekly provider backups alone cannot meet a six-hour game-save target. For a persistent world, also test how much progress could be lost and actually restore a backup before launch.

[Unreal's game license](https://www.unrealengine.com/en-US/license) has no upfront engine fee and normally charges 5% of qualifying product revenue above $1 million lifetime gross, subject to exclusions.

## Before a private play night

1. Build a matching desktop client and headless server. Check a second, less powerful PC and a real network path. Let one person leave while the encounter continues.
2. Check two players can reconnect and see the same broken part, equipment and health. Confirm that the server accepts a reward claim once even after a retry or network interruption.
3. Bring all 20 into one encounter. Record frame times, input delay, server tick duration, memory and total outbound traffic. Repeat with ordinary NPC work elsewhere. Check that every eligible player can reach the reward.
4. Restart the world, restore a backup in isolation and verify characters, gear, job progress and town projects. Check a longer run for memory growth and record host costs before renewing.

The [background research on hosting costs](research/background/09-economics-hosting-and-indie-roadmap.md) covers larger public games. Set the budget using measured Calyx traffic.
