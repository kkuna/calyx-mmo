import { noise, smooth } from './kit'

/**
 * Stream-power erosion on a square grid: rock rises, rivers cut it back to their outlets, and
 * slopes too steep to stand slide. A few implicit steps grow the branching spurs and gullies that
 * layered noise cannot fake. Pure arithmetic, deterministic, and free of Three.js.
 */
export interface Relief {
  readonly size: number
  /** Metres between samples. */
  readonly cell: number
  readonly height: Float32Array
  /** Upstream area in square metres; large along gullies and streams. */
  readonly flow: Float32Array
}

export interface ReliefOptions {
  /** Half extent of the square, in metres. */
  half: number
  coarse: number
  fine: number
  /** Rock uplift at a point. Zero or less pins the sample at `base`, making it an outlet. */
  uplift(x: number, z: number): number
  base: number
  /** Steepest stable gradient at a point, rise over run. */
  repose(x: number, z: number): number
}

const ERODE = 0.05

function settle(size: number, cell: number, height: Float32Array, uplift: Float32Array, repose: Float32Array, base: number, steps: number): Float32Array {
  const count = size * size, diagonal = Math.SQRT2 * cell
  const flow = new Float32Array(count)
  const receiver = new Int32Array(count), reach = new Float32Array(count)
  const pending = new Int32Array(count), order = new Int32Array(count)
  for (let j = 0; j < size; j++) {
    for (let i = 0; i < size; i++) {
      const k = j * size + i
      if (i === 0 || j === 0 || i === size - 1 || j === size - 1) uplift[k] = 0
      if (uplift[k]! <= 0) height[k] = base
    }
  }
  const around = [-size - 1, -size, -size + 1, -1, 1, size - 1, size, size + 1]
  const spans = around.map((_, n) => (n === 1 || n === 3 || n === 4 || n === 6 ? cell : diagonal))
  for (let step = 0; step < steps; step++) {
    pending.fill(0)
    for (let k = 0; k < count; k++) {
      receiver[k] = k
      if (uplift[k]! <= 0) continue
      let steepest = 0
      const h = height[k]!
      for (let n = 0; n < 8; n++) {
        const q = k + around[n]!, slope = (h - height[q]!) / spans[n]!
        if (slope > steepest) { steepest = slope; receiver[k] = q; reach[k] = spans[n]! }
      }
      if (receiver[k] !== k) pending[receiver[k]!]!++
    }
    // Peel the drainage tree from the ridges down; reversed, it visits every outlet before its feeders.
    let tail = 0
    for (let k = 0; k < count; k++) { flow[k] = cell * cell; if (pending[k] === 0) order[tail++] = k }
    for (let head = 0; head < tail; head++) {
      const k = order[head]!, r = receiver[k]!
      if (r === k) continue
      flow[r]! += flow[k]!
      if (--pending[r]! === 0) order[tail++] = r
    }
    for (let n = tail - 1; n >= 0; n--) {
      const k = order[n]!, r = receiver[k]!
      if (uplift[k]! <= 0) continue
      const risen = height[k]! + uplift[k]!
      if (r === k) { height[k] = risen; continue }
      const cut = (ERODE * Math.sqrt(flow[k]!)) / reach[k]!
      height[k] = Math.min((risen + cut * height[r]!) / (1 + cut), height[r]! + repose[k]! * reach[k]!)
    }
  }
  return flow
}

