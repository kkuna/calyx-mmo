import { groundHeight, SPAWN, TRAINING_SITE } from '../arena'
import type { CombatPoint } from './types'

/**
 * Authoritative training dummy location, dimensions (metres relative to ground), and hazard timings.
 * Placed on the meadow west of the main trail facing spawn (atan2(4.2, 8.6) about Y).
 */
export const TRAINING = {
  ...TRAINING_SITE,
  y: groundHeight(TRAINING_SITE.x, TRAINING_SITE.z),
  bodyHeight: 1.16,
  bodyRadius: 0.52,
  weakHeight: 1.93,
  weakRadius: 0.245,
  pulseRadius: 3.7,
  windupMs: 1150,
} as const

export type CombatCast = (
  x: number,
  y: number,
  z: number,
  dx: number,
  dy: number,
  dz: number,
  maxDistance: number,
  radius: number,
) => number

const MUZZLE_HEIGHT = 1.36
const MAX_SHOT_DISTANCE = 50
const HALF_PI = Math.PI * 0.5
const TWO_PI = Math.PI * 2
const GOLDEN_INV = (Math.sqrt(5) - 1) * 0.5

// Target faces spawn (0, 14) from (-4.2, 5.4): local +Z = (+sin, +cos), local +X = (+cos, -sin).
const DUMMY_YAW = Math.atan2(SPAWN.x - TRAINING.x, SPAWN.z - TRAINING.z)
const DUMMY_FWD_X = Math.sin(DUMMY_YAW)
const DUMMY_FWD_Z = Math.cos(DUMMY_YAW)
const DUMMY_RIGHT_X = Math.cos(DUMMY_YAW)
const DUMMY_RIGHT_Z = -Math.sin(DUMMY_YAW)

// Body hit volume: a vertical pad behind a raised circular chest disc, topped by the crown weakpoint.
// Strictly encloses the waist-height post cylinder (r=0.26, top=0.92) wherever they overlap vertically.
const PAD_HALF_WIDTH = 0.38
const PAD_MIN_Y = TRAINING.bodyHeight - TRAINING.bodyRadius // 0.64m
const PAD_MAX_Y = 1.66
const PAD_MIN_Z = -0.30
const PAD_MAX_Z = 0.28

const DISC_MIN_Z = -0.04
const DISC_MAX_Z = 0.34

const WEAK_TOP = TRAINING.weakHeight + TRAINING.weakRadius // 2.175m
const MELEE_VERTICAL_REACH = 0.75

interface RayInterval {
  enter: number
  exit: number
}

interface ClosestHit {
  t: number
  point: CombatPoint
  distance: number
}

function clamp(v: number, lo: number, hi: number): number {
  return v < lo ? lo : v > hi ? hi : v
}

function wrapAngle(angle: number): number {
  let a = (angle + Math.PI) % TWO_PI
  if (a < 0) a += TWO_PI
  const wrapped = a - Math.PI
  return wrapped === 0 ? 0 : wrapped
}

/** Unit direction from camera-convention angles: yaw=0 north (-Z), +yaw left (-X), +pitch up (+Y). */
function directionFromAngles(yaw: number, pitch: number): CombatPoint {
  const safeYaw = Number.isFinite(yaw) ? yaw : 0
  const safePitch = clamp(Number.isFinite(pitch) ? pitch : 0, -HALF_PI, HALF_PI)
  const cosPitch = Math.cos(safePitch)
  return {
    x: -Math.sin(safeYaw) * cosPitch,
    y: Math.sin(safePitch),
    z: -Math.cos(safeYaw) * cosPitch,
  }
}

/** Converts a non-zero world direction to camera-convention (yaw, pitch). */
function anglesFromDirection(dx: number, dy: number, dz: number, fallbackYaw = 0): { yaw: number; pitch: number } {
  const horiz = Math.hypot(dx, dz)
  const pitch = Math.atan2(dy, horiz)
  const yaw = horiz > 1e-8 ? Math.atan2(-dx, -dz) : fallbackYaw
  return {
    yaw: yaw === 0 ? 0 : yaw,
    pitch: pitch === 0 ? 0 : pitch,
  }
}

