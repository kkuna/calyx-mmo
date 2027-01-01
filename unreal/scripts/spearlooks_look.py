# Renders the finished looks side by side. From game/unreal, after spearlooks_build.py:
#   blender -b --factory-startup --python scripts/spearlooks_look.py -- whole head back grip lods
import bpy, math, os, sys
from mathutils import Vector, Matrix
A = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'assets', 'arcspear')); QA = os.path.join(A, 'qa'); os.makedirs(QA, exist_ok=True); bpy.ops.wm.read_factory_settings(use_empty=True); S = bpy.context.scene; L = {}
for k in ('Common', 'Rare', 'Epic'):
    with bpy.data.libraries.load(os.path.join(A, 'work', k + '.blend')) as (a, b): b.objects = [n for n in a.objects if n.startswith(k)]
    for o in b.objects: S.collection.objects.link(o); L[k, int(o.name.split('lod')[1][0])] = o; o.hide_render = True
w = bpy.data.worlds.new('w'); S.world = w; w.use_nodes = True; w.node_tree.nodes['Background'].inputs[0].default_value = (.5, .58, .7, 1)
for rot, e in (((.7, .3, .5), 3.5), ((1.2, -.4, -2.2), 1.2)): s = bpy.data.objects.new('sun', bpy.data.lights.new('sun', 'SUN')); s.data.energy = e; s.rotation_euler = rot; S.collection.objects.link(s)
cam = bpy.data.objects.new('cam', bpy.data.cameras.new('cam')); cam.data.type = 'ORTHO'; S.collection.objects.link(cam); S.camera = cam; cam.data.clip_end = 2000; cam.location = (0, -600, 0); cam.rotation_euler = (math.pi / 2, 0, 0)
S.render.engine = 'BLENDER_EEVEE' if 'BLENDER_EEVEE' in [e.identifier for e in S.render.bl_rna.properties['engine'].enum_items] else 'BLENDER_EEVEE_NEXT'
# Spear space (X up the shaft, Y across, Z through) is left-handed. Shown with X up and Y to the right, seen from -Z or +Z.
def place(o, at, turn=0): o.hide_render = False; o.matrix_world = Matrix.Translation((at, 0, 0)) @ Matrix.Rotation(turn, 4, 'Z') @ Matrix(((0, 1, 0, 0), (0, 0, 1, 0), (1, 0, 0, 0), (0, 0, 0, 1)))
def shot(name, z, span, size): S.render.resolution_x, S.render.resolution_y = size; cam.location.z = z; cam.data.ortho_scale = span; S.render.filepath = os.path.join(QA, name + '.png'); bpy.ops.render.render(write_still=True); [setattr(o, 'hide_render', True) for o in L.values()]
for want in sys.argv[sys.argv.index('--') + 1:]:
    gap = dict(whole=34, head=26, back=26, grip=14, edge=26, lods=24)[want]
    for i, k in enumerate(('Common', 'Rare', 'Epic')):
        if want == 'lods': place(L[k, i], 0, 0) if False else [place(L[k, j], (i * 3 + j - 4) * gap) for j in range(3)]
        else: place(L[k, 0], (i - 1) * gap, math.pi if want == 'back' else math.pi / 2 if want == 'edge' else 0)
    if want == 'whole': shot(want, 36, 236, (900, 1800))
    elif want == 'grip': shot(want, 22, 90, (1000, 1500))
    elif want == 'lods': shot(want, 100, 225, (1800, 900))
    else: shot(want, 112, 84, (1500, 1600))
