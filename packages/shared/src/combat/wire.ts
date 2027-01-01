import { wrapCombatAngle } from './intent'
import type {
  CombatAction,
  CombatEvent,
  CombatEventKind,
  CombatFighter,
  CombatFrame,
  CombatPoint,
  TargetState,
  Weapon,
} from './types'

export const COMBAT_WIRE_FULL = 0 as const
export const COMBAT_WIRE_DELTA = 1 as const

const COMBAT_TICK_MS = 50
const GUARD_RAISE_MS = 150
const UNIT_SCALE = 1000
const ANGLE_SCALE = 1000
const POINT_SCALE = 100
const HALF_PI = Math.PI * 0.5
const MAX_Q_YAW = Math.ceil(Math.PI * ANGLE_SCALE)
const MAX_Q_PITCH = Math.ceil(HALF_PI * ANGLE_SCALE)

const WEAPONS: readonly Weapon[] = ['spear', 'bow']

const ACTIONS: readonly CombatAction[] = [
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
]

const EVENT_KINDS: readonly CombatEventKind[] = [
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
]

const WEAPON_TO_IDX = new Map<Weapon, number>(WEAPONS.map((w, i) => [w, i]))
const ACTION_TO_IDX = new Map<CombatAction, number>(ACTIONS.map((a, i) => [a, i]))
const EVENT_KIND_TO_IDX = new Map<CombatEventKind, number>(EVENT_KINDS.map((k, i) => [k, i]))

const WEAPON_SPEAR = 0
const ACTION_IDLE = 0
const ACTION_GUARD = 5
const ACTION_DRAW = 6

const ENTITY_EMPTY = -1
const ENTITY_DUMMY = -2

// Target field bitmask
const T_HP = 1 << 0
const T_MAX_HP = 1 << 1
const T_RESPAWN = 1 << 2
const T_WARNING = 1 << 3
const T_EXPOSED = 1 << 4

// Fighter field bitmask
const F_ACK = 1 << 0
const F_WEAPON = 1 << 1
const F_ACTION = 1 << 2
const F_PROGRESS = 1 << 3
const F_DURATION = 1 << 4
const F_DRAW = 1 << 5
const F_FLAGS = 1 << 6
const F_YAW = 1 << 7
const F_PITCH = 1 << 8
const F_HP = 1 << 9
const F_MAX_HP = 1 << 10
const F_CHARGE = 1 << 11
const F_SHIELD = 1 << 12
const F_IFRAMES = 1 << 13
const F_COOLDOWNS = 1 << 14

export type CombatWireTargetTuple = [
  hp: number,
  maxHp: number,
  respawnMs: number,
  warningMs: number,
  exposedMs: number,
]

export type CombatWireTargetPatch = number[]
export type CombatWireFighterFull = [id: string, ...fields: number[]]
export type CombatWireFighterAdded = [insertIndex: number, id: string, ...fields: number[]]
export type CombatWireFighterDelta = number[]
export type CombatWireEventTuple = (number | string)[]

export type CombatWireFull =
  | [typeof COMBAT_WIRE_FULL, number, CombatWireTargetTuple, CombatWireFighterFull[]]
  | [typeof COMBAT_WIRE_FULL, number, CombatWireTargetTuple, CombatWireFighterFull[], CombatWireEventTuple[]]

export type CombatWireDelta = [
  typeof COMBAT_WIRE_DELTA,
  number,
  ...(0 | CombatWireTargetPatch | number[] | CombatWireFighterAdded[] | CombatWireFighterDelta[] | CombatWireEventTuple[])[],
]

export type CombatWirePacket = CombatWireFull | CombatWireDelta

interface ShadowTarget {
  hp: number
  maxHp: number
  respawnMs: number
  warningMs: number
  exposedMs: number
}

interface ShadowFighter {
  id: string
  ack: number
  weaponIdx: number
  actionIdx: number
  qProgress: number
  durationMs: number
  qDraw: number
  flags: number
  qYaw: number
  qPitch: number
  hp: number
  maxHp: number
  charge: number
  shieldMs: number
  iFramesUntilTick: number
  cooldownsMs: number[]
  elapsedMs: number
}

interface ShadowState {
  tick: number
  target: ShadowTarget
  fighters: ShadowFighter[]
}

function clamp(v: number, lo: number, hi: number): number {
  return v < lo ? lo : v > hi ? hi : v
}

function qUnit(v: number): number {
  if (!Number.isFinite(v)) return 0
  return Math.round(clamp(v, 0, 1) * UNIT_SCALE)
}

function qYawAngle(v: number): number {
  const n = Math.round(wrapCombatAngle(v) * ANGLE_SCALE)
  return n === 0 ? 0 : n
}

function qPitchAngle(v: number): number {
  if (!Number.isFinite(v)) return 0
  const n = Math.round(clamp(v, -HALF_PI, HALF_PI) * ANGLE_SCALE)
  return n === 0 ? 0 : n
}

function qPoint(v: number): number {
  if (!Number.isFinite(v)) return 0
  const n = Math.round(v * POINT_SCALE)
  return n === 0 ? 0 : n
}

