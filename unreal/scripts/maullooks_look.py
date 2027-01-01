"""Checks and pictures of the Shock-Maul's looks without Unreal, from the exported files alone.

"C:/Program Files/Blender Foundation/Blender 5.3/5.3/python/bin/python.exe" scripts/maullooks_look.py [files] [fit] [head] [rear] [driven] [foot] [whole] [hold] [back] [quiver] [far]
  files  counts, box, joints, palette, grips, face and winding against the present maul and its budget
  fit    how near each look comes to her body, hair, clothes and quiver on both mounts, beside the present maul
  others pictures of all four qualities side by side, into assets/shockmaul/qa. Colours and light are those of the game's material.
"""
from maullooks_build import *
import implements_check as ic
PRESENT = K.MESH; FOUR = ('Common', 'Uncommon', 'Rare', 'Epic'); FACT = FACTS['Maul']
def load(look, lod=0): use(look == 'Uncommon'); return K.read('Common' if look == 'Uncommon' else look, lod)
def old(lod=0): K.MESH = PRESENT; return K.read('Maul', lod)
def part(look, lod, place, move, eye, charge=0., pulse=0., live=1.): use(look == 'Uncommon'); return K.drawable('Common' if look == 'Uncommon' else look, lod, place, move, 0., K.surface(charge, pulse, live, eye))

def files():
    ok = True; info = json.loads((OUT / 'mesh/shockmaul.json').read_text())['looks']; lo, _, hi = FACT['left']
    for look in LOOKS:
        for lod in range(3):
            V, F = load(look, lod); V0, F0 = old(lod); P, N = V[:, :3], V[:, 3:6]; fn = np.cross(P[F[:, 1]] - P[F[:, 0]], P[F[:, 2]] - P[F[:, 0]]); col = V[:, 8] * SLOTS; J = V[:, 12:]; a, R = P[:, 0], np.hypot(P[:, 1], P[:, 2]); box, was = (np.append(p.min(0), p.max(0)) for p in (P, V0[:, :3])); ram = J[:, 0] == RAM; face = P[ram & (P[:, 2] < -23.)]
            tests = dict(listed=len(F) == info[look]['levels'][lod]['triangles'], budget=len(F) <= len(F0), ends=max(abs(box[[0, 3]] - was[[0, 3]])) < .05, face=abs(box[2] - FACT['strike'][2]) < .05 and np.abs((face.min(0) + face.max(0))[:2] / 2 - (MAUL, 0)).max() < .1, inside=(box[:3] > was[:3] - .1).all() and (box[3:] < was[3:] + .1).all(), winding=(-(unit(fn) * N[F].mean(1)).sum(1) > 0).mean() > .99, normals=np.abs(np.linalg.norm(N, axis=1) - 1).max() < .01,
                palette=np.abs(col - np.floor(col) - .5).max() < .02 and col.max() < len(SURFACES), masks=V[:, 9:12].min() > -.001 and V[:, 9:12].max() < 1.001, joints=set(np.unique(J[:, 0])) == {0., 1.} and (J[F, 0] == J[F, 0][:, :1]).all() and set(np.unique(J[ram, 1])) == {1.}, fist=R[np.abs(a) < 7].max(initial=0) < 2.15, left=R[(a > lo + 9.) & (a < hi + 5.1)].max(initial=0) < 2.45)
            bad = [k for k, v in tests.items() if not v]; ok &= not bad; print('FAIL' if bad else 'ok  ', f'{look} level {lod}: {len(F)} triangles of {len(F0)} now, box {P.min(0).round(1).tolist()} to {P.max(0).round(1).tolist()}', bad or '')
    print('MAUL LOOKS FILES', 'OK' if ok else 'FAILED'); return ok
def fit():
    for way in ('clear', 'quiver'):
        for look in ('now', *LOOKS):
            V, F = old(1) if look == 'now' else load(look, 1); P = ic.thin(wk.sprinkle(V[:, :3], F, 1.)[0], 1.2); worst = {}
            for pose in ic.POSES:
                W, near = ic.around()[pose]; T = ic.hung(W, 'Maul', way); Q = P @ T[:3, :3].T + T[:3, 3]
                for k, B in near.items(): worst[k] = min(worst.get(k, 99), ic.gap(Q, B))
            print(f'{way:6} {look:7}', ', '.join(f'{k} {g:.1f}' for k, g in sorted(worst.items(), key=lambda x: x[1])), flush=True)

def pictures(kinds):
    def alone(look, aim, dist, az, el=8, move=0., size=(460, 400), lens=1.9, charge=0., pulse=0., lod=0): eye = ic.eye_at(aim, dist, az, el); return wk.picture([part(look, lod, ic.upright(), move, eye, charge, pulse)], eye, aim, lens, *size)
    def held(look, az, dist=330, lens=1.7, size=(460, 340), lod=0): W, T, _ = ic.stance('Maul'); aim = (-10, 0, 108); eye = ic.eye_at(aim, dist, az, 8); return wk.picture(ic.person(W, '00000') + [part(look, lod, T, 0., eye)], eye, aim, lens, *size)
    def back(look, az, way='clear', dist=300, lens=1.6, size=(460, 380), lod=0): W = ic.bones(ic.POSES['relaxed']); aim = (0, 8, 112); eye = ic.eye_at(aim, dist, az, 8); return wk.picture(ic.person(W, '00000', 'relaxed') + [part(look, lod, ic.hung(W, 'Maul', way), 0., eye, 0, 0, 0.)], eye, aim, lens, *size)
    head = (0, 0, 84); shots = dict(head=lambda: [[alone(k, head, 105, a, e) for k in FOUR] for a, e in ((35, 10), (90, 4))], rear=lambda: [[alone(k, head, 105, a, e) for k in FOUR] for a, e in ((150, 12), (200, 25))], driven=lambda: [[alone(k, head, 105, 60, 8, m, charge=c, pulse=p) for k in FOUR] for m, c, p in ((0., 0., 0.), (1.1, 1., .6))], foot=lambda: [[alone(k, (0, 0, -20), 80, 60) for k in FOUR]], whole=lambda: [[alone(k, (0, 0, 31), 300, 90, 4, size=(400, 560), lens=1.9) for k in FOUR]],
        hold=lambda: [[held(k, a) for k in FOUR] for a in (190, 28)], back=lambda: [[back(k, a) for k in FOUR] for a in (180, 215)], quiver=lambda: [[back(k, a, 'quiver') for k in FOUR] for a in (180, 140)], far=lambda: [[back(k, 190, 'clear', 900, 4.6, (300, 300), 1) for k in FOUR], [back(k, 190, 'clear', 1900, 9.6, (300, 300), 2) for k in FOUR]])
    for k in kinds: ic.sheet(OUT / 'qa' / f'{k}.png', shots[k]()); print(OUT / 'qa' / f'{k}.png', flush=True)

if __name__ == '__main__':
    a = sys.argv[1:]; (OUT / 'qa').mkdir(exist_ok=True); good = files() if 'files' in a else True
    if 'fit' in a: fit()
    pictures([k for k in a if k not in ('files', 'fit')]); sys.exit(not good)
