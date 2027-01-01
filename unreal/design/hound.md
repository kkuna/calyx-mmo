# Scrap-Hound: model and motion

A nose-heavy wreck scavenger on four hinged legs, with shear jaws worked by one exposed orange spring.

## Using it

Attach `UScrapHoundVisualComponent` at floor level (+X nose, +Z up) and call `UpdatePose` every frame on every machine. It creates its parts on first use, has no collision, does not replicate and does nothing on a dedicated server.

| Input | What shows |
| --- | --- |
| `SpeedCmPerSec` | Cadence. A walk closes up into a trot towards 420. Feet stay planted in the world, so the actor has to really move. |
| `Windup01` | Body sinks back, back plate lifts, eyes turn amber. Jaws ratchet at **0.18** and **0.46**. Broken: one weak click at 0.46. |
| `Swipe01` | The whole attack from 0 to 1. Jaws snap at **0.24** and **0.72**. Broken: one short swipe at **0.45**. Line damage up with these. |
| `Stun01`, `Death01` | Hold at 1 while the state lasts. Death lasts as long as the caller takes to go from 0 to 1. About 1.6 s looks right. |
| `bBroken` | The spring flies off, a snapped stub stays in the brow and the jaw hangs crooked. |
| `PlayHit(bWeakSpot)` | Recoil and sparks, on each machine that sees the hit. |

At rest the torso centre is (-9, 0, 97) and the jaw spring (112, 0, 92). The model is 306 cm long, 122 cm wide and 140 cm high. The spring travels about 50 cm to either side during a full swipe. `GetJawSpringLocation()` follows it on clients and returns the rest position on a server.

Feet assume a flat floor at the component's height.

## Shock cell

A copper coil round a cyan rod, lying across the pelvis just below the tail, so its windings face a player standing behind. Painted end caps, contact plates, fins and leads tie it to the rest of the machine. It follows the body and adds no light source.

- At rest its centre is (-90, 0, 93) in actor space and a 20 cm sphere holds all of it. The torso box ends at X -84, so the sphere stands clear behind it.
- It sinks up to 11 cm at a run and 7 cm in a stun. An attack carries it from 25 cm back to 40 cm forward. `GetShockCellLocation()` follows it on clients and returns the rest position on a server.
- `UpdatePose` lights it. It brightens through the windup, blinks on `PlayHit`, arcs while `Stun01` is up and goes dark on death. The stun sparks now leave from here.

The rod's glow is the only new material. Everything else uses the hound's own, and the end caps are a tail sleeve with its original texture. 17,000 triangles, Nanite.

To rebuild, from `unreal`:

1. `PY scripts/cell_build.py` writes `assets/hound/cell`.
2. `python scripts/cell_check.py` checks the fit in every pose, the import script and the C++ offline.
3. `python scripts/local_runtime.py cell_import.py` creates `/Game/Hunt/Hound/Cell`. Run it after `hound_import.py`.

`scripts/cell_view.py` draws it on the posed hound in Blender.

## Rebuilding

Run from `unreal`. `PY` is Blender's bundled Python, which has numpy.

1. `node assets/hound/decode.mjs assets/hound/source/hound_meshopt.glb assets/hound/source/hound.glb`
2. `PY scripts/hound_build.py` cuts, mirrors, thins and adds the mechanics. Output goes to `assets/hound/export`.
3. `PY scripts/hound_check.py --write-pivots` updates the pivot table, then compiles and measures the rig offline.
4. `scripts/hound_import.py` inside the editor creates `/Game/Hunt/Hound`. Set `CALYX_HOUND_REPAIR=1`, or a list such as `Body,Head`, to rebuild only those meshes with the saved materials.

`scripts/hound_sketch.py` draws nine poses on the CPU. `scripts/hound_view.py` renders a mesh in Blender. Git ignores `assets/`, so keep the source GLB and the two `.mjs` tools there backed up.

## How it was made

- One complete Tripo Studio model, original text prompt, HD v3.5 with detailed geometry and 4K PBR. Estimated at 75 credits from the published rules. The actual charge was not reported. The source has 1,824,200 triangles.
- Scale is 305 cm per source unit, turned 1.95 degrees to straighten the spine.
- Bearing centres came from circle voting on the mesh, and the cuts follow those bearings. Hinges turn on hardware that was already modelled.
- The front right and rear left legs cut cleanly, so both were mirrored. This also removed a 17 cm stagger between the rear hips.
- The neck was too short and high for a low-slung head. The new one has a rubber gaiter, two armour sleeves borrowed from the tail, copper cables and a pair of rams.
- Also built locally: the spring and its stub, axles, bearing cores, deck and ribs under the back plate, eye lenses and sparks.
- The result is 460,239 triangles in 26 meshes. Larger ones use Nanite. Thinning keeps original vertices, so the source normal map still fits.
