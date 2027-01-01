import * as THREE from 'three'
import type { ArenaLayout } from '@calyx/shared'
import { groundHeight } from '@calyx/shared'
import { hew } from './aging'
import { lerp, patch } from './kit'
import type { Sculptor, Shared, Vec3 } from './kit'
import { CABLE, cord, HEMP, HEMP_INDIGO, HEMP_MADDER, IRON, lash, timber, torn, WOOD } from './salvage'

/** Everything bolted, tied or painted onto the halo after it left the drawing board. */

export const IVORY = new THREE.Color(0xd2c6ab), BONE = new THREE.Color(0xb0a48b), GRAPHITE = new THREE.Color(0x45423d), SLATE = new THREE.Color(0x7a7264)
export const COPPER = new THREE.Color(0xa0744a)
const OCHRE = new THREE.Color(0xb9772c), MADDER = new THREE.Color(0xa0412b), CHALK = new THREE.Color(0xd8ccb0)
export const DEG = Math.PI / 180

export interface RingTools {
  shell: Sculptor; metal: Sculptor; salvage: Sculptor; paint: Sculptor
  /** Puts every sculptor in the same frame. */
  frame(x: number, y: number, z: number, yaw?: number): void
  random: () => number
}

const onRing = (deg: number, r: number, z: number): Vec3 => [Math.cos(deg * DEG) * r, Math.sin(deg * DEG) * r, z]

/** Six-sided rivet head standing off a face that looks along local ±Z. */
function rivet(s: Sculptor, deg: number, r: number, z: number, side: number, size = 0.034): void {
  const [x, y] = onRing(deg, r, 0), mid: Vec3 = [x, y, z - side * 0.05], top = z + side * 0.024
  const at = (k: number, grow: number, h: number): Vec3 => { const a = (k / 6) * Math.PI * 2; return [x + Math.cos(a) * size * grow, y + Math.sin(a) * size * grow, h] }
  for (let k = 0; k < 6; k++) { s.quad(at(k, 1, z), at(k + 1, 1, z), at(k + 1, 0.72, top), at(k, 0.72, top), 1, mid); if (k > 0 && k < 5) s.tri(at(0, 0.72, top), at(k, 0.72, top), at(k + 1, 0.72, top), 1.1, mid) }
}

/** Access hatch, rivets and a scar or two on a surviving outer plate. `depth` is its half-thickness. */
export function dressPlate({ shell, metal, paint, random }: RingTools, from: number, to: number, depth: number): void {
  const wide = to - from, pad = 0.9
  for (const side of [-1, 1]) {
    const z = side * depth
    metal.flex = random(); metal.color(COPPER, 0.8 + random() * 0.3)
    for (const r of [6.43, 7.38]) for (const a of [from + pad, to - pad]) if (random() > 0.14) rivet(metal, a, r, z, side)
    if (wide < 11) continue
    // A raised service panel on one end, its lip worn proud.
    const a0 = from + wide * 0.64, a1 = to - 1.9
    shell.flex = random(); shell.color(random() < 0.3 ? SLATE : BONE, 0.9 + random() * 0.25)
    shell.arc(6.5, 6.74, Math.min(z, z + side * 0.03), Math.max(z, z + side * 0.03), a0 * DEG, a1 * DEG, 0.012, 2)
    for (const a of [a0 + 0.5, a1 - 0.5]) rivet(metal, a, 6.62, z + side * 0.03, side, 0.022)
  }
  // Menders number the plates they have checked. Brush marks, front face only.
  if (from > 148 && from < 222) {
    const z = depth + 0.006, strokes = 2 + Math.floor(random() * 4)
    paint.color(random() < 0.6 ? OCHRE : MADDER, 1)
    for (let i = 0; i < strokes; i++) paint.arc(7.12 - random() * 0.03, 7.4 + random() * 0.03, z - 0.004, z, (from + 2 + i * 0.95) * DEG, (from + 2.42 + i * 0.95) * DEG, 0.001, 1)
  }
}

