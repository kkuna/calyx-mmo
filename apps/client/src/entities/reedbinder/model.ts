import { Matrix4 } from 'three'
import {
  at, bar, block, capsule, clamp, coil, curve, Forge, gear, hoop, lerp, makeRandom, plate, round, shell, smooth, tube, turned,
} from './forge'
import type { Surface, V2, V3 } from './forge'
import * as M from './materials'
import { ANKLE_HEIGHT, B, CHARM, DANCER, FEMUR, FOOT, HUB, LEGS, LEN, RAMS, SHOULDER, TARSUS, TIBIA, legBone } from './rig'

const TAU = Math.PI * 2, { sin, cos, PI } = Math

/** Centre line of the arched chassis, front hip over the crown to the rear hip. */
const ARCH: readonly V3[] = [
  [0.61, 1.27, 0.17], [0.54, 1.48, 0.17], [0.34, 1.665, 0.165], [0.04, 1.755, 0.175], [-0.24, 1.725, 0.235], [-0.47, 1.565, 0.3], [-0.62, 1.24, 0.3],
]
const RAIL = curve(ARCH, 30)
function onArch(t: number): { x: number; y: number; z: number; nx: number; ny: number } {
  const f = clamp(t, 0, 1) * 30, i = Math.min(29, Math.floor(f)), k = f - i, a = RAIL[i]!, b = RAIL[i + 1]!
  const p = RAIL[Math.max(0, i - 1)]!, q = RAIL[Math.min(30, i + 2)]!, dx = q[0] - p[0], dy = q[1] - p[1], l = Math.hypot(dx, dy)
  return { x: lerp(a[0], b[0], k), y: lerp(a[1], b[1], k), z: lerp(a[2], b[2], k), nx: dy / l, ny: -dx / l }
}

interface Node { bone: number; p: V3 }
const node = (bone: number, x: number, y: number, z: number): Node => ({ bone, p: [x, y, z] })

