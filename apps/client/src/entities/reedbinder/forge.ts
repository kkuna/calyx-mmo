import * as THREE from 'three'

/**
 * Modelling kit for the Reedbinder. Every primitive is a closed solid with real chamfers, so edges
 * catch light and winding can be settled from signed volume. Parts are authored in the frame of the
 * bone that carries them and land in one skinned geometry. All of this runs once, at construction.
 */

export type V2 = readonly [number, number]
export type V3 = readonly [number, number, number]

export interface Surface {
  readonly color: THREE.Color
  readonly metal: number
  readonly rough: number
  /** Emission as a multiple of the colour, 0..4. */
  readonly glow: number
  /** Fired glaze: crackle, chips and grime. */
  readonly coat: number
  /** Readiness to bloom with verdigris. */
  readonly patina: number
}

export interface Solid {
  p: number[]
  t: number[]
  /** One flag per triangle: 1 on chamfers that wear bright. */
  e: number[]
  /** Optional per-triangle override of the surface. */
  s?: (Surface | undefined)[]
  /** Cosine below which neighbouring faces keep a hard edge. */
  crease: number
}

export const clamp = (v: number, a: number, b: number): number => (v < a ? a : v > b ? b : v)
export const lerp = (a: number, b: number, t: number): number => a + (b - a) * t
export const smooth = (a: number, b: number, v: number): number => {
  const t = clamp((v - a) / (b - a), 0, 1)
  return t * t * (3 - 2 * t)
}
export function makeRandom(seed: number): () => number {
  let s = seed >>> 0
  return () => {
    s ^= s << 13; s ^= s >>> 17; s ^= s << 5
    return (s >>> 0) / 4294967296
  }
}

const TAU = Math.PI * 2
const solid = (crease = 0.72): Solid => ({ p: [], t: [], e: [], crease })
function quad(o: Solid, a: number, b: number, c: number, d: number, edge = 0): void {
  o.t.push(a, b, c, a, c, d)
  o.e.push(edge, edge)
}

/** Placement inside a bone's frame. Angles apply in Z, Y, X order. */
export function at(x: number, y: number, z: number, rx = 0, ry = 0, rz = 0): THREE.Matrix4 {
  return new THREE.Matrix4().makeRotationFromEuler(new THREE.Euler(rx, ry, rz, 'XYZ')).setPosition(x, y, z)
}

// ---- outlines -----------------------------------------------------------------------------------

/** Link outline: the hull of two circles on the X axis or anywhere else. Counter-clockwise. */
export function capsule(x0: number, y0: number, r0: number, x1: number, y1: number, r1: number, n = 7): V2[] {
  const d = Math.hypot(x1 - x0, y1 - y0), dir = Math.atan2(y1 - y0, x1 - x0), a = Math.acos(clamp((r0 - r1) / d, -1, 1))
  const out: V2[] = []
  for (let i = 0; i <= n; i++) { const q = dir + lerp(-a, a, i / n); out.push([x1 + Math.cos(q) * r1, y1 + Math.sin(q) * r1]) }
  for (let i = 0; i <= n; i++) { const q = dir + lerp(a, TAU - a, i / n); out.push([x0 + Math.cos(q) * r0, y0 + Math.sin(q) * r0]) }
  return out
}
/** Rounds every corner of a counter-clockwise polygon. */
export function round(points: readonly V2[], radius: number, n = 3): V2[] {
  const out: V2[] = []
  points.forEach((p, i) => {
    const a = points[(i + points.length - 1) % points.length]!, b = points[(i + 1) % points.length]!
    const la = Math.hypot(a[0] - p[0], a[1] - p[1]), lb = Math.hypot(b[0] - p[0], b[1] - p[1])
    const k = Math.min(radius, la * 0.45, lb * 0.45)
    const s: V2 = [p[0] + (a[0] - p[0]) / la * k, p[1] + (a[1] - p[1]) / la * k]
    const e: V2 = [p[0] + (b[0] - p[0]) / lb * k, p[1] + (b[1] - p[1]) / lb * k]
    for (let j = 0; j <= n; j++) {
      const t = j / n, u = 1 - t
      out.push([u * u * s[0] + 2 * u * t * p[0] + t * t * e[0], u * u * s[1] + 2 * u * t * p[1] + t * t * e[1]])
    }
  })
  return out
}
export function rect(hx: number, hy: number, r: number): V2[] { return round([[-hx, -hy], [hx, -hy], [hx, hy], [-hx, hy]], r, 2) }
export function gear(r: number, teeth: number, depth: number): V2[] {
  const out: V2[] = []
  for (let i = 0; i < teeth; i++) {
    for (const [o, k] of [[0.08, 0], [0.24, 1], [0.5, 1], [0.66, 0]] as const) {
      const a = (i + o) / teeth * TAU
      out.push([Math.cos(a) * (r - depth * (1 - k)), Math.sin(a) * (r - depth * (1 - k))])
    }
  }
  return out
}
function inset(points: readonly V2[], d: number): V2[] {
  const n = points.length
  return points.map((p, i): V2 => {
    const a = points[(i + n - 1) % n]!, b = points[(i + 1) % n]!
    let ax = p[0] - a[0], ay = p[1] - a[1], bx = b[0] - p[0], by = b[1] - p[1]
    const la = Math.hypot(ax, ay) || 1, lb = Math.hypot(bx, by) || 1
    ax /= la; ay /= la; bx /= lb; by /= lb
    const nx = -(ay + by), ny = ax + bx, l = Math.hypot(nx, ny) || 1
    const k = d / Math.max(0.45, (-ay * nx + ax * ny) / l)
    return [p[0] + nx / l * k, p[1] + ny / l * k]
  })
}

