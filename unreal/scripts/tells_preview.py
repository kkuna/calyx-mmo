"""Draws the ground warnings offline to assets/tells/preview and measures their edges. Nothing here ships.

& "C:/Program Files/Blender Foundation/Blender 5.3/blender.exe" -b --factory-startup --python-exit-code 1 --python scripts/tells_preview.py -- [edges] [top] [view ...]

The shader texts are the ones in tells_import.py, turned into GLSL, over a stand-in yard of dusty red stone with rough figures.
No bloom, fog or anti-aliasing from the engine. Judge shape, size and legibility here, and brightness once more in the game.
The measurement draws each shape at a slant, finds where its light stops, and compares that with the shape's own arithmetic.
"""
import ast, math, os, re, sys
import bpy, gpu, numpy as np
from gpu_extras.batch import batch_for_shader
from mathutils import Matrix, Vector
sys.dont_write_bytecode = True
HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.dirname(HERE); OUT = os.path.join(ROOT, 'assets', 'tells', 'preview'); os.makedirs(OUT, exist_ok=True); gpu.init()
args = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else []; NS = dict(math=math)
for n in ast.parse(open(os.path.join(HERE, 'tells_import.py'), encoding='utf-8').read()).body:
    if (isinstance(n, ast.Assign) and getattr(n.targets[0], 'id', '') in ('SENT', 'PLACE', 'LOOK', 'SIDES')) or isinstance(n, ast.FunctionDef) and n.name == 'shape': exec(compile(ast.Module([n], []), 'tells', 'exec'), NS)
def glsl(s):
    s = re.sub(r'//.*', '', s); s = re.sub(r'(?<![\w.])(\d+)(?![\w.])', r'\1.', s); s = re.sub(r'\bfloat([234])\b', r'vec\1', s)
    for a, b in ((r'\blerp\(', 'mix('), (r'\bfrac\(', 'fract('), (r'\batan2\(', 'atan('), (r'\bsaturate\(', 'sat('), (r'\bddx\(', 'dFdx('), (r'\bddy\(', 'dFdy('), (r'\bTex\.Sample\(TexSampler,', 'texture(Tex,')): s = re.sub(a, b, s)
    return s
SAT = 'float sat(float x) { return clamp(x, 0., 1.); }\n'
def program(name, ins, outs, consts, samplers, vs, fs):
    i = gpu.types.GPUShaderCreateInfo(); f = gpu.types.GPUStageInterfaceInfo('v_' + name)
    for k, (t, n) in enumerate(ins): i.vertex_in(k, t, n)
    for t, n in outs: f.smooth(t, n)
    for t, n in consts: i.push_constant(t, n)
    for k, n in enumerate(samplers): i.sampler(k, 'FLOAT_2D', n)
    i.vertex_out(f); i.fragment_out(0, 'VEC4', 'Out'); i.vertex_source(SAT + vs); i.fragment_source(SAT + fs); return gpu.shader.create_from_info(i)
