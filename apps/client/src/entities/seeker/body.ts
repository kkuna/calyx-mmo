import { boss, mix, ngon, place, shell, smooth, spline, strand, superellipse, tube } from './geometry';
import type { CellSurface, Part, SkinFn, Surface, V3 } from './geometry';
import { M } from './palette';
import { B } from './skeleton';

/** Anatomy every outfit is fitted to: body surfaces, skin weights and shared fittings. */

export const TAU = Math.PI * 2;
export const deg = (d: number): number => (d * Math.PI) / 180;
export const bump = (x: number, at: number, width: number): number => Math.exp(-(((x - at) / width) ** 2));

/* ------------------------------------------------------------ skin weights */

export const torsoSkin: SkinFn = (_x, y) => {
  const a = smooth(0.99, 1.12, y);
  const b = smooth(1.13, 1.31, y);
  return [[B.hips, 1 - a], [B.spine, a * (1 - b)], [B.chest, a * b]];
};

export const legSkin = (thigh: number, shin: number): SkinFn => (_x, y) => {
  const t = smooth(0.555, 0.445, y);
  const h = smooth(0.84, 0.97, y) * 0.65;
  return [[thigh, (1 - t) * (1 - h)], [shin, t], [B.hips, (1 - t) * h]];
};

export const armSkin = (arm: number, fore: number, clav: number): SkinFn => (_x, y) => {
  const t = smooth(1.185, 1.095, y);
  const c = smooth(1.39, 1.48, y) * 0.5;
  return [[arm, (1 - t) * (1 - c)], [fore, t], [clav, c]];
};

export const footSkin = (foot: number, toe: number): SkinFn => (_x, _y, z) => {
  const t = smooth(-0.095, -0.15, z);
  return [[foot, 1 - t], [toe, t]];
};

export const skirtSkin: SkinFn = (x, y) => {
  const d = smooth(0.99, 0.74, y) * 0.78;
  const r = smooth(-0.07, 0.07, x);
  return [[B.hips, 1 - d], [B.thighR, d * r], [B.thighL, d * (1 - r)]];
};

/** Collar and yoke: follows the chest at the spine and the collarbones toward the shoulder. */
export const yokeSkin: SkinFn = (x) => {
  const c = smooth(0.09, 0.2, Math.abs(x)) * 0.6;
  return [[B.chest, 1 - c], [x > 0 ? B.clavR : B.clavL, c]];
};

export const headSkin: SkinFn = (_x, y) => {
  const t = smooth(1.49, 1.556, y);
  return [[B.head, t], [B.neck, 1 - t]];
};

export const blend = (...w: Array<readonly [number, number]>): SkinFn => () => w;

/* ---------------------------------------------------------- body surfaces */

/** [y, rx, rz, cx, cz, n] */
export const TORSO: ReadonlyArray<readonly number[]> = [
  [0.86, 0.1, 0.085, 0, 0.008, 2.2],
  [0.9, 0.152, 0.108, 0, 0.012, 2.3],
  [0.96, 0.16, 0.115, 0, 0.014, 2.3],
  [1.02, 0.139, 0.102, 0, 0.008, 2.3],
  [1.09, 0.1135, 0.087, 0, 0.0, 2.3],
  [1.16, 0.1215, 0.0915, 0, -0.003, 2.35],
  [1.25, 0.1485, 0.103, 0, -0.004, 2.45],
  [1.34, 0.17, 0.109, 0, 0.0, 2.5],
  [1.41, 0.163, 0.098, 0, 0.006, 2.45],
  [1.45, 0.12, 0.085, 0, 0.009, 2.2],
  [1.485, 0.066, 0.066, 0, 0.01, 2],
];

/** Shoulder blades, the channel of the spine, chest and seat: what stops a torso reading as a barrel. */
function muscle(theta: number, y: number): number {
  const a = ((((theta / TAU) * 360) % 360) + 360) % 360;
  const side = Math.abs(a - 90);
  const blade = 0.0115 * bump(side, 36, 17) * bump(y, 1.335, 0.062);
  const lat = 0.006 * bump(side, 55, 20) * bump(y, 1.22, 0.06);
  const channel = -0.0115 * bump(side, 0, 10) * smooth(1.03, 1.14, y) * (1 - smooth(1.4, 1.47, y));
  const seat = 0.014 * bump(side, 32, 24) * bump(y, 0.915, 0.05);
  const front = Math.abs(a - 270);
  const chest = 0.013 * bump(front, 27, 20) * bump(y, 1.305, 0.052);
  const ribs = -0.004 * bump(front, 0, 12) * bump(y, 1.27, 0.09);
  return blade + lat + channel + seat + chest + ribs;
}

