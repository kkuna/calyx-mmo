import * as THREE from 'three'
import { lerp, makeRandom } from './kit'

/**
 * Every leaf, needle, frond and seed head in the vale, drawn stroke by stroke at load time.
 * R: tone (veins, folds, overlap shadow), G: a random per leaf, B: accent (twig, straw, petal), A: cover.
 */
export type Spray =
  | 'oak' | 'beech' | 'birch' | 'needle'
  | 'frond' | 'twig' | 'tussock' | 'straw'
  | 'canopy' | 'umbel' | 'daisy' | 'spike'

const SPRAYS: readonly Spray[] = [
  'oak', 'beech', 'birch', 'needle', 'frond', 'twig', 'tussock', 'straw', 'canopy', 'umbel', 'daisy', 'spike',
]
const S = 512, COLUMNS = 4, ROWS = 3, LEVELS = 7
/** Shared by the shader and the mip builder, so distant foliage keeps its density. */
export const LEAF_CUTOFF = 0.42

/** Cell corners in texture space: u0, v0, width, height. The stem enters at the bottom centre. */
export function sprayRect(spray: Spray): readonly [number, number, number, number] {
  const i = SPRAYS.indexOf(spray), pad = 5
  return [
    ((i % COLUMNS) * S + pad) / (COLUMNS * S), (Math.floor(i / COLUMNS) * S + pad) / (ROWS * S),
    (S - pad * 2) / (COLUMNS * S), (S - pad * 2) / (ROWS * S),
  ]
}

type Outline = Float32Array
/** Half-width along a leaf, tabulated because every texel asks for it. */
const STEPS = 128
const outline = (shape: (u: number) => number): Outline => Float32Array.from({ length: STEPS + 1 }, (_, i) => shape(i / STEPS))
const oval = (u: number): number => Math.pow(Math.sin(Math.PI * Math.pow(u, 0.72)), 0.9)
const ovate = outline(oval)
const lobed = outline((u) => oval(u) * (0.74 + 0.26 * Math.cos(u * 25 + 2.6)) * (0.72 + 0.5 * u))
const round = outline((u) => Math.sqrt(Math.max(0, 1 - (u * 2 - 1) ** 2)) * (0.9 + 0.1 * Math.cos(u * 40)))
const lance = outline((u) => Math.pow(Math.sin(Math.PI * Math.pow(Math.min(1, u + 0.04), 0.6)), 0.8))

const clamp01 = (v: number): number => v < 0 ? 0 : v > 1 ? 1 : v

/** One atlas cell. Coordinates run 0..1 with y up. */
class Plate {
  readonly px = new Float32Array(S * S * 4)

  private blend(k: number, cover: number, tone: number, hue: number, accent: number): void {
    const { px } = this, a = px[k + 3]!, out = a + cover * (1 - a)
    if (out <= 0) return
    const keep = (a * (1 - cover)) / out, add = cover / out
    px[k] = px[k]! * keep + tone * add
    px[k + 1] = px[k + 1]! * keep + hue * add
    px[k + 2] = px[k + 2]! * keep + accent * add
    px[k + 3] = out
  }

  /** A blade with a midrib, one side folded into shade, casting onto whatever it overlaps. */
  leaf(x: number, y: number, angle: number, length: number, half: number, shape: Outline, tone: number, hue: number, accent = 0): void {
    const X = x * S, Y = y * S, L = length * S, H = half * S, c = Math.cos(angle), s = Math.sin(angle)
    const reach = H + 4, ex = X + c * L, ey = Y + s * L
    const i0 = Math.max(0, Math.floor(Math.min(X, ex) - reach)), i1 = Math.min(S - 1, Math.ceil(Math.max(X, ex) + reach))
    const j0 = Math.max(0, Math.floor(Math.min(Y, ey) - reach)), j1 = Math.min(S - 1, Math.ceil(Math.max(Y, ey) + reach))
    for (let j = j0; j <= j1; j++) {
      for (let i = i0; i <= i1; i++) {
        const dx = i + 0.5 - X, dy = j + 0.5 - Y, u = (dx * c + dy * s) / L, v = dy * c - dx * s
        if (u < -0.06 || u > 1.06) continue
        const w = H * shape[Math.round(clamp01(u) * STEPS)]!, k = (j * S + i) * 4, d = w - Math.abs(v)
        if (H > 2 && this.px[k + 3]! > 0) this.px[k] = this.px[k]! * (1 - 0.2 * clamp01((d + 3.5) / 3.5))
        if (u < 0 || u > 1) continue
        const cover = clamp01(d + 0.5)
        if (cover <= 0) continue
        const vein = H > 5 ? 0.06 * Math.sin((u * 9 - Math.abs(v) / H) * 6.283) : 0
        const rib = H > 2 && Math.abs(v) < 0.9 ? 0.16 : 0
        this.blend(k, cover, tone * ((v > 0 ? 1.1 : 0.84) * (0.82 + 0.26 * u) + vein + rib), hue, accent)
      }
    }
  }

