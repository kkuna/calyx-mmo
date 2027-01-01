import * as THREE from 'three';
import { deg, onTorso } from './body';
import { clamp, mix, smooth, spline } from './geometry';
import type { V3 } from './geometry';
import { B, BOW_AT, BOW_TILT, bindPosition } from './skeleton';
import { ATLAS } from './clothTexture';
import type { ClothChart, ClothStyle } from './clothTexture';
import { Drape } from './drape';
import type { Pattern } from './drape';

/**
 * Secondary cloth: several small position-based lattices (not a full cloth sim) steered toward
 * art-directed drapes, then up-sampled with precomputed Catmull-Rom weights to smooth, thick
 * garments in one mesh. ~130 particles total; every per-frame path works on preallocated arrays.
 */

/* ------------------------------------------------------------ the garments */

interface Garment {
  style: ClothStyle;
  rect: ClothChart['rect'];
  /** Lattice and rendered resolution. */
  cols: number; rows: number; nu: number; nv: number;
  /** Rest shape over the lattice; u runs clockwise round the body seen from above, v runs down. */
  rest(cu: number, cv: number): V3;
  /** Full lattice length in metres, and how much of it survives the slashed hem at `u`. */
  length(cu: number): number;
  cut(u: number): number;
  /** Share of the goal taken from the hips rather than the chest, by distance down the cloth. */
  hips(cv: number): number;
  /** Share taken from the left upper arm, so a drape over the shoulder travels with it. */
  arm?(cu: number, cv: number): number;
  /** Spring toward the drape at the pinned edge and at the hem. */
  stiff: readonly [top: number, hem: number];
  drag: number;
  flutter: number;
  /** How far the hem may stray from the drape in metres, and how much of that may be upward. */
  stray: readonly [reach: number, lift: number];
  /** Sculpted pleats: depth in metres and waves per metre. */
  pleat: readonly [depth: number, waves: number];
  thickness: number;
  emblem?: readonly [u: number, y: number, radius: number];
}

/** Piecewise-linear hem from [u, share of full length] corners. */
const hem = (corners: ReadonlyArray<readonly [number, number]>) => (u: number): number => {
  for (let i = 1; i < corners.length; i++) {
    const a = corners[i - 1]!, b = corners[i]!;
    if (u <= b[0] + 1e-9) return mix(a[1], b[1], (u - a[0]) / (b[0] - a[0]));
  }
  return corners[corners.length - 1]![1];
};

/** Pinned line of the shoulder drape, front to back over the left shoulder: [cu, x, y, z]. */
const PINS: ReadonlyArray<readonly number[]> = [
  [0, -0.112, 1.452, -0.098], [0.25, -0.13, 1.472, -0.035], [0.5, -0.122, 1.474, 0.035], [0.75, -0.092, 1.468, 0.088], [1, -0.04, 1.456, 0.112],
];
/** Where it falls to. */
const FALL: ReadonlyArray<readonly number[]> = [
  [0, -0.222, 1.225, -0.14], [0.25, -0.292, 1.15, -0.05], [0.5, -0.292, 1.09, 0.075], [0.75, -0.218, 1.055, 0.165], [1, -0.105, 1.095, 0.172],
];

const mantle: Garment = {
  style: 'mantle', rect: { x: 0, y: 0, w: 352, h: 322 },
  cols: 6, rows: 6, nu: 30, nv: 18,
  rest: (cu, cv) => {
    const [x0, y0, z0] = spline(PINS, cu) as V3, [x1, y1, z1] = spline(FALL, cu) as V3;
    // Out over the deltoid first, then down.
    const out = Math.sin(Math.min(1, cv * 1.12) * Math.PI * 0.5), down = Math.pow(cv, 1.45);
    // Cleared over the ball of the shoulder before it drops.
    const arch = 0.027 * Math.sin(Math.PI * cu) * Math.exp(-(((cv - 0.26) / 0.2) ** 2)) * smooth(0, 0.1, cv);
    return [mix(x0, x1, out), mix(y0, y1, down) + arch, mix(z0, z1, out)];
  },
  length: () => 0.43,
  cut: hem([[0, 0.66], [0.13, 0.8], [0.17, 0.72], [0.34, 0.94], [0.38, 0.84], [0.5, 0.9], [0.63, 1], [0.68, 0.86], [0.84, 0.98], [0.9, 0.8], [1, 0.7]]),
  hips: (cv) => 0.1 * cv,
  arm: (cu, cv) => 0.66 * smooth(0.12, 0.5, cv) * smooth(1, 0.62, cu) * smooth(-0.3, 0.22, cu),
  stiff: [140, 42], drag: 0.12, flutter: 0.5, stray: [0.15, 0.06], pleat: [0.0095, 15], thickness: 0.004,
  emblem: [0.76, 0.235, 0.045],
};

