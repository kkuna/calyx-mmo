"""Renders the exported workshop in Blender, in Unreal's own axes, to assets/workshop/preview. Nothing here ships.

& "C:/Program Files/Blender Foundation/Blender 5.3/blender.exe" -b --factory-startup --python-exit-code 1 --python scripts/workshop_preview.py -- [approach stair loom side above solids]

Vertex colours and maps are the real ones. The stone's moss, lichen and cracks are drawn by the Unreal material and do
not show here. 'solids' draws every collider from WeaverWorkshop.cpp in red over the meshes.
"""
import array, json, math, os, struct, subprocess, sys
import bpy
from mathutils import Matrix, Vector
HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.dirname(HERE); ART = os.path.join(ROOT, 'assets', 'workshop'); OUT = os.path.join(ART, 'preview'); os.makedirs(OUT, exist_ok=True)
args = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else []
VIEWS = {'approach': ((-60, -1900, 175), (230, -2800, 260), 62), 'stair': ((250, -2290, 190), (200, -2900, 270), 66), 'loom': ((175, -2790, 335), (165, -3040, 250), 66), 'side': ((1000, -2450, 260), (200, -2850, 260), 50), 'above': ((-620, -1850, 1050), (200, -2850, 330), 46), 'solids': ((-620, -1850, 1050), (200, -2850, 330), 46)}
FLOOR = Vector((200, -2850, 165)); m = lambda p: Vector((p[0], -p[1], p[2])) / 100  # Unreal is left handed: Blender sees Y negated, which shows the same picture
for ob in list(bpy.data.objects): bpy.data.objects.remove(ob)
def read(name):
    d = open(os.path.join(ART, 'mesh', 'SM_Workshop%s.lod0.reach' % name), 'rb').read(); _, nv, nt = struct.unpack_from('<16sII', d, 8); o = 32; out = []
    for w in (3, 3, 2, 4): a = array.array('f'); a.frombytes(d[o:o + nv * w * 4]); o += nv * w * 4; out.append(list(zip(*[iter(a)] * w)))
    a = array.array('I'); a.frombytes(d[o:]); return out + [list(zip(*[iter(a)] * 3))]
def paint(name, maps=None, flat=None, alpha=1):
    mat = bpy.data.materials.new(name); mat.use_nodes = True; t = mat.node_tree; s = next(n for n in t.nodes if n.type == 'BSDF_PRINCIPLED'); s.inputs['Roughness'].default_value = .93
    if flat: s.inputs['Base Color'].default_value = (*flat, 1); s.inputs['Alpha'].default_value = alpha; return mat
    dye = t.nodes.new('ShaderNodeVertexColor'); dye.layer_name = 'dye'
    if not maps: t.links.new(dye.outputs['Color'], s.inputs['Base Color']); return mat
    def tex(kind, data):
        n = t.nodes.new('ShaderNodeTexImage'); n.image = bpy.data.images.load(os.path.join(ART, 'tex', 'T_Workshop%s_%s.png' % (maps, kind))); n.image.colorspace_settings.name = 'Non-Color' if data else 'sRGB'; return n
    mix = t.nodes.new('ShaderNodeMix'); mix.data_type = 'RGBA'; mix.blend_type = 'MULTIPLY'; mix.inputs[0].default_value = 1; t.links.new(tex('D', False).outputs[0], mix.inputs[6]); t.links.new(dye.outputs['Color'], mix.inputs[7]); t.links.new(mix.outputs[2], s.inputs['Base Color'])
    bump = t.nodes.new('ShaderNodeNormalMap'); t.links.new(tex('N', True).outputs[0], bump.inputs['Color']); t.links.new(bump.outputs[0], s.inputs['Normal'])
    if maps == 'Frame': sep = t.nodes.new('ShaderNodeSeparateColor'); t.links.new(tex('ORM', True).outputs[0], sep.inputs[0]); t.links.new(sep.outputs[1], s.inputs['Roughness']); t.links.new(sep.outputs[2], s.inputs['Metallic'])
    return mat
lin = lambda v: v / 12.92 if v <= .04045 else ((v + .055) / 1.055) ** 2.4
def add(name, verts, faces, mat):
    me = bpy.data.meshes.new(name); me.from_pydata(verts, [], faces); me.materials.append(mat); ob = bpy.data.objects.new(name, me); bpy.context.scene.collection.objects.link(ob); return ob
