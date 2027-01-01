import assert from 'node:assert/strict'
import test from 'node:test'
import { PerspectiveCamera, Vector3 } from 'three'
import { BEACONS, SPAWN, STEP, buildArena, groundHeight, initPhysics, Movement } from '@calyx/shared'
import { Controls } from '../src/engine/controls'
import { CameraRig } from '../src/engine/view/cameraRig'

test('the opening shot shows the outfit, the first relay and the entire ring on desktop', async () => {
  await initPhysics()
  const arena = buildArena()
  const player = new Movement(arena, { ...SPAWN, y: groundHeight(SPAWN.x, SPAWN.z) + 0.05 })
  const controls = new Controls()
  try {
    for (let i = 0; i < 30 && !player.state.grounded; i++) player.step(controls.read(STEP))
    const { x, y, z } = player.state
    const ring = arena.layout.relay
    for (const aspect of [16 / 10, 16 / 9, 21 / 9]) {
      const camera = new PerspectiveCamera(60, aspect, 0.1, 550)
      const rig = new CameraRig(camera, player.cast.bind(player))
      rig.resize()
      rig.update({ ...player.state, yaw: controls.yaw, pitch: controls.pitch }, STEP)
      // Three projects the viewport to [-1, 1]. Leave room below the feet for the prompt.
      const feet = new Vector3(x, y, z).project(camera)
      const crown = new Vector3(x, y + 1.81, z).project(camera)
      const height = (crown.y - feet.y) / 2
      assert.ok(height > 0.5 && height < 0.68, `character height ${height} at aspect ${aspect}`)
      assert.ok(feet.y > -0.95 && crown.y < 0.92)
      const first = BEACONS[0]
      const beacon = new Vector3(first.x, groundHeight(first.x, first.z) + 1, first.z).project(camera)
      assert.ok(beacon.x > crown.x + 0.12 && beacon.x < 0.9)
      const top = new Vector3(ring.x, ring.centerY + ring.outerRadius, ring.z).project(camera)
      assert.ok(top.y > 0 && top.y < 1 && top.x > beacon.x && top.x < 0.85)
    }
  } finally {
    player.dispose()
  }
})
