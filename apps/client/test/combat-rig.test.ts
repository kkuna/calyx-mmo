import assert from 'node:assert/strict'
import test from 'node:test'
import { Group, PerspectiveCamera, Scene, Vector3, type Object3D } from 'three'
import type { CombatPose, Peer } from '@calyx/shared'
import { createGuests } from '../src/entities/Guests'
import { createSeeker, type SeekerPose } from '../src/entities/Seeker'
import { SeekerAnimator } from '../src/entities/seeker/animator'
import { CombatRig } from '../src/entities/seeker/combat/rig'
import { ARROW_LENGTH, B, BOW_RISER, NOCK_Y, SHIELD_BAR, bindPosition, bowPoint, createRig } from '../src/entities/seeker/skeleton'

const DEG = 180 / Math.PI
/** A few points of the body for a roll to rest on: [bone, x, y, z]. */
const OUTLINE = Float32Array.from([B.hips, 0, 0, 0.16, B.chest, 0, 0, 0.17, B.chest, 0.18, 0.1, 0.1, B.head, 0, 0.2, 0.05, B.shinL, 0, -0.1, -0.08, B.shinR, 0, -0.1, -0.08])
const IDLE: CombatPose = { weapon: 'spear', action: 'idle', progress: 0, durationMs: 0, draw: 0, aiming: false, equipped: true, yaw: 0, pitch: 0 }

type Order = Partial<CombatPose> & { ms?: number; speed?: number; roll?: boolean; put?: boolean }

/** The bare skeleton in the order Seeker.ts runs it, fed combat states at the wire's 20 Hz. */
class Fighter {
  readonly root = new Group()
  readonly bones = createRig().bones
  readonly animator = new SeekerAnimator(this.bones, OUTLINE)
  readonly rig = new CombatRig(this.bones)
  readonly pose: SeekerPose = { x: 0, y: 0, z: 0, yaw: 0, speed: 0, verticalSpeed: 0, grounded: true, roll: -1, groundY: 0, visibility: 1 }
  constructor(private readonly armed = true) { this.root.add(this.bones[B.hips]!) }

  /** Acts for `seconds`. `ms` is how long the action itself lasts; `put` has the weapon put away. */
  act({ ms = 0, speed = 0, roll = false, put = false, ...state }: Order, seconds: number, each?: (t: number) => void): this {
    const frames = Math.round(seconds * 60), { pose } = this
    for (let i = 0; i < frames; i++) {
      const wire = Math.floor((i / 60) * 20) * 50, progress = ms ? Math.min(1, wire / ms) : 0
      pose.speed = speed
      pose.x -= (Math.sin(pose.yaw) * speed) / 60
      pose.z -= (Math.cos(pose.yaw) * speed) / 60
      pose.roll = roll ? (i + 1) / frames : -1
      if (put) delete pose.combat
      else pose.combat = { ...IDLE, progress, durationMs: ms, draw: state.action === 'draw' ? progress : 0, ...state }
      this.frame()
      each?.((i + 1) / 60)
    }
    return this
  }

  frame(dt = 1 / 60): void {
    const pose = this.armed ? this.rig.before(this.pose, dt) : this.pose
    this.root.position.set(pose.x, pose.y, pose.z)
    this.root.rotation.y = pose.yaw
    this.animator.update(pose, dt, this.root)
    if (!this.armed) return
    if (this.animator.teleported) this.rig.reset()
    this.rig.update(pose, this.animator, dt)
  }

  /** World position of a point modelled at `p` in the bind pose and carried by `bone`. */
  at(bone: number, p: readonly number[] = bindPosition(bone)): Vector3 {
    const from = bindPosition(bone)
    return new Vector3(p[0]! - from[0], p[1]! - from[1], p[2]! - from[2]).applyMatrix4(this.bones[bone]!.matrixWorld)
  }
  fist(side: 1 | -1): Vector3 { return new Vector3(side * -0.0375, -0.084, -0.004).applyMatrix4(this.bones[side > 0 ? B.handR : B.handL]!.matrixWorld) }
  hook(): Vector3 { return new Vector3(-0.021, -0.106, -0.006).applyMatrix4(this.bones[B.handR]!.matrixWorld) }
  /** Unit direction of the stowed weapons' long axis as `bone` turns it. */
  long(bone: number): Vector3 {
    const a = bowPoint(0, 0), b = bowPoint(0, 1)
    return new Vector3(b[0] - a[0], b[1] - a[1], b[2] - a[2]).transformDirection(this.bones[bone]!.matrixWorld)
  }
  /** How far `bone` is from where the pack carries it. */
  offPack(bone: number): number { return this.at(bone).distanceTo(this.at(B.pack, bindPosition(bone))) }
}

