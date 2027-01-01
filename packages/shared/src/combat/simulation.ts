import type { MovementState } from '../movement'
import { canonicalCombatIntent } from './intent'
import weaponsData from '../content/weapons.json'
import { TRAINING, meleeHit, muzzle, traceShot, type CombatCast } from './training'
import type {
  CombatAction,
  CombatButton,
  CombatEvent,
  CombatEventKind,
  CombatFighter,
  CombatFrame,
  CombatIntent,
  CombatPoint,
  TargetState,
  Weapon,
} from './types'

export interface CombatActor {
  id: string
  state: MovementState
  cast: CombatCast
  lunge: (yaw: number) => void
}

const BUTTONS: ReadonlySet<string> = new Set<CombatButton>([
  'press',
  'release',
  'secondary',
  'lower',
  'swap',
  'skill1',
  'skill2',
  'skill3',
  'skill4',
  'aim',
  'cancel',
])

const HALF_PI = Math.PI * 0.5
const MAX_VALID_PITCH = HALF_PI + 0.01
const MAX_COMMANDS_PER_TICK = 16
const MIN_FLIGHT_MS = 25
const MAX_MISS_RESOLVE_MS = 300

const TICK_MS = weaponsData.tickMs
const INPUT_BUFFER_MS = weaponsData.inputBufferMs
const SWAP_DURATION_MS = weaponsData.swapDurationMs
const AUTO_HOLSTER_MS = weaponsData.autoHolsterMs
const ROLL_IFRAME_TICKS = weaponsData.rollIFrameTicks

const FIGHTER_CFG = weaponsData.fighter
const TARGET_CFG = weaponsData.target
const SPEAR_CFG = weaponsData.weapons.spear
const BOW_CFG = weaponsData.weapons.bow

interface LungeConfig {
  readonly name: string
  readonly action: 'lunge'
  readonly cooldownMs: number
  readonly damage: number
  readonly reach: number
  readonly halfAngle: number
  readonly windupMs: number
  readonly activeMs: number
  readonly recoveryMs: number
  readonly chargeGain: number
}

interface TauntConfig {
  readonly name: string
  readonly action: 'taunt'
  readonly cooldownMs: number
  readonly damage: number
  readonly radius: number
  readonly windupMs: number
  readonly activeMs: number
  readonly recoveryMs: number
  readonly shieldMs: number
  readonly chargeGain: number
}

interface SlamConfig {
  readonly name: string
  readonly action: 'slam'
  readonly cooldownMs: number
  readonly damage: number
  readonly empoweredChargeCost: number
  readonly empoweredBonusDamage: number
  readonly reach: number
  readonly halfAngle: number
  readonly windupMs: number
  readonly activeMs: number
  readonly recoveryMs: number
  readonly exposedMs: number
  readonly staggerDelayMs: number
  readonly chargeGain: number
}

interface DomeConfig {
  readonly name: string
  readonly action: 'dome'
  readonly cooldownMs: number
  readonly radius: number
  readonly durationMs: number
  readonly windupMs: number
  readonly activeMs: number
  readonly recoveryMs: number
}

interface FireConfig {
  readonly name: string
  readonly action: 'fire'
  readonly cooldownMs: number
  readonly damage: number
  readonly speed: number
  readonly durationMs: number
  readonly recoveryStartMs: number
  readonly burnDamage: number
  readonly burnIntervalMs: number
  readonly burnTicks: number
}

interface FrostConfig {
  readonly name: string
  readonly action: 'frost'
  readonly cooldownMs: number
  readonly damage: number
  readonly speed: number
  readonly durationMs: number
  readonly recoveryStartMs: number
  readonly exposedMs: number
  readonly chillDelayMs: number
}

interface TearConfig {
  readonly name: string
  readonly action: 'tear'
  readonly cooldownMs: number
  readonly damage: number
  readonly blastDamage: number
  readonly blastDelayMs: number
  readonly speed: number
  readonly durationMs: number
  readonly recoveryStartMs: number
  readonly exposedMs: number
  readonly staggerDelayMs: number
}

interface VolleyConfig {
  readonly name: string
  readonly action: 'volley'
  readonly cooldownMs: number
  readonly damage: number
  readonly speeds: readonly number[]
  readonly yawOffsets: readonly number[]
  readonly pitchOffsets: readonly number[]
  readonly durationMs: number
  readonly recoveryStartMs: number
}

const SPEAR_SKILLS = SPEAR_CFG.skills as unknown as readonly [LungeConfig, TauntConfig, SlamConfig, DomeConfig]
const BOW_SKILLS = BOW_CFG.skills as unknown as readonly [FireConfig, FrostConfig, TearConfig, VolleyConfig]
const LUNGE_CFG = SPEAR_SKILLS[0]
const TAUNT_CFG = SPEAR_SKILLS[1]
const SLAM_CFG = SPEAR_SKILLS[2]
const DOME_CFG = SPEAR_SKILLS[3]
const FIRE_CFG = BOW_SKILLS[0]
const FROST_CFG = BOW_SKILLS[1]
const TEAR_CFG = BOW_SKILLS[2]
const VOLLEY_CFG = BOW_SKILLS[3]

export function isCombatIntent(value: unknown): value is CombatIntent {
  if (typeof value !== 'object' || value === null || Array.isArray(value)) return false
  const v = value as Record<string, unknown>

  if (typeof v.seq !== 'number' || !Number.isSafeInteger(v.seq) || v.seq <= 0) return false
  if (typeof v.kind !== 'string' || !BUTTONS.has(v.kind)) return false
  if (typeof v.yaw !== 'number' || !Number.isFinite(v.yaw)) return false
  if (typeof v.pitch !== 'number' || !Number.isFinite(v.pitch) || Math.abs(v.pitch) > MAX_VALID_PITCH) return false

  return true
}

function clamp(v: number, min: number, max: number): number {
  return v < min ? min : v > max ? max : v
}

function clonePoint(p: CombatPoint): CombatPoint {
  return { x: p.x, y: p.y, z: p.z }
}

function actorPoint(state: MovementState): CombatPoint {
  return { x: state.x, y: state.y, z: state.z }
}

function dummyBodyPoint(): CombatPoint {
  return { x: TRAINING.x, y: TRAINING.y + TRAINING.bodyHeight, z: TRAINING.z }
}

function forwardPoint(origin: CombatPoint, yaw: number, pitch: number, distance: number): CombatPoint {
  const cosP = Math.cos(pitch)
  return {
    x: origin.x - Math.sin(yaw) * cosP * distance,
    y: origin.y + Math.sin(pitch) * distance,
    z: origin.z - Math.cos(yaw) * cosP * distance,
  }
}

function hasClearLine(from: CombatPoint, to: CombatPoint, margin: number, cast: CombatCast): boolean {
  const dx = to.x - from.x
  const dy = to.y - from.y
  const dz = to.z - from.z
  const dist = Math.hypot(dx, dy, dz)
  const checkDist = dist - margin
  if (checkDist <= 0.05) return true
  const inv = 1 / dist
  const hitDist = cast(from.x, from.y, from.z, dx * inv, dy * inv, dz * inv, checkDist, 0)
  return hitDist >= checkDist - 0.02
}

interface BufferedCommand {
  kind: 'press' | 'swap' | 'skill1' | 'skill2' | 'skill3' | 'skill4'
  yaw: number
  pitch: number
  expiresAtMs: number
  quickRelease: boolean
}

