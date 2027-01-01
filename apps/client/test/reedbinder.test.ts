import assert from 'node:assert/strict'
import test from 'node:test'
import { Vector3 } from 'three'
import { groundHeight, REEDBINDER_SITE } from '@calyx/shared'
import { Behaviour } from '../src/entities/reedbinder/behaviour'
import { ANKLE_HEIGHT, B, FOOT, LEGS, LEN, legBone, Rig } from '../src/entities/reedbinder/rig'

test('the Reedbinder lifts its tines, tracks the visitor, then resumes its work with feet planted', () => {
  const site = REEDBINDER_SITE
  const c = Math.cos(site.yaw), s = Math.sin(site.yaw)
  const bed = LEGS.map(({ footX, footZ }) =>
    groundHeight(site.x + footX * c + footZ * s, site.z - footX * s + footZ * c) - site.waterLevel)
  const point = new Vector3()
  for (const rate of [30, 120]) {
    const mind = new Behaviour(), rig = new Rig(bed)
    const advance = (seconds: number, x: number, z: number) => {
      let lowest = Infinity
      for (let frame = 0; frame < seconds * rate; frame++) {
        mind.update(1 / rate, x, z, 1.8)
        rig.solve(mind.pose)
        const tip = point.set(LEN.tine, 0, 0).applyMatrix4(rig.bones[B.tineA])
        lowest = Math.min(lowest, tip.y)
        for (const [i, leg] of LEGS.entries()) {
          point.setFromMatrixPosition(rig.bones[legBone(i, FOOT)])
          assert.ok(Math.hypot(point.x - leg.footX, point.y - bed[i] - ANKLE_HEIGHT, point.z - leg.footZ) < 1e-4)
        }
      }
      return lowest
    }
    assert.ok(advance(5, 0, 12) < 0, 'tip should dip below the water')
    advance(3, 1, 3)
    assert.ok(mind.attention > 0.98)
    assert.ok(mind.pose.jz > 0.3)
    assert.ok(advance(3, 1, -3) > 1, 'tines must clear the work while looking around')
    assert.ok(mind.pose.jz < -0.3)
    advance(2, 1, -7)
    assert.ok(mind.attention > 0.98, 'stepping just outside the approach range should not reset the animation')
    assert.ok(advance(12, 1, -13) < 0, 'tip should return to the water after the visitor has left')
    assert.ok(mind.attention < 0.01)
  }
})
