import * as THREE from 'three';
import { TAU } from '../body';
import { SkinnedMeshBuilder, clamp, loft, mix, smooth, spline, strand } from '../geometry';
import type { SkinFn, Surface, V3 } from '../geometry';
import { SKULL, buildHeadForm, onWrap } from '../head';
import { M } from '../palette';
import { reduce } from '../reduced';
import type { Reduced } from '../reduced';
import { B } from '../skeleton';
import { ADDED } from './shading';
import type { Style } from './traits';

/**
 * Hair beyond the sculpted scalp, one mesh per style, worn by everyone who picks it. It is laid on the scalp itself, and
 * under the brow wrap and the Reed crown, which keep their places on every head.
 */

/** How much of the modelled hair each style replaces; see `uIdShorn`. */
export const SHORN: Record<Style, 0 | 1 | 2> = { tail: 0, crop: 2, bob: 2, plait: 1, puff: 1, coil: 1, half: 1 };

/** Same merging distances as the outfit. */
const LIGHTER = [0.012, 0.028] as const;

const mine = (s: Surface): Surface => ({ ...s, metal: ADDED / 255 });
const H = { mid: mine(M.hair), deep: mine(M.hairDeep), light: mine(M.hairLight), bone: mine(M.bone), cord: mine(M.ochreCord), hide: mine(M.oxbloodHide) };

/** Deterministic scatter in -1..1, so a style is the same on every machine. */
function scatter(seed: number): () => number {
  let s = seed;
  return () => {
    s = (s * 16807) % 2147483647;
    return (s / 2147483647) * 2 - 1;
  };
}
type Scatter = () => number;
const tone = (r: number): Surface => (r > 0.45 ? H.light : r < -0.45 ? H.deep : H.mid);

const add = (a: V3, b: V3, k = 1): V3 => [a[0] + b[0] * k, a[1] + b[1] * k, a[2] + b[2] * k];
const norm = (v: V3): V3 => { const l = Math.hypot(...v) || 1; return [v[0] / l, v[1] / l, v[2] / l]; };
const cross = (a: V3, b: V3): V3 => [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]];

/* ------------------------------------------------------------------- scalp */

/** A point `lift` metres off the scalp in a direction from the middle of the skull. */
type Scalp = (d: V3, lift: number) => V3;

const LAT = 20, LON = 40;

/** Measures the sculpt, so locks lie on its real surface rather than on the nearest ellipsoid. */
export function measureScalp(head: THREE.BufferGeometry): Scalp {
  const grid = new Float32Array((LAT + 1) * LON).fill(NaN);
  const position = head.getAttribute('position');
  const cell = (d: V3): [number, number] => [(Math.acos(clamp(d[1], -1, 1)) / Math.PI) * LAT, ((Math.atan2(d[0], d[2]) / TAU + 1) % 1) * LON];
  for (let i = 0; i < position.count; i++) {
    const x = position.getX(i), y = position.getY(i), z = position.getZ(i);
    // Ears stand off the head, and hair goes over them by itself.
    if (y < 1.6 || (Math.abs(x) > 0.066 && y < 1.705 && z > -0.03 && z < 0.05)) continue;
    const q: V3 = [(x - SKULL.at[0]) / SKULL.r[0], (y - SKULL.at[1]) / SKULL.r[1], (z - SKULL.at[2]) / SKULL.r[2]];
    const l = Math.hypot(...q), [v, u] = cell([q[0] / l, q[1] / l, q[2] / l]);
    const at = Math.round(v) * LON + (Math.round(u) % LON);
    // Metres beyond the ellipsoid, near enough, along the same ray.
    const out = (l - 1) * 0.094;
    if (!(grid[at]! >= out)) grid[at] = out;
  }
  for (let pass = 0; pass < 8; pass++) {
    const was = grid.slice();
    for (let v = 0; v <= LAT; v++) for (let u = 0; u < LON; u++) {
      if (!Number.isNaN(was[v * LON + u]!)) continue;
      let sum = 0, n = 0;
      for (const [a, b] of [[v - 1, u], [v + 1, u], [v, u + 1], [v, u + LON - 1]] as const) {
        const near = a < 0 || a > LAT ? NaN : was[a * LON + (b % LON)]!;
        if (!Number.isNaN(near)) { sum += near; n++; }
      }
      if (n) grid[v * LON + u] = sum / n;
    }
  }
  const read = (v: number, u: number): number => grid[clamp(v, 0, LAT) * LON + (u % LON)]! || 0;
  return (d, lift) => {
    const n = norm(d), [v, u] = cell(n), i = Math.floor(v), k = Math.floor(u), s = v - i, t = u - k;
    const out = lift + clamp(mix(mix(read(i, k), read(i, k + 1), t), mix(read(i + 1, k), read(i + 1, k + 1), t), s), -0.006, 0.009);
    return [0, 1, 2].map((a) => SKULL.at[a]! + n[a]! * (SKULL.r[a]! + out)) as V3;
  };
}

