import { WORLD_HZ, type Peer } from '@calyx/shared'
import { wrapAngle } from './predict'

export const INTERP_DELAY_MS = 100
export const MAX_SNAPSHOTS_PER_PEER = 16
export const MAX_TRACKED_PEERS = 64
export const REMOTE_SNAP_DISTANCE = 6.0

const TICK_MS = 1000 / WORLD_HZ

interface PeerSnapshot {
  readonly timeMs: number
  readonly peer: Peer
}

interface PeerTrack {
  latest: Peer
  snapshots: PeerSnapshot[]
  lastTick: number | null
}

function clonePeer(p: Peer): Peer {
  return {
    id: p.id,
    name: p.name,
    online: p.online,
    x: p.x,
    y: p.y,
    z: p.z,
    yaw: wrapAngle(p.yaw),
    speed: p.speed,
    verticalSpeed: p.verticalSpeed,
    grounded: p.grounded,
    roll: p.roll,
    stamina: p.stamina,
    crown: p.crown,
    guards: p.guards,
  }
}

function lerp(a: number, b: number, t: number): number {
  return a + (b - a) * t
}

function lerpRoll(a: number, b: number, t: number): number {
  if (a >= 0 && b >= 0) {
    if (b >= a) return lerp(a, b, t)
    return t < 0.5 ? a : b
  }
  if (a >= 0 && b < 0) {
    return t < 0.5 ? a + (1 - a) * (t * 2) : -1
  }
  if (a < 0 && b >= 0) {
    return t < 0.5 ? -1 : b * ((t - 0.5) * 2)
  }
  return -1
}

function interpolatePair(a: Peer, b: Peer, t: number): Peer {
  const dist = Math.hypot(b.x - a.x, b.y - a.y, b.z - a.z)
  if (dist > REMOTE_SNAP_DISTANCE) {
    return clonePeer(t < 0.5 ? a : b)
  }

  const yawDelta = wrapAngle(b.yaw - a.yaw)
  return {
    id: b.id,
    name: b.name,
    online: b.online,
    x: lerp(a.x, b.x, t),
    y: lerp(a.y, b.y, t),
    z: lerp(a.z, b.z, t),
    yaw: wrapAngle(a.yaw + yawDelta * t),
    speed: lerp(a.speed, b.speed, t),
    verticalSpeed: lerp(a.verticalSpeed, b.verticalSpeed, t),
    grounded: t < 0.5 ? a.grounded : b.grounded,
    roll: lerpRoll(a.roll, b.roll, t),
    stamina: lerp(a.stamina, b.stamina, t),
    crown: b.crown,
    guards: b.guards,
  }
}

/**
 * Buffers bounded remote peer snapshots and samples online remotes ~100ms in the past
 * with shortest-arc wrapped yaw interpolation and zero runaway extrapolation.
 */
export class PeerInterpolator {
  private readonly delayMs: number
  private readonly maxSnapshots: number
  private readonly tracks = new Map<string, PeerTrack>()
  private readonly latestRemotes = new Map<string, Peer>()
  private selfId = ''

  constructor(delayMs = INTERP_DELAY_MS, maxSnapshots = MAX_SNAPSHOTS_PER_PEER) {
    this.delayMs = Math.max(0, delayMs)
    this.maxSnapshots = Math.max(2, maxSnapshots)
  }

  get peers(): ReadonlyMap<string, Peer> {
    return this.latestRemotes
  }

  setSelfId(id: string): void {
    this.selfId = id
    if (id) {
      this.tracks.delete(id)
      this.latestRemotes.delete(id)
    }
  }

