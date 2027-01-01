import * as THREE from 'three'
import { sprayRect } from './foliageAtlas'
import type { Spray } from './foliageAtlas'
import { lerp, makeRandom, smooth } from './kit'

/** Bark looks, written to the `leaf.z` attribute. Negative marks foliage. */
export const BARK = { oak: 0, pine: 1, birch: 2, dead: 3 } as const
const FOLIAGE = -1
const UP = new THREE.Vector3(0, 1, 0)

interface Limb { points: THREE.Vector3[]; radii: number[]; level: number; flex: number; phase: number }
interface Sprig { at: THREE.Vector3; along: THREE.Vector3; side: THREE.Vector3; size: number; clump: THREE.Vector3; flex: number; phase: number; curl: number; spray: Spray }
export interface Skeleton { limbs: Limb[]; sprigs: Sprig[]; bark: number; seed: number }

/** Gathers limbs and leaf cards into one indexed mesh that a single material draws. */
export class FoliageMesh {
  private readonly position: number[] = []
  private readonly normal: number[] = []
  private readonly uv: number[] = []
  /** flex, occlusion, bark, phase */
  private readonly leaf: number[] = []
  /** Bark coordinates in metres: around, along. */
  private readonly grain: number[] = []
  private readonly index: number[] = []
  private readonly a = new THREE.Vector3()
  private readonly b = new THREE.Vector3()
  private readonly n = new THREE.Vector3()
  private readonly p = new THREE.Vector3()

  limb(points: readonly THREE.Vector3[], radii: readonly number[], sides: number, bark: number, flex: number, phase: number, occlusion: (y: number) => number, flare = 0): void {
    const { a, b, n, p } = this, tangent = new THREE.Vector3(), start = this.position.length / 3
    a.set(1, 0, 0)
    let travelled = 0
    points.forEach((point, i) => {
      tangent.subVectors(points[Math.min(points.length - 1, i + 1)]!, points[Math.max(0, i - 1)]!).normalize()
      if (i === 0 && Math.abs(tangent.x) > 0.9) a.set(0, 0, 1)
      a.addScaledVector(tangent, -a.dot(tangent)).normalize()
      b.crossVectors(tangent, a)
      if (i) travelled += point.distanceTo(points[i - 1]!)
      const t = i / (points.length - 1)
      for (let s = 0; s <= sides; s++) {
        const angle = (s / sides) * Math.PI * 2
        n.copy(a).multiplyScalar(Math.cos(angle)).addScaledVector(b, Math.sin(angle))
        // Buttress roots swell in uneven lobes near the ground.
        const swell = flare ? 1 + flare * (1 - smooth(-0.3, 1.1, point.y)) * (0.75 + 0.55 * Math.sin(angle * 3 + phase * 9) + 0.3 * Math.sin(angle * 5 + 1)) : 1
        p.copy(point).addScaledVector(n, radii[i]! * swell)
        this.position.push(p.x, p.y, p.z)
        this.normal.push(n.x, n.y, n.z)
        this.uv.push(0, 0)
        this.leaf.push(flex * t * t, occlusion(p.y), bark, phase)
        this.grain.push((s / sides) * Math.max(0.2, radii[0]! * 6.283), travelled)
      }
    })
    const ring = sides + 1
    for (let i = 0; i < points.length - 1; i++) {
      for (let s = 0; s < sides; s++) {
        const k = start + i * ring + s
        this.index.push(k, k + 1, k + ring, k + 1, k + ring + 1, k + ring)
      }
    }
  }

