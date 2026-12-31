import assert from 'node:assert/strict'
import { before, test } from 'node:test'
import { buildArena, groundHeight, initPhysics, Movement, SPAWN, type MoveInput } from '../src'

const arena = buildArena()
const spawn = { ...SPAWN, y: groundHeight(SPAWN.x, SPAWN.z) + 0.08 }
const idle: MoveInput = { x: 0, z: 0, cameraYaw: 0, sprint: false, jump: false, dodge: false }

before(initPhysics)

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
      for (const sprint of [false, true]) {
        const uphill = { ...idle, x: dx / length, z: dz / length, sprint }
        for (let i = 0; i < 20; i++) {
          const t = i / 20
          const px = x + t * dx, pz = z + t * dz
          const surface = 15 - player.cast(px, 15, pz, 0, -1, 0, 25, 0)
          player.reset({ x: px, y: surface + 0.3, z: pz })
          for (let tick = 0; tick < 35; tick++) player.step(idle)
          const { x: fromX, z: fromZ } = player.state
          for (let tick = 0; tick < 15; tick++) player.step(idle)
          assert.ok(Math.hypot(player.state.x - fromX, player.state.z - fromZ) < 0.001, 'Idle drift')
          for (let tick = 0; tick < 25; tick++) player.step(uphill)
          const progress = (player.state.x - fromX) * uphill.x + (player.state.z - fromZ) * uphill.z
          assert.ok(progress > 0.45, `Snagged starting at ${px}, ${pz}`)
        }
      }
    }
  } finally {
    player.dispose()
  }
})
