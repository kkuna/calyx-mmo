"""Offline look at the bellows yard with the Reach's sun, haze and lens.

blender --background --factory-startup --python-exit-code 1 --python scripts/foundry_preview.py -- <view> [width] [samples] [reach] [solids]

The light, haze and exposure are the ones vista_preview.py matched to a real capture. Materials stand in for foundry_import.py.
'reach' also draws the back of the Emerald Reach's ranges where they really are, 1.8 km away. 'solids' draws what players bump into, in red.
Judges shape, layering and colour. Lumen, clouds and verdigris highlights will differ. Writes assets/foundry/preview/<view>.png.
"""
import bpy, json, math, os, struct, sys, time
import numpy as np
from mathutils import Matrix, Vector
sys.dont_write_bytecode = True
HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.dirname(HERE); FOUNDRY = os.path.join(ROOT, 'assets', 'foundry'); OUT = os.path.join(FOUNDRY, 'preview'); T0 = time.time(); os.makedirs(OUT, exist_ok=True); sys.path.insert(0, HERE)
VIEWS = { # eye in cm, yaw, pitch, horizontal field of view
    'arrive': ((-2640, 60, 255), 0, 3, 82), 'high': ((-2700, 0, 420), 0, -4, 82), 'fight': ((-900, -500, 250), 14, 1, 82), 'left': ((300, 600, 250), -62, 4, 82), 'right': ((-300, -900, 250), 68, 5, 82), 'back': ((1500, 300, 260), 182, 6, 82), 'backleft': ((1200, 900, 260), 222, 6, 82), 'backright': ((1200, -900, 260), 140, 10, 82), 'dial': ((-2150, 420, 230), 205, -4, 70),
    'bellows': ((1300, -700, 220), -27, 10, 70), 'torn': ((1100, 500, 220), 34, 8, 70), 'mouth': ((2150, 250, 300), -6, 12, 74), 'floor': ((-600, 900, 240), -35, -24, 82), 'weeds': ((1700, 1750, 110), 60, 2, 60), 'gate': ((-2000, 0, 200), 180, 6, 70), 'boss': ((-1500, 200, 230), -6, -2, 82), 'over': ((-7500, -9500, 9800), 48, -34, 60), 'plan': ((0, 0, 16000), 0, -89.9, 52), 'sheet': None }
args = sys.argv[sys.argv.index('--') + 1:]; shot = args[0]; nums = [int(a) for a in args[1:] if a.isdigit()]; W = (nums + [1280, 24])[0] if nums else 1280; SPP = nums[1] if len(nums) > 1 else 24; H = W * 9 // 16
EYE, YAW, PITCH, FOV = VIEWS[shot]; ART = FOUNDRY; view = 'sheet'; M = np.array((.01, -.01, .01))
for o in list(bpy.data.objects): bpy.data.objects.remove(o)
sc = bpy.context.scene
src = open(os.path.join(HERE, 'reach_preview.py'), encoding='utf-8').read(); exec(src[src.index('def tex(nt'):src.index("if view == 'sheet':\n")])
src = open(os.path.join(HERE, 'vista_preview.py'), encoding='utf-8').read(); exec(src[src.index('def hazed(m)'):src.index('# ---- the valley as it stands')])
import vista_look as look
T = lambda n: os.path.join(FOUNDRY, 'tex', n + '.png')
# ------------------------------------------------------------------ materials, as in foundry_import.py
class G(look.Nodes):
    def img(s, name, uv):
        n = s.N.new('ShaderNodeTexImage'); n.image = bpy.data.images.load(T(name), check_existing=True); n.image.colorspace_settings.name = 'Non-Color'; n.image.alpha_mode = 'CHANNEL_PACKED'; s.L.new(uv, n.inputs[0]); return n.outputs
    def nmap(s, name, uv, k=1.):
        sep = s.N.new('ShaderNodeSeparateColor'); s.L.new(s.img(name, uv)[0], sep.inputs[0]); c = s.N.new('ShaderNodeCombineColor'); s.L.new(sep.outputs[0], c.inputs[0]); s.L.new(s.op('SUBTRACT', 1., sep.outputs[1]), c.inputs[1]); s.L.new(sep.outputs[2], c.inputs[2]); n = s.N.new('ShaderNodeNormalMap'); n.inputs['Strength'].default_value = k; s.L.new(c.outputs[0], n.inputs['Color']); s.L.new(n.outputs[0], s.b.inputs['Normal'])
    def two(s, c, d): return s.mix(1, s.mix(1, c, d, 'MULTIPLY'), (2, 2, 2), 'MULTIPLY')
    def xy(s, k, turn=0.): m = s.N.new('ShaderNodeMapping'); m.inputs['Scale'].default_value = (k, k, k); m.inputs['Rotation'].default_value = (0, 0, turn); s.L.new(s.geo.outputs[0], m.inputs[0]); return m.outputs[0]
