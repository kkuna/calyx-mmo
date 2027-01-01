import assert from 'node:assert/strict'
import http from 'node:http'
import { describe, it } from 'node:test'
import { Client, type Room } from 'colyseus.js'
import {
  buildArena,
  initPhysics,
  Movement,
  WORLD_HZ,
  WORLD_ROOM,
  type InputFrame,
  type Peer,
  type SelfSync,
} from '@calyx/shared'
import { FixedStepAccumulator } from '../src/rooms/cadence'
import { spawnPointForSlot } from '../src/rooms/spawnSlots'
import { startWorldServer } from '../src/server'

interface SchemaWorldView {
  tick: number
  players: {
    size: number
    get(id: string): Peer | undefined
  }
}

function sleep(ms: number): Promise<void> {
  return new Promise((resolve) => setTimeout(resolve, ms))
}

async function waitFor<T>(
  check: () => T | undefined,
  label: string,
  timeoutMs = 3000,
): Promise<T> {
  const deadline = Date.now() + timeoutMs
  while (Date.now() < deadline) {
    const value = check()
    if (value !== undefined) return value
    await sleep(10)
  }
  throw new Error(`Timed out waiting for: ${label}`)
}

describe('FixedStepAccumulator cadence math', () => {
  it('maintains exact 20 Hz under Windows 15.625 ms timer quantum and 4 ms tick work without double ticks', () => {
    const quantumMs = 15.625
    const workMs = 4
    let clock = 0
    const acc = new FixedStepAccumulator({
      stepMs: 50,
      maxCatchupTicks: 4,
      now: () => clock,
    })

    acc.reset(clock)
    let totalTicks = 0
    let wakeups = 0
    let maxTicksPerWakeup = 0
    let lastTickAt = 0
    const intervals: number[] = []

    const targetDurationMs = 10_000
    while (clock < targetDurationMs) {
      const delay = acc.nextDelayMs(clock)
      assert.ok(delay >= 1, 'Delay must never busy-spin')
      // Simulate Windows coarse OS timer tick: fires on the next 15.625 ms quantum >= clock + delay.
      clock = Math.ceil((clock + delay) / quantumMs) * quantumMs
      wakeups += 1

      const ticks = acc.consume(clock)
      // Must never advance ahead of actual monotonic elapsed time.
      assert.ok(totalTicks + ticks <= Math.floor(clock / 50), 'Advanced beyond elapsed time')
      if (ticks > maxTicksPerWakeup) maxTicksPerWakeup = ticks
      for (let i = 0; i < ticks; i++) {
        totalTicks += 1
        if (lastTickAt > 0) intervals.push(clock - lastTickAt)
        lastTickAt = clock
      }
      // Simulate body execution time after ticks.
      clock += workMs
    }

    const hz = (totalTicks * 1000) / clock
    assert.ok(Math.abs(hz - 20) < 0.05, `Expected ~20 Hz, got ${hz.toFixed(3)} Hz`)
    assert.equal(maxTicksPerWakeup, 1, 'Steady-state Windows cadence should not double-tick')
    assert.ok(wakeups <= totalTicks + 2, `Avoid busy wakeups: ${wakeups} wakeups for ${totalTicks} ticks`)
    const maxInterval = Math.max(...intervals)
    const minInterval = Math.min(...intervals)
    assert.ok(minInterval >= 40 && maxInterval <= 65, `Unexpected jitter range [${minInterval}, ${maxInterval}] ms`)
  })

  it('maintains exact 20 Hz with <1 ms jitter on 1 ms timers and bounds long stalls', () => {
    let clock = 0
    const acc = new FixedStepAccumulator({
      stepMs: 50,
      maxCatchupTicks: 4,
      now: () => clock,
    })

    acc.reset(clock)
    let totalTicks = 0
    for (let i = 0; i < 40; i++) {
      const delay = acc.nextDelayMs(clock)
      clock += delay
      const ticks = acc.consume(clock)
      assert.equal(ticks, 1)
      totalTicks += ticks
      clock += 3.5 // 3.5 ms tick work subtracted automatically
    }
    assert.equal(totalTicks, 40)
    assert.ok(Math.abs(clock - 40 * 50 - 3.5) <= 1.5, `Expected minimal drift, clock=${clock}`)

    // Simulate a 5-second event-loop stall: catchup must clamp strictly to maxCatchupTicks (4)
    clock += 5000
    assert.equal(acc.consume(clock), 4)
    assert.equal(acc.remainderMs, 0, 'Excess stall time must be discarded, not carried over')

    // Next normal 50 ms step resumes cleanly at 1 tick (no catchup spiral)
    clock += 50
    assert.equal(acc.consume(clock), 1)

    // Backwards or NaN clock readings must safely yield 0 ticks
    assert.equal(acc.consume(clock - 20), 0)
    assert.equal(acc.consume(Number.NaN), 0)
  })
})

