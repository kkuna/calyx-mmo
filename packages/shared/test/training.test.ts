import assert from 'node:assert/strict'
import { afterEach, before, describe, it } from 'node:test'
import { buildArena, groundHeight, SPAWN, trailDistance, type ArenaObstacle } from '../src/arena'
import { assistAim, meleeHit, muzzle, traceShot, TRAINING } from '../src/combat/training'
import type { CombatPoint } from '../src/combat/types'
import { initPhysics, Movement, type MoveInput } from '../src/movement'

const IDLE: MoveInput = {
  x: 0,
  z: 0,
  cameraYaw: 0,
  sprint: false,
  jump: false,
  dodge: false,
}

const DUMMY_YAW = Math.atan2(4.2, 8.6)
const DUMMY_FWD = { x: Math.sin(DUMMY_YAW), z: Math.cos(DUMMY_YAW) }
const DUMMY_RIGHT = { x: Math.cos(DUMMY_YAW), z: -Math.sin(DUMMY_YAW) }

const activeMovements: Movement[] = []

type MovementArena = ConstructorParameters<typeof Movement>[0]

function createMovement(arena: MovementArena, spawn: { x: number; y: number; z: number }): Movement {
  const m = new Movement(arena, spawn)
  activeMovements.push(m)
  return m
}

function stepN(m: Movement, count: number, input: MoveInput = IDLE): void {
  for (let i = 0; i < count; i++) m.step(input)
}

function dummyPoint(lx: number, ly: number, lz: number): CombatPoint {
  return {
    x: TRAINING.x + lx * DUMMY_RIGHT.x + lz * DUMMY_FWD.x,
    y: TRAINING.y + ly,
    z: TRAINING.z + lx * DUMMY_RIGHT.z + lz * DUMMY_FWD.z,
  }
}

function anglesTo(from: CombatPoint, to: CombatPoint): { yaw: number; pitch: number } {
  const dx = to.x - from.x
  const dy = to.y - from.y
  const dz = to.z - from.z
  return {
    yaw: Math.atan2(-dx, -dz),
    pitch: Math.atan2(dy, Math.hypot(dx, dz)),
  }
}

function normalize(v: CombatPoint): CombatPoint {
  const len = Math.hypot(v.x, v.y, v.z)
  return { x: v.x / len, y: v.y / len, z: v.z / len }
}

/** Realistic over-the-shoulder camera behind and to the right of the player's feet. */
function shoulderCamera(position: CombatPoint, target: CombatPoint): { camera: CombatPoint; direction: CombatPoint } {
  const from = muzzle(position)
  const { yaw, pitch } = anglesTo(from, target)
  const sinYaw = Math.sin(yaw)
  const cosYaw = Math.cos(yaw)
  const cosPitch = Math.cos(pitch)
  const pivotX = position.x + cosYaw * 0.47
  const pivotY = position.y + 1.27
  const pivotZ = position.z - sinYaw * 0.47
  const camera: CombatPoint = {
    x: pivotX + sinYaw * cosPitch * 3.04,
    y: pivotY - Math.sin(pitch) * 3.04,
    z: pivotZ + cosYaw * cosPitch * 3.04,
  }
  const direction = normalize({
    x: target.x - camera.x,
    y: target.y - camera.y,
    z: target.z - camera.z,
  })
  return { camera, direction }
}

function makeFlatArena(obstacles: ArenaObstacle[] = [], groundY = TRAINING.y): MovementArena {
  const half = 80
  const vertices = new Float32Array([
    -half, groundY, -half,
    half, groundY, -half,
    half, groundY, half,
    -half, groundY, half,
  ])
  const indices = new Uint32Array([0, 3, 2, 0, 2, 1])
  return { vertices, indices, obstacles }
}

before(initPhysics)

afterEach(() => {
  while (activeMovements.length > 0) {
    activeMovements.pop()!.dispose()
  }
})