interface FighterInternal {
  id: string
  ack: number
  lastQueuedSeq: number
  weapon: Weapon
  action: CombatAction
  elapsedMs: number
  durationMs: number
  windupMs: number
  recoveryStartMs: number
  chainMs: number
  hitFired: boolean
  startedThisTick: boolean
  draw: number
  aiming: boolean
  equipped: boolean
  hasAimIntent: boolean
  yaw: number
  pitch: number
  hp: number
  maxHp: number
  charge: number
  shieldMs: number
  iFramesUntilTick: number
  cooldowns: Record<Weapon, [number, number, number, number]>
  comboIndex: number
  comboWindowMs: number
  primaryHeld: boolean
  secondaryHeld: boolean
  disengageMs: number
  hpRegenDelayMs: number
  nonlethalRecoveryMs: number
  prevRoll: number
  pendingResetEvent: boolean
  buffered: BufferedCommand | null
  queue: CombatIntent[]
}

interface ActiveDome {
  owner: string
  x: number
  y: number
  z: number
  radius: number
  remainingMs: number
}

interface InFlightArrow {
  source: string
  action: CombatAction
  from: CombatPoint
  to: CombatPoint
  hit: boolean
  weak: boolean
  damage: number
  zoomed: boolean
  remainingMs: number
  volleyGroup?: VolleyGroup
}

interface VolleyGroup {
  source: string
  remainingArrows: number
  anyHit: boolean
  lastFrom: CombatPoint
  lastTo: CombatPoint
}

interface DelayedBlast {
  source: string
  action: CombatAction
  damage: number
  critical: boolean
  exposedMs: number
  staggerDelayMs: number
  remainingMs: number
}

interface BurnEffect {
  source: string
  remainingTicks: number
  timerMs: number
  intervalMs: number
  damage: number
}

interface DummyInternal {
  hp: number
  maxHp: number
  respawnMs: number
  warningMs: number
  exposedMs: number
  engaged: boolean
  engageRemainMs: number
  nextPulseCooldownMs: number
  quietHealDelayMs: number
  warningStartedThisTick: boolean
  downedThisTick: boolean
  burn: BurnEffect | null
}

function createFighter(id: string, ack = 0): FighterInternal {
  return {
    id,
    ack,
    lastQueuedSeq: ack,
    weapon: 'spear',
    action: 'idle',
    elapsedMs: 0,
    durationMs: 0,
    windupMs: 0,
    recoveryStartMs: 0,
    chainMs: 0,
    hitFired: false,
    startedThisTick: false,
    draw: 0,
    aiming: false,
    equipped: false,
    hasAimIntent: false,
    yaw: 0,
    pitch: 0,
    hp: FIGHTER_CFG.maxHp,
    maxHp: FIGHTER_CFG.maxHp,
    charge: 0,
    shieldMs: 0,
    iFramesUntilTick: 0,
    cooldowns: {
      spear: [0, 0, 0, 0],
      bow: [0, 0, 0, 0],
    },
    comboIndex: 0,
    comboWindowMs: 0,
    primaryHeld: false,
    secondaryHeld: false,
    disengageMs: 0,
    hpRegenDelayMs: 0,
    nonlethalRecoveryMs: 0,
    prevRoll: -1,
    pendingResetEvent: false,
    buffered: null,
    queue: [],
  }
}

function skillSlotFromButton(kind: CombatButton): number {
  switch (kind) {
    case 'skill1': return 0
    case 'skill2': return 1
    case 'skill3': return 2
    case 'skill4': return 3
    default: return -1
  }
}

export class CombatWorld {
  private tick = 0
  private nextEventId = 1
  private readonly fighters = new Map<string, FighterInternal>()
  private readonly domes: ActiveDome[] = []
  private readonly arrows: InFlightArrow[] = []
  private readonly blasts: DelayedBlast[] = []
  private readonly target: DummyInternal = {
    hp: TARGET_CFG.maxHp,
    maxHp: TARGET_CFG.maxHp,
    respawnMs: 0,
    warningMs: -1,
    exposedMs: 0,
    engaged: false,
    engageRemainMs: 0,
    nextPulseCooldownMs: 0,
    quietHealDelayMs: 0,
    warningStartedThisTick: false,
    downedThisTick: false,
    burn: null,
  }

  join(id: string): void {
    if (!id) return
    if (!this.fighters.has(id)) {
      this.fighters.set(id, createFighter(id))
    }
  }

  leave(id: string): void {
    this.fighters.delete(id)
  }

  reset(id: string): void {
    const existing = this.fighters.get(id)
    if (!existing) return
    const fresh = createFighter(id, existing.ack)
    fresh.pendingResetEvent = true
    this.fighters.set(id, fresh)
  }

  command(id: string, action: CombatIntent): void {
    const fighter = this.fighters.get(id)
    if (!fighter) return
    if (!isCombatIntent(action)) return
    if (action.seq <= fighter.lastQueuedSeq) return
    if (fighter.queue.length >= MAX_COMMANDS_PER_TICK) return
    fighter.lastQueuedSeq = action.seq
    fighter.queue.push(canonicalCombatIntent(action))
  }

  step(actors: readonly CombatActor[]): CombatFrame {
    this.tick += 1
    const nowMs = this.tick * TICK_MS
    const events: CombatEvent[] = []
    this.target.warningStartedThisTick = false
    this.target.downedThisTick = false

    const activeActors: { actor: CombatActor; fighter: FighterInternal }[] = []
    const activeIds = new Set<string>()
    for (let i = 0; i < actors.length; i++) {
      const actor = actors[i]!
      const fighter = this.fighters.get(actor.id)
      if (!fighter || activeIds.has(actor.id)) continue
      activeIds.add(actor.id)
      activeActors.push({ actor, fighter })
    }

    // 1. Temporarily disconnected fighters keep seat state (ack, hp, charge, weapon, cooldowns)
    //    while held inputs and buffers are cleared.
    for (const fighter of this.fighters.values()) {
      if (activeIds.has(fighter.id)) continue
      this.stepOfflineFighter(fighter)
    }

    // 2. Step each active fighter
    for (let i = 0; i < activeActors.length; i++) {
      const { actor, fighter } = activeActors[i]!
      this.stepActiveFighter(fighter, actor, activeActors, nowMs, events)
    }

    // 3. Step active Aegis Domes and refresh shield indicator for nearby allies
    this.stepDomes(activeActors)

    // 4. Step in-flight arrows, delayed sonic blasts, and Fire Arrow burn DoT
    this.stepArrows(events)
    this.stepBlasts(events)
    this.stepBurn(events)

    // 5. Step training dummy state & radial hazard pulse
    this.stepDummy(activeActors, events)

    // 6. Build immutable CombatFrame snapshot
    const fightersOut: CombatFighter[] = new Array(activeActors.length)
    for (let i = 0; i < activeActors.length; i++) {
      fightersOut[i] = this.snapshotFighter(activeActors[i]!.fighter)
    }

    const targetOut: TargetState = {
      hp: this.target.hp,
      maxHp: this.target.maxHp,
      respawnMs: this.target.respawnMs,
      warningMs: this.target.warningMs,
      exposedMs: this.target.exposedMs,
    }

    return {
      tick: this.tick,
      fighters: fightersOut,
      target: targetOut,
      events,
    }
  }

