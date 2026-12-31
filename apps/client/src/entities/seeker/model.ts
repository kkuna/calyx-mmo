import type * as THREE from 'three';
import {
  B, BOW_AT, BOW_HINGE, BOW_RISER, BOW_TILT, FOREARM, HIP_X, SHOULDER, UPPER_ARM,
} from './skeleton';
import {
  SkinnedMeshBuilder, boss, clamp, loft, mirror, mix, ngon, place, shell, smooth, spline, superellipse, surface, sweep, tube,
} from './geometry';
import type { Part, SkinFn, Surface, V3 } from './geometry';

/* ---------------------------------------------------------------- palette */

export const VERMILION = 0xc8351a;
export const RUST = 0x8a2a17;
export const GOLD = 0xe0a83e;

const M = {
  vermilion: surface(VERMILION, 0.82),
  rust: surface(RUST, 0.86),
  hoodLining: surface(0x3a1512, 0.95),
  gold: surface(GOLD, 0.36, 0.55),
  ivory: surface(0xe9dcc0, 0.52),
  ivoryShade: surface(0xc9b893, 0.6),
  copper: surface(0xc0693a, 0.36, 0.6),
  navy: surface(0x26334a, 0.84),
  navyLight: surface(0x35475f, 0.8),
  charcoal: surface(0x1f2632, 0.88),
  leather: surface(0x74472a, 0.68),
  leatherDark: surface(0x432a1e, 0.74),
  leatherLight: surface(0x9c6a3f, 0.66),
  steel: surface(0x39414d, 0.42, 0.55),
  skin: surface(0xb67a54, 0.62),
  skinShade: surface(0x99603f, 0.66),
  hair: surface(0x2c1a15, 0.7),
  eye: surface(0xf1e9da, 0.4),
  iris: surface(0x1f4f52, 0.3),
  glow: surface(0x22e6d2, 0.35, 0, 2.6),
  glowSoft: surface(0x22e6d2, 0.4, 0, 1.3),
} satisfies Record<string, Surface>;

const TAU = Math.PI * 2;
const deg = (d: number): number => (d * Math.PI) / 180;

/* ------------------------------------------------------------ skin weights */

const torsoSkin: SkinFn = (_x, y) => {
  const a = smooth(0.99, 1.12, y);
  const b = smooth(1.13, 1.31, y);
  return [[B.hips, 1 - a], [B.spine, a * (1 - b)], [B.chest, a * b]];
};

const legSkin = (thigh: number, shin: number): SkinFn => (_x, y) => {
  const t = smooth(0.555, 0.445, y);
  const h = smooth(0.84, 0.97, y) * 0.65;
  return [[thigh, (1 - t) * (1 - h)], [shin, t], [B.hips, (1 - t) * h]];
};

const armSkin = (arm: number, fore: number, clav: number): SkinFn => (_x, y) => {
  const t = smooth(1.185, 1.095, y);
  const c = smooth(1.39, 1.48, y) * 0.5;
  return [[arm, (1 - t) * (1 - c)], [fore, t], [clav, c]];
};

const footSkin = (foot: number, toe: number): SkinFn => (_x, _y, z) => {
  const t = smooth(-0.095, -0.15, z);
  return [[foot, 1 - t], [toe, t]];
};

const skirtSkin: SkinFn = (x, y) => {
  const d = smooth(0.99, 0.74, y) * 0.78;
  const r = smooth(-0.07, 0.07, x);
  return [[B.hips, 1 - d], [B.thighR, d * r], [B.thighL, d * (1 - r)]];
};

const mantleSkin: SkinFn = (x) => {
  const c = smooth(0.09, 0.2, Math.abs(x)) * 0.55;
  const a = smooth(0.18, 0.29, Math.abs(x)) * 0.4;
  const [clav, arm] = x > 0 ? [B.clavR, B.armR] : [B.clavL, B.armL];
  return [[B.chest, 1 - c - a], [clav, c], [arm, a]];
};

const blend = (...w: Array<readonly [number, number]>): SkinFn => () => w;

/* ---------------------------------------------------------- body surfaces */

/** [y, rx, rz, cx, cz, n] */
const TORSO: ReadonlyArray<readonly number[]> = [
  [0.86, 0.1, 0.085, 0, 0.008, 2.2],
  [0.9, 0.152, 0.108, 0, 0.012, 2.3],
  [0.96, 0.166, 0.118, 0, 0.014, 2.3],
  [1.02, 0.15, 0.108, 0, 0.008, 2.3],
  [1.09, 0.126, 0.095, 0, 0.0, 2.3],
  [1.16, 0.134, 0.101, 0, -0.004, 2.4],
  [1.25, 0.16, 0.114, 0, -0.006, 2.5],
  [1.34, 0.18, 0.117, 0, -0.002, 2.6],
  [1.41, 0.17, 0.103, 0, 0.004, 2.5],
  [1.45, 0.12, 0.085, 0, 0.008, 2.2],
  [1.485, 0.066, 0.066, 0, 0.01, 2],
];

function onTorso(theta: number, y: number, lift: number): V3 {
  const [rx, rz, cx, cz, n] = spline(TORSO, y) as [number, number, number, number, number];
  const [x, z] = superellipse(theta, rx + lift, rz + lift, n);
  return [cx + x, y, cz + z];
}

/** Strap laid over the torso along keyed (t, thetaDeg, y). */
function strap(
  keys: ReadonlyArray<readonly number[]>, width: number, lift: number, rows: number, face: Surface, edge?: Surface,
): Part {
  return shell(
    rows, edge ? 4 : 1,
    (u, v) => {
      const p = spline(keys, u);
      const e = 0.01;
      const a = spline(keys, Math.max(0, u - e)), b = spline(keys, Math.min(1, u + e));
      const da = deg(b[0]! - a[0]!) * 0.14, dy = b[1]! - a[1]!;
      const l = Math.hypot(da, dy) || 1;
      const o = (v - 0.5) * width;
      return onTorso(deg(p[0]!) + ((-dy / l) * o) / 0.14, p[1]! + (da / l) * o, lift);
    },
    edge
      ? { thickness: 0.007, face, edge, edgeU: 0.001, edgeV: 0.16, bead: 1.2, centre: [0, 1.2, 0] }
      : { thickness: 0.007, face, centre: [0, 1.2, 0] },
  );
}