export function erode(options: ReliefOptions): Relief {
  const { coarse, fine, half, base } = options
  const uplift = new Float32Array(coarse * coarse), repose = new Float32Array(coarse * coarse)
  const first = new Float32Array(coarse * coarse), wide = (half * 2) / coarse, cell = (half * 2) / fine
  for (let j = 0; j < coarse; j++) {
    for (let i = 0; i < coarse; i++) {
      const k = j * coarse + i, x = (i + 0.5) * wide - half, z = (j + 0.5) * wide - half
      first[k] = base + noise(i * 0.31, j * 0.31 + 50) * 9 + noise(i * 0.97 + 9, j * 0.97) * 5
      uplift[k] = options.uplift(x, z)
      if (uplift[k]! > 0) repose[k] = options.repose(x, z)
    }
  }
  settle(coarse, wide, first, uplift, repose, base, 46)
  // Refine the settled drainage; the jitter seeds side gullies between the main spurs.
  const height = new Float32Array(fine * fine), fineUplift = new Float32Array(fine * fine), fineRepose = new Float32Array(fine * fine), ratio = coarse / fine
  for (let j = 0; j < fine; j++) {
    for (let i = 0; i < fine; i++) {
      const k = j * fine + i, x = (i + 0.5) * ratio - 0.5, z = (j + 0.5) * ratio - 0.5
      fineUplift[k] = sample(uplift, coarse, x, z)
      if (fineUplift[k]! <= 0) continue
      // Rock strength varies from rib to rib, which frets the cliffs into gullies and buttresses.
      fineRepose[k] = sample(repose, coarse, x, z) * (0.62 + 0.9 * noise(i * 0.37 + 70, j * 0.37))
      height[k] = sample(first, coarse, x, z) + (noise(i * 0.43 + 20, j * 0.43) - 0.5) * 9
    }
  }
  const flow = settle(fine, cell, height, fineUplift, fineRepose, base, 9)
  return { size: fine, cell, height, flow }
}

/** Bilinear read at fractional grid coordinates, clamped to the edge. */
export function sample(field: Float32Array, size: number, gx: number, gz: number): number {
  const x = Math.min(size - 1.001, Math.max(0, gx)), z = Math.min(size - 1.001, Math.max(0, gz))
  const i = Math.floor(x), j = Math.floor(z), fx = x - i, fz = z - j, k = j * size + i
  const a = field[k]! + (field[k + 1]! - field[k]!) * fx
  const b = field[k + size]! + (field[k + size + 1]! - field[k + size]!) * fx
  return a + (b - a) * fz
}

/** Catmull-Rom read: keeps the crest lines sharp without showing the grid. */
export function sampleSmooth(field: Float32Array, size: number, gx: number, gz: number): number {
  const x = Math.min(size - 2.001, Math.max(1, gx)), z = Math.min(size - 2.001, Math.max(1, gz))
  const i = Math.floor(x), j = Math.floor(z), fx = x - i, fz = z - j
  let sum = 0
  const x2 = fx * fx, x3 = x2 * fx, z2 = fz * fz, z3 = z2 * fz
  const a = (2 * x2 - x3 - fx) / 2, b = (3 * x3 - 5 * x2 + 2) / 2, c = (4 * x2 - 3 * x3 + fx) / 2, d = (x3 - x2) / 2
  for (let n = -1; n < 3; n++) {
    const k = (j + n) * size + i
    const w = n === -1 ? (2 * z2 - z3 - fz) / 2 : n === 0 ? (3 * z3 - 5 * z2 + 2) / 2 : n === 1 ? (4 * z2 - 3 * z3 + fz) / 2 : (z3 - z2) / 2
    sum += w * (field[k - 1]! * a + field[k]! * b + field[k + 1]! * c + field[k + 2]! * d)
  }
  return sum
}

/**
 * How much of the sun reaches each sample, 0..1, by carrying ridge shadows downwind one row at a
 * time. `toSun` points from the ground to the sun.
 */
export function sunlight(height: Float32Array, size: number, cell: number, toSun: { x: number; y: number; z: number }): Float32Array {
  const lit = new Float32Array(size * size).fill(1), shadow = new Float32Array(size * size).fill(-1e4)
  const alongZ = Math.abs(toSun.z) >= Math.abs(toSun.x)
  const main = alongZ ? toSun.z : toSun.x, lean = (alongZ ? toSun.x : toSun.z) / Math.abs(main), toward = Math.sign(main)
  const drop = (toSun.y / Math.abs(main)) * cell
  const at = (row: number, u: number): number => (alongZ ? row * size + u : u * size + row)
  for (let n = 1; n < size; n++) {
    const row = toward > 0 ? size - 1 - n : n, from = row + toward
    for (let u = 0; u < size; u++) {
      const s = Math.min(size - 1.001, Math.max(0, u + lean)), a = Math.floor(s), f = s - a, p = at(from, a), q = at(from, a + 1), k = at(row, u)
      const edge = Math.max(shadow[p]!, height[p]!) * (1 - f) + Math.max(shadow[q]!, height[q]!) * f - drop
      shadow[k] = edge
      lit[k] = 1 - smooth(-0.5, 7, edge - height[k]!)
    }
  }
  return lit
}
