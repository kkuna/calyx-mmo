import { loft, mirror, mix, place, shell, smooth, spline, stitches, strand, superellipse, tube } from './geometry';
import type { Part, SkinFn, SkinnedMeshBuilder, V3 } from './geometry';
import { TAU, band, blend, buckle, bump, cuffPlate, deg, footSkin, lashing, legSkin, stud } from './body';
import { M } from './palette';
import { B, HIP_X } from './skeleton';

const X = HIP_X;

/** Trouser and calf line: [y, rx, rz, cx, cz, n]. */
const LEG: ReadonlyArray<readonly number[]> = [
  [0.2, 0.04, 0.043, X, 0.008, 2], [0.26, 0.046, 0.051, X, 0.013, 2], [0.34, 0.0535, 0.062, X, 0.0165, 2.1], [0.42, 0.054, 0.0625, X, 0.01, 2.15],
  [0.48, 0.052, 0.058, X, -0.002, 2.25], [0.52, 0.054, 0.061, X, -0.005, 2.3], [0.58, 0.058, 0.066, X, -0.003, 2.2], [0.68, 0.068, 0.078, X, -0.002, 2.2],
  [0.79, 0.08, 0.092, X, 0.003, 2.2], [0.88, 0.087, 0.102, X - 0.002, 0.012, 2.2], [0.95, 0.076, 0.096, X - 0.006, 0.014, 2.2],
];

/** Gaiter surface over the calf. */
const gaiter = (y: number): readonly [number, number] => spline([
  [0.085, 0.05, 0.057], [0.13, 0.047, 0.051], [0.2, 0.05, 0.054], [0.28, 0.0565, 0.063], [0.35, 0.0605, 0.0685], [0.42, 0.0615, 0.0695],
], y) as [number, number];
const gaiterAxis = (y: number): readonly [number, number] => [X, spline([[0.085, 0.0], [0.13, 0.004], [0.2, 0.009], [0.3, 0.0155], [0.36, 0.0155], [0.42, 0.01]], y)[0]!];

/** Legs slot: wool trousers, laced hide gaiters, shin guards and boots. */
export function buildLegs(b: SkinnedMeshBuilder): void {
  for (const side of [1, -1] as const) leg(b, side);
}