/** Distance from `p` to the line through `on` along `way`. */
const fromLine = (p: Vector3, on: Vector3, way: Vector3) => p.clone().sub(on).cross(way).length()
const spearGap = (f: Fighter) => fromLine(f.fist(1), f.at(B.spear), f.long(B.spear))
const gripGap = (f: Fighter) => f.fist(-1).distanceTo(f.at(B.bow, bowPoint(BOW_RISER + 0.012, 0.004)))
const barGap = (f: Fighter) => f.fist(-1).distanceTo(f.at(B.bar, bowPoint(...SHIELD_BAR)))
const shot: Order = { weapon: 'bow', action: 'draw', ms: 650, aiming: true }
const blow = (action: CombatPose['action'], ms: number): Order => ({ action, ms })

test('with nothing in hand the body moves exactly as it does without the rig', () => {
  const bare = new Fighter(false), both = new Fighter()
  // One of them has been armed and has put it all away again.
  bare.act({ put: true }, 4)
  both.act({ put: true }, 0.5).act({}, 1).act({ put: true }, 2.5)
  const same = (when: string) => both.bones.forEach((bone, i) => {
    assert.ok(bone.position.distanceTo(bare.bones[i]!.position) < 1e-6, `${when}: bone ${i} stands elsewhere`)
    assert.ok(bone.quaternion.angleTo(bare.bones[i]!.quaternion) < 1e-5, `${when}: bone ${i} is turned`)
  })
  same('standing')
  for (const order of [{ put: true, speed: 4.5 }, { put: true, speed: 7, roll: true }, { put: true }]) {
    bare.act(order, 0.6)
    both.act(order, 0.6)
    same(JSON.stringify(order))
  }
})

test('carried weapons follow the braking step through repeated A/D reversals', () => {
  for (const weapon of ['bow', 'spear'] as const) {
    const f = new Fighter()
    const heading = (bone: number) => {
      const m = f.bones[bone]!.matrixWorld.elements
      return Math.atan2(m[8]!, m[10]!)
    }
    let vx = 0, twist = 0, lag = 0
    for (let i = 0; i < 260; i++) {
      const target = Math.floor(i / 23) % 2 ? -4.5 : 4.5
      vx += Math.max(-38 / 60, Math.min(38 / 60, target - vx))
      f.pose.speed = Math.abs(vx)
      f.pose.x += vx / 60
      if (f.pose.speed > 0.2) {
        const delta = Math.atan2(-vx, 0) - f.pose.yaw
        f.pose.yaw += Math.atan2(Math.sin(delta), Math.cos(delta)) * (1 - Math.exp(-14 / 60))
      }
      f.pose.combat = { ...IDLE, weapon, yaw: f.pose.yaw }
      f.frame()
      const diff = heading(B.chest) - heading(B.hips)
      if (i > 30) {
        twist = Math.max(twist, Math.abs(Math.atan2(Math.sin(diff), Math.cos(diff))) * DEG)
        lag = Math.max(lag, Math.abs(f.animator.lag) * DEG)
      }
    }
    assert.ok(lag > 45, 'the test must include a reversal where the hips trail the requested facing')
    assert.ok(twist < 55, `${weapon} pulled the chest ${twist.toFixed(1)}° away from the hips`)
  }
})

