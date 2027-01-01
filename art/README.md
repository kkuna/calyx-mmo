# Making and reusing Calyx models

Check the closest existing design before using credits. A different hood, a cracked plate or a machine with a second spool can usually be built locally. Keep the part that already works and change the part a player will notice.

| Building | Start here | What to preserve |
| --- | --- | --- |
| Worn pieces | [Seeker fitting](../unreal/design/fitting.md) and [wardrobe](../unreal/design/wardrobe.md) | Head, forearm and back anchors. Check hair, shoulders and the mantle in a roll. |
| Carried weapons | [Bow and quiver](../unreal/design/armory.md) and [maul and staves](../unreal/design/implements.md) | Keep the grip, striking point and mount on the back. Check both weapon slots. |
| Walking and running gaits | [Seeker locomotion guide](locomotion/README.md) | Measured stride curves and foot-plant timing retargeted from CMU mocap captures. |
| A new machine | [Reedbinder model](../apps/client/src/entities/reedbinder/model.ts), [joints](../apps/client/src/entities/reedbinder/rig.ts) and [behaviour](../apps/client/src/entities/reedbinder/behaviour.ts) | A recognizable job and enough space for the mechanism to travel. Put pivots on real bearings. |
| Timber, cloth, rope and metal | [Blender workshop kit](waystation/README.md) | Reuse the material sheets and building tools. Derive solid supports and camera collision from the same measurements as the visible model. |
| Faces and surface detail | [First Seeker sculpt](seeker/README.md) | Measure eye spacing, lid travel, neck seam and hair clearance. Keep fine relief in maps. |

## Ready-made character options

The current guest system uses [local variations of the Seeker](../apps/client/src/entities/seeker/identity.ts). It keeps one skeleton, one set of armor mounts and the same movements for everyone. The server-assigned guest name is a temporary way to choose a face, hairstyle and dyes. Save explicit choices with the character when accounts arrive.

Before making a new rig, compare these options at the loom and in a crowded clearing.

- [MPFB for Blender](https://static.makehumancommunity.org/mpfb.html) offers a way to make additional adult builds and faces. Check the [license for each pack](https://static.makehumancommunity.org/assets/assetpacks.html). The project labels Hair 01, Shoes 01 and Suits 02 as CC0. Some other packs require attribution. Check the shoulders, eyes, neck seam and guard fit after retargeting.
- [Quaternius Universal Base Characters](https://quaternius.itch.io/universal-base-characters) and the matching [modular fantasy outfits](https://quaternius.itch.io/modular-character-outfits-fantasy) give a consistent humanoid rig and a wardrobe of 62 parts. The creator lists the 12 face controls and 20 hairstyles in the Source edition. Trial the standard rig and one clothed outfit first. Compare its style against Calyx's worn leather, woven wraps and salvaged ceramic plates.

Neither pack is shipped with Calyx. Test a sprint, a hard turn, a blink, a roll, a bow draw and a gear change before committing to a new base. Record sources, permissions and attribution with any imported files.

## Free Fab assets

Check free options before commissioning common scenery, tools or weapons. Reserve custom work for pieces that give a Seeker or machine its identity. When a stock body fits, keep the working skeleton and fit locally.

The following are candidates, checked against Epic’s Fab catalogue on 1 January 2027. “Free” in a search can mean a single license tier. Verify the tier, price and format again before each acquisition.

| Candidate | Where it could save work | What Epic offered in Unreal 5.9 |
| --- | --- | --- |
| [Free Medieval Environment Props Collection](https://www.fab.com/listings/e1ca7a68-3914-4756-aa15-b7133167b45c) by Adman | Pick a few barrels, sacks or lanterns for the road and smithy. Keep the moving cart’s existing gameplay code. | FBX. Personal and Professional both free. |
| [Free Shrubs Pack (Ultra Realistic Wind)](https://www.fab.com/listings/7ca465ab-fb9c-4d6b-bddb-82c20f604657) by Greenleaf Vision | Test a patch along the ford. Check wind and the cost of dense foliage before scattering. | UE 5.9 asset pack. Both tiers free. |
| [Icelandic Rock Moss Scatter](https://www.fab.com/listings/a47d5ce5-dd6f-42c1-b253-d75cc94301a0) by Quixel Megascans | Break up the base of stonework with small patches of moss. | glTF. Both tiers free. |
| [Free Fantasy Weapon Sample Pack](https://www.fab.com/listings/d5be0dc9-1a41-4be2-a63a-5ed436f3445d) by AFox1 | Check a grip and carry pose from the available static and skeletal meshes. | UE 5.8 asset pack offered. Only Personal was free. Test compatibility. |

Use the [Fab editor tools](https://dev.epicgames.com/documentation/unreal-engine/fab-window-in-unreal-engine) in a separate content project. The game deliberately enables only the plugins it needs. Compare the listing with the player camera before importing a whole pack. Check scale, material references, draw cost, collision and how the model reads beside a Seeker.

Keep source downloads, marketplace projects and account data out of Git. Record the listing, creator, license, acquisition date and modifications for any chosen assets. Review the [applicable terms](https://www.fab.com/eula) before sharing anything, including a source asset in a repository. Only the account holder can accept a license. Never charge a paid tier or substitute store credit for a free listing.

## From Tripo Studio to Unreal

For an original design without a suitable base, **Tripo Studio generates the complete model in one job**. Claude Opus 5.6 High takes that result through Blender cleanup, rigging, collision, levels of detail and Unreal integration. Show the whole design in a neutral, well-separated pose. For a hunter, include the boots, hands and all worn layers. For a machine, show its working mechanism, feet and tail. Keep a local copy of the intact result as the scale and material reference.

### Weapons and equipment

Use a light game mesh first. [Tripo Studio’s Smart Mesh settings](https://www.tripo3d.ai/product-doc/studio/model-generation/text-to-3d) let an artist choose a polygon target. Check what the connected Studio tool offers before submitting. Judge the silhouette over the shoulder and on the gear screen. A clean grip, a distinctive shape and two or three good surfaces matter more than tiny engraved detail. Bake fine wear into a texture and reuse Calyx material sheets where possible.

A standalone axe, helmet or shield is one complete design. A coordinated outfit is also one design. Generate it together and split the pieces locally where the straps and seams meet. A different dye or a chipped edge only needs a local change.

- **Weapons.** Start from the closest grip and carry positions in the existing armory. Preserve the other hand’s travel on the shaft, the effect origin and clearance for the quiver. Check a swap, a strike or draw and a sprint with the weapon on the back.
- **Armor.** Fit the piece to the clothed Seeker in the bind pose. Rigid pieces follow their mount. Copy and refine skin weights for flexible panels. Check both builds with the longest hair, a mantle and the bow. Keep the head, chest, gloves, legs and back slots interchangeable.

Use the [playable Seeker](../unreal/design/seeker.md) for scale and the [Scrap-Hound](../unreal/design/hound.md) for finding a pivot inside a generated joint. The [Bellow-Bull](../unreal/design/bull.md) illustrates how to make a broken valve readable from a distance.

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
