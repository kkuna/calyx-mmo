import assert from 'node:assert/strict'
import test from 'node:test'
import { Group, Quaternion, Vector3, type Bone } from 'three'
import type { SeekerPose } from '../src/entities/Seeker'
import { SeekerAnimator } from '../src/entities/seeker/animator'
import { B, createRig } from '../src/entities/seeker/skeleton'

const DEG = 180 / Math.PI
const wrap = (a: number): number => a - 2 * Math.PI * Math.round(a / (2 * Math.PI))
const LIMBS = [B.spine, B.chest, B.neck, B.head, B.armL, B.foreL, B.armR, B.foreR, B.thighL, B.shinL, B.footL, B.thighR, B.shinR, B.footR]
const OUTLINE = Float32Array.from([B.hips, 0, 0, 0.16, B.chest, 0, 0, 0.17, B.head, 0, 0.2, 0.05])

/** Keys as the movement model answers them: [sideways, forward, seconds, aim?]. */
type Held = readonly [right: number, forward: number, seconds: number]
const pressed = (times: number, hold: number): Held[] => [[0, 0, 0.3], [1, 0, 0.7], ...Array.from({ length: times }, (_, i): Held => [i % 2 ? 1 : -1, 0, hold]), [0, 0, 0.8]]
const SLOW = pressed(6, 0.7), FAST = pressed(10, 0.25), FRANTIC = pressed(16, 0.12)

interface Frame {
  /** Seconds. */ t: number
  /** Heading shown by the hips, and the heading the simulation asked for. */ heading: number, asked: number
  lag: number
  /** Widest turn of any limb since the last frame, degrees. */ limb: number
  /** Fastest foot over the ground, m/s, and the worst slide of a planted one, metres. */ foot: number, slip: number
  /** Distance between the two shins, metres. */ shins: number
  footfall: number
  /** Chest turned against the hips, and upper arm ahead of the trunk, degrees. */ twist: number, arm: number
  speed: number
}

/** Runs the bare skeleton through held keys with the speeds, braking and facing of the movement model. */
function play(keys: readonly Held[], { rate = 60, pace = 4.5, aim }: { rate?: number, pace?: number, aim?: number } = {}): Frame[] {
  const root = new Group(), { bones } = createRig(), animator = new SeekerAnimator(bones, OUTLINE), out: Frame[] = []
  root.add(bones[B.hips]!)
  const pose: SeekerPose = { x: 0, y: 0, z: 0, yaw: aim ?? 0, speed: 0, verticalSpeed: 0, grounded: true, roll: -1, groundY: 0, visibility: 1 }
  const dt = 1 / rate, at = (bone: number): Vector3 => new Vector3().setFromMatrixPosition(bones[bone]!.matrixWorld)
  const facing = (bone: Bone): number => Math.atan2(bone.matrixWorld.elements[8]!, bone.matrixWorld.elements[10]!)
  let vx = 0, vz = 0, t = 0, turns: Quaternion[] | undefined, feet: { ball: Vector3, down: boolean }[] | undefined
  for (const [right, forward, seconds] of keys) {
    for (let i = 0; i < Math.round(seconds * rate); i++) {
      const dx = right * pace - vx, dz = -forward * pace - vz, gap = Math.hypot(dx, dz), step = Math.min(gap, (right || forward ? 38 : 44) * dt)
      if (gap > 0) { vx += (dx / gap) * step; vz += (dz / gap) * step }
      pose.speed = Math.hypot(vx, vz); pose.x += vx * dt; pose.z += vz * dt; t += dt
      if (aim === undefined && pose.speed > 0.2) pose.yaw = wrap(pose.yaw + wrap(Math.atan2(-vx, -vz) - pose.yaw) * (1 - Math.exp(-14 * dt)))
      root.position.set(pose.x, 0, pose.z); root.rotation.y = pose.yaw
      animator.update(pose, dt, root)
      assert.ok(Math.abs(wrap(root.rotation.y - pose.yaw)) < 1e-9 && root.position.x === pose.x, 'the root stays where the simulation put it')

      const now = LIMBS.map((b) => bones[b]!.quaternion.clone())
      const planted = [[B.toeL, animator.footL], [B.toeR, animator.footR]].map(([toe, state]) => {
        const ball = at(toe as number)
        // Until the sole is flat the foot is still turning over its heel.
        return { ball, down: (state as { lift: number }).lift < 1e-5 && ball.y < 0.026 }
      })
      const before = feet ?? planted, moved = planted.map((foot, k) => Math.hypot(foot.ball.x - before[k]!.ball.x, foot.ball.z - before[k]!.ball.z))
      const heading = facing(bones[B.hips]!), arm = at(B.foreL).sub(at(B.armL)).applyAxisAngle(new Vector3(0, 1, 0), -facing(bones[B.chest]!))
      out.push({
        t, heading, asked: pose.yaw, lag: animator.lag, speed: pose.speed, footfall: animator.footfall,
        limb: turns ? Math.max(...now.map((q, k) => q.angleTo(turns![k]!) * DEG)) : 0,
        foot: Math.max(...moved) * rate,
        slip: Math.max(...moved.map((d, k) => planted[k]!.down && before[k]!.down ? d : 0)),
        shins: apart(at(B.shinL), at(B.footL), at(B.shinR), at(B.footR)),
        twist: wrap(facing(bones[B.chest]!) - heading) * DEG,
        arm: Math.atan2(-arm.z, -arm.y) * DEG,
      })
      turns = now; feet = planted
    }
  }
  return out
}

