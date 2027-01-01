import assert from 'node:assert/strict'
import test from 'node:test'
import {
  INPUTS_PER_TICK,
  Movement,
  SPAWN,
  buildArena,
  groundHeight,
  initPhysics,
  isInputFrame,
  type MoveInput,
  type SelfSync,
} from '@calyx/shared'
import {
  MAX_PENDING_FRAMES,
  Predictor,
  TELEPORT_SNAP_DISTANCE,
  normalizeInputFrame,
  wrapAngle,
  type InputBatch,
} from '../src/net/predict'

function makeInput(overrides: Partial<MoveInput> = {}): MoveInput {
  return {
    x: 0,
    z: 0,
    cameraYaw: 0,
    sprint: false,
    jump: false,
    dodge: false,
    ...overrides,
  }
}

function createSettledPair() {
  const arena = buildArena()
  const spawn = { ...SPAWN, y: groundHeight(SPAWN.x, SPAWN.z) + 0.05 }
  const clientPlayer = new Movement(arena, spawn)
  const serverPlayer = new Movement(arena, spawn)
  const idle = makeInput()
  for (let i = 0; i < 30 && !serverPlayer.state.grounded; i++) {
    serverPlayer.step(idle)
  }
  clientPlayer.restore(serverPlayer.save())
  return { clientPlayer, serverPlayer }
}

test('normalizeInputFrame clamps diagonal > 1, preserves walk < 1, wraps yaw and passes isInputFrame', () => {
  const diag = normalizeInputFrame(
    makeInput({ x: 1, z: 1, cameraYaw: Math.PI * 3.5, sprint: true }),
    1,
  )
  assert.ok(isInputFrame(diag))
  assert.ok(Math.abs(Math.hypot(diag.x, diag.z) - 1) < 1e-12)
  assert.ok(diag.cameraYaw >= -Math.PI && diag.cameraYaw < Math.PI)
  assert.ok(Math.abs(diag.cameraYaw - -Math.PI / 2) < 1e-12)

  const walk = normalizeInputFrame(makeInput({ x: 0, z: -1 / 3, cameraYaw: -Math.PI * 5 }), 2)
  assert.ok(isInputFrame(walk))
  assert.ok(Math.abs(Math.hypot(walk.x, walk.z) - 1 / 3) < 1e-12)
  assert.ok(Math.abs(Math.abs(walk.cameraYaw) - Math.PI) < 1e-12)

  const dirty = normalizeInputFrame(
    makeInput({ x: Number.NaN, z: Number.POSITIVE_INFINITY, cameraYaw: Number.NaN }),
    3,
  )
  assert.ok(isInputFrame(dirty))
  assert.equal(dirty.x, 0)
  assert.equal(dirty.z, 0)
  assert.equal(dirty.cameraYaw, 0)
  assert.equal(wrapAngle(Math.PI), -Math.PI)
})

test('prediction stays idle until initial self, batches every 3 frames, and matches authoritative Movement with zero drift', async () => {
  await initPhysics()
  const { clientPlayer, serverPlayer } = createSettledPair()
  try {
    const predictor = new Predictor(clientPlayer)
    const batches: InputBatch[] = []

    // Before first self: step keeps player completely idle and emits no batches.
    const startX = clientPlayer.state.x
    const startZ = clientPlayer.state.z
    assert.equal(predictor.step(makeInput({ z: -1, sprint: true }), b => batches.push(b)), null)
    assert.equal(clientPlayer.state.x, startX)
    assert.equal(clientPlayer.state.z, startZ)
    assert.equal(batches.length, 0)

    // Initial self unlocks prediction and snaps cleanly.
    const initResult = predictor.reconcile({
      id: 'p1',
      tick: 1,
      epoch: 1,
      ack: 0,
      state: serverPlayer.save(),
      outfit: { crown: false, guards: false },
    })
    assert.equal(initResult.applied, true)
    assert.equal(initResult.snapped, true)
    assert.equal(predictor.isReady, true)

    // Simulate 100ms RTT (2 server ticks of in-flight batches) across jog, sprint, jump and dodge.
    const inFlight: InputBatch[] = []
    let serverAck = 0
    let serverTick = 1
    let reconcileCount = 0
    let snapCount = 0

    for (let tick60 = 0; tick60 < 90; tick60++) {
      const input = makeInput({
        x: tick60 > 30 ? 0.6 : 0,
        z: -1,
        cameraYaw: 0.4 + tick60 * 0.05,
        sprint: tick60 < 45,
        jump: tick60 === 12,
        dodge: tick60 === 60,
      })

      const frame = predictor.step(input, batch => {
        batches.push(batch)
        inFlight.push(batch)
      })
      assert.ok(frame)
      assert.equal(frame.seq, tick60 + 1)

      // Every 3 client ticks (20Hz), server processes a delayed batch from 2 ticks ago.
      if ((tick60 + 1) % INPUTS_PER_TICK === 0) {
        serverTick++
        if (inFlight.length >= 2) {
          const batch = inFlight.shift()!
          assert.equal(batch.epoch, 1)
          assert.equal(batch.frames.length, INPUTS_PER_TICK)
          for (const f of batch.frames) {
            assert.ok(isInputFrame(f))
            assert.equal(f.seq, serverAck + 1)
            serverPlayer.step(f)
            serverAck = f.seq
          }
        }
        const res = predictor.reconcile({
          id: 'p1',
          tick: serverTick,
          epoch: 1,
          ack: serverAck,
          state: serverPlayer.save(),
          outfit: { crown: false, guards: false },
        })
        assert.equal(res.applied, true)
        if (res.reconciled) reconcileCount++
        if (res.snapped) snapCount++
      }
    }

    // Drain remaining in-flight batches on server and confirm exact final match.
    while (inFlight.length > 0) {
      const batch = inFlight.shift()!
      for (const f of batch.frames) {
        serverPlayer.step(f)
        serverAck = f.seq
      }
    }
    const finalRes = predictor.reconcile({
      id: 'p1',
      tick: ++serverTick,
      epoch: 1,
      ack: serverAck,
      state: serverPlayer.save(),
      outfit: { crown: false, guards: false },
    })
    assert.equal(finalRes.reconciled, false)
    assert.equal(reconcileCount, 0)
    assert.equal(snapCount, 0)
    assert.equal(predictor.pendingCount, 0)
    assert.ok(Math.hypot(clientPlayer.state.x - serverPlayer.state.x, clientPlayer.state.z - serverPlayer.state.z) < 1e-6)
  } finally {
    clientPlayer.dispose()
    serverPlayer.dispose()
  }
})