// ---- solids -------------------------------------------------------------------------------------

/** Flat plate in XY, `thick` deep along Z, chamfered outside and around every hole. */
export function plate(outline: readonly V2[], thick: number, bevel = 0.004, holes: readonly (readonly [number, number, number])[] = []): Solid {
  const o = solid(), h = thick / 2, b = Math.min(bevel, h * 0.8)
  const face = inset(outline, b), n = outline.length, sides = 12
  const loops: { rim: V2[]; lip: V2[] }[] = [{ rim: [...outline], lip: face }]
  for (const [x, y, r] of holes) {
    const ring = (k: number): V2[] => Array.from({ length: sides }, (_, i): V2 => [x + Math.cos(-i / sides * TAU) * k, y + Math.sin(-i / sides * TAU) * k])
    loops.push({ rim: ring(r), lip: ring(r + b) })
  }
  const starts: number[] = []
  for (const { rim, lip } of loops) {
    const base = o.p.length / 3, m = rim.length
    starts.push(base)
    for (const [ring, z] of [[lip, h], [rim, h - b], [rim, b - h], [lip, -h]] as const) for (const q of ring) o.p.push(q[0], q[1], z)
    for (let k = 0; k < 3; k++) for (let i = 0; i < m; i++) {
      const j = (i + 1) % m
      quad(o, base + k * m + i, base + (k + 1) * m + i, base + (k + 1) * m + j, base + k * m + j, k === 1 ? 0 : 1)
    }
  }
  const vec = (q: V2): THREE.Vector2 => new THREE.Vector2(q[0], q[1])
  const flat = THREE.ShapeUtils.triangulateShape(face.map(vec), loops.slice(1).map((l) => l.lip.map(vec)))
  const index = (i: number, back: boolean): number => {
    if (i < n) return starts[0]! + i + (back ? 3 * n : 0)
    const k = Math.floor((i - n) / sides)
    return starts[k + 1]! + (i - n) % sides + (back ? 3 * sides : 0)
  }
  for (const [a, b2, c] of flat as [number, number, number][]) {
    o.t.push(index(a, false), index(b2, false), index(c, false), index(a, true), index(c, true), index(b2, true))
    o.e.push(0, 0)
  }
  return o
}
export const block = (hx: number, hy: number, hz: number, bevel = 0.005): Solid => plate(rect(hx, hy, bevel), hz * 2, bevel)

