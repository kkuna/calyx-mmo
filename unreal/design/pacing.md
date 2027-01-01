# Combat pacing

How the rules in [Combat pacing](../../docs/12-combat-pacing.md) are built: how fast each weapon attacks, the second the skills share, and the bow's draw.

## Where the numbers are

`Calyx/Config/Weapons.json` holds all of them. Each move has its own times. The rules every weapon shares are in the `pacing` block. Run `python unreal/scripts/weapon_data.py` after an edit, then build.

| In `pacing` | Value | What it does |
| --- | --- | --- |
| `attackTimeScale` | 1 | Stretches every attack, draw, charge and cast. 2 is half as fast. |
| `sharedCooldownMs` | 1000 | What a skill or a swap locks all four skills for |
| `fullDrawAt` | 0.9 | Share of the draw from which an arrow strikes weak points and tears parts |
| `steadyDrawTimeScale`, `steadyWeakScale` | 0.8, 1.15 | Standing still for the whole draw: its time, and its damage to a weak point |
| `moveShares` | 0.35 to 0.6 | Walking speed left during each kind of attack |
| `meleeStep` | 0.5 m at 3.5 m/s | The step that opens a thrust or a swing |
| `heavyHitShare` | 0.25 | Share of full health, before armor and before the machine's level, from which a hit breaks a draw, a charge or a beam |

`inputBufferMs` (300) is how early a press may come and still start the next attack. The bow's `minTapDraw` (0.4) is how far the string must come back before an arrow can leave.

## Changing them while playing

All code reads these rules from `CalyxPacing::Get()` in `CalyxPacing.h`. A server changes them with one call:

```cpp
FCalPacing Rules = CalyxPacing::Get();
Rules.AttackTimeScale = 1.2f;
CalyxPacing::ServerOverride(*World, Rules); // ServerClearOverride(*World) goes back to the file
```

It returns false on a client. Values are brought into a safe range, every player's game follows, and the change lasts until it is cleared or the map closes. An attack already under way keeps its old time.

## What the server decides

`FCalyxCombatSim` holds the rules and has no world, so the tests drive it directly. Clients send presses and releases. The server times the attacks, so sending more presses gets nothing more.

- **Holding** the attack button repeats at the weapon's pace. Time lost to a late frame is given back to the next attack, up to 0.05 s, so the pace does not depend on the frame rate.
- **A kept press** starts the next attack. A skill pressed during a basic attack is kept until the blow has landed, however early it came, and then cuts the recovery.
- **A dodge** gets out of a basic attack at any time. Before the blow lands, the attack does nothing and the next one may start at once. After it, the weapon still takes its full time. A skill can only be dodged out of once it has hit. A dodge pressed during a skill's wind-up is kept for 0.3 s.
- **Blocking** drops a thrust at once and waits for a skill to land.
- **A heavy hit** is judged on the damage in `Machines.json`. A higher level or a level gap makes a bite hurt more, and it is still a bite: today the charge of a Sower and of the Bellow-Bull, the bull's smash and the Focused Pulse of a Fanear break a draw.
- **The shared second** is `SharedEndTime` beside the cooldowns. Cooldown gear does not touch it.

## The bow

An early release does not loose at once. The string runs on to 40% and then lets go, so a snap shot costs the same time however fast somebody clicks. Below `fullDrawAt` the contact loses its weak point and its part.

Standing still counts when it starts within 0.15 s of the draw and lasts to the end. Taking a step gives it up without the string slipping forward.

A skill arrow is one action: its draw is the wind-up. Lowering the bow before it leaves gives the skill back, but not the shared second.

## Feet

`ECalMoveClass` says what the hands are doing, and `CalyxPacing::MoveShare` turns that into a share of walking speed. The owner sends it with each move in three spare bits of the movement flags, so slowing down is predicted and does not wait for the server. `FCalyxFeetJudge` on the server allows the old speed for about the time a message takes, and no longer.

The step forward is skipped when somebody is walking backwards or a machine is already close.

## Damage a second

```
python unreal/scripts/weapon_report.py
```

`CalyxWeaponReport` plays the combat rules for two minutes against a target that stands still and adds up the damage. `Calyx.Weapons.DamageReport` holds each weapon to its share of the Shock-Maul within three points, and to skills adding between a quarter and two fifths.

The last column counts the time a machine is open to three tenths more damage after Arc Slam, Rending Cleave, Frost Arrow, Tearblast and Cryo Nova. Use it when setting machine health.

## What you see and hear

- **Poses** run on the weapon file's own times, in phases, so a changed time or `attackTimeScale` stretches the motion with it. See [battle-pose.md](battle-pose.md) and [role-pose.md](role-pose.md).
- **Sounds** of a weapon's own attacks start just before the blow lands, not when the button goes down.
- **Full draw** has a bright catch, always at the same pitch, and the reticle closes into a ring. The ring is white and thicker when the draw was steady.
- **The skill bar** sweeps all four tiles for the shared second. A skill with a longer cooldown of its own keeps its number, and every tile shows the shared second as a bar along its foot.

## Tests

`CalyxPacingTests.cpp` covers each rule above. `python unreal/scripts/check_rules.py` runs them with the rest.

`python unreal/scripts/check_gear_looks.py --weapon ShockMaulPace --only Common` photographs one attack from beginning to end, and the skill bar during and after the shared second. `ArcSpearPace`, `HunterBowPace`, `PulseStaffPace` and `MenderStaffPace` do the other weapons.
