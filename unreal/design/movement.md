# Character movement and pose

> **Trial notes.** These describe the first engine comparison. [Foot contact and turning](footing.md) describes the current pose solver.

All of it lives in `CalyxAnim.{h,cpp}`. Epic's jog clips supply the leg cycle, and code shapes the rest. The Seeker and its mantle copy the driver's bones, so they inherit every change.

**Status:** written and modelled offline. Not compiled or seen in Unreal yet.

## What was wrong in reversals

Measured in `.artifacts/PCTrial/results/final-1`:

| Evidence | Cause | Change |
|---|---|---|
| A planted ball of the foot circles while the body turns 760°/s | The lock held the ankle and let the foot turn with the body | Lock the ball and the foot's heading. Past 50° the foot swivels on its ball |
| Both feet jump in one frame at 1.580 s and 2.030 s, up to 1,665 cm/s, and land at height 0 | Most likely the clip blend: pairwise shortest-path blending depends on clip order, so a bone can flip sides | Sum all clips on the reference pose's side |
| Forward and backward clips mix while the body is still turning | Travel direction swings past 90° | Without aim, legs stay within 50° of forward |
| No foot is down for about 0.17 s while braking (model) | The stride clock ignores the reversal | Bring the next foot down at once, hold it through the turn, then step off |

### The old slide numbers are partly an artefact

`CalyxPilot` samples in `TG_PrePhysics`. It reads last frame's bones under this frame's transform, so even a perfectly still foot appears to slide by the change in velocity, up to about 75 cm/s while accelerating, plus the turn. Undoing that on `final-1` moves the planted p95 in own-view reversals from 473 to 314 cm/s. The median hardly changes (72 to 65), so the skating was real.

**Before comparing new numbers, sample after the pose is finished** (for example `TG_PostUpdateWork`). Otherwise the new lock will still look as if it slides.

### Modelled result

The foot logic was run offline on the recorded body path, with one forward clip read back from telemetry. Planted-foot slide, p95 in cm/s:

| Run | Old logic | New logic |
|---|---:|---:|
| `final-1`, 0.45 s reversals, own view | 180 | 0 |
| `final-1`, 0.2 s reversals, own view | 180 | 0 |
| `final-1`, 0.45 s reversals, remote view | 354 | 0 |
| `lag-2` (60 ms each way, 1% loss), remote view | 354 | 67 |

The `lag-2` row was run with a slightly looser hip-drop limit than the shipped one. The model simplifies the ankle and sideways clips, so treat this as a check of the logic, not a measurement of the game.

## Pose layers, in order

1. **Stride.** Step length and rate both follow speed. At 735 cm/s the stride is 1.12 times the jog's, at about 1.9 strides a second. There is no sprint clip, so the sprint is a stretched jog with forward lean, higher knees, shoulder counter-turn and a larger bent-elbow arm drive.
2. **Torso.** Hips lean first, the chest follows late and swings slightly past, and the arms trail both. Lean is kept in world space, so a fast turn does not smear it. Upper ribs twist more than the lower back.
3. **Dodge.** See below.
4. **Feet.** Locks, catch-up steps and a small hip drop when a planted leg would run out of length.
5. **Hands.** The front hand takes the spear shaft where it actually is, as far along as the arm reaches. The bowstring hand follows the held bow. Fingers close around the handle.

## Dodge (0.43 s)

| Time | Pose |
|---|---|
| 0 to 0.07 s | Crouch, lean into the burst, push off a planted foot |
| 0.07 to 0.26 s | Both feet free. The near foot reaches, the other trails on its toes, free arm out |
| 0.28 s | Leading foot lands, with the stride clock already at that step |
| 0.28 s onward | Sit back against the landing, rise, run on |

Direction comes from real velocity, with the wish as the first guess, relative to where the body faces. Sideways while aiming gives a sidestep. Without aim the body turns into the burst, so it becomes a low dash. Springs drive every part, so cancelling or repeating a dodge does not snap.

## Inputs and switches

- Reads `DodgeTime` (-1 when idle) and `bSprinting` from `FCalyxPoseInput`. Velocity, heading and falling are read from the character when the pose starts, so they match the mesh transform.
- `calyx.FootLock`, `calyx.Torso` and `calyx.Grip` switch layers off for comparison.
- `FCalyxPoseReport` is unchanged.

## Check in game

- Finger closure and thumb on the Seeker's gloves. If a finger bends the wrong way, set `calyx.Grip 0`.
- Free arm against the satchel and mantle in sprint and dodge.
- Hips during repeated 0.2 s reversals: a planted leg may pull them down by up to 16 cm.
- [Terrain contact](footing.md) uses the actual slopes. Check both the workshop stair heights and the ford, especially while jogging downhill.