interface CuffPlate {
  axis: [number, number];
  top: number;
  bottom: number;
  /** Radius (x, z) at top and bottom. */
  r0: [number, number];
  r1: [number, number];
  /** Centre direction and half-width, degrees. */
  dir: number;
  spread0: number;
  spread1: number;
  /** Downward point of the lower edge / upward point of the upper edge. */
  point?: number;
  peak?: number;
  bulge?: number;
}

/** Armour plate wrapped round a vertical limb. */
function cuffPlate(p: CuffPlate, nu = 7, nv = 5, face: Surface = M.ivory, edge: Surface = M.copper): Part {
  return shell(
    nu, nv,
    (u, v) => {
      const s = u * 2 - 1;
      const a = deg(p.dir) + deg(mix(p.spread0, p.spread1, v)) * s;
      const crest = 1 - Math.abs(s);
      const y = mix(p.top + (p.peak ?? 0) * crest, p.bottom - (p.point ?? 0) * crest, v);
      const swell = 1 + (p.bulge ?? 0) * Math.sin(v * Math.PI) + 0.05 * crest * crest;
      return [
        p.axis[0] + Math.cos(a) * mix(p.r0[0], p.r1[0], v) * swell,
        y,
        p.axis[1] + Math.sin(a) * mix(p.r0[1], p.r1[1], v) * swell,
      ];
    },
    {
      thickness: 0.009, face, back: M.leatherDark, edge, edgeU: 0.09, edgeV: 0.07, bead: 1.55,
      centre: [p.axis[0], (p.top + p.bottom) / 2, p.axis[1]],
    },
  );
}

/** Glowing power cell set into a copper bezel; faces +Z before placement. */
function powerCell(r: number, sides = 6, glow: Surface = M.glow): Part[] {
  return [
    boss(ngon(sides, r * 1.5, r * 1.5, Math.PI / 6), r * 0.7, 0.18, M.copper, M.steel),
    place(boss(ngon(sides, r, r, Math.PI / 6), r * 0.6, 0.35, glow), { at: [0, 0, r * 0.5] }),
  ];
}

/* ---------------------------------------------------------------- builders */

function buildTorso(b: SkinnedMeshBuilder): void {
  b.add(loft(TORSO, 20, 18, (_i, j) => (j < 7 ? M.charcoal : M.navy)), torsoSkin, 70);

  // Fitted leather jerkin with a stepped hem and stitched side seams.
  b.add(shell(24, 8, (u, v) => {
    const th = u * TAU;
    const front = Math.max(0, -Math.sin(th));
    const y = mix(1.335 + 0.03 * front, 1.035 - 0.025 * front, v);
    return onTorso(th, y, 0.011 + 0.004 * v);
  }, {
    thickness: 0.006, closedU: true, centre: [0, 1.18, 0], edge: M.leatherLight, edgeV: 0.05, bead: 1.4,
    face: (i) => (i % 6 === 0 ? M.leatherDark : M.leather),
  }), torsoSkin, 50, 0.03);

  // Front lacing.
  for (let k = 0; k < 4; k++) {
    const p = onTorso(deg(270), 1.115 + k * 0.052, 0.021);
    b.add(place(boss([[-0.026, 0], [-0.02, 0.0065], [0.02, 0.0065], [0.026, 0], [0.02, -0.0065], [-0.02, -0.0065]], 0.006, 0.2, M.gold),
      { at: p, rot: [0, Math.PI, 0] }), torsoSkin, 20);
  }

  // Bandolier across the chest, carrying two small charge cells.
  const sash = [[0, 318, 1.42], [0.35, 285, 1.32], [0.7, 243, 1.17], [1, 205, 1.045]] as const;
  b.add(strap(sash, 0.044, 0.022, 14, M.leatherDark, M.leatherLight), torsoSkin, 35);
  for (const [th, y] of [[284, 1.318], [262, 1.243]] as const) {
    const p = onTorso(deg(th), y, 0.027);
    for (const c of powerCell(0.0105)) {
      b.add(place(c, { at: p, rot: [0, Math.PI + deg(270 - th) * 0.8, 0] }), torsoSkin, 20);
    }
  }

  // Sternum plate tying the right pauldron to the harness.
  b.add(shell(6, 5, (u, v) => {
    const s = u * 2 - 1;
    const th = deg(mix(308, 300, v) + s * mix(24, 13, v));
    return onTorso(th, mix(1.405 + 0.012 * s, 1.285 - 0.02 * (1 - Math.abs(s)), v), 0.03);
  }, { thickness: 0.01, face: M.ivory, edge: M.copper, edgeU: 0.09, edgeV: 0.09, back: M.leatherDark, centre: [0, 1.33, 0] }),
  torsoSkin, 24, 0.02);
}

