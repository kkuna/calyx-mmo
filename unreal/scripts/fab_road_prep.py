"""Makes the scanned pieces of the old road ready for Unreal, from free Fab listings. Run once, before fab_road_import.py, from unreal:

    blender -b --factory-startup --python-exit-code 1 --python scripts/fab_road_prep.py

Save the zips named in art/README.md ("Roads and wrecks") to cache/fab-inspect/SourceArt/road first. Do not unpack them. This reads only the
files it asks for and writes to the folder `work` beside them: one .reach mesh a piece, in the place and size of the generated piece it stands
in for (see old_road_build.py), and textures of at most 2048. Nothing here goes into Git. See design/old-road.md.
"""
import glob, json, math, os, re, shutil, struct, subprocess, sys, zipfile
import bpy, numpy as np
sys.dont_write_bytecode = True
HERE = os.path.dirname(os.path.abspath(__file__)); SRC = os.path.join(os.path.dirname(HERE), 'cache', 'fab-inspect', 'SourceArt', 'road'); WORK = os.path.join(SRC, 'work'); os.makedirs(WORK, exist_ok=True)
SCANS = dict(Asphalt='tiggcjdo', Coarse='rltw3fp0', CrackA='rmopu2p2', CrackB='sfisjpg', Flakes='sblqjrp2', Debris='tlhjacuva', Rail='uh5gcflfa', BlockA='tlirffpfa', BlockB='tlirchzfa', BlockC='vjcrfiy', Cone='uhrhabqfa', Door='xgxnfd1', Hood='xgxnfbv', Fender='xf3rbbl',
             Tyre='yc2kdcsqx', Panel='xgxnadr', Boot='xgzhddc', Clutch='xh2kbey', Cars='burned-out-cars')  # the scan's own id, which is part of its zip's name


def archive(key):
    found = [f for f in glob.glob(os.path.join(SRC, '*.zip')) if SCANS[key] in os.path.basename(f).lower()]
    if len(found) != 1: raise SystemExit('FABROAD save the zip with "%s" in its name to %s first. See art/README.md' % (SCANS[key], SRC))
    return found[0]


def unpack(key, pattern):
    """The one file whose name matches, copied to work. Names inside the zip are never used as paths."""
    with zipfile.ZipFile(archive(key)) as z:
        got = [i for i in z.infolist() if re.fullmatch(pattern, os.path.basename(i.filename))]
        if len(got) != 1 or not 0 < got[0].file_size < 256 << 20: raise SystemExit('FABROAD %s: %d files match %s' % (key, len(got), pattern))
        out = os.path.join(WORK, 'in_%s_%s' % (key, re.sub(r'[^\w.-]', '_', os.path.basename(got[0].filename))))
        with open(out, 'wb') as f: f.write(z.read(got[0]))
    return out


def pixels(path, square=False):
    """A picture as height, width, 4 numbers from 0 to 1, no larger than 2048, just as the file has them."""
    im = bpy.data.images.load(path); im.colorspace_settings.name = 'Non-Color'; im.alpha_mode = 'CHANNEL_PACKED'
    if max(im.size) > 2048 or square: im.scale(2048, 2048)
    a = np.empty(im.size[0] * im.size[1] * 4, np.float32); im.pixels.foreach_get(a); a = a.reshape(im.size[1], im.size[0], 4); bpy.data.images.remove(im); return a


def picture(name, a):
    h, w = a.shape[:2]; full = np.ones((h, w, 4), np.float32); full[..., :a.shape[2]] = a[..., :4]; im = bpy.data.images.new(name, w, h, alpha=False); im.colorspace_settings.name = 'Non-Color'; im.pixels.foreach_set(full.ravel())
    im.filepath_raw = os.path.join(WORK, name + '.png'); im.file_format = 'PNG'; im.save(); bpy.data.images.remove(im)


MEAN = {}
def skin(name, colour, normal, orm):
    """Colour, normal and occlusion-roughness-metal. Keeps the average colour: the shader works out from it how light a spot is."""
    c = pixels(colour)[..., :3]; MEAN[name] = [float(v) for v in np.where(c <= .04045, c / 12.92, ((c + .055) / 1.055) ** 2.4).mean((0, 1))]; picture('T_ScanRoad%s_D' % name, c); picture('T_ScanRoad%s_N' % name, pixels(normal)[..., :3]); picture('T_ScanRoad%s_ORM' % name, orm if isinstance(orm, np.ndarray) else pixels(orm)[..., :3])