function basis(a: V3, b: V3): { x: THREE.Vector3; y: THREE.Vector3; z: THREE.Vector3 } {
  const z = new THREE.Vector3(b[0] - a[0], b[1] - a[1], b[2] - a[2]).normalize()
  const x = new THREE.Vector3(Math.abs(z.x) > 0.8 ? 0 : 1, Math.abs(z.x) > 0.8 ? 1 : 0, 0)
  x.addScaledVector(z, -x.dot(z)).normalize()
  return { x, y: new THREE.Vector3().crossVectors(z, x), z }
}

/** Cuts a chamfer at every sharp profile corner and reports which bands are worn convex edges. */
function chamfer(profile: readonly V2[], c: number, closed: boolean): { pts: V2[]; edge: number[] } {
  const pts: V2[] = [], edge: number[] = [], n = profile.length
  for (let i = 0; i < n; i++) {
    const p = profile[i]!
    if (!closed && (i === 0 || i === n - 1)) { pts.push(p); edge.push(0); continue }
    const a = profile[(i + n - 1) % n]!, b = profile[(i + 1) % n]!
    const ax = p[0] - a[0], ay = p[1] - a[1], bx = b[0] - p[0], by = b[1] - p[1]
    const la = Math.hypot(ax, ay), lb = Math.hypot(bx, by), cross = (ax * by - ay * bx) / (la * lb || 1)
    if (Math.abs(cross) < 0.5 || c <= 0) { pts.push(p); edge.push(0); continue }
    const k = Math.min(c, la * 0.4, lb * 0.4)
    pts.push([p[0] - ax / la * k, p[1] - ay / la * k]); edge.push(cross < 0 ? 1 : 0)
    pts.push([p[0] + bx / lb * k, p[1] + by / lb * k]); edge.push(0)
  }
  return { pts, edge }
}

/** Solid of revolution about a→b. Profile pairs are [metres along the axis, radius]. */
export function turned(a: V3, b: V3, profile: readonly V2[], sides = 14, c = 0.003): Solid {
  const o = solid(sides < 9 ? 0.45 : 0.72), { x, y, z } = basis(a, b)
  const first = profile[0]!, last = profile[profile.length - 1]!
  const full: V2[] = [...(first[1] > 0 ? [[first[0], 0] as V2] : []), ...profile, ...(last[1] > 0 ? [[last[0], 0] as V2] : [])]
  const { pts, edge } = chamfer(full, c, false)
  let before = -1, wasPoint = false
  pts.forEach(([t, r], i) => {
    const start = o.p.length / 3, point = r < 1e-6
    for (let s = 0; s < (point ? 1 : sides); s++) {
      const q = s / sides * TAU, u = Math.cos(q) * r, v = Math.sin(q) * r
      o.p.push(a[0] + z.x * t + x.x * u + y.x * v, a[1] + z.y * t + x.y * u + y.y * v, a[2] + z.z * t + x.z * u + y.z * v)
    }
    if (i) for (let s = 0; s < sides; s++) {
      const n = (s + 1) % sides, mark = edge[i - 1]!
      if (wasPoint && !point) { o.t.push(before, start + n, start + s); o.e.push(mark) }
      else if (point && !wasPoint) { o.t.push(before + s, before + n, start); o.e.push(mark) }
      else if (!point) quad(o, before + s, before + n, start + n, start + s, mark)
    }
    before = start; wasPoint = point
  })
  return o
}
/** Plain round bar, or a cone. */
export function bar(a: V3, b: V3, ra: number, rb = ra, sides = 10, c = 0.003): Solid {
  return turned(a, b, [[0, ra], [Math.hypot(b[0] - a[0], b[1] - a[1], b[2] - a[2]), rb]], sides, c)
}