function isInt(v: unknown): v is number {
  return typeof v === 'number' && Number.isSafeInteger(v)
}

function isFiniteNum(v: unknown): v is number {
  return typeof v === 'number' && Number.isFinite(v)
}

function fighterFlags(aiming: boolean, equipped: boolean): number {
  return (aiming ? 1 : 0) | (equipped ? 2 : 0)
}

function isPoseActive(actionIdx: number, flags: number): boolean {
  return flags !== 0 || actionIdx !== ACTION_IDLE
}

function deriveElapsedMs(actionIdx: number, qProgress: number, durationMs: number): number {
  if (actionIdx === ACTION_IDLE) return 0
  if (actionIdx === ACTION_GUARD) {
    return Math.round((qProgress / UNIT_SCALE) * GUARD_RAISE_MS)
  }
  if (durationMs > 0) {
    return Math.round((qProgress / UNIT_SCALE) * durationMs)
  }
  return 0
}

function toShadowTarget(t: TargetState): ShadowTarget {
  return {
    hp: t.hp,
    maxHp: t.maxHp,
    respawnMs: t.respawnMs,
    warningMs: t.warningMs,
    exposedMs: t.exposedMs,
  }
}

function toShadowFighter(f: CombatFighter): ShadowFighter {
  const weaponIdx = WEAPON_TO_IDX.get(f.weapon) ?? WEAPON_SPEAR
  const actionIdx = ACTION_TO_IDX.get(f.action) ?? ACTION_IDLE
  const progress = qUnit(f.progress)
  const draw = qUnit(f.draw)
  return {
    id: f.id,
    ack: f.ack,
    weaponIdx,
    actionIdx,
    qProgress: progress,
    durationMs: f.durationMs,
    qDraw: draw,
    flags: fighterFlags(f.aiming, f.equipped),
    qYaw: qYawAngle(f.yaw),
    qPitch: qPitchAngle(f.pitch),
    hp: f.hp,
    maxHp: f.maxHp,
    charge: f.charge,
    shieldMs: f.shieldMs,
    iFramesUntilTick: f.iFramesUntilTick,
    cooldownsMs: f.cooldownsMs.slice(),
    elapsedMs: deriveElapsedMs(actionIdx, progress, f.durationMs),
  }
}

function cloneShadow(s: ShadowState): ShadowState {
  return {
    tick: s.tick,
    target: { ...s.target },
    fighters: s.fighters.map((f) => ({
      ...f,
      cooldownsMs: f.cooldownsMs.slice(),
    })),
  }
}

/**
 * Deterministically advances linear timers and action progress from shadow.tick to nextTick.
 * Executed identically by both encoder and decoder so predictable tickdowns cost 0 bytes
 * while any deviation is corrected authoritatively in the delta bitmask.
 */
function advanceShadow(shadow: ShadowState, nextTick: number): void {
  const dtTicks = nextTick - shadow.tick
  if (dtTicks <= 0) return
  const dtMs = dtTicks * COMBAT_TICK_MS
  shadow.tick = nextTick

  const t = shadow.target
  if (t.exposedMs > 0) t.exposedMs = Math.max(0, t.exposedMs - dtMs)
  if (t.respawnMs > 0) t.respawnMs = Math.max(0, t.respawnMs - dtMs)
  if (t.warningMs > 0) t.warningMs = Math.max(0, t.warningMs - dtMs)

  for (let i = 0; i < shadow.fighters.length; i++) {
    const f = shadow.fighters[i]!
    const cds = f.cooldownsMs
    for (let c = 0; c < cds.length; c++) {
      if (cds[c]! > 0) cds[c] = Math.max(0, cds[c]! - dtMs)
    }
    if (f.shieldMs > 0) f.shieldMs = Math.max(0, f.shieldMs - dtMs)
    if (f.iFramesUntilTick > 0 && nextTick > f.iFramesUntilTick) {
      f.iFramesUntilTick = 0
    }

    if (f.actionIdx === ACTION_IDLE) continue

    if (f.actionIdx === ACTION_DRAW && f.durationMs > 0) {
      f.elapsedMs = Math.min(f.durationMs, f.elapsedMs + dtMs)
      f.qDraw = qUnit(f.elapsedMs / f.durationMs)
      f.qProgress = f.qDraw
    } else if (f.actionIdx === ACTION_GUARD) {
      f.elapsedMs = Math.min(GUARD_RAISE_MS, f.elapsedMs + dtMs)
      f.qProgress = qUnit(f.elapsedMs / GUARD_RAISE_MS)
    } else if (f.durationMs > 0) {
      f.elapsedMs += dtMs
      if (f.elapsedMs >= f.durationMs) {
        f.actionIdx = ACTION_IDLE
        f.elapsedMs = 0
        f.durationMs = 0
        f.qProgress = 0
        f.qDraw = 0
        if (f.weaponIdx === WEAPON_SPEAR) {
          f.flags &= ~1
        }
      } else {
        f.qProgress = qUnit(f.elapsedMs / f.durationMs)
      }
    }
  }
}

