"""Draws the combat effects offline to assets/battlefx/preview. Nothing here ships.

& "C:/Program Files/Blender Foundation/Blender 5.3/blender.exe" -b --factory-startup --python-exit-code 1 --python scripts/battlefx_preview.py -- [view ...]

The shader texts are the ones in battlefx_import.py, turned into GLSL, on the meshes from battlefx_build.py. Two stages:
  real    over a captured frame of the valley, from the same camera, so the light and colours behind are the game's own
  field   a plain stand-in meadow with a slope, knee-high grass and figures, for other cameras
No bloom, fog or anti-aliasing from the engine. Judge shape, size and legibility here, and brightness once more in the game.
"""
import array, ast, json, math, os, re, sys
import bpy, gpu, numpy as np
from gpu_extras.batch import batch_for_shader
from mathutils import Matrix, Vector
sys.dont_write_bytecode = True
HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.dirname(HERE); ART = os.path.join(ROOT, 'assets', 'battlefx'); OUT = os.path.join(ART, 'preview'); os.makedirs(OUT, exist_ok=True); gpu.init()
FRAME = os.path.join(ROOT, 'results', 'opening-20270101-051552', 'opening.png')
args = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else []
NS = {}
for node in ast.parse(open(os.path.join(HERE, 'battlefx_import.py'), encoding='utf-8').read()).body:
    if isinstance(node, ast.Assign) and isinstance(node.targets[0], ast.Name) and node.targets[0].id in ('SENT', 'DOME', 'CREST', 'LIFT', 'GROUND', 'TAPE', 'STREAK', 'THROW', 'SPARK', 'CARD'): exec(compile(ast.Module([node], []), 'fx', 'exec'), NS)

# ------------------------------------------------------------------ HLSL to GLSL
def glsl(s):
    s = re.sub(r'//.*', '', s); s = re.sub(r'(?<![\w.])(\d+)(?![\w.])', r'\1.', s); s = re.sub(r'\bfloat([234])\b', r'vec\1', s)
    for a, b in ((r'\blerp\(', 'mix('), (r'\bfrac\(', 'fract('), (r'\batan2\(', 'atan('), (r'\bsaturate\(', 'sat('), (r'\b(\w+)\.SampleLevel\(\w+Sampler,', r'textureLod(\1,'), (r'\b(\w+)\.Sample\(\w+Sampler,', r'texture(\1,')): s = re.sub(a, b, s)
    return s
SAT = 'float sat(float x) { return clamp(x, 0., 1.); }\n'
ATTR = [('VEC3', k) for k in ('P', 'Flat', 'Run', 'Up')] + [('VEC4', 'uvAB'), ('VEC4', 'uvC'), ('VEC4', 'c0'), ('VEC4', 'c1'), ('VEC4', 'c2')]
def shader(name, look, place):
    i = gpu.types.GPUShaderCreateInfo(); f = gpu.types.GPUStageInterfaceInfo('fx_' + name); sent = 'float Birth = c0.x, Life = c0.y, Seed = c0.z, Level = c0.w, HueR = c1.x, HueG = c1.y, HueB = c1.z, Kind = c1.w, X0 = c2.x, X1 = c2.y, X2 = c2.z, X3 = c2.w, T = CamT.w, Glow = 2.4;\nvec3 Cam = CamT.xyz; '
    for k, (t, n) in enumerate(ATTR): i.vertex_in(k, t, n)
    for t, n in [('VEC3', 'vP'), ('VEC3', 'vL'), ('VEC4', 'vAB'), ('VEC4', 'vC'), ('VEC4', 'v0'), ('VEC4', 'v1'), ('VEC4', 'v2')]: f.smooth(t, n)
    i.push_constant('MAT4', 'VP'); i.push_constant('VEC4', 'CamT'); i.sampler(0, 'FLOAT_2D', 'Tex'); i.sampler(1, 'FLOAT_2D', 'Heights'); i.vertex_out(f); i.fragment_out(0, 'VEC4', 'Out')
    uv = 'vec2 S = %s.xy, A = %s.xy, B = %s.zw, C = %s.xy, R1 = %s.zw, R2 = %s.xy; '
    i.vertex_source(SAT + 'vec3 Place() { ' + sent + uv % (('uvAB',) * 3 + ('uvC', 'uvAB', 'uvC')) + '\n' + glsl(place or 'return float3(0, 0, 0);') + '}\nvoid main() { vL = uvC.zww; vP = P + Place(); vL = Up; vAB = uvAB; vC = uvC; v0 = c0; v1 = c1; v2 = c2; gl_Position = VP * vec4(vP, 1.); }')
    i.fragment_source(SAT + 'float Cover; vec3 Look() { vec4 c0 = v0, c1 = v1, c2 = v2; ' + sent + 'vec3 P = vP, L = vL, NW = vL; ' + uv % (('vAB',) * 3 + ('vC', 'vAB', 'vC')) + '\n' + glsl(look) + '}\nvoid main() { vec3 c = Look(); if (any(isnan(c)) || isnan(Cover)) { Out = vec4(50., 0., 50., 1.); return; } Out = vec4(c, Cover); }')
    return gpu.shader.create_from_info(i)