test('fists stay on the grips through every blow, skill, run and change of aim', () => {
  const f = new Fighter().act({}, 1)
  const spear = (order: Order, seconds: number) => f.act(order, seconds, () => {
    assert.ok(spearGap(f) < 0.012, `${order.action ?? 'idle'}: spear ${spearGap(f)} from the fist`)
    assert.ok(barGap(f) < 0.012, `${order.action ?? 'idle'}: bar ${barGap(f)} from the fist`)
  })
  for (const [action, ms] of [['thrust1', 350], ['thrust2', 350], ['thrust3', 500], ['lunge', 450], ['taunt', 400], ['slam', 550], ['dome', 450], ['hurt', 200]] as const) {
    spear(blow(action, ms), ms / 1000)
    spear({}, 0.3)
  }
  spear({ action: 'guard', aiming: true, pitch: -0.5 }, 0.5)
  spear({ speed: 7 }, 1)

  f.act({ weapon: 'bow', action: 'swap', ms: 500 }, 0.5).act({ weapon: 'bow' }, 0.6)
  for (const [yaw, pitch] of [[0, 0], [0.5, 0.6], [-0.5, -0.6], [1.2, 0]] as const) {
    f.act({ ...shot, yaw, pitch }, 1.3, () => assert.ok(gripGap(f) < 0.012, `bow ${gripGap(f)} from the fist`))
    assert.ok(f.hook().distanceTo(f.at(B.nock)) < 0.02, `string ${f.hook().distanceTo(f.at(B.nock))} from the fingers at ${yaw}, ${pitch}`)
    // The arrow flies where the shot is aimed.
    const way = f.long(B.arrow).negate(), want = new Vector3(-Math.sin(yaw) * Math.cos(pitch), Math.sin(pitch), -Math.cos(yaw) * Math.cos(pitch))
    assert.ok(way.angleTo(want) * DEG < 4, `arrow ${way.angleTo(want) * DEG}° off at ${yaw}, ${pitch}`)
    assert.ok(f.at(B.nock).distanceTo(f.at(B.head)) < 0.2, 'string does not reach the face')
  }
})

test('a change of weapon goes by way of the pack, with nothing left in the air', () => {
  const f = new Fighter().act({}, 1)
  const check = (t: number) => {
    const spear = f.offPack(B.spear), bow = f.offPack(B.bow), shield = f.offPack(B.shield)
    assert.ok(spear < 0.04 || spearGap(f) < 0.03, `spear floats at ${t}`)
    // Behind the back the left hand lets go a few centimetres short of the rest.
    assert.ok(bow < 0.03 || fromLine(f.fist(-1), f.at(B.bow, bowPoint(0.15, 0)), f.long(B.bow)) < 0.07, `bow floats at ${t}`)
    assert.ok(shield < 0.05 || f.at(B.shield).distanceTo(f.at(B.foreL)) < 0.42, `shield floats at ${t}`)
    assert.ok(Math.min(spear, bow) < 0.01, `both weapons are out at ${t}`)
  }
  for (const weapon of ['bow', 'spear', 'bow'] as const) {
    f.act({ weapon, action: 'swap', ms: 500 }, 0.5, check).act({ weapon }, 0.4, check)
    assert.ok(f.offPack(weapon === 'bow' ? B.bow : B.spear) > 0.2, `${weapon} never left the pack`)
  }
  f.act({ put: true }, 1.2)
  for (const bone of [B.bow, B.spear, B.shield, B.arrow]) assert.ok(f.offPack(bone) < 1e-6)
})

test('the bowstring never stretches', () => {
  const f = new Fighter().act({ weapon: 'bow' }, 1)
  const lengths: number[] = []
  f.act(shot, 1, () => lengths.push(
    f.at(B.bowUp, bowPoint(0.001, 0.592)).distanceTo(f.at(B.nock)) + f.at(B.bowLow, bowPoint(0.001, -0.592)).distanceTo(f.at(B.nock)),
  ))
  assert.ok(Math.max(...lengths) - Math.min(...lengths) < 0.012, `${Math.min(...lengths)} to ${Math.max(...lengths)}`)
  assert.ok(f.at(B.nock).distanceTo(f.at(B.bow, bowPoint(0, NOCK_Y))) > 0.44, 'not drawn')
  assert.ok(ARROW_LENGTH > 0.6)
})

test('each of the three blows drives further than it winds up, and finishes back in the ready stance', () => {
  const f = new Fighter().act({}, 1.5)
  const ahead = () => f.pose.z - f.fist(1).z, rest = ahead(), at = f.fist(1)
  const reach: number[] = []
  for (const [action, ms, seconds] of [['thrust1', 350, 0.3], ['thrust2', 350, 0.3], ['thrust3', 500, 0.5]] as const) {
    let least = Infinity, most = -Infinity
    f.act(blow(action, ms), seconds, () => { least = Math.min(least, ahead()); most = Math.max(most, ahead()) })
    // A chained blow draws back from full reach, so only the swing itself can be compared.
    assert.ok(most - least > 0.6 && most > rest + 0.6, `${action} goes from ${least} to ${most}, from rest at ${rest}`)
    reach.push(most)
  }
  assert.ok(reach[2]! > reach[0]!, 'the last blow should carry furthest')
  f.act({}, 0.08)
  assert.ok(ahead() > rest + 0.15, 'the follow-through was cut short')
  f.act({}, 1.4)
  assert.ok(f.fist(1).distanceTo(at) < 0.03, `still ${f.fist(1).distanceTo(at)} from ready`)
})

