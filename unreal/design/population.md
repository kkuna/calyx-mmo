# The machines of the valley

Who lives where, how strong they are, how they act together, and what they cost the server. The numbers live in two
files that a designer can edit without touching code:

| File | Holds | Turned into code by |
| --- | --- | --- |
| [Placements.json](../Calyx/Config/Placements.json) | Every place a machine lives | `python scripts/placement_data.py` |
| [Machines.json](../Calyx/Config/Machines.json) | Each species, level growth, the level gap and the tiers | `python scripts/machine_data.py` |

Run the script after an edit, then build. Both take `--check` (is the table up to date?) and `--self-test`.

## Adding a place

Copy a row and change it:

```json
{ "id": "overpass-pack", "species": "hound", "level": 5, "tier": "ordinary", "count": 3, "xCm": -25500, "yCm": -6200, "yawDeg": 20,
  "radiusCm": 1400, "spacingCm": 330, "returnSec": 300, "temper": "wary", "searchRings": 3, "exact": false, "patrolCm": [] }
```

- `xCm` is east and `yCm` is south of the camp. A metre on the [world plan](../../docs/09-world-plan.md) is 100, and north is negative `yCm`.
- `count` above 1 makes a group. The first machine leads and stands on the spot. The others stand `spacingCm` from it, at least 250.
- `radiusCm` is how far each machine chases from its own spot. It gives up a little beyond that.
- `returnSec` is the time after a kill. 0 takes the tier's time, then the species' own. In a group nobody returns while another is still fighting.
- `temper`: `wary` machines notice you. A Hound attacks, a Fanear warns first, a Sower runs. `calm` ones leave you alone until they are hurt.
- `searchRings`: if something stands on the spot, the machine looks for open ground this many rings of 175 cm further out.
- `exact` skips that search. Only the hunting ground uses it.
- `patrolCm` is two to six points inside the territory, walked in a loop. Empty means it wanders near home.

A wrong row stops the script. If a bad table reaches a build anyway, the server logs an error for each bad row, and
`Calyx.Population.PlacementTable` fails. The same test fails when somebody edits a file and forgets the script. A machine
that finds no open ground is an error too, never a silent gap.

Machines are not solid scenery, so a new place needs no new navigation bake.

## Levels, in two layers

**Growth is flat against the player.** A machine of your own level takes about as long to bring down, and about as many
hits to fall to, at level 2 as at level 12, if your gear is of that level. Health grows 5.2% and damage 4.2% for each
level, counted from level 1, because that is what a Seeker's hit power and armour do. Each row in Machines.json keeps
its health and damage at the species' own level (Hound 2, Fanear 3, Sower 1), and at that level nothing is changed.

**The level gap makes it steep.** The gap is the machine's level minus yours:

| Gap | Your damage, part damage and status build-up | Its damage to you | Level on its plate |
| --- | --- | --- | --- |
| 0 or lower | 100% | 100% | Plain |
| +1 | 90% | 110% | Yellow |
| +2 | 55% | 145% | Orange |
| +3 | 30% | 190% | Red |
| +4 or more | 10%, no part breaks and no status at all | 250% | Red with a skull |

- It is worked out for each player on the server, so two friends at one machine get different results.
- There is no bonus for hunting below your level, and a blow never misses. A reduced one shows "Glancing" and sounds duller.
- `CalyxMachines::GapFor` is the one rule. It is applied once where a blow lands on a machine, and once where a machine hurts a player.
  Healing, shields and training are not touched.
- A player without a saved Seeker has no level, and then the gap is always 0. The Bellow-Bull is level 6 and follows the same rule.
- At +4, moves still stagger, tether and mark as before. Only build-up and part breaks stop.
- A server can change the +2 row, or switch the whole rule off, while people play: `CalyxMachines::ServerOverrideGap`. The [debug menu](debug-menu.md)
  does it from its Combat tab. Every client follows, nothing is saved, and it ends with the server.
- A machine above you shows its plate from 26 m instead of 10 to 14, so you can read the colour before it notices you.

If the gear numbers change, `Calyx.Population.LevelGrowth` compares both growths and fails beyond 15%.

Job markers use the same gap: they lead to the nearest machine at most one level above you, and there is none if every one is higher.

## Tiers

A tier is a named row of multipliers on top of any machine at any level. Ordinary changes nothing. Alpha has four and a half times
the health, less extra for each further Seeker, stands 1.3 times as large with a longer reach, always drops its named part, and returns after 15 minutes.
Its damage is the same. Corrupted and Apex have a row with their experience, and wait for their own numbers and moves.
A drop's item level is the level of the machine it came from. Health and damage are set in [machine tuning](machine-tuning.md).

## Groups

One alarm is shared by the whole group. What each member does with it depends on the species:

- **Hound pack.** All attack. The first two alive hold your eye, and the third runs round behind you before it strikes.
  If a holder falls, the third takes its place. A circling hound strikes anyway after six seconds.
- **Sower herd.** A noise or a Seeker too close makes the herd part to both sides. The first blow on the lead animal
  starts a stampede: each one charges once through you for half its damage, then runs.
- **Fanear pair.** Both warn, then pulse. Two pulses never start or let go in the same instant.

`group` in Machines.json sets how many hold, the least time between two wind-ups, the stampede's damage, and `packHealth`, the
share of its health each of three or more keeps.

## Sleep

A placed machine with nobody within 160 m, at peace for ten seconds, stops thinking altogether. Players are only sent
machines within 150 m, so a machine is always awake before anyone can see it. Asleep, it stands where it stood and keeps
its return time. A late joiner gets the same state as everyone else, because nothing about sleep is sent.
The server looks for players near each machine four times a second. Machines that a check spawns itself never sleep.

## Checks

`python scripts/check_population.py` takes two Seekers of level 3 and 7 through all of this on a real server, the second
one joining late. `--render` adds pictures. `--cost` measures a server with nobody in it.
