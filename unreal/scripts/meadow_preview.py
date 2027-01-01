"""Offline before and after of the meadow: real placements, variants, paints and LOD distances, at the game camera.

blender --background --factory-startup --python-exit-code 1 --python scripts/meadow_preview.py -- <view> <old|new> [width] [samples]
blender ... -- sheet <name,name.1,...> [width] [samples]

Run meadow_layout.py first. Blender's light is a stand-in: it judges shape, height, density and colour balance, not exposure.
Writes assets/meadow/work/<view>-<old|new>.png. Uses the GPU, so keep it small while Unreal is open.
"""
import bpy, json, math, os, struct, sys, time
import numpy as np
from mathutils import Matrix, Vector
sys.dont_write_bytecode = True
HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.dirname(HERE); REACH, MEADOW = (os.path.join(ROOT, 'assets', d) for d in ('reach', 'meadow')); WORK = os.path.join(MEADOW, 'work'); T0 = time.time()
VIEWS = { # eye, yaw, pitch. The first three are the camera of the matching game captures
    'opening': ((-1400, 48, 215), 0, -8), 'gate': ((180, -949, 215), -85, -9), 'creek': ((2167, -736, 205), -15, -9), 'flowers': ((-760, 250, 150), 62, -16) }
args = sys.argv[sys.argv.index('--') + 1:]; shot, which = args[0], args[1]; W = int(args[2]) if len(args) > 2 else 1280; SPP = int(args[3]) if len(args) > 3 else 20; new = which != 'old'
for o in list(bpy.data.objects): bpy.data.objects.remove(o)
sc = bpy.context.scene; M = np.array((.01, -.01, .01)); ART = REACH; view = 'sheet'  # 'sheet' leaves the distance haze out
src = open(os.path.join(HERE, 'reach_preview.py'), encoding='utf-8').read(); exec(src[src.index('def tex(nt'):src.index('from mathutils import Matrix, Vector\ndef scatter')]); scatter_src = src[src.index('def scatter'):src.index("if view == 'sheet':\n")].replace('src = load(name, lod)', 'src = dressed(name, lod, paint)').replace('lod=0):', 'lod=0, paint=None):'); reach_load = load

def repaint(c, paint): # Repaint() in EmeraldReach.cpp
    v = c[:, :3] * 255; r, g = v[:, 0], v[:, 1]; out = v.copy(); mix = lambda a, b, t: np.asarray(a) + (np.asarray(b) - np.asarray(a)) * np.clip(t, 0, 1)[:, None]; petal = (r > 110) & (r > g * 1.5); t = (r - 148) / 70
    if paint == 'Pink': out[petal] = mix((190., 74, 112), (238., 150, 176), t)[petal]
    if paint == 'Ivory': out[petal] = mix((214., 184, 122), (244., 234, 208), t)[petal]
    if paint == 'Pale': k = (r > 140) & (r > g); out[k] = (v * .4 + np.array((240, 226, 184)) * .6)[k]
    if paint == 'Lush': k = g >= r; out[k] = np.minimum(v * (.86, 1.12, .95), 255)[k]
    return np.column_stack([out / 255, c[:, 3]])
def dressed(name, lod, paint):
    global ART
    ART = MEADOW if 'Meadow' in name else REACH
    while lod and not os.path.exists(os.path.join(ART, 'mesh', f'{name}.lod{lod}.reach')): lod -= 1
    n0 = set(bpy.data.materials); o = reach_load(name, lod); ca = o.data.color_attributes['C']; c = np.zeros(len(ca.data) * 4, 'f4'); ca.data.foreach_get('color', c); ca.data.foreach_set('color', repaint(c.reshape(-1, 4).astype(float), paint).astype('f4').ravel()); o.name = f'{name}.{lod}.{paint}'; ART = REACH; return o
exec(scatter_src)

if shot == 'sheet':
    x = 0; H = 1
    for n in which.split(','):
        n, _, paint = n.partition(':'); l = int(n[-1]) if n[-2] == '.' else 0; n = n[:-2] if n[-2] == '.' else n; o = dressed('SM_' + n, l, paint); v = np.zeros(len(o.data.vertices) * 3, 'f4'); o.data.vertices.foreach_get('co', v); v = v.reshape(-1, 3); o.location = (x - v[:, 0].min(), 0, 0); x += np.ptp(v[:, 0]) * 1.06 + .04; sc.collection.objects.link(o); H = max(H, v[:, 2].max())
    eye, tgt, fov = Vector((x / 2, -max(x * .85, 1.6), .62 * H + .25)), Vector((x / 2, 0, .40)), 62
