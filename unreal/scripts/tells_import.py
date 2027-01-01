# Imports the ground warnings into /Game/Hunt/Tells: one material and one mesh of 258 triangles. Run inside the Unreal editor or its
# Python commandlet, with rendering allowed so the shaders compile now:  python scripts/local_runtime.py tells_import.py
# Re-run any time: it overwrites that folder only. No map is touched. It borrows the noise of the combat effects, so run
# battlefx_import.py first on a fresh project. tells_preview.py draws these same shader texts offline, tells_check.py compiles them.
import math, re, time
import unreal
ROOT = '/Game/Hunt/Tells'; NOISE = '/Game/Hunt/BattleFx/T_BattleFxNoise'
EAL = unreal.EditorAssetLibrary; MEL = unreal.MaterialEditingLibrary; MP = unreal.MaterialProperty
tools = unreal.AssetToolsHelpers.get_asset_tools(); T0 = time.time(); problems = []

# ------------------------------------------------------------------ shaders
# What HuntTelegraph.cpp sends. Progress changes every frame, the rest once for each warning. Lengths are cm, angles radians.
# Kind 0 circle, 1 sector, 2 lane, 3 the shared ring. HalfX..MidY: the box round the shape, along its facing and to the right.
# Reach: radius or length. Turn: the way the middle of a sector points. Half: half a sector's angle, or half a lane's width.
SENT = ('Progress', 'Kind', 'Seed', 'HalfX', 'HalfY', 'MidX', 'MidY', 'Reach', 'Turn', 'Half')

# ---- where the mesh goes. B.x: 0 the sheet on the ground, 1 the low light standing on the edge. B.y: 0 at its foot, 1 on top.
PLACE = r'''float3 pivot = P - Flat, ahead = normalize(Run), side = cross(float3(0, 0, 1), ahead);
if (B.x < .5) {
  // Each point slides 2.5 cm up along its own line of sight. That clears the stones, and on screen it stays exactly where it was.
  float3 at = pivot + ahead * S.x * HalfX + side * S.y * HalfY, eye = Cam - at;
  return at + eye * min(.5, 2.5 / max(eye.z, 1)) - P; }
float t = S.x, k = frac(t * 4); float2 q;
if (Kind > .5 && Kind < 1.5) { float a = Turn + Half * clamp(t * 4 - 2, -1, 1), m = Reach * saturate(min(t, 1 - t) * 4); q = float2(cos(a), sin(a)) * m; }
else if (Kind > 1.5 && Kind < 2.5) q = t < .25 ? float2(k * Reach, -Half) : t < .5 ? float2(Reach, lerp(-Half, Half, k)) : t < .75 ? float2((1 - k) * Reach, Half) : float2(0, lerp(Half, -Half, k));
else q = float2(cos(t * 6.2831853), sin(t * 6.2831853)) * Reach;
return pivot + ahead * (q.x - MidX) + side * (q.y - MidY) + float3(0, 0, B.y * 10) - P;'''

