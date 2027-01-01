"""Offline look at the valley: the real layout and meshes with stand-in materials, rendered in Blender.

blender --background --factory-startup --python-exit-code 1 --python scripts/reach_preview.py -- <view> [width] [samples]

Views are listed in VIEWS. It judges composition, silhouettes, scale and colour. Unreal's own sky,
Lumen and fog will differ. Writes assets/reach/preview/<view>.png.
"""
import bpy, json, math, os, struct, sys, time
import numpy as np
HERE = os.path.dirname(os.path.abspath(__file__)); ART = os.path.join(os.path.dirname(HERE), 'assets', 'reach'); T0 = time.time()
VIEWS = { # eye, target, horizontal field of view
    'start': ((-1400, -60, 215), (300, 0, 150), 90), 'left': ((-900, 250, 200), (900, -1900, 260), 90), 'right': ((-600, -300, 200), (1700, 1900, 230), 90), 'back': ((600, 0, 210), (-2200, 100, 190), 90),
    'span': ((1500, 300, 190), (4700, 300, 1150), 75), 'meadow': ((-700, 700, 75), (700, -500, 45), 65), 'gate': ((-250, -1050, 170), (420, -1850, 170), 70), 'over': ((-5200, -3800, 3600), (3300, 300, 300), 60), 'creek': ((2150, 1000, 190), (4400, 2700, 120), 80), 'sheet': None }
args = sys.argv[sys.argv.index('--') + 1:]; view = args[0]; W = int(args[1]) if len(args) > 1 else 960; SPP = int(args[2]) if len(args) > 2 else 24
info = json.load(open(os.path.join(ART, 'layout', 'layout.json'))); kinds = info['kinds']; places = np.fromfile(os.path.join(ART, 'layout', 'places.bin'), '<f4').reshape(-1, 10).astype(float)
for o in list(bpy.data.objects): bpy.data.objects.remove(o)
sc = bpy.context.scene; M = np.array((.01, -.01, .01))  # Unreal cm, left handed, to Blender metres

def tex(nt, name, uv, srgb=True):
    n = nt.nodes.new('ShaderNodeTexImage'); im = bpy.data.images.get(name) or bpy.data.images.load(os.path.join(ART, 'tex', name + '.png')); im.name = name; im.colorspace_settings.name = 'sRGB' if srgb else 'Non-Color'; im.alpha_mode = 'CHANNEL_PACKED'; n.image = im
    if uv is not None: nt.links.new(uv, n.inputs[0])
    return n
