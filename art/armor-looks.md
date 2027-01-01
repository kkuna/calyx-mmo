# A helm and pauldrons from Tripo

A test from 1 January 2027: can Tripo supply wearable armour? It covers the rigid half only. The salvor's helm follows the head and each pauldron follows one bone. Both came from one generation and were cut apart in Blender. They are now real wearables.

## Who wears them

| Equipped | Common, uncommon | Rare | Epic |
|---|---|---|---|
| Forge Visor | Wardrobe visor | Helm, gunmetal with teal cord | Helm, violet cord and gilded copper |
| Foundry Cuirass | Wardrobe spaulders | Pauldrons, cream ceramic | Pauldrons, violet ceramic and gilded copper |

- There is no shoulder slot. The heavy cuirass already brings shoulder pieces, so the pauldrons take their place on a better one.
- Reed Crown and Weaver Coat are woven light gear and keep their own look at every quality.
- The common pieces keep the wardrobe meshes, so nothing already made goes unused. The better quality changes the outline first and the colour second.
- Rare and epic share meshes and sheets. `MI_Salvor_Epic` only sets three colours in `M_Salvor`: `Cord`, `Glaze` and `Gilt`. Add another finish the same way, with no new mesh.
- Pauldrons leave the cape off. The mantle leaves the pauldrons off. Hiding the helmet hides this one too.
- The player's dye does not reach them. It still colours the kilt and other cloth.
- The metal sheet calls the brightest ceramic half metal. The finish finds ceramic by brightness and hue instead, and copper by what is left.

The rule is in `CalyxGearLooks.cpp`. Looks never change armour values.

| | Helm | Pauldrons, both |
|---|---|---|
| Reads as | Gunmetal bowl with a riveted ridge, brow louvre, copper bearing hubs over the ears, teal and cream cord | Three overlapping plates, gunmetal, chipped ceramic, gunmetal, on laced leather |
| Triangles near, below 0.2 and below 0.07 of the screen | 8,728 / 3,175 / 959 | 9,000 / 3,400 / 1,120 |
| Worn by | `head` | `upperarm_l`, `upperarm_r`, with the inner edge shared with `clavicle_l`, `clavicle_r` |

**Why this budget.** The Forge Visor uses 10,732 and 3,518, the two sets of shoulder pieces 15,484 to 22,536 and 4,264 to 6,216. This set stays under them and adds a third level. Twenty players in both pieces cost about 131,000 triangles at the second level and 42,000 at the third. Each piece is one mesh and one material, so a set is two draws. They share three 1K sheets, about 4 MB.

## Generation

Text to model, Smart Mesh `Nexus-v2.0-20260801`, triangles, face limit 45,000, symmetry on, a standard 2K texture, PBR and delight. One job, no retries, about two minutes. Published rates: 100 for the model, 10 for the texture, 5 for PBR, so **115 credits estimated**. GLB export is listed as free. The tools do not report the actual charge. Idempotency key `calyx-salvor-helm-pauldrons-v1-20270101`.

Delivered: 46,468 triangles, one material, three 2K sheets, 186 separate shells. The raw file stays in `unreal/assets/salvor/work`, outside Git.

Prompt:

> Game armour display: one plain smooth matte light grey tailor's mannequin bust, adult athletic woman, bare bald head, slim neck, shoulders and short upper-arm stubs held slightly away from the body, cut off flat below the chest. It wears exactly three pieces of armour, the complete original design: one heavy helm and a matching pair of pauldrons, made by a hunter who salvages old field machines. Nothing else on the bust. Clear gaps between the helm and the pauldrons, neck fully visible. Helm: open-faced, the whole face and chin uncovered. Domed skull of four thick overlapping plates cut from dark gunmetal machine casing, a low riveted ridge from brow to crown, a short angled brow plate like a cooling louvre, a round oxidised copper bearing hub over each ear, hinged cheek plates ending at the jaw, a short neck guard ending high at the nape. Brown leather lining shows as a thick rolled edge. A band of braided teal and cream cord runs around the brow above the lip. Pauldrons: each is one compact rigid shell close to the shoulder, three wide overlapping curved lames of dark gunmetal and chipped off-white glazed ceramic, rimmed in verdigris copper, on a thick brown leather backing with stitched edges, laced together with teal cord, one small copper bearing cap on the top plate. Lowest lame ends at mid upper arm. Inner edge stops well short of the neck. Practical, hand-made, repaired: scratches, bare worn edges, small dents, rivets. Strong simple silhouette, thick solid plates with real overlap. Grounded realistic materials, matte aged metal, worn leather, woven cord. No spikes, horns, wings, glowing parts, lettering, cape, collar or chest armour.

Asking for the armour *on a plain bust* mattered most. It fixed the scale of the helm against the skull and of the pauldrons against the shoulder, and the bust came as its own shell, so nothing had to be cut from it.

## Proportions

Scene space of the wardrobe: centimetres, +X her left, facing -Y, Z up.

| | Value |
|---|---|
| Bust to Seeker | Nose, skull width, depth and crown agree at 60 cm to one unit |
| Helm | 63.5 cm to one unit, tipped 4 degrees, crown widened by 17% for cropped curls |
| Nape opening | 16.8 cm wide, arch top at z 173.3. A puff needs z 173.2, a knot 7.7 cm to each side |
| Pauldrons | 70 cm to one unit, turned 18 degrees, moved 3 cm outward. Her shoulder joint sits at (-0.33, 0.12, -0.12) in the bust's units |
| Stance | Placed with her arms hanging, then carried back to the bind pose by the bone that wears them |