/** Ring swept from a closed section of [metres along axis, radius] pairs, optionally a partial arc. */
export function hoop(a: V3, b: V3, loop: readonly V2[], sides: number, c = 0.003, a0 = 0, a1 = TAU): Solid {
  const o = solid(), { x, y, z } = basis(a, b), whole = a1 - a0 > TAU - 1e-4
  // Measured counter-clockwise loops wear on their outer corners.
  let area = 0
  loop.forEach((p, i) => { const q = loop[(i + 1) % loop.length]!; area += p[0] * q[1] - q[0] * p[1] })
  const { pts, edge } = chamfer(area > 0 ? [...loop].reverse() : loop, c, true), m = pts.length
  const rings = whole ? sides : sides + 1
  for (let s = 0; s < rings; s++) {
    const q = lerp(a0, a1, s / sides), cu = Math.cos(q), sv = Math.sin(q)
    for (const [t, r] of pts) o.p.push(
      a[0] + z.x * t + (x.x * cu + y.x * sv) * r, a[1] + z.y * t + (x.y * cu + y.y * sv) * r, a[2] + z.z * t + (x.z * cu + y.z * sv) * r)
  }
  for (let s = 0; s < sides; s++) {
    const n = (s + 1) % rings
    for (let i = 0; i < m; i++) { const j = (i + 1) % m; quad(o, s * m + i, n * m + i, n * m + j, s * m + j, edge[i]!) }
  }
  if (!whole) for (const [s, flip] of [[0, false], [sides, true]] as const) for (let i = 1; i < m - 1; i++) {
    const k = s * m
    if (flip) o.t.push(k, k + i + 1, k + i)
    else o.t.push(k, k + i, k + i + 1)
    o.e.push(0)
  }
  return o
}

/** Catmull-Rom resampling. */
export function curve(points: readonly V3[], steps: number): V3[] {
  const last = points.length - 1
  return Array.from({ length: steps + 1 }, (_, k): V3 => {
    const f = k / steps * last, i = Math.min(last - 1, Math.floor(f)), t = f - i
    const a = points[Math.max(0, i - 1)]!, b = points[i]!, c = points[i + 1]!, d = points[Math.min(last, i + 2)]!
    const q = (n: 0 | 1 | 2): number => 0.5 * (2 * b[n] + (c[n] - a[n]) * t + (2 * a[n] - 5 * b[n] + 4 * c[n] - d[n]) * t * t + (3 * b[n] - a[n] - 3 * c[n] + d[n]) * t * t * t)
    return [q(0), q(1), q(2)]
  })
}

export type Girth = number | ((t: number) => V2)

/** Bar along a path with a transported frame. Girth is [half-width along `side`, half-width across]. */
export function tube(path: readonly V3[], girth: Girth, sides = 8, power = 2, side?: V3): Solid {
  const o = solid(0.25), last = path.length - 1
  const T = new THREE.Vector3(), S = new THREE.Vector3(), N = new THREE.Vector3()
  if (power > 3) o.crease = 0.8
  path.forEach((p, i) => {
    const a = path[Math.max(0, i - 1)]!, b = path[Math.min(last, i + 1)]!
    T.set(b[0] - a[0], b[1] - a[1], b[2] - a[2]).normalize()
    if (side) S.set(...side)
    else if (!i) S.set(Math.abs(T.y) > 0.9 ? 1 : 0, Math.abs(T.y) > 0.9 ? 0 : 1, 0)
    S.addScaledVector(T, -S.dot(T)).normalize()
    N.crossVectors(T, S)
    const g = typeof girth === 'number' ? [girth, girth] as const : girth(i / last)
    for (let k = 0; k < sides; k++) {
      const q = (k + (power > 3 ? 0.5 : 0)) / sides * TAU, c = Math.cos(q), n = Math.sin(q)
      const u = Math.sign(c) * Math.abs(c) ** (2 / power) * g[0], v = Math.sign(n) * Math.abs(n) ** (2 / power) * g[1]
      o.p.push(p[0] + S.x * u + N.x * v, p[1] + S.y * u + N.y * v, p[2] + S.z * u + N.z * v)
    }
  })
  for (let i = 0; i < last; i++) for (let k = 0; k < sides; k++) {
    const n = (k + 1) % sides
    quad(o, i * sides + k, i * sides + n, (i + 1) * sides + n, (i + 1) * sides + k)
  }
  for (const [i, flip] of [[0, false], [last, true]] as const) {
    const c = o.p.length / 3
    o.p.push(...path[i]!)
    for (let k = 0; k < sides; k++) {
      const n = (k + 1) % sides
      if (flip) o.t.push(c, i * sides + k, i * sides + n)
      else o.t.push(c, i * sides + n, i * sides + k)
      o.e.push(0)
    }
  }
  return o
}

