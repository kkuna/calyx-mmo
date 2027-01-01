# Imports the combat effects into /Game/Hunt/BattleFx: one texture, four materials, four meshes. Run inside the Unreal
# editor or its Python commandlet, with rendering allowed so the shaders compile now:  python scripts/local_runtime.py battlefx_import.py
# battlefx_ground_import.py, or -battlefxgroundonly on the editor's command line, rebuilds M_BattleFxGround alone, in place. Enough when only LIFT, CREST or GROUND changed.
# Re-run any time: it overwrites that folder only. No map is touched. Reads assets/battlefx (made by battlefx_build.py).
# scripts/battlefx_preview.py draws these same shader texts offline, and battlefx_check.py compiles them.
import array, json, os, re, time
import unreal
HERE = os.path.dirname(os.path.abspath(__file__)); ART = os.path.join(os.path.dirname(HERE), 'assets', 'battlefx'); ROOT = '/Game/Hunt/BattleFx'
EAL = unreal.EditorAssetLibrary; MEL = unreal.MaterialEditingLibrary; MP = unreal.MaterialProperty; ST = unreal.MaterialSamplerType
tools = unreal.AssetToolsHelpers.get_asset_tools(); T0 = time.time(); problems = []
GROUND_ONLY = globals().get('GROUND_ONLY', False) or '-battlefxgroundonly' in unreal.SystemLibrary.get_command_line().lower().replace('"', ' ').split()
MAN = json.load(open(os.path.join(ART, 'battlefx.json'))); BLOB = open(os.path.join(ART, 'battlefx.bin'), 'rb').read()

# ------------------------------------------------------------------ the noise: R clouds, G branching veins, B grain
if not GROUND_ONLY:
  task = unreal.AssetImportTask()
  for k, v in dict(filename=os.path.join(ART, 'T_BattleFxNoise.png'), destination_path=ROOT, destination_name='T_BattleFxNoise', automated=True, replace_existing=True, save=False, factory=unreal.TextureFactory()).items(): task.set_editor_property(k, v)
  tools.import_asset_tasks([task])
NOISE = unreal.load_asset(ROOT + '/T_BattleFxNoise'); assert NOISE, 'the noise texture did not import'
if not GROUND_ONLY: NOISE.set_editor_property('srgb', False); NOISE.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_VECTOR_DISPLACEMENTMAP); EAL.save_asset(ROOT + '/T_BattleFxNoise', False)

# ------------------------------------------------------------------ shaders
# What CalyxBattleFx.cpp sends once when an effect starts. The shaders work out the rest from the clock.
SENT = ('Birth', 'Life', 'Seed', 'Level', 'HueR', 'HueG', 'HueB', 'Kind', 'X0', 'X1', 'X2', 'X3')

# ---- the dome, and with Kind 1 the brief ward round whoever taunts. X0: 1, or less while several domes overlap.
# Light keeps to the petals, the foot and the silhouette. The middle stays clear, so the fight shows through it.
DOME = r'''float age = max(T - Birth, 0), left = Life - age, away = distance(P, Cam);
float3 Hue = float3(HueR, HueG, HueB), n = normalize(NW), eye = (Cam - P) / max(away, 1);
float z = L.z * .01, face = dot(n, eye), rim = pow(1 - abs(face), 3), ward = step(.5, Kind);
// Cells light up from the ground to the crown, and go out again from the crown down over the last 0.7 seconds.
float front = (1 - pow(1 - saturate(age / .45), 3)) * 1.3, at = lerp(B.x, 1, ward * .6) * .85 + A.y * .15;
float lit = smoothstep(0, .12, front - at), lead = lit * (1 - smoothstep(.05, .5, front - at)) * (1 - smoothstep(.35, .8, age));
float gone = 1 - saturate(left / .7), keep = smoothstep(0, .12, (1 - B.x) * .7 + A.y * .25 - gone * 1.15 + .13);
// A filament is never thinner than a pixel and a half, so it stays steady from across the valley.
float wide = .016 + .02 * B.y, soft = max(fwidth(A.x) * 1.5, .012), strand = 1 - smoothstep(wide, wide + soft, A.x), halo = exp(-A.x * 6);
float foot = 1 - smoothstep(0, .5, z), climb = pow(.5 + .5 * sin((z * 1.5 - age * .7) * 6.2831853), 10);
float web = strand * (B.y * (.34 + .34 * climb) + .035 + .13 * foot * step(.35, C.y) + .2 * rim) + halo * B.y * .05;
float film = .006 + .06 * rim + .012 * foot + step(.9, A.y) * .02 * (.5 + .5 * sin(age * 3 + A.y * 90));
float a = lerp(web + film * X0, strand * (.015 + .3 * rim) * step(.3, C.y) + .07 * rim * rim, ward) + lead * (.22 * halo + .5 * strand) * lerp(1, .3, ward);
// The far side is quieter than the near one. That is also the side seen from within.
a *= lit * keep * lerp(.45, 1, step(0, face)) * lerp(1, X0, .5) * smoothstep(lerp(70, 20, ward), lerp(260, 110, ward), away) * Level;
float3 c = lerp(Hue, float3(1, .95, .78), saturate(strand * B.y * .5 + lead * .3) * .7);
Cover = saturate(a * .5);
return c * a * Glow;'''