  /** A curled leaf card hanging from `at`, shaded as part of the rounded clump around `clump`. */
  card(at: THREE.Vector3, along: THREE.Vector3, side: THREE.Vector3, length: number, width: number, spray: Spray, segments: number, curl: number, clump: THREE.Vector3, occlusion: number, flex: number, phase: number, flip: boolean, lift = 0.35): void {
    const { a, b, n, p } = this, start = this.position.length / 3, [u0, v0, du, dv] = sprayRect(spray)
    a.copy(along).normalize()
    b.copy(side).addScaledVector(a, -side.dot(a)).normalize()
    const face = new THREE.Vector3().crossVectors(b, a), spine = at.clone()
    for (let i = 0; i <= segments; i++) {
      const t = i / segments
      if (i) spine.addScaledVector(a, length / segments)
      for (const s of [-1, 1]) {
        p.copy(spine).addScaledVector(b, s * width * 0.5)
        n.subVectors(p, clump).normalize().addScaledVector(face, 0.3 * s).addScaledVector(UP, lift).normalize()
        this.position.push(p.x, p.y, p.z)
        this.normal.push(n.x, n.y, n.z)
        this.uv.push(u0 + du * (flip ? (1 - s) / 2 : (1 + s) / 2), v0 + dv * t)
        this.leaf.push(flex * (0.4 + 0.6 * t), occlusion, FOLIAGE, phase)
        this.grain.push(s, t)
      }
      if (segments > 1) { a.applyAxisAngle(b, curl / segments); face.crossVectors(b, a) }
    }
    for (let i = 0; i < segments; i++) {
      const k = start + i * 2
      this.index.push(k, k + 1, k + 2, k + 1, k + 3, k + 2)
    }
  }

  /** Roots a ground plant: still and shadowed at the soil, free and sunlit at the tips. */
  rooted(height: number, dark = 0.3): this {
    for (let i = 0; i < this.leaf.length / 4; i++) {
      const t = Math.max(0, this.position[i * 3 + 1]!) / height
      this.leaf[i * 4] = t * t
      this.leaf[i * 4 + 1] = this.leaf[i * 4 + 1]! * lerp(dark, 1, smooth(0, 0.75, t))
    }
    return this
  }

  build(): THREE.BufferGeometry {
    const g = new THREE.BufferGeometry()
    g.setAttribute('position', new THREE.Float32BufferAttribute(this.position, 3))
    g.setAttribute('normal', new THREE.Float32BufferAttribute(this.normal, 3))
    g.setAttribute('uv', new THREE.Float32BufferAttribute(this.uv, 2))
    g.setAttribute('leaf', new THREE.Float32BufferAttribute(this.leaf, 4))
    g.setAttribute('grain', new THREE.Float32BufferAttribute(this.grain, 2))
    g.setIndex(new THREE.BufferAttribute(new Uint32Array(this.index), 1))
    g.computeBoundingSphere()
    return g
  }
}

// ---------------------------------------------------------------------------------------------
// Growth

export interface BroadHabit {
  kind: 'broad'
  seed: number
  height: number; trunk: number; bark: number
  /** Where the crown starts, and how many limbs carry it. */
  clear: number; limbs: number
  /** Limb length, angle off the trunk, and how hard shoots turn back to the light. */
  spread: number; open: number; reach: number
  /** Crown shape: 0 tall oval, 1 broad dome. */
  dome: number
  sprays: readonly Spray[]; size: number; density: number; droop: number
  lean: number; sparse: number
}
export interface ConiferHabit {
  kind: 'conifer'
  seed: number
  height: number; trunk: number; bark: number
  clear: number; boughs: number; spread: number; droop: number; lean: number; ragged: number
}
export type Habit = BroadHabit | ConiferHabit

const at = (limb: Limb, t: number, out: THREE.Vector3): THREE.Vector3 => {
  const f = Math.min(0.9999, Math.max(0, t)) * (limb.points.length - 1), i = Math.floor(f)
  return out.copy(limb.points[i]!).lerp(limb.points[i + 1]!, f - i)
}
const radiusAt = (limb: Limb, t: number): number => {
  const f = Math.min(0.9999, t) * (limb.radii.length - 1), i = Math.floor(f)
  return lerp(limb.radii[i]!, limb.radii[i + 1]!, f - i)
}
function heading(limb: Limb, t: number, out: THREE.Vector3): THREE.Vector3 {
  const i = Math.min(limb.points.length - 2, Math.floor(t * (limb.points.length - 1)))
  return out.subVectors(limb.points[i + 1]!, limb.points[i]!).normalize()
}
function jitter(v: THREE.Vector3, random: () => number, amount: number): THREE.Vector3 {
  v.x += (random() - 0.5) * amount; v.y += (random() - 0.5) * amount; v.z += (random() - 0.5) * amount
  return v
}
function shoot(from: THREE.Vector3, direction: THREE.Vector3, length: number, r0: number, r1: number, steps: number, random: () => number, crook: number, rise: number, level: number, flex: number, phase: number): Limb {
  const points = [from.clone()], radii = [r0], d = direction.clone().normalize()
  for (let i = 0; i < steps; i++) {
    jitter(d, random, crook)
    d.y += rise / steps
    d.normalize()
    points.push(points[i]!.clone().addScaledVector(d, length / steps))
    radii.push(lerp(r0, r1, Math.pow((i + 1) / steps, 0.8)))
  }
  return { points, radii, level, flex, phase }
}