  private emit(
    events: CombatEvent[],
    kind: CombatEventKind,
    source: string,
    target: string,
    action: CombatAction,
    amount: number,
    critical: boolean,
    from: CombatPoint,
    to: CombatPoint,
    flightMs = 0,
  ): void {
    events.push({
      id: this.nextEventId++,
      kind,
      source,
      target,
      action,
      amount,
      critical,
      from: clonePoint(from),
      to: clonePoint(to),
      flightMs,
    })
  }

  private tickCooldowns(fighter: FighterInternal): void {
    const spearCd = fighter.cooldowns.spear
    const bowCd = fighter.cooldowns.bow
    for (let i = 0; i < 4; i++) {
      if (spearCd[i]! > 0) spearCd[i] = Math.max(0, spearCd[i]! - TICK_MS)
      if (bowCd[i]! > 0) bowCd[i] = Math.max(0, bowCd[i]! - TICK_MS)
    }
    if (fighter.shieldMs > 0) fighter.shieldMs = Math.max(0, fighter.shieldMs - TICK_MS)
    if (fighter.comboWindowMs > 0) {
      fighter.comboWindowMs = Math.max(0, fighter.comboWindowMs - TICK_MS)
      if (fighter.comboWindowMs === 0) fighter.comboIndex = 0
    }
    if (fighter.iFramesUntilTick > 0 && this.tick > fighter.iFramesUntilTick) {
      fighter.iFramesUntilTick = 0
    }
  }

  private stepOfflineFighter(fighter: FighterInternal): void {
    this.tickCooldowns(fighter)
    fighter.primaryHeld = false
    fighter.secondaryHeld = false
    fighter.aiming = false
    fighter.buffered = null
    fighter.queue.length = 0
    fighter.lastQueuedSeq = fighter.ack
    fighter.prevRoll = -1

    if (fighter.action === 'draw' || fighter.action === 'guard') {
      this.enterIdle(fighter)
    } else if (fighter.action !== 'idle' && fighter.durationMs > 0) {
      fighter.elapsedMs += TICK_MS
      if (fighter.elapsedMs >= fighter.durationMs) {
        this.enterIdle(fighter)
      }
    }
  }

  private stepActiveFighter(
    fighter: FighterInternal,
    actor: CombatActor,
    activeActors: readonly { actor: CombatActor; fighter: FighterInternal }[],
    nowMs: number,
    events: CombatEvent[],
  ): void {
    fighter.startedThisTick = false
    this.tickCooldowns(fighter)

    if (!fighter.hasAimIntent) {
      fighter.yaw = actor.state.yaw
    }

    const pos = actorPoint(actor.state)
    const chest = muzzle(pos)

    if (fighter.pendingResetEvent) {
      fighter.pendingResetEvent = false
      this.emit(events, 'reset', fighter.id, fighter.id, 'idle', fighter.maxHp, false, chest, chest)
    }

    // Nonlethal recovery & passive out-of-combat HP regeneration
    if (fighter.nonlethalRecoveryMs > 0) {
      fighter.nonlethalRecoveryMs = Math.max(0, fighter.nonlethalRecoveryMs - TICK_MS)
      if (fighter.nonlethalRecoveryMs === 0) {
        fighter.hp = fighter.maxHp
        this.emit(events, 'reset', fighter.id, fighter.id, 'idle', fighter.maxHp, false, chest, chest)
      }
    } else if (fighter.hp < fighter.maxHp) {
      if (fighter.hpRegenDelayMs > 0) {
        fighter.hpRegenDelayMs = Math.max(0, fighter.hpRegenDelayMs - TICK_MS)
      } else {
        fighter.hp = Math.min(fighter.maxHp, fighter.hp + FIGHTER_CFG.regenPerTick)
      }
    }

    // Observe 20 Hz dodge roll for i-frames & recovery cancel
    const isRolling = actor.state.roll >= 0
    const startedRoll = isRolling && (fighter.prevRoll < 0 || actor.state.roll < fighter.prevRoll - 0.15)
    if (startedRoll) {
      fighter.iFramesUntilTick = this.tick + ROLL_IFRAME_TICKS - 1
    }
    if (isRolling) {
      fighter.aiming = false
      if (this.canRollInterrupt(fighter)) {
        this.enterIdle(fighter)
      }
    }

    // Expire stale input buffer
    if (fighter.buffered && nowMs > fighter.buffered.expiresAtMs) {
      fighter.buffered = null
    }

    // Process validated queued intents in FIFO sequence order
    if (fighter.queue.length > 0) {
      const commands = fighter.queue.splice(0, fighter.queue.length)
      for (let i = 0; i < commands.length; i++) {
        const intent = commands[i]!
        fighter.ack = Math.max(fighter.ack, intent.seq)
        this.processIntent(fighter, actor, intent, isRolling, nowMs, events)
      }
    }

    const wasBusyAtTickStart = fighter.action !== 'idle' || fighter.aiming || fighter.secondaryHeld || fighter.primaryHeld

    // Advance active action by one tick unless it just started on this tick
    if (!fighter.startedThisTick) {
      this.advanceAction(fighter, actor, activeActors, isRolling, nowMs, events)
    }

    // Try consuming buffered input if now eligible (e.g., roll ended, combo chain opened, or idle)
    if (!isRolling && fighter.buffered && nowMs <= fighter.buffered.expiresAtMs) {
      this.tryConsumeBuffer(fighter, actor, nowMs, events)
    }

    // Resume held secondary guard/zoom once roll or action finishes into idle
    if (!isRolling && fighter.action === 'idle' && fighter.secondaryHeld) {
      if (fighter.weapon === 'spear') {
        this.enterGuard(fighter, actor, events)
      } else {
        fighter.aiming = true
      }
    }

    // Auto-holster after 5s of full idle disengage
    if (
      fighter.equipped &&
      !wasBusyAtTickStart &&
      fighter.action === 'idle' &&
      !fighter.aiming &&
      !fighter.secondaryHeld &&
      !fighter.primaryHeld &&
      !isRolling
    ) {
      fighter.disengageMs = Math.max(0, fighter.disengageMs - TICK_MS)
      if (fighter.disengageMs === 0) {
        fighter.equipped = false
      }
    } else if (fighter.equipped) {
      fighter.disengageMs = AUTO_HOLSTER_MS
    }

    fighter.prevRoll = actor.state.roll
  }

  private canRollInterrupt(fighter: FighterInternal): boolean {
    switch (fighter.action) {
      case 'idle':
      case 'swap':
        return false
      case 'draw':
      case 'guard':
      case 'hurt':
        return true
      default:
        return fighter.hitFired && fighter.elapsedMs >= fighter.recoveryStartMs
    }
  }

  private enterIdle(fighter: FighterInternal): void {
    fighter.action = 'idle'
    fighter.elapsedMs = 0
    fighter.durationMs = 0
    fighter.windupMs = 0
    fighter.recoveryStartMs = 0
    fighter.chainMs = 0
    fighter.hitFired = false
    fighter.draw = 0
    if (fighter.weapon === 'spear' || !fighter.secondaryHeld) {
      fighter.aiming = false
    }
  }

  private enterGuard(fighter: FighterInternal, actor: CombatActor, events: CombatEvent[]): void {
    const chest = muzzle(actorPoint(actor.state))
    fighter.equipped = true
    fighter.disengageMs = AUTO_HOLSTER_MS
    fighter.action = 'guard'
    fighter.elapsedMs = 0
    fighter.durationMs = 0
    fighter.windupMs = 0
    fighter.recoveryStartMs = 0
    fighter.chainMs = 0
    fighter.hitFired = false
    fighter.startedThisTick = true
    fighter.draw = 0
    fighter.aiming = true
    this.emit(events, 'guard', fighter.id, fighter.id, 'guard', 0, false, chest, chest)
  }

