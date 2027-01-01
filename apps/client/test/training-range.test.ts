import assert from 'node:assert/strict'
import test from 'node:test'
import * as THREE from 'three'
import { CombatWorld, groundHeight, TRAINING } from '@calyx/shared'
import type { CombatActor, CombatEvent, CombatFrame, TargetState } from '@calyx/shared'
import { createRange } from '../src/world/training'
import { Automaton } from '../src/world/training/automaton'
import { ARM_RAISED, ARM_REST, ARM_STRUCK, Motion } from '../src/world/training/motion'
import { B, FEET, Rig, STONE_R, STRIDE } from '../src/world/training/rig'

const target = (more: Partial<TargetState> = {}): TargetState => ({ hp: 500, maxHp: 500, respawnMs: 0, warningMs: -1, exposedMs: 0, ...more })
const body = { x: TRAINING.x, y: TRAINING.y + TRAINING.bodyHeight, z: TRAINING.z }
const archer = { x: 0, y: TRAINING.y + 1.36, z: 12 }
let ids = 0
const event = (more: Partial<CombatEvent>): CombatEvent => ({
  id: ++ids, kind: 'hit', source: 'solo', target: 'dummy', action: 'loose', amount: 20, critical: false, from: archer, to: body, flightMs: 0, ...more,
})
const frame = (tick: number, events: CombatEvent[] = [], state = target()): CombatFrame => ({ tick, fighters: [], target: state, events })
const named = (scene: THREE.Scene, name: string): THREE.Object3D[] => scene.getObjectsByProperty('name', name)
const slope = (x: number, z: number): number => x * 0.1 + z * 0.16

test('a windup hauls the levers up and lands the stones as the countdown ends', () => {
  const m = new Motion()
  m.sync(target({ warningMs: 1150 }))
  let highest = -9
  for (let t = 0; t < 1150; t += 10) { m.update(0.01); highest = Math.max(highest, m.arm) }
  assert.ok(highest > ARM_RAISED - 0.06, `raised to ${highest}`)
  assert.ok(m.arm < ARM_STRUCK + 0.15, `struck at ${m.arm}`)
  assert.ok(m.anger > 0.9)
  m.strike()
  for (let i = 0; i < 200; i++) m.update(0.016)
  assert.ok(Math.abs(m.arm - ARM_REST) < 0.05)
  assert.ok(m.anger < 0.01)
})

test('a stagger during the windup lowers the levers without a strike', () => {
  const m = new Motion()
  m.sync(target({ warningMs: 1150 }))
  for (let i = 0; i < 50; i++) m.update(0.016)
  const raised = m.arm
  m.sync(target())
  for (let i = 0; i < 90; i++) m.update(0.016)
  assert.ok(raised > 0.4)
  assert.ok(Math.abs(m.arm - ARM_REST) < 0.06)
  assert.ok(m.sinceStrike > 1)
})

test('the lamp stays inside its hit volume through a barrage at any frame rate', () => {
  for (const dt of [1 / 144, 1 / 60, 0.1]) {
    const m = new Motion(), rig = new Rig(slope)
    let furthest = 0
    for (let i = 0; i < 400; i++) {
      if (i % Math.ceil(0.3 / dt) === 0) m.hit(Math.sin(i), -Math.cos(i), 2.3, i % 2 === 0)
      m.update(dt); rig.solve(m, dt)
      const e = rig.bones[B.lamp]!.elements
      furthest = Math.max(furthest, Math.hypot(e[12]!, e[13]! - TRAINING.weakHeight, e[14]!))
      assert.ok(rig.bones.every((bone) => bone.elements.every(Number.isFinite)))
    }
    assert.ok(furthest < TRAINING.weakRadius * 0.85, `${furthest.toFixed(3)} m at ${dt}`)
  }
})

test('feet stay planted on the slope and the stones stay above it', () => {
  const m = new Motion(), rig = new Rig(slope)
  m.sync(target({ warningMs: 1150 }))
  for (let i = 0; i < 180; i++) {
    if (i === 69) m.strike()
    if (i % 20 === 0) m.hit(1, 0.4, 2, false)
    m.update(1 / 60); rig.solve(m, 1 / 60)
    FEET.forEach((turn, k) => {
      const e = rig.bones[B.leg + k]!.elements, x = Math.sin(turn) * STRIDE, z = Math.cos(turn) * STRIDE
      assert.ok(Math.hypot(e[12]! - x, e[13]! - slope(x, z) - 0.05, e[14]! - z) < 1e-6)
    })
    for (const stone of rig.stones) assert.ok(stone.y >= slope(stone.x, stone.z) + STONE_R * 0.79)
  }
})

