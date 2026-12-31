import * as THREE from 'three';
import { clamp, mix, smooth, spline } from './geometry';
import type { V3 } from './geometry';
import { B, BOW_AT, BOW_TILT, bindPosition } from './skeleton';
import { CLOAK_UV, LINING_UV, PIPING_UV, RIBBON_UV } from './clothTexture';
import type { CloakLayout } from './clothTexture';

/**
 * Secondary cloth: a deliberately tiny position-based lattice (not a full cloth sim) steered toward
 * an art-directed drape, then up-sampled with precomputed Catmull-Rom weights to a smooth, thick
 * garment. ~100 particles total; every per-frame path works on preallocated typed arrays.
 */

/* ------------------------------------------------------------- the drape */

const CLOAK_COLS = 7;
const CLOAK_ROWS = 9;

/** Neckline across the shoulders, left (-X) to right: [cu, x, y, z]. */
const PINS: ReadonlyArray<readonly number[]> = [
  [0, -0.262, 1.385, -0.005], [0.17, -0.238, 1.405, 0.095], [0.38, -0.135, 1.43, 0.142],
  [0.6, -0.01, 1.44, 0.15], [0.8, 0.098, 1.43, 0.144], [1, 0.178, 1.405, 0.12],
];
/** Hem line at full lattice length: [cu, x, z]. */
const HEM: ReadonlyArray<readonly number[]> = [
  [0, -0.4, 0.06], [0.17, -0.355, 0.2], [0.38, -0.215, 0.275], [0.6, -0.04, 0.285], [0.8, 0.12, 0.245], [1, 0.235, 0.17],
];
const latticeLength = (cu: number): number => mix(1.1, 0.6, cu);

/** Slashed hem: long left tail, a notch, a second tail, then a short right side. [cu, length]. */
const CUT: ReadonlyArray<readonly [number, number]> = [
  [0, 0.74], [5 / 24, 0.955], [10 / 24, 0.655], [15 / 24, 0.735], [1, 0.4],
];
function cutLength(u: number): number {
  for (let i = 1; i < CUT.length; i++) {
    const a = CUT[i - 1]!, b = CUT[i]!;
    if (u <= b[0] + 1e-9) return mix(a[1], b[1], (u - a[0]) / (b[0] - a[0]));
  }
  return CUT[CUT.length - 1]![1];
}

function cloakRest(cu: number, cv: number): V3 {
  const [x0, y0, z0] = spline(PINS, cu) as V3;
  const [x1, z1] = spline(HEM, cu) as [number, number];
  const out = 1 - Math.pow(Math.max(0, 1 - cv), 1.5);
  return [mix(x0, x1, cv), y0 - latticeLength(cu) * cv * 0.985, mix(z0, z1, out * 0.75 + cv * 0.25)];
}

const RIBBONS = [
  { at: [0.128, 0.985, 0.142] as V3, length: 0.62, w0: 0.03, w1: 0.052, out: 0.1, side: 0.09 },
  { at: [0.178, 0.98, 0.095] as V3, length: 0.47, w0: 0.026, w1: 0.046, out: 0.07, side: 0.12 },
];
const RIBBON_ROWS = 7;

/* --------------------------------------------------------------- lattice */

interface Collider { bone: number; y0: number; y1: number; rx: number; rz: number; ox: number; oz: number }

/** Elliptic cylinders in bone space; `y` relative to the joint. */
const COLLIDERS: ReadonlyArray<Collider> = [
  { bone: B.chest, y0: -0.2, y1: 0.17, rx: 0.205, rz: 0.143, ox: 0, oz: 0 },
  { bone: B.spine, y0: -0.08, y1: 0.18, rx: 0.17, rz: 0.13, ox: 0, oz: 0 },
  { bone: B.hips, y0: -0.17, y1: 0.09, rx: 0.215, rz: 0.178, ox: 0, oz: 0.012 },
  { bone: B.hips, y0: -0.35, y1: -0.15, rx: 0.24, rz: 0.2, ox: 0, oz: 0.012 }, // coat skirts
  { bone: B.head, y0: -0.1, y1: 0.22, rx: 0.15, rz: 0.2, ox: 0, oz: 0.02 },
  { bone: B.thighL, y0: -0.43, y1: 0.02, rx: 0.112, rz: 0.118, ox: 0, oz: 0 },
  { bone: B.thighR, y0: -0.43, y1: 0.02, rx: 0.112, rz: 0.118, ox: 0, oz: 0 },
  { bone: B.shinL, y0: -0.42, y1: 0.02, rx: 0.088, rz: 0.092, ox: 0, oz: 0.008 },
  { bone: B.shinR, y0: -0.42, y1: 0.02, rx: 0.088, rz: 0.092, ox: 0, oz: 0.008 },
  { bone: B.armL, y0: -0.29, y1: 0.03, rx: 0.075, rz: 0.08, ox: 0, oz: 0 },
  { bone: B.foreL, y0: -0.33, y1: 0.03, rx: 0.086, rz: 0.088, ox: 0, oz: 0 },
];

