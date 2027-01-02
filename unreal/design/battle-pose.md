# Combat poses

The full spear and bow kit (docs/04 Part 3), drawn over the walk, jog, footing and dodge. Code: `CalyxBattlePose.h/.cpp` decides the pose, `CalyxAnim.cpp` puts it on the skeleton.

## How it works

- `FBattleLayer` runs once per weapon for every drawn character. It reads `FCalyxPoseInput` only, so other players get the same motion with no extra network data.
- A pose is 26 numbers: hips, chest, head, both palms, both elbows, and the directions of spear, shield and bow. The tables sit between `>>> keys` and `<<< keys`.
- Key times are phases: 0 press, 1 the blow lands, 2 recovery begins, 3 the action ends, 4 the follow-through is over. Seconds come from `CalyxWeapons::Get`, so retuning the weapon data retimes the animation.
- After an action ends the layer plays its own follow-through (0.35 to 0.6 s). A new action, or a new draw, takes over from wherever the body is. Dodge, swap and cancel drop an action in about 0.08 s, and a raised guard or drawn bow eases down over about 0.3 s.
- At weight 0 the layer changes nothing. `-CalyxPilot` sends no Action, Guard or bDrawing, so the motion probe keeps its old two-handed pose. The first use of any of them retires that grip for the character, because the left arm now carries a shield.

## Recorded clips

A weapon can play recorded motion instead of the drawn poses. We take it from Epic's free Paragon characters: the motion only, never the character, its materials, effects or sounds. `scripts/kit_import.py` retargets the clips and writes an index, `DA_Kit_<weapon>`, that says which clip plays for which action. Git ignores both, so a weapon without its kit keeps the poses below. Code: `CalyxKit.h/.cpp` loads and plays the clips, `SampleKit` in `CalyxAnim.cpp` lays them over the movement.

- **The server's timing rules.** Each action has a few keys: a phase (0 press, 1 the blow lands, 2 recovery begins, 3 the action ends, 4 the follow-through is over) and the second of the clip that belongs there. The clip is stretched or trimmed between them. Retuning a weapon retimes its clips.
- **Standing, the whole body comes from the clip.** On the move the legs keep running, and each part of the back is nearer to the clip than the one below.
- **Clips hand over without a cut.** A new clip starts from wherever the last one left the body (`CalyxInertia.h`).
- `calyx.Kits 0` shows the drawn poses. `check_fight.py <weapon>` photographs every attack and measures the hands, the feet and the aim. `check_look_peers.py --fighting` shows the same attacks from a friend's screen. Add `--made` for the same with the drawn poses.

| Weapon | Recorded from | Clips |
|---|---|---|
| Hunter Bow | Sparrow | Drawing follows the real draw. Arrow, Fire Arrow, Frost Shot, Tearblast Arrow and Volley each have a release of their own |
| Arc-Spear | Feng Mao | The three strikes of the combo and Arc Slam. Guard, Shock Lunge, Pulse Taunt and Aegis Dome keep the drawn poses: they are shield moves, and he carries no shield |
| Shock-Maul | Kwang, and Feng Mao's slam | The swing and its way back, Rending Cleave and its way back. Maul Smash and Breaker Leap borrow the slam. Charging, Whirlwind Surge and Overdrive keep the drawn poses |
| Pulse Staff | Gideon | Two casts that take turns for Pulse Bolt, and Blaze Bomb and Shock Tether with the same two. Pulse Lob and Cryo Nova have clips of their own. Loading the lob and Overload Beam keep the drawn poses |
| Mender's Staff | The Fey | Two casts that take turns for Mender Bolt. Purge Pulse and Hunter's Mark each use one of them. Verdant Circle and Revive Beacon share a clip that lifts the staff overhead. Heal Beam keeps the drawn pose |

**The bow.** Sparrow's bow sits differently in the hand, so the bow hand is turned until ours points exactly at the aim from the moment it is up, and the string hand is moved onto our string. She shoots Volley steeply into the air. Our arrows do not fly that steeply, so the bow is lifted 20 degrees at most. Raising the bow takes about 0.2 s. The shortest shot leaves 0.3 s after the press.

**The spear.** Feng Mao swings a glaive, so the combo is now three wide two-handed sweeps. Arc Slam comes straight over the head, and the blade stays in the ground ahead of her until she gets up. What the server hits has not changed. His hands slide along the shaft and change places, and his glaive is not as long as our spear. The import therefore writes down, 60 times a second, where his shaft points and how far along it each hand sits. The game lays our spear on that line and puts both hands back on it, shifted so that they stay on the shaft. The shield stays on the left forearm. An action without a clip fades to the drawn stance and back.

**The slam.** Feng Mao drops into it from high in the air and folds until his hips are at his heels. The import keeps the hips between 74 and 92 cm (`hips`) and solves the legs again so that the feet stay where they were. Where it lifts the hips it also straightens the back by 20 degrees (`upright`), so the blow does not read as a collapse. The shaft points lower by as much as the hands rise, and the face of the maul rests on the ground.

**The maul.** Kwang's upper hand on the great sword is his right one. Hers on the maul is the left. The import swaps left and right in his clips (`mirror`), so her hands need not change places before every blow. A swing starts from the side her weight is on, as with the drawn poses: `back` names the clip for the way back. `of` takes a clip from the character of another weapon.

**The pulse staff.** Gideon throws with bare hands. Our staff is in her right one and the left one stays free. Following his fist, the staff would lie across her as the bolt leaves. So `points` says where the head looks at each moment, and the hand turns to fit.

**The mender's staff.** The Fey floats, so her legs dangle. Only her upper body is used (`upper`), on the legs and hips of the drawn stance. She also leans further than anyone could who stands, so the import holds her back to about 22 degrees (`bend`). Her somersaults had to go, because without the flight they fold the Seeker double.

## Choosing clips from film

New clips are chosen by watching, before anything is built into the game. Get the listings under [Clips on trial](../../art/README.md#clips-on-trial), build the editor, then from `unreal`:

1. `python.exe scripts/trial_clips.py Mega Terra` retargets the sets named and measures each clip 60 times a second: the limbs against the recorded ones, the weapon in the right hand, the shield on the left, and the way she goes.
2. `python.exe scripts/trial_film.py all-Mega --sheet 0.1` films every clip of one set from her side, with contact sheets.
3. Describe a candidate in `scripts/trial_sets.py`: which clip, from which second to which, and when.
4. `python.exe scripts/trial_film.py a-mega-spear --sheet 0.1` films it. `reference` films what the game does today. The films go to `results/casting/spear`, 1280 x 720 at 60 pictures a second.

Every film has the same order, place, light and camera. Clips play at the speed they were recorded. Standing, the whole body comes from the clip. On the move her own legs run at the pace the game allows during an attack, and the upper body comes from the clip. Combat takes no part in a candidate, so the lightning, the pulse and the dome appear in the reference only.

**Spear and shield follow the recorded ones.** The spear points where the recorded weapon pointed, and the shield faces where the recorded shield faced. The game itself takes the back of her left hand as the shield's face, which turns Terra's guard to the sky. Building in a shield clip therefore needs the recorded direction too, as `CalyxTrial.cpp` has it.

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
