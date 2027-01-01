import assert from 'node:assert/strict'
import http from 'node:http'
import { describe, it } from 'node:test'
import { Client, type Room } from 'colyseus.js'
import {
  buildArena,
  groundHeight,
  initPhysics,
  Movement,
  SPAWN,
  WORLD_ROOM,
  type ChatLine,
  type InputFrame,
  type Peer,
  type SelfSync,
} from '@calyx/shared'
import { startWorldServer } from '../src/server'
import { settleOnGround, SPAWN_SLOTS, spawnPointForSlot } from '../src/rooms/spawnSlots'

const TEST_PORT = 0

interface SchemaWorldView {
  tick: number
  players: {
    size: number
    get(id: string): Peer | undefined
    forEach(cb: (peer: Peer, id: string) => void): void
  }
}

interface GuestHarness {
  client: Client
  room: Room<SchemaWorldView>
  selfLog: SelfSync[]
  chatLog: ChatLine[]
  noticeLog: string[]
  latestSelf(): SelfSync
  waitForSelf(predicate: (sync: SelfSync) => boolean, timeoutMs?: number): Promise<SelfSync>
  waitForChat(predicate: (line: ChatLine) => boolean, timeoutMs?: number): Promise<ChatLine>
  waitForNotice(predicate: (msg: string) => boolean, timeoutMs?: number): Promise<string>
  waitForState(predicate: (state: SchemaWorldView) => boolean, timeoutMs?: number): Promise<SchemaWorldView>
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
    await sleep(15)
  }
  throw new Error(`Timed out waiting for: ${label}`)
}