/** Point on the torso at `theta` (0 = right, 90° = back, 270° = front), `lift` metres proud of it. */
export function onTorso(theta: number, y: number, lift = 0): V3 {
  const [rx, rz, cx, cz, n] = spline(TORSO, y) as [number, number, number, number, number];
  const r = lift + muscle(theta, y);
  const [x, z] = superellipse(theta, rx + r, rz + r, n);
  return [cx + x, y, cz + z];
}

/** Outward direction on the torso, for seating studs and stitches. */
export const torsoOut = (p: V3): V3 => [p[0] / 0.17 ** 2, 0.5, (p[2] - 0.004) / 0.11 ** 2];

/** Cord or hide served round a core along `path`: ridged, one turn every two rows. */
export const serving = (path: V3[], turns: number, rx: number, rz: number, mat: Surface, side?: V3, segments = 8): Part =>
  strand(path, segments, turns * 2, (v) => { const k = 1 + 0.17 * (Math.round(v * turns * 2) % 2); return [rx * k, rz * k]; }, mat, side);

/** Yaw that turns a +Z-facing fitting to face outward at a torso angle. */
export const facing = (thetaDeg: number): number => {
  const t = deg(thetaDeg);
  return Math.atan2(Math.cos(t) * 0.11, Math.sin(t) * 0.17);
};

/* ---------------------------------------------------------- shared fittings */

/** Strap laid over the torso along keyed (t, thetaDeg, y). */
export function strap(
  keys: ReadonlyArray<readonly number[]>, width: number, lift: number, rows: number, face: CellSurface, edge?: Surface,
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
      ? { thickness: 0.006, face, edge, edgeU: 0.001, edgeV: 0.16, bead: 1.25, lean: true, centre: [0, 1.2, 0] }
      : { thickness: 0.006, face, lean: true, centre: [0, 1.2, 0] },
  );
}

/** A panel of the jerkin, described by torso angle and height over (u, v). */
export function torsoPanel(
  nu: number, nv: number, at: (u: number, v: number) => readonly [thetaDeg: number, y: number, lift: number],
  face: CellSurface, edge: Surface, o: { edgeU?: number; edgeV?: number; bead?: number; thickness?: number } = {},
): Part {
  return shell(nu, nv, (u, v) => {
    const [theta, y, lift] = at(u, v);
    return onTorso(deg(theta), y, lift);
  }, {
    thickness: o.thickness ?? 0.006, face, edge, edgeU: o.edgeU ?? 0.08, edgeV: o.edgeV ?? 0.05, bead: o.bead ?? 1.4, lean: true, centre: [0, 1.2, 0],
  });
}

export interface CuffPlate {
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
export function cuffPlate(p: CuffPlate, face: CellSurface, edge: Surface, nu = 7, nv = 4, thickness = 0.007): Part {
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
    { thickness, face, lean: true, edge, edgeU: 0.09, edgeV: 0.1, bead: 1.5, centre: [p.axis[0], (p.top + p.bottom) / 2, p.axis[1]] },
  );
}

/** Ring of cloth or leather round a vertical limb, optionally slanted. */
export function band(
  axis: readonly [number, number], y: number, height: number, rx: number, rz: number, face: Surface,
  o: { slant?: number; slantTo?: number; segments?: number; thickness?: number; edge?: Surface; n?: number } = {},
): Part {
  return shell(o.segments ?? 14, o.edge ? 3 : 1, (u, v) => {
    const t = u * TAU;
    const [x, z] = superellipse(t, rx, rz, o.n ?? 2.15);
    return [axis[0] + x, y - v * height + (o.slant ?? 0) * Math.cos(t - (o.slantTo ?? 0)), axis[1] + z];
  }, {
    thickness: o.thickness ?? 0.005, closedU: true, face, edge: o.edge, edgeV: 0.2, bead: 1.25, lean: true, centre: [axis[0], y - height / 2, axis[1]],
  });
}

/** Two-strand lashing crossing its way down a limb: `radius(y)` is the surface it is wound on. */
export function lashing(
  axis: (y: number) => readonly [number, number], radius: (y: number) => readonly [number, number],
  top: number, bottom: number, turns: number, r: number, mat: Surface,
): Part[] {
  return [1, -1].map((s) => {
    const n = Math.ceil(turns * 9);
    const path: V3[] = [];
    for (let i = 0; i <= n; i++) {
      const t = i / n, y = mix(top, bottom, t), a = Math.PI / 2 + s * t * turns * TAU;
      const [x, z] = superellipse(a, radius(y)[0] + r * 0.6, radius(y)[1] + r * 0.6, 2.15);
      path.push([axis(y)[0] + x, y, axis(y)[1] + z]);
    }
    return strand(path, 4, Math.round(n * 1.3), r, mat);
  });
}