const toward = (p: V3): V3 => norm([(p[0] - SKULL.at[0]) / SKULL.r[0], (p[1] - SKULL.at[1]) / SKULL.r[1], (p[2] - SKULL.at[2]) / SKULL.r[2]]);
/** Part way along the great circle between two directions. */
function between(a: V3, b: V3, t: number): V3 {
  const angle = Math.acos(clamp(a[0] * b[0] + a[1] * b[1] + a[2] * b[2], -1, 1));
  if (angle < 1e-4) return a;
  const p = Math.sin((1 - t) * angle) / Math.sin(angle), q = Math.sin(t * angle) / Math.sin(angle);
  return [a[0] * p + b[0] * q, a[1] * p + b[1] * q, a[2] * p + b[2] * q];
}
/** Direction to the middle of the brow wrap at `s` radians from straight ahead, positive to the right. */
const wrapAt = (s: number): V3 => toward(onWrap(s - Math.PI / 2, -0.001, 0));

/** Flat under the wrap there, from its upper edge to its lower. */
const beneath = (s: number): [V3, V3] => [onWrap(s - Math.PI / 2, 0.011, 0.0008), onWrap(s - Math.PI / 2, -0.009, 0.0008)];

/* ------------------------------------------------------------------ styles */

/** Short and tousled, growing forward from a whorl at the back of the crown. */
function crop(b: SkinnedMeshBuilder, scalp: Scalp, rnd: Scatter): void {
  const whorl = norm([0.16, 0.86, 0.5]);
  const rows = [[0.05, 6], [0.24, 10], [0.44, 14], [0.64, 17], [0.85, 20], [1.06, 21], [1.24, 20]] as const;
  for (const [away, count] of rows) {
    for (let k = 0; k < count; k++) {
      const turn = ((k + 0.5 + rnd() * 0.3) / count) * TAU + away * 1.3;
      const u = norm(cross(whorl, [1, 0, 0])), w = cross(whorl, u);
      const on = (a: number, t: number): V3 => norm([0, 1, 2].map((i) => whorl[i]! * Math.cos(a) + (u[i]! * Math.cos(t) + w[i]! * Math.sin(t)) * Math.sin(a)) as V3);
      const from = on(away + rnd() * 0.06, turn), reach = 0.52 + 0.16 * rnd(), swirl = 0.55 + 0.6 * rnd();
      const to = on(away + reach, turn + (swirl * 0.5) / Math.max(0.35, Math.sin(away + reach)));
      // Hair that would grow past the wrap is held beneath it.
      const line = wrapAt(Math.atan2(to[0], -to[2]))[1] + 0.055;
      const end = to[1] < line ? norm([to[0], line, to[2]]) : to;
      if (from[1] < line + 0.05) continue;
      const tuft = to[1] < line ? 0.3 : 1, rise = 0.0058 + 0.0034 * rnd();
      const path = [0, 0.3, 0.65, 1].map((t, i) => scalp(between(from, end, t), [-0.002, 0.0038, rise, mix(0.0008, 0.0068 + 0.0045 * rnd(), tuft)][i]!));
      const width = 0.0084 + 0.002 * rnd(), side = cross(between(from, end, 0.5), norm(add(end, from, -1)));
      b.add(strand(path, 5, 6, (v) => [width * mix(0.55, 1, smooth(0, 0.35, v)) * (1 - 0.88 * v ** 3), 0.0044 * smooth(-0.3, 0.3, v) * (1 - 0.8 * v ** 2)], tone(rnd()), side), B.head, 62);
    }
  }
}

