/**
 * The Emerald Reach test vale: one deterministic description of the ground, water, stonework and
 * every solid prop. Physics consumes `buildArena()` and the renderer dresses the very same data, so
 * what you see is what you collide with. Pure TypeScript: no Three.js, no DOM.
 *
 * Compass used in comments: the player spawns looking "north" (-Z); "east" is +X.
 */

import { CANOPY_COLUMNS, CANOPY_POINTS } from './waystationCanopy'

export type ArenaObstacle =
  | { kind: 'box'; x: number; y: number; z: number; hx: number; hy: number; hz: number; yaw: number }
  | { kind: 'cylinder'; x: number; y: number; z: number; radius: number; halfHeight: number }
  | { kind: 'stairs'; x: number; z: number; radius: number; points: Float32Array }
  | { kind: 'canopy'; x: number; y: number; z: number; yaw: number; radius: number; points: Float32Array; indices: Uint32Array }

export interface ArenaPoint { readonly x: number; readonly z: number }

/** A stone-built volume. `masonry` is dressed as coursed blocks, `block` as a single cut stone. */
export interface ArenaStone {
  style: 'masonry' | 'block'
  x: number; y: number; z: number
  hx: number; hy: number; hz: number
  yaw: number
  /** Purely visual settling (radians); kept tiny so the yaw-only collider still matches. */
  tilt: number
}
export interface ArenaColumn { x: number; y: number; z: number; radius: number; halfHeight: number }
export interface ArenaRock {
  x: number; y: number; z: number
  hx: number; hy: number; hz: number
  yaw: number
  variant: number
}
export interface ArenaTree { x: number; y: number; z: number; scale: number; yaw: number; variant: number }
/** One bay of arcade, in the yawed frame of its pier line. `from`/`to` in 0..1 trims broken bays. */
export interface ArenaArch {
  x: number; z: number; yaw: number
  radius: number; springY: number; deckY: number; halfWidth: number
  from: number; to: number
}
export interface ArenaBanner { x: number; y: number; z: number; height: number; yaw: number; hue: number }
export interface ArenaTrail { points: readonly ArenaPoint[]; halfWidth: number }

export interface ArenaLayout {
  /** Half extent of the square terrain mesh and its cell size, in metres. */
  terrainHalf: number
  terrainCell: number
  waterLevel: number
  playCenter: ArenaPoint
  playRadius: number
  creek: { points: readonly ArenaPoint[]; halfWidths: readonly number[] }
  trails: readonly ArenaTrail[]
  waystation: { x: number; y: number; z: number; yaw: number }
  relay: { x: number; y: number; z: number; yaw: number; centerY: number; innerRadius: number; outerRadius: number; halfDepth: number }
  stones: readonly ArenaStone[]
  columns: readonly ArenaColumn[]
  rocks: readonly ArenaRock[]
  steppingStones: readonly ArenaColumn[]
  trees: readonly ArenaTree[]
  arches: readonly ArenaArch[]
  banners: readonly ArenaBanner[]
}

export interface Arena {
  vertices: Float32Array
  indices: Uint32Array
  obstacles: ArenaObstacle[]
  layout: ArenaLayout
}

export const SPAWN: { x: number; z: number } = { x: 0, z: 14 }
/** Shared by the practice post collider, its visible rig and combat hit tests. */
export const TRAINING_SITE = { x: -4.2, z: 5.4 } as const

export const BEACONS: readonly { x: number; z: number }[] = [
  { x: 0.7, z: 3 }, // beside the path, straight ahead of spawn
  { x: -9.6, z: -4.2 }, // on the near bank of the creek bend
  { x: 9, z: -21.3 }, // top of the stairs, with a clear view of the awakening halo
]

// ---------------------------------------------------------------------------------------------
// Deterministic maths

function smooth(a: number, b: number, v: number): number {
  const t = Math.min(1, Math.max(0, (v - a) / (b - a)))
  return t * t * (3 - 2 * t)
}
function lerp(a: number, b: number, t: number): number { return a + (b - a) * t }

function hash2(ix: number, iz: number): number {
  let h = Math.imul(ix, 374761393) + Math.imul(iz, 668265263)
  h = Math.imul(h ^ (h >>> 13), 1274126177)
  return ((h ^ (h >>> 16)) >>> 0) / 4294967296
}
/** Smooth value noise in 0..1. */
function noise(x: number, z: number): number {
  const ix = Math.floor(x), iz = Math.floor(z)
  const fx = x - ix, fz = z - iz
  const ux = fx * fx * (3 - 2 * fx), uz = fz * fz * (3 - 2 * fz)
  return lerp(
    lerp(hash2(ix, iz), hash2(ix + 1, iz), ux),
    lerp(hash2(ix, iz + 1), hash2(ix + 1, iz + 1), ux),
    uz,
  )
}
function makeRandom(seed: number): () => number {
  let s = seed >>> 0
  return () => {
    s = (s + 0x6d2b79f5) >>> 0
    let t = Math.imul(s ^ (s >>> 15), 1 | s)
    t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t
    return ((t ^ (t >>> 14)) >>> 0) / 4294967296
  }
}

/** Centripetal-enough Catmull-Rom resample of hand-placed control points. */
function curve(control: readonly (readonly [number, number])[], perSpan: number): ArenaPoint[] {
  const out: ArenaPoint[] = []
  for (let i = 0; i < control.length - 1; i++) {
    const p1 = control[i]!, p2 = control[i + 1]!
    const p0 = control[i - 1] ?? [2 * p1[0] - p2[0], 2 * p1[1] - p2[1]] as const
    const p3 = control[i + 2] ?? [2 * p2[0] - p1[0], 2 * p2[1] - p1[1]] as const
    for (let k = 0; k < perSpan; k++) {
      const t = k / perSpan, t2 = t * t, t3 = t2 * t
      const at = (a: number, b: number, c: number, d: number): number =>
        0.5 * (2 * b + (c - a) * t + (2 * a - 5 * b + 4 * c - d) * t2 + (3 * b - a - 3 * c + d) * t3)
      out.push({ x: at(p0[0], p1[0], p2[0], p3[0]), z: at(p0[1], p1[1], p2[1], p3[1]) })
    }
  }
  const last = control[control.length - 1]!
  out.push({ x: last[0], z: last[1] })
  return out
}