function encodeTargetTuple(t: ShadowTarget): CombatWireTargetTuple {
  return [t.hp, t.maxHp, t.respawnMs, t.warningMs, t.exposedMs]
}

function encodeFighterFullTuple(f: ShadowFighter): CombatWireFighterFull {
  const cds = f.cooldownsMs
  const allZero4 =
    cds.length === 4 && cds[0] === 0 && cds[1] === 0 && cds[2] === 0 && cds[3] === 0
  if (allZero4) {
    return [
      f.id,
      f.ack,
      f.weaponIdx,
      f.actionIdx,
      f.qProgress,
      f.durationMs,
      f.qDraw,
      f.flags,
      f.qYaw,
      f.qPitch,
      f.hp,
      f.maxHp,
      f.charge,
      f.shieldMs,
      f.iFramesUntilTick,
    ]
  }
  return [
    f.id,
    f.ack,
    f.weaponIdx,
    f.actionIdx,
    f.qProgress,
    f.durationMs,
    f.qDraw,
    f.flags,
    f.qYaw,
    f.qPitch,
    f.hp,
    f.maxHp,
    f.charge,
    f.shieldMs,
    f.iFramesUntilTick,
    ...cds,
  ]
}

function encodeEntityRef(id: string, idToIndex: ReadonlyMap<string, number>): number | string {
  if (id === '') return ENTITY_EMPTY
  if (id === 'dummy') return ENTITY_DUMMY
  const idx = idToIndex.get(id)
  return idx !== undefined ? idx : id
}

function encodeEvents(
  events: readonly CombatEvent[],
  fighters: readonly ShadowFighter[],
): CombatWireEventTuple[] {
  const idToIndex = new Map<string, number>()
  for (let i = 0; i < fighters.length; i++) {
    idToIndex.set(fighters[i]!.id, i)
  }

  const out: CombatWireEventTuple[] = new Array(events.length)
  for (let i = 0; i < events.length; i++) {
    const e = events[i]!
    const kindIdx = EVENT_KIND_TO_IDX.get(e.kind) ?? 0
    const actionIdx = ACTION_TO_IDX.get(e.action) ?? ACTION_IDLE
    const srcRef = encodeEntityRef(e.source, idToIndex)
    const tgtRef = encodeEntityRef(e.target, idToIndex)
    const fx = qPoint(e.from.x)
    const fy = qPoint(e.from.y)
    const fz = qPoint(e.from.z)
    const tx = qPoint(e.to.x)
    const ty = qPoint(e.to.y)
    const tz = qPoint(e.to.z)
    const crit = e.critical ? 1 : 0
    if (fx === tx && fy === ty && fz === tz && e.flightMs === 0) {
      out[i] = [e.id, kindIdx, srcRef, tgtRef, actionIdx, e.amount, crit, fx, fy, fz]
    } else {
      out[i] = [
        e.id,
        kindIdx,
        srcRef,
        tgtRef,
        actionIdx,
        e.amount,
        crit,
        fx,
        fy,
        fz,
        tx,
        ty,
        tz,
        e.flightMs,
      ]
    }
  }
  return out
}

function reconstructTarget(t: ShadowTarget): TargetState {
  return {
    hp: t.hp,
    maxHp: t.maxHp,
    respawnMs: t.respawnMs,
    warningMs: t.warningMs,
    exposedMs: t.exposedMs,
  }
}

function reconstructFighter(f: ShadowFighter): CombatFighter {
  return {
    id: f.id,
    ack: f.ack,
    weapon: WEAPONS[f.weaponIdx] ?? 'spear',
    action: ACTIONS[f.actionIdx] ?? 'idle',
    progress: f.qProgress / UNIT_SCALE,
    durationMs: f.durationMs,
    draw: f.qDraw / UNIT_SCALE,
    aiming: (f.flags & 1) !== 0,
    equipped: (f.flags & 2) !== 0,
    yaw: f.qYaw / ANGLE_SCALE,
    pitch: f.qPitch / ANGLE_SCALE,
    hp: f.hp,
    maxHp: f.maxHp,
    charge: f.charge,
    shieldMs: f.shieldMs,
    iFramesUntilTick: f.iFramesUntilTick,
    cooldownsMs: f.cooldownsMs.slice(),
  }
}

function decodeTargetTuple(raw: unknown): ShadowTarget | null {
  if (!Array.isArray(raw) || raw.length !== 5) return null
  const [hp, maxHp, respawnMs, warningMs, exposedMs] = raw
  if (!isFiniteNum(hp) || hp < 0) return null
  if (!isFiniteNum(maxHp) || maxHp <= 0) return null
  if (!isFiniteNum(respawnMs) || respawnMs < 0) return null
  if (!isFiniteNum(warningMs)) return null
  if (!isFiniteNum(exposedMs) || exposedMs < 0) return null
  return { hp, maxHp, respawnMs, warningMs, exposedMs }
}

