# The weavers' fitting

Two cosmetic pieces for the Seeker, carried over from the paused [browser build](../../README.md#threejs-reference): the **woven reed crown** and the **pair of copper spool guards**. Both go on over the dyed drape, with or without the jaw-spring mantle.

## Where it lives

| Path | Purpose |
| --- | --- |
| `assets/fitting/export.mts` | Runs the browser build's own `buildCrown` and `buildGuards` and records every part |
| `assets/fitting/source/parts.json` | That recording: points, triangles, grain direction, surfaces, looseness |
| `scripts/fitting_build.py` | Refits the parts to this Seeker, rounds them, bakes shade and wear, paints the sheets, writes the FBX files |
| `scripts/fitting_check.py` | Clearances in ten poses, a read-back of every exported file, previews on the processor in `assets/fitting/qa/` |
| `scripts/fitting_import.py` | Makes `/Game/Hunt/Fitting` |
| `Calyx/Source/Calyx/WeaverKitComponent.*` | Wears the pieces |

No part was generated or downloaded. The shapes are the browser build's, refitted.

## Import

The prepared files are in place. From `game/unreal`, with no other Calyx process open:

```powershell
python scripts/local_runtime.py fitting_import.py
```

It ends with `FITTING IMPORT OK`. It stops if the bones, the bind pose, the triangle count or the place of any mesh is wrong. If only the far versions fail, both near meshes are already saved and usable.

To rebuild the files first, from `game` and then `game/unreal`:

```powershell
node --import tsx unreal/assets/fitting/export.mts
blender -b --factory-startup --python scripts/fitting_build.py
blender -b --factory-startup --python scripts/fitting_check.py -- measure files
blender -b --factory-startup --python scripts/fitting_check.py -- look crown      # or guards, close, whole
```

`fitting_build.py` reads the Seeker's body from `assets/outfit/source/body.npz`, which `outfit_build.py -- body` makes. Run it again if her body, hair or sleeves change.

## Wearing it

```cpp
// ACalyxCharacter's constructor
Kit = CreateDefaultSubobject<UWeaverKitComponent>(TEXT("WeaverKit"));
// whenever the replicated choice arrives or changes, before or after BeginPlay
Kit->SetFitting(bCrown, bGuards);
```

- `IsCrownWorn()` and `AreGuardsWorn()` return the last choice, on servers too.
- A piece is created when it is put on and destroyed when it is taken off. With neither worn there is no component, draw or tick.
- Pieces copy the bones of `GetMesh()`, the hidden driver. On an actor that is not a character they use its first skeletal mesh component, or the mesh that one follows. That mesh needs Manny's bones.
- Dedicated servers and `-nullrhi` runs remember the choice and create nothing.
- The component does not replicate and never changes the choice by itself.
- Pieces are ordinary children of the driver. Anything that hides the Seeker with `SetVisibility` on single components must include them. `SetActorHiddenInGame` already does.

## Fit

Each original point was turned into a position on the thing it was worn on, then placed on the same position here: bearing and height on the crown's fan, angle and rise around the head band, length, angle and lift on the forearm. Proportions stay the original's. These are the deliberate changes:

- The band runs from brow to above the tied hair. Her streamers are a quarter shorter and hang outside the bun.
- The guards follow her sleeves, which already include the bone plates. The top plate sits up to 1.9 cm lower and 0.5 cm closer, out of the elbow's crease and the cape's hem.
- Each plate turns as one rigid piece with the twist of the sleeve beneath it. The crown is rigid on the head.

One material, `M_Fitting`, serves both. A palette gives each surface its colour, metal, roughness and glow. Two tiled sheets add reed fibre, hammered copper and twisted cord. Copper is rubbed bright on raised edges and greens in the hollows. Enamel stays clean. Streamers and reed tips trail by the `Swing` parameter, at most about 5 cm.

| Mesh | Near | Far, once she spans under a fifth of the screen |
| --- | --- | --- |
| `SKM_ReedCrown` | 38,304 triangles | 9,576 |
| `SKM_SpoolGuards`, both arms | 35,232 triangles | 8,808 |

## What the checks found

Ten hand-made poses: bind, relaxed, bow, two run extremes, head left, right, down and up, and a rolled wrist. These are not the game's clips.

- The crown never meets the drape, mantle, quiver, bow or spear. The fan and band stay at least 7 cm from all of them. The streamers keep 2.4 cm or more, except with the head thrown far back, where they come within 0.2 cm of the cape and press 0.5 cm into the scarf.
- The fan's foot and the band press up to 0.4 cm into the hair, as worn things do.
- The guards never meet the mantle or slung gear. The right one stays clear of the drape too.
- The left guard is 0.7 cm from the cape at rest. In the bow pose a bobbin at the elbow touches the cape, and in the run pose with the arm driven back the elbow plate and its cord do. Both contacts are small and mostly beneath the cloth. Look at these first in play.
