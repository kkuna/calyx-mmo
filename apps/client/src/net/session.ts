import {
  WORLD_ROOM,
  chatText,
  type ChatChannel,
  type ChatLine,
  type CombatFrame,
  type CombatIntent,
  type Member,
  type MoveInput,
  type Movement,
  type OutfitBits,
  type Peer,
  type Phase,
  type SelfSync,
  type SessionView,
} from '@calyx/shared'
import { CombatWireDecoder, decodeCombatMessage, sanitizeCombatIntent } from './combat'
import { parseGuestConfig, type GuestConfig } from './config'
import { PeerInterpolator } from './interpolate'
import { createLagPipes, defaultLagClock, type LagClock } from './lag'
import { Predictor, isValidCheckpoint, type PredictablePlayer } from './predict'
import {
  CONSENTED_CLOSE_CODE,
  createColyseusTransport,
  formatTransportError,
  isExpiredReconnectError,
  type WorldRoomHandle,
  type WorldStateSnapshot,
  type WorldTransport,
} from './transport'

export interface SessionEvents {
  status(view: SessionView): void
  chat(line: ChatLine): void
  outfit(gear: OutfitBits): void
  snap(): void
  combat?(frame: CombatFrame): void
}

export interface Session {
  readonly selfId: string
  readonly phase: Phase
  readonly peers: ReadonlyMap<string, Peer>
  step(input: MoveInput): void
  action(intent: CombatIntent): void
  sample(nowMs: number): readonly Peer[]
  send(channel: ChatChannel, text: string): void
  wear(outfit: OutfitBits): void
  reset(): void
  retry(): void
  dispose(): void
}

export interface CreateSessionOptions {
  readonly config: GuestConfig
  readonly transport: WorldTransport
  readonly clock?: LagClock
  readonly reconnectDelaysMs?: readonly number[]
}

/**
 * Total automatic retry window is ~9.25s, fitting comfortably inside the server's
 * ~12s allowReconnection reservation without racing expiry or spawning duplicates.
 */
export const DEFAULT_RECONNECT_DELAYS_MS: readonly number[] = [
  250, 500, 1000, 1500, 2000, 2000, 2000,
]

const NOTICE_STRIP_RE = /[\p{Cc}\p{Zl}\p{Zp}\p{Bidi_Control}]+/gu
const NOTICE_SPACE_RE = /[ \p{Zs}]+/gu

function sanitizeNotice(raw: unknown): string {
  if (typeof raw !== 'string') return ''
  return raw.replace(NOTICE_STRIP_RE, ' ').replace(NOTICE_SPACE_RE, ' ').trim().slice(0, 200)
}

function parseSelfSync(raw: unknown): SelfSync | null {
  if (typeof raw !== 'object' || raw === null) return null
  const s = raw as Record<string, unknown>
  if (typeof s.id !== 'string' || s.id.length === 0) return null
  if (typeof s.tick !== 'number' || !Number.isFinite(s.tick)) return null
  if (typeof s.epoch !== 'number' || !Number.isSafeInteger(s.epoch) || s.epoch < 0) return null
  if (typeof s.ack !== 'number' || !Number.isSafeInteger(s.ack) || s.ack < 0) return null
  if (!isValidCheckpoint(s.state)) return null
  if (typeof s.outfit !== 'object' || s.outfit === null) return null
  const o = s.outfit as Record<string, unknown>
  if (typeof o.crown !== 'boolean' || typeof o.guards !== 'boolean') return null
  return {
    id: s.id,
    tick: s.tick,
    epoch: s.epoch,
    ack: s.ack,
    state: s.state,
    outfit: { crown: o.crown, guards: o.guards },
  }
}

function parseChatLine(raw: unknown): ChatLine | null {
  if (typeof raw !== 'object' || raw === null) return null
  const c = raw as Record<string, unknown>
  if (typeof c.id !== 'number' || !Number.isFinite(c.id)) return null
  if (typeof c.from !== 'string' || c.from.length === 0) return null
  if (typeof c.name !== 'string' || c.name.length === 0) return null
  if (c.channel !== 'say' && c.channel !== 'party') return null
  const text = chatText(c.text)
  if (!text) return null
  return {
    id: c.id,
    from: c.from,
    name: c.name,
    channel: c.channel,
    text,
  }
}