const PACK = bindPosition(B.pack);
const TILT_COS = Math.cos(BOW_TILT);
const TILT_SIN = Math.sin(BOW_TILT);

interface Patch {
  cols: number;
  rows: number;
  first: number;
  rest: (cu: number, cv: number) => V3;
}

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
  readonly layout: CloakLayout;

  private readonly count: number;
  private readonly p: Float64Array;
  private readonly q: Float64Array;
  private readonly goal: Float64Array;
  private readonly restHips: Float64Array;
  private readonly restChest: Float64Array;
  private readonly hang: Float32Array;
  private readonly cu: Float32Array;
  private readonly pinned: Uint8Array;
  private readonly link: Uint16Array;
  private readonly linkRest: Float32Array;
  private readonly linkStiff: Float32Array;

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
  private lastH = 1 / 120;
  private ready = false;

  constructor() {
    const patches: Patch[] = [{ cols: CLOAK_COLS, rows: CLOAK_ROWS, first: 0, rest: cloakRest }];
    let first = CLOAK_COLS * CLOAK_ROWS;
    for (const r of RIBBONS) {
      patches.push({
        cols: 2, rows: RIBBON_ROWS, first,
        rest: (cu, cv) => {
          const w = mix(r.w0, r.w1, cv) * (cu * 2 - 1);
          return [r.at[0] + r.side * cv + w * 0.8, r.at[1] - r.length * cv * 0.985, r.at[2] + r.out * cv - w * 0.55];
        },
      });
      first += 2 * RIBBON_ROWS;
    }
    this.count = first;
    const n = this.count;
    this.p = new Float64Array(n * 3);
    this.q = new Float64Array(n * 3);
    this.goal = new Float64Array(n * 3);
    this.restHips = new Float64Array(n * 3);
    this.restChest = new Float64Array(n * 3);
    this.hang = new Float32Array(n);
    this.cu = new Float32Array(n);
    this.pinned = new Uint8Array(n);

    const hips = bindPosition(B.hips), chest = bindPosition(B.chest);
    const links: number[] = [], rests: number[] = [], stiffs: number[] = [];
    const restAt: V3[] = [];
    patches.forEach((patch, k) => {
      for (let r = 0; r < patch.rows; r++) {
        for (let c = 0; c < patch.cols; c++) {
          const i = patch.first + r * patch.cols + c;
          const cv = r / (patch.rows - 1);
          const at = patch.rest(c / (patch.cols - 1), cv);
          restAt[i] = at;
          for (let a = 0; a < 3; a++) {
            this.restHips[i * 3 + a] = at[a]! - hips[a]!;
            this.restChest[i * 3 + a] = at[a]! - chest[a]!;
          }
          this.hang[i] = k === 0 ? cv : 1 + cv; // ribbons (1..2) are owned by the hips
          this.cu[i] = c / (patch.cols - 1);
          this.pinned[i] = r === 0 ? 1 : 0;
        }
      }
    });
    const tie = (a: number, b: number, stiff: number): void => {
      const p = restAt[a]!, q = restAt[b]!;
      links.push(a, b);
      rests.push(Math.hypot(p[0] - q[0], p[1] - q[1], p[2] - q[2]));
      stiffs.push(stiff);
    };
    for (const { cols, rows, first: f } of patches) {
      const id = (c: number, r: number): number => f + r * cols + c;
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
    }
    this.link = Uint16Array.from(links);
    this.linkRest = Float32Array.from(rests);
    this.linkStiff = Float32Array.from(stiffs);

    /* ---- surface tables ---- */
    const wi: number[] = [], wp: number[] = [], wu: number[] = [], wv: number[] = [];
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
    const point = (patch: Patch, cu: number, cv: number): void => {
      const a = cubic(cu, patch.cols), b = cubic(cv, patch.rows);
      for (let r = 0; r < 4; r++) {
        for (let c = 0; c < 4; c++) {
          wi.push(patch.first + b.i[r]! * patch.cols + a.i[c]!);
          wp.push(a.w[c]! * b.w[r]!); wu.push(a.d[c]! * b.w[r]!); wv.push(a.w[c]! * b.d[r]!);
        }
      }
    };

    // Cloth-space metric of the cloak, shared with the painter.
    const metric = (cu: number, cv: number): [number, number] => {
      let x = 0;
      const steps = 24;
      let prev = cloakRest(0.5, cv);
      for (let s = 1; s <= steps; s++) {
        const p = cloakRest(mix(0.5, cu, s / steps), cv);
        x += Math.hypot(p[0] - prev[0], p[2] - prev[2], (p[1] - prev[1]) * 0.3);
        prev = p;
      }
      return [cu < 0.5 ? -x : x, cv * latticeLength(cu)];
    };
    const NU = 24, NV = 26;
    const at: Array<[number, number]> = [];
    for (let j = 0; j <= NV; j++) {
      for (let i = 0; i <= NU; i++) {
        const u = i / NU;
        at.push(metric(u, ((j / NV) * cutLength(u)) / latticeLength(u)));
      }
    }
    const xs = at.map((a) => a[0]), ys = at.map((a) => a[1]);
    const minX = Math.min(...xs) - 0.004, width = Math.max(...xs) + 0.004 - minX, height = Math.max(...ys) + 0.004;
    const outline: Array<[number, number, boolean]> = [];
    const gridAt = (i: number, j: number): [number, number] => at[j * (NU + 1) + i]!;
    for (let j = 0; j < NV; j++) outline.push([...gridAt(0, j), true]);
    for (let i = 0; i < NU; i++) outline.push([...gridAt(i, NV), true]);
    for (let j = NV; j > 0; j--) outline.push([...gridAt(NU, j), true]);
    outline.push([...gridAt(NU, 0), false], [...gridAt(0, 0), false]);
    const [emblemX, emblemY] = metric(0.375, 0.268);
    this.layout = { minX, width, height, outline, emblem: [emblemX, emblemY] };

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

    for (let j = 0; j <= NV; j++) {
      for (let i = 0; i <= NU; i++) {
        const u = i / NU;
        const [x, y] = gridAt(i, j);
        const cv = y / latticeLength(u);
        point(patches[0]!, u, cv);
        // Sculpted pleats: broad flutes that open toward the hem but leave the emblem calm.
        const near = Math.exp(-(((x - emblemX) / 0.17) ** 2 + ((y - emblemY) / 0.19) ** 2));
        const amp = 0.021 * smooth(0.04, 0.75, y) * (1 - 0.85 * near);
        const k = 47, phase = x * k + y * 2.2 + 0.5;
        fold.push(amp * Math.sin(phase));
        foldU.push(amp * k * Math.cos(phase));
        foldV.push(amp * 2.2 * Math.cos(phase));
        thick.push(0.0045);
        uv.push(((x - minX) / width) * CLOAK_UV.w, (y / height) * CLOAK_UV.h);
      }
    }
    sheet(NU, NV, 0);
    for (let k = 1; k < patches.length; k++) {
      const base = thick.length;
      const nu = 2, nv = 18;
      for (let j = 0; j <= nv; j++) {
        for (let i = 0; i <= nu; i++) {
          const cv = j / nv;
          // Swallow-tail end.
          const v = i === 1 ? cv * 0.93 : cv;
          point(patches[k]!, i / nu, v);
          fold.push(i === 1 ? 0.008 * smooth(0, 0.3, cv) : 0);
          foldU.push(0); foldV.push(0);
          thick.push(0.003);
          uv.push(RIBBON_UV.x + 0.004 + (i / nu) * (RIBBON_UV.w - 0.008), v * RIBBON_UV.h * 0.995);
        }
      }
      sheet(nu, nv, base);
    }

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
    for (let i = 0; i < total; i++) {
      const [x, y] = i < S ? [uv[i * 2]!, uv[i * 2 + 1]!] : i < this.rimBase ? LINING_UV : PIPING_UV;
      allUv[i * 2] = x;
      allUv[i * 2 + 1] = y;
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

  /** Drop all momentum and snap to the drape (spawn, teleport). */
  reset(): void {
    this.ready = false;
  }

  update(bones: readonly THREE.Bone[], frame: ClothFrame, dt: number): void {
    this.writeGoals(bones);
    if (!this.ready) {
      this.p.set(this.goal);
      this.q.set(this.goal);
      this.ready = true;
    }
    if (dt > 0) {
      const steps = clamp(Math.ceil(dt * 110), 1, 5);
      const h = dt / steps;
      for (let s = 1; s <= steps; s++) this.step(bones, frame, h, 1 / (steps - s + 1));
    }
    this.skin(frame);
  }

  private writeGoals(bones: readonly THREE.Bone[]): void {
    const c = bones[B.chest]!.matrixWorld.elements, h = bones[B.hips]!.matrixWorld.elements;
    const { goal, restChest, restHips, hang } = this;
    for (let i = 0; i < this.count; i++) {
      const o = i * 3;
      const v = hang[i]!;
      // Shoulders lead the cloak; its lower half settles behind the hips.
      const t = v > 1 ? 1 : smooth(0.05, 0.75, v) * 0.7;
      const ax = restChest[o]!, ay = restChest[o + 1]!, az = restChest[o + 2]!;
      const bx = restHips[o]!, by = restHips[o + 1]!, bz = restHips[o + 2]!;
      for (let a = 0; a < 3; a++) {
        const fromChest = c[a]! * ax + c[a + 4]! * ay + c[a + 8]! * az + c[a + 12]!;
        const fromHips = h[a]! * bx + h[a + 4]! * by + h[a + 8]! * bz + h[a + 12]!;
        goal[o + a] = fromChest + (fromHips - fromChest) * t;
      }
    }
  }

  private step(bones: readonly THREE.Bone[], f: ClothFrame, h: number, blend: number): void {
    const { p, q, goal, hang, cu, pinned, link, linkRest, linkStiff } = this;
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
      const ribbon = hang[i]! > 1;
      const v = ribbon ? hang[i]! - 1 : hang[i]!;
      let vx = ((p[o]! - q[o]!) / h) * ratio, vy = ((p[o + 1]! - q[o + 1]!) / h) * ratio, vz = ((p[o + 2]! - q[o + 2]!) / h) * ratio;
      const cap = Math.sqrt(vx * vx + vy * vy + vz * vz);
      if (cap > 16) { const k = 16 / cap; vx *= k; vy *= k; vz *= k; }
      const rx = vx - windX, ry = vy, rz = vz - windZ;
      const air = Math.sqrt(rx * rx + ry * ry + rz * rz);
      const drag = (ribbon ? 0.3 : 0.2) * air + 0.9;
      const k = (ribbon ? 9 : mix(120, 11, smooth(0, 0.8, v))) * (1 - 0.55 * f.roll);
      // Travelling flutter, strongest at the free hem and with speed.
      const flutter = (Math.sin(f.time * (6 + f.speed * 1.3) - v * 6.5 + cu[i]! * 4) * (0.35 + f.speed * 0.95)
        + Math.sin(f.time * 3.1 + cu[i]! * 7 + v * 3) * 0.5) * v;
      vx += (k * (goal[o]! - p[o]!) - drag * rx - back * flutter) * h;
      vy += (k * (goal[o + 1]! - p[o + 1]!) - drag * ry - 9.81 * (0.45 + 0.55 * v)) * h;
      vz += (k * (goal[o + 2]! - p[o + 2]!) - drag * rz - backZ * flutter) * h;
      const damp = 1 - 1.6 * h;
      q[o] = p[o]!; q[o + 1] = p[o + 1]!; q[o + 2] = p[o + 2]!;
      p[o] = p[o]! + vx * damp * h;
      p[o + 1] = p[o + 1]! + vy * damp * h;
      p[o + 2] = p[o + 2]! + vz * damp * h;
    }
    for (let it = 0; it < 4; it++) {
      for (let l = 0; l < linkRest.length; l++) {
        const i = link[l * 2]!, j = link[l * 2 + 1]!;
        const a = i * 3, b = j * 3;
        const dx = p[b]! - p[a]!, dy = p[b + 1]! - p[a + 1]!, dz = p[b + 2]! - p[a + 2]!;
        const d = Math.sqrt(dx * dx + dy * dy + dz * dz) || 1e-6;
        const wa = pinned[i] === 1 ? 0 : 1, wb = pinned[j] === 1 ? 0 : 1;
        if (wa + wb === 0) continue;
        const k = ((d - linkRest[l]!) / d) * linkStiff[l]! / (wa + wb);
        p[a] = p[a]! + dx * k * wa; p[a + 1] = p[a + 1]! + dy * k * wa; p[a + 2] = p[a + 2]! + dz * k * wa;
        p[b] = p[b]! - dx * k * wb; p[b + 1] = p[b + 1]! - dy * k * wb; p[b + 2] = p[b + 2]! - dz * k * wb;
      }
      if (it & 1) this.collide(bones, f);
    }
  }

  private collide(bones: readonly THREE.Bone[], f: ClothFrame): void {
    const { p, q, pinned } = this;
    this.tuckUnderPack(bones);
    for (let c = 0; c < COLLIDERS.length; c++) {
      const k = COLLIDERS[c]!;
      const m = bones[k.bone]!.matrixWorld.elements;
      const tx = m[12]!, ty = m[13]!, tz = m[14]!;
      const reach = Math.max(Math.abs(k.y0), Math.abs(k.y1)) + 0.25;
      for (let i = 0; i < this.count; i++) {
        if (pinned[i] === 1) continue;
        const o = i * 3;
        const x = p[o]! - tx, y = p[o + 1]! - ty, z = p[o + 2]! - tz;
        if (x * x + y * y + z * z > reach * reach) continue;
        const ly = m[4]! * x + m[5]! * y + m[6]! * z;
        if (ly < k.y0 || ly > k.y1) continue;
        const lx = m[0]! * x + m[1]! * y + m[2]! * z - k.ox;
        const lz = m[8]! * x + m[9]! * y + m[10]! * z - k.oz;
        const e = Math.sqrt((lx * lx) / (k.rx * k.rx) + (lz * lz) / (k.rz * k.rz));
        if (e >= 1 || e < 1e-4) continue;
        const g = 1 / e - 1;
        const px = lx * g, pz = lz * g;
        p[o] = p[o]! + m[0]! * px + m[8]! * pz;
        p[o + 1] = p[o + 1]! + m[1]! * px + m[9]! * pz;
        p[o + 2] = p[o + 2]! + m[2]! * px + m[10]! * pz;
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

  /** The quiver and bow are worn over the cloak: billowing cloth may never swallow them. */
  private tuckUnderPack(bones: readonly THREE.Bone[]): void {
    const { p } = this;
    const m = bones[B.pack]!.matrixWorld.elements;
    for (let i = CLOAK_COLS; i < CLOAK_COLS * CLOAK_ROWS; i++) {
      const o = i * 3;
      const x = p[o]! - m[12]!, y = p[o + 1]! - m[13]!, z = p[o + 2]! - m[14]!;
      const bx = m[0]! * x + m[1]! * y + m[2]! * z + PACK[0] - BOW_AT[0];
      const by = m[4]! * x + m[5]! * y + m[6]! * z + PACK[1] - BOW_AT[1];
      const bz = m[8]! * x + m[9]! * y + m[10]! * z + PACK[2];
      const along = TILT_COS * by - TILT_SIN * bx;
      const across = TILT_COS * bx + TILT_SIN * by;
      // Clearance is tight below the quiver, looser under the slim lower limb, open elsewhere.
      const free = Math.max(0, Math.abs(across - 0.085) - 0.12) + Math.max(0, -0.58 - along);
      const limit = 0.158 + 0.075 * smooth(-0.26, -0.4, along) + free * 1.5;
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
