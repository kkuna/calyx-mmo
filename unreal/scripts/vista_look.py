"""Stand-in Blender materials for vista_preview.py, kept close to the graphs in vista_import.py."""
import bpy, math, os, re, struct
import numpy as np
ORIGIN = {'Fall': (4009, 1483, -95)}; TURN = {'Fall': -60}

def table(root):
    """The instance rows baked into ReachVista.cpp, as vista_preview scatters them: kind, location, pitch yaw roll, scale."""
    path = os.path.join(root, 'Calyx', 'Source', 'Calyx', 'ReachVista.cpp')
    if not os.path.exists(path): return {}
    s = open(path, encoding='utf-8').read(); out = {}
    if '// >>> baked' not in s: return {}
    names = re.findall(r'TEXT\("(SM_\w+)"\)', s.split('// >>> kinds')[1].split('// <<< kinds')[0])
    for m in re.finditer(r'\{([-\d, ]+)\}', s.split('// >>> baked')[1].split('// <<< baked')[0]):
        k, x, y, z, yaw, pitch, roll, wide, tall = (float(v) for v in m.group(1).split(',')); out.setdefault(names[int(k)], []).append((k, x, y, z, pitch, yaw, roll, wide / 100, wide / 100, tall / 100))
    return {k: np.array(v) for k, v in out.items()}

class Nodes:
    def __init__(s, name):
        s.m = bpy.data.materials.new(name); s.m.use_nodes = True; s.nt = s.m.node_tree; s.N, s.L = s.nt.nodes, s.nt.links; s.b = s.N['Principled BSDF']; s.b.inputs['Roughness'].default_value = .92; s.b.inputs['Specular IOR Level'].default_value = .2
        s.geo = s.N.new('ShaderNodeNewGeometry'); v = s.N.new('ShaderNodeVertexColor'); v.layer_name = 'C'; s.rgb, s.a = v.outputs; x = s.N.new('ShaderNodeSeparateColor'); s.L.new(s.rgb, x.inputs[0]); s.r, s.g, s.bl = x.outputs[:3]; s.uv = s.N.new('ShaderNodeUVMap').outputs[0]
        x = s.N.new('ShaderNodeSeparateXYZ'); s.L.new(s.geo.outputs['Normal'], x.inputs[0]); s.nz = x.outputs[2]
    def put(s, x, pin):
        if hasattr(x, 'links'): s.L.new(x, pin)
        else: pin.default_value = (*x, 1) if isinstance(x, tuple) and len(x) == 3 and pin.type == 'RGBA' else x
    def op(s, t, *a, clamp=False):
        n = s.N.new('ShaderNodeMath'); n.operation = t; n.use_clamp = clamp
        for i, x in enumerate(a): s.put(x, n.inputs[i])
        return n.outputs[0]
    def mix(s, f, a, b, mode='MIX'):
        n = s.N.new('ShaderNodeMix'); n.data_type = 'RGBA'; n.blend_type = mode; s.put(f, n.inputs[0]); s.put(a, n.inputs[6]); s.put(b, n.inputs[7]); return n.outputs[2]
    def grey(s, v): n = s.N.new('ShaderNodeCombineColor'); [s.L.new(v, n.inputs[i]) for i in range(3)]; return n.outputs[0]
    def gamma(s, c): n = s.N.new('ShaderNodeGamma'); s.L.new(c, n.inputs[0]); n.inputs[1].default_value = 2.2; return n.outputs[0]
    def at(s, scale): n = s.N.new('ShaderNodeVectorMath'); n.operation = 'MULTIPLY'; s.L.new(s.geo.outputs[0], n.inputs[0]); n.inputs[1].default_value = scale; return n.outputs[0]
    def box(s, path, scale, srgb=False):
        n = s.N.new('ShaderNodeTexImage'); n.image = bpy.data.images.load(path, check_existing=True); n.image.colorspace_settings.name = 'sRGB' if srgb else 'Non-Color'; n.image.alpha_mode = 'CHANNEL_PACKED'; n.projection = 'BOX'; n.projection_blend = .3; s.L.new(s.at(scale), n.inputs[0]); return n
    def split(s, c): n = s.N.new('ShaderNodeSeparateColor'); s.L.new(c, n.inputs[0]); return n.outputs[:3]
    def bump(s, h, k, d): n = s.N.new('ShaderNodeBump'); s.put(k, n.inputs['Strength']); n.inputs['Distance'].default_value = d; s.L.new(h, n.inputs['Height']); s.L.new(n.outputs[0], s.b.inputs['Normal'])