function decodeFighterFullFields(raw: unknown[], offset: number): ShadowFighter | null {
  if (raw.length < offset + 15) return null
  const id = raw[offset]
  const ack = raw[offset + 1]
  const weaponIdx = raw[offset + 2]
  const actionIdx = raw[offset + 3]
  const qProgress = raw[offset + 4]
  const durationMs = raw[offset + 5]
  const qDraw = raw[offset + 6]
  const flags = raw[offset + 7]
  const qYaw = raw[offset + 8]
  const qPitch = raw[offset + 9]
  const hp = raw[offset + 10]
  const maxHp = raw[offset + 11]
  const charge = raw[offset + 12]
  const shieldMs = raw[offset + 13]
  const iFramesUntilTick = raw[offset + 14]

  if (typeof id !== 'string' || id.length === 0) return null
  if (!isInt(ack) || ack < 0) return null
  if (!isInt(weaponIdx) || weaponIdx < 0 || weaponIdx >= WEAPONS.length) return null
  if (!isInt(actionIdx) || actionIdx < 0 || actionIdx >= ACTIONS.length) return null
  if (!isInt(qProgress) || qProgress < 0 || qProgress > UNIT_SCALE) return null
  if (!isFiniteNum(durationMs) || durationMs < 0) return null
  if (!isInt(qDraw) || qDraw < 0 || qDraw > UNIT_SCALE) return null
  if (!isInt(flags) || flags < 0 || flags > 3) return null
  if (!isInt(qYaw) || Math.abs(qYaw) > MAX_Q_YAW) return null
  if (!isInt(qPitch) || Math.abs(qPitch) > MAX_Q_PITCH) return null
  if (!isFiniteNum(hp) || hp < 0) return null
  if (!isFiniteNum(maxHp) || maxHp <= 0) return null
  if (!isFiniteNum(charge) || charge < 0) return null
  if (!isFiniteNum(shieldMs) || shieldMs < 0) return null
  if (!isInt(iFramesUntilTick)) return null

  const cdStart = offset + 15
  const cooldownsMs: number[] =
    raw.length === cdStart ? [0, 0, 0, 0] : new Array(raw.length - cdStart)
  if (raw.length > cdStart) {
    for (let i = cdStart; i < raw.length; i++) {
      const cd = raw[i]
      if (!isFiniteNum(cd) || cd < 0) return null
      cooldownsMs[i - cdStart] = cd
    }
  }

  return {
    id,
    ack,
    weaponIdx,
    actionIdx,
    qProgress,
    durationMs,
    qDraw,
    flags,
    qYaw,
    qPitch,
    hp,
    maxHp,
    charge,
    shieldMs,
    iFramesUntilTick,
    cooldownsMs,
    elapsedMs: deriveElapsedMs(actionIdx, qProgress, durationMs),
  }
}

function decodeEntityRef(ref: unknown, fighters: readonly ShadowFighter[]): string | null {
  if (typeof ref === 'string') return ref
  if (!isInt(ref)) return null
  if (ref === ENTITY_EMPTY) return ''
  if (ref === ENTITY_DUMMY) return 'dummy'
  if (ref >= 0 && ref < fighters.length) return fighters[ref]!.id
  return null
}

function decodeEvents(raw: unknown, fighters: readonly ShadowFighter[]): CombatEvent[] | null {
  if (raw === undefined || raw === 0) return []
  if (!Array.isArray(raw)) return null
  const out: CombatEvent[] = new Array(raw.length)
  for (let i = 0; i < raw.length; i++) {
    const item = raw[i]
    if (!Array.isArray(item) || (item.length !== 10 && item.length !== 14)) return null
    const id = item[0]
    const kindIdx = item[1]
    const source = decodeEntityRef(item[2], fighters)
    const target = decodeEntityRef(item[3], fighters)
    const actionIdx = item[4]
    const amount = item[5]
    const critBit = item[6]
    const fx = item[7]
    const fy = item[8]
    const fz = item[9]

    if (!isInt(id) || id < 0) return null
    if (!isInt(kindIdx) || kindIdx < 0 || kindIdx >= EVENT_KINDS.length) return null
    if (source === null || target === null) return null
    if (!isInt(actionIdx) || actionIdx < 0 || actionIdx >= ACTIONS.length) return null
    if (!isFiniteNum(amount) || amount < 0) return null
    if (critBit !== 0 && critBit !== 1) return null
    if (!isInt(fx) || !isInt(fy) || !isInt(fz)) return null

    const from: CombatPoint = { x: fx / POINT_SCALE, y: fy / POINT_SCALE, z: fz / POINT_SCALE }
    let to: CombatPoint
    let flightMs: number
    if (item.length === 14) {
      const tx = item[10]
      const ty = item[11]
      const tz = item[12]
      const fm = item[13]
      if (!isInt(tx) || !isInt(ty) || !isInt(tz) || !isFiniteNum(fm) || fm < 0) return null
      to = { x: tx / POINT_SCALE, y: ty / POINT_SCALE, z: tz / POINT_SCALE }
      flightMs = fm
    } else {
      to = { x: from.x, y: from.y, z: from.z }
      flightMs = 0
    }

    out[i] = {
      id,
      kind: EVENT_KINDS[kindIdx]!,
      source,
      target,
      action: ACTIONS[actionIdx]!,
      amount,
      critical: critBit === 1,
      from,
      to,
      flightMs,
    }
  }
  return out
}

