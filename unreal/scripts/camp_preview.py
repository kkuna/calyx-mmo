"""Renders the built town in Blender on the processor, in Unreal's own axes, to assets/camp/preview. Nothing here ships.

& "C:/Program Files/Blender Foundation/Blender 5.3/blender.exe" -b --factory-startup --python-exit-code 1 --python scripts/camp_preview.py -- [lane back hall house bunks trader gate well above]

It never touches the graphics card, so it is safe while somebody plays. The older camp is missing except for the workshop: its
forge, stash, fire and board are drawn as plain boxes. Moss, wear and the meadow belong to Unreal's materials.
"""
import array, math, os, struct, sys
import bpy
from mathutils import Vector
HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.dirname(HERE); ART = os.path.join(ROOT, 'assets', 'camp'); OUT = os.path.join(ART, 'preview'); os.makedirs(OUT, exist_ok=True); sys.path.insert(0, HERE)
import camp_build as T
args = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else []
eye = lambda x, y, up=185: (x, y, T.height(x, y) + up)
VIEWS = {'lane': (eye(-1700, -2240, 215), (1660, -2330, 190), 80), 'back': (eye(1250, -2290, 200), (-1900, -2250, 180), 80), 'hall': (eye(-560, -2130), (-900, -2760, 190), 75), 'house': (eye(620, -2500), (870, -3370, 380), 70),
    'bunks': (eye(-700, -2230), (-860, -1640, 200), 75), 'trader': (eye(760, -2200), (900, -1870, 130), 75), 'gate': (eye(1000, -2310), (1660, -2300, 260), 75), 'well': (eye(180, -2290), (-95, -2050, 110), 70), 'garden': (eye(-1250, -2450), (-1470, -2780, 50), 75), 'above': ((-1500, -300, 2300), (-60, -2500, 0), 60)}
m = lambda p: Vector((p[0], -p[1], p[2])) / 100
for ob in list(bpy.data.objects): bpy.data.objects.remove(ob)
def read(path):
    d = open(path, 'rb').read(); _, count = struct.unpack_from('<4sI', d); o = 8; parts = []
    for _ in range(count):
        name, nv, nt = struct.unpack_from('<16sII', d, o); o += 24; out = [name.rstrip(b'\0').decode()]
        for w in (3, 3, 2, 4): a = array.array('f'); a.frombytes(d[o:o + nv * w * 4]); o += nv * w * 4; out.append(list(zip(*[iter(a)] * w)))
        a = array.array('I'); a.frombytes(d[o:o + nt * 12]); o += nt * 12; parts.append(out + [list(zip(*[iter(a)] * 3))])
    return parts
def paint(name, maps=None, flat=None, alpha=1, glow=0):
    mat = bpy.data.materials.new(name); mat.use_nodes = True; t = mat.node_tree; s = next(n for n in t.nodes if n.type == 'BSDF_PRINCIPLED'); s.inputs['Roughness'].default_value = .93
    if flat: s.inputs['Base Color'].default_value = (*flat, 1); s.inputs['Alpha'].default_value = alpha; return mat
    dye = t.nodes.new('ShaderNodeVertexColor'); dye.layer_name = 'dye'
    if glow: t.links.new(dye.outputs['Color'], s.inputs['Emission Color']); s.inputs['Emission Strength'].default_value = glow
    if not maps: t.links.new(dye.outputs['Color'], s.inputs['Base Color']); return mat
    def tex(kind, data): n = t.nodes.new('ShaderNodeTexImage'); n.image = bpy.data.images.load(os.path.join(ROOT, 'assets', 'workshop', 'tex', 'T_Workshop%s_%s.png' % (maps, kind))); n.image.colorspace_settings.name = 'Non-Color' if data else 'sRGB'; return n
    mix = t.nodes.new('ShaderNodeMix'); mix.data_type = 'RGBA'; mix.blend_type = 'MULTIPLY'; mix.inputs[0].default_value = 1; t.links.new(tex('D', False).outputs[0], mix.inputs[6]); t.links.new(dye.outputs['Color'], mix.inputs[7]); t.links.new(mix.outputs[2], s.inputs['Base Color'])
    bump = t.nodes.new('ShaderNodeNormalMap'); t.links.new(tex('N', True).outputs[0], bump.inputs['Color']); t.links.new(bump.outputs[0], s.inputs['Normal'])
    if maps == 'Frame': sep = t.nodes.new('ShaderNodeSeparateColor'); t.links.new(tex('ORM', True).outputs[0], sep.inputs[0]); t.links.new(sep.outputs[1], s.inputs['Roughness']); t.links.new(sep.outputs[2], s.inputs['Metallic'])
    return mat
lin = lambda v: v / 12.92 if v <= .04045 else ((v + .055) / 1.055) ** 2.4
SKIN = dict(stone=paint('stone'), frame=paint('frame', 'Frame'), cloth=paint('cloth', 'Cloth'), sway=paint('sway'), glow=paint('glow', glow=2.5), vine=paint('vine'))
def show(path, at):
    for key, p, n, uv, c, tris in read(path):
        me = bpy.data.meshes.new(key); me.from_pydata([m((x[0] + at[0], x[1] + at[1], x[2] + at[2])) for x in p], [], [(a, c_, b) for a, b, c_ in tris]); me.materials.append(SKIN.get(key, SKIN['stone'])); ob = bpy.data.objects.new(key, me); bpy.context.scene.collection.objects.link(ob)
        u = me.uv_layers.new(name='uv'); d = me.color_attributes.new('dye', 'FLOAT_COLOR', 'CORNER'); idx = [l.vertex_index for l in me.loops]; u.data.foreach_set('uv', [x for i in idx for x in (uv[i][0], 1 - uv[i][1])]); d.data.foreach_set('color', [x for i in idx for x in (*map(lin, c[i][:3]), 1)]); me.normals_split_custom_set_from_vertices([Vector((x[0], -x[1], x[2])) for x in n])
        agree = sum((Vector((n[t[0]][0], -n[t[0]][1], n[t[0]][2])).dot(f.normal) > 0) for t, f in zip(tris, me.polygons)) / max(1, len(tris)); agree < .97 and print('%s %s: only %.1f%% of faces agree with their normals' % (os.path.basename(path), key, 100 * agree))
