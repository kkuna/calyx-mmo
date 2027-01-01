import {
  INPUTS_PER_TICK,
  STEP,
  type InputFrame,
  type MoveInput,
  type MovementCheckpoint,
  type MovementState,
  type SelfSync,
} from '@calyx/shared'

export const MAX_PENDING_FRAMES = 180
export const TELEPORT_SNAP_DISTANCE = 2.5
export const RECONCILE_SMOOTH_TAU = 0.06

const TWO_PI = Math.PI * 2
const POS_EPSILON = 0.01
const VEL_EPSILON = 0.05
const YAW_EPSILON = 0.02
const ROLL_EPSILON = 0.02
const STAMINA_EPSILON = 0.5
const SMOOTH_SNAP_EPSILON = 1e-4
const SMOOTH_DECAY = Math.exp(-STEP / RECONCILE_SMOOTH_TAU)

export interface PredictablePlayer {
  readonly state: MovementState
  step(input: MoveInput): void
  save(): MovementCheckpoint
  restore(cp: MovementCheckpoint): void
}

export interface InputBatch {
  readonly epoch: number
  readonly frames: InputFrame[]
}

export interface ReconcileResult {
  readonly applied: boolean
  readonly snapped: boolean
  readonly reconciled: boolean
  readonly replayed: number
  readonly drift: number
}

interface PendingEntry {
  readonly frame: InputFrame
  checkpoint: MovementCheckpoint
}

/** Wraps an angle in radians to [-PI, PI). Sanitizes non-finite input to 0. */
export function wrapAngle(angle: number): number {
  if (!Number.isFinite(angle)) return 0
  let a = (angle + Math.PI) % TWO_PI
  if (a < 0) a += TWO_PI
  const wrapped = a - Math.PI
  return wrapped === 0 ? 0 : wrapped
}

/**
 * Produces a validated, deterministic InputFrame whose axes are normalized to <= 1
 * and whose cameraYaw is wrapped to [-PI, PI). Passing this exact frame into both
 * client Movement.step and the wire payload keeps prediction deterministic.
 */
export function normalizeInputFrame(input: MoveInput, seq: number): InputFrame {
  let x = Number.isFinite(input.x) ? input.x : 0
  let z = Number.isFinite(input.z) ? input.z : 0
  const lenSq = x * x + z * z
  if (lenSq > 1) {
    const inv = 1 / Math.sqrt(lenSq)
    x *= inv
    z *= inv
  } else if (lenSq <= 1e-12) {
    x = 0
    z = 0
  }
  return {
    seq,
    x: x === 0 ? 0 : x,
    z: z === 0 ? 0 : z,
    cameraYaw: wrapAngle(input.cameraYaw),
    sprint: Boolean(input.sprint),
    jump: Boolean(input.jump),
    dodge: Boolean(input.dodge),
  }
}

export function isValidCheckpoint(cp: unknown): cp is MovementCheckpoint {
  if (typeof cp !== 'object' || cp === null) return false
  const c = cp as Record<string, unknown>
  return (
    typeof c.x === 'number' && Number.isFinite(c.x) &&
    typeof c.y === 'number' && Number.isFinite(c.y) &&
    typeof c.z === 'number' && Number.isFinite(c.z) &&
    typeof c.yaw === 'number' && Number.isFinite(c.yaw) &&
    typeof c.speed === 'number' && Number.isFinite(c.speed) &&
    typeof c.verticalSpeed === 'number' && Number.isFinite(c.verticalSpeed) &&
    typeof c.grounded === 'boolean' &&
    typeof c.roll === 'number' && Number.isFinite(c.roll) &&
    typeof c.stamina === 'number' && Number.isFinite(c.stamina) &&
    typeof c.bodyX === 'number' && Number.isFinite(c.bodyX) &&
    typeof c.bodyY === 'number' && Number.isFinite(c.bodyY) &&
    typeof c.bodyZ === 'number' && Number.isFinite(c.bodyZ) &&
    typeof c.vx === 'number' && Number.isFinite(c.vx) &&
    typeof c.vy === 'number' && Number.isFinite(c.vy) &&
    typeof c.vz === 'number' && Number.isFinite(c.vz) &&
    typeof c.coyoteTimer === 'number' && Number.isFinite(c.coyoteTimer) &&
    typeof c.jumpBufferTimer === 'number' && Number.isFinite(c.jumpBufferTimer) &&
    typeof c.dodgeBufferTimer === 'number' && Number.isFinite(c.dodgeBufferTimer) &&
    typeof c.rolling === 'boolean' &&
    typeof c.rollElapsed === 'number' && Number.isFinite(c.rollElapsed) &&
    typeof c.rollDirX === 'number' && Number.isFinite(c.rollDirX) &&
    typeof c.rollDirZ === 'number' && Number.isFinite(c.rollDirZ) &&
    typeof c.staminaRegenDelay === 'number' && Number.isFinite(c.staminaRegenDelay) &&
    typeof c.exhausted === 'boolean' &&
    typeof c.groundedHelpersEnabled === 'boolean'
  )
}