describe('TRAINING contract and arena post collision', () => {
  it('exports exact training site dimensions on the meadow west of the trail', () => {
    assert.equal(TRAINING.x, -4.2)
    assert.equal(TRAINING.z, 5.4)
    assert.equal(TRAINING.y, groundHeight(-4.2, 5.4))
    assert.equal(TRAINING.bodyHeight, 1.16)
    assert.equal(TRAINING.bodyRadius, 0.52)
    assert.equal(TRAINING.weakHeight, 1.93)
    assert.equal(TRAINING.weakRadius, 0.245)
    assert.equal(TRAINING.pulseRadius, 3.7)
    assert.equal(TRAINING.windupMs, 1150)

    // Meadow west of the main trail (not on packed path)
    assert.ok(trailDistance(TRAINING.x, TRAINING.z) > 0.5)

    const foot = { x: 1.5, y: 2.25, z: -3.5 }
    const m = muzzle(foot)
    assert.deepEqual(m, { x: 1.5, y: 2.25 + 1.36, z: -3.5 })
    assert.equal(foot.y, 2.25)
  })

  it('blocks walking, sprinting, rolling and lunging into the waist-height post while leaving chest/head clear', () => {
    const arena = buildArena()
    const spawn = { ...SPAWN, y: groundHeight(SPAWN.x, SPAWN.z) + 0.08 }
    const player = createMovement(arena, spawn)

    // Approach from front (spawn side), back (downhill north), east and west
    for (const [dx, dz] of [
      [DUMMY_FWD.x, DUMMY_FWD.z],
      [-DUMMY_FWD.x, -DUMMY_FWD.z],
      [DUMMY_RIGHT.x, DUMMY_RIGHT.z],
      [-DUMMY_RIGHT.x, -DUMMY_RIGHT.z],
    ]) {
      const startX = TRAINING.x + dx * 2.4
      const startZ = TRAINING.z + dz * 2.4
      player.reset({ x: startX, y: groundHeight(startX, startZ) + 0.1, z: startZ })
      stepN(player, 20, IDLE)
      assert.equal(player.state.grounded, true)

      // Walk straight toward post center
      stepN(player, 90, { ...IDLE, x: -dx, z: -dz })
      const walkDist = Math.hypot(player.state.x - TRAINING.x, player.state.z - TRAINING.z)
      assert.ok(walkDist > 0.56, `walked inside post (${walkDist.toFixed(3)}m)`)
      assert.ok(player.state.y < TRAINING.y + 0.65, `auto-stepped onto waist post (y=${player.state.y.toFixed(3)})`)

      // Sprint straight toward post center
      stepN(player, 50, { ...IDLE, x: -dx, z: -dz, sprint: true })
      const sprintDist = Math.hypot(player.state.x - TRAINING.x, player.state.z - TRAINING.z)
      assert.ok(sprintDist > 0.56, `sprinted inside post (${sprintDist.toFixed(3)}m)`)

      // Roll straight into post
      player.step({ ...IDLE, x: -dx, z: -dz, dodge: true })
      stepN(player, 35, { ...IDLE, x: -dx, z: -dz })
      const rollDist = Math.hypot(player.state.x - TRAINING.x, player.state.z - TRAINING.z)
      assert.ok(rollDist > 0.56, `rolled inside post (${rollDist.toFixed(3)}m)`)
    }

    // Ray at waist height (+0.5m) hits the post; rays at chest (+1.16m) and weakpoint (+1.93m) pass cleanly over
    const probeX = TRAINING.x + DUMMY_FWD.x * 2.5
    const probeZ = TRAINING.z + DUMMY_FWD.z * 2.5
    const waistHit = player.cast(probeX, TRAINING.y + 0.5, probeZ, -DUMMY_FWD.x, 0, -DUMMY_FWD.z, 5, 0)
    assert.ok(waistHit > 2.1 && waistHit < 2.35, `expected waist post hit around ~2.24m, got ${waistHit}`)

    const chestCast = player.cast(probeX, TRAINING.y + TRAINING.bodyHeight, probeZ, -DUMMY_FWD.x, 0, -DUMMY_FWD.z, 5, 0)
    assert.equal(chestCast, 5, `waist post must not block chest-height ray, got ${chestCast}`)

    const headCast = player.cast(probeX, TRAINING.y + TRAINING.weakHeight, probeZ, -DUMMY_FWD.x, 0, -DUMMY_FWD.z, 5, 0)
    assert.equal(headCast, 5, `waist post must not block head-height ray, got ${headCast}`)
  })
})

