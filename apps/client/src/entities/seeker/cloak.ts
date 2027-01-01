import { boss, mix, ngon, place, shell, smooth, spline, strand } from './geometry';
import type { SkinFn, SkinnedMeshBuilder, V3 } from './geometry';
import { TAU, TORSO, deg, onTorso, powerCell, stud } from './body';
import { M } from './palette';
import { B } from './skeleton';

/** Rests on the chest and collarbones, so it stays put as the head turns; only the nape gives a little. */
const scarfSkin: SkinFn = (x, y, z) => {
  const nape = smooth(1.49, 1.53, y) * smooth(0.02, 0.07, z) * 0.15;
  const c = smooth(0.06, 0.16, Math.abs(x)) * 0.5;
  return [[B.chest, (1 - nape) * (1 - c)], [x > 0 ? B.clavR : B.clavL, (1 - nape) * c], [B.neck, nape]];
};

/**
 * Lie of the scarf, one strip of cloth: bearing from straight ahead (degrees, her right positive), then radius
 * and height of the upper edge, radius and height of the lower edge, and how far the cloth billows between.
 * It starts tucked in on the right, sags across the collarbones, goes round the back and crosses itself.
 */
const LAP: ReadonlyArray<readonly [number, number, number, number, number, number]> = [
  [88, 0.066, 1.474, 0.112, 1.452, 0.004], [62, 0.07, 1.483, 0.12, 1.434, 0.006], [35, 0.074, 1.482, 0.124, 1.414, 0.009], [8, 0.077, 1.479, 0.126, 1.396, 0.012],
  [-20, 0.077, 1.484, 0.13, 1.398, 0.015], [-48, 0.075, 1.498, 0.136, 1.426, 0.015], [-78, 0.068, 1.511, 0.139, 1.468, 0.014], [-110, 0.066, 1.522, 0.137, 1.471, 0.014],
  [-145, 0.068, 1.53, 0.12, 1.462, 0.014], [-180, 0.07, 1.531, 0.111, 1.447, 0.014], [-215, 0.069, 1.526, 0.117, 1.441, 0.016], [-250, 0.068, 1.518, 0.13, 1.447, 0.016],
  [-275, 0.071, 1.512, 0.138, 1.453, 0.016], [-300, 0.083, 1.503, 0.147, 1.431, 0.016], [-325, 0.096, 1.486, 0.151, 1.402, 0.016], [-345, 0.113, 1.46, 0.152, 1.376, 0.014],
];
/** Where the crossing turns down the breastbone: upper edge, lower edge, billow. */
const FALL: ReadonlyArray<readonly [V3, V3, number]> = [
  [[-0.036, 1.443, -0.121], [0.012, 1.35, -0.144], 0.011], [[-0.079, 1.41, -0.132], [0.001, 1.334, -0.145], 0.008],
  [[-0.095, 1.352, -0.139], [-0.004, 1.314, -0.145], 0.006], [[-0.098, 1.274, -0.137], [-0.009, 1.252, -0.141], 0.004],
];

const STRIP: number[][] = [];
{
  const at = (bearing: number, r: number, y: number): V3 => { const a = deg(bearing); return [Math.sin(a) * r, y, 0.012 - Math.cos(a) * r]; };
  const rows: Array<[V3, V3, number]> = [...LAP.map(([a, r0, y0, r1, y1, h]): [V3, V3, number] => [at(a, r0, y0), at(a, r1, y1), h]), ...FALL.map(([a, b, h]): [V3, V3, number] => [a, b, h])];
  // Keys spaced by the length of the cloth, so its weave is even.
  let along = 0;
  rows.forEach(([a, b, h], i) => {
    const q = rows[i - 1];
    if (q) along += Math.hypot(...[0, 1, 2].map((k) => (a[k]! + b[k]! - q[0][k]! - q[1][k]!) / 2));
    STRIP.push([along, ...a, ...b, h]);
  });
  for (const row of STRIP) row[0]! /= along;
}
/** Share of the strip, by length, after which it hangs. */
const HANG = STRIP[LAP.length]![0]!;

/** Keeps cloth proud of the shirt and of the straps worn over the jerkin. */
function rest(p: V3): V3 {
  if (p[1] > 1.485) return p;
  const [rx, rz, , cz] = spline(TORSO, p[1]) as [number, number, number, number];
  const q = onTorso(Math.atan2((p[2] - cz) / rz, p[0] / rx), p[1], mix(0.026, 0.01, smooth(1.425, 1.45, p[1])));
  const k = Math.hypot(q[0], q[2] - cz) / Math.max(1e-4, Math.hypot(p[0], p[2] - cz));
  return k > 1 ? [p[0] * k, p[1], cz + (p[2] - cz) * k] : p;
}