SENT = 'float ' + ', '.join('%s = D%d.%s' % (k, i // 4, 'xyzw'[i % 4]) for i, k in enumerate(NS['SENT'])) + ', T = CamT.w, Glow = 2.4; vec3 Cam = CamT.xyz; vec2 S = %s.xy, B = %s.zw;\n'
DATA = [('MAT4', 'VP'), ('VEC4', 'CamT'), ('VEC4', 'D0'), ('VEC4', 'D1'), ('VEC4', 'D2')]
TELL = program('tell', [('VEC3', 'P0'), ('VEC3', 'Flat'), ('VEC3', 'Run'), ('VEC4', 'uv')], [('VEC3', 'vP'), ('VEC4', 'vU')], DATA, ['Tex'],
    'vec3 Place() { vec3 P = P0; ' + SENT % ('uv', 'uv') + glsl(NS['PLACE']) + '}\nvoid main() { vP = P0 + Place(); vU = uv; gl_Position = VP * vec4(vP, 1.); }',
    'float Cover; vec3 Look() { vec3 P = vP; ' + SENT % ('vU', 'vU') + glsl(NS['LOOK']) + '}\nvoid main() { vec3 c = Look(); if (any(isnan(c)) || isnan(Cover)) { Out = vec4(50., 0., 50., 1.); return; } Out = vec4(c, Cover); }')
YARD = program('yard', [('VEC3', 'pos'), ('VEC3', 'nor'), ('VEC4', 'dye')], [('VEC3', 'vP'), ('VEC3', 'vN'), ('VEC4', 'vD')], [('MAT4', 'VP')], ['Tex'], 'void main() { vP = pos; vN = nor; vD = dye; gl_Position = VP * vec4(pos, 1.); }', '''
float h(vec2 p) { return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); }
void main() { vec3 n = normalize(vN), c = vD.rgb; if (vD.a < .5) {
  float row = floor(vP.x / 95.); vec2 at = vec2(vP.x / 95., vP.y / 130. + row * .37); vec2 id = floor(at), k = fract(at); vec2 e = min(k, 1. - k) * vec2(95., 130.); float gap = smoothstep(1.5, 5., min(e.x, e.y) + texture(Tex, vP.xy / 90.).b * 3.);
  float dust = smoothstep(.35, .75, texture(Tex, vP.xy / 1400.).r * .6 + texture(Tex, vP.xy / 310.).r * .5), grain = .8 + .4 * texture(Tex, vP.xy / 47.).b;
  c = mix(vec3(.19, .058, .034) * (.7 + .6 * h(id)), vec3(.31, .145, .08), dust * .7) * (1. + vD.r) * grain * mix(.45, 1., gap); n = normalize(vec3((texture(Tex, vP.xy / 60.).rb - .5) * .25, 1.)); }
  Out = vec4(c * (1.9 * vec3(1., .86, .66) * max(dot(n, normalize(vec3(-.5, -.5, .7))), 0.) + (.5 + .5 * n.z) * vec3(.5, .6, .8) * .75), 1.); }''')
im = bpy.data.images.load(os.path.join(ROOT, 'assets', 'battlefx', 'T_BattleFxNoise.png')); im.colorspace_settings.name = 'Non-Color'; im.alpha_mode = 'CHANNEL_PACKED'; w, h = im.size
NOISE = gpu.types.GPUTexture((w, h), format='RGBA8', data=gpu.types.Buffer('FLOAT', w * h * 4, np.array(im.pixels[:], 'f4').reshape(h, w, 4)[::-1].ravel())); NOISE.extend_mode('REPEAT'); NOISE.filter_mode(True)

def solid(rings, x, y, dye, sides=14):
    """Stacked ovals: height, half depth, half width."""
    out = []
    for (a, p, q), (b, r, s) in zip(rings, rings[1:]):
        for k in range(sides):
            u, v = k / sides * math.tau, (k + 1) / sides * math.tau; c = [(math.cos(u) * p, math.sin(u) * q, a), (math.cos(v) * p, math.sin(v) * q, a), (math.cos(v) * r, math.sin(v) * s, b), (math.cos(u) * r, math.sin(u) * s, b)]
            out += [(x + c[i][0], y + c[i][1], c[i][2], math.cos((u + v) / 2), math.sin((u + v) / 2), .3, *dye, 1) for i in (0, 1, 2, 0, 2, 3)]
    return out
def person(x, y): legs = sum((solid([(0, 13, 6), (9, 12, 6), (12, 7, 6), (88, 10, 9)], x, y + s * 13, (.07, .05, .045)) for s in (-1, 1)), []); return legs + solid([(80, 13, 19), (140, 15, 25), (150, 8, 10), (158, 9, 9), (176, 9, 8), (181, 2, 2)], x, y, (.22, .06, .035))
def bull(x, y): legs = sum((solid([(0, 20, 20), (20, 16, 16), (110, 22, 20)], x + a, y + b, (.1, .07, .06)) for a in (-130, 60) for b in (-52, 52)), []); return legs + solid([(95, 130, 50), (150, 190, 95), (230, 170, 90), (275, 60, 40)], x - 30, y, (.28, .12, .07))
def floor(bright): return [(x * 9000, y * 9000, 0, 0, 0, 1, bright, 0, 0, 0) for x, y in ((-1, -1), (1, -1), (1, 1), (-1, -1), (1, 1), (-1, 1))]

# ------------------------------------------------------------------ warnings, set up as HuntTelegraph.cpp does
def form(kind, x, y, yaw, low, high, reach, turn, half, go): mid = [(a + b) / 2 for a, b in zip(low, high)]; box = [(b - a) / 2 + 30 for a, b in zip(low, high)]; return dict(at=(x, y), yaw=yaw, data=(go, kind, .37, *box, *mid, reach, turn, half))
def circle(x, y, r, go): return form(0, x, y, 0, (-r, -r), (r, r), r, 0, r, go)
def shared(x, y, r, go): return form(3, x, y, 0, (-r, -r), (r, r), r, 0, r, go)
def lane(x, y, yaw, l, half, go): return form(2, x, y, yaw, (0, -half), (l, half), l, 0, half, go)
def sector(x, y, yaw, a, b, l, go): p = [(0, 0)] + [(l * math.cos(math.radians(t)), l * math.sin(math.radians(t))) for t in [a, b] + [t for t in range(-360, 361, 90) if a < t < b]]; return form(1, x, y, yaw, [min(v) for v in zip(*p)], [max(v) for v in zip(*p)], l, math.radians(a + b) / 2, math.radians(b - a) / 2, go)
ROWS, INDEX = NS['shape'](); POS = np.array([r[0] for r in ROWS], 'f8'); UV = np.array([(*r[1], *r[2]) for r in ROWS], 'f4'); TRIS = np.array(INDEX).ravel()
def tell(e, VP, eye, now, tris=TRIS):
    d = e['data']; a = math.radians(e['yaw']); c, s = math.cos(a), math.sin(a); R = np.array([[c, -s, 0], [s, c, 0], [0, 0, 1]]); flat = (POS * (d[3] / 100, d[4] / 100, .4)) @ R.T; at = np.array((*e['at'], 0)) + R @ (d[5], d[6], 0); n = len(tris)
    TELL.bind(); TELL.uniform_float('VP', VP); TELL.uniform_float('CamT', (*eye, now)); TELL.uniform_sampler('Tex', NOISE)
    for k in range(3): TELL.uniform_float('D%d' % k, (*d, 0, 0)[k * 4:k * 4 + 4])
    batch_for_shader(TELL, 'TRIS', dict(P0=(flat + at)[tris].astype('f4'), Flat=flat[tris].astype('f4'), Run=np.tile((R @ (d[3], 0, 0)).astype('f4'), (n, 1)), uv=UV[tris].copy())).draw(TELL)
W, H = 1280, 720
def lens(eye, fov, yaw, pitch):
    eye = Vector(eye); a, b = math.radians(yaw), math.radians(pitch); fwd = Vector((math.cos(a) * math.cos(b), math.sin(a) * math.cos(b), math.sin(b))); right = Vector((-math.sin(a), math.cos(a), 0)); up = fwd.cross(right); k = 1 / math.tan(math.radians(fov) / 2); zn, zf = 10, 9000
    VP = Matrix(((k, 0, 0, 0), (0, k * W / H, 0, 0), (0, 0, (zf + zn) / (zf - zn), -2 * zf * zn / (zf - zn)), (0, 0, 1, 0))) @ Matrix((right, up, fwd)).to_4x4() @ Matrix.Translation(-eye); return eye, fwd, right, up, k, VP
def film(x): x = np.clip(x, 0, 60) * .75; return np.clip(x * (2.51 * x + .03) / (x * (2.43 * x + .59) + .14), 0, 1) ** (1 / 2.2)
def shoot(view, tells, people=(), beast=None, now=40., bright=0, SS=2):
    eye, _, _, _, _, VP = lens(*view); off = gpu.types.GPUOffScreen(W * SS, H * SS, format='RGBA16F'); body = np.array(floor(bright) + sum((person(*p) for p in people), []) + (bull(*beast) if beast else []), 'f4')
    with off.bind():
        fb = gpu.state.active_framebuffer_get(); fb.clear(color=(.75, .68, .6, 1), depth=1); gpu.state.depth_test_set('LESS_EQUAL'); gpu.state.depth_mask_set(True); gpu.state.blend_set('NONE'); YARD.bind(); YARD.uniform_float('VP', VP); YARD.uniform_sampler('Tex', NOISE)
        batch_for_shader(YARD, 'TRIS', dict(pos=body[:, :3].copy(), nor=body[:, 3:6].copy(), dye=body[:, 6:].copy())).draw(YARD); gpu.state.depth_mask_set(False); gpu.state.blend_set('ALPHA_PREMULT')
        for e in tells: tell(e, VP, eye, now)
        img = np.array(memoryview(fb.read_color(0, 0, W * SS, H * SS, 4, 0, 'FLOAT')), 'f4').reshape(H, SS, W, SS, 4)[..., :3]
    off.free(); return film(img).mean((1, 3))
def save(name, x): h, w = x.shape[:2]; pic = bpy.data.images.new(name, w, h); pic.pixels.foreach_set(np.dstack([x, np.ones((h, w))]).astype('f4').ravel()); pic.filepath_raw = os.path.join(OUT, name + '.png'); pic.file_format = 'PNG'; pic.save(); print('drew', name)

# ------------------------------------------------------------------ views
def chase(x, y, yaw=0): a = math.radians(yaw); return ((x - 430 * math.cos(a) - 55 * math.sin(a), y - 430 * math.sin(a) + 55 * math.cos(a), 235), 82, yaw, -11)
TOP = ((0, 0, 2000), 60, 0, -89.9); HIGH = ((-1300, 0, 900), 70, 0, -32); STEPS = (.08, .5, .97)
CAST = dict(
    circle=(chase(-260, 40), lambda g: [circle(0, 0, 520, g)], [(-260, 40), (-620, 260)], (0, 0)),
    sector=(chase(-800, 60), lambda g: [sector(0, 0, 180, -55, 55, 1100, g)], [(-800, 60), (-500, -420)], (120, 0)),
    right=(chase(-700, -260), lambda g: [sector(0, 0, 180, 0, 55, 1100, g)], [(-700, -260), (-500, 260)], (120, 0)),
    lane=(chase(-1150, 120), lambda g: [lane(0, 0, 180, 1440, 180, g)], [(-1150, 120), (-700, -330)], (120, 0)),
    shared=(chase(-120, 60), lambda g: [shared(0, 0, 420, g)], [(-120, 60), (60, -90), (120, 170), (-60, -230)], (900, 0)),
    above=(HIGH, lambda g: [circle(-500, -620, 360, g), sector(900, -500, 180, -55, 0, 1100, g), lane(-700, 150, 0, 1440, 180, g), shared(-250, 800, 380, g)], [(-400, -600), (0, 180), (-250, 760), (-180, 850)], None),
    bright=(HIGH, lambda g: CAST['above'][1](g), [(-400, -600), (0, 180), (-250, 760), (-180, 850)], None),
    feet=(((-250, 30, 95), 60, 0, -20), lambda g: [circle(0, 0, 130, g)], [(0, 0), (-118, -40)], None))

# ------------------------------------------------------------------ how far the drawn edge is from the true one
def distance(e, x, y):
    _, kind, _, _, _, _, _, reach, turn, half = e['data']; a = math.radians(e['yaw']); u, v = x - e['at'][0], y - e['at'][1]; q = np.stack([u * math.cos(a) + v * math.sin(a), v * math.cos(a) - u * math.sin(a)], -1); r = np.hypot(q[..., 0], q[..., 1])
    if kind in (0, 3): return r - reach
    if kind == 2: return np.maximum(np.maximum(-q[..., 0], q[..., 0] - reach), abs(q[..., 1]) - half)
    near = np.full(r.shape, 1e9)
    for t in (turn - half, turn + half): w = np.array((math.cos(t), math.sin(t))); s = np.clip(q @ w, 0, reach); near = np.minimum(near, np.hypot(q[..., 0] - s * w[0], q[..., 1] - s * w[1]))
    off = np.arctan2(q[..., 1], q[..., 0]) - turn; off = abs((off + math.pi) % math.tau - math.pi); near = np.where(off <= half, np.minimum(near, abs(r - reach)), near); return np.where((off <= half) & (r <= reach), -near, near)
def measure():
    SS = 4; worst = 0
    for label, e in dict(circle=circle(70, 40, 520, .97), sector=sector(-500, 0, 20, -55, 55, 1100, .97), left=sector(-500, 0, 0, -55, 0, 1100, .97), right=sector(-500, 0, 0, 0, 55, 1100, .97), lane=lane(-700, -60, 12, 1440, 180, .97), shared=shared(0, 0, 420, .97)).items():
        eye, fwd, right, up, k, VP = lens((-950, -200, 420), 75, 8, -26); off = gpu.types.GPUOffScreen(W * SS, H * SS, format='RGBA16F')
        with off.bind():
            fb = gpu.state.active_framebuffer_get(); fb.clear(color=(0, 0, 0, 0), depth=1); gpu.state.depth_test_set('NONE'); gpu.state.blend_set('NONE'); tell(e, VP, eye, 40., TRIS[:6]); img = np.array(memoryview(fb.read_color(0, 0, W * SS, H * SS, 4, 0, 'FLOAT')), 'f4').reshape(H * SS, W * SS, 4)
        off.free(); out = late = seen = 0
        for y in range(0, H * SS, 240): # in strips, to stay small in memory
            part = img[y:y + 240, :, 0]; sx, sy = np.meshgrid((np.arange(W * SS) + .5) / (W * SS) * 2 - 1, (np.arange(y, y + len(part)) + .5) / (H * SS) * 2 - 1); ray = np.array(fwd) + np.array(right) * (sx / k)[..., None] + np.array(up) * (sy / k * H / W)[..., None]
            t = np.where(ray[..., 2] < -.01, -eye.z / np.minimum(ray[..., 2], -.01), 0); d = distance(e, eye.x + ray[..., 0] * t, eye.y + ray[..., 1] * t); close = (t > 0) & (t < 1500); lit = part > 1.2
            seen += int((close & lit).sum()); out = max(out, float(d[close & lit].max(initial=0))); late = max(late, float((-d)[close & (d < 0) & (d > -3) & ~lit].max(initial=0)))
        assert seen > 10000, 'nothing was drawn'; worst = max(worst, out, late)
        print('EDGE %-7s light reaches %.2f cm past the true edge, and starts no later than %.2f cm inside it' % (label, out, late))
    assert worst < 1.5, worst

if not args or 'edges' in args: measure()
for name in [a for a in args if a in CAST] or ([] if args else CAST):
    view, make, people, beast = CAST[name]; save(name, np.vstack([shoot(view, make(g), people, beast, 40 + g, name == 'bright') for g in reversed(STEPS)]))
if not args or 'top' in args: save('top', shoot(TOP, [circle(-480, -900, 360, .6), sector(-900, 0, 0, -55, 0, 1100, .6), lane(-720, 420, 0, 1440, 180, .6), shared(520, -820, 300, .6)]))
