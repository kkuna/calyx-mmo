import * as THREE from 'three'
import { clamp } from './forge'

/**
 * Skeleton and kinematics. All bones are direct children of the root and are posed in root space:
 * +X along the stream, +Y up from the water surface, +Z towards the near bank. Links run along
 * their own +X with the joint axis on Z, so one plane solver serves four legs and the boom.
 */
export const B = {
  body: 0, spool: 1, dancer: 2, charm: 3, tail: 4, mat: 5,
  turret: 6, humerus: 7, radius: 8, neck: 9, head: 10, tineA: 11, tineB: 12,
  leg: 13, // femur, tibia, tarsus, foot for each leg: near front, far front, near rear, far rear
  ram: 29, // barrel and rod for each hydraulic ram
} as const
export const FEMUR = 0, TIBIA = 1, TARSUS = 2, FOOT = 3
export const legBone = (leg: number, part: number): number => B.leg + leg * 4 + part

/** Joint-to-joint lengths in metres. */
export const LEN = { femur: 0.3, tibia: 0.8, tarsus: 1.02, humerus: 0.66, radius: 1.24, neck: 0.62, head: 0.34, tine: 0.58 } as const
/** Reach from the last neck joint to the tine tips. */
export const TIP = LEN.head + LEN.tine
export const SHOULDER = new THREE.Vector3(0.42, 1.8, 0)
export const HUB = new THREE.Vector3(-0.9, 1.54, 0)
export const DANCER = new THREE.Vector3(-0.3, 1.83, 0)
export const CHARM = new THREE.Vector3(0.24, 1.6, 0.2)
/** Centre of the seam the machine is stitching, on the surface. */
export const SEAM = new THREE.Vector3(1.68, 0, 0)
const PIVOT = new THREE.Vector3(0, 1.45, 0)

export interface LegSpec { hip: THREE.Vector3; side: 1 | -1; front: boolean; footX: number; footZ: number }
export const LEGS: readonly LegSpec[] = [
  { hip: new THREE.Vector3(0.56, 1.3, 0.25), side: 1, front: true, footX: 0.84, footZ: 0.59 },
  { hip: new THREE.Vector3(0.56, 1.3, -0.25), side: -1, front: true, footX: 0.76, footZ: -0.59 },
  { hip: new THREE.Vector3(-0.62, 1.22, 0.32), side: 1, front: false, footX: -0.6, footZ: 0.6 },
  { hip: new THREE.Vector3(-0.62, 1.22, -0.32), side: -1, front: false, footX: -0.7, footZ: -0.6 },
]
export const ANKLE_HEIGHT = 0.1

export interface Ram {
  a: number; pa: THREE.Vector3
  b: number; pb: THREE.Vector3
  barrel: number; rod: number
  /** Barrel radius. */
  r: number
}
const ram = (a: number, ax: number, ay: number, az: number, b: number, bx: number, by: number, bz: number, barrel: number, rod: number, r: number): Ram =>
  ({ a, pa: new THREE.Vector3(ax, ay, az), b, pb: new THREE.Vector3(bx, by, bz), barrel, rod, r })

export const RAMS: readonly Ram[] = [
  ram(B.turret, 0.15, -0.03, 0, B.humerus, 0.31, -0.06, 0, 0.25, 0.26, 0.02),
  ram(B.humerus, 0.06, 0.1, 0.03, B.radius, -0.11, 0.045, 0.03, 0.4, 0.38, 0.018),
  ram(B.humerus, 0.06, 0.1, -0.03, B.radius, -0.11, 0.045, -0.03, 0.4, 0.38, 0.018),
  ram(B.radius, LEN.radius - 0.44, 0.06, 0, B.neck, -0.03, 0.085, 0, 0.28, 0.3, 0.014),
  ram(B.neck, LEN.neck - 0.33, -0.045, 0, B.head, -0.02, -0.07, 0, 0.17, 0.2, 0.0105),
  ...LEGS.flatMap((leg, i) => [
    ram(legBone(i, FEMUR), 0, -0.07, 0.055 * leg.side, legBone(i, TIBIA), 0.34, -0.052, 0.02 * leg.side, 0.3, 0.32, 0.021),
    ram(legBone(i, TIBIA), 0.27, -0.055, -0.012 * leg.side, legBone(i, TARSUS), -0.085, -0.02, -0.012 * leg.side, 0.3, 0.33, 0.015),
  ]),
]
export const BONES = B.ram + RAMS.length * 2