function leg(b: SkinnedMeshBuilder, side: 1 | -1): void {
  const right = side > 0;
  const [thigh, shin, foot, toe] = right ? [B.thighR, B.shinR, B.footR, B.toeR] : [B.thighL, B.shinL, B.footL, B.toeL];
  const skin = legSkin(thigh, shin);
  const put = (p: Part, s: number | SkinFn, crease: number, jitter = 0): void => { b.add(right ? p : mirror(p), s, crease, jitter); };

  // Wool trousers: drag folds at the groin, stacked folds behind and below the knee.
  put(loft([...LEG].reverse(), 16, 24, M.wool, (t, y) => {
    const back = Math.sin(t), out = Math.cos(t);
    const knee = bump(y, 0.5, 0.062), cuff = smooth(0.47, 0.41, y);
    return 1
      + 0.03 * knee * Math.sin(y * 210 + back * 2.4) * (0.4 + 0.6 * Math.max(0, back))
      + 0.045 * cuff * Math.sin(y * 190 + t * 2)
      + 0.016 * Math.sin(t * 3 + y * 34) * smooth(0.55, 0.7, y)
      + 0.014 * bump(out, 1, 0.06);
  }), skin, 66);
  // Worn hide patches inside the thigh, outside seam, and a stitched knee.
  put(stitches((t) => {
    const y = mix(0.84, 0.48, t), [rx, , cx, cz] = spline(LEG, y) as [number, number, number, number];
    return [cx + rx * 1.02, y, cz];
  }, () => [1, 0, 0], 18, M.ochreCord, 0.008, 0.0014), skin, 40);
  put(cuffPlate({ axis: [X, -0.004], top: 0.572, bottom: 0.452, r0: [0.0585, 0.0665], r1: [0.0555, 0.0625], dir: 270, spread0: 58, spread1: 58, peak: 0.016, point: 0.018, bulge: 0.05 }, M.leather, M.leatherDark, 9, 6, 0.0035), skin, 50, 0.02);

  // Gaiters: a wrapped hide whose open edge overlaps down the outside of the calf.
  const wrapped = (u: number, v: number): V3 => {
    const t = deg(20) + u * TAU * 1.12, y = mix(0.418 + 0.012 * Math.sin(t * 2 + 0.6), 0.088 - 0.004 * Math.cos(t), v);
    const [rx, rz] = gaiter(y), [ax, az] = gaiterAxis(y);
    const lift = 0.001 + 0.0055 * u + 0.0016 * Math.sin(y * 120 + t) * Math.sin(Math.PI * v);
    const [x, z] = superellipse(t, rx + lift, rz + lift, 2.12);
    return [ax + x, y, az + z];
  };
  put(shell(22, 9, wrapped, {
    thickness: 0.0042, face: M.hide, lean: true, edge: M.leather, edgeU: 0.018, edgeV: 0.035, bead: 1.35, centre: [X, 0.26, 0.01],
  }), shin, 52, 0.03);
  put(stitches((t) => wrapped(0.955, mix(0.05, 0.95, t)), (p) => [p[0] - X, 0, p[2] - 0.01], 16, M.sinew, 0.008, 0.0015), shin, 40);
  for (const cord of lashing(gaiterAxis, (y) => gaiter(y).map((r) => r + 0.0105) as [number, number], 0.366, 0.118, 2.5, 0.0036, M.hemp)) put(cord, shin, 70);
  // Rolled cuff with a ragged hide fringe.
  put(shell(16, 4, (u, v) => {
    const t = u * TAU, y = mix(0.424, 0.386, v) + 0.004 * Math.sin(t * 3);
    const [x, z] = superellipse(t, 0.0655 + 0.005 * Math.sin(v * Math.PI), 0.0735 + 0.005 * Math.sin(v * Math.PI), 2.12);
    return [X + x, y, 0.011 + z];
  }, { thickness: 0.0055, closedU: true, lean: true, face: M.leather, edge: M.leatherLight, edgeV: 0.14, centre: [X, 0.4, 0.011] }), shin, 50, 0.02);
  for (let k = 0; k < 13; k++) {
    const t = (k / 13) * TAU + 0.2;
    const long = 0.03 + 0.016 * ((k * 7) % 5) / 4;
    put(shell(1, 2, (u, v) => {
      const a = t + (u - 0.5) * 0.36 * (1 - 0.55 * v);
      const [x, z] = superellipse(a, 0.0715 + 0.004 * v, 0.079 + 0.004 * v, 2.12);
      return [X + x, 0.394 - v * long, 0.011 + z];
    }, { thickness: 0.0025, lean: true, face: k % 3 ? M.hide : M.leatherDark, centre: [X, 0.38, 0.011] }), shin, 45, 0.05);
  }
  // Buckled ankle and calf straps.
  for (const y of right ? [0.232, 0.128] : [0.3, 0.128]) {
    const [rx, rz] = gaiter(y - 0.008);
    put(band(gaiterAxis(y - 0.008), y, 0.019, rx + 0.0115, rz + 0.0115, M.leatherDark, { edge: M.leather, segments: 16 }), shin, 45);
    for (const p of buckle(0.02, 0.026)) put(place(p, { at: [X + rx + 0.0185, y - 0.0095, gaiterAxis(y)[1]], rot: [0, Math.PI / 2, 0] }), shin, 40);
  }

  // Shin guards: bone over hide on the leading leg, a shorter enamel plate on the other.
  if (right) {
    put(cuffPlate({ axis: [X, 0.006], top: 0.395, bottom: 0.27, r0: [0.072, 0.083], r1: [0.066, 0.077], dir: 270, spread0: 56, spread1: 48, peak: 0.03, point: 0.022, bulge: 0.03 }, M.bone, M.brass, 8, 4), shin, 28, 0.02);
    put(cuffPlate({ axis: [X, 0.004], top: 0.272, bottom: 0.148, r0: [0.062, 0.0715], r1: [0.0565, 0.064], dir: 270, spread0: 48, spread1: 38, point: 0.02 }, M.boneShade, M.leatherDark, 7, 4), shin, 28, 0.02);
  } else {
    put(cuffPlate({ axis: [X, 0.006], top: 0.385, bottom: 0.19, r0: [0.071, 0.082], r1: [0.0605, 0.07], dir: 270, spread0: 48, spread1: 36, peak: 0.024, point: 0.026, bulge: 0.03 }, M.verdigris, M.steel, 8, 6), shin, 28, 0.02);
    for (const y of [0.345, 0.235]) put(place(stud(0.005), { at: [X, y, -0.083 + (0.345 - y) * 0.09], rot: [0, Math.PI, 0] }), shin, 25);
  }
  put(cuffPlate({ axis: [X, -0.003], top: 0.545, bottom: 0.478, r0: [0.061, 0.07], r1: [0.0605, 0.0695], dir: 270, spread0: 30, spread1: 40, peak: 0.02, point: 0.02, bulge: 0.08 }, right ? M.bone : M.leatherDark, right ? M.brass : M.leatherLight, 6, 4), blend([thigh, 0.5], [shin, 0.5]), 28, 0.02);

  boot(put, foot, toe);

  if (right) {
    // Thigh rig and sheathed skinning knife.
    for (const y of [0.772, 0.69]) {
      const [rx, rz, , cz] = spline(LEG, y - 0.01) as [number, number, number, number];
      put(band([X, cz], y, 0.021, rx + 0.0035, rz + 0.0035, M.leatherDark, { edge: M.leatherLight, segments: 18, slant: -0.004 }), skin, 45);
    }
    const knife: V3 = [X + 0.094, 0.725, 0.006], rot: V3 = [deg(6), 0, deg(2)];
    put(place(loft([[0.07, 0.012, 0.024, 0, 0, 3], [-0.05, 0.01, 0.02, 0, 0, 3], [-0.1, 0.004, 0.006, 0, 0, 2]], 10, 5, (_i, j) => (j < 1 ? M.brass : M.leather)), { at: knife, rot }), thigh, 40);
    put(place(loft([[0.158, 0.0115, 0.0145, 0, -0.002, 2.4], [0.142, 0.013, 0.017, 0, 0, 2.4], [0.09, 0.009, 0.012, 0, 0, 2.4], [0.082, 0.013, 0.029, 0, 0, 3], [0.07, 0.013, 0.029, 0, 0, 3]], 8, 8,
      (_i, j) => (j < 1 || j > 5 ? M.brass : j % 2 ? M.boneShade : M.bone)), { at: knife, rot }), thigh, 38);
  } else {
    // Bindings wound round the other thigh.
    for (let k = 0; k < 4; k++) {
      const y = 0.724 - k * 0.0215, [rx, rz, , cz] = spline(LEG, y - 0.011) as [number, number, number, number];
      put(band([X, cz], y, 0.022, rx + 0.0035 + 0.0012 * (k % 2), rz + 0.0035 + 0.0012 * (k % 2), k % 2 ? M.linen : M.ochreDull, { segments: 18, slant: 0.009, slantTo: 0.6 + k * 0.35, thickness: 0.0035 }), skin, 55, 0.02);
    }
    put(strand([[X + 0.07, 0.69, -0.03], [X + 0.083, 0.676, -0.032], [X + 0.085, 0.645, -0.03], [X + 0.08, 0.61, -0.026]], 6, 6, (v) => [0.008 - 0.002 * v, 0.0022], M.linen, [0, 0, 1]), skin, 50);
  }
}