/** Splits `direction` off its parent by `angle`, around the parent at `turn`. */
function diverge(direction: THREE.Vector3, angle: number, turn: number): THREE.Vector3 {
  const side = Math.abs(direction.y) > 0.95 ? new THREE.Vector3(1, 0, 0) : new THREE.Vector3().crossVectors(direction, UP).normalize()
  side.applyAxisAngle(direction, turn)
  return direction.clone().multiplyScalar(Math.cos(angle)).addScaledVector(side, Math.sin(angle)).normalize()
}

function growBroad(h: BroadHabit): Skeleton {
  const random = makeRandom(h.seed), limbs: Limb[] = [], sprigs: Sprig[] = []
  const bias = random() * 6.283, start = new THREE.Vector3(0, -0.45, 0), lean = new THREE.Vector3(Math.cos(bias) * h.lean, 1, Math.sin(bias) * h.lean)
  const trunk = shoot(start, lean, h.height * 0.86, h.trunk, h.trunk * 0.16, 11, random, 0.2, 0.5, 0, 0.1, random())
  limbs.push(trunk)
  const p = new THREE.Vector3(), d = new THREE.Vector3()

  const leafUp = (twig: Limb, clump: THREE.Vector3, count: number, from: number): void => {
    for (let i = 0; i < count; i++) {
      if (random() < h.sparse) continue
      const t = lerp(from, 1, (i + random() * 0.7) / count)
      at(twig, t, p); heading(twig, t, d)
      const along = diverge(d, i === count - 1 ? 0.2 : 0.5 + random() * 0.55, random() * 6.283)
      along.y += 0.15 - h.droop
      const side = jitter(new THREE.Vector3().crossVectors(along, UP), random, 1.5)
      if (side.lengthSq() < 0.01) side.set(1, 0, 0)
      sprigs.push({
        at: p.clone().addScaledVector(along, -0.06), along: along.normalize(), side, size: h.size * (0.72 + random() * 0.5), clump,
        flex: 0.55 + random() * 0.45, phase: twig.phase, curl: 0.25 + random() * 0.5 + h.droop * 0.5, spray: h.sprays[Math.floor(random() * h.sprays.length)]!,
      })
    }
  }

  for (let i = 0; i < h.limbs; i++) {
    const k = (i + 0.5) / h.limbs, t = lerp(h.clear, 0.97, Math.pow(k, 0.85)), turn = i * 2.399 + (random() - 0.5) * 0.8
    // Crown envelope, with one side favoured and the odd limb lost to a storm.
    const favour = 1 + 0.26 * Math.cos(turn - bias)
    const envelope = lerp(Math.sin(Math.PI * Math.min(1, 0.22 + k * 0.72)), 1 - 0.62 * k * k, h.dome)
    const length = h.spread * envelope * favour * (0.78 + random() * 0.44)
    heading(trunk, t, d); at(trunk, t, p)
    const r = Math.min(radiusAt(trunk, t) * 0.72, h.trunk * 0.5)
    const limb = shoot(p, diverge(d, h.open * (1 - k * 0.5) + (random() - 0.5) * 0.3, turn), length, r, r * 0.24, 7, random, 0.34, h.reach, 1, 0.3, random())
    limbs.push(limb)
    const forks = Math.max(2, Math.round(length * 1.5))
    for (let f = 0; f < forks; f++) {
      const q = lerp(0.34, 0.98, (f + random() * 0.6) / forks), split = f * 2.6 + random() * 1.1
      heading(limb, q, d); at(limb, q, p)
      const br = radiusAt(limb, q) * 0.68
      const bough = shoot(p, diverge(d, 0.55 + random() * 0.5, split), length * (0.34 + random() * 0.22) * (1.15 - q * 0.35), br, br * 0.3, 4, random, 0.4, h.reach * 0.7 - h.droop, 2, 0.6, limb.phase + random() * 0.3)
      limbs.push(bough)
      const clump = at(bough, 0.75, new THREE.Vector3())
      clump.y -= h.size * 0.3
      const ends = Math.max(1, Math.round(2.6 * h.density))
      for (let e = 0; e < ends; e++) {
        const w = lerp(0.35, 0.95, (e + random() * 0.5) / ends)
        heading(bough, w, d); at(bough, w, p)
        const tr = Math.max(0.007, radiusAt(bough, w) * 0.6)
        const twig = shoot(p, diverge(d, 0.5 + random() * 0.6, e * 2.2 + random()), h.size * (0.55 + random() * 0.45), tr, tr * 0.35, 2, random, 0.45, 0.25 - h.droop, 3, 0.8, bough.phase)
        limbs.push(twig)
        leafUp(twig, clump, Math.max(1, Math.round(2.4 * h.density)), 0.3)
      }
      leafUp(bough, clump, Math.max(1, Math.round(1.6 * h.density)), 0.55)
    }
  }
  return { limbs, sprigs, bark: h.bark, seed: h.seed }
}

