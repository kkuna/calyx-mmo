# Feet on uneven ground, and the walk

Extends the pose in [movement.md](movement.md). Code: `CalyxFooting.{h,cpp}` finds the ground and reads the walk clips, `CalyxAnim.{h,cpp}` uses both.

**Status:** footing, walk and eased turns run in Unreal (`results/stride-20270101-062746`). Clearance by height and planting on a stop were added after that run and still need a build and a new stride check.

## Footing

1. **Trace.** Before each pose, on the game thread, each moving foot gets one vertical line trace, plus one ahead of it while it swings. A planted foot is traced once and then keeps its answer, so a hunter standing still costs nothing. At most four traces per visible hunter per frame.
2. **Height.** Each foot rises or falls to its own surface. Slopes are followed exactly. Only the jump at a step is eased, in about a tenth of a second. A swinging foot lifts before it reaches a riser.
3. **Hips.** They settle between the feet, nearer the lower one. When the capsule pops onto a step, the hips stay where they were and then follow.
4. **Sole and body.** The planted sole lies on the slope. The body leans into a climb and slightly back on a descent, and steps get shorter.

Limits:

- **Level ground:** the added height, tilt and hip offsets are exactly 0. The jog, sprint, dodge and reversals keep their timing there.
- **Edges:** feet reach 58 cm down while moving and 36 cm when standing. Beyond that, or on anything too steep to stand on, the foot stays level with the body. In the air nothing is traced.
- **What counts as ground:** static objects that block hunters. Creatures, players, camera blockers and stones marked as not steppable are ignored.
- **Cost:** full effect to 18 m from the camera, none past 24 m. No traces on servers, without a renderer, or for hunters not drawn recently.

### Workshop stair

Its collision is a smooth incline, so a trace cannot see the treads. Tag the incline with `CalyxFooting::TreadTag()` and the tread heights are worked out from it. Without the tag, feet follow the incline and miss the drawn treads by up to 15 cm. The ford, relay and aqueduct steps are real boxes and need nothing.

## Walk

The 16 template walk clips (8 unarmed, 8 with a weapon up) share the jog's stride clock.

- **When:** a speed that settles between 40 and 280 cm/s for 0.08 s. It ends above 330 cm/s, in a sprint or in a dodge. Jog starts, stops and reversals pass through too quickly to trigger it. Other players need no extra data.
- **Foot timing:** measured from the clips once, at the first spawn. A clip that cannot be measured is logged, and that direction keeps the slowed jog.
- **Planting:** a walking foot stays down for up to 46% of the stride, against 26% in a jog.

## Turns and reversals

`results/stride-20270101-061204` showed where the jerks in quick A/D came from. Three things changed at full speed between two frames: the capsule's turn (760 degrees a second, either way), the stride rate (0.6 to 4 strides a second) and the blend between clip directions.

- **Heading.** The visible body follows the capsule on a spring, and the root bone makes up the difference. The capsule, movement, hits and network traffic are untouched, and other players get the same easing from the yaw they already receive. The offset fades out while aiming, guarding or striking, so weapons point where the capsule points.
- **Shuffle.** Two reversals within 0.32 s slow that spring and shorten the chest's lead. The body then stays nearer the camera's direction and the feet do the work. A single about-turn is not slowed.
- **Stride.** Stride rate, clip direction, walk-to-jog and start-to-move all ease in. The next foot in a reversal comes down at 2.8 strides a second instead of 4.
- **Clearance.** A travelling foot stays above a height that follows its speed, 5 cm from 240 cm/s up. Mixed clips hang up to about 15 cm lower than the average of the two, and can drop there within a frame. The first version added up to 4 cm to the clip and came too late for that.
- **Stopping.** Without input and below 320 cm/s, a foot that is down stays down where it is. The feet then step under the body one at a time. Before, the blend to standing dragged both along the ground.
- **Guard.** The shoulders swing 5 degrees with the steps behind a raised shield. They were still before.

Worst single-frame jumps and skids. *Before* is run 061204 and *eased* is run 062746, both measured in the game. *Next* is the model of the changes above and has not been run.

| Movement | Foot jump (cm): before, eased | Chest jump (degrees): before, eased | Head jump (cm): before, eased | Skid (cm): before, eased, next |
|---|---:|---:|---:|---:|
| A/D every 0.2 s | 16.7, 6.9 | 13.5, 4.8 | 4.6, 2.6 | 0, 10.1, 0 |
| A/D every 0.45 s | 10.0, 6.9 | 6.8, 3.5 | 2.0, 1.6 | 4.2, 3.6, 0 |
| Stop after A/D | 2.6, 2.8 | 6.8, 2.6 | 1.1, 1.1 | 7.3, 16.7, 0 |
| Guarded strafe | 8.9, 5.6 | 3.9, 2.2 | 2.3, 0.9 | 95.1, 32.7, 0 |
| Walk | 6.5, 2.7 | 5.6, 2.0 | 1.3, 0.7 | 48.2, 0, 0 |
| Sprint | 4.8, 6.2 | 4.3, 1.9 | 1.2, 1.1 | 0, 8.3, 0 |
| Stop after a jog | 3.0, 3.2 | 6.0, 2.3 | 1.2, 0.7 | 28.4, 25.4, 0 |

After the opposite key the chest is half way round in 0.10 s, against 0.07 s before. `check_stride.py` fails above 0.16 s. The model now includes the dip of mixed clips, fitted to both runs, and reproduces most of the skids of run 062746. It is weak on dodges and on leaving the guard.

## Switches

`calyx.Heading` 0 turns the eased heading off. `calyx.Footing` 0 off, 1 on, 2 also draws the traces. `calyx.Walk` 0 or 1.

## Offline model

Synthetic gait over simple side profiles, 60 frames a second. It checks the height and hip logic, not the look.

| Case | Planted foot error, p95 | Swinging foot below the surface, worst |
|---|---:|---:|
| Level, walk and jog | 0 cm | 0 cm |
| 24 degree slope, walk and jog, up and down | 0.3 cm or less | 0 cm |
| 27 cm block steps, walk up and down | 0 cm | 5 cm |
| 27 cm block steps, jog up | 0.3 cm | 17 cm, for a frame or two at a riser |
| Workshop stair with the tag, walk | 0.1 cm | 1 cm |
| Workshop stair with the tag, jog | 0.3 cm | 23 cm, at a riser |

In the model the hips still moved up to 13 cm in one frame when jogging up block steps, against 27 cm for the capsule.

## Check in game

- Toes clipping risers when jogging up stairs. If it shows, raise the look-ahead in `UpdateRise` (0.1 s, 52 cm).
- Knees when jogging down stairs. The model often ran out of leg length there, so feet may hang a little short.
- Hips on the relay stair at a jog.
- Walk start and stop, and the change from jog to walk.
