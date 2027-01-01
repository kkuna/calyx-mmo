# Fitting gear to the Seeker

A local Blender copy of the clothed Seeker, for building helmets, guards, packs and weapons without generating anything. It is built from the game's own source, so nothing here repeats a measurement.

## Build

From the repository root, with the installed Node 22 and Blender 5.3. It works offline and takes about ten seconds.

```powershell
node --import tsx art/fit/build.ts
```

Run it again whenever the Seeker changes. It prints `FIT READY` with the head it used, or stops with the reason and a non-zero exit code. Set `BLENDER` if Blender is installed elsewhere.

| Head | Command |
| --- | --- |
| `seeker-head.glb` from `apps/client/public/models/`, or the modelled proxy if that file is missing | no option |
| A candidate that has not shipped yet | `--head path/to/head.glb` |
| The proxy, for comparison | `--head proxy` |

Add `--out path/to/folder` to write somewhere else and leave the standard guide alone.

A sculpted head must look along -Z, match the skull's height and have its eyelids at the eye joints, or the build stops.

The results go to the ignored `.artifacts/fit/`:

- `fit.blend` is the guide. **Every build overwrites it**, so keep gear in its own file.
- `preview.png` shows the front, right, back and left as worn in the game, then the same views with joints (orange), fitting surfaces (teal) and mounts (red X, green Y, blue Z).
- `measurements.json` lists joints, mounts and clearance bounds in the game's axes, at modelling height. `worn_shift` lists the joints the game carries somewhere else, and by how much.

## Two heights for the head

The head is **modelled** round a skull at 1.69 m and **worn 30 mm lower**, which gives the Seeker a neck of natural length. `HEAD_SEAT` in `skeleton.ts` sets the drop. It moves the head joint only, and everything hung on that joint follows: face, eyes, hair, headwrap, crown and the helm, brow and ear mounts.

| Armature setting | What you see | Use it to |
| --- | --- | --- |
| **Pose Position**, as the file opens | The Seeker standing in the game | Judge proportions, and clearance between head and shoulders |
| **Rest Position** | Everything at modelling height, with a longer neck | Model and export |

To switch, show the **Rig** collection, select `Seeker rig` and open its Object Data tab. Below the neck the two are identical.

- Model and export head gear in Rest Position. Gear exported from Pose Position would be lowered twice.
- A helmet, collar or shoulder piece must also clear its neighbours in Pose Position, where the gap is 30 mm smaller.
- Clearing the pose with Pose > Clear Transform > All lifts the head. Reopen the file, or set the `head` joint's local Z to -0.03 m.

## What is inside

The file opens on the dressed Seeker alone. Click the eye beside a collection to show it.

| Collection | Contents |
| --- | --- |
| Body, Outfit | One object per equipment slot, with the game's skin weights. The bow, blade, spear and shield are separate. Hide the slot a new piece replaces. |
| Rig (hidden) | Every joint under its name in `skeleton.ts`, fingers and folding weapon parts included. Pose it to check clearance. Cloth stays still because the game simulates it. |
| Mounts (hidden) | Arrows riding their joint. **Y points away from the body and Z points up.** Most rest on the clothed surface. `mount helm` is the centre of the skull. |
| Guides (hidden) | The smooth surfaces the game's own gear is laid on: skull, brow line, torso and bracers |
| Hulls (hidden) | Convex clearance around each body part. Hard plates outside it cannot cut into that part at rest. |
| Examples (hidden) | The Reed crown and Spool guards as worn |

`mount bow` is the bow's own frame: the origin is on the string, Z runs along the bow and X points to the riser. Its Y faces the back. `mount spear`, `mount shield` and `mount arrow` are the exact points those weapons turn about, lie along the same axis and face out behind the back. The weapons are shown as stowed: the spear shut and the shield folded. `mount palm` rests on the inside of each glove. Opposite sides are turned, not mirrored, so mirror a right-hand piece across X to make the left.

## Make a piece

Blender shows the Seeker facing +Y, so its Front view shows the character's back. The glTF exporter's default **+Y Up** returns everything to the game's metres, Y up, facing -Z. Model in place on the body, in Rest Position, and apply transforms before export.

```python
import os
import bpy
work = os.path.abspath('.artifacts')  # run from the repository root
with bpy.data.libraries.load(os.path.join(work, 'fit', 'fit.blend'), link=False) as (fit, want):
    want.collections = ['Body', 'Outfit', 'Rig', 'Mounts', 'Guides']
for collection in want.collections:
    bpy.context.scene.collection.children.link(collection)
rig = bpy.data.objects['Seeker rig']
rig.data.pose_position = 'REST'  # modelling height
bpy.context.view_layer.update()
mount = bpy.data.objects['mount guard.R']
bpy.ops.mesh.primitive_cube_add(size=1)
plate = bpy.context.object
plate.matrix_world = mount.matrix_world
plate.dimensions = (0.07, 0.006, 0.12)
bpy.ops.object.transform_apply()
bpy.ops.export_scene.gltf(filepath=os.path.join(work, 'plate.glb'), use_selection=True)

# See it worn: hang it on its joint, then stand the Seeker up as in the game.
placed = plate.matrix_world.copy()
plate.parent, plate.parent_type, plate.parent_bone = rig, 'BONE', mount['joint']
bpy.context.view_layer.update()
plate.matrix_world = placed
rig.data.pose_position = 'POSE'
bpy.ops.wm.save_as_mainfile(filepath=os.path.join(work, 'plate.blend'))
```

Save that as a script and run it with `--background --factory-startup --disable-autoexec --python-exit-code 1 --python`. In the game a rigid piece follows the same joint, stored in `mount['joint']`. The script copies the guide into your file, so repeat it after rebuilding the guide. For cloth or hide, copy weights from the matching outfit object with a Data Transfer modifier.

Check the finished piece in a turn, stride, jump and roll in the game. The guide only covers the rest pose and poses you set by hand.
