import * as THREE from 'three'
import type { Motion } from './motion'

/**
 * Skeleton of the practice automaton, posed in metres from the ground at its post. It faces +Z.
 * Cords, legs and the hip spring are bones one unit long that stretch between their two ends.
 */
export const B = {
  ground: 0, leg: 1, hip: 4, spring: 5, trunk: 6, crown: 7, petal: 8, lamp: 14, reel: 15,
  arm: 16, haul: 18, rope: 20, stone: 22, sash: 24,
} as const
export const BONES = 25
export const PETALS = 6

export const HIP_Y = 0.55, TRUNK_Y = 0.74, NECK_Y = 1.69, WEAK_Y = 1.93
/** Foot bearings from the front, and how far out each one is planted. */
export const FEET = [-0.72, 0.72, Math.PI] as const
export const STRIDE = 0.66
export const ARM = { x: 0.43, y: 1.49, z: -0.13, out: 0.76, horn: 0.2 } as const
export const ROPE = 0.43, STONE_R = 0.13
export const REEL = { y: 1.13, z: -0.5 } as const
const PETAL_R = 0.082, PETAL_Y = 0.065

const ONE = new THREE.Vector3(1, 1, 1)

export class Rig {
  readonly bones = Array.from({ length: BONES }, () => new THREE.Matrix4())
  /** Swinging stones in root space. */
  readonly stones = [new THREE.Vector3(), new THREE.Vector3()]
  private readonly before = [new THREE.Vector3(), new THREE.Vector3()]
  private sway = 0
  private swaySpeed = 0
  private readonly a = new THREE.Vector3()
  private readonly b = new THREE.Vector3()
  private readonly x = new THREE.Vector3()
  private readonly y = new THREE.Vector3()
  private readonly z = new THREE.Vector3()
  private readonly q = new THREE.Quaternion()
  private readonly e = new THREE.Euler()
  private readonly m = new THREE.Matrix4()

  /** `ground` gives the height of the turf under a root-space point, relative to the post. */
  constructor(private readonly ground: (x: number, z: number) => number) {
    for (const side of [0, 1]) {
      const s = side ? 1 : -1
      this.stones[side]!.set(s * 1.1, 0.7, ARM.z)
      this.before[side]!.copy(this.stones[side]!)
    }
  }

  private place(bone: number, parent: number, x: number, y: number, z: number, rx = 0, ry = 0, rz = 0, scale = 1): void {
    this.q.setFromEuler(this.e.set(rx, ry, rz, 'YXZ'))
    this.bones[bone]!.compose(this.a.set(x, y, z), this.q, this.b.copy(ONE).multiplyScalar(scale))
    if (parent >= 0) this.bones[bone]!.premultiply(this.bones[parent]!)
  }
  /** Lays a bone's local X from `a` to `b`. */
  private span(bone: number, a: THREE.Vector3, b: THREE.Vector3): void {
    const { x, y, z } = this
    x.subVectors(b, a)
    z.set(0, 0, 1)
    if (Math.abs(x.z) > 0.9 * x.length()) z.set(1, 0, 0)
    y.crossVectors(z, x).normalize()
    z.crossVectors(x, y).normalize()
    this.bones[bone]!.makeBasis(x, y, z).setPosition(a)
  }

