import {
  canonicalCombatIntent,
  isCombatIntent,
  type CombatAction,
  type CombatEvent,
  type CombatEventKind,
  type CombatFighter,
  type CombatFrame,
  type CombatIntent,
  type CombatPoint,
  type TargetState,
  type Weapon,
} from '@calyx/shared'
import { CombatWireDecoder } from '@calyx/shared/combat-wire'

export { CombatWireDecoder }

const WEAPONS: ReadonlySet<string> = new Set<Weapon>(['spear', 'bow'])

const COMBAT_ACTIONS: ReadonlySet<string> = new Set<CombatAction>([
  'idle',
  'swap',
  'thrust1',
  'thrust2',
  'thrust3',
  'guard',
  'draw',
  'loose',
  'lunge',
  'taunt',
  'slam',
  'dome',
  'fire',
  'frost',
  'tear',
  'volley',
  'hurt',
])

const COMBAT_EVENT_KINDS: ReadonlySet<string> = new Set<CombatEventKind>([
  'swing',
  'arrow',
  'hit',
  'miss',
  'pulse',
  'block',
  'evade',
  'hurt',
  'swap',
  'guard',
  'skill',
  'down',
  'reset',
])

function isRecord(value: unknown): value is Record<string, unknown> {
  return typeof value === 'object' && value !== null && !Array.isArray(value)
}

function isFiniteNumber(value: unknown): value is number {
  return typeof value === 'number' && Number.isFinite(value)
}

function parsePoint(raw: unknown): CombatPoint | null {
  if (!isRecord(raw)) return null
  if (!isFiniteNumber(raw.x) || !isFiniteNumber(raw.y) || !isFiniteNumber(raw.z)) return null
  return { x: raw.x, y: raw.y, z: raw.z }
}

function parseFighter(raw: unknown): CombatFighter | null {
  if (!isRecord(raw)) return null
  if (typeof raw.id !== 'string' || raw.id.length === 0) return null
  if (typeof raw.ack !== 'number' || !Number.isSafeInteger(raw.ack) || raw.ack < 0) return null
  if (typeof raw.weapon !== 'string' || !WEAPONS.has(raw.weapon)) return null
  if (typeof raw.action !== 'string' || !COMBAT_ACTIONS.has(raw.action)) return null
  if (!isFiniteNumber(raw.progress)) return null
  if (!isFiniteNumber(raw.durationMs) || raw.durationMs < 0) return null
  if (!isFiniteNumber(raw.draw)) return null
  if (typeof raw.aiming !== 'boolean') return null
  if (typeof raw.equipped !== 'boolean') return null
  if (!isFiniteNumber(raw.yaw) || !isFiniteNumber(raw.pitch)) return null
  if (!isFiniteNumber(raw.hp) || raw.hp < 0) return null
  if (!isFiniteNumber(raw.maxHp) || raw.maxHp <= 0) return null
  if (!isFiniteNumber(raw.charge) || raw.charge < 0) return null
  if (!isFiniteNumber(raw.shieldMs) || raw.shieldMs < 0) return null
  if (typeof raw.iFramesUntilTick !== 'number' || !Number.isSafeInteger(raw.iFramesUntilTick)) {
    return null
  }
  if (!Array.isArray(raw.cooldownsMs)) return null

  const cooldownsMs: number[] = new Array(raw.cooldownsMs.length)
  for (let i = 0; i < raw.cooldownsMs.length; i++) {
    const cd = raw.cooldownsMs[i]
    if (!isFiniteNumber(cd) || cd < 0) return null
    cooldownsMs[i] = cd
  }

  return {
    id: raw.id,
    ack: raw.ack,
    weapon: raw.weapon as Weapon,
    action: raw.action as CombatAction,
    progress: raw.progress,
    durationMs: raw.durationMs,
    draw: raw.draw,
    aiming: raw.aiming,
    equipped: raw.equipped,
    yaw: raw.yaw,
    pitch: raw.pitch,
    hp: raw.hp,
    maxHp: raw.maxHp,
    charge: raw.charge,
    shieldMs: raw.shieldMs,
    iFramesUntilTick: raw.iFramesUntilTick,
    cooldownsMs,
  }
}

