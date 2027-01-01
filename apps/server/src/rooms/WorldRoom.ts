import { Deferred, Room, ServerError, type Client } from '@colyseus/core'
import {
  buildArena,
  chatText,
  CombatWorld,
  guestName,
  initPhysics,
  INPUTS_PER_TICK,
  isCombatIntent,
  isInputFrame,
  MAX_GUESTS,
  Movement,
  partyName,
  WORLD_HZ,
  type Arena,
  type ArenaLayout,
  type ChatChannel,
  type ChatLine,
  type CombatActor,
  type CombatFrame,
  type InputFrame,
  type MoveInput,
  type MovementState,
  type OutfitBits,
  type SelfSync,
} from '@calyx/shared'
import { CombatWireEncoder } from '@calyx/shared/combat-wire'
import { createPeerState, syncPeerState, WorldState } from '../schema/WorldState'
import {
  DEFAULT_MAX_CATCHUP_TICKS,
  startFixedStepLoop,
  type FixedStepLoopHandle,
} from './cadence'
import {
  combatFrameChanged,
  consumeActionRateLimit,
  createCombatActor,
  createPlayerActionTracker,
  resetTickActionCounts,
  stripCombatIntent,
  type PlayerActionTracker,
} from './combatChannel'
import { allocateSpawnSlot, settleOnGround, spawnPointForSlot } from './spawnSlots'

export interface WorldRoomConfig {
  reconnectSeconds: number
  chatWindowMs: number
  chatMaxInWindow: number
  actionWindowMs: number
  actionMaxInWindow: number
  actionReleaseReserve: number
  maxInputQueue: number
  maxBatchFrames: number
  idleGraceTicks: number
  maxCatchupTicks: number
}

export const DEFAULT_WORLD_ROOM_CONFIG: Readonly<WorldRoomConfig> = {
  reconnectSeconds: 12,
  chatWindowMs: 4000,
  chatMaxInWindow: 5,
  actionWindowMs: 1000,
  actionMaxInWindow: 60,
  actionReleaseReserve: 16,
  maxInputQueue: 30,
  maxBatchFrames: 12,
  idleGraceTicks: 4,
  maxCatchupTicks: DEFAULT_MAX_CATCHUP_TICKS,
}

interface GuestAuth {
  baseName: string
  party: string
}

interface PlayerRecord {
  id: string
  client: Client<undefined, GuestAuth>
  name: string
  party: string
  partyKey: string
  slotIndex: number
  movement: Movement
  combatActor: CombatActor
  outfit: OutfitBits
  epoch: number
  ack: number
  ready: boolean
  online: boolean
  needsFullCombat: boolean
  inputQueue: InputFrame[]
  idleTicks: number
  lastCameraYaw: number
  chatTimestamps: number[]
  actionTracker: PlayerActionTracker
}

const MAX_NAME_LENGTH = 20
const MAX_STAMINA_EPSILON = 99.999

function isRecord(v: unknown): v is Record<string, unknown> {
  return typeof v === 'object' && v !== null && !Array.isArray(v)
}

function isOutfitBits(v: unknown): v is OutfitBits {
  if (!isRecord(v)) return false
  return typeof v.crown === 'boolean' && typeof v.guards === 'boolean'
}

function allocateUniqueName(baseName: string, activeNames: Iterable<string>): string {
  const taken = new Set<string>()
  for (const name of activeNames) {
    taken.add(name.toLowerCase())
  }
  if (!taken.has(baseName.toLowerCase())) {
    return baseName
  }
  for (let n = 2; n < 1000; n++) {
    const suffix = ` ${n}`
    const stem = baseName.slice(0, Math.max(1, MAX_NAME_LENGTH - suffix.length)).trimEnd()
    const candidate = `${stem}${suffix}`
    if (!taken.has(candidate.toLowerCase())) {
      return candidate
    }
  }
  const fallbackSuffix = ` ${Math.floor(Math.random() * 9000 + 1000)}`
  return `${baseName.slice(0, MAX_NAME_LENGTH - fallbackSuffix.length).trimEnd()}${fallbackSuffix}`
}

