import assert from 'node:assert/strict'
import test from 'node:test'
import { Controls } from '../src/engine/controls'
import { normalizeSettings } from '../src/ui/types'

const dt = 1 / 60

test('server correction discards pending jumps and rolls while held movement continues', () => {
  const controls = new Controls()
  for (const key of ['KeyW', 'ShiftLeft', 'KeyE', 'Space']) controls.down(key)
  controls.clearActions()
  const motion = controls.read(dt)
  assert.equal(motion.z, -1)
  assert.equal(motion.sprint, true)
  assert.equal(motion.jump || motion.dodge, false)
  controls.clear()
  assert.equal(Math.abs(controls.read(dt).z), 0)
})

test('camera-relative forward, right and diagonal inputs use a unit speed cap', () => {
  const controls = new Controls()
  controls.down('KeyW')
  assert.equal(controls.read(dt).z, -1)
  controls.yaw = Math.PI / 2
  assert.equal(controls.read(dt).x, -1)
  controls.down('KeyD')
  const { x, z } = controls.read(dt)
  assert.ok(Math.abs(Math.hypot(x, z) - 1) < 1e-9)
  assert.ok(x < 0 && z < 0)
  controls.down('KeyS')
  controls.down('KeyA')
  assert.equal(Math.hypot(controls.read(dt).x, controls.read(dt).z), 0)
})

test('hold X to walk in any direction, with Shift taking priority until released', () => {
  const controls = new Controls()
  const pace = () => {
    const { x, z } = controls.read(dt)
    return Math.hypot(x, z)
  }
  assert.ok(controls.down('KeyX'))
  assert.equal(pace(), 0)
  controls.down('KeyW')
  assert.equal(pace(), 1 / 3)
  controls.yaw = 1.92
  controls.down('KeyA')
  assert.ok(Math.abs(pace() - 1 / 3) < 1e-9)
  controls.down('ShiftRight')
  assert.ok(controls.read(dt).sprint)
  assert.ok(Math.abs(pace() - 1) < 1e-9)
  controls.up('ShiftRight')
  assert.ok(Math.abs(pace() - 1 / 3) < 1e-9)
  controls.clear()
  controls.down('KeyD')
  assert.ok(Math.abs(pace() - 1) < 1e-9)
})

test('short presses survive a tick and holding a button does not retrigger a roll', () => {
  const controls = new Controls()
  controls.down('KeyE')
  controls.up('KeyE')
  controls.down('Space')
  const first = controls.read(dt)
  assert.ok(first.jump && first.dodge)
  controls.down('Space')
  const second = controls.read(dt)
  assert.ok(!second.jump && !second.dodge)
  controls.up('Space')
  controls.down('Space')
  assert.ok(controls.read(dt).dodge)
})

test('freeing the cursor clears held keys and pending actions while retaining the view', () => {
  const controls = new Controls()
  controls.yaw = 1.2
  for (const code of ['KeyW', 'ShiftRight', 'Space', 'KeyE']) controls.down(code)
  controls.clear()
  const { z, jump, dodge, sprint, cameraYaw } = controls.read(dt)
  assert.ok(!z && !jump && !dodge && !sprint)
  assert.equal(cameraYaw, 1.2)
  controls.reset()
  assert.equal(controls.yaw, 0)
})

test('sensitivity, pitch limits and inversion handle corrupted saved settings', () => {
  const controls = new Controls()
  const preferences = normalizeSettings({ sensitivity: Infinity, invertY: true })
  assert.equal(preferences.sensitivity, 1)
  const initial = controls.pitch
  controls.look(80, 15, preferences)
  assert.ok(controls.pitch > initial && controls.yaw < 0)
  controls.look(0, 50_000, preferences)
  assert.ok(controls.pitch > 0 && controls.pitch < Math.PI / 2)
  controls.look(0, 50_000, normalizeSettings())
  assert.ok(controls.pitch < 0 && controls.pitch > -Math.PI / 2)
})