/** A bay that lost its plate: lattice, windings and loose wiring over the dark core. */
export function openBay({ shell, metal, salvage, random }: RingTools, from: number, to: number, depth: number, outer: number): void {
  metal.color(COPPER, 0.9)
  for (let q = from + 1.4, k = 0; q < to - 1; q += 1.9, k++) {
    if (random() < 0.16) continue
    metal.flex = random()
    metal.arc(6.42, outer + 0.05 - (k % 3 ? 0 : 0.06), -depth - 0.05, depth + 0.05, q * DEG, (q + 0.95) * DEG, 0.03, 1)
  }
  for (const side of [-1, 1]) {
    const z = side * (depth + 0.09)
    shell.color(SLATE, 0.9); shell.flex = random()
    const bays = Math.max(1, Math.round((to - from) / 7))
    for (let i = 0; i < bays; i++) {
      const a = lerp(from, to, i / bays) + 0.5, b = lerp(from, to, (i + 1) / bays) - 0.5
      cord(shell, [onRing(a, 6.4, z), onRing(b, outer, z)], 0.036, 5)
      if (random() < 0.7) cord(shell, [onRing(b, 6.4, z), onRing(a, outer, z)], 0.03, 5)
    }
    if (random() < 0.75) {
      const a = lerp(from, to, 0.2 + random() * 0.6)
      salvage.color(CABLE, 1.3)
      for (let i = 0; i < 3; i++) { salvage.flex = random(); torn(salvage, onRing(a + i * 0.5, 6.5 + i * 0.12, z), [(random() - 0.5) * 0.5, 0, side * 0.6], 0.4 + random() * 0.7, 0.9, 0.018 + random() * 0.01, random) }
    }
  }
}

/** Bundled service lines clipped along the face, following the curve and then giving up. */
export function runConduits({ metal, salvage, random }: RingTools, from: number, to: number, r: number, z: number, lines: number, snap: boolean): void {
  const steps = Math.max(4, Math.round(Math.abs(to - from) / 4))
  for (let i = 0; i < lines; i++) {
    const points = Array.from({ length: steps + 1 }, (_, k) => onRing(lerp(from, to, k / steps), r + i * 0.085 + Math.sin(k * 1.3 + i) * 0.012, z))
    metal.flex = random(); metal.color(i % 2 ? GRAPHITE : COPPER, 0.9 + random() * 0.2)
    cord(metal, points, 0.033, 6)
    if (!snap) continue
    const way = Math.sign(to - from), a = to * DEG
    salvage.color(CABLE, 1.3); salvage.flex = random()
    torn(salvage, points[steps]!, [-Math.sin(a) * way, Math.cos(a) * way, 0.25], 0.5 + random() * 0.8, 0.85, 0.022, random)
  }
  metal.color(COPPER, 0.75)
  for (let a = Math.min(from, to) + 2; a < Math.max(from, to); a += 9.5) {
    metal.flex = random()
    metal.arc(r - 0.07, r + lines * 0.085 + 0.005, z - 0.05, z + 0.05, a * DEG, (a + 0.75) * DEG, 0.012, 1)
  }
}

/** Hemp wound right round the halo's section, over whatever it is holding on. */
function ringLash({ salvage, random }: RingTools, deg: number, turns: number, front: number, gauge: number, tone: THREE.Color): void {
  const points: Vec3[] = [], pitch = gauge * 2.1 / 6.5 / DEG
  for (let i = 0; i < turns; i++) {
    // Each turn rides over the last, pulled a little askew and rounded where it bites the corners.
    const skew = (random() - 0.5) * 1.1
    for (const [r, z, k] of [[7.5, -1.13, 0], [7.63, -0.98, 0.05], [7.63, front - 0.16, 0.2], [7.48, front, 0.25], [6.5, front + 0.04, 0.38], [5.52, front - 0.04, 0.5], [5.35, front - 0.2, 0.55], [5.35, -0.98, 0.72], [5.5, -1.13, 0.78], [6.5, -1.15, 0.9]] as const) {
      points.push(onRing(deg + (i + k) * pitch + (r - 6.5) * skew + (random() - 0.5) * pitch * 0.6, r + random() * 0.02, z + random() * 0.02))
    }
  }
  salvage.flex = random(); salvage.color(tone, 0.78 + random() * 0.2)
  cord(salvage, points, gauge, 5)
  const p = points.at(-1)!
  cord(salvage, [p, [p[0] + 0.03, p[1] - 0.35, p[2] - 0.05], [p[0] - 0.04, p[1] - 0.8, p[2] - 0.03]], (t) => gauge * (1 - 0.4 * t), 4)
}

