# The other Seekers

Twenty friends used to share one face. Now seat 0 is still the first Seeker, on her own untouched mesh and materials, and seats 1 to 19 are nineteen other people. Who sits where is a fixed table in `SeekerKin.cpp`, so every client sees the same person without any network traffic.

## What makes a person

| Part | Choices | Where |
| --- | --- | --- |
| Face | Broad, Long, Square, Almond, Heart. Real geometry, reshaped from the Seeker's sculpt with the ranges of `identity/face.ts` in the paused [browser build](../../README.md#threejs-reference) | `SKM_KinHead_*` |
| Hair | the sculpt's knot, cropped curls, a tied puff, a pinned coil, a short plait | `SKM_KinHair_*` |
| Complexion | seven skin and lip pairs from `identity/traits.ts`; the second and third were moved slightly towards red, since they turned khaki on this sculpt | material |
| Hair colour, iris | nine and six | material |
| Marks | strokes under the eye, two lines on the chin, strokes on the cheekbone, or an old scar, in bone, ochre, petrol or rust | material |
| Also | freckles, stubble, clipped sides | material |

Neighbouring seats differ in face, complexion and hair at once. Nobody else gets the first Seeker's face. Hair stays above the scarf and neck is covered as before.

## How it is drawn

Seats 1 to 19 share one headless body, `SKM_KinBody`. It keeps the Seeker's suit material, and only neck and hands use `M_KinSkin`. Head and hair are separate followers of the same animated mannequin. That is four draws for a person instead of two.

| Triangles | Near | Below 42% of the screen | Below 16% |
| --- | --- | --- | --- |
| Body | 68,676 | 23,348 | 8,240 |
| Head | 28,092 | 10,112 | 3,370 |
| Hair | 1,552 to 15,508 | 698 to 6,978 | 310 to 3,100 |

The open edge where head meets body is the same, point for point, at every level of detail, so any mix of levels closes.

`M_KinHead` reads the Seeker's own atlas, divides out her complexion and multiplies in another, which keeps pores, blush and baked shade. A second UV set holds the masks:

| Sheet | R | G | B | A |
| --- | --- | --- | --- | --- |
| `T_Kin_Features` | hair | brow | lips | eye: 0.3 white, 0.5 to 1 from iris rim to centre |
| `T_Kin_Growth` | freckles | clipped sides | stubble | skin to even out |
| `T_Kin_Paint` | eye strokes | chin lines | cheek strokes | scar |
| `T_Kin_Strand` | fibre | curl | mottle | depth between curls |

`M_KinHair` tiles the strand sheets, five centimetres to a repeat. UV1 holds shade and ties, UV2 how curly and how closely clipped.

## Wiring

`USeekerKin` is a plain object held by `USeekerAppearanceComponent`. `Dress(Body, Seat)` swaps the body's mesh and adds head and hair. It is safe to repeat and at every change of seat. Seat 0 gives the first Seeker back. With an asset missing it returns false, logs which one, and leaves her as she was. `Release()` undoes everything and must run before the body is destroyed. Nothing ticks.

## Rebuilding

```
blender -b --factory-startup --python scripts/kin_build.py -- base masks strand mesh
blender -b --factory-startup --python scripts/kin_check.py -- files measure
blender -b --factory-startup --python scripts/kin_check.py -- look all      (also bare, back, crop, crown, dressed, far)
python scripts/local_runtime.py kin_import.py
```

`base` needs the artist's local `experiments/UnrealHunt/assets/seeker/work/fitted.blend`. `kin_check.py` reads the people out of `SeekerKin.cpp`, so a new row shows in the next preview. It repeats the shader of `kin_import.py` in numpy. Change both together.

## Limits

- Looking far up (36 degrees) pushes the end of the plait, and of the original knot, into the scarf.
- The faces do not move: no blinking or speech, as with the first Seeker.
- The previews are Cycles. Skin and hair will look somewhat different under Unreal's lighting.
