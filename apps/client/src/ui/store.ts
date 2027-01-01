import { createContext, useContext } from 'react'
import { useStore } from 'zustand'
import { createStore } from 'zustand/vanilla'
import {
  TOTAL_RELAYS, normalizeSettings,
  type HudActions, type HudData, type NoticeState, type Settings,
} from './types'

interface HudStoreState extends HudData {
  hasPlayed: boolean
  settingsOpen: boolean
  notice: NoticeState | null
  applyUpdate(patch: Partial<HudData>): void
  setSettingsOpen(open: boolean): void
  toggleSettings(): void
  configureSetting(patch: Partial<Settings>): void
  triggerReset(): void
  cleanup(): void
}

export function createHudStore(settings: Settings, actions: HudActions) {
  let timer: ReturnType<typeof setTimeout> | undefined
  let sequence = 0

  return createStore<HudStoreState>((set, get) => {
    function announce(kind: NoticeState['kind'], duration: number) {
      clearTimeout(timer)
      const { collected, target } = get()
      set({ notice: { id: ++sequence, kind, collected, target } })
      timer = setTimeout(() => set({ notice: null }), duration)
    }

    return {
      ready: false, error: '', locked: false, stamina: 100, yaw: 0,
      targetBearing: 0, target: -1, distance: 0, collected: 0, settings: normalizeSettings(settings),
      hasPlayed: false, settingsOpen: false, notice: null,
      fitting: null, fittingView: 'outfit', nearLoom: false,

      applyUpdate(patch) {
        const prev = get()
        // A stationary player usually has no visible changes at all.
        let key: keyof HudData
        for (key in patch) {
          if (patch[key] === prev[key]) continue
          set({
            ...patch,
            hasPlayed: prev.hasPlayed || Boolean(patch.locked),
            settingsOpen: prev.settingsOpen && patch.ready !== false && !patch.locked && !patch.error,
          })
          break
        }
        const next = get()
        if (next.collected > prev.collected && next.ready && !next.error) {
          if (next.collected === TOTAL_RELAYS) announce('complete', 4500)
          else announce('relay', 2800)
        }
      },
      setSettingsOpen(open) {
        if (open && get().locked) actions.release()
        set({ settingsOpen: open })
      },
      toggleSettings() {
        get().setSettingsOpen(!get().settingsOpen)
      },
      configureSetting(patch) {
        const updated = normalizeSettings(patch, get().settings)
        set({ settings: updated })
        actions.configure(updated)
      },
      triggerReset() {
        set({ settingsOpen: false })
        actions.reset()
        announce('reset', 2400)
      },
      cleanup() {
        clearTimeout(timer)
      },
    }
  })
}

export const HudRuntimeContext = createContext<{
  store: ReturnType<typeof createHudStore>
  actions: HudActions
} | null>(null)

function useRuntime() {
  const value = useContext(HudRuntimeContext)
  if (!value) throw new Error('HUD components must be mounted inside HudRuntimeContext')
  return value
}

export function useHudStore<T>(selector: (state: HudStoreState) => T) {
  return useStore(useRuntime().store, selector)
}

export function useHudActions() {
  return useRuntime().actions
}
