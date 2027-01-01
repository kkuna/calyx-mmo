import { boss, mix, ngon, place, smooth, strand } from './geometry';
import type { Part, SkinFn, SkinnedMeshBuilder, Surface, V3 } from './geometry';
import { TAU, deg, relay, spool } from './body';
import { SKULL, onWrap } from './head';
import { M } from './palette';
import { B } from './skeleton';

/**
 * Reed crown, made the way the weavers' own tool is: a loom's "reed" is a comb of slats held between two
 * rails. Here split creek reeds stand between a rail over the head and a copper rim, threads are woven
 * through them, and a few whole bulrushes were left to grow past the rim. It stands in front of the tied hair,
 * tallest on the left where the bow leaves the silhouette empty, and rakes back so it follows a run.
 */

const COUNT = 21;
const FIRST = 158, LAST = 30;

/** Bearing of slat `k` in the plane of the fan, degrees from the wearer's right, over the top. */
const bearing = (k: number): number => mix(FIRST, LAST, k / (COUNT - 1));
/** Height of the rim above the hair: a lopsided crescent. */
const rim = (a: number): number => (a > 122 ? mix(0.03, 0.118, smooth(168, 122, a)) : mix(0.02, 0.118, smooth(36, 122, a)));

/** A point `out` metres beyond the hair at bearing `a`, `proud` metres behind the fan's own plane. */
function onFan(a: number, out: number, proud = 0): V3 {
  const t = deg(a);
  return [
    Math.cos(t) * (SKULL.r[0] + 0.0135 + out), SKULL.at[1] + Math.sin(t) * (SKULL.r[1] + 0.0125 + out * 0.97),
    0.031 + 0.2 * out + 0.9 * out * out + proud,
  ];
}

/** The rail is fixed to the head; the reeds give at the root and again toward their tips. */
const reedSkin: SkinFn = (x, y) => {
  const r = Math.hypot(x / (SKULL.r[0] + 0.0135), (y - SKULL.at[1]) / (SKULL.r[1] + 0.0125)) - 1;
  const root = smooth(0.02, 0.24, r), tip = smooth(0.5, 1.8, r);
  return [[B.head, 1 - root], [B.reed, root * (1 - tip)], [B.reedTip, root * tip]];
};

/** Streamers hang with the tied tail. */
const streamerSkin: SkinFn = (_x, y) => {
  const t = smooth(1.735, 1.65, y), tip = smooth(1.63, 1.52, y);
  return [[B.head, 1 - t], [B.tuftMid, t * (1 - tip)], [B.tuftTip, t * tip]];
};

