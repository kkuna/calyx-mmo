import * as THREE from 'three'
import { groundHeight, TRAINING } from '@calyx/shared'
import type { CombatEvent, CombatPoint } from '@calyx/shared'
import { makeRandom } from '../kit'
import { Arrows } from './arrows'
import { Bits, BLADE, CURRENT, GLOW, PUFF, Ribbons, SHARD, SPARK, STAR, STRAND, WAKE } from './effects'
import type { Hue, Look } from './effects'
import { CONE, Ground, Halo, Husk, WARN, WAVE } from './fields'
import type { Motion } from './motion'
import { B } from './rig'
import type { Rig } from './rig'

/** Turns combat events into motion on the machine and matter in the air. Linear colours. */

const ARC: Hue = [0.16, 0.95, 1.1], PALE: Hue = [0.95, 0.92, 0.78], GOLD: Hue = [1.25, 0.68, 0.16]
const FLAME: Hue = [1.5, 0.42, 0.06], ICE: Hue = [0.42, 0.85, 1.2], TEAR: Hue = [0.72, 0.95, 0.9], DANGER: Hue = [1.35, 0.17, 0.035]
const STRAW: Hue = [0.58, 0.41, 0.15], DUST: Hue = [0.44, 0.33, 0.2], IVORY: Hue = [0.85, 0.78, 0.62], SMOKE: Hue = [0.13, 0.115, 0.1], STEAM: Hue = [0.62, 0.6, 0.55], RIME: Hue = [0.52, 0.72, 0.87], GRASS: Hue = [0.15, 0.2, 0.05]

const UP = new THREE.Vector3(0, 1, 0)
/** Event ids remembered, several ticks' worth for a full room. */
const MEMORY = 96
const TAU = Math.PI * 2

export class Cues {
  private readonly clock = { value: 1 }
  private readonly bits = new Bits(this.clock)
  private readonly ribbons = new Ribbons(this.clock)
  private readonly arrows = new Arrows()
  private readonly warning = new Ground(groundHeight, this.clock)
  private readonly waves = Array.from({ length: 4 }, () => new Ground(groundHeight, this.clock))
  private readonly ball = new THREE.IcosahedronGeometry(1, 12)
  private readonly husks = Array.from({ length: 4 }, () => new Husk(this.ball, this.clock))
  private readonly halo = new Halo()
  private readonly random = makeRandom(0xca11)
  private readonly seen = new Int32Array(MEMORY).fill(-1)
  private slot = 0
  private alarm = 0
  private reach = 0
  private drip = 0
  private readonly trunk = new THREE.Matrix4()
  private readonly v = new THREE.Vector3()
  private readonly at = new THREE.Vector3()
  private readonly dir = new THREE.Vector3()
  private readonly side = new THREE.Vector3()
  private readonly c: number
  private readonly s: number

  constructor(scene: THREE.Scene, private readonly root: THREE.Group, private readonly rig: Rig, private readonly motion: Motion) {
    this.c = Math.cos(root.rotation.y); this.s = Math.sin(root.rotation.y)
    this.warning.lay(WARN, TRAINING.x, TRAINING.z, TRAINING.pulseRadius, DANGER, 0.55, 0.3)
    for (const mesh of this.meshes()) scene.add(mesh)
    root.add(this.halo.mesh)
    this.update(0)
  }
  private *meshes(): Iterable<THREE.Object3D> {
    yield this.bits.mesh; yield this.ribbons.mesh; yield this.arrows.mesh; yield this.warning.mesh
    for (const w of this.waves) yield w.mesh
    for (const h of this.husks) yield h.mesh
  }

  /** A new world restarts its ids. */
  forget(): void { this.seen.fill(-1) }

  play(e: Readonly<CombatEvent>): void {
    if (this.seen.includes(e.id)) return
    this.seen[this.slot] = e.id
    this.slot = (this.slot + 1) % MEMORY
    const { from, to } = e, { dir } = this
    dir.set(to.x - from.x, to.y - from.y, to.z - from.z)
    const far = dir.length()
    if (far > 1e-4) dir.divideScalar(far)
    else dir.set(0, 0, 0)
    switch (e.kind) {
      case 'swing': this.swing(e, far); break
      case 'arrow': this.shot(e, far); break
      case 'hit': if (e.target === 'dummy') this.hit(e, far); break
      case 'miss': this.miss(e, far); break
      case 'pulse': this.pulse(e); break
      case 'skill': this.skill(e, far); break
      case 'guard': if (e.action === 'taunt') this.taunt(e.from); break
      case 'block': this.block(e); break
      case 'evade': this.evade(e.to); break
      case 'hurt': this.hurt(e.to); break
      case 'down': if (e.target === 'dummy') this.collapse(); else this.scatter(PUFF, e.to, 5, 0.9, 0.7, 0.3, DUST, 1, 0); break
      case 'reset': if (e.target === 'dummy') this.wake(); break
      case 'swap': break
    }
  }

