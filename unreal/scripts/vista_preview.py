"""Offline look at the vista inside the real valley, with the light, haze and lens of the opening shot.

blender --background --factory-startup --python-exit-code 1 --python scripts/vista_preview.py -- <view> [old|new] [width] [samples]

Run vista_layout.py first. Haze follows Unreal's height-fog formula and the numbers in EmeraldReach.cpp; exposure and sky
were matched by eye to a real capture. It is good for shape, layering and colour, not for judging Lumen or clouds.
Writes assets/vista/work/<view>-<old|new>.png.
"""
import bpy, json, math, os, struct, sys, time
import numpy as np
from mathutils import Matrix, Vector
sys.dont_write_bytecode = True
HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.dirname(HERE); REACH = os.path.join(ROOT, 'assets', 'reach'); VISTA = os.path.join(ROOT, 'assets', 'vista'); WORK = os.path.join(VISTA, 'work'); T0 = time.time()
VIEWS = { # eye, yaw, pitch, horizontal field of view
    'open': ((-1400, 0, 215), 0, -7, 82), 'zoom': ((-1400, 0, 215), -2, 6, 38), 'slope': ((-1400, 0, 215), -27, 4, 44), 'left': ((0, 0, 215), -62, 2, 82), 'right': ((-600, 0, 215), 52, 2, 82), 'back': ((600, 0, 215), 180, 2, 82), 'backleft': ((0, 0, 215), -125, 2, 82), 'backright': ((0, 0, 215), 120, 2, 82),
    'relay': ((3300, 300, 260), 5, 4, 82), 'fall': ((1500, 300, 215), 22, 12, 60), 'top': ((-1400, 0, 215), 16, 14, 40), 'rim': ((3000, -3300, 350), -20, 4, 82), 'air': ((-30000, -38000, 42000), 48, -32, 60) }
args = sys.argv[sys.argv.index('--') + 1:]; shot = args[0]; new = len(args) < 2 or args[1] == 'new'; W = int(args[2]) if len(args) > 2 else 1280; SPP = int(args[3]) if len(args) > 3 else 24
EYE, YAW, PITCH, FOV = VIEWS[shot]; ART = REACH; view = 'sheet'; M = np.array((.01, -.01, .01)); kinds = json.load(open(os.path.join(WORK, 'layout.json')))['kinds']
for o in list(bpy.data.objects): bpy.data.objects.remove(o)
sc = bpy.context.scene
# the reach preview already knows how to read .reach files, dress them and scatter them: borrow those functions, without its haze
src = open(os.path.join(HERE, 'reach_preview.py'), encoding='utf-8').read(); exec(src[src.index('def tex(nt'):src.index("if view == 'sheet':\n")])

def hazed(m):
    """Height fog exactly as Unreal integrates it, plus the thin blue of the atmosphere, over whatever the material shows."""
    nt = m.node_tree; N, L = nt.nodes, nt.links; out = next(n for n in N if n.type == 'OUTPUT_MATERIAL')
    if not out.inputs[0].links: return
    sh = out.inputs[0].links[0].from_socket
    def op(t, a, b=None):
        n = N.new('ShaderNodeMath'); n.operation = t
        for i, x in enumerate((a, b)):
            if x is None: continue
            if hasattr(x, 'links'): L.new(x, n.inputs[i])
            else: n.inputs[i].default_value = x
        return n.outputs[0]
    g = N.new('ShaderNodeNewGeometry'); z = N.new('ShaderNodeSeparateXYZ'); L.new(g.outputs[0], z.inputs[0]); cd = N.new('ShaderNodeCameraData'); dist = op('MAXIMUM', op('SUBTRACT', cd.outputs[2], 26), 0) # metres
    f = op('MULTIPLY', op('SUBTRACT', z.outputs[2], EYE[2] * .01), .0045); f = op('ADD', f, .0001234); part = op('DIVIDE', op('SUBTRACT', 1, op('POWER', 2, op('MULTIPLY', f, -1))), f)
    keep = op('MAXIMUM', op('POWER', 2, op('MULTIPLY', op('MULTIPLY', dist, -.0024), part)), .12); keep = op('MULTIPLY', keep, op('EXPONENT', op('MULTIPLY', dist, -.00012)))
    em = N.new('ShaderNodeEmission'); em.inputs[0].default_value = (*HAZE, 1); lp = N.new('ShaderNodeLightPath'); mx = N.new('ShaderNodeMixShader'); L.new(op('MULTIPLY', op('SUBTRACT', 1, keep), lp.outputs[0]), mx.inputs[0]); L.new(sh, mx.inputs[1]); L.new(em.outputs[0], mx.inputs[2]); L.new(mx.outputs[0], out.inputs[0])