SH = dict(Dome=shader('dome', NS['DOME'], None), Ground=shader('ground', NS['GROUND'], NS['LIFT']), Streak=shader('streak', NS['STREAK'], NS['TAPE']), Burst=shader('burst', NS['CARD'] + NS['SPARK'], NS['CARD'] + NS['THROW']))
MAN = json.load(open(os.path.join(ART, 'battlefx.json'))); BLOB = open(os.path.join(ART, 'battlefx.bin'), 'rb').read()
def part(name):
    m = MAN['parts'][name]; n, o = m['vertices'], m['offset']; return np.frombuffer(BLOB, 'f4', n * 16, o).reshape(n, 16), np.frombuffer(BLOB, 'u4', m['triangles'] * 3, o + n * 64)

# ------------------------------------------------------------------ stage
def height(x, y): return 130 * np.clip((np.asarray(y, 'f8') - 500) / 900, 0, 1) ** 1.5 * (1 + .1 * np.sin(np.asarray(x) * .004))
def plain():
    i = gpu.types.GPUShaderCreateInfo(); f = gpu.types.GPUStageInterfaceInfo('fx_plain'); i.vertex_in(0, 'VEC3', 'pos'); i.vertex_in(1, 'VEC3', 'nor'); i.vertex_in(2, 'VEC4', 'dye'); f.smooth('VEC3', 'vN'); f.smooth('VEC4', 'vV'); i.push_constant('MAT4', 'VP'); i.vertex_out(f); i.fragment_out(0, 'VEC4', 'Out')
    i.vertex_source('void main() { vN = nor; vV = dye; gl_Position = VP * vec4(pos, 1.); }'); i.fragment_source('void main() { vec3 n = normalize(vN); Out = vec4(vV.rgb * (1.1 * vec3(1., .9, .74) * max(dot(n, vec3(.52, -.42, .74)), 0.) + (.5 + .5 * n.z) * vec3(.55, .65, .8) * .7), 1.); }'); return gpu.shader.create_from_info(i)
def screen():
    i = gpu.types.GPUShaderCreateInfo(); f = gpu.types.GPUStageInterfaceInfo('fx_screen'); i.vertex_in(0, 'VEC2', 'pos'); f.smooth('VEC2', 'vU'); i.sampler(0, 'FLOAT_2D', 'Img'); i.vertex_out(f); i.fragment_out(0, 'VEC4', 'Out'); i.vertex_source('void main() { vU = pos * .5 + .5; gl_Position = vec4(pos, .9999, 1.); }'); i.fragment_source('void main() { Out = vec4(texture(Img, vU).rgb, 1.); }'); return gpu.shader.create_from_info(i)
