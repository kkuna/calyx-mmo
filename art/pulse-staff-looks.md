# Looks for the Pulse Staff

Loot quality shows on the staff itself, in the hand, on the back and on the gear screen, for the owner and everyone else. How the game picks a look is in [README.md](README.md#looks-for-gear-quality).

Nothing was generated and no credits were spent. The present staff is built by a script from curves, with a drum that turns inside the material. All three looks come from the same tools, so the joints, the light and the grip stayed exact. A generated staff would have needed its drum cut out, rebuilt and given joints by hand.

| | Common | Uncommon | Rare | Epic |
|---|---|---|---|---|
| Reads as | Old yellowed tusks in plain linen, rusty iron drum and foot, leather grips | The same, with the linen, cord and grips dyed green | Clean ivory in blue cloth between copper bands, copper and brass drum, blue tassels at head and foot | Horns that pinch in and flare out again, with a tine on each, three standing hoops for a drum, a point on top, violet cloth, clawed foot |
| Triangles near, from 7 m, from 18 m | 12,250 / 2,992 / 1,337 | as Common | 12,823 / 3,659 / 1,379 | 12,424 / 4,012 / 1,448 |

The staff had 12,850 / 4,588 / 1,449 before. Every look is one material and one draw.

## One palette instead of nine sheets

The implements have no painted sheets. Each corner names one of 64 surfaces, and a 64-pixel palette says what that surface looks like. The looks keep that. `T_PulseStaff_Palette` is 64 x 8: the top half is the staff as built, the bottom half is the same with linen, cord and hide in green. `MI_PulseStaff_Uncommon` sets `Bank` to 1 and reads the bottom half.

So the textures do not follow the `T_<Name>_<Look>_Color` names of the recipe. The detail sheets are those the implements and the armory already load, which means a look adds no sheet of its own to memory.

`M_PulseStaff` is `M_Implements` with that one number added. It reads the same coordinate sets and the same custom primitive data. `M_Implements` itself is unchanged.

## Where the cues are

- **Head.** Two strips of cloth on each horn, about 9 and 6 cm long. The drum is open wire and too thin to carry a dye, so its metal changes instead: rust, then copper and brass.
- **Foot.** 15 cm of cloth between -65 and -50 cm, below the fist and below the hip.
- **Both grips** carry the dye too. They show on the back.
- **The charge looks the same at every quality**: stone, three rings at the socket, and a line up each horn. The line runs over the cloth, so wraps never break it.
- **Epic's own light** is two thin turquoise rings, at the socket and the foot, at a fifth of the stone's strength. Turquoise sits apart from the stone's blue. The rings do not fill with the charge.

## Proportions

Centimetres in the spear's own space: the right fist at the origin, +X up the shaft. All looks run from -78 to 96.2. The stone sits at 75.5, where bolts leave. The shaft is clear for the left hand from 29 to 41. Rare is 31 cm across its tassels and the others 26.

## Rebuild

From `game/unreal`:

```
set PY="C:/Program Files/Blender Foundation/Blender 5.3/5.3/python/bin/python.exe"
%PY% scripts/stafflooks_build.py PulseStaff
%PY% scripts/stafflooks_look.py PulseStaff files fit
%PY% scripts/stafflooks_look.py PulseStaff head moving foot whole hold back far
set CALYX_STAFF=PulseStaff
python scripts/local_runtime.py stafflooks_import.py
python scripts/check_gear_looks.py --weapon PulseStaff
```

The build takes two seconds and gives the same bytes every time. `files` checks the budget, length, grips and joints against the present staff. `fit` measures how near each look comes to hair, cape, clothes and quiver on the back, beside the present one. Pictures go to `assets/pulsestaff/qa`, which is not in Git. The import ends with `STAFFLOOKS IMPORT OK`.

## What needed repair

| Found | Done |
|---|---|
| First build 2,300 to 3,400 triangles over the present staff | Coarser turns on the grips, four rows to a band, fewer sides on cord |
| Wood showing through the upper grip, on the present staff as well | Grip follows the thicker shaft there |
| The charge line cut off by the new cloth | Lifted over each wrap |
| Epic's drum floating above the socket | Lower bearing made longer |
| Dyes like plastic tape in direct sun | All three darkened by a quarter |

## What the game showed

- **In hand, from behind,** the whole head stands clear of her right shoulder and the foot shows beside her leg. This is a better view than the spear gets. All four are easy to tell apart.
- **On the back** everything shows from foot to horn tips. Epic's flared horns break the ring the other three share.
- **Charging,** the staff comes upright and the effect wraps the head in violet sparks. The cloth stays visible around it, and the stone is equally bright on all four.
- **Mid-cast** her shoulder covers the lower half of the head. One horn still shows its dye.
- **From the front, at rest,** the staff points at the viewer in front of her dark coat. The stone shows and the dye hardly does. This is the weakest view.
- **For a friend** each quality showed the same mesh and finish, also when they joined late.

## Next time

- Try the implements' own tools before paying for a generation. A moving part is cheap here and dear to cut out of a generated mesh.
- Give a light bar on a dressed limb its own height from the start.
- Keep a dye in large plain areas. The cord that ties the tips also turns green, and nobody will notice.
