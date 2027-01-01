import { boss, loft, mix, ngon, place, shell, strand, sweep } from './geometry';
import type { Part, SkinnedMeshBuilder, V3 } from './geometry';
import { TAU, powerCell, serving, stud } from './body';
import { M } from './palette';
import { B, BOW_TILT, SPEAR_AT, bowPoint } from './skeleton';

/** How far the two inner shafts slide out of the sleeve: head end, butt end. */
export const SPEAR_REACH = [0.5, 0.42] as const;
/** Head and butt from the middle of the grip with the shafts shut. */
export const SPEAR_ENDS = [0.615, -0.365] as const;

/**
 * Arc-Spear: a telescoping machine strut. Modelled shut, as it is stowed, with +Y toward the head and the origin at the
 * middle of the grip. The sleeve carries the hand; both ends slide out of it.
 */
export function buildSpear(b: SkinnedMeshBuilder): void {
  const at = { at: bowPoint(...SPEAR_AT), rot: [0, 0, BOW_TILT] as V3 };
  const put = (p: Part, bone: number, crease: number, jitter = 0): void => { b.add(place(p, at), bone, crease, jitter); };
  const { spear: sleeve, spearHead: head, spearButt: butt } = B;
  // Lit as it is carried in the open, not as it lies against the back.
  b.occlusionShift = 0.62;

  // Sleeve: laminated wood between machined collars, bound in hide where the hand sits.
  put(loft([[-0.3, 0.0138, 0.0138, 0, 0, 2], [-0.12, 0.0146, 0.0146, 0, 0, 2], [0.12, 0.0146, 0.0146, 0, 0, 2], [0.3, 0.0138, 0.0138, 0, 0, 2]], 12, 10, M.wood), sleeve, 55);
  put(serving([[0, -0.105, 0], [0, 0.105, 0]], 24, 0.0152, 0.0152, M.leatherLight, [1, 0, 0], 10), sleeve, 50);
  for (const s of [-1, 1]) put(serving([[0, s * 0.112, 0], [0, s * 0.134, 0]], 6, 0.0162, 0.0162, M.ochreCord, [1, 0, 0], 10), sleeve, 50);
  for (const s of [-1, 1]) {
    put(loft([[s * 0.27, 0.0156, 0.0156, 0, 0, 2], [s * 0.277, 0.0186, 0.0186, 0, 0, 2.4], [s * 0.305, 0.0186, 0.0186, 0, 0, 2.4], [s * 0.313, 0.0148, 0.0148, 0, 0, 2]], 10, 6, (_i, j) => (j === 2 || j === 3 ? M.steelDark : M.brass)), sleeve, 30);
    for (let k = 0; k < 3; k++) {
      const a = (k / 3) * TAU + 0.5;
      put(place(stud(0.0042, M.steel), { at: [Math.sin(a) * 0.018, s * 0.291, Math.cos(a) * 0.018], rot: [0, a, 0] }), sleeve, 25);
    }
  }
  // Two long splints of salvaged shell guard the sleeve fore and aft of the grip.
  for (const s of [-1, 1]) for (const e of [-1, 1]) {
    put(sweep([[0, e * 0.0135, s * 0.15, 0, 0.0035, 0.007], [0.5, e * 0.0155, s * 0.2, 0, 0.0035, 0.0088], [1, e * 0.0145, s * 0.262, 0, 0.0035, 0.006]], 6, 6, [1, 0, 0], M.verdigris, 3), sleeve, 34);
  }
  // Charge seen through a slot above the grip.
  for (const c of powerCell(0.0062, 6, M.glowSoft)) put(place(c, { at: [0, 0.166, 0.0148] }), sleeve, 22);

  // Fore shaft, hidden in the sleeve until it slides out.
  put(loft([[-0.2, 0.0102, 0.0102, 0, 0, 2], [0.33, 0.0102, 0.0102, 0, 0, 2]], 10, 2, M.steel), head, 50);
  for (const y of [-0.12, 0.02, 0.16]) put(loft([[y, 0.0102, 0.0102, 0, 0, 2], [y + 0.002, 0.0112, 0.0112, 0, 0, 2], [y + 0.008, 0.0112, 0.0112, 0, 0, 2], [y + 0.01, 0.0102, 0.0102, 0, 0, 2]], 10, 3, M.brass), head, 30);
  // Socket, with its hide binding and two trailing ties.
  put(loft([[0.314, 0.0122, 0.0122, 0, 0, 2], [0.322, 0.0172, 0.0152, 0, 0, 2.5], [0.355, 0.0192, 0.0146, 0, 0, 2.8], [0.392, 0.0165, 0.0112, 0, 0, 2.6]], 10, 7, (_i, j) => (j < 2 ? M.brass : M.verdigris)), head, 30);
  put(serving([[0, 0.326, 0], [0, 0.346, 0]], 5, 0.0196, 0.0172, M.oxbloodHide, [1, 0, 0], 10), head, 50);
  for (const [x, l] of [[0.014, 0.085], [0.006, 0.108]] as const) {
    put(strand([[x, 0.336, 0.014], [x + 0.006, 0.31, 0.0215], [x + 0.003, 0.336 - l, 0.0205]], 4, 6, (v) => [0.0056 * (1 - v * 0.35), 0.0014], M.oxblood, [1, 0, 0]), head, 50);
  }
  // Blade: a ground machine tooth, four-sided, with a raised spine. Notched where the arc gathers.
  const edge: ReadonlyArray<readonly [y: number, half: number, thick: number]> = [[0.372, 0.0135, 0.0078], [0.395, 0.026, 0.0082], [0.43, 0.0318, 0.0078], [0.5, 0.0262, 0.0066], [0.57, 0.0148, 0.0045], [0.615, 0.001, 0.001]];
  const blade = (y: number): readonly [number, number] => {
    let i = 0;
    while (i < edge.length - 2 && y > edge[i + 1]![0]) i++;
    const p = edge[i]!, q = edge[i + 1]!, t = (y - p[0]) / (q[0] - p[0]);
    return [mix(p[1], q[1], t), mix(p[2], q[2], t)];
  };
  put(loft(edge.map(([y, w, d]) => [y, w, d, 0, 0, 1.06]), 8, 14, M.steel), head, 16);
  for (const s of [-1, 1]) {
    put(shell(2, 9, (u, v) => {
      const y = mix(0.398, 0.575, v), [w, d] = blade(y), x = (u - 0.5) * 2 * mix(0.0052, 0.0016, v);
      return [x, y, s * (d * (1 - Math.abs(x) / w) + 0.0003)];
    }, { thickness: 0.0018, face: M.verdigrisPale, centre: [0, 0.48, 0] }), head, 30);
    // Copper tines flank the blade: the arc jumps from them to its edge.
    put(strand([[s * 0.0155, 0.352, 0], [s * 0.034, 0.374, 0], [s * 0.0465, 0.41, 0], [s * 0.0415, 0.452, 0]], 6, 9, (v) => [0.0058 * (1 - v * 0.72), 0.0048 * (1 - v * 0.7)], M.copper, [0, 0, 1]), head, 45);
    put(place(boss(ngon(6, 0.0042), 0.0032, 0.35, M.brass, M.glowSoft), { at: [0, 0.382, s * 0.0118], rot: [0, s > 0 ? 0 : Math.PI, 0] }), head, 22);
  }

  // Butt shaft and its weighted foot, a tooth that grips the ground.
  put(loft([[0.19, 0.0096, 0.0096, 0, 0, 2], [-0.325, 0.0096, 0.0096, 0, 0, 2]], 10, 2, M.steel), butt, 50);
  for (const y of [0.1, -0.06, -0.22]) put(loft([[y, 0.0096, 0.0096, 0, 0, 2], [y + 0.002, 0.0107, 0.0107, 0, 0, 2], [y + 0.008, 0.0107, 0.0107, 0, 0, 2], [y + 0.01, 0.0096, 0.0096, 0, 0, 2]], 10, 3, M.brass), butt, 30);
  put(loft([[-0.314, 0.0125, 0.0125, 0, 0, 2], [-0.32, 0.0165, 0.0165, 0, 0, 2.4], [-0.338, 0.0155, 0.0155, 0, 0, 2.4], [-0.35, 0.0095, 0.0095, 0, 0, 2], [-0.365, 0.002, 0.002, 0, 0, 2]], 8, 9, (_i, j) => (j < 4 ? M.brass : M.bone)), butt, 30);
  b.occlusionShift = 0;
}