let nearestIndex = 0
/** Distance to a polyline; leaves the winning segment in `nearestIndex`. */
function distanceTo(points: readonly ArenaPoint[], x: number, z: number): number {
  let best = Infinity
  for (let i = 0; i < points.length - 1; i++) {
    const a = points[i]!, b = points[i + 1]!
    const dx = b.x - a.x, dz = b.z - a.z
    const t = Math.min(1, Math.max(0, ((x - a.x) * dx + (z - a.z) * dz) / (dx * dx + dz * dz)))
    const ex = x - a.x - dx * t, ez = z - a.z - dz * t
    const d = ex * ex + ez * ez
    if (d < best) { best = d; nearestIndex = i }
  }
  return Math.sqrt(best)
}
/** Yaw that turns local +X onto the given ground direction (Three.js Y rotation). */
function yawAlong(dx: number, dz: number): number { return Math.atan2(-dz, dx) }

// ---------------------------------------------------------------------------------------------
// Composition: the route, the water and the Relay outcrop

const WATER_LEVEL = 0

/** The Reedbinder works from one fixed footing beside the creek-bend relay.
 * Local +X follows the flow. Its boom and feelers move above this footprint. */
export const REEDBINDER_SITE = { x: -7.7, z: -7.8, yaw: -0.22, waterLevel: WATER_LEVEL } as const

const HALF = 64
const CELL = 1
const N = (HALF * 2) / CELL
const PLAY: ArenaPoint = { x: 0, z: -6 }
const PLAY_RADIUS = 47

const RELAY_POS: ArenaPoint = { x: 11, z: -26 }
const TERRACE_TOP = 4.3
const RAMP_A: ArenaPoint = { x: 4.7, z: -12.7 }
const RAMP_B: ArenaPoint = { x: 8.3, z: -20.6 }
const RAMP_LOW = 0.75

const MAIN_TRAIL: ArenaTrail = {
  halfWidth: 1.05,
  points: curve([
    [2.2, 37.5], [2.6, 32], [1.4, 23], [0, 14], [-1.7, 8.5], [-1.5, 3.4], [0.4, -1.2], [2.1, -5.4],
    [2.7, -9], [RAMP_A.x, RAMP_A.z], [RAMP_B.x, RAMP_B.z], [9.8, -23.2],
  ], 7),
}
const TRAILS: readonly ArenaTrail[] = [
  MAIN_TRAIL,
  { halfWidth: 0.55, points: curve([[-1.6, 5], [-5.2, 0.6], [-9, -2.7], [-15, -2.2], [-22, -1.6], [-28, -1], [-32, -2.2]], 6) },
  { halfWidth: 0.5, points: curve([[-0.4, 12], [4.6, 8.6], [9.4, 6.4], [12, 5]], 6) },
]

const CREEK = curve([
  [-78, -112], [-58, -86], [-42, -64], [-30, -46], [-22.5, -36.5], [-15.6, -31], [-10.4, -25],
  [-10.6, -18.5], [-14, -13], [-10.8, -8.9], [-4, -7.9], [3, -9.1], [10, -8.4], [17, -5.2],
  [23.5, -1.4], [31, 1.4], [40, 1.6], [51, 6.5], [66, 15], [96, 22], [140, 44],
], 6)
const CREEK_HALF = CREEK.map((_, i) => 2.45 + 0.5 * Math.sin(i * 0.31) + 0.25 * Math.sin(i * 0.83 + 1))
const FORD: ArenaPoint = { x: 2.7, z: -9 }

function outcropRadius(x: number, z: number): number {
  const dx = (x - RELAY_POS.x) / 1.14, dz = (z - RELAY_POS.z) / 0.86
  return Math.hypot(dx, dz) * (1 + 0.24 * (noise(x * 0.23 + 40, z * 0.23) - 0.5))
}

/** The sculpted surface. The mesh samples this; `groundHeight` then reads the mesh. */
function sculpt(x: number, z: number): number {
  const creek = distanceTo(CREEK, x, z)
  const creekHalf = CREEK_HALF[nearestIndex]!
  const trail = distanceTo(MAIN_TRAIL.points, x, z)
  const calm = 0.2 + 0.8 * smooth(1.5, 9, trail)

  // Meadow bowl: everything drains toward the creek, so the spawn knoll overlooks the vale.
  let h = 0.45 + 2.35 * smooth(3, 22, creek)
  h += (noise(x * 0.047 + 7, z * 0.047 + 3) - 0.45) * 2.9 * smooth(7, 24, creek) * calm
  h += (noise(x * 0.19, z * 0.19) - 0.5) * 0.42 * smooth(4, 9, creek) * calm

  // The three green terraces that carry the Relay.
  const rd = outcropRadius(x, z)
  const terrace = 1.75 * (1 - smooth(14.2, 15.1, rd))
    + 1.25 * (1 - smooth(11.5, 12.4, rd))
    + (TERRACE_TOP - 3) * (1 - smooth(8.9, 9.8, rd))
  h = Math.max(h, terrace)

  // A walkable grade (~23 degrees) cut through the terraces for the trail.
  const rx = RAMP_B.x - RAMP_A.x, rz = RAMP_B.z - RAMP_A.z
  const t = Math.min(1, Math.max(0, ((x - RAMP_A.x) * rx + (z - RAMP_A.z) * rz) / (rx * rx + rz * rz)))
  const off = Math.hypot(x - RAMP_A.x - rx * t, z - RAMP_A.z - rz * t)
  h = lerp(h, lerp(RAMP_LOW, TERRACE_TOP, t), 1 - smooth(1.4, 2.7, off))

  // Rim of the vale: a steep grassy bank just inside the invisible boundary, then open country.
  const r = Math.hypot(x - PLAY.x, z - PLAY.z)
  const dry = smooth(3.5, 12, creek)
  // North-east, behind the Relay, the rim drops away so the halo frames open valley and sky.
  const depth = 17.75 - z, across = depth > 1 ? (x - 0.8) / depth : 9
  const vista = smooth(-0.14, 0.03, across) * (1 - smooth(0.46, 0.64, across)) * smooth(48, 60, depth)
  h += smooth(42.5, 50.5, r) * (3.8 + 3.4 * noise(x * 0.07 + 11, z * 0.07)) * dry * (1 - 0.82 * vista)
  h += smooth(56, 190, r) * ((5 + 26 * noise(x * 0.013 + 5, z * 0.013 + 9)) * smooth(6, 46, creek) * (1 - 0.94 * vista) - 5 * vista)

  // Creek channel, shallower at the ford.
  const ford = Math.exp(-((x - FORD.x) ** 2 + (z - FORD.z) ** 2) / 7)
  const bed = lerp(-0.62, -0.24, ford) - 0.12 * noise(x * 0.5, z * 0.5)
  return lerp(bed, h, smooth(creekHalf * 0.35, creekHalf + 1.7, creek))
}

