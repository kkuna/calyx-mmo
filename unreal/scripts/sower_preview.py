"""Draws the Sower offline, in Unreal's axes, to assets/sower/preview. Nothing here ships.

& "C:/Program Files/Blender Foundation/Blender 5.3/blender.exe" -b --factory-startup --python-exit-code 1 --python scripts/sower_preview.py -- [model | poses | walk | trot | bound | charge | death]

Poses come from SowerMotion.h and colours from the shader text that sower_import.py uses, turned into GLSL. Sun, sky and grass
are rough stand-ins, so judge shape, wear and motion here and light in the game.
"""
import ast, json, math, os, re, sys
import bpy, gpu, numpy as np
from gpu_extras.batch import batch_for_shader
from mathutils import Matrix, Vector
sys.dont_write_bytecode = True
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, HERE); ROOT = os.path.dirname(HERE); ART = os.path.join(ROOT, 'assets', 'sower'); OUT = os.path.join(ART, 'preview'); os.makedirs(OUT, exist_ok=True); gpu.init()
MAN = json.load(open(os.path.join(ART, 'sower.json'))); BLOB = open(os.path.join(ART, 'sower.bin'), 'rb').read()
args = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else ['model', 'poses']

# ------------------------------------------------------------------ shaders, HLSL to GLSL
import sower_shader
body, seeds = sower_shader.BODY, sower_shader.SEEDS
def glsl(s):
    s = re.sub(r'//.*', '', s); s = re.sub(r'(?<![\w.])(\d+)(?![\w.])', r'\1.', s); s = re.sub(r'\bfloat([234])\b', r'vec\1', s)
    for a, b in ((r'\blerp\(', 'mix('), (r'\bfrac\(', 'fract('), (r'\bfmod\(', 'mod('), (r'\batan2\(', 'atan('), (r'pow\(V, 2\.2\)', 'pow(V, vec3(2.2))'), (r'\bMap\.SampleLevel\(Smp,', 'textureLod(Tex,'), (r'\bTex\.SampleLevel\(TexSampler,', 'textureLod(Tex,'), (r'\bWear\.(?=\w+\()', '')): s = re.sub(a, b, s)
    return s
cut = body.index('\n};'); helpers = body[:cut].split('SamplerState Smp;')[1]; main = body[body.index('TexSampler;', cut) + 11:]
def shader(name, ins, mid, push, tex, vs, fs):
    i = gpu.types.GPUShaderCreateInfo(); f = gpu.types.GPUStageInterfaceInfo('sower_' + name)
    for k, (t, n) in enumerate(ins): i.vertex_in(k, t, n)
    for t, n in mid: f.smooth(t, n)
    for t, n in push: i.push_constant(t, n)
    for k, n in enumerate(tex): i.sampler(k, 'FLOAT_2D', n)
    i.vertex_out(f); i.fragment_out(0, 'VEC4', 'Out'); i.vertex_source(vs); i.fragment_source(fs); return gpu.shader.create_from_info(i)
LIGHT = '''const vec3 Sun = vec3(.45, -.55, .7); vec3 Shade(vec3 c, vec3 n, float ao) { return c * (7. / 3.14159 * vec3(1, .9, .74) * max(dot(n, Sun), 0.) * (.45 + .55 * ao) + (.5 + .5 * n.z) * vec3(.55, .65, .8) * 1.3 * ao); }
'''
PART = shader('part', [('VEC3', k) for k in ('pos', 'nor', 'lpos', 'lnor')] + [('VEC4', 'dye'), ('VEC4', 's01'), ('VEC4', 's2'), ('VEC4', 'look')], [('VEC3', k) for k in ('vP', 'vN', 'vL', 'vLN')] + [('VEC4', k) for k in ('vV', 'vS', 'vS2', 'vK')], [('MAT4', 'VP'), ('VEC4', 'CamT')], ['Tex'],
    'void main() { vP = pos; vN = nor; vL = lpos; vLN = lnor; vV = dye; vS = s01; vS2 = s2; vK = look; gl_Position = VP * vec4(pos, 1.); }',
    LIGHT + glsl(helpers) + 'float Rough, Metal; vec3 Nrm, Emit;\nvec3 Body(vec3 L, vec3 N, vec3 NW, vec3 P, vec3 Cam, vec3 Eye, vec3 V, float AO, vec2 S0, vec2 S1, vec2 S2, vec2 S3, float T, float Lamp, float Cell, float Anger, float Flash, float Seed, float Glow) {' + glsl(main) + '''}
void main() { vec3 eye = normalize(CamT.xyz - vP), g = normalize(vN), c = Body(vL, vLN, g, vP, CamT.xyz, eye, vV.rgb, vV.a, vS.xy, vS.zw, vS2.xy, vec2(vS2.z, 0.), CamT.w, vK.x, vK.x, vK.y, vK.z, vS2.w, %s);
  vec3 n = normalize(g + (Nrm - normalize(vLN))), h = normalize(eye + Sun); float a = max(Rough * Rough, .02), d = max(dot(n, h), 0.); d = a / (d * d * (a * a - 1.) + 1.); vec3 f = mix(vec3(.04), c, Metal);
  Out = vec4(Shade(c * (1. - Metal), n, vV.a) + f * (d * d / 3.14159 * .25 * 7. * max(dot(n, Sun), 0.) + mix(vec3(.25, .3, .2), vec3(.8, .95, 1.2), .5 + .5 * reflect(-eye, n).z) * .9 * vV.a * (1. - .5 * Rough)) + Emit, 1.); }''' .replace('%s', str(sower_shader.GLOW)))