function normalizeDirection(direction: CombatPoint): CombatPoint {
  const dx = Number.isFinite(direction.x) ? direction.x : 0
  const dy = Number.isFinite(direction.y) ? direction.y : 0
  const dz = Number.isFinite(direction.z) ? direction.z : -1
  const len = Math.hypot(dx, dy, dz)
  if (len < 1e-8) return { x: 0, y: 0, z: -1 }
  const inv = 1 / len
  return { x: dx * inv, y: dy * inv, z: dz * inv }
}

function toDummyLocal(p: CombatPoint): CombatPoint {
  const rx = p.x - TRAINING.x
  const rz = p.z - TRAINING.z
  return {
    x: rx * DUMMY_RIGHT_X + rz * DUMMY_RIGHT_Z,
    y: p.y - TRAINING.y,
    z: rx * DUMMY_FWD_X + rz * DUMMY_FWD_Z,
  }
}

function toDummyLocalDir(d: CombatPoint): CombatPoint {
  return {
    x: d.x * DUMMY_RIGHT_X + d.z * DUMMY_RIGHT_Z,
    y: d.y,
    z: d.x * DUMMY_FWD_X + d.z * DUMMY_FWD_Z,
  }
}

function fromDummyLocal(local: CombatPoint): CombatPoint {
  return {
    x: TRAINING.x + local.x * DUMMY_RIGHT_X + local.z * DUMMY_FWD_X,
    y: TRAINING.y + local.y,
    z: TRAINING.z + local.x * DUMMY_RIGHT_Z + local.z * DUMMY_FWD_Z,
  }
}

/** Ray-sphere intersection against a sphere at (cx, cy, cz) with radius r. */
function intersectSphere(
  o: CombatPoint,
  d: CombatPoint,
  cx: number,
  cy: number,
  cz: number,
  r: number,
): RayInterval | null {
  const mx = o.x - cx
  const my = o.y - cy
  const mz = o.z - cz
  const b = mx * d.x + my * d.y + mz * d.z
  const c = mx * mx + my * my + mz * mz - r * r
  const disc = b * b - c
  if (disc < 0) return null
  const s = Math.sqrt(disc)
  const t0 = -b - s
  const t1 = -b + s
  if (t1 < 0) return null
  return { enter: t0 > 0 ? t0 : 0, exit: t1 }
}

/** Ray-AABB intersection in dummy-local space for the vertical backing pad. */
function intersectPadLocal(lo: CombatPoint, ld: CombatPoint): RayInterval | null {
  let tMin = -Infinity
  let tMax = Infinity

  // X slab
  if (Math.abs(ld.x) < 1e-12) {
    if (lo.x < -PAD_HALF_WIDTH || lo.x > PAD_HALF_WIDTH) return null
  } else {
    const inv = 1 / ld.x
    const a = (-PAD_HALF_WIDTH - lo.x) * inv
    const b = (PAD_HALF_WIDTH - lo.x) * inv
    tMin = Math.max(tMin, Math.min(a, b))
    tMax = Math.min(tMax, Math.max(a, b))
  }

  // Y slab
  if (Math.abs(ld.y) < 1e-12) {
    if (lo.y < PAD_MIN_Y || lo.y > PAD_MAX_Y) return null
  } else {
    const inv = 1 / ld.y
    const a = (PAD_MIN_Y - lo.y) * inv
    const b = (PAD_MAX_Y - lo.y) * inv
    tMin = Math.max(tMin, Math.min(a, b))
    tMax = Math.min(tMax, Math.max(a, b))
  }

  // Z slab
  if (Math.abs(ld.z) < 1e-12) {
    if (lo.z < PAD_MIN_Z || lo.z > PAD_MAX_Z) return null
  } else {
    const inv = 1 / ld.z
    const a = (PAD_MIN_Z - lo.z) * inv
    const b = (PAD_MAX_Z - lo.z) * inv
    tMin = Math.max(tMin, Math.min(a, b))
    tMax = Math.min(tMax, Math.max(a, b))
  }

  if (tMax < 0 || tMin > tMax) return null
  return { enter: tMin > 0 ? tMin : 0, exit: tMax }
}

