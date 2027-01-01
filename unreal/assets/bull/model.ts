/**
 * The Alpha Bellow-Bull, modelled in code. Metres, x forward, y up, z to the animal's left.
 * The pose it is modelled in comes from BullPose.h, so there is one rig and it is the one the game runs. Parts that belong to
 * the trunk, neck and head are drawn where they stand (W). Limbs, folds and valves are drawn in the frame of their own bone.
 */
import { Color, Matrix4 } from 'three'
import * as F from '../../../apps/client/src/entities/reedbinder/forge'
import type { Solid, Surface, V2, V3 } from '../../../apps/client/src/entities/reedbinder/forge'
import * as M from '../../../apps/client/src/entities/reedbinder/materials'
import { inverse, kit, link, oval, stud, type Level } from './kit'

const { at, capsule, clamp, curve, lerp, makeRandom, round, smooth } = F, { sin, cos, PI, abs, sign } = Math, TAU = PI * 2
const paint = (hex: number, metal: number, rough: number, more: Partial<Surface> = {}): Surface => ({ color: new Color(hex), metal, rough, glow: 0, coat: 0, patina: 0, ...more })

/** Firebrick, oxblood glaze, black iron, old copper and oiled hide. */
export const OWN = {
  CLAY: paint(0xc8b592, 0, 0.62, { coat: 1 }), CLAY_DEEP: paint(0xa58f6c, 0, 0.66, { coat: 1 }), OXBLOOD: paint(0x7c2a1e, 0, 0.44, { coat: 1 }), TAR: paint(0x34302c, 0, 0.5, { coat: 1 }),
  IRON: paint(0x55534f, 0.62, 0.56), IRON_DARK: paint(0x302f2e, 0.5, 0.66), WORN: paint(0x8b867c, 0.95, 0.38),
  OLD_COPPER: paint(0xb4683f, 0.85, 0.42, { patina: 0.82 }), THROAT: paint(0xbd6c3c, 0.85, 0.4, { patina: 0.6 }), EMBER: paint(0x4a2415, 0.4, 0.7),
  HIDE: paint(0x754a2c, 0, 0.58), HIDE_DEEP: paint(0x3c2619, 0, 0.72), HIDE_EDGE: paint(0x9c6a3c, 0, 0.52),
  BRASS: paint(0xd0a048, 1, 0.3, { patina: 0.1 }), FIRE: paint(0xff7a20, 0, 0.6, { glow: 1.4 }), VALVE_LAMP: paint(0xffb040, 0, 0.35, { glow: 2.4 }), EYE: paint(0x3fe0cc, 0, 0.35, { glow: 2.2 }),
}
/** How the shader treats them: which are hide, and how strongly each answers the throat's heat. */
export const HIDES = ['HIDE', 'HIDE_DEEP', 'HIDE_EDGE'], HEATS: Record<string, number> = { EMBER: 1, THROAT: 0.34 }
const O = OWN
export const SURFACES: readonly (readonly [string, Surface])[] = [...Object.entries(O), ...(['STEEL', 'BRUSHED', 'BRONZE', 'RUBBER', 'CABLE_RUST', 'CABLE_TEAL', 'HEMP', 'CHALK', 'WOOD'] as const).map((n) => [n, M[n]] as const)]

/** Same order as EBone in BullPose.h. */
const BODY = 0, RUMP = 1, NECK = 2, HEAD = 3, JAW = 4, RING = 5, EAR = 6, LOUVRE = 8, CAP = 14, NECKRAM = 17, TAIL = 21, LEG = 25, LEGS = 10, FLANK = 65, RIDGES = 6, FLANKS = 11
export const BONES = FLANK + 2 * FLANKS
const UPPER = [0.73, 0.71], LOWER = [0.70, 0.71]
const HX = 0.60, HY = 0.50, ROOT: V3 = [-0.22, 1.68, 0.56]
interface Node { bone: number; p: V3 }
const node = (bone: number, x: number, y: number, z: number): Node => ({ bone, p: [x, y, z] })

