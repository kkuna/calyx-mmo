import { loft, mirror, mix, place, shell, smooth, stitches, strand, sweep } from './geometry';
import type { Part, SkinFn, SkinnedMeshBuilder, V3 } from './geometry';
import { TAU, band, cuffPlate, deg, lashing, powerCell, stud } from './body';
import { M } from './palette';
import { B, FOREARM, SHOULDER, UPPER_ARM } from './skeleton';

/** Gloves slot: vambraces and open-fingered gloves. The bow arm is splinted, the draw arm lamed. */
export function buildGloves(b: SkinnedMeshBuilder): void {
  for (const side of [1, -1] as const) {
    const right = side > 0;
    const put = (p: Part, s: number | SkinFn, crease: number, jitter = 0): void => { b.add(right ? p : mirror(p), s, crease, jitter); };
    b.occlusionShift = side * 0.32;
    vambrace(put, right, right ? B.foreR : B.foreL);
    hand(put, right ? [B.handR, B.fingerR, B.fingertipR, B.thumbR] : [B.handL, B.fingerL, B.fingertipL, B.thumbL]);
    b.occlusionShift = 0;
  }
}

type Put = (p: Part, s: number | SkinFn, crease: number, jitter?: number) => void;
const X = SHOULDER[0];
export const FOREARM_X = X;
export const ELBOW = SHOULDER[1] - UPPER_ARM;
export const WRIST = ELBOW - FOREARM;
const CUFF = ELBOW - 0.05;

/** Bracer radius (x, z) at a height along the forearm: what anything worn over it is fitted to. */
export const vambraceRadius = (y: number): readonly [number, number] => {
  const t = (y - WRIST) / (CUFF - WRIST);
  return [mix(0.0385, 0.0475, t), mix(0.0415, 0.0485, t)];
};

function vambrace(put: Put, right: boolean, fore: number): void {
  const top = CUFF, rx = vambraceRadius;
  // Padded lining rolled over at the top, then the hide itself.
  put(band([X, -0.001], top + 0.014, 0.022, 0.0465, 0.0475, M.linen, { segments: 12, thickness: 0.007, slant: 0.003 }), fore, 60);
  put(loft([
    [top + 0.004, ...rx(top), X, -0.001, 2.1], [ELBOW - 0.12, ...rx(ELBOW - 0.12), X, -0.002, 2.1], [WRIST + 0.03, ...rx(WRIST + 0.03), X, -0.002, 2.2], [WRIST + 0.004, 0.039, 0.0425, X, -0.002, 2.2],
  ], 13, 5, M.leather), fore, 60, 0.02);
  if (right) {
    // Four lapped lames down the outside of the draw arm.
    for (let k = 0; k < 4; k++) {
      const y = top - 0.002 - k * 0.044, w = rx(y), q = rx(y - 0.05);
      put(cuffPlate({
        axis: [X, -0.001], top: y, bottom: y - 0.047, r0: [w[0] + 0.0055, w[1] + 0.0055], r1: [q[0] + 0.0105, q[1] + 0.0105],
        dir: 12, spread0: 84 - k * 3, spread1: 78 - k * 3, point: 0.01,
      }, k === 1 ? M.oxbloodHide : M.hide, k === 1 ? M.ochreDull : M.leatherDark, 8, 3, 0.005), fore, 34, 0.02);
    }
    for (const y of [top - 0.022, top - 0.11]) put(place(stud(0.0046), { at: [X + rx(y)[0] + 0.0165, y, 0.004], rot: [0, Math.PI / 2, 0] }), fore, 25);
  } else {
    // Bone splints bound over a hide sleeve, guarding against the string.
    for (let k = 0; k < 5; k++) {
      const a = deg(-52 + k * 27);
      const at = (y: number, lift: number): V3 => [X + Math.cos(a) * (rx(y)[0] + lift), y, -0.001 + Math.sin(a) * (rx(y)[1] + lift)];
      const long = 0.014 * Math.cos((k - 2) * 0.9);
      put(strand([at(top - 0.006 + long, 0.005), at(ELBOW - 0.13, 0.0075), at(WRIST + 0.024 - long * 0.6, 0.006)], 7, 7,
        (v) => [0.0098 * (0.62 + 0.38 * Math.sin(Math.PI * v)), 0.0042], k === 2 ? M.verdigris : M.bone, [-Math.sin(a), 0, Math.cos(a)]), fore, 42, 0.02);
    }
    for (const y of [top - 0.026, ELBOW - 0.145, WRIST + 0.043]) {
      const w = rx(y);
      for (let k = 0; k < 2; k++) {
        const path: V3[] = [];
        for (let i = 0; i <= 12; i++) {
          // Proud over the bone outside, tight to the hide inside.
          const a = (i / 12) * TAU, lift = 0.003 + 0.0085 * smooth(0.05, 0.75, Math.cos(a - 0.03));
          path.push([X + Math.cos(a) * (w[0] + lift), y - k * 0.0062 + 0.0015 * Math.sin(a + k), -0.001 + Math.sin(a) * (w[1] + lift)]);
        }
        put(strand(path, 4, 16, 0.0031, M.hemp), fore, 60);
      }
    }
    for (const c of powerCell(0.0082, 6, M.glowSoft)) put(place(c, { at: [X + rx(ELBOW - 0.1)[0] + 0.0105, ELBOW - 0.1, 0.0015], rot: [0, deg(88), 0] }), fore, 22);
  }
  // Inner-arm lacing.
  for (const cord of lashing(() => [X, -0.001], rx, top - 0.012, WRIST + 0.02, 2.6, 0.0022, M.sinew)) put(cord, fore, 70);
}

