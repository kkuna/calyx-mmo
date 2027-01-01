import assert from 'node:assert/strict'
import test from 'node:test'
import { Group, Vector3 } from 'three'
import type { SeekerPose } from '../src/entities/Seeker'
import { SeekerAnimator } from '../src/entities/seeker/animator'
import { GAITS } from '../src/entities/seeker/motion/gaits'
import { B, createRig } from '../src/entities/seeker/skeleton'

const DEG = 180 / Math.PI
/** Ball of the foot when the sole is flat. */
const SOLE = 0.022

/** A few points of the body for a roll to rest on: [bone, x, y, z]. */
const OUTLINE = Float32Array.from([B.hips, 0, 0, 0.16, B.chest, 0, 0, 0.17, B.chest, 0.18, 0.1, 0.1, B.head, 0, 0.2, 0.05, B.shinL, 0, -0.1, -0.08, B.shinR, 0, -0.1, -0.08])

/** The bare skeleton, driven the way the game drives it. */
class Walker {
  readonly root = new Group()
  readonly bones = createRig().bones
  readonly animator = new SeekerAnimator(this.bones, OUTLINE)
  readonly pose: SeekerPose = { x: 0, y: 0, z: 0, yaw: 0, speed: 0, verticalSpeed: 0, grounded: true, roll: -1, groundY: 0, visibility: 1 }
  constructor(private readonly rate = 60) { this.root.add(this.bones[B.hips]!) }

  step(speed: number, turn = 0, slope = 0): number {
    const p = this.pose, dt = 1 / this.rate
    p.speed = speed
    p.yaw += turn * dt
    p.x -= Math.sin(p.yaw) * speed * dt
    p.z -= Math.cos(p.yaw) * speed * dt
    if (p.grounded) p.y = p.groundY = -p.z * slope
    this.root.position.set(p.x, p.y, p.z)
    this.root.rotation.y = p.yaw
    this.animator.update(p, dt, this.root)
    return this.animator.footfall
  }

  run(speed: number, seconds: number, each?: (footfall: number) => void, turn = 0, slope = 0): void {
    for (let i = 0; i < Math.round(seconds * this.rate); i++) {
      const footfall = this.step(speed, turn, slope)
      each?.(footfall)
    }
  }

  at(bone: number): Vector3 { return new Vector3().setFromMatrixPosition(this.bones[bone]!.matrixWorld) }

  /** Degrees a limb segment hangs ahead of vertical. */
  ahead(from: number, to: number): number {
    const d = this.at(to).sub(this.at(from)).applyAxisAngle(new Vector3(0, 1, 0), -this.pose.yaw)
    return Math.atan2(-d.z, -d.y) * DEG
  }
}

const FEET = [{ side: -1, toe: B.toeL, contact: 'footL' }, { side: 1, toe: B.toeR, contact: 'footR' }] as const

/** Furthest a loaded foot moves over the ground between two frames, in metres. */
function slip(walker: Walker, drive: (each: () => void) => void): number {
  let worst = 0
  const last = new Map<number, Vector3>()
  drive(() => {
    for (const foot of FEET) {
      const at = walker.at(foot.toe), before = last.get(foot.side)
      // Until the sole is flat the foot is still turning over its heel.
      if (walker.animator[foot.contact].lift > 1e-6 || at.y > SOLE + 0.004) { last.delete(foot.side); continue }
      if (before) worst = Math.max(worst, Math.hypot(at.x - before.x, at.z - before.z))
      last.set(foot.side, at)
    }
  })
  return worst
}