function buildBelt(b: SkinnedMeshBuilder): void {
  const hips: SkinFn = blend([B.hips, 1]);
  b.add(shell(24, 4, (u, v) => onTorso(u * TAU, mix(1.05, 0.998, v), 0.03), {
    thickness: 0.009, closedU: true, face: M.leatherDark, edge: M.leatherLight, edgeV: 0.14, bead: 1.25, centre: [0, 1.02, 0],
  }), hips, 40);
  // Slung second belt, dropping to the right hip.
  b.add(shell(24, 4, (u, v) => {
    const th = u * TAU;
    return onTorso(th, 0.985 - 0.036 * Math.cos(th) - mix(0, 0.034, v), 0.037);
  }, { thickness: 0.008, closedU: true, face: M.leather, edge: M.leatherLight, edgeV: 0.16, bead: 1.25, centre: [0, 0.97, 0] }), hips, 40);

  // Triangular buckle with a live cell.
  const at = onTorso(deg(270), 1.024, 0.038);
  b.add(place(boss([[-0.042, 0.027], [0.042, 0.027], [0.052, 0.01], [0, -0.05], [-0.052, 0.01]], 0.013, 0.16, M.gold, M.ivory), { at, rot: [0, Math.PI, 0] }), hips, 20);
  b.add(place(boss(ngon(3, 0.017, 0.017, -Math.PI / 2), 0.012, 0.3, M.glow), { at: [at[0], at[1] - 0.003, at[2] - 0.009], rot: [0, Math.PI, 0] }), hips, 20);

  // Leather pouches: one swinging at the right hip, two fixed at the back-left.
  const pouch = (w: number, h: number, d: number): Part[] => [
    tube(8, 5, (v, t) => {
      const k = [0.82, 1, 1.06, 1, 0.72, 0.4][Math.round(v * 5)]!;
      const [x, z] = superellipse(t, w * k, d * k, 3.2);
      return [x, -v * h, z];
    }, M.leather),
    shell(4, 4, (u, v) => {
      const s = u * 2 - 1;
      const y = v < 0.3 ? 0.008 : 0.008 - ((v - 0.3) / 0.7) * h * (0.62 - 0.16 * s * s);
      return [s * w * 1.02, y, v < 0.3 ? mix(-d, d, v / 0.3) * 0.9 : d * 1.06];
    }, { thickness: 0.006, face: M.leatherDark, edge: M.leatherLight, edgeU: 0.1, edgeV: 0.1, centre: [0, -h / 2, 0] }),
    place(boss(ngon(6, 0.009), 0.007, 0.3, M.gold), { at: [0, -h * 0.42, d * 1.13] }),
  ];
  for (const p of pouch(0.045, 0.105, 0.028)) b.add(place(p, { at: [0.2, 0.952, 0.02], rot: [0, deg(82), 0] }), B.pouch, 45);
  for (const p of pouch(0.036, 0.075, 0.024)) b.add(place(p, { at: [-0.15, 0.964, 0.094], rot: [0, deg(-50), 0] }), hips, 45);

  // Twin glass energy canisters on the left hip.
  for (const [z, s] of [[-0.045, 1], [-0.005, 0.86]] as const) {
    const y = 0.965;
    b.add(place(loft([[-0.055, 0.012, 0.012, 0, 0, 2], [-0.047, 0.018, 0.018, 0, 0, 2], [0.047, 0.018, 0.018, 0, 0, 2], [0.055, 0.012, 0.012, 0, 0, 2]], 8, 9,
      (_i, j) => (j > 2 && j < 6 ? M.glow : j < 2 || j > 6 ? M.copper : M.steel)), { at: [-0.213, y, z], scale: s, rot: [0, 0, deg(-7)] }), hips, 35);
  }

  // Split coat skirts; longer on the left to echo the cloak.
  const panel = (from: number, to: number, top: number, bottom: number, tip: number, flare: number, lift: number): void => {
    b.add(shell(8, 9, (u, v) => {
      const th = deg(mix(from, to, u) + (mix(from, to, u) - (from + to) / 2) * 0.12 * v);
      const y = mix(top, bottom - tip * (1 - Math.abs(u * 2 - 1)), v);
      const [x, z] = superellipse(th, mix(0.172, 0.172 + flare, v) + lift, mix(0.122, 0.122 + flare, v) + lift, 2.3);
      const pleat = 1 + 0.035 * v * Math.cos(u * TAU * 2.5);
      return [x * pleat, y, 0.012 + z * pleat];
    }, { thickness: 0.007, face: (_i, j) => (j > 6 ? M.navyLight : M.navy), back: M.charcoal, edge: M.gold, edgeU: 0.035, edgeV: 0.022, bead: 1.3, centre: [0, 0.85, 0.01] }), skirtSkin, 50);
  };
  panel(195, 262, 0.99, 0.665, 0.04, 0.05, 0.016);
  panel(278, 345, 0.99, 0.735, 0.035, 0.045, 0.016);
  panel(110, 200, 1.0, 0.64, 0.05, 0.055, 0.01);
  panel(-20, 100, 1.0, 0.72, 0.05, 0.05, 0.01);
}

