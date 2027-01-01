# Combat pacing

How fast a Seeker can attack, how skills are spaced, what moving does to a bow or staff, and how long a fight should last. Decided on 1 January 2027. The numbers are first targets, and the [debug menu](TODO.md#housekeeping) lets the owner change them while playing.

Related: [Levels and experience](11-levels-and-experience.md) covers machines above your level. The [gameplay systems](02-gameplay-systems.md) list every weapon and skill.

## Short version

- **A weapon attacks at its own pace, not the pace of your finger.** Holding the button repeats the attack. Clicking faster does nothing.
- **Skills share a one-second cooldown.** After any skill, the other three wait a second. No more 1-2-3-4 in one breath.
- **A bow has to be drawn.** A full draw takes about a second. A rushed arrow is weak and cannot tear parts or strike a weak point.
- **Aiming slows you to a walk; it does not root you.** Standing still is rewarded with a faster, harder shot. Dodging drops the draw.
- **Fights get longer.** A lone machine of your level should last 20 to 30 seconds, not three.

## What is wrong today

| Weapon | Basic attack now | Damage a second now |
| --- | --- | ---: |
| Arc-Spear | A thrust every 0.3 s | about 86 |
| Shock-Maul | A swing every 0.44 s | about 82 |
| Hunter Bow | A tapped arrow every 0.35 s | about 57 |
| Pulse Staff | A bolt every 0.35 s | about 80 |
| Mender's Staff | A bolt every 0.35 s | about 57 |

A Scrap-Hound has 220 health, so it lasts under three seconds. Attacks cost nothing, the four skills can be fired inside a second and a half, and movement is at full speed throughout.

## Basic attacks

Each attack has a wind-up, a hit and a recovery. The next attack cannot start until the recovery ends.

| Weapon | Attack | Time for each | Moving while you do it |
| --- | --- | --- | --- |
| Arc-Spear | Three thrusts | 0.6 s, 0.6 s, then 0.9 s for the finisher | A short step forward, then 35% speed |
| Shock-Maul | Swing | 1.0 s | A short step forward, then 35% speed |
| Shock-Maul | Charged smash | Up to 1.0 s of charge, then 0.7 s | 45% speed while charging |
| Hunter Bow | Arrow | See below | 45% speed while drawn |
| Pulse Staff | Bolt | 0.9 s | 60% speed |
| Pulse Staff | Charged lob | Up to 1.0 s of charge, then 0.5 s | 45% speed while charging |
| Mender's Staff | Bolt | 0.9 s | 60% speed |
| Mender's Staff | Heal beam | Held | 60% speed |

- **Hold to repeat.** Holding the attack button keeps attacking at the weapon's pace.
- **A press is never lost.** A press in the last 0.3 s of an attack starts the next one the moment it can.
- **No sprinting or jumping mid-attack.**
- **Dodge and block always work.** A dodge cuts an attack's recovery short. It cannot cut a skill's wind-up.
- **Attacks still cost no stamina.** Stamina stays for dodging, sprinting and blocking, so defending never competes with attacking.
- **No arrows to run out of.** Time is the limit.

## Skills

- **Shared cooldown: 1.0 s.** Using any of skills 1 to 4 locks the other three for a second. Each skill keeps its own longer cooldown as well.
- **Swapping weapons starts the shared cooldown too,** so a swap cannot chain eight skills.
- **A skill can follow a basic attack at once.** It cuts the attack's recovery short, so thrust into Shock Lunge still flows.
- **Not on the shared cooldown:** basic attacks, dodge, block, salves, rescuing a friend.
- **Shown on the bar.** All four skill icons sweep together for the shared second.
- **Gear that shortens cooldowns** shortens each skill's own cooldown, never the shared one.

## The bow

| | Now | New |
| --- | --- | --- |
| Full draw | 0.65 s | 0.9 s |
| Soonest an arrow can leave | Almost at once | At 40% of the draw, about 0.35 s |
| Wait after loosing | None to speak of | 0.35 s |
| Fastest full-strength arrows | One every 0.9 s | One every 1.25 s |

- **Snap shot.** Letting go early looses the arrow as soon as the draw reaches 40%. It does the least damage, gets no weak-point bonus and tears no parts.
- **Full draw.** From 90% of the draw the arrow gets its weak-point bonus and can tear parts. A sound and a tightening reticle mark the moment.
- **Steady.** Stand still for the whole draw and it is a fifth faster, with 15% more weak-point damage.
- **Moving:** 45% speed while the string is back. No sprint. A jump or a dodge lowers the bow without loosing.
- **A heavy hit breaks the draw.** So does being knocked down. Light hits do not.
- **Skill arrows** take a half-second draw (Volley Rain 0.8 s) under the same rules.

Why not stand still to shoot, as in World of Warcraft? There a target is chosen for you and machines do not charge. Here you aim by hand and a Scrap-Hound closes in two seconds. A rooted archer playing alone would be hit on every shot. Slowing to a walk gives the same weight and still lets you step out of a charge.

## Staffs

- **A bolt is a short cast** of 0.9 s at 60% speed.
- **Charging a lob and holding the Overload Beam** slow you to 45%. A dodge ends either.
- **The heal beam** holds at 60% speed, so a healer can follow the fight.
- **A heavy hit breaks a charge or a beam,** the same as a bow draw.

## How much damage each weapon should do

Basic attacks only, against the body, with starting gear at level 1. The Shock-Maul is the measure at about 48 damage a second.

| Weapon | Share of the maul | What it has instead |
| --- | ---: | --- |
| Shock-Maul | 100% | Nothing. It is the damage weapon up close |
| Hunter Bow | 85% on the body, 150% on a weak point at full draw | Range, and rewards for aim |
| Pulse Staff | 85% | Range, area damage and control |
| Arc-Spear | 75% | Block, threat and the dome |
| Mender's Staff | 45% | Healing |

Skills add about a third on top for every weapon. A report works these figures out from the weapon file, so balance can be checked without playing.

## How long a fight should last

Solo, at your own level, playing reasonably.

| Machine | Time to bring down |
| --- | --- |
| A grazing Sower | 12 to 18 s |
| A lone Scrap-Hound or Fanear | 20 to 30 s |
| One of a pack | 12 to 15 s each |
| An Alpha | 90 to 120 s alone, 30 to 40 s for four |

- A machine of your level should need six to eight ordinary hits to down a player who never dodges, and two or three of its big warned attacks.
- No machine attack may land faster than a player can react out of their own attack. Every warning lasts at least half a second.
- The Bellow-Bull is longer: a minute to a minute and a half for four to twenty players, two to three minutes alone.
- Machine health follows from these times, measured with scripted players. [Machine tuning](../unreal/design/machine-tuning.md) has the numbers.