function boot(put: (p: Part, s: number | SkinFn, crease: number, jitter?: number) => void, foot: number, toe: number): void {
  const last: ReadonlyArray<readonly number[]> = [
    // t, z, half width, top y
    [0, 0.076, 0.021, 0.062], [0.12, 0.062, 0.0375, 0.098], [0.32, 0.016, 0.0435, 0.135], [0.5, -0.045, 0.0445, 0.096],
    [0.68, -0.105, 0.05, 0.066], [0.86, -0.165, 0.0445, 0.052], [1, -0.2, 0.024, 0.036],
  ];
  const ring = (grow: number, bottom: number, lid: number | null) => (v: number, t: number): V3 => {
    const [z, w, top] = spline(last, v) as [number, number, number];
    const ty = lid ?? top;
    const [x, y] = superellipse(t, w + grow, (ty - bottom) / 2, lid === null ? 2.5 : 5);
    const spring = smooth(-0.12, -0.21, z) * 0.012;
    // Creases where the toes bend.
    const flex = lid === null ? 1 + 0.03 * Math.sin(z * 260) * bump(z, -0.1, 0.03) * Math.max(0, Math.sin(t)) : 1;
    return [X + 0.004 + x, (ty + bottom) / 2 + y * flex + spring, z + (v - 0.5) * -grow * 2.4];
  };
  const skin = footSkin(foot, toe);
  put(tube(14, 13, ring(0, 0.02, null), M.leather), skin, 62, 0.02);
  put(tube(12, 9, ring(0.0065, 0.008, 0.026), M.leatherLight), skin, 38);
  put(tube(12, 9, ring(0.0055, 0.0, 0.013), (_i, j) => (j < 3 ? M.leatherDark : M.sole)), skin, 35);
  const over = (from: number, to: number, a0: number, lift: number) => (u: number, v: number): V3 => {
    const [z, w, top] = spline(last, mix(from, to, v)) as [number, number, number];
    const [x, y] = superellipse(mix(deg(a0), deg(180 - a0), u), w + lift, (top - 0.02) / 2 + lift, 2.5);
    return [X + 0.004 + x, (top + 0.02) / 2 + y + smooth(-0.12, -0.21, z) * 0.012, z - (v > 0.99 && to === 1 ? lift : 0)];
  };
  // Toe cap, instep strap and heel counter.
  put(shell(9, 4, over(0.76, 1, 4, 0.0035), { thickness: 0.004, lean: true, face: M.hide, edge: M.leatherDark, edgeU: 0.05, edgeV: 0.16, centre: [X, 0.02, -0.15] }), toe, 40, 0.02);
  put(shell(10, 3, over(0.43, 0.56, 2, 0.003), { thickness: 0.005, lean: true, face: M.leatherDark, edge: M.leatherLight, edgeU: 0.03, edgeV: 0.16, centre: [X, 0.03, -0.03] }), foot, 40);
  put(stitches((t) => over(0.72, 0.72, 10, 0.0005)(t, 0), (p) => [p[0] - X, p[1] - 0.03, 0], 9, M.sinew, 0.007, 0.0014), foot, 40);
  put(shell(8, 3, (u, v) => {
    const a = mix(deg(12), deg(168), u);
    return [X + 0.003 + Math.cos(a) * 0.0455, mix(0.1 - 0.02 * Math.abs(Math.cos(a)), 0.026, v), 0.026 + Math.sin(a) * mix(0.046, 0.054, v)];
  }, { thickness: 0.004, lean: true, face: M.leatherDark, edge: M.leather, edgeU: 0.06, edgeV: 0.12, centre: [X, 0.06, 0.02] }), foot, 42);
}