else:
    info = json.load(open(os.path.join(WORK, 'places-%s.json' % which))); kinds = info['kinds']; P = np.fromfile(os.path.join(WORK, 'places-%s.bin' % which), '<f4').reshape(-1, 12).astype(float); E, yaw, pitch = VIEWS[shot]; E = np.array(E, float); yr, pr = math.radians(yaw), math.radians(pitch); F = np.array((math.cos(pr) * math.cos(yr), math.cos(pr) * math.sin(yr), math.sin(pr))); tris = 0
    for k, name in enumerate(kinds):
        Q = P[P[:, 0] == k]; d = Q[:, 1:4] - E; dist = np.linalg.norm(d, axis=1); plant = k >= kinds.index('GrassA')
        if name in ('Mountains', 'Birds', 'Motes', 'Fall') or not len(Q): continue
        if plant: keep = (d @ F > dist * .45) & (dist < 5600) | (dist < 250); Q, dist = Q[keep], dist[keep]
        if not plant: scatter('SM_Reach' + name, Q); continue
        for v in np.unique(Q[:, 10]):
            for p in np.unique(Q[:, 11]):
                s = (Q[:, 10] == v) & (Q[:, 11] == p); mesh = info['meshes'][name][int(v)]; sw = info['switch'][mesh]; lod = np.digitize(dist, [x * 100 for x in sw])
                for l in range(len(sw) + 1):
                    if (s & (lod == l)).any(): scatter(mesh, Q[s & (lod == l)], l, info['paints'][int(p)])
    b = np.array((math.sin(yr), -math.cos(yr), 0)) * 48; c = E + b + np.array((math.cos(yr), math.sin(yr), 0)) * 378  # the Seeker, as a scale
    for z, h, col in ((46, (11, 17, 46), (.05, .05, .05)), (122, (14, 22, 30), (.18, .05, .04)), (168, (10, 9, 12), (.15, .10, .07))):
        bpy.ops.mesh.primitive_cube_add(location=np.array((c[0], c[1], z)) * M, scale=np.array(h) * .01); o = bpy.context.object; o.rotation_euler.z = -yr; m = bpy.data.materials.new('p'); m.use_nodes = True; m.node_tree.nodes['Principled BSDF'].inputs[0].default_value = (*col, 1); o.data.materials.append(m)
    eye, tgt, fov = Vector(E * M), Vector((E + F * 1000) * M), 82
cam = bpy.data.objects.new('cam', bpy.data.cameras.new('cam')); sc.collection.objects.link(cam); sc.camera = cam; cam.data.angle = math.radians(fov); cam.data.clip_end = 9000; cam.location = eye; cam.rotation_euler = (tgt - eye).to_track_quat('-Z', 'Y').to_euler()
yr, pr = math.radians(58), math.radians(-37); D = Vector((math.cos(pr) * math.cos(yr), -math.cos(pr) * math.sin(yr), math.sin(pr))) if shot != 'sheet' else Vector((-.5, .62, -.6))
sun = bpy.data.objects.new('sun', bpy.data.lights.new('sun', 'SUN')); sun.data.energy = 4.2; sun.data.color = (1, .87, .69); sun.data.angle = .012; sun.rotation_euler = D.to_track_quat('-Z', 'Y').to_euler(); sc.collection.objects.link(sun)
w = bpy.data.worlds.new('w'); sc.world = w; w.use_nodes = True; w.node_tree.nodes['Background'].inputs[0].default_value = (.42, .52, .62, 1); w.node_tree.nodes['Background'].inputs[1].default_value = .7
sc.render.engine = 'CYCLES'; c = sc.cycles; c.samples = SPP; c.use_denoising = True; c.max_bounces = 4; c.transparent_max_bounces = 16
try:
    pf = bpy.context.preferences.addons['cycles'].preferences; pf.compute_device_type = 'HIP'; pf.get_devices(); gpu = [d for d in pf.devices if d.type == 'HIP']; [setattr(d, 'use', d.type == 'HIP') for d in pf.devices]; c.device = 'GPU' if gpu else 'CPU'
except Exception as ex: print('cpu', ex)
sc.render.threads_mode = 'FIXED'; sc.render.threads = 6; sc.view_settings.view_transform = 'AgX'; sc.view_settings.look = 'AgX - Medium High Contrast'; sc.view_settings.exposure = 1.3; sc.render.resolution_x = W; sc.render.resolution_y = W * 9 // 16; sc.render.image_settings.file_format = 'PNG'
sc.render.filepath = os.path.join(WORK, f'{shot}-{"sheet" if shot == "sheet" else which}.png' if shot != 'sheet' or len(args) < 5 else args[4] + '.png'); bpy.ops.render.render(write_still=True); print(f'PREVIEW {sc.render.filepath} {time.time() - T0:.1f}s', flush=True)
