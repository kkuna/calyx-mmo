import * as THREE from 'three';
import { GOLD, RUST, VERMILION } from './model';
import { clamp, mix, smooth } from './geometry';

/**
 * The cloak is painted procedurally into one small atlas: RGB = albedo, A = metal-thread mask.
 * Everything is evaluated as signed distances in *cloth metres*, so trims stay an even width along
 * the slashed hem and the emblem is never stretched by the drape.
 */

export const ATLAS = 768;
/** Atlas regions in UV space (v down). */
export const CLOAK_UV = { w: 0.86, h: 1 } as const;
export const RIBBON_UV = { x: 0.88, w: 0.12, h: 0.75 } as const;
export const LINING_UV: readonly [number, number] = [0.94, 0.83];
export const PIPING_UV: readonly [number, number] = [0.94, 0.95];

export interface CloakLayout {
  /** Cloth-space bounds in metres. */
  minX: number;
  width: number;
  height: number;
  /** Closed outline; edges flagged false (the hidden neckline) carry no trim. */
  outline: ReadonlyArray<readonly [x: number, y: number, trimmed: boolean]>;
  emblem: readonly [x: number, y: number];
}

const segment = (px: number, py: number, ax: number, ay: number, bx: number, by: number): number => {
  const dx = bx - ax, dy = by - ay;
  const t = clamp(((px - ax) * dx + (py - ay) * dy) / (dx * dx + dy * dy || 1), 0, 1);
  const ex = px - ax - dx * t, ey = py - ay - dy * t;
  return Math.sqrt(ex * ex + ey * ey);
};

const LATTICE = 128;
const random = new Float32Array(LATTICE * LATTICE);
for (let i = 0, seed = 7; i < random.length; i++) {
  seed = (seed * 16807) % 2147483647;
  random[i] = seed / 2147483647;
}
const hash = (x: number, y: number): number => random[(y & (LATTICE - 1)) * LATTICE + (x & (LATTICE - 1))]!;
const noise = (x: number, y: number): number => {
  const ix = Math.floor(x), iy = Math.floor(y);
  const fx = x - ix, fy = y - iy;
  const u = fx * fx * (3 - 2 * fx), v = fy * fy * (3 - 2 * fy);
  return mix(mix(hash(ix, iy), hash(ix + 1, iy), u), mix(hash(ix, iy + 1), hash(ix + 1, iy + 1), u), v);
};

/** `noise` along whole pixel rows: the column half of the lookup is worked out once. */
function noiseColumns(count: number, x: (i: number) => number): { at: Float64Array; row(y: number): void } {
  const at = new Float64Array(count), blend = new Float64Array(count), cell = new Int32Array(count);
  for (let i = 0; i < count; i++) {
    const v = x(i), f = v - Math.floor(v);
    cell[i] = Math.floor(v);
    blend[i] = f * f * (3 - 2 * f);
  }
  return {
    at,
    row(y) {
      const iy = Math.floor(y), fy = y - iy, v = fy * fy * (3 - 2 * fy);
      for (let i = 0; i < count; i++) {
        const ix = cell[i]!, u = blend[i]!;
        at[i] = mix(mix(hash(ix, iy), hash(ix + 1, iy), u), mix(hash(ix, iy + 1), hash(ix + 1, iy + 1), u), v);
      }
    },
  };
}

/**
 * "The Husk and the Bloom": a broken relay ring sheltering a seed between two folded sepals, over
 * three descending signal strokes. Units: emblem radius = 1, y down. Negative = inside the paint.
 */