# ---- what it looks like. d: cm from the edge, below 0 inside. f: 0 to 1 along the way the warning fills.
LOOK = r'''float go = saturate(Progress), heat = go * go, last = smoothstep(.75, 1, go), shown = lerp(.4, 1, saturate(go * 16));
bool sector = Kind > .5 && Kind < 1.5, lane = Kind > 1.5 && Kind < 2.5, ours = Kind > 2.5;
float3 deep = float3(.8, .022, .018), ember = lerp(float3(1, .045, .028), float3(1.3, .105, .035), heat), hot = lerp(float3(1.4, .3, .19), float3(1.55, .46, .28), last);
if (ours) { deep = float3(.75, .4, .07); ember = float3(1.15, .56, .08); hot = lerp(float3(1.25, .74, .2), float3(1.4, .98, .42), last); }
if (B.x > .5) {
  // A low light stands on the edge, so it reads at a shallow angle too. It thins out before the camera.
  float cloud = Tex.Sample(TexSampler, P.xy / 310 + float2(Seed, B.y * .16 - T * .22)).r, low = pow(saturate(1 - B.y), 2.2) * (.35 + .9 * cloud) * smoothstep(90, 260, distance(P, Cam));
  low *= (.16 + .3 * heat) * shown; Cover = saturate(low * .25);
  return ember * low * Glow; }
float2 q = S * float2(HalfX, HalfY) + float2(MidX, MidY), way = float2(cos(Turn), sin(Turn)); float r = length(q), d = r - Reach, f = r / Reach;
float along = dot(q, way), across = dot(q, float2(-way.y, way.x));
if (sector) { float2 m = float2(abs(across), along), e = float2(sin(Half), cos(Half)); d = max(d, length(m - e * clamp(dot(m, e), 0, Reach)) * (e.y * m.x > e.x * m.y ? 1 : -1)); }
if (lane) { float2 w = abs(q - float2(Reach * .5, 0)) - float2(Reach * .5, Half); d = min(max(w.x, w.y), 0) + length(max(w, 0)); f = q.x / Reach; }
// The edge falls in the middle of one pixel's blur. Lines that would be thinner than a pixel and a half grow inwards, never out.
float px = clamp(length(float2(ddx(d), ddy(d))), .05, 40), inside = 1 - smoothstep(-.5, .5, d / px), wide = max(lerp(5, 9, last), px * 1.6);
float rim = inside * smoothstep(-wide - px, -wide, d), key = (1 - inside) * (1 - smoothstep(0, max(9, px * 2), d)) + inside * (1 - rim) * smoothstep(-wide * 2.2 - px, -wide, d) * .6, near_ = inside * exp(d / 42);
float turn = atan2(across, along), front = ours ? 1 - f - go * .84 : f - go, fx_ = front * Reach, pf = clamp(length(float2(ddx(r), ddy(r))), .05, 60); if (lane) pf = clamp(length(float2(ddx(q.x), ddy(q.x))), .05, 60);
float past = 1 - smoothstep(-.5, .5, fx_ / pf), edge = max(5, pf * 1.4), lead = past * smoothstep(-edge - pf, -edge, fx_), trail = past * exp(min(fx_, 0) / (Reach * .17));
float2 uvA = sector ? float2(turn * 1.3 + Seed, r / 2100 - T * .2) : q / 520 + Seed, uvB = sector ? float2(turn * 3.1 - Seed, r / 1500 - T * .42) : q / 190 - Seed;
float4 big = Tex.Sample(TexSampler, uvA), small_ = Tex.Sample(TexSampler, uvB); float mark = 0, far_ = 1 - smoothstep(12, 34, pf);
if (ours) {
  // Two lines at the edge, and rows of arrowheads that drift to the middle and thin out before it.
  float n = max(8, round(Reach * .045)), cell = abs(frac(turn / 6.2831853 * n + .5) - .5) * 2, row = (r + T * 70) / 88 - cell * .42, one = frac(row);
  mark = smoothstep(0, .06, one) * (1 - smoothstep(.2, .27, one)) * (1 - smoothstep(.62, .7, cell)) * smoothstep(.34, .8, f) * step(d, -30) * far_ * .6;
  float second = (1 - smoothstep(2.2, 2.2 + max(1.5, px), abs(d + max(19, px * 4)))) * .6, core = (1 - smoothstep(2.5, 2.5 + max(1.5, pf), abs(r - Reach * .16))) * (.35 + .65 * last);
  rim = max(rim, second * inside); lead = max(lead, core); trail = past * exp(min(fx_, 0) / 50); past = 0; }
else if (lane) {
  // Arrowheads run ahead of the charge.
  float row = (q.x - T * 260 + abs(q.y) * .62) / 190, one = frac(row);
  mark = smoothstep(.0, .05, one) * (1 - smoothstep(.17, .2, one)) * (1 - smoothstep(Half * .56, Half * .6, abs(q.y))) * far_ * (.3 + .4 * past) * smoothstep(-20, -70, d); }
else if (sector) {
  // Breath, streaming out from the nozzle.
  mark = smoothstep(.5, .82, big.r * .55 + small_.r * .6) * smoothstep(.03, .2, f) * (.22 + .4 * past); }
else {
  // The ground is about to split: cracks light up as the warning passes, and teeth at the edge point the way out.
  float n = max(8, round(Reach * .05)), cell = abs(frac(turn / 6.2831853 * n + .5) - .5) * 2, u = (-d - 15) / 34;
  float tooth = smoothstep(0, .08, u) * (1 - smoothstep(.92, 1, u)) * (1 - smoothstep(-.06, .06, cell - u * .5));
  mark = (smoothstep(.25, .8, big.g) + .5 * smoothstep(.45, .9, small_.g)) * (.05 + .75 * past) * smoothstep(.04, .16, f) * .75 + tooth * (.5 + .4 * past) * far_; }
mark *= inside * (1 - rim); lead *= inside;
// The middle stays clear enough to see feet and stones. It is darkened a little first, or red would be lost on red stone.
float fill = inside * (ours ? .03 + .1 * trail : .07 + .07 * past + .05 * big.r + .2 * trail * (.5 + .5 * heat)) + near_ * (ours ? .1 : .16 + .12 * heat);
float3 c = deep * fill + ember * (mark * (.34 + .3 * heat) + lead * .42) + hot * rim * (.72 + .5 * last);
Cover = saturate(inside * (ours ? .1 : .24 + .08 * past) + near_ * .16 + key * .8 + rim * .8 + lead * .35 + mark * .22) * shown;
return c * shown * Glow;'''