/** Boughs leave the trunk at irregular heights and lengths; some are dead, one flank is thinner. */
function growConifer(h: ConiferHabit): Skeleton {
  const random = makeRandom(h.seed), limbs: Limb[] = [], sprigs: Sprig[] = []
  const bias = random() * 6.283
  const trunk = shoot(new THREE.Vector3(0, -0.45, 0), new THREE.Vector3(Math.cos(bias) * h.lean, 1, Math.sin(bias) * h.lean), h.height, h.trunk, 0.02, 13, random, 0.07, 0.3, 0, 0.12, random())
  limbs.push(trunk)
  const p = new THREE.Vector3(), d = new THREE.Vector3()
  let turn = 0
  for (let i = 0; i < h.boughs; i++) {
    const k = i / (h.boughs - 1), t = lerp(h.clear, 0.965, Math.pow(k, 0.86)) + (random() - 0.5) * 0.02
    turn += 2.05 + random() * 0.85
    const flank = 1 + 0.3 * Math.cos(turn - bias), dead = k < 0.12 && random() < 0.5
    const length = (h.spread * Math.pow(1 - k * 0.95, 0.78) * lerp(1, 0.62 + random() * 0.62, h.ragged) * (k < 0.1 ? 0.75 : 1) + 0.16) * flank
    if (random() < h.ragged * 0.12) continue
    at(trunk, t, p)
    const pitch = lerp(-0.12, 0.75, k * k) + (random() - 0.5) * 0.25
    d.set(Math.cos(turn) * Math.cos(pitch), Math.sin(pitch), Math.sin(turn) * Math.cos(pitch))
    const r = Math.min(radiusAt(trunk, t) * 0.42, 0.055)
    const points = [p.clone()], radii = [r], steps = 5, sag = h.droop * (1 - k * 0.7)
    for (let s = 0; s < steps; s++) {
      const q = (s + 1) / steps
      // Sags under its own weight, then lifts at the tip.
      d.y += (-sag * (1 - q) * 0.75 + sag * 0.62 * q) / steps * 2
      jitter(d, random, 0.13).normalize()
      points.push(points[s]!.clone().addScaledVector(d, length / steps))
      radii.push(lerp(r, 0.008, q))
    }
    const bough: Limb = { points, radii, level: 1, flex: 0.45, phase: random() }
    limbs.push(bough)
    const clump = at(bough, 0.4, new THREE.Vector3())
    clump.y -= 0.55
    const count = dead ? 2 : Math.max(3, Math.round(length * 4.2))
    for (let s = 0; s < count; s++) {
      const q = lerp(0.2, 1, (s + 0.5 * random()) / count), tip = s === count - 1
      at(bough, Math.min(q, 0.97), p); heading(bough, Math.min(q, 0.97), d)
      const flat = new THREE.Vector3().crossVectors(d, UP).normalize(), dir = s % 2 ? 1 : -1
      const along = tip ? d.clone() : d.clone().multiplyScalar(0.72).addScaledVector(flat, dir * (0.55 + random() * 0.4))
      along.y -= tip ? 0.02 : 0.06 + random() * 0.3 * h.droop
      const side = new THREE.Vector3().crossVectors(along, UP).normalize()
      side.y += (random() - 0.5) * 1.4
      sprigs.push({
        at: p.clone(), along: along.normalize(), side, size: (dead ? 0.7 : lerp(0.85, 1.3, Math.min(1, length / 2.4))) * (0.8 + random() * 0.4) * (tip ? 1.1 : 1), clump,
        flex: 0.35 + 0.5 * q, phase: bough.phase, curl: 0.2 + random() * 0.35, spray: dead ? 'twig' : 'needle',
      })
    }
  }
  const crown = at(trunk, 0.94, new THREE.Vector3())
  for (let i = 0; i < 4; i++) {
    const a = i * 1.6, along = new THREE.Vector3(Math.cos(a) * 0.3, 1, Math.sin(a) * 0.3)
    sprigs.push({ at: crown.clone(), along, side: new THREE.Vector3(Math.sin(a), 0, -Math.cos(a)), size: 0.72, clump: crown.clone().setY(crown.y - 0.6), flex: 0.4, phase: 0, curl: 0, spray: 'needle' })
  }
  return { limbs, sprigs, bark: h.bark, seed: h.seed }
}