/** A strip hung from the belt between two torso angles. */
function tail(o: {
  style: ClothStyle; rect: ClothChart['rect']; from: number; to: number; y: number; length: number; widen: number; out: number; drift: number;
  cols: number; rows: number; nu: number; nv: number; corners: ReadonlyArray<readonly [number, number]>; emblem?: readonly [number, number, number]; pleat?: number;
}): Garment {
  const a = onTorso(deg(o.from), o.y, 0.046), b = onTorso(deg(o.to), o.y, 0.046);
  const mid = onTorso(deg((o.from + o.to) / 2), o.y, 0.046);
  const l = Math.hypot(mid[0], mid[2]), nx = mid[0] / l, nz = mid[2] / l;
  return {
    style: o.style, rect: o.rect, cols: o.cols, rows: o.rows, nu: o.nu, nv: o.nv,
    rest: (cu, cv) => {
      const s = cu - 0.5, belly = 1 - 4 * s * s;
      const x = mix(a[0], b[0], cu) + (mid[0] - (a[0] + b[0]) / 2) * belly, z = mix(a[2], b[2], cu) + (mid[2] - (a[2] + b[2]) / 2) * belly;
      const w = s * o.widen * cv, fall = Math.pow(cv, 0.8) * o.out;
      return [x + nx * fall + nz * (w + o.drift * cv), o.y - o.length * cv * 0.985, z + nz * fall - nx * (w + o.drift * cv)];
    },
    length: () => o.length,
    cut: hem(o.corners),
    hips: () => 1,
    stiff: [46, 10], drag: 0.24, flutter: 1, stray: [o.length * 0.72, o.length * 0.42], pleat: [o.pleat ?? 0.004, 20], thickness: 0.0034, emblem: o.emblem,
  };
}

const GARMENTS: readonly Garment[] = [
  mantle,
  tail({ style: 'longTail', rect: { x: 357, y: 0, w: 112, h: 420 }, from: 134, to: 98, y: 0.952, length: 0.55, widen: 0.035, out: 0.075, drift: -0.05,
    cols: 4, rows: 8, nu: 10, nv: 24, corners: [[0, 0.84], [0.2, 0.9], [0.3, 0.87], [0.6, 1], [0.7, 0.93], [1, 0.8]], emblem: [0.5, 0.465, 0.034] }),
  tail({ style: 'shortTail', rect: { x: 474, y: 0, w: 102, h: 300 }, from: 82, to: 47, y: 0.952, length: 0.4, widen: 0.03, out: 0.06, drift: 0.035,
    cols: 4, rows: 7, nu: 10, nv: 18, corners: [[0, 0.8], [0.4, 1], [0.5, 0.94], [0.8, 0.98], [1, 0.84]] }),
  tail({ style: 'sash', rect: { x: 474, y: 304, w: 45, h: 270 }, from: 33, to: 21, y: 0.975, length: 0.46, widen: 0.02, out: 0.065, drift: 0.06,
    cols: 2, rows: 7, nu: 4, nv: 18, corners: [[0, 1], [0.5, 0.93], [1, 1]], pleat: 0.002 }),
  tail({ style: 'ribbon', rect: { x: 528, y: 304, w: 36, h: 255 }, from: 196, to: 186, y: 0.975, length: 0.4, widen: 0.014, out: 0.05, drift: -0.03,
    cols: 2, rows: 6, nu: 4, nv: 16, corners: [[0, 0.94], [1, 1]], pleat: 0.0015 }),
  tail({ style: 'apron', rect: { x: 255, y: 327, w: 90, h: 248 }, from: 288, to: 256, y: 0.975, length: 0.33, widen: 0.016, out: 0.035, drift: 0,
    cols: 3, rows: 6, nu: 8, nv: 16, corners: [[0, 0.82], [0.3, 0.9], [0.38, 0.86], [0.62, 1], [1, 0.78]] }),
];

/* --------------------------------------------------------------- lattice */

interface Collider { bone: number; y0: number; y1: number; rx: number; rz: number; ox: number; oz: number; ball?: true }

/** Elliptic cylinders in bone space; `y` relative to the joint. A `ball` is a sphere of radius `rx`. */
const COLLIDERS: ReadonlyArray<Collider> = [
  { bone: B.chest, y0: -0.2, y1: 0.17, rx: 0.2, rz: 0.15, ox: 0, oz: 0 },
  { bone: B.spine, y0: -0.08, y1: 0.18, rx: 0.17, rz: 0.13, ox: 0, oz: 0 },
  { bone: B.hips, y0: -0.17, y1: 0.09, rx: 0.215, rz: 0.178, ox: 0, oz: 0.012 },
  { bone: B.hips, y0: -0.35, y1: -0.15, rx: 0.24, rz: 0.2, ox: 0, oz: 0.012 }, // coat skirts
  { bone: B.head, y0: -0.1, y1: 0.22, rx: 0.15, rz: 0.2, ox: 0, oz: 0.02 },
  { bone: B.thighL, y0: -0.43, y1: 0.02, rx: 0.112, rz: 0.118, ox: 0, oz: 0 },
  { bone: B.thighR, y0: -0.43, y1: 0.02, rx: 0.112, rz: 0.118, ox: 0, oz: 0 },
  { bone: B.shinL, y0: -0.42, y1: 0.02, rx: 0.088, rz: 0.092, ox: 0, oz: 0.008 },
  { bone: B.shinR, y0: -0.42, y1: 0.02, rx: 0.088, rz: 0.092, ox: 0, oz: 0.008 },
  { bone: B.armL, y0: -0.29, y1: -0.02, rx: 0.079, rz: 0.082, ox: 0, oz: 0 },
  { bone: B.armL, y0: -0.05, y1: 0.1, rx: 0.074, rz: 0.076, ox: 0.004, oz: 0, ball: true },
  { bone: B.foreL, y0: -0.33, y1: 0.03, rx: 0.086, rz: 0.088, ox: 0, oz: 0 },
];

const PACK = bindPosition(B.pack);
const TILT_COS = Math.cos(BOW_TILT);
const TILT_SIN = Math.sin(BOW_TILT);

export interface ClothFrame {
  /** Root placement used to express the result in the character's own space. */
  x: number; y: number; z: number; yaw: number;
  /** Ground plane beneath the feet. */
  groundY: number; slopeX: number; slopeZ: number;
  speed: number;
  time: number;
  /** 0..1 while tucked: relaxes the styled drape so cloth wraps and whips. */
  roll: number;
}