/**
 * Sanity check that the player is on the waystation workshop terrace near the loom.
 * Matches Fitting.available() in apps/client/src/engine/fitting.ts with a small
 * latency/reconciliation margin around the raised workshop floor.
 */
function isNearLoom(state: MovementState, workshop: ArenaLayout['waystation']): boolean {
  if (Math.abs(state.y - workshop.y) > 0.6) return false
  const c = Math.cos(workshop.yaw)
  const s = Math.sin(workshop.yaw)
  const dx = state.x - workshop.x
  const dz = state.z - workshop.z
  const u = c * dx - s * dz
  const v = s * dx + c * dz
  return u >= -2.5 && u <= 1.8 && v >= -2.1 && v <= 1.8
}

function needsIdleSettle(state: MovementState): boolean {
  return (
    state.speed > 0.001 ||
    Math.abs(state.verticalSpeed) > 0.001 ||
    !state.grounded ||
    state.roll >= 0 ||
    state.stamina < MAX_STAMINA_EPSILON
  )
}

export class WorldRoom extends Room<WorldState, Record<string, never>, undefined, GuestAuth> {
  protected readonly config: Readonly<WorldRoomConfig> = DEFAULT_WORLD_ROOM_CONFIG

  private arena!: Arena
  private readonly combat = new CombatWorld()
  private readonly combatEncoder = new CombatWireEncoder()
  private readonly players = new Map<string, PlayerRecord>()
  private readonly usedSlots = new Set<number>()
  private readonly pendingReconnections = new Map<string, Deferred<Client>>()
  private readonly scratchCombatActors: CombatActor[] = []
  private readonly scratchReadyPlayers: PlayerRecord[] = []
  private lastCombatFrame: CombatFrame | null = null
  private combatMembershipDirty = false
  private nextChatId = 0
  private cadenceLoop: FixedStepLoopHandle | null = null

  private readonly scratchIdleInput: MoveInput = {
    x: 0,
    z: 0,
    cameraYaw: 0,
    sprint: false,
    jump: false,
    dodge: false,
  }

  override async onCreate(): Promise<void> {
    await initPhysics()
    this.arena = buildArena()
    this.maxClients = MAX_GUESTS
    // Disable Colyseus's coarse setInterval patch timer (which quantizes to 62.5 ms / 16 Hz
    // on Windows) and drive both fixed simulation ticks and schema patches from one bounded
    // monotonic 20 Hz accumulator.
    this.patchRate = 0
    this.state = new WorldState()

    this.onMessage('ready', (client) => {
      this.handleReady(client)
    })

    this.onMessage('input', (client, payload: unknown) => {
      this.handleInput(client, payload)
    })

    this.onMessage('reset', (client) => {
      this.handleReset(client)
    })

    this.onMessage('wear', (client, payload: unknown) => {
      this.handleWear(client, payload)
    })

    this.onMessage('chat', (client, payload: unknown) => {
      this.handleChat(client, payload)
    })

    this.onMessage('action', (client, payload: unknown) => {
      this.handleAction(client, payload)
    })

    this.cadenceLoop = startFixedStepLoop(
      {
        stepMs: 1000 / WORLD_HZ,
        maxCatchupTicks: this.config.maxCatchupTicks,
      },
      () => {
        this.stepWorld()
      },
      () => {
        this.broadcastPatch()
      },
    )
  }

  override onAuth(_client: Client<undefined, GuestAuth>, options: unknown): GuestAuth {
    const raw = isRecord(options) ? options : {}
    const baseName = guestName(raw.name)
    if (!baseName) {
      throw new ServerError(400, 'A valid guest name is required.')
    }
    const party = partyName(raw.party)
    return { baseName, party }
  }

