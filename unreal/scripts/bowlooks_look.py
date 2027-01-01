# Renders the finished Hunter Bows side by side from the files the import reads, with the game's string and a fist's width marked. From game/unreal, after bowlooks_build.py:
#   blender -b --factory-startup --python scripts/bowlooks_look.py -- side back belly tip grip lods
# Pictures go to assets/hunterbow/qa, which is not in Git. The fourth bow is Uncommon, dyed here as the material does it.
import bpy, math, os, struct, sys
import numpy as np
from mathutils import Matrix
A = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'assets', 'hunterbow')); QA = os.path.join(A, 'qa'); os.makedirs(QA, exist_ok=True); bpy.ops.wm.read_factory_settings(use_empty=True); S = bpy.context.scene; L = {}; GREEN = (.024, .086, .030)
LOOKS = ('Common', 'Uncommon', 'Rare', 'Epic')
def material(look):
    base = 'Common' if look == 'Uncommon' else look; m = bpy.data.materials.new(look); m.use_nodes = True; nt = m.node_tree; b = nt.nodes['Principled BSDF']; link = nt.links.new; new = lambda k, **p: (lambda n: ([setattr(n, a, v) for a, v in p.items()], n)[1])(nt.nodes.new('ShaderNode' + k)); tx = {}
    for k in ('Color', 'Surface', 'Normal'):
        im = bpy.data.images.load(os.path.join(A, 'tex', f'T_HunterBow_{base}_{k}.png')); im.alpha_mode = 'CHANNEL_PACKED'; im.colorspace_settings.name = 'sRGB' if k == 'Color' else 'Non-Color'; tx[k] = new('TexImage', image=im)
    col = tx['Color'].outputs[0]; sp = new('SeparateColor'); link(tx['Surface'].outputs[0], sp.inputs[0])
    if look == 'Uncommon':
        grey = new('RGBToBW'); link(col, grey.inputs[0]); k = new('Math', operation='MULTIPLY_ADD'); k.inputs[1].default_value = 4; k.inputs[2].default_value = .35; link(grey.outputs[0], k.inputs[0]); dye = new('Mix', data_type='RGBA', blend_type='MULTIPLY'); dye.inputs[0].default_value = 1; dye.inputs[6].default_value = (*GREEN, 1); com = new('CombineColor'); [link(k.outputs[0], com.inputs[i]) for i in range(3)]; link(com.outputs[0], dye.inputs[7])
        off = new('Math', operation='SUBTRACT'); off.inputs[0].default_value = 1; link(tx['Surface'].outputs[1], off.inputs[1]); mix = new('Mix', data_type='RGBA'); link(off.outputs[0], mix.inputs[0]); link(col, mix.inputs[6]); link(dye.outputs[2], mix.inputs[7]); col = mix.outputs[2]
    link(col, b.inputs['Base Color']); link(sp.outputs[1], b.inputs['Roughness']); link(sp.outputs[2], b.inputs['Metallic']); link(tx['Color'].outputs[0], b.inputs['Emission Color']); mul = new('Math', operation='MULTIPLY'); mul.inputs[1].default_value = 4; link(tx['Color'].outputs[1], mul.inputs[0]); link(mul.outputs[0], b.inputs['Emission Strength'])
    sep = new('SeparateColor'); inv = new('Invert'); com = new('CombineColor'); nm = new('NormalMap'); link(tx['Normal'].outputs[0], sep.inputs[0]); link(sep.outputs[0], com.inputs[0]); link(sep.outputs[1], inv.inputs[1]); link(inv.outputs[0], com.inputs[1]); link(sep.outputs[2], com.inputs[2]); link(com.outputs[0], nm.inputs[1]); link(nm.outputs[0], b.inputs['Normal']); return m
def plain(name, c): m = bpy.data.materials.new(name); m.use_nodes = True; m.node_tree.nodes['Principled BSDF'].inputs['Base Color'].default_value = (*c, 1); return m
def mesh(name, V, T, N=None, UV=None, mat=None):
    me = bpy.data.meshes.new(name); me.from_pydata(V.tolist(), [], T.tolist()); me.materials.append(mat)
    if UV is not None: me.uv_layers.new(name='uv').data.foreach_set('uv', (UV[T] * (1, -1) + (0, 1)).reshape(-1)); me.normals_split_custom_set(N[T].reshape(-1, 3).tolist())
    o = bpy.data.objects.new(name, me); S.collection.objects.link(o); return o
