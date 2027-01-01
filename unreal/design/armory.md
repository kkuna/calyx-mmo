# Kinetic Shield and quiver

The Arc-Spear's folding shield and the bow's quiver, worn by every Seeker. `USeekerArmoryComponent` draws them on clients. It does not tick, collide or replicate.

Both look the same at every quality. The weapons themselves do not: see [Looks for gear quality](../../art/README.md#looks-for-gear-quality).

- **Spear in hand:** the shield rides folded along the left forearm, about 12 by 43 cm, on a strapped bracket.
- **Guarding:** it swivels upright on a sprung post, then the leaves and tips unfold to 40 by 43 cm. Her fist closes on a bar behind the hub.
- **Bow in hand:** it folds, swings round her side in 0.3 s and hangs beside the quiver, over the slung spear.
- **Charge:** conduits fill outward from the hub, on both faces, so she can read it from behind. A caught blow runs out along them. Pulse Taunt also lights the edges.

The shapes start from the shield of the paused [browser build](../../README.md#threejs-reference) (`apps/client/src/entities/seeker/shield.ts`). The worked back, conduits, bracket, post, bar and quiver are new. Nothing was generated or bought.

## Rebuild

From `game`, then `game/unreal`. Only the last line needs Unreal.

```
node --import tsx unreal/assets/armory/export.mts
blender -b --factory-startup --python scripts/armory_build.py -- sheets mesh
blender -b --factory-startup --python scripts/armory_check.py -- files measure
blender -b --factory-startup --python scripts/armory_check.py -- look guard
python scripts/local_runtime.py armory_import.py
```

- `look` also takes `pieces`, `carry`, `stow` and `far`. Pictures go to `assets/armory/qa`.
- The import replaces `/Game/Hunt/Armory` only: three textures, `M_Armory` and nine `SM_Armory_*` meshes. It checks triangles, size, levels and coordinate sets, and stops on any difference. Success ends with `ARMORY IMPORT OK`.
- Import before starting the game. Without the meshes the component logs a warning and leaves the plain quiver on.

## Calling it

`Present(Dt, bBow, bGuarding, Charge01, Shield01, SwapTime)`, once a frame, after `UpdateGear`. `ACalyxCharacter` already does.

- `Shield01` is the part of Pulse Taunt's shield still left. `SwapTime` is negative outside a swap.
- The shield opens only for `bGuarding`. To open it in Lunge, Taunt or Dome as well, pass true for those actions too.
- The guard needs `hand_l` as the pose sets it: +Y, the back of the hand, is the shield's face, and -Z, the thumb, is its top.
- It hides the component named `Quiver` and takes its place. The enamel trim on her clothes was fitted to that spot.

## Budget

| Triangles | Near | From 7 m | From 18 m |
|---|---|---|---|
| Shield, bracket, post and bar | 29,164 | 14,974 | 5,066 |
| Quiver with arrows | 12,532 | 5,508 | 1,652 |

- One material and two 1K sheets serve every player. Charge, shield, opening and pulse travel as custom primitive data in slots 0 to 3, so equal pieces can still be drawn together.
- At rest the pieces ride their bones and nothing is recalculated. Out of sight the shield goes straight to its place once. A dedicated server creates no pieces.

## Checked offline

- Files: every mesh reads back, faces the right way and matches `armory.json` and the numbers in the component. A second build gave identical files.
- Import: run against a stand-in for Unreal's Python. Every triangle survives Unreal's rule of two faces to an edge.
- Clearance in relaxed, run, strike, ready, thrust and guard poses, with and without spool guards, half open, and on the way to the back: the shield touches nothing.

| Closest approach | cm |
|---|---|
| Cape, folded on the arm | 1.1 |
| Cape, for a moment on the way to the back | 0.5 |
| Slung spear, moving past / at rest | 1.4 / 2.2 |
| Worn spool guards | 2.0 |
| Body, folded / open | 2.6 / 3.9 |

The quiver presses into her coat and trim about as much as the plain one does.

## Look at in the game

The C++ has not been compiled and the import has not run in Unreal. Poses here are models of the real ones, and cloth is still.

1. Guard, seen from her right and from behind: the fist on the bar, and the plate clear of chest and chin when looking far up or down.
2. Swap to the bow while guarding: the shield folds first, so it reaches her back a little after the bow is in hand.
3. Conduits in full sun and at dusk. `Glow` in `M_Armory` sets them, 8 to start with.
4. Turning and landing with the shield on the arm: the cape has little room.
5. Twenty Seekers together: draw calls, and the switches at 7 and 18 m.

To move the shield, change the numbers at the top of `SeekerArmoryComponent.cpp` and run `files measure` again. The check reads them from there.
