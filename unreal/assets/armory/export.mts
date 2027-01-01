/**
 * Writes the kinetic shield and the arrow quiver, part by part, for scripts/armory_build.py. From the repository's root:
 *   node --import tsx unreal/assets/armory/export.mts
 * The shield's plates come from the browser game's own buildShield, caught by a recorder. Its hand bar and strap stay behind: this Seeker
 * carries it on a forearm bracket. New here: conduits that fill as blows are caught, a worked back, and a quiver cut to the one she wears.
 * Every part is written in the frame of the piece that moves it, in metres: +X across, +Y up, +Z away from the wearer.
 */
import { writeFileSync } from 'node:fs';
import { buildShield } from '../../../apps/client/src/entities/seeker/shield.ts';
import { TAU, buckle, serving, stud } from '../../../apps/client/src/entities/seeker/body.ts';
import { KIND, boss, clamp, mix, ngon, place, shell, smooth, stitches, strand, surface, sweep, tube } from '../../../apps/client/src/entities/seeker/geometry.ts';
import type { Part, V3 } from '../../../apps/client/src/entities/seeker/geometry.ts';
import { M as BASE } from '../../../apps/client/src/entities/seeker/palette.ts';
import { B, BOW_TILT, LEAF, LEAF_DEPTH, SHIELD_AT, SHIELD_HINGE as H, bowPoint } from '../../../apps/client/src/entities/seeker/skeleton.ts';

/** `conduit` is dark glass until charge reaches it. Its light belongs to the material, not the palette. */
const M = { ...BASE, conduit: surface(0x2fe0cf, KIND.plain, 0.28, 0, 1), void: surface(0x15100c, KIND.leather, 0.95) };
type Name = keyof typeof M;
const names = Object.keys(M) as Name[];
const same = new Map<unknown, number>(names.map((n, i) => [M[n], i]));
const round = (v: number): number => Math.round(v * 1e6) / 1e6;
/** When each point of a conduit lights, 0 to 1 of a full charge. */
type Fill = (p: V3) => number;
interface Out { piece: string; pos: number[]; tri: number[]; uv: number[]; mat: number[]; crease: number; fill: number[]; fine: boolean }
const out: Out[] = [];
function put(piece: string, part: Part, crease: number, fill: Fill = () => 0, fine = true): void {
  const at: number[] = [];
  for (let i = 0; i < part.pos.length; i += 3) at.push(round(clamp(fill([part.pos[i]!, part.pos[i + 1]!, part.pos[i + 2]!]), 0, 1)));
  out.push({ piece, pos: part.pos.map(round), tri: part.tri, uv: part.uv.map(round), mat: part.mat.map((m) => { const k = same.get(m); if (k === undefined) throw new Error('surface without a name'); return k; }), crease, fill: at, fine });
}

/* ------------------------------------------------------------------ the shield's own plates */
/** Hinges, measured from the middle plate's centre. Folded is the modelled pose. */
const pivot = (side: number, outer: boolean): V3 => [side * (outer ? H - LEAF : H), 0, -LEAF_DEPTH[outer ? 1 : 0] - (side < 0 ? 0.0025 : 0)];
const leaves = [['LeafR', B.leafR, 1, false], ['LeafL', B.leafL, -1, false], ['TipR', B.leafTipR, 1, true], ['TipL', B.leafTipL, -1, true]] as const;
const middle = bowPoint(...SHIELD_AT), c = Math.cos(-BOW_TILT), s = Math.sin(-BOW_TILT);
buildShield({
  occlusionShift: 0,
  add(part: Part, skin: unknown, crease = 40) {
    if (typeof skin !== 'number') return this; // bar and strap
    const leaf = leaves.find((l) => l[1] === skin), from: V3 = leaf ? pivot(leaf[2], leaf[3]) : [0, 0, 0], pos: number[] = [];
    let depth = 0;
    for (let i = 0; i < part.pos.length; i += 3) {
      const x = part.pos[i]! - middle[0], y = part.pos[i + 1]! - middle[1], z = part.pos[i + 2]! - middle[2];
      depth += z / (part.pos.length / 3);
      pos.push(x * c - y * s - from[0], x * s + y * c - from[1], z - from[2]);
    }
    if (!leaf && depth < -0.02) return this; // the strap's buckle
    put(leaf ? leaf[0] : 'Plate', { ...part, pos }, crease, undefined, part.tri.length > 90);
    return this;
  },
} as never);

