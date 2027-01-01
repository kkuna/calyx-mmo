"""Imports the Scrap-Hound into /Game/Hunt/Hound. Self-contained and safe to run again: it only touches that folder.
Run inside the editor's Python, for example: UnrealEditor-Cmd Calyx.uproject -run=pythonscript -script=<this file>
Reads assets/hound/export (made by hound_build.py). Needs the GeometryScripting plugin, which the project already enables.

Set CALYX_HOUND_REPAIR to reuse the saved textures and materials and rebuild only some meshes:
  CALYX_HOUND_REPAIR=1               every mesh that needs split vertices (see manifold below)
  CALYX_HOUND_REPAIR=Body,Jaw        just these"""
import array, json, os, unreal

HERE = os.path.dirname(os.path.abspath(__file__)) if '__file__' in globals() else os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()), '..', 'scripts')
SRC = os.path.abspath(os.path.join(HERE, '..', 'assets', 'hound', 'export'))
ROOT = '/Game/Hunt/Hound'
EAL, MEL, MP = unreal.EditorAssetLibrary, unreal.MaterialEditingLibrary, unreal.MaterialProperty
tools = unreal.AssetToolsHelpers.get_asset_tools()
man = json.load(open(os.path.join(SRC, 'hound_parts.json')))
blob = open(os.path.join(SRC, 'hound_parts.bin'), 'rb').read()
REPAIR = os.environ.get('CALYX_HOUND_REPAIR', '').strip()


# ------------------------------------------------------------------ textures
def texture(name, ext, kind):
    if REPAIR: return None
    task = unreal.AssetImportTask()
    for k, v in dict(filename=os.path.join(SRC, name + ext), destination_path=ROOT + '/Textures', destination_name=name, automated=True, replace_existing=True, save=False).items(): task.set_editor_property(k, v)
    tools.import_asset_tasks([task]); path = f'{ROOT}/Textures/{name}'; t = unreal.load_asset(path); assert t, 'texture import failed: ' + name
    if kind == 'normal':
        t.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_NORMALMAP); t.set_editor_property('srgb', False)
        t.set_editor_property('flip_green_channel', True)      # the source map is OpenGL style
        t.set_editor_property('lod_group', unreal.TextureGroup.TEXTUREGROUP_WORLD_NORMAL_MAP)
    elif kind == 'masks':
        t.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_MASKS); t.set_editor_property('srgb', False)
    else: t.set_editor_property('srgb', True)
    EAL.save_asset(path, False); return t


COLOR, ORM, NORMAL = texture('T_Hound_Color', '.jpg', 'color'), texture('T_Hound_ORM', '.jpg', 'masks'), texture('T_Hound_Normal', '.png', 'normal')


# ------------------------------------------------------------------ materials
def material(name, build, instanced=False):
    path = f'{ROOT}/Materials/{name}'
    if REPAIR: m = unreal.load_asset(path); assert m, 'repair needs the saved material ' + path; return m
    if EAL.does_asset_exist(path): m = unreal.load_asset(path); MEL.delete_all_material_expressions(m)
    else: m = tools.create_asset(name, ROOT + '/Materials', unreal.Material, unreal.MaterialFactoryNew())
    m.set_editor_property('used_with_nanite', True); m.set_editor_property('used_with_instanced_static_meshes', instanced)

    class K: pass
    k = K()
    def E(cls, **props):
        e = MEL.create_material_expression(m, getattr(unreal, 'MaterialExpression' + cls), -400, 0)
        for a, v in props.items(): e.set_editor_property(a, v)
        return e
    def C(src, dst, pin='', out=''):
        if MEL.connect_material_expressions(src, out, dst, pin): return
        pins = [str(x) for x in MEL.get_material_expression_input_names(dst)]      # some nodes show a longer pin name
        for x in [x for x in pins if pin.lower() in x.lower()] or pins[:1]:
            if MEL.connect_material_expressions(src, out, dst, x): return
        raise AssertionError((name, type(dst).__name__, pin, out, pins))
    def P(src, prop, out=''): assert MEL.connect_material_property(src, out, prop), (name, prop)
    def op(cls, a, b, ao='', bo=''): e = E(cls); C(a, e, 'A', ao); C(b, e, 'B', bo); return e
    def lerp(a, b, t, to=''): e = E('LinearInterpolate'); C(a, e, 'A'); C(b, e, 'B'); C(t, e, 'Alpha', to); return e
    k.E, k.C, k.P, k.op, k.lerp = E, C, P, op, lerp
    k.const = lambda x: E('Constant', r=x); k.col = lambda *c: E('Constant3Vector', constant=unreal.LinearColor(c[0], c[1], c[2], 1))
    # Per-hound numbers sent by UScrapHoundVisualComponent through custom primitive data.
    k.cpd = lambda label, i, default: E('ScalarParameter', parameter_name=label, default_value=default, use_custom_primitive_data=True, primitive_data_index=i)
    build(k); MEL.recompile_material(m); EAL.save_asset(path, False); return m