SEED = shader('seed', [('VEC3', 'lpos'), ('VEC4', 's01')], [('VEC4', 'vV')], [('MAT4', 'VP'), ('VEC4', 'Own'), ('VEC4', 'Say')], [], 'vec3 Fly(vec3 L, vec2 S0, vec2 S1, float T, float Sow, float Speed, float Drop) {' + glsl(seeds) + '} void main() { vec3 p = lpos + Fly(lpos, s01.xy, s01.zw, Say.x, Say.y, Say.z, Say.w); gl_Position = VP * vec4(Own.xyz + vec3(p.x * cos(Own.w) - p.y * sin(Own.w), p.x * sin(Own.w) + p.y * cos(Own.w), p.z), 1.); vV = vec4(.62, .2, .03, 1.); }', LIGHT + 'void main() { Out = vec4(vV.rgb * 2.2, 1.); }')
PLAIN = shader('plain', [('VEC3', 'pos'), ('VEC3', 'nor'), ('VEC4', 'dye')], [('VEC3', 'vN'), ('VEC4', 'vV')], [('MAT4', 'VP')], [], 'void main() { vN = nor; vV = dye; gl_Position = VP * vec4(pos, 1.); }', LIGHT + 'void main() { Out = vec4(Shade(vV.rgb, normalize(vN), vV.a), 1.); }')

# ------------------------------------------------------------------ geometry
def rows(n): q = MAN['parts'][n]; o, v, t = q['offset'], q['vertices'], q['triangles']; return np.frombuffer(BLOB, 'f4', v * 18, o).reshape(-1, 18), np.frombuffer(BLOB, 'u4', t * 3, o + v * 72)
def mesh_of(part): return re.sub(r'^(Shank[FR])[LR]$', r'\1', re.sub(r'^(Spring|Hoof)[FR][LR]$', r'\1', part))
bad = set()
def assemble(frame):
    """frame: part -> dict(m=12 numbers, look=(lamp, anger, flash)). Axes carry any stretch."""
    out = []
    for k, (part, d) in enumerate(frame.items()):
        if part == 'Seeds': continue
        a, t = rows(mesh_of(part)); B = np.array(d['m'][:9]).reshape(3, 3); o = np.array(d['m'][9:12]); p = a[:, :3] @ B + o; w = a[:, 3:6] @ np.linalg.inv(B).T; w /= np.linalg.norm(w, axis=1, keepdims=True); tri = t.reshape(-1, 3)
        good = np.mean((np.cross(p[tri[:, 1]] - p[tri[:, 0]], p[tri[:, 2]] - p[tri[:, 0]]) * w[tri[:, 0]]).sum(1) < 0)
        if good < .97 and part not in bad: bad.add(part); print('WINDING', part, round(float(good), 3))
        n = len(a); out.append(np.hstack([p, w, a[:, :6], a[:, 6:10], a[:, 10:14], a[:, 14:17], np.full((n, 1), (k + 1) * .37), np.tile([*d['look'], 0], (n, 1))])[t])
    return np.vstack(out).astype('f4')
