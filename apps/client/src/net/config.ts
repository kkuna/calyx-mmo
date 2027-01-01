import { guestName, partyName } from '@calyx/shared'

export const DEFAULT_WORLD_URL = 'ws://127.0.0.1:2567'
export const MAX_SIMULATED_LAG_MS = 2000

export interface GuestConfig {
  readonly name: string
  readonly party: string
  readonly url: string
  readonly lagMs: number
}

export interface ConfigEnv {
  readonly url?: unknown
  readonly allowLag?: boolean
}

function defaultSearch(): string {
  if (typeof window === 'undefined' || !window.location) return ''
  return typeof window.location.search === 'string' ? window.location.search : ''
}

function defaultWorldUrl(): string {
  const raw = typeof import.meta.env !== 'undefined' ? import.meta.env.VITE_WORLD_URL : undefined
  if (typeof raw === 'string' && raw.trim().length > 0) return raw.trim()
  return DEFAULT_WORLD_URL
}

function defaultAllowLag(): boolean {
  if (typeof import.meta.env === 'undefined') return false
  return Boolean(import.meta.env.DEV || import.meta.env.MODE === 'test')
}

export function resolveWorldUrl(raw?: unknown): string {
  if (typeof raw === 'string' && raw.trim().length > 0) return raw.trim()
  return DEFAULT_WORLD_URL
}

export function parseLagMs(raw: string | null, allowLag: boolean): number {
  if (!allowLag || raw === null || raw.trim() === '') return 0
  const parsed = Number(raw)
  if (!Number.isFinite(parsed) || parsed <= 0) return 0
  return Math.min(MAX_SIMULATED_LAG_MS, Math.round(parsed))
}

/**
 * Parses guest connection parameters from the URL query string.
 * Returns null when `?guest=` is absent or invalid (offline solo mode).
 */
export function parseGuestConfig(search?: string, env?: ConfigEnv): GuestConfig | null {
  const rawSearch = search ?? defaultSearch()
  if (!rawSearch) return null
  const params = new URLSearchParams(rawSearch.startsWith('?') ? rawSearch.slice(1) : rawSearch)
  const name = guestName(params.get('guest'))
  if (!name) return null

  const party = partyName(params.get('party'))
  const url = env && 'url' in env ? resolveWorldUrl(env.url) : defaultWorldUrl()
  const allowLag = env && typeof env.allowLag === 'boolean' ? env.allowLag : defaultAllowLag()
  const lagMs = parseLagMs(params.get('lag'), allowLag)

  return { name, party, url, lagMs }
}