def scan(key):
    """Imports one glTF listing and its textures. Gives its meshes in file order: points in cm the way Unreal counts them, normals, UVs, triangles."""
    gltf = unpack(key, r'(SM_)?%s_tier_\d\.gltf' % SCANS[key]); blob = unpack(key, r'(SM_)?%s_tier_\d(_data)?\.bin' % SCANS[key]); doc = json.load(open(gltf, encoding='utf-8'))
    for b in doc['buffers']: b['uri'] = os.path.basename(blob)
    for k in ('images', 'textures', 'materials'): doc.pop(k, None)   # only the shape: the textures are read by themselves
    for m in doc['meshes']: [p.pop('material', None) for p in m['primitives']]
    json.dump(doc, open(gltf, 'w', encoding='utf-8')); skin(key, *(unpack(key, r'T_%s_\d[kK]_%s\.png' % (SCANS[key], s)) for s in ('B', 'N', 'ORM')))
    before = set(bpy.data.objects); bpy.ops.import_scene.gltf(filepath=gltf); return [shape(o) for o in sorted((o for o in bpy.data.objects if o not in before and o.type == 'MESH'), key=lambda o: o.name)]


def shape(o):
    me = o.data; me.calc_loop_triangles(); n = len(me.loops); v = np.empty(n, int); me.loops.foreach_get('vertex_index', v); co = np.empty(len(me.vertices) * 3); me.vertices.foreach_get('co', co); nr = np.empty(n * 3); me.corner_normals.foreach_get('vector', nr)
    uv = np.empty(n * 2); me.uv_layers.active.data.foreach_get('uv', uv); t = np.empty(len(me.loop_triangles) * 3, int); me.loop_triangles.foreach_get('loops', t); w = np.array(o.matrix_world); co = co.reshape(-1, 3)[v] @ w[:3, :3].T + w[:3, 3]; nr = nr.reshape(-1, 3) @ np.linalg.inv(w[:3, :3])
    row = np.round(np.concatenate([co, nr, uv.reshape(-1, 2)], 1), 5); row, back = np.unique(row, axis=0, return_inverse=True); back = back.ravel()
    return dict(p=row[:, :3] * (100, -100, 100), n=row[:, 3:6] * (1, -1, 1), uv=row[:, 6:] * (1, -1) + (0, 1), t=back[t].reshape(-1, 3)[:, ::-1])


def spin(s, deg):
    c, d = math.cos(math.radians(deg)), math.sin(math.radians(deg)); m = np.array(((c, d, 0), (-d, c, 0), (0, 0, 1))); return dict(s, p=s['p'] @ m, n=s['n'] @ m)
def fit(s, size=None, scale=1., foot=0.):
    """Middle over the origin, foot at `foot`. size stretches it to that many cm each way; None leaves a side alone."""
    lo, hi = s['p'].min(0), s['p'].max(0); k = np.array([scale if size is None or size[i] is None else size[i] / (hi[i] - lo[i]) for i in range(3)]); mid = (lo + hi) / 2; mid[2] = lo[2]; n = s['n'] / k; return dict(s, p=(s['p'] - mid) * k + (0, 0, foot), n=n / np.linalg.norm(n, axis=1, keepdims=True))


SIZES = {}
def save(name, key, *shapes):
    o, P, N, U, T = 0, [], [], [], []
    for s in shapes: P.append(s['p']); N.append(s['n']); U.append(s['uv']); T.append(s['t'] + o); o += len(s['p'])
    p, n, uv, t = map(np.concatenate, (P, N, U, T)); col = np.ones((len(p), 4)); d = p.max(0) - p.min(0); SIZES[name] = dict(triangles=len(t), size=[round(float(v)) for v in d])
    with open(os.path.join(WORK, 'SM_ScanRoad%s.reach' % name), 'wb') as f:
        f.write(struct.pack('<4sI', b'RCH1', 1) + struct.pack('<16sII', key.encode(), len(p), len(t))); [f.write(np.ascontiguousarray(a, '<f4').tobytes()) for a in (p, n, uv, col)]; f.write(np.ascontiguousarray(t, '<u4').tobytes())
    print('FABROAD %s: %d triangles, %.0f x %.0f x %.0f cm' % (name, len(t), *d), flush=True)