# ---- everything that lies on the ground. Kind 0: the dome's edge. 1: the taunt, running out. 2: the slam, tearing forward.
# S is distance over the reach, and the turn. X0: floor height, X1: 1 to follow the terrain, X2: reach in cm, X3: half angle.
# The crest physically rises, so it still reads through knee-high grass.
# Heights is the map CalyxBattleFx.cpp fills when the game starts. The corner and size in LIFT are the ones it uses.
CREST = r'''float age = max(T - Birth, 0), r = S.x, q = S.y * 6.2831853, u = saturate(age / Life), off = abs(q - 6.2831853 * step(3.1415927, q));
float front, crest, fade;
if (Kind < .5) { front = 1 - pow(1 - saturate(age / .3), 3); fade = saturate((Life - age) / .45); crest = smoothstep(front - .05, front - .005, r) * (1 - smoothstep(front + .002, front + .025, r)); }
else if (Kind < 1.5) { front = 1 - pow(1 - u, 2.2); fade = 1 - smoothstep(.62, 1, u); crest = smoothstep(front - .15, front, r) * (1 - smoothstep(front, front + .045, r)) * (1 - .45 * front); }
else { front = 1 - pow(1 - saturate(u * 3.6), 2); fade = 1 - smoothstep(.3, 1, u); crest = smoothstep(front - .2, front, r) * (1 - smoothstep(front, front + .05, r)) * (1 - smoothstep(X3 - .22, X3, off)) * (1 - smoothstep(.25, .5, u)); }
'''
LIFT = CREST + r'''float torn = Kind < 1.5 ? 1 : .3 + 1.1 * Tex.SampleLevel(TexSampler, float2(S.y * 5, Seed), 2).r;
float rise = Kind < .5 ? 22 : Kind < 1.5 ? 30 : 36, land = Heights.SampleLevel(HeightsSampler, (P.xy + float2(14000, 5600)) / float2(19600, 11200), 0).r;
return float3(0, 0, lerp(X0, land, X1) + 4 + crest * torn * rise * fade - P.z);'''
GROUND = CREST + r'''float3 Hue = float3(HueR, HueG, HueB), pale = float3(1, .93, .7), c = Hue;
float m = r * X2, a = 0, px = max(fwidth(r), .0001); float2 spot = float2(cos(q), sin(q)) * m;
float4 wide = Tex.Sample(TexSampler, spot / 420 + Seed), fine = Tex.Sample(TexSampler, spot / 150 + Seed * 3);
if (Kind < .5) {
  // One clean line exactly on the edge, a soft footing inside it, and short roots pointing to shelter.
  float line_ = smoothstep(front - .011 - px, front - .011, r) * (1 - smoothstep(front, front + px * 1.5, r)), inside = step(r, front);
  float root = abs(frac(S.y * 36) - .5) * 2, tooth = (1 - smoothstep(-.1, .1, root - (r - .93) / .05 * .34)) * step(.93, r) * inside;
  a = (line_ * .62 + inside * (pow(saturate((r - .76) / .24), 2) * (.02 + .12 * wide.r) + tooth * .16 * smoothstep(.95, 1, front)) + crest * (1 - smoothstep(.2, .6, age)) * .25) * fade;
  c = lerp(Hue, pale, saturate(line_ * .6 + tooth * .3)); Cover = .55; }
else if (Kind < 1.5) {
  // Chevrons trail the wave and point back at the one who called.
  float k = abs(frac(S.y * 28) - .5) * 2, lag = (front - r) * X2 / 100, point_ = lag - .6 - (1 - k) * .4, mark = smoothstep(0, .04, point_) * (1 - smoothstep(.1, .15, point_)) * smoothstep(.12, .3, r) * (1 - smoothstep(.5, .62, k));
  float trail = smoothstep(front - .3, front, r) * step(r, front + .04);
  a = (pow(crest, 4) * (.1 + .8 * smoothstep(.25, .8, fine.r)) + mark * .45 + trail * .2 * smoothstep(.4, .8, wide.r) * fine.r + .3 * smoothstep(.975, .985, r) * (1 - smoothstep(.998, 1.004, r)) * smoothstep(.5, .8, u)) * fade;
  c = lerp(Hue, pale, saturate(mark + pow(crest, 6) * .5) * .7); Cover = .4; }
else {
  // The ground splits ahead of the blow, brightest where it was struck last, and cools to nothing.
  float inside = 1 - smoothstep(X3 - .1, X3, off), seen = smoothstep(front + .01, front - .07, r) * smoothstep(.08, .2, r), heat = (1 - smoothstep(0, .75, front - r + u * .5));
  float crack = smoothstep(.25, .8, wide.g) + .55 * smoothstep(.45, .9, fine.g), side = (1 - smoothstep(.015, .06, abs(off - X3 + .06))) * .3;
  a = (seen * (crack * (.2 + .45 * heat) + side * smoothstep(.2, .5, r) * .7 + .01) + crest * crest * (.03 + .4 * smoothstep(.45, .8, fine.r))) * inside * fade;
  c = lerp(Hue, pale, saturate(crack * heat) * .55); Cover = .4; }
a *= Level * step(age, Life); Cover = saturate(a * Cover);
return c * a * Glow;'''

