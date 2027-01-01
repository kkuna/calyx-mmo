"""Turns the exported Bellow-Bull into skinned FBX files, one per level of detail. Runs in Blender 5.3, about a minute.

Follows fanear_build.py.

blender -b --factory-startup --python-exit-code 1 --python scripts/bull_build.py

Reads assets/bull/export, writes assets/bull/import/SKM_Bull.fbx (level 0), SKM_Bull_LOD1.fbx and _LOD2.fbx, then
reads each one back and compares it. Scene space is 1 unit = 1 cm with Z up; Unreal flips Y on import, which gives
(x forward, y right, z up) from the exporter's (x, up, left).

One bone per moving part, bu00 upwards in the order of EBone in BullPose.h, all directly under the root. They rest
unturned at their joints. The material looks everything up, so the vertices carry numbers and no pictures:
  UV0  (x + .37 left, up + .21 left) where the vertex was modelled, in metres
  UV1  (left, row in the surface table)
  UV2  (|nx|, |nup|) of the modelled normal
  UV3  (openness to the sky, how much of an edge it is)
"""
import json
from pathlib import Path
import bpy, numpy as np
ART = Path(__file__).resolve().parents[1] / 'assets/bull'; INFO = json.loads((ART / 'export/bull.json').read_text()); REST = np.array(INFO['rest']); N = len(REST)
def path(l): return ART / ('import/SKM_Bull%s.fbx' % ('_LOD%d' % l if l else ''))
def load(l):
    n, t = INFO['lods'][l]['vertices'], INFO['lods'][l]['triangles']; raw = (ART / ('export/bull.lod%d.bin' % l)).read_bytes(); o = 0; out = []
    for kind, width, count in (('<f4', 3, n), ('<f4', 3, n), ('<f4', 3, n), ('<u4', 2, n), ('<f4', 2, n), ('<u4', 3, t)): out.append(np.frombuffer(raw, kind, count * width, o).reshape(-1, width)); o += count * width * 4
    assert o == len(raw), 'the .bin does not match bull.json: run export_bull.ts'
    return out
def scene(v): return np.stack([v[..., 0], v[..., 2], v[..., 1]], -1)
def joint(i): return REST[i][9] , -REST[i][10], REST[i][11]
def reset(): bpy.ops.wm.read_factory_settings(use_empty=True); u = bpy.context.scene.unit_settings; u.system = 'METRIC'; u.scale_length = 0.01

def build(l):
    P, Nr, data, bones, weights, tris = load(l); reset(); name = path(l).stem
    me = bpy.data.meshes.new(name); ob = bpy.data.objects.new(name, me); bpy.context.scene.collection.objects.link(ob); T = tris[:, ::-1]
    me.vertices.add(len(P)); me.vertices.foreach_set('co', (scene(P) * 100).astype(np.float32).ravel())
    me.loops.add(T.size); me.loops.foreach_set('vertex_index', T.ravel().astype(np.int32)); me.polygons.add(len(T)); me.polygons.foreach_set('loop_start', np.arange(0, T.size, 3, dtype=np.int32)); me.update(calc_edges=True)
    x, y, z = P.T; L = T.ravel()
    for uv, u, v in (('Rest', x + .37 * z, y + .21 * z), ('Surface', z, data[:, 0]), ('RestNormal', abs(Nr[:, 0]), abs(Nr[:, 1])), ('Age', data[:, 2], data[:, 1])): me.uv_layers.new(name=uv).data.foreach_set('uv', np.stack([u, 1 - v], 1)[L].astype(np.float32).ravel())  # Unreal's importer stores 1 - v
    me.polygons.foreach_set('use_smooth', np.ones(len(T), bool)); me.normals_split_custom_set_from_vertices(scene(Nr).astype(np.float32)); me.materials.append(bpy.data.materials.new('M_Bull'))
    arm = bpy.data.armatures.new('Armature'); rig = bpy.data.objects.new('Armature', arm); bpy.context.scene.collection.objects.link(rig); bpy.context.view_layer.objects.active = rig; bpy.ops.object.mode_set(mode='EDIT')
    def bone(n, at, parent=None): e = arm.edit_bones.new(n); e.head = at; e.tail = (at[0], at[1] + 8, at[2]); e.roll = 0; e.parent = parent; return e
    root = bone('root', (0, 0, 0))
    for i in range(N): bone('bu%02d' % i, joint(i), root)
    bpy.ops.object.mode_set(mode='OBJECT'); ob.parent = rig; ob.modifiers.new('Armature', 'ARMATURE').object = rig
    for i in range(N):
        g = ob.vertex_groups.new(name='bu%02d' % i); w = np.where(bones[:, 0] == i, weights[:, 0], 0) + np.where((bones[:, 1] == i) & (weights[:, 1] > 0), weights[:, 1], 0); q = np.round(w * 255).astype(int)
        for v in np.unique(q):
            if v: g.add(np.nonzero(q == v)[0].tolist(), v / 255, 'REPLACE')
    path(l).parent.mkdir(parents=True, exist_ok=True); bpy.ops.object.select_all(action='DESELECT'); rig.select_set(True); ob.select_set(True); bpy.context.view_layer.objects.active = rig
    bpy.ops.export_scene.fbx(filepath=str(path(l)), use_selection=True, object_types={'ARMATURE', 'MESH'}, global_scale=1, apply_unit_scale=True, apply_scale_options='FBX_SCALE_NONE', axis_forward='Y', axis_up='Z', use_space_transform=True, bake_space_transform=False,
        add_leaf_bones=False, primary_bone_axis='Y', secondary_bone_axis='X', use_armature_deform_only=False, bake_anim=False, mesh_smooth_type='FACE', use_tspace=False, path_mode='STRIP', use_mesh_modifiers=False)