function buildFullPacket(shadow: ShadowState, events: readonly CombatEvent[]): CombatWireFull {
  const targetTuple = encodeTargetTuple(shadow.target)
  const fighterTuples = shadow.fighters.map(encodeFighterFullTuple)
  if (events.length === 0) {
    return [COMBAT_WIRE_FULL, shadow.tick, targetTuple, fighterTuples]
  }
  return [COMBAT_WIRE_FULL, shadow.tick, targetTuple, fighterTuples, encodeEvents(events, shadow.fighters)]
}

/**
 * Stateful room-side combat wire encoder producing compact full snapshots (for initial
 * ready, reconnect, and reset) and compact bitmask deltas with predictive timer advance
 * for already-synced clients on an ordered reliable channel.
 */
export class CombatWireEncoder {
  private shadow: ShadowState | null = null

  get hasBaseline(): boolean {
    return this.shadow !== null
  }

  reset(): void {
    this.shadow = null
  }

  /** Encodes a complete snapshot and sets it as the encoder's baseline shadow state. */
  encodeFull(frame: CombatFrame): CombatWireFull {
    const next: ShadowState = {
      tick: frame.tick,
      target: toShadowTarget(frame.target),
      fighters: frame.fighters.map(toShadowFighter),
    }
    this.shadow = next
    return buildFullPacket(next, frame.events)
  }

  /**
   * Encodes a complete snapshot without mutating the encoder's delta baseline.
   * When a baseline already exists (e.g. right after encodeDelta on a join/rejoin/reset tick,
   * or on an idle anyNeedsFull tick without broadcastDelta), emits the exact committed
   * encoder shadow state (advanced to frame.tick if needed) so joining/returning clients
   * stay in strict lockstep with established peers (including holstered yaw/pitch).
   */
  encodeFullStateless(frame: CombatFrame): CombatWireFull {
    if (this.shadow && frame.tick >= this.shadow.tick) {
      if (frame.tick === this.shadow.tick) {
        return buildFullPacket(this.shadow, frame.events)
      }
      const advanced = cloneShadow(this.shadow)
      advanceShadow(advanced, frame.tick)
      return buildFullPacket(advanced, frame.events)
    }
    const temp: ShadowState = {
      tick: frame.tick,
      target: toShadowTarget(frame.target),
      fighters: frame.fighters.map(toShadowFighter),
    }
    return buildFullPacket(temp, frame.events)
  }