/** The broken half, set like a limb: spliced spars, lashings, and boards nailed over the worst hole. */
export function splintRing(tools: RingTools): void {
  const { salvage, random } = tools
  const spar = (a: number, b: number, r: number, z: number, thick: number): void => {
    const p = onRing(a, r, z), q = onRing(b, r, z), at = (t: number): Vec3 => [lerp(p[0], q[0], t), lerp(p[1], q[1], t), z]
    timber(salvage, p, at(0.56), thick, thick * 0.86, random, 0.008)
    const out = onRing((a + b) / 2, thick * 1.5, 0)
    timber(salvage, [at(0.44)[0] + out[0], at(0.44)[1] + out[1], z], [q[0] + out[0], q[1] + out[1], z], thick * 0.88, thick * 0.7, random, 0.01)
    const way: Vec3 = [q[0] - p[0], q[1] - p[1], 0]
    for (const t of [0.46, 0.54]) { const m = at(t); lash(salvage, [m[0] + out[0] * 0.5, m[1] + out[1] * 0.5, z], way, thick * 1.75, 5, random, HEMP, 0.022) }
  }
  spar(-17, 47, 7.5, 1.2, 0.105)
  spar(-9, 55, 7.02, 1.17, 0.085)
  spar(-20, 34, 7.4, -1.18, 0.1)
  ringLash(tools, -11, 7, 1.34, 0.024, HEMP)
  ringLash(tools, 29, 5, 1.34, 0.022, HEMP_INDIGO)
  ringLash(tools, 31.5, 4, 1.34, 0.024, HEMP)
  ringLash(tools, 43, 8, 1.34, 0.024, HEMP)
  // The sound half needed less: one lost clamp, replaced with rope.
  ringLash(tools, 119, 5, 1.12, 0.024, HEMP_MADDER)
  ringLash(tools, 122, 7, 1.12, 0.026, HEMP)
  const base = salvage.matrix.clone(), turn = new THREE.Matrix4()
  for (let i = 0; i < 6; i++) {
    const a = 6 + i * 1.75, r = 6.86 + (random() - 0.5) * 0.12, [x, y] = onRing(a, r, 0)
    salvage.matrix.copy(base).multiply(turn.makeRotationZ((a + (random() - 0.5) * 5) * DEG).setPosition(x, y, 1.02 + (i % 2) * 0.02))
    salvage.color(WOOD, 0.8 + random() * 0.5)
    hew(salvage, 0.5 + random() * 0.1, 0.088, 0.02, 0.012, random, { chips: 2 })
  }
  salvage.matrix.copy(base)
}

/** Where the crown sheared: staggered ribs and a loom of cable hanging in the gap. */
export function shearEnd({ shell, metal, salvage, random }: RingTools, deg: number, dir: number, reach: number): void {
  for (let i = 0; i < 9; i++) {
    const r = lerp(5.6, 7.3, i / 8) + (random() - 0.5) * 0.08, z = (random() * 2 - 1) * 0.72, run = (0.8 + random() * 3.2) * dir
    const s = i % 3 ? shell : metal
    s.flex = random(); s.color(i % 3 ? SLATE : COPPER, 0.8 + random() * 0.4)
    s.arc(r, r + 0.07 + random() * 0.1, z - 0.07, z + 0.07, Math.min(deg, deg - run) * DEG, Math.max(deg, deg - run) * DEG, 0.02, 1)
  }
  const out: Vec3 = [Math.sin(deg * DEG) * dir, -Math.cos(deg * DEG) * dir, 0]
  for (let i = 0; i < 11; i++) {
    salvage.flex = random(); salvage.color(i % 4 ? CABLE : IRON, 1.1 + random() * 0.4)
    torn(salvage, onRing(deg, lerp(5.7, 7, random()), (random() * 2 - 1) * 0.7), [out[0], out[1], (random() - 0.5) * 0.5], reach * (0.35 + random() * 0.75), 0.75 + random() * 0.5, 0.02 + random() * 0.022, random)
  }
}