def material(name):
    m = bpy.data.materials.new(name); m.use_nodes = True; nt = m.node_tree; N, L = nt.nodes, nt.links; b = N['Principled BSDF']; out = N['Material Output']
    def op(t, a, c=None, d=None): n = N.new('ShaderNodeMath'); n.operation = t; [L.new(x, n.inputs[i]) if hasattr(x, 'links') else setattr(n.inputs[i], 'default_value', x) for i, x in enumerate((a, c, d)) if x is not None]; return n.outputs[0]
    def mx(f, a, c, mode='MIX'):
        n = N.new('ShaderNodeMix'); n.data_type = 'RGBA'; n.blend_type = mode
        for i, x in ((0, f), (6, a), (7, c)):
            if hasattr(x, 'links'): L.new(x, n.inputs[i])
            else: n.inputs[i].default_value = x if i == 0 else (*x, 1)
        return n.outputs[2]
    def scaled(k): n = N.new('ShaderNodeVectorMath'); n.operation = 'SCALE'; L.new(N_pos.outputs[0], n.inputs[0]); n.inputs[3].default_value = k; return n.outputs[0]
    N_pos = N.new('ShaderNodeNewGeometry'); uv = N.new('ShaderNodeUVMap').outputs[0]; vc = N.new('ShaderNodeVertexColor'); vc.layer_name = 'C'; sep = N.new('ShaderNodeSeparateColor'); L.new(vc.outputs[0], sep.inputs[0]); R, G, B = sep.outputs[:3]; A = vc.outputs[1]; b.inputs['Roughness'].default_value = .85; b.inputs['Specular IOR Level'].default_value = .3
    def bump(t, uv_, k): n = N.new('ShaderNodeNormalMap'); n.inputs[0].default_value = k; L.new(tex(nt, t, uv_, False).outputs[0], n.inputs[1]); L.new(n.outputs[0], b.inputs['Normal'])
    macro = tex(nt, 'T_ReachMacro', scaled(.045), False); ms = N.new('ShaderNodeSeparateColor'); L.new(macro.outputs[0], ms.inputs[0]); trans = None
    if name in ('stone', 'rock'):
        t = tex(nt, 'T_ReachStone_D', uv); c = mx(1, t.outputs[0], (1, .97, .90) if name == 'stone' else (.80, .80, .77), 'MULTIPLY'); tone = N.new('ShaderNodeCombineColor'); k = op('MULTIPLY_ADD', B, .7, .62); [L.new(k, tone.inputs[i]) for i in range(3)]; c = mx(1, c, tone.outputs[0], 'MULTIPLY'); nz = N.new('ShaderNodeSeparateXYZ'); L.new(N_pos.outputs['Normal'], nz.inputs[0])
        f = op('MULTIPLY_ADD', nz.outputs[2], .55, .10); f = op('ADD', f, op('MULTIPLY', ms.outputs[1], .75)); f = op('SMOOTH_MIN', op('MAXIMUM', op('MULTIPLY', op('SUBTRACT', op('MULTIPLY', f, op('ADD', G, .15)), .36), 4.), 0), .9, .1); c = mx(f, c, mx(ms.outputs[2], (.055, .075, .018), (.17, .19, .05))); ao = N.new('ShaderNodeCombineColor'); [L.new(R, ao.inputs[i]) for i in range(3)]; c = mx(1, c, ao.outputs[0], 'MULTIPLY'); L.new(c, b.inputs[0]); bump('T_ReachStone_N', uv, .9)
    elif name == 'ground':
        e, t = tex(nt, 'T_ReachEarth_D', uv), tex(nt, 'T_ReachTurf_D', uv); f = op('MINIMUM', op('MAXIMUM', op('MULTIPLY_ADD', op('ADD', R, op('MULTIPLY', op('SUBTRACT', ms.outputs[2], .5), .5)), 2., -.5), 0), 1); c = mx(f, mx(op('MULTIPLY', ms.outputs[0], .5), t.outputs[0], (.20, .18, .065)), e.outputs[0]); c = mx(G, c, mx(1, tex(nt, 'T_ReachStone_D', scaled(.2)).outputs[0], (.8, .8, .75), 'MULTIPLY')); c = mx(B, c, mx(1, e.outputs[0], (.45, .45, .42), 'MULTIPLY')); L.new(c, b.inputs[0]); bump('T_ReachEarth_N', uv, .8)
    elif name == 'mountain': g = N.new('ShaderNodeGamma'); L.new(vc.outputs[0], g.inputs[0]); g.inputs[1].default_value = 2.2; L.new(mx(.5, g.outputs[0], macro.outputs[0], 'OVERLAY'), b.inputs[0])
    elif name == 'plant': g = N.new('ShaderNodeGamma'); L.new(vc.outputs[0], g.inputs[0]); g.inputs[1].default_value = 2.2; oi = N.new('ShaderNodeObjectInfo'); c = mx(op('MULTIPLY', oi.outputs['Random'], .30), g.outputs[0], (.33, .25, .08)); L.new(c, b.inputs[0]); trans = (c, .38); b.inputs['Roughness'].default_value = .6
    elif name == 'leaf': t = tex(nt, 'T_ReachLeaf_D', uv); h = mx(op('MULTIPLY', G, .30), t.outputs[0], (.30, .25, .05)); ao = N.new('ShaderNodeCombineColor'); [L.new(R, ao.inputs[i]) for i in range(3)]; c = mx(1, h, ao.outputs[0], 'MULTIPLY'); L.new(c, b.inputs[0]); trans = (c, .40); b.inputs['Roughness'].default_value = .55
    elif name == 'bark': L.new(tex(nt, 'T_ReachBark_D', uv).outputs[0], b.inputs[0]); bump('T_ReachBark_N', uv, 1)
    elif name == 'water': L.new(mx(R, (.10, .105, .05), (.012, .035, .028)), b.inputs[0]); b.inputs['Roughness'].default_value = .05; b.inputs['Specular IOR Level'].default_value = .5; bump('T_ReachRipple_N', uv, .16)
    elif name == 'fall': b.inputs[0].default_value = (.85, .9, .92, 1); b.inputs['Alpha'].default_value = 1; L.new(op('MULTIPLY', op('MULTIPLY', R, tex(nt, 'T_ReachMacro', uv, False).outputs[1]), op('SUBTRACT', 1, A)), b.inputs['Alpha'])
    elif name == 'bird': b.inputs[0].default_value = (.02, .02, .022, 1)
    elif name == 'mote': b.inputs[0].default_value = (.9, .85, .7, 1)
    sh = b.outputs[0]
    if name in ('plant', 'leaf'): # keep the authored normal on both faces, as the Unreal material does
        k = N.new('ShaderNodeVectorMath'); k.operation = 'SCALE'; L.new(N_pos.outputs['Normal'], k.inputs[0]); L.new(op('MULTIPLY_ADD', N_pos.outputs['Backfacing'], -2, 1), k.inputs[3]); L.new(k.outputs[0], b.inputs['Normal'])
    if trans: tr = N.new('ShaderNodeBsdfTranslucent'); L.new(trans[0], tr.inputs[0]); ad = N.new('ShaderNodeMixShader'); ad.inputs[0].default_value = trans[1]; L.new(sh, ad.inputs[1]); L.new(tr.outputs[0], ad.inputs[2]); sh = ad.outputs[0]
    if name not in ('fall',) and view != 'sheet': # haze by distance: cheap stand-in for the height fog
        cd = N.new('ShaderNodeCameraData'); z = N.new('ShaderNodeSeparateXYZ'); L.new(N_pos.outputs[0], z.inputs[0]); dens = op('EXPONENT', op('MULTIPLY', op('MAXIMUM', z.outputs[2], 0), -.0035)); f = op('SUBTRACT', 1, op('EXPONENT', op('MULTIPLY', op('MULTIPLY', op('MAXIMUM', op('SUBTRACT', cd.outputs[2], 26), 0), -.0011), dens))); em = N.new('ShaderNodeEmission'); em.inputs[0].default_value = (.62, .68, .70, 1); em.inputs[1].default_value = .95; lp = N.new('ShaderNodeLightPath'); ad = N.new('ShaderNodeMixShader'); L.new(op('MULTIPLY', op('MULTIPLY', f, .93), lp.outputs[0]), ad.inputs[0]); L.new(sh, ad.inputs[1]); L.new(em.outputs[0], ad.inputs[2]); sh = ad.outputs[0]
    if name == 'leaf': tp = N.new('ShaderNodeBsdfTransparent'); ad = N.new('ShaderNodeMixShader'); L.new(op('GREATER_THAN', t.outputs[1], .4), ad.inputs[0]); L.new(tp.outputs[0], ad.inputs[1]); L.new(sh, ad.inputs[2]); sh = ad.outputs[0]
    L.new(sh, out.inputs[0]); return m
