import { canonicalCombatIntent } from '@calyx/shared'
import type {
  CombatAction,
  CombatActor,
  CombatButton,
  CombatFighter,
  CombatFrame,
  CombatIntent,
  Movement,
  TargetState,
} from '@calyx/shared'

export interface ActionRateLimitConfig {
  readonly actionWindowMs: number
  readonly actionMaxInWindow: number
  readonly actionReleaseReserve: number
}

export interface PlayerActionTracker {
  readonly actionTimestamps: number[]
  readonly releaseTimestamps: number[]
  tickNormalCount: number
  tickReleaseCount: number
}

/**
 * Matches CombatWorld's per-tick command cap (16) while reserving 4 slots strictly
 * for held-input release/cancel intents so bursts never trap a player in draw/guard.
 */
export const MAX_NORMAL_ACTIONS_PER_TICK = 12
export const MAX_RELEASE_ACTIONS_PER_TICK = 4

export function isHeldReleaseButton(kind: CombatButton): boolean {
  return kind === 'release' || kind === 'lower' || kind === 'cancel'
}

export function createPlayerActionTracker(): PlayerActionTracker {
  return {
    actionTimestamps: [],
    releaseTimestamps: [],
    tickNormalCount: 0,
    tickReleaseCount: 0,
  }
}

export function resetTickActionCounts(tracker: PlayerActionTracker): void {
  tracker.tickNormalCount = 0
  tracker.tickReleaseCount = 0
}

/**
 * Strips any untrusted/forged extra fields (e.g. client damage claims), wraps yaw
 * into [-PI, PI), clamps pitch to [-PI/2, PI/2], and returns a clean canonical CombatIntent.
 */
export function stripCombatIntent(intent: CombatIntent): CombatIntent {
  return canonicalCombatIntent(intent)
}

function pruneTimestamps(timestamps: number[], cutoff: number): void {
  while (timestamps.length > 0 && timestamps[0]! <= cutoff) {
    timestamps.shift()
  }
}

/**
 * Sliding-window + per-tick rate limiter with a dedicated safety reserve for
 * 'release', 'lower', and 'cancel' so held inputs can always be released safely.
 */
export function consumeActionRateLimit(
  tracker: PlayerActionTracker,
  kind: CombatButton,
  now: number,
  config: ActionRateLimitConfig,
): boolean {
  const cutoff = now - config.actionWindowMs
  pruneTimestamps(tracker.actionTimestamps, cutoff)
  pruneTimestamps(tracker.releaseTimestamps, cutoff)

  if (isHeldReleaseButton(kind)) {
    if (tracker.tickReleaseCount >= MAX_RELEASE_ACTIONS_PER_TICK) {
      return false
    }
    if (tracker.actionTimestamps.length < config.actionMaxInWindow) {
      tracker.actionTimestamps.push(now)
      tracker.tickReleaseCount += 1
      return true
    }
    if (tracker.releaseTimestamps.length < config.actionReleaseReserve) {
      tracker.releaseTimestamps.push(now)
      tracker.tickReleaseCount += 1
      return true
    }
    return false
  }

  if (tracker.tickNormalCount >= MAX_NORMAL_ACTIONS_PER_TICK) {
    return false
  }
  if (tracker.actionTimestamps.length >= config.actionMaxInWindow) {
    return false
  }
  tracker.actionTimestamps.push(now)
  tracker.tickNormalCount += 1
  return true
}

/**
 * Pre-binds a CombatActor view onto a player's Movement instance so each 20 Hz tick
 * avoids allocating closures or wrapper objects.
 */
export function createCombatActor(id: string, movement: Movement): CombatActor {
  return {
    id,
    state: movement.state,
    cast: movement.cast.bind(movement),
    lunge: movement.lunge.bind(movement),
  }
}

function targetEqual(a: TargetState, b: TargetState): boolean {
  return (
    a.hp === b.hp &&
    a.maxHp === b.maxHp &&
    a.respawnMs === b.respawnMs &&
    a.warningMs === b.warningMs &&
    a.exposedMs === b.exposedMs
  )
}

function isCombatPoseActive(action: CombatAction, equipped: boolean, aiming: boolean): boolean {
  return equipped || aiming || action !== 'idle'
}

function fighterEqual(a: CombatFighter, b: CombatFighter): boolean {
  if (
    a.id !== b.id ||
    a.ack !== b.ack ||
    a.weapon !== b.weapon ||
    a.action !== b.action ||
    a.progress !== b.progress ||
    a.durationMs !== b.durationMs ||
    a.draw !== b.draw ||
    a.aiming !== b.aiming ||
    a.equipped !== b.equipped ||
    a.hp !== b.hp ||
    a.maxHp !== b.maxHp ||
    a.charge !== b.charge ||
    a.shieldMs !== b.shieldMs ||
    a.iFramesUntilTick !== b.iFramesUntilTick ||
    a.cooldownsMs.length !== b.cooldownsMs.length
  ) {
    return false
  }

  for (let i = 0; i < a.cooldownsMs.length; i++) {
    if (a.cooldownsMs[i] !== b.cooldownsMs[i]) return false
  }

  // Only replicate combat yaw/pitch changes while actively equipped, aiming, or mid-action;
  // holstered idle walking yaw is already synced via WorldState PeerState at 20 Hz.
  if (
    isCombatPoseActive(a.action, a.equipped, a.aiming) ||
    isCombatPoseActive(b.action, b.equipped, b.aiming)
  ) {
    if (a.yaw !== b.yaw || a.pitch !== b.pitch) return false
  }

  return true
}

/**
 * Returns true whenever a CombatFrame carries new events, membership changes,
 * target changes, or meaningful fighter combat state changes compared to the
 * previous broadcast frame. Returns false on quiet idle ticks to avoid O(n^2)
 * idle combat traffic.
 */
export function combatFrameChanged(prev: CombatFrame | null, next: CombatFrame): boolean {
  if (!prev) return true
  if (next.events.length > 0) return true
  if (!targetEqual(prev.target, next.target)) return true
  if (prev.fighters.length !== next.fighters.length) return true
  for (let i = 0; i < next.fighters.length; i++) {
    if (!fighterEqual(prev.fighters[i]!, next.fighters[i]!)) return true
  }
  return false
}