test('the measured gaits are complete loops with ordered speeds and forward swings', () => {
  for (const [i, gait] of GAITS.entries()) {
    for (const row of [...Object.values(gait.body), gait.stance, gait.pitch, gait.lift, gait.progress, gait.drift]) assert.ok(row.every(Number.isFinite))
    for (const row of Object.values(gait.body)) {
      const steps = row.map((v, k) => Math.abs(row[(k + 1) % row.length]! - v))
      assert.ok(steps.at(-1)! <= Math.max(...steps.slice(0, -1)) + 2, 'the loop closes without a jump')
    }
    assert.deepEqual([gait.progress[0], gait.progress.at(-1)], [0, 1000])
    assert.ok(gait.progress.every((v, k) => k === 0 || v >= gait.progress[k - 1]!))
    assert.equal(gait.pitch[0], gait.stance.at(-1))
    if (i > 0) assert.ok(gait.speed > GAITS[i - 1]!.speed && gait.seconds < GAITS[i - 1]!.seconds)
  }
})

test('planted feet hold their ground at every speed, through acceleration and turns', () => {
  for (const speed of [0.8, 1.5, 2.2, 3, 4.5, 4.8, 8]) {
    const walker = new Walker()
    walker.run(speed, 1)
    const moved = slip(walker, (each) => walker.run(speed, 1.5, each))
    assert.ok(moved < 0.004, `${speed} m/s slips ${(moved * 1000).toFixed(1)} mm in a frame`)
  }
  const walker = new Walker()
  walker.run(1.5, 1)
  const moved = slip(walker, (each) => {
    for (let speed = 1.5; speed < 8; speed += 38 / 60) { walker.step(speed); each() }
    walker.run(8, 0.5, each)
    walker.run(4.5, 1, each, 2.5)
    walker.run(4.5, 1, each, -2.5)
  })
  assert.ok(moved < 0.006, `slips ${(moved * 1000).toFixed(1)} mm in a frame while steering`)
})

test('footsteps alternate, land with the foot on the ground and keep a human cadence', () => {
  for (const [speed, slow, fast] of [[1.5, 1.7, 2.1], [4.5, 2.7, 3.2], [8, 3.7, 4.3]] as const) {
    const walker = new Walker(120)
    walker.run(speed, 1)
    let last = 0, count = 0
    walker.run(speed, 3, (footfall) => {
      if (footfall === 0) return
      assert.notEqual(footfall, last)
      last = footfall
      count++
      const foot = FEET[footfall < 0 ? 0 : 1]
      assert.equal(walker.animator[foot.contact].lift, 0)
      assert.ok(walker.at(foot.toe).y < SOLE + 0.1, 'heel first, ball close behind')
    })
    assert.ok(count / 3 > slow && count / 3 < fast, `${(count / 3).toFixed(2)} steps a second at ${speed} m/s`)
  }
})

test('a run has flight, a walk never does', () => {
  for (const [speed, expected] of [[1.5, false], [4.5, true], [8, true]] as const) {
    const walker = new Walker()
    walker.run(speed, 1)
    let flew = false
    walker.run(speed, 1, () => { flew ||= walker.animator.footL.lift > 0.02 && walker.animator.footR.lift > 0.02 })
    assert.equal(flew, expected, `${speed} m/s`)
  }
})

test('arms swing against the legs, and run with the elbows driving back', () => {
  for (const speed of [1.5, 4.5, 8]) {
    const walker = new Walker()
    walker.run(speed, 1)
    const arm: number[] = [], leg: number[] = [], other: number[] = []
    walker.run(speed, 2, () => {
      arm.push(walker.ahead(B.armL, B.foreL))
      other.push(walker.ahead(B.armR, B.foreR))
      leg.push(walker.ahead(B.thighL, B.shinL))
    })
    const mean = (a: number[]) => a.reduce((x, y) => x + y, 0) / a.length
    const together = (a: number[], b: number[]) => mean(a.map((v, i) => (v - mean(a)) * (b[i]! - mean(b))))
    assert.ok(together(arm, leg) < 0 && together(other, leg) > 0 && together(arm, other) < 0)
    if (speed > 4) {
      assert.ok(mean(arm) < -15 && mean(other) < -15, 'the upper arm works behind the vertical')
      assert.ok(Math.max(...leg) > 38, 'the knee drives forward')
    }
  }
})

