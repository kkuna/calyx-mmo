"""Draws the training automaton offline, in Unreal's axes, to assets/training/preview. Nothing here ships.

& "C:/Program Files/Blender Foundation/Blender 5.3/blender.exe" -b --factory-startup --python-exit-code 1 --python scripts/training_preview.py -- [rest hit windup due strike exposed dead back crown]

Poses come from the C++ rig and colours from the very shader text in training_import.py, turned into GLSL. Sun, sky and
knee-high grass are rough stand-ins without shadows, so judge shape, wear and legibility here and light in the game.
"""
import array, ast, json, math, os, re, sys, tempfile
import bpy, gpu, numpy as np
from gpu_extras.batch import batch_for_shader
from mathutils import Matrix, Vector
sys.dont_write_bytecode = True
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, HERE); import training_check as K
OUT = os.path.join(K.ART, 'preview'); os.makedirs(OUT, exist_ok=True); gpu.init()
FRONT, NEAR, HIGH = ((420, -210, 165), (0, 0, 108), 40), ((105, -60, 205), (0, 0, 190), 34), ((620, -380, 300), (40, 0, 40), 62)
VIEWS = dict(rest=(0, FRONT), hit=(95, FRONT), windup=(180, HIGH), due=(210, HIGH), strike=(225, HIGH), exposed=(320, NEAR), crown=(0, NEAR), dead=(600, FRONT), back=(0, ((-330, 200, 190), (0, 0, 108), 42)))
args = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else []

# ------------------------------------------------------------------ shaders, HLSL to GLSL
text = {n.targets[0].id: n.value for n in ast.parse(open(os.path.join(HERE, 'training_import.py'), encoding='utf-8').read()).body if isinstance(n, ast.Assign) and isinstance(n.targets[0], ast.Name)}
crest = text['CREST'].value; body, lift, fire = text['BODY'].value, crest + text['LIFT'].right.value, crest + text['FIRE'].right.value
DIAL = re.findall(r"dial\('Glow', ([\d.]+)\)", open(os.path.join(HERE, 'training_import.py'), encoding='utf-8').read()); assert len(DIAL) == 2
def glsl(s):
    s = re.sub(r'//.*', '', s); s = re.sub(r'(?<![\w.])(\d+)(?![\w.])', r'\1.', s); s = re.sub(r'\bfloat([234])\b', r'vec\1', s)
    for a, b in ((r'\blerp\(', 'mix('), (r'\bfrac\(', 'fract('), (r'\bfmod\(', 'mod('), (r'\batan2\(', 'atan('), (r'pow\(V, 2\.2\)', 'pow(V, vec3(2.2))'), (r'\bMap\.SampleLevel\(Smp,', 'textureLod(Tex,'), (r'\b(\w+)\.SampleLevel\(\w+Sampler,', r'textureLod(\1,'), (r'\b(Wear|Noise)\.(?=\w+\()', '')): s = re.sub(a, b, s)
    return s
cut = body.index('\n};'); helpers = body[:cut].split('SamplerState Smp;')[1]; main = body[body.index('TexSampler;', cut) + 11:]
a = fire.index('struct FNoise {'); b = fire.index('} Noise;'); noise = fire[a + 15:b]; fire = fire[:a] + fire[b + 8:]
def shader(name, ins, mid, push, tex, vs, fs):
    i = gpu.types.GPUShaderCreateInfo(); f = gpu.types.GPUStageInterfaceInfo('training_' + name)
    for k, (t, n) in enumerate(ins): i.vertex_in(k, t, n)
    for t, n in mid: f.smooth(t, n)
    for t, n in push: i.push_constant(t, n)
    for k, n in enumerate(tex): i.sampler(k, 'FLOAT_2D', n)
    i.vertex_out(f); i.fragment_out(0, 'VEC4', 'Out'); i.vertex_source(vs); i.fragment_source(fs); return gpu.shader.create_from_info(i)