function buildLeg(b: SkinnedMeshBuilder, side: 1 | -1): void {
  const right = side > 0;
  const [thigh, shin, foot, toe] = right
    ? [B.thighR, B.shinR, B.footR, B.toeR] : [B.thighL, B.shinL, B.footL, B.toeL];
  const skin = legSkin(thigh, shin);
  const X = HIP_X;
  const put = (p: Part, s: number | SkinFn, crease: number, jitter = 0): void => {
    b.add(right ? p : mirror(p), s, crease, jitter);
  };
  // Trouser, with quilted knees gathering into the boot.
  put(loft([
    [0.95, 0.076, 0.094, X - 0.006, 0.012, 2.2], [0.88, 0.087, 0.102, X - 0.002, 0.012, 2.2],
    [0.78, 0.08, 0.092, X, 0.002, 2.2], [0.66, 0.067, 0.077, X, -0.004, 2.2],
    [0.56, 0.056, 0.064, X, -0.004, 2.2], [0.5, 0.054, 0.06, X, -0.004, 2.3],
    [0.43, 0.055, 0.064, X, 0.008, 2.2], [0.33, 0.052, 0.06, X, 0.013, 2.1], [0.24, 0.043, 0.047, X, 0.008, 2],
  ], 14, 18, M.charcoal), skin, 70);

  // Boot shaft with folded cuff and straps.
  put(loft([
    [0.375, 0.058, 0.066, X, 0.011, 2.1], [0.31, 0.06, 0.067, X, 0.013, 2.1], [0.2, 0.05, 0.054, X, 0.009, 2.1],
    [0.12, 0.045, 0.05, X, 0.003, 2.2], [0.06, 0.046, 0.056, X, -0.004, 2.3],
  ], 14, 9, M.leather), skin, 60, 0.02);
  put(shell(14, 4, (u, v) => {
    const th = u * TAU;
    const [x, z] = superellipse(th, mix(0.06, 0.067, v), mix(0.068, 0.076, v), 2.1);
    return [X + x, mix(0.392, 0.332 - 0.018 * Math.abs(Math.cos(th)), v), 0.012 + z];
  }, { thickness: 0.007, closedU: true, face: M.leatherLight, edge: M.leatherDark, edgeV: 0.12, centre: [X, 0.36, 0.012] }), shin, 45);
  for (const y of [0.235, 0.15]) {
    put(shell(12, 1, (u, v) => {
      const [x, z] = superellipse(u * TAU, 0.0565 - (0.235 - y) * 0.06, 0.061 - (0.235 - y) * 0.05, 2.1);
      return [X + x, y - v * 0.022, 0.0095 + z];
    }, { thickness: 0.006, closedU: true, face: M.leatherDark, centre: [X, y, 0.01] }), shin, 45);
    put(place(boss([[-0.013, 0.013], [0.013, 0.013], [0.013, -0.013], [-0.013, -0.013]], 0.008, 0.25, M.copper),
      { at: [X + 0.062, y - 0.011, 0.014], rot: [0, Math.PI / 2, 0] }), shin, 20);
  }

  // Foot: shaped upper, stacked sole, plated toe.
  const last: ReadonlyArray<readonly number[]> = [
    // t, z, half width, top y
    [0, 0.074, 0.02, 0.06], [0.12, 0.06, 0.037, 0.09], [0.32, 0.015, 0.043, 0.125], [0.5, -0.045, 0.045, 0.09],
    [0.68, -0.105, 0.051, 0.064], [0.86, -0.165, 0.045, 0.05], [1, -0.2, 0.024, 0.036],
  ];
  const footRing = (grow: number, bottom: number, lid: number | null) => (v: number, t: number): V3 => {
    const [z, w, top] = spline(last, v) as [number, number, number];
    const ty = lid ?? top;
    const [x, y] = superellipse(t, w + grow, (ty - bottom) / 2, lid === null ? 2.6 : 5);
    const spring = smooth(-0.12, -0.21, z) * 0.012;
    return [X + 0.004 + x, (ty + bottom) / 2 + y + spring, z + (v - 0.5) * -grow * 2.4];
  };
  put(tube(12, 10, footRing(0, 0.02, null), M.leather), footSkin(foot, toe), 60, 0.02);
  put(tube(12, 10, footRing(0.007, 0.0, 0.024), (_i, j) => (j < 3 ? M.charcoal : M.leatherDark)), footSkin(foot, toe), 35);
  put(shell(6, 4, (u, v) => {
    const z = mix(-0.125, -0.206, v);
    const [zz, w, top] = spline(last, mix(0.74, 1, v)) as [number, number, number];
    const t = mix(deg(12), deg(168), u);
    const [x, y] = superellipse(t, w + 0.006, (top - 0.014) / 2 + 0.004, 2.5);
    return [X + 0.004 + x, (top + 0.022) / 2 + y + smooth(-0.12, -0.21, z) * 0.012, Math.min(zz, z)];
  }, { thickness: 0.006, face: M.ivory, edge: M.copper, edgeU: 0.08, edgeV: 0.16, centre: [X, 0.02, -0.15] }), toe, 28);

  // Two-stage greave + pointed knee cop.
  put(cuffPlate({ axis: [X, 0.004], top: 0.405, bottom: 0.255, r0: [0.069, 0.081], r1: [0.063, 0.071], dir: 270, spread0: 66, spread1: 56, peak: 0.035, point: 0.03, bulge: 0.04 }), shin, 24, 0.02);
  put(cuffPlate({ axis: [X, 0.004], top: 0.268, bottom: 0.125, r0: [0.06, 0.068], r1: [0.054, 0.06], dir: 270, spread0: 58, spread1: 44, point: 0.025 }), shin, 24, 0.02);
  put(cuffPlate({ axis: [X, -0.002], top: 0.54, bottom: 0.468, r0: [0.054, 0.061], r1: [0.055, 0.064], dir: 270, spread0: 34, spread1: 44, peak: 0.024, point: 0.022, bulge: 0.08 }, 6, 4), blend([thigh, 0.5], [shin, 0.5]), 24, 0.02);
  for (const c of powerCell(0.0095, 4)) put(place(c, { at: [X, 0.352, -0.082], rot: [deg(-4), Math.PI, 0] }), shin, 20);

  if (right) {
    // Thigh rig: two straps and a sheathed salvage knife.
    for (const y of [0.78, 0.68]) {
      b.add(shell(14, 1, (u, v) => {
        const [x, z] = superellipse(u * TAU, y > 0.7 ? 0.084 : 0.073, y > 0.7 ? 0.096 : 0.083, 2.2);
        return [X + x, y - v * 0.024, z];
      }, { thickness: 0.006, closedU: true, face: M.leather, centre: [X, y, 0] }), skin, 45);
    }
    const knife: V3 = [X + 0.098, 0.72, -0.004];
    b.add(place(loft([[0.07, 0.012, 0.024, 0, 0, 3], [-0.05, 0.01, 0.02, 0, 0, 3], [-0.095, 0.004, 0.006, 0, 0, 2]], 8, 4, M.leatherDark), { at: knife, rot: [deg(5), 0, 0] }), thigh, 35);
    b.add(place(loft([[0.155, 0.011, 0.014, 0, -0.002, 2.4], [0.14, 0.013, 0.017, 0, 0, 2.4], [0.09, 0.009, 0.012, 0, 0, 2.4], [0.082, 0.013, 0.031, 0, 0, 3], [0.068, 0.013, 0.031, 0, 0, 3]], 8, 7,
      (_i, j) => (j < 1 ? M.copper : j < 5 ? M.ivoryShade : M.copper)), { at: knife, rot: [deg(5), 0, 0] }), thigh, 35);
  } else {
    // Left tasset, the armour's one hint of asymmetry below the waist.
    b.add(mirror(cuffPlate({ axis: [X, 0], top: 0.85, bottom: 0.7, r0: [0.127, 0.134], r1: [0.134, 0.141], dir: 332, spread0: 34, spread1: 26, point: 0.045 })), blend([thigh, 0.85], [B.hips, 0.15]), 24, 0.02);
  }
}