def materials(mats, VISTA, REACH):
    T = lambda n: os.path.join(VISTA if 'Vista' in n else REACH, 'tex', n + '.png')
    g = Nodes('range'); c = g.gamma(g.rgb); cliff = os.path.exists(T('T_VistaCliff'))
    if cliff:
        a, b = (g.split(g.box(T('T_VistaCliff'), (k, k, k)).outputs[0]) for k in (1 / 46, 1 / 13)); rock = g.op('MULTIPLY', g.op('MULTIPLY_ADD', a[0], 1.5, .28), g.op('MULTIPLY_ADD', b[0], .9, .55)); leaf = g.op('MULTIPLY_ADD', b[1], 1.5, .25); k = g.op('ADD', g.op('MULTIPLY', rock, g.a), g.op('MULTIPLY', leaf, g.op('SUBTRACT', 1, g.a))); c = g.mix(1, c, g.grey(k), 'MULTIPLY'); g.bump(g.op('ADD', a[0], g.op('MULTIPLY', b[0], .35)), .8, 2.4)
    g.put(c, g.b.inputs[0]); mats['range'] = g.m
    g = Nodes('canopy'); g.put(g.gamma(g.rgb), g.b.inputs[0]); mats['canopy'] = g.m
    g = Nodes('ledge'); d = g.box(T('T_ReachStone_D'), (.42, .42, .42), True); c = g.mix(1, d.outputs[0], (1.25, 1.06, .80), 'MULTIPLY'); c = g.mix(1, c, g.grey(g.op('MULTIPLY_ADD', g.bl, .9, .45)), 'MULTIPLY')
    if cliff: c = g.mix(1, c, g.grey(g.op('MULTIPLY_ADD', g.split(g.box(T('T_VistaCliff'), (1 / 9,) * 3).outputs[0])[0], 1.1, .45)), 'MULTIPLY')
    top = g.op('MULTIPLY', g.op('MULTIPLY', g.op('SUBTRACT', g.nz, .55), 4, clamp=True), g.g, clamp=True); c = g.mix(top, c, g.box(T('T_ReachTurf_D'), (.4, .4, .4), True).outputs[0]); c = g.mix(1, c, g.grey(g.r), 'MULTIPLY'); g.put(c, g.b.inputs[0]); mats['ledge'] = g.m
    g = Nodes('mist'); em = g.N.new('ShaderNodeEmission'); em.inputs[0].default_value = (.30, .31, .295, 1); tr = g.N.new('ShaderNodeBsdfTransparent'); mx = g.N.new('ShaderNodeMixShader'); n = g.N.new('ShaderNodeTexNoise'); n.inputs['Scale'].default_value = .012; n.inputs['Detail'].default_value = 4; g.L.new(g.geo.outputs[0], n.inputs[0]); g.L.new(g.op('MULTIPLY', g.r, g.op('MULTIPLY_ADD', n.outputs[0], 2.2, -.55, clamp=True)), mx.inputs[0]); g.L.new(tr.outputs[0], mx.inputs[1]); g.L.new(em.outputs[0], mx.inputs[2]); g.L.new(mx.outputs[0], g.N['Material Output'].inputs[0]); mats['mist'] = g.m
    for name, tint in (('fall', (.62, .68, .70)), ('spray', (.55, .60, .62))):
        g = Nodes(name); g.put(tint, g.b.inputs[0]); g.b.inputs['Emission Color'].default_value = (*tint, 1); g.b.inputs['Emission Strength'].default_value = .12; al = g.r
        if os.path.exists(T('T_VistaFall')):
            n = g.N.new('ShaderNodeTexImage'); n.image = bpy.data.images.load(T('T_VistaFall'), check_existing=True); n.image.colorspace_settings.name = 'Non-Color'; g.L.new(g.uv, n.inputs[0]); s = g.split(n.outputs[0]); v = s[0] if name == 'fall' else s[2]; al = g.op('MULTIPLY', g.r, g.op('SUBTRACT', g.op('MULTIPLY', v, 1.5), g.op('MULTIPLY', g.g, .55)), clamp=True) if name == 'fall' else g.op('MULTIPLY', g.r, v)
        g.L.new(al, g.b.inputs['Alpha']); mats[name] = g.m

TREES = ('FirA', 'FirB', 'Broad', 'FirNear', 'BroadNear')
def forest(scatter, vista):
    """Joins the woods into one mesh, the way vista_import.py does, and leaves it in work/ for the preview."""
    P = np.fromfile(os.path.join(vista, 'forest.bin'), '<f4').reshape(-1, 8).astype(float); V, N, C, T, o = [], [], [], [], 0
    for k, n in enumerate(TREES):
        d = open(os.path.join(vista, 'mesh', f'SM_Vista{n}.lod0.reach'), 'rb').read(); nv, nt = struct.unpack_from('<II', d, 24); a = np.frombuffer(d, '<f4', nv * 12, 32); v, nn, c = a[:nv * 3].reshape(-1, 3), a[nv * 3:nv * 6].reshape(-1, 3), a[nv * 8:].reshape(-1, 4); t = np.frombuffer(d, '<u4', nt * 3, 32 + nv * 48).reshape(-1, 3)
        for x, y, z, yaw, s, tone, shade, _ in P[P[:, 7] == k]:
            a = math.radians(yaw); R = np.array(((math.cos(a), math.sin(a), 0), (-math.sin(a), math.cos(a), 0), (0, 0, 1))); V.append(v @ R * s + (x, y, z)); N.append(nn @ R); q = c.copy(); q[:, :3] *= np.array((.84 + .30 * tone, .88 + .18 * tone, .96 - .10 * tone)) * (.55 + .45 * shade); C.append(q); T.append(t + o); o += nv
    V, N, C, T = map(np.concatenate, (V, N, C, T)); print('forest', len(V), 'verts', len(T), 'tris', flush=True)
    name = f'SM_VistaForest{os.getpid()}'; path = os.path.join(vista, 'mesh', name + '.lod0.reach') # previews may run side by side
    with open(path, 'wb') as f: f.write(struct.pack('<4sI16sII', b'RCH1', 1, b'canopy', len(V), len(T))); [f.write(np.ascontiguousarray(a, '<f4').tobytes()) for a in (V, N, V[:, :2] * 0, np.clip(C, 0, 1))]; f.write(T.astype('<u4').tobytes())
    scatter(name, np.array([[0, 0, 0, 0, 0, 0, 0, 1, 1, 1.]])); os.remove(path)