  // ---- small vocabulary -----------------------------------------------------------------------------

  /** A handful of pieces thrown every way from a point, biased along `this.side` when `aim` is above 0. */
  private scatter(look: Look, p: CombatPoint, count: number, speed: number, life: number, size: number, hue: Hue, gain: number, add: number, aim = 0, gravity = 0, drag = 3, spread = 0.05): void {
    const { bits, random, side } = this, now = this.clock.value, floor = groundHeight(p.x, p.z) + 0.025
    for (let i = 0; i < count; i++) {
      const q = random() * TAU, h = random() * 2 - 1, r = Math.sqrt(1 - h * h), k = speed * (0.35 + 0.9 * random())
      const x = Math.cos(q) * r, y = h, z = Math.sin(q) * r
      bits.launch(now, look, p.x + x * spread, p.y + y * spread, p.z + z * spread,
        (x * (1 - aim * 0.55) + side.x * aim * 1.5) * k, (y * (1 - aim * 0.55) + side.y * aim * 1.5) * k, (z * (1 - aim * 0.55) + side.z * aim * 1.5) * k,
        life * (0.6 + 0.7 * random()), size * (0.6 + 0.8 * random()), drag, gravity, hue, gain * (0.75 + 0.5 * random()), add, random(), floor)
    }
  }
  private glint(p: CombatPoint, size: number, life: number, hue: Hue, gain: number, look: Look = STAR): void {
    this.bits.launch(this.clock.value, look, p.x, p.y, p.z, 0, 0, 0, life, size, 1, 0, hue, gain, 1, this.random())
  }
  /** Dust kicked outward in a ring on the real ground. */
  private kick(x: number, z: number, count: number, out: number, speed: number, size: number): void {
    const { bits, random } = this, now = this.clock.value
    for (let i = 0; i < count; i++) {
      const q = (i + random()) / count * TAU, c = Math.cos(q), s = Math.sin(q), px = x + c * out, pz = z + s * out, y = groundHeight(px, pz)
      const k = speed * (0.6 + 0.6 * random())
      bits.launch(now, PUFF, px, y + 0.08, pz, c * k, 0.35 + random() * 0.5, s * k, 0.75 + random() * 0.5, size * (0.7 + 0.6 * random()), 2.6, 0.2, DUST, 0.9 + random() * 0.4, 0.05, random(), y)
    }
  }
  private wave(look: number, x: number, z: number, reach: number, life: number, hue: Hue, gain: number, rise: number, half = 9): void {
    const field = this.waves.find((w) => !w.busy) ?? this.waves[0]!
    field.lay(look, x, z, reach, hue, gain, rise, this.dir.x, this.dir.z, half)
    field.run(life)
  }
  private husk(x: number, y: number, z: number, radius: number, life: number, hue: Hue, gain: number, fx = 0, fy = 1, fz = 0, cap = -2): void {
    (this.husks.find((h) => !h.busy) ?? this.husks[0]!).raise(x, y, z, radius, life, hue, gain, fx, fy, fz, cap)
  }
  /** A stroke along `dir`, starting `skip` metres out and passing to one side of the line. */
  private stroke(from: CombatPoint, skip: number, far: number, across: number, rise: number, bow: number, lift: number, width: number, travel: number, life: number, hue: Hue, gain: number, delay = 0): void {
    const { dir, v } = this, n = Math.hypot(dir.x, dir.z) || 1, rx = -dir.z / n, rz = dir.x / n
    v.set(from.x + dir.x * skip + rx * across, from.y + dir.y * skip + rise, from.z + dir.z * skip + rz * across)
    this.ribbons.draw(this.clock.value, BLADE, v.x, v.y, v.z, from.x + dir.x * far, from.y + dir.y * far, from.z + dir.z * far, rx * bow, lift, rz * bow, width, travel, life, 0, hue, gain, delay)
  }

