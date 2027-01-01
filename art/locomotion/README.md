# Seeker walking and running

Source for `apps/client/src/entities/seeker/motion/gaits.ts`: gait tables measured from people walking and running, in the Seeker's proportions.

| File | Purpose |
| --- | --- |
| `fetch.mjs` | Downloads the 15 captures used, pinned to one commit and checked by SHA-256 |
| `bvh.mjs` | Reads BVH, solves the skeleton and finds when each foot is planted |
| `convert.mjs` | Averages the strides, retargets them and writes the tables |

## Rebuild

Needs Node 22 only. Run from the repository root:

```powershell
node art/locomotion/fetch.mjs
node art/locomotion/convert.mjs
```

The captures go to `.artifacts/locomotion/cmu/bvh`, which Git ignores. The output is the same on every run.

## Direction changes in play

The [braking step](../../apps/client/src/entities/seeker/motion/momentum.ts) lets a planted foot take the weight before the other foot pushes in the new direction. The head and shoulders can start turning while the hips catch up. The gait restores shoulder and arm motion lost when averaging takes. These adjustments belong to the animation layer, so the network controller can change direction immediately.

The combat rig uses `pose.yaw + animator.lag` for the visible heading. The camera and hit tests still follow the player's aim. Check repeated A/D changes both empty-handed and with a bow drawn, then a roll with the chin clear of the scarf. Run [the reversal tests](../../apps/client/test/locomotion-reversal.test.ts) when changing the captures, joint placement or hand poses.

## Source and credit

The data used in this project was obtained from [mocap.cs.cmu.edu](https://mocap.cs.cmu.edu/). The database was created with funding from NSF EIA-0196217. It is free to use in research and commercial projects. Keep this credit with the tables.

The files are Bruce Hahne's 2010 BVH conversion of the original ASF/AMC captures, from the [una-dinosauria/cmu-mocap](https://github.com/una-dinosauria/cmu-mocap) mirror. It adds a T-pose as the first frame, which is skipped here, and leaves the captured frames unchanged.

| Gait | Captures | Measured |
| --- | --- | --- |
| walk | 16_47, 16_58 | 1.32 m/s |
| stride | 16_21, 16_22 | 1.69 m/s |
| jog | 16_35, 16_36; arms also 35_17, 09_05 | 2.79 m/s |
| run | 16_45, 16_46; arms also 09_01, 09_06, 35_24 | 4.15 m/s |
| sprint | 127_07, 127_08 | 4.49 m/s, carried on to 8 m/s |

## What is measured and what is not

Right strides are mirrored and averaged with left ones. Touchdowns are moved to exactly half a cycle apart. Trunk, arm and foot curves otherwise follow the captures, with these deliberate changes:

- **Sprint.** None of the running captures checked passes 4.9 m/s at a true 120 fps. The sprint keeps the shape of the fastest runs, but its cadence, contact time, reach, lean, hip height, foot lift and knee drive are set by hand in `stretch`.
- **Walking hips.** The rise over the planted leg is scaled by 1.5, because these skeletons read a straight knee as bent.
- **In the game.** Elbows sit wider to clear the armour, and the left arm swings less at a sprint so the mantle stays down.

Check the frame rate before adding a capture. The conversion marks everything as 120 fps, but subjects 75, 139, 141 and 143 appear to be 60 fps: bodies in flight fall at roughly the wrong rate, and the cadence is not human.
