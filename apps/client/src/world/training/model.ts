import * as THREE from 'three'
import { at, bar, block, coil, curve, Forge, gear, hoop, lerp, makeRandom, plate, shell, smooth, tube, turned } from '../../entities/reedbinder/forge'
import type { Solid, Surface, V2, V3 } from '../../entities/reedbinder/forge'
import * as M from '../../entities/reedbinder/materials'
import { ARM, B, FEET, HIP_Y, NECK_Y, PETALS, REEL, STONE_R, STRIDE, TRUNK_Y, WEAK_Y } from './rig'

/**
 * A sparring partner put together in Sunreach: a straw archery boss lashed over a machine's old
 * hip and winch. Measurements follow TRAINING's hit volumes. The boss is its 0.52 m chest disc, the
 * keg behind it the pad, and the husk crown closes around the 0.245 m weakpoint.
 */

const TAU = Math.PI * 2, { sin, cos, PI } = Math
const tone = (hex: number, metal: number, rough: number, more: Partial<Surface> = {}): Surface =>
  ({ color: new THREE.Color(hex), metal, rough, glow: 0, coat: 0, patina: 0, ...more })

/** Roughness above 0.97 marks straw rope, which the shader combs into twisted fibres. */
const STRAW = [tone(0xcdb178, 0, 0.99), tone(0xbf9f63, 0, 0.99), tone(0xd8c08a, 0, 0.99), tone(0xb39358, 0, 0.99)] as const
const RAFFIA = tone(0xe6d5a8, 0, 0.94)
const WORN = [tone(0x94733f, 0, 0.99), tone(0x7c5c31, 0, 0.99), tone(0xa5824c, 0, 0.99)] as const
const BINDING = tone(0x8d3326, 0, 0.9), DARK = tone(0x33291d, 0, 0.96)
const ASH = [tone(0x9b7a52, 0, 0.86), tone(0x836442, 0, 0.88), tone(0xab8a60, 0, 0.85), tone(0x745638, 0, 0.9)] as const
const ENDGRAIN = tone(0xc7a877, 0, 0.9)
const HIDE = tone(0x5b3a24, 0, 0.82), IRON = tone(0x6a5a4e, 0.75, 0.5, { patina: 0 })
const ENAMEL = tone(0x1f6a72, 0, 0.42, { coat: 1 }), ENAMEL_OLD = tone(0x2b7f7c, 0, 0.48, { coat: 1 })
const HUSK = tone(0xf6eedb, 0, 0.5, { coat: 0.55 }), HUSK_TIP = tone(0xe7d7b4, 0, 0.54, { coat: 0.8 })
/** Inner faces of the husk hold the lamp's light. */
const BLUSH = tone(0xffb35c, 0, 0.6, { glow: 0.62 })
const LAMP = tone(0xff8a1c, 0, 0.35, { glow: 1.55 }), WICK = tone(0xffc460, 0, 0.3, { glow: 3.2 })
const RIVERSTONE = [tone(0x8a8272, 0, 0.93), tone(0x766c5d, 0, 0.94), tone(0x9c917c, 0, 0.93)] as const

/** Streaks a tube lengthwise, as split timber or combed straw. */
function streak(part: Solid, sides: number, tones: readonly Surface[], random: () => number): Solid {
  const around = Array.from({ length: sides }, () => tones[Math.floor(random() * tones.length)]!)
  part.s = Array.from({ length: part.t.length / 3 }, (_, f) => around[(f >> 1) % sides])
  return part
}

/** Colours a rope link by link, with a binding every `bind` links. */
function links(part: Solid, sides: number, bind: number, pick: (link: number, bound: boolean) => Surface): void {
  const tones: Surface[] = []
  part.s = Array.from({ length: part.t.length / 3 }, (_, k) => {
    const link = Math.floor(k / (sides * 2))
    return tones[link] ??= pick(link, link % bind === bind - 1)
  })
}