def surface(key, name, rough, spec=.25, k=1.):
    g = G(key); d = g.img(f'T_Foundry{name}_D', g.uv); g.put(g.two(g.gamma(g.rgb), d[0]), g.b.inputs[0]); g.b.inputs['Roughness'].default_value = rough; g.b.inputs['Specular IOR Level'].default_value = spec; g.nmap(f'T_Foundry{name}_N', g.uv, k); mats[key] = g.m; return g, d
surface('stone', 'Block', .92, .2, 1.1); surface('timber', 'Timber', .82, .25, 1.2); surface('hide', 'Hide', .68, .35, 1.2)
g = G('rock'); near_ = g.box(T('T_FoundryRock_D'), (1 / 4,) * 3); big_ = g.box(T('T_FoundryRock_D'), (1 / 17,) * 3); c = g.two(g.two(g.gamma(g.rgb), near_.outputs[0]), big_.outputs[0]); g.put(c, g.b.inputs[0]); g.bump(near_.outputs[1], .9, .16); mats['rock'] = g.m
g, d = surface('copper', 'Copper', .5, .5, 1.); hold = g.op('MULTIPLY_ADD', g.op('SUBTRACT', d[1], .5), 1.3, g.a); pm = g.op('MULTIPLY', g.op('SUBTRACT', hold, .40), 4.2, clamp=True); green = g.two(g.mix(pm, (.16, .30, .22), (.20, .42, .345)), d[0]); g.put(g.mix(pm, g.two(g.gamma(g.rgb), d[0]), green), g.b.inputs[0]); g.L.new(g.op('SUBTRACT', 1., pm), g.b.inputs['Metallic']); g.L.new(g.op('MULTIPLY_ADD', pm, .42, .40), g.b.inputs['Roughness'])
g = G('ground'); a = g.img('T_FoundryEarth_D', g.xy(1 / 3.)); b = g.img('T_FoundryEarth_D', g.xy(1 / 11., .7)); mp = g.N.new('ShaderNodeMapping'); mp.inputs['Scale'].default_value = (1 / 64, 1 / 64, 1); mp.inputs['Location'].default_value = (.5, .5, 0); g.L.new(g.geo.outputs[0], mp.inputs[0]); crt = g.img('T_FoundryCourt_D', mp.outputs[0]); cliff_ = g.box(T('T_FoundryRock_D'), (1 / 4,) * 3)
dim = g.N.new('ShaderNodeSeparateXYZ'); g.L.new(g.geo.outputs[0], dim.inputs[0]); inside = g.op('LESS_THAN', g.op('MAXIMUM', g.op('ABSOLUTE', dim.outputs[0]), g.op('ABSOLUTE', dim.outputs[1])), 31.9); base = g.mix(g.op('MULTIPLY', crt[1], inside), g.rgb, crt[0]); det = g.mix(g.a, a[0], cliff_.outputs[0]); g.put(g.two(g.two(g.gamma(base), det), g.mix(.5, (.5, .5, .5), b[0])), g.b.inputs[0]); g.bump(a[1], .8, .05); mats['ground'] = g.m
look.materials(mats, os.path.join(ROOT, 'assets', 'vista'), os.path.join(ROOT, 'assets', 'reach'))
m = mats['range']; nt = m.node_tree; out = next(n for n in nt.nodes if n.type == 'OUTPUT_MATERIAL'); sh = out.inputs[0].links[0].from_socket; tr = nt.nodes.new('ShaderNodeBsdfTransparent'); mx = nt.nodes.new('ShaderNodeMixShader'); nt.links.new(nt.nodes.new('ShaderNodeNewGeometry').outputs['Backfacing'], mx.inputs[0]); nt.links.new(sh, mx.inputs[1]); nt.links.new(tr.outputs[0], mx.inputs[2]); nt.links.new(mx.outputs[0], out.inputs[0])