/** Ray vs Z-aligned circular chest disc in dummy-local space. */
function intersectDiscLocal(lo: CombatPoint, ld: CombatPoint): RayInterval | null {
  let tzMin = -Infinity
  let tzMax = Infinity
  if (Math.abs(ld.z) < 1e-12) {
    if (lo.z < DISC_MIN_Z || lo.z > DISC_MAX_Z) return null
  } else {
    const inv = 1 / ld.z
    const a = (DISC_MIN_Z - lo.z) * inv
    const b = (DISC_MAX_Z - lo.z) * inv
    tzMin = Math.min(a, b)
    tzMax = Math.max(a, b)
  }

  const ox = lo.x
  const oy = lo.y - TRAINING.bodyHeight
  const r = TRAINING.bodyRadius
  const qa = ld.x * ld.x + ld.y * ld.y
  const qb = ox * ld.x + oy * ld.y
  const qc = ox * ox + oy * oy - r * r

  let tcMin = -Infinity
  let tcMax = Infinity
  if (qa < 1e-12) {
    if (qc > 0) return null
  } else {
    const disc = qb * qb - qa * qc
    if (disc < 0) return null
    const s = Math.sqrt(disc)
    tcMin = (-qb - s) / qa
    tcMax = (-qb + s) / qa
  }

  const t0 = Math.max(tzMin, tcMin)
  const t1 = Math.min(tzMax, tcMax)
  if (t1 < 0 || t0 > t1) return null
  return { enter: t0 > 0 ? t0 : 0, exit: t1 }
}

function intersectWeakpoint(o: CombatPoint, d: CombatPoint, maxDist: number): RayInterval | null {
  const hit = intersectSphere(
    o,
    d,
    TRAINING.x,
    TRAINING.y + TRAINING.weakHeight,
    TRAINING.z,
    TRAINING.weakRadius,
  )
  if (!hit || hit.enter > maxDist) return null
  return { enter: hit.enter, exit: Math.min(hit.exit, maxDist) }
}

function intersectBody(o: CombatPoint, d: CombatPoint, maxDist: number): RayInterval | null {
  const lo = toDummyLocal(o)
  const ld = toDummyLocalDir(d)
  const pad = intersectPadLocal(lo, ld)
  const disc = intersectDiscLocal(lo, ld)

  let hit: RayInterval | null = null
  if (pad && disc) {
    hit = { enter: Math.min(pad.enter, disc.enter), exit: Math.max(pad.exit, disc.exit) }
  } else {
    hit = pad ?? disc
  }
  if (!hit || hit.enter > maxDist) return null
  return { enter: hit.enter, exit: Math.min(hit.exit, maxDist) }
}

function closestPointOnPadLocal(local: CombatPoint): CombatPoint {
  return {
    x: clamp(local.x, -PAD_HALF_WIDTH, PAD_HALF_WIDTH),
    y: clamp(local.y, PAD_MIN_Y, PAD_MAX_Y),
    z: clamp(local.z, PAD_MIN_Z, PAD_MAX_Z),
  }
}

function closestPointOnDiscLocal(local: CombatPoint): CombatPoint {
  const dy = local.y - TRAINING.bodyHeight
  const r = Math.hypot(local.x, dy)
  let x = local.x
  let y = local.y
  if (r > TRAINING.bodyRadius && r > 1e-8) {
    const scale = TRAINING.bodyRadius / r
    x *= scale
    y = TRAINING.bodyHeight + dy * scale
  }
  return {
    x,
    y,
    z: clamp(local.z, DISC_MIN_Z, DISC_MAX_Z),
  }
}

function closestPointOnWeakpoint(world: CombatPoint): CombatPoint {
  const wx = TRAINING.x
  const wy = TRAINING.y + TRAINING.weakHeight
  const wz = TRAINING.z
  const dx = world.x - wx
  const dy = world.y - wy
  const dz = world.z - wz
  const dist = Math.hypot(dx, dy, dz)
  if (dist <= TRAINING.weakRadius || dist < 1e-8) return { x: world.x, y: world.y, z: world.z }
  const scale = TRAINING.weakRadius / dist
  return { x: wx + dx * scale, y: wy + dy * scale, z: wz + dz * scale }
}

