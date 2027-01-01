import * as THREE from 'three';
import { clamp, mix, smooth } from './geometry';
import { BONE, OCHRE, OXBLOOD, OXBLOOD_DEEP } from './palette';

/**
 * Every simulated garment is painted procedurally into one small atlas: RGB = albedo, A = worked
 * thread. Patterns are evaluated as signed distances in *cloth metres*, so borders stay an even
 * width along slashed hems and emblems are never stretched by the drape.
 */

export const ATLAS = 576;
/** Painted scale: about twice what the usual camera resolves. */
export const ATLAS_METRES = 0.768;

export type ClothStyle = 'mantle' | 'longTail' | 'shortTail' | 'sash' | 'ribbon' | 'apron';

/** One garment's place in the atlas and its flat pattern. */
export interface ClothChart {
  style: ClothStyle;
  /** Atlas rectangle in pixels. */
  rect: { readonly x: number; readonly y: number; readonly w: number; readonly h: number };
  /** Cloth-space bounds in metres; y runs down from the pinned edge. */
  minX: number;
  width: number;
  height: number;
  /** Closed outline; edges flagged false (the hidden pinned edge) carry no border. */
  outline: ReadonlyArray<readonly [x: number, y: number, trimmed: boolean]>;
  /** Where the emblem sits, for garments that bear one. */
  emblem: readonly [x: number, y: number, radius: number] | null;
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

type Ink = readonly [number, number, number];
const ink = (hex: number): Ink => [(hex >> 16) & 255, (hex >> 8) & 255, hex & 255];
const OX = ink(OXBLOOD), DEEP = ink(OXBLOOD_DEEP), GOLD = ink(OCHRE), PALE = ink(BONE);
const DARK = ink(0x35201b), EARTH = ink(0x6d5a43), SLATE = ink(0x4b4038), LINEN = ink(0xa3947a), SEA = ink(0x3c5f61);

const GROUND: Record<ClothStyle, readonly [base: Ink, low: Ink, border: Ink]> = {
  mantle: [OX, DEEP, GOLD],
  longTail: [OX, DEEP, GOLD],
  shortTail: [SLATE, DARK, GOLD],
  sash: [GOLD, EARTH, DEEP],
  ribbon: [LINEN, EARTH, SEA],
  apron: [OX, DEEP, GOLD],
};

/** Soft-edged stripe: 1 inside `half` of `at`. */
const stripe = (v: number, at: number, half: number, soft: number): number => 1 - smooth(half - soft, half + soft, Math.abs(v - at));
const fract = (v: number): number => v - Math.floor(v);

function paintChart(data: Uint8Array, chart: ClothChart): void {
  const { rect, style, outline, height, width, minX } = chart;
  const [base, low, border] = GROUND[style];
  const px = width / rect.w, py = height / rect.h, soft = Math.max(px, py) * 0.9;
  // Only borders within REACH of the edge are painted, so each row keeps a short candidate list.
  const REACH = 0.075;
  const near = new Float64Array(outline.length * 6);
  const broad = noiseColumns(rect.w, (i) => (minX + i * px) * 13);
  const fine = noiseColumns(rect.w, (i) => (minX + i * px) * 46 + 5);
  const c = new Float64Array(4);
  const lay = (k: Ink, t: number, thread: number): void => {
    if (t <= 0) return;
    c[0] = mix(c[0]!, k[0], t); c[1] = mix(c[1]!, k[1], t); c[2] = mix(c[2]!, k[2], t); c[3] = mix(c[3]!, thread, t);
  };
  for (let j = 0; j < rect.h; j++) {
    const y = (j + 0.5) * py;
    let end = 0;
    outline.forEach((p, k) => {
      const q = outline[(k + 1) % outline.length]!;
      if (!p[2] || y <= Math.min(p[1], q[1]) - REACH || y >= Math.max(p[1], q[1]) + REACH) return;
      near[end] = p[0]; near[end + 1] = p[1]; near[end + 2] = q[0]; near[end + 3] = q[1];
      near[end + 4] = Math.min(p[0], q[0]) - REACH; near[end + 5] = Math.max(p[0], q[0]) + REACH;
      end += 6;
    });
    broad.row(y * 9);
    fine.row(y * 31);
    for (let i = 0; i < rect.w; i++) {
      const x = minX + (i + 0.5) * px;
      let d = REACH;
      for (let n = 0; n < end; n += 6) {
        if (x < near[n + 4]! || x > near[n + 5]!) continue;
        d = Math.min(d, segment(x, y, near[n]!, near[n + 1]!, near[n + 2]!, near[n + 3]!));
      }
      const cloud = broad.at[i]!, grit = fine.at[i]!;
      // How well pigment has held here: hems and ridges have lost the most.
      const kept = 1 - 0.55 * smooth(0.5, 0.82, grit * 0.6 + cloud * 0.4 + 0.12 * (1 - smooth(0, 0.03, d)));
      c[0] = base[0]; c[1] = base[1]; c[2] = base[2]; c[3] = 0;
      lay(low, 0.7 * smooth(0.3, 1.05, y / height + (cloud - 0.5) * 0.3) + 0.2 * cloud, 0);

      // Borders are worked only near an edge; most of each garment is plain cloth.
      if (style === 'mantle') {
        if (d < REACH) {
          // Hem band of running peaks, then the couched border.
          lay(low, stripe(d, 0.045, 0.019, soft) * 0.8, 0);
          const run = Math.abs(fract((x * 0.9 + y * 0.5) / 0.03) - 0.5) * 2;
          const h = (d - 0.031) / 0.026;
          if (h > 0 && h < 1) lay(PALE, smooth(0.02, 0.2, (1 - h) * 0.9 - run) * 0.72 * kept, 0);
          lay(border, stripe(d, 0.0665, 0.0018, soft) * 0.85 * kept, 1);
        }
      } else if (style === 'longTail') {
        const v = height - y;
        for (const at of [0.155, 0.165, 0.315, 0.325]) lay(border, stripe(v, at, 0.0022, soft) * 0.85 * kept, 1);
        const run = Math.abs(fract(x / 0.022 + 0.5) - 0.5) * 2;
        const h = (v - 0.335) / 0.03;
        if (h > 0 && h < 1) lay(PALE, smooth(0.02, 0.2, 1 - h - run) * 0.7 * kept, 0);
      } else if (style === 'shortTail') {
        // Stacked chevrons, widely spaced.
        const v = fract((y - Math.abs(x - (minX + width / 2)) * 0.9) / 0.062);
        lay(border, stripe(v, 0.5, 0.055, 0.03) * 0.78 * kept * smooth(0.03, 0.05, y), 1);
        lay(PALE, stripe(v, 0.7, 0.026, 0.02) * 0.6 * kept * smooth(0.03, 0.05, y), 0);
      } else if (style === 'sash') {
        const v = height - y;
        for (const at of [0.05, 0.062, 0.1, 0.24, 0.252]) lay(border, stripe(v, at, 0.0032, soft) * 0.9 * kept, 0);
        const lozenge = Math.abs(x - (minX + width / 2)) / 0.011 + Math.abs(v - 0.08) / 0.0135;
        lay(PALE, (1 - smooth(0.85, 1.05, lozenge)) * 0.85 * kept, 0);
      } else if (style === 'ribbon') {
        lay(border, stripe(fract(y / 0.075), 0.5, 0.11, 0.03) * 0.7 * kept, 0);
      } else {
        const v = fract((y + Math.abs(x - (minX + width / 2)) * 0.8) / 0.05);
        lay(border, stripe(v, 0.5, 0.06, 0.035) * 0.7 * kept * smooth(height * 0.45, height * 0.55, y), 1);
      }
      // Bound edge: dark stitch channel, then worked thread, thinned by use.
      const wide = style === 'ribbon' ? 0.0045 : style === 'sash' ? 0.006 : 0.0095;
      if (d < 0.02) {
        lay(DARK, (1 - smooth(wide + 0.002, wide + 0.002 + soft * 2, d)) * 0.7, 0);
        lay(border, (1 - smooth(wide, wide + soft, d)) * kept * (0.82 + 0.18 * Math.sin((x + y) * 900)), 1);
      }

      if (chart.emblem) {
        const r = chart.emblem[2], ex = (x - chart.emblem[0]) / r, ey = (y - chart.emblem[1]) / r;
        if (Math.abs(ex) < 1.15 && ey > -1.3 && ey < 1.45) {
          const e = emblem(ex, ey) * r;
          const worn = smooth(0.16, 0.34, noise(x * 210, y * 46) * 0.7 + noise(x * 60, y * 60) * 0.5);
          lay(DARK, smooth(0.005, 0.0005, e) * 0.4, 0);
          lay(PALE, smooth(soft, -soft, e) * mix(0.25, 0.78, worn), 0);
        }
      }
      // Sun fade and grime drifting across everything.
      const tone = 0.86 + 0.26 * cloud + (grit - 0.5) * 0.14;
      const o = ((rect.y + j) * ATLAS + rect.x + i) * 4;
      data[o] = clamp(c[0]! * tone, 0, 255);
      data[o + 1] = clamp(c[1]! * tone, 0, 255);
      data[o + 2] = clamp(c[2]! * tone, 0, 255);
      data[o + 3] = clamp(c[3]! * 255, 0, 255);
    }
  }
}

export function createClothTexture(charts: readonly ClothChart[]): THREE.DataTexture {
  const data = new Uint8Array(ATLAS * ATLAS * 4);
  for (let i = 0; i < data.length; i += 4) { data[i] = OX[0]; data[i + 1] = OX[1]; data[i + 2] = OX[2]; }
  for (const chart of charts) paintChart(data, chart);
  const texture = new THREE.DataTexture(data, ATLAS, ATLAS, THREE.RGBAFormat, THREE.UnsignedByteType);
  texture.name = 'SeekerCloth';
  texture.colorSpace = THREE.SRGBColorSpace;
  // Linings reuse their garment's chart one whole tile to the right.
  texture.wrapS = THREE.RepeatWrapping;
  texture.magFilter = THREE.LinearFilter;
  texture.minFilter = THREE.LinearMipmapLinearFilter;
  texture.generateMipmaps = true;
  texture.anisotropy = 8;
  texture.needsUpdate = true;
  return texture;
}