  /**
   * Encodes a compact delta against the previous baseline (after deterministic timer advance)
   * and commits the updated baseline. Falls back to a full snapshot if no baseline exists.
   */
  encodeDelta(frame: CombatFrame): CombatWirePacket {
    if (!this.shadow || frame.tick <= this.shadow.tick) {
      return this.encodeFull(frame)
    }

    const pred = cloneShadow(this.shadow)
    advanceShadow(pred, frame.tick)

    // 1. Target delta
    const actualTarget = toShadowTarget(frame.target)
    const targetPatch: number[] = [0]
    let tMask = 0
    if (actualTarget.hp !== pred.target.hp) {
      tMask |= T_HP
      targetPatch.push(actualTarget.hp)
      pred.target.hp = actualTarget.hp
    }
    if (actualTarget.maxHp !== pred.target.maxHp) {
      tMask |= T_MAX_HP
      targetPatch.push(actualTarget.maxHp)
      pred.target.maxHp = actualTarget.maxHp
    }
    if (actualTarget.respawnMs !== pred.target.respawnMs) {
      tMask |= T_RESPAWN
      targetPatch.push(actualTarget.respawnMs)
      pred.target.respawnMs = actualTarget.respawnMs
    }
    if (actualTarget.warningMs !== pred.target.warningMs) {
      tMask |= T_WARNING
      targetPatch.push(actualTarget.warningMs)
      pred.target.warningMs = actualTarget.warningMs
    }
    if (actualTarget.exposedMs !== pred.target.exposedMs) {
      tMask |= T_EXPOSED
      targetPatch.push(actualTarget.exposedMs)
      pred.target.exposedMs = actualTarget.exposedMs
    }
    targetPatch[0] = tMask

    // 2. Membership removals (descending indices for in-place splice)
    const actualIds = new Set<string>()
    for (let i = 0; i < frame.fighters.length; i++) {
      actualIds.add(frame.fighters[i]!.id)
    }
    const removedIndices: number[] = []
    for (let i = pred.fighters.length - 1; i >= 0; i--) {
      if (!actualIds.has(pred.fighters[i]!.id)) {
        removedIndices.push(i)
        pred.fighters.splice(i, 1)
      }
    }

    // Verify surviving fighters preserve relative order; fall back to full if reordered.
    const survivingIdxById = new Map<string, number>()
    for (let i = 0; i < pred.fighters.length; i++) {
      survivingIdxById.set(pred.fighters[i]!.id, i)
    }
    let lastSurvivingIdx = -1
    for (let i = 0; i < frame.fighters.length; i++) {
      const idx = survivingIdxById.get(frame.fighters[i]!.id)
      if (idx !== undefined) {
        if (idx < lastSurvivingIdx) {
          return this.encodeFull(frame)
        }
        lastSurvivingIdx = idx
      }
    }

    // 3. Diff surviving fighters & collect added fighters
    const changedFighters: CombatWireFighterDelta[] = []
    const addedEntries: { insertIdx: number; shadow: ShadowFighter; wire: CombatWireFighterAdded }[] = []

    for (let finalIdx = 0; finalIdx < frame.fighters.length; finalIdx++) {
      const actual = toShadowFighter(frame.fighters[finalIdx]!)
      const survivingIdx = survivingIdxById.get(actual.id)
      if (survivingIdx === undefined) {
        const full = encodeFighterFullTuple(actual)
        addedEntries.push({
          insertIdx: finalIdx,
          shadow: actual,
          wire: [finalIdx, ...full],
        })
        continue
      }

      const prev = pred.fighters[survivingIdx]!
      let mask = 0
      const vals: number[] = []

      if (actual.ack !== prev.ack) {
        mask |= F_ACK
        vals.push(actual.ack)
        prev.ack = actual.ack
      }
      if (actual.weaponIdx !== prev.weaponIdx) {
        mask |= F_WEAPON
        vals.push(actual.weaponIdx)
        prev.weaponIdx = actual.weaponIdx
      }
      const actionChanged = actual.actionIdx !== prev.actionIdx
      if (actionChanged) {
        mask |= F_ACTION
        vals.push(actual.actionIdx)
        prev.actionIdx = actual.actionIdx
      }
      const progressChanged = actual.qProgress !== prev.qProgress
      if (progressChanged) {
        mask |= F_PROGRESS
        vals.push(actual.qProgress)
        prev.qProgress = actual.qProgress
      }
      const durationChanged = actual.durationMs !== prev.durationMs
      if (durationChanged) {
        mask |= F_DURATION
        vals.push(actual.durationMs)
        prev.durationMs = actual.durationMs
      }
      if (actual.qDraw !== prev.qDraw) {
        mask |= F_DRAW
        vals.push(actual.qDraw)
        prev.qDraw = actual.qDraw
      }
      if (actual.flags !== prev.flags) {
        mask |= F_FLAGS
        vals.push(actual.flags)
        prev.flags = actual.flags
      }

      const syncAngles =
        isPoseActive(actual.actionIdx, actual.flags) ||
        isPoseActive(prev.actionIdx, prev.flags) ||
        (mask & F_ACK) !== 0
      if (syncAngles && actual.qYaw !== prev.qYaw) {
        mask |= F_YAW
        vals.push(actual.qYaw)
        prev.qYaw = actual.qYaw
      }
      if (syncAngles && actual.qPitch !== prev.qPitch) {
        mask |= F_PITCH
        vals.push(actual.qPitch)
        prev.qPitch = actual.qPitch
      }

      if (actual.hp !== prev.hp) {
        mask |= F_HP
        vals.push(actual.hp)
        prev.hp = actual.hp
      }
      if (actual.maxHp !== prev.maxHp) {
        mask |= F_MAX_HP
        vals.push(actual.maxHp)
        prev.maxHp = actual.maxHp
      }
      if (actual.charge !== prev.charge) {
        mask |= F_CHARGE
        vals.push(actual.charge)
        prev.charge = actual.charge
      }
      if (actual.shieldMs !== prev.shieldMs) {
        mask |= F_SHIELD
        vals.push(actual.shieldMs)
        prev.shieldMs = actual.shieldMs
      }
      if (actual.iFramesUntilTick !== prev.iFramesUntilTick) {
        mask |= F_IFRAMES
        vals.push(actual.iFramesUntilTick)
        prev.iFramesUntilTick = actual.iFramesUntilTick
      }

      // Cooldown diff (4-slot bitmask)
      if (actual.cooldownsMs.length === 4 && prev.cooldownsMs.length === 4) {
        let cdMask = 0
        for (let c = 0; c < 4; c++) {
          if (actual.cooldownsMs[c] !== prev.cooldownsMs[c]) {
            cdMask |= 1 << c
          }
        }
        if (cdMask !== 0) {
          mask |= F_COOLDOWNS
          vals.push(cdMask)
          for (let c = 0; c < 4; c++) {
            if ((cdMask & (1 << c)) !== 0) {
              vals.push(actual.cooldownsMs[c]!)
              prev.cooldownsMs[c] = actual.cooldownsMs[c]!
            }
          }
        }
      } else {
        // Rare non-4-slot fallback: encode as full snapshot
        return this.encodeFull(frame)
      }

      if (actionChanged || progressChanged || durationChanged) {
        prev.elapsedMs = deriveElapsedMs(prev.actionIdx, prev.qProgress, prev.durationMs)
      }

      if (mask !== 0) {
        changedFighters.push([survivingIdx, mask, ...vals])
      }
    }

    // 4. Re-insert added fighters at their exact final indices
    for (let i = 0; i < addedEntries.length; i++) {
      const entry = addedEntries[i]!
      pred.fighters.splice(entry.insertIdx, 0, entry.shadow)
    }

    // Commit updated shadow
    this.shadow = pred

    // 5. Encode events referencing final fighter indices
    const eventTuples = frame.events.length > 0 ? encodeEvents(frame.events, pred.fighters) : null

    const packet: CombatWireDelta = [COMBAT_WIRE_DELTA, frame.tick]
    const slots: (
      | 0
      | CombatWireTargetPatch
      | number[]
      | CombatWireFighterAdded[]
      | CombatWireFighterDelta[]
      | CombatWireEventTuple[]
    )[] = [
      tMask !== 0 ? targetPatch : 0,
      removedIndices.length > 0 ? removedIndices : 0,
      addedEntries.length > 0 ? addedEntries.map((e) => e.wire) : 0,
      changedFighters.length > 0 ? changedFighters : 0,
      eventTuples ?? 0,
    ]

    let lastNonZero = slots.length - 1
    while (lastNonZero >= 0 && slots[lastNonZero] === 0) {
      lastNonZero -= 1
    }
    for (let i = 0; i <= lastNonZero; i++) {
      packet.push(slots[i]!)
    }

    return packet
  }
}