  /** Tapered round stroke. */
  stroke(x0: number, y0: number, x1: number, y1: number, w0: number, w1: number, tone: number, hue: number, accent: number): void {
    const ax = x0 * S, ay = y0 * S, dx = (x1 - x0) * S, dy = (y1 - y0) * S, l2 = dx * dx + dy * dy || 1e-6
    const r = Math.max(w0, w1) * S * 0.5 + 1
    const i0 = Math.max(0, Math.floor(Math.min(ax, ax + dx) - r)), i1 = Math.min(S - 1, Math.ceil(Math.max(ax, ax + dx) + r))
    const j0 = Math.max(0, Math.floor(Math.min(ay, ay + dy) - r)), j1 = Math.min(S - 1, Math.ceil(Math.max(ay, ay + dy) + r))
    const inv = 1 / Math.sqrt(l2)
    for (let j = j0; j <= j1; j++) {
      for (let i = i0; i <= i1; i++) {
        const px = i + 0.5 - ax, py = j + 0.5 - ay, t = clamp01((px * dx + py * dy) / l2)
        const ox = px - dx * t, oy = py - dy * t, w = lerp(w0, w1, t) * S * 0.5
        // Hairlines thinner than a pixel fade instead of breaking up.
        const cover = clamp01(w - Math.sqrt(ox * ox + oy * oy) + 0.5) * Math.min(1, w * 2 + 0.15)
        if (cover <= 0) continue
        const side = (px * dy - py * dx) * inv / Math.max(w, 0.5)
        this.blend((j * S + i) * 4, cover, tone * (1 + 0.2 * Math.max(-1, Math.min(1, side))), hue, accent)
      }
    }
  }
}

interface Pen { plate: Plate; random: () => number }
/** Walks a wavering line, calling `visit` at each joint; returns its tip. */
function wander(pen: Pen, x: number, y: number, angle: number, length: number, bend: number, w0: number, w1: number, accent: number, visit?: (x: number, y: number, angle: number, t: number) => void, tone = 0.42): [number, number, number] {
  const steps = Math.max(3, Math.round(length * 24)), d = length / steps, hue = pen.random()
  for (let i = 0; i < steps; i++) {
    const nx = x + Math.cos(angle) * d, ny = y + Math.sin(angle) * d
    pen.plate.stroke(x, y, nx, ny, lerp(w0, w1, i / steps), lerp(w0, w1, (i + 1) / steps), tone, hue, accent)
    x = nx; y = ny
    angle += bend / steps + (pen.random() - 0.5) * 0.1
    visit?.(x, y, angle, (i + 1) / steps)
  }
  return [x, y, angle]
}

interface Broadleaf { outline: Outline; length: number; half: number; shoots: number; gap: number; open: number }
/** A forked twig carrying alternate leaves: open enough that sky shows through it. */
function broadleaf(pen: Pen, o: Broadleaf): void {
  const { plate, random } = pen
  const leaves: [number, number, number, number, number][] = []
  const dress = (x0: number, y0: number, angle0: number, length: number, bend: number, width: number): void => {
    let travelled = 0, side = random() < 0.5 ? 1 : -1, last = 0
    const tip = wander(pen, x0, y0, angle0, length, bend, width, 0.0022, 1, (x, y, angle, t) => {
      travelled = t * length
      if (t < 0.16 || travelled - last < o.gap) return
      last = travelled
      side = -side
      const size = o.length * lerp(1, 0.68, t) * (0.72 + random() * 0.5)
      leaves.push([x, y, angle + side * (o.open + (random() - 0.5) * 0.6), size, random()])
    })
    leaves.push([tip[0], tip[1], tip[2] + (random() - 0.5) * 0.3, o.length * 0.85, random()])
  }
  dress(0.5, 0, Math.PI / 2, 0.84, (random() - 0.5) * 0.4, 0.011)
  for (let i = 0; i < o.shoots; i++) {
    const t = i / o.shoots, side = i % 2 ? 1 : -1, long = 0.72 + random() * 0.5
    dress(0.5 + side * 0.006, 0.1 + t * 0.6, Math.PI / 2 - side * (0.95 - t * 0.3 + (random() - 0.5) * 0.3), lerp(0.44, 0.2, t) * long, side * 0.5, 0.006)
  }
  // Rear leaves first and darker, so the spray has depth rather than reading as a stencil.
  leaves.sort((a, b) => a[4] - b[4])
  leaves.forEach(([x, y, angle, size, hue], i) => {
    plate.leaf(x, y, angle, size, size * o.half * (0.62 + 0.38 * random()), o.outline, lerp(0.3, 0.62, i / leaves.length) * (0.85 + random() * 0.3), hue)
  })
}

