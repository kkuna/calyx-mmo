# What to look for when playing the Emerald Reach hunt

> **Trial notes.** These describe the first engine comparison. Use the [local checks](../README.md#local-checks) and [craft guide](../../docs/05-craft-visuals-and-game-feel.md) for the current build.

This is the Unreal playtest companion to the [Calyx craft guide](../../docs/05-craft-visuals-and-game-feel.md). Compare the same camera positions at 1920 × 1080 with a keyboard and mouse. Keep the normal HUD and sound for the first run.

## First minute

| Try this | Watch or listen for | What that tests |
| --- | --- | --- |
| Start still, then pan across the arches and turn back toward the trees. | The broken span draws the eye past the Hound. The face, dark cloth and green sleeves stay distinct in shade. Leaves keep their color against the sun. | Atmospheric perspective, indirect light, color grading and highlight control |
| Run along the stone path, step into the grass, then quickly alternate A and D. | Feet plant under the body before it changes direction. The shoulders turn with the stride. Steps change with the surface without playing a constant beat. | Foot locking, weight transfer, animation blending and sound variation |
| Switch to the bow and aim at the marked coil while the Hound turns. | The reticle, moving target and damage response agree. The jaw and legs signal the lunge before it hurts. | Hitboxes, anticipation, contact timing and feedback |
| Dodge once, then tap dodge just before recovery ends. | An early tap should survive a brief recovery window. A press long before recovery ends should expire. | Input buffering. The project target is 180 ms. The first Unreal version tests a key on the frame it is pressed and can drop an early tap. |
| Break the coil and stay nearby. | The machine recoils, loses the second bite and reaches less far. The warning remains audible over a teammate firing. | Breakable parts, attack readability, spatial audio and competing sounds |
| Claim the mantle with F. Turn and toggle it in front of a friend. | Both players can see the shoulder plates appear and disappear independently. The bow clears the armor. The next Hound arrives with its spring intact. | Equipment fit, silhouettes and replicated state |

## How to judge a run

- Start with one hunter. Then bring other players into the same clearing and check sight lines, who is being targeted, and whether a warning is lost in the crowd.
- Record the slowest frames and position corrections. Run the performance pass without screenshots. Saving high-resolution frames interrupts the game during capture.
- Distinguish a shared local server with independent scripted connections from a group of people on different PCs. A localhost run cannot tell us what remote friends will feel.
- Keep depth of field and cloth simulation as artistic options. In combat the coil, the trail and the other hunters all need to stay readable. Judge a moving scarf against the collar and quiver before adding a simulation.

## Original references

[Kevin Ngo’s visual examples](https://x.com/kevin_t_ngo/status/2136180513711026574) give the team shared words for describing a frame. [Ziwen’s graphics and animation guide](https://x.com/ziwenxu_/status/2132028116604178724) connects lighting, materials, rigging and sound. [Ziwen’s game feel and multiplayer guide](https://x.com/ziwenxu_/status/2129076297951322265) connects player input, feedback, network delay and frame timing.