string = plain('string', (.6, .55, .44)); mats = {k: material(k) for k in LOOKS}
for look in LOOKS:
    for lod in range(3):
        d = open(os.path.join(A, 'mesh', f'{"Common" if look == "Uncommon" else look}.lod{lod}.imp'), 'rb').read(); _, nv, nt = struct.unpack_from('<4sII', d); V = np.frombuffer(d, '<f4', nv * 8, 12).reshape(nv, 8).astype(float); T = np.frombuffer(d, '<u4', nt * 3, 12 + nv * 32).reshape(nt, 3).astype(int); flip = (1, -1, 1); o = mesh(f'{look}{lod}', V[:, :3] * flip, T, V[:, 3:6] * flip, V[:, 6:8], mats[look]); L[look, lod] = [o]
        P = []; F = []
        for z in (66, -66):  # as ACalyxCharacter::UpdateGear lays it
            a, b = np.array((-15.5, 0, z)), np.array((-16., 0, 0)); ring = [(math.cos(t) * .22, math.sin(t) * .22, 0) for t in (0, 2.1, 4.2)]; n = len(P); P += [a + r for r in ring] + [b + r for r in ring]; F += [(n + i, n + (i + 1) % 3, n + 3 + (i + 1) % 3) for i in range(3)] + [(n + i, n + 3 + (i + 1) % 3, n + 3 + i) for i in range(3)]
        L[look, lod].append(mesh('string', np.array(P), np.array(F), mat=string))
w = bpy.data.worlds.new('w'); S.world = w; w.use_nodes = True; w.node_tree.nodes['Background'].inputs[0].default_value = (.5, .58, .7, 1)
for rot, e in (((.7, .3, .5), 3.5), ((1.2, -.4, -2.2), 1.2)): s = bpy.data.objects.new('sun', bpy.data.lights.new('sun', 'SUN')); s.data.energy = e; s.rotation_euler = rot; S.collection.objects.link(s)
cam = bpy.data.objects.new('cam', bpy.data.cameras.new('cam')); cam.data.type = 'ORTHO'; S.collection.objects.link(cam); S.camera = cam; cam.data.clip_end = 2000; cam.location = (0, -600, 0); cam.rotation_euler = (math.pi / 2, 0, 0); S.render.engine = 'BLENDER_EEVEE' if 'BLENDER_EEVEE' in [e.identifier for e in S.render.bl_rna.properties['engine'].enum_items] else 'BLENDER_EEVEE_NEXT'
def place(k, at, turn):
    for o in L[k]: o.hide_render = False; o.matrix_world = Matrix.Translation((at, 0, 0)) @ Matrix.Rotation(turn, 4, 'Z')
for want in sys.argv[sys.argv.index('--') + 1:]:
    for o in S.objects: o.hide_render = o.type == 'MESH'
    gap, turn, z, span, size = dict(side=(40, 0, 0, 165, (1600, 1400)), back=(24, math.radians(-90), 0, 150, (1100, 1400)), belly=(24, math.radians(70), 0, 150, (1100, 1400)), tip=(26, math.radians(-35), 52, 106, (1800, 760)), grip=(24, math.radians(-40), 0, 100, (1700, 900)), lods=(18, math.radians(-30), 0, 230, (2000, 1300)))[want]
    for i, k in enumerate(LOOKS):
        if want == 'lods': [place((k, j), (i * 3 + j - 5.5) * gap, turn) for j in range(3)]
        else: place((k, 0), (i - 1.5) * gap + (6 if want == 'side' else 0), turn)
    S.render.resolution_x, S.render.resolution_y = size; cam.location.z = z; cam.data.ortho_scale = span; S.render.filepath = os.path.join(QA, want + '.png'); bpy.ops.render.render(write_still=True)