function needles(pen: Pen): void {
  const { plate, random } = pen
  const shoot = (x0: number, y0: number, angle0: number, length: number, bend: number, width: number): void => {
    const hue = random(), steps = Math.ceil(length * S / 2.6)
    let x = x0, y = y0, angle = angle0
    for (let i = 0; i < steps; i++) {
      const t = i / steps
      x += Math.cos(angle) * length / steps; y += Math.sin(angle) * length / steps; angle += bend / steps
      for (const side of [-1, 1]) {
        const a = angle + side * (0.62 - t * 0.3 + (random() - 0.5) * 0.45), l = 0.05 * (0.65 + random() * 0.5) * (1 - 0.4 * t)
        plate.stroke(x, y, x + Math.cos(a) * l, y + Math.sin(a) * l, 0.0048, 0.0026, lerp(0.28, 0.66, random()) * (0.8 + 0.35 * t), clamp01(hue + (random() - 0.5) * 0.4), 0)
      }
    }
    wander(pen, x0, y0, angle0, length * 0.9, bend, width, 0.003, 1, undefined, 0.3)
  }
  for (let i = 0; i < 15; i++) {
    const t = i / 15, side = i % 2 ? 1 : -1
    shoot(0.5, 0.05 + t * 0.72, Math.PI / 2 - side * (0.98 - t * 0.35 + (random() - 0.5) * 0.22), lerp(0.42, 0.13, t ** 1.2) * (0.72 + random() * 0.42), side * 0.35, 0.006)
  }
  shoot(0.5, 0, Math.PI / 2, 0.93, 0.05, 0.012)
}

function frond(pen: Pen): void {
  const { plate, random } = pen, pairs = 19
  for (let i = pairs - 1; i >= 0; i--) {
    const t = i / pairs, y = 0.13 + t * 0.84, reach = 0.44 * Math.pow(1 - t, 0.82) * (0.72 + 0.28 * Math.min(1, t * 9)) + 0.012
    for (const side of [-1, 1]) {
      const a0 = Math.PI / 2 - side * (1.22 - t * 0.45 + (random() - 0.5) * 0.1), tone = lerp(0.38, 0.56, random()), hue = random()
      const n = Math.max(3, Math.round(reach * 52))
      let x = 0.5, yy = y, a = a0
      for (let k = 0; k < n; k++) {
        const q = k / n
        x += Math.cos(a) * reach / n; yy += Math.sin(a) * reach / n; a += side * 0.45 / n
        const leaflet = 0.05 * (1 - q * 0.8) * (0.4 + 0.6 * Math.min(1, reach * 4)) * (0.85 + random() * 0.3)
        for (const s2 of [-1, 1]) plate.leaf(x, yy, a + s2 * 1.1, leaflet, leaflet * 0.24, lance, tone * (0.85 + random() * 0.3), clamp01(hue + (random() - 0.5) * 0.3))
      }
      plate.stroke(0.5, y, x, yy, 0.005, 0.002, 0.5, hue, 0.5)
    }
  }
  plate.stroke(0.5, 0, 0.5, 0.97, 0.011, 0.002, 0.46, 0.5, 0.8)
}