describe('Dummy hit volume and traceShot in real Rapier', () => {
  it('models a vertical pad behind a circular chest disc and white crown weakpoint from all angles', () => {
    const arena = buildArena()
    const frontFoot = {
      x: TRAINING.x + DUMMY_FWD.x * 5,
      y: groundHeight(TRAINING.x + DUMMY_FWD.x * 5, TRAINING.z + DUMMY_FWD.z * 5),
      z: TRAINING.z + DUMMY_FWD.z * 5,
    }
    const player = createMovement(arena, { ...frontFoot, y: frontFoot.y + 0.08 })
    stepN(player, 20, IDLE)
    const cast = player.cast.bind(player)
    const frontFrom = muzzle(frontFoot)

    // 1. Chest disc center & outer rim vs just outside bodyRadius (0.52)
    {
      const a = anglesTo(frontFrom, dummyPoint(0, TRAINING.bodyHeight, 0))
      const res = traceShot(frontFoot, a.yaw, a.pitch, cast)
      assert.equal(res.hit, true)
      assert.equal(res.weak, false)
      assert.ok(res.distance < 4.75 && res.distance > 4.55, `expected chest disc front hit, got ${res.distance}`)

      const rim = anglesTo(frontFrom, dummyPoint(0.49, TRAINING.bodyHeight, 0.15))
      const rimRes = traceShot(frontFoot, rim.yaw, rim.pitch, cast)
      assert.equal(rimRes.hit, true)
      assert.equal(rimRes.weak, false)

      const wide = anglesTo(frontFrom, dummyPoint(0.57, TRAINING.bodyHeight, 0.15))
      const wideRes = traceShot(frontFoot, wide.yaw, wide.pitch, cast)
      assert.equal(wideRes.hit, false)
      assert.equal(wideRes.weak, false)
    }

    // 2. Vertical pad corners behind the circular chest disc (outside circle radius 0.52, inside pad)
    {
      // hypot(0.34, 1.58 - 1.16) = hypot(0.34, 0.42) = 0.540 > 0.52, yet inside vertical pad (|x|<=0.38, y<=1.66)
      const padCorner = anglesTo(frontFrom, dummyPoint(0.34, 1.58, 0))
      const padRes = traceShot(frontFoot, padCorner.yaw, padCorner.pitch, cast)
      assert.equal(padRes.hit, true)
      assert.equal(padRes.weak, false)

      const outsideCorner = anglesTo(frontFrom, dummyPoint(0.46, 1.58, 0))
      const missRes = traceShot(frontFoot, outsideCorner.yaw, outsideCorner.pitch, cast)
      assert.equal(missRes.hit, false)
    }

    // 3. White crown weakpoint vs neck/side/above misses
    {
      const crown = anglesTo(frontFrom, dummyPoint(0, TRAINING.weakHeight, 0))
      const crownRes = traceShot(frontFoot, crown.yaw, crown.pitch, cast)
      assert.equal(crownRes.hit, true)
      assert.equal(crownRes.weak, true)

      const crownEdge = anglesTo(frontFrom, dummyPoint(0.20, TRAINING.weakHeight, 0))
      const crownEdgeRes = traceShot(frontFoot, crownEdge.yaw, crownEdge.pitch, cast)
      assert.equal(crownEdgeRes.hit, true)
      assert.equal(crownEdgeRes.weak, true)

      const besideCrown = anglesTo(frontFrom, dummyPoint(0.30, TRAINING.weakHeight, 0))
      const besideRes = traceShot(frontFoot, besideCrown.yaw, besideCrown.pitch, cast)
      assert.equal(besideRes.hit, false)
      assert.equal(besideRes.weak, false)

      const aboveCrown = anglesTo(frontFrom, dummyPoint(0, TRAINING.weakHeight + TRAINING.weakRadius + 0.08, 0))
      const aboveRes = traceShot(frontFoot, aboveCrown.yaw, aboveCrown.pitch, cast)
      assert.equal(aboveRes.hit, false)
      assert.equal(aboveRes.weak, false)
    }

    // 4. Lower body hits cleanly without self-occlusion by the waist post; exposed lower post misses body
    {
      const lowerBody = anglesTo(frontFrom, dummyPoint(0, 0.78, 0))
      const lowerRes = traceShot(frontFoot, lowerBody.yaw, lowerBody.pitch, cast)
      assert.equal(lowerRes.hit, true)
      assert.equal(lowerRes.weak, false)

      const lowPostTarget = dummyPoint(0, 0.35, 0)
      const lowPost = anglesTo(frontFrom, lowPostTarget)
      const postCenterDist = Math.hypot(
        lowPostTarget.x - frontFrom.x,
        lowPostTarget.y - frontFrom.y,
        lowPostTarget.z - frontFrom.z,
      )
      const postRes = traceShot(frontFoot, lowPost.yaw, lowPost.pitch, cast)
      assert.equal(postRes.hit, false)
      assert.equal(postRes.weak, false)
      assert.ok(
        postRes.distance < postCenterDist - 0.2 && postRes.distance > postCenterDist - 0.35,
        `lower post shot should stop on the solid post collider (~${(postCenterDist - 0.26).toFixed(2)}m), got ${postRes.distance.toFixed(2)}m`,
      )
    }

    // 5. Side profile is thinner front-to-back than a 0.52m sphere (vertical pad + chest disc profile)
    {
      const sideFoot = {
        x: TRAINING.x + DUMMY_RIGHT.x * 5,
        y: groundHeight(TRAINING.x + DUMMY_RIGHT.x * 5, TRAINING.z + DUMMY_RIGHT.z * 5),
        z: TRAINING.z + DUMMY_RIGHT.z * 5,
      }
      const sideFrom = muzzle(sideFoot)

      const sideCenter = anglesTo(sideFrom, dummyPoint(0, TRAINING.bodyHeight, 0))
      const sideHit = traceShot(sideFoot, sideCenter.yaw, sideCenter.pitch, cast)
      assert.equal(sideHit.hit, true)
      assert.equal(sideHit.weak, false)

      const sideInFront = anglesTo(sideFrom, dummyPoint(0, TRAINING.bodyHeight, 0.45))
      assert.equal(traceShot(sideFoot, sideInFront.yaw, sideInFront.pitch, cast).hit, false)

      const sideBehind = anglesTo(sideFrom, dummyPoint(0, TRAINING.bodyHeight, -0.45))
      assert.equal(traceShot(sideFoot, sideBehind.yaw, sideBehind.pitch, cast).hit, false)
    }

    // 6. Back shot from downhill north hits pad and weakpoint cleanly (no post self-occlusion)
    {
      const backFoot = {
        x: TRAINING.x - DUMMY_FWD.x * 5,
        y: groundHeight(TRAINING.x - DUMMY_FWD.x * 5, TRAINING.z - DUMMY_FWD.z * 5),
        z: TRAINING.z - DUMMY_FWD.z * 5,
      }
      const backFrom = muzzle(backFoot)
      const backBody = anglesTo(backFrom, dummyPoint(0, 0.85, 0))
      const backBodyRes = traceShot(backFoot, backBody.yaw, backBody.pitch, cast)
      assert.equal(backBodyRes.hit, true)
      assert.equal(backBodyRes.weak, false)

      const backHead = anglesTo(backFrom, dummyPoint(0, TRAINING.weakHeight, 0))
      const backHeadRes = traceShot(backFoot, backHead.yaw, backHead.pitch, cast)
      assert.equal(backHeadRes.hit, true)
      assert.equal(backHeadRes.weak, true)
    }

    // 7. Close-range steep upward shot still hits the crown weakpoint over the chest disc
    {
      const nearFoot = {
        x: TRAINING.x + DUMMY_FWD.x * 1.05,
        y: groundHeight(TRAINING.x + DUMMY_FWD.x * 1.05, TRAINING.z + DUMMY_FWD.z * 1.05),
        z: TRAINING.z + DUMMY_FWD.z * 1.05,
      }
      const nearFrom = muzzle(nearFoot)
      const nearCrown = anglesTo(nearFrom, dummyPoint(0, TRAINING.weakHeight, 0))
      const nearRes = traceShot(nearFoot, nearCrown.yaw, nearCrown.pitch, cast)
      assert.equal(nearRes.hit, true)
      assert.equal(nearRes.weak, true)
    }

    // 8. 50m maximum range cap
    {
      const flat = createMovement(makeFlatArena(), { x: TRAINING.x, y: TRAINING.y + 0.05, z: TRAINING.z + 55 })
      const flatCast = flat.cast.bind(flat)
      const far45 = { x: TRAINING.x, y: TRAINING.y, z: TRAINING.z + 45 }
      const a45 = anglesTo(muzzle(far45), dummyPoint(0, TRAINING.bodyHeight, 0))
      assert.equal(traceShot(far45, a45.yaw, a45.pitch, flatCast).hit, true)

      const far55 = { x: TRAINING.x, y: TRAINING.y, z: TRAINING.z + 55 }
      const a55 = anglesTo(muzzle(far55), dummyPoint(0, TRAINING.bodyHeight, 0))
      const r55 = traceShot(far55, a55.yaw, a55.pitch, flatCast)
      assert.equal(r55.hit, false)
      assert.equal(r55.distance, 50)
    }
  })

  it('blocks shots and melee through real Rapier cover obstacles', () => {
    // Wall placed directly between shooter (z = TRAINING.z + 6) and dummy (z = TRAINING.z)
    const wallArena = makeFlatArena([
      { kind: 'box', x: TRAINING.x, y: TRAINING.y + 1.5, z: TRAINING.z + 2.2, hx: 3, hy: 1.5, hz: 0.35, yaw: 0 },
    ])
    const player = createMovement(wallArena, { x: TRAINING.x, y: TRAINING.y + 0.05, z: TRAINING.z + 6 })
    stepN(player, 10, IDLE)
    const cast = player.cast.bind(player)

    // Blocked body shot stops on the wall
    const shooter = { x: TRAINING.x, y: TRAINING.y, z: TRAINING.z + 6 }
    const bodyAngles = anglesTo(muzzle(shooter), dummyPoint(0, TRAINING.bodyHeight, 0))
    const blockedBody = traceShot(shooter, bodyAngles.yaw, bodyAngles.pitch, cast)
    assert.equal(blockedBody.hit, false)
    assert.equal(blockedBody.weak, false)
    assert.ok(blockedBody.distance > 3.3 && blockedBody.distance < 3.6, `expected wall stop ~3.45m, got ${blockedBody.distance}`)

    // Blocked weakpoint shot stops on the wall
    const headAngles = anglesTo(muzzle(shooter), dummyPoint(0, TRAINING.weakHeight, 0))
    const blockedHead = traceShot(shooter, headAngles.yaw, headAngles.pitch, cast)
    assert.equal(blockedHead.hit, false)
    assert.equal(blockedHead.weak, false)
    assert.ok(blockedHead.distance < 4.0)

    // Blocked melee thrust through thin wall
    const meleePos = { x: TRAINING.x, y: TRAINING.y, z: TRAINING.z + 2.9 }
    assert.equal(meleeHit(meleePos, 0, 3.2, 0.5, cast), false)
  })
})

