"""The Sower's shader text, shared by sower_import.py and sower_preview.py.

The surface is the training automaton's (training_import.py BODY, itself materials.ts from the web client). It is read from there
with the straw left out, this model's axes put in, and earth added where the Sower touches the field."""
import ast, os
_src = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'training_import.py'), encoding='utf-8').read()
BODY = next(n.value.value for n in ast.parse(_src).body if isinstance(n, ast.Assign) and getattr(n.targets[0], 'id', '') == 'BODY')
def _swap(a, b):
    global BODY
    assert BODY.count(a) == 1, 'training_import.py has changed near: ' + a[:60]; BODY = BODY.replace(a, b)
def _cut(a, b, put=''):
    global BODY
    i = BODY.index(a); j = BODY.index(b, i); BODY = BODY[:i] + put + BODY[j:]
_cut('  // Fibres wind around each coil', '};\nFWear Wear;'); _cut('if (rough > .97) {', 'n = normalize(n);')
_swap('float3 p = float3(-L.y, L.z, L.x) * .01, bn = normalize(float3(-N.y, N.z, N.x))', 'float3 p = float3(L.x, L.z, L.y) * .01, bn = normalize(float3(N.x, N.z, N.y))')
_swap('Nrm = float3(n.z, -n.x, n.y);', 'Nrm = float3(n.x, n.z, n.y);')
# Dried earth: splashed on the legs, packed on the hooves, scoured off the share points and worn edges.
_swap('float gwear = rub * (1 - coat)', 'float mud = smoothstep(.42, .7, S3.x * .95 + (broad.r - .5) * .9 + (fine.r - .5) * .35 - edge * .12) * .85;\nfloat gwear = rub * (1 - coat) * (1 - mud)')
_swap('n = normalize(n); Nrm', 'c = lerp(c, lerp(float3(.075, .052, .03), float3(.2, .15, .09), fine.r * .7 + broad.r * .3), mud); dull = max(dull, mud);\nn = normalize(n); Nrm')
# A lens that only shines amber stays amber in sunlight, so its glass reddens too.
_swap('raw, lit));', 'lerp(raw, float3(.62, .03, .01), warm * Anger * .85), lit));')
_swap('warm * Anger * .8) * glow * 4', 'warm * Anger * .97) * (1 - .6 * warm * Anger) * glow * 4')
GLOW = 1.1

# Seed thrown from under the drum. All of it happens here: S carries four random numbers for each grain. The object moves on
# at Speed while a grain is in the air, so the grain falls behind by as much. Returns the offset from the grain's own shape.
SEEDS = '''float life = .62, age = frac(T / life * .5 + S1.y + S0.x * .07) * 2 * life;
float on = step(0, S1.x) * step(S0.y, Sow) * step(age, life);
float3 v = float3(-60 - 70 * S0.x, (S1.x - .5) * 130, 20 * S0.y);
float3 at = float3(-62, (S1.x - .5) * 36, Drop) + v * age + float3(-Speed * age, 0, -490 * age * age);
float size = on * smoothstep(0, .06, age) * (1 - smoothstep(life - .1, life, age));
return S1.x < 0 ? float3(0, 0, 0) : float3(at * step(.001, size)) + L * (size * 1.8 - 1);'''