test('material drift triggers deterministic replay and smooth convergence, while large teleport snaps', async () => {
  await initPhysics()
  const { clientPlayer, serverPlayer } = createSettledPair()
  try {
    const predictor = new Predictor(clientPlayer)
    predictor.reconcile({
      id: 'p1',
      tick: 1,
      epoch: 1,
      ack: 0,
      state: serverPlayer.save(),
      outfit: { crown: false, guards: false },
    })

    // Predict 6 frames forward locally (seqs 1..6).
    const sent: InputBatch[] = []
    for (let i = 0; i < 6; i++) {
      predictor.step(makeInput({ z: -1, sprint: true }), b => sent.push(b))
    }
    assert.equal(sent.length, 2)
    assert.equal(predictor.pendingCount, 6)

    // Advance authoritative server through seqs 1..3, then inject a 0.25m lateral server perturbation.
    for (const f of sent[0].frames) serverPlayer.step(f)
    const perturbed = { ...serverPlayer.save() }
    perturbed.x += 0.25
    perturbed.bodyX += 0.25
    serverPlayer.restore(perturbed)

    const beforeDisplayX = clientPlayer.state.x
    const res = predictor.reconcile({
      id: 'p1',
      tick: 2,
      epoch: 1,
      ack: 3,
      state: perturbed,
      outfit: { crown: false, guards: false },
    })

    assert.equal(res.applied, true)
    assert.equal(res.reconciled, true)
    assert.equal(res.snapped, false)
    assert.equal(res.replayed, 3)
    assert.ok(res.drift > 0.2 && res.drift < 0.3)
    // Visual pose should NOT pop instantly on the reconciliation frame.
    assert.ok(Math.abs(clientPlayer.state.x - beforeDisplayX) < 1e-6)

    // Advance both server and client with idle ticks so visual smoothing converges cleanly.
    for (const f of sent[1].frames) serverPlayer.step(f)
    const idle = makeInput()
    for (let i = 0; i < 20; i++) {
      predictor.step(idle, () => {})
      serverPlayer.step(idle)
    }
    assert.ok(Math.abs(clientPlayer.state.x - serverPlayer.state.x) < 0.01)

    // Now simulate a large teleport (> TELEPORT_SNAP_DISTANCE): must snap immediately.
    const tele = { ...serverPlayer.save() }
    tele.x += TELEPORT_SNAP_DISTANCE + 2
    tele.bodyX += TELEPORT_SNAP_DISTANCE + 2
    const snapRes = predictor.reconcile({
      id: 'p1',
      tick: 30,
      epoch: 1,
      ack: predictor.ack,
      state: tele,
      outfit: { crown: false, guards: false },
    })
    assert.equal(snapRes.applied, true)
    assert.equal(snapRes.snapped, true)
    assert.ok(Math.abs(clientPlayer.state.x - tele.x) < 1.0)
  } finally {
    clientPlayer.dispose()
    serverPlayer.dispose()
  }
})

test('epoch bumps flush pending frames, ignore stale epochs, and pending queue stays bounded', async () => {
  await initPhysics()
  const { clientPlayer, serverPlayer } = createSettledPair()
  try {
    const predictor = new Predictor(clientPlayer, 12)
    const cp0 = serverPlayer.save()
    const sync = (epoch: number, ack: number): SelfSync => ({
      id: 'p1',
      tick: 1,
      epoch,
      ack,
      state: cp0,
      outfit: { crown: false, guards: false },
    })

    predictor.reconcile(sync(1, 0))
    for (let i = 0; i < 30; i++) {
      predictor.step(makeInput({ z: -1 }), () => {})
    }
    assert.equal(predictor.pendingCount, 12)
    assert.ok(MAX_PENDING_FRAMES >= 12)

    // Request reset: stops emitting old-epoch frames and ignores old-epoch self ticks.
    predictor.requestReset()
    assert.equal(predictor.step(makeInput({ z: -1 }), () => {}), null)
    assert.equal(predictor.reconcile(sync(1, 30)).applied, false)

    // Server replies with epoch 2, ack 0: flushes queue, snaps, and restarts seq at 1.
    const bump = predictor.reconcile(sync(2, 0))
    assert.equal(bump.applied, true)
    assert.equal(bump.snapped, true)
    assert.equal(predictor.currentEpoch, 2)
    assert.equal(predictor.pendingCount, 0)

    // Late epoch 1 packet is rejected.
    assert.equal(predictor.reconcile(sync(1, 1)).applied, false)

    const nextFrame = predictor.step(makeInput({ x: 1 }), () => {})
    assert.ok(nextFrame)
    assert.equal(nextFrame.seq, 1)
  } finally {
    clientPlayer.dispose()
    serverPlayer.dispose()
  }
})
