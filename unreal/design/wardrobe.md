# The armour wardrobe

Five slots, two designs in each, mixed freely. The woven set is soft, bright and ragged at the edges. The foundry set is dark forged plate with heat colours and a little furnace light. Both keep dyed cloth in view, so the player's colour reads from behind.

| Slot | 1, woven | 2, foundry |
| --- | --- | --- |
| Head | Reed Crown (from `design/fitting.md`) | Forge Visor: a smith's half helm, mask tipped up, face and tied hair clear |
| Chest | Weaver Coat, with reed epaulettes and a woven yoke | Foundry Cuirass, with spaulders, back plate, hip lames and dyed kilt |
| Gloves | Copper Guards (from `design/fitting.md`) | Bull Gauntlets: bell cuff, bellows wrist, hoof knuckles, horn stubs |
| Legs | Reed Gaiters | Furnace Greaves |
| Back | Reed Charm, with two streamers | Scrap-Hound Mantle (from `design/hound.md` and `design/seeker.md`) |

0 is the clothed base in every slot. The chest's shoulder pieces, yoke and back plate are a separate mesh, left off under the mantle, which covers the same place.

**Better quality changes two pieces.** A Forge Visor of rare or epic quality shows the salvor's helm, and a Foundry Cuirass of rare or epic quality shows the salvor's pauldrons in place of the spaulders. Epic adds violet glaze and cord and gilded copper to the same meshes. Common and uncommon keep the pieces above. The chest itself stays the same. `CalyxGearLooks.cpp` holds the rule, [armor-looks.md](../../art/armor-looks.md) the reasons.

Any shoulder piece leaves the cape off. The mantle leaves every shoulder piece off. A hidden helmet stays hidden at every quality.

`USeekerWardrobe` loads the salvor pieces at startup, but not in a commandlet. Unreal refuses to rewrite a material that a class already holds, and the import would crash.

## Where it lives

| Path | Purpose |
| --- | --- |
| `scripts/wardrobe_pieces.py` | The designs |
| `scripts/wardrobe_build.py` | Fits them to her clothes, bakes shade, wear and weights, paints the cloth, writes the files |
| `scripts/wardrobe_kit.py` | FBX, PNG, posing and the small preview renderer |
| `scripts/wardrobe_check.py` | Reads the files back, measures fit, draws previews into `assets/wardrobe/qa/` |
| `scripts/wardrobe_import.py` | Makes `/Game/Hunt/Wardrobe` |
| `assets/wardrobe/import/` | What the import reads. Keep it in Git |
| `assets/wardrobe/source/charts.json` | Where each woven part sits on the cloth sheets |
| `Calyx/Source/Calyx/SeekerWardrobe.*` | Wears the pieces. `USeekerAppearanceComponent` owns it |

Everything new is made by these scripts. Nothing was generated or downloaded.

## Import

Run `seeker_import.py` and `fitting_import.py` first if their assets are missing. Then, from `game/unreal` with no other Calyx process open:

```powershell
python scripts/local_runtime.py wardrobe_import.py
```

It ends with `WARDROBE IMPORT OK`. It stops if the bones, bind pose, material slots, triangle count or place of any mesh is wrong.

## Rebuild and check

Plain processor work with Blender's Python. Blender itself is not started. One process at a time, a little under 1 GB.

```powershell
$py = "C:\Program Files\Blender Foundation\Blender 5.3\5.3\python\bin\python.exe"
& $py scripts/wardrobe_build.py                  # everything, or name pieces: WeaverCoat ReedCharm
& $py scripts/wardrobe_build.py sheets           # after a woven part changes size: then rebuild every piece
& $py scripts/wardrobe_check.py files
& $py scripts/wardrobe_check.py fit run          # bind, relaxed, bow, run or crouch
& $py scripts/wardrobe_check.py look weaver foundry stride
```

## Materials

| Slot | Surface |
| --- | --- |
| `M_WardrobeCloth` | The drape's recipe and parameter names on new sheets, so `USeekerAppearanceComponent::Tint` dyes it |
| `M_WardrobeForged` | The mantle's painted metals and leather. Heat colour, glow, shade and bare edges come from the mesh |
| `M_Fitting` | The loom pieces' reeds, cords, copper and enamel, unchanged |

UV0 is the surface. UV1 is phase and looseness on cloth, palette column and looseness on reeds, heat and glow on metal. UV2 is shade and wear. Dye never reaches metal, reeds or leather.

## Limits to keep

- The mantle's yoke lies within half a centimetre of her back. Coat and cuirass stay under about 0.4 cm thick there, and the cuirass stops at 133.5 cm.
- The visor's rim is high at the nape, clear of every tied hairstyle.
- Front skirt panels follow the thigh from the hip. With less weight her thigh guard comes through when a knee lifts.
- The iron uses only the clean part of the mantle's sheet. Stretched over a plate, its rust looked like camouflage.
- The previews approximate Unreal's light. Judge final brightness in the game.
