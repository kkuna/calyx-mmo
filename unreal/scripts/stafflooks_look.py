"""Checks and pictures of the staff looks without Unreal, from the exported files alone.

"C:/Program Files/Blender Foundation/Blender 5.3/5.3/python/bin/python.exe" scripts/stafflooks_look.py PulseStaff [files] [fit] [head] [whole] [hold] [back] [foot]
  files  counts, box, joints, palette, grips and winding against the present staff and its budget
  fit    how near each look comes to her body, hair, clothes and quiver on the back, beside the present staff
  others pictures of all four qualities side by side, into assets/<staff>/qa. Colours and light are those of the game's material.
"""
from stafflooks_kit import *
import implements_check as ic
PRESENT = K.MESH; FOUR = ('Common', 'Uncommon', 'Rare', 'Epic')
def load(staff, look, lod=0): use(staff, look == 'Uncommon'); return K.read('Common' if look == 'Uncommon' else look, lod)
def old(staff, lod=0): K.MESH = PRESENT; return K.read(PLAIN[staff], lod)
def part(staff, look, lod, place, move, eye, charge=.0, pulse=0., live=1.):
    use(staff, look == 'Uncommon'); return K.drawable('Common' if look == 'Uncommon' else look, lod, place, move, FACTS[PLAIN[staff]]['pivot'], K.surface(charge, pulse, live, eye))

def files(staff):
    ok = True; fact = FACTS[PLAIN[staff]]; joint = dict(PulseStaff={0., 2.}, MenderStaff={0., 3.})[staff]; info = json.loads((art(staff) / 'mesh' / f'{FOLDER[staff]}.json').read_text())['looks']
    for look in LOOKS:
        for lod in range(3):
            V, F = load(staff, look, lod); V0, F0 = old(staff, lod); P, N = V[:, :3], V[:, 3:6]; fn = np.cross(P[F[:, 1]] - P[F[:, 0]], P[F[:, 2]] - P[F[:, 0]]); col = V[:, 8] * SLOTS; J_ = V[:, 12:]; a, R = P[:, 0], np.hypot(P[:, 1], P[:, 2]); lo, _, hi = fact['left']; off = lambda k: max(abs(getattr(P[:, 0], k)() - getattr(V0[:, 0], k)()), 0)
            tests = dict(listed=len(F) == info[look]['levels'][lod]['triangles'], budget=len(F) <= len(F0), foot=off('min') < .1, tip=off('max') < .35, winding=(-(unit(fn) * N[F].mean(1)).sum(1) > 0).mean() > .99, normals=np.abs(np.linalg.norm(N, axis=1) - 1).max() < .01, palette=np.abs(col - np.floor(col) - .5).max() < .02 and col.max() < len(SURFACES), masks=V[:, 9:12].min() > -.001 and V[:, 9:12].max() < 1.001, joints=set(np.unique(J_[:, 0])) == joint and (J_[F, 0] == J_[F, 0][:, :1]).all(), fist=R[np.abs(a) < 7].max() < 2.1, left=R[(a > lo - 3.5) & (a < hi + 3.5)].max() < 2.45)
            bad = [k for k, v in tests.items() if not v]; ok &= not bad; print('FAIL' if bad else 'ok  ', f'{staff} {look} level {lod}: {len(F)} triangles of {len(F0)} now, box {P.min(0).round(1).tolist()} to {P.max(0).round(1).tolist()}', bad or '')
    print('STAFF LOOKS FILES', 'OK' if ok else 'FAILED'); return ok
def fit(staff):
    plain = PLAIN[staff]; rows = {}
    for look in ('now', *LOOKS):
        V, F = old(staff, 1) if look == 'now' else load(staff, look, 1); P, _ = moved(V[:, :3], V[:, 3:6], V[:, 12:], 0., FACTS[plain]['pivot']); P = ic.thin(wk.sprinkle(P, F, 1.)[0], 1.2); worst = {}
        for pose in ic.POSES:
            W, near = ic.around()[pose]; T = ic.hung(W, plain, 'quiver'); Q = P @ T[:3, :3].T + T[:3, 3]
            for k, B in near.items(): worst[k] = min(worst.get(k, 99), ic.gap(Q, B))
        print(f'{look:7}', ', '.join(f'{k} {g:.1f}' for k, g in sorted(worst.items(), key=lambda x: x[1])), flush=True)

def pictures(staff, kinds):
    plain = PLAIN[staff]; centre = dict(PulseStaff=75, MenderStaff=64)[staff]; rest = 1. if staff == 'MenderStaff' else 0.; out = art(staff) / 'qa'
    def alone(look, aim, dist, az, el=8, move=rest, size=(420, 360), lens=1.9, charge=0., pulse=0., lod=0): eye = ic.eye_at(aim, dist, az, el); return wk.picture([part(staff, look, lod, ic.upright(), move, eye, charge, pulse)], eye, aim, lens, *size)
    def held(look, az, dist=330, lens=1.7, size=(460, 340), lod=0): W, T, _ = ic.stance(plain); aim = (-10, 0, 108); eye = ic.eye_at(aim, dist, az, 8); return wk.picture(ic.person(W, '00000') + [part(staff, look, lod, T, rest, eye)], eye, aim, lens, *size)
    def back(look, az, dist=300, lens=1.6, size=(460, 360), lod=0): W = ic.bones(ic.POSES['relaxed']); aim = (0, 8, 105); eye = ic.eye_at(aim, dist, az, 8); return wk.picture(ic.person(W, '00000', 'relaxed') + [part(staff, look, lod, ic.hung(W, plain, 'clear'), 0., eye, 0, 0, 0.)], eye, aim, lens, *size)
    shots = dict(head=lambda: [[alone(k, (0, 0, centre), 100, a, e) for k in FOUR] for a, e in ((28, 8), (80, 8))], moving=lambda: [[alone(k, (0, 0, centre), 100, 28, 8, m, charge=c) for k in FOUR] for m, c in ((0., 0.), (.5, 1.))], foot=lambda: [[alone(k, (0, 0, -60), 80, 28) for k in FOUR]], whole=lambda: [[alone(k, (0, 0, 8), 260, a, 4, size=(620, 240), lens=1.28) for a in (0, 62) for k in FOUR]],
        hold=lambda: [[held(k, 190) for k in FOUR], [held(k, 28) for k in FOUR]], back=lambda: [[back(k, 180) for k in FOUR]], far=lambda: [[back(k, 190, 900, 4.6, (300, 300), 1) for k in FOUR], [back(k, 190, 1900, 9.6, (300, 300), 2) for k in FOUR]])
    for k in kinds: ic.sheet(out / f'{k}.png', shots[k]()); print(out / f'{k}.png', flush=True)

if __name__ == '__main__':
    staff, *a = sys.argv[1:]; good = files(staff) if 'files' in a else True
    if 'fit' in a: fit(staff)
    pictures(staff, [k for k in a if k not in ('files', 'fit')]); sys.exit(not good)