/** Helix around a→b, for springs and lashings. */
export function coil(a: V3, b: V3, radius: number, turns: number, gauge: number, sides = 5, per = 10): Solid {
  const { x, y } = basis(a, b), n = Math.round(turns * per)
  return tube(Array.from({ length: n + 1 }, (_, i): V3 => {
    const t = i / n, q = t * turns * TAU, u = Math.cos(q) * radius, v = Math.sin(q) * radius
    return [lerp(a[0], b[0], t) + x.x * u + y.x * v, lerp(a[1], b[1], t) + x.y * u + y.y * v, lerp(a[2], b[2], t) + x.z * u + y.z * v]
  }), gauge, sides)
}

export interface ShellOptions {
  thick: number
  /** A point behind the plate; thickness grows towards it. */
  inside: V3
  bevel?: number
  paint?: (u: number, v: number) => Surface | undefined
}

/** Curved armour plate from a surface point function over the unit square, with a rolled worn lip. */
export function shell(nu: number, nv: number, fn: (u: number, v: number) => V3, options: ShellOptions): Solid {
  const o = solid(0.6), { thick, inside } = options, bevel = options.bevel ?? Math.min(0.006, thick * 0.7)
  const length = (f: (t: number) => V3): number => {
    let sum = 0, p = f(0)
    for (let i = 1; i <= 6; i++) { const q = f(i / 6); sum += Math.hypot(q[0] - p[0], q[1] - p[1], q[2] - p[2]); p = q }
    return sum
  }
  const eu = clamp(bevel * 1.1 / length((t) => fn(t, 0.5)), 0.004, 0.2), ev = clamp(bevel * 1.1 / length((t) => fn(0.5, t)), 0.004, 0.2)
  const grid = (n: number, e: number): number[] => [0, ...Array.from({ length: n + 1 }, (_, i) => lerp(e, 1 - e, i / n)), 1]
  const us = grid(nu, eu), vs = grid(nv, ev), w = us.length, h = vs.length
  const du = new THREE.Vector3(), dv = new THREE.Vector3(), n = new THREE.Vector3(), d = 1e-3
  const top: number[] = [], under: number[] = []
  for (let j = 0; j < h; j++) for (let i = 0; i < w; i++) {
    const u = us[i]!, v = vs[j]!, p = fn(u, v)
    const a = fn(Math.max(0, u - d), v), b = fn(Math.min(1, u + d), v), c = fn(u, Math.max(0, v - d)), e = fn(u, Math.min(1, v + d))
    du.set(b[0] - a[0], b[1] - a[1], b[2] - a[2]); dv.set(e[0] - c[0], e[1] - c[1], e[2] - c[2])
    n.crossVectors(du, dv).normalize()
    if (n.x * (p[0] - inside[0]) + n.y * (p[1] - inside[1]) + n.z * (p[2] - inside[2]) < 0) n.negate()
    const drop = i === 0 || j === 0 || i === w - 1 || j === h - 1 ? bevel : 0
    top.push(p[0] - n.x * drop, p[1] - n.y * drop, p[2] - n.z * drop)
    under.push(p[0] - n.x * thick, p[1] - n.y * thick, p[2] - n.z * thick)
  }
  o.p = [...top, ...under]
  o.s = []
  const half = w * h
  for (let j = 0; j < h - 1; j++) for (let i = 0; i < w - 1; i++) {
    const k = j * w + i, lip = i === 0 || j === 0 || i === w - 2 || j === h - 2 ? 1 : 0
    const s = options.paint?.((us[i]! + us[i + 1]!) / 2, (vs[j]! + vs[j + 1]!) / 2)
    quad(o, k, k + 1, k + w + 1, k + w, lip)
    o.s.push(s, s)
  }
  // The hidden side only has to close the plate, so it skips every other row and column.
  const coarse = (n: number): number[] => [...Array.from({ length: Math.ceil((n - 1) / 2) }, (_, i) => i * 2), n - 1]
  const cu = coarse(w), cv = coarse(h)
  for (let j = 0; j < cv.length - 1; j++) for (let i = 0; i < cu.length - 1; i++) {
    const a = half + cv[j]! * w, b = half + cv[j + 1]! * w
    quad(o, a + cu[i]!, b + cu[i]!, b + cu[i + 1]!, a + cu[i + 1]!)
    o.s.push(undefined, undefined)
  }
  const wall = (a: number, b: number): void => { quad(o, a, half + a, half + b, b); o.s!.push(undefined, undefined) }
  for (let i = 0; i < w - 1; i++) { wall(i, i + 1); wall((h - 1) * w + i + 1, (h - 1) * w + i) }
  for (let j = 0; j < h - 1; j++) { wall((j + 1) * w, j * w); wall(j * w + w - 1, (j + 1) * w + w - 1) }
  return o
}