# ---- the tape behind an arrow, or along a lunge. Kind 0 plain, 1 fire, 2 frost, 3 tear, 4 volley, 5 lunge.
# X0: its length over the whole path, X1: half width in cm, X2: seconds to fade after landing, X3: how far the head leads the nock.
TAPE = r'''float age = max(T - Birth, 0), t = saturate(age / Life), head = min(1, t + X3 * (1 - t)), rest = saturate((age - Life) / X2), tail = max(0, head - X0); tail += (head - tail) * rest;
bool card = B.x > .5; float3 at = P - Flat + Run * (card ? head : lerp(tail, head, S.x)), way = normalize(Run), eye = normalize(Cam - at), side = cross(way, eye); float turned = length(side), away = distance(at, Cam); side /= max(turned, .001);
if (card) { float s = Kind > 4.5 ? 0 : max((Kind < .5 ? 2 : Kind < 3.5 ? 11 : 5) * (1 + 1.2 * rest), away * .0022); float3 right = normalize(cross(float3(0, 0, 1), eye) + float3(.0001, 0, 0)); return at + (right * S.x + cross(eye, right) * S.y) * s - P; }
// Seen from behind, as its archer sees it, the tape folds to a fine line and the card carries the shape.
float wide = Kind > 4.5 ? X1 * sin(S.x * 2.6 + .35) : max(X1 * smoothstep(0, .3, turned), away * .0013);
return at + side * S.y * wide - P;'''
STREAK = r'''float age = max(T - Birth, 0), rest = saturate((age - Life) / X2), u = S.x, v = S.y, core = 1 - abs(v), a = 0; float3 Hue = float3(HueR, HueG, HueB), c = Hue;
if (B.x > .5) {
  // The head: a flame's ball, a flake with six arms, a ringing hoop, a gold point.
  float d = length(S), q = atan2(v, S.x), ball = pow(saturate(1 - d), 2);
  a = Kind < .5 ? ball * .5 : Kind < 1.5 ? smoothstep(.1, .7, saturate(1 - d) * (.55 + .9 * Tex.Sample(TexSampler, S * .2 + age * 1.7).r)) * 1.3 : Kind < 2.5 ? ball * .8 + pow(abs(cos(q * 3)), 10) * saturate(1 - d) * .8 : Kind < 3.5 ? ball * .8 + (1 - smoothstep(.06, .16, abs(d - .62 - .2 * sin(age * 60)))) * .6 : ball * 1.4;
  c = lerp(Hue, float3(1, .96, .86), ball * .6); }
else if (Kind < .5) a = core * core * u * u * .55;
else if (Kind < 1.5) {
  // Tongues of flame that come apart as they fall behind.
  float n = Tex.Sample(TexSampler, float2(u * 1.1 + age * 2.6, v * .16 + Seed)).r * .65 + Tex.Sample(TexSampler, float2(u * 2.3 + age * 4.1, v * .3 + Seed)).b * .35;
  a = smoothstep(.12, .42, core * (.35 + .75 * u) + (n - .5) * 1.5 * (1.1 - u) - (1 - u) * .22) * smoothstep(0, .25, u); c = lerp(Hue * float3(.8, .45, .4), Hue * float3(1.1, 2.1, 3.2), saturate(core * u * 1.5 - .25)); }
else if (Kind < 2.5) {
  // Barbs of ice, each a clean wedge swept back from the shaft.
  float n = u * 13, k = frac(n), cell = frac(sin(floor(n) * 12.9898 + Seed * 40) * 43758.5453), barb = (1 - smoothstep(-.06, .04, abs(v) - (1 - k) * (.3 + .7 * cell))) * smoothstep(0, .5, u);
  a = barb * (.3 + .45 * step(0, v)) + (1 - smoothstep(.08, .2, abs(v))) * u; c = lerp(Hue, float3(.9, 1.05, 1.15), saturate((1 - smoothstep(.05, .25, abs(v))) + barb * step(0, v) * .3)); }
else if (Kind < 3.5) {
  // A tone made visible: two threads crossing, drawn tight towards the head.
  float y = sin(u * 30 - age * 70) * .72 * (1 - u * .75), w = .09 + fwidth(v); a = ((1 - smoothstep(w, w * 2.4, abs(v - y))) + (1 - smoothstep(w, w * 2.4, abs(v + y)))) * (.3 + .6 * u) * smoothstep(0, .3, u) + pow(core, 6) * u * .6; }
else if (Kind < 4.5) a = core * core * core * u * (.45 + .75 * smoothstep(.3, .5, frac(u * 5 - age * 6)));
else {
  // One white-hot thrust with the charge crawling along it.
  float arc = Tex.Sample(TexSampler, float2(u * .8 + Seed, v * .22 + age * .9)).g, n = Tex.Sample(TexSampler, float2(u * .5 - age * 1.5, v * .1 + Seed)).r;
  a = pow(core, 5) * 1.1 + arc * core * 1.2 + pow(core, 1.5) * .3 * smoothstep(.35, .75, n); a *= 1.7 * smoothstep(0, .45, u) * (1 - smoothstep(.95, 1, u)); c = lerp(Hue, float3(1, 1, .92), pow(core, 4) * .8); }
a *= (B.x > .5 ? 1 : .7) * (1 - rest) * (1 - rest) * Level; Cover = saturate(a * .3);
return c * a * Glow;'''