export class SeekerCloth {
  readonly geometry = new THREE.BufferGeometry();
  /** Flat patterns of every garment, for the painter. */
  readonly charts: readonly ClothChart[];

  private readonly count: number;
  private readonly p: Float64Array;
  private readonly q: Float64Array;
  private readonly goal: Float64Array;
  private readonly restHips: Float64Array;
  private readonly restChest: Float64Array;
  private readonly restArm: Float64Array;
  /** Per particle: distance down the cloth, across it, and its garment's tuning. */
  private readonly cv: Float32Array;
  private readonly cu: Float32Array;
  private readonly hipShare: Float32Array;
  private readonly armShare: Float32Array;
  private readonly pull: Float32Array;
  private readonly drag: Float32Array;
  private readonly flutter: Float32Array;
  private readonly reach: Float32Array;
  private readonly lift: Float32Array;
  private readonly pinned: Uint8Array;
  /** Where each particle that is free to move starts in `p`. */
  private readonly free: Uint16Array;
  /** Where the two ends of each link start in `p`, its length, its pull on a free end, and which ends are free (1 or 0). */
  private readonly link: Uint16Array;
  private readonly linkRest: Float64Array;
  private readonly linkPull: Float64Array;
  private readonly linkFree: Float64Array;
  /** The wind's flutter on each particle, the same through all of one update's steps. Scratch, so every wearer shares it. */
  private readonly wave: Float64Array;

  // Upsampling tables (one entry per surface point, before thickness).
  private readonly surfaceCount: number;
  private readonly wi: Uint16Array;
  private readonly wp: Float32Array;
  private readonly wu: Float32Array;
  private readonly wv: Float32Array;
  private readonly fold: Float32Array;
  private readonly foldU: Float32Array;
  private readonly foldV: Float32Array;
  private readonly thick: Float32Array;
  private readonly position: Float32Array;
  private readonly normal: Float32Array;
  private readonly positionAttribute: THREE.BufferAttribute;
  private readonly normalAttribute: THREE.BufferAttribute;
  /** Rim duplicates: source surface vertex and outward side (+1 outer face, -1 lining). */
  private readonly rimSource: Uint16Array;
  private readonly rimBase: number;
  private readonly pattern: Pattern;
  /** Set once the GPU works the surface out. Until then `skin` does. */
  private drape: Drape | null = null;
  private lastH = 1 / 120;
  private ready = false;