export function hasMaterialDrift(predicted: MovementCheckpoint, authoritative: MovementCheckpoint): boolean {
  const posDrift = Math.hypot(
    predicted.x - authoritative.x,
    predicted.y - authoritative.y,
    predicted.z - authoritative.z,
  )
  if (posDrift > POS_EPSILON) return true
  if (Math.hypot(predicted.vx - authoritative.vx, predicted.vz - authoritative.vz) > VEL_EPSILON) return true
  if (Math.abs(predicted.vy - authoritative.vy) > VEL_EPSILON) return true
  if (Math.abs(wrapAngle(predicted.yaw - authoritative.yaw)) > YAW_EPSILON) return true
  if (predicted.grounded !== authoritative.grounded) return true
  if (predicted.rolling !== authoritative.rolling) return true
  if (predicted.exhausted !== authoritative.exhausted) return true
  if ((predicted.roll < 0) !== (authoritative.roll < 0)) return true
  if (predicted.roll >= 0 && Math.abs(predicted.roll - authoritative.roll) > ROLL_EPSILON) return true
  if (Math.abs(predicted.stamina - authoritative.stamina) > STAMINA_EPSILON) return true
  return false
}

/**
 * Owns 60Hz local movement prediction, 3-frame input batching, epoch/ack tracking,
 * deterministic replay on material drift, and smooth visual error convergence.
 */
export class Predictor {
  private readonly player: PredictablePlayer
  private readonly maxPending: number
  private readonly pending: PendingEntry[] = []
  private readonly outboundBatch: InputFrame[] = []

  private ready = false
  private awaitingRoomSelf = true
  private awaitingReset = false
  private epoch = 0
  private lastAck = 0
  private nextSeq = 1
  private lastPhysicsCheckpoint: MovementCheckpoint | null = null
  private lastAckCheckpoint: MovementCheckpoint | null = null

  // Smooth visual correction offset applied strictly AFTER player.save() so
  // saved physics checkpoints stay 100% pure and deterministic.
  private errX = 0
  private errY = 0
  private errZ = 0

  constructor(player: PredictablePlayer, maxPending = MAX_PENDING_FRAMES) {
    this.player = player
    this.maxPending = Math.max(INPUTS_PER_TICK, maxPending)
  }

  get isReady(): boolean {
    return this.ready
  }

  get currentEpoch(): number {
    return this.epoch
  }

  get ack(): number {
    return this.lastAck
  }

  get pendingCount(): number {
    return this.pending.length
  }

  get queuedBatchCount(): number {
    return this.outboundBatch.length
  }

  /** Called whenever a new room instance is attached (initial join, reconnect, or fresh retry). */
  beginRoom(): void {
    this.ready = false
    this.awaitingRoomSelf = true
    this.awaitingReset = false
    this.pending.length = 0
    this.outboundBatch.length = 0
    this.clearVisualError()
  }

  /** Called when connection drops or closes; pauses local prediction until rejoin self arrives. */
  pause(): void {
    this.ready = false
    this.awaitingReset = false
    this.pending.length = 0
    this.outboundBatch.length = 0
    this.clearVisualError()
  }

  /** Marks an in-flight reset; halts old-epoch input sends until bumped-epoch self arrives. */
  requestReset(): void {
    if (!this.ready) return
    this.awaitingReset = true
    this.outboundBatch.length = 0
  }

  /**
   * Advances local prediction by one 60Hz tick.
   * Keeps the character idle before initial `self` or while paused/resetting.
   */
  step(input: MoveInput, onBatch: (batch: InputBatch) => void): InputFrame | null {
    if (!this.ready || this.awaitingReset) return null

    const frame = normalizeInputFrame(input, this.nextSeq++)
    this.player.step(frame)
    const checkpoint = this.player.save()
    this.lastPhysicsCheckpoint = checkpoint

    this.decayAndApplyVisualError()

    if (this.pending.length >= this.maxPending) {
      this.pending.shift()
    }
    this.pending.push({ frame, checkpoint })

    this.outboundBatch.push(frame)
    if (this.outboundBatch.length >= INPUTS_PER_TICK) {
      const frames = this.outboundBatch.slice()
      this.outboundBatch.length = 0
      onBatch({ epoch: this.epoch, frames })
    }

    return frame
  }