# ---- sparks. Kind 0 struck steel, 1 fire, 2 frost, 3 the tear's blast, 4 an arrow or volley, 5 the tear taking hold.
# R: three random numbers and the card's number. Card 0 is the flash, card 1 a hoop, the rest fly. X0: size, X1: 1 on a weak spot.
THROW = r'''float age = max(T - Birth, 0), u = saturate(age / Life); float3 mid = P - Flat, n = normalize(Up), eye = normalize(Cam - mid);
// x: speed, y: drag, z: pull down in cm/s2, w: cards in use
float4 k = Kind < .5 ? float4(520, 3, 700, 22) : Kind < 1.5 ? float4(330, 2.6, -130, 28) : Kind < 2.5 ? float4(330, 2.2, 620, 22) : Kind < 3.5 ? float4(760, 2.4, 420, 30) : Kind < 4.5 ? float4(300, 3, 500, 12) : float4(190, 4, 100, 12);
float2 size = Kind < .5 ? float2(13, 1.5) : Kind < 1.5 ? float2(9, 2.2) : Kind < 2.5 ? float2(9, 3.6) : Kind < 3.5 ? float2(15, 2.4) : float2(9, 1.3);
float id = R.w, big = X0 * (1 + .35 * X1); float3 right = normalize(cross(float3(0, 0, 1), eye) + float3(.0001, 0, 0)), above = cross(eye, right);
if (id > k.w - .5) return mid - P;
if (id < .5) { float s = (Kind < 1.5 ? 40 : Kind < 2.5 ? 34 : Kind < 3.5 ? 52 : 18) * big * (Kind > .5 && Kind < 1.5 ? .7 + .6 * u : 1 - .55 * u); return mid + eye * 12 + (right * S.x + above * S.y) * s - P; }
if (id < 1.5) { float s = (Kind > 2.5 && Kind < 3.5 ? 120 : X1 > .5 ? 52 : 0) * X0 * (1 - pow(1 - saturate(u * 1.5), 2.5)); return mid + eye * 8 + (right * S.x + above * S.y) * s - P; }
float h = R.x * 2 - 1, q = R.y * 6.2831853, w = sqrt(1 - h * h); float3 dir = normalize(float3(cos(q) * w, sin(q) * w, h) + n * 1.05);
float3 v0 = dir * k.x * (.3 + R.z) * big, pos = v0 * (1 - exp(-k.y * age)) / k.y - float3(0, 0, .5 * k.z * age * age), v = v0 * exp(-k.y * age) - float3(0, 0, k.z * age);
bool puff = Kind > .5 && Kind < 1.5 && id > 19.5; float away = distance(mid, Cam), shrink = 1 - u * u;
if (puff) { float s = (15 + 20 * u) * (.7 + .6 * R.z) * big; return mid + pos * .55 + (right * S.x + above * S.y) * s - P; }
float3 along = v - eye * dot(v, eye); float run = length(along); along = run > 1 ? along / run : above;
bool shard = Kind > 1.5 && Kind < 2.5; float long_ = size.x * (shard ? .7 + .8 * R.z : .35 + run / k.x * 1.6), thin = max(size.y * (.6 + .8 * R.x), away * .0011);
return mid + pos + (along * S.y * long_ + cross(eye, along) * S.x * thin) * shrink * big - P;'''
SPARK = r'''float age = max(T - Birth, 0), u = saturate(age / Life), id = R.w, d = length(S), a; float3 Hue = float3(HueR, HueG, HueB), hot = float3(1.05, 1, .88), gold = float3(1.35, .85, .25), c = Hue;
bool fire = Kind > .5 && Kind < 1.5, frost = Kind > 1.5 && Kind < 2.5, tear = Kind > 2.5 && Kind < 3.5;
if (id < .5) {
  // Struck steel flashes as a star, frost as a six-armed flake, fire as a ball. The shape says which, not only the colour.
  float q = atan2(S.y, S.x), arms = frost ? pow(abs(cos(q * 3)), 14) : pow(abs(cos(q * 2)), 26), ball = pow(saturate(1 - d), 2);
  a = .75 * (fire ? smoothstep(.15, .6, saturate(1 - d) * (.5 + Tex.Sample(TexSampler, S * .22 + Seed + age * .5).r)) : ball * .8 + arms * pow(saturate(1 - d), 1.5) * 1.1) * pow(1 - u, fire ? 1.6 : 2.4) * smoothstep(1, .55, u * 1.4); c = lerp(X1 > .5 ? gold : Hue, hot, saturate(ball * 1.3) * (fire ? .35 : .7)); }
else if (id < 1.5) { float w = .012 + fwidth(d) * 1.2, edge = 1 - smoothstep(w, w * 2, abs(d - .9)); a = (edge + (tear ? .6 * (1 - smoothstep(w * .7, w * 1.6, abs(d - .66))) + .2 * smoothstep(.3, .9, d) * step(d, .9) : 0)) * pow(1 - saturate(u * 1.5), 1.3); c = X1 > .5 && !tear ? gold : lerp(Hue, hot, edge * .15); a *= .6; }
else if (fire && id > 19.5) { a = smoothstep(.2, .7, saturate(1 - d) * (.55 + .9 * Tex.Sample(TexSampler, S * .2 + R.xy).r)) * (1 - u) * (1 - u) * .8; c = lerp(Hue * float3(1, 1.5, 1.5), Hue * float3(.45, .25, .2), u); }
else if (frost) { a = step(abs(S.x) + abs(S.y), 1) * (S.x > 0 ? .7 : .3) * (1 - u * u); c = lerp(Hue, hot, S.x > 0 ? .3 : 0); }
else { float taper = saturate(1 - abs(S.x) / max(.5 + .5 * S.y, .02)) * smoothstep(1, .8, S.y); a = taper * 1.1 * (1 - u) * (fire ? .6 + .4 * sin(age * 30 + R.x * 40) : 1); c = lerp(X1 > .5 && id > 12.5 ? gold : Hue, hot, .3 * (1 - u)); }
a *= Level * step(age, Life); Cover = saturate(a * (fire ? .7 : frost ? .45 : .2));
return c * a * Glow;'''

