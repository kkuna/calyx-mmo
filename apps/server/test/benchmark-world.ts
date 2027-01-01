/**
 * One full loopback room, with three scripted loads and real Colyseus messages.
 * Measures decoded socket payload bytes, excluding HTTP, WS headers, TLS and TCP.
 * No GPU is involved. Results include the cost of running all clients locally.
 */
import assert from 'node:assert/strict'
import { setTimeout as sleep } from 'node:timers/promises'
import { Client, type Room } from 'colyseus.js'
import {
  INPUTS_PER_TICK, MAX_GUESTS, TRAINING, WORLD_HZ, WORLD_ROOM, muzzle,
  type CombatButton, type CombatFrame, type SelfSync,
} from '@calyx/shared'
import { CombatWireDecoder } from '@calyx/shared/combat-wire'
import { startWorldServer } from '../src/server'

const TICK_MS = 1000 / WORLD_HZ
const guests: Guest[] = []
let bytes = 0

class Guest {
  self?: SelfSync
  input = 0
  action = 0
  resets = 0
  missed = 0
  frames = new Map<number, CombatFrame>()

  constructor(readonly room: Room, readonly slot: number) {
    const decoder = new CombatWireDecoder()
    room.onMessage('self', (sync: SelfSync) => {
      const prev = this.self
      if (prev) this.missed += Math.max(0, sync.tick - prev.tick - 1)
      if (prev?.epoch !== sync.epoch) {
        if (prev) this.resets++
        this.input = sync.ack
      }
      this.self = sync
    })
    room.onMessage('combat', (data: unknown) => {
      const frame = decoder.decode(data)
      assert.ok(frame, 'Every combat update must decode')
      this.frames.set(frame.tick, frame)
    })
    for (const type of ['notice', 'chat']) room.onMessage(type, () => {})
    // Colyseus 0.16 exposes the socket on its WebSocketTransport only.
    const transport = room.connection.transport
    assert.ok('ws' in transport && transport.ws instanceof WebSocket, 'Expected the Node WebSocket transport')
    transport.ws.addEventListener('message', ({ data }) => {
      assert.ok(data instanceof ArrayBuffer)
      bytes += data.byteLength
    })
    room.send('ready')
  }

  move(tick: number) {
    const period = 26 + (this.slot % 4) * 4
    const offset = (Math.floor(this.slot / 4) * 4 + tick) % period
    const direction = (this.slot % 3 - 1) * 0.44
    const speed = (offset < period / 2 ? 1 : -1) * (this.slot % 4 === 3 ? 0.53 : 1)
    const frames = Array.from({ length: INPUTS_PER_TICK }, () => ({
      seq: ++this.input, cameraYaw: 0, sprint: false, jump: false, dodge: false,
      x: Math.sin(direction) * speed, z: -Math.cos(direction) * speed,
    }))
    this.room.send('input', { epoch: this.self!.epoch, frames })
  }

  fight(tick: number) {
    const step = tick - (this.slot % 8) * 2
    if (step < 0) return
    const origin = muzzle(this.self!.state)
    const dx = origin.x - TRAINING.x
    const dz = origin.z - TRAINING.z
    const yaw = Math.atan2(dx, dz)
    const pitch = Math.atan2(TRAINING.y + TRAINING.bodyHeight - origin.y, Math.hypot(dx, dz))
    const send = (kind: CombatButton) => this.room.send('action', { seq: ++this.action, kind, yaw, pitch })

    // Stagger 15 archers and 5 spear users instead of synchronizing every attack.
    if (this.slot % 4 !== 3) {
      if (step === 0) send('swap')
      if (step < 14) return
      const phase = (step - 14) % 44
      if (phase === 1) send('press')
      if (phase === 17) send('release')
      if (phase === 24 && this.slot % 3 === 0) send((['skill1', 'skill2', 'skill3'] as const)[this.slot % 4]!)
    } else {
      const phase = step % 39
      if ([6, 14, 22].includes(phase)) send('press')
      if ([7, 15, 23].includes(phase)) send('release')
      if (phase === 26) send('secondary')
      if (phase === 35) send('lower')
    }
  }
}

async function measure(mode: 'idle' | 'moving' | 'battle', ticks: number) {
  const firstTick = guests[0]!.self!.tick
  bytes = 0
  const start = performance.now()
  for (let frame = 0; frame < ticks; frame++) {
    for (const guest of guests) {
      if (mode !== 'idle') guest.move(frame)
      if (mode === 'battle') guest.fight(frame)
    }
    await sleep(Math.max(0, start + (frame + 1) * TICK_MS - performance.now()))
  }
  const seconds = (performance.now() - start) / 1000
  return {
    mode,
    seconds: Number(seconds.toFixed(2)),
    serverHz: Number(((guests[0]!.self!.tick - firstTick) / seconds).toFixed(2)),
    totalMbps: Number((bytes * 8e-6 / seconds).toFixed(3)),
    resets: guests.reduce((total, guest) => total + guest.resets, 0),
    missedTicks: guests.reduce((total, guest) => total + guest.missed, 0),
  }
}

const world = await startWorldServer({ port: 0 })
try {
  for (let slot = 0; slot < MAX_GUESTS; slot++) {
    const room = await new Client(world.url).joinOrCreate(WORLD_ROOM, { name: 'Walker ' + (slot + 1) })
    guests.push(new Guest(room, slot))
  }
  assert.equal(new Set(guests.map(g => g.room.roomId)).size, 1, 'All friends must be in one room')
  const readyBy = Date.now() + 5000
  while (!guests.every(g => g.self && [...g.frames.values()].at(-1)?.fighters.length === MAX_GUESTS)) {
    assert.ok(Date.now() < readyBy, 'Timed out waiting for the full roster at every client')
    await sleep(50)
  }
  for (const guest of guests) guest.frames.clear()
  console.table([await measure('idle', 48), await measure('moving', 96), await measure('battle', 240)])

  // Compare the same server ticks, even if a final frame is still in transit.
  const [leader] = guests
  const lastTick = Math.min(...guests.map(g => [...g.frames.keys()].at(-1) ?? -1))
  let hits = 0
  const attackers = new Set<string>()
  for (const [tick, frame] of leader!.frames) {
    if (tick > lastTick) break
    for (const event of frame.events) {
      if (event.kind === 'hit' && event.target === 'dummy') hits++
      if (event.kind === 'arrow' || event.kind === 'swing') attackers.add(event.source)
    }
    for (const peer of guests.slice(1)) {
      const received = peer.frames.get(tick)
      assert.equal(received?.fighters.length, MAX_GUESTS)
      assert.equal(received?.target.hp, frame.target.hp, 'Target health diverged at tick ' + tick)
      assert.deepEqual(received?.events, frame.events, 'Events diverged at tick ' + tick)
    }
  }
  assert.equal(attackers.size, MAX_GUESTS)
  assert.ok(hits > 0, 'The exercise must include actual damage')
  console.log(attackers.size, 'attackers in one room,', hits, 'hits. All clients agreed on damage and events.')
} finally {
  await Promise.allSettled(guests.map(g => g.room.leave(true)))
  await world.stop()
}