LIGHT = '''const vec3 Sun = vec3(.52, -.42, .74); vec3 Shade(vec3 c, vec3 n, float ao) { return c * (7. / 3.14159 * vec3(1, .9, .74) * max(dot(n, Sun), 0.) * (.45 + .55 * ao) + (.5 + .5 * n.z) * vec3(.55, .65, .8) * 1.3 * ao); }
'''
PART = shader('part', [('VEC3', k) for k in ('pos', 'nor', 'lpos', 'lnor')] + [('VEC4', 'dye'), ('VEC4', 's01'), ('VEC3', 's2')], [('VEC3', k) for k in ('vP', 'vN', 'vL', 'vLN')] + [('VEC4', 'vV'), ('VEC4', 'vS'), ('VEC3', 'vS2')], [('MAT4', 'VP'), ('VEC4', 'Look'), ('VEC4', 'CamT')], ['Tex'],
    'void main() { vP = pos; vN = nor; vL = lpos; vLN = lnor; vV = dye; vS = s01; vS2 = s2; gl_Position = VP * vec4(pos, 1.); }',
    LIGHT + glsl(helpers) + 'float Rough, Metal; vec3 Nrm, Emit;\nvec3 Body(vec3 L, vec3 N, vec3 NW, vec3 P, vec3 Cam, vec3 Eye, vec3 V, float AO, vec2 S0, vec2 S1, vec2 S2, float T, float Lamp, float Cell, float Anger, float Flash, float Seed, float Glow) {' + glsl(main) + '''}
void main() { vec3 eye = normalize(CamT.xyz - vP), g = normalize(vN), c = Body(vL, vLN, g, vP, CamT.xyz, eye, vV.rgb, vV.a, vS.xy, vS.zw, vS2.xy, CamT.w, Look.x, Look.y, Look.z, Look.w, vS2.z, %s);
  vec3 n = normalize(g + (Nrm - normalize(vLN))), h = normalize(eye + Sun); float a = max(Rough * Rough, .02), d = max(dot(n, h), 0.); d = a / (d * d * (a * a - 1.) + 1.); vec3 f = mix(vec3(.04), c, Metal);
  Out = vec4(Shade(c * (1. - Metal), n, vV.a) + f * (d * d / 3.14159 * .25 * 7. * max(dot(n, Sun), 0.) + mix(vec3(.25, .3, .2), vec3(.8, .95, 1.2), .5 + .5 * reflect(-eye, n).z) * .9 * vV.a * (1. - .5 * Rough)) + Emit, 1.); }'''.replace('%s', DIAL[0]))
PLAIN = shader('plain', [('VEC3', 'pos'), ('VEC3', 'nor'), ('VEC4', 'dye')], [('VEC3', 'vN'), ('VEC4', 'vV')], [('MAT4', 'VP')], [], 'void main() { vN = nor; vV = dye; gl_Position = VP * vec4(pos, 1.); }', LIGHT + 'void main() { Out = vec4(Shade(vV.rgb, normalize(vN), vV.a), 1.); }')
SENT = 'vec2 S, float Fill, float Level, float Front, float Shock'
RING = shader('ring', [('VEC3', 'pos'), ('VEC2', 'uv')], [('VEC2', 'vS')], [('MAT4', 'VP'), ('VEC4', 'Look'), ('VEC4', 'CamT')], ['Heights'],
    'vec3 Lift(' + SENT + ') {' + glsl(lift) + '}\nvoid main() { vS = uv; gl_Position = VP * vec4(pos + Lift(uv, Look.x, Look.y, Look.z, Look.w), 1.); }',
    glsl(noise) + 'float Cover;\nvec3 Fire(' + SENT + ', float T, float Glow) {' + glsl(fire) + '}\nvoid main() { vec3 c = Fire(vS, Look.x, Look.y, Look.z, Look.w, CamT.w, ' + DIAL[1] + '); Out = vec4(c, Cover); }')

