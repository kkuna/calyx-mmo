# Lighting the workshop and western trails

The [light setup](../Calyx/Source/Calyx/ReachLighting.cpp) places local lights by hand. The earlier workshop notes draw on the route captures and log of 1 January 2027. Strengths below are estimates from the light settings.

## Workshop light

`BuildReachLighting(this)` adds two spot lights to the weaver's terrace, which lies in the shade of the left hillside. Nothing ticks and there is no fitting hook: the hunter must stand within 170 cm of the loom, and both lights cover that.

| Light | Stands for | At | Strength | Shadow |
| --- | --- | --- | --- | --- |
| `WeaverBounce` | sunlit rock and meadow through the open stair | (500, -2300, 540) | 1.7 | yes |
| `WeaverCloth` | daylight through the shade cloth | (150, -2890, 565) | 0.75 | no |

- Strength is on the sun's scale, where the sun is 7. About 0.9 reaches the face, so the terrace stays well below sunlight.
- The bounce comes from 32 degrees to one side of the fitting camera. Its path to the hunter was checked against the workshop meshes and clears the posts and hanging cloth.
- It casts shadows so the bench and spool keep their dark undersides. No tree or bush stands in either light.
- Falloff is even, not inverse square, so a hunter climbing the stair is not burnt out.
- Both fade out between 23 and 32 m.

To tune: change `Strength` of `WeaverBounce` first, in steps of 0.3.

## Western daylight

The [cart and lookout](west-reach.md) sit under pines. In the first captures the dark wood swallowed the pine marks, harness and Seeker's shoulders. Soft light from the trail brings those details back. Two shorter lights at West Depot pick out the shaded supply stacks and the awning by the fire. The rest of the valley keeps its exposure and sunlight.

The four western lights have no shadow maps, indirect lighting or fog contribution. They fade between 23 and 32 metres. Check the cart and ridge from the approach path and the depot from both the shift board and the broken span.

## The shadow queue warning

`[VSM] Non-Nanite Marking Job Queue overflow` comes from `VirtualShadowMapBuildPerPageDrawCommands.usf`. Each batch of 64 instances has 128 slots. An instance takes one slot for every shadow level where it covers more than 8 pages that need drawing. Wind redraws those pages every frame.

An offline model of the queue used the real tree layout at the logged positions. It gives the busiest batch. It reads low in absolute terms, so compare places with each other.

| Place | In the log | Now | Pines and bushes cached | Same, fast turn |
| --- | --- | --- | --- | --- |
| Gate | warned | 81 | 44 | 44 |
| Path to the gate | warned | 86 | 49 | 49 |
| Loom | warned | 100 | 50 | 50 |
| Meadow, creek, ford, terrace | quiet | 44 to 65 | 42 to 65 | 42 to 65 |

The excess is the pines and bushes on the left hillside. The fix is `EShadowCacheInvalidationBehavior::Rigid` on the `PineA`, `PineB` and `Bush` components: they still sway, but their shadows hold still and stay cached. Oaks keep moving shadows.

- Halving the sun's shadow resolution was tried in the model and did not help (loom 99).
- An instant 57 degree turn still reaches 77 at the loom for one frame, so a single warning on a camera cut is possible.
- Two compact offscreen runs each logged one overflow in the first six frames after fast travel from Pine Lookout to Sunreach Camp. Both trips and hand-ins completed. The shader processes excess work on the current thread. The cost of that frame is unmeasured. If it recurs during ordinary movement, set `r.Shadow.Virtual.NonNanite.NumPageAreaDiagSlots 8` to list the largest casters. The next step would be Nanite pines and bushes.