/* ------------------------------------------------------------------ conduits and the worked back */
const half = (x: number): number => 0.238 - 0.62 * x * x - 9.5 * Math.max(0, x - 0.1) ** 3; // shield.ts
const bow = (x: number, y: number): number => 0.012 - 1.9 * x * x - 0.16 * y * y;
const hoop = (r: number, z: number, n = 24): V3[] => Array.from({ length: n + 1 }, (_, i): V3 => [Math.sin((i / n) * TAU) * r, -Math.cos((i / n) * TAU) * r, z]);
/** Round the lens from the bottom, the first third of a charge. */
const dial: Fill = ([x, y]) => 0.02 + 0.3 * ((Math.atan2(x, -y) / TAU + 1) % 1);
put('Plate', strand(hoop(0.0372, 0.0286), 6, 32, 0.0021, M.conduit), 60, dial, false);
put('Plate', place(boss(ngon(12, 0.0315), 0.02, 0.2, M.brass, M.steelDark), { at: [0, 0, 0.0115], rot: [0, Math.PI, 0] }), 30, undefined, false);
put('Plate', strand(hoop(0.0375, 0.0078), 6, 32, 0.0023, M.conduit), 60, dial, false);
put('Plate', strand(hoop(0.0425, 0.0078), 6, 32, 0.0026, M.brass), 60, undefined, false);
for (const e of [-1, 1]) {
  // Two sprung brass stays behind, riveted to the plate and bound in the middle.
  put('Plate', sweep([[0, 0, e * 0.03, bow(0, 0.03) - 0.002, 0.011, 0.0028], [0.5, 0, e * 0.12, bow(0, 0.12) - 0.0045, 0.0085, 0.0028], [1, 0, e * 0.213, bow(0, 0.213) - 0.001, 0.006, 0.0022]], 8, 6, [1, 0, 0], M.brass, 3), 40);
  put('Plate', serving([[0, e * 0.112, bow(0, 0.12) - 0.0045], [0, e * 0.135, bow(0, 0.13) - 0.0045]], 7, 0.0098, 0.0042, M.oxbloodHide, [1, 0, 0]), 50, undefined, false);
  for (const y of [0.07, 0.19]) put('Plate', place(stud(0.0048, M.steelDark), { at: [0, e * y, bow(0, y) - 0.004], rot: [0, Math.PI, 0] }), 25, undefined, false);
  for (const x of [-0.05, 0.05]) put('Plate', stitches((t) => [x, e * mix(0.05, 0.19, t), bow(x, mix(0.05, 0.19, t)) - 0.0004], () => [0, 0, -1], 10, M.sinew), 40, undefined, false);
}
for (const [piece, , side, outer] of leaves) {
  const width = outer ? 0.098 : LEAF, from = outer ? H + LEAF * 0.96 : H;
  const skin = (lift: number, u: number, v: number): V3 => {
    const x = u * width, y = v * (half(from + x) - 0.004);
    return [side * x, y, 0.0035 * Math.sin((x / width) * Math.PI) - 0.16 * y * y + lift];
  };
  // A folded inner leaf lies face down, so it is modelled turned over.
  const add = (p: Part, crease: number, fill?: Fill, fine = false): void => put(piece, outer ? p : place(p, { rot: [0, Math.PI, 0] }), crease, fill, fine);
  const along = (v: number, lift: number, a: number, b: number): V3[] => Array.from({ length: 6 }, (_, i) => skin(lift, mix(a, b, i / 5), v));
  for (const v of outer ? [-0.31, 0.31] : [0]) {
    const [a, b] = outer ? [0.1, 0.84] : [0.17, 0.9], start = outer ? 0.68 : 0.34, span = outer ? 0.3 : 0.32;
    const fill: Fill = ([x]) => start + span * clamp((Math.abs(x) / width - a) / (b - a), 0, 1);
    for (const lift of [0.005, -0.0006]) {
      add(strand(along(v, lift, a - 0.025, b + 0.025), 6, 8, () => [0.0058, 0.0016], M.steelDark, [0, 1, 0]), 40);
      add(strand(along(v, lift + (lift > 0 ? 0.0012 : -0.0012), a, b), 6, 10, () => [0.0028, 0.0017], M.conduit, [0, 1, 0]), 60, fill);
    }
    add(place(stud(0.0052), { at: skin(0.0045, b + 0.03, v) }), 25);
  }
  for (const v of outer ? [-0.62, 0, 0.62] : [-0.52, 0.52]) add(strand(along(v, -0.0008, 0.1, 0.9), 6, 5, () => [0.0046, 0.0021], outer ? M.brass : M.boneShade, [0, 1, 0]), 45);
}

