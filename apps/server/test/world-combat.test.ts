import assert from 'node:assert/strict'
import http from 'node:http'
import { describe, it } from 'node:test'
import { Client, type Room } from 'colyseus.js'
import {
  buildArena,
  Movement,
  TRAINING,
  WORLD_ROOM,
  type CombatFighter,
  type CombatFrame,
  type CombatIntent,
  type InputFrame,
  type Peer,
  type SelfSync,
} from '@calyx/shared'
import {
  COMBAT_WIRE_DELTA,
  COMBAT_WIRE_FULL,
  CombatWireDecoder,
  CombatWireEncoder,
} from '@calyx/shared/combat-wire'

function wrapAngle(angle: number): number {
  return Math.atan2(Math.sin(angle), Math.cos(angle))
}
import {
  combatFrameChanged,
  consumeActionRateLimit,
  createPlayerActionTracker,
  MAX_NORMAL_ACTIONS_PER_TICK,
  resetTickActionCounts,
  stripCombatIntent,
} from '../src/rooms/combatChannel'
import { spawnPointForSlot } from '../src/rooms/spawnSlots'
import { startWorldServer } from '../src/server'

const TEST_PORT = 0

interface SchemaWorldView {
  tick: number
  players: {
    size: number
    get(id: string): Peer | undefined
  }
}

interface CombatGuestHarness {
  client: Client
  room: Room<SchemaWorldView>
  selfLog: SelfSync[]
  combatLog: CombatFrame[]
  wireKinds: number[]
  latestSelf(): SelfSync
  latestCombat(): CombatFrame
  waitForSelf(predicate: (sync: SelfSync) => boolean, timeoutMs?: number): Promise<SelfSync>
  waitForCombat(predicate: (frame: CombatFrame) => boolean, timeoutMs?: number): Promise<CombatFrame>
}

function sleep(ms: number): Promise<void> {
  return new Promise((resolve) => setTimeout(resolve, ms))
}

async function waitFor<T>(
  check: () => T | undefined,
  label: string,
  timeoutMs = 3500,
): Promise<T> {
  const deadline = Date.now() + timeoutMs
  while (Date.now() < deadline) {
    const value = check()
    if (value !== undefined) return value
    await sleep(15)
  }
  throw new Error(`Timed out waiting for: ${label}`)
}

function attachCombatHarness(client: Client, room: Room<SchemaWorldView>): CombatGuestHarness {
  const selfLog: SelfSync[] = []
  const combatLog: CombatFrame[] = []
  const wireKinds: number[] = []
  const decoder = new CombatWireDecoder()

  room.onMessage('self', (msg: SelfSync) => {
    selfLog.push(msg)
  })
  room.onMessage('combat', (raw: unknown) => {
    assert.ok(Array.isArray(raw), 'Server combat wire payload must be a compact tuple array')
    wireKinds.push(Number(raw[0]))
    const frame = decoder.decode(raw)
    assert.ok(frame, 'Every server combat wire packet must decode cleanly')
    combatLog.push(frame)
  })
  room.onMessage('chat', () => {})
  room.onMessage('notice', () => {})

  return {
    client,
    room,
    selfLog,
    combatLog,
    wireKinds,
    latestSelf() {
      const last = selfLog[selfLog.length - 1]
      assert.ok(last, 'Expected at least one self sync message')
      return last
    },
    latestCombat() {
      const last = combatLog[combatLog.length - 1]
      assert.ok(last, 'Expected at least one combat frame')
      return last
    },
    waitForSelf(predicate, timeoutMs = 3500) {
      return waitFor(
        () => {
          for (let i = selfLog.length - 1; i >= 0; i--) {
            if (predicate(selfLog[i]!)) return selfLog[i]!
          }
          return undefined
        },
        'matching self sync',
        timeoutMs,
      )
    },
    waitForCombat(predicate, timeoutMs = 3500) {
      return waitFor(
        () => {
          for (let i = combatLog.length - 1; i >= 0; i--) {
            if (predicate(combatLog[i]!)) return combatLog[i]!
          }
          return undefined
        },
        'matching combat frame',
        timeoutMs,
      )
    },
  }
}

async function connectCombatGuest(
  url: string,
  options: { name: string; party?: string },
): Promise<CombatGuestHarness> {
  const client = new Client(url)
  const room = await client.joinOrCreate<SchemaWorldView>(WORLD_ROOM, options)
  const harness = attachCombatHarness(client, room)
  room.send('ready')
  await harness.waitForSelf((s) => s.epoch === 1 && s.ack === 0)
  await harness.waitForCombat((f) => f.fighters.some((ft) => ft.id === room.sessionId))
  return harness
}

function makeFighter(overrides: Partial<CombatFighter> = {}): CombatFighter {
  return {
    id: 'p1',
    ack: 0,
    weapon: 'spear',
    action: 'idle',
    progress: 0,
    durationMs: 0,
    draw: 0,
    aiming: false,
    equipped: false,
    yaw: 0,
    pitch: 0,
    hp: 100,
    maxHp: 100,
    charge: 0,
    shieldMs: 0,
    iFramesUntilTick: 0,
    cooldownsMs: [0, 0, 0, 0],
    ...overrides,
  }
}

function makeFrame(overrides: Partial<CombatFrame> = {}): CombatFrame {
  return {
    tick: 1,
    fighters: [makeFighter()],
    target: {
      hp: 1000,
      maxHp: 1000,
      respawnMs: 0,
      warningMs: -1,
      exposedMs: 0,
    },
    events: [],
    ...overrides,
  }
}