/** Salvaged power cell set into a worn bezel; faces +Z before placement. */
export function powerCell(r: number, sides = 6, glow: Surface = M.glow): Part[] {
  return [
    boss(ngon(sides, r * 1.55, r * 1.55, Math.PI / 6), r * 0.75, 0.2, M.brass, M.steelDark),
    place(boss(ngon(sides, r * 0.85, r * 0.85, Math.PI / 6), r * 0.45, 0.35, glow), { at: [0, 0, r * 0.55] }),
  ];
}

/** Rectangular buckle with a tongue; faces +Z, strap runs along X. */
export function buckle(w: number, h: number, mat: Surface = M.brass): Part[] {
  const bar = h * 0.17;
  const rail = (x0: number, y0: number, x1: number, y1: number): Part =>
    strand([[x0, y0, 0.003], [x1, y1, 0.003]], 4, 1, bar, mat);
  return [
    rail(-w / 2, h / 2, w / 2, h / 2), rail(-w / 2, -h / 2, w / 2, -h / 2),
    rail(-w / 2, -h / 2, -w / 2, h / 2), rail(w / 2, -h / 2, w / 2, h / 2),
    strand([[-w / 2, 0, 0.006], [w * 0.1, 0, 0.009], [w * 0.62, 0, 0.006]], 4, 2, bar * 0.7, mat),
  ];
}

/** Relay ring round a lit diamond: the mark of the old machines. Faces +Z. */
export function relay(r: number): Part[] {
  const ring: V3[] = [];
  for (let i = 0; i <= 12; i++) ring.push([Math.cos((i / 12) * TAU) * r * 0.84, Math.sin((i / 12) * TAU) * r * 0.84, r * 0.22]);
  return [
    boss(ngon(12, r * 0.86), r * 0.2, 0.06, M.petrolDeep),
    strand(ring, 5, 20, r * 0.17, M.copper),
    place(boss(ngon(4, r * 0.34, r * 0.56), r * 0.34, 0.5, M.glow), { at: [0, 0, r * 0.18] }),
  ];
}

/** Wound bobbin standing along Y, centred on its own middle. */
export function spool(r: number, h: number, thread: Surface): Part[] {
  const key = [[0, 0.45], [0.06, 1], [0.2, 1], [0.24, 0.66], [0.5, 0.74], [0.76, 0.66], [0.8, 1], [0.94, 1], [1, 0.45]] as const;
  return [tube(8, 8, (v, t) => {
    const [at, k] = key[Math.round(v * 8)]!;
    return [Math.cos(t) * r * k, (0.5 - at) * h, Math.sin(t) * r * k];
  }, (_i, j) => (j > 2 && j < 5 ? thread : M.copper))];
}

/** Domed stud facing +Z. */
export const stud = (r: number, mat: Surface = M.brass): Part => boss(ngon(6, r), r * 0.75, 0.42, mat);

/** Leather pouch with a buttoned flap; hangs from its top centre, faces +Z. */
export function pouch(w: number, h: number, d: number, body: Surface, flap: Surface, edge: Surface): Part[] {
  return [
    shell(12, 6, (u, v) => {
      const k = spline([[0, 0.84], [0.2, 0.98], [0.55, 1.07], [0.8, 0.98], [0.92, 0.74], [1, 0.04]], v)[0]!;
      const [x, z] = superellipse(u * TAU, w * k, d * k, 3.1);
      return [x, -Math.min(1, v * 1.07) * h, z];
    }, { thickness: 0.003, closedU: true, face: body, lean: true, centre: [0, -h / 2, 0] }),
    shell(6, 5, (u, v) => {
      const s = u * 2 - 1;
      const drop = v < 0.32 ? 0 : (v - 0.32) / 0.68;
      return [s * w * (1.03 - 0.14 * drop * drop), 0.006 - drop * h * (0.66 - 0.2 * s * s), v < 0.32 ? mix(-d, d, v / 0.32) * 0.92 : d * (1.06 + 0.07 * Math.sin(drop * 3))];
    }, { thickness: 0.0045, face: flap, edge, edgeU: 0.09, edgeV: 0.09, bead: 1.5, centre: [0, -h / 2, 0] }),
    place(stud(Math.min(0.0085, w * 0.2)), { at: [0, -h * 0.47, d * 1.1 + 0.004] }),
  ];
}