export interface Pose {
  /** Chassis offset from its neutral stance, radians for the three rotations. */
  x: number; y: number; z: number; pitch: number; yaw: number; roll: number
  /** Last neck joint, root space. */
  jx: number; jy: number; jz: number
  neckPitch: number; headPitch: number
  /** Head yaw relative to the boom. */
  headYaw: number; headRoll: number
  open: number; shear: number
  spool: number; dancer: number
  swingX: number; swingZ: number; tailX: number
  matY: number; matPitch: number; matRoll: number
}
export const neutral = (): Pose => ({
  x: 0, y: 0, z: 0, pitch: 0, yaw: 0, roll: 0,
  jx: SEAM.x - 0.1, jy: 0.95, jz: 0, neckPitch: -1.3, headPitch: -1.47, headYaw: 0, headRoll: 0,
  open: 0.07, shear: 0, spool: 0, dancer: 0, swingX: 0, swingZ: 0, tailX: 0, matY: 0, matPitch: 0, matRoll: 0,
})

/** Writes every bone matrix for a pose. Allocation-free after construction. */
export class Rig {
  readonly bones: readonly THREE.Matrix4[] = Array.from({ length: BONES }, () => new THREE.Matrix4())
  readonly feet: readonly THREE.Vector3[]
  /** Smallest and largest length seen per ram, for checking that rods stay inside their barrels. */
  readonly stroke = RAMS.map(() => [Infinity, 0] as [number, number])
  private readonly m = new THREE.Matrix4()
  private readonly n = new THREE.Matrix4()
  private readonly x = new THREE.Vector3()
  private readonly y = new THREE.Vector3()
  private readonly z = new THREE.Vector3()
  private readonly ex = new THREE.Vector3()
  private readonly ey = new THREE.Vector3()
  private readonly p = new THREE.Vector3()
  private readonly q = new THREE.Vector3()
  private readonly e = new THREE.Euler()
  private readonly legLength: number[]

  /** `bed` holds the riverbed height under each foot, relative to the water surface. */
  constructor(bed: readonly number[]) {
    this.feet = LEGS.map((leg, i) => new THREE.Vector3(leg.footX, bed[i]! + ANKLE_HEIGHT, leg.footZ))
    this.legLength = LEGS.map((leg, i) => leg.hip.distanceTo(this.feet[i]!))
  }

  solve(pose: Readonly<Pose>): void {
    const { bones, n, p, q } = this, body = bones[B.body]!
    this.e.set(pose.roll, pose.yaw, pose.pitch, 'YZX')
    body.makeRotationFromEuler(this.e)
    p.copy(PIVOT).applyMatrix4(body)
    body.setPosition(PIVOT.x - p.x + pose.x, PIVOT.y - p.y + pose.y, PIVOT.z - p.z + pose.z)

    this.hang(B.spool, HUB, 0, 0, pose.spool)
    this.hang(B.dancer, DANCER, 0, 0, pose.dancer)
    // The charm answers to gravity, not to the chassis.
    p.copy(CHARM).applyMatrix4(body)
    this.e.set(pose.swingX, 0, pose.swingZ, 'XYZ')
    bones[B.charm]!.makeRotationFromEuler(this.e).setPosition(p)
    this.e.set(pose.tailX, 0, pose.swingZ * 0.7, 'XYZ')
    n.makeRotationFromEuler(this.e).setPosition(0, -0.15, 0)
    bones[B.tail]!.multiplyMatrices(bones[B.charm]!, n)
    this.e.set(pose.matRoll, 0, pose.matPitch, 'XYZ')
    bones[B.mat]!.makeRotationFromEuler(this.e).setPosition(SEAM.x, pose.matY, SEAM.z)

    for (let i = 0; i < LEGS.length; i++) this.leg(i)
    this.boom(pose)
    for (let i = 0; i < RAMS.length; i++) {
      const r = RAMS[i]!
      p.copy(r.pa).applyMatrix4(bones[r.a]!)
      q.copy(r.pb).applyMatrix4(bones[r.b]!)
      const d = p.distanceTo(q), s = this.stroke[i]!
      if (d < s[0]) s[0] = d
      if (d > s[1]) s[1] = d
      this.z.setFromMatrixColumn(bones[r.a]!, 2)
      this.x.subVectors(q, p).normalize()
      this.y.crossVectors(this.z, this.x).normalize()
      this.z.crossVectors(this.x, this.y)
      bones[B.ram + i * 2]!.makeBasis(this.x, this.y, this.z).setPosition(p)
      this.x.negate(); this.z.negate()
      bones[B.ram + i * 2 + 1]!.makeBasis(this.x, this.y, this.z).setPosition(q)
    }
  }

  /** Mounts a bone on the chassis, turned about its own Y and Z axes. */
  private hang(bone: number, where: THREE.Vector3, yaw: number, rx: number, rz: number): void {
    this.e.set(rx, yaw, rz, 'YXZ')
    this.m.makeRotationFromEuler(this.e).setPosition(where)
    this.bones[bone]!.multiplyMatrices(this.bones[B.body]!, this.m)
  }

