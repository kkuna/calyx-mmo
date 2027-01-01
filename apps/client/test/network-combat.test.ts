import assert from 'node:assert/strict'
import test from 'node:test'
import {
  Movement,
  SPAWN,
  buildArena,
  groundHeight,
  initPhysics,
  type CombatEvent,
  type CombatFighter,
  type CombatFrame,
  type CombatIntent,
  type MoveInput,
  type SelfSync,
} from '@calyx/shared'
import { parseCombatFrame, sanitizeCombatIntent } from '../src/net/combat'
import { COMBAT_WIRE_DELTA, COMBAT_WIRE_FULL, CombatWireEncoder } from '@calyx/shared/combat-wire'

function wrapAngle(angle: number): number {
  return Math.atan2(Math.sin(angle), Math.cos(angle))
}
import { DEFAULT_WORLD_URL } from '../src/net/config'
import type { LagClock } from '../src/net/lag'
import { createSession, type SessionEvents } from '../src/net/session'
import type {
  WorldRoomCallbacks,
  WorldRoomHandle,
  WorldTransport,
} from '../src/net/transport'

class FakeClock implements LagClock {
  currentMs = 0
  private nextId = 1
  private timers = new Map<number, { dueAt: number; fn: () => void }>()

  now(): number {
    return this.currentMs
  }

  setTimer(fn: () => void, ms: number): ReturnType<typeof setTimeout> {
    const id = this.nextId++
    this.timers.set(id, { dueAt: this.currentMs + Math.max(0, ms), fn })
    return id as unknown as ReturnType<typeof setTimeout>
  }

  clearTimer(id: ReturnType<typeof setTimeout>): void {
    this.timers.delete(id as unknown as number)
  }

  get activeTimers(): number {
    return this.timers.size
  }

  advance(ms: number): void {
    const target = this.currentMs + ms
    while (true) {
      let earliestId: number | null = null
      let earliestDue = Infinity
      for (const [id, entry] of this.timers) {
        if (entry.dueAt <= target && entry.dueAt < earliestDue) {
          earliestDue = entry.dueAt
          earliestId = id
        }
      }
      if (earliestId === null) break
      const entry = this.timers.get(earliestId)!
      this.timers.delete(earliestId)
      this.currentMs = Math.max(this.currentMs, entry.dueAt)
      entry.fn()
    }
    this.currentMs = target
  }
}

class FakeRoom implements WorldRoomHandle {
  readonly sessionId: string
  readonly reconnectionToken: string
  readonly sent: { type: string; data: unknown }[] = []
  readonly leaves: boolean[] = []
  callbacks: WorldRoomCallbacks | null = null

  constructor(sessionId: string, token: string) {
    this.sessionId = sessionId
    this.reconnectionToken = token
  }

  bind(callbacks: WorldRoomCallbacks): void {
    this.callbacks = callbacks
  }

  send(type: string, data?: unknown): void {
    this.sent.push({ type, data })
  }

  async leave(consented = true): Promise<number> {
    this.leaves.push(consented)
    return consented ? 4000 : 1006
  }

  emitSelf(sync: SelfSync): void {
    this.callbacks?.onSelf(sync)
  }

  emitCombat(frame: unknown): void {
    this.callbacks?.onCombat?.(frame)
  }

  drop(code = 1006, reason = ''): void {
    this.callbacks?.onLeave(code, reason)
  }
}

function flushMicrotasks(): Promise<void> {
  return new Promise((resolve) => queueMicrotask(() => queueMicrotask(resolve)))
}