function membersEqual(a: readonly Member[], b: readonly Member[]): boolean {
  if (a.length !== b.length) return false
  for (let i = 0; i < a.length; i++) {
    if (a[i].id !== b[i].id || a[i].name !== b[i].name || a[i].online !== b[i].online) {
      return false
    }
  }
  return true
}

function cloneMembers(members: readonly Member[]): Member[] {
  return members.map(m => ({ id: m.id, name: m.name, online: m.online }))
}

export function createSession(
  player: PredictablePlayer,
  events: SessionEvents,
  options: CreateSessionOptions,
): Session {
  const { config, transport } = options
  const clock = options.clock ?? defaultLagClock
  const reconnectDelays = options.reconnectDelaysMs ?? DEFAULT_RECONNECT_DELAYS_MS

  const predictor = new Predictor(player)
  const interpolator = new PeerInterpolator()
  const combatDecoder = new CombatWireDecoder()
  const lag = createLagPipes(config.lagMs, clock)

  let phase: Phase = 'connecting'
  let selfId = ''
  let members: Member[] = []
  let notice = ''
  let lastOutfit: OutfitBits | null = null
  let forceOutfitSync = false

  let activeRoom: WorldRoomHandle | null = null
  let reconnectionToken = ''
  let rejoinUntil = 0
  let generation = 0
  let lastCombatTick = -1
  let reconnectTimer: ReturnType<typeof setTimeout> | null = null
  let disposed = false

  function emitStatus(): void {
    if (disposed) return
    events.status({
      phase,
      selfId,
      members: cloneMembers(members),
      party: config.party,
      notice,
    })
  }

  function clearReconnectTimer(): void {
    if (reconnectTimer !== null) {
      clock.clearTimer(reconnectTimer)
      reconnectTimer = null
    }
  }

  function leaveRoomQuietly(room: WorldRoomHandle | null): void {
    if (!room) return
    try {
      void Promise.resolve(room.leave(true)).catch(() => {})
    } catch {
      // Ignore transport teardown errors.
    }
  }

  function applyRosterFromPeers(peers: readonly Peer[]): void {
    const nextMembers: Member[] = peers.map(p => ({
      id: p.id,
      name: p.name,
      online: p.online,
    }))
    if (!membersEqual(members, nextMembers)) {
      members = nextMembers
      emitStatus()
    }
  }

  function applyWorldSnapshot(snapshot: WorldStateSnapshot, gen: number): void {
    if (disposed || gen !== generation) return
    const now = clock.now()
    interpolator.syncPeers(snapshot.peers, now, snapshot.tick)
    applyRosterFromPeers(snapshot.peers)
  }

  function applySelfSync(sync: SelfSync, gen: number): void {
    if (disposed || gen !== generation) return

    let statusChanged = false
    if (sync.id !== selfId) {
      selfId = sync.id
      interpolator.setSelfId(selfId)
      statusChanged = true
    }

    const result = predictor.reconcile(sync)
    if (!result.applied) return

    if (phase !== 'online') {
      phase = 'online'
      notice = ''
      statusChanged = true
    }

    const outfitChanged =
      !lastOutfit ||
      lastOutfit.crown !== sync.outfit.crown ||
      lastOutfit.guards !== sync.outfit.guards
    if (outfitChanged || result.snapped || forceOutfitSync) {
      forceOutfitSync = false
      lastOutfit = { crown: sync.outfit.crown, guards: sync.outfit.guards }
      events.outfit({ crown: sync.outfit.crown, guards: sync.outfit.guards })
    }

    if (statusChanged) emitStatus()
    if (result.snapped) events.snap()
  }

  function applyCombatFrame(frame: CombatFrame, gen: number, room: WorldRoomHandle): void {
    if (disposed || gen !== generation || activeRoom !== room) return
    if (frame.tick <= lastCombatTick) return
    lastCombatTick = frame.tick
    events.combat?.(frame)
  }

  function attachRoom(room: WorldRoomHandle, gen: number): void {
    activeRoom = room
    reconnectionToken = room.reconnectionToken || reconnectionToken
    selfId = room.sessionId || selfId
    interpolator.setSelfId(selfId)
    interpolator.clear()
    members = []
    combatDecoder.reset()
    lastCombatTick = -1
    predictor.beginRoom()
    lag.clear()

    room.bind({
      onSelf(raw) {
        if (disposed || gen !== generation) return
        const sync = parseSelfSync(raw)
        if (!sync) return
        lag.inbound.enqueue(() => applySelfSync(sync, gen))
      },
      onChat(raw) {
        if (disposed || gen !== generation) return
        const line = parseChatLine(raw)
        if (line) events.chat(line)
      },
      onNotice(raw) {
        if (disposed || gen !== generation) return
        const text = sanitizeNotice(raw)
        if (!text) return
        forceOutfitSync = true
        notice = text
        emitStatus()
      },
      onCombat(raw) {
        if (disposed || gen !== generation || activeRoom !== room) return
        if (!events.combat) return
        const frame = decodeCombatMessage(combatDecoder, raw)
        if (!frame) return
        lag.inbound.enqueue(() => applyCombatFrame(frame, gen, room))
      },
      onState(snapshot) {
        if (disposed || gen !== generation) return
        lag.inbound.enqueue(() => applyWorldSnapshot(snapshot, gen))
      },
      onPeerAdded(peer, tick) {
        if (disposed || gen !== generation) return
        lag.inbound.enqueue(() => {
          if (disposed || gen !== generation) return
          if (peer.id !== selfId) {
            interpolator.upsertPeer(peer, clock.now(), tick)
          }
          if (!members.some(m => m.id === peer.id)) {
            members = [...members, { id: peer.id, name: peer.name, online: peer.online }]
            emitStatus()
          }
        })
      },
      onPeerRemoved(id) {
        if (disposed || gen !== generation) return
        lag.inbound.enqueue(() => {
          if (disposed || gen !== generation) return
          interpolator.removePeer(id)
          if (members.some(m => m.id === id)) {
            members = members.filter(m => m.id !== id)
            emitStatus()
          }
        })
      },
      onError(code, message) {
        if (disposed || gen !== generation) return
        const text = sanitizeNotice(message)
        notice = text || `Connection error (${code})`
        emitStatus()
      },
      onLeave(code, reason) {
        if (disposed || gen !== generation) return
        if (activeRoom === room) activeRoom = null
        combatDecoder.reset()
        lastCombatTick = -1
        predictor.pause()
        lag.clear()

        if (code === CONSENTED_CLOSE_CODE || !reconnectionToken) {
          reconnectionToken = ''
          phase = 'disconnected'
          notice = sanitizeNotice(reason) || 'Disconnected from world.'
          emitStatus()
          return
        }

        phase = 'reconnecting'
        rejoinUntil = clock.now() + 12_000
        notice = 'Connection lost — reconnecting...'
        emitStatus()
        scheduleReconnect(gen, 0)
      },
    })

    // Signal readiness only after all message and state handlers are attached.
    room.send('ready')
  }

  function scheduleReconnect(gen: number, attempt: number): void {
    if (disposed || gen !== generation) return
    clearReconnectTimer()

    if (!reconnectionToken || attempt >= reconnectDelays.length) {
      // A manual retry can still recover the same seat after automatic retries run out.
      if (clock.now() >= rejoinUntil) reconnectionToken = ''
      phase = 'disconnected'
      notice = 'Could not reconnect to world.'
      emitStatus()
      return
    }

    const delayMs = reconnectDelays[attempt]
    reconnectTimer = clock.setTimer(() => {
      reconnectTimer = null
      void attemptReconnect(gen, attempt)
    }, delayMs)
  }

  async function attemptReconnect(gen: number, attempt: number): Promise<void> {
    if (disposed || gen !== generation) return
    const token = reconnectionToken
    if (!token) {
      phase = 'disconnected'
      notice = 'Session expired. Reconnect to rejoin.'
      emitStatus()
      return
    }

    try {
      const room = await transport.reconnect(token)
      if (disposed || gen !== generation) {
        leaveRoomQuietly(room)
        return
      }
      attachRoom(room, gen)
    } catch (err) {
      if (disposed || gen !== generation) return
      if (isExpiredReconnectError(err)) {
        reconnectionToken = ''
        phase = 'disconnected'
        notice = 'Session expired. Reconnect to rejoin.'
        emitStatus()
        return
      }
      scheduleReconnect(gen, attempt + 1)
    }
  }

  async function connectFresh(gen: number): Promise<void> {
    if (disposed || gen !== generation) return
    try {
      const joinOptions = config.party
        ? { name: config.name, party: config.party }
        : { name: config.name }
      const room = await transport.joinOrCreate(WORLD_ROOM, joinOptions)
      if (disposed || gen !== generation) {
        leaveRoomQuietly(room)
        return
      }
      attachRoom(room, gen)
    } catch (err) {
      if (disposed || gen !== generation) return
      phase = 'disconnected'
      notice = formatTransportError(err, 'Could not connect to world server.')
      emitStatus()
    }
  }

  function startInitialConnect(): void {
    const gen = ++generation
    phase = 'connecting'
    notice = ''
    emitStatus()
    void connectFresh(gen)
  }

  // Defer initial callbacks and network start to the next microtask so callers
  // receive the Session handle before any SessionEvents fire.
  queueMicrotask(() => {
    if (!disposed && generation === 0) {
      startInitialConnect()
    }
  })

  return {
    get selfId() {
      return selfId
    },
    get phase() {
      return phase
    },
    get peers() {
      return interpolator.peers
    },
    step(input: MoveInput) {
      if (disposed || phase !== 'online' || !activeRoom) return
      const gen = generation
      predictor.step(input, batch => {
        lag.outbound.enqueue(() => {
          if (disposed || gen !== generation || !activeRoom) return
          activeRoom.send('input', batch)
        })
      })
    },
    action(intent: CombatIntent) {
      if (disposed || phase !== 'online' || !activeRoom) return
      const payload = sanitizeCombatIntent(intent)
      if (!payload) return
      const gen = generation
      const room = activeRoom
      lag.outbound.enqueue(() => {
        if (disposed || gen !== generation || activeRoom !== room || phase !== 'online') return
        room.send('action', payload)
      })
    },
    sample(nowMs: number): readonly Peer[] {
      if (disposed) return []
      return interpolator.sample(nowMs)
    },
    send(channel: ChatChannel, text: string) {
      if (disposed) return
      if (channel !== 'say' && channel !== 'party') return
      const clean = chatText(text)
      if (!clean) return
      if (channel === 'party' && !config.party) {
        notice = 'Join a party first (add &party=Name to the URL).'
        emitStatus()
        return
      }
      if (!activeRoom || phase !== 'online') {
        notice = 'Not connected to world.'
        emitStatus()
        return
      }
      activeRoom.send('chat', { channel, text: clean })
    },
    wear(outfit: OutfitBits) {
      if (disposed || phase !== 'online' || !activeRoom) return
      const gen = generation
      const payload: OutfitBits = {
        crown: Boolean(outfit.crown),
        guards: Boolean(outfit.guards),
      }
      lag.outbound.enqueue(() => {
        if (disposed || gen !== generation || !activeRoom) return
        activeRoom.send('wear', payload)
      })
    },
    reset() {
      if (disposed || phase !== 'online' || !activeRoom) return
      const gen = generation
      predictor.requestReset()
      lag.outbound.enqueue(() => {
        if (disposed || gen !== generation || !activeRoom) return
        activeRoom.send('reset')
      })
    },
    retry() {
      if (disposed || phase === 'online') return
      clearReconnectTimer()
      const gen = ++generation
      const prevRoom = activeRoom
      activeRoom = null
      combatDecoder.reset()
      lastCombatTick = -1
      leaveRoomQuietly(prevRoom)
      predictor.pause()
      lag.clear()
      interpolator.clear()
      members = []

      if (reconnectionToken && clock.now() < rejoinUntil) {
        phase = 'reconnecting'
        notice = 'Reconnecting...'
        emitStatus()
        void attemptReconnect(gen, 0)
        return
      }

      reconnectionToken = ''
      phase = 'connecting'
      notice = ''
      emitStatus()
      void connectFresh(gen)
    },
    dispose() {
      if (disposed) return
      disposed = true
      generation++
      clearReconnectTimer()
      const room = activeRoom
      activeRoom = null
      reconnectionToken = ''
      phase = 'disconnected'
      members = []
      combatDecoder.reset()
      lastCombatTick = -1
      predictor.pause()
      lag.dispose()
      interpolator.clear()
      leaveRoomQuietly(room)
    },
  }
}

/**
 * Connects a guest multiplayer session when `?guest=Name` is present in the URL.
 * Returns null for offline solo play.
 */
export function connectSession(player: Movement, events: SessionEvents): Session | null {
  const config = parseGuestConfig()
  if (!config) return null
  return createSession(player, events, {
    config,
    transport: createColyseusTransport(config.url),
  })
}