/** Locks that leave the wrap at `s` and hang to `end`, standing off the head by `body`. */
function hang(scalp: Scalp, s: number, end: number, body: number, rnd: Scatter): V3[] {
  const out = (y: number, lift: number): V3 => {
    // Past the widest part of the head hair falls straight; it does not follow the neck in.
    const held = Math.max(y, 1.668), p = scalp(toward([SKULL.at[0] + Math.sin(s) * 0.07, held, SKULL.at[2] - Math.cos(s) * 0.088]), lift);
    return [p[0], y, p[2]];
  };
  const top = onWrap(s - Math.PI / 2, 0, 0)[1];
  // Over the ears and the listening shell's strap, round the back closer in.
  const ear = Math.exp(-(((Math.abs(s) - 1.65) / 0.42) ** 2)), drift = rnd() * 0.004;
  const wide = body + 0.0125 * ear;
  const fall = top - 0.03 - end;
  return [
    out(top - 0.016, 0.0015 + 0.0035 * ear), out(top - 0.032, wide * 0.72), out(top - 0.03 - fall * 0.35, wide + 0.002),
    add(out(top - 0.03 - fall * 0.7, wide + 0.003), [drift, 0, 0]),
    // Ends turn in toward the neck.
    add(out(end, wide - 0.006 + 0.002 * rnd()), [drift * 1.6, 0, 0]),
  ];
}

/** To the jaw all round from a side parting, framing the face. */
function bob(b: SkinnedMeshBuilder, scalp: Scalp, rnd: Scatter): void {
  const count = 42, first = 0.98;
  for (let k = 0; k < count; k++) {
    const t = (k + 0.5) / count, s = mix(first, TAU - first, t) + rnd() * 0.03;
    const a = s > Math.PI ? s - TAU : s, right = a > 0;
    const back = smooth(first, Math.PI, Math.abs(a));
    // The parting runs over the crown, left of the middle, and the locks nearest the face start nearest the brow.
    const from = norm([-0.2 * (1 - back), mix(0.72, 0.84, smooth(0, 0.5, back)), mix(-0.66, 0.5, back)]);
    const wrap = wrapAt(a), over = right ? 0.0062 : 0.0045;
    const fall = hang(scalp, a, mix(1.568, 1.562, back) + 0.0075 * rnd() - 0.008 * (1 - back), 0.0068 + 0.0014 * rnd(), rnd);
    const path = [
      scalp(from, 0.0012), scalp(between(from, wrap, 0.25), over + 0.001 * rnd()), scalp(between(from, wrap, 0.55), over + 0.001 * rnd()), scalp(between(from, wrap, 0.8), 0.003),
      ...beneath(a), ...fall,
    ];
    const width = 0.0125 + 0.002 * rnd();
    const side = cross(between(from, wrap, 0.4), norm(add(wrap, from, -1)));
    b.add(strand(path, 5, 15, (v) => [width * mix(0.5, 1, smooth(0, 0.25, v)) * (1 - 0.75 * smooth(0.8, 1, v) ** 2), mix(0.0024, 0.0046, smooth(0.45, 0.62, v)) * (1 - 0.6 * smooth(0.85, 1, v))],
      tone(rnd()), side), B.head, 62);
  }
  // Over the brow, combed from the parting and caught under the wrap.
  for (let k = 0; k < 13; k++) {
    const a = mix(-0.95, 0.95, (k + 0.5) / 13) + rnd() * 0.03, wrap = wrapAt(a), from = norm([-0.2 + 0.05 * a, 0.8, -0.5 + 0.1 * Math.abs(a)]);
    const mid = norm(add(between(from, wrap, 0.5), [0.16 * Math.sin(a * 1.6), 0, 0]));
    b.add(strand([scalp(from, 0.0012), scalp(between(from, mid, 0.6), 0.005), scalp(mid, 0.0056 + 0.001 * rnd()), beneath(a)[0]], 5, 8,
      (v) => [0.0098 * mix(0.45, 1, smooth(0, 0.4, v)), 0.0034], tone(rnd()), cross(mid, norm(add(wrap, from, -1)))), B.head, 62);
  }
  // The shorter wing that falls from the parting, in front of the temples.
  for (const [a, end, w] of [[0.9, 1.598, 0.0075], [-0.92, 1.604, 0.007]] as const) {
    b.add(strand(hang(scalp, a, end, 0.0058, rnd), 6, 10, (v) => [w * smooth(-0.2, 0.2, v) * (1 - 0.85 * v ** 3), 0.0036 * (1 - 0.7 * v)], H.mid, [Math.cos(a), 0, Math.sin(a)]), B.head, 62);
  }
}

