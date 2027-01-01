"""Offline look at the shock cell on the posed Scrap-Hound. Nothing here ships.
  blender -b --factory-startup --python-exit-code 1 -P scripts/cell_view.py -- <frames.json> <out folder> <shot ...>
A shot is name:clip:seconds:eyeX,eyeY,eyeZ:lookX,lookY,lookZ:fov, in actor space centimetres.
frames.json comes from cell_check.py, which plays the real rig. Without assets/hound/cell it draws the bare hound."""
import json, os, sys
import bpy, numpy as np
from mathutils import Matrix, Quaternion, Vector

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')); HOUND = os.path.join(ROOT, 'assets', 'hound')
args = sys.argv[sys.argv.index('--') + 1:]; data = json.load(open(args[0])); OUT = os.path.abspath(args[1]); os.makedirs(OUT, exist_ok=True)
FLIP = Matrix.Diagonal((1, -1, 1, 1))                          # Unreal is left handed
TONE = dict(Steel=((.34, .345, .35), .40, 1), Dark=((.045, .05, .056), .5, .85), Rubber=((.02, .021, .024), .75, 0), Copper=((.55, .22, .11), .38, 1), Spring=((.75, .12, .018), .4, .1))


def material(name, glow=1.0):
    m = bpy.data.materials.new(name); t = m.node_tree; b = next(n for n in t.nodes if n.type == 'BSDF_PRINCIPLED')
    def image(f, srgb):
        n = t.nodes.new('ShaderNodeTexImage'); n.image = bpy.data.images.load(os.path.join(HOUND, 'export', f)); n.image.colorspace_settings.name = 'sRGB' if srgb else 'Non-Color'; return n
    if name == 'Hound':
        t.links.new(image('T_Hound_Color.jpg', True).outputs[0], b.inputs['Base Color']); s = t.nodes.new('ShaderNodeSeparateColor'); t.links.new(image('T_Hound_ORM.jpg', False).outputs[0], s.inputs[0])
        t.links.new(s.outputs[1], b.inputs['Roughness']); t.links.new(s.outputs[2], b.inputs['Metallic']); n = t.nodes.new('ShaderNodeNormalMap'); t.links.new(image('T_Hound_Normal.png', False).outputs[0], n.inputs['Color']); t.links.new(n.outputs[0], b.inputs['Normal'])
    elif name in TONE: c, r, k = TONE[name]; b.inputs['Base Color'].default_value = (*c, 1); b.inputs['Roughness'].default_value = r; b.inputs['Metallic'].default_value = k
    else:                                                      # Eye and Cell glow
        b.inputs['Base Color'].default_value = (.005, .03, .03, 1); b.inputs['Roughness'].default_value = .2
        b.inputs['Emission Color'].default_value = (.02, .85, .70, 1) if name == 'Eye' else (.0, .55, 1, 1); b.inputs['Emission Strength'].default_value = 2.2 if name == 'Eye' else 2.6 * glow
    return m


MATS, MESHES = {}, {}


def load(folder, stem):
    man = json.load(open(os.path.join(folder, stem + '.json'))); blob = open(os.path.join(folder, stem + '.bin'), 'rb').read()
    for name, e in man['parts'].items():
        me = []
        for s in e['sections']:
            v = np.frombuffer(blob, '<f4', s['vertices'] * 8, s['offset']).reshape(-1, 8); t = np.frombuffer(blob, '<u4', s['triangles'] * 3, s['offset'] + s['vertices'] * 32).reshape(-1, 3)
            m = bpy.data.meshes.new(name); m.from_pydata((v[:, :3] * [1, -1, 1]).tolist(), [], t[:, ::-1].tolist()); uv = m.uv_layers.new(); li = np.empty(len(m.loops), int); m.loops.foreach_get('vertex_index', li)
            uv.data.foreach_set('uv', (v[li, 6:8] * [1, -1] + [0, 1]).ravel().astype('f4')); m.polygons.foreach_set('use_smooth', np.ones(len(m.polygons), bool)); m.normals_split_custom_set_from_vertices((v[:, 3:6] * [1, -1, 1]).tolist())
            MATS.setdefault(s['material'], None) or MATS.update({s['material']: material(s['material'])}); m.materials.append(MATS[s['material']]); me.append(m)
        MESHES[name] = me
    return man