  private processIntent(
    fighter: FighterInternal,
    actor: CombatActor,
    intent: CombatIntent,
    isRolling: boolean,
    nowMs: number,
    events: CombatEvent[],
  ): void {
    // Update continuous aim direction from intent
    fighter.yaw = intent.yaw
    fighter.pitch = intent.pitch
    fighter.hasAimIntent = true
    if (fighter.buffered) {
      fighter.buffered.yaw = intent.yaw
      fighter.buffered.pitch = intent.pitch
    }

    switch (intent.kind) {
      case 'aim':
        return

      case 'cancel': {
        fighter.primaryHeld = false
        fighter.secondaryHeld = false
        fighter.buffered = null
        fighter.aiming = false
        if (fighter.action === 'draw' || fighter.action === 'guard') {
          this.enterIdle(fighter)
        }
        return
      }

      case 'secondary': {
        fighter.secondaryHeld = true
        fighter.equipped = true
        fighter.disengageMs = AUTO_HOLSTER_MS
        if (fighter.weapon === 'bow') {
          if (fighter.action !== 'swap' && !isRolling) {
            fighter.aiming = true
          }
        } else if (fighter.action === 'idle' && !isRolling) {
          this.enterGuard(fighter, actor, events)
        }
        return
      }

      case 'lower': {
        fighter.secondaryHeld = false
        fighter.aiming = false
        if (fighter.action === 'guard') {
          this.enterIdle(fighter)
        }
        return
      }

      case 'release': {
        fighter.primaryHeld = false
        if (fighter.weapon === 'bow') {
          if (fighter.action === 'draw' && !isRolling) {
            this.looseBowArrow(fighter, actor, events)
          } else if (fighter.buffered?.kind === 'press') {
            fighter.buffered.quickRelease = true
          }
        }
        return
      }

      case 'press': {
        fighter.primaryHeld = true
        fighter.equipped = true
        fighter.disengageMs = AUTO_HOLSTER_MS
        if (!isRolling && this.canStartPrimary(fighter)) {
          this.startPrimary(fighter, actor, false, events)
        } else {
          fighter.buffered = {
            kind: 'press',
            yaw: intent.yaw,
            pitch: intent.pitch,
            expiresAtMs: nowMs + INPUT_BUFFER_MS,
            quickRelease: false,
          }
        }
        return
      }

      case 'swap': {
        // The swap timer can advance during a roll. Attacks and skills wait
        // for the landing, and the roll takes priority in the animation.
        fighter.equipped = true
        fighter.disengageMs = AUTO_HOLSTER_MS
        if (this.canStartSwap(fighter)) {
          this.startSwap(fighter, actor, events)
        } else {
          fighter.buffered = {
            kind: 'swap',
            yaw: intent.yaw,
            pitch: intent.pitch,
            expiresAtMs: nowMs + INPUT_BUFFER_MS,
            quickRelease: false,
          }
        }
        return
      }

      case 'skill1':
      case 'skill2':
      case 'skill3':
      case 'skill4': {
        const slot = skillSlotFromButton(intent.kind)
        const cd = fighter.cooldowns[fighter.weapon][slot]!
        if (!isRolling && this.canStartSkill(fighter) && cd === 0) {
          this.startSkill(fighter, actor, slot, events)
        } else if (cd <= INPUT_BUFFER_MS) {
          fighter.buffered = {
            kind: intent.kind,
            yaw: intent.yaw,
            pitch: intent.pitch,
            expiresAtMs: nowMs + INPUT_BUFFER_MS,
            quickRelease: false,
          }
        }
        return
      }
    }
  }

  private canStartPrimary(fighter: FighterInternal): boolean {
    if (fighter.action === 'idle' || fighter.action === 'guard') return true
    if (
      fighter.weapon === 'spear' &&
      (fighter.action === 'thrust1' || fighter.action === 'thrust2') &&
      fighter.elapsedMs >= fighter.chainMs
    ) {
      return true
    }
    return false
  }

  private canStartSwap(fighter: FighterInternal): boolean {
    return fighter.action === 'idle' || fighter.action === 'guard' || fighter.action === 'draw'
  }

  private canStartSkill(fighter: FighterInternal): boolean {
    return fighter.action === 'idle' || fighter.action === 'guard' || fighter.action === 'draw'
  }

  private tryConsumeBuffer(
    fighter: FighterInternal,
    actor: CombatActor,
    nowMs: number,
    events: CombatEvent[],
  ): void {
    const buf = fighter.buffered
    if (!buf || nowMs > buf.expiresAtMs) {
      fighter.buffered = null
      return
    }

    if (buf.kind === 'press') {
      if (this.canStartPrimary(fighter)) {
        fighter.yaw = buf.yaw
        fighter.pitch = buf.pitch
        fighter.buffered = null
        this.startPrimary(fighter, actor, buf.quickRelease, events)
      }
      return
    }

    if (buf.kind === 'swap') {
      if (this.canStartSwap(fighter)) {
        fighter.yaw = buf.yaw
        fighter.pitch = buf.pitch
        fighter.buffered = null
        this.startSwap(fighter, actor, events)
      }
      return
    }

    const slot = skillSlotFromButton(buf.kind)
    if (slot >= 0 && this.canStartSkill(fighter) && fighter.cooldowns[fighter.weapon][slot]! === 0) {
      fighter.yaw = buf.yaw
      fighter.pitch = buf.pitch
      fighter.buffered = null
      this.startSkill(fighter, actor, slot, events)
    }
  }

  private startPrimary(
    fighter: FighterInternal,
    actor: CombatActor,
    quickRelease: boolean,
    events: CombatEvent[],
  ): void {
    fighter.equipped = true
    fighter.disengageMs = AUTO_HOLSTER_MS

    if (fighter.weapon === 'spear') {
      const idx = fighter.comboIndex % SPEAR_CFG.combo.length
      const step = SPEAR_CFG.combo[idx]!
      fighter.action = step.action as CombatAction
      fighter.elapsedMs = 0
      fighter.durationMs = step.windupMs + step.activeMs + step.recoveryMs
      fighter.windupMs = step.windupMs
      fighter.recoveryStartMs = step.windupMs + step.activeMs
      fighter.chainMs = step.chainMs
      fighter.hitFired = false
      fighter.startedThisTick = true
      fighter.draw = 0
      fighter.aiming = false
      fighter.comboIndex = (idx + 1) % SPEAR_CFG.combo.length
      fighter.comboWindowMs = fighter.durationMs + SPEAR_CFG.comboResetMs
      return
    }

    // Hunter Bow draw
    fighter.action = 'draw'
    fighter.elapsedMs = 0
    fighter.durationMs = BOW_CFG.draw.fullDrawMs
    fighter.windupMs = 0
    fighter.recoveryStartMs = 0
    fighter.chainMs = 0
    fighter.hitFired = false
    fighter.startedThisTick = true
    fighter.draw = 0
    fighter.aiming = fighter.secondaryHeld

    if (quickRelease) {
      this.looseBowArrow(fighter, actor, events)
    }
  }