describe('meleeHit reach, cone, elevation and cover checks', () => {
  it('validates reach, halfAngle, elevation and line-of-sight accurately', () => {
    const arena = buildArena()
    const frontFoot = {
      x: TRAINING.x + DUMMY_FWD.x * 2.2,
      y: groundHeight(TRAINING.x + DUMMY_FWD.x * 2.2, TRAINING.z + DUMMY_FWD.z * 2.2),
      z: TRAINING.z + DUMMY_FWD.z * 2.2,
    }
    const player = createMovement(arena, { ...frontFoot, y: frontFoot.y + 0.08 })
    stepN(player, 15, IDLE)
    const cast = player.cast.bind(player)

    const faceDummyYaw = Math.atan2(DUMMY_FWD.x, DUMMY_FWD.z)

    // Facing dummy within reach -> hit
    assert.equal(meleeHit(frontFoot, faceDummyYaw, 2.4, 0.45, cast), true)

    // Facing 90 deg off or backward -> miss
    assert.equal(meleeHit(frontFoot, faceDummyYaw + Math.PI / 2, 2.4, 0.45, cast), false)
    assert.equal(meleeHit(frontFoot, faceDummyYaw + Math.PI, 2.4, 0.45, cast), false)

    // 360-degree radial melee (halfAngle = PI) hits even facing away when in reach
    assert.equal(meleeHit(frontFoot, faceDummyYaw + Math.PI, 2.4, Math.PI, cast), true)

    // Out of reach -> miss
    const farFoot = {
      x: TRAINING.x + DUMMY_FWD.x * 4.0,
      y: groundHeight(TRAINING.x + DUMMY_FWD.x * 4.0, TRAINING.z + DUMMY_FWD.z * 4.0),
      z: TRAINING.z + DUMMY_FWD.z * 4.0,
    }
    assert.equal(meleeHit(farFoot, faceDummyYaw, 2.4, 0.5, cast), false)

    // Far above dummy -> miss
    const highFoot = { x: TRAINING.x + DUMMY_FWD.x * 1.1, y: TRAINING.y + 2.4, z: TRAINING.z + DUMMY_FWD.z * 1.1 }
    assert.equal(meleeHit(highFoot, faceDummyYaw, 2.8, 0.6, cast), false)

    // Invalid reach/angle -> miss
    assert.equal(meleeHit(frontFoot, faceDummyYaw, 0, 0.5, cast), false)
    assert.equal(meleeHit(frontFoot, faceDummyYaw, 2.4, -0.1, cast), false)
  })
})