/* ------------------------------------------------------------------ the quiver */
/** SM_Quiver's outline in metres: how far it stands out behind her. It is four fifths as wide. Nothing under her enamel trim may pass it. */
const girth = (y: number): number => {
  const k = [[-0.24, 0.035], [-0.23, 0.048], [0, 0.056], [0.2, 0.062], [0.22, 0.06]] as const;
  for (let i = 1; i < k.length; i++) if (y <= k[i]![0]) return mix(k[i - 1]![1], k[i]![1], clamp((y - k[i - 1]![0]) / (k[i]![0] - k[i - 1]![0]), 0, 1));
  return 0.06;
};
/** Angle 0 points away from her back. */
const onCase = (a: number, y: number, lift: number): V3 => [Math.sin(a) * (girth(y) * 0.8 + lift), y, Math.cos(a) * (girth(y) + lift)];
const Q = (p: Part, crease: number, fine = false): void => put('Quiver', p, crease, undefined, fine);
// One turned skin: up the outside, over a rolled lip and down inside to a dark floor.
const wall: ReadonlyArray<readonly [y: number, lift: number]> = [[-0.24, -0.004], [-0.232, -0.001], [-0.16, -0.0008], [-0.06, -0.0008], [0.06, -0.0008], [0.15, -0.0006], [0.212, 0.0004], [0.2255, 0.003], [0.2295, 0.0005], [0.226, -0.0045], [0.19, -0.0075], [0.13, -0.009]];
Q(tube(22, wall.length - 1, (v, t) => { const [y, lift] = wall[Math.round(v * (wall.length - 1))]!; return onCase(t, y, lift); }, (_i, j) => (j > 8 ? M.void : j > 5 ? M.leatherLight : M.leather)), 52, true);
const ring = (y: number, lift: number, r: number, mat: (typeof M)[Name], from = 0, to = TAU, dip = 0): void => {
  const n = 24, path = Array.from({ length: n + 1 }, (_, i): V3 => { const a = mix(from, to, i / n); return onCase(a, y - dip * Math.max(0, Math.cos(a)), lift); });
  Q(strand(path, 6, 30, r, mat), 60);
};
const wrap = (top: number, height: number, lift: number, face: (typeof M)[Name], edge: (typeof M)[Name], from = 0, to = TAU, dip = 0): void => {
  const whole = to - from > 6.2;
  Q(shell(whole ? 22 : 14, 4, (u, v) => { const a = mix(from, to, u); return onCase(a, top - v * height - dip * Math.max(0, Math.cos(a)) * v, lift); },
    { thickness: 0.0026, closedU: whole, lean: true, face, edge, edgeU: 0.04, edgeV: 0.13, bead: 1.5, centre: [0, top - height / 2, 0] }), 42, true);
};
// Mouth: a folded hide collar laced in sinew, bone lozenges, a brass lip.
wrap(0.212, 0.056, 0.001, M.oxbloodHide, M.ochreDull, 0, TAU, 0.006);
ring(0.2205, 0.0042, 0.0026, M.brass);
ring(0.1505, 0.0028, 0.0018, M.copper, 0, TAU, 0.006);
for (let k = 0; k < 9; k++) {
  const a = (k - 4) * 0.36, p = onCase(a, 0.182 - 0.003 * Math.max(0, Math.cos(a)), 0.0042);
  Q(place(boss([[0, 0.0125], [0.0062, 0], [0, -0.0125], [-0.0062, 0]], 0.0032, 0.4, k % 2 ? M.verdigris : M.bone), { at: p, rot: [0, Math.atan2(Math.sin(a) * 1.25, Math.cos(a)), 0] }), 28);
}
// Foot: an enamel cup cut from machine shell, brass bound, with a tooth for a spike.
wrap(-0.166, 0.06, 0.0008, M.verdigris, M.brass);
for (let k = 0; k < 8; k++) { const a = (k / 8) * TAU + 0.39; Q(place(stud(0.0034), { at: onCase(a, -0.196, 0.0034), rot: [0, Math.atan2(Math.sin(a) * 1.25, Math.cos(a)), 0] }), 25); }
Q(sweep([[0, 0, -0.234, 0, 0.026, 0.031], [0.3, 0, -0.243, 0, 0.021, 0.024], [0.55, 0, -0.25, 0, 0.0095, 0.0105], [1, 0, -0.279, 0.003, 0.0015, 0.0015]], 10, 8, [1, 0, 0], (_i, j) => (j < 4 ? M.brass : M.bone), 2), 40);
// Harness: straps show only past the edges of the enamel, on her side.
for (const y of [0.098, -0.108]) {
  wrap(y + 0.011, 0.022, 0.0012, M.leatherDark, M.leatherLight, 1.22, TAU - 1.22);
  for (const e of [1, -1]) {
    const a = e * 1.5, turn = Math.atan2(Math.sin(a) * 1.25, Math.cos(a));
    for (const p of buckle(0.02, 0.026)) Q(place(p, { at: onCase(a, y, 0.0036), rot: [0, turn, 0] }), 40);
  }
}
for (const e of [1, -1]) Q(strand([onCase(e * 1.34, 0.145, 0.003), onCase(e * 1.3, 0.05, 0.0032), onCase(e * 1.3, -0.05, 0.0032), onCase(e * 1.34, -0.158, 0.003)], 6, 16, 0.0022, M.ochreCord), 60);
// Arrows: every fletching barred its own way, bound at both ends, each leaning a little apart.
const arrows = [[-0.021, 0.026, 0.348], [0.001, 0.034, 0.376], [0.022, 0.022, 0.357], [-0.027, -0.002, 0.369], [0.004, 0.005, 0.338], [0.027, -0.006, 0.38], [-0.008, -0.027, 0.36]] as const;
arrows.forEach(([x, z, top], k) => {
  const lean = (y: number): number => 1 + 0.2 * smooth(0.13, 0.4, y), ax = (y: number): number => x * lean(y), az = (y: number): number => z * lean(y);
  const rod = (y0: number, y1: number, r0: number, r1: number, mat: (typeof M)[Name], rows = 1, sides = 6): void => Q(sweep([[0, ax(y0), y0, az(y0), r0, r0], [1, ax(y1), y1, az(y1), r1, r1]], sides, rows, [1, 0, 0], mat), 65);
  rod(0.128, top, 0.0036, 0.0036, M.woodLight, 2);
  rod(top - 0.002, top + 0.008, 0.0049, 0.0046, k % 3 === 1 ? M.oxblood : M.bone);
  // The nock's cleft.
  for (const e of [1, -1]) { const a = k * 0.8 + 0.5; Q(strand([[ax(top) + Math.cos(a) * 0.0028 * e, top + 0.006, az(top) + Math.sin(a) * 0.0028 * e], [ax(top) + Math.cos(a) * 0.0036 * e, top + 0.015, az(top) + Math.sin(a) * 0.0036 * e]], 5, 1, (v) => [0.0021 * (1 - 0.3 * v), 0.0021 * (1 - 0.3 * v)], k % 3 === 1 ? M.oxblood : M.bone), 45); }
  for (const y of [top - 0.014, top - 0.116]) Q(serving([[ax(y), y, az(y)], [ax(y - 0.011), y - 0.011, az(y - 0.011)]], 4, 0.0047, 0.0047, M.ochreCord, [1, 0, 0]), 60);
  for (let f = 0; f < 3; f++) {
    const a = f * (TAU / 3) + k * 0.8 + 0.5;
    Q(shell(7, 2, (u, v) => {
      const y = top - 0.024 - u * 0.088 + v * 0.016 * (1 - u), r = 0.003 + v * 0.0195 * Math.sin(Math.min(1, u * 1.25 + 0.3) * Math.PI * 0.62) * (1 - 0.13 * ((u * 7 + k) % 2)) * (u > 0.99 ? 0.35 : 1);
      const twist = a + u * 0.16; // a slight helix, so they spin
      return [ax(y) + Math.cos(twist) * r, y, az(y) + Math.sin(twist) * r];
    }, { thickness: 0.0011, face: (i) => (f === 0 ? M.oxblood : (i + k) % 3 === 1 ? M.woolDark : M.bone) }), 30);
  }
});

const data = {
  surfaces: names.map((n) => ({ name: n, ...M[n] })), parts: out,
  hinges: Object.fromEntries(leaves.map(([name, , side, outer]) => { const p = pivot(side, outer), q = outer ? pivot(side, false) : [0, 0, 0]; return [name, { parent: outer ? name.replace('Tip', 'Leaf') : 'Plate', at: p.map((v, i) => round(v - q[i]!)) }]; })),
};
writeFileSync(new URL('./source/parts.json', import.meta.url), JSON.stringify(data));
const tally: Record<string, number> = {};
for (const p of out) tally[p.piece] = (tally[p.piece] ?? 0) + p.tri.length / 3;
console.log(out.length, 'parts', tally);
