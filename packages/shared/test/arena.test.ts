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

test('stair colliders track visible tread tops, exposed toe support and flying clearance', () => {
  const player = new Movement(arena, spawn)
  const surfaceAt = (x: number, z: number) => 15 - player.cast(x, 15, z, 0, -1, 0, 25, 0)
  try {
    // Relay steps: all 13 visible stone blocks should be matched at their centers and side offsets.
    const relaySteps = arena.layout.stones.slice(-13)
    assert.equal(relaySteps.length, 13)
    const low = relaySteps[0], high = relaySteps[relaySteps.length - 1]
    const len = Math.hypot(high.x - low.x, high.z - low.z)
    const dx = (high.x - low.x) / len, dz = (high.z - low.z) / len

    for (let i = 0; i < relaySteps.length; i++) {
      const step = relaySteps[i]
      const visTop = step.y + step.hy
      for (const side of [-0.9, 0, 0.9]) {
        const sx = step.x - side * dz, sz = step.z + side * dx
        const surface = surfaceAt(sx, sz)
        assert.ok(
          Math.abs(surface - visTop) < 0.01,
          `Relay step ${i} side ${side}: surface ${surface.toFixed(3)} != visual top ${visTop.toFixed(3)}`,
        )
        if (side === 0 || (i >= 2 && i <= 11)) {
          assert.ok(
            surface - groundHeight(sx, sz) > 0.09,
            `Relay step ${i} side ${side}: surface too close to terrain (${(surface - groundHeight(sx, sz)).toFixed(3)}m)`,
          )
        }
      }
    }

    // Exposed east toe on Relay step 0 stays supported above the creek bank down to soil.
    for (const u of [-low.hx, -low.hx - 0.35]) {
      const tx = low.x + u * dx - 0.9 * dz, tz = low.z + u * dz + 0.9 * dx
      const surface = surfaceAt(tx, tz)
      assert.ok(surface > groundHeight(tx, tz) + 0.15, `Missing exposed toe support at u=${u.toFixed(2)}`)
    }

    // Relay top step meets the terrace landing cleanly.
    const topBackX = high.x + high.hx * dx, topBackZ = high.z + high.hx * dz
    assert.ok(Math.abs(surfaceAt(topBackX, topBackZ) - (high.y + high.hy)) < 0.01)

    // Aqueduct flying stair tracks every tread top, meets the deck landing and keeps ground clearance underneath.
    const aqSteps = arena.layout.stones.filter(
      s => s.style === 'masonry' && Math.abs(s.hx - 0.22) < 1e-6 && Math.abs(s.hz - 0.7) < 1e-6,
    )
    assert.ok(aqSteps.length > 10)
    for (let i = 0; i < aqSteps.length; i++) {
      const step = aqSteps[i]
      assert.ok(Math.abs(surfaceAt(step.x, step.z) - (step.y + step.hy)) < 0.01, `Aqueduct step ${i} mismatch`)
    }
    const aqTop = aqSteps[aqSteps.length - 1]
    const aqGround = groundHeight(aqTop.x, aqTop.z)
    const soffit = aqGround + 0.1 + player.cast(aqTop.x, aqGround + 0.1, aqTop.z, 0, 1, 0, 10, 0)
    assert.ok(soffit - aqGround > 4.0, `Expected open clearance under aqueduct stair, got ${(soffit - aqGround).toFixed(2)}m`)

    // Waystation stair matches exposed treads and meets the terrace floor.
    const wsSteps = arena.layout.stones.filter(
      s => s.style === 'block' && Math.abs(s.hx - 0.22) < 1e-6 && Math.abs(s.hz - 1.15) < 1e-6,
    )
    assert.equal(wsSteps.length, 4)
    for (const step of wsSteps) {
      const visTop = step.y + step.hy
      if (visTop > groundHeight(step.x, step.z) + 0.01) {
        assert.ok(Math.abs(surfaceAt(step.x, step.z) - visTop) < 0.01)
      }
    }
    const wsFlight = arena.obstacles.filter(o => o.kind === 'stairs')[1]
    const wsTopX = (wsFlight.points[12] + wsFlight.points[18]) / 2
    const wsTopZ = (wsFlight.points[14] + wsFlight.points[20]) / 2
    assert.ok(Math.abs(surfaceAt(wsTopX, wsTopZ) - arena.layout.waystation.y) < 0.01)
  } finally {
    player.dispose()
  }
})