let heightGrid: Float32Array | undefined
function heights(): Float32Array {
  if (heightGrid) return heightGrid
  const g = new Float32Array((N + 1) * (N + 1))
  for (let j = 0; j <= N; j++) {
    for (let i = 0; i <= N; i++) g[j * (N + 1) + i] = sculpt(-HALF + i * CELL, -HALF + j * CELL)
  }
  heightGrid = g
  return g
}

/**
 * Ground elevation. Inside the terrain mesh this is the exact triangle surface physics uses, so
 * props and feet never float; beyond it, the same sculpted function continues to the horizon.
 */
export function groundHeight(x: number, z: number): number {
  const gx = (x + HALF) / CELL, gz = (z + HALF) / CELL
  if (!(gx >= 0 && gz >= 0 && gx <= N && gz <= N)) return sculpt(x, z)
  const g = heights()
  const i = Math.min(N - 1, Math.floor(gx)), j = Math.min(N - 1, Math.floor(gz))
  const fx = gx - i, fz = gz - j, k = j * (N + 1) + i
  const b = g[k + 1]!, c = g[k + N + 1]!
  if (fx + fz <= 1) {
    const a = g[k]!
    return a + (b - a) * fx + (c - a) * fz
  }
  const d = g[k + N + 2]!
  return d + (c - d) * (1 - fx) + (b - d) * (1 - fz)
}

// ---------------------------------------------------------------------------------------------
// Stonework

const stones: ArenaStone[] = []
const columns: ArenaColumn[] = []
const arches: ArenaArch[] = []
const obstacles: ArenaObstacle[] = []

function box(x: number, y: number, z: number, hx: number, hy: number, hz: number, yaw: number): void {
  obstacles.push({ kind: 'box', x, y, z, hx, hy, hz, yaw })
}
function cylinder(c: ArenaColumn): void { obstacles.push({ kind: 'cylinder', ...c }) }

/** A stone volume given by its base and top elevation. */
function stone(
  style: ArenaStone['style'], x: number, z: number, base: number, top: number,
  hx: number, hz: number, yaw: number, tilt = 0,
): void {
  const y = (base + top) / 2, hy = (top - base) / 2
  stones.push({ style, x, y, z, hx, hy, hz, yaw, tilt })
  box(x, y, z, hx, hy, hz, yaw)
}

// Short treads can catch the capsule against the next riser when starting from rest.
// Keep the individual visible blocks, but sweep against a single solid wedge per flight.
function joinTreads(count: number, landingY?: number): void {
  const steps = stones.slice(-count)
  if (steps[0].y + steps[0].hy > steps[count - 1].y + steps[count - 1].hy) steps.reverse()
  const low = steps[0], high = steps[count - 1]
  const length = Math.hypot(high.x - low.x, high.z - low.z)
  const dx = (high.x - low.x) / length, dz = (high.z - low.z) / length
  let firstSlope = 0
  let halfWidth = low.hz
  for (let i = 1; i < count; i++) {
    const step = steps[i]
    const span = Math.hypot(step.x - low.x, step.z - low.z)
    if (span > 0) firstSlope = Math.max(firstSlope, (step.y + step.hy - low.y - low.hy) / span)
    halfWidth = Math.max(halfWidth, step.hz)
  }
  const points: number[] = []
  for (const step of [low, high]) {
    const offset = step === low ? -step.hx : step.hx
    const top = step === low ? low.y + low.hy - firstSlope * low.hx : landingY ?? high.y + high.hy
    // Each end keeps its own underside, so a flying stair stays open beneath.
    const bottom = step.y - step.hy
    for (const side of [-step.hz, step.hz]) {
      const x = step.x + offset * dx - side * dz
      const z = step.z + offset * dz + side * dx
      points.push(x, top, z, x, bottom, z)
    }
  }
  // Continue the first riser into the ground at a walkable angle. A vertical lip
  // here catches a slow capsule before Rapier can find the top of the incline.
  // The two sides can meet the creek bank at different heights.
  let approach = 0
  for (const i of [0, 6]) {
    const x = points[i], y = points[i + 1], z = points[i + 2]
    let run = 0
    while (run < 1.5 && y - run * 0.9 > groundHeight(x - dx * run, z - dz * run) - 0.04) run += 0.1
    if (run > 0) {
      points.push(x - dx * run, y - 0.9 * run, z - dz * run)
      approach = Math.max(approach, run)
    }
  }
  // Follow the upper profile across every tread center so terrain-bedded flights
  // track their visible stone tops instead of dipping below the middle steps.
  for (const step of steps) {
    const top = step.y + step.hy
    for (const side of [-step.hz, step.hz]) {
      points.push(step.x - side * dz, top, step.z + side * dx)
    }
  }
  obstacles.splice(-count, count, {
    kind: 'stairs', x: (low.x + high.x) / 2, z: (low.z + high.z) / 2,
    radius: Math.hypot(length / 2 + low.hx + approach, halfWidth), points: new Float32Array(points),
  })
}

