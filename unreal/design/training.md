# The training automaton

The practice machine at the hunting ground, as rigid parts moved in code. The design comes from the paused [browser build](../../README.md#threejs-reference). `apps/client/src/world/training/model.ts` still sculpts it, so nothing was redesigned: a straw archery boss lashed over an old machine's hip and winch, with a husk crown round the lamp that marks its weakpoint. All of it is original project work.

## Calls

```cpp
#include "TrainingVisualComponent.h"

// constructor of a stationary actor. It needs a root scene component.
Visual = CreateDefaultSubobject<UTrainingVisualComponent>(TEXT("Visual"));

// every client tick
Visual->Present(Charge01, PulseAge, Down01, HitAge, bExposed);
```

The actor's origin is ground level, +X is the front and Z is up. Place it at `ReachTraversal::SurfaceZ`.

| Input | What shows |
| --- | --- |
| `Charge01` | 0 at rest, then 0 to 1 over `WindupSeconds`. The levers ratchet up, hold, and drop over the last 150 ms. The lamp reddens and flickers. The telegraph is there from the first frame above 0 and fills outwards to the rim at 1. |
| `PulseAge` | Seconds since the strike, negative for none. The stones hit the ground and a wave runs out to the same radius in 0.42 s. |
| `Down01` | 1 is dead: slumped, lamp out, telegraph gone. Bring it from 1 to 0 over the last `WakeSeconds` before the respawn and it winds itself upright. |
| `HitAge` | Seconds since the last hit, negative for none. The trunk rocks on its spring, the crown rattles and the surface flashes. |
| `bExposed` | Crown flung wide and lamp brighter. |

`AimHit(WorldTravel, bCrown, Power)` is optional. Call it before the `Present` that first carries the hit. Without it the body is pushed straight back.

- **Ages.** Keep sending them as they grow. A new event counts when it starts more than 80 ms after the last one, so corrections to the server clock do not replay it. An event first seen more than 0.5 s late is ignored.
- **Order.** Drop `Charge01` to 0 in the same update that starts `PulseAge`.
- **No rules.** There are no colliders and no replication, and nothing here decides a hit.

## Sizes, in cm from the actor's origin

They are constants in `TrainingAutomaton`, taken from `packages/shared/src/combat/training.ts`.

| | |
| --- | --- |
| `BodyCentre`, `BodyRadius` | (0, 0, 116), 52. A disc facing +X, from X -4 to 34. |
| `PadMin`, `PadMax` | (-30, -38, 64) to (28, 38, 166). The body behind the disc. |
| `CrownCentre`, `CrownRadius` | (0, 0, 193), 24.5. Test it before the body. |
| `PostRadius`, `PostTop` | 26, 92. The upright cylinder that players bump into. |
| `TelegraphRadius`, `TelegraphHeight` | 370 horizontally, 240 up or down |

The levers reach about 125 to either side at rest, and the feet stand 66 from the post. Keep other props 4 m away so that the telegraph stays clear.

## The telegraph

One flat disc, lifted onto the terrain in its shader by a 48 x 48 height map. The map is filled from `ReachTraversal::SurfaceZ` once, and again only if the actor moves. The outer rim is exactly 370 cm from the post and rises 30 cm, so it reads through knee-high grass. Barbs inside the rim point outwards, so the way out does not depend on seeing red. Each foot also follows the ground.

## Cost

- 28 parts, 51,504 triangles, one material. Parts over 300 triangles use Nanite.
- Each frame solves one small rig and moves 24 parts, with no allocation. Beyond 45 m it moves them every fourth frame.
- One small light without shadows. The disc is drawn only while there is something to show.
- A dedicated server or `-nullrhi` client returns from every call before it loads anything.

## Rebuilding

From `game/`, then from `game/unreal`:

1. `node_modules/.bin/tsx unreal/assets/training/export_training.ts` writes the meshes, the wear texture and a recorded round. 1 second.
2. `python scripts/training_check.py` compares sizes and motion with the browser version, runs the importer against a stand-in editor and compiles the C++ for syntax. 4 seconds.
3. `python scripts/local_runtime.py training_import.py` creates `/Game/Hunt/Training`.
4. `scripts/training_preview.py` in Blender draws nine views with the real shader text to `assets/training/preview`. 9 seconds.

To tune brightness, change the two `Glow` dials in `training_import.py` and import again: 1.0 on the body, 2.4 on the telegraph.

## Differences from the browser version

- No frost, scorching, sparks, flying straw or stuck arrows. Skill effects are drawn by [CalyxBattleFx](battlefx.md) instead.
- The bolt on each crown petal sat a centimetre off the husk. The exporter seats it.
- The crown has a small real light in place of the glow sprite.