export function buildAutomaton(rest: readonly THREE.Matrix4[], ground: (x: number, z: number) => number): ReturnType<Forge['build']> {
  const f = new Forge(rest), random = makeRandom(0x7a11)
  const bolt = (bone: number, p: V3, n: V3, r: number, surface: Surface = M.BRONZE): void => f.detail(() =>
    f.add(bone, turned(p, [p[0] + n[0], p[1] + n[1], p[2] + n[2]], [[-0.002, r * 1.5], [r * 0.4, r * 1.35], [r * 0.5, r], [r * 1.2, r * 0.8]], 6, 0), surface))
  const wrap = (bone: number, a: V3, b: V3, r: number, turns: number, gauge: number, surface: Surface): void =>
    f.add(bone, coil(a, b, r + gauge * 0.6, turns, gauge, 4, 8), surface)
  const pole = (bone: number, path: readonly V3[], thick: number, thin: number, sides = 9): void => {
    const steps = (path.length - 1) * 4
    f.add(bone, streak(tube(curve(path, steps), (t) => {
      const r = lerp(thick, thin, t) * (1 + 0.05 * sin(t * 17 + thick * 90))
      return [r, r * 0.94]
    }, sides), sides, ASH, random), ASH[0])
  }

  // ---- feet: iron spades in the turf, pegs and a cord tie -------------------------------------------
  const ties: V3[] = []
  FEET.forEach((turn, i) => {
    const s = sin(turn), c = cos(turn), x = s * STRIDE, z = c * STRIDE, y = ground(x, z)
    f.add(B.ground, turned([x, y - 0.03, z], [x * 0.97, y + 1, z * 0.97], [[0, 0.125], [0.025, 0.13], [0.045, 0.1], [0.06, 0.06], [0.14, 0.055], [0.15, 0.066], [0.175, 0.066], [0.18, 0.05]], 12), IRON)
    for (const k of [-1, 1]) {
      const px = x + c * 0.13 * k + s * 0.05, pz = z - s * 0.13 * k + c * 0.05, py = ground(px, pz)
      pole(B.ground, [[px + s * 0.05, py + 0.14, pz + c * 0.05], [px, py - 0.08, pz]], 0.02, 0.014, 6)
      f.add(B.ground, tube(curve([[x + s * 0.03, y + 0.13, z + c * 0.03], [(x + px) / 2 + s * 0.05, (y + py) / 2 + 0.13, (z + pz) / 2 + c * 0.05], [px + s * 0.035, py + 0.1, pz + c * 0.035]], 6), 0.008, 5), M.HEMP)
    }
    // A field stone or two has been kicked against every shoe.
    const rx = x + s * 0.17 + c * 0.03, rz = z + c * 0.17 - s * 0.03, size = 0.07 + random() * 0.035
    f.add(B.ground, pebble(size, random, 0.75), RIVERSTONE[i]!, at(rx, ground(rx, rz) + size * 0.3, rz, random(), random() * 3, 0))
    ties.push([x * 0.66, lerp(y, HIP_Y, 0.34) + 0.03, z * 0.66])

    // Leg bones are one unit long, foot to hip.
    const leg = B.leg + i, length = Math.hypot(rest[leg]!.elements[0]!, rest[leg]!.elements[1]!, rest[leg]!.elements[2]!), u = (m: number): number => m / length
    pole(leg, [[0.03, 0, 0], [0.45, 0.012, (random() - 0.5) * 0.02], [0.95, 0, 0]], 0.047, 0.055)
    f.add(leg, hoop([0.72, 0, 0], [1, 0, 0], [[0, 0.046], [u(0.17), 0.046], [u(0.17), 0.066], [0, 0.063]], 12, 0.002), IRON)
    for (const t of [0.75, 0.9]) for (let k = 0; k < 4; k++) bolt(leg, [t, cos(k / 4 * TAU) * 0.063, sin(k / 4 * TAU) * 0.063], [0, cos(k / 4 * TAU), sin(k / 4 * TAU)], 0.008)
    wrap(leg, [0.36, 0, 0], [0.36 + u(0.09), 0, 0], 0.05, 6, 0.0085, i === 1 ? M.INDIGO : BINDING)
    wrap(leg, [0.12, 0, 0], [0.12 + u(0.05), 0, 0], 0.05, 4, 0.008, M.HEMP)
  })
  ties.forEach((a, i) => {
    const b = ties[(i + 1) % 3]!
    f.add(B.ground, tube(curve([a, [(a[0] + b[0]) * 0.48, (a[1] + b[1]) / 2 - 0.025, (a[2] + b[2]) * 0.48], b], 10), 0.0095, 6), M.HEMP)
  })

  // ---- hip: the old machine's turntable, its cell and the spring that carries the trunk ---------------
  const hip = B.hip
  f.add(hip, turned([0, -0.1, 0], [0, 1, 0], [[0, 0.05], [0.03, 0.1], [0.07, 0.115], [0.07, 0.19], [0.115, 0.19], [0.115, 0.15], [0.14, 0.13]], 24), M.GRAPHITE)
  f.add(hip, plate(gear(0.215, 28, 0.02), 0.022, 0.003), M.BRONZE, at(0, 0.027, 0, PI / 2))
  f.add(hip, hoop([0, -0.012, 0], [0, 1, 0], [[0, 0.185], [0.012, 0.185], [0.012, 0.1935], [0, 0.1935]], 30, 0), M.LIGHT)
  FEET.forEach((turn) => {
    const s = sin(turn), c = cos(turn)
    f.add(hip, block(0.05, 0.055, 0.035, 0.008), M.GRAPHITE, at(s * 0.165, -0.005, c * 0.165, 0, turn + PI / 2, 0))
    f.add(hip, bar([s * 0.165 - c * 0.062, 0, c * 0.165 + s * 0.062], [s * 0.165 + c * 0.062, 0, c * 0.165 - s * 0.062], 0.019, 0.019, 10), M.STEEL)
  })
  f.add(hip, turned([0, -0.31, 0], [0, 1, 0], [[0, 0.03], [0.02, 0.052], [0.05, 0.06], [0.05, 0.052], [0.17, 0.052], [0.17, 0.062], [0.215, 0.05]], 16), M.GRAPHITE)
  for (let i = 0; i < 4; i++) f.add(hip, hoop([0, -0.25 + i * 0.03, 0], [0, 1, 0], [[0, 0.05], [0.013, 0.05], [0.013, 0.0565], [0, 0.0565]], 18, 0), i === 3 ? M.IVORY : M.LIGHT)
  {
    const height = Math.hypot(rest[B.spring]!.elements[0]!, rest[B.spring]!.elements[1]!, rest[B.spring]!.elements[2]!)
    const wire = tube(Array.from({ length: 71 }, (_, i): V3 => { const q = i / 70 * 5 * TAU; return [i / 70 * height, cos(q) * 0.118, sin(q) * 0.118] }), 0.0125, 7)
    for (let i = 0; i < wire.p.length; i += 3) wire.p[i]! /= height
    f.add(B.spring, wire, M.STEEL)
    f.add(B.spring, bar([-0.15, 0, 0], [1.1, 0, 0], 0.045, 0.045, 12), M.SOOT)
    f.add(B.spring, hoop([0.35, 0, 0], [1, 0, 0], [[0, 0.04], [0.02 / height, 0.04], [0.02 / height, 0.06], [0, 0.06]], 12, 0), M.BRONZE)
  }

  // ---- trunk. `y` below is height above the post; the bone starts at TRUNK_Y --------------------------
  const trunk = B.trunk, Y = (y: number): number => y - TRUNK_Y
  f.add(trunk, turned([0, Y(0.715), 0], [0, 1, 0], [[0, 0.17], [0.02, 0.2], [0.05, 0.2], [0.05, 0.15]], 20), IRON)
  // Keg of coiled straw rope, slightly flattened front to back.
  const keg = (y: number): number => 0.9 * lerp(0.255, 0.355, sin(PI * Math.min(1, Math.max(0, (y - 0.56) / 1.24))) ** 0.8)
  f.stretch = new THREE.Matrix4().makeScale(1, 1, 0.8)
  f.add(trunk, turned([0, Y(0.74), 0], [0, 1, 0], Array.from({ length: 9 }, (_, i): V2 => { const y = 0.74 + i * 0.11; return [y - 0.74, keg(y) - 0.012] }), 18, 0), DARK)
  const coils = 16, per = 30
  const rope = tube(Array.from({ length: coils * per + 1 }, (_, i): V3 => {
    const q = i / per * TAU, y = 0.765 + i / (coils * per) * 0.84, r = keg(y)
    return [sin(q) * r, Y(y), cos(q) * r]
  }), (t) => (Math.round(t * coils * per) % 5 === 0 ? [0.0315, 0.0315] : [0.0285, 0.028]), 6)
  links(rope, 6, 5, (link, bound) => (bound ? RAFFIA : STRAW[Math.floor(link / 5) * 7 % 4]!))
  f.add(trunk, rope, STRAW[0])
  f.stretch = undefined
  for (const y of [0.83, 1.5]) f.add(trunk, tube(Array.from({ length: 29 }, (_, i): V3 => { const q = i / 28 * TAU, r = keg(y) + 0.036; return [sin(q) * r, Y(y), cos(q) * r * 0.82] }), () => [0.026, 0.006], 6, 5, [0, 1, 0]), HIDE)

  // Yoke beam and the two cheek plates that hold the lever pins.
  pole(trunk, [[-ARM.x - 0.08, Y(ARM.y) - 0.005, ARM.z - 0.085], [0, Y(ARM.y) + 0.028, ARM.z - 0.1], [ARM.x + 0.08, Y(ARM.y) - 0.005, ARM.z - 0.085]], 0.046, 0.043, 10)
  for (const s of [-1, 1]) {
    f.add(trunk, turned([s * (ARM.x + 0.079), Y(ARM.y) - 0.005, ARM.z - 0.085], [s * 9, Y(ARM.y), ARM.z - 0.085], [[0, 0.04], [0.006, 0.037]], 10, 0), ENDGRAIN)
    wrap(trunk, [s * 0.26, Y(ARM.y) + 0.014, ARM.z - 0.095], [s * 0.34, Y(ARM.y) + 0.006, ARM.z - 0.09], 0.047, 6, 0.0095, BINDING)
    f.add(trunk, bar([s * ARM.x, Y(ARM.y), ARM.z - 0.14], [s * ARM.x, Y(ARM.y), ARM.z + 0.07], 0.021, 0.021, 10), M.BRUSHED)
    bolt(trunk, [s * ARM.x, Y(ARM.y), ARM.z + 0.07], [0, 0, 1], 0.017)
    // Enamel pauldron, cut from a hauler's hide. Each side came off a different machine.
    const tint = s < 0 ? ENAMEL : ENAMEL_OLD
    f.add(trunk, shell(9, 7, (u, v) => {
      const q = lerp(-1.3, 1.25, u), e = lerp(-0.06, 1.24, v), r = 0.168 + 0.014 * sin(u * PI)
      return [s * (ARM.x - 0.035 + cos(e) * cos(q) * r * 1.02), Y(ARM.y) + 0.005 + sin(e) * r * 0.9, ARM.z + 0.005 + cos(e) * sin(q) * r * 1.08]
    }, { thick: 0.011, inside: [s * (ARM.x - 0.1), Y(ARM.y) - 0.1, ARM.z], paint: (u, v) => (v < 0.2 ? HUSK_TIP : s > 0 && u > 0.62 && u < 0.78 ? M.TERRA : undefined) }), tint)
    for (const q of [-0.85, 0, 0.85]) bolt(trunk, [s * (ARM.x - 0.035 + cos(0.2) * cos(q) * 0.186), Y(ARM.y) + 0.04, ARM.z + 0.005 + cos(0.2) * sin(q) * 0.196], [s * cos(q), 0.2, sin(q)], 0.009)
  }

  // ---- the boss: a spiral of straw rope in a bent-ash hoop, scooped where arrows have bitten deepest ----
  const centre = Y(1.16)
  const scoop = (x: number, y: number): number => Math.exp(-((x + 0.07) ** 2 + (y - 0.05) ** 2) / 0.022) + 0.7 * Math.exp(-((x - 0.13) ** 2 + (y + 0.12) ** 2) / 0.009)
  const face = (x: number, y: number): number => 0.318 - 0.34 * (x * x + y * y) - 0.05 * scoop(x, y)
  f.add(trunk, turned([0, centre, -0.02], [0, centre, 1], [[0, 0.44], [0.03, 0.478], [0.17, 0.478], [0.2, 0.46], [0.235, 0.34], [0.252, 0.2], [0.255, 0.1]], 32, 0), DARK)
  const turns = 9.4, count = 340, spiral: V3[] = []
  for (let i = 0; i <= count; i++) {
    // Equal steps along the rope rather than equal angles.
    const r = 0.022 + 0.452 * Math.sqrt(i / count), q = -(r - 0.022) / 0.452 * turns * TAU
    const x = cos(q) * r, y = sin(q) * r
    spiral.push([x, centre + y, face(x, y) - 0.012 + (random() - 0.5) * 0.006])
  }
  const boss = tube(spiral, (t) => (Math.round(t * count) % 7 === 0 ? [0.0285, 0.0285] : [0.0265, 0.0255]), 7)
  links(boss, 7, 7, (link, bound) => {
    const p = spiral[Math.min(count, link)]!, x = p[0], y = p[1] - centre
    if (scoop(x, y) + (random() - 0.5) * 0.35 > 0.5) return WORN[link % 3]!
    // One wedge was rebound in red cord after it split.
    return bound ? (x < -0.16 && y > 0.02 && y < 0.3 ? BINDING : RAFFIA) : STRAW[Math.floor(link / 7) * 5 % 4]!
  })
  f.add(trunk, boss, STRAW[0])
  f.add(trunk, streak(tube(Array.from({ length: 41 }, (_, i): V3 => { const q = i / 40 * TAU; return [cos(q) * 0.495, centre + sin(q) * 0.495, 0.165] }), () => [0.085, 0.021], 8, 5, [0, 0, 1]), 8, ASH, random), ASH[1])
  for (let i = 0; i < 11; i++) {
    const q = i / 11 * TAU + 0.2 + random() * 0.12, x = cos(q), y = sin(q)
    f.add(trunk, tube(curve([[x * 0.44, centre + y * 0.44, 0.262], [x * 0.5, centre + y * 0.5, 0.268], [x * 0.526, centre + y * 0.526, 0.17], [x * 0.49, centre + y * 0.49, 0.07]], 9), () => [0.019, 0.006], 6, 4, [-y, x, 0]), i % 4 === 1 ? BINDING : HIDE)
  }
  // Salvaged enamel keeps the rim from splitting. Nobody found enough to go all the way round.
  for (const [a0, a1, surface] of [[0.5, 1.28, ENAMEL], [1.98, 2.42, ENAMEL_OLD], [3.5, 4.52, ENAMEL], [5.25, 5.62, M.TERRA]] as const) {
    f.add(trunk, shell(Math.ceil((a1 - a0) * 9), 4, (u, v) => {
      const q = lerp(a0, a1, u), e = lerp(-0.5, 1.45, v), r = 0.498 + cos(e) * 0.029
      return [cos(q) * (r - 0.02 * smooth(0.6, 1, v)), centre + sin(q) * (r - 0.02 * smooth(0.6, 1, v)), 0.222 + sin(e) * 0.056]
    }, { thick: 0.007, inside: [0, centre, 0.16] }), surface)
    for (const q of [a0 + 0.07, a1 - 0.07]) bolt(trunk, [cos(q) * 0.506, centre + sin(q) * 0.506, 0.272], [cos(q) * 0.4, sin(q) * 0.4, 0.8], 0.0085)
  }
  // Three scales of hauler hide guard the winch below, scratched by everything that fell short.
  for (const [x, drop, wide, surface] of [[-0.215, -0.33, 0.25, ENAMEL_OLD], [0.215, -0.335, 0.25, ENAMEL], [0, -0.35, 0.3, ENAMEL]] as const) {
    f.add(trunk, shell(9, 8, (u, v) => {
      const k = u * 2 - 1, px = x + k * wide / 2 * (1 - 0.34 * v ** 2.2) + x * 0.12 * (1 - v), py = drop + 0.1 - v * 0.27 - 0.045 * (1 - k * k) * v
      const over = Math.max(0, Math.hypot(px, py) - 0.44)
      return [px, centre + py, face(px * 0.9, py * 0.72) + 0.037 + (x ? 0 : 0.017) + 0.022 * (1 - k * k) - over * 0.3]
    }, { thick: 0.011, inside: [0, centre - 0.2, 0], paint: (_u, v) => (v < 0.13 ? HUSK_TIP : x === 0 && v > 0.42 && v < 0.5 ? M.TERRA : undefined) }), surface)
    for (const k of [-0.7, 0.7]) bolt(trunk, [x * 1.1 + k * wide / 2, centre + drop + 0.083, face(x + k * wide / 2, drop + 0.08) + 0.05 + (x ? 0 : 0.017)], [k * 0.2, 0.1, 1], 0.0095)
  }
  // A baldric from shoulder to hip, polished by the hands that drag the machine back upright.
  const strap = Array.from({ length: 17 }, (_, i): V3 => {
    const t = i / 16, x = lerp(0.37, -0.45, t) + 0.05 * sin(t * PI), y = lerp(0.36, -0.2, t) - 0.045 * sin(t * PI), r = Math.hypot(x, y)
    return [x, centre + y, face(x, y) + 0.022 + 0.018 * smooth(0.4, 0.5, r)]
  })
  f.add(trunk, tube(strap, () => [0.031, 0.0075], 8, 5, [0.55, 0.83, 0]), HIDE)
  f.add(trunk, block(0.046, 0.04, 0.007, 0.007), M.BRONZE, at(strap[4]![0], strap[4]![1], strap[4]![2] + 0.008, 0, 0, 0.6))
  f.add(trunk, block(0.025, 0.022, 0.009, 0.004), HIDE, at(strap[4]![0], strap[4]![1], strap[4]![2] + 0.008, 0, 0, 0.6))
  for (const i of [7, 9, 11, 13]) bolt(trunk, [strap[i]![0], strap[i]![1], strap[i]![2] + 0.006], [0, 0, 1], 0.0085)

  // An indigo patch over an old split, held by big uneven stitches.
  const patchAt = (u: number, v: number): V3 => {
    const x = -0.13 + (u - 0.5) * 0.2 + (v - 0.5) * 0.05, y = 0.285 + (v - 0.5) * 0.17 - (u - 0.5) * 0.07
    return [x, centre + y, face(x, y) + 0.021 + 0.004 * sin(u * 9 + v * 7)]
  }
  f.add(trunk, shell(7, 6, patchAt, { thick: 0.007, inside: [0, centre, 0], bevel: 0.002 }), M.INDIGO)
  f.detail(() => {
    for (let i = 0; i < 18; i++) {
      const k = i / 18 * 4, side = Math.floor(k), t = k - side + 0.09, [u, v] = ([[t, 0], [1, t], [1 - t, 1], [0, 1 - t]] as const)[side]!
      const a = patchAt(lerp(0.5, u, 0.8), lerp(0.5, v, 0.8)), b = patchAt(lerp(0.5, u, 1.16), lerp(0.5, v, 1.16))
      f.add(trunk, tube([[a[0], a[1], a[2] + 0.004], [(a[0] + b[0]) / 2, (a[1] + b[1]) / 2, (a[2] + b[2]) / 2 + 0.009], [b[0], b[1], b[2] + 0.002]], 0.0042, 4), M.CHALK)
    }
    // Straws standing out of the worn places.
    for (let i = 0; i < 54; i++) {
      const [cx, cy] = i % 3 ? [-0.07, 0.05] : [0.13, -0.12], q = random() * TAU, r = 0.05 + random() * 0.075, x = cx! + cos(q) * r, y = cy! + sin(q) * r, z = face(x, y), l = 0.025 + random() * 0.045
      f.add(trunk, bar([x, centre + y, z - 0.01], [x + cos(q) * l * 0.8, centre + y + sin(q) * l * 0.8 - l * 0.35, z + l * 0.9], 0.0026, 0.0012, 3, 0), STRAW[i % 3]!)
    }
  })
  // Yesterday's arrows, and two that only left their shafts.
  const shots: readonly (readonly [number, number, number, number, number])[] = [
    [-0.1, 0.07, 0.12, 0.1, 1], [-0.03, 0.02, -0.16, 0.2, 1], [0.15, -0.1, 0.24, -0.04, 1], [-0.34, -0.06, -0.3, 0.16, 1], [0.32, 0.03, 0.12, 0.05, 0], [0.03, 0.2, 0.05, -0.14, 0],
  ]
  for (const [x, y, lean, rise, whole] of shots) {
    const z = face(x, y) - 0.02, long = whole ? 0.4 : 0.11, n = Math.hypot(lean, rise, 1), d: V3 = [lean / n, rise / n, 1 / n]
    const tip = (t: number): V3 => [x + d[0] * t, centre + y + d[1] * t, z + d[2] * t]
    f.add(trunk, bar(tip(0), tip(long), 0.0062, 0.0062, 6, 0), ASH[2])
    if (!whole) continue
    f.add(trunk, bar(tip(long - 0.005), tip(long + 0.012), 0.0078, 0.0078, 6, 0), M.BRONZE)
    const turn = new THREE.Matrix4().makeRotationFromQuaternion(new THREE.Quaternion().setFromUnitVectors(new THREE.Vector3(0, 0, 1), new THREE.Vector3(...d))).setPosition(...tip(0))
    for (let k = 0; k < 3; k++) f.add(trunk, plate([[0.28, 0.005], [0.3, 0.033], [0.385, 0.038], [0.375, 0.005]], 0.0025, 0.0006), k ? M.MADDER : M.CHALK,
      turn.clone().multiply(new THREE.Matrix4().makeRotationZ(k / 3 * TAU + x * 9)).multiply(new THREE.Matrix4().makeRotationY(-PI / 2)))
  }

  // ---- back: the winch frame, a charge cell and its leads --------------------------------------------
  for (const s of [-1, 1]) {
    f.add(trunk, tube(curve([[s * 0.2, Y(1.46), -0.2], [s * 0.21, Y(1.3), -0.4], [s * 0.21, Y(REEL.y), REEL.z], [s * 0.2, Y(0.95), -0.36], [s * 0.16, Y(0.85), -0.2]], 16), () => [0.012, 0.026], 8, 4, [1, 0, 0]), M.GRAPHITE)
    f.add(trunk, hoop([s * 0.19, Y(REEL.y), REEL.z], [s * 9, Y(REEL.y), REEL.z], [[0, 0.018], [0.036, 0.018], [0.036, 0.042], [0, 0.042]], 14), M.BRONZE)
    f.add(trunk, tube(curve([[s * 0.06, Y(0.86), -0.26], [s * 0.15, Y(0.8), -0.32], [s * 0.14, Y(0.7), -0.24], [s * 0.07, Y(0.62), -0.13]], 12), 0.011, 6), M.RUBBER)
  }
  f.add(trunk, turned([0, Y(0.8), -0.315], [0, 9, -0.315], [[0, 0.04], [0.015, 0.058], [0.05, 0.058], [0.05, 0.05], [0.15, 0.05], [0.15, 0.058], [0.185, 0.058], [0.2, 0.035]], 16), M.GRAPHITE)
  f.add(trunk, hoop([0, Y(0.858), -0.315], [0, 9, -0.315], [[0, 0.046], [0.084, 0.046], [0.084, 0.053], [0, 0.053]], 18, 0), M.LIGHT)
  for (let i = 0; i < 4; i++) f.add(trunk, bar([cos(i / 4 * TAU + 0.78) * 0.056, Y(0.85), -0.315 + sin(i / 4 * TAU + 0.78) * 0.056], [cos(i / 4 * TAU + 0.78) * 0.056, Y(0.95), -0.315 + sin(i / 4 * TAU + 0.78) * 0.056], 0.006, 0.006, 6, 0), M.BRONZE)
  const reel = B.reel
  f.add(reel, bar([-0.235, 0, 0], [0.235, 0, 0], 0.018, 0.018, 12), M.STEEL)
  f.add(reel, bar([-0.15, 0, 0], [0.15, 0, 0], 0.066, 0.066, 16), ASH[1])
  for (const s of [-1, 1]) {
    f.add(reel, hoop([s * 0.15, 0, 0], [s * 9, 0, 0], [[0, 0.02], [0.014, 0.02], [0.014, 0.115], [0, 0.115]], 24), M.COPPER)
    f.add(reel, coil([s * 0.055, 0, 0], [s * 0.145, 0, 0], 0.075, 6, 0.0085, 5, 14), M.HEMP)
  }
  f.add(reel, plate(gear(0.13, 16, 0.024), 0.014, 0.002, [[0.07, 0, 0.02], [-0.07, 0, 0.02], [0, 0.07, 0.02], [0, -0.07, 0.02]]), M.BRONZE, at(0.182, 0, 0, 0, PI / 2, 0))
  f.add(trunk, tube(curve([[0.182, Y(REEL.y) + 0.24, REEL.z + 0.11], [0.182, Y(REEL.y) + 0.18, REEL.z + 0.045], [0.182, Y(REEL.y) + 0.118, REEL.z + 0.012]], 8), () => [0.008, 0.012], 6, 4, [1, 0, 0]), M.STEEL)

  // ---- levers, hauling cords and the river stones in their nets ---------------------------------------
  for (const side of [0, 1]) {
    const arm = B.arm + side
    pole(arm, [[-ARM.horn - 0.03, 0.004, 0], [0.18, 0, 0], [0.5, 0.014, 0], [ARM.out + 0.03, 0, 0]], 0.04, 0.026, 9)
    f.add(arm, hoop([0, 0, -0.056], [0, 0, 1], [[0, 0.021], [0.112, 0.021], [0.112, 0.06], [0, 0.06]], 16), M.BRONZE)
    f.add(arm, hoop([0.07, 0, 0], [1, 0, 0], [[0, 0.03], [0.1, 0.03], [0.1, 0.045], [0, 0.046]], 12, 0.002), IRON)
    wrap(arm, [0.43, 0.01, 0], [0.55, 0.01, 0], 0.032, 9, 0.008, side ? BINDING : M.INDIGO)
    f.add(arm, hoop([ARM.out, 0, 0], [9, 0, 0], [[-0.02, 0.022], [0.02, 0.022], [0.02, 0.034], [-0.02, 0.034]], 12, 0.002), IRON)
    f.add(arm, tube(Array.from({ length: 13 }, (_, i): V3 => { const q = i / 12 * TAU; return [ARM.out + cos(q) * 0.021, -0.045 + sin(q) * 0.021, 0] }), 0.0058, 6), M.STEEL)
    // A short rag on each lever shows how fast it is moving.
    f.add(arm, shell(2, 5, (u, v) => [0.58 + u * 0.085 + v * 0.02 * sin(u * 5), -0.02 - v * 0.19 + 0.02 * u, 0.02 + 0.03 * sin(v * 4 + u * 2)], { thick: 0.004, inside: [0.6, -0.1, -1], bevel: 0.001, paint: (_u, v) => (v > 0.68 && v < 0.84 ? M.CHALK : undefined) }), side ? M.MADDER : M.INDIGO)
    f.add(B.haul + side, bar([0, 0, 0], [1, 0, 0], 0.0095, 0.0095, 6, 0), M.HEMP)
    f.add(B.rope + side, bar([0, 0, 0], [1, 0, 0], 0.012, 0.012, 7, 0), M.HEMP)

    const stone = B.stone + side, r = STONE_R
    f.add(stone, pebble(r, random, 0.88), RIVERSTONE[side]!)
    wrap(stone, [-r - 0.055, 0, 0], [-r - 0.005, 0, 0], 0.014, 4, 0.009, side ? BINDING : M.INDIGO)
    for (let k = 0; k < 6; k++) {
      const path: V3[] = []
      for (let i = 0; i <= 8; i++) {
        const t = i / 8 * PI, q = k / 6 * TAU + (k % 2 ? 1 : -1) * 0.42 * sin(t * 2), w = r * 1.045
        path.push([-cos(t) * w, sin(t) * cos(q) * w, sin(t) * sin(q) * w * 0.97])
      }
      f.add(stone, tube(path, 0.0068, 4), M.HEMP)
    }
    f.add(stone, tube(Array.from({ length: 19 }, (_, i): V3 => { const q = i / 18 * TAU; return [0.005, cos(q) * r * 1.06, sin(q) * r * 1.04] }), 0.0075, 5), BINDING)
  }

  // ---- madder sash under the boss ---------------------------------------------------------------------
  for (const [x, long, surface] of [[-0.075, 0.33, M.MADDER], [0.06, 0.25, M.INDIGO]] as const) {
    f.add(B.sash, shell(4, 8, (u, v) => [x + (u - 0.5) * 0.115 * (1 - 0.1 * v) + 0.012 * sin(v * 5), -v * long - (v > 0.9 ? (u > 0.5 ? 1 : 0) * 0.02 : 0), -0.09 + 0.018 * sin(u * 5 + v * 4) - 0.03 * v], { thick: 0.005, inside: [0, -0.1, -1], bevel: 0.0012, paint: (u, v) => (v > 0.72 && v < 0.8 ? M.CHALK : v > 0.5 && v < 0.66 && Math.abs(u - 0.5) + Math.abs(v - 0.58) * 3 < 0.28 ? M.CHALK : undefined) }), surface)
  }

  // ---- neck and husk crown ------------------------------------------------------------------------------
  const crown = B.crown
  f.add(trunk, hoop([0, Y(1.6), 0], [0, 9, 0], [[0, 0.05], [0.05, 0.05], [0.05, 0.13], [0.03, 0.155], [0, 0.155]], 20), M.GRAPHITE)
  f.add(crown, coil([0, -0.05, 0], [0, 0.03, 0], 0.07, 3, 0.011, 6, 14), M.STEEL)
  f.add(crown, turned([0, -0.06, 0], [0, 9, 0], [[0, 0.04], [0.08, 0.04], [0.09, 0.085], [0.11, 0.112], [0.135, 0.112], [0.15, 0.08], [0.165, 0.06]], 20), M.BRONZE)
  f.add(crown, hoop([0, 0.075, 0], [0, 9, 0], [[0, 0.09], [0.012, 0.09], [0.012, 0.116], [0, 0.118]], 24, 0.002), BINDING)
  for (let i = 0; i < PETALS; i++) {
    const petal = B.petal + i, tall = 0.365 + (i % 2) * 0.03
    f.add(petal, bar([-0.045, 0, 0], [0.045, 0, 0], 0.0125, 0.0125, 8), M.STEEL)
    const broken = i === 4
    f.add(petal, shell(8, 12, (u, v) => {
      const k = u * 2 - 1, top = broken ? 0.8 : 1, t = v * top
      const wide = 0.077 * sin(PI * Math.min(0.97, 0.2 + 0.76 * t)) ** 0.75 * (broken && v > 0.85 ? 1 - 0.3 * k * (v - 0.85) * 6 : 1)
      const out = 0.006 + 0.165 * sin(Math.min(1, t * 1.02) * 2.35) ** 1 * (1 - 0.12 * t) + 0.055 * t ** 4
      return [k * wide, t * tall + (broken ? 0.02 * sin(k * 5) * smooth(0.9, 1, v) : 0), out - 0.034 * k * k * (1 - 0.4 * t) + 0.008 * smooth(0.25, 0, Math.abs(k))]
    }, { thick: 0.011, inside: [0, 0.17, -0.1], paint: (_u, v) => (v > 0.87 && !broken ? HUSK_TIP : HUSK) }), BLUSH)
    f.add(petal, tube(curve([[0, 0.0, 0.006], [0, 0.07, 0.062], [0, 0.13, 0.118]], 6), (t) => [0.012 * (1 - 0.5 * t), 0.008], 6), M.BRONZE)
    bolt(petal, [0, 0.115, 0.131], [0, -0.5, 1], 0.0085)
  }
  const core = WEAK_Y - NECK_Y
  f.add(crown, bar([0, 0.09, 0], [0, core - 0.07, 0], 0.03, 0.02, 10), M.BRONZE)
  f.add(B.lamp, turned([0, -0.095, 0], [0, 1, 0], [[0, 0.02], [0.02, 0.055], [0.05, 0.078], [0.095, 0.086], [0.14, 0.072], [0.17, 0.045], [0.19, 0.012]], 16, 0), LAMP)
  f.add(B.lamp, hoop([0, -0.007, 0], [0, 1, 0], [[0, 0.084], [0.014, 0.084], [0.014, 0.0885], [0, 0.0885]], 20, 0), WICK)
  for (let k = 0; k < 3; k++) {
    const q = k / 3 * TAU + 0.52
    f.add(crown, tube(Array.from({ length: 9 }, (_, i): V3 => { const t = i / 8 * PI, r = sin(t) * 0.1; return [sin(q) * r, core - cos(t) * 0.105, cos(q) * r] }), 0.0052, 5), M.BRONZE)
  }
  return f.build()
}

/** A water-worn stone, flattened a little. */
function pebble(r: number, random: () => number, flat: number): Solid {
  const part = turned([0, -r, 0], [0, 1, 0], Array.from({ length: 9 }, (_, i): V2 => [r * (1 - cos((i + 0.5) / 9 * PI)), r * sin((i + 0.5) / 9 * PI)]), 13, 0)
  const a = random() * 6, b = random() * 6
  for (let i = 0; i < part.p.length; i += 3) {
    const [x, y, z] = [part.p[i]! / r, part.p[i + 1]! / r, part.p[i + 2]! / r], k = 1 + 0.09 * sin(x * 2.6 + a + y) + 0.08 * sin(z * 3.1 + b - y * 2)
    part.p[i] = x * r * k; part.p[i + 1] = y * r * k; part.p[i + 2] = z * r * k * flat
  }
  return part
}