load(os.path.join(HOUND, 'export'), 'hound_parts')
CELL = load(os.path.join(HOUND, 'cell'), 'cell') if os.path.exists(os.path.join(HOUND, 'cell', 'cell.json')) else None
S = bpy.context.scene
for o in list(bpy.data.objects): bpy.data.objects.remove(o)
S.render.engine = 'BLENDER_EEVEE'; S.render.resolution_x, S.render.resolution_y = 960, 640; S.view_settings.view_transform = 'Filmic'; S.view_settings.look = 'Medium High Contrast'
w = bpy.data.worlds.new('sky'); S.world = w; bg = next(n for n in w.node_tree.nodes if n.type == 'BACKGROUND'); bg.inputs[0].default_value = (.5, .62, .78, 1); bg.inputs[1].default_value = .8
for d, e, c in (((-.5, .6, -.75), 4.2, (1, .92, .8)), ((.7, -.5, -.3), .8, (.7, .8, 1))): l = bpy.data.objects.new('sun', bpy.data.lights.new('sun', 'SUN')); l.data.energy, l.data.color = e, c; l.rotation_euler = Vector(d).to_track_quat('-Z', 'Y').to_euler(); S.collection.objects.link(l)
g = bpy.data.meshes.new('ground'); g.from_pydata([(-3000, -3000, 0), (3000, -3000, 0), (3000, 3000, 0), (-3000, 3000, 0)], [], [(0, 1, 2, 3)]); gm = bpy.data.materials.new('grass'); gb = next(n for n in gm.node_tree.nodes if n.type == 'BSDF_PRINCIPLED'); gb.inputs[0].default_value = (.09, .13, .035, 1); gb.inputs['Roughness'].default_value = 1; g.materials.append(gm); S.collection.objects.link(bpy.data.objects.new('ground', g))
objs = []
for n, mesh in zip(data['names'], data['mesh']):
    objs.append([bpy.data.objects.new(n, m) for m in MESHES[mesh]])
    for o in objs[-1]: S.collection.objects.link(o)
cell = [bpy.data.objects.new('cell', m) for m in MESHES.get('Cell', [])]
for o in cell: S.collection.objects.link(o)
cam = bpy.data.objects.new('cam', bpy.data.cameras.new('cam')); S.collection.objects.link(cam); S.camera = cam; cam.data.clip_start, cam.data.clip_end = 1, 6000
for shot in args[2:]:
    name, clip, sec, eye, look, fov = shot.split(':'); eye, look = ([float(x) for x in v.split(',')] for v in (eye, look))
    f = min((f for f in data['frames'] if f['s'] == clip), key=lambda f: abs(f['t'] - float(sec)))
    def pose(p): return FLIP @ Matrix.LocRotScale(Vector(p[:3]), Quaternion((p[6], p[3], p[4], p[5])), Vector((p[7], p[8], p[8]))) @ FLIP
    for o, p in zip(objs, f['p']):
        for x in o: x.matrix_world = pose(p); x.hide_render = not p[9]
    for x in cell: x.matrix_world = pose(f['p'][0]) @ Matrix.Translation(Vector(CELL['mount']) * Vector((1, -1, 1)))
    a, b = Vector((eye[0], -eye[1], eye[2])), Vector((look[0], -look[1], look[2])); cam.location = a; cam.rotation_euler = (b - a).to_track_quat('-Z', 'Y').to_euler(); cam.data.angle = np.radians(float(fov))
    S.render.filepath = os.path.join(OUT, name + '.png'); bpy.ops.render.render(write_still=True)