# ------------------------------------------------------------------ what stands in the scene
blob = open(os.path.join(K.ART, 'training.bin'), 'rb').read(); used = re.findall(r'\{ TEXT\("(\w+)"\), ([^}]+?) \}', K.src); BONE = dict(Leg=1, Hip=4, Spring=5, Trunk=6, Crown=7, Petal=8, Lamp=14, Reel=15, Arm=16, Haul=18, Rope=20, Stone=22, Sash=24)
def bone(e): m = re.match(r'R::(\w+)(?: \+ (\d))?', e); return BONE[m.group(1)] + int(m.group(2) or 0) if m else 0
def rows(n): q = K.man['parts'][n]; o, v, t = q['offset'], q['vertices'], q['triangles']; return np.frombuffer(blob, 'f4', v * 16, o).reshape(-1, 16), np.frombuffer(blob, 'u4', t * 3, o + v * 64)
def height(x, y): r = np.hypot(x, y); s = np.clip((r - 130) / 200, 0, 1); return s * s * (3 - 2 * s) * (14 * np.sin(x / 120 + 1) + .05 * y)
with tempfile.TemporaryDirectory() as d: FRAMES = {f['i']: f for f in K.rig(d, (1,))[0]}
def parts(f):
    out = []
    for k, (n, e) in enumerate(used):
        a, t = rows(n); b = bone(e); B = np.array(f['bones'][b]).reshape(4, 3) if b else np.vstack([np.eye(3), np.zeros(3)]); M = (B[:3] - B[3]); N = np.linalg.inv(M).T; p = a[:, :3] @ M + B[3]; w = a[:, 3:6] @ N; w /= np.linalg.norm(w, axis=1, keepdims=True)
        # which way the faces wind tells whether anything is mirrored: Unreal shows clockwise corners seen from its left-handed outside
        tri = t.reshape(-1, 3); face = np.cross(p[tri[:, 1]] - p[tri[:, 0]], p[tri[:, 2]] - p[tri[:, 0]]); good = np.mean((face * w[tri[:, 0]]).sum(1) < 0)
        if good < .98: print('WINDING', n, good)
        out.append((np.hstack([p, w, a, np.full((len(a), 1), (k + 1) * .37)])[t]))
    return np.vstack(out).astype('f4')
