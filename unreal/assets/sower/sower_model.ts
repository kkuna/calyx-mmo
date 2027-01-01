/**
 * The Sower, modelled from nothing but the Reedbinder's forge kit. Metres, standing at rest: +X forward, +Y up, +Z its right.
 *
 * A skittish meadow machine. An arched keel carries a slim ribbed chest and a seed drum inside a cage of ribs. Four legs end
 * in bowed leaf springs. A moldboard plow is worn like a collar, and a fan of copper reeds trails behind to cover the seed.
 * While the plow is on, its weight holds a guard shut over the fuel cartridge below the drum.
 */
import * as THREE from 'three'
import { at, bar, block, capsule, clamp, coil, curve, Forge, gear, hoop, lerp, makeRandom, plate, round, shell, smooth, tube, turned } from '../../../apps/client/src/entities/reedbinder/forge'
import type { Solid, Surface, V2, V3 } from '../../../apps/client/src/entities/reedbinder/forge'
import * as M from '../../../apps/client/src/entities/reedbinder/materials'

const { sin, cos, PI, hypot } = Math, TAU = PI * 2
const tone = (hex: number, metal: number, rough: number, more: Partial<Surface> = {}): Surface => ({ color: new THREE.Color(hex), metal, rough, glow: 0, coat: 0, patina: 0, ...more })
const CREAM = tone(0xe2d4b2, 0, 0.5, { coat: 1 }), CREAM_OLD = tone(0xcdb98f, 0, 0.55, { coat: 1 })
const SAGE = tone(0x6f8a62, 0, 0.46, { coat: 1 }), SAGE_DEEP = tone(0x465f45, 0, 0.5, { coat: 1 })
const GOLD = tone(0xdc9a2c, 0, 0.42, { coat: 1 }), BRASS = tone(0xc8963e, 1, 0.32, { patina: 0.08 })
const LEAF = tone(0x4a555c, 0.9, 0.36), BLADE = tone(0x9a9d98, 1, 0.3), COPPER = tone(0xcf7d48, 0.8, 0.34, { patina: 0.3 }), COPPER_BRIGHT = tone(0xe0935c, 0.75, 0.32, { patina: 0.12 })
const AMBER = tone(0xffa22e, 0, 0.3, { glow: 2 }), HOT = tone(0xff4a10, 0, 0.35, { glow: 1.9 }), RED = tone(0xa5331d, 0, 0.44, { coat: 1 })
const CHAR = tone(0x17130f, 0.1, 0.9), EMBER = tone(0xff5a14, 0, 0.6, { glow: 0.7 }), SEED = tone(0xe3b048, 0, 0.5), TWINE = tone(0xb59a63, 0, 0.94)

// ------------------------------------------------------------------ joints. SowerMotion.h holds the same numbers in cm.
export const UPPER_F = 0.31, UPPER_R = 0.33, SHANK_F = 0.4, SHANK_R = 0.47, SPRING = 0.45, ANKLE = 0.075
export const PIVOT = {
  Body: [0, 1.18, 0], Drum: [-0.42, 1.13, 0], Neck1: [0.55, 1.33, 0], Neck2: [0.735, 1.66, 0], Head: [0.89, 1.94, 0],
  EarL: [0.875, 2.01, -0.05], EarR: [0.875, 2.01, 0.05], Plow: [0.46, 1.04, 0], Guard: [-0.36, 0.635, 0], Fuel: [-0.58, 0.7, 0], Spent: [-0.58, 0.7, 0],
  Boom: [-0.84, 1.15, 0], CombL: [-1.23, 0.74, -0.14], CombM: [-1.23, 0.74, 0], CombR: [-1.23, 0.74, 0.14],
} as const satisfies Record<string, V3>
export const SHOULDER: V3 = [0.38, 1.02, 0.25], HIP: V3 = [-0.58, 1.02, 0.31]
/** Where the hooves stand at rest, straight under the joints that carry them or a little behind. */
export const FOOT_F = 0.4, FOOT_R = -0.64
export const DRUM_R = 0.34

const LEGS = ['FL', 'FR', 'RL', 'RR'] as const
/** Parts shared by both sides are modelled once, on the left. */
export const NAMES = [...Object.keys(PIVOT), ...LEGS.flatMap((l) => [`Upper${l}`, `Shank${l}`, `Spring${l}`, `Hoof${l}`])]
const id = (name: string): number => { const i = NAMES.indexOf(name); if (i < 0) throw new Error(name); return i }

/** Frame whose -Y runs from a to b in the plane of the leg. */
const strut = (a: V3, b: V3): THREE.Matrix4 => {
  const y = new THREE.Vector3(a[0] - b[0], a[1] - b[1], a[2] - b[2]).normalize(), x = new THREE.Vector3(0, 0, -1).cross(y).multiplyScalar(-1).normalize()
  x.crossVectors(y, new THREE.Vector3(0, 0, 1)).normalize()
  return new THREE.Matrix4().makeBasis(x, y, new THREE.Vector3().crossVectors(x, y)).setPosition(...a)
}
/** The bent joint between two lengths, on the forward (+1) or backward (-1) side. */
const bend = (a: V3, c: V3, l0: number, l1: number, way: number): V3 => {
  const dx = c[0] - a[0], dy = c[1] - a[1], d = hypot(dx, dy), k = (l0 * l0 - l1 * l1 + d * d) / (2 * d), h = Math.sqrt(Math.max(0, l0 * l0 - k * k)) * way
  return [a[0] + dx / d * k - dy / d * h, a[1] + dy / d * k + dx / d * h, a[2]]
}
export function restPose(): THREE.Matrix4[] {
  const out: THREE.Matrix4[] = Object.values(PIVOT).map((p) => new THREE.Matrix4().makeTranslation(...p))
  for (const leg of LEGS) {
    const front = leg[0] === 'F', s = leg[1] === 'L' ? -1 : 1, top: V3 = front ? [SHOULDER[0], SHOULDER[1], s * SHOULDER[2]] : [HIP[0], HIP[1], s * HIP[2]]
    const ankle: V3 = [front ? FOOT_F : FOOT_R, ANKLE, top[2]], lean = front ? 0.02 : -0.16, hock: V3 = [ankle[0] + lean, ankle[1] + Math.sqrt(SPRING ** 2 - lean ** 2), top[2]]
    const knee = bend(top, hock, front ? UPPER_F : UPPER_R, front ? SHANK_F : SHANK_R, front ? -1 : 1)
    out.push(strut(top, knee), strut(knee, hock), strut(hock, ankle), new THREE.Matrix4().makeTranslation(...ankle))
  }
  return out
}