test('the sculpt matches the authoritative chest and crown volumes', () => {
  const machine = new Automaton(slope, new Motion()), { geometry } = machine.mesh
  const p = geometry.getAttribute('position'), bone = geometry.getAttribute('skinIndex')
  let chest = 0, front = 0, crownR = 0, crownLow = 9, crownHigh = 0
  for (let i = 0; i < p.count; i++) {
    const x = p.getX(i), y = p.getY(i), z = p.getZ(i), b = bone.getX(i)
    assert.ok(Number.isFinite(x + y + z))
    if (b === B.trunk && z > 0.1 && z < 0.2) chest = Math.max(chest, Math.hypot(x, y - TRAINING.bodyHeight))
    // Arrows already lodged in the straw stand proud of it.
    if (b === B.trunk && Math.hypot(x, y - TRAINING.bodyHeight) < 0.03) front = Math.max(front, z)
    if (b >= B.petal && b < B.petal + 6) { crownR = Math.max(crownR, Math.hypot(x, z)); crownLow = Math.min(crownLow, y); crownHigh = Math.max(crownHigh, y) }
  }
  assert.ok(Math.abs(chest - TRAINING.bodyRadius) < 0.04, `chest ${chest}`)
  assert.ok(front > 0.24 && front < 0.4, `front ${front}`)
  assert.ok(crownR > 0.19 && crownR < TRAINING.weakRadius + 0.04, `crown ${crownR}`)
  assert.ok(crownLow < TRAINING.weakHeight && crownHigh > TRAINING.weakHeight + 0.15 && crownHigh < TRAINING.weakHeight + TRAINING.weakRadius + 0.06, `${crownLow} ${crownHigh}`)
  assert.ok(geometry.index!.count / 3 < 60_000)
  machine.dispose()
})

test('the shared machine shader still accepts the practice markings', () => {
  const machine = new Automaton(slope, new Motion()), material = machine.mesh.material as THREE.MeshStandardMaterial
  const shader = { uniforms: {}, vertexShader: THREE.ShaderLib.standard.vertexShader, fragmentShader: THREE.ShaderLib.standard.fragmentShader }
  material.onBeforeCompile(shader as never, null as never)
  for (const name of ['uLamp', 'uCell', 'uAnger', 'uMark']) {
    assert.ok(name in shader.uniforms)
    assert.match(shader.fragmentShader, new RegExp(`uniform (float|vec3) ${name};`))
  }
  machine.dispose()
})

test('a quiet range shows the machine and nothing on the ground', () => {
  const scene = new THREE.Scene(), range = createRange(scene)
  for (let i = 0; i < 30; i++) range.update(0.016, i % 2 ? frame(i) : null)
  assert.equal(named(scene, 'practice-automaton').length, 1)
  for (const name of ['practice-ground', 'practice-husk', 'practice-bits', 'practice-ribbons', 'practice-arrows']) {
    assert.ok(named(scene, name).length > 0, name)
    assert.ok(named(scene, name).every((o) => !o.visible), name)
  }
  range.dispose()
})

test('each event plays once, however often its frame is drawn or delivered', () => {
  const scene = new THREE.Scene(), range = createRange(scene)
  const births = (): number => {
    const buffer = (named(scene, 'practice-bits')[0] as THREE.Mesh).geometry.getAttribute('iFrom') as THREE.InterleavedBufferAttribute
    let count = 0
    for (let i = 0; i < buffer.count; i++) if (buffer.getW(i) > 0) count++
    return count
  }
  range.update(0.016, frame(10))
  const strike = event({})
  range.update(0, frame(11, [strike]))
  const once = births()
  assert.ok(once > 0)
  for (let i = 0; i < 5; i++) range.update(0.016, frame(11, [strike]))
  range.update(0, frame(14, [strike]))
  range.update(0, frame(12, [strike]))
  assert.equal(births(), once)
  // A late frame with something new still counts, and a restarted world may reuse an id.
  range.update(0, frame(13, [event({})]))
  const twice = births()
  assert.ok(twice > once)
  range.update(0, null)
  range.update(0, frame(1, [strike]))
  assert.ok(births() > twice)
  range.dispose()
})

