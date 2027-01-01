# Making and reusing Calyx models

Check the closest existing design before using credits. A different hood, a cracked plate or a machine with a second spool can usually be built locally. Keep the part that already works and change the part a player will notice.

| Building | Start here | What to preserve |
| --- | --- | --- |
| Helmets, guards and carried weapons | [Seeker fitting guide](fit/README.md), [Seeker rig](../apps/client/src/entities/seeker/skeleton.ts) and [workshop pieces](../apps/client/src/entities/seeker/finery.ts) | Head, forearm and pack anchors. Check the bow, hair and shoulder clearance in a roll. |
| Walking and running gaits | [Seeker locomotion guide](locomotion/README.md) | Measured stride curves and foot-plant timing retargeted from CMU mocap captures. |
| A new machine | [Reedbinder model](../apps/client/src/entities/reedbinder/model.ts), [joints](../apps/client/src/entities/reedbinder/rig.ts) and [behaviour](../apps/client/src/entities/reedbinder/behaviour.ts) | A recognizable job and enough space for the mechanism to travel. Put pivots on real bearings. |
| Timber, cloth, rope and metal | [Blender workshop kit](waystation/README.md) | Reuse the material sheets and building tools. Derive solid supports and camera collision from the same measurements as the visible model. |
| Faces and surface detail | [First Seeker sculpt](seeker/README.md) | Measure eye spacing, lid travel, neck seam and hair clearance. Keep fine relief in maps. |

## When the design needs Tripo

Generate **one complete model in one job**. Show the whole design in a neutral, well-separated pose. For a hunter, include the boots, hands and all worn layers. For a machine, show its working mechanism, feet and tail. Keep a local copy of the intact result as the scale and material reference.

Make cuts on a working copy in Blender. Fill hidden surfaces under an outfit. Split rigid plates, tools and equipment at their real joints and straps. Reuse the same base for the next variation. A broken spool, for example, needs a local cut, an exposed socket and a changed animation. It can keep the surrounding machine.

## What the first model taught us

The first Seeker head was a repair to an existing rig. Its original export had **4,468,926 triangles** and occupied **116.75 MB**. Meshopt brought the file to **29.86 MB** while keeping all 4,468,926 triangles. Check the triangle count as well as the download size before bringing any reference into the game.

- Keep enough geometry around the eyelids, lips, ears and hairline for a clean silhouette. Reduce hidden surfaces more aggressively. Bake fine relief from the dense surface onto the game mesh.
- Align the fitted eye centres with the skeleton. Move the eyes and the surrounding lids separately, then inspect an open eye and a full blink from the front and side.
- Fit clothing in the game's bind pose. The Seeker uses metres, Y up, facing −Z. Read joint positions from `bindPosition` in the rig. Drawing a part on the body and removing its visual must leave the same collider.
- Check the back view too. A shape that reads well in a portrait may hide a weapon, clip the knot of hair or obscure the next foothold.

## Record useful measurements

Run this local report on a source and on its game export. It reads GLB metadata and makes no network requests.

```sh
node art/inspect.mjs apps/client/public/models/waystation.glb
```

For the next design, put a short note beside its source. Include the silhouette and job, key dimensions and axes, joint clearance, material choices, topology or baking fixes, sizes before and after, reusable files and how to rebuild. Keep raw generation outputs and job records in the ignored `.artifacts/` directory. Record settings and cost in the notes without credentials or signed URLs.