// ---- assembly -----------------------------------------------------------------------------------

/** Skin weight of a point in the rest pose: [first bone, second bone, share of the second]. */
export type Blend = (x: number, y: number, z: number) => readonly [number, number, number]

const MIRROR = new THREE.Matrix4().makeScale(1, 1, -1)

export class Forge {
  /** When set, everything added is reflected across the bone's own XY plane. */
  mirror = false
  /** Optional bone-space scale for a whole assembly. */
  stretch: THREE.Matrix4 | undefined
  private readonly position: number[] = []
  private readonly normal: number[] = []
  private readonly color: number[] = []
  /** metal, roughness, glow, edge */
  private readonly surf: number[] = []
  /** occlusion (filled at the end), glaze, patina */
  private readonly age: number[] = []
  private readonly bones: number[] = []
  private readonly weights: number[] = []
  private readonly index: number[] = []
  /** Small hardware, drawn only up close. */
  private readonly fine: number[] = []
  private target = this.index
  private readonly m = new THREE.Matrix4()

  constructor(private readonly rest: readonly THREE.Matrix4[]) {}

  get triangles(): number { return (this.index.length + this.fine.length) / 3 }

  /** Files everything `make` adds under fine detail, which distant draws leave out. */
  detail(make: () => void): void {
    const before = this.target
    this.target = this.fine
    make()
    this.target = before
  }

  /** Where a bone-local point sits in the rest pose; the space `weld` paths are drawn in. */
  locate(bone: number, x: number, y: number, z: number): V3 {
    const v = new THREE.Vector3(x, y, this.mirror ? -z : z).applyMatrix4(this.rest[bone]!)
    return [v.x, v.y, v.z]
  }

  add(bone: number, part: Solid, surface: Surface, place?: THREE.Matrix4): void {
    this.m.copy(this.rest[bone]!)
    if (this.mirror) this.m.multiply(MIRROR)
    if (this.stretch) this.m.multiply(this.stretch)
    if (place) this.m.multiply(place)
    this.commit(part, surface, this.m, () => [bone, bone, 0])
  }
  /** Adds a part drawn directly in the rest pose and shared between bones, such as a cable. */
  weld(part: Solid, surface: Surface, blend: Blend): void {
    this.commit(part, surface, this.m.identity(), blend)
  }