M = os.path.join(ART, 'mesh')
for n in T.NAMES: x, y = T.BUILDINGS[n][:2]; show(os.path.join(M, 'SM_Sunreach%s.lod0.reach' % n), (x, y, T.height(x, y)))
for n in ('Fences', 'Lamps', 'Stir'): show(os.path.join(M, 'SM_Sunreach%s.lod0.reach' % n), (*T.MIDDLE, T.height(*T.MIDDLE)))
for n in ('Stone', 'Frame', 'Cloth', 'Vines'): show(os.path.join(ROOT, 'assets', 'workshop', 'mesh', 'SM_Workshop%s.lod0.reach' % n), (200, -2850, 165))
grass, bare = (.10, .13, .035), (.30, .22, .12); NX, NY = 150, 90; spots = [(-3000 + 50 * i, -5200 + 50 * j) for j in range(NY) for i in range(NX)]
me = bpy.data.meshes.new('land'); me.from_pydata([m((x, y, T.height(x, y))) for x, y in spots], [], [(j * NX + i, (j + 1) * NX + i, (j + 1) * NX + i + 1, j * NX + i + 1) for j in range(NY - 1) for i in range(NX - 1)]); d = me.color_attributes.new('dye', 'FLOAT_COLOR', 'POINT')
def dirt(x, y): g = min(T.segment(x, y, *t[:4]) - t[4] for t in T.TREADS); k = 1 - T._smooth(-40, 90, g); return [a + (b - a) * k for a, b in zip(grass, bare)] + [1]
d.data.foreach_set('color', [v for x, y in spots for v in dirt(x, y)]); me.materials.append(SKIN['stone']); ob = bpy.data.objects.new('land', me); bpy.context.scene.collection.objects.link(ob)
def box(x, y, z, hx, hy, hz, yaw, mat):
    a = math.radians(yaw); c, s = math.cos(a), math.sin(a); v = [m((x + i * hx * c - j * hy * s, y + i * hx * s + j * hy * c, z + k * hz)) for i in (-1, 1) for j in (-1, 1) for k in (-1, 1)]; me = bpy.data.meshes.new('box'); me.from_pydata(v, [], [(0, 1, 3, 2), (4, 6, 7, 5), (0, 4, 5, 1), (2, 3, 7, 6), (0, 2, 6, 4), (1, 5, 7, 3)]); me.materials.append(mat); bpy.context.scene.collection.objects.link(bpy.data.objects.new('box', me))
old = paint('old', flat=(.22, .17, .13)); hero = paint('hero', flat=(.05, .20, .25)); g = T.height
box(592, -2880, g(592, -2880) + 100, 46, 74, 100, 102, old); box(-190, -2715, g(-190, -2715) + 110, 85, 120, 110, 68, old); box(-408, -2616, g(-408, -2616) + 110, 20, 75, 110, 42, old); box(640, -2345, g(640, -2345) + 40, 30, 30, 40, 0, old); box(-1300, -2250, g(-1300, -2250) + 92, 22, 30, 92, 0, hero)
sun = bpy.data.objects.new('sun', bpy.data.lights.new('sun', 'SUN')); sun.data.energy, sun.data.color, sun.data.angle = 4.5, (1, .88, .70), .012; y, p = math.radians(58), math.radians(-37); sun.rotation_euler = m((math.cos(p) * math.cos(y), math.cos(p) * math.sin(y), math.sin(p))).to_track_quat('-Z', 'Y').to_euler(); scene = bpy.context.scene; scene.collection.objects.link(sun)
world = bpy.data.worlds.new('sky'); scene.world = world; world.use_nodes = True; back = next(n for n in world.node_tree.nodes if n.type == 'BACKGROUND'); back.inputs[0].default_value, back.inputs[1].default_value = (.5, .62, .78, 1), .8
scene.render.engine = 'CYCLES'; scene.cycles.device = 'CPU'; scene.cycles.samples = 14; scene.cycles.use_denoising = True; scene.cycles.max_bounces = 4; scene.render.threads_mode = 'FIXED'; scene.render.threads = 7
scene.render.resolution_x, scene.render.resolution_y = 1120, 630; scene.view_settings.view_transform = 'AgX'; cam = bpy.data.objects.new('cam', bpy.data.cameras.new('cam')); scene.collection.objects.link(cam); scene.camera = cam
for name in args or VIEWS:
    e, to, fov = VIEWS[name]; cam.location = m(e); cam.rotation_euler = (m(to) - m(e)).to_track_quat('-Z', 'Y').to_euler(); cam.data.angle = math.radians(fov); scene.render.filepath = os.path.join(OUT, name + '.png'); bpy.ops.render.render(write_still=True)
