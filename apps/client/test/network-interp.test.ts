import assert from 'node:assert/strict'
import test from 'node:test'
import type { Peer } from '@calyx/shared'
import {
  INTERP_DELAY_MS,
  MAX_SNAPSHOTS_PER_PEER,
  PeerInterpolator,
  REMOTE_SNAP_DISTANCE,
} from '../src/net/interpolate'

function makePeer(id: string, overrides: Partial<Peer> = {}): Peer {
  return {
    id,
    name: id,
    online: true,
    x: 0,
    y: 0,
    z: 0,
    yaw: 0,
    speed: 0,
    verticalSpeed: 0,
    grounded: true,
    roll: -1,
    stamina: 100,
    crown: false,
    guards: false,
    ...overrides,
  }
}

test('samples online remotes at ~100ms interpolation delay and excludes self and offline peers', () => {
  const interp = new PeerInterpolator(INTERP_DELAY_MS)
  interp.setSelfId('self')

  interp.syncPeers([
    makePeer('self', { x: 99 }),
    makePeer('ada', { x: 0, z: 0, speed: 4.5, crown: false }),
    makePeer('ben', { x: 5, online: false }),
  ], 1000, 1)

  interp.syncPeers([
    makePeer('self', { x: 100 }),
    makePeer('ada', { x: 0.8, z: -0.4, speed: 8.0, crown: true }),
    makePeer('ben', { x: 5, online: false }),
  ], 1100, 3)

  assert.equal(interp.peers.has('self'), false)
  assert.equal(interp.peers.has('ada'), true)
  assert.equal(interp.peers.has('ben'), true)

  // At nowMs = 1150, renderTime = 1050 => midpoint (t = 0.5) between t=1000 and t=1100.
  const sampled = interp.sample(1150)
  assert.equal(sampled.length, 1)
  assert.equal(sampled[0].id, 'ada')
  assert.ok(Math.abs(sampled[0].x - 0.4) < 1e-6)
  assert.ok(Math.abs(sampled[0].z - -0.2) < 1e-6)
  assert.ok(Math.abs(sampled[0].speed - 6.25) < 1e-6)
  assert.equal(sampled[0].crown, true)

  // Later sample clamps cleanly to latest snapshot without runaway extrapolation.
  const clamped = interp.sample(2000)
  assert.equal(clamped.length, 1)
  assert.equal(clamped[0].x, 0.8)
  assert.equal(clamped[0].z, -0.4)
})

test('interpolates yaw along shortest wrapped arc across the +/-PI seam', () => {
  const interp = new PeerInterpolator(100)

  // +3.0 rad -> -3.0 rad: shortest arc is +0.283 rad crossing +PI/-PI, NOT through 0.
  interp.upsertPeer(makePeer('p1', { yaw: 3.0 }), 1000, 1)
  interp.upsertPeer(makePeer('p1', { yaw: -3.0 }), 1100, 3)

  const mid = interp.sample(1150)[0]
  assert.ok(Math.abs(Math.abs(mid.yaw) - Math.PI) < 1e-5, `expected near +/-PI, got ${mid.yaw}`)

  // Reverse direction: -3.0 rad -> +3.0 rad also crosses +/-PI cleanly.
  interp.upsertPeer(makePeer('p2', { yaw: -3.0 }), 1000, 1)
  interp.upsertPeer(makePeer('p2', { yaw: 3.0 }), 1100, 3)

  const mid2 = interp.sample(1150).find(p => p.id === 'p2')!
  assert.ok(Math.abs(Math.abs(mid2.yaw) - Math.PI) < 1e-5, `expected near +/-PI, got ${mid2.yaw}`)
})

test('handles roll transitions without invalid negative interpolation and snaps across teleports', () => {
  const interp = new PeerInterpolator(100)

  interp.upsertPeer(makePeer('r1', { roll: -1 }), 1000, 1)
  interp.upsertPeer(makePeer('r1', { roll: 0.4 }), 1100, 3)
  assert.equal(interp.sample(1125)[0].roll, -1)
  assert.ok(interp.sample(1175)[0].roll >= 0)

  interp.upsertPeer(makePeer('r2', { roll: 0.8 }), 1000, 1)
  interp.upsertPeer(makePeer('r2', { roll: -1 }), 1100, 3)
  assert.ok(interp.sample(1125).find(p => p.id === 'r2')!.roll >= 0.8)
  assert.equal(interp.sample(1175).find(p => p.id === 'r2')!.roll, -1)

  // Teleport > REMOTE_SNAP_DISTANCE snaps rather than sliding across the map.
  interp.upsertPeer(makePeer('tp', { x: 0 }), 1000, 1)
  interp.upsertPeer(makePeer('tp', { x: REMOTE_SNAP_DISTANCE + 5 }), 1100, 3)
  const beforeMid = interp.sample(1125).find(p => p.id === 'tp')!
  const afterMid = interp.sample(1175).find(p => p.id === 'tp')!
  assert.equal(beforeMid.x, 0)
  assert.equal(afterMid.x, REMOTE_SNAP_DISTANCE + 5)
})

test('handles peer add/remove, offline return, same-tick deduplication, and bounded snapshot buffers', () => {
  const interp = new PeerInterpolator(100, MAX_SNAPSHOTS_PER_PEER)

  // Same-tick upsert replaces in place instead of duplicating.
  interp.upsertPeer(makePeer('a', { x: 1 }), 1000, 5)
  interp.upsertPeer(makePeer('a', { x: 1.5 }), 1000.2, 5)
  assert.equal(interp.snapshotCount('a'), 1)

  // Push more than MAX_SNAPSHOTS_PER_PEER snapshots without sampling: queue stays bounded.
  for (let i = 1; i <= MAX_SNAPSHOTS_PER_PEER + 10; i++) {
    interp.upsertPeer(makePeer('a', { x: i }), 1000 + i * 50, 5 + i)
  }
  assert.equal(interp.snapshotCount('a'), MAX_SNAPSHOTS_PER_PEER)

  // Offline -> online resets track so peer snaps to return location instead of sliding.
  interp.upsertPeer(makePeer('a', { x: 50, online: false }), 3000, 50)
  assert.equal(interp.sample(3100).length, 0)
  interp.upsertPeer(makePeer('a', { x: 80, online: true }), 3200, 54)
  assert.equal(interp.snapshotCount('a'), 1)
  assert.equal(interp.sample(3300)[0].x, 80)

  // Sync without 'a' evicts it completely.
  interp.syncPeers([makePeer('b', { x: 2 })], 3300, 56)
  assert.equal(interp.peers.has('a'), false)
  assert.equal(interp.peers.has('b'), true)
  interp.removePeer('b')
  assert.equal(interp.peers.size, 0)
  assert.equal(interp.sample(3400).length, 0)
})