/** Axis the tied hair leaves the head along, and the height up it where the cords end. */
const TIE: V3 = [0, 1.776, 0.074], OUT = norm([0, 0.68, 0.73]), CORDS = 0.03;

/** The same swing as the modelled tail. */
const tailSkin: SkinFn = (_x, y, z) => {
  const root = z < 0.1 ? smooth(0.1, 0.075, z) : 0;
  const mid = z > 0.14 ? smooth(1.765, 1.66, y) : 0, tip = smooth(1.64, 1.51, y);
  return [[B.tuft, (1 - mid) * (1 - root)], [B.tuftMid, mid * (1 - tip)], [B.tuftTip, mid * tip], [B.head, root * (1 - mid)]];
};

/** One heavy plait down the back. */
function plait(b: SkinnedMeshBuilder, _scalp: Scalp, rnd: Scatter): void {
  const spine: readonly (readonly number[])[] = [
    [0, 0, 1.786, 0.085], [0.12, 0, 1.813, 0.111], [0.26, -0.002, 1.806, 0.148], [0.42, -0.005, 1.758, 0.173], [0.62, -0.009, 1.67, 0.183], [0.82, -0.014, 1.565, 0.181], [1, -0.018, 1.47, 0.176],
  ];
  const girth = (t: number): number => mix(0.55, 1, smooth(0, 0.16, t)) * (1 - 0.42 * smooth(0.35, 1, t));
  for (let p = 0; p < 3; p++) {
    const path: V3[] = [];
    for (let i = 0; i <= 54; i++) {
      const t = i / 54, c = spline(spine, t) as V3, a = t * 5.2 * TAU + (p / 3) * TAU, g = girth(t);
      path.push([c[0] + Math.sin(a) * 0.0135 * g, c[1] + Math.sin(a * 2) * 0.006 * g * smooth(0.4, 0.1, t), c[2] + Math.sin(a * 2) * 0.0074 * g * smooth(0.05, 0.4, t)]);
    }
    b.add(strand(path, 6, 54, (v) => { const g = girth(v); return [0.0128 * g, 0.0102 * g]; }, p === 0 ? H.light : p === 1 ? H.mid : H.deep), tailSkin, 64);
  }
  const end = spine.at(-1)!.slice(1) as V3;
  for (const [dy, r, mat] of [[0.008, 0.0135, H.cord], [0, 0.0145, H.bone], [-0.008, 0.013, H.hide]] as const) {
    b.add(strand([[end[0], end[1] + dy + 0.004, end[2]], [end[0], end[1] + dy - 0.004, end[2]]], 8, 2, (v) => { const k = r * (1 - 0.3 * (v * 2 - 1) ** 2); return [k, k]; }, mat), B.tuftTip, 40);
  }
  for (let k = 0; k < 6; k++) {
    const a = (k / 6) * TAU, r = 0.006;
    b.add(strand([[end[0] + Math.cos(a) * r, end[1], end[2] + Math.sin(a) * r], [end[0] + Math.cos(a) * r * 2, end[1] - 0.03, end[2] + Math.sin(a) * r * 1.8],
      [end[0] + Math.cos(a) * r * 1.2, end[1] - 0.056 + 0.006 * rnd(), end[2] + Math.sin(a) * r]], 5, 5, (v) => [0.0075 * (1 - 0.8 * v * v), 0.0055 * (1 - 0.8 * v * v)], tone(rnd())), B.tuftTip, 62);
  }
}