import importlib.util
REST = {k: dict(m=v, look=(1, 0, 0)) for k, v in MAN['rest'].items()}
rng = np.random.default_rng(4); g = np.linspace(-2500, 2500, 101); gx, gy = np.meshgrid(g, g); q = np.arange(101 * 101).reshape(101, 101); quad = np.stack([q[:-1, :-1], q[:-1, 1:], q[1:, 1:], q[:-1, :-1], q[1:, 1:], q[1:, :-1]], -1).reshape(-1)
def ground(height, grass, spread=900):
    land = np.stack([gx, gy, height(gx, gy)], -1).reshape(-1, 3)[quad]; soil = np.tile([.09, .11, .035, 1], (len(land), 1)) * np.repeat(rng.uniform(.85, 1.15, len(land) // 3), 3)[:, None]; n = grass; out = [np.hstack([land, np.tile([0, 0, 1], (len(land), 1)), soil])]
    if n:
        at = rng.uniform(-spread, spread, (n, 2)); turn = rng.uniform(0, 6.3, n); tall = rng.uniform(5, 16, n); root = np.stack([at[:, 0], at[:, 1], height(*at.T)], -1); side = np.stack([np.cos(turn), np.sin(turn), 0 * turn], -1) * 1.1
        blade = np.stack([root - side, root + side, root + np.stack([np.sin(turn) * 4, np.cos(turn) * 4, tall], -1)], 1).reshape(-1, 3); out.append(np.hstack([blade, np.tile([0, 0, 1], (n * 3, 1)), np.tile([[.06, .08, .02, .5], [.06, .08, .02, .5], [.17, .23, .06, 1]], (n, 1))]))
    return np.vstack(out).astype('f4')
def texture(img, fmt): return gpu.types.GPUTexture((img.shape[1], img.shape[0]), format=fmt, data=gpu.types.Buffer('FLOAT', img.size, img.ravel().astype('f4')))
im = bpy.data.images.load(os.path.join(ROOT, 'assets', 'sower', 'T_SowerWear.png')); im.colorspace_settings.name = 'Non-Color'; im.alpha_mode = 'CHANNEL_PACKED'; WEAR = texture(np.array(im.pixels[:], 'f4').reshape(256, 256, 4)[::-1], 'RGBA8'); WEAR.extend_mode('REPEAT'); WEAR.filter_mode(True)
def batch(sh, data, split): return batch_for_shader(sh, 'TRIS', {k: np.ascontiguousarray(data[:, a:b]) for k, (a, b) in split.items()})
SPLIT = dict(pos=(0, 3), nor=(3, 6), lpos=(6, 9), lnor=(9, 12), dye=(12, 16), s01=(16, 20), s2=(20, 24), look=(24, 28))

def draw(frame, land, eye, to, fov, W=1280, H=720, SS=2, now=3., seen=True):
    eye, to = Vector(eye), Vector(to); fwd = (to - eye).normalized(); right = Vector((0, 0, 1)).cross(fwd).normalized(); up = fwd.cross(right); R = Matrix((right, up, fwd)).to_4x4(); k = 1 / math.tan(math.radians(fov) / 2); zn, zf = 10, 9000
    VP = Matrix(((k, 0, 0, 0), (0, k * W / H, 0, 0), (0, 0, (zf + zn) / (zf - zn), -2 * zf * zn / (zf - zn)), (0, 0, 1, 0))) @ R @ Matrix.Translation(-eye); off = gpu.types.GPUOffScreen(W * SS, H * SS, format='RGBA16F'); B = batch(PART, assemble(frame), SPLIT); G = batch(PLAIN, land, dict(pos=(0, 3), nor=(3, 6), dye=(6, 10)))
    with off.bind():
        fb = gpu.state.active_framebuffer_get(); fb.clear(color=(.55, .72, .95, 1), depth=1); gpu.state.depth_test_set('LESS_EQUAL'); gpu.state.depth_mask_set(True); gpu.state.blend_set('NONE')
        PLAIN.bind(); PLAIN.uniform_float('VP', VP); G.draw(PLAIN); PART.bind(); PART.uniform_float('VP', VP); PART.uniform_float('CamT', (*eye, now)); PART.uniform_sampler('Tex', WEAR); B.draw(PART)
        if 'Seeds' in frame:
            a, t = rows('Seeds'); a = a[t]; q = batch(SEED, a, dict(lpos=(0, 3), s01=(10, 14))); SEED.bind(); SEED.uniform_float('VP', VP); SEED.uniform_float('Own', frame['Seeds'][0]); SEED.uniform_float('Say', frame['Seeds'][1]); q.draw(SEED)
        img = np.array(memoryview(fb.read_color(0, 0, W * SS, H * SS, 4, 0, 'FLOAT')), 'f4').reshape(H, SS, W, SS, 4)[..., :3]
    off.free(); x = np.clip(img, 0, 60) * .75; x = np.clip(x * (2.51 * x + .03) / (x * (2.43 * x + .59) + .14), 0, 1).mean((1, 3)); return x ** (1 / 2.2)
def save(name, x): H, W = x.shape[:2]; pic = bpy.data.images.new(name, W, H); pic.pixels.foreach_set(np.dstack([x, np.ones((H, W))]).astype('f4').ravel()); pic.filepath_raw = os.path.join(OUT, name + '.png'); pic.file_format = 'PNG'; pic.save(); print('drew', name)
def sheet(name, tiles, across): rows_ = [np.hstack(tiles[i:i + across]) for i in range(0, len(tiles), across)]; save(name, np.vstack(rows_[::-1]))  # images run bottom up
FLAT = lambda x, y: 0 * x
if 'model' in args:
    f = {k: v for k, v in REST.items() if k != 'Spent'}; land = ground(FLAT, 50000); V = dict(side=((20, -620, 130), (-20, 0, 105), 36), front=((470, -250, 150), (20, 0, 110), 40), back=((-520, -260, 170), (-30, 0, 100), 38), close=((230, -170, 190), (60, 0, 150), 42))
    for n, v in V.items(): save('model_' + n, draw(f, land, *v))
if set(args) - {'model'}:
    import sower_check as K
    K.draw_sheets(sys.modules[__name__], [a for a in args if a != 'model'])