function twigs(pen: Pen): void {
  const { random } = pen
  const fork = (x: number, y: number, angle: number, length: number, width: number, depth: number): void => {
    wander(pen, x, y, angle, length, (random() - 0.5) * 0.7, width, width * 0.5, 1, (px, py, a, t) => {
      if (depth === 0 || t < 0.2 || random() > 0.42) return
      const side = random() < 0.5 ? 1 : -1
      fork(px, py, a + side * (0.45 + random() * 0.5), length * (0.42 + random() * 0.28) * (1.1 - t * 0.5), width * 0.55, depth - 1)
    }, 0.4 + random() * 0.14)
  }
  fork(0.5, 0, Math.PI / 2, 0.66, 0.013, 3)
  fork(0.5, 0.1, Math.PI / 2 - 0.55, 0.5, 0.008, 2)
  fork(0.5, 0.16, Math.PI / 2 + 0.55, 0.5, 0.008, 2)
}

/** Arching grass blades from a tight crown. */
function blades(pen: Pen, count: number, tall: number, width: number, straw: number): void {
  const { plate, random } = pen
  for (let b = 0; b < count; b++) {
    const back = 1 - b / count, out = (random() - 0.5) * 2, height = tall * (0.45 + 0.55 * random()) * (1 - 0.3 * Math.abs(out))
    let x = 0.5 + out * 0.15, y = 0, a = Math.PI / 2 - out * 0.34, droop = -out * (0.3 + random() * 1.1)
    if (random() < 0.12) droop *= 2.4
    const hue = random(), accent = random() < straw ? 0.55 + random() * 0.45 : random() * 0.25, w = width * (0.6 + random() * 0.7), steps = 11
    for (let i = 0; i < steps; i++) {
      const t = i / steps, n = (i + 1) / steps, d = height / steps
      const nx = x + Math.cos(a) * d, ny = y + Math.sin(a) * d
      plate.stroke(x, y, nx, ny, w * (1 - t ** 2.2), w * (1 - n ** 2.2) + 0.0008, lerp(0.3, 0.6, t) * (1.1 - back * 0.4), hue, clamp01(accent + t * 0.25))
      x = nx; y = ny; a += (droop / steps) * (0.4 + 1.6 * t)
    }
  }
}

function straw(pen: Pen): void {
  const { plate, random } = pen
  blades(pen, 34, 0.5, 0.0085, 0.3)
  for (let c = 0; c < 19; c++) {
    const out = (random() - 0.5) * 2, hue = random(), tall = (0.72 + random() * 0.24) * (1 - 0.16 * Math.abs(out))
    let x = 0.5 + out * 0.12, y = 0, a = Math.PI / 2 - out * 0.24
    const steps = 20, bend = -out * (0.3 + random() * 0.6)
    for (let i = 0; i < steps; i++) {
      const t = i / steps, nx = x + Math.cos(a) * tall / steps, ny = y + Math.sin(a) * tall / steps
      plate.stroke(x, y, nx, ny, 0.0052 - t * 0.0026, 0.005 - t * 0.0026, lerp(0.34, 0.58, t), hue, 0.45 + 0.5 * t)
      x = nx; y = ny; a += (bend / steps) * (0.3 + 1.7 * t)
      if (t < 0.62) continue
      // Loose panicle: slim spikelets pressed close to the stem, nodding at the tip.
      for (let k = 0; k < 5; k++) {
        const side = k % 2 ? 1 : -1, q = (t - 0.62) / 0.38, l = lerp(0.029, 0.014, q) * (0.7 + random() * 0.6), b = a + side * (0.16 + random() * 0.5) * (1.1 - q * 0.6)
        const off = random() / steps * tall, sx = x - Math.cos(a) * off, sy = y - Math.sin(a) * off, out2 = random() * 0.02 * (1 - q)
        plate.leaf(sx + Math.cos(b) * out2, sy + Math.sin(b) * out2, b, l, 0.0031, lance, 0.4 + random() * 0.3, hue, 1)
      }
    }
  }
}

/** A whole leafy bough seen from afar. */
function canopy(pen: Pen): void {
  const { plate, random } = pen
  wander(pen, 0.5, 0, Math.PI / 2, 0.6, 0.2, 0.016, 0.005, 1)
  const pads: [number, number, number][] = Array.from({ length: 15 }, (_, i) => {
    const a = i * 2.4, r = Math.sqrt((i + 0.4) / 15) * 0.37
    return [0.5 + Math.cos(a) * r, 0.53 + Math.sin(a) * r * 0.98, 0.055 + random() * 0.055]
  })
  for (let layer = 0; layer < 3; layer++) {
    for (const [cx, cy, r] of pads) {
      for (let i = 0; i < 24; i++) {
        const a = random() * 6.283, q = Math.sqrt(random()) * r * 1.3, size = 0.026 + random() * 0.018
        plate.leaf(cx + Math.cos(a) * q, cy + Math.sin(a) * q, random() * 6.283, size, size * 0.34, ovate, (0.3 + layer * 0.11) * (0.8 + random() * 0.4) * (0.9 + Math.sin(a) * 0.16), random())
      }
    }
  }
}