  constructor() {
    const first: number[] = [];
    let n = 0;
    for (const g of GARMENTS) {
      first.push(n);
      n += g.cols * g.rows;
    }
    this.count = n;
    this.p = new Float64Array(n * 3);
    this.q = new Float64Array(n * 3);
    this.goal = new Float64Array(n * 3);
    this.restHips = new Float64Array(n * 3);
    this.restChest = new Float64Array(n * 3);
    this.restArm = new Float64Array(n * 3);
    this.cv = new Float32Array(n);
    this.cu = new Float32Array(n);
    this.hipShare = new Float32Array(n);
    this.armShare = new Float32Array(n);
    this.pull = new Float32Array(n);
    this.drag = new Float32Array(n);
    this.flutter = new Float32Array(n);
    this.reach = new Float32Array(n);
    this.lift = new Float32Array(n);
    this.pinned = new Uint8Array(n);

    const hips = bindPosition(B.hips), chest = bindPosition(B.chest), arm = bindPosition(B.armL);
    const links: number[] = [], rests: number[] = [], stiffs: number[] = [];
    const restAt: V3[] = [];
    GARMENTS.forEach((g, k) => {
      for (let r = 0; r < g.rows; r++) {
        for (let c = 0; c < g.cols; c++) {
          const i = first[k]! + r * g.cols + c;
          const cu = c / (g.cols - 1), cv = r / (g.rows - 1);
          const at = g.rest(cu, cv);
          restAt[i] = at;
          for (let a = 0; a < 3; a++) {
            this.restHips[i * 3 + a] = at[a]! - hips[a]!;
            this.restChest[i * 3 + a] = at[a]! - chest[a]!;
            this.restArm[i * 3 + a] = at[a]! - arm[a]!;
          }
          this.cv[i] = cv;
          this.cu[i] = cu;
          this.hipShare[i] = g.hips(cv);
          this.armShare[i] = g.arm?.(cu, cv) ?? 0;
          this.reach[i] = 0.012 + g.stray[0] * cv;
          this.lift[i] = 0.01 + g.stray[1] * cv;
          this.pull[i] = mix(g.stiff[0], g.stiff[1], smooth(0, 0.8, cv));
          this.drag[i] = g.drag;
          this.flutter[i] = g.flutter * cv;
          this.pinned[i] = r === 0 ? 1 : 0;
        }
      }
    });
    const loose: number[] = [];
    const tie = (a: number, b: number, stiff: number): void => {
      const p = restAt[a]!, q = restAt[b]!, freeA = this.pinned[a] ? 0 : 1, freeB = this.pinned[b] ? 0 : 1;
      if (freeA + freeB === 0) return;
      links.push(a * 3, b * 3);
      rests.push(Math.fround(Math.hypot(p[0] - q[0], p[1] - q[1], p[2] - q[2])));
      stiffs.push(Math.fround(stiff) / (freeA + freeB));
      loose.push(freeA, freeB);
    };
    GARMENTS.forEach(({ cols, rows }, k) => {
      const id = (c: number, r: number): number => first[k]! + r * cols + c;
      for (let r = 0; r < rows; r++) {
        for (let c = 0; c < cols; c++) {
          if (r + 1 < rows) tie(id(c, r), id(c, r + 1), 1);
          if (c + 1 < cols && r > 0) tie(id(c, r), id(c + 1, r), 0.8);
          if (c + 1 < cols && r + 1 < rows) {
            tie(id(c, r), id(c + 1, r + 1), 0.35);
            tie(id(c + 1, r), id(c, r + 1), 0.35);
          }
          if (r + 2 < rows) tie(id(c, r), id(c, r + 2), 0.18);
          if (c + 2 < cols && r > 0) tie(id(c, r), id(c + 2, r), 0.22);
        }
      }
    });
    this.link = Uint16Array.from(links);
    this.linkRest = Float64Array.from(rests);
    this.linkPull = Float64Array.from(stiffs);
    this.linkFree = Float64Array.from(loose);
    this.free = Uint16Array.from(Array.from({ length: n }, (_, i) => i).filter((i) => !this.pinned[i]), (i) => i * 3);
    this.wave = new Float64Array(n);

    /* ---- surface tables ---- */
    const wi: number[] = [], wp: number[] = [], wu: number[] = [], wv: number[] = [];
    const place: number[] = [], lattice: number[] = [];
    const fold: number[] = [], foldU: number[] = [], foldV: number[] = [], thick: number[] = [];
    const uv: number[] = [], faces: number[] = [], rim: Array<[number, number]> = [];
    const cubic = (t: number, n: number): { i: number[]; w: number[]; d: number[] } => {
      const x = clamp(t, 0, 1) * (n - 1);
      const k = Math.min(n - 2, Math.floor(x)), s = x - k, s2 = s * s, s3 = s2 * s;
      let w = [(-s3 + 2 * s2 - s) / 2, (3 * s3 - 5 * s2 + 2) / 2, (-3 * s3 + 4 * s2 + s) / 2, (s3 - s2) / 2];
      let d = [(-3 * s2 + 4 * s - 1) / 2, (9 * s2 - 10 * s) / 2, (-9 * s2 + 8 * s + 1) / 2, (3 * s2 - 2 * s) / 2];
      if (n < 4) { w = [0, 1 - s, s, 0]; d = [0, -1, 1, 0]; }
      // Phantom end points are linear extrapolations of the border.
      const spill = (a: number[]): number[] => {
        const o = [0, a[1]!, a[2]!, 0, 0];
        if (k > 0) o[0] = a[0]!; else { o[1] = o[1]! + 2 * a[0]!; o[2] = o[2]! - a[0]!; }
        if (k + 2 < n) o[3] = a[3]!; else { o[2] = o[2]! + 2 * a[3]!; o[1] = o[1]! - a[3]!; }
        return o.slice(0, 4);
      };
      return { i: [Math.max(0, k - 1), k, k + 1, Math.min(n - 1, k + 2)], w: spill(w), d: spill(d).map((e) => e * (n - 1)) };
    };
    const point = (g: Garment, from: number, cu: number, cv: number): void => {
      const a = cubic(cu, g.cols), b = cubic(cv, g.rows);
      place.push(clamp(cu, 0, 1) * (g.cols - 1), clamp(cv, 0, 1) * (g.rows - 1));
      lattice.push(from, g.cols, g.rows, 0);
      for (let r = 0; r < 4; r++) {
        for (let c = 0; c < 4; c++) {
          wi.push(from + b.i[r]! * g.cols + a.i[c]!);
          wp.push(a.w[c]! * b.w[r]!); wu.push(a.d[c]! * b.w[r]!); wv.push(a.w[c]! * b.d[r]!);
        }
      }
    };

    const sheet = (nu: number, nv: number, base: number): void => {
      const id = (i: number, j: number): number => base + j * (nu + 1) + i;
      for (let j = 0; j < nv; j++) {
        for (let i = 0; i < nu; i++) {
          // Alternate the diagonal for an even, hand-faceted drape.
          const a = id(i, j), b = id(i + 1, j), c = id(i, j + 1), d = id(i + 1, j + 1);
          if ((i + j) & 1) faces.push(a, c, b, b, c, d);
          else faces.push(a, c, d, a, d, b);
        }
      }
      for (let j = 0; j < nv; j++) rim.push([id(0, j), id(0, j + 1)]);
      for (let i = 0; i < nu; i++) rim.push([id(i, nv), id(i + 1, nv)]);
      for (let j = nv; j > 0; j--) rim.push([id(nu, j), id(nu, j - 1)]);
      for (let i = nu; i > 0; i--) rim.push([id(i, 0), id(i - 1, 0)]);
    };

    this.charts = GARMENTS.map((g, k) => {
      const { nu, nv, rect } = g;
      // Flat pattern: arc length across from the middle column, metres down from the pinned edge.
      const flat = (cu: number, cv: number): [number, number] => {
        let x = 0, prev = g.rest(0.5, cv);
        for (let s = 1; s <= 16; s++) {
          const p = g.rest(mix(0.5, cu, s / 16), cv);
          x += Math.hypot(p[0] - prev[0], p[2] - prev[2], (p[1] - prev[1]) * 0.3);
          prev = p;
        }
        return [cu < 0.5 ? -x : x, cv * g.length(cu)];
      };
      const at: Array<[number, number]> = [];
      for (let j = 0; j <= nv; j++) for (let i = 0; i <= nu; i++) at.push(flat(i / nu, (j / nv) * g.cut(i / nu)));
      const grid = (i: number, j: number): [number, number] => at[j * (nu + 1) + i]!;
      const xs = at.map((p) => p[0]), ys = at.map((p) => p[1]);
      const minX = Math.min(...xs) - 0.003, width = Math.max(...xs) + 0.003 - minX, height = Math.max(...ys) + 0.003;
      const outline: Array<[number, number, boolean]> = [];
      for (let j = 0; j < nv; j++) outline.push([...grid(0, j), true]);
      for (let i = 0; i < nu; i++) outline.push([...grid(i, nv), true]);
      for (let j = nv; j > 0; j--) outline.push([...grid(nu, j), true]);
      outline.push([...grid(nu, 0), false], [...grid(0, 0), false]);

      const base = thick.length;
      for (let j = 0; j <= nv; j++) {
        for (let i = 0; i <= nu; i++) {
          const [x, y] = grid(i, j), cu = i / nu;
          point(g, first[k]!, cu, y / g.length(cu));
          // Pleats open toward the hem and lean slightly across the fall.
          const waves = g.pleat[1] * Math.PI * 2, slant = waves * 0.16;
          const amp = g.pleat[0] * smooth(0.02, 0.3, y), phase = x * waves + y * slant + k * 1.7;
          fold.push(amp * Math.sin(phase));
          foldU.push(amp * waves * Math.cos(phase));
          foldV.push(amp * slant * Math.cos(phase));
          thick.push(g.thickness);
          uv.push((rect.x + ((x - minX) / width) * rect.w) / ATLAS, (rect.y + (y / height) * rect.h) / ATLAS);
        }
      }
      sheet(nu, nv, base);
      const emblem = g.emblem ? [flat(g.emblem[0], g.emblem[1] / g.length(g.emblem[0]))[0], g.emblem[1], g.emblem[2]] as const : null;
      return { style: g.style, rect, minX, width, height, outline, emblem };
    });

    const S = thick.length;
    this.surfaceCount = S;
    this.wi = Uint16Array.from(wi);
    this.wp = Float32Array.from(wp);
    this.wu = Float32Array.from(wu);
    this.wv = Float32Array.from(wv);
    this.fold = Float32Array.from(fold);
    this.foldU = Float32Array.from(foldU);
    this.foldV = Float32Array.from(foldV);
    this.thick = Float32Array.from(thick);

    // Vertex layout: [outer face][lining][rim quads × 4].
    const index: number[] = [];
    for (let f = 0; f < faces.length; f += 3) {
      const a = faces[f]!, b = faces[f + 1]!, c = faces[f + 2]!;
      index.push(a, b, c, S + a, S + c, S + b);
    }
    this.rimBase = S * 2;
    const rimSource: number[] = [];
    for (const [a, b] of rim) {
      const v = this.rimBase + rimSource.length;
      rimSource.push(a, b, a, b);
      index.push(v, v + 2, v + 1, v + 1, v + 2, v + 3);
    }
    this.rimSource = Uint16Array.from(rimSource);
    const total = this.rimBase + rimSource.length;
    const allUv = new Float32Array(total * 2);
    const pattern = this.pattern = {
      place: new Float32Array(total * 3), facing: new Int8Array(total * 4), lattice: new Uint8Array(total * 4), pleat: new Float32Array(total * 3),
    };
    for (let i = 0; i < total; i++) {
      const source = i < S ? i : i < this.rimBase ? i - S : rimSource[i - this.rimBase]!;
      const rimmed = i - this.rimBase, outer = rimmed < 0 ? i < S : rimmed % 4 < 2;
      pattern.place.set([place[source * 2]!, place[source * 2 + 1]!, outer ? thick[source]! : -thick[source]!], i * 3);
      pattern.lattice.set(lattice.slice(source * 4, source * 4 + 4), i * 4);
      pattern.pleat.set([fold[source]!, foldU[source]!, foldV[source]!], i * 3);
      if (rimmed < 0) pattern.facing[i * 4 + 2] = outer ? 127 : -127;
      else {
        const a = rimSource[rimmed - (rimmed % 4)]!, b = rimSource[rimmed - (rimmed % 4) + 1]!;
        const across = (place[b * 2]! - place[a * 2]!) / (lattice[a * 4 + 1]! - 1), down = (place[b * 2 + 1]! - place[a * 2 + 1]!) / (lattice[a * 4 + 2]! - 1);
        const k = 127 / Math.hypot(across, down);
        pattern.facing.set([Math.round(across * k), Math.round(down * k)], i * 4);
      }
      allUv[i * 2] = uv[source * 2]! + (i >= S && i < this.rimBase ? 1 : 0);
      allUv[i * 2 + 1] = uv[source * 2 + 1]!;
    }
    this.position = new Float32Array(total * 3);
    this.normal = new Float32Array(total * 3);
    this.positionAttribute = new THREE.BufferAttribute(this.position, 3).setUsage(THREE.DynamicDrawUsage);
    this.normalAttribute = new THREE.BufferAttribute(this.normal, 3).setUsage(THREE.DynamicDrawUsage);
    this.geometry.setAttribute('position', this.positionAttribute);
    this.geometry.setAttribute('normal', this.normalAttribute);
    this.geometry.setAttribute('uv', new THREE.BufferAttribute(allUv, 2));
    this.geometry.setIndex(index);
    // The hero is always drawn; a static generous bound keeps anything that asks for one happy.
    this.geometry.boundingSphere = new THREE.Sphere(new THREE.Vector3(0, 0.9, 0), 2.4);
  }

