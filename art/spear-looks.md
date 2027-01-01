# Looks for the Arc-Spear

Loot quality shows on the weapon itself, in the hand, on the back and on the gear screen, for the owner and everyone else. Common and Epic come from Tripo Studio. Rare is the common mesh, refinished and dressed in Blender. Uncommon is the common mesh with a green finish. How the game picks one, and how to give another weapon its looks, is in [README.md](README.md#looks-for-gear-quality).

| | Common | Rare | Epic |
|---|---|---|---|
| Reads as | Bare, rusty plate on a plain shaft | Blackened blade with copper lines and blue triangles, blue wraps between copper bands at both ends, tassels | Long waisted blade with an open slot and a lit arc rod, copper prongs, violet tassels and grip, a lit glass ring at each end |
| Triangles near, from 7 m, from 18 m | 4,224 / 1,553 / 674 | 8,484 / 3,211 / 1,188 | 9,301 / 4,933 / 1,684 |
| Blade, length by width | 38 x 11 cm | 38 x 11 cm | 54 x 14 cm, 18 cm across the prongs |
| Sheets | three at 1K | three at 1K | three at 1K |

Uncommon costs one material instance and nothing else: the cord and two bands of worn paint turn green under a mask in the alpha of the Surface sheet.

The earlier `SM_Spear` has 3,302 triangles, five materials and no lighter versions. Each look here is one material and one draw.

**Why this budget.** The maul and staffs use 13,000 to 20,000 near and 4,600 to 6,400 from 7 m. A spear is thin and needs less. Twenty players with the epic spear cost about 99,000 triangles beyond 7 m and 34,000 beyond 18 m. One centimetre covers about three pixels at 4 m in a 1080p window. The sheets hold 10 to 11 texels to a centimetre, so 1K also holds up in close views. A look takes about 4 MB of texture memory.

## Generation

Both used text to model, Smart Mesh `Nexus-v2.0-20260801`, triangles, a standard 2K texture, PBR and delight. Published rates: 100 for the model, 10 for the texture, 5 for PBR.

| | Face target | Delivered | Estimated credits | Idempotency key |
|---|---|---|---|---|
| Common | 8,000 | 7,896 | 115 | `calyx-arcspear-common-20270101-a` |
| Epic | 16,000 | 17,115 | 115 | `calyx-arcspear-epic-20270101-a` |

The estimate for both is 230 credits. The tools do not report the account's actual charge. Each took about a minute, and each was the first and only try. FBX export is listed as free. The raw files stay in `.artifacts/arcspear`, outside Git.

Common prompt:

> One complete hunting spear, standing perfectly straight and upright, whole weapon visible from butt to tip, isolated. Plain, worn, field-made. A very long slim round shaft of salvaged dark brown hardwood with nicks and faded grain, constant thickness, about seventy times longer than it is thick. At the top a simple flat leaf-shaped spearhead cut from a single scuffed grey steel machine plate, one fifth of the total length, narrow, pointed, with a low central ridge, two small bolt holes near its base and a bright sharpened edge. The base of the blade sits in a split in the shaft, fixed with two plain rivets and a tight neat binding of waxed tan cord. One dull scratched copper collar below the cord. A simple dark leather strip wrapped around the middle of the shaft as a hand grip. A short worn iron cap on the butt end. Sober, believable, realistic weathered materials: wood, steel, cord, leather. No ornament, no feathers, no tassels, no glow, no gems.

Epic prompt:

> One complete master-crafted hunting spear, standing perfectly straight and upright, whole weapon visible from butt to tip, isolated. Made by a tribal weaver-smith from salvaged machine parts. A very long slim round shaft of polished dark brown hardwood, constant thickness, about sixty times longer than it is thick. The spearhead takes the top third of the total length: a long, narrow, elegantly waisted double-edged blade of pale polished steel, pointed, with an open slot along its centre. Inside the slot sits the arc emitter, a slender copper coil around a thin glowing turquoise rod. Two short swept-back copper prongs curve out from the base of the blade, like a narrow crescent guard. The blade is inlaid with fine copper lines and small teal enamel triangles. Below it a layered collar of black iron, ivory ceramic and copper rings. Three short woven tassels of deep red and ochre cloth hang close to the shaft under the collar. Braided copper machine cable spirals neatly around the upper shaft. A teal woven cord grip wraps the middle of the shaft between two brass bands. A pointed copper and iron cap finishes the butt end. Strong clear silhouette, light enough to carry, realistic hand-worked materials: steel, copper, wood, woven cloth, ceramic.

## Proportions

Centimetres in the spear's own space: the right fist at the origin, +X up the shaft, Y across the blade. All three run from -78 to 150, as `SM_Spear` does, so the strike point and the mount on `spine_05` did not change. The shaft is 3.1 cm thick. Grips lie from -15 to 15, under the right fist. Rare has a second one from 39 to 58 for the left hand. No collision, like the present spear.

## What needed repair

| Found | Done |
|---|---|
| Shaft about 5 cm thick, whatever the prompt said | Scaled across by 0.6 to 0.67. The blade kept its width |
| Grip 11 to 41 cm ahead of the fist | Slid along by stretching plain shaft only |
| Common blade made of two crossed plates | One plate pressed to a fifth of its depth, which leaves a raised spine |
| Epic blade and rod a centimetre off the shaft's axis | Moved back on |
| Epic tassels like moulded clay bells, 7,800 triangles | Replaced with loose strands made here, separate for each level |
| Uneven sheet: shaft large, blade small | Unwrapped again at one scale and baked from 2K to 1K |
| Old leather still painted on the bare wood | Painted over with grain |
| Lumpy relief and mirror-bright steel | Relief reduced, steel, copper, wood and dyes graded by part |
| Ivory ring came out as chrome, steel as glass | Ring made non-metal. Steel darker and rougher, bright only at the edge |
| No light mask | Made from the turquoise of the rod, kept in the colour sheet's alpha |

Two things were good enough to keep: the silhouettes and the clean separate parts. The parts made every repair above a short rule in the script.

## Rebuild

From `game/unreal`:

```
blender -b --factory-startup --python scripts/spearlooks_view.py -- raw <model.fbx> <out folder>
blender -b --factory-startup --python scripts/spearlooks_build.py -- Common
blender -b --factory-startup --python scripts/spearlooks_build.py -- Rare
blender -b --factory-startup --python scripts/spearlooks_build.py -- Epic
blender -b --factory-startup --python scripts/spearlooks_look.py -- whole head back edge grip lods
python scripts/local_runtime.py spearlooks_import.py
python scripts/check_gear_looks.py
```

Each build takes about half a minute, and the three can run side by side. The import replaces `/Game/Hunt/ArcSpear` only and ends with `SPEARLOOKS IMPORT OK`. In a development build, `Calyx.SpearLook Epic` in the console shows a quality on your own spear, in your own view. `Off` goes back to what you have equipped.

## What the first version showed

Captures are in `unreal/results/gearlooks-20270101-141551`, which is not in Git. They led to the changes in the next section.

- **On the back** the three looks are easy to tell apart in the player's own view. The blade stands clear above the shoulder.
- **Standing with it in hand** only the tip shows past her shoulder. Epic is recognisable by its lit rod. Common and Rare differ by a few coloured pixels.
- **Mid-thrust, from straight behind,** her body hides the whole spear. From the side the blade is edge-on, and the wraps and tassels do the work.

## What changed for play

No new generation. Everything below was done in Blender and the material.

- **Cues at both ends.** With the spear in hand the player sees the tip and the shaft from the fist to the butt. On the back, the head, the collar and the upper shaft. Wraps, bands, tassels and lit rings now sit at 60 to 88 cm and at -43 to -68 cm.
- **The gear screen's colours.** Green, blue and violet dyes replace the teal and red, so the wrap says the same as the item card.
- **Darker dyes, dimmer glass.** The first try looked like plastic tape, and the lit rings burned out to white in daylight.
- **Mid-thrust stays hidden.** From straight behind, her body still covers the spear at the longest reach. The blade shows in the wind-up and on the way back.

## Next time

- Put quality where the camera looks: the upper half of the shaft, the collar and the butt. Blade engraving is for the gear screen.
- Judge a design edge-on as well as face-on before paying for cleanup.
- Ask for a shaft "as thin as a finger" and expect to thin it anyway.
- Leave cloth, cord and tassels out of the prompt. Local strands look better and cost a sixth of the triangles.
- Ask for 8,000 faces, not 16,000. The extra went into the bells of cloth.
- Keep one generated mesh for Common, Uncommon and Rare, and spend the second generation on Epic.
