"""Turns the exported Reedbinder into a skinned FBX. Runs in Blender 5.3, a few seconds.

blender -b --factory-startup --python-exit-code 1 --python scripts/reedbinder_build.py

Reads assets/reedbinder/export/machine.bin|json, writes assets/reedbinder/import/SKM_Reedbinder.fbx, then reads the FBX
back and compares it. Scene space is 1 unit = 1 cm with Z up. Unreal flips Y on import, which gives (x, -z, y) from the
web client's (x, y, z). That is the mapping in Reedbinder.cpp.

Each moving part has one bone, rb00 to rb57 in the order of EBone in ReedbinderMotion.h, all directly under the root.
The material looks everything up, so the vertices carry numbers and no pictures:
  UV0  (x + .37 z, y + .21 z) where the vertex was modelled, in metres. Sheared so no face collapses to a line
  UV1  (z, row in the surface table)
  UV2  (|nx|, |ny|) of the modelled normal, which is all the wear pattern needs
  UV3  (openness to the sky, how much of an edge it is)
"""
import json, sys
from pathlib import Path
import bpy, numpy as np
ART = Path(__file__).resolve().parents[1] / 'assets/reedbinder'; OUT = ART / 'import/SKM_Reedbinder.fbx'
sys.dont_write_bytecode = True; sys.path.insert(0, str(Path(__file__).parent))

def load():
    d = json.loads((ART / 'export/machine.json').read_text()); raw = (ART / 'export/machine.bin').read_bytes(); n, t = d['vertices'], d['triangles']; o = 0; out = []
    for kind, width, count in (('<f4', 3, n), ('<f4', 3, n), ('<f4', 3, n), ('<u4', 2, n), ('<f4', 2, n), ('<u4', 3, t)): out.append(np.frombuffer(raw, kind, count * width, o).reshape(-1, width)); o += count * width * 4
    assert o == len(raw), 'machine.bin does not match machine.json: run export_reedbinder.ts'
    return d, *out
def scene(v): return np.stack([v[..., 0], v[..., 2], v[..., 1]], -1)
def reset():
    bpy.ops.wm.read_factory_settings(use_empty=True); u = bpy.context.scene.unit_settings; u.system = 'METRIC'; u.scale_length = 0.01

def build():
    d, P, N, data, bones, weights, tris = load(); reset()
    me = bpy.data.meshes.new('SKM_Reedbinder'); ob = bpy.data.objects.new('SKM_Reedbinder', me); bpy.context.scene.collection.objects.link(ob)
    T = tris[:, ::-1]  # the change of axes mirrors, so triangles turn round
    me.vertices.add(len(P)); me.vertices.foreach_set('co', (scene(P) * 100).astype(np.float32).ravel())
    me.loops.add(T.size); me.loops.foreach_set('vertex_index', T.ravel().astype(np.int32)); me.polygons.add(len(T)); me.polygons.foreach_set('loop_start', np.arange(0, T.size, 3, dtype=np.int32)); me.update(calc_edges=True)
    x, y, z = P.T; L = T.ravel()
    for name, u, v in (('Rest', x + .37 * z, y + .21 * z), ('Surface', z, data[:, 0]), ('RestNormal', abs(N[:, 0]), abs(N[:, 1])), ('Age', data[:, 2], data[:, 1])):
        me.uv_layers.new(name=name).data.foreach_set('uv', np.stack([u, 1 - v], 1)[L].astype(np.float32).ravel())  # Unreal's importer stores 1 - v
    assert len(me.polygons) == len(tris), 'triangles were lost'
    me.polygons.foreach_set('use_smooth', np.ones(len(T), bool)); me.normals_split_custom_set_from_vertices(scene(N).astype(np.float32)); me.materials.append(bpy.data.materials.new('M_Reedbinder'))
    arm = bpy.data.armatures.new('Armature'); rig = bpy.data.objects.new('Armature', arm); bpy.context.scene.collection.objects.link(rig); bpy.context.view_layer.objects.active = rig; bpy.ops.object.mode_set(mode='EDIT')
    def bone(name, at, parent=None):
        e = arm.edit_bones.new(name); e.head = at; e.tail = (at[0], at[1] + 8, at[2]); e.roll = 0; e.parent = parent; return e
    root = bone('root', (0, 0, 0))
    for i, f in enumerate(d['rest']): bone('rb%02d' % i, tuple(float(v) for v in scene(np.array(f[9:])) * 100), root)
    bpy.ops.object.mode_set(mode='OBJECT'); ob.parent = rig; ob.modifiers.new('Armature', 'ARMATURE').object = rig
    for i in range(len(d['rest'])):
        g = ob.vertex_groups.new(name='rb%02d' % i); w = np.where(bones[:, 0] == i, weights[:, 0], 0) + np.where((bones[:, 1] == i) & (weights[:, 1] > 0), weights[:, 1], 0); q = np.round(w * 255).astype(int)
        for v in np.unique(q):
            if v: g.add(np.nonzero(q == v)[0].tolist(), v / 255, 'REPLACE')
    return d, rig, ob

