# Looks for the Mender Staff

Loot quality shows on the staff itself, in the hand, on the back and on the gear screen, for the owner and everyone else. How the game picks a look is in [README.md](README.md#looks-for-gear-quality). The method is the one in [pulse-staff-looks.md](pulse-staff-looks.md): built by script from the implements' own tools, nothing generated, no credits spent.

| | Common | Uncommon | Rare | Epic |
|---|---|---|---|---|
| Reads as | Nine straw-coloured leaves in dull bronze, linen wraps | The same, with the leaves, wraps and grips dyed green | Nine blue leaves rimmed in bright copper, copper bands, blue tassels at cup and foot | Seven broad violet blades with bent tips and ivory thorns between them, gold frame, a bud for a foot |
| Triangles near, from 7 m, from 18 m | 17,228 / 5,478 / 1,905 | as Common | 17,510 / 5,868 / 1,881 | 16,123 / 5,657 / 1,895 |

The staff had 19,540 / 6,350 / 1,919 before. Every look is one material and one draw.

## What stays the same, so the healer is known at a glance

- **The beacon.** The stone is the same pale green, the same size and equally bright at every quality. Nothing else on the staff glows in that colour.
- **A fan around a ring.** No other weapon has one. Epic changes the leaves and keeps the fan.
- **The movement.** The fan opens in the hand and folds on the back at every quality, by the same angle from the same hinge.

The staff had green leaves before. Green now means Uncommon, so Common had to lose it. The beacon carries the healer's colour instead.

## Where the cues are

- **The fan** is the largest area of dye on any weapon. It is enough alone, open or folded.
- **The cup** under the ring has five leaves in the same dye. They show when the fan is edge-on.
- **Foot.** 15 cm of cloth between -65 and -50 cm. Epic adds a violet bud about 7 cm long that reads from the play camera.
- **Epic's own light** is two thin turquoise rings, under the cup and above the bud.

## Proportions

Centimetres in the spear's own space: the right fist at the origin, +X up the shaft. All looks run from -78 to 82. The hinge and the beacon sit at 62. The shaft is clear for the left hand from 29 to 41. The open fan is 35 cm across, and 39 on Epic.

A leaf is modelled open. Its joint value is the angle it travels to fold, so a new leaf needs both angles: where it stands open and where it rests folded. Epic's blades rest 4.2 degrees apart instead of 2.6, which makes the folded fan a lily instead of a closed bud.

## Rebuild

From `game/unreal`:

```
set PY="C:/Program Files/Blender Foundation/Blender 5.3/5.3/python/bin/python.exe"
%PY% scripts/stafflooks_build.py MenderStaff
%PY% scripts/stafflooks_look.py MenderStaff files fit
%PY% scripts/stafflooks_look.py MenderStaff head moving foot whole hold back far
set CALYX_STAFF=MenderStaff
python scripts/local_runtime.py stafflooks_import.py
python scripts/check_gear_looks.py --weapon MenderStaff
python scripts/check_look_peers.py --pair MenderStaff,PulseStaff
```

Both staffs share one list of surfaces in `stafflooks_kit.py`. After a change there, build both and import with `CALYX_STAFF` unset.

## What needed repair

| Found | Done |
|---|---|
| Open leaves washed out to mint, pale blue and pale pink in evening sun | They were as glossy as porcelain and mirrored the sky. Satin now (roughness 0.15 to 0.58), and the paler leaves darker |
| Leaves of the cup and the bud buried in the metal | They curved inwards. Turned round, they stand clear |
| Farthest level up to 40 triangles over the present staff | Fewer sides on the ring and cup, no spokes |
| Rare's upper tassels hanging where the left hand goes | Shortened from 6.8 to 5.6 cm |
| Epic's baked glow mask above 1 | Limited |

## What the game showed

- **In hand, from behind,** the open fan stands beside her head, facing the camera. All four are easy to tell apart.
- **On the back** the folded fan covers part of her hair. Three folded fans share a shape and differ by colour. Epic's lily differs in both.
- **Mid-cast** her arm covers the beacon and more than half of the fan. Three or four leaves and the foot still show. This is the weakest view. The casting pose causes it, not the mesh.
- **From the front, in shade,** the beacon is the first thing seen and the leaves go dark. The quality still shows, but only close up.
- **From the side** the fan is a thin line. The cup, the bands and the foot carry the colour.
- **For a friend** each quality showed the same mesh and finish, also when they joined late.

## Next time

- Judge a dye in low sun in the game. The offline pictures have no bright sky and showed the glossy leaves as correct.
- Keep gloss for small parts. A broad flat leaf turns into a mirror.
- When a weapon's own colour is also a quality colour, decide first what will carry its identity instead.