/**
 * Client-side combat wire decoder reconstructing canonical CombatFrame objects from
 * compact full snapshots and predictive deltas. Atomic on malformed packets.
 */
export class CombatWireDecoder {
  private shadow: ShadowState | null = null

  reset(): void {
    this.shadow = null
  }

  /** Seeds shadow state from an already-validated plain CombatFrame (test compatibility). */
  seed(frame: CombatFrame): void {
    this.shadow = {
      tick: frame.tick,
      target: toShadowTarget(frame.target),
      fighters: frame.fighters.map(toShadowFighter),
    }
  }

  decode(raw: unknown): CombatFrame | null {
    if (!Array.isArray(raw) || raw.length < 2) return null
    const kind = raw[0]
    const tick = raw[1]
    if (!isInt(tick) || tick < 0) return null

    if (kind === COMBAT_WIRE_FULL) {
      return this.decodeFull(raw, tick)
    }
    if (kind === COMBAT_WIRE_DELTA) {
      return this.decodeDelta(raw, tick)
    }
    return null
  }

  private decodeFull(raw: unknown[], tick: number): CombatFrame | null {
    if (raw.length !== 4 && raw.length !== 5) return null
    const target = decodeTargetTuple(raw[2])
    if (!target) return null
    const rawFighters = raw[3]
    if (!Array.isArray(rawFighters)) return null

    const fighters: ShadowFighter[] = new Array(rawFighters.length)
    for (let i = 0; i < rawFighters.length; i++) {
      const entry = rawFighters[i]
      if (!Array.isArray(entry)) return null
      const fighter = decodeFighterFullFields(entry, 0)
      if (!fighter) return null
      fighters[i] = fighter
    }

    const events = decodeEvents(raw[4], fighters)
    if (!events) return null

    this.shadow = { tick, target, fighters }
    return {
      tick,
      fighters: fighters.map(reconstructFighter),
      target: reconstructTarget(target),
      events,
    }
  }

