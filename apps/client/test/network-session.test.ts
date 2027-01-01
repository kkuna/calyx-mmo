import assert from 'node:assert/strict'
import test from 'node:test'
import {
  Movement,
  SPAWN,
  buildArena,
  groundHeight,
  initPhysics,
  type ChatLine,
  type MoveInput,
  type OutfitBits,
  type Peer,
  type SelfSync,
  type SessionView,
} from '@calyx/shared'
import { DEFAULT_WORLD_URL, parseGuestConfig } from '../src/net/config'
import type { LagClock } from '../src/net/lag'
import { createSession, type SessionEvents } from '../src/net/session'
import type {
  WorldJoinOptions,
  WorldRoomCallbacks,
  WorldRoomHandle,
  WorldStateSnapshot,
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

  emitChat(line: ChatLine): void {
    this.callbacks?.onChat(line)
  }

  emitNotice(msg: string): void {
    this.callbacks?.onNotice(msg)
  }

  emitState(snapshot: WorldStateSnapshot): void {
    this.callbacks?.onState(snapshot)
  }

  emitError(code: number, message?: string): void {
    this.callbacks?.onError(code, message)
  }

  drop(code = 1006, reason = ''): void {
    this.callbacks?.onLeave(code, reason)
  }
}

function flushMicrotasks(): Promise<void> {
  return new Promise(resolve => queueMicrotask(() => queueMicrotask(resolve)))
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

function createPlayer() {
  const arena = buildArena()
  const spawn = { ...SPAWN, y: groundHeight(SPAWN.x, SPAWN.z) + 0.05 }
  const player = new Movement(arena, spawn)
  for (let i = 0; i < 30 && !player.state.grounded; i++) {
    player.step(makeMoveInput())
  }
  return player
}

test('parseGuestConfig handles offline solo, guest/party normalization, URL and dev-only lag', () => {
  assert.equal(parseGuestConfig(''), null)
  assert.equal(parseGuestConfig('?party=Reach'), null)
  assert.equal(parseGuestConfig('?guest=%20%20'), null)

  const dev = parseGuestConfig('?guest=Ada%20%20L&party=Sunreach&lag=100', {
    url: 'ws://127.0.0.1:2599',
    allowLag: true,
  })
  assert.deepEqual(dev, {
    name: 'Ada L',
    party: 'Sunreach',
    url: 'ws://127.0.0.1:2599',
    lagMs: 100,
  })

  const prod = parseGuestConfig('?guest=Ada&lag=100', { allowLag: false })
  assert.deepEqual(prod, {
    name: 'Ada',
    party: '',
    url: DEFAULT_WORLD_URL,
    lagMs: 0,
  })
})

test('session lifecycle: ready -> self, delayed 100ms RTT gameplay, chat, party, notice, wear, reset', async () => {
  await initPhysics()
  const player = createPlayer()
  const clock = new FakeClock()
  const room = new FakeRoom('sess-1', 'room-1:tok-1')
  const joins: WorldJoinOptions[] = []

  const transport: WorldTransport = {
    async joinOrCreate(_roomName, options) {
      joins.push(options)
      return room
    },
    async reconnect() {
      throw new Error('unexpected reconnect')
    },
  }

  const statuses: SessionView[] = []
  const chats: ChatLine[] = []
  const outfits: OutfitBits[] = []
  let snaps = 0

  const events: SessionEvents = {
    status: v => statuses.push(v),
    chat: l => chats.push(l),
    outfit: g => outfits.push(g),
    snap: () => snaps++,
  }

  const session = createSession(player, events, {
    config: { name: 'Ada', party: 'Reach', url: DEFAULT_WORLD_URL, lagMs: 100 },
    transport,
    clock,
  })

  try {
    // Initial callbacks are deferred to next microtask.
    assert.equal(statuses.length, 0)
    assert.equal(session.phase, 'connecting')

    await flushMicrotasks()
    assert.equal(joins.length, 1)
    assert.deepEqual(joins[0], { name: 'Ada', party: 'Reach' })
    assert.deepEqual(room.sent, [{ type: 'ready', data: undefined }])

    // Inbound self is delayed by lagMs / 2 = 50ms.
    const cp0 = player.save()
    room.emitSelf({
      id: 'sess-1',
      tick: 1,
      epoch: 1,
      ack: 0,
      state: cp0,
      outfit: { crown: false, guards: false },
    })
    assert.equal(session.phase, 'connecting')
    clock.advance(49)
    assert.equal(session.phase, 'connecting')
    clock.advance(1)
    assert.equal(session.phase, 'online')
    assert.equal(session.selfId, 'sess-1')
    assert.equal(snaps, 1)
    assert.deepEqual(outfits[0], { crown: false, guards: false })

    // Outbound 3-frame input batch is also delayed by 50ms (total 100ms RTT).
    session.step(makeMoveInput({ z: -1 }))
    session.step(makeMoveInput({ z: -1 }))
    session.step(makeMoveInput({ z: -1 }))
    assert.equal(room.sent.filter(m => m.type === 'input').length, 0)
    clock.advance(49)
    assert.equal(room.sent.filter(m => m.type === 'input').length, 0)
    clock.advance(1)
    const inputs = room.sent.filter(m => m.type === 'input')
    assert.equal(inputs.length, 1)
    const batchPayload = inputs[0].data as unknown as { epoch: number; frames: unknown[] }
    assert.equal(batchPayload.epoch, 1)
    assert.equal(batchPayload.frames.length, 3)

    // Remote state updates go through the same 50ms inbound delay and exclude self from sample().
    room.emitState({
      tick: 2,
      peers: [makePeer('sess-1', { name: 'Ada' }), makePeer('sess-2', { name: 'Ben', x: 4 })],
    })
    assert.equal(session.peers.size, 0)
    clock.advance(50)
    assert.equal(session.peers.size, 1)
    assert.equal(session.sample(clock.now()).length, 1)
    assert.equal(session.sample(clock.now())[0].id, 'sess-2')
    assert.equal(statuses[statuses.length - 1].members.length, 2)

    // Chat, wear, notice and room errors.
    session.send('party', '  hello   team  ')
    const chatSent = room.sent.find(m => m.type === 'chat')
    assert.deepEqual(chatSent?.data, { channel: 'party', text: 'hello team' })
    room.emitChat({ id: 1, from: 'sess-1', name: 'Ada', channel: 'party', text: 'hello team' })
    assert.equal(chats.length, 1)

    room.emitNotice('Too far from loom')
    assert.equal(statuses[statuses.length - 1].notice, 'Too far from loom')
    const outfitsBeforeReject = outfits.length
    room.emitSelf({
      id: 'sess-1',
      tick: 2,
      epoch: 1,
      ack: 0,
      state: cp0,
      outfit: { crown: false, guards: false },
    })
    clock.advance(50)
    assert.equal(outfits.length, outfitsBeforeReject + 1)
    assert.deepEqual(outfits[outfits.length - 1], { crown: false, guards: false })

    room.emitError(4216, 'Temporary room error')
    assert.equal(statuses[statuses.length - 1].notice, 'Temporary room error')

    session.wear({ crown: true, guards: false })
    clock.advance(50)
    assert.deepEqual(room.sent.find(m => m.type === 'wear')?.data, { crown: true, guards: false })

    // Reset sends 'reset', ignores old epoch, and snaps + updates outfit on epoch 2.
    session.reset()
    clock.advance(50)
    assert.ok(room.sent.some(m => m.type === 'reset'))
    room.emitSelf({
      id: 'sess-1',
      tick: 3,
      epoch: 1,
      ack: 3,
      state: cp0,
      outfit: { crown: true, guards: false },
    })
    clock.advance(50)
    assert.equal(snaps, 1)

    room.emitSelf({
      id: 'sess-1',
      tick: 4,
      epoch: 2,
      ack: 0,
      state: cp0,
      outfit: { crown: false, guards: false },
    })
    clock.advance(50)
    assert.equal(snaps, 2)
    assert.deepEqual(outfits[outfits.length - 1], { crown: false, guards: false })
  } finally {
    session.dispose()
    player.dispose()
  }
})

test('a manual retry after a short outage still uses the remaining reservation', async () => {
  await initPhysics()
  const player = createPlayer()
  const clock = new FakeClock()
  const original = new FakeRoom('seat', 'local-1')
  const restored = new FakeRoom('seat', 'local-2')
  let joins = 0
  let retries = 0
  const session = createSession(player, {
    status() {}, chat() {}, outfit() {}, snap() {},
  }, {
    config: { name: 'Ada', party: '', url: DEFAULT_WORLD_URL, lagMs: 0 },
    clock,
    reconnectDelaysMs: [100],
    transport: {
      async joinOrCreate() { joins++; return original },
      async reconnect() {
        if (++retries === 1) throw new Error('Offline')
        return restored
      },
    },
  })
  try {
    await flushMicrotasks()
    const sync = { id: 'seat', tick: 1, epoch: 1, ack: 0, state: player.save(), outfit: { crown: true, guards: false } }
    original.emitSelf(sync)
    original.drop(1006)
    clock.advance(100)
    await flushMicrotasks()
    assert.equal(session.phase, 'disconnected')
    clock.advance(10_000)
    session.retry()
    await flushMicrotasks()
    restored.emitSelf({ ...sync, tick: 203, epoch: 2 })
    assert.equal(session.phase, 'online')
    assert.equal(joins, 1)
    assert.equal(retries, 2)
  } finally {
    session.dispose()
    player.dispose()
  }
})

test('controlled drop triggers automatic reconnect without duplicates, and expired token falls back cleanly on retry()', async () => {
  await initPhysics()
  const player = createPlayer()
  const clock = new FakeClock()
  const room1 = new FakeRoom('sess-1', 'room-1:tok-1')
  const room2 = new FakeRoom('sess-1', 'room-1:tok-2')
  const room3 = new FakeRoom('sess-3', 'room-1:tok-3')

  let joinCalls = 0
  let reconnectCalls = 0
  let reconnectBehavior: 'fail-temp' | 'succeed' | 'expired' = 'fail-temp'

  const transport: WorldTransport = {
    async joinOrCreate() {
      joinCalls++
      return joinCalls === 1 ? room1 : room3
    },
    async reconnect(token) {
      reconnectCalls++
      if (reconnectBehavior === 'fail-temp') {
        throw new Error('ECONNREFUSED')
      }
      if (reconnectBehavior === 'expired') {
        const err = new Error('Reconnection token expired') as Error & { code: number }
        err.code = 4214
        throw err
      }
      assert.equal(token, 'room-1:tok-1')
      return room2
    },
  }

  const phases: string[] = []
  let snaps = 0
  const session = createSession(
    player,
    {
      status: v => phases.push(v.phase),
      chat: () => {},
      outfit: () => {},
      snap: () => snaps++,
    },
    {
      config: { name: 'Ada', party: '', url: DEFAULT_WORLD_URL, lagMs: 0 },
      transport,
      clock,
      reconnectDelaysMs: [200, 400, 800],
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
      outfit: { crown: true, guards: false },
    })
    assert.equal(session.phase, 'online')
    assert.equal(joinCalls, 1)

    // Controlled nonconsented drop: pauses prediction and starts automatic reconnect.
    room1.drop(1006, 'network lost')
    assert.equal(session.phase, 'reconnecting')
    session.step(makeMoveInput({ z: -1 }))
    assert.equal(room1.sent.filter(m => m.type === 'input').length, 0)

    // First reconnect attempt fails transiently at 200ms.
    clock.advance(200)
    await flushMicrotasks()
    assert.equal(reconnectCalls, 1)
    assert.equal(session.phase, 'reconnecting')

    // Second reconnect attempt succeeds at +400ms with same identity and no duplicate joinOrCreate.
    reconnectBehavior = 'succeed'
    clock.advance(400)
    await flushMicrotasks()
    assert.equal(reconnectCalls, 2)
    assert.equal(joinCalls, 1)
    assert.deepEqual(room2.sent, [{ type: 'ready', data: undefined }])

    room2.emitSelf({
      id: 'sess-1',
      tick: 10,
      epoch: 2,
      ack: 0,
      state: cp,
      outfit: { crown: true, guards: false },
    })
    assert.equal(session.phase, 'online')
    assert.equal(snaps, 2)

    // Drop again with an expired token -> transitions cleanly to disconnected.
    reconnectBehavior = 'expired'
    room2.drop(1006)
    assert.equal(session.phase, 'reconnecting')
    clock.advance(200)
    await flushMicrotasks()
    assert.equal(session.phase, 'disconnected')

    // Manual retry() performs fresh joinOrCreate and accepts reset epoch=1 cleanly!
    session.retry()
    await flushMicrotasks()
    assert.equal(joinCalls, 2)
    room3.emitSelf({
      id: 'sess-3',
      tick: 1,
      epoch: 1,
      ack: 0,
      state: cp,
      outfit: { crown: false, guards: false },
    })
    assert.equal(session.phase, 'online')
    assert.equal(session.selfId, 'sess-3')
    assert.equal(snaps, 3)
  } finally {
    session.dispose()
    player.dispose()
  }
})