test('an arrow flies the given path for the given time, then stays lodged in the boss', () => {
  const scene = new THREE.Scene(), range = createRange(scene), mesh = named(scene, 'practice-arrows')[0] as THREE.InstancedMesh
  const m = new THREE.Matrix4(), to = { x: TRAINING.x + 0.14, y: body.y, z: TRAINING.z + 0.28 }
  range.update(0, frame(1, [event({ kind: 'arrow', to, flightMs: 200 })]))
  range.update(0.1, frame(2))
  mesh.getMatrixAt(0, m)
  assert.ok(Math.hypot(m.elements[12]! - (archer.x + to.x) / 2, m.elements[13]! - (archer.y + to.y) / 2, m.elements[14]! - (archer.z + to.z) / 2) < 1e-4)
  for (let i = 0; i < 60; i++) range.update(0.05, frame(3 + i))
  mesh.getMatrixAt(0, m)
  assert.ok(Math.hypot(m.elements[12]! - to.x, m.elements[13]! - to.y, m.elements[14]! - to.z) < 0.25)
  assert.ok(mesh.visible)
  for (let i = 0; i < 120; i++) range.update(0.05, frame(70 + i))
  assert.ok(!mesh.visible)
  range.dispose()
})

test('the warning lies on the terrain at the real pulse radius and leaves with the strike', () => {
  const scene = new THREE.Scene(), range = createRange(scene), warning = named(scene, 'practice-ground')[0] as THREE.Mesh
  const p = warning.geometry.getAttribute('position')
  let reach = 0
  for (let i = 0; i < p.count; i++) {
    assert.ok(Math.abs(p.getY(i) - groundHeight(p.getX(i), p.getZ(i))) < 1e-4)
    reach = Math.max(reach, Math.hypot(p.getX(i) - TRAINING.x, p.getZ(i) - TRAINING.z))
  }
  assert.ok(Math.abs(reach - TRAINING.pulseRadius * 1.04) < 1e-3)
  range.update(0.016, frame(1, [], target({ warningMs: 1150 })))
  for (let i = 0; i < 20; i++) range.update(0.016, frame(1, [], target({ warningMs: 1150 })))
  assert.ok(warning.visible)
  range.update(0, frame(2, [event({ kind: 'pulse', source: 'dummy', target: '', action: 'idle', from: body })]))
  assert.ok(!warning.visible)
  range.dispose()
})

test('the real simulation drives every weapon skill without a fault', () => {
  const scene = new THREE.Scene(), range = createRange(scene), world = new CombatWorld()
  world.join('solo')
  const x = TRAINING.x + 1.1, z = TRAINING.z + 2.2, y = groundHeight(x, z), yaw = Math.atan2(1.1, 2.2)
  const actor = { id: 'solo', state: { x, y, z, yaw, roll: -1, speed: 0, grounded: true, verticalSpeed: 0, stamina: 100 }, cast: (_x: number, _y: number, _z: number, _a: number, _b: number, _c: number, far: number) => far, lunge() {} } as unknown as CombatActor
  const played = new Set<string>()
  let seq = 0
  for (const kind of ['press', 'skill1', 'skill2', 'skill3', 'skill4', 'swap', 'skill1', 'skill2', 'skill3', 'skill4', 'secondary'] as const) {
    world.command('solo', { seq: ++seq, kind, yaw, pitch: -0.06 })
    for (let i = 0; i < 24; i++) {
      const next = world.step([actor])
      for (const e of next.events) played.add(`${e.kind}:${e.action}`)
      range.update(0, next)
      for (let k = 0; k < 3; k++) range.update(1 / 60, next)
    }
  }
  for (const seen of ['swing:thrust1', 'skill:lunge', 'guard:taunt', 'swing:slam', 'guard:dome', 'arrow:fire', 'arrow:frost', 'arrow:tear', 'arrow:volley']) assert.ok(played.has(seen), seen)
  range.dispose()
})

test('disposal empties the scene and releases every resource once', () => {
  const scene = new THREE.Scene(), range = createRange(scene), released = new Map<object, number>()
  scene.traverse((o) => {
    const mesh = o as THREE.Mesh
    if (!mesh.isMesh) return
    for (const item of [mesh.geometry, mesh.material as THREE.Material]) if (!released.has(item)) {
      released.set(item, 0)
      ;(item as THREE.Material).addEventListener('dispose', () => released.set(item, released.get(item)! + 1))
    }
  })
  range.dispose(); range.dispose()
  range.update(0.016, frame(1))
  assert.equal(scene.children.length, 0)
  assert.ok(released.size > 10)
  assert.ok([...released.values()].every((n) => n === 1), [...released.values()].join())
})