const AQ_START: ArenaPoint = { x: -32, z: -6 }
const AQ_END: ArenaPoint = { x: -14, z: -34 }
const AQ_LEN = Math.hypot(AQ_END.x - AQ_START.x, AQ_END.z - AQ_START.z)
const AQ_DIR: ArenaPoint = { x: (AQ_END.x - AQ_START.x) / AQ_LEN, z: (AQ_END.z - AQ_START.z) / AQ_LEN }
const AQ_YAW = yawAlong(AQ_DIR.x, AQ_DIR.z)
const BAY = AQ_LEN / 5
const PIER_HX = 0.8, PIER_HZ = 1.15
const SPRING_Y = 4.7, DECK_Y = 8.3

/** Aqueduct-local (along, across) to world. +across faces the meadow. */
function aq(u: number, v: number): ArenaPoint {
  return { x: AQ_START.x + AQ_DIR.x * u - AQ_DIR.z * v, z: AQ_START.z + AQ_DIR.z * u + AQ_DIR.x * v }
}

/** Arcade bay between two piers; collision mirrors the masonry above the intrados. */
function arch(cx: number, cz: number, yaw: number, radius: number, springY: number, deckY: number, halfWidth: number, from: number, to: number): void {
  arches.push({ x: cx, z: cz, yaw, radius, springY, deckY, halfWidth, from, to })
  const cos = Math.cos(yaw), sin = Math.sin(yaw), steps = 8
  for (let i = 0; i < steps; i++) {
    const a = i / steps, b = (i + 1) / steps
    if (b <= from + 1e-6 || a >= to - 1e-6) continue
    const ua = (Math.max(a, from) * 2 - 1) * radius, ub = (Math.min(b, to) * 2 - 1) * radius
    const outer = Math.min(radius, Math.max(Math.abs(ua), Math.abs(ub)))
    const under = springY + Math.sqrt(radius * radius - outer * outer)
    const mid = (ua + ub) / 2
    box(cx + cos * mid, (under + deckY) / 2, cz - sin * mid, (ub - ua) / 2, (deckY - under) / 2, halfWidth, yaw)
  }
}

function buildAqueduct(): void {
  const pierTops = [DECK_Y, DECK_Y, DECK_Y, 5.5, DECK_Y, DECK_Y]
  pierTops.forEach((top, i) => {
    const p = aq(i * BAY, 0)
    const foot = groundHeight(p.x, p.z)
    stone('masonry', p.x, p.z, foot - 1.2, foot + 0.55, PIER_HX + 0.28, PIER_HZ + 0.28, AQ_YAW)
    stone('masonry', p.x, p.z, foot + 0.55, top, PIER_HX, PIER_HZ, AQ_YAW)
  })
  const radius = BAY / 2 - PIER_HX
  const bays: readonly [number, number, number][] = [[0, 0, 1], [1, 0, 1], [2, 0, 0.36], [4, 0, 1]]
  for (const [bay, from, to] of bays) {
    const p = aq((bay + 0.5) * BAY, 0)
    arch(p.x, p.z, AQ_YAW, radius, SPRING_Y, DECK_Y, PIER_HZ, from, to)
  }
  // Half-arches still reaching from the last pier toward open air.
  const tail = aq(5.5 * BAY, 0)
  arch(tail.x, tail.z, AQ_YAW, radius, SPRING_Y, DECK_Y, PIER_HZ, 0, 0.26)

  // Broken parapet lengths either side of the dry water channel: [from, to, side, height].
  const parapets: readonly [number, number, number, number][] = [
    [-0.8, 5.1, -1, 0.72], [6.4, 13.6, -1, 0.72], [14.2, 15.2, -1, 0.4],
    [7.6, 9.9, 1, 0.72], [11.1, 14.4, 1, 0.5],
    [25.9, 30.2, -1, 0.72], [31.1, 34, -1, 0.45], [26.4, 33.2, 1, 0.72],
  ]
  for (const [a, b, side, tall] of parapets) {
    const p = aq((a + b) / 2, side * (PIER_HZ - 0.19))
    stone('masonry', p.x, p.z, DECK_Y, DECK_Y + tall, (b - a) / 2, 0.19, AQ_YAW)
  }

  // Maintenance stair up the meadow side: the way onto the deck and the best view in the vale.
  const first = aq(-1.4, PIER_HZ + 0.72)
  const foot = groundHeight(first.x, first.z)
  const count = Math.ceil((DECK_Y - foot) / 0.34)
  const rise = (DECK_Y - foot) / count
  for (let i = 0; i < count; i++) {
    const p = aq(-1.4 + i * 0.44, PIER_HZ + 0.72)
    // A flying flight: its soffit climbs with the treads, leaving the arcade open behind it.
    const base = lerp(foot - 0.9, DECK_Y - 1.25, i / (count - 1))
    stone('masonry', p.x, p.z, base, foot + rise * (i + 1), 0.22, 0.7, AQ_YAW)
  }
  joinTreads(count)
  const landing = aq(-1.4 + count * 0.44 + 0.58, PIER_HZ + 0.72)
  stone('masonry', landing.x, landing.z, groundHeight(landing.x, landing.z) - 0.8, DECK_Y, 0.8, 0.7, AQ_YAW)

  // The collapsed third and fourth bays, lying where they fell.
  const fallen: readonly [number, number, number, number, number, number, number][] = [
    // along, across, hx, height, hz, yaw offset, tilt
    [16.6, 1.9, 1.25, 1.15, 0.85, 0.5, 0.05], [18.1, 0.2, 0.9, 0.85, 1.05, -0.3, -0.06],
    [17.4, 3.9, 0.8, 0.75, 0.6, 1.1, 0.08], [21.4, 2.3, 1.45, 1.35, 0.8, 0.22, -0.04],
    [22.6, 0.4, 0.75, 0.9, 0.85, 0.9, 0.07], [22.4, 4.1, 0.7, 0.55, 0.9, -0.5, 0.05],
    [15.4, -2.2, 0.85, 0.8, 0.7, 0.8, -0.05], [22, -2, 1.1, 1.0, 0.7, -0.35, 0.06],
  ]
  for (const [u, v, hx, tall, hz, turn, tilt] of fallen) {
    const p = aq(u, v), g = groundHeight(p.x, p.z)
    stone('block', p.x, p.z, g - 0.35, g + tall, hx, hz, AQ_YAW + turn, tilt)
  }
}