/** Point on the scarf: `u` along the strip, `v` from its upper to its lower edge. */
function scarf(u: number, v: number): V3 {
  const key = (t: number): number[] => spline(STRIP, Math.min(1, Math.max(0, t)));
  const k = key(u), a = key(u - 0.01), b = key(u + 0.01), hang = smooth(HANG - 0.1, HANG + 0.06, u);
  const along = [0, 1, 2].map((i) => b[i]! + b[i + 3]! - a[i]! - a[i + 3]!), down = [0, 1, 2].map((i) => k[i + 3]! - k[i]!);
  let n: V3 = [along[1]! * down[2]! - along[2]! * down[1]!, along[2]! * down[0]! - along[0]! * down[2]!, along[0]! * down[1]! - along[1]! * down[0]!];
  const l = Math.hypot(...n) * (n[0] * k[0]! + n[2] * (k[2]! - 0.01) + n[1] * 0.02 < 0 ? -1 : 1);
  n = [n[0] / l, n[1] / l, n[2] / l];
  // Soft folds run with the strip, wandering across it and closing up where it is drawn over itself.
  const w = u * 21, ease = Math.sin(Math.PI * mix(0.04, 0.96, v)) ** 0.6;
  const fold = (q: number): number => (0.5 + 0.5 * Math.cos(q * TAU)) ** 1.7;
  const ripple = mix(0.0092 * fold(v * 2.7 + 0.34 * Math.sin(w * 0.55 + 0.6) + 0.15 * Math.sin(w * 1.3)) + 0.003 * fold(v * 5.3 - 0.5 * Math.sin(w * 0.8)), 0.0052 * fold(v * 2.2 + 0.2 * u), hang);
  const proud = k[6]! * ease + ripple * ease;
  // Edges were cut by hand and hang by their own weight.
  const sway = (1 - hang) * (mix(0.0035, 0.006, v) * Math.sin(w * 1.15 + 1.3 + v) + 0.0022 * Math.sin(w * 2.9 + v * 2)) * (1 - ease * 0.5);
  return rest([0, 1, 2].map((i) => k[i]! + down[i]! * v + n[i]! * proud + (i === 1 ? sway : 0)) as V3);
}

/**
 * Cloak slot, skinned part: the loose scarf and the brooch that carries the shoulder drape.
 * The drape and belt tails are simulated in `cloth.ts`.
 */
export function buildCloak(b: SkinnedMeshBuilder): void {
  const nu = 84, nv = 14;
  b.add(shell(nu, nv, scarf, {
    thickness: 0.0032, back: M.oxblood, centre: [0, 1.42, 0.01],
    face: (i, j) => (i > nu - 3 || (i > nu - 7 && i < nu - 4) ? M.ochre : j === nv - 2 ? M.ochreDull : M.oxblood),
  }), scarfSkin, 64);
  // Hems rolled and whipped down by hand.
  for (const v of [0, 1]) {
    b.add(strand(Array.from({ length: 64 }, (_, i) => scarf(i / 63, v)), 6, 84, (t) => { const r = 0.0036 + 0.0005 * Math.sin(t * 90); return [r, r]; }, v ? M.ochreDull : M.oxbloodDeep), scarfSkin, 75);
  }
  b.add(strand(Array.from({ length: 9 }, (_, i) => scarf(1, i / 8)), 6, 10, 0.0034, M.ochreDull), scarfSkin, 75);
  for (let k = 0; k < 11; k++) {
    const p = scarf(1, (k + 0.5) / 11);
    b.add(strand([p, [p[0], p[1] - 0.013, p[2] - 0.002], [p[0] + 0.0014 * ((k % 3) - 1), p[1] - 0.027 - 0.004 * (k % 2), p[2]]], 4, 3, (v) => [0.0024 * (1 - v * 0.5), 0.0024 * (1 - v * 0.5)], M.ochreCord), scarfSkin, 60);
  }

  // Brooch at the left collarbone: machine lens in a carved bone ring.
  const at: V3 = [-0.108, 1.447, -0.103], rot: V3 = [-0.3, Math.PI + 0.42, 0];
  b.add(place(boss(ngon(10, 0.026), 0.0085, 0.2, M.bone, M.boneShade), { at, rot }), scarfSkin, 28);
  for (const p of powerCell(0.0095, 8, M.glowSoft)) b.add(place(place(p, { at: [0, 0, 0.007] }), { at, rot }), scarfSkin, 22);
  for (let k = 0; k < 5; k++) { const a = (k / 5) * TAU; b.add(place(place(stud(0.003), { at: [Math.cos(a) * 0.0195, Math.sin(a) * 0.0195, 0.008] }), { at, rot }), scarfSkin, 25); }
}