  // ---- what each event looks like ---------------------------------------------------------------------

  private swing(e: Readonly<CombatEvent>, distance: number): void {
    const { from } = e, { dir, at } = this, hit = e.target === 'dummy'
    // The target point of a landed blow is the post itself; steel stops at the straw in front of it.
    const far = Math.max(0.9, hit ? distance - 0.42 : distance)
    switch (e.action) {
      case 'thrust1': this.stroke(from, 0.55, far, 0.34, -0.3, 0.16, 0.05, 0.13, 0.06, 0.24, ARC, 1.15); break
      case 'thrust2':
        this.stroke(from, 0.5, far, -0.36, -0.12, -0.28, 0.1, 0.15, 0.06, 0.26, ARC, 1.2)
        this.stroke(from, 0.9, far * 0.94, -0.16, 0.06, -0.12, 0.04, 0.05, 0.07, 0.22, PALE, 0.9, 0.02)
        break
      case 'thrust3':
        // The finisher corkscrews: two edges cross over one heavy lance.
        this.stroke(from, 0.45, far + 0.1, 0.1, -0.2, 0, 0, 0.24, 0.05, 0.32, ARC, 1.35)
        this.stroke(from, 0.6, far, 0.42, 0.1, 0.34, 0.24, 0.11, 0.08, 0.34, ARC, 1.1, 0.015)
        this.stroke(from, 0.6, far, -0.42, -0.34, -0.34, -0.2, 0.11, 0.08, 0.34, PALE, 0.95, 0.03)
        break
      case 'lunge': {
        this.stroke(from, 0.2, far + 0.2, 0.06, -0.18, 0, 0, 0.27, 0.05, 0.36, ARC, 1.4)
        const now = this.clock.value, x = from.x + dir.x * far, y = from.y + dir.y * far, z = from.z + dir.z * far
        for (const k of [-1, 1]) this.ribbons.draw(now, CURRENT, from.x + dir.x * 0.5, from.y - 0.1 * k, from.z + dir.z * 0.5, x, y + 0.12 * k, z, -dir.z * 0.2 * k, 0.1, dir.x * 0.2 * k, 0.035, 0, 0.26, 0, ARC, 2)
        break
      }
      case 'slam': {
        const gy = groundHeight(from.x, from.z)
        // The haft comes over the shoulder, then the ground opens ahead of it.
        const n = Math.hypot(dir.x, dir.z) || 1, rx = -dir.z / n, rz = dir.x / n
        this.ribbons.draw(this.clock.value, BLADE, from.x + rx * 0.75 - dir.x * 0.1, from.y + 0.85, from.z + rz * 0.75 - dir.z * 0.1,
          from.x + dir.x * 2 - rx * 0.25, gy + 0.15, from.z + dir.z * 2 - rz * 0.25, dir.x * 0.75, 0.6, dir.z * 0.75, 0.3, 0.07, 0.34, 0, ARC, 1.35)
        this.wave(CONE, from.x, from.z, 3.9, 0.95, ARC, 1.1, 0.62, 1.05)
        for (let i = 0; i < 9; i++) {
          const q = (i / 8 - 0.5) * 1.9, c = Math.cos(q), s = Math.sin(q), r = 1.3 + this.random() * 2, px = from.x + (dir.x * c - dir.z * s) * r, pz = from.z + (dir.x * s + dir.z * c) * r
          at.set(px, groundHeight(px, pz) + 0.06, pz)
          this.side.copy(UP)
          this.scatter(PUFF, at, 1, 0.9, 0.8, 0.34, DUST, 1, 0.05, 0.7)
          this.scatter(SPARK, at, 2, 3.4, 0.4, 0.016, ARC, 2.2, 1, 0.8, 7, 1.2)
        }
        break
      }
      default: break
    }
  }

