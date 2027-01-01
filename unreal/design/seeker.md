# Seeker and jaw-spring mantle

The Seeker replaces Epic's mannequin on screen. The mannequin stays in the world, invisible, and keeps the animation instance, the weapons and every socket. The Seeker and the mantle copy its bones each frame, so no animation was retargeted.

## Use it

```cpp
Outfit = CreateDefaultSubobject<USeekerAppearanceComponent>(TEXT("Outfit"));
Outfit->SetMantleEquipped(true);   // cosmetic, safe before BeginPlay and on any client
```

1. Close the game and the editor.
2. Run `scripts/seeker_import.py` in the Unreal 5.9 Python commandlet. It reads `assets/seeker/import/` and writes `/Game/Hunt/Seeker/`.
3. Look for `SEEKER IMPORT OK`. The script stops with an error if the imported skeleton differs from Manny's.

Interchange, Unreal's newer importer, is off in this project, so the script names the built-in FBX importer. If the assets are missing, the mannequin stays visible and the log says so. The component hides the placeholder `Pauldron`. Quiver, satchel, spear and bow are untouched.

## Design

- An adult hunter with brown skin, brown eyes, freckles and dark hair tied in a low knot. Bare neck above a folded ochre scarf.
- Forest quilted tunic over an ochre shirt, worn leather vest and belt, canvas trousers, laced boots, fingerless gloves.
- Glazed ceramic cut from machine casing on the arms, thighs, knees and shins, tied with teal cord.
- **Mantle:** the hound's jaw, taken apart. Two leaf-spring packs sweep from a torsion coil at the shoulder blades over ceramic caps. The jaw's teeth stand along the outer lip, one of them snapped. The left side is larger. It is about 70 cm wide and rises to 160 cm on a 181 cm figure.

## Numbers

| | Seeker | Mantle |
| --- | --- | --- |
| Triangles | 96,000 | 34,350 |
| Maps | 4096 px colour, ORM, normal | 2048 px colour, ORM, normal |
| Material slots | outfit, skin | one |
| Detail levels | one | one |

Maps use Unreal's layout: occlusion, roughness, metal in R, G, B, and normals with green pointing down.

## Source

One Tripo Studio text-to-model job for the whole figure, 1 January 2027. HD v3.5-20261108, detailed geometry, 4K texture, PBR, delight. Documented cost **75 Studio credits**; the tools do not report the actual charge. The wording is in `assets/seeker/source/`. The mantle was built in Blender and cost nothing.

| | ID |
| --- | --- |
| Generation task | `01a2cf3e-eb66-7db2-a77f-ee37d0ac169a` (key `calyx-unreal-seeker-full-v1-20270101`) |
| Model | `01a2cf40-8db4-77b6-9585-c016b7370701` |
| Export | `01a2cf42-a4fe-732f-998a-0076b1afbf7a` |

## Rebuild

Git keeps the prepared files but not the raw export or the working files. Keep a copy of `assets/seeker/raw/seeker-meshopt.glb`. From `unreal`:

```sh
python scripts/seeker_refpose.py                                                    # Manny's bones, read from the .uasset
blender -b --factory-startup --python scripts/seeker_body.py -- raw mesh bake paint fit
blender -b --factory-startup --python scripts/seeker_mantle.py
blender -b --factory-startup --python scripts/seeker_check.py -- assets/seeker/import/SKM_Seeker.fbx assets/seeker/import/SKM_SeekerMantle.fbx
```

- `bake` uses the graphics card for about 30 seconds.
- `paint` alone is enough after a colour change. `fit` alone is enough after a weight change, then rebuild the mantle.
- `mesh` makes new texture charts, so `bake`, `paint` and `fit` must follow it.
- `seeker_pose.py` draws quick poses. `seeker_look.py` makes slower lit renders.

## Useful measurements

- At 180 cm the generated body's hips, shoulders and head were within about 1 cm of Manny's. Only the arms needed real reshaping. Joint positions are in `JOINT` in `seeker_body.py`.
- Blender's FBX `axis_forward` is the opposite of FBX's front axis. Use `Y`. With `-Y` the figure imports facing backwards.
- The face sits 6 mm to its right of centre.
- Slung weapons pass 17.5 cm behind the spine line. The coil stops at 16 cm.

## Still to do

- The small upper-arm plates have blotchy green patches where their texture charts stretched. They need new charts and another bake.
- Skin, cloth and leather have no close-up detail maps yet.
- No blinking or facial movement. The mouth and eyes are part of one surface.