export function buildCrown(b: SkinnedMeshBuilder): void {
  const reed = (p: Part, crease: number, jitter = 0): void => { b.add(p, reedSkin, crease, jitter); };

  for (let k = 0; k < COUNT; k++) {
    const a = bearing(k), broad = k % 2 === 1, t = deg(a), side: V3 = [-Math.sin(t), Math.cos(t), 0], top = rim(a);
    const path = [0, 0.33, 0.67, 1].map((v) => onFan(a, mix(-0.008, top, v), 0));
    const w0 = broad ? 0.0062 : 0.0042, w1 = mix(w0, broad ? 0.0112 : 0.0066, smooth(0.02, 0.11, top));
    reed(strand(path, 6, 4, (v) => [mix(w0, w1, v), 0.0023], broad ? (k % 4 === 1 ? M.petrolDeep : M.petrol) : M.ivoryReed, side), 36, 0.04);
  }

  // Weft: each thread passes behind one slat and before the next, and the following row does the opposite.
  // Packed tight at the root, then a looser figure following the rim.
  const weft: ReadonlyArray<readonly [at: (a: number) => number, r: number, mat: Surface, from: number, to: number]> = [
    [() => 0.007, 0.0034, M.copper, 0, 1], [() => 0.0138, 0.0036, M.ivoryReed, 0, 1], [() => 0.0206, 0.0036, M.petrol, 0.04, 0.92],
    [(a) => rim(a) * 0.56, 0.003, M.copper, 0.1, 0.74], [(a) => rim(a) * 0.56 + 0.0066, 0.0032, M.ivoryReed, 0.1, 0.74], [(a) => rim(a) * 0.56 + 0.0132, 0.003, M.copper, 0.1, 0.74],
  ];
  weft.forEach(([at, r, mat, from, to], row) => {
    const path: V3[] = [], first = Math.round(from * (COUNT - 1)), last = Math.round(to * (COUNT - 1));
    for (let i = first * 2; i <= last * 2; i++) {
      const k = i / 2, a = bearing(k);
      path.push(onFan(a, at(a), 0.0062 * Math.cos(Math.PI * (k + row))));
    }
    reed(strand(path, 4, (last - first) * 3, r, mat), 70);
  });

  // Outer rim, lashed to the slats with cord at intervals.
  const arc: V3[] = [];
  for (let i = 0; i <= 20; i++) { const a = mix(FIRST + 4, LAST - 4, i / 20); arc.push(onFan(a, rim(a))); }
  reed(strand(arc, 6, 44, (v) => {
    const k = Math.round(v * 44) % 7 < 2 ? 1.3 : 1;
    return [0.0046 * k, 0.0056 * k];
  }, (_i, j) => (j % 7 === 0 ? M.ochreCord : M.copper)), 42);

  // Bulrushes: whole stems run up through the weave and carry their heads clear of the rim.
  for (const [a, over, head, lean] of [[146, 0.046, 0.034, 5], [133, 0.078, 0.046, 4], [121, 0.1, 0.052, 2], [109, 0.07, 0.042, 1], [95, 0.044, 0.034, -1], [72, 0.03, 0.026, -3]] as const) {
    const top = rim(a) + over;
    const at = (v: number): V3 => onFan(a + lean * v * v, mix(0.012, top, v), 0.0066);
    reed(strand([0, 0.3, 0.6, 0.85, 1].map(at), 5, 7, (v) => { const k = 0.0027 - 0.0012 * v; return [k, k]; }, (_i, j) => (j > 5 ? M.copper : M.ivoryReed)), 60);
    const from = (top - 0.012 - head) / top, to = (top - 0.012) / top;
    reed(strand([0, 0.33, 0.67, 1].map((v) => at(mix(from, to, v))), 8, 8, (v) => {
      const j = Math.round(v * 8), k = [0.35, 0.92, 1, 1.04, 1.04, 1.02, 0.98, 0.84, 0.3][j]! * (0.0062 + head * 0.045);
      return [k, k];
    }, (_i, j) => (j === 0 ? M.copperPale : M.bulrush)), 50, 0.04);
  }

  // Copper rail the reeds are set into, served with cord where it meets the wrap.
  const rail: V3[] = [];
  for (let i = 0; i <= 14; i++) rail.push(onFan(mix(FIRST + 9, LAST - 9, i / 14), -0.003, 0.002));
  b.add(strand(rail, 6, 30, (v) => { const k = 0.0058 * (1 + 0.16 * (Math.round(v * 30) % 2)); return [k, k * 1.3]; }, (_i, j) => (j % 6 < 2 ? M.ochreCord : M.copper)), B.head, 45);

  // Relay set into the weave behind the left temple, lit from the same cells as the field kit.
  const eye = onFan(147, 0.03, 0.012);
  for (const p of relay(0.027)) reed(place(p, { at: eye, rot: [-0.2, -0.16, 0] }), 30);
  const face = onFan(147, 0.03, -0.007);
  reed(place(boss(ngon(8, 0.019), 0.006, 0.25, M.copper, M.petrolDeep), { at: face, rot: [0.2, Math.PI - 0.16, 0] }), 30);
  // Bobbin finial closing the short end of the rail.
  for (const p of spool(0.0125, 0.026, M.petrol)) b.add(place(p, { at: onFan(LAST - 9, 0.001, 0.002), rot: [0, 0, deg(LAST - 9) - Math.PI / 2] }), B.head, 42);

  // Plaited reed round the brow wrap, one strand of copper wire among the undyed.
  for (let s = 0; s < 3; s++) {
    const path: V3[] = [];
    for (let i = 0; i <= 96; i++) {
      const t = (i / 96) * TAU, a = t * 15 + (s / 3) * TAU;
      path.push(onWrap(t, 0.0015 + 0.0062 * Math.sin(a), 0.0172 + 0.003 * smooth(-0.3, 1, Math.sin(t)) + 0.0027 * Math.sin(a * 2)));
    }
    b.add(strand(path, 4, 96, () => [0.0042, 0.0034], s === 1 ? M.copper : M.ivoryReed), B.head, 75);
  }
  // Brow clasp, worn off-centre.
  const brow = onWrap(deg(252), 0.0015, 0.022);
  b.add(place(boss(ngon(6, 0.0135, 0.0165, Math.PI / 6), 0.007, 0.28, M.copper, M.petrol), { at: brow, rot: [0, Math.PI + 0.28, 0] }), B.head, 26);
  b.add(place(boss(ngon(4, 0.0048, 0.0074), 0.004, 0.45, M.glowSoft), { at: [brow[0] - 0.0018, brow[1], brow[2] - 0.0066], rot: [0, Math.PI + 0.28, 0] }), B.head, 26);

  // Loose warp ends with their bobbins, falling beside the tail.
  for (const [dx, end, mat, w] of [[-0.01, 1.535, M.petrol, 0.0062], [-0.026, 1.585, M.ivoryReed, 0.0042], [0.004, 1.6, M.copper, 0.0034]] as const) {
    const x = -0.074 + dx;
    b.add(strand([[-0.07, 1.752, 0.052], [x, 1.722, 0.084], [x - 0.006, mix(1.722, end, 0.5), 0.104], [x - 0.002, end, 0.11]], 5, 12, () => [w, 0.0021], mat, [1, 0, 0]), streamerSkin, 60);
    for (const p of spool(0.0085, 0.02, M.ochreCord)) b.add(place(p, { at: [x - 0.002, end - 0.006, 0.11] }), streamerSkin, 42);
  }
}