function buildArm(b: SkinnedMeshBuilder, side: 1 | -1): void {
  const right = side > 0;
  const [clav, arm, fore, hand] = right
    ? [B.clavR, B.armR, B.foreR, B.handR] : [B.clavL, B.armL, B.foreL, B.handL];
  const [X, Y] = SHOULDER;
  const elbow = Y - UPPER_ARM;
  const wrist = elbow - FOREARM;
  const put = (p: Part, s: number | SkinFn, crease: number, jitter = 0): void => {
    b.add(right ? p : mirror(p), s, crease, jitter);
  };
  b.occlusionShift = side * 0.32;
  put(loft([
    [Y + 0.048, 0.03, 0.036, X - 0.014, 0, 2], [Y + 0.03, 0.05, 0.056, X - 0.01, 0, 2.1], [Y - 0.02, 0.058, 0.064, X - 0.002, 0, 2.2],
    [Y - 0.1, 0.05, 0.056, X, 0, 2.1], [Y - 0.2, 0.043, 0.048, X, 0.002, 2.1], [elbow, 0.041, 0.045, X, 0.004, 2.2],
    [elbow - 0.05, 0.044, 0.048, X, 0, 2.1], [elbow - 0.14, 0.038, 0.041, X, -0.002, 2.1], [wrist, 0.028, 0.032, X, -0.002, 2.2],
  ], 12, 18, (_i, j) => (j === 7 ? M.navyLight : M.navy)), armSkin(arm, fore, clav), 70);

  // Leather vambrace base with wrap ridges.
  put(loft([
    [elbow - 0.045, 0.049, 0.053, X, -0.001, 2.1], [elbow - 0.12, 0.046, 0.049, X, -0.002, 2.1], [wrist + 0.03, 0.036, 0.04, X, -0.002, 2.2], [wrist + 0.008, 0.037, 0.041, X, -0.002, 2.2],
  ], 12, 8, (_i, j) => (j % 3 === 1 ? M.leatherDark : M.leather), (_t, y) => 1 + 0.035 * Math.sin(y * 210)), fore, 50);

  // Layered bone-ivory bracer on the outer face; the bow arm (L) carries the bigger, powered one.
  const grow = right ? 0 : 0.006;
  put(cuffPlate({ axis: [X, -0.002], top: elbow - 0.03, bottom: elbow - 0.14, r0: [0.062 + grow, 0.066 + grow], r1: [0.055 + grow, 0.058 + grow], dir: 350, spread0: 78, spread1: 62, peak: right ? 0.02 : 0.05, point: 0.02 }), fore, 24, 0.02);
  put(cuffPlate({ axis: [X, -0.002], top: elbow - 0.128, bottom: wrist + 0.012, r0: [0.053 + grow, 0.055 + grow], r1: [0.047 + grow, 0.05 + grow], dir: 350, spread0: 62, spread1: 52, point: 0.014 }), fore, 24, 0.02);
  const cells = right ? [0.085] : [0.065, 0.1, 0.165];
  for (const d of cells) {
    for (const c of powerCell(right ? 0.0095 : 0.0105)) {
      put(place(c, { at: [X + mix(0.071, 0.058, (d - 0.06) / 0.12) + grow, elbow - d, -0.011], rot: [0, deg(98), deg(-4)] }), fore, 20);
    }
  }

  // Glove: palm, knuckle guard, and individually curled fingers.
  const inward = -1;
  put(loft([
    [wrist + 0.014, 0.027, 0.031, X, -0.002, 2.3], [wrist - 0.02, 0.023, 0.036, X, -0.004, 2.6], [wrist - 0.06, 0.021, 0.042, X - 0.002, -0.004, 2.8], [wrist - 0.09, 0.016, 0.038, X - 0.004, -0.004, 2.8],
  ], 10, 5, M.leatherDark), hand, 55);
  put(cuffPlate({ axis: [X, -0.004], top: wrist - 0.018, bottom: wrist - 0.078, r0: [0.026, 0.034], r1: [0.024, 0.038], dir: 0, spread0: 52, spread1: 56, point: 0.006 }, 5, 4), hand, 28);
  for (let f = 0; f < 4; f++) {
    const z = -0.033 + f * 0.0195;
    const l = [0.92, 1.04, 1, 0.82][f]!;
    const y = wrist - 0.082;
    put(sweep([
      [0, X - 0.003, y, z, 0.0095, 0.0105],
      [0.4, X - 0.005 + inward * 0.004, y - 0.036 * l, z, 0.0092, 0.01],
      [0.75, X - 0.005 + inward * 0.02, y - 0.064 * l, z, 0.0085, 0.0092],
      [1, X - 0.005 + inward * 0.043, y - 0.074 * l, z, 0.0062, 0.007],
    ], 6, 5, [0, 0, 1], (_i, j) => (j > 2 ? M.skinShade : M.leatherDark)), hand, 60);
  }
  put(sweep([
    [0, X - 0.006, wrist - 0.018, -0.026, 0.012, 0.012],
    [0.5, X - 0.016, wrist - 0.052, -0.054, 0.0105, 0.011],
    [1, X - 0.026, wrist - 0.088, -0.056, 0.007, 0.0075],
  ], 6, 5, [0, 0, 1], (_i, j) => (j > 3 ? M.skinShade : M.leatherDark)), hand, 60);
  b.occlusionShift = 0;
}

/** Stacked half-moon shoulder armour: the right-hand mass that balances the cloak. */
function buildPauldron(b: SkinnedMeshBuilder): void {
  const S: V3 = [SHOULDER[0] - 0.012, SHOULDER[1] - 0.008, 0];
  const plate = (from: number, to: number, r0: number, r1: number, depth: number, span: number, point: number): Part =>
    shell(8, 5, (u, v) => {
      const s = u * 2 - 1;
      const q = deg(span) * s;
      const crest = 1 - Math.abs(s);
      const p = deg(mix(from, to + point * crest, v));
      const r = mix(r0, r1, v * v) * (0.55 + 0.45 * Math.cos(q));
      return [S[0] + Math.sin(p) * r, S[1] + Math.cos(p) * r, Math.sin(q) * depth * mix(0.92, 1.05, v)];
    }, {
      thickness: 0.012, face: (_i, j) => (j < 1 ? M.ivoryShade : M.ivory), back: M.leatherDark, edge: M.copper,
      edgeU: 0.055, edgeV: 0.1, bead: 1.5, centre: S,
    });
  b.add(plate(74, 116, 0.093, 0.128, 0.093, 62, 9), blend([B.armR, 0.85], [B.clavR, 0.15]), 22, 0.02);
  b.add(plate(38, 86, 0.101, 0.142, 0.109, 66, 8), blend([B.armR, 0.5], [B.clavR, 0.5]), 22, 0.02);
  b.add(plate(-34, 52, 0.088, 0.146, 0.12, 68, 10), blend([B.clavR, 0.75], [B.chest, 0.15], [B.armR, 0.1]), 22, 0.02);
  // Upswept collar fin guarding the neck.
  b.add(shell(6, 4, (u, v) => {
    const s = u * 2 - 1;
    return [S[0] - 0.07 + 0.03 * v + 0.012 * s * s, S[1] + 0.066 + v * (0.074 - 0.03 * s * s) + 0.012 * s, s * mix(0.092, 0.07, v) + 0.014];
  }, { thickness: 0.01, face: M.ivory, edge: M.copper, edgeU: 0.07, edgeV: 0.14, back: M.ivoryShade, centre: [0, S[1], 0] }), blend([B.clavR, 0.75], [B.chest, 0.25]), 22);
  const skin = blend([B.clavR, 0.75], [B.chest, 0.15], [B.armR, 0.1]);
  const a = deg(24);
  for (const c of powerCell(0.016)) {
    b.add(place(c, { at: [S[0] + Math.sin(a) * 0.121, S[1] + Math.cos(a) * 0.121, 0.002], rot: [-Math.PI / 2, a, 0] }), skin, 20);
  }
  // Pale engraved chevrons read as hand-painted tribe marks from the side.
  for (const k of [-1, 1]) {
    b.add(place(boss(ngon(4, 0.0085), 0.009, 0.3, M.copper), {
      at: [S[0] + Math.sin(a) * 0.112, S[1] + Math.cos(a) * 0.112, k * 0.06], rot: [-Math.PI / 2, a, 0],
    }), skin, 20);
  }
}