test('a Seeker climbs and descends every flight cleanly from soil across side offsets', () => {
  const player = new Movement(arena, spawn)
  const flights = arena.obstacles.filter(o => o.kind === 'stairs')
  assert.equal(flights.length, 3)
  try {
    for (let flightIndex = 0; flightIndex < flights.length; flightIndex++) {
      const { points } = flights[flightIndex]
      const x0 = (points[0] + points[6]) / 2, z0 = (points[2] + points[8]) / 2
      const dx = (points[12] + points[18]) / 2 - x0, dz = (points[14] + points[20]) / 2 - z0
      const length = Math.hypot(dx, dz)
      const ux = dx / length, uz = dz / length
      const topY = (points[13] + points[19]) / 2
      const sides = flightIndex === 0 ? [-0.3, 0, 0.3] : flightIndex === 1 ? [-0.75, 0, 0.75] : [-0.9, 0, 0.9]

      for (const side of sides) {
        for (const gait of ['walk', 'jog'] as const) {
          const pace = gait === 'walk' ? WALK_SPEED / JOG_SPEED : 1
          const ticks = Math.ceil(((length + 2.4) / (JOG_SPEED * pace * 0.45) + 1.5) * 60)

          // Uninterrupted ascent from bare soil before the first riser onto the top landing.
          const startX = x0 - 1.1 * ux - side * uz, startZ = z0 - 1.1 * uz + side * ux
          const startY = 15 - player.cast(startX, 15, startZ, 0, -1, 0, 25, 0)
          player.reset({ x: startX, y: startY + 0.15, z: startZ })
          for (let tick = 0; tick < 35; tick++) player.step(idle)
          const uphill: MoveInput = { ...idle, x: ux * pace, z: uz * pace }
          let reachedTop = false
          for (let tick = 0; tick < ticks; tick++) {
            player.step(uphill)
            const u = (player.state.x - x0) * ux + (player.state.z - z0) * uz
            if (flightIndex === 2 && u > 1.2 && u < length - 1.2) {
              assert.ok(
                player.state.y - groundHeight(player.state.x, player.state.z) > 0.09,
                `Relay climb sank into step at u=${u.toFixed(2)}, side=${side}, gait=${gait}`,
              )
            }
            if (u >= length + 0.5) {
              reachedTop = true
              break
            }
          }
          assert.ok(reachedTop, `Blocked climbing flight ${flightIndex} at side=${side}, gait=${gait}`)
          assert.ok(player.state.y >= topY - 0.1, `Missed landing elevation on flight ${flightIndex}`)

          // Smooth descent from the top landing back onto bare soil.
          const topX = x0 + (length + 0.7) * ux - side * uz, topZ = z0 + (length + 0.7) * uz + side * ux
          const topSurf = 15 - player.cast(topX, 15, topZ, 0, -1, 0, 25, 0)
          player.reset({ x: topX, y: topSurf + 0.15, z: topZ })
          for (let tick = 0; tick < 35; tick++) player.step(idle)
          const downhill: MoveInput = { ...idle, x: -ux * pace, z: -uz * pace }
          let reachedSoil = false
          for (let tick = 0; tick < ticks; tick++) {
            player.step(downhill)
            const u = (player.state.x - x0) * ux + (player.state.z - z0) * uz
            if (u > 0.4 && u < length - 0.4) {
              assert.ok(player.state.grounded, `Lost footing descending flight ${flightIndex} at u=${u.toFixed(2)}, side=${side}`)
            }
            if (u <= -0.7) {
              reachedSoil = true
              break
            }
          }
          assert.ok(reachedSoil, `Blocked descending flight ${flightIndex} at side=${side}, gait=${gait}`)
        }
      }
    }
  } finally {
    player.dispose()
  }
})