# ------------------------------------------------------------------ the material
F1, F3 = unreal.CustomMaterialOutputType.CMOT_FLOAT1, unreal.CustomMaterialOutputType.CMOT_FLOAT3
path = ROOT + '/M_Tell'; noise = unreal.load_asset(NOISE); assert noise, 'run battlefx_import.py first'
if EAL.does_asset_exist(path): M = unreal.load_asset(path); MEL.delete_all_material_expressions(M)
else: M = tools.create_asset('M_Tell', ROOT, unreal.Material, unreal.MaterialFactoryNew())
for k, v in dict(two_sided=True, shading_model=unreal.MaterialShadingModel.MSM_UNLIT, blend_mode=unreal.BlendMode.BLEND_ALPHA_COMPOSITE, enable_responsive_aa=True).items(): M.set_editor_property(k, v)
made = {}; FRAMES = dict(Flat='return L;', Run='return float3(100, 0, 0);') # directions in the mesh's own axes, turned into the world's
def node(cls, **props):
    e = MEL.create_material_expression(M, getattr(unreal, 'MaterialExpression' + cls), -400, 0)
    for k, v in props.items(): e.set_editor_property(k, v)
    return e
def wire(a, e, pin):
    if not MEL.connect_material_expressions(a, '', e, pin): raise AssertionError((pin, [str(x) for x in MEL.get_material_expression_input_names(e)]))