def verify(l):
    """Reads the file back the way anything else would, and holds it to the export."""
    P, Nr, data, bones, weights, tris = load(l); reset(); bpy.ops.import_scene.fbx(filepath=str(path(l)), use_custom_normals=True)
    ob = next(o for o in bpy.data.objects if o.type == 'MESH'); rig = next(o for o in bpy.data.objects if o.type == 'ARMATURE'); me = ob.data; M = np.array(ob.matrix_world); A = np.array(rig.matrix_world)
    co = np.empty(len(me.vertices) * 3, np.float32); me.vertices.foreach_get('co', co); co = co.reshape(-1, 3) @ M[:3, :3].T + M[:3, 3]; off = float(abs(co - scene(P) * 100).max())
    far = max(float(abs((A @ np.array([*rig.data.bones['bu%02d' % i].head_local, 1]))[:3] - np.array(joint(i))).max()) for i in range(N))
    n = np.empty(len(me.loops) * 3, np.float32); me.corner_normals.foreach_get('vector', n); li = np.empty(len(me.loops), np.int32); me.loops.foreach_get('vertex_index', li); n = n.reshape(-1, 3) @ M[:3, :3].T; n /= np.linalg.norm(n, axis=1, keepdims=True); bend = float(np.quantile((n * scene(Nr)[li]).sum(1), .001))
    tri = li.reshape(-1, 3); face = np.cross(co[tri[:, 1]] - co[tri[:, 0]], co[tri[:, 2]] - co[tri[:, 0]]); out = float(((face * scene(Nr)[tri].sum(1)).sum(1) > 0).mean())
    uv = np.empty(len(me.loops) * 2, np.float32); me.uv_layers[1].data.foreach_get('uv', uv); ids = float(abs(1 - uv.reshape(-1, 2)[:, 1] - data[li, 0]).max())
    print('BULL level %d: %d triangles, %d bones. Off by: vertex %.4f cm, joint %.4f cm, surface %.4f. Normals %.4f, faces outward %.4f, %.1f MB' % (l, len(me.polygons), len(rig.data.bones), off, far, ids, bend, out, path(l).stat().st_size / 1e6))
    assert len(me.polygons) == len(tris) and len(rig.data.bones) == N + 1 and len(me.uv_layers) == 4 and off < .01 and far < .01 and ids < .01 and bend > .99 and out > .97, 'the FBX does not match the export'

if __name__ == '__main__':
    for l in range(3): build(l); verify(l)
    print('BULL BUILD OK')