describe('assistAim parallax, light forgiveness, near, above and cover occlusion', () => {
  it('compensates over-the-shoulder parallax at both spawn and near range and matches traceShot', () => {
    const arena = buildArena()
    const spawnFoot = { x: SPAWN.x, y: groundHeight(SPAWN.x, SPAWN.z), z: SPAWN.z }
    const player = createMovement(arena, { ...spawnFoot, y: spawnFoot.y + 0.08 })
    stepN(player, 15, IDLE)
    const cast = player.cast.bind(player)

    // Spawn distance (~9.6m): reticle dead on crown weakpoint and chest center
    for (const [target, expectWeak] of [
      [dummyPoint(0, TRAINING.weakHeight, 0), true],
      [dummyPoint(0, TRAINING.bodyHeight, 0.2), false],
    ] as const) {
      const { camera, direction } = shoulderCamera(spawnFoot, target)
      const aim = assistAim(spawnFoot, camera, direction, cast)
      assert.equal(aim.hit, true)
      assert.equal(aim.weak, expectWeak)

      const verified = traceShot(spawnFoot, aim.yaw, aim.pitch, cast)
      assert.equal(verified.hit, true)
      assert.equal(verified.weak, expectWeak)
    }

    // Near range (1.3m in front of dummy): strong shoulder parallax must converge onto weakpoint & chest
    const nearFoot = {
      x: TRAINING.x + DUMMY_FWD.x * 1.3,
      y: groundHeight(TRAINING.x + DUMMY_FWD.x * 1.3, TRAINING.z + DUMMY_FWD.z * 1.3),
      z: TRAINING.z + DUMMY_FWD.z * 1.3,
    }
    const nearCrownTarget = dummyPoint(0, TRAINING.weakHeight, 0)
    const { camera: nearCam, direction: nearDir } = shoulderCamera(nearFoot, nearCrownTarget)
    const rawCamYaw = Math.atan2(-nearDir.x, -nearDir.z)
    const nearAim = assistAim(nearFoot, nearCam, nearDir, cast)

    assert.equal(nearAim.hit, true)
    assert.equal(nearAim.weak, true)
    // Parallax correction visibly shifts yaw away from raw camera ray angle at 1.3m
    assert.ok(Math.abs(nearAim.yaw - rawCamYaw) > 0.05, `expected parallax yaw correction, diff=${Math.abs(nearAim.yaw - rawCamYaw)}`)
    const nearTrace = traceShot(nearFoot, nearAim.yaw, nearAim.pitch, cast)
    assert.equal(nearTrace.hit, true)
    assert.equal(nearTrace.weak, true)
  })

  it('applies light reticle forgiveness only within a small radius and never snaps widely or above', () => {
    const arena = buildArena()
    const shooterFoot = {
      x: TRAINING.x + DUMMY_FWD.x * 7.5,
      y: groundHeight(TRAINING.x + DUMMY_FWD.x * 7.5, TRAINING.z + DUMMY_FWD.z * 7.5),
      z: TRAINING.z + DUMMY_FWD.z * 7.5,
    }
    const player = createMovement(arena, { ...shooterFoot, y: shooterFoot.y + 0.08 })
    stepN(player, 15, IDLE)
    const cast = player.cast.bind(player)

    // 5cm outside crown weakpoint edge -> light forgiveness assists onto weakpoint
    const grazeCrown = dummyPoint(TRAINING.weakRadius + 0.05, TRAINING.weakHeight, 0)
    const { camera: c1, direction: d1 } = shoulderCamera(shooterFoot, grazeCrown)
    const a1 = assistAim(shooterFoot, c1, d1, cast)
    assert.equal(a1.hit, true)
    assert.equal(a1.weak, true)
    assert.equal(traceShot(shooterFoot, a1.yaw, a1.pitch, cast).weak, true)

    // 6cm outside chest disc edge -> light forgiveness assists onto body
    const grazeBody = dummyPoint(TRAINING.bodyRadius + 0.06, TRAINING.bodyHeight, 0.15)
    const { camera: c2, direction: d2 } = shoulderCamera(shooterFoot, grazeBody)
    const a2 = assistAim(shooterFoot, c2, d2, cast)
    assert.equal(a2.hit, true)
    assert.equal(a2.weak, false)
    assert.equal(traceShot(shooterFoot, a2.yaw, a2.pitch, cast).hit, true)

    // Clearly outside light reticle radius (35cm outside crown, 50cm outside body) -> NO snap!
    const wideCrown = dummyPoint(TRAINING.weakRadius + 0.35, TRAINING.weakHeight, 0)
    const { camera: c3, direction: d3 } = shoulderCamera(shooterFoot, wideCrown)
    const a3 = assistAim(shooterFoot, c3, d3, cast)
    assert.equal(a3.hit, false)
    assert.equal(a3.weak, false)

    const wideBody = dummyPoint(TRAINING.bodyRadius + 0.5, TRAINING.bodyHeight, 0.15)
    const { camera: c4, direction: d4 } = shoulderCamera(shooterFoot, wideBody)
    const a4 = assistAim(shooterFoot, c4, d4, cast)
    assert.equal(a4.hit, false)
    assert.equal(a4.weak, false)

    // Aiming above the crown -> no snap, shoots cleanly above
    const aboveTarget = dummyPoint(0, TRAINING.weakHeight + TRAINING.weakRadius + 0.45, 0)
    const { camera: c5, direction: d5 } = shoulderCamera(shooterFoot, aboveTarget)
    const a5 = assistAim(shooterFoot, c5, d5, cast)
    assert.equal(a5.hit, false)
    assert.equal(a5.weak, false)
    assert.ok(a5.pitch > 0, `expected upward pitch aiming above crown, got ${a5.pitch}`)
  })

  it('refuses to shoot through full cover or right-shoulder peek cover, and ignores obstacles behind shoulder', () => {
    // Case 1: Full cover wall blocking both camera and muzzle
    {
      const wallArena = makeFlatArena([
        { kind: 'box', x: TRAINING.x, y: TRAINING.y + 1.5, z: TRAINING.z + 2.5, hx: 4, hy: 1.5, hz: 0.3, yaw: 0 },
      ])
      const m = createMovement(wallArena, { x: TRAINING.x, y: TRAINING.y + 0.05, z: TRAINING.z + 6 })
      const cast = m.cast.bind(m)
      const foot = { x: TRAINING.x, y: TRAINING.y, z: TRAINING.z + 6 }
      const { camera, direction } = shoulderCamera(foot, dummyPoint(0, TRAINING.weakHeight, 0))
      const aim = assistAim(foot, camera, direction, cast)
      assert.equal(aim.hit, false)
      assert.equal(aim.weak, false)
      assert.equal(traceShot(foot, aim.yaw, aim.pitch, cast).hit, false)
    }

    // Case 2: Right-shoulder peek — wall blocks muzzle (+X edge at TRAINING.x + 0.08) while camera sees dummy past edge!
    {
      const peekArena = makeFlatArena([
        { kind: 'box', x: TRAINING.x - 1.42, y: TRAINING.y + 1.5, z: TRAINING.z + 2.5, hx: 1.5, hy: 1.5, hz: 0.25, yaw: 0 },
      ])
      const m = createMovement(peekArena, { x: TRAINING.x, y: TRAINING.y + 0.05, z: TRAINING.z + 5.5 })
      const cast = m.cast.bind(m)
      const foot = { x: TRAINING.x, y: TRAINING.y, z: TRAINING.z + 5.5 }
      const crown = dummyPoint(0, TRAINING.weakHeight, 0)
      const { camera, direction } = shoulderCamera(foot, crown)

      // Confirm camera ray itself is unobstructed around the right edge of cover
      const camClear = cast(camera.x, camera.y, camera.z, direction.x, direction.y, direction.z, 20, 0)
      assert.ok(camClear > 10, `expected right-shoulder camera to see past cover, got ${camClear}`)

      // Yet muzzle is behind the cover wall, so assistAim and traceShot MUST report blocked!
      const aim = assistAim(foot, camera, direction, cast)
      assert.equal(aim.hit, false)
      assert.equal(aim.weak, false)
      assert.equal(traceShot(foot, aim.yaw, aim.pitch, cast).hit, false)
    }

    // Case 2b: Cover wall 0.08m in front of chest disc must NEVER trigger body forgiveness snap
    {
      const tightCover = makeFlatArena([
        { kind: 'box', x: TRAINING.x, y: TRAINING.y + 1.2, z: TRAINING.z + 0.55, hx: 2, hy: 1.2, hz: 0.08, yaw: 0 },
      ])
      const m = createMovement(tightCover, { x: TRAINING.x, y: TRAINING.y + 0.05, z: TRAINING.z + 5.0 })
      const cast = m.cast.bind(m)
      const foot = { x: TRAINING.x, y: TRAINING.y, z: TRAINING.z + 5.0 }
      const { camera, direction } = shoulderCamera(foot, dummyPoint(0, TRAINING.bodyHeight, 0))
      const aim = assistAim(foot, camera, direction, cast)
      assert.equal(aim.hit, false)
      assert.equal(aim.weak, false)
    }

    // Case 3: Thin pillar directly behind player's back (between camera and player) must not invert aim
    {
      const behindArena = makeFlatArena([
        { kind: 'cylinder', x: TRAINING.x + 0.35, y: TRAINING.y + 1.5, z: TRAINING.z + 7.2, radius: 0.25, halfHeight: 1.5 },
      ])
      const m = createMovement(behindArena, { x: TRAINING.x, y: TRAINING.y + 0.05, z: TRAINING.z + 5.5 })
      const cast = m.cast.bind(m)
      const foot = { x: TRAINING.x, y: TRAINING.y, z: TRAINING.z + 5.5 }
      const crown = dummyPoint(0, TRAINING.weakHeight, 0)
      const { camera, direction } = shoulderCamera(foot, crown)
      const aim = assistAim(foot, camera, direction, cast)
      assert.equal(aim.hit, true)
      assert.equal(aim.weak, true)
    }
  })
})