def atlas(k):
    S = unreal.MaterialSamplerType
    k.P(k.E('TextureSample', texture=COLOR, sampler_type=S.SAMPLERTYPE_COLOR), MP.MP_BASE_COLOR, 'RGB')
    o = k.E('TextureSample', texture=ORM, sampler_type=S.SAMPLERTYPE_MASKS)
    k.P(o, MP.MP_AMBIENT_OCCLUSION, 'R'); k.P(o, MP.MP_ROUGHNESS, 'G'); k.P(o, MP.MP_METALLIC, 'B')
    k.P(k.E('TextureSample', texture=NORMAL, sampler_type=S.SAMPLERTYPE_NORMAL), MP.MP_NORMAL, 'RGB')


def worn(base, grime, rough, metal, glow=None):
    """Turned parts that have no texture: two tones broken up by noise fixed to the part."""
    def b(k):
        n = k.E('Noise', scale=.35, levels=4, output_min=0.0, output_max=1.0, quality=1); k.C(k.E('LocalPosition'), n, 'Position')
        k.P(k.lerp(k.col(*grime), k.col(*base), n), MP.MP_BASE_COLOR); k.P(k.lerp(k.const(min(1, rough + .2)), k.const(rough), n), MP.MP_ROUGHNESS); k.P(k.const(metal), MP.MP_METALLIC)
        if glow: k.P(k.op('Multiply', k.col(*glow), k.cpd('Heat', 0, 0.0)), MP.MP_EMISSIVE_COLOR)
    return b


def eye(k):
    """Ringed lens with a bright bar that sweeps across it. Teal at ease, amber when it commits to an attack."""
    uv = k.E('TextureCoordinate'); u = k.E('ComponentMask', r=True, g=False, b=False, a=False); k.C(uv, u)
    d = k.E('Distance'); k.C(uv, d, 'A'); k.C(k.E('Constant2Vector', r=.5, g=.5), d, 'B')
    fall = k.E('SmoothStep', const_min=.34, const_max=.50); k.C(d, fall, 'Value'); rim = k.E('OneMinus'); k.C(fall, rim)
    bar_at = k.op('Add', k.const(.5), k.op('Multiply', k.cpd('Scan', 2, 0.0), k.const(.24)))
    gap = k.E('Abs'); k.C(k.op('Subtract', u, bar_at), gap); edge = k.E('SmoothStep', const_min=.02, const_max=.11); k.C(gap, edge, 'Value'); bar = k.E('OneMinus'); k.C(edge, bar)
    tone = k.lerp(k.col(.02, .85, .70), k.col(1, .26, .03), k.cpd('Alert', 1, 0.0))
    power = k.op('Multiply', k.op('Add', k.op('Multiply', rim, k.const(2.2)), k.op('Multiply', bar, k.const(9.0))), k.cpd('Eye', 0, 1.0))
    k.P(k.op('Multiply', tone, power), MP.MP_EMISSIVE_COLOR); k.P(k.col(.005, .03, .03), MP.MP_BASE_COLOR); k.P(k.const(.08), MP.MP_ROUGHNESS)


def spark(k): k.P(k.op('Multiply', k.col(1, .42, .09), k.const(26.0)), MP.MP_EMISSIVE_COLOR); k.P(k.const(1), MP.MP_ROUGHNESS); k.P(k.col(0, 0, 0), MP.MP_BASE_COLOR)


MAT = dict(
    Hound=material('M_Hound', atlas),
    Steel=material('M_Hound_Steel', worn((.34, .345, .35), (.12, .115, .11), .36, 1.0)),
    Dark=material('M_Hound_Dark', worn((.055, .06, .068), (.02, .021, .024), .48, .85)),
    Rubber=material('M_Hound_Rubber', worn((.022, .023, .026), (.010, .010, .011), .72, 0.0)),
    Copper=material('M_Hound_Copper', worn((.62, .25, .12), (.24, .10, .06), .36, 1.0)),
    Spring=material('M_Hound_Spring', worn((.80, .13, .018), (.38, .06, .015), .38, .1, (6.0, 1.1, .08))),
    Eye=material('M_Hound_Eye', eye), Spark=material('M_Hound_Spark', spark, True))