  /** The same garments on someone else: the pattern is shared, and only what moves is their own. */
  twin(): SeekerCloth {
    const twin = Object.create(SeekerCloth.prototype) as SeekerCloth;
    const position = new Float32Array(this.position.length), normal = new Float32Array(this.normal.length);
    const positionAttribute = new THREE.BufferAttribute(position, 3).setUsage(THREE.DynamicDrawUsage);
    const normalAttribute = new THREE.BufferAttribute(normal, 3).setUsage(THREE.DynamicDrawUsage);
    // Attributes wrap the shared arrays afresh, so disposing one wearer's buffers leaves the others alone.
    const geometry = new THREE.BufferGeometry();
    geometry.setAttribute('position', positionAttribute);
    geometry.setAttribute('normal', normalAttribute);
    geometry.setAttribute('uv', new THREE.BufferAttribute(this.geometry.getAttribute('uv').array, 2));
    geometry.setIndex(new THREE.BufferAttribute(this.geometry.index!.array, 1));
    geometry.boundingSphere = this.geometry.boundingSphere!.clone();
    Object.assign(twin, this, {
      geometry, position, normal, positionAttribute, normalAttribute,
      p: new Float64Array(this.p.length), q: new Float64Array(this.q.length), goal: new Float64Array(this.goal.length),
      ready: false,
    });
    return twin;
  }