  private shot(e: Readonly<CombatEvent>, far: number): void {
    const { from, to } = e, { dir, random } = this, flight = Math.max(0.03, e.flightMs / 1000), now = this.clock.value
    const weak = to.y > TRAINING.y + 1.68
    const lodge = e.target === 'dummy' ? (weak ? 'vanish' : 'trunk') : far < 49 ? 'ground' : 'vanish'
    const hue = e.action === 'fire' ? FLAME : e.action === 'frost' ? ICE : e.action === 'tear' ? TEAR : e.action === 'volley' ? GOLD : PALE
    const skilled = e.action !== 'loose', bow = e.action === 'volley' ? Math.min(1.9, far * 0.13) : 0
    this.arrows.loose(from, to, flight, bow, lodge)
    const tail = Math.min(1, (skilled ? 4.6 : 3.2) / Math.max(1, far)), width = e.action === 'tear' ? 0.085 : skilled ? 0.05 : 0.02
    const ax = from.x + dir.x * 0.6, ay = from.y + dir.y * 0.6, az = from.z + dir.z * 0.6
    this.ribbons.draw(now, WAKE, ax, ay, az, to.x, to.y, to.z, 0, bow, 0, width, flight, flight + 0.16, tail, hue, skilled ? 1.5 : 0.75)
    if (e.action === 'volley') {
      // Lighter shafts fall in around each aimed one.
      for (let i = 0; i < 2; i++) {
        const q = random() * TAU, r = 0.75 + random() * 0.7, x = to.x + Math.cos(q) * r, z = to.z + Math.sin(q) * r, y = groundHeight(x, z)
        if (far > 40) break
        this.arrows.loose(from, { x, y, z }, flight * (1.12 + random() * 0.2), bow * 1.35, 'ground')
        this.ribbons.draw(now, WAKE, ax, ay, az, x, y, z, 0, bow * 1.35, 0, 0.026, flight * 1.2, flight * 1.2 + 0.14, tail, GOLD, 0.9)
      }
    } else if (e.action === 'tear') {
      // Rings of pressed air left behind by the whistle in its head.
      for (let i = 1; i <= 3; i++) this.ring(ax + (to.x - ax) * i * 0.24, ay + (to.y - ay) * i * 0.24, az + (to.z - az) * i * 0.24, 0.16 + i * 0.05, flight * i * 0.24, TEAR, 0.75)
    } else if (e.action === 'fire' || e.action === 'frost') {
      // Cinders or rime shed along the line, each where the arrow will be passing.
      for (let i = 0; i < 9; i++) {
        const t = (i + random()) / 9, px = ax + (to.x - ax) * t, py = ay + (to.y - ay) * t, pz = az + (to.z - az) * t
        this.bits.launch(now + t * flight, e.action === 'fire' ? SPARK : SHARD, px, py, pz, (random() - 0.5) * 0.9 + dir.x * 2, random() * 0.7, (random() - 0.5) * 0.9 + dir.z * 2, 0.35 + random() * 0.3, e.action === 'fire' ? 0.02 : 0.028, 3, e.action === 'fire' ? -0.6 : 2.5, hue, 1.7, 0.9, random())
      }
    }
  }
  /** A thin hoop across `dir`, drawn as four bowed strokes. */
  private ring(x: number, y: number, z: number, r: number, delay: number, hue: Hue, gain: number): void {
    const { dir, v, side } = this
    side.crossVectors(dir, UP)
    if (side.lengthSq() < 1e-4) side.set(1, 0, 0)
    side.normalize(); v.crossVectors(side, dir).normalize()
    for (let i = 0; i < 4; i++) {
      const a = i / 4 * TAU, b = (i + 1) / 4 * TAU, m = (a + b) / 2, ca = Math.cos(a) * r, sa = Math.sin(a) * r, cb = Math.cos(b) * r, sb = Math.sin(b) * r, cm = Math.cos(m) * r * 0.3, sm = Math.sin(m) * r * 0.3
      this.ribbons.draw(this.clock.value, WAKE, x + side.x * ca + v.x * sa, y + side.y * ca + v.y * sa, z + side.z * ca + v.z * sa,
        x + side.x * cb + v.x * sb, y + side.y * cb + v.y * sb, z + side.z * cb + v.z * sb, side.x * cm + v.x * sm, side.y * cm + v.y * sm, side.z * cm + v.z * sm, 0.016, 0.03, 0.26, 1, hue, gain, delay)
    }
  }

