import { Client, ErrorCode, getStateCallbacks, type Room } from 'colyseus.js'
import type { Peer } from '@calyx/shared'
import { wrapAngle } from './predict'

export const CONSENTED_CLOSE_CODE = 4000

export interface WorldJoinOptions {
  readonly name: string
  readonly party?: string
}

export interface WorldStateSnapshot {
  readonly tick: number
  readonly peers: Peer[]
}

export interface WorldRoomCallbacks {
  onSelf(data: unknown): void
  onChat(data: unknown): void
  onNotice(data: unknown): void
  onCombat?(data: unknown): void
  onState(snapshot: WorldStateSnapshot): void
  onPeerAdded(peer: Peer, tick: number): void
  onPeerRemoved(id: string): void
  onError(code: number, message?: string): void
  onLeave(code: number, reason?: string): void
}

export interface WorldRoomHandle {
  readonly sessionId: string
  readonly reconnectionToken: string
  bind(callbacks: WorldRoomCallbacks): void
  send(type: string, data?: unknown): void
  leave(consented?: boolean): Promise<unknown>
}

export interface WorldTransport {
  joinOrCreate(roomName: string, options: WorldJoinOptions): Promise<WorldRoomHandle>
  reconnect(reconnectionToken: string): Promise<WorldRoomHandle>
}

interface ReflectedMapLike<V> {
  forEach?: (cb: (value: V, key: string) => void) => void
  entries?: () => IterableIterator<[string, V]>
}

interface ReflectedWorldState {
  tick?: unknown
  players?: ReflectedMapLike<unknown>
}

interface CollectionProxyLike {
  onAdd?: (cb: (item: unknown, key: string) => void, immediate?: boolean) => () => void
  onRemove?: (cb: (item: unknown, key: string) => void) => () => void
}

function finiteOr(value: unknown, fallback = 0): number {
  return typeof value === 'number' && Number.isFinite(value) ? value : fallback
}

export function readReflectedPeer(raw: unknown, fallbackId: string): Peer | null {
  if (typeof raw !== 'object' || raw === null) return null
  const r = raw as Record<string, unknown>
  const id = typeof r.id === 'string' && r.id.length > 0 ? r.id : fallbackId
  if (!id) return null
  return {
    id,
    name: typeof r.name === 'string' ? r.name : '',
    online: typeof r.online === 'boolean' ? r.online : true,
    x: finiteOr(r.x, 0),
    y: finiteOr(r.y, 0),
    z: finiteOr(r.z, 0),
    yaw: wrapAngle(finiteOr(r.yaw, 0)),
    speed: finiteOr(r.speed, 0),
    verticalSpeed: finiteOr(r.verticalSpeed, 0),
    grounded: Boolean(r.grounded),
    roll: finiteOr(r.roll, -1),
    stamina: finiteOr(r.stamina, 100),
    crown: Boolean(r.crown),
    guards: Boolean(r.guards),
  }
}

export function readWorldStateSnapshot(state: unknown): WorldStateSnapshot | null {
  if (typeof state !== 'object' || state === null) return null
  const s = state as ReflectedWorldState
  const tick = finiteOr(s.tick, 0)
  const peers: Peer[] = []
  const players = s.players
  if (players && typeof players.forEach === 'function') {
    players.forEach((rawPeer, key) => {
      const peer = readReflectedPeer(rawPeer, key)
      if (peer) peers.push(peer)
    })
  } else if (players && typeof players.entries === 'function') {
    for (const [key, rawPeer] of players.entries()) {
      const peer = readReflectedPeer(rawPeer, key)
      if (peer) peers.push(peer)
    }
  }
  return { tick, peers }
}

/**
 * Returns true if a reconnect error indicates the server seat/token has expired or
 * cannot be resumed, so the client should stop retrying that token.
 */