# ------------------------------------------------------------------ materials
F1, F3 = unreal.CustomMaterialOutputType.CMOT_FLOAT1, unreal.CustomMaterialOutputType.CMOT_FLOAT3
LOCAL, WORLD = unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_LOCAL, unreal.MaterialVectorCoordTransform.TRANSFORM_WORLD
class Graph:
    def __init__(s, name):
        s.name = name; s.path = ROOT + '/' + name; s.cache = {}
        if EAL.does_asset_exist(s.path): s.m = unreal.load_asset(s.path); MEL.delete_all_material_expressions(s.m)
        else: s.m = tools.create_asset(name, ROOT, unreal.Material, unreal.MaterialFactoryNew())
        for k, v in dict(two_sided=True, shading_model=unreal.MaterialShadingModel.MSM_UNLIT, blend_mode=unreal.BlendMode.BLEND_ALPHA_COMPOSITE, enable_responsive_aa=True).items(): s.m.set_editor_property(k, v)
    def E(s, cls, **props):
        e = MEL.create_material_expression(s.m, getattr(unreal, 'MaterialExpression' + cls), -400, 0)
        for k, v in props.items(): e.set_editor_property(k, v)
        return e
    def one(s, key, cls, **props):
        if key not in s.cache: s.cache[key] = s.E(cls, **props)
        return s.cache[key]
    def wire(s, a, pin, e, k):
        if not MEL.connect_material_expressions(a, pin, e, k): raise AssertionError((s.name, k, pin, [str(x) for x in MEL.get_material_expression_input_names(e)], [str(x) for x in MEL.get_material_expression_output_names(a)]))
    def source(s, k):
        """Everything a shader text may name."""
        if k in SENT: return s.one(k, 'ScalarParameter', parameter_name=k, default_value=1. if k in ('Life', 'Level', 'X0') else 0., use_custom_primitive_data=True, primitive_data_index=SENT.index(k))
        if k in ('T', 'P', 'Cam', 'L'): return s.one(k, {'T': 'Time', 'P': 'WorldPosition', 'Cam': 'CameraPositionWS', 'L': 'LocalPosition'}[k])
        if k == 'Glow': return s.one(k, 'ScalarParameter', parameter_name=k, default_value=2.4)
        if k == 'Tex': return s.one(k, 'TextureObject', texture=NOISE, sampler_type=ST.SAMPLERTYPE_LINEAR_COLOR)
        if k == 'Heights': return s.one(k, 'TextureObjectParameter', parameter_name=k, texture=NOISE, sampler_type=ST.SAMPLERTYPE_LINEAR_COLOR) # the real one comes from CalyxBattleFx.cpp
        if k in s.frames: # a direction in the mesh's own axes, turned into the world's
            if k not in s.cache:
                e = s.cache[k] = s.E('Transform', transform_source_type=LOCAL, transform_type=WORLD); s.wire(s.code(F3, s.frames[k]), '', e, '')
            return s.cache[k]
        return s.one(k, 'TextureCoordinate', coordinate_index={'S': 0, 'A': 0, 'B': 1, 'C': 2, 'R1': 1, 'R2': 2}[k])
    frames = {'NW': 'return L;', 'Flat': 'return L;', 'Run': 'return float3(100, 0, 0);', 'Up': 'return float3(0, 0, 1);'}
    def code(s, out, hlsl, extra=None):
        """One HLSL expression. It is given exactly the inputs its text mentions."""
        said = re.sub(r'//.*', '', hlsl); names = [k for k in (*SENT, 'Glow', 'T', 'P', 'Cam', 'L', *s.frames, 'S', 'A', 'B', 'C', 'R1', 'R2', 'Tex', 'Heights') if re.search(r'(?<![\w.])%s\b' % k, said)]
        e = s.E('Custom', output_type=out, code=hlsl, description=s.name); pins = []; more = []
        for k in names: c = unreal.CustomInput(); c.set_editor_property('input_name', k); pins.append(c)
        e.set_editor_property('inputs', pins)
        for k, kind in (extra or {}).items(): o = unreal.CustomOutput(); o.set_editor_property('output_name', k); o.set_editor_property('output_type', kind); more.append(o)
        if more: e.set_editor_property('additional_outputs', more)
        for k in names: s.wire(s.source(k), '', e, k)
        return e
    def out(s, prop, e, pin=''):
        if not MEL.connect_material_property(e, pin, prop): raise AssertionError((s.name, str(prop), pin))
    def done(s):
        for e in (MEL.recompile_material(s.m) or []): problems.append('%s: %s' % (s.name, e))
        EAL.save_asset(s.path, False); return s.m
