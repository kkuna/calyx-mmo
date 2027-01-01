# The Sower

A skittish meadow machine from the bestiary in `docs/01`: spring legs, a ribbed seed drum, a copper reed comb, a shoulder plow. Everything here is appearance. Health, hits, AI and movement belong to the actor that owns it.

## Files

| File | What it does |
|---|---|
| `assets/sower/sower_model.ts`, `export_sower.ts` | The model, built from the Reedbinder's forge kit, written to `sower.bin` and `sower.json` |
| `scripts/sower_import.py`, `sower_shader.py` | Makes `/Game/Hunt/Sower`: 24 meshes, two materials, one texture |
| `Calyx/Source/Calyx/SowerMotion.h` | The pose. Plain arithmetic with no engine types |
| `Calyx/Source/Calyx/SowerVisualComponent.h/.cpp` | Puts the parts where the pose says |
| `scripts/sower_check.py`, `sower_preview.py` | Offline checks and pictures of the same motion code |

The surface shader is taken from `training_import.py` as text, so a change there reaches the Sower at its next import. `sower_shader.py` stops with a message if it can no longer find its place.

## Using it

Create `USowerVisualComponent` as a default subobject of an actor with a root component, its origin on the ground and +X ahead. Call `Present` once per client tick after the actor has moved.

- **The actor has to travel at `Speed`.** Feet are planted in the world, so a wrong speed shows as hurried or lazy steps, never as sliding. Interpolate the actor's position.
- **Gaits:** walk up to about 150 cm/s, trot from 270, bounds from 500. They blend in between.
- **`Paw01`** lowers the plow over the first third, then the right front hoof scrapes three times (from 0.20, 0.44 and 0.68).
- **`Charge01`** holds the plow down and brakes from 0.8 on. Without a plow neither stance shows.
- **`Hurt01`** makes it flinch as it rises past 0.15, so let it fall back between blows.
- **`Down01`** may be a step or a ramp. The fall takes about a second either way.
- **`BrokenMask`:** 1 is the plow, 2 is the fuel. A break plays only if an earlier call was without that bit.
- **A torn-off plow** lies in the grass for 14 seconds, then sinks. It belongs to the actor and disappears with it.

Terrain height comes from `ReachTraversal::SurfaceZ`. Where that is more than 20 to 45 cm from the actor, as on a bridge, the ground is taken as level with the actor.

## Hit volumes (cm, from the actor's origin)

| Part | Shape | Centre | Size |
|---|---|---|---|
| Plow, carried | box | 76, 0, 95 | half 34, 51, 40 |
| Plow, lowered | the same box, nose down 26 degrees | 62, 0, 60 | lowest edge 12 above the ground |
| Body | capsule along X | 0, 0, 118 | radius 36, half height 81 |
| Cartridge | capsule along X | -59, 0, 70 | radius 14, half height 24 |
| Head | sphere | 105, 0, 190 | radius 16 |

These are for an animal standing on level ground. The body also drops about 20 cm in front while the plow is down.

## Cost

About 63,500 triangles in 30 visible parts, Nanite for all but the smallest. One pose takes about 2 microseconds plus terrain lookups, measured outside Unreal. Beyond 50 m it is posed every second frame, beyond 90 m every fourth, and also every fourth when out of sight beyond 15 m. Falling seed is moved by its shader. There are no lights and no collision.

## Checking a change

From `game/`, then from `game/unreal`:

    node_modules/.bin/tsx unreal/assets/sower/export_sower.ts
    python scripts/sower_check.py
    & "C:/Program Files/Blender Foundation/Blender 5.3/blender.exe" -b --factory-startup --python-exit-code 1 --python scripts/sower_preview.py -- model poses walk trot bound paw slope death
    python scripts/local_runtime.py sower_import.py

The joints stand in both `sower_model.ts` and `SowerMotion.h`. The check compares them.