/** Slender stems with small heads; `head` paints one bloom at the tip. */
function wildflowers(pen: Pen, stems: number, tall: number, head: (x: number, y: number, angle: number, size: number) => void, along = false): void {
  const { plate, random } = pen
  blades(pen, 18, 0.34, 0.009, 0.05)
  for (let i = 0; i < stems; i++) {
    const out = ((i + 0.5) / stems - 0.5) * 2, lean = Math.PI / 2 - out * 0.34 + (random() - 0.5) * 0.14
    const height = tall * (0.62 + random() * 0.38), tips: [number, number, number][] = []
    const end = wander(pen, 0.5 + out * 0.1, 0, lean, height, -out * 0.18, 0.0062, 0.0034, 0.1, (x, y, a, t) => {
      if (t < 0.5 && random() < 0.34) {
        const side = random() < 0.5 ? 1 : -1, l = 0.045 + random() * 0.045
        plate.leaf(x, y, a + side * 0.8, l, l * 0.13, lance, 0.45 + random() * 0.15, random())
      } else if (along && t > 0.5) tips.push([x, y, a])
      else if (!along && t > 0.52 && t < 0.72 && random() < 0.24) {
        const side = random() < 0.5 ? 1 : -1, fork = wander(pen, x, y, a + side * 0.5, 0.1 + random() * 0.07, -side * 0.35, 0.004, 0.003, 0.1)
        tips.push(fork)
      }
    }, 0.48)
    tips.push(end)
    tips.forEach(([x, y, a], k) => head(x, y, a, along ? 1 - (k / tips.length) * 0.75 : 0.8 + random() * 0.4))
  }
}

function paint(spray: Spray, pen: Pen): void {
  const { plate, random } = pen
  switch (spray) {
    case 'oak': return broadleaf(pen, { outline: lobed, length: 0.112, half: 0.36, shoots: 14, gap: 0.027, open: 0.85 })
    case 'beech': return broadleaf(pen, { outline: ovate, length: 0.098, half: 0.31, shoots: 14, gap: 0.024, open: 0.8 })
    case 'birch': return broadleaf(pen, { outline: ovate, length: 0.064, half: 0.41, shoots: 15, gap: 0.024, open: 1.05 })
    case 'needle': return needles(pen)
    case 'frond': return frond(pen)
    case 'twig': return twigs(pen)
    case 'tussock': return blades(pen, 110, 0.9, 0.0095, 0.42)
    case 'straw': return straw(pen)
    case 'canopy': return canopy(pen)
    // Yarrow: flat plates of tiny florets, seen from the side.
    case 'umbel': return wildflowers(pen, 8, 0.86, (x, y, _a, size) => {
      for (let i = 0; i < 44; i++) {
        const u = (random() - 0.5) * 2, px = x + u * 0.042 * size, py = y + 0.014 * (1 - u * u) + random() * 0.012
        if (i < 9) plate.stroke(x, y - 0.03, px, py, 0.0026, 0.002, 0.42, 0.5, 0.15)
        plate.leaf(px, py, random() * 6.283, 0.0115, 0.0046, round, 0.5 + random() * 0.24, random(), 1)
      }
    })
    // Knapweed and scabious: shaggy buttons on a dark knop.
    case 'daisy': return wildflowers(pen, 8, 0.84, (x, y, a, size) => {
      for (let i = 0; i < 17; i++) {
        const t = (i / 16 - 0.5) * 2, b = a + t * 1.45, l = 0.034 * size * (0.8 + random() * 0.35)
        plate.leaf(x, y, b, l, l * 0.15, lance, 0.42 + random() * 0.3, random(), 1)
      }
      plate.leaf(x - Math.cos(a) * 0.016 * size, y - Math.sin(a) * 0.016 * size, a, 0.024 * size, 0.0085 * size, round, 0.34, 0.5, 0.1)
    })
    // Sage and willowherb: loose spires, opening from the bottom.
    case 'spike': return wildflowers(pen, 7, 0.94, (x, y, a, size) => {
      for (const side of [-1, 1]) {
        if (random() < 0.12) continue
        const l = 0.03 * size * (0.75 + random() * 0.5)
        plate.leaf(x, y, a + side * (0.95 + random() * 0.3), l, l * 0.27, ovate, 0.42 + random() * 0.28, random(), 1)
      }
    }, true)
  }
}

