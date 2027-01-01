/**
 * Level-of-detail versions of the Reedbinder's modelling kit. The plain solids for levels 1 and 2 follow the Fanear's model.
 * level 0 is for close up, 1 for across a fight, 2 for across the valley.
 */
import { Matrix4, ShapeUtils, Vector2 } from 'three'
import * as F from '../../../apps/client/src/entities/reedbinder/forge'
import type { Girth, ShellOptions, Solid, Surface, V2, V3 } from '../../../apps/client/src/entities/reedbinder/forge'

const { PI, abs, cos, sin } = Math, TAU = PI * 2
export type Level = 0 | 1 | 2

/** Plate without chamfers or holes. */
function slab(outline: readonly V2[], thick: number, level: number): Solid {
  const keep = outline.filter((p, i) => { const a = outline[(i + outline.length - 1) % outline.length]!, b = outline[(i + 1) % outline.length]!; return outline.length <= 8 || i % (level + 1) === 0 || Math.hypot(a[0] - p[0], a[1] - p[1]) + Math.hypot(b[0] - p[0], b[1] - p[1]) > 0.4 }), n = keep.length, o: Solid = { p: [], t: [], e: [], crease: 0.6 }
  for (const z of [thick / 2, -thick / 2]) for (const q of keep) o.p.push(q[0], q[1], z)
  for (const [a, b, c] of ShapeUtils.triangulateShape(keep.map((q) => new Vector2(q[0], q[1])), []) as [number, number, number][]) { o.t.push(a, b, c, n + a, n + c, n + b); o.e.push(0, 0) }
  for (let i = 0; i < n; i++) { const j = (i + 1) % n; o.t.push(i, n + i, n + j, i, n + j, j); o.e.push(0.6, 0.6) }
  return o
}
/** Bent plate without rolled edges. */
function sheet(nu: number, nv: number, fn: (u: number, v: number) => V3, { thick, inside, paint: tone }: ShellOptions): Solid {
  const o: Solid = { p: [], t: [], e: [], s: [], crease: 0.6 }, w = nu + 1, half = w * (nv + 1), under: number[] = [], d = 1e-3
  for (let j = 0; j <= nv; j++) for (let i = 0; i <= nu; i++) {
    const u = i / nu, v = j / nv, p = fn(u, v), a = fn(Math.max(0, u - d), v), b = fn(Math.min(1, u + d), v), c = fn(u, Math.max(0, v - d)), e = fn(u, Math.min(1, v + d)), x = [b[0] - a[0], b[1] - a[1], b[2] - a[2]] as const, y = [e[0] - c[0], e[1] - c[1], e[2] - c[2]] as const
    let n = [x[1] * y[2] - x[2] * y[1], x[2] * y[0] - x[0] * y[2], x[0] * y[1] - x[1] * y[0]] as [number, number, number]; const l = Math.hypot(...n) * (n[0] * (p[0] - inside[0]) + n[1] * (p[1] - inside[1]) + n[2] * (p[2] - inside[2]) < 0 ? -1 : 1) || 1; n = [n[0] / l, n[1] / l, n[2] / l]
    o.p.push(...p); under.push(p[0] - n[0] * thick, p[1] - n[1] * thick, p[2] - n[2] * thick)
  }
  o.p.push(...under); const put = (s: Surface | undefined, a: number, b: number, c: number, e: number): void => { o.t.push(a, b, c, a, c, e); o.e.push(0, 0); o.s!.push(s, s) }
  for (let j = 0; j < nv; j++) for (let i = 0; i < nu; i++) { const k = j * w + i; put(tone?.((i + 0.5) / nu, (j + 0.5) / nv), k, k + 1, k + w + 1, k + w); put(undefined, half + k, half + k + w, half + k + w + 1, half + k + 1) }
  for (let i = 0; i < nu; i++) { put(undefined, i, half + i, half + i + 1, i + 1); const k = nv * w + i; put(undefined, k + 1, half + k + 1, half + k, k) }
  for (let j = 0; j < nv; j++) { const k = j * w; put(undefined, k + w, half + k + w, half + k, k); put(undefined, k + nu, half + k + nu, half + k + w + nu, k + w + nu) }
  return o
}
const hull = (loop: readonly V2[]): V2[] => { const x = loop.map((p) => p[0]), r = loop.map((p) => p[1]); return [[Math.min(...x), Math.min(...r)], [Math.max(...x), Math.min(...r)], [Math.max(...x), Math.max(...r)], [Math.min(...x), Math.max(...r)]] }
/** Drops the steps in a turned profile that nobody can see from there. */
function simpler(p: readonly V2[], e: number): V2[] {
  if (p.length < 3) return [...p]
  const a = p[0]!, b = p[p.length - 1]!, l = Math.hypot(b[0] - a[0], b[1] - a[1]) || 1; let far = 0, at = 0
  for (let i = 1; i < p.length - 1; i++) { const d = abs((p[i]![0] - a[0]) * (b[1] - a[1]) - (p[i]![1] - a[1]) * (b[0] - a[0])) / l; if (d > far) { far = d; at = i } }
  return far < e ? [a, b] : [...simpler(p.slice(0, at + 1), e).slice(0, -1), ...simpler(p.slice(at), e)]
}