  private commit(part: Solid, surface: Surface, m: THREE.Matrix4, blend: Blend): void {
    const count = part.p.length / 3, faces = part.t.length / 3, e = m.elements
    const p = new Float32Array(part.p.length)
    for (let i = 0; i < count; i++) {
      const x = part.p[i * 3]!, y = part.p[i * 3 + 1]!, z = part.p[i * 3 + 2]!
      p[i * 3] = e[0]! * x + e[4]! * y + e[8]! * z + e[12]!
      p[i * 3 + 1] = e[1]! * x + e[5]! * y + e[9]! * z + e[13]!
      p[i * 3 + 2] = e[2]! * x + e[6]! * y + e[10]! * z + e[14]!
    }
    const face = new Float32Array(faces * 3), unit = new Float32Array(faces * 3)
    const ox = p[0]!, oy = p[1]!, oz = p[2]!
    let volume = 0
    for (let f = 0; f < faces; f++) {
      const a = part.t[f * 3]! * 3, b = part.t[f * 3 + 1]! * 3, c = part.t[f * 3 + 2]! * 3
      const ux = p[b]! - p[a]!, uy = p[b + 1]! - p[a + 1]!, uz = p[b + 2]! - p[a + 2]!
      const vx = p[c]! - p[a]!, vy = p[c + 1]! - p[a + 1]!, vz = p[c + 2]! - p[a + 2]!
      const nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx
      face[f * 3] = nx; face[f * 3 + 1] = ny; face[f * 3 + 2] = nz
      volume += nx * (p[a]! - ox) + ny * (p[a + 1]! - oy) + nz * (p[a + 2]! - oz)
    }
    const sign = volume < 0 ? -1 : 1
    for (let f = 0; f < faces; f++) {
      const o = f * 3, l = sign / (Math.hypot(face[o]!, face[o + 1]!, face[o + 2]!) || 1)
      unit[o] = face[o]! * l; unit[o + 1] = face[o + 1]! * l; unit[o + 2] = face[o + 2]! * l
      face[o]! *= sign; face[o + 1]! *= sign; face[o + 2]! *= sign
    }
    // Corners around each vertex as linked lists.
    const head = new Int32Array(count).fill(-1), next = new Int32Array(faces * 3)
    for (let k = 0; k < faces * 3; k++) { const v = part.t[k]!; next[k] = head[v]!; head[v] = k }
    const made = new Int32Array(faces * 3).fill(-1)
    const corner = (k: number, f: number): number => {
      const v = part.t[k]!, s = part.s?.[f] ?? surface, edge = part.e[f]!
      const fx = unit[f * 3]!, fy = unit[f * 3 + 1]!, fz = unit[f * 3 + 2]!
      let nx = 0, ny = 0, nz = 0
      for (let q = head[v]!; q >= 0; q = next[q]!) {
        const g = Math.floor(q / 3) * 3
        if (unit[g]! * fx + unit[g + 1]! * fy + unit[g + 2]! * fz < part.crease) continue
        nx += face[g]!; ny += face[g + 1]!; nz += face[g + 2]!
      }
      const l = Math.hypot(nx, ny, nz)
      if (l > 0) { nx /= l; ny /= l; nz /= l } else { nx = fx; ny = fy; nz = fz }
      for (let q = head[v]!; q >= 0; q = next[q]!) {
        const id = made[q]!
        if (id < 0) continue
        const g = Math.floor(q / 3)
        if (part.e[g] !== edge || (part.s?.[g] ?? surface) !== s) continue
        if (this.normal[id * 3]! * nx + this.normal[id * 3 + 1]! * ny + this.normal[id * 3 + 2]! * nz > 0.9995) return made[k] = id
      }
      const id = this.position.length / 3
      const x = p[v * 3]!, y = p[v * 3 + 1]!, z = p[v * 3 + 2]!, [b0, b1, w] = blend(x, y, z)
      this.position.push(x, y, z)
      this.normal.push(nx, ny, nz)
      this.color.push(s.color.r, s.color.g, s.color.b)
      this.surf.push(s.metal * 255, s.rough * 255, s.glow / 4 * 255, edge * 255)
      this.age.push(255, s.coat * 255, s.patina * 255, 0)
      this.bones.push(b0, b1, 0, 0)
      const share = Math.round(clamp(w, 0, 1) * 255)
      this.weights.push(255 - share, share, 0, 0)
      return made[k] = id
    }
    for (let f = 0; f < faces; f++) {
      if (face[f * 3] === 0 && face[f * 3 + 1] === 0 && face[f * 3 + 2] === 0) continue
      const a = corner(f * 3, f), b = corner(f * 3 + 1, f), c = corner(f * 3 + 2, f)
      if (sign > 0) this.target.push(a, b, c)
      else this.target.push(a, c, b)
    }
  }

  /** `bold` is the index count that leaves out fine detail. */
  build(): { geometry: THREE.BufferGeometry; bold: number } {
    const index = [...this.index, ...this.fine]
    const position = new Float32Array(this.position), normal = new Float32Array(this.normal), age = new Uint8Array(this.age)
    occlude(position, normal, index, age)
    const geometry = new THREE.BufferGeometry()
    geometry.setAttribute('position', new THREE.BufferAttribute(position, 3))
    geometry.setAttribute('normal', new THREE.BufferAttribute(normal, 3))
    geometry.setAttribute('color', new THREE.Float32BufferAttribute(this.color, 3))
    geometry.setAttribute('aSurf', new THREE.BufferAttribute(new Uint8Array(this.surf), 4, true))
    geometry.setAttribute('aAge', new THREE.BufferAttribute(age, 4, true))
    geometry.setAttribute('skinIndex', new THREE.BufferAttribute(new Uint8Array(this.bones), 4))
    geometry.setAttribute('skinWeight', new THREE.BufferAttribute(new Uint8Array(this.weights), 4, true))
    geometry.setIndex(index)
    return { geometry, bold: this.index.length }
  }
}