export function grow(habit: Habit): Skeleton { return habit.kind === 'broad' ? growBroad(habit) : growConifer(habit) }

/** How much of a skeleton survives at each level of detail. */
export interface Detail { levels: number; sides: readonly number[]; share: number; enlarge: number; segments: number; skip: number }
export const DETAILS: readonly Detail[] = [
  { levels: 4, sides: [10, 6, 4, 3], share: 1, enlarge: 1, segments: 2, skip: 1 },
  { levels: 3, sides: [7, 4, 3], share: 0.46, enlarge: 1.45, segments: 1, skip: 2 },
  { levels: 2, sides: [5, 3], share: 0.2, enlarge: 2.1, segments: 1, skip: 3 },
]
/** For the hills beyond the rim: a few dozen triangles, still with a ragged, open outline. */
export const DISTANT: Detail = { levels: 1, sides: [4], share: 0.08, enlarge: 3, segments: 1, skip: 5 }

export function meshTree(skeleton: Skeleton, detail: Detail): FoliageMesh {
  const mesh = new FoliageMesh(), random = makeRandom(skeleton.seed + 5), centre = new THREE.Vector3()
  for (const s of skeleton.sprigs) centre.add(s.at)
  centre.divideScalar(skeleton.sprigs.length)
  let low = Infinity, high = -Infinity, wide = 0
  for (const s of skeleton.sprigs) { low = Math.min(low, s.at.y); high = Math.max(high, s.at.y); wide = Math.max(wide, Math.hypot(s.at.x - centre.x, s.at.z - centre.z)) }
  // Skylight barely reaches the heart and the underside of a crown.
  const occlusion = (p: THREE.Vector3): number => {
    const rim = Math.hypot((p.x - centre.x) / wide, (p.z - centre.z) / wide, (p.y - centre.y) / (high - centre.y || 1))
    return lerp(0.5, 1, smooth(0.15, 0.9, rim)) * lerp(0.74, 1.05, smooth(low, high, p.y))
  }
  for (const limb of skeleton.limbs) {
    if (limb.level >= detail.levels) continue
    const keep = (_: unknown, i: number): boolean => i % detail.skip === 0 || i === limb.points.length - 1
    mesh.limb(limb.points.filter(keep), limb.radii.filter(keep), detail.sides[limb.level]!, skeleton.bark, limb.flex, limb.phase,
      (y) => limb.level === 0 ? lerp(0.62, 1, smooth(-0.1, 0.9, y)) * lerp(1, 0.55, smooth(low, high, y)) : 0.62, limb.level === 0 ? 0.42 : 0)
  }
  const clump = new THREE.Vector3()
  for (const s of skeleton.sprigs) {
    const rank = random(), flip = random() < 0.5
    // Oversized needles give a distant conifer away, so it keeps more sprays at nearer their true size.
    const fine = s.spray === 'needle'
    if (rank > detail.share * (fine ? 2.6 : 1)) continue
    const size = s.size * (fine ? 1 + (detail.enlarge - 1) * 0.36 : detail.enlarge), spray = detail === DISTANT && s.spray !== 'needle' && s.spray !== 'twig' ? 'canopy' : s.spray
    clump.copy(s.clump).lerp(centre, 0.35)
    mesh.card(s.at, s.along, s.side, size, size * 0.96, spray, detail.segments, -s.curl, clump, occlusion(s.at), s.flex, s.phase, flip)
  }
  return mesh
}