// eslint-disable-next-line @typescript-eslint/explicit-function-return-type
export function kit(level: Level) {
  const few = (n: number, least = 3): number => level ? Math.max(least, Math.round(n * (level === 1 ? 0.5 : 0.29))) : n > 9 ? Math.max(9, Math.round(n * 0.7)) : n
  const thin = <T>(p: readonly T[]): T[] => level && p.length > 3 ? p.filter((_, i) => i === p.length - 1 || i % (level + 1) === 0) : [...p]
  return {
    few,
    turned: (a: V3, b: V3, profile: readonly V2[], sides = 14, c = 0.004): Solid => F.turned(a, b, level ? simpler(profile, level === 1 ? 0.01 : 0.03) : profile, few(sides, 5), level ? 0 : c),
    hoop: (a: V3, b: V3, loop: readonly V2[], sides: number, c = 0.004, a0 = 0, a1 = TAU): Solid => F.hoop(a, b, level ? hull(loop) : loop, few(sides, a1 - a0 > 6 ? 6 : 2), level ? 0 : c, a0, a1),
    bar: (a: V3, b: V3, ra: number, rb = ra, sides = 10): Solid => F.bar(a, b, ra, rb, few(sides, 4), 0),
    tube: (path: readonly V3[], girth: Girth, sides = 8, power = 2, side?: V3): Solid => F.tube(thin(path), girth, few(sides, power > 3 ? 4 : 3), power, side),
    shell: (nu: number, nv: number, fn: (u: number, v: number) => V3, o: ShellOptions): Solid => level ? sheet(few(nu, 2), few(nv, 2), fn, o) : F.shell(nu, nv, fn, o),
    plate: (o: readonly V2[], thick: number, bevel = 0.006, holes: readonly (readonly [number, number, number])[] = []): Solid => level ? slab(o, thick, level) : F.plate(o, thick, bevel, holes),
    block: (hx: number, hy: number, hz: number, bevel = 0.007): Solid => level ? slab([[-hx, -hy], [hx, -hy], [hx, hy], [-hx, hy]], hz * 2, level) : F.block(hx, hy, hz, bevel),
  }
}
/** Head of a bolt or rivet: six sides, and no back, since nobody sees one. */
export function stud(p: V3, n: V3, rows: readonly V2[], crease: number): Solid {
  const l = Math.hypot(...n), x: V3 = [n[0] / l, n[1] / l, n[2] / l], w: V3 = abs(x[1]) < 0.9 ? [0, 1, 0] : [1, 0, 0], c = (a: V3, b: V3): V3 => [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]], q = c(w, x), m = Math.hypot(...q), y: V3 = [q[0] / m, q[1] / m, q[2] / m], z = c(x, y), o: Solid = { p: [], t: [], e: [], crease }
  rows.forEach(([d, r], j) => { for (let k = 0; k < (j === rows.length - 1 ? 1 : 6); k++) { const a = k / 6 * TAU, u = cos(a) * r, v = sin(a) * r; for (let i = 0; i < 3; i++) o.p.push(p[i]! + x[i]! * d + y[i]! * u + z[i]! * v) } })
  for (let j = 0; j + 1 < rows.length; j++) for (let k = 0; k < 6; k++) { const a = j * 6 + k, b = j * 6 + (k + 1) % 6; if (j === rows.length - 2) { o.t.push(a, b, (j + 1) * 6); o.e.push(0) } else { o.t.push(a, b, b + 6, a, b + 6, a + 6); o.e.push(0, 0) } }
  return o
}
/** Closed rounded-rectangle outline, counter-clockwise. */
export const oval = (hx: number, hy: number, n: number, power = 3): V2[] => Array.from({ length: n }, (_, i): V2 => { const q = (i + 0.5) / n * TAU, c = cos(q), s = sin(q); return [Math.sign(c) * abs(c) ** (2 / power) * hx, Math.sign(s) * abs(s) ** (2 / power) * hy] })
/** Torus link of a chain lying in the XY plane. */
export const link = (long: number, wide: number, gauge: number): Solid => { const n = 12, path: V3[] = Array.from({ length: n + 1 }, (_, i): V3 => { const q = i / n * TAU, c = cos(q); return [Math.sign(c) * (long - wide) + c * wide, sin(q) * wide, 0] }); return F.tube(path, gauge, 5) }
export const inverse = (m: Matrix4): Matrix4 => m.clone().invert()