/** Streaks or bands a tube ring by ring. */
const rings = (part: Solid, sides: number, pick: (ring: number) => Surface | undefined): Solid => { part.s = Array.from({ length: part.t.length / 3 }, (_, k) => pick(Math.floor(k / (sides * 2)))); return part }

export function buildSower(): ReturnType<Forge['build']> {
  const f = new Forge(restPose()), random = makeRandom(0x50e5)
  /** Everything but the legs is drawn where it stands. */
  const put = (name: keyof typeof PIVOT, part: Solid, surface: Surface, place?: THREE.Matrix4): void => {
    const p = PIVOT[name], home = new THREE.Matrix4().makeTranslation(-p[0], -p[1], -p[2])
    f.add(id(name), part, surface, place ? home.multiply(place) : home)
  }
  const studs = (r: number, h = 0.5): V2[] => [[-0.002, r * 1.45], [r * 0.35, r * 1.35], [r * 0.45, r], [r * (0.5 + h), r * 0.8]]
  const bolt = (name: keyof typeof PIVOT, p: V3, n: V3, r = 0.009, surface: Surface = BRASS): void => f.detail(() => put(name, turned(p, [p[0] + n[0], p[1] + n[1], p[2] + n[2]], studs(r), 6, 0), surface))
  const legBolt = (bone: number, p: V3, n: V3, r = 0.008, surface: Surface = BRASS): void => f.detail(() => f.add(bone, turned(p, [p[0] + n[0], p[1] + n[1], p[2] + n[2]], studs(r), 6, 0), surface))

  // ---- chest: a dark core inside overlapping cream ribs -------------------------------------------------------------
  // The centre line of the chest from throat (0) to waist (1): x, y, half height, half width.
  const line = (t: number): [number, number, number, number] => [lerp(0.57, -0.1, t), 1.2 + 0.05 * sin(t * PI * 0.9) - 0.03 * t, lerp(0.115, 0.1, t) + 0.085 * sin(Math.min(1, t * 1.15) * PI) ** 0.8, lerp(0.1, 0.085, t) + 0.105 * sin(Math.min(1, t * 1.1) * PI) ** 0.8]
  put('Body', tube(Array.from({ length: 13 }, (_, i): V3 => { const [x, y] = line(i / 12); return [x, y, 0] }), (t) => { const [, , h, w] = line(t); return [w - 0.022, h - 0.022] }, 14, 2.2, [0, 0, 1]), M.SOOT)
  const BANDS = [[0.0, 0.27, CREAM], [0.235, 0.5, CREAM], [0.465, 0.73, CREAM_OLD], [0.695, 0.97, CREAM]] as const
  BANDS.forEach(([t0, t1, base], k) => {
    for (const s of [-1, 1]) put('Body', shell(10, 5, (u, v) => {
      const t = lerp(t0, t1, v) + 0.035 * sin(u * PI), [x, y, h, w] = line(t), q = lerp(0.2, 2.25 - 0.18 * k, u), flare = 0.004 + 0.016 * v
      return [x, y + cos(q) * (h + flare), s * sin(q) * (w + flare)]
    }, { thick: 0.011, inside: [line((t0 + t1) / 2)[0], 1.2, 0], paint: (u, v) => (v > 0.82 && u < 0.8 ? (k === 1 ? GOLD : SAGE) : k === 2 && s > 0 && u > 0.35 && u < 0.62 ? M.TERRA : undefined) }), base)
    for (const s of [-1, 1]) for (const q of [0.5, 1.2, 1.85]) { const [x, y, h, w] = line(lerp(t0, t1, 0.72)); bolt('Body', [x, y + cos(q) * (h + 0.016), s * sin(q) * (w + 0.016)], [0, cos(q), s * sin(q)], 0.0075) }
  })
  // Seed windows low on each flank: the hopper that feeds the drum.
  for (const s of [-1, 1]) {
    const path = curve([[0.3, 1.075, s * 0.12], [0.1, 1.06, s * 0.13], [-0.06, 1.05, s * 0.11], [-0.16, 1.02, s * 0.09]], 12)
    put('Body', tube(path, (t) => [0.034 - 0.01 * t, 0.03 - 0.008 * t], 8), COPPER)
    for (const k of [2, 5, 8]) { const a = path[k]!, b = path[k + 1]!; put('Body', turned(a, b, [[0, 0.03], [0.004, 0.041], [0.026, 0.041], [0.03, 0.03]], 12), BRASS) }
    put('Body', tube(curve([[0.44, 1.3, s * 0.09], [0.2, 1.43, s * 0.07], [-0.02, 1.4, s * 0.075], [-0.1, 1.28, s * 0.1]], 16), 0.0095, 6), s < 0 ? M.CABLE_RUST : M.RUBBER)
  }

  // ---- keel: one arched spring beam from the neck over the drum to the tail -----------------------------------------
  const keel = curve([[0.6, 1.3, 0], [0.47, 1.405, 0], [0.25, 1.445, 0], [0.02, 1.43, 0], [-0.14, 1.475, 0], [-0.33, 1.56, 0], [-0.54, 1.545, 0], [-0.73, 1.42, 0], [-0.84, 1.23, 0], [-0.85, 1.12, 0]], 44)
  put('Body', tube(keel, (t) => [0.03 + 0.012 * sin(t * PI), 0.019], 8, 4.5, [0, 0, 1]), M.GRAPHITE)
  put('Body', tube(keel.slice(3, 39).map(([x, y]): V3 => { const c = -0.42, d = 1.0, l = hypot(x - c, y - d); return [x + (x - c) / l * 0.021, y + (y - d) / l * 0.021, 0] }), () => [0.018, 0.006], 6, 4, [0, 0, 1]), BRASS)
  for (let i = 5; i < 40; i += 5) for (const s of [-1, 1]) { const p = keel[i]!; bolt('Body', [p[0], p[1], s * 0.041], [0, 0, s], 0.0085) }
  // Dorsal scales, tallest over the withers, give the back its broken outline.
  for (let i = 0; i < 5; i++) {
    const p = keel[6 + i * 4]!, tall = [0.105, 0.125, 0.1, 0.075, 0.055][i]!, long = 0.115 - i * 0.008
    put('Body', plate(round([[-long * 0.62, 0], [long * 0.55, 0], [long * 0.1, tall * 0.62], [-long * 0.95, tall]], 0.022, 3), 0.026, 0.006), i === 1 ? GOLD : i % 2 ? SAGE : CREAM, at(p[0], p[1] + 0.018, 0, 0, 0, i < 2 ? 0.02 : 0.1))
  }

  // ---- drum cage: five cream ribs with the drum turning behind them ---------------------------------------------------
  const [DX, DY] = PIVOT.Drum
  for (const [z, half, a0, a1, surface] of [[-0.212, 0.036, -0.25, 2.95, CREAM], [-0.105, 0.03, 0.15, 3.05, CREAM_OLD], [0, 0.036, 0.35, 2.75, SAGE], [0.105, 0.03, 0.15, 3.05, CREAM], [0.212, 0.036, -0.25, 2.95, CREAM]] as const) {
    put('Body', shell(3, 20, (u, v) => {
      const q = lerp(a0, a1, v), k = u * 2 - 1, slim = 0.5 + 0.5 * sin(Math.min(1, Math.max(0, v * 1.02)) * PI) ** 0.5, r = 0.402 + 0.012 * sin(v * PI) + 0.008 * (1 - k * k)
      return [DX + cos(q) * r, DY + sin(q) * r * 1.0, z + k * half * slim]
    }, { thick: 0.014, inside: [DX, DY, z], paint: (_u, v) => (v < 0.05 || v > 0.95 ? GOLD : z === 0 && v > 0.47 && v < 0.53 ? GOLD : undefined) }), surface)
    for (const v of [0.08, 0.92]) { const q = lerp(a0, a1, v); bolt('Body', [DX + cos(q) * 0.41, DY + sin(q) * 0.41, z], [cos(q), sin(q), 0], 0.008) }
  }
  for (const q of [0.5, 1.35, 2.55]) put('Body', bar([DX + cos(q) * 0.386, DY + sin(q) * 0.386, -0.235], [DX + cos(q) * 0.386, DY + sin(q) * 0.386, 0.235], 0.012, 0.012, 8), M.STEEL)

  // ---- axle frame: carries the drum, the hips and the cartridge cradle ------------------------------------------------
  for (const s of [-1, 1]) {
    const z = s * 0.288
    put('Body', plate(capsule(DX, DY, 0.062, HIP[0], HIP[1], 0.066), 0.024, 0.005, [[DX, DY, 0.026]]), M.GRAPHITE, at(0, 0, z))
    put('Body', plate(capsule(DX, DY, 0.045, DX + 0.315, DY + 0.16, 0.024), 0.018, 0.004), M.GRAPHITE, at(0, 0, z - s * 0.006))
    put('Body', plate(capsule(HIP[0], HIP[1], 0.045, -0.8, 1.17, 0.026), 0.018, 0.004), M.GRAPHITE, at(0, 0, z - s * 0.006))
    put('Body', bar([-0.8, 1.17, s * 0.28], [-0.82, 1.2, s * 0.03], 0.016, 0.016, 8), M.GRAPHITE)
    put('Body', bar([DX + 0.315, DY + 0.16, s * 0.28], [-0.07, 1.33, s * 0.05], 0.014, 0.014, 8), M.GRAPHITE)
    put('Body', turned([DX, DY, s * 0.262], [DX, DY, s], [[0, 0.05], [0.04, 0.05], [0.045, 0.038], [0.06, 0.036], [0.064, 0.02]], 18), BRASS)
    put('Body', turned([HIP[0], HIP[1], s * 0.25], [HIP[0], HIP[1], s], [[0, 0.03], [0.02, 0.05], [0.055, 0.05], [0.058, 0.03]], 16), M.GRAPHITE)
    // shoulder boss
    put('Body', turned([SHOULDER[0], SHOULDER[1], s * 0.05], [SHOULDER[0], SHOULDER[1], s], [[0, 0.045], [0.11, 0.05], [0.13, 0.062], [0.165, 0.062], [0.168, 0.03]], 16), M.GRAPHITE)
    put('Body', plate(capsule(SHOULDER[0], SHOULDER[1], 0.05, 0.34, 1.2, 0.035), 0.05, 0.006), M.SOOT, at(0, 0, s * 0.13))
    // cradle arms down to the cartridge
    for (const x of [-0.47, -0.68]) put('Body', tube(curve([[x + 0.02, x < -0.6 ? 1.0 : 1.06, s * 0.27], [x + 0.01, 0.86, s * 0.19], [x, 0.76, s * 0.11], [x, 0.7, s * 0.097]], 10), () => [0.016, 0.0075], 6, 4, [1, 0, 0]), M.GRAPHITE)
    // plow bracket: what stays behind when it is torn off
    put('Body', plate(capsule(0.46, 1.04, 0.04, 0.38, 1.14, 0.03), 0.022, 0.004, [[0.46, 1.04, 0.015]]), BRASS, at(0, 0, s * 0.155))
  }
  for (const x of [-0.47, -0.68]) put('Body', hoop([x - 0.014, 0.7, 0], [x + 1, 0.7, 0], [[0, 0.088], [0.028, 0.088], [0.028, 0.1], [0, 0.1]], 16, 0.002, 0, PI), BRASS)
  put('Body', tube(curve([[-0.4, 0.7, 0], [-0.3, 0.72, 0.02], [-0.16, 0.84, 0.05], [-0.08, 1.02, 0.05], [0, 1.1, 0.03]], 16), 0.016, 7), COPPER)
  put('Body', hoop([0.545, 1.29, 0], [0.72, 1.62, 0], [[0, 0.05], [0.05, 0.05], [0.055, 0.078], [0.02, 0.098], [-0.02, 0.1]], 20), BRASS)

  // ---- drum -------------------------------------------------------------------------------------------------------------
  const ribs = 14
  put('Drum', turned([DX, DY, -0.24], [DX, DY, 1], [[0, 0.285], [0.02, 0.306], [0.13, 0.317], [0.24, 0.32], [0.35, 0.317], [0.46, 0.306], [0.48, 0.285]], 42), SAGE_DEEP)
  for (let i = 0; i < ribs; i++) {
    const q = i / ribs * TAU, c = cos(q), s = sin(q)
    put('Drum', tube([-0.235, -0.13, 0, 0.13, 0.235].map((z): V3 => { const r = 0.322 - 0.2 * z * z; return [DX + c * r, DY + s * r, z] }), () => [0.021, 0.011], 6, 4, [c, s, 0]), i % 7 === 0 ? GOLD : BRASS)
    f.detail(() => { for (const z of [-0.155, -0.052, 0.052, 0.155]) { const a = q + PI / ribs; put('Drum', turned([DX + cos(a) * 0.312, DY + sin(a) * 0.312, z], [DX + cos(a), DY + sin(a), z], [[0, 0.019], [0.009, 0.017], [0.014, 0.009]], 6, 0), SEED) } })
  }
  for (const s of [-1, 1]) {
    put('Drum', hoop([DX, DY, s * 0.232], [DX, DY, s], [[0, 0.285], [0.022, 0.285], [0.022, 0.335], [0, 0.335]], 42), COPPER)
    put('Drum', turned([DX, DY, s * 0.236], [DX, DY, s], [[0, 0.285], [0.004, 0.285], [0.014, 0.2], [0.02, 0.07]], 30, 0), SAGE)
    for (let i = 0; i < 5; i++) {
      const q0 = i / 5 * TAU
      put('Drum', tube(Array.from({ length: 11 }, (_, k): V3 => { const t = k / 10, r = lerp(0.065, 0.28, t), q = q0 + s * t * 0.95; return [DX + cos(q) * r, DY + sin(q) * r, s * (0.257 - 0.013 * t)] }), (t) => [0.0075, 0.02 * (1 - 0.55 * t)], 6, 4, [0, 0, 1]), i ? GOLD : CREAM)
    }
  }

  // ---- neck ----------------------------------------------------------------------------------------------------------------
  const neck = (name: 'Neck1' | 'Neck2', a: V3, b: V3, r0: number, r1: number, count: number): void => {
    const dx = b[0] - a[0], dy = b[1] - a[1], l = hypot(dx, dy), ux = dx / l, uy = dy / l
    put(name, tube(curve([a, [(a[0] + b[0]) / 2 - uy * 0.012, (a[1] + b[1]) / 2 + ux * 0.012, 0], b], 8), (t) => { const r = lerp(r0, r1, t) * 0.62; return [r, r] }, 10), M.RUBBER)
    for (let i = 0; i < count; i++) {
      const t = (i + 0.5) / count, r = lerp(r0, r1, t), c: V3 = [a[0] + dx * t, a[1] + dy * t, 0], h = l / count
      // A collar open at the throat: deep at the nape, pointed at the sides.
      put(name, shell(14, 3, (u, v) => {
        const q = lerp(-2.3, 2.3, u), nape = 0.5 + 0.5 * cos(q), along = (v - 0.5) * h * (0.62 + 0.5 * nape) + h * 0.16 * nape, k = r * (1 - 0.16 * v) + 0.006
        // q = 0 points backwards, away from the throat
        return [c[0] + ux * along - uy * cos(q) * k, c[1] + uy * along + ux * cos(q) * k, sin(q) * k * 0.86]
      }, { thick: 0.0085, inside: c, paint: (_u, v) => (v < 0.3 && i === count - 1 ? GOLD : undefined) }), (i + (name === 'Neck2' ? 1 : 0)) % 3 === 1 ? SAGE : CREAM)
      put(name, hoop([c[0] - ux * 0.006, c[1] - uy * 0.006, 0], [c[0] + ux, c[1] + uy, 0], [[0, r * 0.6], [0.012, r * 0.6], [0.012, r * 0.8], [0, r * 0.8]], 14, 0.002), COPPER)
    }
    for (const s of [-1, 1]) put(name, tube(curve([[a[0] + uy * r0 * 0.66, a[1] - ux * r0 * 0.66, s * 0.024], [(a[0] + b[0]) / 2 + uy * (r0 * 0.72), (a[1] + b[1]) / 2 - ux * (r0 * 0.72), s * 0.022], [b[0] + uy * r1 * 0.66, b[1] - ux * r1 * 0.66, s * 0.016]], 8), 0.0085, 6), COPPER_BRIGHT)
  }
  neck('Neck1', [...PIVOT.Neck1], [...PIVOT.Neck2], 0.092, 0.066, 4)
  neck('Neck2', [...PIVOT.Neck2], [...PIVOT.Head], 0.066, 0.052, 4)
  put('Neck2', turned([0.735, 1.66, -0.05], [0.735, 1.66, 1], [[0, 0.03], [0.012, 0.042], [0.088, 0.042], [0.1, 0.03]], 14), M.GRAPHITE)

  // ---- head: a long seed husk, lifted at the brow, with a sifting comb for a chin ------------------------------------------
  const [HX, HY] = PIVOT.Head, head = (x: number, y: number, z: number): V3 => [HX + x, HY + y, z]
  put('Head', turned(head(0, 0, -0.046), head(0, 0, 1), [[0, 0.03], [0.01, 0.045], [0.082, 0.045], [0.092, 0.03]], 14), M.GRAPHITE)
  const skull = (t: number): [number, number, number, number] => [lerp(-0.055, 0.37, t), 0.05 - 0.135 * t ** 1.35, lerp(0.062, 0.018, t ** 0.8) * (1 + 0.12 * sin(t * PI)), lerp(0.05, 0.016, t ** 0.9) + 0.02 * sin(Math.min(1, t * 1.5) * PI)]
  put('Head', tube(Array.from({ length: 11 }, (_, i): V3 => { const [x, y] = skull(i / 10); return head(x, y, 0) }), (t) => { const [, , h, w] = skull(t); return [w * 0.84, h * 0.84] }, 12, 2.2, [0, 0, 1]), M.SOOT)
  for (const s of [-1, 1]) {
    // brow husk, split along the middle
    put('Head', shell(7, 12, (u, v) => {
      const t = lerp(0, 0.985, v), [x, y, h, w] = skull(t), q = lerp(0.07, 1.34 - 0.25 * v, u), crest = 0.016 * (1 - u) ** 3 * sin(Math.min(1, v * 1.5) * PI)
      return head(x - 0.02 * (1 - v) * (1 - u), y + cos(q) * h + crest, s * sin(q) * w)
    }, { thick: 0.0075, inside: head(0.12, 0, 0), paint: (u, v) => (v > 0.87 ? GOLD : u > 0.72 && v > 0.3 && v < 0.8 ? SAGE : undefined) }), CREAM)
    // cheek, behind and below the eye
    put('Head', shell(6, 5, (u, v) => { const t = lerp(0.02, 0.44 - 0.1 * v, u), [x, y, h, w] = skull(t), q = lerp(1.5, 2.55, v); return head(x, y + cos(q) * h * 1.05, s * sin(q) * (w + 0.004)) }, { thick: 0.007, inside: head(0.1, 0, 0) }), SAGE)
    // side-set eyes, as a prey animal has them
    const eye = head(0.095, 0.036, s * 0.052), out: V3 = [eye[0] + 0.28, eye[1] + 0.12, eye[2] + s]
    put('Head', turned(eye, out, [[-0.01, 0.046], [0.012, 0.046], [0.02, 0.041], [0.02, 0.033], [0.01, 0.031]], 20), BRASS)
    put('Head', turned(eye, out, [[0, 0.033], [0.013, 0.033], [0.021, 0.022], [0.024, 0.008]], 18, 0), AMBER)
    put('Head', hoop(eye, out, [[0.014, 0.043], [0.032, 0.041], [0.032, 0.05], [0.01, 0.053]], 12, 0.002, 0.3, 2.9), CREAM_OLD)
  }
  put('Head', turned(head(0.355, -0.082, 0), head(1.3, -0.42, 0), [[0, 0.022], [0.012, 0.022], [0.03, 0.014], [0.034, 0.005]], 12), BRASS)
  put('Head', bar(head(0.06, -0.045, 0), head(0.32, -0.103, 0), 0.0105, 0.008, 8), COPPER)
  for (const s of [-1, 1]) put('Head', plate(capsule(HX + 0.035, HY + 0.002, 0.02, HX + 0.075, HY - 0.05, 0.013), 0.01, 0.003), BRASS, at(0, 0, s * 0.02))
  put('Head', plate(capsule(HX + 0.245, HY - 0.045, 0.013, HX + 0.27, HY - 0.092, 0.009), 0.012, 0.003), BRASS)
  for (let i = 0; i < 11; i++) { const t = i / 10, x = lerp(0.085, 0.315, t), y = lerp(-0.052, -0.103, t); put('Head', tube([head(x, y, 0), head(x - 0.004, y - 0.024, 0), head(x - 0.016, y - 0.045 + 0.01 * t, 0)], (k) => [0.0034 * (1 - 0.4 * k), 0.0065 * (1 - 0.5 * k)], 5), COPPER_BRIGHT) }
  for (const [name, s] of [['EarL', -1], ['EarR', 1]] as const) {
    const p = PIVOT[name], along = new THREE.Vector3(-0.42, 0.8, s * 0.36).normalize(), across = new THREE.Vector3(0.5, 0.05, s * 0.82), long = 0.33
    across.addScaledVector(along, -across.dot(along)).normalize()
    const face = new THREE.Vector3().crossVectors(along, across).multiplyScalar(s)
    const leaf = (u: number, v: number, lift = 0): V3 => {
      const k = u * 2 - 1, w = 0.058 * sin(PI * (0.1 + 0.9 * v ** 0.82)) ** 0.8 + 0.007 * (1 - v), cup = 0.024 * k * k * sin(Math.min(1, v * 1.2) * PI) - 0.05 * v * v + lift, q = new THREE.Vector3(...p).addScaledVector(along, 0.02 + v * long).addScaledVector(across, k * w).addScaledVector(face, cup)
      return [q.x, q.y, q.z]
    }
    const back = new THREE.Vector3(...p).addScaledVector(along, 0.15).addScaledVector(face, -0.3)
    put(name, shell(6, 11, (u, v) => leaf(u, v), { thick: 0.007, inside: [back.x, back.y, back.z], bevel: 0.003, paint: (u, v) => (v > 0.84 ? GOLD : Math.abs(u - 0.5) < 0.3 && v < 0.78 ? SAGE : undefined) }), CREAM)
    put(name, tube(Array.from({ length: 7 }, (_, i): V3 => leaf(0.5, i / 7.4, 0.005)), (t) => [0.0065 * (1 - 0.7 * t), 0.005], 6), COPPER_BRIGHT)
    for (const v of [0.25, 0.42, 0.58]) for (const k of [-1, 1]) put(name, tube([leaf(0.5, v, 0.004), leaf(0.5 + k * 0.17, v + 0.07, 0.004), leaf(0.5 + k * 0.33, v + 0.12, 0.004)], 0.003, 4), COPPER_BRIGHT)
    put(name, turned([p[0], p[1], p[2] - s * 0.018], [p[0], p[1], p[2] + s], [[0, 0.016], [0.006, 0.022], [0.034, 0.022], [0.04, 0.014]], 12), BRASS)
  }

  // ---- plow: a moldboard collar with a split prow and lifted horns -----------------------------------------------------------
  const board = (u: number, v: number, s: number): V3 => {
    const low = 0.615 + 0.2 * u ** 1.9, high = 1.05 + 0.05 * u + 0.25 * smooth(0.58, 1, u) ** 1.4, y = lerp(low, high, v), curl = 0.13 * (v - 0.42) ** 2 * (1 - 0.3 * u) * 2
    return [0.94 - 0.44 * u ** 1.55 + curl + 0.05 * (1 - v) ** 3, y, s * (0.012 + 0.5 * u - 0.03 * u * v)]
  }
  for (const s of [-1, 1]) {
    put('Plow', shell(14, 9, (u, v) => board(u, v, s), { thick: 0.018, inside: [0.3, 0.95, 0], bevel: 0.007, paint: (u, v) => (v < 0.17 ? BLADE : v < 0.23 ? GOLD : u > 0.86 && v > 0.72 ? GOLD : u - v * 0.16 > 0.44 && u - v * 0.16 < 0.55 ? SAGE : undefined) }), CREAM)
    // share points, bolted along the cutting edge
    for (const u of [0.1, 0.27, 0.45, 0.63, 0.8]) {
      const p = board(u, 0.04, s), turn = s * -lerp(0.15, 0.85, u)
      put('Plow', plate(round([[-0.05, 0.03], [-0.045, -0.03], [0.02, -0.042], [0.088, -0.05], [0.03, 0.02]], 0.007, 2), 0.05, 0.007), BLADE, at(p[0], p[1], p[2], 0, turn, 0))
      bolt('Plow', [p[0] + 0.006, p[1] + 0.03, p[2]], [1, 0.1, s * u], 0.0095, M.STEEL)
    }
    for (const [u, v] of [[0.2, 0.84], [0.42, 0.84], [0.66, 0.8], [0.2, 0.34], [0.5, 0.34], [0.78, 0.36]] as const) { const p = board(u, v, s); bolt('Plow', [p[0] + 0.002, p[1], p[2]], [1, 0, s * u * 1.1], 0.0115) }
    // stays behind the board and the arm that reaches back to the shoulder
    put('Plow', tube(Array.from({ length: 9 }, (_, i): V3 => { const p = board(0.05 + 0.85 * i / 8, 0.62, s); return [p[0] - 0.034, p[1], p[2] * 0.965] }), () => [0.022, 0.012], 6, 4, [0, 1, 0]), M.GRAPHITE)
    put('Plow', tube(Array.from({ length: 9 }, (_, i): V3 => { const p = board(0.05 + 0.85 * i / 8, 0.28, s); return [p[0] - 0.034, p[1], p[2] * 0.965] }), () => [0.02, 0.012], 6, 4, [0, 1, 0]), M.GRAPHITE)
    put('Plow', tube(curve([[0.46, 1.04, s * 0.182], [0.58, 1.0, s * 0.215], [0.7, 0.94, s * 0.235], [0.8, 0.885, s * 0.18]], 12), () => [0.034, 0.014], 8, 4, [0, 1, 0]), SAGE)
    put('Plow', turned([0.46, 1.04, s * 0.166], [0.46, 1.04, s], [[0, 0.03], [0.004, 0.044], [0.03, 0.044], [0.036, 0.026]], 16), BRASS)
    put('Plow', bar([0.53, 0.985, s * 0.205], [0.71, 0.79, s * 0.24], 0.0135, 0.0135, 8), M.STEEL)
    put('Plow', coil([0.55, 0.963, s * 0.209], [0.69, 0.812, s * 0.236], 0.027, 7, 0.0058, 5, 9), GOLD)
    put('Plow', bar([0.62, 0.99, s * 0.22], [0.655, 1.05, s * 0.4], 0.013, 0.011, 8), M.GRAPHITE)
  }
  put('Plow', plate(round([[0.9, 0.545], [1.045, 0.6], [0.985, 0.78], [0.99, 1.0], [1.03, 1.16], [0.93, 1.07], [0.9, 0.85]], 0.03, 3), 0.034, 0.008), BLADE)
  put('Plow', plate(round([[0.925, 0.84], [1.0, 0.86], [1.005, 1.0], [1.045, 1.18], [0.935, 1.085]], 0.02, 3), 0.046, 0.008), GOLD)
  put('Plow', coil([0.604, 0.99, -0.217], [0.66, 0.965, -0.228], 0.04, 5, 0.006, 5, 10), TWINE)

  // ---- cartridge, its guard, and what is left after it burns -------------------------------------------------------------------
  const fuel = (x: number): V3 => [x, 0.7, 0]
  put('Fuel', turned(fuel(-0.41), fuel(-1), [[0, 0.04], [0.012, 0.066], [0.05, 0.078], [0.3, 0.078], [0.33, 0.07], [0.35, 0.05]], 24), RED)
  for (const x of [-0.452, -0.55, -0.64, -0.715]) put('Fuel', hoop(fuel(x), fuel(-9), [[0, 0.07], [0.018, 0.07], [0.018, 0.0845], [0, 0.0845]], 24), x === -0.55 || x === -0.64 ? M.GRAPHITE : BRASS)
  for (let i = 0; i < 6; i++) { const q = (i + 0.5) / 6 * TAU, y = 0.7 + sin(q) * 0.0775, z = cos(q) * 0.0775; for (const [a, b] of [[-0.478, -0.542], [-0.576, -0.632], [-0.664, -0.708]] as const) put('Fuel', tube([[a, y, z], [b, y, z]], () => [0.014, 0.0045], 6, 4, [0, -cos(q) * -1, -sin(q)]), HOT) }
  put('Fuel', hoop(fuel(-0.752), fuel(-9), [[0, 0.03], [0.012, 0.03], [0.012, 0.052], [0, 0.052]], 20, 0.002), HOT)
  put('Fuel', turned(fuel(-0.752), fuel(-9), [[0, 0.028], [0.02, 0.026], [0.032, 0.016]], 12), BRASS)
  put('Guard', shell(14, 6, (u, v) => { const q = lerp(-2.95, -0.19, u), x = lerp(-0.37, -0.77, v), r = 0.118 + 0.006 * sin(v * PI); return [x, 0.695 + sin(q) * r * (1 - 0.1 * v), cos(q) * r] }, { thick: 0.01, inside: [-0.57, 0.7, 0], paint: (u, v) => (v > 0.84 ? GOLD : Math.abs(u - 0.5) < 0.09 && v > 0.12 ? SAGE : undefined) }), CREAM)
  put('Guard', turned([-0.772, 0.695, 0], [-9, 0.695, 0], [[-0.008, 0.108], [0.004, 0.108], [0.022, 0.07], [0.028, 0.02]], 20), CREAM_OLD)
  put('Guard', bar([-0.36, 0.625, -0.115], [-0.36, 0.625, 0.115], 0.014, 0.014, 10), M.STEEL)
  for (const s of [-1, 1]) { put('Guard', plate(capsule(-0.36, 0.625, 0.024, -0.43, 0.63, 0.016), 0.012, 0.003), BRASS, at(0, 0, s * 0.108)); bolt('Guard', [-0.5, 0.66, s * 0.114], [0, -0.2, s], 0.009); bolt('Guard', [-0.7, 0.66, s * 0.112], [0, -0.2, s], 0.009) }
  for (const [x0, x1, a0] of [[-0.44, -0.5, 0.2], [-0.65, -0.715, 1.4]] as const) put('Spent', hoop(fuel(x0), fuel(-9), [[0, 0.06], [x0 - x1, 0.06], [x0 - x1, 0.083], [0, 0.083]], 18, 0.003, a0, a0 + 4.6), CHAR)
  for (let i = 0; i < 6; i++) { const q = i / 6 * TAU + 0.3, y = sin(q), z = cos(q), l = 0.05 + random() * 0.07; put('Spent', tube([[-0.49, 0.7 + y * 0.072, z * 0.072], [-0.5 - l * 0.6, 0.7 + y * 0.088, z * 0.088], [-0.5 - l, 0.7 + y * 0.125, z * 0.125]], (t) => [0.024 * (1 - 0.7 * t), 0.004], 6, 4, [0, -z, y]), CHAR) }
  put('Spent', turned(fuel(-0.43), fuel(-9), [[0, 0.06], [0.03, 0.062], [0.034, 0.03]], 16), EMBER)

  // ---- tail boom and the reed comb -----------------------------------------------------------------------------------------------
  const boom = curve([[-0.84, 1.15, 0], [-0.95, 1.14, 0], [-1.08, 1.05, 0], [-1.17, 0.9, 0], [-1.23, 0.74, 0]], 16)
  put('Boom', tube(boom, (t) => [0.03 - 0.008 * t, 0.026 - 0.008 * t], 8, 3, [0, 0, 1]), M.GRAPHITE)
  put('Boom', turned([-0.84, 1.15, -0.055], [-0.84, 1.15, 1], [[0, 0.03], [0.01, 0.044], [0.1, 0.044], [0.11, 0.03]], 14), BRASS)
  for (let i = 0; i < 4; i++) {
    const a = boom[2 + i * 3]!, b = boom[4 + i * 3]!, dx = b[0] - a[0], dy = b[1] - a[1], l = hypot(dx, dy), ux = dx / l, uy = dy / l, r = 0.05 - i * 0.004
    put('Boom', shell(8, 3, (u, v) => { const q = lerp(-1.75, 1.75, u), k = r * (1 + 0.2 * v); return [a[0] + ux * v * 0.085 + uy * cos(q) * k * 1.0, a[1] + uy * v * 0.085 - ux * cos(q) * k, sin(q) * k] }, { thick: 0.008, inside: [(a[0] + b[0]) / 2, (a[1] + b[1]) / 2, 0], paint: (_u, v) => (v > 0.75 ? GOLD : undefined) }), i % 2 ? SAGE : CREAM)
  }
  put('Boom', bar([-1.23, 0.74, -0.16], [-1.23, 0.74, 0.16], 0.017, 0.017, 10), M.STEEL)
  for (const [name, from, to, count] of [['CombL', -0.43, -0.15, 8], ['CombM', -0.125, 0.125, 7], ['CombR', 0.15, 0.43, 8]] as const) {
    put(name, bar([-1.245, 0.735, from - 0.012], [-1.245, 0.735, to + 0.012], 0.021, 0.021, 10), BRASS)
    put(name, shell(6, 4, (u, v) => { const z = lerp(from - 0.012, to + 0.012, u), k = sin(u * PI * 2.999) ** 2; return [-1.235 - 0.125 * v, 0.775 - 0.01 * v - 0.07 * v * v - 0.012 * k * v, z + (from + to) * 0.06 * v] }, { thick: 0.009, inside: [-1.28, 0.6, (from + to) / 2], paint: (_u, v) => (v > 0.74 ? SAGE : undefined) }), CREAM)
    for (let i = 0; i < count; i++) {
      const z = lerp(from, to, i / (count - 1)), long = 1 - 0.16 * Math.abs(z / 0.43) ** 2 + 0.025 * sin(i * 2.4), flare = z * 0.34
      const path = curve([[-1.245, 0.735, z], [-1.37, 0.715, z + flare * 0.2], [-1.52, 0.5, z + flare * 0.55], [-1.585, 0.5 - 0.27 * long, z + flare * 0.85], [-1.53, 0.5 - 0.465 * long, z + flare]], 13)
      put(name, rings(tube(path, (t) => [0.0105 * (1 - 0.35 * t), 0.0048 * (1 - 0.4 * t)], 6, 2.5, [0, 0, 1]), 6, (k) => (k === 12 ? GOLD : undefined)), i % 3 === 1 ? COPPER_BRIGHT : COPPER)
      if (i % 2 === 0) { const p = path[6]!; f.detail(() => put(name, turned([p[0], p[1], p[2] - 0.013], [p[0], p[1], 9], [[0, 0.008], [0.006, 0.0115], [0.02, 0.0115], [0.026, 0.008]], 7, 0), TWINE)) }
    }
    const tie = Array.from({ length: 7 }, (_, i): V3 => { const z = lerp(from, to, i / 6); return [-1.475, 0.577, z + z * 0.34 * 0.45] })
    put(name, tube(tie, 0.006, 5), TWINE)
  }

  // ---- legs. Each segment hangs along its own -Y from the joint above --------------------------------------------------------------
  for (const leg of LEGS) {
    const front = leg[0] === 'F', s = leg[1] === 'L' ? -1 : 1, upper = id(`Upper${leg}`), L0 = front ? UPPER_F : UPPER_R
    const disc = (bone: number, y: number, r: number, half: number, surface: Surface, x = 0): void => f.add(bone, turned([x, y, -half], [x, y, 1], [[0, r * 0.7], [half * 0.16, r], [half * 1.84, r], [half * 2, r * 0.7]], 18), surface)
    // Upper: a teardrop casing with a contrasting outer plate.
    f.add(upper, tube([0.05, 0.02, -0.04, -0.1, -0.17, -0.24, -L0 + 0.01].map((y): V3 => [0, y, 0]), (t) => [lerp(front ? 0.086 : 0.098, 0.036, smooth(0.1, 1, t)) * (0.72 + 0.28 * sin(Math.min(1, t * 2 + 0.25) * PI / 2)), lerp(0.042, 0.027, t)], 14, 2.6, [1, 0, 0]), M.GRAPHITE)
    const R0 = front ? 0.108 : 0.126
    f.add(upper, shell(8, 9, (u, v) => {
      const k = u * 2 - 1, w = lerp(R0, 0.04, smooth(0.12, 0.95, v)) * (v < 0.16 ? Math.sqrt(clamp(1 - ((0.16 - v) / 0.17) ** 2, 0.02, 1)) : 1), y = 0.085 - v * (L0 + 0.045)
      return [k * w + (front ? 0.012 : -0.014) * sin(v * PI), y, s * (0.05 + 0.022 * (1 - k * k) * (1 - 0.5 * v))]
    }, { thick: 0.011, inside: [0, -0.1, 0], paint: (u, v) => (v > 0.84 ? GOLD : Math.abs(u - 0.5 - (v - 0.5) * 0.25) < 0.1 && v > 0.3 ? SAGE : undefined) }), leg === 'RR' ? CREAM_OLD : CREAM)
    f.add(upper, turned([0, 0, s * 0.045], [0, 0, s], [[0, 0.045], [0.032, 0.042], [0.036, 0.026], [0.044, 0.024]], 16), BRASS)
    disc(upper, -L0, 0.046, 0.04, M.GRAPHITE)
    f.add(upper, turned([0, -L0, -0.046], [0, -L0, 1], [[0, 0.018], [0.004, 0.026], [0.088, 0.026], [0.092, 0.018]], 12), BRASS)
    for (const [x, y] of [[0.045, -0.03], [-0.045, -0.03], [0, -0.2]] as const) legBolt(upper, [x, y, s * 0.066], [0, 0, s])
    if (leg === 'RL') f.add(upper, coil([0, -0.235, 0], [0, -0.285, 0], 0.052, 5, 0.0065, 5, 12), TWINE)

    if (leg !== 'FL' && leg !== 'RL') continue
    // Shank: twin rods, a forward shin plate and a damper behind.
    const shank = id(`Shank${leg}`), L1 = front ? SHANK_F : SHANK_R, back = front ? 1 : -1
    for (const z of [-0.021, 0.021]) f.add(shank, bar([0, -0.02, z], [0, -L1 + 0.02, z], 0.0125, 0.0115, 8), M.STEEL)
    f.add(shank, shell(7, 8, (u, v) => { const k = u * 2 - 1, w = lerp(0.046, 0.03, v) * (0.75 + 0.25 * sin(v * PI)), y = -0.05 - v * (L1 - 0.11); return [-back * (0.034 + 0.02 * sin(v * PI) - 0.03 * k * k), y, k * w] }, { thick: 0.0095, inside: [back * 0.1, -L1 / 2, 0], paint: (_u, v) => (v > 0.86 ? GOLD : v < 0.1 ? SAGE : undefined) }), CREAM)
    f.add(shank, turned([back * 0.036, -0.055, 0], [back * 0.04, -9, 0], [[0, 0.012], [0.006, 0.018], [L1 * 0.44, 0.018], [L1 * 0.45, 0.009], [L1 * 0.78, 0.009]], 10), BRASS)
    f.add(shank, coil([back * 0.037, -0.075 - L1 * 0.36, 0], [back * 0.039, -0.05 - L1 * 0.74, 0], 0.0185, 6, 0.0048, 5, 9), GOLD)
    for (const y of [-0.085, -L1 + 0.075]) f.add(shank, block(0.024, 0.011, 0.034, 0.004), M.GRAPHITE, at(back * 0.014, y, 0))
    disc(shank, -L1, 0.037, 0.032, M.GRAPHITE)
    f.add(shank, turned([0, -L1, -0.04], [0, -L1, 1], [[0, 0.015], [0.004, 0.021], [0.076, 0.021], [0.08, 0.015]], 12), BRASS)

    if (leg !== 'FL') continue
    // Spring: three bowed leaves bound at the top, one length and one mesh for all four legs.
    const spring = id(`Spring${leg}`), leaf = (off: number, from: number, to: number): V3[] => curve([[0.012, -0.005, 0], [-0.05, -0.05, 0], [-0.118, -0.15, 0], [-0.135, -0.255, 0], [-0.096, -0.36, 0], [-0.03, -0.425, 0], [0.01, -0.45, 0]], 24).slice(from, to).map(([x, y], i, all): V3 => {
      const a = all[Math.max(0, i - 1)]!, b = all[Math.min(all.length - 1, i + 1)]!, tx = b[0] - a[0], ty = b[1] - a[1], l = hypot(tx, ty); return [x - ty / l * -off * -1, y + tx / l * -off, 0] })
    f.add(spring, tube(leaf(0, 0, 25), (t) => [lerp(0.037, 0.029, t), 0.0062], 8, 5, [0, 0, 1]), LEAF)
    f.add(spring, tube(leaf(0.0135, 1, 20), (t) => [lerp(0.035, 0.022, t), 0.0055], 8, 5, [0, 0, 1]), LEAF)
    f.add(spring, tube(leaf(0.026, 2, 13), (t) => [lerp(0.033, 0.018, t), 0.0052], 8, 5, [0, 0, 1]), GOLD)
    for (const [i, h] of [[4, 0.03], [10, 0.024]] as const) { const p = leaf(0.01, 0, 25)[i]!, q = leaf(0.01, 0, 25)[i + 1]!; f.add(spring, block(h, 0.0125, 0.042, 0.004), BRASS, at(p[0], p[1], 0, 0, 0, Math.atan2(q[1] - p[1], q[0] - p[0]) + PI / 2)) ; for (const z of [-0.043, 0.043]) legBolt(spring, [p[0], p[1], z], [0, 0, z * 20], 0.007, M.STEEL) }
    f.add(spring, turned([0, 0, -0.034], [0, 0, 1], [[0, 0.022], [0.006, 0.031], [0.062, 0.031], [0.068, 0.022]], 14), M.GRAPHITE)
    f.add(spring, turned([0, -0.45, -0.032], [0, -0.45, 1], [[0, 0.018], [0.005, 0.025], [0.059, 0.025], [0.064, 0.018]], 12), BRASS)
    // Hoof: two toes with cream caps on rubber pads.
    const hoof = id(`Hoof${leg}`)
    for (const z of [-0.029, 0.029]) {
      f.add(hoof, plate(round([[-0.05, -0.062], [0.1, -0.062], [0.088, -0.035], [0.045, 0.004], [0.018, 0.024], [-0.02, 0.022], [-0.056, -0.025]], 0.012, 3), 0.042, 0.007), M.GRAPHITE, at(0, 0, z, 0, z * -2.6, 0))
      f.add(hoof, plate(round([[-0.052, -0.075], [0.104, -0.075], [0.106, -0.058], [-0.054, -0.056]], 0.006, 2), 0.046, 0.004), M.RUBBER, at(0, 0, z, 0, z * -2.6, 0))
      f.add(hoof, shell(5, 5, (u, v) => { const k = u * 2 - 1, x = lerp(0.02, 0.1, v), y = lerp(0.03, -0.045, v ** 1.25) - 0.008 * k * k; return [x + 0.004, y, z + k * 0.0225 + (x - 0.02) * Math.sign(z) * 0.075] }, { thick: 0.007, inside: [-0.05, -0.06, z], paint: (_u, v) => (v > 0.78 ? GOLD : undefined) }), CREAM)
    }
    f.add(hoof, bar([0, 0, -0.05], [0, 0, 0.05], 0.014, 0.014, 10), M.STEEL)
  }
  void gear
  return f.build()
}