/** A lone surviving gate east of the Relay, continuing the skyline to the right of the halo. */
function buildEastGate(): void {
  const cx = 29.5, cz = -19, yaw = -0.42, radius = 2.35, c = Math.cos(yaw), s = Math.sin(yaw)
  const g = groundHeight(cx, cz)
  const spring = g + 3.5, deck = spring + 3.35
  for (const side of [-1, 1]) {
    const off = side * (radius + 0.75), x = cx + c * off, z = cz - s * off, foot = groundHeight(x, z)
    stone('masonry', x, z, foot - 1, foot + 0.5, 1, 1.2, yaw)
    stone('masonry', x, z, foot + 0.5, side < 0 ? deck + 0.9 : deck, 0.75, 0.95, yaw)
  }
  arch(cx, cz, yaw, radius, spring, deck, 0.95, 0, 1)
  const debris: readonly [number, number, number, number, number, number][] = [
    [4.9, 1.8, 0.95, 0.9, 0.7, 0.5], [5.9, 0.1, 0.7, 1.5, 0.75, -0.2], [-4.6, 2.2, 0.8, 0.7, 0.6, 1],
  ]
  for (const [u, v, hx, tall, hz, turn] of debris) {
    const x = cx + c * u + s * v, z = cz - s * u + c * v, foot = groundHeight(x, z)
    stone('block', x, z, foot - 0.35, foot + tall, hx, hz, yaw + turn, 0.05)
  }
}

/** Waystation footing right of spawn: stairs, a terrace and a jump line to its highest wall. */
function buildWaystation(): ArenaLayout['waystation'] {
  const cx = 16, cz = 4.6, yaw = 0.2, c = Math.cos(yaw), s = Math.sin(yaw)
  const at = (u: number, v: number): ArenaPoint => ({ x: cx + c * u + s * v, z: cz - s * u + c * v })
  const g = groundHeight(cx, cz), floor = g + 1.5
  const part = (style: ArenaStone['style'], u: number, v: number, base: number, top: number, hx: number, hz: number, turn = 0, tilt = 0): void => {
    const p = at(u, v)
    stone(style, p.x, p.z, base, top, hx, hz, yaw + turn, tilt)
  }
  part('masonry', 0, 0, g - 1.4, floor, 2.5, 2.2)
  for (let i = 0; i < 4; i++) part('block', -2.72 - i * 0.44, 0.5, g - 1.2, floor - 0.3 * (i + 0.5), 0.22, 1.15)
  joinTreads(4, floor)
  part('masonry', 2.2, -0.35, floor, floor + 2.5, 0.3, 1.85)
  part('masonry', 1.0, -1.9, floor, floor + 1.55, 0.9, 0.3)
  part('masonry', -0.55, -1.9, floor, floor + 0.75, 0.65, 0.3)
  part('block', 0.7, 1.55, floor, floor + 0.62, 0.62, 0.42, 0.3)
  // Debris settles on its own patch of slope, not at the platform's level.
  for (const [u, v, tall, hx, hz, turn, tilt] of [
    [4.3, 1.3, 0.95, 0.85, 0.7, 0.4, 0.04], [3.7, 3.3, 0.6, 1, 0.55, -0.35, -0.05], [-4.2, 3.3, 0.5, 0.75, 0.5, 0.9, 0.05],
  ] as const) {
    const p = at(u, v), foot = groundHeight(p.x, p.z)
    part('block', u, v, foot - 0.45, foot + tall, hx, hz, turn, tilt)
  }
  for (const [u, v, tall] of [[-2.0, -1.72, 2.7], [-2.0, 1.75, 1.05]] as const) {
    const p = at(u, v)
    columns.push({ x: p.x, y: floor + tall / 2, z: p.z, radius: 0.36, halfHeight: tall / 2 })
  }
  const drum = at(-4.9, -2.2)
  const dg = groundHeight(drum.x, drum.z)
  columns.push({ x: drum.x, y: dg + 0.2, z: drum.z, radius: 0.4, halfHeight: 0.42 })

  // The Blender asset's origin is the centre of the walkable floor. Its extra
  // supports are set directly into the existing two pillars and the east wall.
  for (const [u, v, base, top] of [
    [-2, -1.72, 2.7, 5.03], [-2, 1.75, 1.05, 4.57],
    [2.18, -1.8, 2.5, 5.18], [2.18, 1.25, 2.5, 5.67],
  ] as const) {
    cylinder({ ...at(u, v), y: floor + (base + top) / 2, radius: 0.09, halfHeight: (top - base) / 2 })
  }
  cylinder({ ...at(2.18, -1.8), y: floor + 5.485, radius: 0.25, halfHeight: 0.305 })
  // The low bench and spool support jumps. The upright loom stops the camera
  // before the back wall, without blocking the floor in front of the bench.
  const bench = at(1.5, -0.36), loom = at(1.78, -0.59)
  box(bench.x, floor + 0.49, bench.z, 0.4, 0.49, 0.96, yaw)
  box(loom.x, floor + 1.79, loom.z, 0.095, 0.81, 0.8, yaw)

  // The lens can look down from above or below the sagging cloth. A coarse
  // sample from the Blender weave keeps the open sides clear in both cases.
  const n = CANOPY_COLUMNS, rows = CANOPY_POINTS.length / (3 * n)
  const indices = new Uint32Array((rows - 1) * (n - 1) * 6)
  let k = 0
  for (let row = 0; row < rows - 1; row++) {
    for (let column = 0; column < n - 1; column++) {
      const a = row * n + column, b = a + n
      indices.set([a, b, a + 1, a + 1, b, b + 1], k)
      k += 6
    }
  }
  obstacles.push({ kind: 'canopy', x: cx, y: floor, z: cz, yaw, radius: 2.9, points: CANOPY_POINTS, indices })
  return { x: cx, y: floor, z: cz, yaw }
}