/** Tight curls gathered into a cloud above the tie. */
function puff(b: SkinnedMeshBuilder, _scalp: Scalp, rnd: Scatter): void {
  const skin: SkinFn = () => [[B.tuft, 0.55], [B.head, 0.45]];
  const c = add(TIE, OUT, 0.079), R: V3 = [0.061, 0.05, 0.052];
  b.add(loft([-1, -0.72, -0.3, 0.3, 0.72, 1].map((k) => { const r = Math.sqrt(Math.max(0.02, 1 - k * k)) * 0.86; return [c[1] + R[1] * 0.86 * k, R[0] * r, R[2] * r, c[0], c[2], 2]; }), 10, 7, H.deep), skin, 80);
  const curls = 104;
  for (let k = 0; k < curls; k++) {
    const y = 1 - (2 * (k + 0.5)) / curls, r = Math.sqrt(1 - y * y), a = k * 2.399963;
    const d: V3 = [Math.cos(a) * r, y, Math.sin(a) * r];
    // None where the cords are, or they would grow through them.
    if (d[1] * OUT[1] + d[2] * OUT[2] < -0.86) continue;
    const u = norm(cross(d, Math.abs(d[1]) < 0.9 ? [0, 1, 0] : [1, 0, 0])), w = cross(d, u);
    const size = 0.0066 + 0.0016 * rnd(), turn = rnd() * 3, way = rnd() > 0 ? 1 : -1, path: V3[] = [];
    for (let i = 0; i <= 8; i++) {
      const t = i / 8, q = turn + way * t * 1.35 * TAU, out = 0.86 + 0.25 * t + 0.03 * rnd(), s = size * (1 - 0.35 * t);
      path.push([0, 1, 2].map((n) => c[n]! + d[n]! * R[n]! * out + (u[n]! * Math.cos(q) + w[n]! * Math.sin(q)) * s) as V3);
    }
    b.add(strand(path, 4, 9, (v) => { const q = 0.0054 * (1 - 0.5 * v * v); return [q, q]; }, tone(rnd())), skin, 85);
  }
}

/** A rope of hair wound on the crown and pinned with carved bone. */
function coil(b: SkinnedMeshBuilder, _scalp: Scalp, rnd: Scatter): void {
  const X: V3 = [1, 0, 0], Y = cross(OUT, X);
  const at = (r: number, a: number, along: number): V3 => add(add(add(TIE, OUT, along), X, Math.cos(a) * r), Y, Math.sin(a) * r);
  const N = 60, wind = (t: number): { r: number; a: number; along: number } => ({
    r: mix(0.0285, 0.004, smooth(0.42, 1, t)), a: t * 2.9 * TAU, along: CORDS - 0.006 + 0.03 * smooth(0, 1, t),
  });
  for (let p = 0; p < 2; p++) {
    const path: V3[] = [];
    for (let i = 0; i <= N; i++) {
      const { r, a, along } = wind(i / N), twist = (i / N) * 11 * TAU + p * Math.PI;
      path.push(at(r + Math.cos(twist) * 0.0052, a, along + Math.sin(twist) * 0.0052));
    }
    b.add(strand(path, 6, N, (v) => { const k = 0.0088 * smooth(-0.05, 0.08, v) * (1 - 0.3 * smooth(0.6, 1, v)); return [k, k]; }, p ? H.light : H.mid), B.head, 66);
  }
  // Fills the middle, so nothing shows between the turns.
  b.add(strand([add(TIE, OUT, CORDS - 0.008), add(TIE, OUT, CORDS + 0.02)], 8, 3, (v) => { const k = 0.024 * (1 - 0.4 * v); return [k, k]; }, H.deep), B.head, 70);
  const mid = add(TIE, OUT, CORDS + 0.012), pin = norm([0.93, 0.3, -0.12]);
  b.add(strand([add(mid, pin, -0.062), mid, add(mid, pin, 0.066)], 6, 6, (v) => { const k = mix(0.0018, 0.0042, v); return [k, k * 0.8]; }, H.bone), B.head, 40);
  b.add(strand([add(mid, pin, 0.06), add(mid, pin, 0.075)], 7, 4, (v) => { const k = [0.003, 0.0068, 0.0072, 0.006, 0.002][Math.round(v * 4)]!; return [k, k]; }, H.hide), B.head, 40);
  for (const [a, y] of [[0.5, 0.02], [2.3, 0.024], [3.9, 0.018]] as const) {
    const p = at(0.03, a, CORDS);
    b.add(strand([p, add(p, [Math.cos(a) * 0.012, y, 0.006 + 0.004 * rnd()]), add(p, [Math.cos(a) * 0.026, y * 0.9, 0.016])], 4, 5, (v) => [0.0034 * (1 - 0.9 * v), 0.0018 * (1 - 0.8 * v)], H.mid), B.head, 60);
  }
}

