# Combat poses

The full spear and bow kit (docs/04 Part 3), drawn over the walk, jog, footing and dodge. Code: `CalyxBattlePose.h/.cpp` decides the pose, `CalyxAnim.cpp` puts it on the skeleton.

## How it works

- `FBattleLayer` runs once per weapon for every drawn character. It reads `FCalyxPoseInput` only, so other players get the same motion with no extra network data.
- A pose is 26 numbers: hips, chest, head, both palms, both elbows, and the directions of spear, shield and bow. The tables sit between `>>> keys` and `<<< keys`.
- Key times are phases: 0 press, 1 the blow lands, 2 recovery begins, 3 the action ends, 4 the follow-through is over. Seconds come from `CalyxWeapons::Get`, so retuning the weapon data retimes the animation.
- After an action ends the layer plays its own follow-through (0.35 to 0.6 s). A new action, or a new draw, takes over from wherever the body is. Dodge, swap and cancel drop an action in about 0.08 s, and a raised guard or drawn bow eases down over about 0.3 s.
- At weight 0 the layer changes nothing. `-CalyxPilot` sends no Action, Guard or bDrawing, so the motion probe keeps its old two-handed pose. The first use of any of them retires that grip for the character, because the left arm now carries a shield.

## The actions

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