test('dispose leaves active or late-resolving rooms cleanly, cancels timers, and emits no post-dispose callbacks', async () => {
  await initPhysics()
  const player = createPlayer()
  const clock = new FakeClock()
  const lateRoom = new FakeRoom('sess-late', 'room-1:late')
  let resolveJoin!: (room: WorldRoomHandle) => void

  const transport: WorldTransport = {
    joinOrCreate() {
      return new Promise(resolve => {
        resolveJoin = resolve
      })
    },
    async reconnect() {
      throw new Error('unused')
    },
  }

  let callbacksAfterDispose = 0
  let isDisposed = false
  const session = createSession(
    player,
    {
      status: () => { if (isDisposed) callbacksAfterDispose++ },
      chat: () => { if (isDisposed) callbacksAfterDispose++ },
      outfit: () => { if (isDisposed) callbacksAfterDispose++ },
      snap: () => { if (isDisposed) callbacksAfterDispose++ },
    },
    {
      config: { name: 'Ada', party: '', url: DEFAULT_WORLD_URL, lagMs: 100 },
      transport,
      clock,
    },
  )

  try {
    await flushMicrotasks()
    isDisposed = true
    session.dispose()
    session.dispose() // idempotent

    // Late-resolving joinOrCreate must immediately leave cleanly so no duplicate ghost stays on server.
    resolveJoin(lateRoom)
    await flushMicrotasks()
    assert.deepEqual(lateRoom.leaves, [true])
    assert.equal(clock.activeTimers, 0)
    assert.equal(callbacksAfterDispose, 0)
    assert.deepEqual(session.sample(1000), [])
  } finally {
    player.dispose()
  }
})