def export(rig, ob):
    OUT.parent.mkdir(parents=True, exist_ok=True); bpy.ops.object.select_all(action='DESELECT'); rig.select_set(True); ob.select_set(True); bpy.context.view_layer.objects.active = rig
    bpy.ops.export_scene.fbx(filepath=str(OUT), use_selection=True, object_types={'ARMATURE', 'MESH'}, global_scale=1, apply_unit_scale=True, apply_scale_options='FBX_SCALE_NONE', axis_forward='Y', axis_up='Z', use_space_transform=True, bake_space_transform=False,
        add_leaf_bones=False, primary_bone_axis='Y', secondary_bone_axis='X', use_armature_deform_only=False, bake_anim=False, mesh_smooth_type='FACE', use_tspace=True, path_mode='STRIP', use_mesh_modifiers=False)

def verify():
    """Reads the file back the way anything else would, and holds it to the export."""
    d, P, N, data, bones, weights, tris = load(); reset(); bpy.ops.import_scene.fbx(filepath=str(OUT), use_custom_normals=True)
    ob = next(o for o in bpy.data.objects if o.type == 'MESH'); rig = next(o for o in bpy.data.objects if o.type == 'ARMATURE'); me = ob.data; M = np.array(ob.matrix_world); A = np.array(rig.matrix_world)
    co = np.empty(len(me.vertices) * 3, np.float32); me.vertices.foreach_get('co', co); co = co.reshape(-1, 3) @ M[:3, :3].T + M[:3, 3]; off = float(abs(co - scene(P) * 100).max())
    heads = [A @ np.array([*rig.data.bones['rb%02d' % i].head_local, 1]) for i in range(len(d['rest']))]; joint = max(float(abs(h[:3] - scene(np.array(f[9:])) * 100).max()) for h, f in zip(heads, d['rest']))
    n = np.empty(len(me.loops) * 3, np.float32); me.corner_normals.foreach_get('vector', n); li = np.empty(len(me.loops), np.int32); me.loops.foreach_get('vertex_index', li); n = n.reshape(-1, 3) @ M[:3, :3].T; n /= np.linalg.norm(n, axis=1, keepdims=True); bend = float((n * scene(N)[li]).sum(1).min())
    tri = li.reshape(-1, 3); face = np.cross(co[tri[:, 1]] - co[tri[:, 0]], co[tri[:, 2]] - co[tri[:, 0]]); out = float(((face * scene(N)[tri].sum(1)).sum(1) > 0).mean())
    uv = np.empty(len(me.loops) * 2, np.float32); me.uv_layers[1].data.foreach_get('uv', uv); ids = float(abs(1 - uv.reshape(-1, 2)[:, 1] - data[li, 0]).max())
    print('REEDBINDER %d triangles, %d bones, %d uv sets. Off by: vertex %.4f cm, joint %.4f cm, surface %.4f. Worst normal %.4f, faces outward %.4f' % (len(me.polygons), len(rig.data.bones), len(me.uv_layers), off, joint, ids, bend, out))
    assert len(me.polygons) == d['triangles'] and len(rig.data.bones) == len(d['rest']) + 1 and len(me.uv_layers) == 4 and off < .01 and joint < .01 and ids < .01 and bend > .99 and out > .98, 'the FBX does not match the export'
    print('REEDBINDER BUILD OK', OUT, '%.1f MB' % (OUT.stat().st_size / 1e6))

if __name__ == '__main__': d, rig, ob = build(); export(rig, ob); verify()
