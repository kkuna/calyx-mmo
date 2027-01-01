import * as THREE from 'three'
import { groundHeight } from '@calyx/shared'
import { Behaviour } from './reedbinder/behaviour'
import { clamp, lerp, makeRandom } from './reedbinder/forge'
import { createReedbinderMaterial } from './reedbinder/materials'
import { buildReedbinder } from './reedbinder/model'
import { B, LEGS, LEN, neutral, Rig, TARSUS, legBone } from './reedbinder/rig'
import { Disturbance } from './reedbinder/water'

export interface ReedbinderSite {
  x: number
  z: number
  /** Turn about +Y. At 0 the machine faces +X. */
  yaw: number
  waterLevel: number
}
export interface Reedbinder {
  /** The mixer samples the same pose that moves the spool and tines. */
  readonly attention: number
  readonly effort: number
  /** Player coordinates are world space. Allocation-free. */
  update(time: number, dt: number, playerX: number, playerZ: number): void
  dispose(): void
}

const MAX_DT = 0.05
const PLAYER_HEIGHT = 1.8
/** Past this many metres bolts and bindings are smaller than a pixel and are not drawn. */
const DETAIL_RANGE = 17

/**
 * The Reedbinder: a bank-repair machine that straddles the creek and stitches reed mats with copper
 * thread. One skinned machine plus its rings and droplets: three draw calls and one shadow caster.
 */
export function createReedbinder(scene: THREE.Scene, site: ReedbinderSite): Reedbinder {
  const root = new THREE.Group()
  root.name = 'Reedbinder'
  root.position.set(site.x, site.waterLevel, site.z)
  root.rotation.y = site.yaw
  const c = Math.cos(site.yaw), s = Math.sin(site.yaw)

  const rig = new Rig(LEGS.map((leg) =>
    groundHeight(site.x + leg.footX * c + leg.footZ * s, site.z - leg.footX * s + leg.footZ * c) - site.waterLevel))
  rig.solve(neutral())
  const { geometry, bold } = buildReedbinder(rig.bones), whole = geometry.index!.count, paint = createReedbinderMaterial()
  const bones = rig.bones.map((matrix) => {
    const bone = new THREE.Bone()
    bone.matrixAutoUpdate = false
    bone.matrix = matrix // the rig writes straight into the scene graph
    return bone
  })
  const skeleton = new THREE.Skeleton(bones, rig.bones.map((matrix) => matrix.clone().invert()))
  const machine = new THREE.SkinnedMesh(geometry, paint.material)
  machine.name = 'reedbinder-machine'
  machine.castShadow = machine.receiveShadow = true
  // Covers every reachable pose, so nothing has to re-measure the skin.
  machine.boundingSphere = new THREE.Sphere(new THREE.Vector3(0.35, 1.05, 0), 2.75)
  machine.add(...bones)
  machine.bind(skeleton, new THREE.Matrix4())
  const water = new Disturbance()
  root.add(machine, water.rings, water.drops)
  scene.add(root)

  const mind = new Behaviour(), random = makeRandom(0x91c3), tip = new THREE.Vector3(), part = new THREE.Vector3()
  let before = 1, wet = 0, drip = 0, churn = 0, lap = 0.4, lapLeg = 0, disposed = false

  /** Rings and drips follow the real tine tips, so they stay true when work is interrupted. */
  function touchWater(dt: number): void {
    tip.set(LEN.tine, 0, 0).applyMatrix4(rig.bones[B.tineA]!)
    part.set(LEN.tine, 0, 0).applyMatrix4(rig.bones[B.tineB]!)
    const x = (tip.x + part.x) / 2, y = Math.min(tip.y, part.y), z = (tip.z + part.z) / 2
    if (before >= 0 && y < 0) {
      water.ripple(x, z, 0.0125, 0.52, 0.036, 2.4)
      water.scatter(x, 0.015, z, 4, 0.32, 0.9)
      churn = 0.35
    } else if (before < 0 && y >= 0) {
      water.ripple(x, z, 0.0105, 0.44, 0.032, 2.3)
      water.scatter(x, 0.02, z, 3, 0.2, 0.6)
      drip = 0
    }
    if (y < 0) {
      wet = 1
      churn -= dt
      if (churn <= 0) {
        churn = lerp(1.1, 0.55, mind.effort) * lerp(0.85, 1.15, random())
        water.ripple(x, z, lerp(0.004, 0.0085, mind.effort), 0.42, 0.028, 2)
      }
    } else if (wet > 0.02) {
      wet *= Math.exp(-dt * 0.85)
      drip -= dt * (wet * wet * 17 + mind.flick * 34)
      if (drip <= 0) {
        drip = lerp(0.6, 1.4, random())
        // Water gathers along the tines and lets go near the ends.
        const k = random() ** 2 * 0.28, source = random() < 0.5 ? B.tineA : B.tineB, fling = mind.flick * 0.9
        part.set(LEN.tine - k, 0, 0).applyMatrix4(rig.bones[source]!)
        water.drip(part.x, part.y, part.z, (random() - 0.5) * fling, fling * 0.5 * random(), (random() - 0.5) * 2 * fling, lerp(0.0032, 0.0062, random()))
      }
    }
    before = y

    // The creek laps at whichever shank the chassis has just leaned on.
    lap -= dt
    if (lap > 0) return
    lap = lerp(0.5, 0.95, random())
    lapLeg = (lapLeg + 1 + Math.floor(random() * 3)) % LEGS.length
    const shank = rig.bones[legBone(lapLeg, TARSUS)]!.elements
    const t = -shank[13]! / (shank[1]! || -1)
    water.ripple(shank[12]! + shank[0]! * t, shank[14]! + shank[2]! * t, 0.0042, 0.3, 0.026, 1.9, 0, 0.03)
  }

  function pose(dt: number, playerX: number, playerZ: number): void {
    const dx = playerX - site.x, dz = playerZ - site.z, present = Number.isFinite(dx + dz)
    const top = present ? groundHeight(playerX, playerZ) - site.waterLevel + PLAYER_HEIGHT : 0
    mind.update(dt, present ? dx * c - dz * s : 1e3, present ? dx * s + dz * c : 1e3, top)
    rig.solve(mind.pose)
    for (let i = 0; i < bones.length; i++) bones[i]!.matrixWorldNeedsUpdate = true
  }
  // Settle the springs so the first visible frame is already mid-task.
  for (let i = 0; i < 90; i++) pose(1 / 30, Infinity, Infinity)

  return {
    get attention() { return mind.attention },
    get effort() { return mind.effort },
    update(time, rawDt, playerX, playerZ) {
      if (disposed) return
      const dt = clamp(Number.isFinite(rawDt) ? rawDt : 0, 0, MAX_DT)
      pose(dt, playerX, playerZ)
      const away = Math.hypot(playerX - site.x, playerZ - site.z)
      geometry.setDrawRange(0, away > DETAIL_RANGE ? bold : whole)
      water.update(dt)
      touchWater(dt)
      paint.time.value = time % 3600
      paint.pulse.value = 0.85 + 0.4 * mind.attention + 0.15 * mind.effort
    },
    dispose() {
      if (disposed) return
      disposed = true
      root.removeFromParent()
      geometry.dispose()
      paint.dispose()
      skeleton.dispose()
      water.dispose()
      root.clear()
    },
  }
}