  /** Has the GPU work out the surface for `mesh`, which must wear this geometry and not have been drawn yet. */
  hang(mesh: THREE.Mesh<THREE.BufferGeometry, THREE.Material>): void {
    this.drape = new Drape(mesh, this.pattern, this.count);
  }

  /** Drop all momentum and snap to the drape (spawn, teleport). */
  reset(): void {
    this.ready = false;
  }

  /** @param rate solver steps a second. Half the usual holds up for anyone not seen close to. */
  update(bones: readonly THREE.Bone[], frame: ClothFrame, dt: number, rate = 110): void {
    this.writeGoals(bones);
    if (!this.ready) {
      this.p.set(this.goal);
      this.q.set(this.goal);
      this.ready = true;
    }
    if (dt > 0) {
      const steps = clamp(Math.ceil(dt * rate), 1, 5);
      const h = dt / steps;
      this.blow(frame);
      for (let s = 1; s <= steps; s++) this.step(bones, frame, h, 1 / (steps - s + 1));
    }
    if (this.drape) this.send(this.drape, frame);
    else this.skin(frame);
  }

  /** The lattice in root space, for the GPU. */
  private send(drape: Drape, f: ClothFrame): void {
    const { p } = this, { particles } = drape;
    const cos = Math.cos(f.yaw), sin = Math.sin(f.yaw);
    for (let i = 0; i < this.count; i++) {
      const x = p[i * 3]! - f.x, z = p[i * 3 + 2]! - f.z;
      particles[i * 4] = cos * x - sin * z;
      particles[i * 4 + 1] = p[i * 3 + 1]! - f.y;
      particles[i * 4 + 2] = sin * x + cos * z;
    }
    drape.send();
  }

  private writeGoals(bones: readonly THREE.Bone[]): void {
    const c = bones[B.chest]!.matrixWorld.elements, h = bones[B.hips]!.matrixWorld.elements, l = bones[B.armL]!.matrixWorld.elements;
    const { goal, restChest, restHips, restArm, hipShare, armShare } = this;
    for (let i = 0; i < this.count; i++) {
      const o = i * 3;
      const t = hipShare[i]!;
      const ax = restChest[o]!, ay = restChest[o + 1]!, az = restChest[o + 2]!;
      const bx = restHips[o]!, by = restHips[o + 1]!, bz = restHips[o + 2]!;
      for (let a = 0; a < 3; a++) {
        const fromChest = c[a]! * ax + c[a + 4]! * ay + c[a + 8]! * az + c[a + 12]!;
        const fromHips = h[a]! * bx + h[a + 4]! * by + h[a + 8]! * bz + h[a + 12]!;
        goal[o + a] = fromChest + (fromHips - fromChest) * t;
      }
      const k = armShare[i]!;
      if (k === 0) continue;
      const dx = restArm[o]!, dy = restArm[o + 1]!, dz = restArm[o + 2]!;
      for (let a = 0; a < 3; a++) {
        goal[o + a] = goal[o + a]! + (l[a]! * dx + l[a + 4]! * dy + l[a + 8]! * dz + l[a + 12]! - goal[o + a]!) * k;
      }
    }
  }

  /** Travelling flutter, strongest at the free hem and with speed. */
  private blow(f: ClothFrame): void {
    const { wave, cv, cu, flutter } = this;
    for (let i = 0; i < this.count; i++) {
      const v = cv[i]!;
      wave[i] = (Math.sin(f.time * (6 + f.speed * 1.3) - v * 6.5 + cu[i]! * 4) * (0.35 + f.speed * 0.95)
        + Math.sin(f.time * 3.1 + cu[i]! * 7 + v * 3) * 0.5) * flutter[i]!;
    }
  }

