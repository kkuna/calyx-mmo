# Combat poses

The full spear and bow kit (docs/04 Part 3), drawn over the walk, jog, footing and dodge. Code: `CalyxBattlePose.h/.cpp` decides the pose, `CalyxAnim.cpp` puts it on the skeleton.

## How it works

- `FBattleLayer` runs once per weapon for every drawn character. It reads `FCalyxPoseInput` only, so other players get the same motion with no extra network data.
- A pose is 26 numbers: hips, chest, head, both palms, both elbows, and the directions of spear, shield and bow. The tables sit between `>>> keys` and `<<< keys`.
- Key times are phases: 0 press, 1 the blow lands, 2 recovery begins, 3 the action ends, 4 the follow-through is over. Seconds come from `CalyxWeapons::Get`, so retuning the weapon data retimes the animation.
- After an action ends the layer plays its own follow-through (0.35 to 0.6 s). A new action, or a new draw, takes over from wherever the body is. Dodge, swap and cancel drop an action in about 0.08 s, and a raised guard or drawn bow eases down over about 0.3 s.
- At weight 0 the layer changes nothing. `-CalyxPilot` sends no Action, Guard or bDrawing, so the motion probe keeps its old two-handed pose. The first use of any of them retires that grip for the character, because the left arm now carries a shield.

## Recorded clips