function hand(put: Put, [bone, finger, tip, thumb]: readonly [number, number, number, number]): void {
  const digit: SkinFn = (_x, y) => {
    const k = smooth(WRIST - 0.074, WRIST - 0.088, y), t = smooth(WRIST - 0.113, WRIST - 0.127, y);
    return [[bone, 1 - k], [finger, k * (1 - t)], [tip, k * t]];
  };
  const ball: SkinFn = (_x, y) => { const k = smooth(WRIST - 0.03, WRIST - 0.05, y); return [[bone, 1 - k], [thumb, k]]; };
  // Open-fingered glove over the palm.
  put(loft([
    [WRIST + 0.014, 0.027, 0.031, X, -0.002, 2.3], [WRIST - 0.012, 0.0245, 0.033, X, -0.003, 2.5], [WRIST - 0.05, 0.022, 0.0415, X - 0.002, -0.004, 2.8], [WRIST - 0.088, 0.017, 0.0385, X - 0.004, -0.004, 2.8],
  ], 11, 5, M.leatherDark), bone, 60);
  put(band([X, -0.003], WRIST + 0.008, 0.016, 0.0275, 0.0335, M.leather, { edge: M.leatherLight, segments: 14, thickness: 0.004 }), bone, 45);
  put(shell(6, 4, (u, v) => {
    const s = u * 2 - 1;
    return [X + 0.0225 - 0.0035 * v - 0.007 * s * s, WRIST - 0.022 - v * (0.05 + 0.006 * (1 - s * s)), -0.004 + s * mix(0.024, 0.034, v)];
  }, { thickness: 0.004, face: M.hide, edge: M.leather, edgeU: 0.1, edgeV: 0.12, centre: [X, WRIST - 0.05, 0] }), bone, 40);
  put(stitches((t) => [X + 0.0265 - 0.005 * (t * 2 - 1) ** 2, WRIST - 0.066, -0.004 + (t * 2 - 1) * 0.027], () => [1, 0, 0], 6, M.sinew), bone, 40);
  for (let f = 0; f < 4; f++) {
    const z = -0.0325 + f * 0.0192, l = [0.92, 1.04, 1, 0.82][f]!, y = WRIST - 0.082;
    const spread = (f - 1.5) * 0.0022;
    // Leather stops at the first knuckle; joints and nails are bare.
    put(sweep([[0, X - 0.003, y, z, 0.0102, 0.0112], [1, X - 0.006, y - 0.026 * l, z + spread * 0.5, 0.0104, 0.0112]], 6, 1, [0, 0, 1], M.leatherDark), digit, 60);
    put(sweep([
      [0, X - 0.005, y - 0.02 * l, z + spread * 0.4, 0.0085, 0.0092],
      [0.3, X - 0.008, y - 0.038 * l, z + spread, 0.0092, 0.0097],
      [0.6, X - 0.019, y - 0.058 * l, z + spread, 0.0082, 0.0086],
      [0.72, X - 0.025, y - 0.0645 * l, z + spread, 0.0086, 0.009],
      [1, X - 0.045, y - 0.073 * l, z + spread, 0.0056, 0.0062],
    ], 6, 6, [0, 0, 1], M.skin), digit, 70);
  }
  put(sweep([[0, X - 0.006, WRIST - 0.016, -0.024, 0.0125, 0.0125], [0.55, X - 0.015, WRIST - 0.05, -0.053, 0.0112, 0.0118]], 7, 4, [0, 0, 1], M.leatherDark), ball, 60);
  put(sweep([[0, X - 0.013, WRIST - 0.044, -0.05, 0.0092, 0.0098], [0.45, X - 0.019, WRIST - 0.068, -0.057, 0.0095, 0.01], [1, X - 0.029, WRIST - 0.095, -0.0565, 0.0062, 0.0068]], 7, 5, [0, 0, 1], M.skin), thumb, 70);
}