function makeMoveInput(overrides: Partial<MoveInput> = {}): MoveInput {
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

function makeFighter(id: string, overrides: Partial<CombatFighter> = {}): CombatFighter {
  return {
    id,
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

function makeEvent(id: number, overrides: Partial<CombatEvent> = {}): CombatEvent {
  return {
    id,
    kind: 'hit',
    source: 'sess-1',
    target: 'dummy',
    action: 'thrust1',
    amount: 24,
    critical: false,
    from: { x: 0, y: 1.4, z: 0 },
    to: { x: -4.2, y: 1.2, z: 5.4 },
    flightMs: 0,
    ...overrides,
  }
}

function makeCombatFrame(tick: number, overrides: Partial<CombatFrame> = {}): CombatFrame {
  return {
    tick,
    fighters: [makeFighter('sess-1')],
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

function createPlayer() {
  const arena = buildArena()
  const spawn = { ...SPAWN, y: groundHeight(SPAWN.x, SPAWN.z) + 0.05 }
  const player = new Movement(arena, spawn)
  for (let i = 0; i < 30 && !player.state.grounded; i++) {
    player.step(makeMoveInput())
  }
  return player
}

test('sanitizeCombatIntent and parseCombatFrame validate contracts strictly and strip extra fields', () => {
  assert.equal(sanitizeCombatIntent({ seq: 0, kind: 'press', yaw: 0, pitch: 0 }), null)
  assert.equal(sanitizeCombatIntent({ seq: 1, kind: 'bogus', yaw: 0, pitch: 0 }), null)
  assert.equal(sanitizeCombatIntent({ seq: 1, kind: 'press', yaw: Number.NaN, pitch: 0 }), null)

  const cleaned = sanitizeCombatIntent({
    seq: 4,
    kind: 'skill1',
    yaw: 0.5,
    pitch: -0.2,
    damage: 99999,
  })
  assert.deepEqual(cleaned, { seq: 4, kind: 'skill1', yaw: 0.5, pitch: -0.2 })
  assert.equal(cleaned !== null && 'damage' in cleaned, false)

  // Multi-turn rotations and extreme finite yaw wrap cleanly into [-PI, PI).
  const multi = sanitizeCombatIntent({
    seq: 5,
    kind: 'aim',
    yaw: 12 * Math.PI + 0.4,
    pitch: 0.15,
  })
  assert.ok(multi !== null && Math.abs(multi.yaw - 0.4) < 1e-9)

  const huge = sanitizeCombatIntent({
    seq: 6,
    kind: 'aim',
    yaw: 1e14,
    pitch: -0.1,
  })
  assert.ok(huge !== null && Math.abs(huge.yaw - wrapAngle(1e14)) < 1e-9)

  const rawFrame = makeCombatFrame(12, {
    events: [makeEvent(1, { kind: 'swing', amount: 0 }), makeEvent(2, { kind: 'hit', amount: 42 })],
  })
  const parsed = parseCombatFrame(rawFrame)
  assert.deepEqual(parsed, rawFrame)
  assert.notEqual(parsed, rawFrame)

  assert.equal(parseCombatFrame(null), null)
  assert.equal(parseCombatFrame({ ...rawFrame, tick: -1 }), null)
  assert.equal(parseCombatFrame({ ...rawFrame, target: { ...rawFrame.target, maxHp: 0 } }), null)
  assert.equal(
    parseCombatFrame({ ...rawFrame, fighters: [{ ...makeFighter('sess-1'), weapon: 'axe' }] }),
    null,
  )
  assert.equal(
    parseCombatFrame({ ...rawFrame, events: [{ ...makeEvent(1), kind: 'nuke' }] }),
    null,
  )
})

test('session combat channel enforces online-only sends, 100ms lag FIFO ordering, and monotonic tick filtering', async () => {
  await initPhysics()
  const player = createPlayer()
  const clock = new FakeClock()
  const room = new FakeRoom('sess-1', 'room-1:tok-1')

  const transport: WorldTransport = {
    async joinOrCreate() {
      return room
    },
    async reconnect() {
      throw new Error('unexpected reconnect')
    },
  }

  const combatFrames: CombatFrame[] = []
  const orderLog: string[] = []
  const events: SessionEvents = {
    status: (v) => orderLog.push(`status:${v.phase}`),
    chat: () => {},
    outfit: () => {},
    snap: () => orderLog.push('snap'),
    combat: (frame) => {
      combatFrames.push(frame)
      orderLog.push(`combat:${frame.tick}`)
    },
  }

  const session = createSession(player, events, {
    config: { name: 'Ada', party: '', url: DEFAULT_WORLD_URL, lagMs: 100 },
    transport,
    clock,
  })

  try {
    await flushMicrotasks()

    // While still 'connecting' (before initial self arrives), session.action must be ignored.
    session.action({ seq: 1, kind: 'press', yaw: 0, pitch: 0 })
    clock.advance(60)
    assert.equal(room.sent.filter((m) => m.type === 'action').length, 0)

    // Initial self + initial combat arrive through 50ms inbound lag in strict FIFO order.
    const cp0 = player.save()
    room.emitSelf({
      id: 'sess-1',
      tick: 1,
      epoch: 1,
      ack: 0,
      state: cp0,
      outfit: { crown: false, guards: false },
    })
    room.emitCombat(makeCombatFrame(1))

    clock.advance(49)
    assert.equal(session.phase, 'connecting')
    assert.equal(combatFrames.length, 0)

    clock.advance(1)
    assert.equal(session.phase, 'online')
    assert.equal(combatFrames.length, 1)
    assert.equal(combatFrames[0]!.tick, 1)
    assert.ok(orderLog.indexOf('snap') < orderLog.indexOf('combat:1'))

    // Outbound step batch, action, and reset traverse the same 50ms outbound lag FIFO pipe.
    session.step(makeMoveInput({ z: -1 }))
    session.step(makeMoveInput({ z: -1 }))
    session.step(makeMoveInput({ z: -1 }))
    session.action({
      seq: 1,
      kind: 'skill1',
      yaw: 0.3,
      pitch: 0.1,
      damage: 9999,
    } as unknown as CombatIntent)
    session.reset()

    assert.equal(room.sent.filter((m) => m.type === 'action').length, 0)
    clock.advance(49)
    assert.equal(room.sent.filter((m) => m.type === 'action').length, 0)

    clock.advance(1)
    const sentTypes = room.sent.map((m) => m.type)
    assert.deepEqual(sentTypes, ['ready', 'input', 'action', 'reset'])
    const actionPayload = room.sent.find((m) => m.type === 'action')!.data as Record<string, unknown>
    assert.deepEqual(actionPayload, { seq: 1, kind: 'skill1', yaw: 0.3, pitch: 0.1 })
    assert.equal('damage' in actionPayload, false)

    // Duplicate/out-of-order ticks and malformed combat frames are dropped; valid increasing ticks preserve event order.
    room.emitCombat({ tick: 2, broken: true })
    room.emitCombat(makeCombatFrame(1))
    room.emitCombat(
      makeCombatFrame(2, {
        events: [makeEvent(10, { kind: 'swing', amount: 0 }), makeEvent(11, { kind: 'hit', amount: 35 })],
      }),
    )
    room.emitCombat(makeCombatFrame(2, { events: [makeEvent(12, { kind: 'miss', amount: 0 })] }))
    clock.advance(50)

    assert.equal(combatFrames.length, 2)
    assert.equal(combatFrames[1]!.tick, 2)
    assert.deepEqual(
      combatFrames[1]!.events.map((e) => e.id),
      [10, 11],
    )
  } finally {
    session.dispose()
    player.dispose()
  }
})

test('generation guards cancel in-flight combat messages on drop, reconnect, manual seat retry, and dispose', async () => {
  await initPhysics()
  const player = createPlayer()
  const clock = new FakeClock()
  const room1 = new FakeRoom('seat-1', 'room:tok-1')
  const room2 = new FakeRoom('seat-1', 'room:tok-2')
  let reconnectAttempts = 0

  const transport: WorldTransport = {
    async joinOrCreate() {
      return room1
    },
    async reconnect() {
      reconnectAttempts += 1
      if (reconnectAttempts === 1) throw new Error('Offline')
      return room2
    },
  }

  const combatFrames: CombatFrame[] = []
  let callbacksAfterDispose = 0
  let isDisposed = false

  const session = createSession(
    player,
    {
      status: () => {
        if (isDisposed) callbacksAfterDispose++
      },
      chat: () => {
        if (isDisposed) callbacksAfterDispose++
      },
      outfit: () => {
        if (isDisposed) callbacksAfterDispose++
      },
      snap: () => {
        if (isDisposed) callbacksAfterDispose++
      },
      combat: (frame) => {
        if (isDisposed) callbacksAfterDispose++
        combatFrames.push(frame)
      },
    },
    {
      config: { name: 'Ada', party: '', url: DEFAULT_WORLD_URL, lagMs: 100 },
      transport,
      clock,
      reconnectDelaysMs: [100],
    },
  )

  try {
    await flushMicrotasks()
    const cp = player.save()
    room1.emitSelf({
      id: 'seat-1',
      tick: 5,
      epoch: 1,
      ack: 0,
      state: cp,
      outfit: { crown: false, guards: false },
    })
    room1.emitCombat(makeCombatFrame(5, { fighters: [makeFighter('seat-1')] }))
    clock.advance(50)
    assert.equal(session.phase, 'online')
    assert.equal(combatFrames.length, 1)

    // Enqueue both an outbound action and inbound combat frame under 100ms RTT, then drop mid-flight!
    session.action({ seq: 2, kind: 'press', yaw: 0, pitch: 0 })
    room1.emitCombat(makeCombatFrame(6, { fighters: [makeFighter('seat-1')] }))
    clock.advance(20)
    room1.drop(1006, 'link lost')

    // Advance past the 50ms lag timer -> neither the stale action nor the stale combat frame fires.
    clock.advance(60)
    assert.equal(room1.sent.filter((m) => m.type === 'action').length, 0)
    assert.equal(combatFrames.length, 1)

    // While reconnecting/disconnected, session.action is ignored.
    session.action({ seq: 3, kind: 'swap', yaw: 0, pitch: 0 })

    // Let single automatic reconnect attempt fail at +100ms -> disconnected, preserving 12s reservation (df3707e).
    clock.advance(50)
    await flushMicrotasks()
    assert.equal(session.phase, 'disconnected')

    // Manual retry within remaining seat reservation reconnects to room2.
    clock.advance(5_000)
    session.retry()
    await flushMicrotasks()
    assert.equal(reconnectAttempts, 2)

    // Stale combat frame emitted on the dropped room1 must be ignored.
    room1.emitCombat(makeCombatFrame(7, { fighters: [makeFighter('seat-1')] }))
    clock.advance(50)
    assert.equal(combatFrames.length, 1)

    // Reconnected room2 delivers self + combat (even if tick resets or continues) cleanly.
    room2.emitSelf({
      id: 'seat-1',
      tick: 120,
      epoch: 2,
      ack: 0,
      state: cp,
      outfit: { crown: false, guards: false },
    })
    room2.emitCombat(
      makeCombatFrame(120, {
        fighters: [makeFighter('seat-1', { weapon: 'bow', ack: 1 })],
      }),
    )
    clock.advance(50)
    assert.equal(session.phase, 'online')
    assert.equal(combatFrames.length, 2)
    assert.equal(combatFrames[1]!.tick, 120)
    assert.equal(combatFrames[1]!.fighters[0]!.weapon, 'bow')

    // New action sends cleanly to room2, then dispose cancels any in-flight combat traffic.
    session.action({ seq: 4, kind: 'cancel', yaw: 0, pitch: 0 })
    room2.emitCombat(makeCombatFrame(121, { fighters: [makeFighter('seat-1')] }))
    isDisposed = true
    session.dispose()
    clock.advance(100)

    assert.equal(room2.sent.filter((m) => m.type === 'action').length, 0)
    assert.equal(callbacksAfterDispose, 0)
    assert.equal(clock.activeTimers, 0)
  } finally {
    session.dispose()
    player.dispose()
  }
})

test('session transparently decodes compact full + delta wire frames under 100ms lag and resets decoder across reconnect', async () => {
  await initPhysics()
  const player = createPlayer()
  const clock = new FakeClock()
  const room1 = new FakeRoom('sess-1', 'room:tok-1')
  const room2 = new FakeRoom('sess-1', 'room:tok-2')
  const encoder = new CombatWireEncoder()

  const transport: WorldTransport = {
    async joinOrCreate() {
      return room1
    },
    async reconnect() {
      return room2
    },
  }

  const combatFrames: CombatFrame[] = []
  const session = createSession(
    player,
    {
      status: () => {},
      chat: () => {},
      outfit: () => {},
      snap: () => {},
      combat: (frame) => combatFrames.push(frame),
    },
    {
      config: { name: 'Ada', party: '', url: DEFAULT_WORLD_URL, lagMs: 100 },
      transport,
      clock,
      reconnectDelaysMs: [100],
    },
  )

  try {
    await flushMicrotasks()
    const cp = player.save()
    room1.emitSelf({
      id: 'sess-1',
      tick: 1,
      epoch: 1,
      ack: 0,
      state: cp,
      outfit: { crown: false, guards: false },
    })

    // Delta before initial full snapshot must be safely rejected.
    room1.emitCombat([COMBAT_WIRE_DELTA, 1])

    const full1 = encoder.encodeFull(
      makeCombatFrame(1, {
        fighters: [
          makeFighter('sess-1', {
            weapon: 'bow',
            action: 'draw',
            durationMs: 650,
            equipped: true,
            aiming: true,
            cooldownsMs: [6000, 0, 0, 0],
          }),
        ],
        target: { hp: 480, maxHp: 500, respawnMs: 0, warningMs: 1150, exposedMs: 0 },
      }),
    )
    assert.equal(full1[0], COMBAT_WIRE_FULL)
    room1.emitCombat(full1)

    const delta2 = encoder.encodeDelta(
      makeCombatFrame(2, {
        fighters: [
          makeFighter('sess-1', {
            weapon: 'bow',
            action: 'draw',
            progress: 50 / 650,
            durationMs: 650,
            draw: 50 / 650,
            equipped: true,
            aiming: true,
            cooldownsMs: [5950, 0, 0, 0],
          }),
        ],
        target: { hp: 480, maxHp: 500, respawnMs: 0, warningMs: 1100, exposedMs: 0 },
      }),
    )
    assert.deepEqual(delta2, [COMBAT_WIRE_DELTA, 2])
    room1.emitCombat(delta2)

    clock.advance(50)
    assert.equal(combatFrames.length, 2)
    assert.equal(combatFrames[0]!.tick, 1)
    assert.equal(combatFrames[1]!.tick, 2)
    assert.equal(combatFrames[1]!.target.warningMs, 1100)
    assert.deepEqual(combatFrames[1]!.fighters[0]!.cooldownsMs, [5950, 0, 0, 0])
    assert.ok(Math.abs(combatFrames[1]!.fighters[0]!.draw - 50 / 650) <= 0.001)

    // Drop and reconnect: decoder resets, rejects orphan delta, then accepts full reconnect snapshot.
    room1.drop(1006)
    clock.advance(100)
    await flushMicrotasks()

    room2.emitSelf({
      id: 'sess-1',
      tick: 50,
      epoch: 2,
      ack: 0,
      state: cp,
      outfit: { crown: false, guards: false },
    })
    room2.emitCombat([COMBAT_WIRE_DELTA, 50])
    const reconnectFull = encoder.encodeFull(
      makeCombatFrame(50, {
        fighters: [makeFighter('sess-1', { weapon: 'bow', ack: 5, cooldownsMs: [3500, 0, 0, 0] })],
      }),
    )
    room2.emitCombat(reconnectFull)
    clock.advance(50)

    assert.equal(combatFrames.length, 3)
    assert.equal(combatFrames[2]!.tick, 50)
    assert.equal(combatFrames[2]!.fighters[0]!.ack, 5)
    assert.deepEqual(combatFrames[2]!.fighters[0]!.cooldownsMs, [3500, 0, 0, 0])

    // Multi-turn & extreme finite yaw frames decode cleanly on client session under 100ms lag.
    const hugeYawDelta = encoder.encodeDelta(
      makeCombatFrame(51, {
        fighters: [
          makeFighter('sess-1', {
            weapon: 'bow',
            ack: 6,
            equipped: true,
            yaw: 1e14,
            pitch: 0.2,
            cooldownsMs: [3450, 0, 0, 0],
          }),
        ],
      }),
    )
    room2.emitCombat(hugeYawDelta)
    clock.advance(50)
    assert.equal(combatFrames.length, 4)
    assert.ok(
      Math.abs(wrapAngle(combatFrames[3]!.fighters[0]!.yaw - wrapAngle(1e14))) <= 0.002,
    )
  } finally {
    session.dispose()
    player.dispose()
  }
})