bpy.ops.wm.read_factory_settings(use_empty=True)
# ---- the road: two surfaces, and one picture with both cracks and the flaking paint in its three channels
for key in ('Asphalt', 'Coarse'): skin(key, *(unpack(key, r'T_%s_\dK_%s\.png' % (SCANS[key], s)) for s in ('B', 'N', 'ORM')))
mask = [pixels(unpack(k, r'T_%s_\dK_B-O\.png' % SCANS[k]), True)[..., 3] for k in ('CrackA', 'CrackB', 'Flakes')]; picture('T_ScanRoadMask', np.stack(mask, -1)); print('FABROAD mask means', [round(float(m.mean()), 3) for m in mask])
for i, s in enumerate(scan('Debris')): save('Chunk%d' % i, 'Debris', fit(s, foot=-1))
# ---- the rail, four metres like ours, with its posts going into the ground. The bent one has been leant on
rail = scan('Rail'); [print('FABROAD rail part', i, s['p'].min(0).round(), s['p'].max(0).round()) for i, s in enumerate(rail)]
long = [s for s in rail if np.ptp(s['p'][:, 0]) > 300 or np.ptp(s['p'][:, 1]) > 300]
def four(s): return fit(s if np.ptp(s['p'][:, 0]) > np.ptp(s['p'][:, 1]) else spin(s, 90), (404, None, None), foot=3)
a = four(long[0]); save('Rail', 'Rail', a)
b = four(long[1 % len(long)]); x = b['p'][:, 0] / 200; fall = np.clip((x + .1) / 1.1, 0, 1) ** 2; high = np.clip(b['p'][:, 2] / 68, 0, 1); p = b['p'].copy(); p[:, 1] -= (52 * fall + 9 * np.sin(x * 4)) * high; p[:, 2] -= (34 * fall + 4 * np.sin(x * 5 + 1)) * high; save('RailBent', 'Rail', dict(b, p=p))
# ---- concrete. The first two stand where old_road_build.py has its plain ones, the third where the overpass has its barrier
for key, name, size in (('BlockA', 'BlockA', (216, 61, None)), ('BlockB', 'BlockB', (176, None, None)), ('BlockC', 'Barrier', (302, 62, 84))): s = scan(key)[0]; save(name, key, fit(s if np.ptp(s['p'][:, 0]) > np.ptp(s['p'][:, 1]) else spin(s, 90), size))
# ---- what came off the cars, lying flat, and a cone
for key in ('Door', 'Hood', 'Fender', 'Tyre', 'Panel', 'Boot', 'Clutch', 'Cone'):
    s = scan(key)[0]; thin = int(np.argmin(np.ptp(s['p'], 0)))
    if key not in ('Tyre', 'Cone') and thin != 2: o = [i for i in range(3) if i != thin] + [thin]; flip = 1 if o in ([0, 1, 2], [1, 2, 0], [2, 0, 1]) else -1; s = dict(s, p=s['p'][:, o] * (1, flip, 1), n=s['n'][:, o] * (1, flip, 1))
    save(key, key, fit(s))
# ---- the cars come as an FBX inside a rar inside the zip. Windows' own tar opens it
rar = unpack('Cars', r'Burnedcars\.rar'); box = os.path.join(WORK, 'cars'); shutil.rmtree(box, ignore_errors=True); os.makedirs(box); tar = os.path.join(os.environ.get('SystemRoot', r'C:\Windows'), 'System32', 'tar.exe'); subprocess.run([tar, '-xf', rar, '-C', box], check=True)
before = set(bpy.data.objects); bpy.ops.import_scene.fbx(filepath=os.path.join(box, 'burnedcars.FBX')); at = lambda n: os.path.join(box, n + '.png')
for name, ob, pic, rough, turn in (('CarA', 'default002', 'burnedsedan', 'rough', 90), ('CarB', 'default001', 'burnedcrossover', 'r', -90)):
    orm = np.stack([pixels(at('%s_%s' % (pic, s)))[..., 0] for s in ('ao', rough, 'm')], -1); skin(name, at(pic + '_d'), at(pic + '_normal'), orm); s = fit(spin(shape(bpy.data.objects[ob]), turn), scale=.62); save(name, name, s)
json.dump(dict(mean=MEAN, sizes=SIZES), open(os.path.join(WORK, 'road.json'), 'w'), indent=1); print('FABROAD PREP COMPLETE: %d meshes' % len(SIZES))