function emblem(x0: number, y0: number): number {
  // Hand wobble: brush never travels perfectly straight.
  const x = x0 + (noise(x0 * 3.1 + 7, y0 * 3.1) - 0.5) * 0.06;
  const y = y0 + (noise(x0 * 3.1, y0 * 3.1 + 19) - 0.5) * 0.06;
  const ax = Math.abs(x);
  const r = Math.hypot(x, y);
  const angle = Math.atan2(ax, -y); // 0 at the top, PI at the bottom
  let d = 9;
  // Outer ring, open at the crown and at the foot, tapering like a loaded brush.
  if (angle > 0.36 && angle < 2.5) {
    d = Math.min(d, Math.abs(r - 0.93) - mix(0.085, 0.045, smooth(0.4, 2.5, angle)));
  }
  // Seed: tall lozenge with a dark core.
  const seed = (ax / 0.2 + Math.abs(y + 0.2) / 0.42 - 1) * 0.17;
  const core = (ax / 0.075 + Math.abs(y + 0.2) / 0.17 - 1) * 0.068;
  d = Math.min(d, Math.max(seed, -core));
  // Sepals: angular strokes cupping the seed.
  d = Math.min(d, segment(ax, y, 0.0, 0.52, 0.42, 0.12) - 0.075);
  d = Math.min(d, segment(ax, y, 0.42, 0.12, 0.44, -0.38) - 0.068 * (1 - 0.45 * smooth(0.1, -0.4, y)));
  d = Math.min(d, segment(ax, y, 0.44, -0.38, 0.27, -0.62) - 0.036);
  // Crown spark through the gap in the ring.
  d = Math.min(d, (ax / 0.075 + Math.abs(y + 0.97) / 0.2 - 1) * 0.07);
  // Signal strokes.
  d = Math.min(d, segment(ax, y, 0, 0.76, 0, 1.3) - 0.055 * (1 - 0.6 * smooth(0.8, 1.3, y)));
  d = Math.min(d, segment(ax, y, 0.24, 0.62, 0.24, 1.08) - 0.046 * (1 - 0.6 * smooth(0.7, 1.1, y)));
  return d;
}