CARD = 'float4 R = float4(R1, R2);\n'
def material(name, look, place=None):
    g = Graph(name); c = g.code(F3, look, dict(Cover=F1)); g.out(MP.MP_EMISSIVE_COLOR, c, 'return'); g.out(MP.MP_OPACITY, c, 'Cover')
    if place: g.out(MP.MP_WORLD_POSITION_OFFSET, g.code(F3, place))
    return g.done()
if GROUND_ONLY: # the mesh points at this material by name, so neither it nor anything else is written
    for n in ('/M_BattleFxGround', '/SM_BattleFxGround'): assert EAL.does_asset_exist(ROOT + n), 'nothing to update. Run the whole import first: ' + ROOT + n
    done = material('M_BattleFxGround', GROUND, LIFT); worn = unreal.load_asset(ROOT + '/SM_BattleFxGround').get_material(0); assert worn == done, 'the ground ring does not wear the material that was rebuilt'
    for p in problems: unreal.log_warning('BATTLEFX PROBLEM ' + p)
    unreal.log('BATTLEFX GROUND COMPLETE: 1 material, %d problems  (%.0fs)' % (len(problems), time.time() - T0))
else:
  MAT = dict(Dome=material('M_BattleFxDome', DOME), Ground=material('M_BattleFxGround', GROUND, LIFT), Streak=material('M_BattleFxStreak', STREAK, TAPE), Burst=material('M_BattleFxBurst', CARD + SPARK, CARD + THROW))