/** Draped cowl: hugs the neck, falls over the left shoulder, cut short under the pauldron. */
function buildMantle(b: SkinnedMeshBuilder): void {
  const profile = [
    // s, rx, rz, y
    [0, 0.074, 0.08, 1.5], [0.12, 0.093, 0.1, 1.545], [0.28, 0.122, 0.126, 1.522], [0.45, 0.158, 0.144, 1.49],
    [0.64, 0.215, 0.154, 1.468], [0.82, 0.264, 0.16, 1.41], [1, 0.284, 0.166, 1.315],
  ] as const;
  const extent = (th: number): number => 0.77 - 0.23 * Math.cos(th) + 0.05 * Math.max(0, -Math.sin(th)) - 0.02 * Math.cos(th * 3);
  b.add(shell(32, 11, (u, v) => {
    const th = u * TAU;
    const s = v * extent(th);
    const [rx, rz, y] = spline(profile, s) as [number, number, number];
    const fold = 1 + 0.028 * smooth(0.1, 0.5, s) * Math.sin(th * 7 + s * 5) + 0.02 * smooth(0.02, 0.2, s) * Math.sin(th * 3 - 1.2);
    const [x, z] = superellipse(th, rx * fold, rz * fold, 2.15);
    return [x, y + 0.008 * Math.sin(th * 4 + 0.6) * smooth(0, 0.2, s) * (1 - s), z + 0.006];
  }, {
    thickness: 0.011, closedU: true, back: M.hoodLining, edge: M.gold, edgeV: 0.045, bead: 1.15, centre: [0, 1.36, 0.006],
    face: (_i, j) => (j < 2 ? M.rust : M.vermilion),
  }), mantleSkin, 75);

  // Brooch pinning the cloak at the left collarbone.
  const at: V3 = [-0.112, 1.418, -0.148];
  b.add(place(boss(ngon(6, 0.034, 0.034, 0), 0.014, 0.2, M.gold, M.ivory), { at, rot: [deg(-14), Math.PI + deg(22), 0] }), mantleSkin, 20);
  b.add(place(boss([[0, 0.02], [0.011, 0], [0, -0.02], [-0.011, 0]], 0.013, 0.35, M.glow), { at: [at[0] - 0.003, at[1] + 0.002, at[2] - 0.01], rot: [deg(-14), Math.PI + deg(22), 0] }), mantleSkin, 20);
}