# Negating Y turns every corner order round, so two corners swap.
for name, maps in (('Stone', None), ('Frame', 'Frame'), ('Cloth', 'Cloth'), ('Vines', None)):
    p, n, uv, c, tris = read(name); ob = add(name, [m(Vector(x) + FLOOR) for x in p], [(a, c_, b) for a, b, c_ in tris], paint(name, maps)); me = ob.data
    u = me.uv_layers.new(name='uv'); d = me.color_attributes.new('dye', 'FLOAT_COLOR', 'CORNER'); idx = [l.vertex_index for l in me.loops]
    u.data.foreach_set('uv', [x for i in idx for x in (uv[i][0], 1 - uv[i][1])]); d.data.foreach_set('color', [x for i in idx for x in (*map(lin, c[i][:3]), 1)])
    me.normals_split_custom_set_from_vertices([Vector((x[0], -x[1], x[2])) for x in n])
    agree = sum((Vector((n[t[0]][0], -n[t[0]][1], n[t[0]][2])).dot(f.normal) > 0) for t, f in zip(tris, me.polygons)); print('%-6s faces agree with their normals: %.1f%%' % (name, 100 * agree / len(tris)))
sys.path.insert(0, HERE); import workshop_check as W
SOLIDS = W.solids(); soil = paint('soil', flat=(.11, .13, .05)); import workshop_bake; N = 81; spots = [(-2000 + 55 * i, -4800 + 50 * j) for j in range(N) for i in range(N)]
add('meadow', [m((*p, z)) for p, z in zip(spots, workshop_bake.heights(spots))], [(j * N + i, j * N + i + 1, (j + 1) * N + i + 1, (j + 1) * N + i) for j in range(N - 1) for i in range(N - 1)], soil)
def box(s, mat):
    c, ax, h = W.frame(s); v = [m([c[k] + sum(sg[a] * h[a] * ax[a][k] for a in range(3)) for k in range(3)]) for sg in [(i, j, l) for i in (-1, 1) for j in (-1, 1) for l in (-1, 1)]]
    return add('box', v, [(0, 1, 3, 2), (4, 6, 7, 5), (0, 4, 5, 1), (2, 3, 7, 6), (0, 2, 6, 4), (1, 5, 7, 3)], mat)
red = paint('solid', flat=(.9, .05, .03), alpha=.45); marks = []
marks += [box(s, red) for s in SOLIDS]
seat = W.loom(); marks.append(box(dict(at=(seat[0], seat[1], seat[2] + 92), rot=(0, 0, 0), half=(38, 38, 92)), paint('hunter', flat=(.05, .3, .9), alpha=.6)))
sun = bpy.data.objects.new('sun', bpy.data.lights.new('sun', 'SUN')); sun.data.energy, sun.data.color, sun.data.angle = 4.5, (1, .85, .62), .012; y, p = math.radians(58), math.radians(-37)
sun.rotation_euler = m((math.cos(p) * math.cos(y), math.cos(p) * math.sin(y), math.sin(p))).to_track_quat('-Z', 'Y').to_euler(); scene = bpy.context.scene; scene.collection.objects.link(sun)
world = bpy.data.worlds.new('sky'); scene.world = world; world.use_nodes = True; back = next(n for n in world.node_tree.nodes if n.type == 'BACKGROUND'); back.inputs[0].default_value, back.inputs[1].default_value = (.5, .62, .78, 1), .7
scene.render.engine = 'BLENDER_EEVEE'; scene.render.resolution_x, scene.render.resolution_y = 1280, 720; scene.view_settings.view_transform = 'AgX'; cam = bpy.data.objects.new('cam', bpy.data.cameras.new('cam')); scene.collection.objects.link(cam); scene.camera = cam
for name in args or VIEWS:
    eye, to, fov = VIEWS[name]; cam.location = m(eye); cam.rotation_euler = (m(to) - m(eye)).to_track_quat('-Z', 'Y').to_euler(); cam.data.angle = math.radians(fov)
    for ob in marks: ob.hide_render = name != 'solids'
    scene.render.filepath = os.path.join(OUT, name + '.png'); bpy.ops.render.render(write_still=True)