export function buildBull(rest: readonly Matrix4[], level: Level): ReturnType<F.Forge['build']> {
  const f = new F.Forge(rest), random = makeRandom(0xb0115), undo = rest.map(inverse), { few, turned, hoop, bar, tube, shell, plate, block } = kit(level)
  const near = (make: () => void): void => { if (level === 0) make() }, middling = (make: () => void): void => { if (level < 2) make() }
  /** Draws a part where it stands in the modelled pose. */
  const W = (bone: number, p: Solid, s: Surface, place?: Matrix4): void => f.add(bone, p, s, place ? undo[bone]!.clone().multiply(place) : undo[bone]!)
  const put = (bone: number, world: boolean, p: Solid, s: Surface): void => (world ? W(bone, p, s) : f.add(bone, p, s))
  const rivet = (bone: number, world: boolean, p: V3, n: V3, r: number, s: Surface = O.WORN): void => near(() => put(bone, world, stud(p, n, [[-0.005, r], [r * 0.55, r * 0.84], [r * 0.95, 0]], 0.9), s))
  const nut = (bone: number, world: boolean, p: V3, n: V3, r: number, s: Surface = M.BRUSHED): void => near(() => put(bone, world, stud(p, n, [[-0.004, r * 1.5], [r * 0.3, r * 1.45], [r * 0.3, r * 1.02], [r * 1.15, r * 0.94], [r * 1.25, 0]], 0.3), s))
  const pipe = (nodes: readonly Node[], r: number, s: Surface, steps = 7, sides = 9): void => {
    const count = (nodes.length - 1) * (level ? 4 : steps), per = level ? 4 : steps, path = curve(nodes.map((n) => n.p), count)
    f.weld(tube(path, r, sides), s, (x, y, z) => {
      let best = 0, d = Infinity
      for (let i = 0; i <= count; i++) { const q = path[i]!, e = (q[0] - x) ** 2 + (q[1] - y) ** 2 + (q[2] - z) ** 2; if (e < d) { d = e; best = i } }
      const k = Math.min(nodes.length - 2, Math.floor(best / per)); return [nodes[k]!.bone, nodes[k + 1]!.bone, smooth(0, 1, best / per - k)]
    })
  }
  const collar = (bone: number, world: boolean, a: V3, n: V3, r: number, w: number, s: Surface = M.BRONZE, sides = 16): void => middling(() => put(bone, world, hoop([a[0] - n[0] * w / 2, a[1] - n[1] * w / 2, a[2] - n[2] * w / 2], [a[0] + n[0], a[1] + n[1], a[2] + n[2]], [[0, r * 0.9], [w, r * 0.9], [w, r + 0.012], [w * 0.72, r + 0.02], [w * 0.28, r + 0.02], [0, r + 0.012]], sides, 0), s))
  /** A hydraulic ram between two bones that face each other along x. */
  const ram = (barrel: number, rod: number, r: number, lb: number, lr: number, tone: Surface): void => {
    f.add(barrel, turned([0, 0, 0], [1, 0, 0], [[0.02, r * 0.6], [0.045, r], [lb - 0.05, r], [lb - 0.05, r * 1.22], [lb - 0.008, r * 1.22], [lb, r * 0.7]], 18), O.IRON); collar(barrel, false, [lb * 0.34, 0, 0], [1, 0, 0], r, 0.05, tone, 18); near(() => { for (let k = 0; k < 5; k++) { const q = k / 5 * TAU; nut(barrel, false, [lb - 0.008, cos(q) * r * 0.92, sin(q) * r * 0.92], [1, 0, 0], 0.006) } })
    f.add(rod, turned([0, 0, 0], [1, 0, 0], [[0.02, r * 0.56], [lr, r * 0.56]], 14, 0), M.STEEL); f.add(rod, turned([0, 0, 0], [1, 0, 0], [[0.02, r * 0.95], [0.07, r * 0.95], [0.085, r * 0.58]], 14, 0), M.BRUSHED)
    for (const b of [barrel, rod]) f.add(b, turned([0, 0, -r * 0.85], [0, 0, 1], [[0, r * 0.8], [0.006, r * 0.95], [r * 1.7 - 0.006, r * 0.95], [r * 1.7, r * 0.8]], 14, 0), M.BRONZE)
    near(() => f.add(barrel, F.tube([[0.06, r * 1.1, 0], [lb * 0.5, r * 1.3, 0.004], [lb - 0.06, r * 1.15, 0]], 0.0075, 6), O.OLD_COPPER))
  }
  const S2 = [1, -1] as const

  // ================================================================== trunk: a pressure vessel in a cast cradle
  W(BODY, turned([-0.80, 1.70, 0], [1.10, 1.74, 0], [[0, 0.34], [0.05, 0.44], [0.14, 0.475], [1.16, 0.475], [1.36, 0.49], [1.62, 0.47], [1.80, 0.38], [1.88, 0.26]], 36), O.IRON_DARK)
  for (const [x, r] of [[-0.62, 0.478], [0.94, 0.462]] as const) { collar(BODY, true, [x, 1.70, 0], [1, 0.02, 0], r, 0.075, O.IRON, 36); near(() => { for (let k = 0; k < 20; k++) { const q = (k + 0.5) / 20 * TAU; rivet(BODY, true, [x, 1.70 + cos(q) * (r + 0.019), sin(q) * (r + 0.019)], [0, cos(q), sin(q)], 0.0125) } }) }
  for (const s of S2) {
    // Two deep sills carry everything, with skids under them for when it goes down.
    W(BODY, tube([[-0.78, 1.20, 0.27 * s], [-0.5, 1.15, 0.33 * s], [0.5, 1.15, 0.36 * s], [0.95, 1.22, 0.34 * s], [1.10, 1.34, 0.28 * s]], () => [0.062, 0.04], 8, 4.5, [0, 1, 0]), O.IRON)
    W(BODY, tube([[-0.72, 1.16, 0.24 * s], [-0.60, 1.00, 0.25 * s], [-0.45, 0.955, 0.26 * s], [0.62, 0.955, 0.27 * s], [0.80, 1.01, 0.27 * s], [0.95, 1.19, 0.28 * s]], () => [0.024, 0.034], 8, 4, [0, 1, 0]), O.WORN)
    for (const x of [-0.42, -0.05, 0.32, 0.68]) { middling(() => W(BODY, bar([x, 0.97, 0.26 * s], [x + 0.05, 1.13, 0.33 * s], 0.019, 0.019, 8), O.IRON)); nut(BODY, true, [x + 0.05, 1.15, (0.395 + (x > 0.5 ? -0.005 : 0)) * s], [0, 0, s], 0.014) }
    // Fire door louvers over the ash pan: a slow glow under the belly.
    W(BODY, block(0.42, 0.055, 0.008), O.FIRE, at(0.04, 1.055, 0.205 * s)); for (let k = 0; k < (level > 1 ? 5 : 12); k++) W(BODY, block(0.011, 0.075, 0.016, 0.004), O.IRON_DARK, at(lerp(-0.38, 0.46, k / (level > 1 ? 4 : 11)), 1.055, 0.222 * s, 0, 0, 0.16))
    for (const y of [0.985, 1.125]) W(BODY, block(0.46, 0.014, 0.022, 0.004), O.IRON, at(0.04, y, 0.216 * s))
    // Steam main along the flank, lagged with hemp where a hand might touch it.
    middling(() => { W(BODY, tube(curve([[-0.78, 1.40, 0.36 * s], [-0.5, 1.30, 0.47 * s], [0.1, 1.28, 0.49 * s], [0.52, 1.31, 0.50 * s], [0.72, 1.45, 0.47 * s]], 16), 0.034, 10), O.OLD_COPPER); for (const x of [-0.3, 0.3]) collar(BODY, true, [x, 1.283, 0.486 * s], [1, 0, 0], 0.034, 0.05) })
    near(() => { W(BODY, F.coil([-0.12, 1.282, 0.489 * s], [0.14, 1.279, 0.491 * s], 0.039, 15, 0.0095, 5, 10), M.HEMP); W(BODY, F.tube(curve([[-0.7, 1.26, 0.36 * s], [-0.2, 1.215, 0.43 * s], [0.3, 1.235, 0.44 * s], [0.9, 1.30, 0.36 * s]], 18), 0.013, 6), s > 0 ? M.CABLE_TEAL : M.CABLE_RUST); W(BODY, F.tube(curve([[-0.7, 1.24, 0.35 * s], [-0.15, 1.19, 0.425 * s], [0.34, 1.21, 0.435 * s], [0.9, 1.28, 0.35 * s]], 18), 0.010, 6), M.RUBBER) })
  }
  W(BODY, block(0.50, 0.05, 0.235), O.IRON_DARK, at(0.04, 0.975, 0)); W(BODY, shell(14, 12, (u, v) => { const k = u * 2 - 1, x = lerp(0.98, -0.72, v); return [x, 1.145 - 0.03 * sin(v * PI) + 0.13 * abs(k) ** 3, k * 0.40] }, { thick: 0.03, inside: [0.1, 1.7, 0], bevel: 0.012 }), O.IRON_DARK)
  for (const x of [-0.6, -0.1, 0.4, 0.86]) W(BODY, bar([x, 1.16, -0.35], [x, 1.16, 0.35], 0.036, 0.036, 10), O.IRON)
  // Apron between the forelegs: cracked firebrick in an iron frame.
  W(BODY, shell(12, 9, (u, v) => { const k = u * 2 - 1; return [1.13 + 0.07 * sin(v * PI) - 0.17 * k * k - 0.10 * (1 - v) ** 2, lerp(1.02, 1.36, v) + 0.02 * k * k, k * lerp(0.25, 0.42, v)] }, { thick: 0.035, inside: [0.5, 1.3, 0], paint: (u, v) => (abs(v - 0.42 - 0.5 * abs(u - 0.5)) < 0.12 ? O.OXBLOOD : undefined) }), O.CLAY_DEEP)
  for (const s of S2) for (const [y, z, x] of [[1.07, 0.18, 1.09], [1.32, 0.33, 1.105]] as const) rivet(BODY, true, [x, y, z * s], [0.95, 0, 0.3 * s], 0.017, M.BRONZE)

  // ---- the hump: overlapping lames, highest over the shoulders, parted down the middle for the stacks
  const ridge = (x: number): number => x > 0.42 ? 2.78 - 1.05 * (x - 0.42) ** 2 : 2.78 - 0.36 * (0.42 - x) ** 2, broad = (x: number): number => 0.61 - 0.33 * clamp(x - 0.5, 0, 1) ** 1.2 - 0.12 * clamp(0.1 - x, 0, 1)
  const hem = (x: number): number => lerp(2.255, 1.93, smooth(0.36, 0.60, x))
  const lame = (x0: number, x1: number, lift: number, tone: Surface, band?: (u: number, v: number) => Surface | undefined): void => {
    for (const s of S2) {
      W(BODY, shell(13, 7, (u, v) => {
        const x = lerp(x0, x1, v) - 0.055 * (1 - u) ** 2, flare = 0.062 * v ** 2.2 + 0.016 * smooth(0.3, 0, v), crest = 0.05 * smooth(0.34, 0.06, u), top = ridge(x) + lift + flare + crest, low = hem(x) + lift * 0.4 - 0.05 * sin(v * PI), q = lerp(0.13, PI / 2, u), z = broad(x) * (1 + lift * 0.8) * sin(q) ** 0.82 + flare * 0.9 * u
        return [x, low + (top - low) * cos(q * 0.985) ** 0.72, z * s]
      }, { thick: 0.034, bevel: 0.013, inside: [0.1, 1.6, 0], ...(band ? { paint: band } : {}) }), tone)
      for (const u of [0.42, 0.72, 0.93]) { const v = 0.80, x = lerp(x0, x1, v) - 0.055 * (1 - u) ** 2, q = lerp(0.13, PI / 2, u), flare = 0.062 * v ** 2.2, top = ridge(x) + lift + flare + 0.05 * smooth(0.34, 0.06, u), low = hem(x) + lift * 0.4 - 0.029, z = broad(x) * (1 + lift * 0.8) * sin(q) ** 0.82 + flare * 0.9 * u; rivet(BODY, true, [x, low + (top - low) * cos(q * 0.985) ** 0.72, z * s], [0.05, cos(q), sin(q) * s], 0.0165, M.BRONZE) }
    }
  }
  const edge = (_u: number, v: number): Surface | undefined => (v > 0.70 ? O.OXBLOOD : undefined)
  lame(-0.46, -0.82, -0.05, O.CLAY_DEEP); lame(-0.14, -0.53, -0.032, O.CLAY, edge); lame(0.20, -0.21, -0.014, O.CLAY_DEEP); lame(0.56, 0.12, 0.004, O.CLAY, edge); lame(0.88, 0.47, 0.018, O.CLAY_DEEP); lame(1.18, 0.79, 0.026, O.OXBLOOD, (_u, v) => (v > 0.62 ? O.CLAY : undefined))
  // Spine casting and the three stacks, with lids that lift on the breath.
  W(BODY, tube(curve([[1.12, 2.24, 0], [0.84, 2.58, 0], [0.42, 2.74, 0], [0, 2.67, 0], [-0.5, 2.46, 0], [-0.84, 2.20, 0]], 22), (t) => [0.085, 0.105 - 0.02 * t], 8, 4, [0, 0, 1]), O.IRON_DARK)
  for (let k = 0; k < 3; k++) {
    const hx = 0.56 - 0.34 * k, hy = 2.90 - 0.03 * k - 0.025 * k * k, x = hx - 0.095, r = 0.092 - 0.008 * k, foot = ridge(x) - 0.14
    W(BODY, hoop([x, foot, 0], [x, 4, 0], [[0, r * 1.5], [0.10, r * 1.12], [hy - foot - 0.075, r], [hy - foot - 0.055, r * 1.2], [hy - foot - 0.012, r * 1.2], [hy - foot - 0.012, r * 0.82], [0, r * 0.82]], 22), O.OLD_COPPER); W(BODY, turned([x, foot + 0.12, 0], [x, 4, 0], [[0, r * 0.84], [0.02, r * 0.84]], 14, 0), O.EMBER)
    collar(BODY, true, [x, foot + 0.165, 0], [0, 1, 0], r, 0.035, O.IRON, 20)
    f.add(CAP + k, turned([-0.095, 0.0, 0], [-0.095, 1, 0], [[0, r * 1.24], [0.014, r * 1.24], [0.034, r * 0.9], [0.046, r * 0.34], [0.066, r * 0.3], [0.072, r * 0.16]], 22), O.IRON); f.add(CAP + k, block(0.05, 0.012, 0.028), O.IRON, at(-0.01, 0.006, 0)); f.add(CAP + k, bar([0.01, 0, -0.045], [0.01, 0, 0.045], 0.014, 0.014, 8), M.STEEL); middling(() => f.add(CAP + k, turned([0.03, 0.01, 0], [1, 0.3, 0], [[0, 0.012], [0.04, 0.012], [0.04, 0.032], [0.075, 0.032]], 10, 0), O.WORN))
  }

  // ---- what each chamber is bolted to
  for (const s of S2) {
    const ring = oval(HX + 0.05, HY + 0.05, level ? 20 : 40), frame: Solid = plate(ring, 0.05, 0.012)
    W(BODY, frame, O.IRON, at(ROOT[0], ROOT[1], 0.525 * s)); W(BODY, block(HX * 0.9, HY * 0.84, 0.12), O.IRON_DARK, at(ROOT[0], ROOT[1], 0.40 * s))
    near(() => { for (let k = 0; k < 22; k++) { const [x, y] = oval(HX + 0.024, HY + 0.024, 22)[k]!; nut(BODY, true, [ROOT[0] + x, ROOT[1] + y, 0.552 * s], [0, 0, s], 0.0115) } })
    for (const [x, y] of [[0.3, 0.585], [-0.3, 0.585], [0.3, -0.585], [-0.3, -0.585]] as const) W(BODY, hoop([ROOT[0] + x + 0.022 * s, ROOT[1] + y, 0.44 * s], [ROOT[0] + x + 0.022 * s, ROOT[1] + y, 9 * s], [[0, 0.022], [0.17, 0.022], [0.17, 0.05], [0.14, 0.05], [0.13, 0.042], [0, 0.042]], 14, 0), M.BRONZE)
  }

  // ================================================================== haunches
  W(RUMP, turned([-0.70, 1.72, 0], [-2.16, 1.80, 0], [[0, 0.34], [0.05, 0.43], [0.30, 0.47], [0.78, 0.46], [1.08, 0.41], [1.28, 0.31], [1.40, 0.17], [1.44, 0.10]], 34), O.IRON_DARK)
  for (const [x, y, r] of [[-1.02, 1.738, 0.472], [-1.56, 1.767, 0.452]] as const) { collar(RUMP, true, [x, y, 0], [-1, 0.055, 0], r, 0.07, O.IRON, 34); near(() => { for (let k = 0; k < 28; k++) { const q = k / 28 * TAU; rivet(RUMP, true, [x, y + cos(q) * (r + 0.019), sin(q) * (r + 0.019)], [0, cos(q), sin(q)], 0.0125) } }) }
  for (const s of S2) { W(RUMP, tube([[-0.76, 1.24, 0.27 * s], [-1.3, 1.24, 0.34 * s], [-1.85, 1.36, 0.26 * s], [-2.08, 1.56, 0.14 * s]], () => [0.06, 0.04], 8, 4.5, [0, 1, 0]), O.IRON) }
  W(RUMP, shell(14, 9, (u, v) => { const k = u * 2 - 1, x = lerp(-0.84, -1.98, v); return [x, lerp(1.10, 1.44, smooth(0.55, 1, v)) - 0.03 * sin(v * PI) + 0.20 * abs(k) ** 2.6, k * lerp(0.37, 0.27, v)] }, { thick: 0.03, inside: [-1.4, 1.7, 0], bevel: 0.012 }), O.IRON); for (const x of [-1.05, -1.45, -1.75]) collar(RUMP, true, [x, 1.75, 0], [-1, 0.055, 0], x < -1.6 ? 0.425 : 0.474, 0.05, O.IRON, 30)
  W(RUMP, turned([-2.06, 1.785, 0], [-9, 2.1, 0], [[0, 0.33], [0.03, 0.335], [0.055, 0.31], [0.07, 0.24], [0.085, 0.10]], 30), O.CLAY_DEEP); W(RUMP, hoop([-2.055, 1.785, 0], [-9, 2.1, 0], [[0, 0.30], [0.05, 0.31], [0.05, 0.36], [0, 0.37]], 30), O.IRON); for (let k = 0; k < 12; k++) { const q = (k + 0.5) / 12 * TAU; rivet(RUMP, true, [-2.108, 1.787 + cos(q) * 0.335, sin(q) * 0.335], [-1, 0.04, 0], 0.013, M.BRONZE) }
  // Ash grate, low on the stern.
  W(RUMP, block(0.012, 0.085, 0.20, 0.004), O.IRON_DARK, at(-2.118, 1.635, 0)); W(RUMP, block(0.006, 0.062, 0.175, 0.002), O.FIRE, at(-2.130, 1.635, 0))
  for (let k = 0; k < 7; k++) W(RUMP, block(0.012, 0.075, 0.010, 0.003), O.IRON, at(-2.137, 1.635, lerp(-0.165, 0.165, k / 6))); for (const y of [1.555, 1.715]) W(RUMP, block(0.020, 0.014, 0.205, 0.004), O.IRON, at(-2.135, y, 0))
  for (const x of [-1.0, -1.45]) W(RUMP, bar([x, 1.20, -0.33], [x, 1.20, 0.33], 0.034, 0.034, 10), O.IRON)
  // Waist: a hide gaiter between the two halves, so the back can bend.
  { const n = level ? 4 : 7, p: V2[] = []; for (let k = 0; k <= n * 2; k++) p.push([k / (n * 2) * 0.24, k % 2 ? 0.475 : 0.425]); f.weld(turned([-0.60, 1.70, 0], [-0.84, 1.71, 0], p, 32, 0), O.HIDE_DEEP, (x) => [BODY, RUMP, smooth(-0.62, -0.82, x)]) }
  const croup = (x: number): number => 2.36 - 0.26 * (-0.9 - x) ** 1.0 * 0.5 - 0.34 * clamp(-1.3 - x, 0, 2) ** 1.6
  const scute = (x0: number, x1: number, lift: number, tone: Surface, band?: (u: number, v: number) => Surface | undefined): void => {
    W(RUMP, shell(20, 7, (u, v) => { const k = u * 2 - 1, x = lerp(x0, x1, v) + 0.05 * k * k, q = k * 1.42, w = lerp(0.53, 0.36, smooth(-1.0, -2.05, x)) * (1 + 0.03 * v), flare = 0.05 * v ** 2.2, top = croup(x) + lift + flare + 0.03 * smooth(0.2, 0, abs(k)), low = lerp(1.90, 1.74, smooth(-1.3, -2.0, x)); return [x, top - (top - low) * (1 - cos(q)) ** 1.15, sign(q) * (abs(sin(q)) ** 0.85 * w + flare)] }, { thick: 0.032, bevel: 0.012, inside: [-1.4, 1.5, 0], ...(band ? { paint: band } : {}) }), tone)
    for (const k of [-0.86, -0.5, 0.5, 0.86]) { const v = 0.8, x = lerp(x0, x1, v) + 0.05 * k * k, q = k * 1.42, w = lerp(0.53, 0.36, smooth(-1.0, -2.05, x)) * 1.024, flare = 0.0306, top = croup(x) + lift + flare, low = lerp(1.90, 1.74, smooth(-1.3, -2.0, x)); rivet(RUMP, true, [x, top - (top - low) * (1 - cos(q)) ** 1.15 + 0.004, sign(q) * (abs(sin(q)) ** 0.85 * w + flare)], [0, cos(q), sin(q)], 0.0165, M.BRONZE) }
  }
  scute(-1.68, -2.10, -0.034, O.CLAY_DEEP); scute(-1.27, -1.78, -0.008, O.CLAY, edge); scute(-0.86, -1.37, 0.018, O.CLAY_DEEP)

  // ---- the tender's tools. A ladle on the left, tapping bars on the right, and the chain it drags them with.
  { const z = 0.60, y = 2.10
    middling(() => { W(RUMP, tube(curve([[-0.90, y + 0.03, z - 0.03], [-1.35, y + 0.01, z], [-1.78, y - 0.02, z - 0.05], [-1.96, y - 0.10, z - 0.10]], 14), 0.021, 9), O.IRON); W(RUMP, F.hoop([-2.04, y - 0.30, z - 0.14], [-2.04, 5, z - 0.14], [[0, 0.02], [0.02, 0.10], [0.19, 0.135], [0.205, 0.135], [0.205, 0.115], [0.03, 0.08], [0.02, 0.02]], few(20), 0), O.IRON_DARK) })
    near(() => { W(RUMP, F.turned([-2.04, y - 0.25, z - 0.14], [-2.04, 5, z - 0.14], [[0, 0.02], [0.02, 0.095], [0.03, 0.10], [0.034, 0.03]], 18, 0), O.CLAY_DEEP); W(RUMP, F.coil([-0.93, y + 0.029, z - 0.028], [-1.12, y + 0.021, z - 0.012], 0.025, 11, 0.0085, 5, 9), M.HEMP) })
    for (let i = 0; i < 4; i++) { const zz = -0.58 - 0.045 * (i % 2), yy = 2.07 + 0.052 * i - 0.02 * (i % 2); middling(() => W(RUMP, tube(curve([[-0.80 - 0.05 * i, yy + 0.03, zz + 0.02], [-1.4, yy, zz], [-2.02 - 0.06 * (i * 3 % 4), yy - 0.07, zz + 0.07], [-2.14 - 0.06 * (i * 3 % 4), yy - 0.02 + 0.05 * (i % 3), zz + 0.10]], 12), 0.0165, 8), i % 2 ? O.WORN : O.IRON)) }
    for (const x of [-1.06, -1.60]) near(() => { for (const s of S2) W(RUMP, F.tube(curve([[x, 1.94, 0.47 * s], [x, 1.99, 0.63 * s], [x, 2.16, 0.67 * s], [x, 2.27, 0.56 * s], [x, 2.22, 0.44 * s]], 12), (): V2 => [0.028, 0.007], 8, 4, [1, 0, 0]), O.HIDE_EDGE) })
    near(() => { for (let i = 0; i < 17; i++) { const t = i / 16, q = (t - 0.5) * 2.5, x = -1.50 + 0.02 * sin(i); W(RUMP, link(0.050, 0.030, 0.0095), O.WORN, at(x, 1.93 + 0.42 * cos(q * 1.02) ** 0.8 + 0.022, 0.545 * sin(q), q * 1.0 + PI / 2, 0, 0).multiply(at(0, 0, 0, i % 2 ? PI / 2 : 0.2, 0, 0)).multiply(at(0, 0, 0, 0, 0, 0))) } }) }
  // Tail socket.
  W(RUMP, turned([-1.98, 1.96, 0], [-2.20, 2.06, 0], [[0, 0.15], [0.08, 0.13], [0.13, 0.09], [0.17, 0.085]], 18), O.IRON); W(RUMP, bar([-2.14, 2.04, -0.085], [-2.14, 2.04, 0.085], 0.024, 0.024, 10), M.BRONZE)
  const TL = [0.22, 0.20, 0.18, 0.30]
  for (let k = 0; k < 4; k++) {
    const b = TAIL + k, L = TL[k]!, r = 0.062 - 0.009 * k
    f.add(b, turned([0, 0, 0], [1, 0, 0], [[0.0, r * 0.55], [0.03, r], [L * 0.62, r * 0.92], [L * 0.62, r * 0.6], [L - 0.01, r * 0.55]], 14), k % 2 ? O.OLD_COPPER : O.IRON); collar(b, false, [0.06, 0, 0], [1, 0, 0], r, 0.03, k % 2 ? O.IRON : M.BRONZE, 14); f.add(b, bar([0, 0, -r], [0, 0, r], r * 0.42, r * 0.42, 10), M.BRUSHED)
    middling(() => f.add(b, shell(6, 4, (u, v) => { const a = (u - 0.5) * 2.2; return [lerp(0.01, L * 0.86, v), cos(a) * r * 1.42, sin(a) * r * 1.5 * (1 - 0.25 * v)] }, { thick: 0.014, inside: [L / 2, 0, 0], bevel: 0.006 }), k === 1 ? O.OXBLOOD : O.CLAY_DEEP))
  }
  f.add(TAIL + 3, turned([0.20, 0, 0], [1, 0, 0], [[0, 0.03], [0.03, 0.075], [0.09, 0.085], [0.13, 0.06], [0.15, 0.03]], 16), O.WORN); for (let i = 0; i < few(18, 6); i++) { const q = i / few(18, 6) * TAU, c = cos(q), d = sin(q), l = 0.52 + 0.10 * random(); f.add(TAIL + 3, tube([[0.31, c * 0.045, d * 0.045], [0.40, c * 0.07, d * 0.07], [l, c * 0.075, d * 0.075]], (t) => [lerp(0.013, 0.004, t), lerp(0.013, 0.004, t)], 5), i % 3 ? M.HEMP : O.HIDE_DEEP) }

  // ================================================================== neck and throat
  { const n = level ? 5 : 9, p: V2[] = []; for (let k = 0; k <= n * 2; k++) p.push([k / (n * 2) * 0.24, (k % 2 ? 0.34 : 0.295) - 0.035 * k / (n * 2)]); f.weld(turned([1.00, 1.89, 0], [1.24, 1.865, 0], p, 30, 0), O.HIDE_DEEP, (x) => [BODY, NECK, smooth(1.02, 1.20, x)]) }
  W(NECK, turned([1.14, 1.875, 0], [1.72, 1.765, 0], [[0, 0.24], [0.06, 0.265], [0.40, 0.235], [0.52, 0.19], [0.58, 0.15]], 28), O.IRON_DARK); for (const [x, r] of [[1.24, 0.268], [1.42, 0.252], [1.58, 0.232]] as const) collar(NECK, true, [x, 1.875 - (x - 1.14) * 0.19, 0], [0.98, -0.19, 0], r, 0.05, O.IRON, 28)
  const nape = (x0: number, x1: number, w: number, tone: Surface, band?: Surface): void => W(NECK, shell(16, 7, (u, v) => { const k = u * 2 - 1, x = lerp(x0, x1, v) - 0.05 * k * k, q = k * 1.5, y = 1.875 - (x - 1.14) * 0.19, r = w * (1 + 0.07 * v); return [x, y - 0.02 + cos(q) * r * 1.12 + 0.02 * smooth(0.16, 0, abs(k)), sin(q) * r] }, { thick: 0.028, bevel: 0.011, inside: [1.4, 1.8, 0], ...(band ? { paint: (_u: number, v: number) => (v < 0.24 ? band : undefined) } : {}) }), tone)
  nape(1.30, 1.10, 0.33, O.CLAY_DEEP); nape(1.49, 1.25, 0.315, O.CLAY, O.OXBLOOD); nape(1.68, 1.44, 0.29, O.CLAY)
  // The throat: one long copper bellows, chest to jaw. Its grooves light first.
  { const path = curve([[1.02, 1.42, 0], [1.20, 1.29, 0], [1.44, 1.265, 0], [1.67, 1.37, 0], [1.88, 1.50, 0]], level === 2 ? 18 : level ? 30 : 76), last = path.length - 1, waves = level === 2 ? 4.5 : level ? 7.5 : 19, sides = few(26, 9), crest = (i: number): number => cos(i / last * waves * TAU) * 0.5 + 0.5
    const part = F.tube(path, (t) => { const c = crest(Math.round(t * last)) ** 0.7, r = (0.158 + 0.068 * sin(t * PI) ** 0.8) * (0.875 + 0.145 * c); return [r * 1.08, r] }, sides, 2.1, [0, 0, 1]); part.crease = 0.35; part.s = []; for (let i = 0; i < last; i++) for (let k = 0; k < sides * 2; k++) part.s.push((crest(i) + crest(i + 1)) / 2 < 0.34 ? O.EMBER : undefined); while (part.s.length < part.t.length / 3) part.s.push(undefined)
    f.weld(part, O.THROAT, (x) => (x < 1.42 ? [BODY, NECK, smooth(1.04, 1.40, x)] : [NECK, HEAD, smooth(1.46, 1.84, x)]))
    for (const [i, b, c, w] of [[0.03, BODY, BODY, 0], [0.97, HEAD, HEAD, 0]] as const) { const p = path[Math.round(i * last)]!, q = path[Math.min(last, Math.round(i * last) + 1)]!, r = path[Math.max(0, Math.round(i * last) - 1)]!; const d = [q[0] - r[0], q[1] - r[1]], l = Math.hypot(d[0]!, d[1]!); void c; void w; collar(b, true, p, [d[0]! / l, d[1]! / l, 0], 0.165, 0.07, O.IRON, 24) } }
  for (let i = 0; i < 2; i++) for (const dy of [0.10, -0.115]) { const P = (k: number, d: number): V3 => { const e = rest[LOUVRE + i * 3 + k]!.elements; return [e[12]! + d, e[13]! + dy + d * 0.22, e[14]!] }; W(NECK, tube([P(2, -0.17), P(2, 0), P(1, 0), P(0, 0), P(0, 0.05)], () => [0.014, 0.022], 7, 4, [0, 1, 0]), O.IRON); for (const k of [0, 2]) nut(NECK, true, [P(k, 0)[0], P(k, 0)[1], P(k, 0)[2] + (i ? -0.022 : 0.022)], [0, 0, i ? -1 : 1], 0.011) } // the frame the gills hang in
  for (let i = 0; i < 2; i++) for (let k = 0; k < 3; k++) { const b = LOUVRE + i * 3 + k; f.add(b, shell(4, 6, (u, v) => { const y = lerp(0.085, -0.095, v); return [u * 0.165, y, (i ? 1 : -1) * (0.012 * sin(u * PI) - 0.05 * (v - 0.45) ** 2)] }, { thick: 0.012, inside: [0.08, 0, i ? -1 : 1], bevel: 0.005 }), O.OLD_COPPER); f.add(b, bar([0, 0.10, 0], [0, -0.11, 0], 0.013, 0.013, 8), O.IRON); W(NECK, bar([rest[b]!.elements[12]!, rest[b]!.elements[13]! + 0.09, rest[b]!.elements[14]!], [rest[b]!.elements[12]!, rest[b]!.elements[13]! + 0.20, rest[b]!.elements[14]! * 0.86], 0.011, 0.014, 7), O.IRON) }
  for (let i = 0; i < 2; i++) { const s = i ? -1 : 1; ram(NECKRAM + i * 2, NECKRAM + i * 2 + 1, 0.036, 0.51, 0.51, O.OXBLOOD); void s }
  // Feed mains: from each chamber over the shoulder and into the throat.
  for (const s of S2) { pipe([node(BODY, 0.66, 2.14, 0.62 * s), node(BODY, 0.82, 2.175, 0.60 * s), node(BODY, 1.02, 2.07, 0.49 * s), node(BODY, 1.13, 1.84, 0.39 * s), node(BODY, 1.14, 1.56, 0.31 * s), node(BODY, 1.17, 1.38, 0.13 * s)], 0.05, O.OLD_COPPER, 8, 14); W(BODY, turned([0.66, 2.05, 0.62 * s], [0.66, 9, 0.62 * s], [[0, 0.05], [0.02, 0.075], [0.15, 0.085], [0.18, 0.05]], 18), O.IRON); collar(BODY, true, [0.84, 2.172, 0.592 * s], [0.9, -0.1, -0.35 * s], 0.05, 0.04, M.BRONZE, 14) }

  // ================================================================== head: an anvil with horns
  W(HEAD, tube([[1.60, 1.81, 0], [1.78, 1.82, 0], [2.05, 1.79, 0], [2.30, 1.74, 0], [2.42, 1.73, 0]], (t) => [lerp(0.185, 0.15, t), lerp(0.235, 0.185, t)], 16, 3.6, [0, 1, 0]), O.IRON_DARK)
  // Ram: a bowed cast boss, its face beaten bright.
  const face = (u: number, v: number, push: number): V3 => { const k = u * 2 - 1, y = lerp(-0.20, 0.235, v); return [2.455 + push - 0.085 * k * k - 0.10 * (v - 0.45) ** 2 - 0.03 * (1 - v), 1.835 + y + 0.035 * k * k * (v - 0.2), k * lerp(0.225, 0.335, smooth(0, 0.85, v)) * (1 - 0.06 * smooth(0.85, 1, v))] }
  W(HEAD, shell(18, 12, (u, v) => face(u, v, 0), { thick: 0.10, inside: [1.9, 1.8, 0], bevel: 0.026 }), O.IRON)
  W(HEAD, shell(16, 10, (u, v) => { const k = u * 2 - 1, j = v * 2 - 1, p = face(0.5 + k * 0.37, 0.52 + j * 0.34, 0.03 + 0.02 * (1 - k * k) * (1 - j * j)); return p }, { thick: 0.05, inside: [1.9, 1.8, 0], bevel: 0.014 }), M.STEEL)
  for (const k of [-1, 0, 1]) W(HEAD, shell(3, 8, (u, v) => { const p = face(0.5 + k * 0.17 + (u - 0.5) * 0.055, lerp(0.20, 0.84, v), 0.072 - 0.012 * k * k); return p }, { thick: 0.03, inside: [1.9, 1.8, 0], bevel: 0.009 }), k ? O.IRON : O.OXBLOOD) // cast ribs that do the hitting
  for (const s of S2) for (const [u, v] of [[0.07, 0.86], [0.07, 0.55], [0.09, 0.22], [0.28, 0.95], [0.30, 0.07]] as const) { const p = face(s > 0 ? 1 - u : u, v, 0.0); nut(HEAD, true, p, [0.97, 0, 0.24 * s], 0.0155, M.BRONZE) }
  for (const s of S2) {
    W(HEAD, tube([[2.02, 1.90, 0.17 * s], [2.22, 1.89, 0.20 * s], [2.40, 1.87, 0.20 * s]], () => [0.05, 0.035], 8, 4, [0, 1, 0]), O.IRON); W(HEAD, bar([2.0, 1.70, 0.18 * s], [2.38, 1.72, 0.17 * s], 0.028, 0.028, 10), M.STEEL)
    // Cheek: firebrick, swept back past the hinge of the jaw.
    W(HEAD, shell(11, 11, (u, v) => { const k = u * 2 - 1, x = lerp(2.26, 1.66, v) - 0.05 * k; return [x, 1.72 + 0.03 * v + k * lerp(0.105, 0.175, smooth(0, 0.5, v)) * (1 - 0.55 * smooth(0.72, 1, v)), (lerp(0.222, 0.315, smooth(0, 0.7, v)) + 0.03 * (1 - k * k)) * s] }, { thick: 0.026, bevel: 0.01, inside: [1.95, 1.75, 0], paint: (_u, v) => (v > 0.60 && v < 0.78 ? O.OXBLOOD : undefined) }), O.CLAY)
    // Eye, deep in a bronze socket under the brow.
    const e: V3 = [2.245, 1.795, 0.245 * s], n: V3 = [0.62, -0.06, 0.78 * s]; const on = (d: number): V3 => [e[0] + n[0] * d, e[1] + n[1] * d, e[2] + n[2] * d]
    W(HEAD, hoop(on(-0.05), on(9), [[0, 0.036], [0.05, 0.038], [0.07, 0.05], [0.06, 0.07], [0, 0.078]], 22), M.BRONZE); W(HEAD, turned(on(-0.03), on(9), [[0, 0.040], [0.022, 0.039], [0.038, 0.028], [0.044, 0.012]], 16, 0), O.EYE); W(HEAD, tube([[e[0] + 0.05 * n[0] - 0.05, e[1] + 0.036, e[2] + 0.06 * n[2] * 1 + 0.03 * s], [e[0] + 0.06, e[1] + 0.022, e[2] + 0.052 * s], [e[0] + 0.105, e[1] - 0.006, e[2] + 0.0 * s]], () => [0.020, 0.016], 8, 3, [0, 1, 0]), O.IRON)
    W(HEAD, shell(8, 4, (u, v) => { const k = u * 2 - 1; return [2.245 + 0.10 * k + 0.045 * v, 1.875 + 0.022 * (1 - k * k) - 0.035 * v, (0.235 + 0.10 * v) * s - 0.045 * k * s] }, { thick: 0.018, bevel: 0.007, inside: [2.2, 1.7, 0.1 * s] }), O.IRON)
    nut(HEAD, true, [1.84, 1.66, 0.325 * s], [0, 0, s], 0.026, M.BRONZE)
  }
  // Poll: the crown plate the horns are keyed through.
  W(HEAD, shell(14, 7, (u, v) => { const k = u * 2 - 1, x = lerp(2.34, 1.64, v) - 0.03 * k * k; return [x, 2.035 - 0.07 * abs(k) ** 2.4 - 0.06 * smooth(0.25, 0, v) + 0.03 * sin(v * PI) - 0.05 * smooth(0.75, 1, v), k * lerp(0.20, 0.30, smooth(0, 0.55, v))] }, { thick: 0.036, bevel: 0.013, inside: [2, 1.7, 0], paint: (u, _v) => (abs(u - 0.5) < 0.085 ? O.OXBLOOD : undefined) }), O.CLAY)
  for (const s of S2) {
    // Forged, ringed horns. The left one snapped long ago and was recast in bronze.
    const P = curve([[1.90, 1.95, 0.20 * s], [1.86, 2.00, 0.42 * s], [1.90, 2.03, 0.68 * s], [2.09, 2.08, 0.88 * s], [2.34, 2.20, 0.955 * s], [2.53, 2.39, 0.91 * s]], level ? 15 : 54), last = P.length - 1, girth = (t: number): V2 => { const r = lerp(0.108, 0.016, t ** 1.08) * (level ? 1 : 1 + 0.075 * (1 - smooth(0.5, 0.64, t)) * (abs((t * 15) % 1 - 0.5) * 2) ** 2); return [r, r * 0.88] }
    const cut = s > 0 ? 0.60 : 0.72, k = Math.round(cut * last); W(HEAD, F.tube(P.slice(0, k + 1), (t) => girth(t * k / last), few(18, 7), 2.3), O.IRON); W(HEAD, F.tube(P.slice(k), (t) => { const g = girth(lerp(k / last, 1, t)), m = s > 0 ? 1.1 : 0.94; return [g[0] * m, g[1] * m] }, few(18, 7)), s > 0 ? O.BRASS : M.STEEL)
    const d = (i: number): V3 => { const a = P[Math.max(0, i - 1)]!, b = P[Math.min(last, i + 1)]!, l = Math.hypot(b[0] - a[0], b[1] - a[1], b[2] - a[2]); return [(b[0] - a[0]) / l, (b[1] - a[1]) / l, (b[2] - a[2]) / l] }
    collar(HEAD, true, P[Math.round(0.13 * last)]!, d(Math.round(0.13 * last)), 0.105, 0.07, M.BRONZE, 20); collar(HEAD, true, P[k]!, d(k), girth(cut)[0], 0.045, s > 0 ? O.IRON : M.BRONZE, 18); if (s > 0) near(() => { for (const t of [-1, 1]) { const q = P[k + 2 * t]!, v = d(k); rivet(HEAD, true, [q[0], q[1] + girth(cut)[1] + 0.006, q[2]], [0, 1, 0], 0.011); void v } })
  }
  for (let i = 0; i < 2; i++) {
    // Ears are damper flaps, beaten thin.
    const b = EAR + i, up = 1; f.add(b, shell(8, 10, (u, v) => { const k = u * 2 - 1, w = 0.088 * sin(clamp(v * 0.94 + 0.06, 0, 1) * PI) ** 0.62 * (1 - 0.35 * v); return [0.05 + 0.30 * v, k * w - 0.03 * v * v, (i ? 1 : -1) * (0.045 * k * k - 0.02 * sin(v * PI))] }, { thick: 0.010, bevel: 0.004, inside: [0.2, 0, (i ? 1 : -1) * 1] }), O.OLD_COPPER); f.add(b, turned([0, 0, 0], [1, 0, 0], [[-0.03, 0.03], [0.05, 0.035], [0.09, 0.02]], 12), M.BRONZE); void up
  }
  // Muzzle: two flared copper tuyeres for nostrils, in a cast block, over the jaw that drops away under them.
  W(HEAD, tube([[1.98, 1.60, 0], [2.18, 1.565, 0], [2.36, 1.535, 0], [2.43, 1.53, 0]], (t) => [lerp(0.085, 0.118, t), lerp(0.14, 0.205, t)], 20, 3, [0, 1, 0]), O.OLD_COPPER)
  W(HEAD, tube([[2.395, 1.535, 0], [2.44, 1.528, 0]], () => [0.128, 0.215], 24, 3.1, [0, 1, 0]), O.IRON)
  for (const s of S2) {
    const a: V3 = [2.40, 1.527, 0.10 * s], d: V3 = [11.4, 0.6, 1.1 * s]; W(HEAD, hoop(a, d, [[0, 0.062], [0.05, 0.062], [0.125, 0.082], [0.14, 0.096], [0.125, 0.106], [0.10, 0.092], [0.055, 0.082], [0, 0.088]], 30), O.THROAT); W(HEAD, turned([2.43, 1.526, 0.102 * s], d, [[0, 0.064], [0.008, 0.064]], 20, 0), O.EMBER)
    for (const y of [-0.026, 0.026]) W(HEAD, block(0.022, 0.0055, 0.070, 0.002), O.IRON, at(2.492, 1.522 + y, 0.107 * s, 0, -0.1 * s, -0.1)); collar(HEAD, true, [2.452, 1.5245, 0.1045 * s], [0.99, -0.09, 0.09 * s], 0.088, 0.018, M.BRONZE, 26)
    W(HEAD, shell(7, 6, (u, v) => { const k = u * 2 - 1, x = lerp(2.44, 2.16, v); return [x - 0.03 * k * k, 1.645 - 0.03 * v * 0 - 0.055 * u * u + 0.02 * v, (0.03 + 0.185 * u) * s] }, { thick: 0.022, inside: [2.3, 1.5, 0], bevel: 0.008 }), O.CLAY_DEEP); nut(HEAD, true, [2.442, 1.595, 0.17 * s], [1, 0, 0], 0.011); nut(HEAD, true, [2.442, 1.452, 0.15 * s], [1, 0, 0], 0.011)
  }
  W(HEAD, tube([[2.42, 1.50, 0], [2.50, 1.485, 0], [2.512, 1.44, 0]], () => [0.018, 0.018], 8, 2), M.BRONZE)
  const jaw = (u: number, v: number): V3 => { const a = lerp(-1.9, 1.9, u), x = lerp(1.80, 2.475, v); return [x, lerp(1.43, 1.415, v) - 0.085 * cos(a) ** 1 * (a > -PI / 2 && a < PI / 2 ? 1 : 0.5) - 0.0 * v, sin(clamp(a, -PI / 2, PI / 2)) * lerp(0.19, 0.215, v)] }
  W(JAW, shell(16, 8, jaw, { thick: 0.028, bevel: 0.01, inside: [2.1, 1.56, 0], paint: (_u, v) => (v > 0.84 ? O.WORN : undefined) }), O.IRON); for (const s of S2) { W(JAW, plate(capsule(1.84, 1.42, 0.075, 2.10, 1.40, 0.045), 0.03), O.IRON, at(0, 0, 0.222 * s)); W(JAW, turned([1.84, 1.42, 0.20 * s], [1.84, 1.42, 9 * s], [[0, 0.05], [0.05, 0.05], [0.062, 0.036]], 16), M.BRONZE) }
  f.add(RING, hoop([0, -0.082, -0.016], [0, -0.082, 1], [[0, 0.072], [0.016, 0.068], [0.032, 0.072], [0.032, 0.092], [0.016, 0.098], [0, 0.092]], 26, 0), O.BRASS)
  for (const s of S2) W(HEAD, block(0.05, 0.15, 0.02), O.IRON, at(1.84, 1.52, 0.245 * s))
  near(() => { for (const s of S2) { W(HEAD, F.tube(curve([[1.70, 1.66, 0.24 * s], [1.9, 1.60, 0.27 * s], [2.1, 1.61, 0.22 * s], [2.24, 1.60, 0.16 * s]], 12), 0.014, 7), s > 0 ? M.CABLE_RUST : M.CABLE_TEAL) } })

  for (const s of S2) for (const [bone, x, z0, z1] of [[BODY, 0.40, 0.36, 0.60], [RUMP, -1.60, 0.22, 0.56]] as const) { W(bone, block(0.085, 0.07, (z1 - z0) / 2 + 0.02, 0.012), O.IRON, at(x, 2.08, (z0 + z1) / 2 * s)); W(bone, turned([x, 2.08, (z1 - 0.075) * s], [x, 2.08, 9 * s], [[0, 0.085], [0.02, 0.095], [0.13, 0.095], [0.15, 0.06]], 18), M.BRONZE) } // what the hip rams haul on
  // ================================================================== legs
  for (let i = 0; i < 4; i++) {
    const hind = i > 1, q = hind ? 1 : 0, A = UPPER[q]!, C = LOWER[q]!, big = hind ? 0.94 : 1, b = LEG + i * LEGS, front = hind ? -1 : 1; f.mirror = i % 2 === 1
    const [blade, upper, lower, hoof, toeA, toeB] = [b, b + 1, b + 2, b + 3, b + 4, b + 5] as const
    // Shoulder or haunch: a cast bearing with a great dished guard hung over it. Drawn upright: x forward, y up, z outwards.
    f.add(blade, turned([0, 0, -0.16], [0, 0, 1], [[0, 0.16], [0.03, 0.19], [0.16, 0.19], [0.20, 0.15], [0.34, 0.14]], 28), O.IRON_DARK)
    const tall = hind ? 0.44 : 0.53, long = hind ? 0.40 : 0.335, sx = hind ? 0.03 : 0.0, sy = hind ? 0.13 : 0.12
    const dish = (u: number, v: number, push: number): V3 => { const a = u * TAU, r = v, c = cos(a), d = sin(a), y = d * tall * r * (d < 0 ? 0.86 : 1), x = c * long * r * (1 - 0.16 * d) + front * 0.05 * d * r; const o = smooth(0.1, 0.5, r); return [sx * o + x, sy * o + y, 0.235 + push + 0.055 * (1 - r * r) - 0.06 * r ** 4 - (y > 0 ? 0.20 * (y / tall) ** 2 * (hind ? 0.9 : 0.55) : 0.03 * (y / tall) ** 2)] }
    const rings = level === 2 ? 2 : level ? 3 : 6, turns = few(40, 12), disc: Solid = { p: [], t: [], e: [], s: [], crease: 0.55 }, tone = (r: number): Surface => (r > 0.80 ? O.OXBLOOD : hind ? O.CLAY_DEEP : O.CLAY)
    { const R = [0.16, ...Array.from({ length: rings }, (_, k) => lerp(0.36, 0.975, k / (rings - 1))), 1, 0.985, 0.16], push = [0, ...Array.from({ length: rings }, () => 0), -0.014, -0.036, -0.036]
      R.forEach((r, j) => { for (let k = 0; k < turns; k++) disc.p.push(...dish(k / turns, r, push[j]!)) })
      for (let j = 0; j < R.length; j++) for (let k = 0; k < turns; k++) { const n = (k + 1) % turns, m = (j + 1) % R.length, edgeBand = j === rings || j === rings - 0 ? 1 : 0; disc.t.push(j * turns + k, j * turns + n, m * turns + n, j * turns + k, m * turns + n, m * turns + k); disc.e.push(edgeBand, edgeBand); const s = tone((R[j]! + R[m]!) / 2); disc.s!.push(s, s) } }
    f.add(blade, disc, O.CLAY)
    f.add(blade, turned([0, 0, 0.16], [0, 0, 1], [[0, 0.11], [0.10, 0.12], [0.135, 0.105], [0.15, 0.07], [0.185, 0.062], [0.19, 0.03]], 26), M.BRONZE); near(() => { for (let k = 0; k < 8; k++) { const a = k / 8 * TAU + 0.2; nut(blade, false, [cos(a) * 0.088, sin(a) * 0.088, 0.288], [0, 0, 1], 0.0115, M.STEEL) } for (let k = 0; k < 14; k++) { const a = k / 14, p = dish(a, 0.89, 0.002); rivet(blade, false, p, [0, 0, 1], 0.0155, M.BRONZE) } })
    if (i === 0) near(() => { for (let k = 0; k < 5; k++) { const x0 = -0.10 + k * 0.042, y0 = 0.33, P: V3[] = [0, 1, 2, 3].map((j): V3 => { const t = j / 3, x = x0 + (k === 4 ? lerp(-0.16, 0.02, t) - 0.0 : 0.012 * sin(k + t * 2)), y = (k === 4 ? lerp(y0 + 0.02, y0 + 0.10, t) : y0 + 0.12 * t), u = (x - sx) / (long * 0.95), w = (y - sy) / tall, r2 = u * u + w * w; return [x, y, 0.235 + 0.055 * (1 - r2) - 0.06 * r2 * r2 - 0.11 * w * w + 0.004] }); f.add(blade, F.tube(P, (): V2 => [0.0085, 0.004], 6, 2, [1, 0, 0]), M.CHALK) } }) // tallies
    // Upper limb: two forged cheeks round a core, guard on the leading side.
    const roof = (x0: number, x1: number, r0: number, r1: number, arc: number, s: Surface, bone: number, lead: number, band?: (v: number) => Surface | undefined): void => f.add(bone, shell(11, 9, (u, v) => { const k = u * 2 - 1, a = k * arc * (1 - 0.22 * smooth(0.5, 1, v)), r = lerp(r0, r1, v) * (1 + 0.09 * sin(v * PI)); return [lerp(x0, x1, v) + 0.03 * (1 - k * k) * (v * 2 - 1), lead * cos(a) * r, sin(a) * r * 1.06] }, { thick: 0.024, bevel: 0.0095, inside: [(x0 + x1) / 2, 0, 0], ...(band ? { paint: (_u: number, v: number) => band(v) } : {}) }), s)
    for (const s of S2) { f.add(upper, plate(capsule(0, 0, 0.175 * big, A, 0, 0.128 * big, 9), 0.044, 0.008, hind ? [[0.30, 0, 0.045], [0.45, 0, 0.038]] : [[0.32, 0, 0.045], [0.47, 0, 0.038]]), O.IRON, at(0, 0, 0.104 * s)); nut(upper, false, [0.20, 0.05, 0.126 * s], [0, 0, s], 0.016); nut(upper, false, [0.56, 0.0, 0.126 * s], [0, 0, s], 0.016) }
    f.add(upper, tube([[0.02, 0, 0], [A - 0.06, 0, 0]], () => [0.11 * big, 0.09], 8, 4, [0, 1, 0]), O.IRON_DARK); roof(0.08, A * 0.86, 0.225 * big, 0.172 * big, 1.25, hind ? O.CLAY_DEEP : O.CLAY, upper, front, (v) => (v > 0.68 && v < 0.86 ? O.OXBLOOD : undefined))
    f.add(upper, turned([A, 0, -0.17], [A, 0, 1], [[0, 0.07], [0.012, 0.10], [0.328, 0.10], [0.34, 0.07]], 24), O.IRON_DARK); for (const s of S2) { f.add(upper, turned([A, 0, 0.168 * s], [A, 0, 9 * s], [[0, 0.104], [0.018, 0.104], [0.034, 0.075], [0.042, 0.035]], 24), M.BRONZE); nut(upper, false, [A, 0, 0.212 * s], [0, 0, s], 0.016, M.STEEL) }
    // Lower limb: a cast column, a knee cap that takes the ground when it kneels, and a spring strut behind.
    f.add(lower, tube([[0, 0, 0], [0.16, 0.0, 0], [C * 0.55, front * 0.008, 0], [C - 0.05, 0, 0]], (t) => [lerp(0.128, 0.092, t) * big, lerp(0.092, 0.080, t) * big], 12, 4, [0, 1, 0]), O.IRON); for (const s of S2) f.add(lower, plate(capsule(0, 0, 0.132 * big, 0.26, 0, 0.07), 0.028, 0.006, [[0.13, 0, 0.026]]), O.IRON_DARK, at(0, 0, 0.108 * s))
    f.add(lower, shell(11, 8, (u, v) => { const k = u * 2 - 1, a = k * 1.15, t = lerp(-0.15, 0.125, v), d = Math.sqrt(Math.max(0, 1 - (t / 0.24) ** 2)); return [t, front * (cos(a) * 0.212 * d + 0.004), sin(a) * 0.195 * d] }, { thick: 0.03, bevel: 0.011, inside: [0, 0, 0] }), O.WORN); roof(0.10, C * 0.83, 0.160 * big, 0.120 * big, 1.35, O.CLAY, lower, front, (v) => (v < 0.2 ? O.TAR : v > 0.74 && v < 0.9 ? O.OXBLOOD : undefined))
    for (const s of S2) { rivet(lower, false, [0.16, front * 0.070, 0.160 * s * big], [0, front * 0.3, s * 0.95], 0.0145, M.BRONZE); rivet(lower, false, [C * 0.66, front * 0.055, 0.125 * s * big], [0, front * 0.3, s * 0.95], 0.0125, M.BRONZE) }
    middling(() => { f.add(lower, bar([0.24, -front * 0.155, 0], [C - 0.07, -front * 0.125, 0], 0.019, 0.016, 8), M.STEEL); f.add(lower, level ? bar([0.27, -front * 0.153, 0], [C - 0.14, -front * 0.13, 0], 0.042, 0.042, 8) : F.coil([0.27, -front * 0.153, 0], [C - 0.14, -front * 0.13, 0], 0.043, 7, 0.0125, 6, 12), O.WORN); for (const [x, y] of [[0.25, 0.155], [C - 0.12, 0.127]] as const) f.add(lower, turned([x - 0.014, -front * y, 0], [9, -front * y, 0], [[0, 0.056], [0.028, 0.056]], 14, 0), M.BRONZE); f.add(lower, block(0.035, 0.055, 0.04), O.IRON, at(C - 0.08, -front * 0.09, 0)) })
    collar(lower, false, [C - 0.065, 0, 0], [1, 0, 0], 0.100, 0.06, M.BRONZE, 18); f.add(lower, turned([C, 0, -0.115], [C, 0, 1], [[0, 0.055], [0.01, 0.075], [0.22, 0.075], [0.23, 0.055]], 18), O.IRON_DARK)
    near(() => { const P = (bone: number, x: number, y: number, z: number): V3 => f.locate(bone, x, y, z), pts = curve([P(blade, -0.06 * front, -0.10, 0.06), P(upper, 0.24, -front * 0.19, 0.08), P(upper, A - 0.08, -front * 0.18, 0.08), P(lower, 0.12, -front * 0.19, 0.075), P(lower, 0.34, -front * 0.13, 0.09), P(lower, C - 0.05, -front * 0.10, 0.07)], 30), bones = [blade, upper, upper, lower, lower, lower]; f.weld(F.tube(pts, 0.016, 7), i % 2 ? M.CABLE_TEAL : M.RUBBER, (x, y, z) => { let best = 0, d = Infinity; pts.forEach((p, k) => { const e = (p[0] - x) ** 2 + (p[1] - y) ** 2 + (p[2] - z) ** 2; if (e < d) { d = e; best = k } }); const k = Math.min(4, Math.floor(best / 6)); return [bones[k]!, bones[k + 1]!, smooth(0, 1, best / 6 - k)] }) })
    ram(b + 6, b + 7, 0.050, hind ? 0.66 : 0.70, hind ? 0.66 : 0.70, O.OXBLOOD); ram(b + 8, b + 9, 0.036, 0.38, 0.38, M.BRONZE)
    // Hoof: two cloven iron toes that spread under load, each shod in steel.
    f.add(hoof, turned([0, 0.07, 0], [0, -9, 0], [[0, 0.06], [0.02, 0.10], [0.06, 0.125], [0.11, 0.155], [0.14, 0.13]], 22), O.IRON); collar(hoof, false, [0, -0.02, 0], [0, -1, 0], 0.145, 0.045, M.BRONZE, 22); for (const s of S2) f.add(hoof, plate(capsule(0, 0, 0.085, 0.02, -0.05, 0.10), 0.03), O.IRON, at(0, 0, 0.122 * s))
    for (const [t, s] of [[toeA, 1], [toeB, -1]] as const) {
      f.add(t, tube([[-0.015, 0.055, 0], [0.0, 0.0, 0], [0.014, -0.06, 0.004 * s], [0.024, -0.104, 0.006 * s]], (k) => [lerp(0.115, 0.186, smooth(-0.2, 0.9, k)), lerp(0.080, 0.108, k ** 0.7)], 20, 2.5, [1, 0, 0]), O.IRON); f.add(t, tube([[0.025, -0.099, 0.006 * s], [0.028, -0.13, 0.006 * s]], () => [0.1885, 0.1095], 20, 2.5, [1, 0, 0]), O.IRON_DARK); near(() => { for (const x of [-0.07, 0.03, 0.12]) rivet(t, false, [x, -0.112, (0.114 - (x > 0.1 ? 0.010 : 0)) * s], [0, 0, s], 0.0095, M.STEEL) })
      middling(() => f.add(hoof, tube([[-0.09, -0.01, 0.065 * s], [-0.18, -0.05, 0.085 * s], [-0.225, -0.115, 0.09 * s]], (k) => [lerp(0.042, 0.018, k), lerp(0.036, 0.016, k)], 8), O.WORN))
    }
  }
  f.mirror = false

  // ================================================================== the chambers
  for (let i = 0; i < 2; i++) {
    const s = i ? -1 : 1, b = FLANK + i * FLANKS, board = b + RIDGES, D = (abs(rest[board]!.elements[14]!) - ROOT[2]) / RIDGES, n = level === 2 ? 14 : level ? 22 : 48
    const ridgeRing = oval(HX, HY, n, 3.1), rows: { z: number; k: number; tone?: Surface }[] = [{ z: 0, k: 0.79 }]
    for (let r = 0; r < RIDGES; r++) { if (level) rows.push({ z: r + 0.5, k: 1, tone: undefined }); else rows.push({ z: r + 0.27, k: 0.915 }, { z: r + 0.43, k: 0.992 }, { z: r + 0.5, k: 1.004, tone: O.HIDE_EDGE }, { z: r + 0.57, k: 0.992, tone: O.HIDE_EDGE }, { z: r + 0.73, k: 0.915 }); rows.push({ z: r + 1, k: 0.79, tone: O.HIDE_DEEP }) }
    const skin: Solid = { p: [], t: [], e: [], s: [], crease: 0.5 }
    rows.forEach((row) => ridgeRing.forEach(([x, y], k) => { const pucker = level ? 1 : 1 + 0.006 * sin(k * 2.9 + row.z * 7) * (row.k < 0.99 && row.k > 0.8 ? 1 : 0.3); skin.p.push(ROOT[0] + x * row.k * pucker + (row.k < 0.9 ? 0 : 0), ROOT[1] + y * row.k * pucker, s * (ROOT[2] + row.z * D)) }))
    for (let j = 0; j + 1 < rows.length; j++) for (let k = 0; k < n; k++) { const m = (k + 1) % n, e = rows[j + 1]!.tone === O.HIDE_EDGE ? 0.8 : 0; skin.t.push(j * n + k, j * n + m, (j + 1) * n + m, j * n + k, (j + 1) * n + m, (j + 1) * n + k); skin.e.push(e, e); const inValley = !level && (rows[j + 1]!.k < 0.8 || rows[j]!.k < 0.8), q = inValley ? O.HIDE_DEEP : rows[j + 1]!.tone ?? O.HIDE; skin.s!.push(q, q) }
    for (const [j, flip] of [[0, true], [rows.length - 1, false]] as const) { const c = skin.p.length / 3; skin.p.push(ROOT[0], ROOT[1], s * (ROOT[2] + rows[j]!.z * D)); for (let k = 0; k < n; k++) { const m = (k + 1) % n; if (flip) skin.t.push(c, j * n + m, j * n + k); else skin.t.push(c, j * n + k, j * n + m); skin.e.push(0); skin.s!.push(O.HIDE_DEEP) } }
    f.weld(skin, O.HIDE, (_x, _y, z) => { const u = (abs(z) - ROOT[2]) / D - 0.5; if (u <= 0) return [BODY, b, clamp(1 + 2 * u, 0, 1)]; if (u >= RIDGES - 1) return [b + RIDGES - 1, board, clamp(2 * (u - RIDGES + 1), 0, 1)]; const k = Math.floor(u + 1e-4); return [b + k, b + k + 1, clamp(u - k, 0, 1)] })
    // Iron staves clip every ridge, with a stitched patch where a spark went through.
    for (let r = 0; r < RIDGES; r++) {
      const bone = b + r, clips = level === 2 ? 0 : 10
      for (let k = 0; k < clips; k++) { const q = (k + 0.5) / clips * TAU, c = cos(q), d = sin(q), x = sign(c) * abs(c) ** (2 / 3.1) * HX, y = sign(d) * abs(d) ** (2 / 3.1) * HY, a = Math.atan2(y / HY ** 2 * abs(y / HY) ** 1.1, x / HX ** 2 * abs(x / HX) ** 1.1); f.add(bone, block(0.0095, 0.05, 0.021, 0.004), r % 2 ? O.IRON : M.BRONZE, at(x, y, 0, 0, 0, a)); near(() => { for (const t of [-0.032, 0.032]) rivet(bone, false, [x + cos(a) * 0.010 - sin(a) * t, y + sin(a) * 0.010 + cos(a) * t, 0], [cos(a), sin(a), 0], 0.0072, M.STEEL) }) }
      near(() => { const ring = oval(HX + 0.006, HY + 0.006, 64, 3.1); f.add(bone, F.tube([...ring, ring[0]!].map(([x, y]): V3 => [x, y, 0]), 0.0085, 5), O.IRON) })
    }
    // End board: a cast frame round oxblood planks, riding on four guide bars.
    const B = (p: Solid, t: Surface, place?: Matrix4): void => (place ? f.add(board, p, t, place) : f.add(board, p, t))
    B(plate(oval(HX + 0.015, HY + 0.015, level ? 20 : 44, 3.1), 0.03, 0.008), O.IRON_DARK, at(0, 0, 0.012 * s))
    { const out = oval(HX + 0.03, HY + 0.03, level ? 20 : 48, 3.1), inner = oval(HX - 0.085, HY - 0.085, level ? 20 : 48, 3.1), rim: Solid = { p: [], t: [], e: [], crease: 0.6 }, m = out.length; for (const [loop, z, k] of [[out, 0.0, 1], [out, 0.052, 1], [out, 0.064, 0.985], [inner, 0.064, 1.015], [inner, 0.052, 1], [inner, 0.0, 1]] as const) for (const q of loop) rim.p.push(q[0] * k, q[1] * k, z * s); for (let j = 0; j < 6; j++) for (let k = 0; k < m; k++) { const q = (k + 1) % m, w = (j + 1) % 6; rim.t.push(j * m + k, j * m + q, w * m + q, j * m + k, w * m + q, w * m + k); const e = j === 1 || j === 3 ? 1 : 0; rim.e.push(e, e) } B(rim, O.IRON) }
    for (let k = 0; k < 6; k++) { const x = lerp(-0.43, 0.43, k / 5), h = 0.405 * (1 - 0.16 * (x / 0.5) ** 4); B(block(0.081, h, 0.013, 0.006), k === 1 || k === 4 ? O.CLAY_DEEP : O.OXBLOOD, at(x, 0, 0.038 * s)) }
    for (const y of [-0.24, 0.24]) { B(block(0.515, 0.036, 0.016, 0.007), O.IRON, at(0, y, 0.062 * s)); near(() => { for (let k = 0; k < 6; k++) rivet(board, false, [lerp(-0.43, 0.43, k / 5), y, 0.078 * s], [0, 0, s], 0.0155) }) }
    near(() => { for (let k = 0; k < 24; k++) { const [x, y] = oval(HX - 0.028, HY - 0.028, 24, 3.1)[k]!; nut(board, false, [x, y, 0.064 * s], [0, 0, s], 0.0125) } })
    B(tube(curve([[-0.40, -0.10, 0.06 * s], [-0.40, -0.10, 0.125 * s], [-0.40, 0.10, 0.125 * s], [-0.40, 0.10, 0.06 * s]], 12), 0.015, 8), O.WORN)
    for (const [x, y] of [[0.3, 0.585], [-0.3, 0.585], [0.3, -0.585], [-0.3, -0.585]] as const) { B(bar([x + 0.022 * s, y, 0.03 * s], [x + 0.022 * s, y, -1.10 * s], 0.019, 0.019, 9), M.STEEL); B(plate(capsule(x + 0.022 * s, y - sign(y) * 0.09, 0.045, x + 0.022 * s, y, 0.036), 0.05, 0.008), O.IRON, at(0, 0, 0.028 * s)); nut(board, false, [x + 0.022 * s, y, 0.056 * s], [0, 0, s], 0.018) }
    // ---- the seat of the valve, and the pipe that feeds from it
    const valve = b + RIDGES + 3, stub = b + RIDGES + 4, seat = undo[board]!.clone().multiply(rest[valve]!), S = (p: Solid, t: Surface): void => f.add(board, p, t, seat)
    S(turned([-0.115, 0, 0], [1, 0, 0], [[0, 0.21], [0.03, 0.205], [0.075, 0.15], [0.095, 0.135], [0.115, 0.135]], 28), O.IRON); { const e = new Matrix4().copy(undo[board]!).multiply(rest[b + RIDGES + 2]!).elements, q: V3 = [e[12]!, e[13]!, e[14]!], c = seat.elements; B(tube(curve([[c[12]! - c[0]! * 0.05, c[13]!, c[14]! - c[2]! * 0.05], [c[12]! * 0.9 + q[0] * 0.1, lerp(c[13]!, q[1], 0.6), lerp(c[14]!, q[2], 0.6) - 0.02 * s], q], 8), 0.055, 14), O.OLD_COPPER) }
    { const barrel = b + RIDGES + 1, slide = b + RIDGES + 2; f.add(barrel, turned([0, 0, 0], [1, 0, 0], [[0, 0.06], [0.03, 0.068], [0.06, 0.055], [0.55, 0.055], [0.55, 0.07], [0.62, 0.07], [0.63, 0.05]], 20), O.OLD_COPPER); collar(barrel, false, [0.585, 0, 0], [1, 0, 0], 0.066, 0.04, M.BRONZE, 20); near(() => { for (const x of [0.2, 0.38]) collar(barrel, false, [x, 0, 0], [1, 0, 0], 0.055, 0.03, O.IRON, 18) }); f.add(slide, turned([0, 0, 0], [1, 0, 0], [[-0.02, 0.045], [0.0, 0.07], [0.05, 0.07], [0.06, 0.042], [0.64, 0.042]], 18), M.BRONZE) }
    // ---- valve: everything here flies off in one piece. x looks outwards.
    const V = (p: Solid, t: Surface, place?: Matrix4): void => (place ? f.add(valve, p, t, place) : f.add(valve, p, t)), ahead: V3 = [1, 0, 0]
    V(turned([0, 0, 0], ahead, [[0.002, 0.15], [0.028, 0.15], [0.028, 0.088], [0.05, 0.082], [0.075, 0.118], [0.115, 0.125], [0.14, 0.10], [0.15, 0.055], [0.185, 0.05]], 30), O.BRASS); near(() => { for (let k = 0; k < 8; k++) { const q = (k + 0.5) / 8 * TAU; nut(valve, false, [0.028, cos(q) * 0.122, sin(q) * 0.122], ahead, 0.0125, M.STEEL) } })
    V(hoop([0.118, 0, 0], ahead, [[0, 0.10], [0.026, 0.096], [0.034, 0.108], [0.026, 0.126], [0, 0.130]], 30, 0), O.VALVE_LAMP)
    for (let k = 0; k < 8; k++) V(hoop([0.172, 0, 0], [1.172, 0, 0], [[-0.021, 0.192], [-0.021, 0.220], [-0.010, 0.234], [0.010, 0.234], [0.021, 0.220], [0.021, 0.192], [0.010, 0.182], [-0.010, 0.182]], level === 2 ? 8 : 10, 0.004, k / 8 * TAU, (k + 1) / 8 * TAU), k % 2 ? O.CLAY : O.OXBLOOD)
    for (let k = 0; k < 4; k++) { const q = (k + 0.5) / 4 * TAU; V(tube([[0.168, cos(q) * 0.03, sin(q) * 0.03], [0.186, cos(q) * 0.11, sin(q) * 0.11], [0.172, cos(q) * 0.20, sin(q) * 0.20]], () => [0.017, 0.011], 7, 2.4, [0, -sin(q), cos(q)]), O.IRON) }
    V(turned([0.17, 0, 0], ahead, [[0, 0.045], [0.035, 0.045], [0.045, 0.036], [0.045, 0.02]], 18), O.BRASS); V(turned([0.196, 0, 0], ahead, [[0, 0.034], [0.022, 0.030], [0.028, 0.012]], 16, 0), O.VALVE_LAMP)
    near(() => { V(F.turned([0.095, 0.118, 0], [0.20, 9, 0], [[0, 0.02], [0.045, 0.02], [0.045, 0.045], [0.07, 0.045]], 14, 0), O.BRASS); V(F.tube(curve([[0.05, -0.09, 0.05], [0.02, -0.17, 0.09], [0.0, -0.19, 0.16]], 8), 0.010, 6), O.OLD_COPPER) })
    // ---- what it leaves behind: a torn copper lip round an open bore, sheared studs, a bent spindle
    const T = (p: Solid, t: Surface): void => f.add(stub, p, t)
    T(hoop([0, 0, 0], ahead, [[-0.01, 0.085], [0.012, 0.085], [0.016, 0.10], [0.012, 0.142], [-0.01, 0.145]], 26, 0), O.IRON_DARK); T(turned([-0.035, 0, 0], ahead, [[0, 0.088], [0.008, 0.088]], 18, 0), O.EMBER)
    for (let k = 0; k < few(11, 6); k++) { const q = (k + 0.3 * random()) / few(11, 6) * TAU, w = 0.22 + 0.12 * random(), l = 0.045 + 0.085 * random(), flare = 0.25 + 1.0 * random(); T(shell(3, 4, (u, v) => { const a = q + (u - 0.5) * 2 * w * (1 - 0.72 * v), r = 0.086 + l * v * v * flare; return [0.004 + l * v, cos(a) * r, sin(a) * r] }, { thick: 0.006, bevel: 0.002, inside: [0.05, 0, 0] }), O.OLD_COPPER) }
    near(() => { for (let k = 0; k < 8; k++) { const q = (k + 0.5) / 8 * TAU, l = 0.018 + 0.035 * random(); T(F.turned([0.01, cos(q) * 0.122, sin(q) * 0.122], [1, cos(q) * 0.122 + 0.3 * (random() - 0.5), sin(q) * 0.122], [[0, 0.010], [l, 0.010], [l + 0.006, 0.004]], 7, 0), M.STEEL) } T(F.tube(curve([[-0.02, 0.01, 0], [0.06, 0.012, 0.01], [0.11, -0.01, 0.04], [0.13, -0.05, 0.075]], 8), 0.014, 8), O.WORN) })
  }
  return f.build()
}