describe('WorldRoom sustained 60 Hz 3-client cadence regression', () => {
  it('sustains 3 guests sending 60 inputs/s for 6 s at ~20 Hz ticks & patches with zero queue overflows', async () => {
    await initPhysics()
    const arena = buildArena()
    const server = await startWorldServer({
      port: 0,
      room: {
        reconnectSeconds: 12,
      },
    })

    const rooms: Room<SchemaWorldView>[] = []
    const closedRooms = new WeakSet<Room>()
    const localSims: Movement[] = []

    try {
      interface Probe {
        name: string
        room: Room<SchemaWorldView>
        sim: Movement
        selfEvents: Array<{ at: number; sync: SelfSync }>
        patchTimes: number[]
        patchTicks: number[]
        epochChanges: number
        lastEpoch: number
      }

      const probes: Probe[] = []
      const names = ['Probe1', 'Probe2', 'Probe3']

      for (let i = 0; i < names.length; i++) {
        const client = new Client(server.url)
        const room = await client.joinOrCreate<SchemaWorldView>(WORLD_ROOM, {
          name: names[i]!,
          party: 'Cadence',
        })
        rooms.push(room)
        room.onLeave(() => closedRooms.add(room))

        const probe: Probe = {
          name: names[i]!,
          room,
          sim: new Movement(arena, spawnPointForSlot(i)),
          selfEvents: [],
          patchTimes: [],
          patchTicks: [],
          epochChanges: 0,
          lastEpoch: 1,
        }
        localSims.push(probe.sim)

        room.onMessage('self', (sync: SelfSync) => {
          const at = performance.now()
          if (probe.selfEvents.length > 0 && sync.epoch !== probe.lastEpoch) {
            probe.epochChanges += 1
          }
          probe.lastEpoch = sync.epoch
          probe.selfEvents.push({ at, sync })
        })

        room.onStateChange((state) => {
          const at = performance.now()
          probe.patchTimes.push(at)
          probe.patchTicks.push(state.tick)
        })

        room.send('ready')
        await waitFor(
          () => (probe.selfEvents.length > 0 ? probe.selfEvents[0] : undefined),
          `${probe.name} initial self`,
        )
        probe.sim.restore(probe.selfEvents[0]!.sync.state)
        probes.push(probe)
      }

      // Wait until all 3 guests see all 3 peers
      for (const probe of probes) {
        await waitFor(
          () => (probe.room.state?.players?.size === 3 ? true : undefined),
          `${probe.name} sees 3 peers`,
        )
      }

      // Record steady-state measurement baselines before starting sustained 60 Hz input stream
      const startTime = performance.now()
      const startSelfCounts = probes.map((p) => p.selfEvents.length)
      const startTicks = probes.map((p) => p.selfEvents[p.selfEvents.length - 1]!.sync.tick)
      const startPatchCounts = probes.map((p) => p.patchTimes.length)

      // Drive 3 guests at exactly 60 inputs/sec (batches of 3 frames every 50 ms) for 6.0 seconds
      // (360 inputs per guest — more than 2x past the old 2.6 s overflow cliff).
      const totalBatches = 120
      const totalFramesPerGuest = totalBatches * 3
      const seqs = [0, 0, 0]

      for (let batch = 0; batch < totalBatches; batch++) {
        const targetAt = startTime + (batch + 1) * 50
        const waitMs = targetAt - performance.now()
        if (waitMs > 1) {
          await sleep(waitMs)
        }

        // Vary sprint/dodge/direction to exercise real Rapier physics like a live browser session
        const angle = (batch / totalBatches) * Math.PI * 2
        const ix = Math.cos(angle)
        const iz = Math.sin(angle)
        const dodgeBatch = batch % 20 === 5

        for (let i = 0; i < probes.length; i++) {
          const probe = probes[i]!
          const frames: InputFrame[] = []
          for (let f = 0; f < 3; f++) {
            seqs[i] = seqs[i]! + 1
            const frame: InputFrame = {
              seq: seqs[i]!,
              x: ix,
              z: iz,
              cameraYaw: 0,
              sprint: batch % 30 < 20,
              jump: false,
              dodge: dodgeBatch && f === 0,
            }
            probe.sim.step(frame)
            frames.push(frame)
          }
          probe.room.send('input', { epoch: 1, frames })
        }
      }

      // Wait for server to acknowledge all 360 inputs on every guest
      for (const probe of probes) {
        await waitFor(
          () => {
            const last = probe.selfEvents[probe.selfEvents.length - 1]
            return last && last.sync.ack >= totalFramesPerGuest ? last : undefined
          },
          `${probe.name} ack ${totalFramesPerGuest}`,
          3000,
        )
      }

      const endTime = performance.now()
      const elapsedSec = (endTime - startTime) / 1000

      for (let i = 0; i < probes.length; i++) {
        const probe = probes[i]!
        const lastEvent = probe.selfEvents[probe.selfEvents.length - 1]!
        const deltaTicks = lastEvent.sync.tick - startTicks[i]!
        const tickHz = deltaTicks / elapsedSec
        const patchesReceived = probe.patchTimes.length - startPatchCounts[i]!
        const patchHz = patchesReceived / elapsedSec

        // 1. Zero queue overflows / zero epoch resets across 6 s sustained 60 Hz load
        assert.equal(
          probe.epochChanges,
          0,
          `${probe.name} suffered ${probe.epochChanges} epoch resync(s) under sustained 60 Hz load`,
        )
        assert.equal(lastEvent.sync.epoch, 1)
        assert.equal(lastEvent.sync.ack, totalFramesPerGuest)

        // 2. Deterministic replay matches local Movement simulation
        const dx = Math.abs(lastEvent.sync.state.x - probe.sim.state.x)
        const dy = Math.abs(lastEvent.sync.state.y - probe.sim.state.y)
        const dz = Math.abs(lastEvent.sync.state.z - probe.sim.state.z)
        assert.ok(
          dx < 1e-4 && dy < 1e-4 && dz < 1e-4,
          `${probe.name} diverged from local replay: d=(${dx}, ${dy}, ${dz})`,
        )

        // 3. Server simulation cadence is ~20 Hz (never stuck at Windows 16 Hz)
        assert.ok(
          tickHz >= WORLD_HZ - 0.8 && tickHz <= WORLD_HZ + 0.8,
          `${probe.name} observed server tick rate ${tickHz.toFixed(2)} Hz (expected ~${WORLD_HZ} Hz)`,
        )

        // 4. Schema patch cadence is also ~20 Hz
        assert.ok(
          patchHz >= WORLD_HZ - 1.0 && patchHz <= WORLD_HZ + 1.0,
          `${probe.name} observed schema patch rate ${patchHz.toFixed(2)} Hz (expected ~${WORLD_HZ} Hz)`,
        )

        // 5. No extra steps beyond elapsed time
        const maxAllowedTicks = Math.ceil((endTime - startTime) / (1000 / WORLD_HZ)) + 2
        assert.ok(
          deltaTicks <= maxAllowedTicks,
          `${probe.name} advanced ${deltaTicks} ticks > maxAllowed ${maxAllowedTicks}`,
        )

        // 6. Reasonable inter-self jitter (no busy ticking or excessive burst jitter)
        const runEvents = probe.selfEvents.slice(startSelfCounts[i]!)
        assert.ok(runEvents.length >= 100)
        const gaps: number[] = []
        for (let k = 1; k < runEvents.length; k++) {
          gaps.push(runEvents[k]!.at - runEvents[k - 1]!.at)
        }
        gaps.sort((a, b) => a - b)
        const p50 = gaps[Math.floor(gaps.length * 0.5)]!
        const p95 = gaps[Math.floor(gaps.length * 0.95)]!
        assert.ok(
          p50 >= 40 && p50 <= 65 && p95 <= 85,
          `${probe.name} unexpected tick spacing: p50=${p50.toFixed(1)}ms p95=${p95.toFixed(1)}ms`,
        )
        if (i === 0) {
          console.log(
            `[cadence] 3-client 60Hz sustained (${elapsedSec.toFixed(2)}s): tickHz=${tickHz.toFixed(2)} patchHz=${patchHz.toFixed(2)} p50=${p50.toFixed(1)}ms p95=${p95.toFixed(1)}ms epochChanges=${probe.epochChanges}`,
          )
        }
      }
    } finally {
      for (const sim of localSims) {
        sim.dispose()
      }
      for (const room of rooms) {
        if (closedRooms.has(room)) continue
        try {
          await Promise.race([room.leave(true), sleep(500)])
        } catch {
          // already closed
        }
      }
      await server.stop()
      http.globalAgent.destroy()
    }
  })
})