A weapon can play recorded motion instead of the drawn poses. We take it from [free listings on Fab](../../art/README.md#recorded-fighting): the motion only, never a character, its materials, effects or sounds. **The Hunter Bow and the Arc-Spear use it.** `scripts/kit_import.py` retargets the clips and writes an index, `DA_Kit_<weapon>`, that says which clip plays for which action. Git ignores both, so a weapon without its kit keeps the poses below. Code: `CalyxKit.h/.cpp` loads and plays the clips, `SampleKit` in `CalyxAnim.cpp` lays them over the movement.

- **The server's timing rules.** For the bow, each action has a few keys: a phase (0 press, 1 the blow lands, 2 recovery begins, 3 the action ends, 4 the follow-through is over) and the second of the clip that belongs there. The clip is stretched or trimmed between them. Retuning a weapon retimes its clips. The spear's clips play [as recorded](#the-spear).
- **Standing, the whole body comes from the clip.** On the move the legs keep running, and each part of the back is nearer to the clip than the one below.
- **Clips hand over without a cut.** A new clip starts from wherever the last one left the body (`CalyxInertia.h`).
- `calyx.Kits 0` shows the drawn poses. `check_fight.py <weapon>` photographs every attack and measures the hands, the feet and the aim. `check_look_peers.py --fighting` shows the same attacks from a friend's screen. Add `--made` for the same with the drawn poses.

| Weapon | Recorded from | Clips |
|---|---|---|
| Hunter Bow | Sparrow | Drawing follows the real draw. Arrow, Fire Arrow, Frost Shot, Tearblast Arrow and Volley each have a release of their own |
| Arc-Spear | Mega Spear Animation Pack | The three strikes of the combo and Arc Slam. Guard, Shock Lunge, Pulse Taunt and Aegis Dome keep the drawn poses |

**The bow.** Sparrow's bow sits differently in the hand, so the bow hand is turned until ours points exactly at the aim from the moment it is up, and the string hand is moved onto our string. She shoots Volley steeply into the air. Our arrows do not fly that steeply, so the bow is lifted 20 degrees at most. Raising the bow takes about 0.2 s. The shortest shot leaves 0.3 s after the press.

### The spear

The owner chose these clips from film on 2 January 2027. They play exactly as they were recorded: not stretched, not mirrored and not limited (`natural` in `kit_import.py`).

| Action | Clip | The blow in the clip | The server's blow |
|---|---|---|---|
| Thrust 1 | `A_1H_03_Jab_Mid` | 0.20 s | 0.20 s |
| Thrust 2 | `A_1H_03_Jab_High` | 0.20 s | 0.20 s |
| Thrust 3 | `A_1H_03_Thrust_Mid` | 0.30 s | 0.30 s |
| Arc Slam | `A_1H_04_Stab_Down` | 0.20 s | 0.20 s |

- **Nothing waits for the clip, and the clip waits for nothing.** When its movement is over before the action is, she settles into her stance. When the next press comes first, the next clip starts from wherever her body is.
- **Joins.** Underneath a recorded blow the drawn layer holds her stance. So a shield move after a blow, and a blow after a shield move, are the same join as any other (`FCalInertia`): half of the difference is gone after 0.06 s, after 0.045 s for the slam, and after 0.09 s on the way back.
- **Legs.** Standing, her hips and legs come from the clip, and a foot that the clip plants stays planted. On the move her own legs carry on, and the clip moves her from the hips up. Her legs are left out of the join, or the planted foot would slide.
- **Grip.** The spear lies in her right hand as the recorded one lay in his. The shield stays on the left forearm.
- **Looking up and down.** The combo goes along with 60 % of it. The slam goes into the ground.

**The turn on the root bone.** These clips keep the turn of the whole performer on the root: 88 degrees in the last thrust, 60 in the slam. The game's characters do not use the root, and without it the last thrust went almost straight to her right. `CalyxKits::Take` gives the turn to the hips instead. The root's step forward is left out, because the server moves her (`steps`).

**Pointing where she aims.** At the blow, the point of the spear has to be on the line she aims along. Standing, the whole clip is turned by one small angle, 2 to 5 degrees, which the import works out. On the move her hips are elsewhere, so the angle is worked out as she goes. `check_fight.py ArcSpear` measures it in the game at every blow, standing, strafing and advancing, and fails at more than 3 degrees.

### Retired clips

The owner played recorded clips for all five weapons on 2 January 2027 and kept only the bow's. Feng Mao's glaive for the spear, Kwang's sword for the maul, Gideon and The Fey for the staffs are still in `kit_import.py`, marked as retired. They had to be bent to fit: swapped left for right, kept off the ground, stretched. Choose new clips that fit as they are, [from film](#choosing-clips-from-film).

## Choosing clips from film

New clips are chosen by watching, before anything is built into the game. Get the listings under [Clips on trial](../../art/README.md#clips-on-trial), build the editor, then from `unreal`:

1. `python.exe scripts/trial_clips.py Mega Terra` retargets the sets named and measures each clip 60 times a second: the limbs against the recorded ones, the weapon in the right hand, the shield on the left, and the way she goes.
2. `python.exe scripts/trial_film.py all-Mega --sheet 0.1` films every clip of one set from her side, with contact sheets.
3. Describe a candidate in `scripts/trial_sets.py`: which clip, from which second to which, and when.
4. `python.exe scripts/trial_film.py a-mega-spear --sheet 0.1` films it. `built` films the clips as they are in the game, then the same moves against a Scrap Hound, from the side and from the player's own camera. `reference` films the drawn poses. The films go to `results/casting/spear`, 1280 x 720 at 60 pictures a second.

Every film has the same order, place, light and camera. Clips play at the speed they were recorded. Standing, the whole body comes from the clip. On the move her own legs run at the pace the game allows during an attack, and the upper body comes from the clip. Combat takes no part in a candidate, so the lightning, the pulse and the dome appear in `built` and `reference` only.

**Spear and shield follow the recorded ones.** The spear points where the recorded weapon pointed, and the shield faces where the recorded shield faced. The game itself takes the back of her left hand as the shield's face, which turns Terra's guard to the sky. Building in a shield clip therefore needs the recorded direction too, as `CalyxTrial.cpp` has it.

The first candidates were filmed without [the turn on the root bone](#the-spear), so their big thrusts go to the side. Films made now include it.

`python.exe scripts/trial_shield.py` makes one picture of the shield at several sizes, guarding and on the arm.

Move her with `ETeleportType::None` while a clip plays. A teleport in every frame wipes the motion the picture is built from, and she smears.

## The actions

These are the drawn poses, used where no recorded clip plays.

| Action | Body |
|---|---|
| Thrust 1 | Straight jab from behind the shield |
| Thrust 2 | From low at the hip, rising through the legs, chest tilting over |
| Thrust 3 | Coiled over the rear leg, then hips and back go in. The longest follow-through |
| Shock Lunge | Crouched behind the shield, which swings clear only for the blow |
| Pulse Taunt | Shaft across the shield, then chest open and both arms wide |
| Arc Slam | Spear upright overhead, chopped down with the weight. A small rebound |
| Aegis Dome | Butt to the ground, shield tipped over the head |
| Guard | Shield square to the view on the left forearm, spear low at the hip |
| Draw | Chest turns as the string comes back. Held to the jaw |
| Arrow / Fire / Frost / Tear / Volley | Bow rolls forward / flicks up / stays low and still / kicks the whole body back / leaned back and loosed high |

Legs belong to locomotion. Hip movement is added before the feet are solved, so planted feet stay planted, and drops to 45 % at full speed.

## Arms

- The spear may lie up to 35 degrees across the palm. Without that a straight arm would need a right angle at the wrist.
- Two-bone IK points bones but does not roll them. The upper arm and forearm are rolled so the elbow hinges properly, and the turn is shared with the twist bones.
- `USeekerArmoryComponent` reads the shield's face from the back of `hand_l` and its top from the thumb. The guard pose sets exactly those. Its bracket rides `lowerarm_twist_01_l`, which now follows the hand.

## Checked offline

A model of the Manny reference skeleton reads the same tables. It has no clips, skin or terrain, and nothing here has been seen in the engine.

- Every palm target in the tables is within reach. Looking 50 degrees up at full draw falls 1 cm short.
- The spear stays 17 cm or more from the spine and 30 cm from the middle of the head.
- Wrist bend peaks at 79 degrees, in the slam. The string forearm turns furthest in Volley, 164 degrees from the rest pose.
- Transitions were stepped at 30, 60 and 480 frames a second: combo, guard to thrust and back, tap shot, redraw, and actions cut by dodge or swap.

## Look at in the game

1. Volley and Tear from the right: skin at the string forearm and elbow.
2. Slam raise and full thrusts: the right wrist, and the fingers round the slanted shaft.
3. The thrust combo while strafing and while running backwards: feet and hips.
4. Guard while looking far up and down: shield against chest and chin.
5. Swap in the middle of a draw and of a guard: neither weapon should jump before it changes place at 0.17 s.
6. Dome on a slope: the butt is placed for level ground.
7. A second player's combo with network delay.