  upsertPeer(rawPeer: Peer, nowMs: number, tick?: number): void {
    if (!rawPeer.id || rawPeer.id === this.selfId) return
    const peer = clonePeer(rawPeer)
    let track = this.tracks.get(peer.id)
    if (!track) {
      if (this.tracks.size >= MAX_TRACKED_PEERS) return
      track = {
        latest: peer,
        snapshots: [{ timeMs: nowMs, peer }],
        lastTick: typeof tick === 'number' && Number.isFinite(tick) ? tick : null,
      }
      this.tracks.set(peer.id, track)
      this.latestRemotes.set(peer.id, peer)
      return
    }

    const wasOffline = !track.latest.online
    track.latest = peer
    this.latestRemotes.set(peer.id, peer)

    if (!peer.online) {
      track.snapshots = [{ timeMs: nowMs, peer }]
      track.lastTick = typeof tick === 'number' && Number.isFinite(tick) ? tick : track.lastTick
      return
    }

    if (wasOffline) {
      // Returning from pause/offline starts a fresh timeline instead of sliding across the gap.
      track.snapshots = [{ timeMs: nowMs, peer }]
      track.lastTick = typeof tick === 'number' && Number.isFinite(tick) ? tick : null
      return
    }

    const lastSnap = track.snapshots[track.snapshots.length - 1]
    const hasTick = typeof tick === 'number' && Number.isFinite(tick)
    let sampleTime = nowMs
    if (lastSnap) {
      if (hasTick && track.lastTick !== null && tick === track.lastTick) {
        // Same server tick (e.g. onAdd immediately followed by onStateChange): update in place.
        track.snapshots[track.snapshots.length - 1] = { timeMs: lastSnap.timeMs, peer }
        return
      }
      if (hasTick && track.lastTick !== null && tick > track.lastTick) {
        // Space bursts received in the same millisecond cleanly using server tick delta.
        const dtMs = nowMs - lastSnap.timeMs
        if (dtMs < 1) {
          sampleTime = lastSnap.timeMs + (tick - track.lastTick) * TICK_MS
        } else {
          sampleTime = Math.max(nowMs, lastSnap.timeMs)
        }
      } else if (nowMs <= lastSnap.timeMs) {
        // Replace same-timestamp snapshot in-place instead of dividing by zero later.
        track.snapshots[track.snapshots.length - 1] = { timeMs: lastSnap.timeMs, peer }
        if (hasTick) track.lastTick = tick
        return
      }
    }

    if (hasTick) track.lastTick = tick
    track.snapshots.push({ timeMs: sampleTime, peer })
    while (track.snapshots.length > this.maxSnapshots) {
      track.snapshots.shift()
    }
  }

  /** Reconciles the full atomic roster snapshot for a world tick, evicting removed peers. */
  syncPeers(peers: readonly Peer[], nowMs: number, tick?: number): void {
    const present = new Set<string>()
    for (let i = 0; i < peers.length; i++) {
      const peer = peers[i]
      if (!peer.id || peer.id === this.selfId) continue
      present.add(peer.id)
      this.upsertPeer(peer, nowMs, tick)
    }

    for (const id of this.tracks.keys()) {
      if (!present.has(id)) {
        this.tracks.delete(id)
        this.latestRemotes.delete(id)
      }
    }
  }

  removePeer(id: string): void {
    this.tracks.delete(id)
    this.latestRemotes.delete(id)
  }

  /** Samples all online remote peers at `nowMs - delayMs`, never returning self. */
  sample(nowMs: number): readonly Peer[] {
    const renderTime = nowMs - this.delayMs
    const result: Peer[] = []

    for (const [id, track] of this.tracks) {
      if (id === this.selfId || !track.latest.online) continue
      const snaps = track.snapshots
      if (snaps.length === 0) continue

      if (snaps.length === 1 || renderTime <= snaps[0].timeMs) {
        result.push(clonePeer(snaps[0].peer))
        continue
      }

      const lastIdx = snaps.length - 1
      if (renderTime >= snaps[lastIdx].timeMs) {
        // Clamp cleanly at latest known state; never extrapolate wildly.
        if (snaps.length > 2) {
          snaps.splice(0, snaps.length - 2)
        }
        result.push(clonePeer(snaps[snaps.length - 1].peer))
        continue
      }

      let idx = 0
      while (idx + 1 < lastIdx && snaps[idx + 1].timeMs <= renderTime) {
        idx++
      }

      // Prune snapshots strictly older than the left bracket.
      if (idx > 0) {
        snaps.splice(0, idx)
        idx = 0
      }

      const a = snaps[idx]
      const b = snaps[idx + 1]
      const span = b.timeMs - a.timeMs
      const t = span > 1e-6 ? Math.max(0, Math.min(1, (renderTime - a.timeMs) / span)) : 1
      result.push(interpolatePair(a.peer, b.peer, t))
    }

    return result
  }

  clear(): void {
    this.tracks.clear()
    this.latestRemotes.clear()
  }

  snapshotCount(id: string): number {
    return this.tracks.get(id)?.snapshots.length ?? 0
  }
}