def source(k):
    """Everything a shader text may name."""
    if k not in made:
        if k in SENT: made[k] = node('ScalarParameter', parameter_name=k, default_value=100. if k in ('HalfX', 'HalfY', 'Reach', 'Half') else .5 if k == 'Progress' else 0., use_custom_primitive_data=True, primitive_data_index=SENT.index(k))
        elif k == 'Glow': made[k] = node('ScalarParameter', parameter_name=k, default_value=2.4)
        elif k == 'Tex': made[k] = node('TextureObject', texture=noise, sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
        elif k in FRAMES: made[k] = node('Transform', transform_source_type=unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_LOCAL, transform_type=unreal.MaterialVectorCoordTransform.TRANSFORM_WORLD); wire(code(F3, FRAMES[k]), made[k], '')
        elif k in ('S', 'B'): made[k] = node('TextureCoordinate', coordinate_index='SB'.index(k))
        else: made[k] = node({'T': 'Time', 'P': 'WorldPosition', 'Cam': 'CameraPositionWS', 'L': 'LocalPosition'}[k])
    return made[k]
def code(out, hlsl, extra=None):
    """One HLSL expression. It is given exactly the inputs its text mentions."""
    said = re.sub(r'//.*', '', hlsl); names = [k for k in (*SENT, 'Glow', 'T', 'P', 'Cam', 'L', *FRAMES, 'S', 'B', 'Tex') if re.search(r'(?<![\w.])%s\b' % k, said)]
    e = node('Custom', output_type=out, code=hlsl, description='Tell'); pins = []
    for k in names: i = unreal.CustomInput(); i.set_editor_property('input_name', k); pins.append(i)
    e.set_editor_property('inputs', pins)
    if extra: o = unreal.CustomOutput(); o.set_editor_property('output_name', extra); o.set_editor_property('output_type', F1); e.set_editor_property('additional_outputs', [o])
    for k in names: wire(source(k), e, k)
    return e
look = code(F3, LOOK, 'Cover')
for e, pin, prop in ((look, 'return', MP.MP_EMISSIVE_COLOR), (look, 'Cover', MP.MP_OPACITY), (code(F3, PLACE), '', MP.MP_WORLD_POSITION_OFFSET)):
    if not MEL.connect_material_property(e, pin, prop): raise AssertionError((pin, str(prop)))
for e in (MEL.recompile_material(M) or []): problems.append(str(e))
EAL.save_asset(path, False)

# ------------------------------------------------------------------ the mesh
SIDES = 128 # a multiple of 4, so a lane has its corners. Within 0.3 cm of a circle 10 m wide
def shape():
    """Rows of position, uv0, uv1, then triangles. First a sheet of two triangles, then a strip round the edge. The shader places both."""
    rows = [((x * 100, y * 100, 0), (x, y), (0, 0)) for x, y in ((-1, -1), (1, -1), (1, 1), (-1, 1))]; index = [(0, 2, 1), (0, 3, 2)]
    for i in range(SIDES + 1):
        q = i / SIDES * math.tau; rows += [((math.cos(q) * 100, math.sin(q) * 100, v * 100), (i / SIDES, 0), (1, v)) for v in (0, 1)]
        if i < SIDES: k = 4 + i * 2; index += [(k, k + 1, k + 2), (k + 1, k + 3, k + 2)]
    return rows, index
rows, index = shape(); V, V2, b = unreal.Vector, unreal.Vector2D, unreal.GeometryScriptSimpleMeshBuffers()
b.set_editor_property('vertices', [V(*r[0]) for r in rows]); b.set_editor_property('normals', [V(0, 0, 1) for r in rows])
b.set_editor_property('uv0', [V2(*r[1]) for r in rows]); b.set_editor_property('uv1', [V2(*r[2]) for r in rows]); b.set_editor_property('triangles', [unreal.IntVector(*t) for t in index])
dm = unreal.DynamicMesh(); unreal.GeometryScript_MeshEdits.append_buffers_to_mesh(dm, b, 0); opt = unreal.GeometryScriptCreateNewStaticMeshAssetOptions()
for k, v in dict(enable_collision=False, enable_recompute_normals=False, enable_recompute_tangents=False, enable_nanite=False).items(): opt.set_editor_property(k, v)
path = ROOT + '/SM_Tell'
if EAL.does_asset_exist(path): EAL.delete_asset(path)
unreal.GeometryScript_NewAssetUtils.create_new_static_mesh_asset_from_mesh(dm, path, opt); sm = unreal.load_asset(path); assert sm, 'the mesh was not created'
sm.set_editor_property('static_materials', [unreal.StaticMaterial(material_interface=M, material_slot_name='Tell')]); EAL.save_asset(path, False)
box = sm.get_bounding_box(); got = (box.min.x, box.min.y, box.min.z, box.max.x, box.max.y, box.max.z)
if any(abs(x - y) > .5 for x, y in zip(got, (-100, -100, 0, 100, 100, 100))): problems.append('bounds %s' % (got,))
for p in problems: unreal.log_warning('TELLS PROBLEM ' + p)
unreal.log('TELLS IMPORT COMPLETE: %d triangles, %d problems  (%.0fs)' % (len(index), len(problems), time.time() - T0))