/** Closest the two segments come, sampled along the first. */
function apart(a: Vector3, b: Vector3, c: Vector3, d: Vector3): number {
  const line = d.clone().sub(c), size = line.lengthSq()
  let near = Infinity
  for (let i = 0; i <= 8; i++) {
    const p = a.clone().lerp(b, i / 8), k = Math.min(1, Math.max(0, p.clone().sub(c).dot(line) / size))
    near = Math.min(near, p.distanceTo(c.clone().addScaledVector(line, k)))
  }
  return near
}

const most = (frames: readonly Frame[], of: (f: Frame) => number): number => Math.max(...frames.map(of))
const SCENES = [['slow', SLOW], ['fast', FAST], ['frantic', FRANTIC]] as const

test('running left and right never snaps a limb, folds the legs or skates', () => {
  for (const [name, keys] of SCENES) {
    const frames = play(keys).slice(10), limb = most(frames, (f) => f.limb), foot = most(frames, (f) => f.foot), slip = most(frames, (f) => f.slip), shins = -most(frames, (f) => -f.shins)
    assert.ok(limb < 42, `${name}: a limb turns ${limb.toFixed(0)}° in a frame`)
    assert.ok(foot < 20, `${name}: a foot flies at ${foot.toFixed(0)} m/s`)
    assert.ok(slip < 0.004, `${name}: a planted foot slides ${(slip * 1000).toFixed(1)} mm in a frame`)
    assert.ok(shins > 0.06, `${name}: shins pass ${(shins * 100).toFixed(1)} cm apart`)
  }
})

test('the body comes round with some weight, then faces exactly where it was told', () => {
  for (const [name, keys] of SCENES) {
    const frames = play(keys)
    let fastest = 0
    for (let i = 6; i < frames.length; i++) fastest = Math.max(fastest, Math.abs(wrap(frames[i]!.heading - frames[i - 1]!.heading)) * 60 * DEG)
    assert.ok(fastest < 1500, `${name}: the hips spin at ${fastest.toFixed(0)}°/s`)
    assert.ok(Math.abs(frames.at(-1)!.lag) < 0.01, `${name}: settles ${(frames.at(-1)!.lag * DEG).toFixed(1)}° off`)
  }
  // Held for most of a second, each new direction is reached well before the next.
  for (const f of play(SLOW)) if (f.t > 1.1 && f.t < 5 && (f.t - 1) % 0.7 > 0.5) assert.ok(Math.abs(f.lag) < 0.12, `still ${(f.lag * DEG).toFixed(0)}° behind at ${f.t.toFixed(2)} s`)
})

test('feet go on taking turns through a reversal', () => {
  for (const [name, keys] of [['slow', SLOW], ['fast', FAST]] as const) {
    const steps = play(keys).filter((f) => f.footfall !== 0)
    assert.ok(steps.length >= 12, `${name}: only ${steps.length} footsteps`)
    for (let i = 1; i < steps.length; i++) assert.notEqual(steps[i]!.footfall, steps[i - 1]!.footfall, `${name}: the same foot lands twice at ${steps[i]!.t.toFixed(2)} s`)
  }
})

test('a reversal looks the same at any frame rate', () => {
  for (const rate of [30, 120, 144]) for (const [name, keys] of SCENES) {
    const frames = play(keys, { rate }).slice(rate / 6), limb = most(frames, (f) => f.limb) * rate, shins = -most(frames, (f) => -f.shins)
    assert.ok(limb < 3000, `${name} at ${rate} Hz: a limb turns at ${limb.toFixed(0)}°/s`)
    assert.ok(shins > 0.05, `${name} at ${rate} Hz: shins pass ${(shins * 100).toFixed(1)} cm apart`)
  }
})

test('stepping side to side while aiming keeps the body on its aim', () => {
  for (const [name, keys] of SCENES) {
    const frames = play(keys, { aim: 0 }), off = most(frames, (f) => Math.abs(f.lag)) * DEG, limb = most(frames.slice(10), (f) => f.limb)
    assert.ok(off < 1, `${name}: the body strays ${off.toFixed(0)}° from its aim`)
    assert.ok(limb < 42, `${name}: a limb turns ${limb.toFixed(0)}° in a frame`)
  }
})

test('the upper body works in a run: shoulders turn against the hips and the arms swing wide', () => {
  for (const [pace, turn, swing] of [[2.8, 16, 42], [4.5, 16, 55], [8, 14, 52]] as const) {
    const frames = play([[0, 1, 3]], { pace }).filter((f) => f.t > 1.5)
    const twist = most(frames, (f) => f.twist) + most(frames, (f) => -f.twist), arm = most(frames, (f) => f.arm) + most(frames, (f) => -f.arm)
    assert.ok(twist > turn, `${pace} m/s: the chest only turns ${twist.toFixed(0)}° against the hips`)
    assert.ok(arm > swing, `${pace} m/s: the arms only swing ${arm.toFixed(0)}°`)
  }
})