/** Broad worn treads bedded in the ramp. Low risers: they read as stairs but never snag feet. */
function buildRelaySteps(): void {
  const len = Math.hypot(RAMP_B.x - RAMP_A.x, RAMP_B.z - RAMP_A.z)
  const yaw = yawAlong(RAMP_B.x - RAMP_A.x, RAMP_B.z - RAMP_A.z)
  const count = 13
  for (let i = 0; i < count; i++) {
    const t = (i + 0.65) / count
    const x = lerp(RAMP_A.x, RAMP_B.x, t), z = lerp(RAMP_A.z, RAMP_B.z, t)
    const g = groundHeight(x, z)
    stone('block', x, z, g - 0.45, g + 0.13, len / count / 2 - 0.02, 1.12 + 0.16 * hash2(i, 91), yaw + (hash2(i, 17) - 0.5) * 0.07)
  }
  joinTreads(count)
}

// ---------------------------------------------------------------------------------------------
// The Relay's solid parts

const RELAY = {
  x: RELAY_POS.x, y: TERRACE_TOP, z: RELAY_POS.z,
  yaw: 0.17,
  centerY: TERRACE_TOP + 6,
  innerRadius: 5.45, outerRadius: 7.5, halfDepth: 1,
}

function buildRelayColliders(): void {
  const { x, y, z, yaw } = RELAY
  const c = Math.cos(yaw), s = Math.sin(yaw)
  cylinder({ x, y: y + 0.02, z, radius: 4.1, halfHeight: 0.2 })
  cylinder({ x, y: y + 0.18, z, radius: 3.2, halfHeight: 0.36 })
  // Seed cradle in the middle of the dais.
  cylinder({ x, y: y + 1.25, z, radius: 1.3, halfHeight: 0.85 })
  // Raking buttress shoes.
  for (const side of [-1, 1]) {
    const u = side * 5.6
    box(x + c * u, y + 0.9, z - s * u, 1.15, 1.3, 1.45, yaw)
  }
  // The halo itself, as a chain of blocks around both half-rings.
  const steps = 28, mid = (RELAY.innerRadius + RELAY.outerRadius) / 2, thick = (RELAY.outerRadius - RELAY.innerRadius) / 2
  const chord = (Math.PI / steps) * mid
  for (let i = 0; i < steps; i++) {
    const a = ((i + 0.5) / steps) * Math.PI * 2
    const u = Math.cos(a) * mid, v = Math.sin(a) * mid
    const hx = Math.abs(Math.sin(a)) * chord + Math.abs(Math.cos(a)) * thick * 0.92
    const hy = Math.abs(Math.cos(a)) * chord + Math.abs(Math.sin(a)) * thick * 0.92
    if (RELAY.centerY + v + hy < y) continue
    box(x + c * u, RELAY.centerY + v, z - s * u, hx, hy, RELAY.halfDepth, yaw)
  }
}

// ---------------------------------------------------------------------------------------------
// Rocks and trees

const rocks: ArenaRock[] = []
const trees: ArenaTree[] = []
const steppingStones: ArenaColumn[] = []
const banners: ArenaBanner[] = []

function rock(x: number, z: number, hx: number, hy: number, hz: number, yaw: number, sink = 0.4): void {
  const y = groundHeight(x, z) + hy * (1 - 2 * sink)
  rocks.push({ x, y, z, hx, hy, hz, yaw, variant: rocks.length % 4 })
  // Rock meshes are chamfered slabs inscribed in this box; trim it to their shoulders.
  box(x, y, z, hx * 0.9, hy * 0.96, hz * 0.9, yaw)
}

function clearOfStonework(x: number, z: number, margin: number): boolean {
  for (const o of obstacles) {
    const reach = o.kind === 'box' ? Math.hypot(o.hx, o.hz) : o.radius
    if ((x - o.x) ** 2 + (z - o.z) ** 2 < (reach + margin) ** 2) return false
  }
  return true
}
/** Signed distance in metres to the edge of the nearest path. Negative on packed ground. */
export function trailDistance(x: number, z: number): number {
  let d = Infinity
  for (const t of TRAILS) d = Math.min(d, distanceTo(t.points, x, z) - t.halfWidth)
  return d
}
function clearOfBeacons(x: number, z: number, margin: number): boolean {
  return BEACONS.every((b) => Math.hypot(x - b.x, z - b.z) > margin) && Math.hypot(x - SPAWN.x, z - SPAWN.z - 2) > margin + 3
}