# ------------------------------------------------------------------ meshes
def floats(offset, count):
    a = array.array('f'); a.frombytes(blob[offset:offset + count * 4]); return a


def manifold(t, n):
    """Unreal's mesh type drops a triangle whose edge already has two owners, or that repeats an earlier one.
    Such a triangle gets its own copies of its three corners. Returns the new indices and the source vertex of each copy."""
    edges, seen, copies, out = {}, set(), [], []
    for i in range(0, len(t), 3):
        a, b, c = t[i], t[i + 1], t[i + 2]; es = [(a, b) if a < b else (b, a), (b, c) if b < c else (c, b), (a, c) if a < c else (c, a)]; key = tuple(sorted((a, b, c)))
        if key in seen or any(edges.get(e, 0) > 1 for e in es):
            out += (n + len(copies), n + len(copies) + 1, n + len(copies) + 2); copies += (a, b, c); continue
        seen.add(key); out += (a, b, c)
        for e in es: edges[e] = edges.get(e, 0) + 1
    return out, copies


def section(s):
    n = s['vertices']; start = s['offset'] + n * 32; t = array.array('I'); t.frombytes(blob[start:start + s['triangles'] * 12]); return manifold(t, n)


def mesh(name, info):
    dm = unreal.DynamicMesh(); V, V2, T3 = unreal.Vector, unreal.Vector2D, unreal.IntVector; keys = []
    for s in info['sections']:
        n = s['vertices']; f = floats(s['offset'], n * 8); t, copies = section(s)
        for c in copies: f.extend(f[c * 8:c * 8 + 8])
        n += len(copies)
        b = unreal.GeometryScriptSimpleMeshBuffers()
        b.set_editor_property('vertices', [V(f[i], f[i + 1], f[i + 2]) for i in range(0, n * 8, 8)])
        b.set_editor_property('normals', [V(f[i + 3], f[i + 4], f[i + 5]) for i in range(0, n * 8, 8)])
        b.set_editor_property('uv0', [V2(f[i + 6], f[i + 7]) for i in range(0, n * 8, 8)])
        b.set_editor_property('triangles', [T3(t[i], t[i + 1], t[i + 2]) for i in range(0, len(t), 3)])
        unreal.GeometryScript_MeshEdits.append_buffers_to_mesh(dm, b, len(keys)); keys.append(s['material'])
    path = f'{ROOT}/Meshes/SM_Hound_{name}'
    if EAL.does_asset_exist(path): EAL.delete_asset(path)
    o = unreal.GeometryScriptCreateNewStaticMeshAssetOptions()
    o.set_editor_property('enable_collision', False); o.set_editor_property('enable_recompute_normals', False); o.set_editor_property('enable_recompute_tangents', True)
    unreal.GeometryScript_NewAssetUtils.create_new_static_mesh_asset_from_mesh(dm, path, o)
    sm = unreal.load_asset(path); assert sm, 'mesh creation failed: ' + name
    sm.set_editor_property('static_materials', [unreal.StaticMaterial(material_interface=MAT[k], material_slot_name=k) for k in keys])
    if info['triangles'] > 3000:
        nan = sm.get_editor_property('nanite_settings'); nan.set_editor_property('enabled', True); sm.set_editor_property('nanite_settings', nan)
    EAL.save_asset(path, False)
    box = sm.get_bounding_box(); lo, hi = box.min, box.max
    if any(abs(a - b) > .5 for a, b in zip((lo.x, lo.y, lo.z, hi.x, hi.y, hi.z), info['min'] + info['max'])): unreal.log_error(f'HOUND {name}: bounds {lo} {hi} differ from the manifest')
    unreal.log(f"HOUND {name}: {info['triangles']} triangles, {len(keys)} materials")


todo = list(man['parts'])
if REPAIR in ('1', 'true', 'auto'): todo = [n for n in todo if any(section(s)[1] for s in man['parts'][n]['sections'])]
elif REPAIR: todo = [n.strip() for n in REPAIR.split(',')]
with unreal.ScopedSlowTask(len(todo), 'Importing the Scrap-Hound') as task:
    for name in todo: task.enter_progress_frame(1, name); mesh(name, man['parts'][name])
unreal.log(f"HOUND {'REPAIR' if REPAIR else 'IMPORT'} COMPLETE: {len(todo)} meshes, {sum(man['parts'][n]['triangles'] for n in todo)} triangles in {ROOT}: {', '.join(todo)}")
