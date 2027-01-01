# Motion for the maul and the two staffs

`FRoleLayer` (CalyxRolePose.h/.cpp) is the fighting layer for Maul, Pulse and Mender, beside the two `FBattleLayer`s of the spear and bow. Everything comes from `FCalyxPoseInput`, so other players get the same motion. Plain numbers, no allocation.

- **Tables.** One row is one pose in 44 channels. Time is in phases, so a blow lands when `CalyxWeaponData` says so: 0 press, 1 lands, 2 recovery, 3 action over, 4 follow-through over.
- **Joining.** A blow starts from the pose and speed the body has and joins its own path by the end of the backswing.
- **The maul** comes back from the side its weight is on: `MaulBack` and `CleaveBack` strike with the beak. Whirlwind turns the whole drawn body twice. The capsule does not turn.
- **Staffs.** Pulse is held in both hands, left foot forward. Mender stays in the right hand and the left one works.
- **Stances, not blows:** a charge (`bCharging`) and HealBeam. They last as long as the sim says.
- **Feet** are only targets. The existing foot lock turns them into steps. On the move the run keeps the legs, apart from Leap.

## Changed in this pass

1. **The shaft keeps out of her body and legs** (`CalyxAnim.cpp`, the block after `Dir`). Trunk, thighs, calves and feet are rounds with her measurements. Where the shaft would enter one, the fist moves and the shaft turns in it. It always gives way to the front or the side and fades out during swaps. The hands are placed afterwards, so they stay on the shaft.
2. **Over the top** (`FRoleLayer::Blow`). When a maul blow starts on her right and has to cross her, the maul is lifted over instead of dragging its foot through her waist.
3. **Tables.** MaulSwing, MaulBack, Cleave, CleaveBack and Whirlwind carry the maul further from her hips, and their return now goes up and over. Pulse and Mender tables are unchanged.
4. **Breaker Leap at .56 s.** She travels up to 750 cm at 1400 cm/s. With the old keys she slid about 2.5 m before her feet left the ground. Now she crouches briefly, is clear of the ground from about .1 s, highest near .3 s, and lands at .54 to .56 s with the blow.
5. **Bow swaps.** To and from the maul or a staff, the left hand now carries the bow over the left shoulder as the right hand does with the weapon. Before, the left elbow flipped over and the wrist bent 134 degrees. Spear to bow is unchanged.

No new pose inputs. The wiring in CalyxCharacter stays as merged.

## The checker

`unreal/scripts/motion_check.mjs`, from `game/`:

```
node unreal/scripts/motion_check.mjs all                      # 20 to 30 s, up to 8 processes
node unreal/scripts/motion_check.mjs files                    # tables, times and version check only
node unreal/scripts/motion_check.mjs moves --only Leap,Cleave
node unreal/scripts/motion_check.mjs breaks --pictures DIR    # from the side and from the game's camera distance
```

It reads the live C++ by default. `--source DIR` checks staged files instead, and the first lines show where each file came from. Node only. It uses `Calyx/Source/Calyx`, `assets/seeker/source/manny_refpose.json` and `assets/implements/mesh/*.imp`. Without the git-ignored `assets/outfit/source/body.npz` it has only rough capsules and draws no pictures.

| Label | Means |
| --- | --- |
| `[file]` | Read from the C++ itself: tables, action times, weapon measurements. Facts about the source |
| `[solver]` | A copy by hand of `FRoleLayer` and the parts of `Shape` that matter. Approximate: bind pose instead of the idle clip, a made-up stride, level ground |
| `[game]` | Not checked. Needs the build, `check_roles.py` and a look |

The copy must follow the C++. If the layer, stance or hand code changes, a `[file]` line says which part differs. Update the copy, then enter the new fingerprint in `KNOWN`. Changing numbers in the tables needs neither.

Limits: hand 1 cm and foot 1 cm from its place, wrist 70 degrees, forearm twist 130, weapon 2.5 cm inside her. Errors in the files end with exit code 1. Passed limits do so only with `--strict`, which fails today because of the leftovers below.

## Measured, `[solver]` only

Distance from weapon to skin in cm, negative is inside, and how long it is deeper than 2.5 cm. Her base outfit is part of the skin. Head and arms are left out.