function buildRocks(): void {
  // Hand-set accents: foreground anchors, creek boulders, a perch by the first beacon.
  const placed: readonly [number, number, number, number, number, number][] = [
    [-7.4, 8.6, 1.35, 0.75, 0.95, 0.5], [-8.9, 9.9, 0.75, 0.5, 0.6, 1.2], [7.6, 10.6, 0.9, 0.5, 0.7, -0.4],
    [4.9, 0.6, 1.25, 0.8, 0.95, 0.7], [6.3, 1.5, 0.7, 0.5, 0.6, 0.1],
    [-5.9, -5.4, 0.95, 0.65, 0.75, 0.3], [-13.6, -8.2, 1.2, 0.85, 1.0, 1.0], [-7.6, -12.4, 1.55, 1.1, 1.15, 0.2],
    [-6.2, -13.6, 0.85, 0.7, 0.8, 0.9], [7.3, -4.9, 1.1, 0.7, 0.85, -0.6], [12.2, -5, 0.8, 0.55, 0.75, 0.4],
    [19.8, -8.4, 1.4, 1.0, 1.1, 0.8], [27, 3.6, 1.5, 1.0, 1.2, 0.2], [-7.2, -21.6, 1.0, 0.8, 0.9, 0.4],
    [-19.4, -30.2, 1.4, 1.0, 1.1, 0.7], [-24.2, -34, 1.6, 1.2, 1.3, 0.2], [34, 6.2, 1.2, 0.9, 1.0, 1.1],
    [-24, 14, 2.2, 1.5, 1.6, 0.4], [-26.4, 15.4, 1.3, 0.9, 1.1, 1.0], [24, 19, 2.0, 1.4, 1.5, 0.9],
    [9, 27, 1.7, 1.1, 1.2, 0.3], [0.6, 39.4, 2.3, 1.7, 1.6, 0.3], [4.4, 38.6, 1.9, 1.3, 1.5, -0.4], [2.9, 41, 2.4, 2.1, 1.7, 0.9], [-11, 28, 1.5, 1.0, 1.3, 1.2], [-34, -26, 2.1, 1.5, 1.7, 0.6],
    [36, -14, 2.0, 1.4, 1.6, 0.1], [24, -38, 1.9, 1.4, 1.5, 0.7], [0, -40, 1.8, 1.2, 1.4, 0.3],
  ]
  for (const [x, z, hx, hy, hz, yaw] of placed) rock(x, z, hx, hy, hz, yaw)

  // Cliff faces of the outcrop: overlapping slabs set into each terrace lip.
  const random = makeRandom(4021)
  for (const [radius, tall, count] of [[14.5, 1.0, 17], [11.9, 0.8, 11], [9.3, 0.75, 8]] as const) {
    for (let i = 0; i < count; i++) {
      const a = ((i + random() * 0.8) / count) * Math.PI * 2
      let r = radius
      // March onto the noisy contour so slabs sit in the riser rather than on the lawn.
      for (let k = 0; k < 4; k++) {
        const px = RELAY_POS.x + Math.cos(a) * r * 1.14, pz = RELAY_POS.z + Math.sin(a) * r * 0.86
        r *= radius / outcropRadius(px, pz)
      }
      const x = RELAY_POS.x + Math.cos(a) * r * 1.14, z = RELAY_POS.z + Math.sin(a) * r * 0.86
      const size = 0.45 + random() ** 1.6 * 1.25
      if (trailDistance(x, z) < 1.1 + size || distanceTo(CREEK, x, z) < 2.4 || !clearOfBeacons(x, z, 2.2)) continue
      const yaw = yawAlong(-Math.sin(a) * 1.14, Math.cos(a) * 0.86) + (random() - 0.5) * 0.5
      rock(x, z, 0.75 + size * 0.85, tall * (0.62 + size * 0.42), 0.55 + size * 0.42, yaw, 0.56)
    }
  }

  // Boulders shouldering the rim so the boundary reads as a natural bank.
  for (let i = 0; i < 30; i++) {
    const a = ((i + random() * 0.7) / 30) * Math.PI * 2, r = 44.4 + random() * 3
    const x = PLAY.x + Math.cos(a) * r, z = PLAY.z + Math.sin(a) * r
    if (distanceTo(CREEK, x, z) < 3 || trailDistance(x, z) < 2.5) continue
    const size = 1.3 + random() * 1.5
    rock(x, z, size * 1.2, size * 0.85, size, random() * 3, 0.42)
  }

  for (let i = 0; i < 5; i++) {
    const t = (i + 0.5) / 5
    const x = lerp(2.0, 3.6, t) + (hash2(i, 5) - 0.5) * 0.5, z = lerp(-6.7, -11.5, t)
    const radius = 0.38 + hash2(i, 8) * 0.07
    steppingStones.push({ x, y: WATER_LEVEL - 0.12, z, radius, halfHeight: 0.26 })
  }
}

function tree(x: number, z: number, scale: number, yaw: number): void {
  const y = groundHeight(x, z)
  trees.push({ x, y, z, scale, yaw, variant: trees.length % 3 })
  cylinder({ x, y: y + 2.6, z, radius: 0.3 * scale, halfHeight: 3 })
}

/** Keeps the postcard clear: no pine may rise between the spawn camera and the halo or its sky. */
function blocksRelayView(x: number, z: number): boolean {
  const depth = 17.75 - z
  if (depth <= 0) return false
  const across = (x - 0.8) / depth
  return across > -0.03 && across < 0.5 && depth > 8
}