test('starting, stopping and changing pace never snap a limb, and a stop ends in a settled stance', () => {
  const walker = new Walker()
  const turn = new Map<number, { x: number; y: number; z: number; w: number }>()
  let worst = 0
  const watch = (): void => {
    for (let b = 0; b <= B.toeR; b++) {
      const q = walker.bones[b]!.quaternion, before = turn.get(b)
      if (before) worst = Math.max(worst, 2 * Math.acos(Math.min(1, Math.abs(q.x * before.x + q.y * before.y + q.z * before.z + q.w * before.w))) * DEG)
      turn.set(b, { x: q.x, y: q.y, z: q.z, w: q.w })
    }
  }
  walker.run(0, 0.5, watch)
  let speed = 0
  for (const target of [4.5, 0, 1.5, 4.5, 8, 1.5, 8, 0]) {
    while (speed !== target) {
      speed = target > speed ? Math.min(target, speed + 38 / 60) : Math.max(target, speed - 44 / 60)
      walker.step(speed)
      watch()
    }
    walker.run(speed, 0.9, watch)
  }
  assert.ok(worst < 40, `${worst.toFixed(0)} degrees in one frame`)
  walker.run(0, 1)
  const { footL, footR } = walker.animator
  assert.ok(footL.lift < 1e-6 && footR.lift < 1e-6)
  assert.ok(footL.x < -0.09 && footR.x > 0.06 && Math.abs(footL.z) < 0.2 && Math.abs(footR.z) < 0.2, 'feet under the body')
  assert.ok(Math.abs(walker.at(B.toeL).y - SOLE) < 0.004 && Math.abs(walker.at(B.toeR).y - SOLE) < 0.004)
})

test('feet follow rising, falling and sideways ground', () => {
  for (const slope of [-0.35, -0.15, 0.15, 0.35]) for (const speed of [1.5, 4.5]) {
    const walker = new Walker()
    walker.run(speed, 2, undefined, 0, slope)
    let worst = 0
    walker.run(speed, 1, () => {
      for (const foot of FEET) {
        if (walker.animator[foot.contact].lift > 1e-6) continue
        const at = walker.at(foot.toe)
        // Ball of a flat foot, measured square to the slope.
        worst = Math.max(worst, -((at.y + at.z * slope) / Math.hypot(1, slope) - SOLE))
      }
    }, 0, slope)
    assert.ok(worst < 0.02, `${speed} m/s on ${slope}: sinks ${(worst * 1000).toFixed(0)} mm`)
  }
})

test('the stride does not depend on the frame rate', () => {
  const steps = [30, 60, 144].map((rate) => {
    const walker = new Walker(rate)
    let count = 0
    walker.run(4.5, 4, (footfall) => { if (footfall !== 0) count++ })
    return count
  })
  assert.ok(Math.max(...steps) - Math.min(...steps) <= 1, steps.join(', '))
})

test('jumps, rolls and teleports stay quiet and finite', () => {
  const walker = new Walker()
  const sound = (): void => assert.ok(walker.bones.every((bone) => Number.isFinite(bone.quaternion.x + bone.quaternion.w + bone.position.y)))
  walker.run(4.5, 1, sound)
  walker.pose.grounded = false
  for (let i = 0; i < 40; i++) {
    const t = (i + 1) / 40
    walker.pose.y = 5.2 * t * (1 - t)
    walker.pose.verticalSpeed = 7.8 * (1 - 2 * t)
    assert.equal(walker.step(4.5), 0)
    sound()
  }
  walker.pose.grounded = true
  walker.pose.verticalSpeed = 0
  walker.run(4.5, 0.8, sound)
  for (let i = 0; i < 36; i++) {
    walker.pose.roll = (i + 1) / 36
    assert.equal(walker.step(10), 0)
    sound()
  }
  walker.pose.roll = -1
  walker.run(4.5, 0.8, sound)
  walker.pose.x += 80
  assert.equal(walker.step(4.5), 0)
  sound()
  assert.ok(Math.abs(walker.at(B.footL).x - walker.pose.x) < 1)
})