/**
 * Bakes soft occlusion in the rest pose. Surface area is splatted into a voxel grid, blurred at two
 * radii and read back just off each vertex, which darkens nests of hardware and undersides of plates.
 */
function occlude(p: Float32Array, n: Float32Array, index: readonly number[], age: Uint8Array): void {
  const cell = 0.03, lo = [Infinity, Infinity, Infinity], hi = [-Infinity, -Infinity, -Infinity]
  for (let i = 0; i < p.length; i++) { const k = i % 3; lo[k] = Math.min(lo[k]!, p[i]!); hi[k] = Math.max(hi[k]!, p[i]!) }
  const pad = 8, dim = lo.map((v, k) => Math.ceil((hi[k]! - v) / cell) + pad * 2), [X, Y, Z] = dim as [number, number, number]
  const grid = new Float32Array(X * Y * Z)
  const where = (x: number, y: number, z: number): number =>
    Math.floor((x - lo[0]!) / cell + pad) + X * (Math.floor((y - lo[1]!) / cell + pad) + Y * Math.floor((z - lo[2]!) / cell + pad))
  for (let f = 0; f < index.length; f += 3) {
    const a = index[f]! * 3, b = index[f + 1]! * 3, c = index[f + 2]! * 3
    const ux = p[b]! - p[a]!, uy = p[b + 1]! - p[a + 1]!, uz = p[b + 2]! - p[a + 2]!
    const vx = p[c]! - p[a]!, vy = p[c + 1]! - p[a + 1]!, vz = p[c + 2]! - p[a + 2]!
    const area = Math.hypot(uy * vz - uz * vy, uz * vx - ux * vz, ux * vy - uy * vx) / 2
    const k = Math.min(6, Math.ceil(Math.max(Math.hypot(ux, uy, uz), Math.hypot(vx, vy, vz)) / cell)), share = area / (cell * cell) / (k * k)
    for (let i = 0; i < k; i++) for (let j = 0; j < k; j++) {
      let s = (i + 0.5) / k, t = (j + 0.5) / k
      if (s + t > 1) { s = 1 - s; t = 1 - t }
      grid[where(p[a]! + ux * s + vx * t, p[a + 1]! + uy * s + vy * t, p[a + 2]! + uz * s + vz * t)]! += share
    }
  }
  for (let i = 0; i < grid.length; i++) grid[i] = Math.min(1, grid[i]!)
  const blur = (source: Float32Array, r: number): Float32Array => {
    let from = source
    for (const [step, size] of [[1, X], [X, Y], [X * Y, Z]] as const) {
      const to = new Float32Array(from.length)
      for (let i = 0; i < from.length; i++) {
        if (Math.floor(i / step) % size !== 0) continue
        let sum = 0
        for (let k = 0; k < size + r; k++) {
          if (k < size) sum += from[i + k * step]!
          if (k > 2 * r) sum -= from[i + (k - 2 * r - 1) * step]!
          if (k >= r) to[i + (k - r) * step] = sum / (2 * r + 1)
        }
      }
      from = to
    }
    return from
  }
  const near = blur(grid, 1), far = blur(near, 3)
  for (let i = 0; i < p.length; i += 3) {
    const x = p[i]!, y = p[i + 1]!, z = p[i + 2]!, a = n[i]!, b = n[i + 1]!, c = n[i + 2]!
    const tight = near[where(x + a * 0.055, y + b * 0.055, z + c * 0.055)]!
    const wide = far[where(x + a * 0.15, y + b * 0.15, z + c * 0.15)]!
    age[i / 3 * 4] = 255 * clamp(1 - Math.max(0, tight - 0.07) * 1.7 - Math.max(0, wide - 0.05) * 2.1, 0.24, 1)
  }
}