  private startSwap(fighter: FighterInternal, actor: CombatActor, events: CombatEvent[]): void {
    const chest = muzzle(actorPoint(actor.state))
    fighter.weapon = fighter.weapon === 'spear' ? 'bow' : 'spear'
    fighter.equipped = true
    fighter.disengageMs = AUTO_HOLSTER_MS
    fighter.action = 'swap'
    fighter.elapsedMs = 0
    fighter.durationMs = SWAP_DURATION_MS
    fighter.windupMs = 0
    fighter.recoveryStartMs = SWAP_DURATION_MS
    fighter.chainMs = SWAP_DURATION_MS
    fighter.hitFired = false
    fighter.startedThisTick = true
    fighter.draw = 0
    fighter.aiming = false
    fighter.comboIndex = 0
    fighter.comboWindowMs = 0
    this.emit(events, 'swap', fighter.id, '', 'swap', 0, false, chest, chest)
  }

  private startSkill(
    fighter: FighterInternal,
    actor: CombatActor,
    slot: number,
    events: CombatEvent[],
  ): void {
    fighter.equipped = true
    fighter.disengageMs = AUTO_HOLSTER_MS
    fighter.comboIndex = 0
    fighter.comboWindowMs = 0
    fighter.draw = 0

    const pos = actorPoint(actor.state)
    const chest = muzzle(pos)

    if (fighter.weapon === 'spear') {
      const skill = SPEAR_SKILLS[slot]!
      fighter.cooldowns.spear[slot] = skill.cooldownMs
      fighter.action = skill.action as CombatAction
      fighter.elapsedMs = 0
      fighter.durationMs = skill.windupMs + skill.activeMs + skill.recoveryMs
      fighter.windupMs = skill.windupMs
      fighter.recoveryStartMs = skill.windupMs + skill.activeMs
      fighter.chainMs = fighter.durationMs
      fighter.hitFired = false
      fighter.startedThisTick = true
      fighter.aiming = false

      if (skill.action === 'lunge') {
        actor.lunge(fighter.yaw)
        const lungeTo = forwardPoint(chest, fighter.yaw, 0, LUNGE_CFG.reach)
        this.emit(events, 'skill', fighter.id, '', 'lunge', 0, false, chest, lungeTo)
      } else if (skill.action === 'dome') {
        this.emit(events, 'skill', fighter.id, '', 'dome', 0, false, pos, pos, DOME_CFG.durationMs)
      } else if (skill.action === 'slam') {
        const slamTo = forwardPoint(chest, fighter.yaw, 0, SLAM_CFG.reach)
        this.emit(events, 'skill', fighter.id, '', 'slam', 0, false, chest, slamTo)
      } else {
        this.emit(events, 'skill', fighter.id, '', 'taunt', 0, false, chest, chest)
      }
      return
    }

    // Bow skills launch immediately at current intent aim
    const skill = BOW_SKILLS[slot]!
    fighter.cooldowns.bow[slot] = skill.cooldownMs
    fighter.action = skill.action as CombatAction
    fighter.elapsedMs = 0
    fighter.durationMs = skill.durationMs
    fighter.windupMs = 0
    fighter.recoveryStartMs = skill.recoveryStartMs
    fighter.chainMs = skill.durationMs
    fighter.hitFired = true
    fighter.startedThisTick = true
    fighter.aiming = fighter.secondaryHeld

    const aimTarget = forwardPoint(chest, fighter.yaw, fighter.pitch, 12)
    this.emit(events, 'skill', fighter.id, '', fighter.action, 0, false, chest, aimTarget)

    if (skill.action === 'fire') {
      this.launchArrow(fighter, actor, 'fire', FIRE_CFG.damage, FIRE_CFG.speed, fighter.yaw, fighter.pitch, events)
    } else if (skill.action === 'frost') {
      this.launchArrow(fighter, actor, 'frost', FROST_CFG.damage, FROST_CFG.speed, fighter.yaw, fighter.pitch, events)
    } else if (skill.action === 'tear') {
      this.launchArrow(fighter, actor, 'tear', TEAR_CFG.damage, TEAR_CFG.speed, fighter.yaw, fighter.pitch, events)
    } else if (skill.action === 'volley') {
      const count = VOLLEY_CFG.speeds.length
      const group: VolleyGroup = {
        source: fighter.id,
        remainingArrows: count,
        anyHit: false,
        lastFrom: chest,
        lastTo: aimTarget,
      }
      for (let i = 0; i < count; i++) {
        const yaw = fighter.yaw + VOLLEY_CFG.yawOffsets[i]!
        const pitch = clamp(fighter.pitch + VOLLEY_CFG.pitchOffsets[i]!, -HALF_PI, HALF_PI)
        const speed = VOLLEY_CFG.speeds[i]!
        this.launchArrow(fighter, actor, 'volley', VOLLEY_CFG.damage, speed, yaw, pitch, events, group)
      }
    }
  }

  private looseBowArrow(fighter: FighterInternal, actor: CombatActor, events: CombatEvent[]): void {
    const drawFactor = clamp(Math.max(BOW_CFG.draw.minTapDraw, fighter.draw), 0, 1)
    const t = (drawFactor - BOW_CFG.draw.minTapDraw) / Math.max(1e-6, 1 - BOW_CFG.draw.minTapDraw)
    const damage = Math.round(BOW_CFG.draw.minDamage + (BOW_CFG.draw.maxDamage - BOW_CFG.draw.minDamage) * t)
    const speed = BOW_CFG.draw.minSpeed + (BOW_CFG.draw.maxSpeed - BOW_CFG.draw.minSpeed) * t

    fighter.action = 'loose'
    fighter.elapsedMs = 0
    fighter.durationMs = BOW_CFG.draw.looseDurationMs
    fighter.windupMs = 0
    fighter.recoveryStartMs = BOW_CFG.draw.looseRecoveryStartMs
    fighter.chainMs = fighter.durationMs
    fighter.hitFired = true
    fighter.startedThisTick = true
    fighter.draw = 0
    fighter.aiming = fighter.secondaryHeld

    this.launchArrow(fighter, actor, 'loose', damage, speed, fighter.yaw, fighter.pitch, events)
  }

  private launchArrow(
    fighter: FighterInternal,
    actor: CombatActor,
    action: CombatAction,
    baseDamage: number,
    speed: number,
    yaw: number,
    pitch: number,
    events: CombatEvent[],
    volleyGroup?: VolleyGroup,
  ): void {
    const shot = traceShot(actorPoint(actor.state), yaw, pitch, actor.cast)
    const flightMs = Math.max(MIN_FLIGHT_MS, Math.round((shot.distance / speed) * 1000))
    const hitTarget = shot.hit ? 'dummy' : ''

    this.emit(events, 'arrow', fighter.id, hitTarget, action, 0, false, shot.from, shot.to, flightMs)

    const resolveMs = shot.hit ? flightMs : Math.min(flightMs, MAX_MISS_RESOLVE_MS)
    if (volleyGroup) {
      volleyGroup.lastFrom = shot.from
      volleyGroup.lastTo = shot.to
    }

    this.arrows.push({
      source: fighter.id,
      action,
      from: clonePoint(shot.from),
      to: clonePoint(shot.to),
      hit: shot.hit,
      weak: shot.weak,
      damage: baseDamage,
      zoomed: fighter.aiming,
      remainingMs: resolveMs,
      volleyGroup,
    })
  }

