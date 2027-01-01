# The salvage-weaver's shade

Source for `apps/client/public/models/waystation.glb`, the workshop on the waystation terrace. A weaver strips copper spools from creek machines and works the wire into protective cloth. All geometry, cloth patterns and surfaces are generated here. There are no outside assets.

| File | Purpose |
| --- | --- |
| `textures.py` | Draws the two trim sheets: woven cloth, and timber, fibre and metal |
| `kit.py` | Mesh helpers for poles, boards, rope, turned parts and cloth |
| `build.py` | Models the workshop, bakes contact shading and exports it |
| `preview.py` | Renders the finished GLB over grey stand-ins for the masonry |

## Rebuild

Needs Blender 5.3. Run from the repository root in PowerShell:

```powershell
$blender = "C:\Program Files\Blender Foundation\Blender 5.3\blender.exe"
& $blender --background --factory-startup --disable-autoexec --python-exit-code 1 --python art/waystation/build.py
& $blender --background --factory-startup --disable-autoexec --python-exit-code 1 --python art/waystation/preview.py -- approach stair bench
```

The build writes three files:

- `apps/client/public/models/waystation.glb`
- `packages/shared/src/waystationCanopy.ts`, a coarse copy of the canopy for camera collision
- `.artifacts/waystation/waystation.blend`, an ignored working copy. Edits made there are lost on the next build.

It also prints the file size, draw count and lowest headroom over each walkable surface. Leave out the view names to render every preview into `.artifacts/waystation/`.

## Placement

Metres, Y up, origin at the centre of the terrace floor. The stair is at -X and the high wall at +X. `buildWaystation` in `packages/shared/src/arena.ts` owns the world position, yaw and colliders, so a moved pole or bench must change there too.

Keep the file under 1.8 MB with two draws. Vertex colours hold dye and baked shading and multiply the base colour texture. Normals use `KHR_mesh_quantization` and textures use `EXT_texture_webp`. Three.js reads both without an extra decoder.