/** Rams, hoses and a repairers' ledger on the buttress shoes. `side` is -1 or 1. */
export function dressShoe(tools: RingTools, side: number): void {
  const { metal, salvage, paint, random } = tools
  tools.frame(0, 0, 0)
  for (const z of [-1.08, 1.08]) {
    metal.flex = random()
    metal.color(GRAPHITE, 1.15); cord(metal, [[side * 6.55, 1.5, z], [side * 6.72, 2.75, z]], 0.115, 8)
    metal.color(COPPER, 1.1); cord(metal, [[side * 6.7, 2.6, z], [side * 6.9, 3.95, z]], 0.06, 7)
    metal.color(COPPER, 0.8); hew(metal, 0.17, 0.12, 0.13, 0.04, random, { at: [side * 6.9, 4.0, z] }); hew(metal, 0.2, 0.13, 0.15, 0.04, random, { at: [side * 6.54, 1.45, z] })
  }
  for (const [x, y] of [[-0.72, 1.5], [0.6, 1.5], [-0.72, 0.88], [0.6, 0.88]] as const) {
    const cx = side * 5.52 + x, k: Vec3 = [cx, y, 1.27]
    metal.color(COPPER, 0.85); metal.box(0.045, 0.045, 0.03, 0.014, ...k)
  }
  if (side > 0) {
    lash(salvage, [side * 6.64, 2.15, 1.08], [0.14 * side, 1, 0], 0.125, 7, random, HEMP_MADDER, 0.02)
    return
  }
  // A season's tally, struck through when the light came back, and the sign of the trail.
  const face = 1.292, stroke = (x: number, y: number, tall: number, lean: number, wide = 0.022): void => paint.quad([x - wide, y, face], [x + wide, y, face], [x + wide + lean, y + tall, face], [x - wide + lean, y + tall, face], 1, [x, y, 0])
  paint.color(CHALK, 0.9)
  for (let i = 0; i < 9; i++) stroke(-6.12 + i * 0.088 + (i > 4 ? 0.06 : 0), 0.9 + random() * 0.02, 0.2 + random() * 0.05, (random() - 0.5) * 0.03, 0.013)
  stroke(-6.15, 0.93, 0.13, 0.44, 0.02)
  paint.color(MADDER, 1.1)
  paint.arc(0.15, 0.2, face - 0.004, face, 84 * DEG, 262 * DEG, 0.001, 9, -5.28, 1.16)
  paint.arc(0.15, 0.2, face - 0.004, face, -80 * DEG, 56 * DEG, 0.001, 7, -5.28, 1.16)
  paint.quad([-5.28, 1.05, face], [-5.235, 1.16, face], [-5.28, 1.27, face], [-5.325, 1.16, face], 1, [-5.28, 1.16, 0])
}

/** Crown plates that came down and stayed. Bedded flat in the turf, no higher than a kerb. */
export function strewPlates({ shell, metal, random }: RingTools, relay: ArenaLayout['relay']): void {
  const c = Math.cos(relay.yaw), n = Math.sin(relay.yaw), tilt = new THREE.Matrix4()
  for (const [x, z, hx, hz, yaw] of [[4.3, 5.3, 0.78, 0.5, 0.5], [5.6, 4.1, 0.42, 0.34, 1.9], [3.2, 6.2, 0.3, 0.22, 2.6], [-6.5, 4.6, 0.55, 0.4, 0.9]] as const) {
    const ground = groundHeight(relay.x + c * x + n * z, relay.z - n * x + c * z) - relay.y
    for (const s of [shell, metal]) s.matrix.copy(tilt.makeRotationFromEuler(new THREE.Euler((random() - 0.5) * 0.1, yaw, (random() - 0.5) * 0.1, 'YXZ')).setPosition(x, ground + 0.045, z))
    const bend = ([px, py, pz]: Vec3): Vec3 => [px, py + 0.05 - 0.12 * (px / hx) ** 2 * hx, pz]
    shell.color(IVORY, 0.8 + random() * 0.2)
    for (const part of [-1, 0, 1]) hew(shell, hx / 3 + 0.004, 0.045, hz, 0.03, random, { at: [(part * hx * 2) / 3, 0.05 - 0.12 * part * part * hx * 0.45, 0], chips: part ? 2 : 0 })
    metal.color(COPPER, 0.8); metal.flex = random()
    cord(metal, [-0.9, -0.3, 0.3, 0.9].map((t) => { const p = bend([t * hx, 0.05, hz * 0.62]); return p }), 0.022, 5)
  }
}