  override onJoin(
    client: Client<undefined, GuestAuth>,
    _options?: unknown,
    auth?: GuestAuth,
  ): void {
    const resolvedAuth = auth ?? { baseName: 'Seeker', party: '' }
    const slotIndex = allocateSpawnSlot(this.usedSlots)
    this.usedSlots.add(slotIndex)

    const activeNames = Array.from(this.players.values(), (p) => p.name)
    const uniqueName = allocateUniqueName(resolvedAuth.baseName, activeNames)

    const spawn = spawnPointForSlot(slotIndex)
    const movement = new Movement(this.arena, spawn)
    settleOnGround(movement)

    const outfit: OutfitBits = { crown: false, guards: false }
    const record: PlayerRecord = {
      id: client.sessionId,
      client,
      name: uniqueName,
      party: resolvedAuth.party,
      partyKey: resolvedAuth.party.toLowerCase(),
      slotIndex,
      movement,
      combatActor: createCombatActor(client.sessionId, movement),
      outfit,
      epoch: 1,
      ack: 0,
      ready: false,
      online: true,
      needsFullCombat: false,
      inputQueue: [],
      idleTicks: 0,
      lastCameraYaw: 0,
      chatTimestamps: [],
      actionTracker: createPlayerActionTracker(),
    }

    this.players.set(client.sessionId, record)
    this.combat.join(client.sessionId)
    this.state.players.set(
      client.sessionId,
      createPeerState(record.id, record.name, movement.state, outfit, true),
    )
  }

  override async onLeave(client: Client<undefined, GuestAuth>, consented?: boolean): Promise<void> {
    const record = this.players.get(client.sessionId)
    if (!record) return

    if (consented) {
      this.removePlayer(client.sessionId)
      return
    }

    // Pause player during brief link loss while preserving identity, pose, outfit, and combat seat.
    // Removing them from active combat actors lets CombatWorld clear held inputs without leaving.
    record.online = false
    record.ready = false
    record.needsFullCombat = false
    record.inputQueue.length = 0
    record.idleTicks = 0
    this.combatMembershipDirty = true
    const peer = this.state.players.get(client.sessionId)
    if (peer) {
      peer.online = false
    }

    let deferred: Deferred<Client>
    try {
      deferred = this.allowReconnection(client, this.config.reconnectSeconds)
    } catch {
      this.removePlayer(client.sessionId)
      return
    }

    this.pendingReconnections.set(client.sessionId, deferred)

    try {
      const reconnectedClient = await deferred
      const current = this.players.get(client.sessionId)
      if (!current) return

      current.client = reconnectedClient as Client<undefined, GuestAuth>
      current.online = true
      current.ready = false
      current.needsFullCombat = false
      current.inputQueue.length = 0
      current.idleTicks = 0
      current.epoch += 1
      current.ack = 0

      const reconnectedPeer = this.state.players.get(client.sessionId)
      if (reconnectedPeer) {
        reconnectedPeer.online = true
      }
    } catch {
      this.removePlayer(client.sessionId)
    } finally {
      if (this.pendingReconnections.get(client.sessionId) === deferred) {
        this.pendingReconnections.delete(client.sessionId)
      }
    }
  }

  override onBeforeShutdown(): void {
    this.stopCadenceLoop()
    this.rejectPendingReconnections()
    super.onBeforeShutdown()
  }

  override onDispose(): void {
    this.stopCadenceLoop()
    this.rejectPendingReconnections()
    for (const record of this.players.values()) {
      record.movement.dispose()
    }
    this.players.clear()
    this.usedSlots.clear()
    this.scratchCombatActors.length = 0
    this.scratchReadyPlayers.length = 0
    this.lastCombatFrame = null
    this.combatEncoder.reset()
    this.combatMembershipDirty = false
  }

  private stopCadenceLoop(): void {
    if (this.cadenceLoop) {
      this.cadenceLoop.stop()
      this.cadenceLoop = null
    }
  }

