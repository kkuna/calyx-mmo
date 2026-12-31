import assert from 'node:assert/strict'
import test from 'node:test'
import { RelayTrail } from '../src/trail'

test('the compass follows the nearest unvisited relay, independent of visit order', () => {
  const trail = new RelayTrail([{ x: -8, z: 0 }, { x: 5, z: 0 }, { x: 0, z: -10 }])
  assert.equal(trail.visit(0, 0), false)
  assert.equal(trail.bearing, -Math.PI / 2)
  assert.equal(trail.distance, 5)
  assert.equal(trail.target, 1)
  assert.equal(trail.visit(3, 0), true)
  assert.equal(trail.mask, 2)
  assert.equal(trail.visit(5, 0), false)
  assert.equal(trail.collected, 1)
  assert.equal(trail.visit(0, -10), true)
  assert.equal(trail.mask, 6)
  assert.equal(trail.target, 0)
  assert.equal(trail.visit(-8, 0), true)
  assert.ok(trail.complete)
  assert.equal(trail.target, -1)
  assert.equal(trail.distance, 0)
  assert.equal(trail.visit(-8, 0), false)
  trail.reset()
  assert.equal(trail.mask, 0)
  assert.equal(trail.collected, 0)
  assert.equal(trail.visit(-8, 0), true)
})
