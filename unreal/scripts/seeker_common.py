"""Shared pieces for the Seeker art scripts. Runs inside Blender 5.3.

Scene space: 1 unit = 1 cm, Z up, facing -Y, +X is the character's left.
Unreal mesh space is the same with Y flipped, which is what its FBX importer does to every position and rotation.
"""
import json, sys
from pathlib import Path
import bpy, numpy as np
from mathutils import Matrix, Quaternion, Vector
ROOT = Path(__file__).resolve().parents[1]
ART = ROOT / 'assets/seeker'
SRC, WORK, QA, OUT = (ART / n for n in ('source', 'work', 'qa', 'import'))
REF = json.loads((SRC / 'manny_refpose.json').read_text())
BONE = {b['name']: b for b in REF}
FLIP = Matrix.Diagonal((1, -1, 1, 1))

def at(name):
    """A bone's position in scene space."""
    x, y, z = BONE[name]['t']; return Vector((x, -y, z))
def frame(b):
    """A bone's rest matrix in scene space, axes exactly as Unreal will read them back."""
    x, y, z, w = b['q']
    return FLIP @ Matrix.Translation(b['t']) @ Quaternion((w, x, y, z)).to_matrix().to_4x4() @ FLIP
def reset():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    u = bpy.context.scene.unit_settings; u.system = 'METRIC'; u.scale_length = 0.01
def args(): return sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else []

def armature():
    """Manny's 89 bones under the name Unreal strips on import."""
    data = bpy.data.armatures.new('Armature'); rig = bpy.data.objects.new('Armature', data); bpy.context.scene.collection.objects.link(rig)
    bpy.context.view_layer.objects.active = rig; bpy.ops.object.mode_set(mode='EDIT')
    for b in REF:
        e = data.edit_bones.new(b['name']); e.head = (0, 0, 0); e.tail = (0, 4, 0); e.matrix = frame(b); e.length = 4
        if b['parent'] >= 0: e.parent = data.edit_bones[REF[b['parent']]['name']]
    bpy.ops.object.mode_set(mode='OBJECT'); return rig

def bind(ob, rig):
    ob.parent = rig; ob.matrix_parent_inverse = Matrix(); m = ob.modifiers.new('Armature', 'ARMATURE'); m.object = rig

def set_weights(ob, W, names):
    """W is vertices x len(names). Keeps the four strongest and normalises."""
    W = W.copy(); n = len(names); drop = np.argsort(-W, 1)[:, 4:]; np.put_along_axis(W, drop, 0, 1); W[W < 0.01] = 0; W /= W.sum(1, keepdims=True)
    ob.vertex_groups.clear()
    for j, name in enumerate(names):
        g = ob.vertex_groups.new(name=name); q = np.round(W[:, j] * 255).astype(int)
        for v in np.unique(q):
            if v: g.add(np.nonzero(q == v)[0].tolist(), v / 255, 'REPLACE')

def export(path, rig, parts):
    bpy.ops.object.select_all(action='DESELECT')
    for o in [rig, *parts]: o.select_set(True)
    bpy.context.view_layer.objects.active = rig; path.parent.mkdir(parents=True, exist_ok=True)
    bpy.ops.export_scene.fbx(filepath=str(path), use_selection=True, object_types={'ARMATURE', 'MESH'}, global_scale=1, apply_unit_scale=True, apply_scale_options='FBX_SCALE_NONE',
        axis_forward='Y', axis_up='Z', use_space_transform=True, bake_space_transform=False, add_leaf_bones=False, primary_bone_axis='Y', secondary_bone_axis='X',
        use_armature_deform_only=False, bake_anim=False, mesh_smooth_type='FACE', use_tspace=True, path_mode='STRIP', use_mesh_modifiers=False)

def view(array): return np.ascontiguousarray(array)
def points(mesh): a = np.empty(len(mesh.vertices) * 3, np.float32); mesh.vertices.foreach_get('co', a); return a.reshape(-1, 3)
def put(mesh, P): mesh.vertices.foreach_set('co', P.astype(np.float32).ravel()); mesh.update()