  private step(bones: readonly THREE.Bone[], f: ClothFrame, h: number, blend: number): void {
    const { p, q, goal, cv, pull, drag, wave: waves, pinned, link, linkRest, linkPull, linkFree } = this, ties = linkRest.length;
    const back = -Math.sin(f.yaw), backZ = -Math.cos(f.yaw);
    const windX = 0.9 + 0.5 * Math.sin(f.time * 0.7), windZ = 0.35 + 0.4 * Math.sin(f.time * 0.43 + 1);
    const ratio = h / this.lastH;
    this.lastH = h;
    for (let i = 0; i < this.count; i++) {
      const o = i * 3;
      if (pinned[i] === 1) {
        // Interpolate the anchor across substeps so fast turns never tear the neckline.
        for (let a = 0; a < 3; a++) {
          q[o + a] = p[o + a]!;
          p[o + a] = p[o + a]! + (goal[o + a]! - p[o + a]!) * blend;
        }
        continue;
      }
      const v = cv[i]!;
      let vx = ((p[o]! - q[o]!) / h) * ratio, vy = ((p[o + 1]! - q[o + 1]!) / h) * ratio, vz = ((p[o + 2]! - q[o + 2]!) / h) * ratio;
      const cap = Math.sqrt(vx * vx + vy * vy + vz * vz);
      if (cap > 16) { const k = 16 / cap; vx *= k; vy *= k; vz *= k; }
      const rx = vx - windX, ry = vy, rz = vz - windZ;
      const air = Math.sqrt(rx * rx + ry * ry + rz * rz);
      const slow = drag[i]! * air + 0.9;
      const k = pull[i]! * (1 - 0.55 * f.roll);
      const wave = waves[i]!;
      vx += (k * (goal[o]! - p[o]!) - slow * rx - back * wave) * h;
      vy += (k * (goal[o + 1]! - p[o + 1]!) - slow * ry - 9.81 * (0.45 + 0.55 * v)) * h;
      vz += (k * (goal[o + 2]! - p[o + 2]!) - slow * rz - backZ * wave) * h;
      const damp = 1 - 1.6 * h;
      q[o] = p[o]!; q[o + 1] = p[o + 1]!; q[o + 2] = p[o + 2]!;
      p[o] = p[o]! + vx * damp * h;
      p[o + 1] = p[o + 1]! + vy * damp * h;
      p[o + 2] = p[o + 2]! + vz * damp * h;
    }
    this.leash(f.roll);
    for (let it = 0; it < 4; it++) {
      for (let l = 0; l < ties; l++) {
        const a = link[l * 2]!, b = link[l * 2 + 1]!;
        const ax = p[a]!, ay = p[a + 1]!, az = p[a + 2]!, bx = p[b]!, by = p[b + 1]!, bz = p[b + 2]!;
        const dx = bx - ax, dy = by - ay, dz = bz - az;
        const d = Math.sqrt(dx * dx + dy * dy + dz * dz) || 1e-6;
        const k = ((d - linkRest[l]!) / d) * linkPull[l]!, wa = linkFree[l * 2]!, wb = linkFree[l * 2 + 1]!;
        p[a] = ax + dx * k * wa; p[a + 1] = ay + dy * k * wa; p[a + 2] = az + dz * k * wa;
        p[b] = bx - dx * k * wb; p[b + 1] = by - dy * k * wb; p[b + 2] = bz - dz * k * wb;
      }
      if (it & 1) this.collide(bones, f);
    }
  }

  /** Worn cloth is heavy and tied down: wind and falls lift it, but never peel it off the body. */
  private leash(roll: number): void {
    const { p, goal, pinned, reach, lift } = this;
    const loose = 1 + 0.5 * roll;
    for (let i = 0; i < this.count; i++) {
      if (pinned[i] === 1) continue;
      const o = i * 3;
      const dx = p[o]! - goal[o]!, dz = p[o + 2]! - goal[o + 2]!;
      const dy = Math.min(p[o + 1]! - goal[o + 1]!, lift[i]! * loose);
      const d = Math.sqrt(dx * dx + dy * dy + dz * dz), most = reach[i]! * loose;
      const k = d > most ? most / d : 1;
      p[o] = goal[o]! + dx * k;
      p[o + 1] = goal[o + 1]! + dy * k;
      p[o + 2] = goal[o + 2]! + dz * k;
    }
  }

  private collide(bones: readonly THREE.Bone[], f: ClothFrame): void {
    const { p, q, free } = this;
    this.tuckUnderPack(bones);
    for (let c = 0; c < COLLIDERS.length; c++) {
      const { bone, y0, y1, rx, rz, ox, oz, ball } = COLLIDERS[c]!;
      const m = bones[bone]!.matrixWorld.elements;
      const m0 = m[0]!, m1 = m[1]!, m2 = m[2]!, m4 = m[4]!, m5 = m[5]!, m6 = m[6]!, m8 = m[8]!, m9 = m[9]!, m10 = m[10]!;
      const tx = m[12]!, ty = m[13]!, tz = m[14]!;
      const reach = Math.max(Math.abs(y0), Math.abs(y1)) + 0.25, within = reach * reach, rx2 = rx * rx, rz2 = rz * rz;
      for (let i = 0; i < free.length; i++) {
        const o = free[i]!;
        const x = p[o]! - tx, y = p[o + 1]! - ty, z = p[o + 2]! - tz;
        if (x * x + y * y + z * z > within) continue;
        const ly = m4 * x + m5 * y + m6 * z;
        if (ly < y0 || ly > y1) continue;
        const lx = m0 * x + m1 * y + m2 * z - ox;
        const lz = m8 * x + m9 * y + m10 * z - oz;
        const e = Math.sqrt((lx * lx + (ball ? ly * ly : 0)) / rx2 + (lz * lz) / rz2);
        if (e >= 1 || e < 1e-4) continue;
        const g = 1 / e - 1;
        const px = lx * g, py = ball ? ly * g : 0, pz = lz * g;
        p[o] = p[o]! + m0 * px + m4 * py + m8 * pz;
        p[o + 1] = p[o + 1]! + m1 * px + m5 * py + m9 * pz;
        p[o + 2] = p[o + 2]! + m2 * px + m6 * py + m10 * pz;
      }
    }
    for (let i = 0; i < this.count; i++) {
      const o = i * 3;
      const floor = f.groundY + f.slopeX * (p[o]! - f.x) + f.slopeZ * (p[o + 2]! - f.z) + 0.026;
      if (p[o + 1]! < floor) {
        p[o + 1] = floor;
        // Turf friction.
        q[o] = q[o]! + (p[o]! - q[o]!) * 0.25;
        q[o + 2] = q[o + 2]! + (p[o + 2]! - q[o + 2]!) * 0.25;
      }
    }
  }