  private advanceAction(
    fighter: FighterInternal,
    actor: CombatActor,
    activeActors: readonly { actor: CombatActor; fighter: FighterInternal }[],
    isRolling: boolean,
    nowMs: number,
    events: CombatEvent[],
  ): void {
    if (fighter.action === 'idle') return

    fighter.elapsedMs += TICK_MS

    if (fighter.action === 'draw') {
      fighter.draw = clamp(fighter.elapsedMs / BOW_CFG.draw.fullDrawMs, 0, 1)
      fighter.aiming = fighter.secondaryHeld
      return
    }

    if (fighter.action === 'guard') {
      fighter.aiming = true
      return
    }

    // Trigger active melee / spear skill frame once windup completes
    if (!fighter.hitFired && fighter.windupMs > 0 && fighter.elapsedMs >= fighter.windupMs) {
      fighter.hitFired = true
      this.resolveSpearActive(fighter, actor, activeActors, events)
    }

    // Check finite action completion
    if (fighter.durationMs > 0 && fighter.elapsedMs >= fighter.durationMs) {
      const finishedAction = fighter.action
      this.enterIdle(fighter)

      if (finishedAction === 'thrust3') {
        fighter.comboIndex = 0
        fighter.comboWindowMs = 0
      }

      if (!isRolling && fighter.buffered && nowMs <= fighter.buffered.expiresAtMs) {
        this.tryConsumeBuffer(fighter, actor, nowMs, events)
      }
    }
  }

  private resolveSpearActive(
    fighter: FighterInternal,
    actor: CombatActor,
    activeActors: readonly { actor: CombatActor; fighter: FighterInternal }[],
    events: CombatEvent[],
  ): void {
    const pos = actorPoint(actor.state)
    const chest = muzzle(pos)
    const body = dummyBodyPoint()

    // Primary 3-hit thrust combo
    if (fighter.action === 'thrust1' || fighter.action === 'thrust2' || fighter.action === 'thrust3') {
      const idx = fighter.action === 'thrust1' ? 0 : fighter.action === 'thrust2' ? 1 : 2
      const cfg = SPEAR_CFG.combo[idx]!
      const hit = this.target.hp > 0 && meleeHit(pos, fighter.yaw, cfg.reach, cfg.halfAngle, actor.cast)
      const swingTo = hit ? body : this.clampedSwingTip(chest, fighter.yaw, cfg.reach, actor.cast)
      this.emit(events, 'swing', fighter.id, hit ? 'dummy' : '', fighter.action, 0, false, chest, swingTo)

      if (hit) {
        fighter.charge = Math.min(100, fighter.charge + cfg.chargeGain)
        this.damageDummy(fighter.id, fighter.action, cfg.damage, false, chest, body, events)
      } else {
        this.emit(events, 'miss', fighter.id, '', fighter.action, 0, false, chest, swingTo)
      }
      return
    }

    // Skill 1: Shock Lunge
    if (fighter.action === 'lunge') {
      const hit = this.target.hp > 0 && meleeHit(pos, fighter.yaw, LUNGE_CFG.reach, LUNGE_CFG.halfAngle, actor.cast)
      const swingTo = hit ? body : this.clampedSwingTip(chest, fighter.yaw, LUNGE_CFG.reach, actor.cast)
      this.emit(events, 'swing', fighter.id, hit ? 'dummy' : '', 'lunge', 0, false, chest, swingTo)

      if (hit) {
        fighter.charge = Math.min(100, fighter.charge + LUNGE_CFG.chargeGain)
        this.damageDummy(fighter.id, 'lunge', LUNGE_CFG.damage, false, chest, body, events)
      } else {
        this.emit(events, 'miss', fighter.id, '', 'lunge', 0, false, chest, swingTo)
      }
      return
    }

    // Skill 2: Pulse Taunt
    if (fighter.action === 'taunt') {
      fighter.shieldMs = Math.max(fighter.shieldMs, TAUNT_CFG.shieldMs)
      fighter.charge = Math.min(100, fighter.charge + TAUNT_CFG.chargeGain)
      this.emit(events, 'guard', fighter.id, fighter.id, 'taunt', 0, false, chest, chest, TAUNT_CFG.shieldMs)

      const dist = Math.hypot(pos.x - TRAINING.x, pos.z - TRAINING.z)
      const clear = dist <= TAUNT_CFG.radius && hasClearLine(chest, { x: TRAINING.x, y: TRAINING.y + 1.36, z: TRAINING.z }, TRAINING.bodyRadius + 0.08, actor.cast)
      if (this.target.hp > 0 && clear) {
        this.damageDummy(fighter.id, 'taunt', TAUNT_CFG.damage, false, chest, body, events)
        // Provoke the dummy into starting its hazard telegraph if not already winding up
        if (this.target.hp > 0 && this.target.warningMs < 0) {
          this.target.warningMs = TRAINING.windupMs
          this.target.nextPulseCooldownMs = 0
          this.target.warningStartedThisTick = true
        }
      } else {
        this.emit(events, 'miss', fighter.id, '', 'taunt', 0, false, chest, body)
      }
      return
    }

    // Skill 3: Arc Slam (cone stagger + weakpoint expose; consumes charge if >= 30 for bonus burst)
    if (fighter.action === 'slam') {
      const hit = this.target.hp > 0 && meleeHit(pos, fighter.yaw, SLAM_CFG.reach, SLAM_CFG.halfAngle, actor.cast)
      const swingTo = hit ? body : this.clampedSwingTip(chest, fighter.yaw, SLAM_CFG.reach, actor.cast)
      this.emit(events, 'swing', fighter.id, hit ? 'dummy' : '', 'slam', 0, false, chest, swingTo)

      if (hit) {
        let baseDamage = SLAM_CFG.damage
        if (fighter.charge >= SLAM_CFG.empoweredChargeCost) {
          fighter.charge -= SLAM_CFG.empoweredChargeCost
          baseDamage += SLAM_CFG.empoweredBonusDamage
        } else {
          fighter.charge = Math.min(100, fighter.charge + SLAM_CFG.chargeGain)
        }
        this.damageDummy(fighter.id, 'slam', baseDamage, false, chest, body, events)
        if (this.target.hp > 0) {
          this.target.exposedMs = Math.max(this.target.exposedMs, SLAM_CFG.exposedMs)
          this.staggerDummy(SLAM_CFG.staggerDelayMs)
        }
      } else {
        this.emit(events, 'miss', fighter.id, '', 'slam', 0, false, chest, swingTo)
      }
      return
    }

    // Skill 4: Aegis Dome (protects caster and nearby trainees)
    if (fighter.action === 'dome') {
      const dome: ActiveDome = {
        owner: fighter.id,
        x: pos.x,
        y: pos.y,
        z: pos.z,
        radius: DOME_CFG.radius,
        remainingMs: DOME_CFG.durationMs,
      }
      this.domes.push(dome)

      for (let i = 0; i < activeActors.length; i++) {
        const entry = activeActors[i]!
        const allyDist = Math.hypot(entry.actor.state.x - dome.x, entry.actor.state.z - dome.z)
        if (allyDist <= dome.radius) {
          entry.fighter.shieldMs = Math.max(entry.fighter.shieldMs, DOME_CFG.durationMs)
          const allyChest = muzzle(actorPoint(entry.actor.state))
          this.emit(events, 'guard', fighter.id, entry.fighter.id, 'dome', 0, false, pos, allyChest, DOME_CFG.durationMs)
        }
      }
    }
  }

