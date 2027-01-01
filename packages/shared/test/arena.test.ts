import assert from 'node:assert/strict'
import { before, test } from 'node:test'
import { buildArena, groundHeight, initPhysics, JOG_SPEED, Movement, REEDBINDER_SITE, SPAWN, WALK_SPEED, type MoveInput } from '../src'

const arena = buildArena()
const spawn = { ...SPAWN, y: groundHeight(SPAWN.x, SPAWN.z) + 0.08 }
const idle: MoveInput = { x: 0, z: 0, cameraYaw: 0, sprint: false, jump: false, dodge: false }

before(initPhysics)

test('the workshop has a clear stair entrance, a solid loom and a cloth roof above jump height', () => {
  const { x, y, z, yaw } = arena.layout.waystation
  const c = Math.cos(yaw), s = Math.sin(yaw)
  const player = new Movement(arena, { x, y: y + 0.1, z })
  const at = (u: number, v: number) => ({ x: x + u * c + v * s, z: z - u * s + v * c })
  try {
    for (const [u, v] of [[0, 0], [-1.1, 0], [0.4, 0.1]]) {
      const p = at(u, v)
      const roof = 0.1 + player.cast(p.x, y + 0.1, p.z, 0, 1, 0, 7, 0)
      assert.ok(roof > 3.7 && roof < 5.3)
      const overhead = 7 - player.cast(p.x, y + 7, p.z, 0, -1, 0, 7, 0)
      assert.ok(Math.abs(roof - overhead) < 0.001)
      const lens = 1.3 + player.cast(p.x, y + 1.3, p.z, 0, 1, 0, 6, 0.15)
      assert.ok(lens < roof - 0.14 && lens > roof - 0.25)
    }
    const stair = at(-2.5, 0.4)
    assert.equal(player.cast(stair.x, y + 0.3, stair.z, 0, 1, 0, 6, 0.1), 6)
    for (const [u, height] of [[1.5, 0.98], [1.78, 2.6]]) {
      const p = at(u, -0.6)
      assert.ok(Math.abs(3 - player.cast(p.x, y + 3, p.z, 0, -1, 0, 4, 0) - height) < 0.001)
    }
    for (let i = 0; i < 30; i++) player.step(idle)
    player.step({ ...idle, jump: true })
    let peak = 0
    for (let i = 0; i < 85; i++) {
      player.step(idle)
      peak = Math.max(peak, player.state.y - y)
    }
    assert.ok(peak > 1 && player.state.grounded)
    assert.ok(Math.abs(player.state.y - y) < 0.05)
  } finally {
    player.dispose()
  }
})

test('the Reedbinder stands in the creek and blocks a player and camera from either bank', () => {
  const { x, z, yaw, waterLevel } = REEDBINDER_SITE
  assert.equal(waterLevel, arena.layout.waterLevel)
  const player = new Movement(arena, spawn)
  try {
    for (const sign of [-1, 1]) {
      const dx = sign * Math.sin(yaw), dz = sign * Math.cos(yaw)
      const px = x + dx * 1.7, pz = z + dz * 1.7
      assert.ok(groundHeight(x + dx * 0.6, z + dz * 0.6) < waterLevel)
      const cast = player.cast(px, waterLevel + 1, pz, -dx, 0, -dz, 3, 0.15)
      assert.ok(cast > 0.8 && cast < 1.1)
      player.reset({ x: px, y: groundHeight(px, pz) + 0.1, z: pz })
      for (let i = 0; i < 20; i++) player.step(idle)
      const input = { ...idle, x: -dx, z: -dz }
      for (let i = 0; i < 80; i++) player.step(input)
      const gap = (player.state.x - x) * dx + (player.state.z - z) * dz
      assert.ok(gap > 0.8 && gap < 1.15, `unexpected gap ${gap}`)
    }
  } finally {
    player.dispose()
  }
})

test('a Seeker can start and stop on every flight of stairs, even between treads', () => {
  const player = new Movement(arena, spawn)
  const flights = arena.obstacles.filter(o => o.kind === 'stairs')
  assert.equal(flights.length, 3)
  try {
    for (const { points } of flights) {
      const x = (points[0] + points[6]) / 2
      const z = (points[2] + points[8]) / 2
      const dx = (points[12] + points[18]) / 2 - x
      const dz = (points[14] + points[20]) / 2 - z
      const length = Math.hypot(dx, dz)
      for (const gait of ['walk', 'jog', 'sprint']) {
        const pace = gait === 'walk' ? WALK_SPEED / JOG_SPEED : 1
        const uphill = { ...idle, x: dx * pace / length, z: dz * pace / length, sprint: gait === 'sprint' }
        for (let i = -1; i < 20; i++) {
          // Include a start on bare ground just before the first riser.
          const t = i === -1 ? -0.8 / length : i / 20
          const px = x + t * dx, pz = z + t * dz
          const surface = 15 - player.cast(px, 15, pz, 0, -1, 0, 25, 0)
          player.reset({ x: px, y: surface + 0.3, z: pz })
          for (let tick = 0; tick < 35; tick++) player.step(idle)
          const { x: fromX, z: fromZ } = player.state
          for (let tick = 0; tick < 15; tick++) player.step(idle)
          assert.ok(Math.hypot(player.state.x - fromX, player.state.z - fromZ) < 0.001, 'Idle drift')
          for (let tick = 0; tick < 25 / pace; tick++) player.step(uphill)
          const progress = ((player.state.x - fromX) * dx + (player.state.z - fromZ) * dz) / length
          assert.ok(progress > (i === -1 ? 0.85 : 0.45), `Snagged during ${gait} at ${px}, ${pz}`)
        }
      }
    }
  } finally {
    player.dispose()
  }
})