/** Rope, splints and keepsakes that keep a trail beacon standing. `eye` is its halo's centre. */
export function mendBeacon(shell: Sculptor, metal: Sculptor, salvage: Sculptor, index: number, eye: number, random: () => number): void {
  salvage.matrix.copy(metal.matrix)
  // Two stakes splint the stem; the cord colour is the keeper's.
  for (const [x, z, lean] of [[0.13, 0.05, 0.02], [-0.11, 0.09, -0.03]] as const) timber(salvage, [x * 1.5, 0.1, z * 1.6], [x * 0.55 + lean, 0.92, z * 0.5], 0.03, 0.021, random, 0.02)
  lash(salvage, [0, 0.72, 0.02], [0, 1, 0], 0.118, 5, random, index === 1 ? HEMP_INDIGO : HEMP_MADDER, 0.014)
  lash(salvage, [0, 0.4, 0.03], [0, 1, 0], 0.145, 4, random, HEMP, 0.014)
  // A cracked halo segment, bound back in place.
  for (const deg of [index === 0 ? 142 : 205, index === 2 ? 20 : -38]) {
    const a = deg * DEG
    lash(salvage, [Math.cos(a) * 0.58, eye + Math.sin(a) * 0.58, 0], [-Math.sin(a), Math.cos(a), 0], 0.092, 4, random, deg > 0 ? HEMP : HEMP_MADDER, 0.011, deg > 100)
  }
  // Hose and bracket patched in from some other machine.
  metal.color(COPPER, 0.85); metal.flex = random()
  cord(metal, [[0.1, 0.56, -0.05], [0.3, 0.62, -0.09], [0.47, 0.92, -0.09], [0.55, eye - 0.34, -0.06]], 0.017, 6)
  for (const deg of [96, 150, 214, 246, -60, -14, 34]) {
    const a = deg * DEG
    metal.box(0.02, 0.02, 0.012, 0.005, Math.cos(a) * 0.58, eye + Math.sin(a) * 0.58, 0.08)
  }
  // Left on the kerb by people passing: stacked stones and a dish.
  const at = 0.9 + index * 2.2
  for (let i = 0; i < 3; i++) {
    const size = 0.085 - i * 0.02, base = shell.matrix.clone()
    shell.matrix.multiply(new THREE.Matrix4().makeRotationY(random() * 3).setPosition(Math.cos(at) * 0.68, 0.16 + i * 0.066, Math.sin(at) * 0.68))
    shell.color(BONE, 0.7 + random() * 0.3); hew(shell, size * 1.3, 0.034, size, 0.02, random, { chips: 1 })
    shell.matrix.copy(base)
  }
}

/** Limewash and ochre: mostly rubbed away, so only the brush's heavier passes remain. */
export function paintMaterial(shared: Shared): THREE.MeshStandardMaterial {
  const material = new THREE.MeshStandardMaterial({ vertexColors: true, roughness: 0.95, polygonOffset: true, polygonOffsetFactor: -2, polygonOffsetUnits: -2, side: THREE.DoubleSide })
  patch(material, 'limewash', { uNoise: shared.uNoise }, [
    ['common', 'varying vec3 vMark;'], ['begin_vertex', 'vMark = position;'],
  ], [
    ['common', 'varying vec3 vMark;\nuniform sampler2D uNoise;'],
    ['color_fragment', /* glsl */ `
{
  vec2 worn = texture2D(uNoise, vMark.xy * 1.3).rg;
  float left = worn.r * 0.55 + texture2D(uNoise, vMark.xy * vec2(4.6, 1.9)).r * 0.45;
  if (left < 0.4) discard;
  diffuseColor.rgb *= 0.62 + 0.6 * worn.g;
}`],
  ])
  return material
}