/** Averages 2x2 texels, weighting colour by cover so clear texels never tint the leaves. */
function halve(source: Float32Array, size: number): Float32Array {
  const half = size >> 1, next = new Float32Array(half * half * 4)
  for (let j = 0; j < half; j++) {
    for (let i = 0; i < half; i++) {
      const p0 = (j * 2 * size + i * 2) * 4, p1 = p0 + 4, p2 = p0 + size * 4, p3 = p2 + 4, k = (j * half + i) * 4
      const a0 = source[p0 + 3]!, a1 = source[p1 + 3]!, a2 = source[p2 + 3]!, a3 = source[p3 + 3]!, sum = a0 + a1 + a2 + a3
      if (sum <= 0) continue
      for (let c = 0; c < 3; c++) next[k + c] = (source[p0 + c]! * a0 + source[p1 + c]! * a1 + source[p2 + c]! * a2 + source[p3 + c]! * a3) / sum
      next[k + 3] = sum / 4
    }
  }
  return next
}
function share(source: Float32Array): number {
  let covered = 0
  for (let k = 3; k < source.length; k += 4) if (source[k]! >= LEAF_CUTOFF) covered++
  return covered / (source.length / 4)
}
/** Averaging thins fine foliage away: finds the gain that lets the same share of texels pass the cutoff. */
function coverageGain(source: Float32Array, wanted: number): number {
  const histogram = new Uint32Array(256)
  for (let k = 3; k < source.length; k += 4) histogram[Math.min(255, Math.floor(source[k]! * 255))]!++
  let count = 0, bin = 255
  while (bin > 1 && count + histogram[bin]! < wanted * source.length / 4) count += histogram[bin--]!
  return Math.min(5, Math.max(1, LEAF_CUTOFF / (bin / 255)))
}
/** Writes one cell, bleeding its average colour outward so filtered edges never pick up a dark fringe. */
function store(source: Float32Array, size: number, gain: number, out: Uint8Array, stride: number, ox: number, oy: number): void {
  let r = 0, g = 0, b = 0, total = 0
  for (let k = 0; k < source.length; k += 4) { const a = source[k + 3]!; r += source[k]! * a; g += source[k + 1]! * a; b += source[k + 2]! * a; total += a }
  r = Math.round(r / total * 255); g = Math.round(g / total * 255); b = Math.round(b / total * 255)
  for (let j = 0; j < size; j++) {
    for (let i = 0; i < size; i++) {
      const k = (j * size + i) * 4, o = ((oy + j) * stride + ox + i) * 4, a = source[k + 3]!
      if (a <= 0) { out[o] = r; out[o + 1] = g; out[o + 2] = b; continue }
      out[o] = Math.min(255, source[k]! * 255); out[o + 1] = Math.min(255, source[k + 1]! * 255); out[o + 2] = Math.min(255, source[k + 2]! * 255); out[o + 3] = Math.min(255, a * gain * 255)
    }
  }
}

export function makeFoliageAtlas(): THREE.DataTexture {
  const width = COLUMNS * S, height = ROWS * S
  const levels = Array.from({ length: LEVELS }, (_, l) => ({ data: new Uint8Array((width >> l) * (height >> l) * 4), width: width >> l, height: height >> l }))
  SPRAYS.forEach((spray, index) => {
    const plate = new Plate()
    paint(spray, { plate, random: makeRandom(9100 + index * 77) })
    let source: Float32Array = plate.px
    const wanted = share(source)
    levels.forEach((level, l) => {
      if (l) source = halve(source, S >> (l - 1))
      const size = S >> l
      store(source, size, l ? coverageGain(source, wanted) : 1, level.data, level.width, (index % COLUMNS) * size, Math.floor(index / COLUMNS) * size)
    })
  })
  const texture = new THREE.DataTexture(levels[0]!.data, width, height, THREE.RGBAFormat)
  texture.name = 'foliage-atlas'
  texture.mipmaps = levels
  texture.generateMipmaps = false
  texture.magFilter = THREE.LinearFilter
  texture.minFilter = THREE.LinearMipmapLinearFilter
  texture.anisotropy = 4
  texture.needsUpdate = true
  return texture
}
