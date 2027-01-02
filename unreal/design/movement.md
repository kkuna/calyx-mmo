# Character movement and pose

How the Seeker walks, runs, leans and dodges. [Feet on uneven ground](footing.md) adds slopes, steps and the walk. The slide and the vault have [a note of its own](traversal-moves.md).

There are two ways she moves. With the [captured clips](#captured-clips) installed, a motion-captured actor supplies the whole body. Without them, Epic's template jog supplies the leg cycle and code shapes the rest. The log names the one in use (`Motion: ...`), and `calyx.Motion 0` switches to the older one. Dodge, foot locks, hands and weapon poses lie on top of both.

It lives in `CalyxAnim.{h,cpp}` and `CalyxMotion.{h,cpp}`. The Seeker and its mantle copy the driver's bones, so they inherit every change.

**Measuring foot slide.** Sample the bones after the pose is finished (for example `TG_PostUpdateWork`). In `TG_PrePhysics` you read last frame's bones under this frame's position, and a perfectly still foot appears to slide.

## Captured clips

363 clips from Epic's Game Animation Sample, plus the template's stance behind a raised weapon: standing and shifting weight, walk, run and sprint, starts, stops, pivots, corners, turns on the spot, jumps, falls and landings. They are not in Git. [How to get them](../../art/README.md#captured-movement).

- **Choosing.** One clip plays at a time. Ten times a second, and at once when a key changes, `UCalyxMotionSet::Search` compares every second frame of every suitable clip with the moment: where the feet are and how they move, how fast the hips go, and where the body will be and face in 0.2, 0.4 and 0.6 s. The closest frame plays next. The old swing dies away over about a tenth of a second instead of two clips being mixed.
- **Fitting.** The capsule reaches full speed in 0.15 s, which no actor does. So the clip plays at 0.8 to 1.35 times its rate, the steps stretch by 0.6 to 1.3, the legs turn up to 48 degrees under the chest, and the visible body may trail the capsule by up to 14 cm. The clips never move the capsule. Speeds and the dodge are what they were.
- **Standing.** When the view turns her, the feet stay until they are 40 degrees behind. Then a turning clip brings them round.
- **Turning round.** Near half a turn the body swings through the side that faces away from the camera. The side is chosen once, from both headings measured against the camera's (`UCalyxMovement::ComputeOrientToMovementRotation`). Until 2 January 2027 it was chosen anew every frame and changed as she passed the camera's heading. She then stuck there and ran backwards: every W to S, S+A and S+D.
- **Jumping.** A leap starts where the actor's own root rises, so the legs push off while the capsule is already on its way. In the air the feet may hang up to 40 cm below it. The capsule rises 117 cm and the hips 88 to 95. A landing with no key held takes a clip that ends at rest. With a key held it runs on. 40% of the landing crouch is given back.
- **Arms.** Running straight on belongs to the loops, because the ends of starts and turns each have arms of their own. The spear stays at the hip and the bow level at her side instead of pumping like an empty hand.
- **Lean.** Captured starts and landings bow up to 70 degrees, which reads badly from behind. Past 32 degrees (16 with a weapon up), 60% of the rest is given back.
- **Friends.** Every client chooses for itself from the replicated velocity, heading and wish. Nothing new is sent, and two players may see a different foot forward. The server never loads the clips.
- **Loading.** In the background from the first map on. Until they are there, the older movement plays.

`motion_import.py` corrects two things on the way. The engine's retargeter lengthened the path of the root by 3% and left the feet behind, 40 cm after two seconds of running. With that put right, the targets for the hands stayed on the longer path and pulled the arms up to 48 cm ahead of her, until the loop began again and they snapped back. So the arms now take their angles from the actor and have no targets. The import stops if a loop's hands do not end where they began.

| Measured by `check_stride.py` | Older movement | Captured clips |
| --- | --- | --- |
| Planted foot wanders, worst | 1.3 cm | 1.4 cm |
| Foot slides near the floor, worst | 0 cm | 5.3 cm, stopping after a dodge. 0 elsewhere |
| Chest half way round after the opposite key | 0.10 s | 0.15 s. The limit is 0.16 |
| Foot leaves its path in one frame, worst | 7.0 cm | 9.9 cm, from a strafe into a step back with the shield up |
| Chest from the way she runs, W then S | 6 degrees | 9 degrees. It was 164 |
| Steps on the spot after a standing jump | 0 | 1, at rest after 0.3 s. It was 6, for 1.7 s |
| Hips rise in a standing and a running jump, capsule 117 cm | 118 and 107 cm | 88 and 92 cm. It was 99 and 118 |
| Hand leaves its path in one frame of a sprint, worst | 2.9 cm | 2.8 cm. It was 19 to 25 |
| Posing one Seeker, middle and 95th percentile | 0.11 and 0.17 ms | 0.11 and 0.36 ms, the second when it looks for the next clip |
| Frame in town, Shipping at 2560 x 1440 | 9.25 to 9.27 ms | 9.27 to 9.33 ms |

Twenty Seekers therefore cost about 2.2 ms of processor time a frame, spread over the worker threads. That is worked out from one Seeker in the editor build, not measured with twenty.

On a friend's screen the planted feet wander 1.4 cm at most (`check_look_peers.py --moving`).

`check_stride.py --film` lays pictures of each movement side by side, and `--made` does either run with the older movement.

## Pose layers, in order

Points 1 and 2 describe the older movement. With the clips, the legs, arms and torso come from the actor, and only a third of the lean is added.

1. **Stride.** Step length and rate both follow speed. At 735 cm/s the stride is 1.12 times the jog's, at about 1.9 strides a second. There is no sprint clip, so the sprint is a stretched jog with forward lean, higher knees, shoulder counter-turn and a larger bent-elbow arm drive.
2. **Torso.** Hips lean first, the chest follows late and swings slightly past, and the arms trail both. Lean is kept in world space, so a fast turn does not smear it. Upper ribs twist more than the lower back.
3. **Dodge.** See below.
4. **Feet.** Locks, catch-up steps and a small hip drop when a planted leg would run out of length.
5. **Hands.** The front hand takes the spear shaft where it actually is, as far along as the arm reaches. The bowstring hand follows the held bow. Fingers close around the handle.
6. **Cloth.** `USeekerAppearanceComponent` gives the cloth's material two offsets that grow towards the hem. `Swing` trails every loose hem behind the run. `Cape` is for the shoulder cape alone, which is skinned to the upper arm: its hem follows the arm late and hangs lower the further the arm is raised. `check_stride.py --film` shows it from behind in `strip_jog_cape.png` and `strip_sprint_cape.png`. Rebuild only the material with `OUTFIT_CLOTH_ONLY=1` and `local_runtime.py outfit_import.py`.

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