  /** Link whose joint sits at (u, v) in the current plane, pointing along `angle`. */
  private link(bone: number, origin: THREE.Vector3, u: number, v: number, angle: number): void {
    const c = Math.cos(angle), s = Math.sin(angle), { ex, ey, z } = this
    this.x.copy(ex).multiplyScalar(c).addScaledVector(ey, s)
    this.y.copy(ex).multiplyScalar(-s).addScaledVector(ey, c)
    this.bones[bone]!.makeBasis(this.x, this.y, z).setPosition(
      origin.x + ex.x * u + ey.x * v, origin.y + ex.y * u + ey.y * v, origin.z + ex.z * u + ey.z * v)
  }

  private leg(i: number): void {
    const { p, q, ex, ey, z } = this, spec = LEGS[i]!, foot = this.feet[i]!
    p.copy(spec.hip).applyMatrix4(this.bones[B.body]!)
    q.subVectors(foot, p)
    ex.set(1, 0, 0)
    z.crossVectors(q, ex).normalize()
    ey.crossVectors(z, ex)
    const fu = q.dot(ex), fv = q.dot(ey)
    // The short femur gives first when the chassis sinks, like a bird settling its weight.
    const femur = (spec.front ? -0.92 : -0.98) + (this.legLength[i]! - q.length()) * 2.2
    const ku = Math.cos(femur) * LEN.femur, kv = Math.sin(femur) * LEN.femur
    const d = clamp(Math.hypot(fu - ku, fv - kv), 0.3, LEN.tibia + LEN.tarsus - 1e-3)
    const lean = Math.acos(clamp((LEN.tibia ** 2 + d * d - LEN.tarsus ** 2) / (2 * LEN.tibia * d), -1, 1))
    const tibia = Math.atan2(fv - kv, fu - ku) - lean
    const au = ku + Math.cos(tibia) * LEN.tibia, av = kv + Math.sin(tibia) * LEN.tibia
    this.link(legBone(i, FEMUR), p, 0, 0, femur)
    this.link(legBone(i, TIBIA), p, ku, kv, tibia)
    this.link(legBone(i, TARSUS), p, au, av, Math.atan2(fv - av, fu - au))
    this.bones[legBone(i, FOOT)]!.makeRotationY(-0.2 * spec.side).setPosition(foot)
  }

  private boom(pose: Readonly<Pose>): void {
    const { bones, p, q, ex, ey, z, m, n } = this, body = bones[B.body]!
    // Work in the chassis frame so the tines hold still while the body sways beneath them.
    m.copy(body).invert()
    q.set(pose.jx, pose.jy, pose.jz).applyMatrix4(m).sub(SHOULDER)
    const yaw = Math.atan2(-q.z, q.x)
    this.hang(B.turret, SHOULDER, yaw, 0, 0)
    const turret = bones[B.turret]!
    ex.setFromMatrixColumn(turret, 0); ey.setFromMatrixColumn(turret, 1); z.setFromMatrixColumn(turret, 2)
    p.setFromMatrixPosition(turret)
    const ju = Math.hypot(q.x, q.z), jv = q.y
    let wu = ju - Math.cos(pose.neckPitch) * LEN.neck, wv = jv - Math.sin(pose.neckPitch) * LEN.neck
    const far = Math.hypot(wu, wv) || 1e-4, d = clamp(far, LEN.radius - LEN.humerus + 0.03, LEN.radius + LEN.humerus - 0.01)
    wu *= d / far; wv *= d / far
    const lift = Math.acos(clamp((LEN.humerus ** 2 + d * d - LEN.radius ** 2) / (2 * LEN.humerus * d), -1, 1))
    const humerus = Math.atan2(wv, wu) + lift
    const eu = Math.cos(humerus) * LEN.humerus, ev = Math.sin(humerus) * LEN.humerus
    this.link(B.humerus, p, 0, 0, humerus)
    this.link(B.radius, p, eu, ev, Math.atan2(wv - ev, wu - eu))
    this.link(B.neck, p, wu, wv, pose.neckPitch)
    // Head: yaw about the boom's upright, then pitch, then roll along the bill.
    this.e.set(pose.headRoll, pose.headYaw, pose.headPitch, 'YZX')
    n.makeRotationFromEuler(this.e)
    n.setPosition(wu + Math.cos(pose.neckPitch) * LEN.neck, wv + Math.sin(pose.neckPitch) * LEN.neck, 0)
    const head = bones[B.head]!.multiplyMatrices(turret, n)
    for (let k = 0; k < 2; k++) {
      const s = k ? -1 : 1
      n.makeRotationZ(s * pose.open).setPosition(LEN.head + pose.shear * s, 0.017 * s, 0)
      bones[B.tineA + k]!.multiplyMatrices(head, n)
    }
  }
}