function parseTarget(raw: unknown): TargetState | null {
  if (!isRecord(raw)) return null
  if (!isFiniteNumber(raw.hp) || raw.hp < 0) return null
  if (!isFiniteNumber(raw.maxHp) || raw.maxHp <= 0) return null
  if (!isFiniteNumber(raw.respawnMs) || raw.respawnMs < 0) return null
  if (!isFiniteNumber(raw.warningMs)) return null
  if (!isFiniteNumber(raw.exposedMs) || raw.exposedMs < 0) return null
  return {
    hp: raw.hp,
    maxHp: raw.maxHp,
    respawnMs: raw.respawnMs,
    warningMs: raw.warningMs,
    exposedMs: raw.exposedMs,
  }
}

function parseEvent(raw: unknown): CombatEvent | null {
  if (!isRecord(raw)) return null
  if (typeof raw.id !== 'number' || !Number.isSafeInteger(raw.id) || raw.id < 0) return null
  if (typeof raw.kind !== 'string' || !COMBAT_EVENT_KINDS.has(raw.kind)) return null
  if (typeof raw.source !== 'string') return null
  if (typeof raw.target !== 'string') return null
  if (typeof raw.action !== 'string' || !COMBAT_ACTIONS.has(raw.action)) return null
  if (!isFiniteNumber(raw.amount) || raw.amount < 0) return null
  if (typeof raw.critical !== 'boolean') return null
  const from = parsePoint(raw.from)
  const to = parsePoint(raw.to)
  if (!from || !to) return null
  if (!isFiniteNumber(raw.flightMs) || raw.flightMs < 0) return null

  return {
    id: raw.id,
    kind: raw.kind as CombatEventKind,
    source: raw.source,
    target: raw.target,
    action: raw.action as CombatAction,
    amount: raw.amount,
    critical: raw.critical,
    from,
    to,
    flightMs: raw.flightMs,
  }
}

/**
 * Validates an outbound CombatIntent and returns a minimal plain wire object
 * with only canonical fields so extra properties are never transmitted.
 */
export function sanitizeCombatIntent(raw: unknown): CombatIntent | null {
  if (!isCombatIntent(raw)) return null
  return canonicalCombatIntent(raw)
}

/**
 * Validates and clones an inbound server 'combat' message into a canonical CombatFrame.
 * Preserves server event ordering and rejects malformed frames.
 */
export function parseCombatFrame(raw: unknown): CombatFrame | null {
  if (!isRecord(raw)) return null
  if (typeof raw.tick !== 'number' || !Number.isSafeInteger(raw.tick) || raw.tick < 0) return null
  if (!Array.isArray(raw.fighters) || !Array.isArray(raw.events)) return null

  const target = parseTarget(raw.target)
  if (!target) return null

  const fighters: CombatFighter[] = new Array(raw.fighters.length)
  for (let i = 0; i < raw.fighters.length; i++) {
    const fighter = parseFighter(raw.fighters[i])
    if (!fighter) return null
    fighters[i] = fighter
  }

  const events: CombatEvent[] = new Array(raw.events.length)
  for (let i = 0; i < raw.events.length; i++) {
    const event = parseEvent(raw.events[i])
    if (!event) return null
    events[i] = event
  }

  return {
    tick: raw.tick,
    fighters,
    target,
    events,
  }
}

/**
 * Decodes either a compact wire packet (full snapshot or delta tuple) or a plain
 * CombatFrame object into a canonical CombatFrame while keeping decoder state in sync.
 */
export function decodeCombatMessage(decoder: CombatWireDecoder, raw: unknown): CombatFrame | null {
  if (Array.isArray(raw)) {
    return decoder.decode(raw)
  }
  const parsed = parseCombatFrame(raw)
  if (parsed) {
    decoder.seed(parsed)
  }
  return parsed
}