ART = os.path.join(ROOT, 'assets', 'reach'); mats['plant'] = material('plant'); ART = FOUNDRY

# ------------------------------------------------------------------ the yard
names = sorted({f.split('.')[0] for f in os.listdir(os.path.join(FOUNDRY, 'mesh'))}); pf = os.path.join(FOUNDRY, 'places.json'); table = json.load(open(pf)) if os.path.exists(pf) else {}; LOOSE = ('RockA', 'RockB', 'RockC', 'Spill', 'Weed', 'Straw', 'Bloom', 'Cushion', 'Yucca')
for n in names:
    if n.endswith(LOOSE): continue
    scatter(n, np.array([[0, 0, 0, 0, 0, 0, 0, 1, 1, 1.]]))
for n, rows in table.items(): r = np.array(rows, float); scatter('SM_Foundry' + n, np.stack([0 * r[:, 0], r[:, 0], r[:, 1], r[:, 2], r[:, 4], r[:, 3], r[:, 5], r[:, 6] / 100, r[:, 6] / 100, r[:, 7] / 100], 1))
if 'reach' in args: ART = os.path.join(ROOT, 'assets', 'vista'); scatter('SM_VistaRanges', np.array([[0, -180000, 0, 0, 0, 0, 0, 1, 1, 1.]])); ART = FOUNDRY
if 'solids' in args:
    red = bpy.data.materials.new('red'); red.use_nodes = True; b = red.node_tree.nodes['Principled BSDF']; b.inputs[0].default_value = (.9, .05, .02, 1); b.inputs['Alpha'].default_value = .45
    for s in json.load(open(os.path.join(FOUNDRY, 'solids.json'))):
        if s['name'] == 'floor': continue
        bpy.ops.mesh.primitive_cube_add(size=2); o = bpy.context.object; o.data.materials.append(red); y, p = math.radians(-s['yaw']), 0; o.matrix_world = Matrix.Translation(Vector(np.array(s['at']) * M)) @ Matrix.Rotation(y, 4, 'Z') @ Matrix.Diagonal((*[h * .01 for h in s['half']], 1))
def person(x, y, yaw=0, c=(.16, .05, .04)):
    m = bpy.data.materials.get('who') or bpy.data.materials.new('who'); m.use_nodes = True; m.node_tree.nodes['Principled BSDF'].inputs[0].default_value = (*c, 1)
    for r, z, s in ((.24, 1.15, (1, 1.15, 1.7)), (.13, 1.70, (1, 1, 1.15)), (.20, .48, (.8, 1., 2.4))): bpy.ops.mesh.primitive_uv_sphere_add(radius=r, location=(x / 100, -y / 100, z)); o = bpy.context.object; o.scale = s; o.data.materials.append(m)
if shot not in ('over', 'plan'):
    for x, y in ((-2240, 0), (-1900, 160), (-1950, -260)): person(x, y)
    m = bpy.data.materials.new('bull'); m.use_nodes = True; m.node_tree.nodes['Principled BSDF'].inputs[0].default_value = (.07, .06, .055, 1) # a block the size of the machine
    for at, s in (((5.2, 0, 1.9), (2.1, 1.1, .95)), ((3.0, 0, 1.7), (.8, .7, .7)), ((6.2, .9, .8), (.3, .25, .9)), ((6.2, -.9, .8), (.3, .25, .9)), ((3.9, .9, .8), (.3, .25, .9)), ((3.9, -.9, .8), (.3, .25, .9)), ((5, 1.7, 2.1), (.9, .6, .7)), ((5, -1.7, 2.1), (.9, .6, .7))): bpy.ops.mesh.primitive_uv_sphere_add(radius=1, location=at); bpy.context.object.scale = s; bpy.context.object.data.materials.append(m)
for m in list(mats.values()): hazed(m)
# ------------------------------------------------------------------ light, sky, lens and grade: vista_preview.py, from the camera down
src = open(os.path.join(HERE, 'vista_preview.py'), encoding='utf-8').read(); tail = src[src.index("cam = bpy.data.objects.new('cam'"):]; E = np.array(EYE, float); WORK = OUT; new = True; tail = tail.replace("""f'{shot}-{"new" if new else "old"}'""", "shot + ('-reach' if 'reach' in args else '') + ('-solids' if 'solids' in args else '')"); exec(tail)
