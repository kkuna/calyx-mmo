# Seeker head, neck and scarf

The head is a sculpt generated from [portrait.png](portrait.png), then cut, repaired and repainted in Blender. The eyes, tied hair, collar and scarf are built in the game.

## Source

One Tripo Studio image-to-model job and one GLB export, 1 January 2027. Settings: HD, v3.5-20261108, detailed geometry, 2K texture, PBR, delight. Estimated cost: 60 credits.

| | ID |
| --- | --- |
| Generation task | `01a2ceb1-e828-7667-ae7e-4c6d3ba6c0d0` |
| Model | `01a2ceb8-94f5-77c7-9782-6ebc7bf36e87` |
| Export | `01a2ceb8-d2f5-737c-9859-2cf8ce3e3434` |

Look these up before asking for anything again. The raw export belongs at `.artifacts/seeker-head/raw/head-meshopt.glb` and stays out of Git.

| | Raw | Game |
| --- | --- | --- |
| Size | 29.86 MB | 0.94 MB |
| Triangles | 4,468,926 | 26,234, lashes included |
| Maps | 2048 px colour, ORM, normal | 2048 px colour, 1024 px normal, both WebP |

## Rebuild

Needs Node and Blender 5.3. Run from the repository root. The two bakes can run side by side.

```sh
node art/seeker/reduce.mjs .artifacts/seeker-head/raw/head-meshopt.glb .artifacts/seeker-head/raw
blender -b --factory-startup --python art/seeker/build.py -- shape
blender -b --factory-startup --python art/seeker/build.py -- bake color
blender -b --factory-startup --python art/seeker/build.py -- bake normal
blender -b --factory-startup --python art/seeker/build.py -- paint
```

`paint` alone is enough after a colour change. Any change to shape needs every stage after it.

## What the build does

- **Shape.** Remeshes away stray hair wires, removes the sculpted scarf and opens the eyes. New lids are fitted round the eyeball, with a wet edge and modelled lashes. The neck is slimmed under the jaw and continued into the collar.
- **Bake.** Projects the raw colour and relief onto the small mesh.
- **Paint.** Matches skin to the arms and hair to the tail, thins the brows, paints the lids and adds cavity shading.

The file is in the rig's space: metres, Y up, facing −Z. `_LID` is how far a point follows the lid hinge. `_SHADE` is how open it is to light.

## Measurements to keep in step

These are heights in the GLB and in the source, where the head is **modelled**. The game **wears the whole head 30 mm lower**: `HEAD_SEAT` in `skeleton.ts` seats the head joint below its bind position, and the face, eyes, hair and headgear follow. Keep using the modelled heights in `build.py`, `head.ts` and any new head.

| | Modelled | Worn, standing |
| --- | --- | --- |
| Eye centres | 1.674 m | 1.644 m |
| Chin | 1.553 m | 1.523 m |
| Notch of the collar | 1.485 m | 1.485 m |
| Skin showing between them | 68 mm | 38 mm |

| What | Value | Also in |
| --- | --- | --- |
| Right eye centre | 0.0321, 1.6737, −0.0612 | `EYE` in `skeleton.ts` |
| Eyeball radius | 0.0135 | `EYE_RADIUS` in `skeleton.ts` |
| Full blink | 37° about the eye centre | `animator.ts` |
| Skull under kit and hair | centre 0, 1.69, 0.0105 | `SKULL`, `WRAP_FIT` and `CROWN_FIT` in `head.ts` |
| Neck | 0.093 m wide at its narrowest, flaring from 1.50 m down. `bindHead` in `sculpt.ts` adds up to 8.5% above the collar. | collar in `chest.ts` |
| Chin | 1.553 m | scarf edges in `cloak.ts` |

## Neck and scarf

The first scarf was two closed rings 0.22 m wide that reached almost to the chin. Players read it as the neck. Keep these when changing it:

- Skin shows from the jaw to the collar, and only a little: players twice found the neck too long. Change its length with `HEAD_SEAT`, never by moving the sculpt. The neck is about three quarters as wide as the jaw.
- The shirt collar fills the opening, so there is no dark well beside the throat.
- The scarf is one strip, described by `LAP` and `FALL` in `cloak.ts`. It laps the shoulders, crosses itself and hangs. Each row gives the height and reach of both edges.
- It follows the chest and collarbones. Only the nape gives a little with the neck, so the cloth stays put when the head turns.

## Checks

`apps/client/test/seeker-head.test.ts` covers file size, neck proportions, lid closure, skin weights, a bare throat and the seat of the head. The [fitting guide](../fit/README.md) shows both heights. After a change, also look at a full blink from the front and side, the back of the neck in a turn, a roll, and the face at the loom in shade.