export function isExpiredReconnectError(err: unknown): boolean {
  if (typeof err === 'object' && err !== null && 'code' in err) {
    const code = (err as { code?: unknown }).code
    if (
      code === ErrorCode.MATCHMAKE_EXPIRED ||
      code === ErrorCode.MATCHMAKE_INVALID_ROOM_ID ||
      code === ErrorCode.MATCHMAKE_INVALID_CRITERIA ||
      code === ErrorCode.AUTH_FAILED ||
      code === 404 ||
      code === 410
    ) {
      return true
    }
  }
  const msg = err instanceof Error ? err.message : String(err ?? '')
  return /expired|not found|invalid.*(token|seat|room)|session.*closed/i.test(msg)
}

export function formatTransportError(err: unknown, fallback: string): string {
  if (err instanceof Error && err.message.trim().length > 0) {
    return err.message.trim().slice(0, 160)
  }
  if (typeof err === 'string' && err.trim().length > 0) {
    return err.trim().slice(0, 160)
  }
  return fallback
}

function wrapColyseusRoom(room: Room<ReflectedWorldState>): WorldRoomHandle {
  return {
    get sessionId() {
      return room.sessionId
    },
    get reconnectionToken() {
      return room.reconnectionToken
    },
    bind(callbacks: WorldRoomCallbacks) {
      room.onMessage('self', data => callbacks.onSelf(data))
      room.onMessage('chat', data => callbacks.onChat(data))
      room.onMessage('notice', data => callbacks.onNotice(data))
      room.onMessage('combat', data => callbacks.onCombat?.(data))
      room.onError((code, message) => callbacks.onError(code, message))
      room.onLeave((code, reason) => callbacks.onLeave(code, reason))

      let schemaBound = false
      const bindSchemaCallbacks = (state: ReflectedWorldState | undefined) => {
        if (schemaBound || !state) return
        const $ = getStateCallbacks(room) as unknown as ((instance: unknown) => Record<string, unknown>) | undefined
        if (typeof $ !== 'function') return
        try {
          const rootProxy = $(state)
          const playersProxy = rootProxy?.players as CollectionProxyLike | undefined
          if (playersProxy && typeof playersProxy.onAdd === 'function') {
            schemaBound = true
            playersProxy.onAdd((rawPeer, key) => {
              const peer = readReflectedPeer(rawPeer, key)
              if (peer) callbacks.onPeerAdded(peer, finiteOr(room.state?.tick, 0))
            }, false)
            if (typeof playersProxy.onRemove === 'function') {
              playersProxy.onRemove((rawPeer, key) => {
                const peer = readReflectedPeer(rawPeer, key)
                callbacks.onPeerRemoved(peer ? peer.id : key)
              })
            }
          }
        } catch {
          // Fall back cleanly to atomic onStateChange snapshots if reflection proxy is unavailable.
        }
      }

      // Bind reflection callbacks immediately when handshake already hydrated room.state.
      bindSchemaCallbacks(room.state)

      // Check initial state if already populated before first patch callback.
      const initial = readWorldStateSnapshot(room.state)
      if (initial && initial.peers.length > 0) {
        callbacks.onState(initial)
      }

      room.onStateChange(state => {
        bindSchemaCallbacks(state)
        const snapshot = readWorldStateSnapshot(state)
        if (snapshot) callbacks.onState(snapshot)
      })
    },
    send(type: string, data?: unknown) {
      if (data === undefined) {
        room.send(type)
      } else {
        room.send(type, data)
      }
    },
    leave(consented = true) {
      return room.leave(consented)
    },
  }
}

export function createColyseusTransport(url: string): WorldTransport {
  const client = new Client(url)
  return {
    async joinOrCreate(roomName: string, options: WorldJoinOptions): Promise<WorldRoomHandle> {
      const room = await client.joinOrCreate<ReflectedWorldState>(roomName, options)
      return wrapColyseusRoom(room)
    },
    async reconnect(reconnectionToken: string): Promise<WorldRoomHandle> {
      const room = await client.reconnect<ReflectedWorldState>(reconnectionToken)
      return wrapColyseusRoom(room)
    },
  }
}