test('hands and weapons move without snapping', () => {
  const f = new Fighter().act({}, 1)
  const fastest = new Map<string, [speed: number, during: string]>()
  let last: Vector3[] | undefined
  const watch = (during: string) => () => {
    const now = [f.fist(1), f.fist(-1), f.at(B.foreR), f.at(B.foreL), f.at(B.head), f.at(B.hips)]
    if (last) now.forEach((p, i) => {
      const name = ['right hand', 'left hand', 'right elbow', 'left elbow', 'head', 'hips'][i]!, speed = p.distanceTo(last![i]!) * 60
      if (speed > (fastest.get(name)?.[0] ?? 0)) fastest.set(name, [speed, during])
    })
    last = now
  }
  const run = (order: Order, seconds: number) => f.act(order, seconds, watch(`${order.weapon ?? 'spear'} ${order.action ?? 'idle'}`))
  run(blow('thrust1', 350), 0.3); run(blow('thrust2', 350), 0.3); run(blow('thrust3', 500), 0.5); run({}, 0.1)
  run(blow('slam', 550), 0.55); run(blow('hurt', 200), 0.2); run({ action: 'guard', aiming: true }, 0.4); run({}, 0.3)
  run({ weapon: 'bow', action: 'swap', ms: 500 }, 0.5); run({ weapon: 'bow' }, 0.2)
  run(shot, 0.8); run({ weapon: 'bow', action: 'loose', ms: 250 }, 0.25); run({ weapon: 'bow' }, 0.3)
  run(shot, 0.4); run({ weapon: 'bow' }, 0.4); run({ weapon: 'bow', action: 'volley', ms: 400 }, 0.4); run({ weapon: 'bow' }, 1)
  run({ action: 'swap', ms: 500 }, 0.5); run({}, 0.3); run({ put: true }, 1)
  // The simulation gives a blow about 80 ms from drawn back to landed, which sets the pace of the striking arm, and a
  // slam or the last blow of three throws the whole trunk in with it.
  const most: Record<string, number> = { 'right hand': 28, 'right elbow': 34, 'left hand': 12, 'left elbow': 12, head: 9.5, hips: 6.5 }
  for (const [name, [speed, during]] of fastest) assert.ok(speed < most[name]!, `${name} at ${speed.toFixed(1)} m/s during ${during}`)
})

test('letting go of the string does not throw the bow', () => {
  const f = new Fighter().act({ weapon: 'bow' }, 1).act(shot, 1)
  const held = f.fist(-1)
  let last = held
  f.act({ weapon: 'bow', action: 'loose', ms: 250 }, 0.25, () => {
    const now = f.fist(-1)
    assert.ok(now.distanceTo(last) * 60 < 2.5, `bow hand jerks at ${now.distanceTo(last) * 60} m/s`)
    assert.ok(now.y < held.y + 0.03, 'bow is thrown upward')
    last = now
  })
})

test('feet hold their ground in a stance while the aim moves', () => {
  const f = new Fighter().act({ weapon: 'bow' }, 1.5)
  const left = f.at(B.footL), right = f.at(B.footR)
  for (let i = 0; i < 60; i++) f.act({ ...shot, yaw: 0.5 * Math.sin(i / 10), pitch: 0.4 * Math.sin(i / 7) }, 1 / 60)
  assert.ok(f.at(B.footL).distanceTo(left) < 0.012, `left slid ${f.at(B.footL).distanceTo(left)}`)
  assert.ok(f.at(B.footR).distanceTo(right) < 0.012, `right slid ${f.at(B.footR).distanceTo(right)}`)
  for (const y of [left.y, right.y]) assert.ok(Math.abs(y - 0.08) < 0.03, `ankle at ${y}`)
})