  /** Reconciles an authoritative `self` message against predicted history. */
  reconcile(sync: SelfSync): ReconcileResult {
    if (!isValidCheckpoint(sync.state)) {
      return { applied: false, snapped: false, reconciled: false, replayed: 0, drift: 0 }
    }
    if (!Number.isSafeInteger(sync.epoch) || sync.epoch < 0) {
      return { applied: false, snapped: false, reconciled: false, replayed: 0, drift: 0 }
    }
    if (!Number.isSafeInteger(sync.ack) || sync.ack < 0) {
      return { applied: false, snapped: false, reconciled: false, replayed: 0, drift: 0 }
    }

    // 1. Initial self for a newly bound room (initial join, reconnect, or fresh retry)
    if (this.awaitingRoomSelf) {
      this.acceptFreshEpoch(sync)
      return { applied: true, snapped: true, reconciled: true, replayed: 0, drift: 0 }
    }

    // 2. Ignore stale lower epochs (e.g. delayed packets from before reset)
    if (sync.epoch < this.epoch) {
      return { applied: false, snapped: false, reconciled: false, replayed: 0, drift: 0 }
    }

    // 3. New higher epoch (reset or server overflow resync)
    if (sync.epoch > this.epoch) {
      this.acceptFreshEpoch(sync)
      return { applied: true, snapped: true, reconciled: true, replayed: 0, drift: 0 }
    }

    // 4. Same epoch while waiting for a server reset epoch bump: ignore old-epoch ticks
    if (this.awaitingReset) {
      return { applied: false, snapped: false, reconciled: false, replayed: 0, drift: 0 }
    }

    // 5. Ignore regressed ack within the same epoch
    if (sync.ack < this.lastAck) {
      return { applied: false, snapped: false, reconciled: false, replayed: 0, drift: 0 }
    }

    // 6. Prune acknowledged frames and find matching checkpoint
    let reference: MovementCheckpoint | null = null
    if (sync.ack > this.lastAck) {
      let cut = 0
      while (cut < this.pending.length && this.pending[cut].frame.seq <= sync.ack) {
        if (this.pending[cut].frame.seq === sync.ack) {
          reference = this.pending[cut].checkpoint
        }
        cut++
      }
      if (cut > 0) {
        this.pending.splice(0, cut)
      }
      this.lastAck = sync.ack
      if (this.nextSeq <= sync.ack) {
        this.nextSeq = sync.ack + 1
      }
    } else if (this.pending.length === 0) {
      reference = this.lastPhysicsCheckpoint
    } else {
      reference = this.lastAckCheckpoint
    }

    if (reference && !hasMaterialDrift(reference, sync.state)) {
      this.lastAckCheckpoint = sync.state
      return { applied: true, snapped: false, reconciled: false, replayed: 0, drift: 0 }
    }

    // 7. Material drift (or missing checkpoint after overflow): restore and replay unacked frames
    const dispX = this.player.state.x
    const dispY = this.player.state.y
    const dispZ = this.player.state.z

    this.player.restore(sync.state)
    const replayed = this.pending.length
    for (let i = 0; i < replayed; i++) {
      const entry = this.pending[i]
      this.player.step(entry.frame)
      entry.checkpoint = this.player.save()
    }

    this.lastPhysicsCheckpoint = this.player.save()
    this.lastAckCheckpoint = sync.state

    const authX = this.player.state.x
    const authY = this.player.state.y
    const authZ = this.player.state.z
    const dx = dispX - authX
    const dy = dispY - authY
    const dz = dispZ - authZ
    const drift = Math.hypot(dx, dy, dz)

    if (drift >= TELEPORT_SNAP_DISTANCE) {
      this.clearVisualError()
      return { applied: true, snapped: true, reconciled: true, replayed, drift }
    }

    if (drift > SMOOTH_SNAP_EPSILON) {
      this.errX = dx
      this.errY = dy
      this.errZ = dz
      // Preserve current visual pose this frame; smooth decay converges on subsequent 60Hz ticks.
      this.player.state.x = authX + this.errX
      this.player.state.y = authY + this.errY
      this.player.state.z = authZ + this.errZ
    } else {
      this.clearVisualError()
    }

    return { applied: true, snapped: false, reconciled: true, replayed, drift }
  }

  private acceptFreshEpoch(sync: SelfSync): void {
    this.ready = true
    this.awaitingRoomSelf = false
    this.awaitingReset = false
    this.epoch = sync.epoch
    this.lastAck = sync.ack
    this.nextSeq = sync.ack + 1
    this.pending.length = 0
    this.outboundBatch.length = 0
    this.clearVisualError()
    this.player.restore(sync.state)
    this.lastPhysicsCheckpoint = this.player.save()
    this.lastAckCheckpoint = sync.state
  }

  private clearVisualError(): void {
    this.errX = 0
    this.errY = 0
    this.errZ = 0
  }

  private decayAndApplyVisualError(): void {
    if (this.errX === 0 && this.errY === 0 && this.errZ === 0) return
    this.errX *= SMOOTH_DECAY
    this.errY *= SMOOTH_DECAY
    this.errZ *= SMOOTH_DECAY
    if (Math.hypot(this.errX, this.errY, this.errZ) <= SMOOTH_SNAP_EPSILON) {
      this.clearVisualError()
      return
    }
    this.player.state.x += this.errX
    this.player.state.y += this.errY
    this.player.state.z += this.errZ
  }
}
