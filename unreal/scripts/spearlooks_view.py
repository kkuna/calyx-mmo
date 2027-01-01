# Looks at a raw generation or a finished spear in Blender. From game/unreal:
#   blender -b --factory-startup --python scripts/spearlooks_view.py -- raw <model.fbx> <out folder>
# Prints size, parts, holes and doubled vertices, writes each packed picture out and renders the model from its sides.
import bpy, bmesh, math, os, sys
from mathutils import Vector
kind, src, out = sys.argv[sys.argv.index('--') + 1:][:3]; src, out = os.path.abspath(src), os.path.abspath(out); os.makedirs(out, exist_ok=True)
bpy.ops.wm.read_factory_settings(use_empty=True); S = bpy.context.scene
bpy.ops.import_scene.fbx(filepath=src) if src.endswith('.fbx') else bpy.ops.import_scene.gltf(filepath=src)
obs = [o for o in S.objects if o.type == 'MESH']
for o in obs:
    bm = bmesh.new(); bm.from_mesh(o.data); bm.transform(o.matrix_world); bmesh.ops.triangulate(bm, faces=bm.faces)
    c = [v.co for v in bm.verts]; lo = [min(v[i] for v in c) for i in range(3)]; hi = [max(v[i] for v in c) for i in range(3)]
    print('VIEW', o.name, 'tris', len(bm.faces), 'verts', len(c), 'lo', [round(x, 4) for x in lo], 'hi', [round(x, 4) for x in hi], 'uv', [u.name for u in o.data.uv_layers], 'mats', [m.name for m in o.data.materials])
    bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=1e-5); bm.verts.ensure_lookup_table()
    edge = sum(e.is_boundary for e in bm.edges); bad = sum(len(e.link_faces) > 2 for e in bm.edges); seen = set(); parts = []
    for v in bm.verts:
        if v in seen: continue
        stack, n, zs = [v], 0, []; seen.add(v)
        while stack:
            q = stack.pop(); n += 1; zs.append(q.co.z)
            for e in q.link_edges:
                w = e.other_vert(q)
                if w not in seen: seen.add(w); stack.append(w)
        parts.append((n, round(min(zs), 3), round(max(zs), 3)))
    print('VIEW welded verts', len(bm.verts), 'open edges', edge, 'edges with 3+ faces', bad, 'parts', len(parts), sorted(parts, reverse=True)[:24]); bm.free()
for im in bpy.data.images:
    if im.size[0]:
        im.filepath_raw = os.path.join(out, bpy.path.clean_name(im.name) + '.png'); im.file_format = 'PNG'; im.save(); print('VIEW picture', im.name, im.size[:], im.colorspace_settings.name)
w = bpy.data.worlds.new('w'); S.world = w; w.use_nodes = True; w.node_tree.nodes['Background'].inputs[0].default_value = (.55, .6, .68, 1); w.node_tree.nodes['Background'].inputs[1].default_value = .7
sun = bpy.data.objects.new('sun', bpy.data.lights.new('sun', 'SUN')); sun.data.energy = 3.5; sun.rotation_euler = (.8, .2, .6); S.collection.objects.link(sun)
cam = bpy.data.objects.new('cam', bpy.data.cameras.new('cam')); cam.data.type = 'ORTHO'; S.collection.objects.link(cam); S.camera = cam
S.render.engine = 'BLENDER_EEVEE' if 'BLENDER_EEVEE' in [e.identifier for e in S.render.bl_rna.properties['engine'].enum_items] else 'BLENDER_EEVEE_NEXT'
allv = [o.matrix_world @ v.co for o in obs for v in o.data.vertices]; lo = Vector([min(v[i] for v in allv) for i in range(3)]); hi = Vector([max(v[i] for v in allv) for i in range(3)]); mid = (lo + hi) / 2; tall = hi.z - lo.z
def shot(name, yaw, z, span, size):
    d = Vector((math.sin(yaw), -math.cos(yaw), 0)); cam.location = Vector((mid.x, mid.y, z)) + d * 5; cam.rotation_euler = (math.pi / 2, 0, yaw); cam.data.ortho_scale = span
    S.render.resolution_x, S.render.resolution_y = size; S.render.filepath = os.path.join(out, name + '.png'); bpy.ops.render.render(write_still=True)
for i, yaw in enumerate((0, math.pi / 2)): shot(f'whole{i}', yaw, mid.z, tall * 1.03, (400, 1600))
for i, yaw in enumerate((0, math.pi / 2, math.pi)): shot(f'head{i}', yaw, hi.z - tall * .19, tall * .4, (700, 1100))
shot('mid', 0, mid.z - tall * .05, tall * .4, (700, 1100)); shot('foot', 0, lo.z + tall * .19, tall * .4, (700, 1100))
