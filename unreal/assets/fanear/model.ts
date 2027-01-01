/**
 * The Fanear, modelled in code. Three levels of detail come from the same description: `level` 0 is for close up, 1 for
 * across a fight, 2 for across the valley. Metres, x forward, y up, z to the animal's left.
 * The pose it is modelled in comes from FanearMotion.h, so there is one rig and it is the one the game runs.
 */
import { Color, Matrix4, ShapeUtils, Vector2 } from 'three'
import * as F from '../../../apps/client/src/entities/reedbinder/forge'
import type { Girth, ShellOptions, Solid, Surface, V2, V3 } from '../../../apps/client/src/entities/reedbinder/forge'
import * as M from '../../../apps/client/src/entities/reedbinder/materials'

const { at, block, capsule, clamp, curve, lerp, makeRandom, round, smooth } = F, { sin, cos, tan, PI, abs, sign } = Math, TAU = PI * 2

const paint = (hex: number, metal: number, rough: number, more: Partial<Surface> = {}): Surface => ({ color: new Color(hex), metal, rough, glow: 0, coat: 0, patina: 0, ...more })
/** Its own colours: chalky grey-white glaze with slate bands, and membranes the colour of strong tea. */
export const OWN = {
  CHALKWARE: paint(0xd2cbb8, 0, 0.56, { coat: 1 }), CHALKWARE_DEEP: paint(0xaeaa9b, 0, 0.6, { coat: 1 }), SLATE: paint(0x3d5661, 0, 0.5, { coat: 1 }), OCHRE: paint(0xa06a30, 0, 0.52, { coat: 1 }),
  AMBER: paint(0xb8792f, 0, 0.44), AMBER_DEEP: paint(0x80491f, 0, 0.47), AMBER_BAND: paint(0xd0ae74, 0, 0.55), HEM: paint(0x8f6a38, 1, 0.4, { patina: 0.3 }), PATCH: paint(0x50716d, 0, 0.82),
}
const O = OWN
export const SURFACES: readonly (readonly [string, Surface])[] = [
  ...Object.entries(O), ...(['GRAPHITE', 'SOOT', 'STEEL', 'BRUSHED', 'BRONZE', 'COPPER', 'RUBBER', 'CABLE_RUST', 'CABLE_TEAL', 'LIGHT', 'LIGHT_SOFT', 'HEMP', 'MADDER', 'CHALK'] as const).map((n) => [n, M[n]] as const),
]

/** Same order as EBone in FanearMotion.h. */
const BODY = 0, HEAD = 1, LID = 2, LEG = 3, FAN = 24, PANELS = 16, PANEL = 11.5 * PI / 180
export const BONES = FAN + 2 * (5 + PANELS)
const leg = (i: number, part: number): number => LEG + i * 7 + part, fan = (i: number, part: number): number => FAN + i * (5 + PANELS) + part
/** Body, head and lid are drawn where they stand. */
const HERE = at(0.06, -0.6, 0), NECK = at(-0.62, -0.62, 0)
const FEMUR = [0.46, 0.46, 0.4], TIBIA = [0.64, 0.64, 0.58]

interface Node { bone: number; p: V3 }
const node = (bone: number, x: number, y: number, z: number): Node => ({ bone, p: [x, y, z] })

