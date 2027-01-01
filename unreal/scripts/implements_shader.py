"""The HLSL of M_Implements, shared by implements_import.py, which puts it in Unreal, and implements_check.py, which runs it against the preview.

One plain statement to a line, no branches, so the checker can read it as arithmetic.
T P K B are the palette's four rows, D and S the armory's detail and slope sheets, C the craft sheet. W is baked shade and wear, L is (surface, fill),
J is (joint, amount). Charge, Pulse, Live and Move come from USeekerImplementsComponent."""
PIVOT = 62.  # the fan's hinge line, along the shaft
RUB = 'return min(saturate(W.y) * B.r * (.35 + D.g) * 1.25, 1);'
GREEN = 'return B.g * (1 - R) * clamp((D.a * .7 + (1 - W.x) * .8 - .66) * 2, 0, .55);'
COLOUR = '''float fill = saturate(L.y);
float glaze = T.a;
float twist = .5 + .5 * sin(6.2831853 * (U.x * 20 + U.y * 24));
float3 c = T.rgb * T.rgb;
c *= 1 + K.r * (lerp(.62, 1.2, D.r) - 1);
c *= 1 + K.g * (lerp(.74, 1.2, D.g) - 1);
c *= 1 + K.b * (lerp(.5, 1.24, D.b) - 1);
c *= 1 + B.b * (lerp(.5, 1.25, twist) - 1);
c *= 1 + K.a * (lerp(.42, 1.5, C.a) - 1);
c *= 1 + (.4 * D.a - .2) * (1 - .7 * glaze) - .5 * glaze * C.b * (1.25 - .6 * W.x);
c *= 1 - .72 * fill * step(.01, glaze);
float heat = fill * B.a;
float3 burnt = lerp(float3(1, 1, 1), float3(.95, .72, .42), saturate(heat / .3));
burnt = lerp(burnt, float3(.55, .32, .34), saturate((heat - .3) / .25));
burnt = lerp(burnt, float3(.27, .28, .55), saturate((heat - .55) / .23));
burnt = lerp(burnt, float3(.34, .46, .66), saturate((heat - .78) / .22));
float top = max(max(c.r, max(c.g, c.b)), .02);
float3 raw = c / top * lerp(top, .82, .55);
c = lerp(c * burnt, raw, R);
c = lerp(c, float3(.05, .15, .125), G);
c *= lerp(1, .16, step(.01, P.b));
return saturate(c * (.35 + .65 * W.x));'''
METAL = 'return saturate(P.r * (1 - G));'
ROUGH = 'return clamp(P.g - .12 * R + .3 * G + (.5 - D.g) * K.g * .26 + (.5 - D.b) * K.b * .2 + .25 * T.a * C.b, .08, 1);'
GLOW = '''float fill = saturate(L.y);
float on = lerp(.4, 1, Live);
float wave = (fill - (1 - Pulse) * 1.25) / .11;
float run = max(smoothstep(fill - .035, fill + .015, Charge * 1.04), .12) + 1.6 * exp(-wave * wave) * saturate(Pulse * 4);
float lit = lerp(run, .5 + .6 * Charge + Pulse, 1 - step(.01, fill)) * on;
float hot = pow(saturate(fill * B.a * (.45 + .5 * Charge + .3 * Pulse) * on), 3);
float face = pow(saturate(abs(dot(normalize(N), V))), 2);
float3 own = T.rgb * T.rgb;
own = lerp(own * own * .55, own * 1.15, face);
return (own * P.b * lit + float3(1, .28, .05) * hot * .25) * Glow;'''
BUMP = '''float x = (S.r - .5) * 2.4 * K.r + (S.g - .5) * .5 * K.g + (S.a - .5) * K.b + (C.r - .5) * .42 * P.a;
float y = (.5 - S.b) * .5 * K.g - (S.a - .5) * K.b + (C.g - .5) * .42 * P.a;
return normalize(float3(x, y, 1));'''
_JOINT = '''float spin = step(1.5, J.x) * step(J.x, 2.5);
float fan = step(2.5, J.x);
float turn = J.y * (spin * Move * 6.2831853 + fan * (Move - 1));
float s = sin(turn);
float c = cos(turn);
'''
MOVE = _JOINT + f'''float3 p = A - float3({PIVOT} * fan, 0, 0);
float3 q = float3(p.x, p.y * c - p.z * s, p.y * s + p.z * c) * spin + float3(p.x * c - p.y * s, p.x * s + p.y * c, p.z) * fan + p * (1 - spin - fan);
return q - p + float3(0, 0, J.y * Move * step(.5, J.x) * step(J.x, 1.5));'''
TURN = _JOINT + 'return float3(A.x, A.y * c - A.z * s, A.y * s + A.z * c) * spin + float3(A.x * c - A.y * s, A.x * s + A.y * c, A.z) * fan + A * (1 - spin - fan);'
# Each piece of code: width returned, and the width of every input.
CODES = dict(RUB=(1, dict(W=2, B=4, D=4)), GREEN=(1, dict(B=4, R=1, W=2, D=4)), COLOUR=(3, dict(T=4, P=4, K=4, B=4, D=4, C=4, W=2, L=2, U=2, R=1, G=1)), METAL=(1, dict(P=4, G=1)), ROUGH=(1, dict(T=4, P=4, K=4, D=4, C=4, R=1, G=1)),
    GLOW=(3, dict(T=4, P=4, B=4, L=2, N=3, V=3, Charge=1, Pulse=1, Live=1, Glow=1)), BUMP=(3, dict(P=4, K=4, S=4, C=4)), MOVE=(3, dict(A=3, J=2, Move=1)), TURN=(3, dict(A=3, J=2, Move=1)))
SLOTS = ('Charge', 'Pulse', 'Live', 'Move', 'MovePrev')  # custom primitive data, in order