test('rolls, falls, warps and bad values leave a sound skeleton with the weapon still held', () => {
  const sound = (f: Fighter, when: string) => f.bones.forEach((bone, i) => {
    assert.ok([...bone.position.toArray(), ...bone.quaternion.toArray()].every(Number.isFinite), `${when}: bone ${i}`)
    assert.ok(Math.abs(bone.quaternion.length() - 1) < 1e-3, `${when}: bone ${i} is skewed`)
  })
  for (const weapon of ['spear', 'bow'] as const) {
    const f = new Fighter().act({ weapon }, 1)
    f.act({ weapon, roll: true, speed: 7 }, 0.6, () => {
      sound(f, 'roll')
      assert.ok((weapon === 'spear' ? spearGap(f) : gripGap(f)) < 0.05, `${weapon} leaves the hand in a roll`)
    }).act({ weapon }, 0.4)
    f.pose.x += 50
    f.act({ weapon }, 1 / 60)
    sound(f, 'warp')
    f.act({ weapon }, 1)
    assert.ok((weapon === 'spear' ? spearGap(f) : gripGap(f)) < 0.012)
    f.frame(0)
    sound(f, 'a frame of no time')
    // Every state the wire can name, straight after one another.
    for (const action of ['thrust3', 'draw', 'loose', 'swap', 'dome', 'hurt', 'guard', 'volley', 'idle'] as const) f.act({ weapon: action === 'dome' ? 'bow' : weapon, action, ms: 300 }, 0.1, () => sound(f, action))
  }
})

/** Just enough of a document for the nameplates. */
class FakeElement {
  style: Record<string, string> = {}
  children: unknown[] = []
  parent: FakeElement | null = null
  className = ''
  hidden = false
  clientWidth = 1440
  clientHeight = 900
  get ownerDocument() { return { defaultView: { devicePixelRatio: 1 }, createElement: () => new FakeElement(), createTextNode: (data: string) => ({ data }) } }
  setAttribute() {}
  hasAttribute() { return false }
  append(...nodes: unknown[]) { for (const node of nodes) { this.children.push(node); if (node instanceof FakeElement) node.parent = this } }
  after(node: FakeElement) { this.parent!.append(node) }
  remove() {}
}

test('the player and remote people take up weapons through the same rig, each on their own', () => {
  const scene = new Scene(), hero = createSeeker(scene)
  const standing: SeekerPose = { x: 0, y: 0, z: 0, yaw: 0, speed: 0, verticalSpeed: 0, grounded: true, roll: -1, groundY: 0, visibility: 1 }
  const main = new FakeElement(), canvas = new FakeElement()
  main.append(canvas)
  const camera = new PerspectiveCamera(53.5, 1.6, 0.1, 550)
  camera.position.set(0, 3, 12)
  camera.updateMatrixWorld()
  const guests = createGuests(scene, camera, canvas as unknown as HTMLCanvasElement, hero)
  const peer = (id: string, x: number): Peer => ({
    id, name: id, online: true, x, y: 0, z: 0, yaw: 0, speed: 0, verticalSpeed: 0, grounded: true, roll: -1, stamina: 100, crown: false, guards: false,
  })
  const peers = [peer('ada', -2), peer('bo', 2)], poses = new Map<string, CombatPose>([['ada', { ...IDLE, weapon: 'bow' }]])
  for (let i = 0; i < 90; i++) {
    hero.update({ ...standing, combat: IDLE }, 1 / 60)
    guests.update(peers, 1 / 60, poses)
  }
  const place = (root: Object3D, name: string) => root.getObjectByName(name)!.getWorldPosition(new Vector3())
  const near = (root: Object3D, weapon: string, hand: string) => place(root, weapon).distanceTo(place(root, hand))
  const people = scene.children.filter(child => child.name === 'Seeker' && child !== hero.root)
  const ada = people.find(root => root.position.x < 0)!, bo = people.find(root => root.position.x > 0)!
  assert.ok(near(hero.root, 'spear', 'handR') < 0.12, 'hero holds no spear')
  assert.ok(near(ada, 'bow', 'handL') < 0.3, 'ada holds no bow')
  assert.ok(near(bo, 'bow', 'handL') > 0.3 && near(bo, 'spear', 'handR') > 0.3, 'bo took up a weapon unasked')
  // Dropping out of the map puts it away.
  for (let i = 0; i < 90; i++) guests.update(peers, 1 / 60)
  assert.ok(near(ada, 'bow', 'handL') > 0.3, 'ada still holds the bow')
  guests.dispose()
  hero.dispose()
})