// ---- plainer solids for further away ------------------------------------------------------------
/** Plate without chamfers or holes. */
function slab(outline: readonly V2[], thick: number, level: number): Solid {
  const keep = outline.filter((p, i) => { const a = outline[(i + outline.length - 1) % outline.length]!, b = outline[(i + 1) % outline.length]!; return outline.length <= 8 || i % (level + 1) === 0 || Math.hypot(a[0] - p[0], a[1] - p[1]) + Math.hypot(b[0] - p[0], b[1] - p[1]) > 0.25 }), n = keep.length, o: Solid = { p: [], t: [], e: [], crease: 0.6 }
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

export function buildFanear(rest: readonly Matrix4[], level: 0 | 1 | 2): ReturnType<F.Forge['build']> {
  const f = new F.Forge(rest), random = makeRandom(0xfa2ea)
  const few = (n: number, least = 3): number => level ? Math.max(least, Math.round(n * (level === 1 ? 0.5 : 0.32))) : Math.max(Math.min(n, 6), Math.round(n * 0.84))
  const thin = <T>(p: readonly T[]): T[] => level && p.length > 3 ? p.filter((_, i) => i === p.length - 1 || i % (level + 1) === 0) : [...p]
  const trim = (p: readonly V2[]): readonly V2[] => level ? simpler(p, level === 1 ? 0.007 : 0.018) : p
  const turned = (a: V3, b: V3, profile: readonly V2[], sides = 14, c = 0.003): Solid => F.turned(a, b, trim(profile), few(sides, 5), level || sides < 20 ? 0 : c)
  const hoop = (a: V3, b: V3, loop: readonly V2[], sides: number, c = 0.003, a0 = 0, a1 = TAU): Solid => F.hoop(a, b, level > 1 ? hull(loop) : loop, few(sides, a1 - a0 > 6 ? 6 : 2), level ? 0 : c, a0, a1)
  const bar = (a: V3, b: V3, ra: number, rb = ra, sides = 10, c = 0.003): Solid => F.bar(a, b, ra, rb, few(sides, 4), 0)
  const tube = (path: readonly V3[], girth: Girth, sides = 8, power = 2, side?: V3): Solid => F.tube(thin(path), girth, few(sides, power > 3 ? 4 : 3), power, side)
  const shell = (nu: number, nv: number, fn: (u: number, v: number) => V3, o: ShellOptions): Solid => level ? sheet(few(nu, 2), few(nv, 2), fn, o) : F.shell(nu, nv, fn, o)
  const plate = (o: readonly V2[], thick: number, bevel = 0.004, holes: readonly (readonly [number, number, number])[] = []): Solid => level ? slab(o, thick, level) : F.plate(o, thick, bevel, holes)
  /** Small things are left out further away. */
  const near = (make: () => void): void => { if (level === 0) make() }, middling = (make: () => void): void => { if (level < 2) make() }

  const bolt = (bone: number, p: V3, n: V3, r: number, s: Surface = M.BRUSHED, place?: Matrix4): void => near(() => f.add(bone, turned(p, [p[0] + n[0], p[1] + n[1], p[2] + n[2]], [[-0.002, r * 1.5], [r * 0.34, r * 1.4], [r * 0.34, r], [r * 1.15, r * 0.9]], 6, 0), s, place))
  const axle = (bone: number, x: number, y: number, half: number, r: number, s: Surface = M.GRAPHITE): void => {
    f.add(bone, turned([x, y, -half], [x, y, half], [[0, r * 0.82], [0.01, r], [half * 2 - 0.01, r], [half * 2, r * 0.82]], 14, 0), s)
    for (const q of [-1, 1]) { near(() => f.add(bone, hoop([x, y, q * (half - 0.003)], [x, y, q], [[0, r * 0.8], [0.009, r * 0.8], [0.009, r * 1.1], [0, r * 1.1]], 14, 0), M.BRONZE)); bolt(bone, [x, y, q * (half + 0.007)], [0, 0, q], r * 0.34, M.STEEL) }
  }
  const follow = (nodes: readonly Node[], steps: number): { path: V3[]; blend: F.Blend } => {
    const count = (nodes.length - 1) * steps, path = curve(nodes.map((n) => f.locate(n.bone, ...n.p)), count)
    return { path, blend: (x, y, z) => {
      let best = 0, d = Infinity
      for (let i = 0; i <= count; i++) { const q = path[i]!, e = (q[0] - x) ** 2 + (q[1] - y) ** 2 + (q[2] - z) ** 2; if (e < d) { d = e; best = i } }
      const k = Math.min(nodes.length - 2, Math.floor(best / steps)); return [nodes[k]!.bone, nodes[k + 1]!.bone, smooth(0, 1, best / steps - k)]
    } }
  }
  const cable = (nodes: readonly Node[], r: number, s: Surface, steps = 7): void => { const { path, blend } = follow(nodes, level ? 3 : steps); f.weld(tube(path, r, level ? 4 : 6), s, blend) }
  /** Salvaged cable, plaited from whatever was to hand. */
  const braid = (nodes: readonly Node[], r: number, tones: readonly Surface[], steps = 7): void => {
    if (level) { cable(nodes, r * 1.05, tones[0]!); return }
    const { path, blend } = follow(nodes, steps); let run = 0
    const along = path.map((p, i) => { if (i) { const q = path[i - 1]!; run += Math.hypot(p[0] - q[0], p[1] - q[1], p[2] - q[2]) } return run })
    tones.forEach((tone, k) => f.weld(F.tube(path.map((p, i): V3 => {
      const a = path[Math.max(0, i - 1)]!, b = path[Math.min(path.length - 1, i + 1)]!, t = [b[0] - a[0], b[1] - a[1], b[2] - a[2]], l = Math.hypot(...t as [number, number, number]), q = along[i]! / (r * 7.5) * TAU + k / tones.length * TAU
      let u = [-t[1]! / l * t[0]! / l, 1 - (t[1]! / l) ** 2, -t[1]! / l * t[2]! / l]; const m = Math.hypot(...u as [number, number, number]); u = m < 0.05 ? [1, 0, 0] : u.map((v) => v / m)
      const w = [(t[1]! * u[2]! - t[2]! * u[1]!) / l, (t[2]! * u[0]! - t[0]! * u[2]!) / l, (t[0]! * u[1]! - t[1]! * u[0]!) / l], c = cos(q) * r * 0.55, d = sin(q) * r * 0.55
      return [p[0] + u[0]! * c + w[0]! * d, p[1] + u[1]! * c + w[1]! * d, p[2] + u[2]! * c + w[2]! * d]
    }), r * 0.56, 4), tone, blend))
  }
  const band = (bone: number, a: V3, n: V3, r: number, w: number, s: Surface = M.BRONZE, place?: Matrix4): void => middling(() => f.add(bone, hoop([a[0] - n[0] * w / 2, a[1] - n[1] * w / 2, a[2] - n[2] * w / 2], [a[0] + n[0], a[1] + n[1], a[2] + n[2]], [[0, r * 0.85], [w, r * 0.85], [w, r + 0.004], [0, r + 0.004]], 12, 0), s, place))
  const B = (p: Solid, s: Surface): void => f.add(BODY, p, s, HERE), H = (p: Solid, s: Surface): void => f.add(HEAD, p, s, NECK)
  /** Guard bent round a limb that runs along X. `arc` is half of how far it wraps, centred on +Y. */
  const greave = (bone: number, x0: number, x1: number, r0: number, r1: number, arc: number, s: Surface, more: { taper?: number; thick?: number; nu?: number; nv?: number; flat?: number; peak?: number; dome?: number; paint?: (u: number, v: number) => Surface | undefined } = {}): void => {
    const { taper = 0.35, thick = 0.009, flat = 1, peak = 0.1, dome = 0 } = more
    f.add(bone, shell(more.nu ?? 8, more.nv ?? 6, (u, v) => {
      const k = u * 2 - 1, a = k * arc * (1 - taper * smooth(0.4, 1, v) ** 1.3), r = lerp(r0, r1, v) * (dome ? 0.12 + 0.88 * Math.sqrt(1 - (1 - clamp(v / dome, 0, 1)) ** 2) : 1) * (1 + 0.1 * sin(v * PI) + 0.05 * smooth(0.4, 0, abs(k)))
      return [lerp(x0, x1, v) + (1 - abs(k) ** 2) * (x1 - x0) * peak * (v * 2 - 1), cos(a) * r * flat, sin(a) * r]
    }, { thick, inside: [(x0 + x1) / 2, 0, 0], ...(more.paint ? { paint: more.paint } : {}) }), s)
  }

  // ================================================================== body
  // Two deep side frames, far enough apart to see daylight through, meeting over the single hind leg.
  for (const s of [1, -1]) {
    const high: V3[] = curve([[0.56, 0.655, 0.2 * s], [0.36, 0.69, 0.235 * s], [0.05, 0.71, 0.24 * s], [-0.3, 0.71, 0.18 * s], [-0.6, 0.7, 0.095 * s]], 14), low: V3[] = curve([[0.56, 0.53, 0.18 * s], [0.34, 0.475, 0.21 * s], [0.05, 0.47, 0.21 * s], [-0.3, 0.485, 0.16 * s], [-0.6, 0.5, 0.09 * s]], 14)
    B(tube(high, () => [0.022, 0.017], 8, 4.5, [0, 1, 0]), M.GRAPHITE); B(tube(low, () => [0.019, 0.016], 8, 4.5, [0, 1, 0]), M.GRAPHITE)
    for (let i = 0; i < 7; i++) { const a = low[Math.round(i * 2)]!, b = high[Math.round(i * 2 + 1)]!, c = low[Math.min(14, i * 2 + 2)]!; middling(() => { B(bar(a, b, 0.0095, 0.0095, 7, 0), M.BRUSHED); B(bar(b, c, 0.0095, 0.0095, 7, 0), M.BRUSHED) }); bolt(BODY, [b[0], b[1], b[2] + 0.017 * s], [0, 0, s], 0.0075, M.BRUSHED, HERE) }
    // Shoulder bracket: two pierced plates that the front leg swivels between.
    for (const y of [0.695, 0.465]) {
      f.add(BODY, plate(round([[0.24, -0.16], [0.47, -0.16], [0.445, -0.4], [0.36, -0.465], [0.275, -0.4]], 0.05, 4), 0.02, 0.005, [[0.3, -0.27, 0.028], [0.405, -0.27, 0.028]]), M.GRAPHITE, at(0.06, y - 0.6, 0, PI / 2 * 1, 0, 0).multiply(new Matrix4().makeScale(1, -s * -1, 1)))
      B(turned([0.36, y - 0.018, 0.38 * s], [0.36, 1, 0.38 * s], [[0, 0.06], [0.036, 0.06], [0.036, 0.034], [0.05, 0.034]], 16), M.BRUSHED)
    }
    // Outrigger for the fan mast.
    B(tube([[0.06, 0.685, 0.23 * s], [0.02, 0.6, 0.37 * s], [0, 0.562, 0.46 * s]], () => [0.024, 0.032], 8, 4.5, [0, 1, 0]), M.GRAPHITE); B(tube([[-0.13, 0.49, 0.2 * s], [-0.06, 0.53, 0.36 * s], [-0.01, 0.545, 0.45 * s]], () => [0.016, 0.022], 8, 4.5, [0, 1, 0]), M.GRAPHITE)
    B(bar([0.11, 0.48, 0.21 * s], [0.03, 0.545, 0.43 * s], 0.012, 0.012, 8), M.STEEL)
    B(turned([0, 0.515, 0.46 * s], [0, 1, 0.46 * s], [[0, 0.055], [0.014, 0.075], [0.03, 0.098], [0.056, 0.098], [0.056, 0.082], [0.066, 0.082]], 22), M.GRAPHITE)
    B(hoop([0, 0.549, 0.46 * s], [0, 1, 0.46 * s], [[0, 0.094], [0.016, 0.094], [0.016, 0.105], [0, 0.105]], 22, 0.002), M.BRONZE)
    near(() => { for (let i = 0; i < 9; i++) { const q = i / 9 * TAU; bolt(BODY, [cos(q) * 0.089, 0.572, 0.46 * s + sin(q) * 0.089], [0, 1, 0], 0.0055, M.STEEL, HERE) } })
    // Flank guard under the fan, hung from the frame on two straps.
    B(shell(8, 7, (u, v) => { const k = u * 2 - 1, x = lerp(0.19, -0.44, v); return [x - 0.02 * k, 0.585 + k * lerp(0.095, 0.05, smooth(0.3, 1, v)) + 0.03 * v, (lerp(0.285, 0.2, v ** 1.4) + 0.028 * (1 - k * k)) * s] }, { thick: 0.011, inside: [-0.1, 0.58, 0], paint: (_u, v) => (v > 0.16 && v < 0.27 ? O.SLATE : undefined) }), O.CHALKWARE_DEEP)
    for (const x of [0.06, -0.28]) bolt(BODY, [x, 0.6, (x > 0 ? 0.305 : 0.258) * s], [0, 0, s], 0.0095, M.BRONZE, HERE)
  }
  B(bar([0.55, 0.655, -0.24], [0.55, 0.655, 0.24], 0.027, 0.027, 12), M.BRUSHED); B(bar([0.55, 0.53, -0.21], [0.55, 0.53, 0.21], 0.023, 0.023, 12), M.BRUSHED)
  for (const [x, y, w] of [[0.3, 0.69, 0.22], [0.02, 0.71, 0.23], [-0.28, 0.71, 0.18], [0.16, 0.475, 0.2], [-0.2, 0.48, 0.17]] as const) B(bar([x, y, -w], [x, y, w], 0.016, 0.016, 8), M.GRAPHITE)
  // Hind leg yoke.
  for (const y of [0.715, 0.485]) { f.add(BODY, plate(round([[-0.66, -0.07], [-0.46, -0.15], [-0.46, 0.15], [-0.66, 0.07]], 0.04, 4), 0.02, 0.005, [[-0.495, -0.075, 0.022], [-0.495, 0.075, 0.022]]), M.GRAPHITE, at(0.06, y - 0.6, 0, PI / 2)); B(turned([-0.56, y - 0.018, 0], [-0.56, 1, 0], [[0, 0.06], [0.036, 0.06], [0.036, 0.034], [0.05, 0.034]], 16), M.BRUSHED) }

  // What it listens with: a shallow kettledrum slung under the frame on springs.
  B(turned([-0.01, 0.335, 0], [-0.01, 1, 0], [[0, 0.06], [0.004, 0.15], [0.02, 0.196], [0.06, 0.216], [0.085, 0.216], [0.098, 0.19], [0.112, 0.1]], 30), O.CHALKWARE)
  B(hoop([-0.01, 0.392, 0], [-0.01, 1, 0], [[0, 0.212], [0.022, 0.212], [0.022, 0.226], [0, 0.226]], 30, 0.003), M.BRONZE); B(turned([-0.01, 0.322, 0], [-0.01, 1, 0], [[0, 0.02], [0.006, 0.05], [0.014, 0.055]], 14), M.BRONZE)
  for (let i = 0; i < 6; i++) { const q = i / 6 * TAU + 0.5, c = cos(q), d = sin(q); middling(() => B(level ? bar([-0.01 + c * 0.2, 0.41, d * 0.2], [-0.01 + c * 0.21, 0.48, d * 0.19], 0.008, 0.008, 5, 0) : F.coil([-0.01 + c * 0.205, 0.408, d * 0.205], [-0.01 + c * 0.21, 0.474, d * 0.195], 0.0105, 5, 0.0028, 4, 7), M.STEEL)) }

  // Back: five lames, each tucked under the one in front, standing proud of the frame.
  const spine = (x: number): number => 0.838 - 0.3 * (x - 0.02) ** 2 - 0.1 * smooth(0.25, 0.7, x), wide = (x: number): number => 0.3 - 0.34 * clamp(-0.1 - x, 0, 1) ** 1.3 - 0.2 * clamp(x - 0.25, 0, 1)
  const lame = (x0: number, x1: number, lift: number, s: Surface, tone?: (u: number, v: number) => Surface | undefined): void => {
    B(shell(12, 5, (u, v) => {
      const k = u * 2 - 1, x = lerp(x0, x1, v) + 0.05 * (1 - k * k) * (0.35 - v) * -1 * 0.9, q = k * 1.3, w = wide(x) * (1 + 0.03 * v)
      return [x, spine(x) + lift + 0.014 * v + 0.01 * smooth(0.22, 0, abs(k)) - 0.13 * (1 - cos(q)) ** 1.25, sign(q) * abs(sin(q)) ** 0.8 * w]
    }, { thick: 0.013, inside: [0, 0.4, 0], ...(tone ? { paint: tone } : {}) }), s)
    for (const s2 of [-1, 1]) { const x = lerp(x0, x1, 0.72), q = 0.9 * 1.3; bolt(BODY, [x, spine(x) + lift + 0.01 - 0.13 * (1 - cos(q)) ** 1.25, sin(q) ** 0.8 * wide(x) * s2 * 1.01], [0, 0.55, 0.83 * s2], 0.0085, M.BRONZE, HERE) }
  }
  lame(-0.34, -0.535, -0.012, O.CHALKWARE_DEEP); lame(-0.15, -0.375, -0.004, O.CHALKWARE); lame(0.055, -0.185, 0.005, O.CHALKWARE, (_u, v) => (v > 0.4 && v < 0.66 ? O.SLATE : undefined)); lame(0.27, 0.02, 0.012, O.CHALKWARE); lame(0.5, 0.235, 0.018, O.OCHRE, (_u, v) => (v < 0.34 ? O.CHALKWARE : undefined))
  // A spirit level set into the back. It is a surveyor.
  f.add(BODY, block(0.085, 0.013, 0.026, 0.005), M.BRONZE, at(0.06 + 0.145, 0.858 - 0.6, 0)); f.add(BODY, tube([[-0.058, 0, 0], [0, 0.002, 0], [0.058, 0, 0]], 0.0125, 10), M.LIGHT_SOFT, at(0.205, 0.871 - 0.6, 0)); near(() => { for (const x of [-0.014, 0.014]) f.add(BODY, hoop([x, 0, 0], [1, 0, 0], [[0, 0.011], [0.004, 0.011], [0.004, 0.0145], [0, 0.0145]], 12, 0), M.SOOT, at(0.205, 0.871 - 0.6, 0)) })

  // Cable drum over the hind leg, wound with everything it has pulled out of the ground.
  const DX = -0.635, DY = 0.815
  B(bar([DX, DY, -0.155], [DX, DY, 0.155], 0.018, 0.018, 10), M.STEEL); B(bar([DX, DY, -0.118], [DX, DY, 0.118], 0.062, 0.062, 16), M.SOOT)
  for (const s of [-1, 1]) {
    B(hoop([DX, DY, 0.117 * s], [DX, DY, s], [[0, 0.02], [0.012, 0.02], [0.012, 0.126], [0.004, 0.134], [0, 0.126]], 28, 0.002), M.BRONZE); near(() => { for (let i = 0; i < 6; i++) { const q = i / 6 * TAU; B(bar([DX + cos(q) * 0.03, DY + sin(q) * 0.03, 0.131 * s], [DX + cos(q) * 0.115, DY + sin(q) * 0.115, 0.131 * s], 0.006, 0.005, 6, 0), M.GRAPHITE) } })
    f.add(BODY, plate(round([[-0.05, -0.13], [0.06, -0.13], [0.025, 0.025], [-0.025, 0.025]], 0.02), 0.012, 0.003, [[0.004, -0.065, 0.018]]), M.GRAPHITE, at(DX + 0.06, DY - 0.6, 0.148 * s))
  }
  const wraps: readonly Surface[] = [M.CABLE_TEAL, M.RUBBER, M.CABLE_RUST, M.RUBBER, M.HEMP, M.CABLE_TEAL, M.RUBBER, M.CABLE_RUST]
  wraps.forEach((tone, i) => { const z = lerp(-0.1, 0.1, i / 7), r = 0.092 + 0.012 * random(); B(hoop([DX, DY, z - 0.0145], [DX, DY, 1], [[0, 0.055], [0.029, 0.055], [0.029, r - 0.006], [0.0145, r + 0.006], [0, r - 0.006]], 22, 0), tone) })
  // Marking pins, strapped to the right flank.
  for (let i = 0; i < 5; i++) { const z = -0.2 - (i % 3) * 0.02, y = 0.745 + Math.floor(i / 3) * 0.022 + (i % 2) * 0.006, a: V3 = [-0.14 - 0.01 * i, y, z], b: V3 = [-0.8 - 0.05 * (i * 2 % 3), y + 0.14 + 0.008 * i, z - 0.05]; middling(() => { B(bar(a, b, 0.0062, 0.0062, 6, 0), M.BRUSHED); B(bar([lerp(a[0], b[0], 0.86), lerp(a[1], b[1], 0.86), lerp(a[2], b[2], 0.86)], [lerp(a[0], b[0], 0.96), lerp(a[1], b[1], 0.96), lerp(a[2], b[2], 0.96)], 0.0115, 0.0115, 8, 0.002), i % 2 ? M.MADDER : M.CHALK) }) }
  for (const t of [0.15, 0.5]) { const x = lerp(-0.15, -0.82, t), y = lerp(0.765, 0.92, t); near(() => f.add(BODY, F.coil([x - 0.012, y, -0.215 - 0.05 * t], [x + 0.012, y, -0.215 - 0.05 * t], 0.04, 2.5, 0.0045, 5, 12), M.HEMP, HERE)) }
  // Cell packs between the frames, with one lit slot each.
  for (const s of [1, -1]) { f.add(BODY, block(0.13, 0.062, 0.062, 0.014), M.SOOT, at(0.06 + 0.02, -0.015, 0.085 * s)); near(() => { for (let i = 0; i < 6; i++) f.add(BODY, block(0.006, 0.066, 0.066, 0.002), M.GRAPHITE, at(0.06 - 0.075 + i * 0.038, -0.015, 0.085 * s)) }) }
  for (const s of [1, -1]) {
    near(() => { B(tube(curve([[0.5, 0.63, 0.12 * s], [0.32, 0.655, 0.19 * s], [0.1, 0.64, 0.2 * s], [-0.16, 0.66, 0.17 * s], [-0.5, 0.64, 0.08 * s]], 18), 0.0095, 6), M.RUBBER); B(tube(curve([[0.5, 0.6, 0.13 * s], [0.3, 0.62, 0.2 * s], [0.08, 0.605, 0.205 * s], [-0.18, 0.625, 0.175 * s], [-0.5, 0.6, 0.085 * s]], 18), 0.007, 6), s > 0 ? M.CABLE_TEAL : M.CABLE_RUST) })
  }

  // ================================================================== head
  // Corrugated gaiter between body and head.
  { const ribs = level ? 4 : 9, profile: V2[] = []; for (let i = 0; i <= ribs * 2; i++) profile.push([i / (ribs * 2) * 0.2, (i % 2 ? 0.108 : 0.086) + 0.012 * sin(i / ribs * PI / 2)]); f.weld(turned([0.49, 0.595, 0], [0.69, 0.6, 0], profile, 20, 0), M.RUBBER, (x) => [BODY, HEAD, smooth(0.5, 0.68, x)]) }
  // Skull: a low wedge built round one lens, over a cast blade that does the hitting.
  H(tube([[0.66, 0.6, 0], [0.74, 0.605, 0], [0.86, 0.59, 0]], (t) => [lerp(0.088, 0.07, t), lerp(0.155, 0.12, t)], 12, 3.4, [0, 1, 0]), M.SOOT)
  H(turned([0.8, 0.584, 0], [0.92, 0.579, 0], [[0, 0.098], [0.05, 0.106], [0.096, 0.106], [0.104, 0.098], [0.104, 0.08], [0.084, 0.074], [0.084, 0]], 28), M.GRAPHITE)
  H(hoop([0.872, 0.5815, 0], [0.992, 0.5765, 0], [[0, 0.102], [0.02, 0.102], [0.02, 0.113], [0, 0.113]], 28, 0.002), M.BRONZE)
  H(turned([0.88, 0.5805, 0], [1, 0.5755, 0], [[0, 0.073], [0.018, 0.071], [0.036, 0.058], [0.047, 0.036], [0.051, 0.012]], 24, 0), M.LIGHT); middling(() => H(hoop([0.917, 0.5791, 0], [1.037, 0.5741, 0], [[0, 0.028], [0.0135, 0.026], [0.006, 0.047], [0, 0.047]], 20, 0), M.SOOT)); near(() => { H(hoop([0.884, 0.5805, 0], [1, 0.5755, 0], [[0, 0.07], [0.022, 0.07], [0.022, 0.0765], [0, 0.0765]], 24, 0), M.SOOT); for (let i = 0; i < 8; i++) { const q = i / 8 * TAU + 0.2; bolt(HEAD, [0.905, 0.5795 + sin(q) * 0.092, cos(q) * 0.092], [1, 0, 0], 0.0055, M.BRUSHED, NECK) } })
  for (const s of [1, -1]) {
    // Cheek plates sweep back past the jaw hinge.
    H(shell(7, 9, (u, v) => { const k = u * 2 - 1, x = lerp(0.9, 0.58, v); return [x - 0.02 * k, 0.6 + 0.035 * v + k * lerp(0.05, 0.085, smooth(0, 0.6, v)) * (1 - 0.5 * smooth(0.75, 1, v)), (lerp(0.122, 0.2, smooth(0, 0.85, v)) + 0.02 * (1 - k * k)) * s] }, { thick: 0.011, inside: [0.72, 0.6, 0], paint: (_u, v) => (v > 0.58 && v < 0.74 ? O.OCHRE : undefined) }), O.CHALKWARE)
    bolt(HEAD, [0.72, 0.62, 0.19 * s], [0.2, 0, s], 0.011, M.BRONZE, NECK); f.add(HEAD, block(0.022, 0.0045, 0.0035, 0.001), M.LIGHT_SOFT, at(0.81 - 0.62, -0.006, 0.166 * s, 0, 0.28 * s, 0))
    H(tube([[0.68, 0.56, 0.13 * s], [0.78, 0.49, 0.155 * s], [0.9, 0.47, 0.13 * s]], () => [0.02, 0.014], 8, 4, [0, 1, 0]), M.GRAPHITE); H(bar([0.7, 0.53, 0.09 * s], [0.9, 0.48, 0.07 * s], 0.0125, 0.0125, 8), M.STEEL)
    near(() => { for (let i = 0; i < 3; i++) { const z = (0.07 + 0.045 * i) * s; H(tube(curve([[0.84, 0.43, z], [0.9, 0.34, z * 1.1], [0.915, 0.22, z * 1.25], [0.9, 0.12 + 0.02 * i, z * 1.35]], 8), (t) => [lerp(0.0035, 0.0014, t), lerp(0.0035, 0.0014, t)], 5), M.STEEL) } })
  }
  // The blade: bowed, thick, worn bright along its lower edge.
  const bow = (k: number): number => 0.955 - 0.075 * k * k
  H(shell(12, 4, (u, v) => { const k = u * 2 - 1; return [bow(k) + 0.035 * sin(v * PI) - 0.03 * v, lerp(0.395, 0.505, v) + 0.02 * k * k, k * lerp(0.225, 0.2, v)] }, { thick: 0.026, inside: [0.5, 0.47, 0] }), M.GRAPHITE)
  H(shell(12, 2, (u, v) => { const k = u * 2 - 1; return [bow(k) + 0.016 + 0.01 * v, lerp(0.378, 0.428, v) + 0.02 * k * k, k * 0.222] }, { thick: 0.03, inside: [0.5, 0.42, 0] }), M.STEEL); for (const k of [-0.75, -0.25, 0.25, 0.75]) bolt(HEAD, [bow(k) + 0.034, 0.468 + 0.02 * k * k, k * 0.21], [1, 0.1, 0], 0.011, M.BRONZE, NECK)
  // Brow guard, fixed, and the lid that works under it.
  H(shell(10, 6, (u, v) => { const k = u * 2 - 1, x = lerp(0.84, 0.56, v) - 0.05 * k * k; return [x, lerp(0.712, 0.765, smooth(0, 0.8, v)) - lerp(0.055, 0.075, v) * abs(k) ** 2.2 + 0.006 * smooth(0.2, 0, abs(k)), k * lerp(0.118, 0.2, smooth(0, 0.9, v))] }, { thick: 0.013, inside: [0.72, 0.55, 0], paint: (_u, v) => (v > 0.52 && v < 0.7 ? O.SLATE : undefined) }), O.CHALKWARE)
  const P = at(-0.74, -0.72, 0)
  f.add(LID, shell(12, 6, (u, v) => { const k = u * 2 - 1, a = k * 1.35, x = lerp(0.79, 0.955, v) - 0.035 * k * k * v; return [x, 0.583 + cos(a) * lerp(0.128, 0.122, v) - 0.02 * v * v, sin(a) * lerp(0.13, 0.128, v)] }, { thick: 0.012, inside: [0.85, 0.57, 0], paint: (_u, v) => (v > 0.8 ? O.SLATE : undefined) }), O.CHALKWARE, P)
  f.add(LID, bar([0.745, 0.692, -0.09], [0.745, 0.692, 0.09], 0.012, 0.014, 10), M.BRONZE, P)

  // ================================================================== legs
  for (let i = 0; i < 3; i++) {
    const hind = i === 2, A = FEMUR[i]!, C = TIBIA[i]!, big = hind ? 0.94 : 1; f.mirror = i === 1
    const coxa = leg(i, 0), femur = leg(i, 1), tibia = leg(i, 2), foot = leg(i, 3), collar = leg(i, 4)
    // Coxa: a clevis that turns between the body's two plates and carries the ram's lower pin.
    for (const s of [-1, 1]) f.add(coxa, plate(round([[-0.055, -0.235], [-0.015, -0.235], [0.05, -0.06], [0.05, 0.07], [-0.05, 0.085], [-0.065, -0.05]], 0.025, 4), 0.012, 0.003, [[-0.022, -0.12, 0.02]]), M.GRAPHITE, at(0, 0, 0.056 * s))
    f.add(coxa, turned([-0.012, -0.095, 0], [-0.012, 1, 0], [[0, 0.046], [0.03, 0.046], [0.03, 0.03], [0.034, 0.03]], 14), M.BRUSHED); f.add(coxa, turned([0, 0.07, 0], [0, 1, 0], [[0, 0.056], [0.026, 0.056], [0.034, 0.04]], 16), M.BRUSHED); axle(coxa, 0, 0, 0.074, 0.03)
    // Femur: short, heavy, roofed.
    for (const s of [-1, 1]) f.add(femur, plate(capsule(0, 0, 0.058 * big, A, 0, 0.045 * big), 0.013, 0.0035, [[0.105, 0, 0.03], [0.185, 0, 0.026], [0.26, 0, 0.022], ...(hind ? [] : [[0.325, 0, 0.016] as const])]), M.GRAPHITE, at(0, 0, 0.034 * s))
    f.add(femur, bar([0.06, 0, -0.03], [0.06, 0, 0.03], 0.04, 0.04, 14), M.SOOT); for (const x of [0.145, 0.225, 0.292]) f.add(femur, bar([x, 0.006, -0.036], [x, 0.006, 0.036], 0.0095, 0.0095, 8, 0), M.STEEL)
    greave(femur, -0.045, A * 0.6, 0.1 * big, 0.088 * big, 1.35, O.CHALKWARE, { taper: 0.1, nu: 10, peak: 0.06, flat: 0.92, paint: (_u, v) => (v > 0.1 && v < 0.26 ? O.SLATE : undefined) }); greave(femur, A * 0.5, A * 0.96, 0.083 * big, 0.072 * big, 1.3, O.CHALKWARE_DEEP, { taper: 0.25, nu: 9, nv: 5, flat: 0.92 })
    for (const s of [-1, 1]) { bolt(femur, [0.06, 0.045, 0.09 * big * s], [0, 0.3, s], 0.009, M.BRONZE); bolt(femur, [A * 0.72, 0.04, 0.075 * big * s], [0, 0.3, s], 0.0075, M.BRONZE) }
    axle(femur, A, 0, 0.062, 0.034)
    // Tibia: a ranging pole. Banded, so its tread can be read from across the meadow.
    f.add(tibia, tube([[0, 0, 0], [0.1, 0.004, 0], [C * 0.6, 0, 0], [C - 0.04, 0, 0]], (t) => [lerp(0.036, 0.021, t) * big, lerp(0.028, 0.018, t) * big], 8, 4.5, [0, 1, 0]), M.GRAPHITE)
    for (const s of [-1, 1]) { f.add(tibia, plate(capsule(0, 0, 0.046 * big, 0.17, 0, 0.022), 0.01, 0.003, [[0.082, 0, 0.014]]), M.BRUSHED, at(0, 0, 0.029 * s)); f.add(tibia, turned([0, 0, 0.06 * s], [0, 0, s], [[0, 0.05 * big], [0.008, 0.05 * big], [0.014, 0.036], [0.016, 0.014]], 20), O.SLATE) }
    greave(tibia, -0.135 * big, C * 0.4, 0.066 * big, 0.052 * big, 1.45, O.CHALKWARE, { taper: 0.2, nu: 9, nv: 12, peak: 0.1, dome: 0.16, paint: (_u, v) => (v > 0.68 && v < 0.9 ? O.OCHRE : undefined) }); greave(tibia, C * 0.37, C * 0.82, 0.05 * big, 0.037 * big, 1.5, O.CHALKWARE, { taper: 0.35, nu: 8, nv: 10, peak: 0.06, paint: (_u, v) => ((v > 0.2 && v < 0.42) || (v > 0.66 && v < 0.86) ? O.OCHRE : undefined) })
    for (const [x, r] of [[0.06, 0.07], [C * 0.48, 0.05], [C * 0.7, 0.045]] as const) for (const s of [-1, 1]) bolt(tibia, [x, cos(1.05) * r * big, sin(1.05) * r * big * s], [0, cos(1.05), sin(1.05) * s], 0.007, M.BRONZE)
    band(tibia, [C * 0.86, 0, 0], [1, 0, 0], 0.027, 0.018); axle(tibia, C, 0, 0.046, 0.028)
    cable([node(coxa, -0.02, 0.05, -0.05), node(femur, 0.08, 0.055, -0.056), node(femur, A * 0.75, 0.03, -0.055), node(tibia, 0.05, -0.05, -0.04), node(tibia, 0.2, -0.042, -0.012), node(tibia, C * 0.8, -0.03, -0.005)], 0.0095, M.RUBBER)
    middling(() => braid([node(coxa, -0.02, 0.03, 0.05), node(femur, 0.09, 0.05, 0.058), node(femur, A * 0.78, 0.035, 0.056), node(tibia, 0.06, -0.056, 0.036), node(tibia, 0.22, -0.046, 0.008), node(tibia, C * 0.74, -0.034, 0.006), node(foot, -0.045, 0.02, 0.02)], 0.0105, [M.CABLE_TEAL, M.HEMP, M.CABLE_RUST]))
    // Ram from the coxa's heel up to the femur.
    { const r = 0.021, barrel = leg(i, 5), rod = leg(i, 6), l = 0.183
      f.add(barrel, turned([0, 0, 0], [1, 0, 0], [[0.014, r * 0.7], [0.026, r], [l - 0.024, r], [l - 0.024, r * 1.2], [l - 0.004, r * 1.2], [l, r * 0.7]], 14, 0), M.GRAPHITE); band(barrel, [0.06, 0, 0], [1, 0, 0], r, 0.03, O.OCHRE); f.add(rod, turned([0, 0, 0], [1, 0, 0], [[0.012, r * 0.52], [0.184, r * 0.52]], 10, 0), M.STEEL)
      for (const b of [barrel, rod]) { f.add(b, hoop([0, 0, -0.016], [0, 0, 1], [[0, 0.008], [0.032, 0.008], [0.032, 0.021], [0, 0.021]], 12, 0), M.BRUSHED) } f.add(coxa, bar([-0.04, -0.21, -0.064], [-0.04, -0.21, 0.064], 0.0095, 0.0095, 8, 0), M.STEEL); f.add(femur, bar([0.155, -0.045, -0.036], [0.155, -0.045, 0.036], 0.0095, 0.0095, 8, 0), M.STEEL); for (const s of [-1, 1]) f.add(femur, plate(capsule(0.155, 0, 0.026, 0.155, -0.045, 0.02, 4), 0.01, 0.002), M.GRAPHITE, at(0, 0, 0.026 * s)) }
    // Foot: a wide flat sole that can be screwed down against the soil, and a ring that bites.
    f.add(foot, turned([0, -0.12, 0], [0, 1, 0], [[0, 0.11], [0.008, 0.138], [0.022, 0.138], [0.03, 0.12], [0.046, 0.062], [0.074, 0.046], [0.094, 0.046], [0.094, 0.032], [0.104, 0.032]], 26), M.GRAPHITE); f.add(foot, hoop([0, -0.1, 0], [0, 1, 0], [[0, 0.132], [0.014, 0.126], [0.014, 0.1], [0, 0.1]], 26, 0), M.BRONZE)
    for (const s of [-1, 1]) f.add(foot, plate(capsule(0, 0, 0.036, 0, -0.06, 0.042), 0.012, 0.003), M.BRUSHED, at(0, 0, 0.034 * s)); near(() => f.add(foot, F.coil([0, -0.084, 0], [0, -0.03, 0], 0.055, 3, 0.006, 5, 11), M.STEEL))
    f.add(collar, hoop([0, -0.098, 0], [0, 1, 0], [[0, 0.15], [0.01, 0.144], [0.034, 0.144], [0.04, 0.156], [0.022, 0.19], [0.004, 0.19]], 28, 0.003), O.CHALKWARE)
    for (let k = 0; k < 6; k++) { const q = k / 6 * TAU + 0.26, c = cos(q), d = sin(q); middling(() => { f.add(collar, F.tube([[c * 0.165, -0.06, d * 0.165], [c * 0.19, -0.082, d * 0.19], [c * 0.2, -0.118, d * 0.2]], (t) => [lerp(0.016, 0.005, t), lerp(0.011, 0.005, t)], 6, 2.5, [-d, 0, c]), M.STEEL) }); near(() => f.add(collar, bar([c * 0.06, -0.05, d * 0.06], [c * 0.152, -0.066, d * 0.152], 0.0075, 0.0075, 6, 0), M.BRUSHED)) }
  }

  // ================================================================== fans
  for (let i = 0; i < 2; i++) {
    f.mirror = i === 1
    const mast = fan(i, 0), hub = fan(i, 1), stub = fan(i, 2), barrel = fan(i, 3), rod = fan(i, 4)
    // Mast: turntable, two cheeks, and the pins the hub nods on.
    f.add(mast, turned([0, -0.232, 0], [0, 1, 0], [[0, 0.088], [0.018, 0.088], [0.024, 0.074], [0.036, 0.074]], 22), M.BRUSHED); f.add(mast, (level ? bar([0, 0, -0.007], [0, 0, 0.007], 0.092) : F.plate(F.gear(0.094, 26, 0.008), 0.014, 0.002)), M.BRONZE, at(0, -0.212, 0, PI / 2))
    for (const s of [-1, 1]) { f.add(mast, plate(round([[-0.1, -0.2], [0.03, -0.2], [0.002, -0.05], [-0.004, 0.03], [-0.045, 0.045], [-0.075, 0.01], [-0.08, -0.07]], 0.026, 4), 0.013, 0.0035, [[-0.042, -0.095, 0.022], [-0.05, -0.155, 0.017]]), M.GRAPHITE, at(0, 0, 0.07 * s)); f.add(mast, turned([-0.032, 0, 0.078 * s], [-0.032, 0, s], [[-0.02, 0.03], [0.008, 0.03], [0.02, 0.02]], 16), O.OCHRE); bolt(mast, [-0.032, 0, 0.1 * s], [0, 0, s], 0.01, M.STEEL); f.add(mast, plate(capsule(-0.15, -0.17, 0.022, -0.08, -0.195, 0.024), 0.01, 0.002), M.GRAPHITE, at(0, 0, 0.022 * s)) }
    f.add(mast, bar([-0.15, -0.17, -0.032], [-0.15, -0.17, 0.032], 0.009, 0.009, 8, 0), M.STEEL); f.add(mast, block(0.05, 0.012, 0.075, 0.004), M.GRAPHITE, at(-0.035, -0.192, 0))
    // Hub: front boss and back plate, with the pleats' roots turning in the gap between.
    f.add(hub, turned([-0.082, 0, 0], [1, 0, 0], [[0, 0.03], [0.006, 0.042], [0.05, 0.042], [0.05, 0.1], [0.056, 0.106], [0.064, 0.106], [0.064, 0.05]], 26), M.GRAPHITE); f.add(hub, bar([-0.03, 0, 0], [0.04, 0, 0], 0.07, 0.07, 18), M.SOOT); f.add(hub, bar([-0.032, 0, -0.072], [-0.032, 0, 0.072], 0.018, 0.018, 10, 0), M.STEEL)
    f.add(hub, hoop([0.026, 0, 0], [1, 0, 0], [[0, 0.064], [0.016, 0.06], [0.016, 0.124], [0.008, 0.134], [0, 0.134]], 32, 0.003), M.BRONZE); near(() => { for (let k = 0; k < 12; k++) { const q = k / 12 * TAU; bolt(hub, [0.042, cos(q) * 0.114, sin(q) * 0.114], [1, 0, 0], 0.0062, M.STEEL) } })
    f.add(hub, turned([0.038, 0, 0], [1, 0, 0], [[0, 0.094], [0.01, 0.094], [0.026, 0.078], [0.036, 0.05], [0.036, 0.034], [0.03, 0.03]], 28), O.CHALKWARE); f.add(hub, hoop([0.05, 0, 0], [1, 0, 0], [[0, 0.07], [0.0165, 0.07], [0.0165, 0.079], [0, 0.083]], 28, 0), M.LIGHT_SOFT); f.add(hub, turned([0.066, 0, 0], [1, 0, 0], [[0, 0.028], [0.014, 0.028], [0.02, 0.018]], 6, 0.002), M.BRONZE)
    f.add(hub, plate(capsule(-0.05, 0.05, 0.02, -0.05, 0, 0.03), 0.03, 0.004), M.BRUSHED)
    { const r = 0.0165; f.add(barrel, turned([0, 0, 0], [1, 0, 0], [[0.012, r * 0.7], [0.02, r], [0.118, r], [0.118, r * 1.2], [0.136, r * 1.2], [0.14, r * 0.7]], 12, 0), M.GRAPHITE); f.add(rod, turned([0, 0, 0], [1, 0, 0], [[0.008, r * 0.5], [0.144, r * 0.5]], 8, 0), M.STEEL); for (const b of [barrel, rod]) f.add(b, hoop([0, 0, -0.011], [0, 0, 1], [[0, 0.007], [0.022, 0.007], [0.022, 0.0165], [0, 0.0165]], 10, 0), M.BRUSHED) }
    // Plaited feeds: slack across the turntable and again behind the hub.
    const b0 = (x: number, y: number, z: number): Node => node(BODY, x + 0.06, y - 0.6, z)
    braid([b0(-0.14, 0.655, 0.2), b0(-0.2, 0.69, 0.33), b0(-0.16, 0.6, 0.43), node(mast, -0.13, -0.11, 0.045), node(mast, -0.145, 0.0, 0.05), node(hub, -0.11, 0.05, 0.03), node(hub, -0.078, 0.012, 0.01)], 0.0135, [M.CABLE_RUST, M.HEMP, M.RUBBER]); braid([b0(0.13, 0.66, 0.2), b0(0.16, 0.58, 0.33), b0(0.09, 0.53, 0.43), node(mast, 0.045, -0.17, -0.04), node(mast, -0.085, -0.1, -0.085), node(hub, -0.1, -0.03, -0.045), node(hub, -0.076, -0.01, -0.012)], 0.0115, [M.CABLE_TEAL, M.RUBBER, M.CABLE_TEAL])

    // ---- what is left when a fan is torn out: short bent ribs, rags, bright ends of wire
    const fold = (j: number): V3 => { const q = (54 + (j / PANELS - 0.5) * 146) * PI / 180; return [0, cos(q), sin(q)] }
    for (let j = 0; j <= PANELS; j += 2) { const d = fold(j), l = [0.155, 0.3, 0.17, 0.15, 0.37, 0.19, 0.155, 0.24, 0.42][j / 2]!, bend = (random() - 0.62) * 0.55 * (l - 0.1), droop = 0.9 * (l - 0.14) * (0.5 + random()), x = 0.012; f.add(stub, tube([[x, d[1] * 0.11, d[2] * 0.11], [x, d[1] * 0.16, d[2] * 0.16], [x + bend * 0.4, d[1] * lerp(0.16, l, 0.6) - droop * 0.12, d[2] * lerp(0.16, l, 0.6)], [x + bend, d[1] * l - droop * 0.55, d[2] * l + droop * 0.2]], (t) => [lerp(0.009, 0.0055, t), lerp(0.007, 0.004, t)], 6), M.BRONZE); near(() => { for (let w = 0; w < 2; w++) { const a = random() * 0.05 - 0.025; f.add(stub, tube(curve([[x - 0.01, d[1] * 0.13, d[2] * 0.13], [x + a, d[1] * 0.19, d[2] * 0.19], [x + a * 2.5, d[1] * 0.2 + a, d[2] * 0.23 - a]], 5), 0.0026, 4), M.COPPER) } }) }
    for (const [j, l] of [[2, 0.27], [8, 0.3], [9, 0.22], [14, 0.34]] as const) { const a = fold(j), b = fold(j + 1); f.add(stub, shell(2, 4, (u, v) => { const r = lerp(0.14, l * (0.75 + 0.5 * abs(u - 0.4)), v), q = [lerp(a[1], b[1], u), lerp(a[2], b[2], u)]; return [0.006 - 0.07 * v * v + 0.03 * v * sin(u * 5 + j), q[0]! * r - 0.07 * v * v, q[1]! * r] }, { thick: 0.004, inside: [-1, 0, 0] }), j % 2 ? O.AMBER_DEEP : O.AMBER) }

    // ---- the fan itself. Each pleat is a rigid leaf, drawn along its own middle: r outwards, s towards the next, h forwards
    f.mirror = false
    const half = tan(PANEL / 2), lay = new Matrix4().set(1, 0, 0, 0, 0, 0, i ? -1 : 1, 0, 0, -1, 0, 0, 0, 0, 0, 1)
    const sheetRows = (rim: (u: number) => number): Solid => {
      const o: Solid = { p: [], t: [], e: [], s: [], crease: 0.6 }, rows = [0.15, 0.79, 0.86], quad = (s: Surface | undefined, a: number, b: number, c: number, d: number): void => { o.t.push(a, b, c, a, c, d); o.e.push(0, 0); o.s!.push(s, s) }
      for (const h of [0, -0.0045]) for (let k = 0; k < 4; k++) for (const u of [0, 1]) { const r = k < 3 ? (k ? rows[k]! * rim(u) / 1.01 : 0.15) : rim(u); o.p.push(r, (u * 2 - 1) * r * half * 0.995, h) }
      for (let k = 0; k < 3; k++) { const a = k * 2, s = k === 1 ? O.AMBER_BAND : undefined; quad(s, a, a + 2, a + 3, a + 1); quad(undefined, a + 8, a + 9, a + 11, a + 10); quad(undefined, a, a + 8, a + 10, a + 2); quad(undefined, a + 1, a + 3, a + 11, a + 9) }
      quad(undefined, 0, 1, 9, 8); quad(O.HEM, 6, 14, 15, 7); return o
    }
    for (let j = 0; j < PANELS; j++) {
      const b = fan(i, 5 + j), even = j % 2 === 0, add = (p: Solid, s: Surface): void => f.add(b, p, s, lay), patch = (i === 0 && j === 5) || (i === 1 && j === 10), tone = patch ? O.PATCH : even ? O.AMBER : O.AMBER_DEEP
      const rim = (u: number): number => { const k = even ? u : 1 - u; return 1.052 - 0.085 * k ** 0.75 }
      if (level) add(sheetRows(rim), tone)
      else add(shell(2, 9, (u, v) => { const r = lerp(0.15, rim(u), v); return [r, (u * 2 - 1) * r * half * 0.995, 0.005 * sin(u * PI) * sin(v * PI * 3) ** 2 * (even ? 1 : -1)] }, { thick: 0.0045, inside: [0.5, 0, -1], bevel: 0.001, paint: (_u, v) => (v < 0.07 ? M.RUBBER : v > 0.965 ? O.HEM : v > 0.79 && v < 0.86 ? O.AMBER_BAND : undefined) }), tone)
      // Battens keep the leaf flat; the drum sounds through them.
      middling(() => { for (const r of [0.36, 0.63]) add(tube([[r, -r * half, 0.004], [r, 0, 0.006], [r, r * half, 0.004]], 0.0042, 5), M.BRONZE) })
      near(() => { if (patch) for (let k = 0; k < 9; k++) { const r = 0.3 + k * 0.068; for (const s of [-1, 1]) add(tube([[r, s * (r * half - 0.022), 0.004], [r + 0.012, s * (r * half - 0.004), 0.0065]], 0.0026, 4), M.HEMP) } })
      // Ribs ride the forward folds. The first and last are the guards that close over the rest.
      for (const side of even ? (j === PANELS - 1 ? [-1, 1] : [-1]) : j === PANELS - 1 ? [1] : []) {
        const guard = (j === 0 && side < 0) || (j === PANELS - 1 && side > 0), q = PANEL / 2 * side, on = (r: number, h: number): V3 => [r * cos(q), r * sin(q), h]
        add(tube([on(0.1, 0.004), on(0.17, 0.006), on(0.5, 0.008), on(0.85, 0.007), on(1.075, 0.005)], (t) => [lerp(0.0135, 0.006, t) * (guard ? 1.25 : 1), lerp(0.0105, 0.005, t) * (guard ? 1.3 : 1)], 8, 3, [0, 0, 1]), guard ? M.GRAPHITE : M.BRONZE)
        add(hoop(on(0.118, -0.012), [on(0.118, 0)[0], on(0.118, 0)[1], 1], [[0, 0.006], [0.03, 0.006], [0.03, 0.019], [0, 0.019]], 12, 0), M.BRUSHED)
        middling(() => add(turned(on(1.045, 0.005), on(2, 0.005), [[0, 0.007], [0.008, 0.012], [0.022, 0.012], [0.052, 0.003]], 8, 0), guard ? M.STEEL : M.BRUSHED))
        if (guard) { add(shell(4, 12, (u, v) => { const k = u * 2 - 1, r = lerp(0.19, 1.0, v), w = 0.034 * (0.55 + 0.45 * smooth(0, 0.25, v)) * (1 - 0.62 * smooth(0.45, 1, v)), a = q + side * (k * w + w * 0.35) / r; return [r * cos(a), r * sin(a), 0.022 - 0.01 * k * k] }, { thick: 0.008, inside: [0.5, 0, -1], paint: (_u, v) => ((v > 0.2 && v < 0.32) || (v > 0.44 && v < 0.56) || (v > 0.68 && v < 0.8) ? O.SLATE : undefined) }), O.CHALKWARE); for (const r of [0.24, 0.52, 0.8]) { const p = on(r, 0.022); near(() => add(turned(p, [p[0], p[1], 1], [[0, 0.008], [0.004, 0.008], [0.007, 0.005]], 7, 0), M.BRONZE)) } }
      }
      near(() => { if (even) { const q = PANEL / 2, on = (r: number): V3 => [r * cos(q), r * sin(q), -0.003]; add(tube([on(0.17), on(0.5), on(0.94)], 0.0034, 4), M.SOOT) } })
    }
  }
  f.mirror = false
  return f.build()
}