function buildTrees(): void {
  // Framing pines, placed by eye: a tall dark pair on the left, a counterweight on the right.
  const heroes: readonly [number, number, number][] = [
    [-12.8, 4.8, 1.5], [-15.9, 1.4, 1.2], [-17.2, 7.6, 1.35], [-13.4, 12.2, 1.05],
    [22, 2, 1.35], [25.4, 6.6, 1.3], [24.6, -5.6, 1.12], [21, 11.6, 1.4],
    [-37.5, 1.6, 1.3], [-4.6, -30.5, 1.05], [-7.2, -35.4, 1.3], [-2.2, -36.6, 1.15],
  ]
  heroes.forEach(([x, z, scale], i) => tree(x, z, scale, i * 1.7))

  const groves: readonly [number, number, number, number, number, number][] = [
    // x, z, radius, count, smallest, largest
    [-24, 3, 7, 7, 0.8, 1.4], [-37, -14, 6, 7, 0.9, 1.5], [-32, -30, 7, 8, 0.9, 1.55], [-27, 21, 8, 9, 0.8, 1.5],
    [-9, 33, 8, 7, 0.75, 1.35], [13, 31, 8, 8, 0.8, 1.45], [31, 20, 8, 9, 0.8, 1.5], [38, -8, 5, 5, 0.9, 1.45],
    [35, -27, 7, 8, 0.85, 1.5], [-13, -45, 8, 8, 0.85, 1.45], [27, -36, 5, 4, 0.8, 1.2], [-40, 4, 4, 4, 0.9, 1.4],
  ]
  const random = makeRandom(90210)
  for (const [gx, gz, radius, count, small, large] of groves) {
    let made = 0
    for (let tries = 0; made < count && tries < count * 14; tries++) {
      const a = random() * Math.PI * 2, r = Math.sqrt(random()) * radius
      const x = gx + Math.cos(a) * r, z = gz + Math.sin(a) * r
      const scale = lerp(small, large, 1 - r / radius * 0.75) * (0.88 + random() * 0.24), yaw = random() * Math.PI * 2
      if (Math.hypot(x - PLAY.x, z - PLAY.z) > 45.5 || trailDistance(x, z) < 2.4 || distanceTo(CREEK, x, z) < 4.4) continue
      if (blocksRelayView(x, z) || !clearOfStonework(x, z, 0.9) || !clearOfBeacons(x, z, 3.5)) continue
      if (trees.some((t) => Math.hypot(t.x - x, t.z - z) < 1.35 * (t.scale + scale))) continue
      tree(x, z, scale, yaw)
      made++
    }
  }
}

function buildBanners(): void {
  const placed: readonly [number, number, number, number][] = [
    // x, z, height, colour index
    [-6.6, 7.2, 3.5, 0], [5.5, -4.5, 3.3, 1], [2.2, -13.6, 3.7, 0], [6.1, -22, 4.0, 1], [16.9, -20.9, 4.2, 0], [13.1, 2.2, 3.4, 0],
  ]
  placed.forEach(([x, z, height, hue], i) => {
    const y = groundHeight(x, z)
    banners.push({ x, y, z, height, yaw: -0.35 + hash2(i, 33) * 0.4, hue })
    cylinder({ x, y: y + height / 2, z, radius: 0.09, halfHeight: height / 2 })
  })
}

function buildBoundary(): void {
  const sides = 40
  for (let i = 0; i < sides; i++) {
    const a = ((i + 0.5) / sides) * Math.PI * 2
    box(
      PLAY.x + Math.cos(a) * (PLAY_RADIUS + 0.5), 8, PLAY.z + Math.sin(a) * (PLAY_RADIUS + 0.5),
      (PLAY_RADIUS + 1) * Math.tan(Math.PI / sides) + 0.05, 16, 0.5, yawAlong(-Math.sin(a), Math.cos(a)),
    )
  }
}

let cached: Arena | undefined

/** Terrain triangles, colliders and the layout the renderer dresses. Deterministic and memoised. */
export function buildArena(): Arena {
  if (cached) return cached
  const g = heights(), w = N + 1
  const vertices = new Float32Array(w * w * 3)
  for (let j = 0, v = 0; j <= N; j++) {
    for (let i = 0; i <= N; i++) {
      vertices[v++] = -HALF + i * CELL
      vertices[v++] = g[j * w + i]!
      vertices[v++] = -HALF + j * CELL
    }
  }
  const indices = new Uint32Array(N * N * 6)
  for (let j = 0, k = 0; j < N; j++) {
    for (let i = 0; i < N; i++) {
      const a = j * w + i, b = a + 1, c = a + w, d = c + 1
      indices[k++] = a; indices[k++] = c; indices[k++] = b
      indices[k++] = b; indices[k++] = c; indices[k++] = d
    }
  }

  buildAqueduct()
  buildEastGate()
  const waystation = buildWaystation()
  buildRelaySteps()
  buildRelayColliders()
  for (const c of columns) cylinder(c)
  for (const b of BEACONS) {
    const y = groundHeight(b.x, b.z)
    cylinder({ x: b.x, y: y + 0.02, z: b.z, radius: 0.85, halfHeight: 0.12 })
    cylinder({ x: b.x, y: y + 0.55, z: b.z, radius: 0.2, halfHeight: 0.5 })
  }
  buildRocks()
  for (const s of steppingStones) cylinder(s)
  buildBanners()
  buildTrees()
  buildBoundary()

  // Protect the planted legs and chassis without blocking the bank or ford.
  const site = REEDBINDER_SITE
  const bed = groundHeight(site.x, site.z) - 0.1
  const top = site.waterLevel + 2.05
  box(site.x, (top + bed) / 2, site.z, 1.15, (top - bed) / 2, 0.62, site.yaw)

  // Waist-height practice post on the meadow west of the trail: blocks walking inside
  // the dummy in both physics worlds while keeping chest/head shots and camera clear.
  const postGround = groundHeight(TRAINING_SITE.x, TRAINING_SITE.z)
  const postBase = postGround - 0.16
  const postTop = postGround + 0.92
  cylinder({
    ...TRAINING_SITE,
    y: (postBase + postTop) / 2,
    radius: 0.26,
    halfHeight: (postTop - postBase) / 2,
  })

  cached = {
    vertices, indices, obstacles,
    layout: {
      terrainHalf: HALF, terrainCell: CELL, waterLevel: WATER_LEVEL,
      playCenter: PLAY, playRadius: PLAY_RADIUS,
      creek: { points: CREEK, halfWidths: CREEK_HALF },
      trails: TRAILS, relay: RELAY, waystation,
      stones, columns, rocks, steppingStones, trees, arches, banners,
    },
  }
  return cached
}