| | Before | After |
| --- | --- | --- |
| MaulSwing | -9.9, 137 ms | 4.4 |
| MaulBack | -3.2, 12 ms | 3.4 |
| MaulSmash | -3.8, 12 ms | -1.4, 0 ms |
| Cleave | -6.7, 87 ms | 1.5 |
| CleaveBack | -0.9 | 4.1 |
| Whirlwind | -7.1, 113 ms | 1.0 |
| Leap | -3.3, 62 ms | -0.2, 0 ms |
| Overdrive | -3.5, 62 ms | 0.7 |
| Maul combo | -9.9, 188 ms | 3.4 |
| Leap and smash | -9.3, 263 ms | -1.0, 0 ms |
| Leap at Overdrive speed | -9.7, 138 ms | -0.3, 0 ms |
| Swings and Whirlwind at Overdrive speed | -11.8, 113 ms | -6.3, 25 ms |
| PulseLob | -4.3, 12 ms | -3.2, 12 ms |
| Circle | -3.4, 25 ms | 1.2 |
| Pulse combo | -3.3, 25 ms | -1.1, 0 ms |
| PulseLob, then Beam | -4.8, 162 ms | -3.2, 12 ms |
| Mender combo | -3.7, 38 ms | -0.7, 0 ms |
| Beam cut off by a dodge to the left | -3.6, 113 ms | -0.5, 0 ms |
| HealBeam cut off by a dodge | -5.0, 25 ms | -1.7, 0 ms |
| Whirlwind cut off by a dodge | -10.2, 263 ms | 0.6 |
| Leap cut off by a dodge | -10.3, 213 ms | -2.7, 12 ms |
| Maul raised, looking 30 degrees down | -3.8, 283 ms | 1.4 |

The Before column has the new times too, apart from the keys of Leap.

- **Hands.** 0.0 cm from their places in every standing blow, combo, stance and broken-off blow (before, up to 0.7).
- **Bow swaps.** Left wrist at most 49 degrees (before, 134), no elbow flip, left hand within 0.4 cm.
- **Beam cut off** early, late and by dodges to the back and left: no cut into her, no jump of hand or shaft. Pictures from the camera distance read cleanly.

On the move, whole sequences at 550 cm/s, worst value:

| | Forward | Left | Right | Back |
| --- | --- | --- | --- | --- |
| Maul before | -5.5, 187 ms | -5.5, 87 ms | -5.5, 87 ms | -5.5, 200 ms |
| Maul after | -1.5, 0 ms | -1.5, 0 ms | -1.5, 0 ms | -1.5, 0 ms |
| Pulse before | -8.1, 175 ms | -6.2, 75 ms | -7.3, 88 ms | -5.6, 100 ms |
| Pulse after | -0.6, 0 ms | -3.1, 12 ms | -6.0, 50 ms | -6.4, 50 ms |
| Mender before | -6.7, 112 ms | -7.6, 575 ms | -6.4, 375 ms | -6.8, 150 ms |
| Mender after | -2.8, 13 ms | -5.4, 250 ms | -5.8, 162 ms | -6.1, 100 ms |

The stride is made up and crosses her legs more than a strafe clip would. Treat these as a comparison, not as what the game shows.

## Left over

- Whirlwind pressed straight after a swing under Overdrive: up to 6 cm into the right thigh for about 25 ms.
- Mender strafing and running back: the foot of the staff can meet her shin or foot, up to 6 cm. Pulse the same, for a shorter time. Pulse running back is 0.8 cm deeper than before for half as long, and the right hand is once 1.9 cm off the shaft.
- PulseLob brushes the right calf by 3 cm for 12 ms.
- The right wrist bends 68 degrees as MaulSmash lands. The right forearm twists 127 degrees in Cleave's backswing. In the recovery of MaulSmash and Leap the top hand grips about 8 cm lower on the shaft than the tables ask, because the arm is straight.
- Bow to maul or staff with the bow raised: one small step of the left elbow in the first frame.

## Not checked

Nothing was compiled or run in the engine. Open: compile, the real idle, run and strafe clips, network travel of Leap, slopes and stairs, kneeling, other builds, mantle, drape and armour. Spear and bow on their own use no changed code apart from the shared rewrite of the swap lines.

## Look at first in game

1. MaulSwing three times, then Cleave. The return goes up and over her shoulder and never through her waist.
2. Breaker Leap over the full distance, and again in Overdrive. The feet leave the ground almost at once and land with the blow, without a slide.
3. Overdrive, a swing, then Whirlwind at once. This is the worst case left.
4. Maul to bow and back, Mender to bow and back, standing and with the weapon raised. Then spear to bow, which should look as before.
5. Mender and Pulse while strafing both ways and running back, from the normal camera. Watch the foot of the staff against her shins.
6. Beam cut off by a dodge to each side.