describe('Server combat channel helpers', () => {
  it('strips untrusted client properties and normalizes yaw/pitch in CombatIntent', () => {
    const forged = {
      seq: 7,
      kind: 'press',
      yaw: 0.25,
      pitch: -0.1,
      damage: 99999,
      critical: true,
      target: 'dummy',
    } as unknown as CombatIntent

    const stripped = stripCombatIntent(forged)
    assert.deepEqual(stripped, { seq: 7, kind: 'press', yaw: 0.25, pitch: -0.1 })
    assert.equal('damage' in stripped, false)

    // Legitimate multi-turn camera spins and extreme finite yaw values wrap cleanly into [-PI, PI).
    const multiTurn = stripCombatIntent({
      seq: 8,
      kind: 'aim',
      yaw: 20 * Math.PI + 0.45,
      pitch: 0.2,
    })
    assert.ok(Math.abs(multiTurn.yaw - 0.45) < 1e-9)

    const huge = stripCombatIntent({
      seq: 9,
      kind: 'aim',
      yaw: 1e14,
      pitch: -0.3,
    })
    assert.ok(Number.isFinite(huge.yaw) && huge.yaw >= -Math.PI && huge.yaw < Math.PI)
  })

  it('enforces action rate limits while preserving safe held release/lower/cancel', () => {
    const tracker = createPlayerActionTracker()
    const cfg = { actionWindowMs: 1000, actionMaxInWindow: 15, actionReleaseReserve: 4 }

    // Per-tick normal cap stops spam before hitting CombatWorld's 16-command cap.
    for (let i = 0; i < MAX_NORMAL_ACTIONS_PER_TICK; i++) {
      assert.equal(consumeActionRateLimit(tracker, 'aim', 100, cfg), true)
    }
    assert.equal(consumeActionRateLimit(tracker, 'press', 100, cfg), false)

    // Held release / cancel still passes in the same tick!
    assert.equal(consumeActionRateLimit(tracker, 'release', 100, cfg), true)
    assert.equal(consumeActionRateLimit(tracker, 'lower', 100, cfg), true)
    assert.equal(consumeActionRateLimit(tracker, 'cancel', 100, cfg), true)

    // Next tick: window cap is reached, normal actions rejected, release reserve still allows release/cancel.
    resetTickActionCounts(tracker)
    assert.equal(consumeActionRateLimit(tracker, 'press', 200, cfg), false)
    assert.equal(consumeActionRateLimit(tracker, 'release', 200, cfg), true)
    assert.equal(consumeActionRateLimit(tracker, 'cancel', 200, cfg), true)

    // After window elapses, normal actions resume cleanly.
    resetTickActionCounts(tracker)
    assert.equal(consumeActionRateLimit(tracker, 'press', 1250, cfg), true)
  })

  it('suppresses quiet idle frames while detecting events, membership, target, and active pose changes', () => {
    const base = makeFrame({ tick: 1 })
    assert.equal(combatFrameChanged(null, base), true)
    assert.equal(combatFrameChanged(base, makeFrame({ tick: 2 })), false)

    // Passive holstered walking yaw change does not wake idle combat broadcast.
    assert.equal(
      combatFrameChanged(base, makeFrame({ tick: 3, fighters: [makeFighter({ yaw: 1.4 })] })),
      false,
    )

    // Active equipped yaw change DOES broadcast.
    const equipped = makeFrame({ tick: 4, fighters: [makeFighter({ equipped: true, yaw: 0.2 })] })
    assert.equal(combatFrameChanged(base, equipped), true)
    assert.equal(
      combatFrameChanged(equipped, makeFrame({ tick: 5, fighters: [makeFighter({ equipped: true, yaw: 0.5 })] })),
      true,
    )

    // Target countdown change DOES broadcast.
    assert.equal(
      combatFrameChanged(base, makeFrame({ tick: 6, target: { ...base.target, warningMs: 1100 } })),
      true,
    )

    // Membership change DOES broadcast.
    assert.equal(
      combatFrameChanged(base, makeFrame({ tick: 7, fighters: [makeFighter(), makeFighter({ id: 'p2' })] })),
      true,
    )
  })

  it('encodes compact full snapshots and predictive deltas that reconstruct authoritative CombatFrames cleanly', () => {
    const encoder = new CombatWireEncoder()
    const decoder = new CombatWireDecoder()

    const f1 = makeFrame({
      tick: 10,
      fighters: [
        makeFighter({
          id: 'a',
          ack: 3,
          weapon: 'bow',
          action: 'draw',
          progress: 0,
          durationMs: 650,
          draw: 0,
          aiming: true,
          equipped: true,
          yaw: 0.42,
          pitch: -0.15,
          cooldownsMs: [6000, 0, 0, 0],
        }),
      ],
      target: { hp: 450, maxHp: 500, respawnMs: 0, warningMs: 1150, exposedMs: 5000 },
    })

    const w1 = encoder.encodeFull(f1)
    assert.equal(w1[0], COMBAT_WIRE_FULL)
    const d1 = decoder.decode(w1)
    assert.ok(d1)
    assert.equal(d1.tick, 10)
    assert.equal(d1.fighters[0]!.weapon, 'bow')
    assert.deepEqual(d1.fighters[0]!.cooldownsMs, [6000, 0, 0, 0])

    // Pure deterministic tickdown (draw progress, cooldown, warningMs, exposedMs) compresses to [1, tick]!
    const f2 = makeFrame({
      tick: 11,
      fighters: [
        makeFighter({
          id: 'a',
          ack: 3,
          weapon: 'bow',
          action: 'draw',
          progress: 50 / 650,
          durationMs: 650,
          draw: 50 / 650,
          aiming: true,
          equipped: true,
          yaw: 0.42,
          pitch: -0.15,
          cooldownsMs: [5950, 0, 0, 0],
        }),
      ],
      target: { hp: 450, maxHp: 500, respawnMs: 0, warningMs: 1100, exposedMs: 4950 },
    })
    const w2 = encoder.encodeDelta(f2)
    assert.deepEqual(w2, [COMBAT_WIRE_DELTA, 11])
    const d2 = decoder.decode(w2)
    assert.ok(d2)
    assert.equal(d2.target.warningMs, 1100)
    assert.equal(d2.target.exposedMs, 4950)
    assert.deepEqual(d2.fighters[0]!.cooldownsMs, [5950, 0, 0, 0])
    assert.ok(Math.abs(d2.fighters[0]!.draw - 50 / 650) <= 0.001)

    // Mid-battle join at arbitrary index + event referencing entity indices + removal reconstruct cleanly.
    const f3 = makeFrame({
      tick: 12,
      fighters: [
        makeFighter({ id: 'b', equipped: true }),
        makeFighter({
          id: 'a',
          ack: 4,
          weapon: 'bow',
          action: 'loose',
          progress: 0,
          durationMs: 250,
          draw: 0,
          aiming: true,
          equipped: true,
          yaw: 0.42,
          pitch: -0.15,
          cooldownsMs: [5900, 0, 0, 0],
        }),
      ],
      target: { hp: 400, maxHp: 500, respawnMs: 0, warningMs: 1050, exposedMs: 4900 },
      events: [
        {
          id: 9,
          kind: 'hit',
          source: 'a',
          target: 'dummy',
          action: 'loose',
          amount: 50,
          critical: true,
          from: { x: 1.25, y: 2.34, z: 3.45 },
          to: { x: -4.2, y: 1.93, z: 5.4 },
          flightMs: 120,
        },
      ],
    })
    const w3 = encoder.encodeDelta(f3)
    assert.equal(w3[0], COMBAT_WIRE_DELTA)
    const d3 = decoder.decode(w3)
    assert.ok(d3)
    assert.deepEqual(
      d3.fighters.map((f) => f.id),
      ['b', 'a'],
    )
    assert.equal(d3.target.hp, 400)
    assert.equal(d3.events.length, 1)
    assert.equal(d3.events[0]!.source, 'a')
    assert.equal(d3.events[0]!.target, 'dummy')
    assert.equal(d3.events[0]!.amount, 50)
    assert.equal(d3.events[0]!.critical, true)
    assert.equal(d3.events[0]!.flightMs, 120)

    // Malformed delta is rejected atomically without corrupting decoder shadow state.
    assert.equal(decoder.decode([COMBAT_WIRE_DELTA, 13, [31, -5]]), null)
    const f4 = makeFrame({
      tick: 13,
      fighters: [
        makeFighter({
          id: 'a',
          ack: 4,
          weapon: 'bow',
          action: 'loose',
          progress: 50 / 250,
          durationMs: 250,
          draw: 0,
          aiming: true,
          equipped: true,
          yaw: 0.42,
          pitch: -0.15,
          cooldownsMs: [5850, 0, 0, 0],
        }),
      ],
      target: { hp: 400, maxHp: 500, respawnMs: 0, warningMs: 1000, exposedMs: 4850 },
    })
    const w4 = encoder.encodeDelta(f4)
    const d4 = decoder.decode(w4)
    assert.ok(d4)
    assert.deepEqual(
      d4.fighters.map((f) => f.id),
      ['a'],
    )
  })

  it('keeps late-joining, rejoining, and idle re-readying peers in lockstep after a holstered turn', () => {
    const encoder = new CombatWireEncoder()
    const decA = new CombatWireDecoder()
    const decB = new CombatWireDecoder()

    // Tick 1: A joins alone facing north (yaw = 0) while holstered.
    const f1 = makeFrame({ tick: 1, fighters: [makeFighter({ id: 'A', yaw: 0 })] })
    assert.ok(decA.decode(encoder.encodeFull(f1)))

    // Tick 2: A turns south (yaw = PI) while holstered; B joins.
    // encodeDelta commits the baseline for A, and encodeFullStateless emits that exact committed state for B.
    const f2 = makeFrame({
      tick: 2,
      fighters: [makeFighter({ id: 'A', yaw: Math.PI }), makeFighter({ id: 'B', yaw: 0 })],
    })
    const deltaA2 = encoder.encodeDelta(f2)
    const fullB2 = encoder.encodeFullStateless(f2)
    const outA2 = decA.decode(deltaA2)
    const outB2 = decB.decode(fullB2)
    assert.ok(outA2 && outB2)
    assert.equal(outA2.fighters[0]!.yaw, 0)
    assert.equal(outB2.fighters[0]!.yaw, 0)

    // Tick 3: A attacks returning to previous heading (yaw = 0) -> both A and B decode yaw = 0 in lockstep.
    const f3 = makeFrame({
      tick: 3,
      fighters: [
        makeFighter({
          id: 'A',
          ack: 1,
          action: 'thrust1',
          durationMs: 350,
          equipped: true,
          yaw: 0,
        }),
        makeFighter({ id: 'B', yaw: 0 }),
      ],
    })
    const delta3 = encoder.encodeDelta(f3)
    const outA3 = decA.decode(delta3)
    const outB3 = decB.decode(delta3)
    assert.ok(outA3 && outB3)
    assert.equal(outA3.fighters[0]!.yaw, 0)
    assert.equal(outB3.fighters[0]!.yaw, 0)

    // Tick 10: A is back to idle and holstered at yaw = 0; both peers receive tick 10.
    const f10 = makeFrame({
      tick: 10,
      fighters: [
        makeFighter({ id: 'A', ack: 1, action: 'idle', equipped: false, yaw: 0 }),
        makeFighter({ id: 'B', yaw: 0 }),
      ],
    })
    const delta10 = encoder.encodeDelta(f10)
    assert.ok(decA.decode(delta10))
    assert.ok(decB.decode(delta10))

    // Tick 15 (anyNeedsFull without broadcastDelta path): A turns south while holstered (combatFrameChanged === false).
    // B receives a stateless full snapshot at tick 15 without advancing A's baseline.
    const f15 = makeFrame({
      tick: 15,
      fighters: [
        makeFighter({ id: 'A', ack: 1, action: 'idle', equipped: false, yaw: Math.PI }),
        makeFighter({ id: 'B', yaw: 0 }),
      ],
    })
    assert.equal(combatFrameChanged(f10, f15), false)
    const fullB15 = encoder.encodeFullStateless(f15)
    const outB15 = decB.decode(fullB15)
    assert.ok(outB15)
    assert.equal(outB15.tick, 15)
    assert.equal(outB15.fighters[0]!.yaw, 0)

    // Tick 16: A attacks returning to previous heading (yaw = 0) -> A (from tick 10) and B (from tick 15) stay identical.
    const f16 = makeFrame({
      tick: 16,
      fighters: [
        makeFighter({
          id: 'A',
          ack: 2,
          action: 'thrust1',
          durationMs: 350,
          equipped: true,
          yaw: 0,
        }),
        makeFighter({ id: 'B', yaw: 0 }),
      ],
    })
    const delta16 = encoder.encodeDelta(f16)
    const outA16 = decA.decode(delta16)
    const outB16 = decB.decode(delta16)
    assert.ok(outA16 && outB16)
    assert.equal(outA16.fighters[0]!.yaw, 0)
    assert.equal(outB16.fighters[0]!.yaw, 0)
  })

  it('normalizes multi-turn and extreme finite angles before quantizing so packets always decode cleanly', () => {
    const encoder = new CombatWireEncoder()
    const decoder = new CombatWireDecoder()

    const f1 = makeFrame({ tick: 1, fighters: [makeFighter({ id: 'A', yaw: 0, pitch: 0 })] })
    assert.ok(decoder.decode(encoder.encodeFull(f1)))

    // Legitimate multi-turn camera rotation count (e.g. 50 full turns + 0.42 rad)
    const multiYaw = 50 * Math.PI * 2 + 0.42
    const f2 = makeFrame({
      tick: 2,
      fighters: [makeFighter({ id: 'A', ack: 1, equipped: true, yaw: multiYaw, pitch: 0.25 })],
    })
    const d2 = decoder.decode(encoder.encodeDelta(f2))
    assert.ok(d2)
    assert.ok(Math.abs(d2.fighters[0]!.yaw - 0.42) <= 0.001)
    assert.ok(Math.abs(d2.fighters[0]!.pitch - 0.25) <= 0.001)

    // Extreme finite yaw (1e14) that previously overflowed safe integer after *1000 scaling
    const f3 = makeFrame({
      tick: 3,
      fighters: [makeFighter({ id: 'A', ack: 2, equipped: true, yaw: 1e14, pitch: -0.3 })],
    })
    const d3 = decoder.decode(encoder.encodeDelta(f3))
    assert.ok(d3)
    const expectedWrapped = wrapAngle(1e14)
    assert.ok(Math.abs(wrapAngle(d3.fighters[0]!.yaw - expectedWrapped)) <= 0.002)
    assert.ok(Math.abs(d3.fighters[0]!.pitch - -0.3) <= 0.001)
  })
})

