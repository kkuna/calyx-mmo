import type * as THREE from 'three'
import { BEACONS, type Arena } from '@calyx/shared'
import { buildGrass, buildMotes, buildPines, buildWildflowers, FLORA_DIALS } from './flora'
import { makeNoiseTexture, Scope, SUN } from './kit'
import type { Quality, Shared } from './kit'
import { buildPennants, buildRuins } from './masonry'
import { buildBeacons, buildRelay } from './relay'
import { buildGround, buildMountains, paintMask } from './terrain'
import { buildCreek } from './water'

export interface World {
  /** Bit i of `beaconMask` is set once BEACONS[i] has been touched. Allocation-free. */
  update(timeSeconds: number, deltaSeconds: number, beaconMask: number): void
  setQuality(quality: Quality): void
  dispose(): void
}

/** Dresses the shared arena as the Emerald Reach vale. Lighting, sky and fog belong to the renderer. */
export function createWorld(scene: THREE.Scene, arena: Arena): World {
  const scope = new Scope(), { layout } = arena
  scope.root.name = 'vale'
  const shared: Shared = { uTime: { value: 0 }, uNoise: { value: scope.own(makeNoiseTexture()) }, uSun: { value: SUN.clone() } }
  const mask = paintMask(layout)
  scope.own(mask.texture)
  const dials = { ...FLORA_DIALS.high }

  buildGround(scope, shared, mask, layout, arena.vertices, arena.indices)
  buildMountains(scope, shared)
  buildCreek(scope, shared, mask, layout)
  buildRuins(scope, shared, layout)
  buildPennants(scope, shared, layout)
  buildGrass(scope, shared, mask, layout, dials)
  const thinFlowers = buildWildflowers(scope, shared, mask, layout)
  const thinForest = buildPines(scope, shared, layout)
  const motes = buildMotes(scope, shared)
  const animateRelay = buildRelay(scope, shared, layout)
  const animateBeacons = buildBeacons(scope, shared)

  // Only animated groups need their matrices refreshed each frame.
  scope.root.updateMatrixWorld(true)
  scope.root.traverse((o) => { if ((o as THREE.Mesh).isMesh && o.parent === scope.root) o.matrixAutoUpdate = false })
  scene.add(scope.root)

  const everyBeacon = (1 << BEACONS.length) - 1
  return {
    update(timeSeconds, deltaSeconds, beaconMask) {
      shared.uTime.value = timeSeconds
      let touched = 0
      for (let m = beaconMask & everyBeacon; m; m &= m - 1) touched++
      animateRelay(timeSeconds, deltaSeconds, touched)
      animateBeacons(timeSeconds, deltaSeconds, beaconMask)
    },
    setQuality(quality) {
      Object.assign(dials, FLORA_DIALS[quality])
      thinFlowers(dials)
      thinForest(dials)
      motes.visible = quality !== 'low'
    },
    dispose() { scope.dispose() },
  }
}