  private handleReady(client: Client<undefined, GuestAuth>): void {
    const record = this.players.get(client.sessionId)
    if (!record) return

    const wasReady = record.ready
    record.client = client
    record.online = true
    record.ready = true
    record.needsFullCombat = true
    record.idleTicks = 0
    if (!wasReady) {
      this.combatMembershipDirty = true
    }

    const peer = this.state.players.get(client.sessionId)
    if (peer) {
      syncPeerState(peer, record.movement.state, record.outfit, true)
    }

    this.sendSelf(record)
  }

  private handleInput(client: Client<undefined, GuestAuth>, payload: unknown): void {
    const record = this.players.get(client.sessionId)
    if (!record || !record.online || !record.ready) return
    if (!isRecord(payload)) return

    const epoch = payload.epoch
    if (typeof epoch !== 'number' || !Number.isSafeInteger(epoch)) return
    if (epoch !== record.epoch) return

    const frames = payload.frames
    if (!Array.isArray(frames) || frames.length === 0) return

    if (frames.length > this.config.maxBatchFrames) {
      this.resyncPlayer(record)
      return
    }

    // Validate all frames first so malformed batches are never partially applied.
    for (let i = 0; i < frames.length; i++) {
      if (!isInputFrame(frames[i])) return
      if (i > 0 && (frames[i] as InputFrame).seq !== (frames[i - 1] as InputFrame).seq + 1) {
        this.resyncPlayer(record)
        return
      }
    }

    const queue = record.inputQueue
    let expectedSeq = queue.length > 0 ? queue[queue.length - 1]!.seq + 1 : record.ack + 1
    const accepted: InputFrame[] = []

    for (let i = 0; i < frames.length; i++) {
      const frame = frames[i] as InputFrame
      if (frame.seq < expectedSeq) {
        // Ignore already-acknowledged or already-queued duplicate frames.
        continue
      }
      if (frame.seq > expectedSeq) {
        // Non-contiguous forward gap: flush & bump epoch so client replays cleanly.
        this.resyncPlayer(record)
        return
      }
      accepted.push({
        seq: frame.seq,
        x: frame.x,
        z: frame.z,
        cameraYaw: frame.cameraYaw,
        sprint: frame.sprint,
        jump: frame.jump,
        dodge: frame.dodge,
      })
      expectedSeq += 1
    }

    if (accepted.length === 0) return

    if (queue.length + accepted.length > this.config.maxInputQueue) {
      this.resyncPlayer(record)
      return
    }

    for (let i = 0; i < accepted.length; i++) {
      queue.push(accepted[i]!)
    }
    record.idleTicks = 0
  }

  private handleReset(client: Client<undefined, GuestAuth>): void {
    const record = this.players.get(client.sessionId)
    if (!record || !record.online) return

    record.inputQueue.length = 0
    record.idleTicks = 0
    record.movement.reset(spawnPointForSlot(record.slotIndex))
    settleOnGround(record.movement)
    record.outfit = { crown: false, guards: false }
    record.epoch += 1
    record.ack = 0
    record.lastCameraYaw = 0
    this.combat.reset(record.id)
    record.needsFullCombat = true
    this.combatMembershipDirty = true

    const peer = this.state.players.get(record.id)
    if (peer) {
      syncPeerState(peer, record.movement.state, record.outfit, record.online)
    }

    if (record.ready) {
      this.sendSelf(record)
    }
  }

  private handleWear(client: Client<undefined, GuestAuth>, payload: unknown): void {
    const record = this.players.get(client.sessionId)
    if (!record || !record.online || !record.ready) return

    if (!isOutfitBits(payload)) {
      client.send('notice', 'Invalid outfit selection.')
      this.sendSelf(record)
      return
    }

    if (!isNearLoom(record.movement.state, this.arena.layout.waystation)) {
      client.send('notice', 'Move to the workshop loom to change your outfit.')
      this.sendSelf(record)
      return
    }

    record.outfit = { crown: payload.crown, guards: payload.guards }
    const peer = this.state.players.get(record.id)
    if (peer) {
      peer.crown = payload.crown
      peer.guards = payload.guards
    }
    this.sendSelf(record)
  }