/** Sculpts the whole machine, its reed mat and the charm into one skinned geometry. */
export function buildReedbinder(rest: readonly Matrix4[]): ReturnType<Forge['build']> {
  const f = new Forge(rest), random = makeRandom(0x5eed)

  // ---- fastenings ------------------------------------------------------------------------------
  const bolt = (bone: number, p: V3, n: V3, r: number, surface: Surface = M.BRUSHED): void => {
    f.detail(() => f.add(bone, turned(p, [p[0] + n[0], p[1] + n[1], p[2] + n[2]], [[-0.002, r * 1.5], [r * 0.34, r * 1.4], [r * 0.34, r], [r * 1.15, r * 0.9]], 6, 0), surface))
  }
  /** Through-axle on a joint: bronze bush, graphite boss, steel nut and a split pin on each end. */
  const axle = (bone: number, x: number, y: number, half: number, r: number, z = 0): void => {
    f.add(bone, turned([x, y, z - half], [x, y, z + half], [
      [0, r * 0.82], [0.012, r * 0.82], [0.012, r], [half * 2 - 0.012, r], [half * 2 - 0.012, r * 0.82], [half * 2, r * 0.82],
    ], 12, 0), M.GRAPHITE)
    for (const s of [-1, 1]) {
      f.detail(() => f.add(bone, hoop([x, y, z + s * (half - 0.004)], [x, y, z + s * (half + 1)], [[0, r * 0.84], [0.009, r * 0.84], [0.009, r * 1.1], [0, r * 1.1]], 12, 0), M.BRONZE))
      bolt(bone, [x, y, z + s * (half + 0.008)], [0, 0, s], r * 0.34, M.STEEL)
    }
  }
  const cable = (nodes: readonly Node[], r: number, surface: Surface, steps = 8, sides = 5): void => {
    const raw = nodes.map((n) => f.locate(n.bone, ...n.p)), count = (nodes.length - 1) * steps, path = curve(raw, count)
    f.weld(tube(path, r, sides), surface, (x, y, z) => {
      let best = 0, near = Infinity
      for (let i = 0; i <= count; i++) { const q = path[i]!, d = (q[0] - x) ** 2 + (q[1] - y) ** 2 + (q[2] - z) ** 2; if (d < near) { near = d; best = i } }
      const k = Math.min(nodes.length - 2, Math.floor(best / steps))
      return [nodes[k]!.bone, nodes[k + 1]!.bone, smooth(0, 1, best / steps - k)]
    })
  }
  /** Taut wire: each end rides its own bone, so it stays straight at every pose. */
  const wire = (a: Node, b: Node, r: number, surface: Surface): void => {
    const p = f.locate(a.bone, ...a.p), q = f.locate(b.bone, ...b.p)
    f.weld(tube([p, q], r, 5), surface, (x, y, z) => [a.bone, b.bone, (x - p[0]) ** 2 + (y - p[1]) ** 2 + (z - p[2]) ** 2 < (x - q[0]) ** 2 + (y - q[1]) ** 2 + (z - q[2]) ** 2 ? 0 : 1])
  }
  const clampBand = (bone: number, x: number, r: number, w = 0.014, surface: Surface = M.BRONZE, y = 0): void => {
    f.detail(() => f.add(bone, hoop([x - w / 2, y, 0], [x + 1, y, 0], [[0, r * 0.9], [w, r * 0.9], [w, r + 0.004], [0, r + 0.004]], 12, 0), surface))
    f.detail(() => f.add(bone, block(w * 0.5, 0.009, 0.006, 0.002), surface, at(x, y - r - 0.008, 0)))
    bolt(bone, [x, y - r - 0.009, 0.006], [0, 0, 1], 0.0035)
  }
  /** Sheave guiding the copper thread. */
  const sheave = (bone: number, x: number, y: number, r: number, z = 0): void => {
    f.add(bone, hoop([x, y, z - 0.012], [x, y, z + 1], [[0, r * 0.4], [0.024, r * 0.4], [0.024, r], [0.019, r], [0.014, r * 0.78], [0.01, r * 0.78], [0.005, r], [0, r]], 18, 0.0015), M.BRUSHED)
  }
  /**
   * Plate wrapped around a link: u runs around the limb, v along it. `arc` is the half angle, centred
   * on the link's +Y; `r0`/`r1` are radii at each end and `taper` narrows the far end to a tongue.
   */
  const greave = (bone: number, x0: number, x1: number, r0: number, r1: number, arc: number, surface: Surface, more: { taper?: number; lean?: number; bulge?: number; depth?: number; paint?: (u: number, v: number) => Surface | undefined; thick?: number; nu?: number; nv?: number } = {}): void => {
    const { taper = 0.3, lean = 0, bulge = 0.12, depth = 1, thick = 0.008 } = more
    f.add(bone, shell(more.nu ?? 7, more.nv ?? 5, (u, v) => {
      const narrow = 1 - taper * smooth(0.45, 1, v) ** 1.4 - 0.12 * (1 - smooth(0, 0.18, v))
      const a = lean + (u * 2 - 1) * arc * narrow, r = lerp(r0, r1, v) * (1 + bulge * sin(v * PI) + 0.045 * smooth(0.18, 0, Math.abs(u - 0.5)))
      const tongue = (1 - Math.abs(u * 2 - 1) ** 2.2) * (x1 - x0) * 0.1
      return [lerp(x0 - tongue * 0.35 * (1 - v), x1 + tongue * v, v), cos(a) * r * depth, sin(a) * r]
    }, { thick, inside: [(x0 + x1) / 2, 0, 0], ...(more.paint ? { paint: more.paint } : {}) }), surface)
  }

  // ---- chassis ---------------------------------------------------------------------------------
  const body = B.body
  for (const s of [1, -1]) {
    const upper = RAIL.map(([x, y, z]): V3 => [x, y, z * s])
    f.add(body, tube(upper, (t) => [0.019 + 0.006 * sin(t * PI), 0.014], 8, 4.5, [0, 1, 0.001]), M.GRAPHITE)
    const inner = Array.from({ length: 25 }, (_, i): V3 => {
      const a = onArch(0.03 + i / 24 * 0.94), d = 0.045 + 0.05 * sin(i / 24 * PI)
      return [a.x - a.nx * d, a.y - a.ny * d, (a.z - 0.004) * s]
    })
    f.add(body, tube(inner, 0.0115, 8), M.BRUSHED)
    // Lattice between the rails, so the arch stays open to the sky.
    for (let i = 0; i < 16; i++) {
      const a = onArch(0.06 + i / 16 * 0.88), q = inner[Math.round(clamp((i + 0.5) / 16, 0, 1) * 24)]!, b = onArch(0.06 + (i + 1) / 16 * 0.88)
      for (const e of [a, b]) f.add(body, bar([e.x, e.y, e.z * s], q, 0.0055, 0.0055, 6, 0), M.GRAPHITE)
      if (i % 2 === 0) bolt(body, [a.x, a.y, a.z * s + 0.014 * s], [0, 0, s], 0.006)
    }
    // Trailing fork: a pierced triangular web carrying the spool hub.
    const hub: V2 = [HUB.x, HUB.y], low: V2 = [-0.6, 1.235], high: V2 = [-0.33, 1.7]
    f.add(body, plate(round([[low[0] + 0.075, low[1] - 0.055], [high[0] + 0.07, high[1] - 0.02], [high[0] - 0.02, high[1] + 0.03], [hub[0] - 0.07, hub[1] + 0.065], [hub[0] - 0.055, hub[1] - 0.075], [low[0] - 0.03, low[1] - 0.07]], 0.05, 5), 0.018, 0.005,
      [[-0.5, 1.47, 0.075], [-0.645, 1.5, 0.05], [-0.76, 1.53, 0.036], [-0.61, 1.37, 0.03], [-0.4, 1.62, 0.028]]), M.GRAPHITE, at(0, 0, 0.276 * s))
    f.add(body, turned([HUB.x, HUB.y, 0.235 * s], [HUB.x, HUB.y, s], [[0, 0.06], [0.03, 0.06], [0.03, 0.075], [0.058, 0.075], [0.058, 0.05], [0.082, 0.05], [0.082, 0.028], [0.094, 0.028]], 20), M.GRAPHITE)
    f.add(body, hoop([HUB.x, HUB.y, 0.293 * s], [HUB.x, HUB.y, s], [[0, 0.05], [0.008, 0.05], [0.008, 0.066], [0, 0.066]], 20, 0.002), M.BRONZE)
    f.add(body, hoop([HUB.x, HUB.y, 0.317 * s], [HUB.x, HUB.y, s], [[-0.004, 0.034], [0.003, 0.034], [0.003, 0.042], [-0.004, 0.042]], 20, 0), M.LIGHT_SOFT)
    for (let i = 0; i < 6; i++) bolt(body, [HUB.x + cos(i / 6 * TAU) * 0.064, HUB.y + sin(i / 6 * TAU) * 0.064, 0.3 * s], [0, 0, s], 0.0055)
    // Fork fairing: two overlapping glazed leaves that leave the spool in view.
    f.add(body, shell(8, 10, (u, v) => {
      const a = onArch(lerp(0.63, 0.965, v)), w = 0.064 * (1 - 0.35 * smooth(0.55, 1, v)) * (1 - 0.3 * smooth(0.25, 0, v)), k = (u * 2 - 1)
      return [a.x + a.nx * (k * w + 0.008), a.y + a.ny * (k * w + 0.008), (0.348 - 0.024 * k * k - 0.02 * (1 - v)) * s]
    }, { thick: 0.01, inside: [-0.45, 1.5, 0], paint: (_u, v) => (v > 0.72 && v < 0.83 ? M.TERRA : undefined) }), M.IVORY)
    for (const t of [0.68, 0.77, 0.9]) { const a = onArch(t); bolt(body, [a.x, a.y, 0.342 * s], [0, 0, s], 0.0075, M.BRONZE) }
    f.add(body, bar([HUB.x + 0.03, HUB.y - 0.05, 0.3 * s], [-0.6, 1.24, 0.3 * s], 0.011, 0.011, 8), M.STEEL)
    // Hip blocks.
    for (const spec of LEGS) if (spec.side === s) {
      const h = spec.hip, z = spec.front ? 0.15 : 0.245
      f.add(body, turned([h.x, h.y, z * s], [h.x, h.y, s], [[0, 0.062], [Math.abs(h.z) - z - 0.055, 0.062], [Math.abs(h.z) - z - 0.055, 0.082], [Math.abs(h.z) - z - 0.035, 0.082], [Math.abs(h.z) - z - 0.03, 0.05]], 18), M.GRAPHITE)
      for (let i = 0; i < 5; i++) { const q = i / 5 * TAU + 0.3; bolt(body, [h.x + cos(q) * 0.071, h.y + sin(q) * 0.071, h.z - 0.053 * s], [0, 0, -s], 0.006) }
    }
  }
  for (const t of [0.02, 0.15, 0.32, 0.44, 0.55]) {
    const a = onArch(t)
    f.add(body, turned([a.x, a.y, -a.z], [a.x, a.y, a.z], [[0.006, 0.026], [0.016, 0.026], [0.016, 0.0135], [a.z * 2 - 0.016, 0.0135], [a.z * 2 - 0.016, 0.026], [a.z * 2 - 0.006, 0.026]], 10), M.GRAPHITE)
  }
  f.add(body, bar([0.56, 1.3, -0.2], [0.56, 1.3, 0.2], 0.034, 0.034, 14), M.BRUSHED)
  for (const z of [-0.11, 0, 0.11]) f.add(body, hoop([0.56, 1.3, z - 0.013], [0.56, 1.3, z + 1], [[0, 0.03], [0.026, 0.03], [0.026, 0.045], [0, 0.045]], 16), M.BRONZE)

  /** Saddle scale riding over the arch; each lifts at the rear to overlap the next. */
  const scale = (t0: number, t1: number, wide: number, drop: number, lift: number, surface: Surface, paint?: (u: number, v: number) => Surface | undefined): void => {
    f.add(body, shell(12, 6, (u, v) => {
      const k = u * 2 - 1, a = onArch(lerp(t0, t1, v) + (1 - k * k) * 0.016 * (v - 0.4)), w = wide * (0.9 + 0.1 * sin(v * PI))
      const q = k * 1.48, up = lift + 0.02 * v + 0.007 * smooth(0.16, 0, Math.abs(k)) - drop * (1 - cos(q)) ** 1.6
      return [a.x + a.nx * up, a.y + a.ny * up, Math.sign(q) * Math.abs(sin(q)) ** 0.62 * w]
    }, { thick: 0.011, inside: [0, 1.2, 0], ...(paint ? { paint } : {}) }), surface)
    for (const s of [-1, 1]) for (const v of [0.24, 0.76]) {
      const a = onArch(lerp(t0, t1, v)), q = 0.86 * 1.48, up = lift + 0.02 * v - drop * (1 - cos(q)) ** 1.6
      bolt(body, [a.x + a.nx * up, a.y + a.ny * up, sin(q) ** 0.62 * wide * 0.985 * s], [a.nx * 0.2, a.ny * 0.2, 0.98 * s], 0.0062, M.BRONZE)
    }
  }
  const stripe = (lo: number, hi: number, tone: Surface) => (_u: number, v: number): Surface | undefined => (v > lo && v < hi ? tone : undefined)
  scale(0.555, 0.64, 0.262, 0.125, 0.024, M.IVORY_DEEP)
  scale(0.465, 0.575, 0.238, 0.135, 0.026, M.TERRA)
  scale(0.38, 0.488, 0.226, 0.14, 0.028, M.IVORY)
  scale(0.315, 0.4, 0.22, 0.13, 0.03, M.IVORY)
  // Breast plates fold down in front of the turret.
  scale(0.105, 0.2, 0.216, 0.12, 0.03, M.IVORY, stripe(0.5, 0.7, M.TERRA))
  scale(0.015, 0.122, 0.205, 0.11, 0.03, M.IVORY_DEEP)
  for (const s of [-1, 1]) for (let i = 0; i < 3; i++) {
    const a = onArch(0.05 + i * 0.022)
    f.add(body, block(0.0035, 0.016, 0.0022, 0.001), M.LIGHT, at(a.x + a.nx * -0.005, a.y + a.ny * -0.005, 0.208 * s, 0, 0, Math.atan2(a.ny, a.nx)))
  }

  // Slung power cell under the crown, with cooling fins fore and aft.
  f.add(body, turned([-0.16, 1.63, 0], [1, 1.63, 0], [[0, 0.026], [0.02, 0.026], [0.02, 0.05], [0.06, 0.05], [0.06, 0.042], [0.3, 0.042], [0.3, 0.05], [0.34, 0.05], [0.34, 0.03], [0.375, 0.03]], 18), M.GRAPHITE)
  for (let i = 0; i < 9; i++) f.add(body, hoop([-0.09 + i * 0.011, 1.63, 0], [1, 1.63, 0], [[0, 0.04], [0.0035, 0.04], [0.0035, 0.058], [0, 0.058]], 16, 0), M.SOOT)
  f.add(body, hoop([0.022, 1.63, 0], [1, 1.63, 0], [[0, 0.04], [0.085, 0.04], [0.085, 0.049], [0, 0.049]], 18), M.IVORY)
  for (const s of [-1, 1]) for (let i = 0; i < 3; i++) f.add(body, block(0.021, 0.0028, 0.002, 0.0008), M.LIGHT, at(0.065, 1.63 + (i - 1) * 0.011, (0.049 - 0.0018 * (i - 1) ** 2) * s))
  for (const x of [-0.11, 0.14]) for (const s of [-1, 1]) f.add(body, bar([x, 1.66, 0.035 * s], [x + 0.01, 1.745, 0.15 * s], 0.007, 0.007, 6), M.BRUSHED)

  // Turret seat and the crown sheave.
  f.add(body, turned([SHOULDER.x - 0.02, 1.58, 0], [SHOULDER.x, SHOULDER.y - 0.055, 0], [[0, 0.07], [0.03, 0.07], [0.05, 0.095], [0.1, 0.095], [0.1, 0.11], [0.125, 0.11], [0.125, 0.085], [0.16, 0.085]], 24), M.GRAPHITE)
  for (let i = 0; i < 10; i++) { const q = i / 10 * TAU; bolt(body, [SHOULDER.x - 0.005 + cos(q) * 0.101, 1.703, sin(q) * 0.101], [0.1, 1, 0], 0.006) }
  for (const s of [-1, 1]) {
    f.add(body, plate(round([[-0.05, 0], [0.05, 0], [0.018, 0.115], [-0.018, 0.115]], 0.016), 0.008, 0.002, [[0, 0.045, 0.014]]), M.GRAPHITE, at(0, 1.79, 0.022 * s))
    f.add(body, bar([0.5, 1.5, 0.1 * s], [0.44, 1.64, 0.075 * s], 0.014, 0.014, 8), M.BRUSHED)
  }
  sheave(body, 0, 1.885, 0.034)
  axle(body, 0, 1.885, 0.028, 0.011)

  // Cable looms along the inside of the arch.
  const loom = (t0: number, t1: number, inner: number, z: number, r: number, surface: Surface, wave: number): void => {
    const points = Array.from({ length: 9 }, (_, i): V3 => {
      const a = onArch(lerp(t0, t1, i / 8)), d = inner + sin(i / 8 * PI * 3 + wave) * 0.007
      return [a.x - a.nx * d, a.y - a.ny * d, z * (a.z / 0.17)]
    })
    f.add(body, tube(curve(points, 26), r, 6), surface)
  }
  for (const s of [-1, 1]) {
    loom(0.04, 0.95, 0.03, 0.135 * s, 0.0085, M.RUBBER, 0)
    loom(0.06, 0.9, 0.046, 0.128 * s, 0.006, M.CABLE_RUST, 1.4)
    loom(0.05, 0.94, 0.02, 0.118 * s, 0.006, M.CABLE_TEAL, 2.6)
    for (const t of [0.14, 0.3, 0.46, 0.62, 0.8]) {
      const a = onArch(t)
      f.add(body, block(0.008, 0.036, 0.016, 0.003), M.BRONZE, at(a.x - a.nx * 0.033, a.y - a.ny * 0.033, 0.127 * s * (a.z / 0.17), 0, 0, Math.atan2(a.ny, a.nx) - PI / 2))
    }
    cable([node(body, -0.16, 1.62, 0.03 * s), node(body, -0.27, 1.53, 0.16 * s), node(body, -0.4, 1.5, 0.24 * s), node(body, -0.55, 1.35, 0.268 * s)], 0.008, M.RUBBER, 7)
    cable([node(body, 0.215, 1.625, 0.015 * s), node(body, 0.3, 1.53, 0.07 * s), node(body, 0.42, 1.48, 0.1 * s), node(body, 0.53, 1.36, 0.11 * s)], 0.008, M.RUBBER, 7)
  }

  // ---- spool -----------------------------------------------------------------------------------
  const spool = B.spool
  f.add(spool, turned([0, 0, -0.226], [0, 0, 1], [[0, 0.05], [0.02, 0.05], [0.02, 0.1], [0.04, 0.1], [0.04, 0.07], [0.412, 0.07], [0.412, 0.1], [0.432, 0.1], [0.432, 0.05], [0.452, 0.05]], 22), M.GRAPHITE)
  for (const s of [1, -1]) {
    // Channel-section rim with a polished running edge.
    f.add(spool, hoop([0, 0, 0.18 * s], [0, 0, s], [[0, 0.405], [0.01, 0.405], [0.01, 0.432], [0.032, 0.432], [0.032, 0.418], [0.041, 0.418], [0.041, 0.46], [0, 0.46]], 52, 0.003), M.GRAPHITE)
    f.add(spool, hoop([0, 0, 0.19 * s], [0, 0, s], [[0, 0.457], [0.022, 0.457], [0.022, 0.4655], [0, 0.4655]], 52, 0.002), M.STEEL)
    for (let i = 0; i < 9; i++) {
      // Glazed wear pads, three to a colour group, make the turn readable from the path.
      const a = i / 9 * TAU
      f.add(spool, hoop([0, 0, 0.217 * s], [0, 0, s], [[0, 0.421], [0.009, 0.421], [0.009, 0.456], [0, 0.456]], 5, 0.002, a + 0.06, a + 0.6), i % 3 === 0 ? M.TERRA : M.IVORY_DEEP)
      for (const q of [0.11, 0.55]) bolt(spool, [cos(-s * (a + q)) * 0.4385, sin(-s * (a + q)) * 0.4385 * -1 * -1, 0.225 * s], [0, 0, s], 0.0055, M.BRONZE)
    }
    for (let i = 0; i < 6; i++) {
      // Swept spokes, pierced and dished.
      const spoke: V2[] = [], back: V2[] = []
      for (let k = 0; k <= 8; k++) {
        const t = k / 8, r = lerp(0.08, 0.412, t), w = lerp(0.034, 0.017, smooth(0, 0.75, t)) + 0.018 * smooth(0.8, 1, t), sweep = 0.42 * t * t
        spoke.push([cos(sweep - w / r * 0.9) * r, sin(sweep - w / r * 0.9) * r]); back.unshift([cos(sweep + w / r * 0.9) * r, sin(sweep + w / r * 0.9) * r])
      }
      const hole = (r: number, k: number): readonly [number, number, number] => { const t = (r - 0.08) / 0.332, q = 0.42 * t * t; return [cos(q) * r, sin(q) * r, k] }
      f.add(spool, plate([...spoke, ...back], 0.01, 0.003, [hole(0.16, 0.0135), hole(0.215, 0.0105), hole(0.265, 0.0085)]), M.BRUSHED, at(0, 0, 0.196 * s, 0, 0, i / 6 * TAU))
      const q = i / 6 * TAU
      bolt(spool, [cos(q + 0.05) * 0.088, sin(q + 0.05) * 0.088, 0.205 * s], [0, 0, s], 0.007)
      bolt(spool, [cos(q + 0.4) * 0.395, sin(q + 0.4) * 0.395, 0.2 * s], [0, 0, s], 0.006)
    }
  }
  // The roll: uneven wound layers of oxidised copper, open weave on the outside.
  for (let i = 0; i < 8; i++) {
    const r = 0.1 + i * 0.033, w = 0.158 + random() * 0.018
    f.add(spool, hoop([0, 0, -w], [0, 0, 1], [[0, r], [w * 2 + (random() - 0.5) * 0.01, r], [w * 2, r + 0.027], [0, r + 0.027]], 34, 0.006), i % 3 === 1 ? M.COPPER : M.COPPER_OLD)
  }
  const wound = 0.37
  for (const s of [1, -1]) for (let i = 0; i < 46; i++) {
    const a = i / 46 * TAU, path: V3[] = []
    for (let k = 0; k <= 7; k++) {
      const t = k / 7, q = a + s * t * 0.9, r = wound + (k % 2 === (s > 0 ? 0 : 1) ? 0.0035 : -0.001)
      path.push([cos(q) * r, sin(q) * r, lerp(-0.168, 0.168, t)])
    }
    const tone = i % 4 === 0 ? M.THREAD : i % 4 === 2 ? M.COPPER : M.COPPER_OLD
    if (i % 2) f.detail(() => f.add(spool, tube(path, 0.004, 3), tone))
    else f.add(spool, tube(path, 0.004, 3), tone)
  }
  for (const z of [-0.168, -0.06, 0.06, 0.168]) f.add(spool, hoop([0, 0, z - 0.004], [0, 0, 1], [[0, wound - 0.004], [0.008, wound - 0.004], [0.008, wound + 0.007], [0, wound + 0.007]], 40, 0), M.COPPER)
  for (let i = 0; i < 9; i++) f.detail(() => {
    // Cut ends that sprang loose.
    const q = random() * TAU, z = (random() - 0.5) * 0.3, l = 0.03 + random() * 0.04
    f.add(spool, tube(curve([[cos(q) * wound, sin(q) * wound, z], [cos(q + 0.06) * (wound + l * 0.5), sin(q + 0.06) * (wound + l * 0.5), z + 0.01], [cos(q + 0.16) * (wound + l), sin(q + 0.16) * (wound + l), z - 0.01]], 5), 0.0024, 4), M.COPPER)
  })

  // ---- dancer arm: keeps the thread taut ---------------------------------------------------------
  for (const s of [-1, 1]) f.add(B.dancer, plate(capsule(0, 0, 0.024, -0.16, 0.13, 0.016), 0.007, 0.002, [[-0.055, 0.045, 0.01], [-0.095, 0.077, 0.008]]), M.BRUSHED, at(0, 0, 0.024 * s))
  axle(B.dancer, 0, 0, 0.034, 0.014)
  axle(B.dancer, -0.16, 0.13, 0.032, 0.009)
  sheave(B.dancer, -0.16, 0.13, 0.028)
  for (const s of [-1, 1]) f.add(body, plate(round([[-0.05, -0.09], [0.05, -0.09], [0.022, 0.022], [-0.022, 0.022]], 0.018), 0.009, 0.002), M.GRAPHITE, at(DANCER.x, DANCER.y, 0.04 * s))
  f.add(body, coil([DANCER.x, DANCER.y, 0.046], [DANCER.x, DANCER.y, 0.074], 0.018, 4, 0.0028), M.STEEL)
  f.add(body, bar([DANCER.x, DANCER.y, 0.04], [DANCER.x, DANCER.y, 0.08], 0.008), M.STEEL)

  // ---- hydraulic rams ---------------------------------------------------------------------------
  RAMS.forEach((ram, i) => {
    const barrel = B.ram + i * 2, rod = barrel + 1, r = ram.r, l = ram.barrel
    f.add(barrel, turned([0, 0, 0], [1, 0, 0], [[r * 0.9, r * 0.55], [r * 1.3, r * 0.55], [r * 1.3, r], [l - r * 1.3, r], [l - r * 1.3, r * 1.18], [l - r * 0.35, r * 1.18], [l - r * 0.35, r * 0.72], [l, r * 0.72]], 12, 0), M.GRAPHITE)
    f.add(barrel, hoop([r * 1.9, 0, 0], [1, 0, 0], [[0, r * 0.95], [r * 0.7, r * 0.95], [r * 0.7, r * 1.1], [0, r * 1.1]], 10, 0), M.BRONZE)
    f.add(barrel, hoop([l * 0.45, 0, 0], [1, 0, 0], [[0, r * 0.95], [l * 0.2, r * 0.95], [l * 0.2, r * 1.06], [0, r * 1.06]], 12, 0), i < 5 ? M.IVORY_DEEP : M.BRONZE)
    // Feed line with its two banjo fittings.
    f.detail(() => f.add(barrel, tube(curve([[r * 2.4, r, 0], [r * 3, r * 1.75, 0], [l * 0.5, r * 1.6, 0], [l - r * 2, r * 1.75, 0], [l - r * 1.1, r * 1.1, 0]], 8), r * 0.2, 4), M.BRONZE))
    f.add(rod, turned([0, 0, 0], [1, 0, 0], [[r * 0.7, r * 0.5], [ram.rod, r * 0.5]], 10, 0), M.STEEL)
    for (const b of [barrel, rod]) {
      f.add(b, hoop([0, 0, -r * 0.55], [0, 0, 1], [[0, r * 0.42], [r * 1.1, r * 0.42], [r * 1.1, r * 1.02], [0, r * 1.02]], 10, 0), M.BRUSHED)
      f.add(b, bar([0, 0, -r * 1.15], [0, 0, r * 1.15], r * 0.4, r * 0.4, 8, 0), M.STEEL)
    }
    // Clevis ears on the parts the ram pushes between.
    for (const [bone, p] of [[ram.a, ram.pa], [ram.b, ram.pb]] as const) for (const s of [-1, 1]) {
      const d = Math.abs(p.y) < 0.01 ? 0.001 : p.y
      f.add(bone, plate(capsule(0, 0, r * 0.95, 0, -d * 0.8, r * 1.25, 3), r * 0.34, r * 0.1), M.GRAPHITE, at(p.x, p.y, p.z + r * 0.85 * s))
    }
  })

  // ---- legs ------------------------------------------------------------------------------------
  LEGS.forEach((spec, i) => {
    f.mirror = spec.side < 0
    const femur = legBone(i, FEMUR), tibia = legBone(i, TIBIA), tarsus = legBone(i, TARSUS), foot = legBone(i, FOOT), L = LEN
    // Femur: drum motor in a pierced yoke behind a domed shield.
    f.add(femur, turned([0, 0, -0.045], [0, 0, 1], [[0, 0.06], [0.01, 0.06], [0.01, 0.084], [0.03, 0.084], [0.03, 0.074], [0.07, 0.074], [0.07, 0.084], [0.09, 0.084], [0.09, 0.05], [0.102, 0.05]], 22), M.GRAPHITE)
    f.add(femur, hoop([0, 0, -0.011], [0, 0, 1], [[0, 0.07], [0.022, 0.07], [0.022, 0.079], [0, 0.079]], 22, 0.002), M.BRONZE)
    for (const s of [-1, 1]) f.add(femur, plate(capsule(0, 0, 0.07, L.femur, 0, 0.046), 0.013, 0.0035, [[0.115, 0, 0.026], [0.18, 0, 0.021], [0.232, 0, 0.0155]]), M.GRAPHITE, at(0, 0, 0.034 * s))
    for (const x of [0.085, 0.15, 0.208]) f.add(femur, bar([x, -0.032, -0.034], [x, -0.032, 0.034], 0.007, 0.007, 8), M.STEEL)
    axle(femur, L.femur, 0, 0.056, 0.032)
    const shield = spec.front ? 0.118 : 0.112
    f.add(femur, turned([0, 0, 0.058], [0, 0, 1], [[0, shield * 0.72], [0.004, shield], [0.016, shield], [0.03, shield * 0.86], [0.04, shield * 0.6], [0.043, shield * 0.56], [0.036, shield * 0.52], [0.036, shield * 0.34], [0.045, shield * 0.32], [0.05, shield * 0.2]], 30, 0.003), M.IVORY)
    f.add(femur, hoop([0, 0, 0.0655], [0, 0, 1], [[0, shield * 0.95], [0.011, shield * 0.95], [0.011, shield * 1.05], [0, shield * 1.05]], 30, 0.003), M.TERRA)
    f.add(femur, hoop([0, 0, 0.092], [0, 0, 1], [[0, shield * 0.38], [0.0045, shield * 0.38], [0.0045, shield * 0.47], [0, shield * 0.47]], 16, 0, 0.5, 3.1), M.LIGHT)
    f.add(femur, hoop([0, 0, 0.092], [0, 0, 1], [[0, shield * 0.38], [0.0045, shield * 0.38], [0.0045, shield * 0.47], [0, shield * 0.47]], 10, 0, 3.7, 5.8), M.SOOT)
    bolt(femur, [0, 0, 0.106], [0, 0, 1], 0.012, M.STEEL)
    for (let k = 0; k < 6; k++) { const q = k / 6 * TAU + 0.2; bolt(femur, [cos(q) * shield * 0.77, sin(q) * shield * 0.77, 0.091], [cos(q) * 0.5, sin(q) * 0.5, 0.85], 0.0062, M.BRONZE) }
    // Thigh leaf on the outside.
    f.add(femur, shell(8, 8, (u, v) => {
      const k = u * 2 - 1, w = lerp(0.085, 0.045, v) * (1 - 0.5 * smooth(0.7, 1, v))
      return [lerp(0.085, 0.335, v) + 0.03 * k * k * (1 - v), k * w, 0.07 - 0.024 * k * k + 0.014 * sin(v * PI)]
    }, { thick: 0.009, inside: [0.2, 0, 0], paint: (_u, v) => (spec.front && v > 0.14 && v < 0.27 ? M.TERRA : undefined) }), spec.front ? M.IVORY : M.IVORY_DEEP)
    bolt(femur, [0.25, 0, 0.083], [0, 0, 1], 0.008, M.BRONZE)

    // Tibia: tapered box spar, layered greaves in front, conduits down the back.
    f.add(tibia, tube([[0.02, 0, 0], [0.12, 0, 0], [0.45, 0, 0], [L.tibia - 0.05, 0, 0]], (t) => [lerp(0.033, 0.021, t), lerp(0.026, 0.017, t)], 8, 4.5, [0, 1, 0]), M.GRAPHITE)
    for (const s of [-1, 1]) {
      f.add(tibia, plate(capsule(0, 0, 0.041, 0.17, 0, 0.022), 0.009, 0.003, [[0.075, 0, 0.013], [0.115, 0, 0.01]]), M.BRUSHED, at(0, 0, 0.027 * s))
      f.add(tibia, plate(capsule(L.tibia - 0.16, 0, 0.018, L.tibia, 0, 0.031), 0.009, 0.003, [[L.tibia - 0.065, 0, 0.009]]), M.BRUSHED, at(0, 0, 0.024 * s))
    }
    greave(tibia, 0.055, 0.42, 0.066, 0.05, 1.75, M.IVORY, { taper: 0.5, lean: 0.22, depth: 0.95, nu: 9, nv: 7 })
    greave(tibia, 0.375, 0.655, 0.048, 0.036, 1.5, M.TERRA, { taper: 0.55, lean: 0.22, nu: 9 })
    greave(tibia, 0.6, 0.755, 0.036, 0.034, 1.35, M.IVORY_DEEP, { taper: 0.4, lean: 0.1, nu: 8, nv: 5 })
    for (const [x, r] of [[0.13, 0.07], [0.33, 0.06], [0.5, 0.05]] as const) bolt(tibia, [x, cos(0.95) * r, sin(0.95) * r], [0, cos(0.95), sin(0.95)], 0.0065, M.BRONZE)
    f.add(tibia, block(0.05, 0.0032, 0.0022, 0.001), M.LIGHT, at(0.22, cos(1.25) * 0.0755, sin(1.25) * 0.0735, 1.25 - PI / 2))
    clampBand(tibia, 0.46, 0.029)
    clampBand(tibia, 0.7, 0.024)
    axle(tibia, L.tibia, 0, 0.042, 0.026)
    f.add(tibia, turned([L.tibia, 0, 0.044], [L.tibia, 0, 1], [[0, 0.044], [0.008, 0.044], [0.018, 0.032], [0.022, 0.014]], 20), spec.front ? M.TERRA : M.IVORY)
    cable([node(femur, 0.05, 0.05, -0.05), node(femur, 0.24, 0.055, -0.05), node(tibia, 0.06, 0.03, -0.045), node(tibia, 0.3, -0.03, -0.022), node(tibia, 0.68, -0.026, -0.014)], 0.0075, M.RUBBER, 7)
    cable([node(femur, 0.07, 0.03, -0.055), node(femur, 0.25, 0.035, -0.062), node(tibia, 0.07, 0.014, -0.05), node(tibia, 0.32, -0.032, -0.006), node(tibia, 0.66, -0.029, 0)], 0.0055, i % 2 ? M.CABLE_TEAL : M.CABLE_RUST, 7)

    // Tarsus: wader's shank, a bright drawn tube with tendon rods and a slim shin guard.
    f.add(tarsus, turned([0, 0, 0], [1, 0, 0], [[-0.03, 0.014], [0.02, 0.026], [0.075, 0.026], [0.09, 0.0185], [0.44, 0.0175], [0.44, 0.023], [0.475, 0.023], [0.475, 0.0165], [L.tarsus - 0.12, 0.0165], [L.tarsus - 0.1, 0.027], [L.tarsus - 0.02, 0.027]], 14), M.BRUSHED)
    f.add(tarsus, plate(capsule(-0.085, -0.02, 0.017, 0.05, 0, 0.025), 0.03, 0.005), M.GRAPHITE)
    for (const s of [-1, 1]) f.add(tarsus, bar([0.05, -0.024, 0.013 * s], [L.tarsus - 0.09, -0.021, 0.013 * s], 0.0045, 0.0045, 6, 0), M.STEEL)
    for (const x of [0.16, 0.3, 0.6, 0.76]) f.add(tarsus, block(0.007, 0.015, 0.021, 0.003), M.BRONZE, at(x, -0.013, 0))
    const mended = i === 0
    if (!mended) greave(tarsus, 0.07, 0.38, 0.034, 0.027, 1.5, spec.front ? M.IVORY : M.TERRA, { taper: 0.6, nu: 7, nv: 6, thick: 0.006 })
    greave(tarsus, 0.72, 0.95, 0.027, 0.036, 1.7, M.TERRA_DEEP, { taper: 0.2, nu: 7, nv: 4, thick: 0.007 })
    if (mended) {
      // Field repair: someone splinted this cracked shank with ash wood and waxed cord.
      for (const [q, len] of [[0.35, 0.34], [1.9, 0.3], [-1.1, 0.27]] as const) {
        f.add(tarsus, tube(curve([[0.075, cos(q) * 0.031, sin(q) * 0.031], [0.2, cos(q) * 0.029, sin(q) * 0.033], [0.075 + len, cos(q) * 0.028, sin(q) * 0.028]], 6), (t) => [0.0085 - 0.002 * Math.abs(t - 0.5), 0.0135], 7, 2.6, [0, cos(q), sin(q)]), M.WOOD)
      }
      for (const [x, n, tone] of [[0.115, 5, M.HEMP], [0.215, 4, M.MADDER], [0.335, 5, M.HEMP]] as const) {
        f.add(tarsus, coil([x - 0.018, 0, 0], [x + 0.018, 0, 0], 0.0425, n, 0.0046, 5, 12), tone)
        f.add(tarsus, coil([x + 0.016, 0, 0], [x - 0.012, 0, 0], 0.0455, 1.5, 0.0042, 5, 12), tone)
      }
      f.add(tarsus, tube(curve([[0.215, 0.02, 0.043], [0.26, 0.012, 0.058], [0.3, 0.02, 0.055], [0.335, 0.008, 0.06]], 8), 0.0035, 5), M.MADDER)
    }

    // Foot: four long toes that spread the load over silt.
    f.add(foot, turned([0, -0.06, 0], [0, 1, 0], [[0, 0.046], [0.02, 0.05], [0.045, 0.034], [0.075, 0.03], [0.085, 0.018]], 16), M.GRAPHITE)
    axle(foot, 0, 0, 0.034, 0.021)
    for (const [q, len] of [[-0.62, 0.21], [0, 0.25], [0.62, 0.21], [PI, 0.13]] as const) {
      const c = cos(q), s = sin(q), p = (d: number, y: number): V3 => [c * d, y, -s * d]
      f.add(foot, tube(curve([p(0.02, -0.03), p(len * 0.35, -0.035), p(len * 0.7, -0.068), p(len, 0.008 - ANKLE_HEIGHT)], 8), (t) => [lerp(0.016, 0.009, t), lerp(0.02, 0.014, t)], 8, 2.6, [0, 1, 0]), M.BRUSHED)
      f.add(foot, tube([p(len * 0.5, -0.04), p(len * 0.68, -0.056), p(len * 0.88, -0.078)], (t) => [0.011, lerp(0.022, 0.016, t)], 8, 3, [0, 1, 0]), M.TERRA_DEEP)
    }
  })
  f.mirror = false

  // ---- boom ------------------------------------------------------------------------------------
  const turret = B.turret, hum = B.humerus, rad = B.radius, neck = B.neck, head = B.head
  f.add(turret, plate(gear(0.094, 30, 0.009), 0.018, 0.002), M.BRONZE, at(0, -0.048, 0, PI / 2))
  f.add(turret, turned([0, -0.04, 0], [0, 1, 0], [[0, 0.078], [0.016, 0.078], [0.024, 0.06], [0.03, 0.06]], 22), M.GRAPHITE)
  for (const s of [-1, 1]) {
    f.add(turret, plate(round([[-0.07, -0.035], [0.075, -0.035], [0.17, -0.055], [0.175, -0.015], [0.055, 0.035], [0.025, 0.055], [-0.03, 0.055], [-0.062, 0.02]], 0.022, 4), 0.012, 0.0035, [[0.078, -0.013, 0.014]]), M.GRAPHITE, at(0, 0, 0.066 * s))
    f.add(turret, turned([0, 0, 0.073 * s], [0, 0, s], [[0, 0.05], [0.008, 0.05], [0.016, 0.038], [0.019, 0.016]], 22), M.IVORY)
    bolt(turret, [0, 0, 0.09 * s], [0, 0, s], 0.009, M.STEEL)
    f.add(hum, plate(capsule(0, 0, 0.056, LEN.humerus, 0, 0.041), 0.011, 0.0035, [[0.1, 0, 0.03], [0.18, 0, 0.026], [0.25, 0, 0.023], [0.44, 0, 0.022], [0.51, 0, 0.02], [0.57, 0, 0.0155]]), M.GRAPHITE, at(0, 0, 0.041 * s))
    for (const x of [0.065, 0.215, 0.475, 0.59]) bolt(hum, [x, 0.03 * (x < 0.4 ? 1 : 0.8), 0.046 * s], [0, 0, s], 0.006)
  }
  axle(turret, 0, 0, 0.06, 0.03)
  for (const x of [0.14, 0.345, 0.54]) f.add(hum, bar([x, 0, -0.041], [x, 0, 0.041], 0.01, 0.01, 10), M.STEEL)
  greave(hum, 0.13, 0.385, 0.078, 0.068, 1.45, M.IVORY, { taper: 0.25, nu: 9 })
  greave(hum, 0.34, 0.575, 0.068, 0.058, 1.4, M.IVORY_DEEP, { taper: 0.5, nu: 9 })
  greave(hum, 0.375, 0.58, 0.056, 0.05, 0.95, M.TERRA, { taper: 0.5, lean: PI, nu: 7 })
  for (const s of [-1, 1]) for (const x of [0.2, 0.42]) bolt(hum, [x, 0.052, 0.046 * s], [0, 0.72, 0.7 * s], 0.0058, M.BRONZE)
  axle(hum, LEN.humerus, 0, 0.056, 0.027)
  for (const s of [-1, 1]) f.add(hum, turned([LEN.humerus, 0, 0.058 * s], [LEN.humerus, 0, s], [[0, 0.044], [0.007, 0.044], [0.016, 0.031], [0.019, 0.012]], 20), M.TERRA)

  // Forearm: tapered spar, trussed below by a wire over a king post, scaled above.
  f.add(rad, tube([[-0.13, 0.012, 0], [-0.03, 0.004, 0], [0.1, 0, 0], [0.6, 0, 0], [LEN.radius, 0, 0]], (t) => [lerp(0.03, 0.0165, t), lerp(0.024, 0.014, t)], 8, 4.5, [0, 1, 0]), M.GRAPHITE)
  for (const s of [-1, 1]) {
    f.add(rad, plate(capsule(0, 0, 0.036, 0.19, 0, 0.019), 0.008, 0.0025, [[0.075, 0, 0.012], [0.115, 0, 0.0095]]), M.BRUSHED, at(0, 0, 0.026 * s))
    f.add(rad, plate(capsule(LEN.radius - 0.15, 0, 0.015, LEN.radius, 0, 0.026), 0.008, 0.0025, [[LEN.radius - 0.06, 0, 0.0075]]), M.BRUSHED, at(0, 0, 0.021 * s))
    f.add(rad, tube([[0.16, -0.022, 0.011 * s], [0.5, -0.086, 0.014 * s]], 0.0034, 5), M.STEEL)
    f.add(rad, tube([[0.5, -0.086, 0.014 * s], [LEN.radius - 0.1, -0.017, 0.009 * s]], 0.0034, 5), M.STEEL)
  }
  f.add(rad, tube([[0.5, 0, 0], [0.5, -0.088, 0]], (t) => [lerp(0.018, 0.009, t), lerp(0.012, 0.018, t)], 8, 4, [1, 0, 0]), M.BRONZE)
  greave(rad, 0.1, 0.4, 0.063, 0.057, 1.95, M.IVORY, { taper: 0.45, nu: 9 })
  greave(rad, 0.34, 0.62, 0.056, 0.05, 1.9, M.IVORY_DEEP, { taper: 0.45, nu: 9 })
  greave(rad, 0.57, 0.82, 0.049, 0.043, 1.85, M.TERRA, { taper: 0.45, nu: 8 })
  greave(rad, 0.775, 0.99, 0.042, 0.036, 1.8, M.IVORY, { taper: 0.5, nu: 8, nv: 6 })
  for (const [x, r] of [[0.18, 0.0665], [0.42, 0.06], [0.64, 0.053], [0.84, 0.046]] as const) for (const s of [-1, 1]) bolt(rad, [x, cos(1.2) * r, sin(1.2) * r * s], [0, cos(1.2), sin(1.2) * s], 0.0058, M.BRONZE)
  for (const [x, r] of [[1.03, 0.0215], [1.1, 0.02]] as const) clampBand(rad, x, r, 0.012)
  axle(rad, LEN.radius, 0, 0.038, 0.02)

  f.add(neck, tube([[-0.03, 0.012, 0], [0.03, 0, 0], [0.3, 0, 0], [LEN.neck, 0, 0]], (t) => [lerp(0.021, 0.0135, t), lerp(0.017, 0.0115, t)], 8, 4.5, [0, 1, 0]), M.GRAPHITE)
  for (const s of [-1, 1]) f.add(neck, plate(capsule(0, 0, 0.026, 0.12, 0, 0.0135), 0.007, 0.002, [[0.055, 0, 0.0085]]), M.BRUSHED, at(0, 0, 0.02 * s))
  greave(neck, 0.07, 0.29, 0.043, 0.038, 1.85, M.IVORY, { taper: 0.5, nu: 8, nv: 6, thick: 0.006 })
  greave(neck, 0.25, 0.44, 0.037, 0.033, 1.8, M.IVORY, { taper: 0.5, nu: 8, nv: 6, thick: 0.006 })
  greave(neck, 0.4, 0.56, 0.032, 0.029, 1.75, M.IVORY_DEEP, { taper: 0.5, nu: 7, nv: 5, thick: 0.006 })
  // Throat guard over the cable run, the side a visitor sees when the head comes up.
  greave(neck, 0.1, 0.33, 0.054, 0.049, 0.95, M.IVORY, { taper: 0.4, lean: PI, nu: 7, thick: 0.006 })
  greave(neck, 0.3, 0.5, 0.049, 0.044, 0.9, M.TERRA, { taper: 0.5, lean: PI, nu: 7, nv: 4, thick: 0.006 })
  for (const x of [0.47, 0.5, 0.53]) f.add(neck, hoop([x, 0, 0], [1, 0, 0], [[0, 0.012], [0.008, 0.012], [0.008, 0.019], [0, 0.019]], 12, 0.0015), M.BRONZE)
  axle(neck, LEN.neck, 0, 0.032, 0.0165)

  // ---- head: a narrow sensor housing, two swept moisture vanes and the tine clamp ---------------
  f.stretch = new Matrix4().makeScale(1, 1.3, 1.4)
  f.add(head, tube([[-0.035, 0, 0], [0.02, 0.004, 0], [0.12, 0.004, 0], [0.24, 0, 0], [0.335, 0, 0]], (t) => [lerp(0.03, 0.017, smooth(0.25, 1, t)), lerp(0.021, 0.014, t)], 8, 4, [0, 1, 0]), M.SOOT)
  for (const s of [-1, 1]) {
    f.add(head, shell(7, 12, (u, v) => {
      const k = u * 2 - 1, x = lerp(-0.055, 0.305, v), tall = lerp(0.047, 0.0155, smooth(0.12, 1, v)) * (1 - 0.45 * smooth(0.14, 0, v))
      return [x + k * 0.018 * (1 - v), 0.006 + k * tall + 0.006 * (1 - v), (lerp(0.036, 0.019, smooth(0.1, 1, v)) - 0.013 * k * k - 0.006 * smooth(0.12, 0, v)) * s]
    }, { thick: 0.006, inside: [0.1, 0, 0], paint: (_u, v) => (v > 0.66 && v < 0.75 ? M.TERRA : undefined) }), M.IVORY)
    // Status slits follow the cheek line.
    f.add(head, block(0.046, 0.0034, 0.0025, 0.001), M.LIGHT, at(0.085, 0.017, 0.0362 * s, 0, 0.085 * s, -0.075))
    f.add(head, block(0.016, 0.0024, 0.0025, 0.0008), M.LIGHT, at(0.055, 0.004, 0.0385 * s, 0, 0.06 * s, -0.075))
    bolt(head, [0.005, 0.006, 0.0345 * s], [0, 0, s], 0.0055, M.BRONZE)
    bolt(head, [0.2, -0.001, 0.0265 * s], [0, 0, s], 0.0042, M.BRONZE)
    // Vanes trail from the nape.
    f.add(head, tube(curve([[0.05, 0.05, 0.012 * s], [-0.05, 0.072, 0.018 * s], [-0.17, 0.082, 0.026 * s], [-0.27, 0.07, 0.032 * s]], 10), (t) => [lerp(0.0036, 0.002, t), 0.0165 * (1 - t * 0.8) * (0.55 + 0.45 * smooth(0, 0.3, t))], 6, 2.2, [0, 0.9, 0.4 * s]), s > 0 ? M.TERRA : M.TERRA_DEEP)
    f.add(head, tube(curve([[0.03, 0.045, 0.02 * s], [-0.06, 0.05, 0.032 * s], [-0.15, 0.042, 0.04 * s]], 7), (t) => [0.0026, 0.011 * (1 - t * 0.75)], 6, 2.2, [0, 0.8, 0.6 * s]), M.BRUSHED)
  }
  f.add(head, shell(7, 8, (u, v) => {
    const k = u * 2 - 1
    return [lerp(-0.04, 0.2, v) + 0.015 * k * k, lerp(0.056, 0.034, v) - 0.014 * k * k + 0.008 * sin(v * PI), k * lerp(0.026, 0.01, v)]
  }, { thick: 0.006, inside: [0.08, -0.05, 0] }), M.TERRA)
  f.stretch = undefined
  f.add(head, block(0.022, 0.034, 0.019, 0.005), M.GRAPHITE, at(0.325, 0, 0))
  clampBand(head, 0.285, 0.024, 0.012)

  // Tines: split in the boom's own plane, so the fork reads in profile.
  for (const [bone, s] of [[B.tineA, 1], [B.tineB, -1]] as const) {
    const path = curve([[-0.012, 0, 0], [0.06, 0.004 * s, 0], [0.22, 0.016 * s, 0], [0.42, 0.014 * s, 0], [LEN.tine, -0.012 * s, 0]], 16)
    f.add(bone, tube(path, (t) => [lerp(0.0095, 0.0026, t ** 0.8), lerp(0.0075, 0.0024, t)], 8, 2, [0, 1, 0]), M.STEEL)
    f.add(bone, bar([0, 0, -0.019], [0, 0, 0.019], 0.0085, 0.0085, 10, 0.002), M.BRONZE)
    f.add(bone, turned([0.02, 0, 0], [1, 0.02 * s, 0], [[0, 0.013], [0.045, 0.012], [0.055, 0.009]], 10, 0.002), M.GRAPHITE)
    for (const x of [0.3, 0.345, 0.39]) f.add(bone, tube(curve([[x, 0.014 * s, 0], [x - 0.016, 0.026 * s, 0], [x - 0.034, 0.029 * s, 0]], 4), (t) => [lerp(0.003, 0.001, t), lerp(0.004, 0.0015, t)], 5), M.STEEL)
    f.add(bone, hoop([LEN.tine - 0.075, 0.003 * s, -0.0035], [LEN.tine - 0.075, 0.003 * s, 1], [[0, 0.005], [0.007, 0.005], [0.007, 0.0092], [0, 0.0092]], 10, 0.001), M.BRONZE)
  }

  // Cable bundle down the boom, slack across every elbow.
  for (const [k, tone, r] of [[0, M.RUBBER, 0.0085], [1, M.CABLE_TEAL, 0.006], [2, M.CABLE_RUST, 0.006]] as const) {
    const z = (k - 1) * 0.017, y = k === 0 ? 0 : 0.006
    cable([
      node(body, 0.37, 1.67, 0.1 * (k - 1) + 0.02), node(turret, -0.1, -0.02, z * 2), node(hum, 0.05, 0.085 - k * 0.006, z), node(hum, 0.22, 0.02 + y, z), node(hum, 0.5, 0.01 + y, z),
      node(hum, LEN.humerus + 0.055 + k * 0.007, 0.03, z), node(rad, 0.06, -0.055 - k * 0.006, z), node(rad, 0.3, -0.036 - y, z), node(rad, 0.7, -0.03 - y, z * 0.7), node(rad, LEN.radius - 0.12, -0.03 - y, z * 0.6),
      node(neck, 0.06, -0.043 - y, z * 0.6), node(neck, 0.28, -0.026 - y, z * 0.5), node(neck, LEN.neck - 0.08, -0.03 - y, z * 0.5), node(head, 0.03, -0.045, z * 0.4), node(head, 0.11, -0.018, 0),
    ], r, tone, 5, 5)
  }
  for (const x of [0.33, 0.62, 0.86]) f.add(rad, hoop([x, -0.034, 0], [x + 1, -0.034, 0], [[0, 0.02], [0.01, 0.02], [0.01, 0.0265], [0, 0.0265]], 12, 0.0015), M.BRONZE)

  // Twin copper thread: spool, dancer, crown, every joint, tine eyelets.
  for (const s of [-1, 1]) {
    const z = 0.004 * s, run = [
      node(body, -0.845, 1.907, z * 6), node(B.dancer, -0.165, 0.158, z), node(body, 0, 1.915, z), node(turret, 0, 0.034, z), node(hum, LEN.humerus + 0.004, 0.033, z),
      node(rad, LEN.radius, 0.027, z), node(neck, LEN.neck, 0.0225, z), node(head, 0.3, 0.019, z), node(s > 0 ? B.tineA : B.tineB, LEN.tine - 0.075, 0.003 * s, 0),
    ]
    for (let i = 0; i < run.length - 1; i++) wire(run[i]!, run[i + 1]!, 0.0028, M.THREAD)
  }
  for (const [bone, x] of [[hum, 0.33], [rad, 0.42], [rad, 0.8], [neck, 0.32]] as const) f.add(bone, hoop([x, bone === hum ? 0.083 : 0.056, 0], [x + 1, bone === hum ? 0.083 : 0.056, 0], [[0, 0.006], [0.006, 0.006], [0.006, 0.01], [0, 0.01]], 10, 0), M.BRONZE)

  // ---- cut reeds, carried on the far flank like a tail --------------------------------------------
  const from: V3 = [-0.46, 1.06, -0.42], to: V3 = [-1.17, 2.02, -0.4]
  for (let i = 0; i < 30; i++) {
    const q = i * 2.4, r = 0.056 * Math.sqrt((i + 0.5) / 30), ox = cos(q) * r, oz = sin(q) * r, fan = 1 + 2.1 * random(), over = random() * 0.3 - 0.06
    const tip: V3 = [lerp(from[0], to[0], 1 + over) + ox * fan, lerp(from[1], to[1], 1 + over) + ox * 0.6, to[2] + oz * fan]
    const start: V3 = [from[0] + ox * 0.9 + random() * 0.03, from[1] + ox * 0.5 - random() * 0.05, from[2] + oz]
    const mid: V3 = [(from[0] + to[0]) / 2 + ox, (from[1] + to[1]) / 2 + ox * 0.6, from[2] + oz]
    const path = curve([start, mid, tip], 7)
    f.add(body, tube(path, (t) => [lerp(0.0068, 0.0026, t), lerp(0.0068, 0.0026, t)], 5), i % 3 ? M.REED : M.REED_GREEN)
    if (i % 5 === 0) {
      const a = path[5]!, b = path[7]!, d = Math.hypot(b[0] - a[0], b[1] - a[1], b[2] - a[2]) || 1, n: V3 = [(b[0] - a[0]) / d, (b[1] - a[1]) / d, (b[2] - a[2]) / d]
      f.add(body, turned(tip, [tip[0] + n[0], tip[1] + n[1], tip[2] + n[2]], [[-0.12, 0.003], [-0.112, 0.0125], [-0.03, 0.0135], [-0.018, 0.004], [0.03, 0.0015]], 8, 0), M.REED_HEAD)
    }
  }
  for (const [t, tone] of [[0.2, M.HEMP], [0.52, M.INDIGO], [0.8, M.HEMP]] as const) {
    const p = (k: number): V3 => [lerp(from[0], to[0], t + k), lerp(from[1], to[1], t + k), lerp(from[2], to[2], t + k)]
    f.add(body, coil(p(-0.018), p(0.018), 0.066, 5, 0.0058, 5, 12), tone)
  }
  for (const t of [0.27, 0.6]) {
    const x = lerp(from[0], to[0], t), y = lerp(from[1], to[1], t)
    f.add(body, hoop([x, y, -0.415], [x - 0.6, y + 0.8, -0.415], [[0, 0.064], [0.014, 0.064], [0.014, 0.072], [0, 0.072]], 18, 0.002), M.BRUSHED)
    f.add(body, bar([x + 0.01, y, -0.285], [x, y, -0.355], 0.012, 0.012, 8), M.GRAPHITE)
  }

  // ---- the Seekers' thanks: cord, a bead and a glazed token bearing their mark -------------------
  const sit = onArch(0.345)
  f.add(body, coil([sit.x - 0.026, sit.y + 0.008, 0.166], [sit.x + 0.026, sit.y - 0.006, 0.166], 0.034, 7, 0.0052, 5, 10), M.MADDER)
  f.add(body, coil([sit.x + 0.02, sit.y - 0.004, 0.166], [sit.x + 0.04, sit.y - 0.009, 0.166], 0.034, 2.5, 0.0052, 5, 10), M.INDIGO)
  f.add(body, tube(curve([[sit.x, sit.y - 0.03, 0.18], [CHARM.x, CHARM.y + 0.03, CHARM.z + 0.01], [CHARM.x, CHARM.y, CHARM.z]], 6), 0.0038, 5), M.HEMP)
  const charm = B.charm, tail = B.tail
  f.add(charm, tube([[0, 0.004, 0], [0, -0.05, 0]], 0.0038, 5), M.HEMP)
  f.add(charm, turned([0, -0.026, 0], [0, -1, 0], [[0, 0.006], [0.006, 0.0135], [0.02, 0.0135], [0.026, 0.006]], 10), M.BONE)
  f.add(charm, turned([0, -0.099, -0.006], [0, -0.099, 1], [[0, 0.046], [0.003, 0.05], [0.009, 0.05], [0.012, 0.046]], 24, 0.001), M.TERRA_DEEP)
  for (const s of [-1, 1]) {
    // Husk and bloom: a broken ring around a seed, over signal strokes.
    const face = at(0, -0.099, 0.0065 * s)
    for (const [a, b] of [[0.4, 2.5], [3.78, 5.88]] as const) f.add(charm, hoop([0, -0.099, 0.0045 * s], [0, -0.099, s], [[0, 0.033], [0.003, 0.033], [0.003, 0.0385], [0, 0.0385]], 9, 0, a + PI / 2 - 1.45, b + PI / 2 - 1.45), M.CHALK)
    f.add(charm, plate([[0, -0.016], [0.0075, 0.003], [0, 0.022], [-0.0075, 0.003]], 0.003, 0.001), M.CHALK, face)
    for (const k of [-1, 1]) f.add(charm, plate(capsule(0.003 * k, -0.021, 0.0025, 0.018 * k, 0.001, 0.0018, 3), 0.003, 0.001), M.CHALK, face)
  }
  for (const [x, len, tone, w] of [[-0.014, 0.17, M.MADDER, 0.014], [0.013, 0.135, M.INDIGO, 0.012]] as const) {
    f.weld(tube(Array.from({ length: 9 }, (_, i): V3 => {
      const q = f.locate(charm, x * (1 + i * 0.07), -0.145 - len * i / 8, 0.004 * sin(i * 1.1 + x * 90))
      return q
    }), (t) => [0.0022, w * (1 - 0.15 * t)], 6, 3, [0.02, 0, 1]), tone, (_x, y) => {
      const d = f.locate(charm, 0, -0.145, 0)[1] - y
      return [charm, tail, smooth(0, 0.06, d)]
    })
    f.add(tail, turned([x * 1.6, 0.004 - len, 0], [x * 1.6, -1, 0], [[0, 0.003], [0.004, 0.006], [0.014, 0.0045], [0.018, 0.001]], 7, 0), M.BRONZE)
  }
  // Three descending signal strokes, chalked by hand on the near hip.
  for (const [x, y, l] of [[-0.016, 0.006, 0.03], [0, 0, 0.042], [0.016, 0.008, 0.026]] as const) {
    f.add(legBone(0, FEMUR), plate(capsule(0, l / 2, 0.0036, 0, -l / 2, 0.0022, 3), 0.002, 0.0006), M.CHALK, at(0.172 + x * 0.7, y + x, 0.0868 - Math.abs(x) * 0.08, 0, 0, 0.9))
  }

  // ---- the mat under repair ----------------------------------------------------------------------
  const mat = B.mat
  const stalk = (x: number, z0: number, z1: number, y: number, r: number, bow: number, tone: Surface): void => {
    f.add(mat, tube(Array.from({ length: 6 }, (_, i): V3 => {
      const t = i / 5
      return [x + bow * sin(t * PI) + (random() - 0.5) * 0.004, y + 0.003 * sin(t * 9 + x * 40), lerp(z0, z1, t)]
    }), (t) => [r * (1 - 0.3 * t), r * (1.15 - 0.35 * t)], 5), tone)
  }
  // Two courses of thin stems, butts alternating, so the edge stays ragged and the weave stays dense.
  for (let i = 0; i < 50; i++) {
    const flip = i % 2 ? 1 : -1, x = 0.046 + i * 0.0124 + (random() - 0.5) * 0.004
    stalk(x, -(0.47 + random() * 0.13) * flip, (0.42 + random() * 0.15) * flip, i % 2 ? 0.016 : 0.007, 0.0062 + random() * 0.0022, (random() - 0.5) * 0.018, random() < 0.3 ? M.REED_GREEN : M.REED)
  }
  for (let i = 0; i < 7; i++) stalk(-0.03 - i * 0.017 - random() * 0.01, -0.4 - random() * 0.2, 0.34 + random() * 0.24, 0.007 + random() * 0.006, 0.0066, (random() - 0.5) * 0.09, i % 3 ? M.REED_GREEN : M.REED)
  for (let j = 0; j < 7; j++) for (const turn of [0, 1]) {
    // Twined pairs of copper: one strand over while its partner goes under, like a basket.
    const z = -0.39 + j * 0.13, open = j % 2 ? -0.02 : -0.09, path: V3[] = []
    for (let i = 0; i <= 34; i++) {
      const q = (i / 2 + turn) * PI, x = open + i / 34 * (0.66 - open)
      path.push([x, 0.0115 + cos(q) * 0.0155, z + sin(q) * 0.006])
    }
    f.add(mat, tube(path, 0.0036, 4), M.TWINE)
  }
  for (const s of [-1, 1]) {
    f.add(mat, bar([0.66, -0.58, 0.44 * s], [0.68, 0.17 + 0.05 * s, 0.45 * s], 0.012, 0.0155, 7, 0.004), M.WOOD)
    f.add(mat, coil([0.667, 0.02, 0.445 * s], [0.668, 0.05, 0.446 * s], 0.019, 4, 0.0045), M.HEMP)
  }

  return f.build()
}