mats = {}
def load(name, lod=0):
    d = open(os.path.join(ART, 'mesh', f'{name}.lod{lod}.reach'), 'rb').read(); _, k = struct.unpack_from('<4sI', d); o = 8; V, Nn, U, C, T, I = [], [], [], [], [], []; base = 0; names = []
    for s in range(k):
        m, nv, nt = struct.unpack_from('<16sII', d, o); o += 24; names.append(m.strip(b'\0').decode()); arr = []
        for w in (3, 3, 2, 4): arr.append(np.frombuffer(d, '<f4', nv * w, o).reshape(-1, w)); o += nv * w * 4
        t = np.frombuffer(d, '<u4', nt * 3, o).reshape(-1, 3); o += nt * 12; V.append(arr[0]); Nn.append(arr[1]); U.append(arr[2]); C.append(arr[3]); T.append(t.astype(int) + base); I.append(np.full(nt, s)); base += nv
    V, Nn, U, C, T, I = map(np.concatenate, (V, Nn, U, C, T, I)); me = bpy.data.meshes.new(name); me.vertices.add(len(V)); me.vertices.foreach_set('co', (V * M).astype('f4').ravel()); me.loops.add(len(T) * 3); me.polygons.add(len(T)); T = T[:, ::-1]; me.loops.foreach_set('vertex_index', T.ravel().astype('i4')); me.polygons.foreach_set('loop_start', np.arange(0, len(T) * 3, 3, dtype='i4')); me.polygons.foreach_set('material_index', I.astype('i4')); me.update(); me.validate()
    uv = me.uv_layers.new(name='UVMap'); uv.data.foreach_set('uv', (U[T.ravel()] * (1, -1) + (0, 1)).astype('f4').ravel()); ca = me.color_attributes.new('C', 'FLOAT_COLOR', 'POINT'); ca.data.foreach_set('color', C.astype('f4').ravel()); me.polygons.foreach_set('use_smooth', np.ones(len(T), bool)); me.normals_split_custom_set_from_vertices((Nn * (1, -1, 1)).tolist())
    for n in names: me.materials.append(mats.setdefault(n, None) or mats.__setitem__(n, material(n)) or mats[n])
    return bpy.data.objects.new(name, me)