describe('Part 3 authoritative combat world server', () => {
  it('delivers initial combat frame, stays lean when idle, syncs shared combat + lunge, ignores client damage claims, and preserves seat on reconnect', async () => {
    const server = await startWorldServer({
      port: TEST_PORT,
      room: {
        reconnectSeconds: 12,
        actionWindowMs: 1000,
        actionMaxInWindow: 20,
        actionReleaseReserve: 8,
      },
    })

    const roomsToClose: Room[] = []
    const closedRooms = new WeakSet<Room>()
    const trackRoom = <T>(room: Room<T>): Room<T> => {
      roomsToClose.push(room)
      room.onLeave(() => closedRooms.add(room))
      return room
    }

    try {
      const alice = await connectCombatGuest(server.url, { name: 'Alice' })
      trackRoom(alice.room)

      // Initial frame received right after ready as a complete full snapshot, with holstered spear and quiet dummy.
      assert.equal(alice.wireKinds[0], COMBAT_WIRE_FULL)
      const initialAlice = alice.latestCombat()
      const fAlice0 = initialAlice.fighters.find((f) => f.id === alice.room.sessionId)
      assert.ok(fAlice0)
      assert.equal(fAlice0.weapon, 'spear')
      assert.equal(fAlice0.equipped, false)
      assert.equal(fAlice0.ack, 0)
      assert.equal(initialAlice.target.hp, initialAlice.target.maxHp)
      assert.equal(initialAlice.target.warningMs, -1)

      // Idle traffic check: wait ~450ms (~9 world ticks) without combat actions -> zero idle spam.
      const idleCountBefore = alice.combatLog.length
      await sleep(450)
      assert.equal(
        alice.combatLog.length,
        idleCountBefore,
        'Server must not continuously broadcast combat frames while everyone is idle',
      )

      // Second guest joins -> membership change delivers a compact delta to Alice and a full snapshot to Bob, then goes quiet again.
      const bob = await connectCombatGuest(server.url, { name: 'Bob' })
      trackRoom(bob.room)

      const aliceSeesBob = await alice.waitForCombat(
        (f) => f.fighters.some((ft) => ft.id === bob.room.sessionId) && f.fighters.length === 2,
      )
      assert.equal(aliceSeesBob.fighters.length, 2)
      assert.equal(bob.latestCombat().fighters.length, 2)
      assert.equal(bob.wireKinds[0], COMBAT_WIRE_FULL)
      assert.equal(alice.wireKinds[alice.wireKinds.length - 1], COMBAT_WIRE_DELTA)

      const aliceAfterJoinCount = alice.combatLog.length
      const bobAfterJoinCount = bob.combatLog.length
      await sleep(350)
      assert.equal(alice.combatLog.length, aliceAfterJoinCount)
      assert.equal(bob.combatLog.length, bobAfterJoinCount)

      // Walk Alice close to the training dummy using real authoritative movement inputs.
      const arena = buildArena()
      const walkToDummy = async (guest: CombatGuestHarness) => {
        const current = guest.latestSelf()
        let nextSeq = current.ack
        const epoch = current.epoch
        const sim = new Movement(arena, spawnPointForSlot(0))
        sim.restore(current.state)
        const targetX = TRAINING.x + 1.1
        const targetZ = TRAINING.z + 1.9
        try {
          let steps = 0
          while (Math.hypot(targetX - sim.state.x, targetZ - sim.state.z) > 0.45) {
            assert.ok(steps < 400, 'Failed to walk to dummy')
            const frames: InputFrame[] = []
            for (let i = 0; i < 3; i++) {
              const dx = targetX - sim.state.x
              const dz = targetZ - sim.state.z
              const d = Math.hypot(dx, dz)
              nextSeq += 1
              const frame: InputFrame = {
                seq: nextSeq,
                x: d > 0.05 ? dx / d : 0,
                z: d > 0.05 ? dz / d : 0,
                cameraYaw: 0,
                sprint: true,
                jump: false,
                dodge: false,
              }
              sim.step(frame)
              frames.push(frame)
              steps += 1
              if (Math.hypot(targetX - sim.state.x, targetZ - sim.state.z) <= 0.45) break
            }
            guest.room.send('input', { epoch, frames })
            await guest.waitForSelf((s) => s.epoch === epoch && s.ack >= nextSeq)
          }
        } finally {
          sim.dispose()
        }
      }

      await walkToDummy(alice)
      const afterWalkTick = alice.latestSelf().tick
      // Wait for Alice to settle grounded after walking so lunge executes cleanly from the dummy clearing.
      const aliceReadyForCombat = await alice.waitForSelf(
        (s) => s.tick > afterWalkTick && s.state.grounded && s.state.speed < 0.05,
      )

      // Server rejects forged unregistered damage messages (separate rogue client) and invalid action intents.
      const dummyHpBeforeForged = alice.latestCombat().target.hp
      const rogue = await connectCombatGuest(server.url, { name: 'Rogue' })
      trackRoom(rogue.room)
      const rogueLeft = new Promise<number>((resolve) => {
        rogue.room.onLeave((code) => resolve(code))
      })
      rogue.room.send('damage', { target: 'dummy', amount: 99999 })
      const rogueCloseCode = await rogueLeft
      assert.ok(rogueCloseCode >= 4000, `Expected server to reject unregistered damage message (code=${rogueCloseCode})`)
      // Wait for rogue to be cleaned up or paused, then verify Alice's invalid action intents are ignored.
      alice.room.send('action', { seq: 0, kind: 'press', yaw: 0, pitch: 0 })
      alice.room.send('action', { seq: 1, kind: 'nuke', yaw: 0, pitch: 0 })
      alice.room.send('action', { seq: 1, kind: 'press', yaw: Number.NaN, pitch: 0 })
      await sleep(160)
      assert.equal(alice.latestCombat().target.hp, dummyHpBeforeForged)

      // Aim directly at dummy and fire Shock Lunge (skill1) with a forged damage claim attached.
      const dx = TRAINING.x - aliceReadyForCombat.state.x
      const dz = TRAINING.z - aliceReadyForCombat.state.z
      const aimYaw = Math.atan2(-dx, -dz)
      const distBeforeLunge = Math.hypot(dx, dz)

      alice.room.send('action', {
        seq: 1,
        kind: 'skill1',
        yaw: aimYaw,
        pitch: 0,
        damage: 999999,
        critical: true,
      })

      // Both Alice and Bob observe the authoritative skill + hit event and dummy HP loss (NOT 999999!).
      const aliceHitFrame = await alice.waitForCombat((f) =>
        f.events.some((e) => e.kind === 'hit' && e.source === alice.room.sessionId && e.target === 'dummy'),
      )
      const bobHitFrame = await bob.waitForCombat((f) =>
        f.events.some((e) => e.kind === 'hit' && e.source === alice.room.sessionId && e.target === 'dummy'),
      )
      assert.ok(
        alice.wireKinds.includes(COMBAT_WIRE_DELTA),
        'Steady combat updates should transmit compact deltas rather than full snapshots',
      )

      const hitEvent = aliceHitFrame.events.find((e) => e.kind === 'hit')!
      assert.ok(hitEvent.amount > 0 && hitEvent.amount < 500, `Unexpected authoritative hit amount: ${hitEvent.amount}`)
      assert.equal(bobHitFrame.target.hp, aliceHitFrame.target.hp)
      assert.ok(aliceHitFrame.target.hp < aliceHitFrame.target.maxHp)

      // Verify Shock Lunge actually pushed Alice closer via authoritative movement coupling.
      const aliceAfterLunge = await alice.waitForSelf((s) => s.tick >= aliceReadyForCombat.tick + 3)
      const distAfterLunge = Math.hypot(
        TRAINING.x - aliceAfterLunge.state.x,
        TRAINING.z - aliceAfterLunge.state.z,
      )
      assert.ok(
        distAfterLunge < distBeforeLunge - 0.3,
        `Expected Shock Lunge to move Alice closer (${distBeforeLunge.toFixed(2)}m -> ${distAfterLunge.toFixed(2)}m)`,
      )

      // Verify strict monotonic tick and event ID ordering across all received frames.
      let lastTick = -1
      let lastEventId = 0
      for (const frame of alice.combatLog) {
        assert.ok(frame.tick > lastTick, `Non-monotonic combat tick: ${frame.tick} <= ${lastTick}`)
        lastTick = frame.tick
        for (const ev of frame.events) {
          assert.ok(ev.id > lastEventId, `Non-monotonic event id: ${ev.id} <= ${lastEventId}`)
          lastEventId = ev.id
        }
      }

      // --- Safe held release under rate limit + seat recovery on drop/reconnect ---
      // Bob swaps to bow, draws bow, blasts normal actions to saturate rate limit, then cancels.
      let bobSeq = 0
      bob.room.send('action', { seq: ++bobSeq, kind: 'swap', yaw: 0, pitch: 0 })
      await bob.waitForCombat((f) => {
        const ft = f.fighters.find((x) => x.id === bob.room.sessionId)
        return ft !== undefined && ft.weapon === 'bow' && ft.action === 'idle'
      })

      // Begin bow draw, then saturate normal action rate limit (actionMaxInWindow = 20), then send 'cancel'.
      bob.room.send('action', { seq: ++bobSeq, kind: 'press', yaw: 0, pitch: 0 })
      await bob.waitForCombat((f) => {
        const ft = f.fighters.find((x) => x.id === bob.room.sessionId)
        return ft !== undefined && ft.action === 'draw'
      })

      for (let i = 0; i < 25; i++) {
        bob.room.send('action', { seq: ++bobSeq, kind: 'aim', yaw: i * 0.01, pitch: 0 })
      }
      bob.room.send('action', { seq: ++bobSeq, kind: 'cancel', yaw: 0, pitch: 0 })

      await bob.waitForCombat((f) => {
        const ft = f.fighters.find((x) => x.id === bob.room.sessionId)
        return ft !== undefined && ft.action === 'idle'
      })

      // Wait for action rate window to reset, then trigger a bow skill (cooldown) + hold draw, then drop connection!
      await sleep(1050)
      bob.room.send('action', { seq: ++bobSeq, kind: 'skill1', yaw: 0, pitch: 0 })
      await bob.waitForCombat((f) => {
        const ft = f.fighters.find((x) => x.id === bob.room.sessionId)
        return ft !== undefined && ft.cooldownsMs[0]! > 0 && ft.action === 'idle'
      })
      bob.room.send('action', { seq: ++bobSeq, kind: 'press', yaw: 0, pitch: 0 })
      const bobBeforeDropFrame = await bob.waitForCombat((f) => {
        const ft = f.fighters.find((x) => x.id === bob.room.sessionId)
        return ft !== undefined && ft.action === 'draw' && ft.ack === bobSeq
      })
      const bobBeforeDrop = bobBeforeDropFrame.fighters.find((x) => x.id === bob.room.sessionId)!
      assert.equal(bobBeforeDrop.weapon, 'bow')
      assert.ok(bobBeforeDrop.cooldownsMs[0]! > 0)

      const bobId = bob.room.sessionId
      const bobToken = bob.room.reconnectionToken
      await bob.room.leave(false)

      // Alice sees Bob removed from active combat fighters while paused.
      await alice.waitForCombat((f) => !f.fighters.some((ft) => ft.id === bobId))
      await sleep(180)

      // Bob reconnects within seat reservation -> keeps id, ack, weapon, cooldowns, AND held draw is cleared!
      const bobReconnectedRoom = trackRoom(
        await bob.client.reconnect<SchemaWorldView>(bobToken),
      )
      const bob2 = attachCombatHarness(bob.client, bobReconnectedRoom)
      bobReconnectedRoom.send('ready')

      const bobResumedFrame = await bob2.waitForCombat((f) =>
        f.fighters.some((ft) => ft.id === bobId),
      )
      assert.equal(bob2.wireKinds[0], COMBAT_WIRE_FULL, 'Reconnect ready must receive a complete snapshot')
      const bobResumed = bobResumedFrame.fighters.find((ft) => ft.id === bobId)!
      assert.equal(bobResumed.id, bobId)
      assert.equal(bobResumed.weapon, 'bow', 'Reconnect must preserve equipped weapon')
      assert.equal(bobResumed.ack, bobBeforeDrop.ack, 'Reconnect must preserve combat ack')
      assert.equal(bobResumed.action, 'idle', 'Temporary disconnect must clear held draw/guard')
      assert.ok(bobResumed.cooldownsMs[0]! > 0, 'Reconnect must preserve remaining cooldowns')

      // Alice sees Bob back in active combat fighters.
      await alice.waitForCombat((f) => f.fighters.some((ft) => ft.id === bobId))

      // Reset clears Bob back to holstered spear and emits 'reset' event while preserving ack, sending Bob a complete snapshot!
      const bobWireCountBeforeReset = bob2.wireKinds.length
      bob2.room.send('reset')
      const bobResetFrame = await bob2.waitForCombat((f) =>
        f.events.some((e) => e.kind === 'reset' && e.target === bobId),
      )
      assert.ok(
        bob2.wireKinds.slice(bobWireCountBeforeReset).includes(COMBAT_WIRE_FULL),
        'Reset must deliver a complete combat snapshot to the resetting client',
      )
      const bobAfterReset = bobResetFrame.fighters.find((ft) => ft.id === bobId)!
      assert.equal(bobAfterReset.weapon, 'spear')
      assert.equal(bobAfterReset.equipped, false)
      assert.equal(bobAfterReset.ack, bobBeforeDrop.ack)
      assert.deepEqual(bobAfterReset.cooldownsMs, [0, 0, 0, 0])

      // Old seq <= preserved ack is ignored; next seq = ack + 1 works immediately.
      bob2.room.send('action', { seq: 1, kind: 'swap', yaw: 0, pitch: 0 })
      await sleep(120)
      assert.equal(bob2.latestCombat().fighters.find((ft) => ft.id === bobId)?.weapon, 'spear')

      bob2.room.send('action', { seq: bobBeforeDrop.ack + 1, kind: 'swap', yaw: 0, pitch: 0 })
      await bob2.waitForCombat((f) => f.fighters.find((ft) => ft.id === bobId)?.weapon === 'bow')

      // Consented leave removes Bob from CombatWorld and notifies Alice.
      await bob2.room.leave(true)
      await alice.waitForCombat((f) => !f.fighters.some((ft) => ft.id === bobId))
    } finally {
      for (const room of roomsToClose) {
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

  it('removes fighter from CombatWorld after reconnect seat expires', async () => {
    const server = await startWorldServer({
      port: TEST_PORT,
      room: { reconnectSeconds: 1 },
    })

    const roomsToClose: Room[] = []
    const closedRooms = new WeakSet<Room>()
    const trackRoom = <T>(room: Room<T>): Room<T> => {
      roomsToClose.push(room)
      room.onLeave(() => closedRooms.add(room))
      return room
    }

    try {
      const alice = await connectCombatGuest(server.url, { name: 'Alice' })
      trackRoom(alice.room)
      const dropper = await connectCombatGuest(server.url, { name: 'Drifter' })
      trackRoom(dropper.room)

      await alice.waitForCombat((f) => f.fighters.length === 2)
      const dropperId = dropper.room.sessionId
      await dropper.room.leave(false)

      await alice.waitForCombat((f) => f.fighters.length === 1 && !f.fighters.some((ft) => ft.id === dropperId))
      // Wait for seat expiry (> 1s) and ensure no crash and zero idle combat frames are sent.
      await sleep(1400)
      const countAfterExpiry = alice.combatLog.length
      await sleep(300)
      assert.equal(alice.combatLog.length, countAfterExpiry)
    } finally {
      for (const room of roomsToClose) {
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

  it('keeps late-joining, idle re-readying, and rejoining guests in lockstep after holstered turns and large yaw intents', async () => {
    const server = await startWorldServer({
      port: TEST_PORT,
      room: { reconnectSeconds: 12 },
    })

    const roomsToClose: Room[] = []
    const closedRooms = new WeakSet<Room>()
    const trackRoom = <T>(room: Room<T>): Room<T> => {
      roomsToClose.push(room)
      room.onLeave(() => closedRooms.add(room))
      return room
    }

    try {
      const alice = await connectCombatGuest(server.url, { name: 'Alice' })
      trackRoom(alice.room)
      const aliceId = alice.room.sessionId
      assert.equal(alice.latestCombat().fighters[0]!.yaw, 0)

      // Walk Alice south (+Z) while holstered so her movement yaw turns to ~PI without waking combat.
      let seq = 0
      for (let b = 0; b < 8; b++) {
        alice.room.send('input', {
          epoch: 1,
          frames: [
            { seq: ++seq, x: 0, z: 1, cameraYaw: 0, sprint: false, jump: false, dodge: false },
            { seq: ++seq, x: 0, z: 1, cameraYaw: 0, sprint: false, jump: false, dodge: false },
            { seq: ++seq, x: 0, z: 1, cameraYaw: 0, sprint: false, jump: false, dodge: false },
          ],
        })
        await alice.waitForSelf((s) => s.ack >= seq)
      }
      assert.ok(Math.abs(alice.latestSelf().state.yaw) > 2.2, 'Expected Alice movement yaw turned south')

      // Late join: Bob joins after Alice's holstered turn. Both must agree on Alice's committed combat yaw (0).
      const bob = await connectCombatGuest(server.url, { name: 'Bob' })
      trackRoom(bob.room)
      await alice.waitForCombat((f) => f.fighters.length === 2)
      assert.equal(bob.wireKinds[0], COMBAT_WIRE_FULL)
      assert.equal(alice.latestCombat().fighters.find((f) => f.id === aliceId)!.yaw, 0)
      assert.equal(bob.latestCombat().fighters.find((f) => f.id === aliceId)!.yaw, 0)

      // Idle anyNeedsFull without broadcastDelta path: Bob re-sends 'ready' while already ready and idle.
      const aliceFramesBeforeIdleReady = alice.combatLog.length
      const bobWireCountBeforeIdleReady = bob.wireKinds.length
      bob.room.send('ready')
      await waitFor(
        () => (bob.wireKinds.length > bobWireCountBeforeIdleReady ? true : undefined),
        'idle re-ready full combat snapshot',
      )
      assert.equal(bob.wireKinds[bob.wireKinds.length - 1], COMBAT_WIRE_FULL)
      assert.equal(bob.latestCombat().fighters.find((f) => f.id === aliceId)!.yaw, 0)
      await sleep(120)
      assert.equal(
        alice.combatLog.length,
        aliceFramesBeforeIdleReady,
        'Established peer should not receive spurious delta on idle re-ready',
      )

      // Alice attacks returning to previous heading (yaw = 0) -> both Alice and Bob decode yaw = 0 in lockstep.
      alice.room.send('action', { seq: 1, kind: 'press', yaw: 0, pitch: 0 })
      const aAtk1 = await alice.waitForCombat((f) => f.fighters.find((ft) => ft.id === aliceId)?.ack === 1)
      const bAtk1 = await bob.waitForCombat((f) => f.fighters.find((ft) => ft.id === aliceId)?.ack === 1)
      assert.equal(aAtk1.fighters.find((f) => f.id === aliceId)!.yaw, 0)
      assert.equal(bAtk1.fighters.find((f) => f.id === aliceId)!.yaw, 0)

      // Multi-turn rotation count + extreme finite yaw (1e14) decode cleanly on all connected clients.
      alice.room.send('action', { seq: 2, kind: 'aim', yaw: 40 * Math.PI + 0.5, pitch: 0.1 })
      const aAim2 = await alice.waitForCombat((f) => f.fighters.find((ft) => ft.id === aliceId)?.ack === 2)
      const bAim2 = await bob.waitForCombat((f) => f.fighters.find((ft) => ft.id === aliceId)?.ack === 2)
      assert.ok(Math.abs(aAim2.fighters.find((f) => f.id === aliceId)!.yaw - 0.5) <= 0.002)
      assert.ok(Math.abs(bAim2.fighters.find((f) => f.id === aliceId)!.yaw - 0.5) <= 0.002)

      alice.room.send('action', { seq: 3, kind: 'aim', yaw: 1e14, pitch: -0.1 })
      const aAim3 = await alice.waitForCombat((f) => f.fighters.find((ft) => ft.id === aliceId)?.ack === 3)
      const bAim3 = await bob.waitForCombat((f) => f.fighters.find((ft) => ft.id === aliceId)?.ack === 3)
      const expectedHugeYaw = wrapAngle(1e14)
      assert.ok(Math.abs(wrapAngle(aAim3.fighters.find((f) => f.id === aliceId)!.yaw - expectedHugeYaw)) <= 0.002)
      assert.ok(Math.abs(wrapAngle(bAim3.fighters.find((f) => f.id === aliceId)!.yaw - expectedHugeYaw)) <= 0.002)

      // Rejoin lockstep: Bob drops, Alice resets (holstered yaw=0) and turns south while holstered,
      // Bob reconnects and sends ready, then Alice attacks returning to yaw=0 -> exact lockstep.
      const bobToken = bob.room.reconnectionToken
      await bob.room.leave(false)
      await alice.waitForCombat((f) => f.fighters.length === 1)

      alice.room.send('reset')
      const afterReset = await alice.waitForSelf((s) => s.epoch === 2 && s.ack === 0)
      await alice.waitForCombat((f) => f.events.some((e) => e.kind === 'reset' && e.target === aliceId))
      let seq2 = 0
      for (let b = 0; b < 8; b++) {
        alice.room.send('input', {
          epoch: afterReset.epoch,
          frames: [
            { seq: ++seq2, x: 0, z: 1, cameraYaw: 0, sprint: false, jump: false, dodge: false },
            { seq: ++seq2, x: 0, z: 1, cameraYaw: 0, sprint: false, jump: false, dodge: false },
            { seq: ++seq2, x: 0, z: 1, cameraYaw: 0, sprint: false, jump: false, dodge: false },
          ],
        })
        await alice.waitForSelf((s) => s.epoch === afterReset.epoch && s.ack >= seq2)
      }

      const bobRejoinedRoom = trackRoom(await bob.client.reconnect<SchemaWorldView>(bobToken))
      const bob2 = attachCombatHarness(bob.client, bobRejoinedRoom)
      bobRejoinedRoom.send('ready')
      await bob2.waitForCombat((f) => f.fighters.length === 2)
      await alice.waitForCombat((f) => f.fighters.length === 2)

      alice.room.send('action', { seq: 4, kind: 'press', yaw: 0, pitch: 0 })
      const aAtk4 = await alice.waitForCombat((f) => f.fighters.find((ft) => ft.id === aliceId)?.ack === 4)
      const bAtk4 = await bob2.waitForCombat((f) => f.fighters.find((ft) => ft.id === aliceId)?.ack === 4)
      assert.equal(aAtk4.fighters.find((f) => f.id === aliceId)!.yaw, 0)
      assert.equal(bAtk4.fighters.find((f) => f.id === aliceId)!.yaw, 0)
    } finally {
      for (const room of roomsToClose) {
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
