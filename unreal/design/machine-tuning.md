# Machine health, damage and fight length

How long each machine should last, what it has today, and how that is measured. The rule is in
[combat pacing](../../docs/12-combat-pacing.md#how-long-a-fight-should-last). The numbers live in
[Machines.json](../Calyx/Config/Machines.json); the Bellow-Bull's are in `BellowBullRules.h`.

## Measuring

```
python unreal/scripts/check_fights.py
```

Scripted Seekers in starting gear fight level 1 machines on one server, several fights at a time and faster than the
clock. About a hundred fights take under a minute. They use the real weapons, stamina, cooldowns and dodges. Each one
aims three blows in five at a part, uses skills as they come back, and answers three warnings in four. `--only alpha`
runs part of the list. `--fights hound:1:alpha:1:4:maul:fight:7` runs one: species, level, tier, how many, Seekers,
weapon, `fight`, `plain` (no skills) or `still` (takes every blow), and the throw of the dice.

A time runs from the first blow to the last machine's fall, shared out over a pack. Each weapon's middle time counts
once, and the table gives the mean of the Shock-Maul, Hunter Bow, Pulse Staff and Arc-Spear. The Mender's Staff is left out.

**The scripted Seeker is a quick one.** It deals about 65 to 70 damage a second and never hesitates. Health is therefore
set so that it lands at the quick end of each range, and somebody at two thirds of its pace is still close to the slow end.

## The machines

Health and damage are at the species' own level, as in the file. The times were measured at level 1 against level 1.

| Machine | Level | Health, before → now | Blows, before → now | Aim | Measured |
| --- | ---: | ---: | --- | --- | ---: |
| Sower | 1 | 180 → 1,000 | Plow Charge 26 → 36 | 12–18 s | 13.3 s |
| Scrap-Hound | 2 | 220 → 1,460 | Jaw Swipe 18 and 22 → 14 and 17 (14 → 11 without the spring) | 20–30 s | 21.3 s |
| Fanear | 3 | 200 → 1,655 | Focused Pulse 24 → 38, Close Lunge 18 as before | 20–30 s | 21.0 s |
| One Scrap-Hound of a pack | 2 | 220 → 832 | As alone | 12–15 s | 12.8 s |
| One Fanear of three | 3 | 200 → 1,059 | As alone | 12–15 s | 13.5 s |
| Alpha Scrap-Hound, alone | as placed | 4 → 4.5 times | As an ordinary one | 90–120 s | 97.6 s |
| Alpha Scrap-Hound, four Seekers | as placed | | | 30–40 s | 36.3 s |

- **The Arc-Spear is slowest and the bow quickest.** Alone against a Scrap-Hound the bow takes 16 s and the spear 27 s.
  Against a Fanear the spear takes 35 s, past the range. That is the weapons' own spread, and the machine is set for the middle.
- **A pack or herd** is three or more in one place. `packHealth` in a species' `group` is each member's share of the
  health: 0.57 for the Hound and 0.64 for the Fanear, which hits harder from further off. A Sower keeps all of it, because a
  grazing one is short already. Two together are two ordinary machines.
- **More Seekers.** Each extra one adds the same share of health as before the change. An Alpha's `extraHealth` of 0.36 makes that share smaller,
  so four need about two fifths of the time one needs.
- **Parts** keep their share: 30% of the health for the jaw and the plow, 27.5% for each fan. Somebody who aims for the part
  breaks it with about half the health left. Against an Alpha it breaks about two fifths of the way in.
- **Fuel.** A Sower's cartridge does 500, still half of a Sower.

## Hits to go down

A machine of your level should need six to eight ordinary hits to down somebody who never dodges, or two or three big warned ones.
A Seeker with 100 health stood still:

| Machine | Before | Now |
| --- | --- | --- |
| Scrap-Hound | 6, the last a small one | 7 bites |
| Fanear | 5 | Close Lunge alone 6, Focused Pulse alone 3, both in turn 4 |
| Sower | 4 charges | 3 charges |

Ordinary hits stay under the quarter of full health that makes [a heavy hit](pacing.md). Focused Pulse now counts as heavy. It warns for
1.45 s, longer than any other attack of the three but the charge, and tearing a fan stops it for good.

**The second bite.** The Scrap-Hound's second Jaw Swipe used to land 0.42 s after the first without a sign. It now lands 0.64 s after.
In between the skull stays cocked aside with the jaws wide, the spring glows and is heard to wind, and the snap itself takes 0.17 s. It may
still turn a little toward you until 0.2 s before it lands.

## Exposed

Measured share of a fight during which the machine was Exposed:

| | Shock-Maul | Hunter Bow | Pulse Staff | Arc-Spear |
| --- | ---: | ---: | ---: | ---: |
| One Seeker, one Scrap-Hound | 70% | 61% | 56% | 45% |
| One Seeker, an Alpha | 69% | 76% | 54% | 53% |
| Four Seekers, an Alpha | 91% | 82% | 72% | 75% |

Every weapon keeps it up for more than a third of a fight alone, so Exposed went from 1.5 to **1.3** times the damage (`exposedMultiplier` in Weapons.json).
Brittle, the frost status, stays at 1.5. The two never stack. All the times above were measured after this change.

## Levels

Gear and machines still grow together. `Calyx.Population.LevelGrowth` compares them in uncommon gear of each level, against level 2:

| Level | Hits to bring a Scrap-Hound down | Hits to go down |
| ---: | ---: | ---: |
| 1 | 101% | 103% |
| 3 | 101% | 97% |
| 5 | 104% | 98% |
| 7 | 106% | 97% |
| 12 | 109% | 96% |

So `healthPerLevel` stays at 0.052.

## The Bellow-Bull

No earlier note said how long this fight should be. With the old health, four scripted hunters needed about 20 s and twenty needed 9.
It now aims at **a minute to a minute and a half for a group of four to twenty, and two to three minutes alone**: longer than an Alpha for the
same group, and long enough to see every attack.

| Seekers | Health, before → now | Each valve | Measured |
| ---: | ---: | ---: | ---: |
| 1 | 1,400 → 6,000 | 1,320 | 97 s, one fight with the bow, under the aim |
| 4 | 3,650 → 17,400 | 3,828 | 59 s, valves broken at 35 s and 52 s |
| 20 | 18,050 → 100,600 | 22,132 | 65 s |

The Bull is level 6 and follows the [level gap](population.md#levels-in-two-layers) like every other machine, both ways. Its damage is unchanged.
The scripted group checks use new characters, so they start the server with `-CalyxSeekerLevels`, which counts them as level 6.
They keep their starting gear, so a group in level 6 gear will be quicker than these times.

## Not settled

- **The Bull is too short for one Seeker**, 97 s against an aim of two to three minutes. By the same pace 7,400 health would take two minutes.
  The times for groups should be taken again in level 6 gear before its health is changed.
- No person has played against these numbers. A person who dodges more and hits less will take longer than the table says.
- A scripted Seeker does not use the Sower's fuel on purpose, and nobody measured mixed groups of weapons.