  private decodeDelta(raw: unknown[], tick: number): CombatFrame | null {
    if (!this.shadow || tick <= this.shadow.tick) return null
    if (raw.length > 7) return null

    const next = cloneShadow(this.shadow)
    advanceShadow(next, tick)

    // 1. Target patch
    const rawTargetPatch = raw[2]
    if (rawTargetPatch !== undefined && rawTargetPatch !== 0) {
      if (!Array.isArray(rawTargetPatch) || rawTargetPatch.length < 1) return null
      const tMask = rawTargetPatch[0]
      if (!isInt(tMask) || tMask < 0 || tMask > 31) return null
      let cursor = 1
      if ((tMask & T_HP) !== 0) {
        const v = rawTargetPatch[cursor++]
        if (!isFiniteNum(v) || v < 0) return null
        next.target.hp = v
      }
      if ((tMask & T_MAX_HP) !== 0) {
        const v = rawTargetPatch[cursor++]
        if (!isFiniteNum(v) || v <= 0) return null
        next.target.maxHp = v
      }
      if ((tMask & T_RESPAWN) !== 0) {
        const v = rawTargetPatch[cursor++]
        if (!isFiniteNum(v) || v < 0) return null
        next.target.respawnMs = v
      }
      if ((tMask & T_WARNING) !== 0) {
        const v = rawTargetPatch[cursor++]
        if (!isFiniteNum(v)) return null
        next.target.warningMs = v
      }
      if ((tMask & T_EXPOSED) !== 0) {
        const v = rawTargetPatch[cursor++]
        if (!isFiniteNum(v) || v < 0) return null
        next.target.exposedMs = v
      }
      if (cursor !== rawTargetPatch.length) return null
    }

    // 2. Removed fighter indices (descending order)
    const rawRemoved = raw[3]
    if (rawRemoved !== undefined && rawRemoved !== 0) {
      if (!Array.isArray(rawRemoved)) return null
      let prevIdx = Infinity
      for (let i = 0; i < rawRemoved.length; i++) {
        const idx = rawRemoved[i]
        if (!isInt(idx) || idx < 0 || idx >= next.fighters.length || idx >= prevIdx) return null
        prevIdx = idx
        next.fighters.splice(idx, 1)
      }
    }

    // 3. Changed surviving fighters
    const rawChanged = raw[5]
    if (rawChanged !== undefined && rawChanged !== 0) {
      if (!Array.isArray(rawChanged)) return null
      for (let i = 0; i < rawChanged.length; i++) {
        const entry = rawChanged[i]
        if (!Array.isArray(entry) || entry.length < 2) return null
        const idx = entry[0]
        const mask = entry[1]
        if (!isInt(idx) || idx < 0 || idx >= next.fighters.length) return null
        if (!isInt(mask) || mask <= 0 || mask > (F_COOLDOWNS << 1) - 1) return null
        const f = next.fighters[idx]!
        let cursor = 2

        if ((mask & F_ACK) !== 0) {
          const v = entry[cursor++]
          if (!isInt(v) || v < 0) return null
          f.ack = v
        }
        if ((mask & F_WEAPON) !== 0) {
          const v = entry[cursor++]
          if (!isInt(v) || v < 0 || v >= WEAPONS.length) return null
          f.weaponIdx = v
        }
        if ((mask & F_ACTION) !== 0) {
          const v = entry[cursor++]
          if (!isInt(v) || v < 0 || v >= ACTIONS.length) return null
          f.actionIdx = v
        }
        if ((mask & F_PROGRESS) !== 0) {
          const v = entry[cursor++]
          if (!isInt(v) || v < 0 || v > UNIT_SCALE) return null
          f.qProgress = v
        }
        if ((mask & F_DURATION) !== 0) {
          const v = entry[cursor++]
          if (!isFiniteNum(v) || v < 0) return null
          f.durationMs = v
        }
        if ((mask & F_DRAW) !== 0) {
          const v = entry[cursor++]
          if (!isInt(v) || v < 0 || v > UNIT_SCALE) return null
          f.qDraw = v
        }
        if ((mask & F_FLAGS) !== 0) {
          const v = entry[cursor++]
          if (!isInt(v) || v < 0 || v > 3) return null
          f.flags = v
        }
        if ((mask & F_YAW) !== 0) {
          const v = entry[cursor++]
          if (!isInt(v) || Math.abs(v) > MAX_Q_YAW) return null
          f.qYaw = v
        }
        if ((mask & F_PITCH) !== 0) {
          const v = entry[cursor++]
          if (!isInt(v) || Math.abs(v) > MAX_Q_PITCH) return null
          f.qPitch = v
        }
        if ((mask & F_HP) !== 0) {
          const v = entry[cursor++]
          if (!isFiniteNum(v) || v < 0) return null
          f.hp = v
        }
        if ((mask & F_MAX_HP) !== 0) {
          const v = entry[cursor++]
          if (!isFiniteNum(v) || v <= 0) return null
          f.maxHp = v
        }
        if ((mask & F_CHARGE) !== 0) {
          const v = entry[cursor++]
          if (!isFiniteNum(v) || v < 0) return null
          f.charge = v
        }
        if ((mask & F_SHIELD) !== 0) {
          const v = entry[cursor++]
          if (!isFiniteNum(v) || v < 0) return null
          f.shieldMs = v
        }
        if ((mask & F_IFRAMES) !== 0) {
          const v = entry[cursor++]
          if (!isInt(v)) return null
          f.iFramesUntilTick = v
        }
        if ((mask & F_COOLDOWNS) !== 0) {
          const cdMask = entry[cursor++]
          if (!isInt(cdMask) || cdMask <= 0 || cdMask > 15 || f.cooldownsMs.length !== 4) {
            return null
          }
          for (let c = 0; c < 4; c++) {
            if ((cdMask & (1 << c)) !== 0) {
              const v = entry[cursor++]
              if (!isFiniteNum(v) || v < 0) return null
              f.cooldownsMs[c] = v
            }
          }
        }
        if (cursor !== entry.length) return null

        if ((mask & (F_ACTION | F_PROGRESS | F_DURATION)) !== 0) {
          f.elapsedMs = deriveElapsedMs(f.actionIdx, f.qProgress, f.durationMs)
        }
      }
    }

    // 4. Added fighters inserted at exact indices
    const rawAdded = raw[4]
    if (rawAdded !== undefined && rawAdded !== 0) {
      if (!Array.isArray(rawAdded)) return null
      for (let i = 0; i < rawAdded.length; i++) {
        const entry = rawAdded[i]
        if (!Array.isArray(entry) || entry.length < 16) return null
        const insertIdx = entry[0]
        if (!isInt(insertIdx) || insertIdx < 0 || insertIdx > next.fighters.length) return null
        const fighter = decodeFighterFullFields(entry, 1)
        if (!fighter) return null
        next.fighters.splice(insertIdx, 0, fighter)
      }
    }

    // 5. Decode events against final fighters array
    const events = decodeEvents(raw[6], next.fighters)
    if (!events) return null

    this.shadow = next
    return {
      tick,
      fighters: next.fighters.map(reconstructFighter),
      target: reconstructTarget(next.target),
      events,
    }
  }
}
