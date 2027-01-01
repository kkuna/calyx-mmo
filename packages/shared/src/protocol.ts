import type { MoveInput, MovementCheckpoint, MovementState } from './movement'

export type InputFrame = MoveInput & { seq: number }

export type OutfitBits = {
  crown: boolean
  guards: boolean
}

export type Peer = MovementState & OutfitBits & {
  id: string
  name: string
  online: boolean
}

export type SelfSync = {
  id: string
  tick: number
  epoch: number
  ack: number
  state: MovementCheckpoint
  outfit: OutfitBits
}

export type ChatChannel = 'say' | 'party'

export type ChatLine = {
  id: number
  from: string
  name: string
  channel: ChatChannel
  text: string
}

export type Phase = 'connecting' | 'online' | 'reconnecting' | 'disconnected'

export type Member = {
  id: string
  name: string
  online: boolean
}

export type SessionView = {
  phase: Phase
  selfId: string
  members: Member[]
  party: string
  notice: string
}

export const WORLD_HZ = 20
export const INPUTS_PER_TICK = 3
export const MAX_GUESTS = 20
export const CHAT_LIMIT = 200
export const WORLD_ROOM = 'world'

export const NAME_LIMIT = 20
const MAX_INPUT_AXIS_MAG = 1.001

// Rejects C0/DEL/C1 controls, Unicode line/paragraph separators, and all Unicode Bidi_Control chars.
const DISALLOWED_TEXT_RE = /[\p{Cc}\p{Zl}\p{Zp}\p{Bidi_Control}]/u
const SPACE_RUN_RE = /[ \p{Zs}]+/gu

export function hasDisallowedText(value: string): boolean {
  return DISALLOWED_TEXT_RE.test(value)
}

function normalizeText(v: unknown, maxLength: number): string {
  if (typeof v !== 'string' || v.length === 0) return ''
  if (hasDisallowedText(v)) return ''
  const normalized = v.replace(SPACE_RUN_RE, ' ').trim()
  if (normalized.length === 0 || normalized.length > maxLength) return ''
  return normalized
}

export function guestName(v: unknown): string {
  return normalizeText(v, NAME_LIMIT)
}

export function partyName(v: unknown): string {
  return normalizeText(v, NAME_LIMIT)
}

export function chatText(v: unknown): string {
  return normalizeText(v, CHAT_LIMIT)
}

export function isInputFrame(v: unknown): v is InputFrame {
  if (typeof v !== 'object' || v === null || Array.isArray(v)) return false
  const f = v as Record<string, unknown>

  if (typeof f.x !== 'number' || !Number.isFinite(f.x)) return false
  if (typeof f.z !== 'number' || !Number.isFinite(f.z)) return false
  if (Math.hypot(f.x, f.z) > MAX_INPUT_AXIS_MAG) return false

  if (typeof f.cameraYaw !== 'number' || !Number.isFinite(f.cameraYaw)) return false

  if (typeof f.sprint !== 'boolean') return false
  if (typeof f.jump !== 'boolean') return false
  if (typeof f.dodge !== 'boolean') return false

  if (typeof f.seq !== 'number' || !Number.isSafeInteger(f.seq) || f.seq <= 0) return false

  return true
}