function buildHead(b: SkinnedMeshBuilder): void {
  const headSkin: SkinFn = (_x, y) => {
    const t = smooth(1.5, 1.57, y);
    return [[B.head, t], [B.neck, 1 - t]];
  };
  b.add(loft([[1.6, 0.05, 0.054, 0, 0.008, 2], [1.52, 0.05, 0.053, 0, 0.012, 2], [1.45, 0.062, 0.062, 0, 0.012, 2]], 12, 4, M.charcoal), headSkin, 70);
  // Head: jaw to crown.
  b.add(loft([
    [1.79, 0.02, 0.026, 0, 0.004, 2], [1.775, 0.05, 0.064, 0, 0.003, 2], [1.735, 0.071, 0.09, 0, -0.001, 2.1], [1.695, 0.075, 0.097, 0, -0.004, 2.2],
    [1.655, 0.072, 0.095, 0, -0.008, 2.2], [1.61, 0.063, 0.086, 0, -0.016, 2.2], [1.575, 0.047, 0.066, 0, -0.032, 2.2], [1.553, 0.026, 0.034, 0, -0.054, 2],
  ], 16, 14, M.skin), B.head, 60);
  // Nose, brows, almond eyes.
  b.add(sweep([[0, 0, 1.692, -0.096, 0.007, 0.006], [0.6, 0, 1.662, -0.111, 0.0095, 0.009], [1, 0, 1.647, -0.107, 0.012, 0.008]], 6, 4, [1, 0, 0], M.skin), B.head, 50);
  for (const s of [-1, 1]) {
    b.add(sweep([[0, s * 0.012, 1.691, -0.1035, 0.0035, 0.003], [0.55, s * 0.032, 1.698, -0.0985, 0.0042, 0.0034], [1, s * 0.052, 1.69, -0.083, 0.002, 0.002]], 5, 4, [0, 1, 0], M.hair), B.head, 50);
    b.add(place(boss([[-0.0135, 0], [-0.005, 0.0068], [0.006, 0.006], [0.0135, 0.001], [0.005, -0.0055], [-0.006, -0.005]], 0.004, 0.25, M.hair, M.eye), { at: [s * 0.031, 1.677, -0.0945], rot: [0, Math.PI - s * 0.32, 0], scale: [s, 1, 1] }), B.head, 25);
    b.add(place(boss(ngon(6, 0.0052), 0.003, 0.2, M.iris), { at: [s * 0.0305, 1.6775, -0.0978], rot: [0, Math.PI - s * 0.32, 0] }), B.head, 25);
  }
  // Dust scarf over the lower face, dipping behind the ears.
  b.add(shell(18, 6, (u, v) => {
    const th = u * TAU;
    const front = Math.max(0, -Math.sin(th));
    const y = mix(1.618 + 0.045 * front * front, 1.5, v);
    const k = smooth(1.55, 1.63, y);
    const jaw = smooth(1.52, 1.56, y) * front;
    const [x, z] = superellipse(th, mix(0.066, 0.076, k), mix(0.07, 0.097, k) + 0.022 * jaw * (1 - k), 2.1);
    const beak = front ** 8 * 0.012 * smooth(1.59, 1.65, y);
    return [x, y + 0.004 * Math.sin(th * 5 + v * 4), z - mix(-0.004, 0.014, k) - beak];
  }, { thickness: 0.006, closedU: true, face: (_i, j) => (j === 1 ? M.navyLight : M.navy), back: M.charcoal, edge: M.navyLight, edgeV: 0.07, centre: [0, 1.57, 0] }), headSkin, 65);

  // Swept fringe escaping the hood.
  const locks = [[-0.052, 1.752, -0.034, 1.7], [-0.03, 1.766, -0.05, 1.704], [-0.006, 1.77, -0.02, 1.712], [0.02, 1.768, 0.012, 1.722], [0.044, 1.756, 0.05, 1.7]] as const;
  for (const [x0, y0, x1, y1] of locks) {
    b.add(sweep([[0, x0, y0, -0.07, 0.017, 0.008], [0.5, mix(x0, x1, 0.4), mix(y0, y1, 0.4), -0.103, 0.014, 0.006], [1, x1, y1, -0.106 + Math.abs(x1) * 0.2, 0.002, 0.002]], 5, 4, [1, 0, 0], M.hair), B.head, 40);
  }
  // Braid falling over the left collar, gold-banded.
  const braidSkin: SkinFn = (_x, y) => {
    const t = smooth(1.42, 1.36, y);
    return [[B.braid, 1 - t], [B.braidTip, t]];
  };
  b.add(tube(7, 22, (v, t) => {
    const [x, y, z] = spline([[0, -0.066, 1.575, -0.088], [0.3, -0.082, 1.49, -0.132], [0.65, -0.1, 1.38, -0.164], [1, -0.104, 1.262, -0.166]], v) as V3;
    const r = 0.0165 * (1 - 0.35 * v) * (0.8 + 0.32 * Math.abs(Math.sin(v * 27))) * (v > 0.94 ? 0.6 : 1);
    return [x + Math.cos(t) * r * 1.15, y, z + Math.sin(t) * r];
  }, (_i, j) => (j === 17 || j === 18 ? M.gold : M.hair)), braidSkin, 45);

  // Hood: a gothic arch swept back to a soft trailing peak. Its ridge is the hero's top silhouette.
  const rings = [
    // v, z, rx, ry, cy, peak
    [0, -0.118, 0.086, 0.128, 1.654, 0.12], [0.1, -0.106, 0.099, 0.142, 1.656, 0.15], [0.3, -0.045, 0.112, 0.15, 1.658, 0.17],
    [0.5, 0.025, 0.117, 0.146, 1.656, 0.18], [0.68, 0.078, 0.108, 0.128, 1.65, 0.2], [0.82, 0.122, 0.082, 0.098, 1.642, 0.24],
    [0.92, 0.165, 0.048, 0.058, 1.63, 0.26], [1, 0.226, 0.01, 0.014, 1.598, 0.1],
  ] as const;
  b.add(shell(28, 14, (u, v) => {
    const th = u * TAU + Math.PI / 2;
    const [z, rx, ry, cy, peak] = spline(rings, v) as [number, number, number, number, number];
    const [x, y] = superellipse(th, rx, ry, 2.15);
    const up = Math.max(0, Math.sin(th));
    const arch = 1 + peak * Math.pow(up, 9);
    const crease = 1 - 0.075 * smooth(0.12, 0.7, v) * Math.pow(Math.abs(Math.cos(th * 3.5 - v * 1.6 - Math.PI * 1.75)), 2.5) * (1 - up ** 12);
    // The opening rakes backwards toward the chin.
    const rake = (1 - v) * 0.035 * Math.sin(th);
    return [x * crease, cy + y * arch * crease, z - rake + 0.02 * (1 - v) * (1 - up) * 0.6];
  }, {
    thickness: 0.011, closedU: true, back: M.hoodLining, edge: M.gold, edgeV: 0.045, bead: 1.5, openEnd: true, centre: [0, 1.655, 0.02],
    face: (i, j) => (i === 0 || i === 27 ? (j < 10 ? M.gold : M.rust) : i === 1 || i === 26 ? M.rust : M.vermilion),
  }), B.head, 48);

  // Gold bead weighting the hood's peak.
  b.add(place(loft([[0.024, 0.006, 0.006, 0, 0, 2], [0.012, 0.0165, 0.0165, 0, 0, 2], [-0.008, 0.0175, 0.0175, 0, 0, 2], [-0.034, 0.003, 0.003, 0, 0, 2]], 8, 6, M.gold), { at: [0, 1.6, 0.226], rot: [deg(-62), 0, 0] }), B.head, 30);

  // Signal vane: a salvaged ear-piece with three swept blades on the left temple.
  const hub: V3 = [-0.121, 1.695, -0.012];
  b.add(place(boss(ngon(8, 0.034), 0.02, 0.2, M.copper, M.ivory), { at: hub, rot: [0, -Math.PI / 2, 0] }), B.head, 22);
  b.add(place(boss(ngon(6, 0.0145), 0.012, 0.3, M.glow), { at: [hub[0] - 0.017, hub[1], hub[2]], rot: [0, -Math.PI / 2, 0] }), B.head, 20);
  const blades = [[0.142, 0.17, 0.011], [0.078, 0.15, 0.0095], [0.02, 0.115, 0.008]] as const;
  for (const [rise, back, w] of blades) {
    b.add(sweep([
      [0, hub[0] - 0.007, hub[1] + 0.004, hub[2] + 0.01, 0.0035, w * 0.8],
      [0.45, hub[0] - 0.03, hub[1] + rise * 0.36, hub[2] + back * 0.55, 0.0042, w * 1.5],
      [0.8, hub[0] - 0.041, hub[1] + rise * 0.76, hub[2] + back * 0.9, 0.003, w * 1.1],
      [1, hub[0] - 0.042, hub[1] + rise, hub[2] + back, 0.0012, 0.0015],
    ], 6, 8, [1, 0, 0], (_i, j) => (j < 1 ? M.copper : j > 5 ? M.vermilion : M.ivory)), B.head, 32);
  }
}