PLAIN, SCREEN = plain(), screen()
def figure(x, y, tall=180, wide=24, dye=(.16, .05, .03)):
    """A rough person: enough to hide what stands behind them and to give a sense of size."""
    out = []; z0 = float(height(x, y)); rings = [(0, .5), (.45, .75), (.55, .7), (.8, 1.05), (.86, .4), (.9, .45), (.95, .5), (1, .25)]
    for (a, r), (b, s) in zip(rings, rings[1:]):
        for k in range(12):
            q, w = k / 12 * math.tau, (k + 1) / 12 * math.tau; c = [(math.cos(q) * r, math.sin(q) * r, a), (math.cos(w) * r, math.sin(w) * r, a), (math.cos(w) * s, math.sin(w) * s, b), (math.cos(q) * s, math.sin(q) * s, b)]
            for i in (0, 1, 2, 0, 2, 3): out.append((x + c[i][0] * wide * .8, y + c[i][1] * wide, z0 + c[i][2] * tall, math.cos((q + w) / 2), math.sin((q + w) / 2), .2, *dye, 1))
    return np.array(out, 'f4')
rng = np.random.default_rng(4); g = np.linspace(-3000, 3000, 121); gx, gy = np.meshgrid(g, g); q = np.arange(121 * 121).reshape(121, 121); quad = np.stack([q[:-1, :-1], q[:-1, 1:], q[1:, 1:], q[:-1, :-1], q[1:, 1:], q[1:, :-1]], -1).reshape(-1)
land = np.stack([gx, gy, height(gx, gy)], -1).reshape(-1, 3)[quad]; soil = np.tile([.075, .1, .03, 1], (len(land), 1)) * np.repeat(rng.uniform(.8, 1.2, len(land) // 3), 3)[:, None]
n = 260000; at = rng.uniform(-1800, 1800, (n, 2)); turn = rng.uniform(0, 6.3, n); tall = rng.uniform(9, 30, n); root = np.stack([at[:, 0], at[:, 1], height(*at.T)], -1); side = np.stack([np.cos(turn), np.sin(turn), 0 * turn], -1) * 1.1
blade = np.stack([root - side, root + side, root + np.stack([np.sin(turn) * 5, np.cos(turn) * 5, tall], -1)], 1).reshape(-1, 3); leaf = np.tile([[.05, .075, .02, .5], [.05, .075, .02, .5], [.17, .23, .06, 1]], (n, 1))
FIELD = np.vstack([np.hstack([land, np.tile([0, 0, 1], (len(land), 1)), soil]), np.hstack([blade, np.tile([0, 0, 1], (n * 3, 1)), leaf])]).astype('f4')
FLOOR = np.array([(x * 9000, y * 9000, 0, 0, 0, 1, 0, 0, 0, 1) for x, y in ((-1, -1), (1, -1), (1, 1), (-1, -1), (1, 1), (-1, 1))], 'f4')
def solid(data): return batch_for_shader(PLAIN, 'TRIS', dict(pos=np.ascontiguousarray(data[:, :3]), nor=np.ascontiguousarray(data[:, 3:6]), dye=np.ascontiguousarray(data[:, 6:10])))
def texture(img, fmt): return gpu.types.GPUTexture((img.shape[1], img.shape[0]), format=fmt, data=gpu.types.Buffer('FLOAT', img.size, img.ravel().astype('f4')))
def load(path): im = bpy.data.images.load(path); im.colorspace_settings.name = 'Non-Color'; im.alpha_mode = 'CHANNEL_PACKED'; w, h = im.size; return np.array(im.pixels[:], 'f4').reshape(h, w, 4)
NOISE = texture(load(os.path.join(ART, 'T_BattleFxNoise.png'))[::-1], 'RGBA8'); NOISE.extend_mode('REPEAT'); NOISE.filter_mode(True)
hx, hy = np.meshgrid((np.arange(280) + .5) * 70 - 14000, (np.arange(160) + .5) * 70 - 5600); flat = hx * 0
HEIGHTS = {k: texture(np.dstack([h, flat, flat, flat + 1]), 'RGBA16F') for k, h in dict(field=height(hx, hy), real=flat).items()}
for t in HEIGHTS.values(): t.extend_mode('EXTEND'); t.filter_mode(True)
def film(x): x = np.clip(x, 0, 60) * .75; return np.clip(x * (2.51 * x + .03) / (x * (2.43 * x + .59) + .14), 0, 1) ** (1 / 2.2)
curve = np.linspace(0, 12, 20000); REAL = None
def real():
    global REAL
    if REAL is None: px = load(FRAME)[..., :3]; REAL = texture(np.dstack([np.interp(px, film(curve), curve), px[..., 0] * 0 + 1]), 'RGBA16F'); REAL.filter_mode(True)
    return REAL

# ------------------------------------------------------------------ effects, set up as CalyxBattleFx.cpp does
ARC, FLAME, ICE, JADE, GOLD, PALE = (.14, .9, 1.05), (1.35, .4, .06), (.36, .78, 1.25), (.62, 1., .8), (1.2, .74, .2), (.85, .84, .74)
def turn(yaw): a = math.radians(yaw); return np.array([[math.cos(a), -math.sin(a), 0], [math.sin(a), math.cos(a), 0], [0, 0, 1]])
def fx(name, at, scale, hue, kind, age, life, level=1, x=(0, 0, 0, 0), rot=np.eye(3), seed=.37): return dict(name=name, at=np.array(at, 'f8'), m=rot @ np.diag(np.array(scale, 'f8')), hue=hue, kind=kind, age=age, life=life, level=level, x=x, seed=seed)
def dome(x, y, age, quiet=1): z = float(height(x, y)); return [fx('Ground', (x, y, 0), (4.5, 4.5, 1), ARC, 0, age, 3.5, x=(z, 1, 450, 0)), fx('Dome', (x, y, z), (4.5,) * 3, ARC, 0, age, 3.5, x=(quiet, 0, 0, 0))]
def ward(x, y, age): return [fx('Dome', (x, y, float(height(x, y)) + 88), (.66, .66, 1.05), ARC, 1, age, 2.6, x=(1, 0, 0, 0))]
def taunt(x, y, age): return [fx('Ground', (x, y, 0), (6.5, 6.5, 1), ARC, 1, age, .75, x=(float(height(x, y)), 1, 650, 0))]
def slam(x, y, yaw, age): return [fx('Ground', (x, y, 0), (3.9, 3.9, 1), ARC, 2, age, 1., x=(float(height(x, y)), 1, 390, 1.05), rot=turn(yaw))]
def along(a, b): d = np.array(b, 'f8') - a; f = d / np.linalg.norm(d); r = np.cross((0, 0, 1), f); r /= np.linalg.norm(r); return np.stack([f, r, np.cross(f, r)], 1), np.linalg.norm(d)
def arrow(kind, a, b, age): R, L = along(a, b); skilled = kind > 0; tail = (420 if skilled and kind != 4 else 300 if skilled else 220); return [fx('Streak', a, (L / 100, 1, 1), (PALE, FLAME, ICE, JADE, GOLD)[kind], kind, age, L / 3600, level=1, x=(min(1, tail / L), (2, 13, 11, 11, 4.5)[kind], .18, min(1, 58 / L)), rot=R)]
def lunge(a, b, age):
    out = []
    for k, (wide, side, low) in enumerate(((30, 0, 0), (13, -42, 1), (13, 42, 1))): p, q = (a[0], a[1] + side, 38 if low else a[2]), (b[0] - 90 * low, b[1] + side * .4, 55 if low else b[2]); R, L = along(p, q); out.append(fx('Streak', p, (L / 100, 1, 1), ARC, 5, age, .07, x=(1, wide, .26, 0), rot=R, seed=.37 + k * .2))
    return out
def burst(kind, at, age, weak=0, n=(-1, 0, .35), life=None): z = np.array(n, 'f8'); z /= np.linalg.norm(z); x = np.cross((0, 1, 0), z); x /= np.linalg.norm(x); return [fx('Burst', at, (1.6,) * 3 if kind == 3 else (1, 1, 1), (ARC, FLAME, ICE, JADE, GOLD, JADE)[kind], kind, age, life or (.42, .7, .85, .6, .35, .35)[kind], x=(1, weak, 0, 0), rot=np.stack([x, np.cross(z, x), z], 1))]
HERO = ((-378, 48, 190), 82, 0, -3.6); BACK = ((-900, -120, 300), 70, 8, -9); FAR = ((-2300, 0, 320), 60, 0, -5); SIDE = ((-420, -560, 190), 74, 48, -7); AIM = ((-235, 48, 172), 60, 0, -3)
crowd = [(300 * math.cos(k * 1.1) * (1 + k * .22) + 500, 320 * math.sin(k * 1.1) * (1 + k * .2), 0) for k in range(12)]
VIEWS = dict(
    dome_in=('real', HERO, dome(0, 0, 1.6), [(0, 0)]), dome_out=('real', HERO, dome(1000, -60, 1.6), [(0, 0)]), dome_rise=('real', HERO, dome(1000, -60, .2), [(0, 0)]), dome_end=('real', HERO, dome(1000, -60, 3.12), [(0, 0)]), dome_far=('field', FAR, dome(0, 0, 1.3), [(0, 0), (150, 120), (-120, -200)]), dome_slope=('field', BACK, dome(200, 650, 1.3), [(200, 650), (300, 500)]),
    domes=('field', BACK, sum((dome(x, y, 1.2 + .2 * i, .58) for i, (x, y) in enumerate([(200, 0), (560, 260), (420, -380)])), []), [(200, 0), (560, 260), (420, -380), (260, 120)]),
    taunt=('real', HERO, taunt(0, 0, .2) + ward(0, 0, .2), [(0, 0)]), taunt_late=('field', BACK, taunt(0, 0, .42) + ward(0, 0, .42), [(0, 0)]), ward=('real', HERO, ward(0, 0, 1.2), [(0, 0)]),
    slam=('real', HERO, slam(0, 0, 0, .14) + burst(0, (300, 0, 100), .06), [(0, 0)]), slam_late=('field', SIDE, slam(0, 0, 0, .34), [(0, 0)]), lunge=('field', SIDE, lunge((-40, 0, 125), (330, 0, 125), .1) + burst(0, (330, 0, 125), .04), [(0, 0)]), lunge_own=('real', HERO, lunge((-20, 22, 125), (330, 10, 125), .1) + burst(0, (335, 10, 125), .05), [(0, 0)]),
    arrows=('field', SIDE, sum((arrow(k, (-700, 90 + k * 110, 110 + k * 14), (2600, 90 + k * 110, 150 + k * 14), .16 + .02 * k) for k in range(5)), []), [(0, 0)]), arrows_own=('real', AIM, sum((arrow(k, (60, 20, 140), (3000, -700 + k * 330, 190), .16) for k in range(5)), []), [(0, 0)]),
    hits=('field', ((-260, 0, 150), 74, 0, -4), sum((burst(k, (150, -230 + 115 * k, 130), (.07, .16, .14, .12, .06)[k], weak=k == 0) for k in range(5)), []), []), hits_late=('field', ((-260, 0, 150), 74, 0, -4), sum((burst(k, (150, -230 + 115 * k, 130), (.2, .36, .4, .3, .18)[k], weak=k == 0) for k in range(5)), []), []), hits_far=('real', HERO, sum((burst(k, (1100, -500 + 250 * k, 110), (.07, .16, .14, .12, .06)[k], weak=k == 0) for k in range(5)), []), [(0, 0)]),
    crowd=('field', ((-1050, 0, 420), 74, 0, -12), dome(260, 40, 1.4) + taunt(900, -300, .25) + slam(620, 260, 20, .2) + sum((arrow(k % 5, (-200 + 60 * k, -700 + 130 * k, 130), (1500, 60 + 20 * k, 150), .15 + .02 * k) for k in range(9)), []) + sum((burst(k % 5, (1380, -40 + 40 * k, 120 + 12 * k), .08 + .03 * k) for k in range(5)), []), [(x, y) for x, y, _ in crowd] + [(1400, 60)]))

W, H, SS, NOW = 1280, 720, 2, 40.
def draw(name):
    stage, (eye, fov, yaw, pitch), effects, people = VIEWS[name]; eye = Vector(eye); a, b = math.radians(yaw), math.radians(pitch)
    fwd = Vector((math.cos(a) * math.cos(b), math.sin(a) * math.cos(b), math.sin(b))); right = Vector((0, 0, 1)).cross(fwd).normalized(); up = fwd.cross(right); R = Matrix((right, up, fwd)).to_4x4(); k = 1 / math.tan(math.radians(fov) / 2); zn, zf = 10, 9000 # left-handed: X forward, Y right, Z up
    VP = Matrix(((k, 0, 0, 0), (0, k * W / H, 0, 0), (0, 0, (zf + zn) / (zf - zn), -2 * zf * zn / (zf - zn)), (0, 0, 1, 0))) @ R @ Matrix.Translation(-eye); off = gpu.types.GPUOffScreen(W * SS, H * SS, format='RGBA16F')
    body = np.vstack([figure(x, y) for x, y in people]) if people else None
    with off.bind():
        fb = gpu.state.active_framebuffer_get(); fb.clear(color=(.55, .72, .95, 1), depth=1); gpu.state.depth_test_set('LESS_EQUAL'); gpu.state.depth_mask_set(True); gpu.state.blend_set('NONE')
        if stage == 'real': gpu.state.depth_test_set('NONE'); SCREEN.bind(); SCREEN.uniform_sampler('Img', real()); batch_for_shader(SCREEN, 'TRIS', dict(pos=np.array([(-1, -1), (3, -1), (-1, 3)], 'f4'))).draw(SCREEN); gpu.state.depth_test_set('LESS_EQUAL'); gpu.state.color_mask_set(False, False, False, False)
        PLAIN.bind(); PLAIN.uniform_float('VP', VP)
        solid(FIELD if stage == 'field' else FLOOR).draw(PLAIN)
        if body is not None: solid(body).draw(PLAIN)
        gpu.state.color_mask_set(True, True, True, True); gpu.state.depth_mask_set(False); gpu.state.blend_set('ALPHA_PREMULT')
        for e in sorted(effects, key=lambda e: ('Ground', 'Dome', 'Streak', 'Burst').index(e['name'])):
            v, t = part(e['name']); v = v[t]; n = len(v); flat_ = (v[:, :3] @ e['m'].T); one = lambda x: np.tile(np.array(x, 'f4'), (n, 1)); S = SH[e['name']]
            data = dict(P=(flat_ + e['at']).astype('f4'), Flat=flat_.astype('f4'), Run=one(e['m'] @ (100, 0, 0)), Up=v[:, :3].copy() if e['name'] == 'Dome' else one(e['m'] @ (0, 0, 1)), uvAB=v[:, 10:14].copy(), uvC=np.hstack([v[:, 14:16], v[:, :2]]), c0=one((NOW - e['age'], e['life'], e['seed'], e['level'])), c1=one((*e['hue'], e['kind'])), c2=one(e['x']))
            S.bind(); S.uniform_float('VP', VP); S.uniform_float('CamT', (*eye, NOW)); S.uniform_sampler('Tex', NOISE); S.uniform_sampler('Heights', HEIGHTS[stage]); batch_for_shader(S, 'TRIS', data).draw(S)
        img = np.array(memoryview(fb.read_color(0, 0, W * SS, H * SS, 4, 0, 'FLOAT')), 'f4').reshape(H, SS, W, SS, 4)[..., :3]
    off.free(); x = film(img).mean((1, 3)); pic = bpy.data.images.new(name, W, H); pic.pixels.foreach_set(np.dstack([x, np.ones((H, W))]).astype('f4').ravel()); pic.filepath_raw = os.path.join(OUT, name + '.png'); pic.file_format = 'PNG'; pic.save(); print('drew', name)
for v in args or VIEWS: draw(v)