  private handleChat(client: Client<undefined, GuestAuth>, payload: unknown): void {
    const record = this.players.get(client.sessionId)
    if (!record || !record.online || !record.ready) return

    if (!isRecord(payload)) {
      client.send('notice', 'Invalid chat message.')
      return
    }

    const channel = payload.channel
    if (channel !== 'say' && channel !== 'party') {
      client.send('notice', 'Unknown chat channel.')
      return
    }

    const text = chatText(payload.text)
    if (!text) {
      client.send('notice', 'Message is empty or contains invalid characters.')
      return
    }

    if (channel === 'party' && !record.party) {
      client.send('notice', 'Join with a party name (?party=...) to use party chat.')
      return
    }

    const now = Date.now()
    const cutoff = now - this.config.chatWindowMs
    const timestamps = record.chatTimestamps
    while (timestamps.length > 0 && timestamps[0]! <= cutoff) {
      timestamps.shift()
    }
    if (timestamps.length >= this.config.chatMaxInWindow) {
      client.send('notice', 'You are sending messages too quickly. Please wait a moment.')
      return
    }
    timestamps.push(now)

    const line: ChatLine = {
      id: ++this.nextChatId,
      from: record.id,
      name: record.name,
      channel: channel as ChatChannel,
      text,
    }

    if (channel === 'say') {
      for (const target of this.players.values()) {
        if (target.online) {
          target.client.send('chat', line)
        }
      }
      return
    }

    // Party chat: deliver only to online guests with matching non-empty normalized party.
    for (const target of this.players.values()) {
      if (target.online && target.partyKey !== '' && target.partyKey === record.partyKey) {
        target.client.send('chat', line)
      }
    }
  }

  private handleAction(client: Client<undefined, GuestAuth>, payload: unknown): void {
    const record = this.players.get(client.sessionId)
    if (!record || !record.online || !record.ready) return
    if (!isCombatIntent(payload)) return

    if (!consumeActionRateLimit(record.actionTracker, payload.kind, Date.now(), this.config)) {
      return
    }

    this.combat.command(record.id, stripCombatIntent(payload))
  }

