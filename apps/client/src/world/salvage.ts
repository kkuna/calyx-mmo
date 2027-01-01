import * as THREE from 'three'
import { lerp } from './kit'
import type { Sculptor, Vec3 } from './kit'

/** The vocabulary of people who mend things: round timber, hemp, bent iron and borrowed cable. */

export const WOOD = new THREE.Color(0x9a8062), WOOD_END = new THREE.Color(0xc4a679)
export const HEMP = new THREE.Color(0xa08559), HEMP_MADDER = new THREE.Color(0xa04a33), HEMP_INDIGO = new THREE.Color(0x4a7379)
export const IRON = new THREE.Color(0x6e4c35), CABLE = new THREE.Color(0x24262a)

const dir = new THREE.Vector3(), side = new THREE.Vector3(), up = new THREE.Vector3()

/** Tube with a transported frame, so coils and hanging lines never pinch. `radius` may vary along it. */
export function cord(s: Sculptor, points: readonly Vec3[], radius: number | ((t: number) => number), sides = 5, ragged?: () => number): void {
  const last = points.length - 1, size = typeof radius === 'number' ? () => radius : radius
  side.set(0, 0, 0)
  const lump = ragged ? Array.from({ length: sides }, () => 0.84 + ragged() * 0.32) : undefined
  const rings = points.map((p, i): Vec3[] => {
    const a = points[Math.max(0, i - 1)]!, b = points[Math.min(last, i + 1)]!
    dir.set(b[0] - a[0], b[1] - a[1], b[2] - a[2]).normalize()
    if (!i) side.set(Math.abs(dir.y) > 0.9 ? 1 : 0, Math.abs(dir.y) > 0.9 ? 0 : 1, 0)
    side.addScaledVector(dir, -side.dot(dir)).normalize()
    up.crossVectors(dir, side)
    const r = size(i / last)
    return Array.from({ length: sides }, (_, k): Vec3 => {
      const q = (k / sides) * Math.PI * 2, w = r * (lump ? lump[k]! * (0.94 + ragged!() * 0.12) : 1), c = Math.cos(q) * w, n = Math.sin(q) * w
      return [p[0] + side.x * c + up.x * n, p[1] + side.y * c + up.y * n, p[2] + side.z * c + up.z * n]
    })
  })
  for (let i = 0; i < last; i++) {
    const a = points[i]!, b = points[i + 1]!, mid: Vec3 = [(a[0] + b[0]) / 2, (a[1] + b[1]) / 2, (a[2] + b[2]) / 2]
    for (let k = 0; k < sides; k++) {
      const n = (k + 1) % sides
      s.quad(rings[i]![k]!, rings[i]![n]!, rings[i + 1]![n]!, rings[i + 1]![k]!, lump ? 0.78 + ((k * 7) % 5) * 0.1 : 1, mid)
    }
  }
}

/** A hand-felled pole: tapered, a little crooked, with pale sawn ends. */
export function timber(s: Sculptor, a: Vec3, b: Vec3, thick: number, thin: number, random: () => number, bow = 0.02, tone = WOOD): void {
  const length = Math.hypot(b[0] - a[0], b[1] - a[1], b[2] - a[2]), steps = Math.max(2, Math.min(7, Math.round(length / 0.8)))
  const bx = (random() - 0.5) * bow * length, by = (random() - 0.5) * bow * length, bz = (random() - 0.5) * bow * length
  const points = Array.from({ length: steps + 1 }, (_, i): Vec3 => {
    const t = i / steps, k = Math.sin(t * Math.PI)
    return [lerp(a[0], b[0], t) + bx * k, lerp(a[1], b[1], t) + by * k, lerp(a[2], b[2], t) + bz * k]
  })
  s.flex = random()
  s.color(tone, 0.82 + random() * 0.36)
  cord(s, points, (t) => lerp(thick, thin, t), 7, random)
  s.color(WOOD_END, 0.8 + random() * 0.3)
  for (const [at, from, r] of [[a, points[1]!, thick], [b, points[steps - 1]!, thin]] as const) {
    dir.set(at[0] - from[0], at[1] - from[1], at[2] - from[2]).normalize()
    side.set(Math.abs(dir.y) > 0.9 ? 1 : 0, Math.abs(dir.y) > 0.9 ? 0 : 1, 0)
    side.addScaledVector(dir, -side.dot(dir)).normalize(); up.crossVectors(dir, side)
    const ring = Array.from({ length: 7 }, (_, k): Vec3 => {
      const q = (k / 7) * Math.PI * 2, c = Math.cos(q) * r * 0.9, n = Math.sin(q) * r * 0.9
      return [at[0] + side.x * c + up.x * n + dir.x * 0.006, at[1] + side.y * c + up.y * n + dir.y * 0.006, at[2] + side.z * c + up.z * n + dir.z * 0.006]
    })
    for (let k = 1; k < 6; k++) s.tri(ring[0]!, ring[k]!, ring[k + 1]!, 1, from)
  }
}