function attachGuestHarness(client: Client, room: Room<SchemaWorldView>): GuestHarness {
  const selfLog: SelfSync[] = []
  const chatLog: ChatLine[] = []
  const noticeLog: string[] = []

  // This harness asserts movement and chat. The combat suite checks the separate channel.
  room.onMessage('combat', () => {})
  room.onMessage('self', (msg: SelfSync) => {
    selfLog.push(msg)
  })
  room.onMessage('chat', (line: ChatLine) => {
    chatLog.push(line)
  })
  room.onMessage('notice', (notice: string) => {
    noticeLog.push(notice)
  })

  return {
    client,
    room,
    selfLog,
    chatLog,
    noticeLog,
    latestSelf() {
      const last = selfLog[selfLog.length - 1]
      assert.ok(last, 'Expected at least one self sync message')
      return last
    },
    waitForSelf(predicate, timeoutMs = 3000) {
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
    waitForChat(predicate, timeoutMs = 3000) {
      return waitFor(
        () => chatLog.find(predicate),
        'matching chat line',
        timeoutMs,
      )
    },
    waitForNotice(predicate, timeoutMs = 3000) {
      return waitFor(
        () => noticeLog.find(predicate),
        'matching notice',
        timeoutMs,
      )
    },
    waitForState(predicate, timeoutMs = 3000) {
      return waitFor(
        () => (room.state && room.state.players && predicate(room.state) ? room.state : undefined),
        'matching world state',
        timeoutMs,
      )
    },
  }
}

async function connectGuest(
  url: string,
  options: { name: string; party?: string },
): Promise<GuestHarness> {
  const client = new Client(url)
  const room = await client.joinOrCreate<SchemaWorldView>(WORLD_ROOM, options)
  const harness = attachGuestHarness(client, room)
  room.send('ready')
  await harness.waitForSelf((s) => s.epoch === 1 && s.ack === 0)
  await harness.waitForState((st) => st.players.get(room.sessionId) !== undefined)
  return harness
}

describe('Part 2 authoritative world server', () => {
  it('all 20 spawn slots settle safely on ground with distinct spacing', async () => {
    await initPhysics()
    const arena = buildArena()

    assert.equal(SPAWN_SLOTS.length, 20)
    assert.deepEqual(SPAWN_SLOTS[0], SPAWN)

    for (let i = 0; i < SPAWN_SLOTS.length; i++) {
      for (let j = i + 1; j < SPAWN_SLOTS.length; j++) {
        const a = SPAWN_SLOTS[i]!
        const b = SPAWN_SLOTS[j]!
        const dist = Math.hypot(a.x - b.x, a.z - b.z)
        assert.ok(dist >= 1.8, `Spawn slots ${i} and ${j} too close: ${dist.toFixed(2)}m`)
      }
    }

    const movement = new Movement(arena, spawnPointForSlot(0))
    try {
      for (let i = 0; i < SPAWN_SLOTS.length; i++) {
        const pt = spawnPointForSlot(i)
        movement.reset(pt)
        settleOnGround(movement)
        assert.equal(movement.state.grounded, true, `Slot ${i} not grounded`)
        assert.equal(movement.state.yaw, 0, `Slot ${i} yaw not neutral`)
        assert.ok(
          movement.state.y >= groundHeight(movement.state.x, movement.state.z) - 0.08,
          `Slot ${i} fell below ground mesh`,
        )
      }
    } finally {
      movement.dispose()
    }
  })

  it('runs 3 real guests with authoritative movement, party chat, loom wear, reset, and reconnect', async () => {
    const server = await startWorldServer({
      port: TEST_PORT,
      room: {
        reconnectSeconds: 12,
        chatWindowMs: 4000,
        chatMaxInWindow: 4,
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
      // Health check on localhost-only listener
      const healthRes = await fetch(`http://127.0.0.1:${server.port}/health`)
      assert.equal(healthRes.status, 200)
      assert.deepEqual(await healthRes.json(), { ok: true })

      // Reject empty / control-char guest names
      const badClient = new Client(server.url)
      await assert.rejects(
        () => badClient.joinOrCreate(WORLD_ROOM, { name: '   ' }),
        /guest name/i,
      )
      await assert.rejects(
        () => badClient.joinOrCreate(WORLD_ROOM, { name: 'Bad\u202eName' }),
        /guest name/i,
      )

      // Connect 3 guests: two named "Alice" in normalized party "Alpha"/"alpha", one "Bob" in "Beta"
      const alice = await connectGuest(server.url, { name: 'Alice', party: 'Alpha' })
      trackRoom(alice.room)
      const alice2 = await connectGuest(server.url, { name: 'Alice', party: '  alpha ' })
      trackRoom(alice2.room)
      const bob = await connectGuest(server.url, { name: 'Bob', party: 'Beta' })
      trackRoom(bob.room)

      // Wait for all 3 clients to observe all 3 players via schema reflection
      for (const guest of [alice, alice2, bob]) {
        await guest.waitForState((st) => st.players.size === 3)
      }

      const peerA = alice.room.state.players.get(alice.room.sessionId)!
      const peerA2 = alice.room.state.players.get(alice2.room.sessionId)!
      const peerB = alice.room.state.players.get(bob.room.sessionId)!

      // Opaque server ids distinct from names, deduplicated display names
      assert.notEqual(peerA.id, peerA.name)
      assert.notEqual(peerA.id, peerA2.id)
      assert.notEqual(peerA2.id, peerB.id)
      assert.equal(peerA.name, 'Alice')
      assert.equal(peerA2.name, 'Alice 2')
      assert.equal(peerB.name, 'Bob')

      // Distinctive spawns with slot 0 at SPAWN center and neutral yaw
      assert.ok(Math.hypot(peerA.x - SPAWN.x, peerA.z - SPAWN.z) < 0.05)
      assert.ok(Math.hypot(peerA.x - peerA2.x, peerA.z - peerA2.z) >= 1.8)
      assert.ok(Math.hypot(peerA.x - peerB.x, peerA.z - peerB.z) >= 1.8)
      assert.ok(Math.hypot(peerA2.x - peerB.x, peerA2.z - peerB.z) >= 1.8)
      assert.equal(peerA.yaw, 0)
      assert.equal(peerA.grounded, true)

      // Verify 20 Hz tick advances
      const startTick = alice.latestSelf().tick
      const laterSelf = await alice.waitForSelf((s) => s.tick >= startTick + 3)
      assert.ok(laterSelf.tick >= startTick + 3)

      // --- Deterministic authoritative movement + 3-substep input batching ---
      const arena = buildArena()
      const localSim = new Movement(arena, spawnPointForSlot(0))
      try {
        const baseline = alice.latestSelf()
        localSim.restore(baseline.state)

        let seq = 0
        for (let batch = 0; batch < 10; batch++) {
          const frames: InputFrame[] = []
          for (let f = 0; f < 3; f++) {
            seq += 1
            const frame: InputFrame = {
              seq,
              x: 0,
              z: -1,
              cameraYaw: 0,
              sprint: true,
              jump: false,
              dodge: false,
            }
            localSim.step(frame)
            frames.push(frame)
          }
          alice.room.send('input', { epoch: baseline.epoch, frames })
          await sleep(45)
        }

        const synced = await alice.waitForSelf((s) => s.epoch === 1 && s.ack === 30)
        assert.equal(synced.epoch, 1)
        assert.equal(synced.ack, 30)
        assert.ok(
          Math.abs(synced.state.x - localSim.state.x) < 1e-5 &&
            Math.abs(synced.state.y - localSim.state.y) < 1e-5 &&
            Math.abs(synced.state.z - localSim.state.z) < 1e-5,
          `Server replay drifted from deterministic client sim: server=(${synced.state.x},${synced.state.y},${synced.state.z}) local=(${localSim.state.x},${localSim.state.y},${localSim.state.z})`,
        )
        assert.ok(synced.state.z < SPAWN.z - 2.0, 'Alice should have moved forward (-Z)')

        // Bob observes Alice's moved position through 20 Hz schema patches
        await bob.waitForState((st) => {
          const p = st.players.get(alice.room.sessionId)
          return p !== undefined && Math.abs(p.z - synced.state.z) < 0.05
        })

        // Tab-blur protection: stop sending inputs mid-sprint; server must decelerate to 0, not extrapolate forever
        const settledAfterBlur = await alice.waitForSelf(
          (s) => s.tick > synced.tick + 5 && s.state.speed < 0.01 && s.state.grounded,
          3000,
        )
        assert.ok(settledAfterBlur.state.speed < 0.01)
        assert.ok(
          settledAfterBlur.state.z > synced.state.z - 2.5,
          'Blurred player must decelerate promptly instead of extrapolating sprint forever',
        )
      } finally {
        localSim.dispose()
      }

      // --- Forged input rejection & gap resync ---
      const bobBefore = bob.latestSelf()
      // Invalid axis magnitude (> 1.001) must be ignored
      bob.room.send('input', {
        epoch: bobBefore.epoch,
        frames: [{ seq: 1, x: 50, z: 0, cameraYaw: 0, sprint: false, jump: false, dodge: false }],
      })
      await sleep(120)
      assert.equal(bob.latestSelf().ack, 0)
      assert.ok(Math.hypot(bob.latestSelf().state.x - bobBefore.state.x, bob.latestSelf().state.z - bobBefore.state.z) < 0.01)

      // Forward seq gap triggers clean epoch bump & resync
      bob.room.send('input', {
        epoch: bobBefore.epoch,
        frames: [{ seq: 10, x: 0, z: -1, cameraYaw: 0, sprint: false, jump: false, dodge: false }],
      })
      const bobResynced = await bob.waitForSelf((s) => s.epoch === bobBefore.epoch + 1 && s.ack === 0)
      assert.equal(bobResynced.epoch, 2)
      bob.room.send('input', {
        epoch: bobResynced.epoch,
        frames: [
          { seq: 1, x: 0, z: -1, cameraYaw: 0, sprint: false, jump: false, dodge: false },
          { seq: 2, x: 0, z: -1, cameraYaw: 0, sprint: false, jump: false, dodge: false },
          { seq: 3, x: 0, z: -1, cameraYaw: 0, sprint: false, jump: false, dodge: false },
        ],
      })
      await bob.waitForSelf((s) => s.epoch === 2 && s.ack === 3)

      // --- Chat routing (/say vs /party), sanitization, and rate limit ---
      alice.room.send('chat', { channel: 'say', text: '  Hello   valley!  ' })
      for (const guest of [alice, alice2, bob]) {
        const line = await guest.waitForChat((l) => l.channel === 'say' && l.text === 'Hello valley!')
        assert.equal(line.from, alice.room.sessionId)
        assert.equal(line.name, 'Alice')
      }

      // Party chat reaches Alice and Alice 2 (normalized "alpha"), never Bob ("Beta")
      alice.room.send('chat', { channel: 'party', text: 'Alpha rally' })
      await alice.waitForChat((l) => l.channel === 'party' && l.text === 'Alpha rally')
      await alice2.waitForChat((l) => l.channel === 'party' && l.text === 'Alpha rally')
      await sleep(120)
      assert.equal(
        bob.chatLog.some((l) => l.text === 'Alpha rally'),
        false,
        'Bob in Beta party must not receive Alpha party chat',
      )

      // Invalid chat rejected with notice
      bob.room.send('chat', { channel: 'say', text: 'bad\u202etext' })
      await bob.waitForNotice((n) => n.length > 0)

      // Chat rate limit (chatMaxInWindow: 4 in 4000ms)
      const noticesBeforeBurst = bob.noticeLog.length
      for (let i = 1; i <= 5; i++) {
        bob.room.send('chat', { channel: 'say', text: `burst ${i}` })
      }
      await bob.waitForChat((l) => l.text === 'burst 4')
      await waitFor(
        () => (bob.noticeLog.length > noticesBeforeBurst ? bob.noticeLog[bob.noticeLog.length - 1] : undefined),
        'rate limit notice',
      )
      await sleep(100)
      assert.equal(
        alice.chatLog.some((l) => l.text === 'burst 5'),
        false,
        'Rate-limited 5th chat message must not be delivered',
      )

      // --- Wear validation: rejected away from loom, accepted on workshop terrace, cleared on reset ---
      const aliceNoticesBeforeWear = alice.noticeLog.length
      alice.room.send('wear', { crown: true, guards: true })
      await waitFor(
        () => (alice.noticeLog.length > aliceNoticesBeforeWear ? alice.noticeLog[alice.noticeLog.length - 1] : undefined),
        'wear distance rejection notice',
      )
      assert.deepEqual(alice.latestSelf().outfit, { crown: false, guards: false })

      // Walk Bob onto the workshop terrace (waystation) using real authoritative inputs
      const walkTo = async (
        guest: GuestHarness,
        waypoints: readonly { x: number; z: number; radius: number }[],
      ) => {
        let current = guest.latestSelf()
        let nextSeq = current.ack
        const epoch = current.epoch
        const sim = new Movement(arena, spawnPointForSlot(0))
        sim.restore(current.state)
        try {
          for (const wp of waypoints) {
            let steps = 0
            while (Math.hypot(wp.x - sim.state.x, wp.z - sim.state.z) > wp.radius) {
              assert.ok(steps < 400, `Failed to reach waypoint (${wp.x}, ${wp.z}) from (${sim.state.x.toFixed(2)}, ${sim.state.z.toFixed(2)})`)
              const frames: InputFrame[] = []
              for (let f = 0; f < 3; f++) {
                const dx = wp.x - sim.state.x
                const dz = wp.z - sim.state.z
                const d = Math.hypot(dx, dz)
                const ix = d > 0.05 ? dx / d : 0
                const iz = d > 0.05 ? dz / d : 0
                nextSeq += 1
                const frame: InputFrame = {
                  seq: nextSeq,
                  x: ix,
                  z: iz,
                  cameraYaw: 0,
                  sprint: false,
                  jump: false,
                  dodge: false,
                }
                sim.step(frame)
                frames.push(frame)
                steps += 1
                if (Math.hypot(wp.x - sim.state.x, wp.z - sim.state.z) <= wp.radius) break
              }
              guest.room.send('input', { epoch, frames })
              await guest.waitForSelf((s) => s.epoch === epoch && s.ack >= nextSeq, 3000)
            }
          }
        } finally {
          sim.dispose()
        }
      }

      // Route from spawn area to the eastern waystation stairs and onto the loom terrace
      await walkTo(bob, [
        { x: 11.1, z: 6.1, radius: 0.6 },
        { x: 15.6, z: 4.8, radius: 0.5 },
      ])

      bob.room.send('wear', { crown: true, guards: true })
      await bob.waitForSelf((s) => s.outfit.crown && s.outfit.guards)
      await alice.waitForState((st) => {
        const p = st.players.get(bob.room.sessionId)
        return p !== undefined && p.crown === true && p.guards === true
      })

      // Reset clears Bob's outfit, returns Bob to spawn slot, increments epoch, resets ack=0
      const bobEpochBeforeReset = bob.latestSelf().epoch
      bob.room.send('reset')
      const bobAfterReset = await bob.waitForSelf(
        (s) => s.epoch === bobEpochBeforeReset + 1 && s.ack === 0,
      )
      assert.deepEqual(bobAfterReset.outfit, { crown: false, guards: false })
      assert.ok(
        Math.hypot(
          bobAfterReset.state.x - SPAWN_SLOTS[2]!.x,
          bobAfterReset.state.z - SPAWN_SLOTS[2]!.z,
        ) < 0.05,
        'Reset should return guest to their assigned spawn slot',
      )

      // --- Graceful non-consented reconnect via room.reconnectionToken ---
      // Move Alice 2 away from spawn first so we verify position is preserved (not reset) on reconnect
      const a2Start = alice2.latestSelf()
      for (let b = 0; b < 5; b++) {
        const base = b * 3
        alice2.room.send('input', {
          epoch: a2Start.epoch,
          frames: [
            { seq: base + 1, x: 0, z: -1, cameraYaw: 0, sprint: false, jump: false, dodge: false },
            { seq: base + 2, x: 0, z: -1, cameraYaw: 0, sprint: false, jump: false, dodge: false },
            { seq: base + 3, x: 0, z: -1, cameraYaw: 0, sprint: false, jump: false, dodge: false },
          ],
        })
      }
      const a2Moved = await alice2.waitForSelf((s) => s.ack === 15)
      assert.ok(a2Moved.state.z < a2Start.state.z - 0.5)

      const savedSessionId = alice2.room.sessionId
      const reconnectToken = alice2.room.reconnectionToken
      assert.ok(reconnectToken, 'Expected reconnectionToken on joined room')

      // Simulate sudden unconsented drop
      await alice2.room.leave(false)

      // Alice sees Alice 2 paused (online=false) with identity preserved
      await alice.waitForState((st) => {
        const p = st.players.get(savedSessionId)
        return p !== undefined && p.online === false && st.players.size === 3
      })

      // Reconnect using room.reconnectionToken
      const reconnectedRoom = trackRoom(
        await alice2.client.reconnect<SchemaWorldView>(reconnectToken),
      )
      const alice2Reconnected = attachGuestHarness(alice2.client, reconnectedRoom)
      reconnectedRoom.send('ready')

      const a2AfterReconnect = await alice2Reconnected.waitForSelf(
        (s) => s.epoch === a2Start.epoch + 1 && s.ack === 0,
      )
      assert.equal(reconnectedRoom.sessionId, savedSessionId)
      assert.equal(a2AfterReconnect.id, savedSessionId)
      assert.ok(
        Math.hypot(
          a2AfterReconnect.state.x - a2Moved.state.x,
          a2AfterReconnect.state.z - a2Moved.state.z,
        ) < 0.05,
        'Reconnect must preserve movement position without resetting',
      )

      // No duplicates; Alice sees Alice 2 back online with same name
      await alice.waitForState((st) => {
        const p = st.players.get(savedSessionId)
        return p !== undefined && p.online === true && p.name === 'Alice 2' && st.players.size === 3
      })

      // Clean consented leave removes Bob immediately
      await bob.room.leave(true)
      await alice.waitForState((st) => st.players.size === 2 && st.players.get(bob.room.sessionId) === undefined)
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

  it('removes guest after reconnect timeout, handles queue overflow resync, and rejects party chat without a party', async () => {
    const server = await startWorldServer({
      port: TEST_PORT,
      room: {
        reconnectSeconds: 1,
        maxInputQueue: 9,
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
      const soloPartyGuest = await connectGuest(server.url, { name: 'Scout' })
      trackRoom(soloPartyGuest.room)
      const dropper = await connectGuest(server.url, { name: 'Drifter' })
      trackRoom(dropper.room)

      await soloPartyGuest.waitForState((st) => st.players.size === 2)

      // Party chat with empty party -> rejected with notice
      soloPartyGuest.room.send('chat', { channel: 'party', text: 'anyone here?' })
      await soloPartyGuest.waitForNotice((n) => /party/i.test(n))
      await sleep(80)
      assert.equal(soloPartyGuest.chatLog.length, 0)

      // Queue overflow (> maxInputQueue=9 frames sent in one burst) triggers clean epoch resync
      const beforeOverflow = soloPartyGuest.latestSelf()
      for (let b = 0; b < 4; b++) {
        const base = b * 3
        soloPartyGuest.room.send('input', {
          epoch: beforeOverflow.epoch,
          frames: [
            { seq: base + 1, x: 0, z: -1, cameraYaw: 0, sprint: false, jump: false, dodge: false },
            { seq: base + 2, x: 0, z: -1, cameraYaw: 0, sprint: false, jump: false, dodge: false },
            { seq: base + 3, x: 0, z: -1, cameraYaw: 0, sprint: false, jump: false, dodge: false },
          ],
        })
      }
      const afterOverflow = await soloPartyGuest.waitForSelf(
        (s) => s.epoch === beforeOverflow.epoch + 1 && s.ack === 0,
      )
      assert.equal(afterOverflow.epoch, beforeOverflow.epoch + 1)
      assert.equal(afterOverflow.ack, 0)

      // Unconsented drop without reconnecting removes Drifter after timeout
      const dropperId = dropper.room.sessionId
      await dropper.room.leave(false)
      await soloPartyGuest.waitForState(
        (st) => st.players.get(dropperId)?.online === false,
      )
      await soloPartyGuest.waitForState(
        (st) => st.players.size === 1 && st.players.get(dropperId) === undefined,
        3500,
      )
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