function closestPointOnDummy(world: CombatPoint): CombatPoint {
  const local = toDummyLocal(world)
  const pPad = fromDummyLocal(closestPointOnPadLocal(local))
  const pDisc = fromDummyLocal(closestPointOnDiscLocal(local))
  const pWeak = closestPointOnWeakpoint(world)

  let best = pDisc
  let bestSq = (pDisc.x - world.x) ** 2 + (pDisc.y - world.y) ** 2 + (pDisc.z - world.z) ** 2

  const padSq = (pPad.x - world.x) ** 2 + (pPad.y - world.y) ** 2 + (pPad.z - world.z) ** 2
  if (padSq < bestSq) {
    best = pPad
    bestSq = padSq
  }

  const weakSq = (pWeak.x - world.x) ** 2 + (pWeak.y - world.y) ** 2 + (pWeak.z - world.z) ** 2
  if (weakSq < bestSq) {
    best = pWeak
  }
  return best
}

/**
 * Exact closest approach between a bounded ray segment [tLo, tHi] and a convex local body part
 * via golden-section search (distance to a convex set along a line is convex/unimodal).
 */
function closestRayToLocalConvex(
  lo: CombatPoint,
  ld: CombatPoint,
  tLo: number,
  tHi: number,
  project: (p: CombatPoint) => CombatPoint,
): ClosestHit {
  const evalDistSq = (t: number): number => {
    const px = lo.x + ld.x * t
    const py = lo.y + ld.y * t
    const pz = lo.z + ld.z * t
    const q = project({ x: px, y: py, z: pz })
    const dx = px - q.x
    const dy = py - q.y
    const dz = pz - q.z
    return dx * dx + dy * dy + dz * dz
  }

  let a = tLo
  let b = tHi
  let c = b - GOLDEN_INV * (b - a)
  let d = a + GOLDEN_INV * (b - a)
  let fc = evalDistSq(c)
  let fd = evalDistSq(d)

  for (let i = 0; i < 16; i++) {
    if (fc < fd) {
      b = d
      d = c
      fd = fc
      c = b - GOLDEN_INV * (b - a)
      fc = evalDistSq(c)
    } else {
      a = c
      c = d
      fc = fd
      d = a + GOLDEN_INV * (b - a)
      fd = evalDistSq(d)
    }
  }

  const tBest = 0.5 * (a + b)
  const localRayPt = {
    x: lo.x + ld.x * tBest,
    y: lo.y + ld.y * tBest,
    z: lo.z + ld.z * tBest,
  }
  const localSurf = project(localRayPt)
  const distance = Math.hypot(
    localRayPt.x - localSurf.x,
    localRayPt.y - localSurf.y,
    localRayPt.z - localSurf.z,
  )
  return {
    t: tBest,
    point: fromDummyLocal(localSurf),
    distance,
  }
}

/** Chest-height shot origin (+1.36m above foot position). */
export function muzzle(position: CombatPoint): CombatPoint {
  return {
    x: position.x,
    y: position.y + MUZZLE_HEIGHT,
    z: position.z,
  }
}

/**
 * Authoritative analytic shot trace from the shooter's muzzle out to 50m, testing the
 * crown weakpoint and body (chest disc + vertical pad) against world occlusion.
 */
export function traceShot(
  position: CombatPoint,
  yaw: number,
  pitch: number,
  cast: CombatCast,
): { from: CombatPoint; to: CombatPoint; hit: boolean; weak: boolean; distance: number } {
  const from = muzzle(position)
  const dir = directionFromAngles(yaw, pitch)
  const rawWorld = cast(from.x, from.y, from.z, dir.x, dir.y, dir.z, MAX_SHOT_DISTANCE, 0)
  const worldDist = clamp(Number.isFinite(rawWorld) ? rawWorld : MAX_SHOT_DISTANCE, 0, MAX_SHOT_DISTANCE)

  const weakHit = intersectWeakpoint(from, dir, MAX_SHOT_DISTANCE)
  const bodyHit = intersectBody(from, dir, MAX_SHOT_DISTANCE)

  let targetDist = Infinity
  let isWeak = false
  if (weakHit && (!bodyHit || weakHit.enter <= bodyHit.enter)) {
    targetDist = weakHit.enter
    isWeak = true
  } else if (bodyHit) {
    targetDist = bodyHit.enter
    isWeak = false
  }

  if (targetDist <= worldDist) {
    return {
      from,
      to: {
        x: from.x + dir.x * targetDist,
        y: from.y + dir.y * targetDist,
        z: from.z + dir.z * targetDist,
      },
      hit: true,
      weak: isWeak,
      distance: targetDist,
    }
  }

  return {
    from,
    to: {
      x: from.x + dir.x * worldDist,
      y: from.y + dir.y * worldDist,
      z: from.z + dir.z * worldDist,
    },
    hit: false,
    weak: false,
    distance: worldDist,
  }
}