  private clampedSwingTip(chest: CombatPoint, yaw: number, reach: number, cast: CombatCast): CombatPoint {
    const dx = -Math.sin(yaw)
    const dz = -Math.cos(yaw)
    const dist = cast(chest.x, chest.y, chest.z, dx, 0, dz, reach, 0)
    return { x: chest.x + dx * dist, y: chest.y, z: chest.z + dz * dist }
  }

  private stepDomes(activeActors: readonly { actor: CombatActor; fighter: FighterInternal }[]): void {
    for (let i = this.domes.length - 1; i >= 0; i--) {
      const dome = this.domes[i]!
      dome.remainingMs -= TICK_MS
      if (dome.remainingMs <= 0) {
        this.domes.splice(i, 1)
        continue
      }
      for (let j = 0; j < activeActors.length; j++) {
        const entry = activeActors[j]!
        const dist = Math.hypot(entry.actor.state.x - dome.x, entry.actor.state.z - dome.z)
        if (dist <= dome.radius) {
          entry.fighter.shieldMs = Math.max(entry.fighter.shieldMs, Math.min(dome.remainingMs, TICK_MS * 3))
        }
      }
    }
  }

  private isInsideActiveDome(x: number, z: number): boolean {
    for (let i = 0; i < this.domes.length; i++) {
      const dome = this.domes[i]!
      if (Math.hypot(x - dome.x, z - dome.z) <= dome.radius) return true
    }
    return false
  }

  private stepArrows(events: CombatEvent[]): void {
    for (let i = this.arrows.length - 1; i >= 0; i--) {
      const arrow = this.arrows[i]!
      arrow.remainingMs -= TICK_MS
      if (arrow.remainingMs > 0) continue
      this.arrows.splice(i, 1)

      const hitAliveDummy = arrow.hit && this.target.hp > 0
      if (hitAliveDummy) {
        if (arrow.volleyGroup) {
          arrow.volleyGroup.anyHit = true
          arrow.volleyGroup.remainingArrows -= 1
        }
        const weakMult = arrow.weak
          ? (arrow.zoomed ? BOW_CFG.draw.zoomWeakMultiplier : BOW_CFG.draw.weakMultiplier)
          : 1
        const directDamage = Math.round(arrow.damage * weakMult)
        this.damageDummy(arrow.source, arrow.action, directDamage, arrow.weak, arrow.from, arrow.to, events)

        if (this.target.hp > 0) {
          if (arrow.action === 'fire') {
            this.target.burn = {
              source: arrow.source,
              remainingTicks: FIRE_CFG.burnTicks,
              timerMs: FIRE_CFG.burnIntervalMs,
              intervalMs: FIRE_CFG.burnIntervalMs,
              damage: FIRE_CFG.burnDamage,
            }
          } else if (arrow.action === 'frost') {
            this.target.exposedMs = Math.max(this.target.exposedMs, FROST_CFG.exposedMs)
            if (this.target.warningMs > 0) {
              this.target.warningMs = Math.min(TRAINING.windupMs, this.target.warningMs + FROST_CFG.chillDelayMs)
            }
          } else if (arrow.action === 'tear') {
            this.blasts.push({
              source: arrow.source,
              action: 'tear',
              damage: TEAR_CFG.blastDamage,
              critical: arrow.weak,
              exposedMs: TEAR_CFG.exposedMs,
              staggerDelayMs: TEAR_CFG.staggerDelayMs,
              remainingMs: TEAR_CFG.blastDelayMs,
            })
          }
        }
      } else if (arrow.volleyGroup) {
        arrow.volleyGroup.remainingArrows -= 1
        if (arrow.volleyGroup.remainingArrows <= 0 && !arrow.volleyGroup.anyHit) {
          this.emit(
            events,
            'miss',
            arrow.volleyGroup.source,
            '',
            'volley',
            0,
            false,
            arrow.volleyGroup.lastFrom,
            arrow.volleyGroup.lastTo,
          )
        }
      } else {
        this.emit(events, 'miss', arrow.source, '', arrow.action, 0, false, arrow.from, arrow.to)
      }
    }
  }

  private stepBlasts(events: CombatEvent[]): void {
    for (let i = this.blasts.length - 1; i >= 0; i--) {
      const blast = this.blasts[i]!
      blast.remainingMs -= TICK_MS
      if (blast.remainingMs > 0) continue
      this.blasts.splice(i, 1)

      if (this.target.hp <= 0) continue
      const body = dummyBodyPoint()
      this.damageDummy(blast.source, blast.action, blast.damage, blast.critical, body, body, events)
      if (this.target.hp > 0) {
        this.target.exposedMs = Math.max(this.target.exposedMs, blast.exposedMs)
        this.staggerDummy(blast.staggerDelayMs)
      }
    }
  }

  private stepBurn(events: CombatEvent[]): void {
    const burn = this.target.burn
    if (!burn || this.target.hp <= 0) {
      this.target.burn = null
      return
    }
    burn.timerMs -= TICK_MS
    if (burn.timerMs > 0) return

    const body = dummyBodyPoint()
    this.damageDummy(burn.source, 'fire', burn.damage, false, body, body, events)
    burn.remainingTicks -= 1
    if (burn.remainingTicks <= 0 || this.target.hp <= 0) {
      this.target.burn = null
    } else {
      burn.timerMs = burn.intervalMs
    }
  }

  private staggerDummy(delayMs: number): void {
    if (this.target.warningMs >= 0) {
      this.target.warningMs = -1
      this.target.warningStartedThisTick = false
    this.target.downedThisTick = false
      this.target.nextPulseCooldownMs = Math.max(this.target.nextPulseCooldownMs, delayMs)
    } else if (this.target.engaged) {
      this.target.nextPulseCooldownMs = Math.max(this.target.nextPulseCooldownMs, delayMs)
    }
  }

  private damageDummy(
    source: string,
    action: CombatAction,
    rawAmount: number,
    critical: boolean,
    from: CombatPoint,
    to: CombatPoint,
    events: CombatEvent[],
  ): void {
    if (this.target.hp <= 0) return

    const exposedMult = this.target.exposedMs > 0 ? TARGET_CFG.exposedMultiplier : 1
    const amount = Math.max(1, Math.round(rawAmount * exposedMult))
    this.target.hp = Math.max(0, this.target.hp - amount)
    this.emit(events, 'hit', source, 'dummy', action, amount, critical, from, to)

    if (this.target.hp === 0) {
      this.target.warningMs = -1
      this.target.exposedMs = 0
      this.target.engaged = false
      this.target.engageRemainMs = 0
      this.target.nextPulseCooldownMs = 0
      this.target.burn = null
      this.target.respawnMs = TARGET_CFG.respawnMs
      this.target.downedThisTick = true
      const body = dummyBodyPoint()
      this.emit(events, 'down', source, 'dummy', action, 0, false, body, body)
      return
    }

    this.target.engaged = true
    this.target.engageRemainMs = TARGET_CFG.engageTimeoutMs
    this.target.quietHealDelayMs = TARGET_CFG.quietHealDelayMs
    if (this.target.warningMs < 0 && this.target.nextPulseCooldownMs <= 0) {
      this.target.warningMs = TRAINING.windupMs
      this.target.warningStartedThisTick = true
    }
  }

