# Shock-Maul, pulse staff and Mender's Staff

The three weapons of Part 8, for `ECalyxWeapon` 2, 3 and 4. The pulse staff began as the Elemental Sling, and its assets keep that name. Each is one mesh, one material and one draw, in the hand or on the back.

Local scripts build the geometry from the spear's measurements and the armory's surfaces. These three weapons used no Tripo credits.

## Designs

- **Shock-Maul.** A black iron frame holds a copper coil you can see right through. In front sits a white ceramic block with four blunt teeth, painted with the weavers' triangles. Behind are steel cooling fins, burnt straw, violet and blue by the heat. The coil lights amber as it charges, because turquoise belongs to players and red to machine warnings. A blow drives the block into the coil.
- **Pulse staff.** Dark wood with a turquoise grip. Two ivory horns of unequal length hold a cage of twisted copper and brass round a blue crystal. A braided cord ties the tips. The cage and crystal turn against each other, faster while the staff works. Blue light climbs the horns' outer edges with the charge.
- **Mender's Staff.** Pale reeds bound with yellow cord, much the thinnest of the three. Nine green enamel leaves with gold veins stand round a pale green beacon. They open in the hand and fold into a single bud on the back.

## Making and importing

From `game/unreal`, one at a time:

```
set PY="C:/Program Files/Blender Foundation/Blender 5.3/5.3/python/bin/python.exe"
%PY% scripts/implements_build.py
%PY% scripts/implements_check.py files shader import
%PY% scripts/implements_check.py fit
%PY% scripts/implements_check.py look stow hold
python scripts/local_runtime.py implements_import.py
```

- The first four need only numpy, the last one Unreal. Building takes 6 seconds, `files shader import` 3, `fit` about 30, and each sheet of `look` about 10. None uses more than 430 MB.
- `look` also takes `maul_head`, `sling_head`, `mender_head`, `whole`, `slam`, `bowmates`, `outfits` and `far`. Pictures go to `assets/implements/qa`, which is not in Git.
- The import replaces `/Game/Hunt/Implements` only: two textures, `M_Implements` and three `SM_Implement_*` meshes. It reads the worn-detail and slope sheets of `/Game/Hunt/Armory`, so `armory_import.py` comes first. Success ends with `IMPLEMENTS IMPORT OK`.

| File | Holds |
|---|---|
| `scripts/implements_build.py` | Shapes, mounts on the back (`STOW`), grips and light points (`FACTS`) |
| `scripts/implements_kit.py` | Surfaces, the craft sheet, mesh tools, the preview's material |
| `scripts/implements_shader.py` | The material's HLSL, used by the import and run by the checker |
| `assets/implements/mesh/implements.json` | Every number below, with counts and checksums |

## Measurements

Centimetres in the spear's own space: the right fist at the origin, +X up the shaft, -Z the way the knuckles point and a blow lands.

| | Maul | Pulse staff | Mender |
|---|---|---|---|
| Foot to tip | -36.3 to 98 | -78 to 96.2 | -78.1 to 81.9 |
| Head | 47.8 along Z, 16.3 across | 25.6 along Y, 12 deep | 35.2 along Y, 4.6 deep |
| Left fist: nearest, usual, furthest | 14, 35, 46 | 29, 35, 41 | 27, 34, 40 |
| Striking face | (85.7, 0, -23.2) | (75.5, 0, 0) | (62, 0, 0) |
| Light | (85.7, 0, 0) | (75.5, 0, 0) | (62, 0, 0) |

On the back they ride `spine_05`. The two staffs lie parallel to the quiver, where the spear does, so one mount serves with and without it. The maul has a second mount that passes over the quiver.

## Moving parts and light

Parts move in the material, so a weapon stays one draw. UV3 gives each vertex a joint and an amount, and custom primitive data drives it:

| Slot | Name | Meaning |
|---|---|---|
| 0 | Charge | 0 to 1, fills the lights from the hand outwards |
| 1 | Pulse | 1 at a blow, falling to 0: a wave of light runs out |
| 2 | Live | 1 in the hand, 0 on the back: dims to 40% |
| 3 | Move | Maul: cm the block is driven in, at most 1.1. Pulse staff: turns. Mender: 0 folded, 1 open |
| 4 | MovePrev | Move in the last frame, for motion blur and upscaling |

## Budget

| Triangles | Near | From 7 m | From 18 m |
|---|---|---|---|
| Shock-Maul | 14,968 | 6,370 | 2,528 |
| Pulse staff | 12,850 | 4,588 | 1,449 |
| Mender's Staff | 19,540 | 6,350 | 1,919 |

Twenty players seen beyond 7 m with two of these each stay under 260,000 triangles and 40 draws before shadows. The two new textures are a 64 x 4 palette and one 1K sheet.

## Checked offline

- Every mesh reads back, faces the right way, keeps its joints whole and matches the JSON and the numbers in the C++. A second and third build gave identical files.
- The material's HLSL, run as plain arithmetic, matches the previews to a ten-millionth, and its joints match the drawn ones. Microsoft's `fxc` compiles all nine pieces.
- The import script ran twice against a stand-in for Unreal's Python. No triangle is lost to Unreal's rule of two faces to an edge.
- Both hands close on the shaft in every suggested stance. The pulse staff's left hand is 0.3 cm short.
- Closest approach on the back, over relaxed, bow, run, crouch and looking up, in cm:

| | Maul | Maul over quiver | Pulse staff | Mender |
|---|---|---|---|---|
| Body | 5.9 | 12 | 4.0 | 6.7 |
| Hair | 6.6 | 12 | 1.7 | 6.6 |
| Cape | 3.2 | 8.1 | 2.0 | 1.9 |
| Drape | 0.2 | 2.4 | 6.2 | 4.0 |
| Quiver | | 1.6 | 1.9 | 4.5 |
| Reed charm's streamers | 0.1 | 1.9 | 0.2 | 0.2 |

Nothing sinks in. 12 means at least 12. The streamers of the reed charm brush all three while she runs.

## In-game checks

The Unreal import built all three meshes with 47,358, 17,308 and 5,896 triangles in total at successive detail levels. When the editor commandlet lacks a StaticMeshEditorSubsystem instance, the importer uses the default object and validates each built mesh before saving it.

The editor build compiled. The [wardrobe check](../scripts/check_wardrobe.py) with `--kits` exercised the loom, both weapon slots and three ability effects. The first 1600×900 review found the foreground wall could obscure the boots near the loom. Check these details again after framing or motion changes.

1. Brightness of coil, horns and leaves at noon and at dusk. Start with a `Glow` value of 8 in `M_Implements`.
2. The cage and the leaves in motion, for double edges.
3. The maul passing her left shoulder in a wind-up.
4. Loadouts without the bow: the drape has the quiver's turquoise sleeve modelled in, and it stays behind empty.