/**
 * Checks whether a melee arc from the attacker's position along `yaw` reaches the training
 * dummy within `reach` and `halfAngle` without passing through intervening obstacles.
 */
export function meleeHit(
  position: CombatPoint,
  yaw: number,
  reach: number,
  halfAngle: number,
  cast: CombatCast,
): boolean {
  if (!Number.isFinite(reach) || reach <= 0 || !Number.isFinite(halfAngle) || halfAngle < 0) {
    return false
  }

  const from = muzzle(position)
  const safeYaw = Number.isFinite(yaw) ? wrapAngle(yaw) : 0
  const clampedHalf = Math.min(Math.PI, halfAngle)

  // Reject strikes swung far above the crown or far below the torso pad.
  const targetY = clamp(from.y, TRAINING.y + PAD_MIN_Y, TRAINING.y + WEAK_TOP)
  const verticalGap = Math.abs(from.y - targetY)
  if (verticalGap > Math.min(reach, MELEE_VERTICAL_REACH)) {
    return false
  }

  const hasClearPath = (target: CombatPoint): boolean => {
    const dx = target.x - from.x
    const dy = target.y - from.y
    const dz = target.z - from.z
    const dist = Math.hypot(dx, dy, dz)
    if (dist <= 1e-4) return true
    if (dist > reach + 1e-5) return false
    const inv = 1 / dist
    const worldDist = cast(from.x, from.y, from.z, dx * inv, dy * inv, dz * inv, dist, 0)
    return worldDist >= dist - 1e-3
  }

  // 1. Direct check on the closest point of the dummy volume within the horizontal cone.
  const closest = closestPointOnDummy(from)
  const cx = closest.x - from.x
  const cy = closest.y - from.y
  const cz = closest.z - from.z
  const closestDist = Math.hypot(cx, cy, cz)
  if (closestDist <= reach) {
    const horiz = Math.hypot(cx, cz)
    if (horiz < 1e-4 || Math.abs(wrapAngle(Math.atan2(-cx, -cz) - safeYaw)) <= clampedHalf) {
      if (hasClearPath(closest)) return true
    }
  }

  // 2. Check the center ray and both cone-boundary rays against the dummy volume within reach.
  const horizToCenter = Math.hypot(TRAINING.x - from.x, TRAINING.z - from.z)
  const strikePitch = Math.atan2(targetY - from.y, Math.max(0.25, horizToCenter))
  const rayYaws = clampedHalf > 1e-5 && clampedHalf < Math.PI
    ? [safeYaw, wrapAngle(safeYaw + clampedHalf), wrapAngle(safeYaw - clampedHalf)]
    : [safeYaw]

  for (let i = 0; i < rayYaws.length; i++) {
    const dir = directionFromAngles(rayYaws[i]!, strikePitch)
    const weakHit = intersectWeakpoint(from, dir, reach)
    const bodyHit = intersectBody(from, dir, reach)
    const enter = weakHit && bodyHit
      ? Math.min(weakHit.enter, bodyHit.enter)
      : (weakHit?.enter ?? bodyHit?.enter ?? Infinity)
    if (enter <= reach) {
      const worldDist = cast(from.x, from.y, from.z, dir.x, dir.y, dir.z, enter, 0)
      if (worldDist >= enter - 1e-3) return true
    }
  }

  return false
}

/**
 * Converts a normalized camera reticle ray into muzzle-originated (yaw, pitch) angles,
 * compensating for over-the-shoulder parallax and applying light reticle-radius forgiveness
 * without ever snapping past obstacles or beyond light reticle bounds.
 */