# ------------------------------------------------------------------ meshes
def mesh(name, info):
    V, V2, C, I = unreal.Vector, unreal.Vector2D, unreal.LinearColor, unreal.IntVector; n, o = info['vertices'], info['offset']
    a = array.array('f'); a.frombytes(BLOB[o:o + n * 64]); t = array.array('I'); t.frombytes(BLOB[o + n * 64:o + n * 64 + info['triangles'] * 12]); rows = [a[i:i + 16] for i in range(0, n * 16, 16)]; b = unreal.GeometryScriptSimpleMeshBuffers()
    b.set_editor_property('vertices', [V(*r[0:3]) for r in rows]); b.set_editor_property('normals', [V(*r[3:6]) for r in rows]); b.set_editor_property('vertex_colors', [C(*r[6:10]) for r in rows])
    for i in range(3): b.set_editor_property('uv%d' % i, [V2(*r[10 + i * 2:12 + i * 2]) for r in rows])
    b.set_editor_property('triangles', [I(*x) for x in zip(*[iter(t)] * 3)])
    dm = unreal.DynamicMesh(); unreal.GeometryScript_MeshEdits.append_buffers_to_mesh(dm, b, 0)
    opt = unreal.GeometryScriptCreateNewStaticMeshAssetOptions()
    for k, v in dict(enable_collision=False, enable_recompute_normals=False, enable_recompute_tangents=False, enable_nanite=False).items(): opt.set_editor_property(k, v)
    path = ROOT + '/SM_BattleFx' + name
    if EAL.does_asset_exist(path): EAL.delete_asset(path)
    unreal.GeometryScript_NewAssetUtils.create_new_static_mesh_asset_from_mesh(dm, path, opt)
    sm = unreal.load_asset(path); assert sm, 'mesh was not created: ' + name
    sm.set_editor_property('static_materials', [unreal.StaticMaterial(material_interface=MAT[name], material_slot_name='Fx')]); EAL.save_asset(path, False)
    box = sm.get_bounding_box(); got = (box.min.x, box.min.y, box.min.z, box.max.x, box.max.y, box.max.z)
    if any(abs(x - y) > .5 for x, y in zip(got, info['min'] + info['max'])): problems.append('%s: bounds %s, not %s' % (name, got, info['min'] + info['max']))
    return info['triangles']
if not GROUND_ONLY:
  total = sum(mesh(k, v) for k, v in MAN['parts'].items())
  for p in problems: unreal.log_warning('BATTLEFX PROBLEM ' + p)
  unreal.log('BATTLEFX IMPORT COMPLETE: %d meshes, %d triangles, %d problems  (%.0fs)' % (len(MAN['parts']), total, len(problems), time.time() - T0))