  /** Bow and quiver are worn over the drape: billowing cloth may never swallow them. */
  private tuckUnderPack(bones: readonly THREE.Bone[]): void {
    const { p, pinned } = this;
    const m = bones[B.pack]!.matrixWorld.elements;
    for (let i = 0; i < this.count; i++) {
      if (pinned[i] === 1) continue;
      const o = i * 3;
      const x = p[o]! - m[12]!, y = p[o + 1]! - m[13]!, z = p[o + 2]! - m[14]!;
      const bx = m[0]! * x + m[1]! * y + m[2]! * z + PACK[0] - BOW_AT[0];
      const by = m[4]! * x + m[5]! * y + m[6]! * z + PACK[1] - BOW_AT[1];
      const bz = m[8]! * x + m[9]! * y + m[10]! * z + PACK[2];
      const along = TILT_COS * by - TILT_SIN * bx;
      const across = TILT_COS * bx + TILT_SIN * by;
      // Clearance is tight below the quiver, looser under the slim lower limb, open elsewhere.
      const free = Math.max(0, Math.abs(across - 0.085) - 0.12) + Math.max(0, -0.58 - along);
      const limit = 0.14 + 0.07 * smooth(-0.24, -0.36, along) + free * 1.5;
      if (bz <= limit) continue;
      const push = limit - bz;
      p[o] = p[o]! + m[8]! * push;
      p[o + 1] = p[o + 1]! + m[9]! * push;
      p[o + 2] = p[o + 2]! + m[10]! * push;
    }
  }

  /** Evaluate the smooth surface in root space. */
  private skin(f: ClothFrame): void {
    const { p, wi, wp, wu, wv, position, normal, fold, foldU, foldV, thick, surfaceCount: S } = this;
    const cos = Math.cos(f.yaw), sin = Math.sin(f.yaw);
    for (let s = 0; s < S; s++) {
      let x = 0, y = 0, z = 0, ux = 0, uy = 0, uz = 0, vx = 0, vy = 0, vz = 0;
      for (let k = s * 16; k < s * 16 + 16; k++) {
        const o = wi[k]! * 3;
        const a = p[o]!, b = p[o + 1]!, c = p[o + 2]!;
        const w = wp[k]!, wa = wu[k]!, wb = wv[k]!;
        x += a * w; y += b * w; z += c * w;
        ux += a * wa; uy += b * wa; uz += c * wa;
        vx += a * wb; vy += b * wb; vz += c * wb;
      }
      const lu = 1 / (Math.sqrt(ux * ux + uy * uy + uz * uz) || 1), lv = 1 / (Math.sqrt(vx * vx + vy * vy + vz * vz) || 1);
      ux *= lu; uy *= lu; uz *= lu; vx *= lv; vy *= lv; vz *= lv;
      // u runs left→right, v runs down: v × u faces away from the body.
      let nx = vy * uz - vz * uy, ny = vz * ux - vx * uz, nz = vx * uy - vy * ux;
      const ln = 1 / (Math.sqrt(nx * nx + ny * ny + nz * nz) || 1);
      nx *= ln; ny *= ln; nz *= ln;
      const d = fold[s]!;
      x += nx * d - f.x; y += ny * d - f.y; z += nz * d - f.z;
      const du = foldU[s]!, dv = foldV[s]!;
      nx -= ux * du + vx * dv; ny -= uy * du + vy * dv; nz -= uz * du + vz * dv;
      const l2 = 1 / Math.sqrt(nx * nx + ny * ny + nz * nz);
      nx *= l2; ny *= l2; nz *= l2;
      const lx = cos * x - sin * z, lz = sin * x + cos * z;
      const mx = cos * nx - sin * nz, mz = sin * nx + cos * nz;
      const t = thick[s]!;
      const a = s * 3, b = (S + s) * 3;
      position[a] = lx + mx * t; position[a + 1] = y + ny * t; position[a + 2] = lz + mz * t;
      position[b] = lx - mx * t; position[b + 1] = y - ny * t; position[b + 2] = lz - mz * t;
      normal[a] = mx; normal[a + 1] = ny; normal[a + 2] = mz;
      normal[b] = -mx; normal[b + 1] = -ny; normal[b + 2] = -mz;
    }
    const { rimSource, rimBase } = this;
    for (let r = 0; r < rimSource.length; r += 4) {
      const a = rimSource[r]! * 3, b = rimSource[r + 1]! * 3;
      // Edge normal = along-edge × face normal.
      const ex = position[b]! - position[a]!, ey = position[b + 1]! - position[a + 1]!, ez = position[b + 2]! - position[a + 2]!;
      const nx = normal[a]!, ny = normal[a + 1]!, nz = normal[a + 2]!;
      let ox = ey * nz - ez * ny, oy = ez * nx - ex * nz, oz = ex * ny - ey * nx;
      const l = 1 / (Math.sqrt(ox * ox + oy * oy + oz * oz) || 1);
      ox *= l; oy *= l; oz *= l;
      for (let k = 0; k < 4; k++) {
        const from = (k < 2 ? 0 : S * 3) + (k & 1 ? b : a);
        const to = (rimBase + r + k) * 3;
        position[to] = position[from]!; position[to + 1] = position[from + 1]!; position[to + 2] = position[from + 2]!;
        normal[to] = ox; normal[to + 1] = oy; normal[to + 2] = oz;
      }
    }
    this.positionAttribute.needsUpdate = true;
    this.normalAttribute.needsUpdate = true;
  }
}