rng = np.random.default_rng(4); g = np.linspace(-1500, 1500, 121); gx, gy = np.meshgrid(g, g); q = np.arange(121 * 121).reshape(121, 121); quad = np.stack([q[:-1, :-1], q[:-1, 1:], q[1:, 1:], q[:-1, :-1], q[1:, 1:], q[1:, :-1]], -1).reshape(-1)
land = np.stack([gx, gy, height(gx, gy)], -1).reshape(-1, 3)[quad]; soil = np.tile([.075, .1, .03, 1], (len(land), 1)) * np.repeat(rng.uniform(.8, 1.2, len(land) // 3), 3)[:, None]
n = 60000; at = rng.uniform(-900, 900, (n, 2)); turn = rng.uniform(0, 6.3, n); tall = rng.uniform(9, 26, n) * np.clip((np.hypot(*at.T) - 40) / 120, .25, 1); root = np.stack([at[:, 0], at[:, 1], height(*at.T)], -1); side = np.stack([np.cos(turn), np.sin(turn), 0 * turn], -1) * 1.1
blade = np.stack([root - side, root + side, root + np.stack([np.sin(turn) * 5, np.cos(turn) * 5, tall], -1)], 1).reshape(-1, 3); leaf = np.tile([[.05, .075, .02, .5], [.05, .075, .02, .5], [.17, .23, .06, 1]], (n, 1))
GROUND = np.vstack([np.hstack([land, np.tile([0, 0, 1], (len(land), 1)), soil]), np.hstack([blade, np.tile([0, 0, 1], (n * 3, 1)), leaf])]).astype('f4')
def texture(img, fmt): return gpu.types.GPUTexture((img.shape[1], img.shape[0]), format=fmt, data=gpu.types.Buffer('FLOAT', img.size, img.ravel().astype('f4')))
im = bpy.data.images.load(os.path.join(K.ART, 'T_TrainingWear.png')); im.colorspace_settings.name = 'Non-Color'; im.alpha_mode = 'CHANNEL_PACKED'; px = np.array(im.pixels[:], 'f4').reshape(256, 256, 4)[::-1]; WEAR = texture(px, 'RGBA8')
c = (2 * np.arange(48) / 47 - 1) * 390; hx, hy = np.meshgrid(c, c); HEIGHTS = texture(np.dstack([height(hx, hy), hx * 0, hx * 0, hx * 0 + 1]), 'RGBA16F')
WEAR.extend_mode('REPEAT'); WEAR.filter_mode(True); HEIGHTS.extend_mode('EXTEND'); HEIGHTS.filter_mode(True)
def batch(sh, data, split): o = 0; d = {}; [d.__setitem__(k, data[:, slice(*w)]) for k, w in split.items()]; return batch_for_shader(sh, 'TRIS', {k: np.ascontiguousarray(v) for k, v in d.items()})
SCENE = batch(PLAIN, GROUND, dict(pos=(0, 3), nor=(3, 6), dye=(6, 10))); r, t = rows('Ring'); DISC = batch(RING, np.array(r[t][:-6]), dict(pos=(0, 3), uv=(10, 12)))

W, H, SS = 1280, 720, 2
for name in args or VIEWS:
    i, (eye, to, fov) = VIEWS[name]; f = FRAMES[i]; eye, to = Vector(eye), Vector(to)
    # a left-handed camera: X forward, Y right, Z up
    fwd = (to - eye).normalized(); right = Vector((0, 0, 1)).cross(fwd).normalized(); up = fwd.cross(right); R = Matrix((right, up, fwd)).to_4x4(); k = 1 / math.tan(math.radians(fov) / 2); zn, zf = 10, 6000
    VP = Matrix(((k, 0, 0, 0), (0, k * W / H, 0, 0), (0, 0, (zf + zn) / (zf - zn), -2 * zf * zn / (zf - zn)), (0, 0, 1, 0))) @ R @ Matrix.Translation(-eye); camt = (*eye, i / 60 + 3); off = gpu.types.GPUOffScreen(W * SS, H * SS, format='RGBA16F')
    BODY = batch(PART, parts(f), dict(pos=(0, 3), nor=(3, 6), lpos=(6, 9), lnor=(9, 12), dye=(12, 16), s01=(16, 20), s2=(20, 23)))
    with off.bind():
        fb = gpu.state.active_framebuffer_get(); fb.clear(color=(.55, .72, .95, 1), depth=1); gpu.state.depth_test_set('LESS_EQUAL'); gpu.state.depth_mask_set(True); gpu.state.blend_set('NONE')
        PLAIN.bind(); PLAIN.uniform_float('VP', VP); SCENE.draw(PLAIN)
        PART.bind(); PART.uniform_float('VP', VP); PART.uniform_float('Look', (f['lamp'] + f['flash'] * .8, f['cell'], f['anger'], f['flash'])); PART.uniform_float('CamT', camt); PART.uniform_sampler('Tex', WEAR); BODY.draw(PART)
        T = min(f['wave'] / .42, 1)
        if f['alarm'] > .01 or T < 1: gpu.state.depth_mask_set(False); gpu.state.blend_set('ALPHA_PREMULT'); RING.bind(); RING.uniform_float('VP', VP); RING.uniform_float('Look', (f['reach'], f['alarm'], 1 - (1 - T) ** 1.9, float(T < 1))); RING.uniform_float('CamT', camt); RING.uniform_sampler('Heights', HEIGHTS); DISC.draw(RING)
        img = np.array(memoryview(fb.read_color(0, 0, W * SS, H * SS, 4, 0, 'FLOAT')), 'f4').reshape(H, SS, W, SS, 4)[..., :3]
    off.free(); x = np.clip(img, 0, 60) * .75; x = np.clip(x * (2.51 * x + .03) / (x * (2.43 * x + .59) + .14), 0, 1).mean((1, 3)); x = x ** (1 / 2.2); pic = bpy.data.images.new(name, W, H); pic.pixels.foreach_set(np.dstack([x, np.ones((H, W))]).astype('f4').ravel()); pic.filepath_raw = os.path.join(OUT, name + '.png'); pic.file_format = 'PNG'; pic.save(); print('drew', name)