  private hit(e: Readonly<CombatEvent>, far: number): void {
    const { motion, dir, at, side } = this, still = far < 0.05, bow = e.action === 'loose' || e.action === 'volley' || e.action === 'frost' || e.action === 'tear' || (e.action === 'fire' && !still)
    // Lingering damage has no direction. It starts at the front of the boss.
    if (still) dir.set(-this.s, 0, -this.c)
    if (bow && !still) at.set(e.to.x, e.to.y, e.to.z)
    else at.set(TRAINING.x - dir.x * 0.3, TRAINING.y + 1.22, TRAINING.z - dir.z * 0.3)
    const heavy = e.action === 'thrust3' || e.action === 'slam' || e.action === 'lunge' || (e.action === 'tear' && still)
    const burning = e.action === 'fire' && still
    const power = burning ? 0.25 : e.action === 'taunt' ? 0.6 : heavy ? 2.3 : e.action === 'thrust2' ? 1.35 : e.critical ? 1.5 : 1
    motion.hit(dir.x * this.c - dir.z * this.s, dir.x * this.s + dir.z * this.c, power, e.critical)
    if (burning) {
      motion.heat = Math.max(motion.heat, 0.55)
      side.copy(UP)
      this.scatter(SPARK, at, 7, 1.5, 0.7, 0.018, FLAME, 2, 1, 0.7, -0.6, 1.5, 0.28)
      this.scatter(PUFF, at, 2, 0.5, 0.7, 0.2, FLAME, 0.6, 0.8, 0.8, -0.5, 1.5, 0.2)
      return
    }
    // Debris comes back at whoever struck it.
    side.set(-dir.x, 0.35, -dir.z).normalize()
    if (e.critical) {
      const lamp = this.v.set(TRAINING.x - dir.x * 0.12, TRAINING.y + TRAINING.weakHeight, TRAINING.z - dir.z * 0.12)
      this.glint(lamp, 0.62, 0.26, GOLD, 2.4)
      this.glint(lamp, 0.55, 0.34, GOLD, 1.3, GLOW)
      this.scatter(SPARK, lamp, 16, 5.2, 0.42, 0.018, GOLD, 2.6, 1, 0.35, 8, 1.4)
      this.scatter(SHARD, lamp, 7, 2.9, 0.75, 0.032, IVORY, 1, 0, 0.3, 9, 0.8, 0.12)
    } else if (e.action !== 'taunt') {
      this.scatter(STRAND, at, heavy ? 16 : 9, heavy ? 3.4 : 2.5, 1, 0.085, STRAW, 1, 0, 0.5, 5.5, 2.2)
      this.scatter(PUFF, at, heavy ? 4 : 2, 0.9, 0.55, heavy ? 0.24 : 0.16, STRAW, 0.9, 0.05, 0.5)
    }
    switch (e.action) {
      case 'fire':
        motion.heat = 1
        this.glint(at, 0.75, 0.3, FLAME, 1.5, GLOW)
        this.scatter(PUFF, at, 6, 1.3, 0.5, 0.27, FLAME, 1.15, 0.85, 0.3, -2.2, 3, 0.1)
        this.scatter(SPARK, at, 15, 3.8, 0.65, 0.02, FLAME, 2.4, 1, 0.3, 2, 2)
        this.scatter(PUFF, at, 3, 0.7, 1.25, 0.32, SMOKE, 1, 0, 0.2, -0.9, 1.6)
        break
      case 'frost': {
        motion.frost = 1
        this.glint(at, 0.6, 0.3, ICE, 1.2, GLOW)
        this.scatter(SHARD, at, 15, 2.8, 0.8, 0.052, ICE, 1.05, 0.25, 0.25, 7, 1.6, 0.08)
        side.set(0, -1, 0)
        this.scatter(PUFF, at, 6, 0.8, 1, 0.3, RIME, 0.84, 0.25, 0.4, 0.5, 2, 0.25)
        break
      }
      case 'tear':
        if (still) {
          // The charge goes off inside the straw: rings of sound, then everything loose comes out.
          const front = this.v.set(at.x, at.y, at.z)
          this.glint(front, 0.9, 0.22, TEAR, 1.8)
          const { x, y, z } = front
          for (let i = 0; i < 3; i++) this.ring(x - dir.x * i * 0.2, y, z - dir.z * i * 0.2, 0.42 + i * 0.3, i * 0.045, TEAR, 1.5)
          side.set(-dir.x, 0.35, -dir.z).normalize()
          this.scatter(SHARD, at, 9, 4.6, 0.95, 0.06, [0.1, 0.36, 0.38], 1, 0, 0.45, 9, 0.9, 0.2)
          this.scatter(STRAND, at, 14, 4.6, 1.1, 0.1, STRAW, 1, 0, 0.45, 6, 2, 0.2)
        } else this.scatter(SPARK, at, 8, 3, 0.3, 0.016, TEAR, 1.8, 1, 0.4, 3)
        break
      case 'volley': this.scatter(SPARK, at, 5, 2.8, 0.3, 0.015, GOLD, 2, 1, 0.5, 5); break
      case 'loose': break
      case 'taunt': this.scatter(SPARK, at, 8, 2.6, 0.4, 0.016, ARC, 1.8, 1, 0, 2, 2, 0.35); break
      default: {
        // Shock steel: white at the point, arcs crawling over the hoop.
        this.glint(at, heavy ? 0.46 : 0.28, heavy ? 0.2 : 0.14, ARC, heavy ? 1.6 : 1.3)
        this.scatter(SPARK, at, heavy ? 18 : 9, heavy ? 6 : 4.4, 0.36, 0.018, ARC, 2.3, 1, 0.55, 6, 1.5)
        const now = this.clock.value
        for (let i = 0; i < (heavy ? 4 : 1); i++) {
          const q = this.random() * TAU, c = Math.cos(q) * 0.5, s = Math.sin(q) * 0.5
          this.ribbons.draw(now, CURRENT, at.x, at.y, at.z, TRAINING.x + this.c * c + this.s * 0.3, TRAINING.y + 1.16 + s, TRAINING.z - this.s * c + this.c * 0.3, 0, 0.06, 0, 0.024, 0, 0.24 + this.random() * 0.1, 0, ARC, 1.8, i * 0.03)
        }
      }
    }
  }