/** Half of it wound up, the rest loose to the collar behind the ears. */
function half(b: SkinnedMeshBuilder, scalp: Scalp, rnd: Scatter): void {
  coil(b, scalp, rnd);
  for (let row = 0; row < 2; row++) {
    const count = row ? 15 : 18;
    for (let k = 0; k < count; k++) {
      const s = mix(1.98, TAU - 1.98, (k + 0.5) / count) + rnd() * 0.05, a = s > Math.PI ? s - TAU : s;
      const side = smooth(Math.PI, 2.1, Math.abs(a));
      const path = hang(scalp, a, 1.543 + 0.016 * side + 0.006 * rnd(), 0.003 + row * 0.005 + 0.001 * rnd(), rnd);
      const w = 0.0112 + 0.0016 * rnd();
      b.add(strand([beneath(a)[1], ...path], 6, 12, (v) => [w * (1 - 0.8 * smooth(0.72, 1, v) ** 2), 0.0048 * smooth(-0.2, 0.3, v) * (1 - 0.7 * smooth(0.8, 1, v))], tone(rnd()), [Math.cos(a), 0, Math.sin(a)]), B.head, 62);
    }
  }
}

const BUILD: Record<Exclude<Style, 'tail'>, (b: SkinnedMeshBuilder, scalp: Scalp, rnd: Scatter) => void> = { crop, bob, plait, puff, coil, half };

/* ----------------------------------------------------------------- sharing */

interface Cut extends Reduced { users: number }
/** Styles fitted to each sculpt. They go when the head they were measured from does. */
const wardrobe = new WeakMap<THREE.BufferAttribute | THREE.InterleavedBufferAttribute, { scalp: Scalp; cuts: Map<Style, Cut> }>();

function cutFor(style: Exclude<Style, 'tail'>, head: THREE.BufferGeometry): Cut {
  const key = head.getAttribute('position');
  let entry = wardrobe.get(key);
  if (!entry) wardrobe.set(key, entry = { scalp: measureScalp(head), cuts: new Map() });
  let cut = entry.cuts.get(style);
  if (!cut) {
    const b = new SkinnedMeshBuilder();
    buildHeadForm(b);
    b.asBackdrop();
    BUILD[style](b, entry.scalp, scatter(7331));
    entry.cuts.set(style, cut = { ...reduce(b.build(), LIGHTER), users: 0 });
  }
  return cut;
}

/** Metres at which the lighter versions take over, as for the rest of a guest. */
const RANGE = [11, 26] as const;

/**
 * Hangs a style on a Seeker's body, whose skeleton, visibility and say over shadows it shares. `head` is the sculpt as
 * it came. Returns what takes it off again.
 */
export function dressHair(style: Style, body: THREE.SkinnedMesh, head: THREE.BufferGeometry): () => void {
  if (style === 'tail') return () => {};
  const cut = cutFor(style, head), { geometry, marks } = cut;
  cut.users++;
  const mesh = new THREE.SkinnedMesh(geometry, body.material);
  mesh.name = 'SeekerHair';
  mesh.castShadow = body.castShadow;
  mesh.receiveShadow = body.receiveShadow;
  mesh.frustumCulled = body.frustumCulled;
  mesh.boundingSphere = body.boundingSphere?.clone() ?? new THREE.Sphere(new THREE.Vector3(0, 0.95, 0), 1.6);
  mesh.bind(body.skeleton, body.bindMatrix);
  let level = 0;
  const choose = (at: number): void => geometry.setDrawRange(marks[at]![0]!, marks[at]![1]! - marks[at]![0]!);
  mesh.onBeforeRender = (_renderer, _scene, camera) => {
    const e = camera.matrixWorld.elements, m = mesh.matrixWorld.elements;
    const away = Math.hypot(e[12]! - m[12]!, e[13]! - m[13]!, e[14]! - m[14]!);
    level = away > RANGE[1] ? 2 : away > RANGE[0] ? 1 : 0;
    choose(level);
  };
  mesh.onBeforeShadow = (renderer, _object, camera, sun, _geometry, material, group) => {
    // The body knows which shadow maps are kept between frames, and draws nothing into those.
    // Typed as the scene, called with the mesh.
    body.onBeforeShadow(renderer, body as unknown as THREE.Scene, camera, sun, body.geometry, material, group);
    if (body.geometry.drawRange.count === 0) geometry.setDrawRange(0, 0);
    else choose(Math.max(1, level));
  };
  body.add(mesh);
  return () => {
    mesh.removeFromParent();
    // Kept in memory for the next person to wear it, but off the GPU.
    if (--cut.users === 0) geometry.dispose();
  };
}

/** Models every style now rather than as their first wearer walks in. */
export function prepareHair(head: THREE.BufferGeometry): void {
  for (const style of Object.keys(BUILD) as (keyof typeof BUILD)[]) cutFor(style, head);
}