from mathutils import Matrix, Vector
def scatter(name, P, lod=0):
    src = load(name, lod); col = bpy.data.collections.new('src_' + name); col.objects.link(src); me = bpy.data.meshes.new('pts'); me.vertices.add(len(P)); me.vertices.foreach_set('co', (P[:, 1:4] * M).astype('f4').ravel())
    # Unreal: roll about X, then pitch, then yaw, left handed. Mirroring Y flips the sign of yaw and roll.
    rot = np.radians(np.stack([P[:, 6], -P[:, 4], P[:, 5]], -1)) * (-1, 1, -1) * (1, 1, 1); rot[:, 0] = np.radians(-P[:, 6]); rot[:, 1] = np.radians(-P[:, 4]); rot[:, 2] = np.radians(-P[:, 5]); a = me.attributes.new('r', 'FLOAT_VECTOR', 'POINT'); a.data.foreach_set('vector', rot.astype('f4').ravel()); a = me.attributes.new('s', 'FLOAT_VECTOR', 'POINT'); a.data.foreach_set('vector', P[:, 7:10].astype('f4').ravel())
    ob = bpy.data.objects.new('at_' + name, me); sc.collection.objects.link(ob); ng = bpy.data.node_groups.new('g', 'GeometryNodeTree'); ng.interface.new_socket('G', in_out='INPUT', socket_type='NodeSocketGeometry'); ng.interface.new_socket('G', in_out='OUTPUT', socket_type='NodeSocketGeometry'); N, L = ng.nodes, ng.links; i, o = N.new('NodeGroupInput'), N.new('NodeGroupOutput'); ins = N.new('GeometryNodeInstanceOnPoints'); oi = N.new('GeometryNodeObjectInfo'); oi.inputs[0].default_value = src
    for s in oi.inputs:
        if s.name == 'As Instance': s.default_value = True
    at = []
    for k in 'rs': n = N.new('GeometryNodeInputNamedAttribute'); n.data_type = 'FLOAT_VECTOR'; n.inputs[0].default_value = k; at.append(n.outputs[0])
    e = N.new('FunctionNodeEulerToRotation'); L.new(at[0], e.inputs[0]); L.new(i.outputs[0], ins.inputs['Points']); L.new(next(s for s in oi.outputs if s.name == 'Geometry'), ins.inputs['Instance']); L.new(e.outputs[0], ins.inputs['Rotation']); L.new(at[1], ins.inputs['Scale']); L.new(ins.outputs[0], o.inputs[0]); ob.modifiers.new('g', 'NODES').node_group = ng
if view == 'sheet':
    names = args[3].split(','); x = 0
    for n in names:
        l = int(n[-1]) if n[-2] == '.' else 0; n = n[:-2] if n[-2] == '.' else n; o = load('SM_Reach' + n, l); w = o.dimensions.x; v = np.zeros(len(o.data.vertices) * 3, 'f4'); o.data.vertices.foreach_get('co', v); v = v.reshape(-1, 3); w = np.ptp(v[:, 0]); o.location = (x - v[:, 0].min(), 0, 0); x += w * 1.12; sc.collection.objects.link(o); H = max(globals().get('H', 0), v[:, 2].max())
    eye, tgt, fov = (x * 50, max(x * 75, H * 190), H * 62), (x * 50, 0, H * 46), 52
else:
    eye, tgt, fov = VIEWS[view]; E = np.array(eye, float); F = np.array(tgt, float) - E; F /= np.linalg.norm(F)
    for k, name in enumerate(kinds):
        P = places[places[:, 0] == k]; d = P[:, 1:4] - E; dist = np.linalg.norm(d, axis=1)
        if not len(P) or not os.path.exists(os.path.join(ART, 'mesh', f'SM_Reach{name}.lod0.reach')): continue
        if k >= kinds.index('GrassA'): P = P[(d @ F > dist * .35) & (dist < 6400) | (view == 'over')]
        if len(P): scatter('SM_Reach' + name, P)
    def box(c, h, col): bpy.ops.mesh.primitive_cube_add(location=np.array(c) * M, scale=np.array(h) * .01); o = bpy.context.object; m = bpy.data.materials.new('p'); m.diffuse_color = (*col, 1); m.use_nodes = True; m.node_tree.nodes['Principled BSDF'].inputs[0].default_value = (*col, 1); o.data.materials.append(m)
    if view not in ('over', 'creek', 'span'): [box(c, h, (.50, .49, .46)) for c, h in (((300, 0, 190), (130, 65, 55)), ((175, 0, 215), (38, 32, 34)), ((395, 45, 70), (14, 12, 72)), ((395, -45, 70), (14, 12, 72)), ((215, 45, 70), (14, 12, 72)), ((215, -45, 70), (14, 12, 72)))]; [box(c, h, (.18, .09, .05)) for c, h in (((-1000, 0, 125), (14, 22, 32)), ((-1000, 0, 172), (10, 10, 12)), ((-1000, 0, 48), (11, 17, 46)))]