/** Folding recurve + quiver, all expressed in the bow's own frame. */
function buildPack(b: SkinnedMeshBuilder): void {
  const at = { at: BOW_AT, rot: [0, 0, BOW_TILT] as V3 };
  const put = (p: Part, s: number | SkinFn, crease: number, jitter = 0): void => { b.add(place(p, at), s, crease, jitter); };
  const Q = 0.068;
  const qz = -0.058;

  // Quiver: tapered hexagonal leather body, plated mouth and foot.
  put(loft([
    [0.275, 0.054, 0.043, Q, qz, 2.6], [0.225, 0.052, 0.041, Q, qz, 2.6], [0.0, 0.046, 0.037, Q, qz, 2.6], [-0.22, 0.039, 0.032, Q, qz, 2.6], [-0.285, 0.028, 0.024, Q, qz, 2.4],
  ], 10, 10, (i, j) => (j < 1 ? M.copper : j > 8 ? M.copper : i % 5 === 1 ? M.leatherDark : M.leather)), B.pack, 32, 0.02);
  for (const [y0, y1, r] of [[0.262, 0.178, 1.17], [0.03, -0.012, 1.1], [-0.175, -0.25, 1.17]] as const) {
    put(shell(10, 4, (u, v) => {
      const y = mix(y0, y1, v);
      const k = mix(0.052, 0.0375, clamp((0.26 - y) / 0.5, 0, 1)) * r;
      const [x, z] = superellipse(u * TAU, k, k * 0.82, 2.6);
      return [Q + x, y - 0.018 * Math.max(0, Math.sin(u * TAU)) * v, qz + z];
    }, { thickness: 0.006, closedU: true, face: r > 1.12 ? M.ivory : M.leatherDark, edge: M.copper, edgeV: 0.12, bead: 1.4, centre: [Q, (y0 + y1) / 2, qz] }), B.pack, 26, 0.02);
  }
  for (const c of powerCell(0.0135)) put(place(c, { at: [Q, 0.214, qz + 0.05] }), B.pack, 20);
  for (const c of powerCell(0.0095, 4, M.glowSoft)) put(place(c, { at: [Q, 0.008, qz + 0.037] }), B.pack, 20);

  // Arrows with three-vane fletching and lit nocks.
  const arrows = [[-0.024, -0.008, 0.45], [0.002, 0.014, 0.485], [0.026, -0.006, 0.44], [0.004, -0.02, 0.46]] as const;
  arrows.forEach(([x, z, top], k) => {
    const fan = x * 0.35;
    const ax = (y: number): number => Q + x + fan * smooth(0.27, 0.48, y);
    put(sweep([[0, ax(0.24), 0.24, qz + z, 0.0032, 0.0032], [1, ax(top), top, qz + z, 0.0032, 0.0032]], 5, 1, [1, 0, 0], M.leatherLight), B.pack, 60);
    put(sweep([[0, ax(top), top, qz + z, 0.0052, 0.0052], [1, ax(top), top + 0.017, qz + z, 0.004, 0.004]], 5, 1, [1, 0, 0], M.glowSoft), B.pack, 40);
    for (let f = 0; f < 3; f++) {
      const a = f * (TAU / 3) + k * 0.8;
      put(shell(3, 1, (u, v) => {
        const y = top - 0.012 - u * 0.1 + v * 0.016 * (1 - u);
        const r = 0.003 + v * 0.019 * Math.sin(Math.min(1, u * 1.6 + 0.35) * Math.PI * 0.62);
        return [ax(y) + Math.cos(a) * r, y, qz + z + Math.sin(a) * r];
      }, { thickness: 0.0016, face: k % 2 ? M.ivory : M.vermilion }), B.pack, 30);
    }
  });

  // Riser: sculpted graphite grip between ivory limb pockets.
  const R = BOW_RISER;
  put(sweep([
    [0, R + 0.002, 0.135, 0, 0.013, 0.014], [0.2, R - 0.004, 0.085, 0, 0.017, 0.021], [0.38, R + 0.012, 0.035, 0, 0.0145, 0.0155],
    [0.55, R + 0.014, -0.012, 0, 0.0145, 0.0155], [0.78, R - 0.004, -0.08, 0, 0.017, 0.022], [1, R + 0.002, -0.135, 0, 0.013, 0.014],
  ], 8, 14, [0, 0, 1], (_i, j) => (j > 4 && j < 9 ? M.leather : M.steel), 2.8), B.pack, 32);
  // Magnetic cradle joining bow and quiver.
  for (const y of [0.07, -0.07]) {
    put(sweep([[0, Q + 0.03, y, qz + 0.015, 0.011, 0.008], [1, R - 0.008, y, -0.004, 0.01, 0.008]], 6, 2, [0, 1, 0], M.copper, 3), B.pack, 30);
  }
  put(place(boss(ngon(6, 0.02, 0.026), 0.012, 0.25, M.copper, M.glow), { at: [R - 0.002, 0.085, 0.014] }), B.pack, 20);
  put(place(boss(ngon(6, 0.02, 0.026), 0.012, 0.25, M.copper, M.glow), { at: [R - 0.002, -0.08, 0.014] }), B.pack, 20);

  // Limbs: hinged on their own bones so the bow collapses during a roll.
  for (const s of [1, -1] as const) {
    const bone = s > 0 ? B.bowUp : B.bowLow;
    const limb: ReadonlyArray<readonly number[]> = [
      [0, R + 0.002, s * 0.105, 0, 0.019, 0.0105], [0.18, R + 0.01, s * 0.195, 0, 0.0225, 0.009], [0.42, R - 0.018, s * 0.325, 0, 0.0195, 0.0078],
      [0.66, R - 0.086, s * 0.445, 0, 0.0155, 0.0066], [0.84, 0.028, s * 0.535, 0, 0.0115, 0.0056], [0.93, 0.003, s * 0.592, 0, 0.0095, 0.005], [1, 0.028, s * 0.648, 0, 0.0045, 0.0035],
    ];
    put(sweep(limb, 8, 20, [0, 0, 1], (_i, j) => (j < 2 ? M.copper : j > 17 ? M.copper : j === 8 || j === 13 ? M.copper : M.ivory), 3), bone, 34);
    // Belly spring: a dark second leaf that gives the limb its machined depth.
    put(sweep([[0, R - 0.017, s * 0.12, 0, 0.012, 0.006], [0.5, R - 0.022, s * 0.235, 0, 0.0125, 0.0045], [1, R - 0.05, s * 0.36, 0, 0.007, 0.003]], 6, 8, [0, 0, 1], M.steel, 3), bone, 34);
    put(place(boss(ngon(8, 0.018), 0.05, 0.12, M.copper, M.steel), { at: [R, s * BOW_HINGE, -0.025] }), bone, 25);
    for (const c of powerCell(0.0082, 6)) put(place(c, { at: [R + 0.004, s * 0.235, 0.019] }), bone, 20);
  }
  // Plasma string: one straight segment, each end owned by its limb, so it always spans the tips.
  put(sweep([[0, 0.001, -0.592, 0, 0.0026, 0.0026], [1, 0.001, 0.592, 0, 0.0026, 0.0026]], 5, 1, [0, 0, 1], M.glowSoft),
    (_x, y) => (y > BOW_AT[1] ? [[B.bowUp, 1]] : [[B.bowLow, 1]]), 80);
}

export function buildSeekerBody(): THREE.BufferGeometry {
  const b = new SkinnedMeshBuilder();
  buildTorso(b);
  buildBelt(b);
  buildLeg(b, 1);
  buildLeg(b, -1);
  buildArm(b, 1);
  buildArm(b, -1);
  buildPauldron(b);
  buildMantle(b);
  buildHead(b);
  buildPack(b);
  return b.build();
}