/** Cord wound around an axis: `turns` of hemp and a loose tail. */
export function lash(s: Sculptor, at: Vec3, axis: Vec3, radius: number, turns: number, random: () => number, tone = HEMP, gauge = 0.016, tail = true): void {
  const n = new THREE.Vector3(...axis).normalize(), u = new THREE.Vector3(Math.abs(n.y) > 0.9 ? 1 : 0, Math.abs(n.y) > 0.9 ? 0 : 1, 0)
  u.addScaledVector(n, -u.dot(n)).normalize()
  const v = new THREE.Vector3().crossVectors(n, u), per = 7, count = Math.round(turns * per), rise = gauge * 2.05, start = random() * 6.28
  const points: Vec3[] = []
  for (let i = 0; i <= count; i++) {
    const q = start + (i / per) * Math.PI * 2, d = (i / per - turns / 2) * rise, r = radius * (0.99 + random() * 0.05) + gauge * 0.7
    const c = Math.cos(q) * r, w = Math.sin(q) * r
    points.push([at[0] + u.x * c + v.x * w + n.x * d, at[1] + u.y * c + v.y * w + n.y * d, at[2] + u.z * c + v.z * w + n.z * d])
  }
  s.flex = random()
  s.color(tone, 0.8 + random() * 0.35)
  cord(s, points, gauge, 4)
  if (!tail) return
  const p = points[count]!, drop = 0.16 + random() * 0.26
  cord(s, [p, [p[0] + (random() - 0.5) * 0.05, p[1] - drop * 0.5, p[2] + (random() - 0.5) * 0.05], [p[0] + (random() - 0.5) * 0.1, p[1] - drop, p[2] + (random() - 0.5) * 0.1]], (t) => gauge * (1 - t * 0.45), 4)
}

/** A point on a line slung between two anchors. */
export function slung(a: Vec3, b: Vec3, sag: number, t: number): Vec3 {
  return [lerp(a[0], b[0], t), lerp(a[1], b[1], t) - sag * 4 * t * (1 - t), lerp(a[2], b[2], t)]
}
export function sling(s: Sculptor, a: Vec3, b: Vec3, sag: number, radius: number, steps = 14): void {
  cord(s, Array.from({ length: steps + 1 }, (_, i) => slung(a, b, sag, i / steps)), radius, 5)
}

/** Reinforcing bar or torn cable: leaves `at` along `out`, then gives in to gravity. */
export function torn(s: Sculptor, at: Vec3, out: Vec3, length: number, droop: number, radius: number, random: () => number): Vec3 {
  const points: Vec3[] = [at], kx = (random() - 0.5) * 0.5, kz = (random() - 0.5) * 0.5
  for (let i = 1; i <= 6; i++) {
    const t = i / 6, run = length * t * (1 - droop * 0.45 * t)
    points.push([at[0] + out[0] * run + kx * t * t * length * 0.5, at[1] + out[1] * run - droop * length * t * t, at[2] + out[2] * run + kz * t * t * length * 0.5])
  }
  cord(s, points, radius, 5)
  return points[6]!
}