  solve(p: Motion, dt: number): void {
    const { bones, a, b } = this, drop = p.slump * 0.07 - p.squat.value
    this.place(B.ground, -1, 0, 0, 0)
    this.place(B.hip, -1, 0, HIP_Y - drop * 0.25, 0, p.leanZ.value * 0.3, p.twist.value * 0.25, -p.leanX.value * 0.3)
    for (let i = 0; i < FEET.length; i++) {
      const turn = FEET[i]!, fx = Math.sin(turn) * STRIDE, fz = Math.cos(turn) * STRIDE
      a.set(fx, this.ground(fx, fz) + 0.05, fz)
      b.set(Math.sin(turn) * 0.15, 0, Math.cos(turn) * 0.15).applyMatrix4(bones[B.hip]!)
      this.span(B.leg + i, a, b)
    }
    this.place(B.trunk, -1, 0, TRUNK_Y - drop, 0.05 * p.slump, p.leanZ.value + p.slump * 0.42, p.twist.value, -p.leanX.value + p.slump * 0.07)
    this.span(B.spring, a.set(0, 0.06, 0).applyMatrix4(bones[B.hip]!), b.set(0, 0, 0).applyMatrix4(bones[B.trunk]!))

    // The neck gives back part of the trunk's lean, so the lamp stays near the line of its post.
    this.place(B.crown, B.trunk, 0, NECK_Y - TRUNK_Y, 0, p.nodZ.value - p.leanZ.value * 0.5 + p.slump * 0.5, p.twist.value * -0.3, -p.nodX.value + p.leanX.value * 0.5)
    for (let i = 0; i < PETALS; i++) {
      const turn = (i + 0.5) / PETALS * Math.PI * 2
      const lag = Math.sin(p.reel * 1.7 + i * 2.1) * 0.02 * p.anger
      this.place(B.petal + i, B.crown, Math.sin(turn) * PETAL_R, PETAL_Y, Math.cos(turn) * PETAL_R, (p.open - 0.42) * 0.85 + lag, turn, 0)
    }
    this.place(B.lamp, B.crown, 0, WEAK_Y - NECK_Y, 0, 0, p.reel * 0.1, 0, 0.94 + 0.06 * p.lamp + 0.16 * p.flash)
    this.place(B.reel, B.trunk, 0, REEL.y - TRUNK_Y, REEL.z, p.reel, 0, 0)

    for (let side = 0; side < 2; side++) {
      const s = side ? 1 : -1
      // Local X always points outwards along the lever, whichever side it hangs on.
      this.place(B.arm + side, B.trunk, s * ARM.x, ARM.y - TRUNK_Y, ARM.z, 0, side ? 0 : Math.PI, p.arm - p.slump * 0.1)
      this.span(B.haul + side, a.set(s * 0.11, REEL.y - TRUNK_Y + 0.085, REEL.z + 0.02).applyMatrix4(bones[B.trunk]!), b.set(-ARM.horn, 0.02, 0).applyMatrix4(bones[B.arm + side]!))
      this.swing(side, dt)
    }
    this.swaySpeed += ((-p.leanZ.value * 2.2 - this.sway) * 60 - this.swaySpeed * 4) * Math.min(dt, 0.03)
    this.sway = Math.max(-0.5, Math.min(0.5, this.sway + this.swaySpeed * Math.min(dt, 0.03)))
    this.place(B.sash, B.trunk, 0, 0.13, 0.36, this.sway * 0.5 - p.slump * 0.4, 0, this.sway * 0.35)
  }

  /** One stone on its rope: falls, swings, stops at the end of the cord and rests on the turf. */
  private swing(side: number, dt: number): void {
    const stone = this.stones[side]!, was = this.before[side]!, { a, b } = this
    b.set(ARM.out, -0.03, 0).applyMatrix4(this.bones[B.arm + side]!)
    for (let left = Math.min(dt, 0.1); left > 1e-6; left -= 1 / 90) {
      const h = Math.min(left, 1 / 90), keep = Math.exp(-h * 1.5)
      a.subVectors(stone, was).multiplyScalar(keep)
      if (a.lengthSq() > 0.05) a.setLength(0.22)
      was.copy(stone)
      stone.add(a)
      stone.y -= 15 * h * h
      const d = stone.distanceTo(b)
      if (d > ROPE) stone.sub(b).multiplyScalar(ROPE / d).add(b)
      const floor = this.ground(stone.x, stone.z) + STONE_R * 0.8
      if (stone.y < floor) { stone.y = floor; was.lerp(stone, 0.6); was.y = stone.y }
    }
    this.span(B.rope + side, b, stone)
    // The knot rides the rope while the stone itself keeps its size.
    const rope = this.bones[B.rope + side]!
    this.m.copy(rope)
    this.x.setFromMatrixColumn(this.m, 0).normalize()
    this.y.setFromMatrixColumn(this.m, 1)
    this.z.setFromMatrixColumn(this.m, 2)
    this.bones[B.stone + side]!.makeBasis(this.x, this.y, this.z).setPosition(stone)
  }
}
