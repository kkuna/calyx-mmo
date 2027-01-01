# Looks for the Hunter Bow

Loot quality shows on the bow itself, in the hand, on the back and on the gear screen, for the owner and everyone else. All four looks are made locally by one script, from curves and painted by rule. No Tripo credits were used. How the game picks a look is in [README.md](README.md#looks-for-gear-quality).

| | Common | Rare | Epic |
|---|---|---|---|
| Reads as | Plain worn stave, tan cord at the tips, brown hide grip, horn nocks, a hide patch on the lower limb | The same bow lacquered dark, blue wraps between copper bands on the tips, the limbs and the grip, copper nocks, two blue tassels | Each limb forks round a lit turquoise rod and closes again under a steel tip that whips forward. Copper horns, violet tips and grip, two violet tassels |
| Triangles near, from 7 m, from 18 m | 1,548 / 668 / 234 | 2,276 / 1,136 / 482 | 2,320 / 1,456 / 708 |
| Widest, seen from behind | 5 cm | 7 cm, with the tassel | 16 cm across the horns |
| Sheets | three at 1K | three at 1K | three at 1K |

Uncommon costs one material instance and nothing else: the cord, the grip and two bands of worn paint on the limbs turn green under a mask in the alpha of the Surface sheet.

The earlier `SM_Bow` has 2,326 triangles, three materials and no lighter versions. Each look here is one material and one draw.

**Why no Tripo.** A bow is a few sweeps along one line, and that line has to end exactly where the game draws the string. The budget of 2,326 triangles is a quarter of what the spear's Epic has. A generated bow would have needed its limbs bent, its parts replaced and two thirds of its triangles removed.

## Proportions

Centimetres in the bow's own space: the grip at the origin, +X towards the target, +Z up the limbs.

| | |
|---|---|
| Ends of the limbs | 70 above and below the grip, as before |
| Nock | 66 above and below, 15.5 behind. The groove's back wall is there, to within a millimetre |
| Grip | -11 to 11, 3 to 4 thick, like the old one |
| Wraps at the tips | 46 to 61 |
| Uncommon's paint | 19 to 33 on both limbs |
| Epic's window | 21 to 47, 9 wide |

The old limb passed 1.8 cm in front of the string. The new ones touch it. `UpdateGear` in `CalyxCharacter.cpp` pulls the string's ends 5 cm back at full draw while the limbs stay still, so they part there, as they always have.

## How it is made

- **One line, many layers.** `Line` holds the middle, depth and width of a limb by height. Limb, wraps, bands and nock are all sleeves on it.
- **Every level bends at its own few heights**, and all layers of that level follow the same bent line. The first try sampled each sleeve by itself, and from 7 m the wraps sank into the limb.
- **Relief is painted.** Cord, hide, hammer marks and grain are heights, turned into the normal map. The mesh only has to carry the outline.
- **The paint knows where it is.** Each texel gets its place on the bow, its distance along and around the piece and the distance to the piece's end. Wear sits on the edges, grooves near the rims.
- Strands of a tassel share one patch of the sheet.

## Rebuild

From `game/unreal`:

```
set PY="C:/Program Files/Blender Foundation/Blender 5.3/5.3/python/bin/python.exe"
%PY% scripts/bowlooks_build.py
blender -b --factory-startup --python scripts/bowlooks_look.py -- side back belly tip grip lods
python scripts/local_runtime.py bowlooks_import.py
python scripts/check_gear_looks.py --weapon HunterBow
python scripts/check_look_peers.py
```

A build takes about 8 seconds a look, and the three can run side by side. The pictures take 7 seconds. The import borrows the spear's importer, replaces `/Game/Hunt/HunterBow` only and ends with `SPEARLOOKS IMPORT OK`. In a development build, `Calyx.GearLook HunterBow Epic` in the console shows a quality on your own bow, in your own view. `Off` goes back to what you have equipped.

## What the game showed

Captures are in `unreal/results/gearlooks-20270101-170255-hunterbow`, which is not in Git.

- **On the back** the whole bow faces the player. This is the best view it has. Green, blue and violet read at once, and Epic's two open leaves of light change the outline.
- **Drawing,** the upper limb stands beside her head and shows its dye, or the lit rod on Epic.
- **In hand at rest** the bow lies flat across her hip. One limb shows past the leg, so the cue at the tip does the work.
- **From the front at rest** it is seen end on and only a dark line shows. This is the weakest view, as it was with the old bow.
- **At full draw** the string stands 5 cm clear of the tips. That comes from the game's string, not the mesh, and it is the worst thing left.

The first pass was too loud. All three dyes came down by a third, the common wood lost its bone colour, and Epic's steel spine went dark because it mirrored the sun as two white lines. Pale stitches on every turn of the grip mixed into a lighter blue and violet from a few metres, so every other turn has none.

## Next time

- Check a dye in the meadow before finishing the small marks on it. Full daylight there lifts a colour by about a stop over Blender's neutral view.
- Keep pale marks off a dyed grip, or make them larger than a centimetre.
- Bend the limbs in the material at full draw, or move the string's ends less. Either one closes the gap for every look.
