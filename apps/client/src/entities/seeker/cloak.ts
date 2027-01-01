import { boss, mix, ngon, place, shell, smooth, spline, strand } from './geometry';
import type { SkinFn, SkinnedMeshBuilder, V3 } from './geometry';
import { TAU, powerCell, stud } from './body';
import { M } from './palette';
import { B } from './skeleton';

const collarSkin: SkinFn = (x, y) => {
  const neck = smooth(1.478, 1.53, y) * 0.5;
  const c = smooth(0.07, 0.17, Math.abs(x)) * 0.6;
  return [[B.chest, (1 - neck) * (1 - c)], [x > 0 ? B.clavR : B.clavL, (1 - neck) * c], [B.neck, neck]];
};

/**
 * Cloak slot, skinned part: the gathered neck scarf and the brooch that carries the shoulder drape.
 * The drape and belt tails are simulated in `cloth.ts`.
 */
export function buildCloak(b: SkinnedMeshBuilder): void {
  // Two loose coils around the neck, sitting lower behind so nape and braids stay clear.
  const coil = (from: number, height: number, grow: number, phase: number, face: typeof M.oxblood, edge: typeof M.oxblood): void => {
    b.add(shell(30, 7, (u, v) => {
      const t = u * TAU, front = Math.max(0, -Math.sin(t)), back = Math.max(0, Math.sin(t));
      const roll = Math.sin(v * Math.PI);
      const r = 0.0575 + grow + 0.021 * Math.pow(roll, 0.8) + 0.03 * v * (0.5 + 0.5 * front) + 0.004 * Math.sin(t * 5 + v * 7 + phase) * roll + 0.0026 * Math.sin(t * 13 - v * 11 + phase) * roll;
      const y = from - v * (height + 0.022 * front) - 0.014 * back + 0.006 * Math.sin(t * 2 + phase) + 0.0035 * Math.sin(t * 7 + phase * 2) * roll;
      return [Math.cos(t) * r * 1.06, y, 0.008 + Math.sin(t) * r - 0.01 * front * v];
    }, { thickness: 0.005, closedU: true, back: M.oxbloodDeep, face, edge, edgeV: 0.05, bead: 1.2, centre: [0, 1.48, 0.008] }), collarSkin, 62);
  };
  coil(1.512, 0.07, 0.014, 2.1, M.oxbloodDeep, M.ochreDull);
  coil(1.549, 0.055, 0, 0.4, M.oxblood, M.oxblood);

  // Pinned end falling over the breastbone, fringed with knotted thread.
  const fall = (u: number, v: number): V3 => {
    const s = u * 2 - 1;
    const [x, y, z] = spline([[0, -0.046, 1.474, -0.1], [0.3, -0.052, 1.43, -0.124], [0.65, -0.056, 1.36, -0.139], [1, -0.05, 1.285, -0.136]], v) as V3;
    const w = mix(0.022, 0.046, smooth(0, 0.8, v));
    return [x + s * w, y - 0.014 * v * s, z + 0.007 * s * s + 0.0042 * Math.sin(s * 5 + v * 3) * (0.4 + v)];
  };
  const skin: SkinFn = () => [[B.chest, 1]];
  b.add(shell(7, 9, fall, { thickness: 0.004, face: (_i, j) => (j === 6 || j === 7 ? M.ochre : M.oxblood), back: M.oxbloodDeep, edge: M.ochreDull, edgeU: 0.06, edgeV: 0.05, bead: 1.25, centre: [0, 1.38, 0.1] }), skin, 62);
  for (let k = 0; k < 9; k++) {
    const p = fall((k + 0.5) / 9, 1);
    b.add(strand([p, [p[0], p[1] - 0.014, p[2] - 0.002], [p[0] + 0.0014 * ((k % 3) - 1), p[1] - 0.03 - 0.004 * (k % 2), p[2]]], 4, 3, (v) => [0.0024 * (1 - v * 0.5), 0.0024 * (1 - v * 0.5)], M.ochreCord), skin, 60);
  }

  // Brooch at the left collarbone: machine lens in a carved bone ring.
  const at: V3 = [-0.108, 1.447, -0.103], rot: V3 = [-0.3, Math.PI + 0.42, 0];
  b.add(place(boss(ngon(10, 0.026), 0.0085, 0.2, M.bone, M.boneShade), { at, rot }), collarSkin, 28);
  for (const p of powerCell(0.0095, 8, M.glowSoft)) b.add(place(place(p, { at: [0, 0, 0.007] }), { at, rot }), collarSkin, 22);
  for (let k = 0; k < 5; k++) { const a = (k / 5) * TAU; b.add(place(place(stud(0.003), { at: [Math.cos(a) * 0.0195, Math.sin(a) * 0.0195, 0.008] }), { at, rot }), collarSkin, 25); }
}