  private stepWorld(): void {
    this.state.tick += 1

    const actors = this.scratchCombatActors
    const readyPlayers = this.scratchReadyPlayers
    actors.length = 0
    readyPlayers.length = 0

    for (const record of this.players.values()) {
      resetTickActionCounts(record.actionTracker)
      if (!record.online || !record.ready) continue

      const queue = record.inputQueue
      if (queue.length > 0) {
        const count = Math.min(INPUTS_PER_TICK, queue.length)
        for (let i = 0; i < count; i++) {
          const frame = queue[i]!
          record.movement.step(frame)
          record.ack = frame.seq
          record.lastCameraYaw = frame.cameraYaw
        }
        queue.splice(0, count)
        record.idleTicks = 0
      } else {
        record.idleTicks += 1
        // After a brief jitter grace period without inputs (e.g. tab blur or chat pause),
        // gently settle motion with zero/idle input rather than extrapolating held keys.
        if (record.idleTicks > this.config.idleGraceTicks && needsIdleSettle(record.movement.state)) {
          this.scratchIdleInput.cameraYaw = record.lastCameraYaw
          for (let i = 0; i < INPUTS_PER_TICK; i++) {
            record.movement.step(this.scratchIdleInput)
          }
        }
      }

      actors.push(record.combatActor)
      readyPlayers.push(record)
    }

    // Advance authoritative combat exactly once per 20 Hz world tick after movement steps,
    // so movement-coupled skills (such as Shock Lunge) reflect in this tick's self/peer sync.
    const combatFrame = this.combat.step(actors)

    for (let i = 0; i < readyPlayers.length; i++) {
      const record = readyPlayers[i]!
      const peer = this.state.players.get(record.id)
      if (peer) {
        syncPeerState(peer, record.movement.state, record.outfit, record.online)
      }
      this.sendSelf(record)
    }

    if (readyPlayers.length === 0) {
      this.lastCombatFrame = null
      this.combatEncoder.reset()
      this.combatMembershipDirty = false
      return
    }

    let anyNeedsFull = false
    let syncedCount = 0
    for (let i = 0; i < readyPlayers.length; i++) {
      if (readyPlayers[i]!.needsFullCombat) {
        anyNeedsFull = true
      } else {
        syncedCount += 1
      }
    }

    const broadcastDelta =
      this.combatMembershipDirty || combatFrameChanged(this.lastCombatFrame, combatFrame)
    this.combatMembershipDirty = false

    if (syncedCount === 0) {
      const fullWire = this.combatEncoder.encodeFull(combatFrame)
      this.lastCombatFrame = combatFrame
      for (let i = 0; i < readyPlayers.length; i++) {
        const record = readyPlayers[i]!
        record.needsFullCombat = false
        record.client.send('combat', fullWire)
      }
      return
    }

    if (broadcastDelta) {
      const deltaWire = this.combatEncoder.encodeDelta(combatFrame)
      const fullWire = anyNeedsFull ? this.combatEncoder.encodeFullStateless(combatFrame) : null
      this.lastCombatFrame = combatFrame
      for (let i = 0; i < readyPlayers.length; i++) {
        const record = readyPlayers[i]!
        if (record.needsFullCombat) {
          record.needsFullCombat = false
          record.client.send('combat', fullWire)
        } else {
          record.client.send('combat', deltaWire)
        }
      }
      return
    }

    if (anyNeedsFull) {
      const fullWire = this.combatEncoder.encodeFullStateless(combatFrame)
      for (let i = 0; i < readyPlayers.length; i++) {
        const record = readyPlayers[i]!
        if (record.needsFullCombat) {
          record.needsFullCombat = false
          record.client.send('combat', fullWire)
        }
      }
    }
  }

  private resyncPlayer(record: PlayerRecord): void {
    record.inputQueue.length = 0
    record.idleTicks = 0
    record.epoch += 1
    record.ack = 0
    this.sendSelf(record)
  }

  private sendSelf(record: PlayerRecord): void {
    const sync: SelfSync = {
      id: record.id,
      tick: this.state.tick,
      epoch: record.epoch,
      ack: record.ack,
      state: record.movement.save(),
      outfit: {
        crown: record.outfit.crown,
        guards: record.outfit.guards,
      },
    }
    record.client.send('self', sync)
  }

  private removePlayer(sessionId: string): void {
    const record = this.players.get(sessionId)
    if (!record) return
    this.players.delete(sessionId)
    this.usedSlots.delete(record.slotIndex)
    this.state.players.delete(sessionId)
    this.combat.leave(sessionId)
    this.combatMembershipDirty = true
    record.movement.dispose()
  }

  private rejectPendingReconnections(): void {
    for (const [sessionId, deferred] of this.pendingReconnections) {
      this.pendingReconnections.delete(sessionId)
      if (typeof deferred.reject === 'function') {
        deferred.reject(new Error('Room shutting down'))
      }
    }
  }
}

export function createWorldRoomClass(overrides?: Partial<WorldRoomConfig>): typeof WorldRoom {
  if (!overrides) return WorldRoom
  const merged: Readonly<WorldRoomConfig> = {
    ...DEFAULT_WORLD_ROOM_CONFIG,
    ...overrides,
  }
  return class ConfiguredWorldRoom extends WorldRoom {
    protected override readonly config = merged
  }
}