  private stepDummy(
    activeActors: readonly { actor: CombatActor; fighter: FighterInternal }[],
    events: CombatEvent[],
  ): void {
    if (this.target.exposedMs > 0) {
      this.target.exposedMs = Math.max(0, this.target.exposedMs - TICK_MS)
    }

    if (this.target.respawnMs > 0) {
      if (this.target.downedThisTick) return
      this.target.respawnMs = Math.max(0, this.target.respawnMs - TICK_MS)
      if (this.target.respawnMs === 0) {
        this.target.hp = this.target.maxHp
        this.target.warningMs = -1
        this.target.exposedMs = 0
        const body = dummyBodyPoint()
        this.emit(events, 'reset', 'dummy', 'dummy', 'idle', this.target.maxHp, false, body, body)
      }
      return
    }

    if (!this.target.engaged) {
      if (this.target.hp < this.target.maxHp) {
        if (this.target.quietHealDelayMs > 0) {
          this.target.quietHealDelayMs = Math.max(0, this.target.quietHealDelayMs - TICK_MS)
        } else {
          this.target.hp = Math.min(this.target.maxHp, this.target.hp + TARGET_CFG.disengageHealPerTick)
        }
      }
      return
    }

    if (this.target.engageRemainMs > 0) {
      this.target.engageRemainMs = Math.max(0, this.target.engageRemainMs - TICK_MS)
    }

    if (this.target.warningMs >= 0) {
      if (!this.target.warningStartedThisTick) {
        this.target.warningMs -= TICK_MS
        if (this.target.warningMs <= 0) {
          this.target.warningMs = -1
          this.target.nextPulseCooldownMs = TARGET_CFG.pulseCooldownMs
          this.releaseDummyPulse(activeActors, events)
        }
      }
      return
    }

    if (this.target.engageRemainMs <= 0) {
      this.target.engaged = false
      this.target.nextPulseCooldownMs = 0
      this.target.quietHealDelayMs = TARGET_CFG.quietHealDelayMs
      return
    }

    if (this.target.nextPulseCooldownMs > 0) {
      this.target.nextPulseCooldownMs = Math.max(0, this.target.nextPulseCooldownMs - TICK_MS)
    }
    if (this.target.nextPulseCooldownMs === 0) {
      this.target.warningMs = TRAINING.windupMs
    }
  }

  private releaseDummyPulse(
    activeActors: readonly { actor: CombatActor; fighter: FighterInternal }[],
    events: CombatEvent[],
  ): void {
    const body = dummyBodyPoint()
    const pulseOrigin = { x: TRAINING.x, y: TRAINING.y + 1.36, z: TRAINING.z }
    const pulseDamage = TARGET_CFG.pulseDamage
    this.emit(events, 'pulse', 'dummy', '', 'idle', pulseDamage, false, body, body)

    for (let i = 0; i < activeActors.length; i++) {
      const { actor, fighter } = activeActors[i]!
      const dist = Math.hypot(actor.state.x - TRAINING.x, actor.state.z - TRAINING.z)
      if (dist > TRAINING.pulseRadius || Math.abs(actor.state.y - TRAINING.y) > 2.4) continue

      const chest = muzzle(actorPoint(actor.state))
      if (!hasClearLine(chest, pulseOrigin, TRAINING.bodyRadius + 0.15, actor.cast)) continue

      // 1. Dodge roll i-frames cleanly evade the pulse
      if (fighter.iFramesUntilTick > 0 && this.tick <= fighter.iFramesUntilTick) {
        this.emit(events, 'evade', 'dummy', fighter.id, 'idle', 0, false, body, chest)
        continue
      }

      // 2. Active Aegis Dome or Pulse Taunt barrier fully absorbs the pulse
      const shielded = fighter.shieldMs > 0 || this.isInsideActiveDome(actor.state.x, actor.state.z)
      if (shielded) {
        if (fighter.action === 'guard') {
          fighter.charge = Math.min(100, fighter.charge + SPEAR_CFG.guard.blockChargeGain)
        }
        const blockAction: CombatAction = fighter.action === 'guard' ? 'guard' : 'dome'
        this.emit(events, 'block', 'dummy', fighter.id, blockAction, pulseDamage, false, body, chest)
        continue
      }

      // 3. Kinetic Guard mitigates most damage and builds Kinetic Charge
      if (fighter.action === 'guard') {
        const chip = Math.round(pulseDamage * SPEAR_CFG.guard.damageMultiplier)
        const blocked = Math.max(1, pulseDamage - chip)
        fighter.charge = Math.min(100, fighter.charge + SPEAR_CFG.guard.blockChargeGain)
        this.emit(events, 'block', 'dummy', fighter.id, 'guard', blocked, false, body, chest)
        this.applyTraineeDamage(fighter, chip, chest, false, events)
        continue
      }

      // 4. Unprotected hit (nonlethal with recovery)
      this.emit(events, 'hurt', 'dummy', fighter.id, 'hurt', pulseDamage, false, body, chest)
      this.applyTraineeDamage(fighter, pulseDamage, chest, true, events)
    }
  }

  private applyTraineeDamage(
    fighter: FighterInternal,
    damage: number,
    chest: CombatPoint,
    flinch: boolean,
    events: CombatEvent[],
  ): void {
    fighter.hpRegenDelayMs = FIGHTER_CFG.regenDelayMs
    fighter.disengageMs = AUTO_HOLSTER_MS
    fighter.hp -= damage

    if (fighter.hp <= 1) {
      fighter.hp = 1
      fighter.nonlethalRecoveryMs = FIGHTER_CFG.nonlethalRecoveryMs
      fighter.shieldMs = Math.max(fighter.shieldMs, FIGHTER_CFG.nonlethalRecoveryMs + TICK_MS * 2)
      this.emit(events, 'down', 'dummy', fighter.id, 'hurt', 0, false, chest, chest)
    }

    if (flinch && fighter.action !== 'swap') {
      fighter.action = 'hurt'
      fighter.elapsedMs = 0
      fighter.durationMs = FIGHTER_CFG.hurtDurationMs
      fighter.windupMs = 0
      fighter.recoveryStartMs = 0
      fighter.chainMs = FIGHTER_CFG.hurtDurationMs
      fighter.hitFired = true
      fighter.draw = 0
      fighter.aiming = false
    }
  }

  private snapshotFighter(fighter: FighterInternal): CombatFighter {
    let progress = 0
    if (fighter.action === 'draw') {
      progress = fighter.draw
    } else if (fighter.action === 'guard') {
      progress = clamp(fighter.elapsedMs / SPEAR_CFG.guard.raiseMs, 0, 1)
    } else if (fighter.durationMs > 0) {
      progress = clamp(fighter.elapsedMs / fighter.durationMs, 0, 1)
    }

    const activeCooldowns = fighter.cooldowns[fighter.weapon]
    return {
      id: fighter.id,
      ack: fighter.ack,
      weapon: fighter.weapon,
      action: fighter.action,
      progress,
      durationMs: fighter.durationMs,
      draw: fighter.draw,
      aiming: fighter.aiming,
      equipped: fighter.equipped,
      yaw: fighter.yaw,
      pitch: fighter.pitch,
      hp: fighter.hp,
      maxHp: fighter.maxHp,
      charge: fighter.charge,
      shieldMs: fighter.shieldMs,
      iFramesUntilTick: fighter.iFramesUntilTick,
      cooldownsMs: [activeCooldowns[0], activeCooldowns[1], activeCooldowns[2], activeCooldowns[3]],
    }
  }
}
