# Looks for the Shock-Maul

Loot quality shows on the maul itself, in the hand, on the back and on the gear screen, for the owner and everyone else. How the game picks a look is in [README.md](README.md#looks-for-gear-quality).

Nothing was generated and no credits were spent. The present maul is built by a script from curves, with a block that slides inside the material. All looks come from the same tools, so the joint, the light, the grips and the striking face stayed exact. A generated hammer would have needed its block cut free and rebuilt by hand.

| | Common | Uncommon | Rare | Epic |
|---|---|---|---|---|
| Reads as | Rusty frame, chipped old clay block, linen and brown hide | The same, with linen, cord, grips, the end plate and a band on the block in green | Black iron and copper, white block with a blue band and the weavers' triangles, blue end plate in a copper rim, blue wraps and tassels | Two steel horns behind instead of fins, bowed frame, a flared block with three bars for a face, violet wraps, a turquoise stone in the fork and a ring at the foot |
| Triangles near, from 7 m, from 18 m | 13,734 / 5,352 / 2,344 | as Common | 14,949 / 6,231 / 2,472 | 14,717 / 6,091 / 2,276 |

The maul had 14,968 / 6,370 / 2,528 before. Every look is one material and one draw.

## One palette

As on the [Pulse Staff](pulse-staff-looks.md#one-palette-instead-of-nine-sheets): `T_ShockMaul_Palette` is 64 x 8, the top half as built and the bottom half dyed green. `MI_ShockMaul_Uncommon` sets `Bank` to 1. `M_ShockMaul` is `M_Implements` with that one number added. It reads the same coordinate sets, UV3 joint included, and the same custom primitive data. `M_Implements` is unchanged.

## Where the cues are

- **The end of the head.** With the maul on her shoulder, the player looks straight at the back of it. A painted plate there, 14 by 10 cm, says the quality. Epic has a violet hub and the lit stone instead.
- **Behind the frame.** A drum of wound cloth, 15 cm wide and 6 cm deep, shows from the side and on the back. Plate and drum took the place of three of the five fins.
- **The block's girdle.** Bare slip on Common, green paint, then blue or violet glaze with triangles. It slides with the block.
- **The shaft.** A wrap at each end of it, and both grips.
- **The foot.** 12 cm of cloth below the fist, with two tassels from Rare on. Epic has three steel fins there.
- **The charge looks the same at every quality**: amber core, three windows in the neck, and hot metal at the back. On Epic the horns take the heat that the fins take on the others.
- **Epic's own light** is turquoise and steady, at a seventh of the amber's strength. It does not fill with the charge.

## Proportions

Centimetres in the spear's own space: the right fist at the origin, +X up the shaft, the blow towards -Z.

| | |
|---|---|
| Foot to crown | -36.3 to 98 |
| Head | -23.2 at the face to 24.4 behind, 16.3 across |
| Middle of the face | 85.7 up the shaft |
| Block's travel | 1.1, joint 1, whole block and girdle |
| Left hand | 14, 35 and 46, over a grip 1.8 thick |
| Epic's horns | from the crown line down to 66 up the shaft, inside the old box |

The old mesh has four copper discs that stand 2 mm proud of its face. Here they sit flush.

## Rebuild

From `game/unreal`:

```
set PY="C:/Program Files/Blender Foundation/Blender 5.3/5.3/python/bin/python.exe"
%PY% scripts/maullooks_build.py
%PY% scripts/maullooks_look.py files fit
%PY% scripts/maullooks_look.py head rear driven foot whole hold back quiver far
python scripts/local_runtime.py maullooks_import.py
python scripts/check_gear_looks.py --weapon ShockMaul
python scripts/check_look_peers.py --pair ShockMaul,HunterBow
```

The build takes four seconds and gives the same bytes every time. `files` checks the budget, length, face, joint and grips against the present maul. `fit` measures how near each look comes to hair, cape, clothes and quiver on both mounts, beside the present one. Pictures go to `assets/shockmaul/qa`, which is not in Git. The import borrows the staffs' importer, replaces `/Game/Hunt/ShockMaul` only and ends with `STAFFLOOKS IMPORT OK: ShockMaul`. In a development build, `Calyx.GearLook ShockMaul Epic` in the console shows a quality on your own maul.

## What needed repair

| Found | Done |
|---|---|
| First build up to 290 triangles over the present maul | Longer turns on the grips, a slightly coarser coil |
| Epic's girdle swallowed by the flared block | Flared by the same angle, triangles tilted with it |
| Epic's bowed frame 1 mm above the crown | Bowed a little less |
| In hand, Common and Uncommon looked the same, because the fins hid the drum | Narrower fins, and the painted plate at the very end |
| The green plate like plastic | Darker and rougher, and so are the glazes |

## What the game showed

Captures are in `unreal/results/gearlooks-20270101-172719-shockmaul`, which is not in Git.

- **On the back** the whole side of the head and the shaft face the player. This is the best view of any weapon so far.
- **In hand at rest** the end plate stands beside her head. Brown, green, blue, and violet with a turquoise stone.
- **Winding up** the plate still faces the camera, blurred but readable.
- **At the blow** her body hides most of the head. The block's band shows for a moment, and the shock's flash is brighter than anything on the maul. This is the weakest view.
- **Recovering** the face turns to the camera. Four teeth or Epic's three bars, and the dyed shaft.
- **From the front, in shade,** the dyes go dark. The face and the foot tell Epic apart, and the rest need a second look.

Epic's horns lie along the line of sight in hand. They read from the side, on the back and on the gear screen.

## Next time

- Look up which end of the weapon points at the camera before placing anything. The side view flatters a hammer, and the player seldom sees it.
- A horn across the line of sight would change Epic's outline in hand too. It has to stay within 8 cm of the shaft's middle, or it cuts into the cape on the back.
- Borrow the implements' tools for anything with a moving part.