HAZE = (.108, .126, .138)

# ---- the valley as it stands
places = np.fromfile(os.path.join(WORK, 'places.bin'), '<f4').reshape(-1, 10).astype(float); E = np.array(EYE, float); F = np.array((math.cos(math.radians(YAW)), math.sin(math.radians(YAW)), 0))
for k, name in enumerate(kinds):
    if new and name in ('Mountains', 'Fall'): continue
    P = places[places[:, 0] == k]; d = P[:, 1:4] - E; dist = np.linalg.norm(d, axis=1)
    if not len(P) or name in ('Motes', 'Birds') or not os.path.exists(os.path.join(ART, 'mesh', f'SM_Reach{name}.lod0.reach')): continue
    if k >= kinds.index('GrassA'): P = P[(d @ F > dist * .35) & (dist < (6400 if shot != 'air' else 0))]
    if len(P): scatter('SM_Reach' + name, P)

# ---- the relay, in plain bronze and stone
mats['casing'] = bpy.data.materials.new('casing'); mats['casing'].use_nodes = True; mats['casing'].node_tree.nodes['Principled BSDF'].inputs[0].default_value = (.30, .235, .155, 1)
for k, c in dict(bronze=(.12, .13, .10), salvage=(.17, .09, .055), vine=(.05, .07, .02)).items(): mats[k] = mats['casing'].copy(); mats[k].node_tree.nodes['Principled BSDF'].inputs[0].default_value = (*c, 1)
mats['glow'] = mats['casing'].copy(); b = mats['glow'].node_tree.nodes['Principled BSDF']; b.inputs['Emission Color'].default_value = (.1, .75, 1, 1); b.inputs['Emission Strength'].default_value = 2
ART = os.path.join(ROOT, 'assets', 'relay')
for n in ('Plinth', 'Ring', 'Vines'): scatter('SM_Relay' + n, np.array([[0, 3900, 430, 120, 0, 198, 0, 1, 1, 1.]]))

# ---- the vista
if new:
    sys.path.insert(0, HERE); import vista_look as look
    ART = VISTA; look.materials(mats, VISTA, REACH); table = look.table(ROOT)
    for n in ('Ranges', 'Forest', 'Mist', 'Fall'):
        if os.path.exists(os.path.join(VISTA, 'mesh', f'SM_Vista{n}.lod0.reach')): scatter('SM_Vista' + n, np.array([[0, *look.ORIGIN.get(n, (0, 0, 0)), 0, look.TURN.get(n, 0), 0, 1, 1, 1.]]))
        elif n == 'Forest' and os.path.exists(os.path.join(VISTA, 'forest.bin')): look.forest(scatter, VISTA)
    for name, rows in table.items(): ART = REACH if name.startswith('SM_Reach') else VISTA; scatter(name, rows)
for m in list(mats.values()): hazed(m)