describe('Movement.lunge(yaw) in real Rapier', () => {
  it('pushes a grounded non-rolling player forward ~1.6-2.1m via velocity + controller with no teleport or extra state', () => {
    const flat = createMovement(makeFlatArena(), { x: 0, y: TRAINING.y + 0.05, z: 0 })
    stepN(flat, 15, IDLE)
    assert.equal(flat.state.grounded, true)

    // Lunge north (yaw = 0 -> -Z)
    const startX = flat.state.x
    const startZ = flat.state.z
    flat.lunge(0)

    // No instant teleport on lunge() itself
    assert.equal(flat.state.x, startX)
    assert.equal(flat.state.z, startZ)

    // Checkpoint immediately after lunge() must replay bit-exactly in another instance
    const cp = JSON.parse(JSON.stringify(flat.save()))
    const clone = createMovement(makeFlatArena(), { x: 10, y: TRAINING.y + 0.05, z: 10 })
    clone.restore(cp)

    for (let i = 0; i < 40; i++) {
      flat.step(IDLE)
      clone.step(IDLE)
      assert.deepEqual(clone.state, flat.state, `lunge replay diverged at tick ${i}`)
    }
    assert.deepEqual(clone.save(), flat.save())

    const distNorth = startZ - flat.state.z
    assert.ok(distNorth >= 1.6 && distNorth <= 2.1, `expected north lunge in 1.6..2.1m, got ${distNorth.toFixed(3)}m`)
    assert.ok(Math.abs(flat.state.x - startX) < 0.02)

    // Lunge west (yaw = +PI/2 -> -X)
    const westStart = flat.state.x
    flat.lunge(Math.PI / 2)
    stepN(flat, 40, IDLE)
    const distWest = westStart - flat.state.x
    assert.ok(distWest >= 1.6 && distWest <= 2.1, `expected west lunge in 1.6..2.1m, got ${distWest.toFixed(3)}m`)

    // Lunge on real sloped Emerald Reach meadow near the training site
    const arena = buildArena()
    const meadow = createMovement(arena, { x: -1.0, y: groundHeight(-1.0, 9.0) + 0.08, z: 9.0 })
    stepN(meadow, 20, IDLE)
    const mx0 = meadow.state.x
    const mz0 = meadow.state.z
    meadow.lunge(DUMMY_YAW)
    stepN(meadow, 40, IDLE)
    const meadowDist = Math.hypot(meadow.state.x - mx0, meadow.state.z - mz0)
    assert.ok(meadowDist >= 1.6 && meadowDist <= 2.1, `expected meadow lunge in 1.6..2.1m, got ${meadowDist.toFixed(3)}m`)
  })

  it('ignores lunge while airborne or rolling and stops cleanly against obstacles and the dummy post', () => {
    const flat = createMovement(makeFlatArena(), { x: 0, y: TRAINING.y + 0.05, z: 0 })
    stepN(flat, 15, IDLE)

    // Airborne jump -> lunge must do nothing
    flat.step({ ...IDLE, jump: true })
    stepN(flat, 5, IDLE)
    assert.equal(flat.state.grounded, false)
    const airBefore = flat.save()
    flat.lunge(Math.PI / 2)
    assert.deepEqual(flat.save(), airBefore)

    // Land, then dodge roll -> lunge must do nothing during roll
    stepN(flat, 60, IDLE)
    assert.equal(flat.state.grounded, true)
    flat.step({ ...IDLE, z: -1, dodge: true })
    assert.ok(flat.state.roll >= 0)
    const rollBefore = flat.save()
    flat.lunge(Math.PI / 2)
    assert.deepEqual(flat.save(), rollBefore)

    // Lunging straight at the training post stops at the collider without tunneling inside
    const arena = buildArena()
    const approachX = TRAINING.x + DUMMY_FWD.x * 1.4
    const approachZ = TRAINING.z + DUMMY_FWD.z * 1.4
    const lunger = createMovement(arena, { x: approachX, y: groundHeight(approachX, approachZ) + 0.08, z: approachZ })
    stepN(lunger, 20, IDLE)
    const towardPostYaw = Math.atan2(DUMMY_FWD.x, DUMMY_FWD.z)
    lunger.lunge(towardPostYaw)
    stepN(lunger, 40, IDLE)
    const distToPost = Math.hypot(lunger.state.x - TRAINING.x, lunger.state.z - TRAINING.z)
    assert.ok(distToPost > 0.56, `lunged inside training post (${distToPost.toFixed(3)}m)`)
  })
})
