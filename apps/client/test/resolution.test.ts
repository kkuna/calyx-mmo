import assert from 'node:assert/strict'
import test from 'node:test'
import { ResolutionGovernor } from '../src/engine/view/resolutionGovernor'

function simulation() {
  const governor = new ResolutionGovernor()
  let clock = 10
  governor.tick(clock)
  return {
    governor,
    advance(frames: number, interval: number) {
      let changes = 0
      for (let i = 0; i < frames; i++) if (governor.tick(clock += interval)) changes++
      return changes
    },
  }
}

test('the view keeps its resolution after a tab switch or on a capped display', () => {
  const { governor, advance } = simulation()
  assert.equal(advance(100, 16), 0)
  assert.equal(advance(1, 10_000), 0)
  assert.equal(advance(100, 16), 0)
  governor.reset()
  advance(1, 16)
  assert.equal(advance(48, 25), 1)
  assert.ok(governor.scale < 1)
  // A lower resolution made no difference, so go back to full and stop oscillating.
  assert.equal(advance(480, 25), 1)
  assert.equal(governor.scale, 1)
})

test('the view lowers resolution under sustained load and restores it after recovery', () => {
  const { governor, advance } = simulation()
  assert.equal(advance(48, 25), 1)
  const reduced = governor.scale
  assert.ok(reduced < 1)
  assert.equal(advance(300, 16), 0)
  assert.equal(governor.scale, reduced)
  assert.equal(advance(1200, 16), 1)
  assert.equal(governor.scale, 1)
})
