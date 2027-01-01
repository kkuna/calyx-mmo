import assert from 'node:assert/strict'
import { before, test } from 'node:test'
import { PerspectiveCamera } from 'three'
import { buildArena, groundHeight, initPhysics, Movement, STEP, type ArenaObstacle } from '@calyx/shared'
import { CameraRig } from '../src/engine/view/cameraRig'

before(initPhysics)

function insideSolid(x: number, y: number, z: number, obstacle: ArenaObstacle) {
  const dx = x - obstacle.x, dz = z - obstacle.z
  if (obstacle.kind === 'cylinder') {
    return dx ** 2 + dz ** 2 < obstacle.radius ** 2 && Math.abs(y - obstacle.y) < obstacle.halfHeight
  }
  if (obstacle.kind !== 'box' || Math.abs(y - obstacle.y) > obstacle.hy) return false
  const c = Math.cos(obstacle.yaw), s = Math.sin(obstacle.yaw)
  return Math.abs(c * dx - s * dz) < obstacle.hx && Math.abs(s * dx + c * dz) < obstacle.hz
}

test('camera pulls in immediately at a wall and eases back out into the open', () => {
  const camera = new PerspectiveCamera(60, 16 / 9, 0.1, 550)
  let blocked = false
  const rig = new CameraRig(camera, (_x, _y, z, _dx, _dy, dz, limit, radius) =>
    blocked && dz > 0 ? Math.min(limit, (0.95 - z - radius) / dz) : limit)
  rig.resize()
  const pose = { x: 0, y: 0, z: 0, yaw: 0, pitch: 0, speed: 0, grounded: true, roll: -1 }
  rig.update(pose, STEP)
  const full = camera.position.z
  assert.ok(full > 3)
  blocked = true
  rig.update(pose, STEP)
  const close = camera.position.z
  assert.ok(close > 0 && close < 0.75)
  blocked = false
  rig.update(pose, STEP)
  assert.ok(camera.position.z - close < 0.3)
  for (let i = 0; i < 120; i++) rig.update(pose, STEP)
  assert.ok(Math.abs(camera.position.z - full) < 0.01)
})

test('full shoulder orbits at a tree, a rock and inside the workshop stay outside terrain and props', () => {
  const arena = buildArena()
  const camera = new PerspectiveCamera(60, 16 / 9, 0.1, 550)
  const player = new Movement(arena, { x: 0, y: 3, z: 14 })
  const rig = new CameraRig(camera, player.cast.bind(player))
  rig.resize()
  const tree = arena.layout.trees[0]
  const rock = arena.layout.rocks[0]
  try {
    const workshop = arena.layout.waystation
    for (const [x, z, startY] of [
      [tree.x + 1, tree.z, 15], [rock.x, rock.z + 1.8, 15],
      [workshop.x, workshop.z, workshop.y + 1], [16.6, 4.4, workshop.y + 1],
    ]) {
      const y = startY - player.cast(x, startY, z, 0, -1, 0, 30, 0)
      const pose = { x, y, z, yaw: 0, pitch: 0, speed: 0, grounded: true, roll: -1 }
      for (const pitch of [-1.1, -0.12, 0.6, 1.1]) {
        pose.pitch = pitch
        for (let i = 0; i < 120; i++) {
          pose.yaw = Math.PI * 2 * i / 120
          const opacity = rig.update(pose, STEP)
          assert.ok(opacity >= 0 && opacity <= 1)
          const lens = camera.position
          assert.ok(lens.y > groundHeight(lens.x, lens.z) + camera.near, 'Lens under the ground')
          assert.ok(!arena.obstacles.some(prop => insideSolid(lens.x, lens.y, lens.z, prop)), 'Lens in a prop')
        }
      }
    }
  } finally {
    player.dispose()
  }
})