  private miss(e: Readonly<CombatEvent>, far: number): void {
    // Arrows that reached the ground raise dust where they stand. Steel through air only leaves its stroke.
    const ranged = e.action === 'loose' || e.action === 'fire' || e.action === 'frost' || e.action === 'tear' || e.action === 'volley'
    if (!ranged || far > 49) return
    this.side.set(-this.dir.x, 0.8, -this.dir.z).normalize()
    this.scatter(PUFF, e.to, 2, 0.6, 0.6, 0.15, DUST, 1, 0.05, 0.6)
    if (e.action === 'fire') this.scatter(SPARK, e.to, 9, 2.4, 0.6, 0.018, FLAME, 2.2, 1, 0.5, 3)
    else if (e.action === 'frost') this.scatter(SHARD, e.to, 8, 1.9, 0.7, 0.04, ICE, 1, 0.25, 0.5, 6)
    else this.scatter(STRAND, e.to, 3, 1.5, 0.6, 0.04, GRASS, 1, 0, 0.6, 6)
  }

  private skill(e: Readonly<CombatEvent>, far: number): void {
    const { from } = e, now = this.clock.value, { dir, at, side } = this
    if (e.action === 'dome') {
      const y = groundHeight(from.x, from.z)
      this.husk(from.x, Math.min(y, from.y) - 0.1, from.z, 4.5, Math.max(0.6, e.flightMs / 1000 + 0.15), ARC, 0.85)
      this.wave(WAVE, from.x, from.z, 4.5, 0.5, ARC, 0.9, 0.3)
    } else if (e.action === 'lunge') {
      for (const k of [-1, 0, 1]) this.stroke(from, -0.3, far * 0.8, k * 0.3, k ? -0.35 : -0.75, k * 0.05, 0, 0.045, 0.16, 0.34, k ? ARC : PALE, 0.9, 0.02 + 0.02 * Math.abs(k))
      side.set(-dir.x, 0.5, -dir.z).normalize()
      at.set(from.x, groundHeight(from.x, from.z) + 0.08, from.z)
      this.scatter(PUFF, at, 5, 1.3, 0.6, 0.26, DUST, 1, 0.05, 0.7)
    } else if (e.action === 'slam' || e.action === 'taunt') {
      // Charge gathering on the raised steel.
      const n = Math.hypot(dir.x, dir.z) || 1, rx = far ? -dir.z / n : 0, rz = far ? dir.x / n : 0
      at.set(from.x + rx * 0.55, from.y + (e.action === 'slam' ? 0.75 : 0.1), from.z + rz * 0.55)
      this.glint(at, 0.42, 0.24, ARC, 1, GLOW)
      for (let i = 0; i < 3; i++) this.ribbons.draw(now, CURRENT, at.x + (this.random() - 0.5) * 0.9, at.y + (this.random() - 0.5) * 0.9, at.z + (this.random() - 0.5) * 0.9, at.x, at.y, at.z, 0, 0, 0, 0.018, 0, 0.2, 0, ARC, 1.5, i * 0.03)
    } else {
      // Head kindled at the bow.
      const hue = e.action === 'fire' ? FLAME : e.action === 'frost' ? ICE : e.action === 'tear' ? TEAR : GOLD
      at.set(from.x + dir.x * 0.75, from.y + dir.y * 0.75, from.z + dir.z * 0.75)
      side.copy(dir)
      this.glint(at, 0.3, 0.16, hue, 1.1, GLOW)
      this.scatter(SPARK, at, 6, 2.4, 0.26, 0.014, hue, 1.8, 1, 0.6, 2)
    }
  }

