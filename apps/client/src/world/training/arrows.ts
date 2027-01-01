import * as THREE from 'three'
import type { CombatPoint } from '@calyx/shared'
import { Sculptor } from '../kit'

/** Shafts in flight, and the ones still standing where they struck. One instanced draw. */

const SIZE = 18, LENGTH = 0.74
const STAY = 7

interface Shaft {
  from: THREE.Vector3
  to: THREE.Vector3
  bow: number
  flight: number
  age: number
  /** 0 free, 1 flying, 2 standing. */
  state: 0 | 1 | 2
  lodge: Lodge
  /** Where the point rests: in world space, or in the trunk's own frame. */
  rest: THREE.Matrix4
}
/** What happens at the end of a flight. */
export type Lodge = 'vanish' | 'ground' | 'trunk'

export class Arrows {
  readonly mesh: THREE.InstancedMesh
  private readonly shafts: Shaft[] = Array.from({ length: SIZE }, () => ({
    from: new THREE.Vector3(), to: new THREE.Vector3(), bow: 0, flight: 0, age: 0, state: 0, lodge: 'vanish', rest: new THREE.Matrix4(),
  }))
  private next = 0
  private live = 0
  private readonly p = new THREE.Vector3()
  private readonly d = new THREE.Vector3()
  private readonly q = new THREE.Quaternion()
  private readonly m = new THREE.Matrix4()
  private readonly one = new THREE.Vector3(1, 1, 1)

  constructor() {
    const s = new Sculptor()
    // Points along +Z with its tip at the origin.
    s.color(new THREE.Color(0xb08d5f)); s.tube([[0, 0, -LENGTH], [0, 0, -0.05]], 0.0066, 6)
    s.color(new THREE.Color(0xcfe7e4)); for (const [x, y] of [[0.021, 0], [-0.021, 0], [0, 0.021], [0, -0.021]] as const) s.tri([0, 0, 0.012], [x, y, -0.062], [0, 0, -0.085])
    s.color(new THREE.Color(0xa87c43)); s.tube([[0, 0, -0.1], [0, 0, -0.06]], 0.0095, 6)
    for (let k = 0; k < 3; k++) {
      s.matrix.makeRotationZ(k / 3 * Math.PI * 2)
      s.color(new THREE.Color(k ? 0x9c3022 : 0xefe5cb))
      s.quad([0, 0.005, -0.54], [0, 0.034, -0.58], [0, 0.038, -0.7], [0, 0.005, -0.69])
    }
    this.mesh = new THREE.InstancedMesh(s.build(), new THREE.MeshStandardMaterial({ vertexColors: true, roughness: 0.72, side: THREE.DoubleSide }), SIZE)
    this.mesh.name = 'practice-arrows'
    this.mesh.frustumCulled = false
    this.mesh.instanceMatrix.setUsage(THREE.DynamicDrawUsage)
    this.clear()
  }

  loose(from: CombatPoint, to: CombatPoint, flight: number, bow: number, lodge: Lodge): void {
    const shaft = this.shafts[this.next]!
    this.next = (this.next + 1) % SIZE
    if (!shaft.state) this.live++
    shaft.from.set(from.x, from.y, from.z); shaft.to.set(to.x, to.y, to.z)
    shaft.bow = bow; shaft.flight = Math.max(0.03, flight); shaft.age = 0; shaft.state = 1; shaft.lodge = lodge
  }

  /** `trunk` is the boss's world matrix, so lodged arrows rock with the machine. */
  update(dt: number, trunk: THREE.Matrix4): void {
    this.mesh.visible = this.live > 0
    if (!this.live) return
    const { p, d, q, m, one } = this
    for (let i = 0; i < SIZE; i++) {
      const a = this.shafts[i]!
      if (!a.state) continue
      a.age += dt
      if (a.state === 1) {
        const t = Math.min(1, a.age / a.flight)
        p.lerpVectors(a.from, a.to, t); p.y += a.bow * 4 * t * (1 - t)
        d.subVectors(a.to, a.from); d.y += a.bow * 4 * (1 - 2 * t)
        // Leave the bow already clear of the archer.
        const far = d.length()
        d.divideScalar(far || 1)
        m.compose(p, q.setFromUnitVectors(FORWARD, d), one)
        if (t >= 1) {
          if (a.lodge === 'vanish') { this.free(i); continue }
          // Straw swallows a hand's width of shaft; turf takes a little less.
          m.setPosition(p.addScaledVector(d, a.lodge === 'trunk' ? 0.13 : 0.09))
          a.rest.copy(m)
          if (a.lodge === 'trunk') a.rest.premultiply(INVERSE.copy(trunk).invert())
          a.state = 2; a.age = 0
        } else if (far * t < 0.7) m.scale(NONE)
      } else {
        if (a.age > STAY) { this.free(i); continue }
        // It hums as it stops, then works loose at the end.
        const hum = Math.exp(-a.age * 7) * Math.sin(a.age * 95) * 0.07, out = Math.max(0, a.age - STAY + 0.35) / 0.35
        m.makeRotationX(hum + out * 0.5).setPosition(0, 0, -out * 0.12)
        m.premultiply(a.rest)
        if (a.lodge === 'trunk') m.premultiply(trunk)
        if (out > 0) m.scale(p.setScalar(1 - out))
      }
      this.mesh.setMatrixAt(i, m)
    }
    this.mesh.instanceMatrix.needsUpdate = true
  }
  private free(i: number): void { this.shafts[i]!.state = 0; this.live--; this.mesh.setMatrixAt(i, this.m.makeScale(0, 0, 0)) }
  clear(): void {
    this.shafts.forEach((a, i) => { a.state = 0; this.mesh.setMatrixAt(i, this.m.makeScale(0, 0, 0)) })
    this.live = 0
    this.mesh.instanceMatrix.needsUpdate = true
    this.mesh.visible = false
  }
  dispose(): void { this.mesh.removeFromParent(); this.mesh.geometry.dispose(); (this.mesh.material as THREE.Material).dispose(); this.mesh.dispose() }
}
const FORWARD = new THREE.Vector3(0, 0, 1), NONE = new THREE.Vector3(0, 0, 0), INVERSE = new THREE.Matrix4()