export function assistAim(
  position: CombatPoint,
  camera: CombatPoint,
  direction: CombatPoint,
  cast: CombatCast,
): { yaw: number; pitch: number; hit: boolean; weak: boolean } {
  const from = muzzle(position)
  const dir = normalizeDirection(direction)
  const baseAngles = anglesFromDirection(dir.x, dir.y, dir.z)

  // Start world convergence from the muzzle plane along the camera ray so geometry behind
  // the character's shoulder never makes the shot aim backward.
  const camToMuzzleProj = (from.x - camera.x) * dir.x + (from.y - camera.y) * dir.y + (from.z - camera.z) * dir.z
  const minT = camToMuzzleProj > 0 ? camToMuzzleProj : 0
  const rayStart: CombatPoint = {
    x: camera.x + dir.x * minT,
    y: camera.y + dir.y * minT,
    z: camera.z + dir.z * minT,
  }

  const rawAhead = cast(rayStart.x, rayStart.y, rayStart.z, dir.x, dir.y, dir.z, MAX_SHOT_DISTANCE, 0)
  const worldAhead = clamp(Number.isFinite(rawAhead) ? rawAhead : MAX_SHOT_DISTANCE, 0, MAX_SHOT_DISTANCE)
  const camWorldLimit = minT + worldAhead

  const aimAtPoint = (target: CombatPoint): { yaw: number; pitch: number; hit: boolean; weak: boolean } => {
    const vx = target.x - from.x
    const vy = target.y - from.y
    const vz = target.z - from.z
    const dist = Math.hypot(vx, vy, vz)
    if (dist < 0.15) {
      const shot = traceShot(position, baseAngles.yaw, baseAngles.pitch, cast)
      return { yaw: baseAngles.yaw, pitch: baseAngles.pitch, hit: shot.hit, weak: shot.weak }
    }
    const angles = anglesFromDirection(vx, vy, vz, baseAngles.yaw)
    const shot = traceShot(position, angles.yaw, angles.pitch, cast)
    return { yaw: angles.yaw, pitch: angles.pitch, hit: shot.hit, weak: shot.weak }
  }

  // 1. Exact reticle ray intersection with weakpoint or body (only if unobstructed along camera ray).
  const weakInterval = intersectWeakpoint(rayStart, dir, worldAhead)
  const bodyInterval = intersectBody(rayStart, dir, worldAhead)

  if (weakInterval && (!bodyInterval || weakInterval.enter <= bodyInterval.enter)) {
    const midT = 0.5 * (weakInterval.enter + weakInterval.exit)
    const midPoint: CombatPoint = {
      x: rayStart.x + dir.x * midT,
      y: rayStart.y + dir.y * midT,
      z: rayStart.z + dir.z * midT,
    }
    const direct = aimAtPoint(midPoint)
    if (direct.hit && direct.weak) return direct

    // If a close-range bottom-edge chord grazed the body top, nudge slightly inward toward crown center.
    if (direct.hit && !direct.weak) {
      const weakCenter: CombatPoint = {
        x: TRAINING.x,
        y: TRAINING.y + TRAINING.weakHeight,
        z: TRAINING.z,
      }
      const nudged: CombatPoint = {
        x: 0.5 * (midPoint.x + weakCenter.x),
        y: 0.5 * (midPoint.y + weakCenter.y),
        z: 0.5 * (midPoint.z + weakCenter.z),
      }
      const refined = aimAtPoint(nudged)
      if (refined.hit && refined.weak) return refined
    }
    return direct
  }

  if (bodyInterval) {
    const midT = 0.5 * (bodyInterval.enter + bodyInterval.exit)
    const midPoint: CombatPoint = {
      x: rayStart.x + dir.x * midT,
      y: rayStart.y + dir.y * midT,
      z: rayStart.z + dir.z * midT,
    }
    return aimAtPoint(midPoint)
  }

  // 2. Light reticle-radius forgiveness on weakpoint, then body, strictly honoring occlusion.
  if (worldAhead > 0.1) {
    const weakCenter: CombatPoint = {
      x: TRAINING.x,
      y: TRAINING.y + TRAINING.weakHeight,
      z: TRAINING.z,
    }
    const toWeakT = (weakCenter.x - rayStart.x) * dir.x
      + (weakCenter.y - rayStart.y) * dir.y
      + (weakCenter.z - rayStart.z) * dir.z
    if (toWeakT > 0 && toWeakT <= worldAhead) {
      const rx = rayStart.x + dir.x * toWeakT
      const ry = rayStart.y + dir.y * toWeakT
      const rz = rayStart.z + dir.z * toWeakT
      const offX = rx - weakCenter.x
      const offY = ry - weakCenter.y
      const offZ = rz - weakCenter.z
      const distToCenter = Math.hypot(offX, offY, offZ)
      const weakPad = clamp(toWeakT * 0.015, 0.04, 0.11)
      if (distToCenter <= TRAINING.weakRadius + weakPad) {
        const pull = distToCenter > 1e-6 ? (TRAINING.weakRadius * 0.85) / distToCenter : 0
        const assistPt: CombatPoint = {
          x: weakCenter.x + offX * pull,
          y: weakCenter.y + offY * pull,
          z: weakCenter.z + offZ * pull,
        }
        const assisted = aimAtPoint(assistPt)
        if (assisted.hit && assisted.weak) return assisted
      }
    }

    const bodyCenter: CombatPoint = {
      x: TRAINING.x,
      y: TRAINING.y + TRAINING.bodyHeight,
      z: TRAINING.z,
    }
    const toBodyT = (bodyCenter.x - rayStart.x) * dir.x
      + (bodyCenter.y - rayStart.y) * dir.y
      + (bodyCenter.z - rayStart.z) * dir.z
    if (toBodyT > -1.0 && toBodyT - 1.0 <= worldAhead) {
      const tLo = Math.max(0, toBodyT - 1.2)
      const tHi = toBodyT + 1.2
      if (tHi > tLo) {
        const lo = toDummyLocal(rayStart)
        const ld = toDummyLocalDir(dir)
        const discClosest = closestRayToLocalConvex(lo, ld, tLo, tHi, closestPointOnDiscLocal)
        const padClosest = closestRayToLocalConvex(lo, ld, tLo, tHi, closestPointOnPadLocal)
        const best = discClosest.distance <= padClosest.distance ? discClosest : padClosest
        const bodyPad = clamp(best.t * 0.018, 0.05, 0.14)
        if (best.t <= worldAhead + 1e-3 && best.distance <= bodyPad) {
          // Nudge slightly inward from the surface point so the muzzle ray enters cleanly.
          const ix = bodyCenter.x - best.point.x
          const iy = bodyCenter.y - best.point.y
          const iz = bodyCenter.z - best.point.z
          const iLen = Math.hypot(ix, iy, iz)
          const nudge = iLen > 1e-6 ? Math.min(0.05, iLen * 0.25) / iLen : 0
          const assistPt: CombatPoint = {
            x: best.point.x + ix * nudge,
            y: best.point.y + iy * nudge,
            z: best.point.z + iz * nudge,
          }
          const assisted = aimAtPoint(assistPt)
          if (assisted.hit) return assisted
        }
      }
    }
  }

  // 3. No target hit (or target occluded): converge on the unobstructed world point along the camera ray.
  if (worldAhead < 0.2 || camWorldLimit <= minT + 0.2) {
    const shot = traceShot(position, baseAngles.yaw, baseAngles.pitch, cast)
    return { yaw: baseAngles.yaw, pitch: baseAngles.pitch, hit: shot.hit, weak: shot.weak }
  }

  const worldPoint: CombatPoint = {
    x: rayStart.x + dir.x * worldAhead,
    y: rayStart.y + dir.y * worldAhead,
    z: rayStart.z + dir.z * worldAhead,
  }
  const forwardDot = (worldPoint.x - from.x) * dir.x
    + (worldPoint.y - from.y) * dir.y
    + (worldPoint.z - from.z) * dir.z
  if (forwardDot <= 0.15) {
    const shot = traceShot(position, baseAngles.yaw, baseAngles.pitch, cast)
    return { yaw: baseAngles.yaw, pitch: baseAngles.pitch, hit: shot.hit, weak: shot.weak }
  }

  return aimAtPoint(worldPoint)
}