  private taunt(chest: CombatPoint): void {
    this.dir.set(1, 0, 0)
    this.wave(WAVE, chest.x, chest.z, 6.5, 0.62, ARC, 1.05, 0.42)
    this.husk(chest.x, chest.y - 1.4, chest.z, 2.05, 0.85, ARC, 0.9)
  }

  private block(e: Readonly<CombatEvent>): void {
    const { dir, side, at } = this, { to } = e
    at.set(to.x - dir.x * 0.72, to.y - 0.12, to.z - dir.z * 0.72)
    this.husk(to.x, to.y - 0.15, to.z, 0.95, 0.5, ARC, 1.5, -dir.x, 0.12, -dir.z, 0.5)
    this.glint(at, 0.5, 0.2, ARC, 1.5)
    side.set(-dir.x, 0.25, -dir.z).normalize()
    this.scatter(SPARK, at, 14, 4.4, 0.36, 0.017, ARC, 2.2, 1, 0.3, 7, 1.5)
  }
  private evade(to: CombatPoint): void {
    this.kick(to.x, to.z, 5, 0.25, 1, 0.2)
    const n = Math.hypot(this.dir.x, this.dir.z) || 1, rx = -this.dir.z / n, rz = this.dir.x / n
    for (const k of [0.35, 0.75]) this.ribbons.draw(this.clock.value, BLADE, to.x - rx * 0.9, to.y - k, to.z - rz * 0.9, to.x + rx * 0.9, to.y - k, to.z + rz * 0.9, -this.dir.x * 0.5, 0.06, -this.dir.z * 0.5, 0.03, 0.14, 0.36, 0, PALE, 0.7)
  }
  private hurt(to: CombatPoint): void {
    const { dir, side, at } = this
    at.set(to.x - dir.x * 0.3, to.y - 0.1, to.z - dir.z * 0.3)
    side.copy(dir)
    this.glint(at, 0.45, 0.2, DANGER, 1.5)
    this.scatter(SPARK, at, 12, 4, 0.34, 0.018, DANGER, 2.2, 1, 0.55, 5)
    this.scatter(PUFF, at, 2, 1.2, 0.5, 0.2, DUST, 1, 0, 0.6)
  }

  /** Both stones land; the blow runs out through the turf to exactly the warned radius. */
  private pulse(e: Readonly<CombatEvent>): void {
    if (e.source !== 'dummy') { this.taunt(e.from); return }
    this.motion.strike()
    this.alarm = 0
    for (const stone of this.rig.stones) {
      const p = this.at.copy(stone).applyMatrix4(this.root.matrixWorld)
      p.y = groundHeight(p.x, p.z) + 0.08
      this.kick(p.x, p.z, 7, 0.16, 1.7, 0.3)
      this.side.copy(UP)
      this.scatter(STRAND, p, 6, 3.2, 0.8, 0.05, GRASS, 1, 0, 0.7, 8, 1)
      this.scatter(SHARD, p, 6, 3.4, 0.7, 0.03, DUST, 0.7, 0, 0.7, 10, 0.8)
    }
    this.dir.set(1, 0, 0)
    this.wave(WAVE, TRAINING.x, TRAINING.z, TRAINING.pulseRadius, 0.42, [1.1, 0.5, 0.2], 1, 0.5)
    this.kick(TRAINING.x, TRAINING.z, 14, 1.5, 3.4, 0.36)
  }

