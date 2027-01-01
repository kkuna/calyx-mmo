import assert from 'node:assert/strict'
import {
  BEACONS, buildArena, groundHeight, initPhysics, JOG_SPEED, Movement, RelayTrail, SPAWN, STEP, WALK_SPEED,
  type ArenaPoint, type MoveInput,
} from '@calyx/shared'

// Replay traversal on Node using the exact browser collision map. This is the server
// workspace's first smoke test before authoritative multiplayer arrives in Part 2.
await initPhysics()
const arena = buildArena()
const at = ({ x, z }: ArenaPoint) => ({ x, y: groundHeight(x, z) + 0.08, z })
const player = new Movement(arena, at(SPAWN))
const { state } = player
const input: MoveInput = { x: 0, z: 0, cameraYaw: 0, sprint: false, jump: false, dodge: false }
const trail = new RelayTrail(BEACONS)
let pace = 1

function start(point: ArenaPoint) {
  player.reset(at(point))
  input.x = input.z = 0
  for (let i = 0; i < 40 && !state.grounded; i++) player.step(input)
  assert.ok(state.grounded, `No ground at (${point.x}, ${point.z})`)
}

function walk(to: ArenaPoint, radius = 1) {
  const distance = Math.hypot(to.x - state.x, to.z - state.z)
  const budget = Math.ceil((distance / (2.2 * pace) + 0.65) / STEP)
  for (let i = 0; i < budget; i++) {
    const dx = to.x - state.x
    const dz = to.z - state.z
    const d = Math.hypot(dx, dz)
    if (d <= radius) return
    input.x = dx * pace / d
    input.z = dz * pace / d
    player.step(input)
    trail.visit(state.x, state.z)
    assert.ok(state.y >= groundHeight(state.x, state.z) - 0.08, 'Fell through the mesh')
  }
  assert.fail(`Blocked at (${state.x.toFixed(2)}, ${state.z.toFixed(2)}) on the way to (${to.x}, ${to.z})`)
}

try {
  for (const gait of ['Walk', 'Jog', 'Sprint']) {
    input.sprint = gait === 'Sprint'
    pace = gait === 'Walk' ? WALK_SPEED / JOG_SPEED : 1
    start(SPAWN)
    trail.reset()
    walk(BEACONS[0], 1.45)
    walk(BEACONS[1], 1.45)
    // Follow the bank to the start of the stepping stones at the ford.
    walk({ x: 1.9, z: -5.5 }, 0.45)
    walk({ x: 2.7, z: -9 })
    walk({ x: 4.7, z: -12.7 }, 0.6)
    walk({ x: 8.3, z: -20.6 }, 0.55)
    walk(BEACONS[2], 1.45)
    assert.ok(trail.complete)

    // The other two stairways have much shorter treads than the main trail.
    start({ x: 11.1, z: 6.1 })
    walk({ x: 15.2, z: 5.25 }, 0.5)
    assert.ok(state.y > 2.5, 'Missed the waystation terrace')
    start({ x: -31.8, z: -2.85 })
    walk({ x: -27.4, z: -9.7 }, 0.4)
    assert.ok(state.y > 8.15, 'Missed the aqueduct landing')
    console.log(`${gait} reached every relay, the waystation and the aqueduct.`)
  }
  console.log(`World verified with ${arena.indices.length / 3} terrain triangles and ${arena.obstacles.length} solid props.`)
} finally {
  player.dispose()
}