cam = bpy.data.objects.new('cam', bpy.data.cameras.new('cam')); sc.collection.objects.link(cam); sc.camera = cam; cam.data.angle = math.radians(FOV); cam.data.clip_end = 9000; cam.data.clip_start = .1; cam.location = Vector(E * M)
y, p = math.radians(YAW), math.radians(PITCH); cam.rotation_euler = Vector((math.cos(p) * math.cos(y), -math.cos(p) * math.sin(y), math.sin(p))).to_track_quat('-Z', 'Y').to_euler()
y, p = math.radians(58), math.radians(-37); sun = bpy.data.objects.new('sun', bpy.data.lights.new('sun', 'SUN')); sun.data.energy = 5.6; sun.data.color = (1, .86, .66); sun.data.angle = .012; sun.rotation_euler = Vector((math.cos(p) * math.cos(y), -math.cos(p) * math.sin(y), math.sin(p))).to_track_quat('-Z', 'Y').to_euler(); sc.collection.objects.link(sun)
w = bpy.data.worlds.new('w'); sc.world = w; w.use_nodes = True; nt = w.node_tree; N, L = nt.nodes, nt.links; bg = N['Background']; tc = N.new('ShaderNodeTexCoord'); z = N.new('ShaderNodeSeparateXYZ'); L.new(tc.outputs['Generated'], z.inputs[0]); r = N.new('ShaderNodeValToRGB'); L.new(z.outputs[2], r.inputs[0])
r.color_ramp.elements[0].color = (.20, .225, .235, 1); r.color_ramp.elements[1].color = (.10, .155, .235, 1); r.color_ramp.elements[1].position = .8; x = r.color_ramp.elements.new(.3); x.color = (.155, .215, .275, 1)
mp = N.new('ShaderNodeMapping'); L.new(tc.outputs['Generated'], mp.inputs[0]); mp.inputs['Scale'].default_value = (1, 1, 2.6); cl = N.new('ShaderNodeTexNoise'); L.new(mp.outputs[0], cl.inputs[0]); cl.inputs['Scale'].default_value = 3.1; cl.inputs['Detail'].default_value = 7; cr = N.new('ShaderNodeValToRGB'); L.new(cl.outputs[0], cr.inputs[0]); cr.color_ramp.elements[0].position = .5; cr.color_ramp.elements[1].position = .68; cr.color_ramp.elements[1].color = (.7, .7, .7, 1)
mx = N.new('ShaderNodeMix'); mx.data_type = 'RGBA'; L.new(cr.outputs[0], mx.inputs[0]); L.new(r.outputs[0], mx.inputs[6]); mx.inputs[7].default_value = (.37, .37, .35, 1); L.new(mx.outputs[2], bg.inputs[0]); lp = N.new('ShaderNodeLightPath'); st = N.new('ShaderNodeMath'); st.operation = 'MULTIPLY_ADD'; L.new(lp.outputs[0], st.inputs[0]); st.inputs[1].default_value = 1 - 2.2; st.inputs[2].default_value = 2.2; L.new(st.outputs[0], bg.inputs[1]) # the sky light is stronger than the sky it shows
sc.render.engine = 'CYCLES'; c = sc.cycles; c.samples = SPP; c.use_denoising = True; c.max_bounces = 4; c.transparent_max_bounces = 24
try:
    pf = bpy.context.preferences.addons['cycles'].preferences; pf.compute_device_type = 'HIP'; pf.get_devices(); gpu = [d for d in pf.devices if d.type == 'HIP']; [setattr(d, 'use', d.type == 'HIP') for d in pf.devices]; c.device = 'GPU' if gpu else 'CPU'
except Exception as ex: print('cpu', ex)
sc.render.threads_mode = 'FIXED'; sc.render.threads = 8; sc.view_settings.view_transform = 'Raw'; sc.render.resolution_x = W; sc.render.resolution_y = W * 9 // 16; sc.render.image_settings.file_format = 'OPEN_EXR'; sc.render.image_settings.color_mode = 'RGB'
name = f'{shot}-{"new" if new else "old"}'; exr = os.path.join(WORK, name + '.exr'); sc.render.filepath = exr; print(f'scene {time.time()-T0:.1f}s', flush=True); bpy.ops.render.render(write_still=True)
im = bpy.data.images.load(exr); im.colorspace_settings.name = 'Non-Color'; a = np.zeros(W * (W * 9 // 16) * 4, 'f4'); im.pixels.foreach_get(a); a = a.reshape(-1, 4)[:, :3] * 1.138 * .82
t = np.clip(a * (2.51 * a + .03) / (a * (2.43 * a + .59) + .14), 0, 1); t = np.where(t < .0031308, t * 12.92, 1.055 * np.maximum(t, 1e-6) ** (1 / 2.4) - .055)
o = bpy.data.images.new('o', W, W * 9 // 16); o.colorspace_settings.name = 'sRGB'; b = np.ones((len(t), 4), 'f4'); b[:, :3] = t; o.pixels.foreach_set(b.ravel()); o.filepath_raw = os.path.join(WORK, name + '.png'); o.file_format = 'PNG'; o.save(); os.remove(exr); print(f'PREVIEW {name} {time.time()-T0:.1f}s', flush=True)