export function paintClothAtlas(layout: CloakLayout): Uint8Array<ArrayBuffer> {
  const N = ATLAS;
  const data = new Uint8Array(N * N * 4);
  const c = (hex: number): [number, number, number] => [(hex >> 16) & 255, (hex >> 8) & 255, hex & 255];
  const base = c(VERMILION), deep = c(RUST), gold = c(GOLD);
  const pale = c(0xf4e8cb), dark = c(0x4e1712), lining = c(0x4a1a18);
  const outline = layout.outline;
  const cloakPx = Math.round(N * CLOAK_UV.w);
  const px = layout.width / cloakPx;
  const ribbonX = Math.round(N * RIBBON_UV.x);
  const ink = new Float64Array(4);
  const lay = (k: readonly [number, number, number], t: number, metal: number): void => {
    if (t <= 0) return;
    ink[0] = mix(ink[0]!, k[0], t); ink[1] = mix(ink[1]!, k[1], t); ink[2] = mix(ink[2]!, k[2], t); ink[3] = mix(ink[3]!, metal, t);
  };
  /** Shared weave + trim stack, `d` = metres in from the finished edge. */
  const trim = (d: number, along: number, soft: number): void => {
    lay(dark, 1 - smooth(0.021, 0.021 + soft * 1.6, d), 0);
    lay(gold, (1 - smooth(0.0165, 0.0165 + soft, d)) * (0.86 + 0.14 * Math.sin(along * 900)), 1);
    lay(gold, smooth(0.029 - soft, 0.029, d) * (1 - smooth(0.0325, 0.0325 + soft, d)), 1);
  };
  // Only trim within `REACH` of the edge is painted, so each row keeps a short list of candidates.
  const REACH = 0.11;
  const R = 0.122;
  // Trimmed edges as flat [ax, ay, bx, by, minX, maxX] records; `near` holds the current row's.
  const near = new Float64Array(outline.length * 6);
  const broad = noiseColumns(cloakPx, (i) => (layout.minX + (i + 0.5) * px) * 9);
  const fine = noiseColumns(cloakPx, (i) => (layout.minX + (i + 0.5) * px) * 24 + 5);
  // One call per row lets the engine compile this properly instead of patching one long-running loop.
  const paintRow = (j: number): void => {
    const y = ((j + 0.5) / N) * layout.height;
    let nearEnd = 0;
    outline.forEach((p, k) => {
      const q = outline[(k + 1) % outline.length]!;
      if (!p[2] || y <= Math.min(p[1], q[1]) - REACH || y >= Math.max(p[1], q[1]) + REACH) return;
      near[nearEnd] = p[0]; near[nearEnd + 1] = p[1]; near[nearEnd + 2] = q[0]; near[nearEnd + 3] = q[1];
      near[nearEnd + 4] = Math.min(p[0], q[0]) - REACH; near[nearEnd + 5] = Math.max(p[0], q[0]) + REACH;
      nearEnd += 6;
    });
    broad.row(y * 6);
    fine.row(y * 17);
    for (let i = 0; i < N; i++) {
      const o = (j * N + i) * 4;
      const weave = 1 + (hash(i, j) - 0.5) * 0.05 + ((i + (j & 1)) & 1 ? 0.012 : -0.012);
      if (i < cloakPx) {
        const x = layout.minX + (i + 0.5) * px;
        let d = 9;
        for (let n = 0; n < nearEnd; n += 6) {
          if (x < near[n + 4]! || x > near[n + 5]!) continue;
          d = Math.min(d, segment(x, y, near[n]!, near[n + 1]!, near[n + 2]!, near[n + 3]!));
        }
        const cloud = broad.at[i]! * 0.6 + fine.at[i]! * 0.4;
        lay(base, 1, 0);
        lay(deep, 0.55 * smooth(0.42, 1.05, y + (cloud - 0.5) * 0.25) + 0.12 * cloud, 0);
        // Rust hem band with running relay-triangles.
        if (d < REACH) {
          const band = smooth(0.105, 0.1, d) * smooth(0.04, 0.043, d);
          lay(deep, band * 0.75, 0);
          const run = ((x * 0.8 + y * 0.6) / 0.034) % 1;
          const tri = Math.abs((run < 0 ? run + 1 : run) - 0.5) * 2;
          const h = (d - 0.05) / 0.038;
          if (h > 0 && h < 1) lay(pale, smooth(0.02, 0.14, (1 - h) * 0.9 - tri) * 0.8, 0);
          trim(d, x + y, px * 1.5);
        }
        // Emblem: pale mineral paint, slightly worn along the weave.
        const ex = (x - layout.emblem[0]) / R, ey = (y - layout.emblem[1]) / R;
        if (Math.abs(ex) < 1.15 && ey > -1.3 && ey < 1.45) {
          const e = emblem(ex, ey) * R;
          const worn = smooth(0.12, 0.3, noise(x * 210, y * 46) * 0.7 + noise(x * 60, y * 60) * 0.5);
          lay(dark, smooth(0.0075, 0.001, e) * 0.55, 0);
          lay(pale, smooth(px, -px, e) * mix(0.72, 1, worn), 0);
        }
      } else if (i >= ribbonX && j < N * RIBBON_UV.h) {
        const u = (i - ribbonX + 0.5) / (N - ribbonX);
        const v = (j + 0.5) / (N * RIBBON_UV.h);
        lay(base, 1, 0);
        lay(deep, 0.35 + 0.5 * v, 0);
        const edge = Math.min(u, 1 - u) * 0.1;
        lay(gold, 1 - smooth(0.008, 0.011, edge), 1);
        for (const at of [0.76, 0.81, 0.93]) lay(gold, 1 - smooth(0.008, 0.013, Math.abs(v - at)), 1);
        const lozenge = Math.abs(u - 0.5) / 0.22 + Math.abs(v - 0.87) / 0.035;
        lay(pale, 1 - smooth(0.85, 1.0, lozenge), 0);
      } else if (j < N * 0.9) {
        lay(lining, 1, 0);
      } else {
        lay(gold, 1, 1);
      }
      data[o] = clamp(ink[0]! * weave, 0, 255);
      data[o + 1] = clamp(ink[1]! * weave, 0, 255);
      data[o + 2] = clamp(ink[2]! * weave, 0, 255);
      data[o + 3] = clamp(ink[3]! * 255, 0, 255);
    }
  };
  for (let j = 0; j < N; j++) paintRow(j);
  return data;
}

export function createClothTexture(layout: CloakLayout): THREE.DataTexture {
  const texture = new THREE.DataTexture(paintClothAtlas(layout), ATLAS, ATLAS, THREE.RGBAFormat, THREE.UnsignedByteType);
  texture.colorSpace = THREE.SRGBColorSpace;
  texture.magFilter = THREE.LinearFilter;
  texture.minFilter = THREE.LinearMipmapLinearFilter;
  texture.generateMipmaps = true;
  texture.anisotropy = 8;
  texture.needsUpdate = true;
  return texture;
}