  private collapse(): void {
    const crown = this.at.set(TRAINING.x, TRAINING.y + 1.9, TRAINING.z)
    this.side.copy(UP)
    this.glint(crown, 0.9, 0.34, GOLD, 2)
    this.scatter(SPARK, crown, 20, 4.6, 0.7, 0.019, GOLD, 2.4, 1, 0.2, 7, 1.2)
    this.scatter(PUFF, crown, 6, 0.9, 1.3, 0.34, STEAM, 0.9, 0.1, 0.4, -0.6, 1.8, 0.15)
    crown.y -= 0.75
    this.scatter(STRAND, crown, 16, 3, 1.2, 0.09, STRAW, 1, 0, 0.2, 5, 2, 0.35)
    this.kick(TRAINING.x, TRAINING.z, 10, 0.5, 1.5, 0.34)
  }
  private wake(): void {
    this.motion.reset()
    const now = this.clock.value, { x, y, z } = TRAINING
    for (let i = 0; i < 4; i++) this.ribbons.draw(now, CURRENT, x, y + 0.5, z, x, y + 1.88, z, (this.random() - 0.5) * 0.9, 0, (this.random() - 0.5) * 0.9, 0.026, 0, 0.3, 0, ARC, 1.7, i * 0.05)
    this.at.set(x, y + TRAINING.weakHeight, z)
    this.glint(this.at, 0.6, 0.45, GOLD, 1.5)
    this.scatter(SPARK, this.at, 12, 2, 0.7, 0.016, GOLD, 2, 1, 0, -0.5, 2, 0.1)
  }

  // ---- every frame --------------------------------------------------------------------------------------

  update(dt: number): void {
    const { motion, clock, bits, random } = this
    clock.value += dt
    const now = clock.value

    // The warning belongs to the strike alone: it arrives with the windup and leaves with it.
    const due = motion.warning >= 0
    this.alarm = Math.max(0, Math.min(1, this.alarm + dt * (due ? 7 : -6)))
    if (due) this.reach = Math.min(1, Math.max(0, 1 - motion.warning / TRAINING.windupMs))
    this.warning.hold(this.reach, this.alarm)

    this.trunk.multiplyMatrices(this.root.matrixWorld, this.rig.bones[B.trunk]!)
    this.arrows.update(dt, this.trunk)
    for (const wave of this.waves) wave.step(dt)
    for (const husk of this.husks) husk.step(dt)
    const lamp = this.rig.bones[B.lamp]!.elements
    this.halo.mesh.position.set(lamp[12]!, lamp[13]!, lamp[14]!)
    this.halo.set(motion.lamp + motion.flash, motion.anger)

    // What the last blow left behind keeps drifting off the machine.
    this.drip -= dt
    if (this.drip <= 0 && dt > 0 && (motion.open > 0.8 || motion.frost > 0.05 || motion.heat > 0.05)) {
      this.drip = 0.07
      const p = this.v, q = random() * TAU
      if (motion.open > 0.8) {
        p.set(lamp[12]!, lamp[13]!, lamp[14]!).applyMatrix4(this.root.matrixWorld)
        bits.launch(now, SPARK, p.x + Math.cos(q) * 0.1, p.y, p.z + Math.sin(q) * 0.1, Math.cos(q) * 0.25, 0.5 + random() * 0.5, Math.sin(q) * 0.25, 0.9, 0.013, 0.8, -0.3, GOLD, 2.2, 1, random())
      }
      const c = Math.cos(q) * 0.42 * random(), s = Math.sin(q) * 0.42
      p.set(c, 0.42 + s, 0.33).applyMatrix4(this.trunk)
      if (motion.heat > 0.05) bits.launch(now, random() < 0.7 ? SPARK : PUFF, p.x, p.y, p.z, (random() - 0.5) * 0.4, 0.7 + random() * 0.8, (random() - 0.5) * 0.4, 0.8, random() < 0.5 ? 0.014 : 0.05, 0.8, -0.5, FLAME, 1.8 * motion.heat, 1, random())
      if (motion.frost > 0.05) bits.launch(now, PUFF, p.x, p.y, p.z, this.s * 0.25, -0.35, this.c * 0.25, 1.1, 0.17, 0.8, 0.1, RIME, 0.42 * motion.frost, 0.35, random())
    }
    bits.advance(now)
    this.ribbons.advance(now)
    // Restart the clock while nothing is using it, before a long session costs the shaders precision.
    if (now > 600 && bits.idle && this.ribbons.idle) { clock.value = 1; bits.clear(); this.ribbons.clear() }
  }

  dispose(): void {
    this.bits.dispose(); this.ribbons.dispose(); this.arrows.dispose(); this.warning.dispose(); this.halo.dispose()
    for (const w of this.waves) w.dispose()
    for (const h of this.husks) h.dispose()
    this.ball.dispose()
  }
}