cam = bpy.data.objects.new('cam', bpy.data.cameras.new('cam')); sc.collection.objects.link(cam); sc.camera = cam; cam.data.angle = math.radians(fov); cam.data.clip_end = 9000; cam.data.clip_start = .05; e, t = Vector(np.array(eye) * M), Vector(np.array(tgt) * M); cam.location = e; cam.rotation_euler = (t - e).to_track_quat('-Z', 'Y').to_euler()
cpp = open(os.path.join(HERE, '..', 'Calyx', 'Source', 'Calyx', 'EmeraldReach.cpp'), encoding='utf-8').read(); import re; yaw, pitch = (float(re.search(k + r' = (-?[\d.]+)f', cpp).group(1)) for k in ('SunYaw', 'SunPitch')); yr, pr = math.radians(yaw), math.radians(pitch); D = Vector((math.cos(pr) * math.cos(yr), -math.cos(pr) * math.sin(yr), math.sin(pr)))
if view == 'sheet': D = Vector((-.5, -.62, -.6))
sun = bpy.data.objects.new('sun', bpy.data.lights.new('sun', 'SUN')); sun.data.energy = 4.6; sun.data.color = (1, .87, .69); sun.data.angle = .012; sun.rotation_euler = D.to_track_quat('-Z', 'Y').to_euler(); sc.collection.objects.link(sun)
w = bpy.data.worlds.new('w'); sc.world = w; w.use_nodes = True; nt = w.node_tree; bg = nt.nodes['Background']; tc = nt.nodes.new('ShaderNodeTexCoord'); z = nt.nodes.new('ShaderNodeSeparateXYZ'); nt.links.new(tc.outputs['Generated'], z.inputs[0]); r = nt.nodes.new('ShaderNodeValToRGB'); nt.links.new(z.outputs[2], r.inputs[0]); r.color_ramp.elements[0].color = (.66, .70, .70, 1); r.color_ramp.elements[1].color = (.10, .22, .46, 1); r.color_ramp.elements[1].position = .75; x = r.color_ramp.elements.new(.16); x.color = (.42, .55, .68, 1); nt.links.new(r.outputs[0], bg.inputs[0]); bg.inputs[1].default_value = .95
sc.render.engine = 'CYCLES'; c = sc.cycles; c.samples = SPP; c.use_denoising = True; c.max_bounces = 5; c.transparent_max_bounces = 24; c.use_adaptive_sampling = True
try:
    pf = bpy.context.preferences.addons['cycles'].preferences; pf.compute_device_type = 'HIP'; pf.get_devices(); gpu = [d for d in pf.devices if d.type == 'HIP']; [setattr(d, 'use', d.type == 'HIP') for d in pf.devices]; c.device = 'GPU' if gpu else 'CPU'; print('device', c.device, [d.name for d in gpu])
except Exception as ex: print('cpu', ex)
sc.render.threads_mode = 'FIXED'; sc.render.threads = 8; sc.view_settings.view_transform = 'AgX'; sc.view_settings.look = 'AgX - Medium High Contrast'; sc.view_settings.exposure = .15; sc.render.resolution_x = W; sc.render.resolution_y = W * 9 // 16; os.makedirs(os.path.join(ART, 'preview'), exist_ok=True); name = view if view != 'sheet' else args[4]; sc.render.image_settings.file_format = 'JPEG'; sc.render.image_settings.quality = 90; sc.render.filepath = os.path.join(ART, 'preview', name + '.jpg'); print(f'scene {time.time()-T0:.1f}s', flush=True); bpy.ops.render.render(write_still=True); print(f'PREVIEW {name} {time.time()-T0:.1f}s', flush=True)