## What needed repair

| Found | Done |
|---|---|
| Braid of 8,700 tangled triangles that no reduction could touch | Found by its teal tint, dropped, replaced with a swept cord along the same path |
| Black crack in the lowest plate of the left pauldron, although symmetry was on | Right one kept and mirrored |
| Back of the helm closed and low, through every tied hairstyle | Arch cut out, edge closed with a stitched leather roll |
| Crown too narrow for her hair | Widened above the brow |
| The bust's grey painted inside the helm | Recoloured as lining |
| Gear used a fifth of its sheet | Unwrapped islands packed again at one scale, now about half, and 2K became 1K |
| Metal half as bright as the forged pieces (0.23 against 0.47) and duller, copper nearly brown | Graded: metal up by 55%, roughness down by 20%, copper warmed |
| Rivets and laces too small to see far off | Left off the lower levels by size |

Good as delivered: the silhouette, real overlap between plates, separate clean shells, believable wear.

## Which bone wears a pauldron

The upper arm. Poses recorded from the running game decided it, measured on the final shape with `salvor_check.py fit`. The first number is the share of the plates' outside that her clothes swallow, without the cape, in the worst frame. The second is how much of the outer upper arm stays under a plate. The collarbone figures used the first placement, 2 cm further in.

| | Upper arm, first placement | Upper arm, final | Collarbone, first placement |
|---|---|---|---|
| Standing | 8.8%, 100% | 3.6%, 100% | 6.0%, 70% |
| Bow drawn | 7.6%, 100% | 4.9%, 100% | 12.9%, 61% |
| Thrust | 8.1%, 100% | 3.6%, 100% | 13.2%, 59% |
| Dodge | 9.8%, 100% | 5.8%, 100% | 12.6%, 56% |
| Sprint | 11.2%, 100% | 8.3%, 100% | 12.0%, 56% |

On the collarbone the plates stay tidy at the neck, but the arm comes out through them. `upperarm_twist_01` removes up to 28 degrees of roll in a thrust and next to none elsewhere, so it was not worth the risk at low detail.

**Shared weights.** With all weight on the arm, a backswing rolled the plate forward and bared the back of the shoulder. Now the inner edge, next to the neck, follows the collarbone by half. The share fades to nothing over 16 cm, so the lower plates still follow the arm alone. Measured on recorded poses, as the share of the shoulder covered at rest that is still covered in the worst frame:

| | Arm only | Shared |
|---|---|---|
| Bow drawn | 77% | 79% |
| Thrust | 77% | 82% |
| Sprint, from the side | 79% | 83% |
| Sprint, from behind | 85% | 90% |

The plates bend by up to 1.4 cm in those frames, and the cloth swallows slightly less of them. More collarbone than this brings the arm out through the plates.

## In the game

Seen in `results/armorlook-20270101-142000` and, without the cape, `armorlook-20270101-142839`.

- **Helm.** No clipping in any picture, on the first Seeker or with knot, crop, puff, coil and plait. Cropped hair leaves the nape opening looking large and the back wall standing off her head.
- **Cape.** It cut through the lower plates of the left pauldron, worst with the bow drawn. Pauldrons now leave it off.
- **Mantle.** Its frame and cables ran through the top plates. Pauldrons are now left off under it.
- **Backswing.** When an arm goes back in a sprint or before a thrust, its plate rolls forward with it and the back of that shoulder is bare for a few frames. Less since the weights are shared, see above, but the left shoulder still opens at the furthest swing of a sprint. Closing that needs plates that move separately, so a new split of the model or an extra bone.
- **Quiver.** The fletching touches the right pauldron from behind, standing and sprinting.
- **Far level.** At 1,120 triangles the plate edges are ragged. It only shows below 0.07 of the screen.

Not checked: machines and other players beside her, the maul and staves, climbing and being rescued, other lighting, frame cost with twenty players, a packaged build.

## Next time

- Ask for the whole set on one full mannequin, in the Seeker's own arms-down stance. Keep the plain bust wording.
- State an open nape and a wide crown in the prompt. Ask for cords as plain bands and make the braid locally.
- Record the game's poses first. Hand-made poses gave the right bone but the wrong placement.
- Compare metal brightness and roughness with the forged pieces before the first import.
- Split pauldrons so the top plate follows the collarbone and the lower ones the arm. The shells already come apart that way.
- Soft pieces such as coats and leggings should stay on the wardrobe's own route, grown from the Seeker's body with its weights. Use Tripo there for buckles, plates and trim only. This test did not try cloth.

## Rebuild

From `game/unreal`, with the raw GLB decoded to `assets/salvor/work/salvor.glb`:

```
blender -b --factory-startup --disable-autoexec --python scripts/salvor_build.py
python scripts/local_runtime.py salvor_import.py
python scripts/check_armor_look.py
```

`scripts/salvor_check.py look` draws previews without Unreal. `check_armor_look.py --bones` records poses for `salvor_check.py fit`. In a development game the console command `Calyx.ArmorLook epic` shows a quality on your own Seeker, in your own view only. `off` goes back. It is compiled out of Shipping.
