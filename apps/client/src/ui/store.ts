import { createContext, useContext } from 'react'
import { useStore } from 'zustand'
import { createStore } from 'zustand/vanilla'
import {
  CHAT_AFTER_CLOSE_MS,
  CHAT_INACTIVE_MS,
  capChatLines,
  parseChatSubmission,
} from './social'
import {
  TOTAL_RELAYS,
  normalizeSettings,
  type ChatChannel,
  type ChatLine,
  type HudActions,
  type HudData,
  type NoticeState,
  type Settings,
} from './types'

export interface ChatSubmitOutcome {
  clearInput: boolean
  keepOpen: boolean
}

interface HudStoreState extends HudData {
  hasPlayed: boolean
  settingsOpen: boolean
  rosterOpen: boolean
  joinOpen: boolean
  chatOpen: boolean
  chatReturnToPlay: boolean
  chatChannel: ChatChannel
  chatFeedback: string
  chatRecent: boolean
  mutedIds: ReadonlySet<string>
  notice: NoticeState | null
  applyUpdate(patch: Partial<HudData>): void
  setSettingsOpen(open: boolean): void
  toggleSettings(): void
  setRosterOpen(open: boolean): void
  toggleRoster(): void
  setJoinOpen(open: boolean): void
  openChat(returnToPlay: boolean): void
  closeChat(restorePlay?: boolean): void
  setChatChannel(channel: ChatChannel): void
  clearChatFeedback(): void
  submitChat(rawInput: string): ChatSubmitOutcome
  toggleMute(peerId: string): void
  retryConnection(): void
  configureSetting(patch: Partial<Settings>): void
  triggerReset(): void
  cleanup(): void
}

function latestVisibleLineId(
  lines: readonly ChatLine[],
  mutedIds: ReadonlySet<string>,
  selfId: string,
): number | null {
  for (let i = lines.length - 1; i >= 0; i--) {
    const line = lines[i]
    if (line.from === selfId || !mutedIds.has(line.from)) {
      return line.id
    }
  }
  return null
}

export function createHudStore(settings: Settings, actions: HudActions) {
  let noticeTimer: ReturnType<typeof setTimeout> | undefined
  let chatFadeTimer: ReturnType<typeof setTimeout> | undefined
  let sequence = 0
  let lastVisibleChatId: number | null = null
  let typingReported = false

  return createStore<HudStoreState>((set, get) => {
    function announce(kind: NoticeState['kind'], duration: number) {
      clearTimeout(noticeTimer)
      const { collected, target } = get()
      set({ notice: { id: ++sequence, kind, collected, target } })
      noticeTimer = setTimeout(() => set({ notice: null }), duration)
    }

    function scheduleChatFade(delayMs: number) {
      clearTimeout(chatFadeTimer)
      chatFadeTimer = setTimeout(() => {
        set({ chatRecent: false })
      }, delayMs)
    }

    function reportTyping(typing: boolean) {
      if (typingReported === typing) return
      typingReported = typing
      if (actions.setTyping) {
        actions.setTyping(typing)
      } else if (typing && get().locked) {
        actions.release()
      }
    }

    return {
      ready: false,
      error: '',
      locked: false,
      stamina: 100,
      yaw: 0,
      targetBearing: 0,
      target: -1,
      distance: 0,
      collected: 0,
      settings: normalizeSettings(settings),
      hasPlayed: false,
      settingsOpen: false,
      rosterOpen: false,
      joinOpen: false,
      chatOpen: false,
      chatReturnToPlay: false,
      chatChannel: 'say',
      chatFeedback: '',
      chatRecent: false,
      mutedIds: new Set<string>(),
      notice: null,
      fitting: null,
      fittingView: 'outfit',
      nearLoom: false,
      session: null,
      chat: [],

      applyUpdate(patch) {
        const prev = get()
        let changed = false
        let key: keyof HudData
        for (key in patch) {
          if (key === 'chat') {
            const incoming = patch.chat
            if (incoming === prev.chat) continue
            if (incoming && incoming.length === 0 && prev.chat.length === 0) continue
            changed = true
            break
          }
          if (patch[key] === prev[key]) continue
          changed = true
          break
        }
        if (!changed) return

        const normalizedPatch: Partial<HudData> = { ...patch }
        if (patch.chat !== undefined) {
          normalizedPatch.chat = capChatLines(patch.chat)
        }

        const nextSession = patch.session !== undefined ? patch.session : prev.session
        const keepOverlay =
          patch.ready !== false && !patch.locked && !patch.error && !patch.fitting

        const nextChatOpen = prev.chatOpen && keepOverlay && nextSession !== null
        const nextRosterOpen = prev.rosterOpen && keepOverlay && nextSession !== null
        const nextJoinOpen = prev.joinOpen && keepOverlay && nextSession === null
        const nextSettingsOpen = prev.settingsOpen && keepOverlay
        const nextChannel: ChatChannel =
          nextSession && nextSession.party ? prev.chatChannel : 'say'

        let nextChatRecent = prev.chatRecent
        if (patch.chat !== undefined && normalizedPatch.chat) {
          const selfId = nextSession?.selfId ?? ''
          const latestId = latestVisibleLineId(normalizedPatch.chat, prev.mutedIds, selfId)
          if (latestId !== null && latestId !== lastVisibleChatId) {
            lastVisibleChatId = latestId
            nextChatRecent = true
            scheduleChatFade(CHAT_INACTIVE_MS)
          } else if (latestId === null) {
            lastVisibleChatId = null
          }
        }
        if (nextSession === null) {
          clearTimeout(chatFadeTimer)
          lastVisibleChatId = null
          nextChatRecent = false
        }

        if (prev.chatOpen && !nextChatOpen) {
          reportTyping(false)
        } else if (prev.joinOpen && !nextJoinOpen) {
          reportTyping(false)
        }

        set({
          ...normalizedPatch,
          hasPlayed: prev.hasPlayed || Boolean(patch.locked),
          settingsOpen: nextSettingsOpen,
          rosterOpen: nextRosterOpen,
          joinOpen: nextJoinOpen,
          chatOpen: nextChatOpen,
          chatReturnToPlay: nextChatOpen ? prev.chatReturnToPlay : false,
          chatChannel: nextChannel,
          chatFeedback: nextSession === null ? '' : prev.chatFeedback,
          chatRecent: nextChatRecent,
        })

        const next = get()
        if (next.collected > prev.collected && next.ready && !next.error) {
          if (next.collected === TOTAL_RELAYS) announce('complete', 4500)
          else announce('relay', 2800)
        }
      },

      setSettingsOpen(open) {
        const state = get()
        if (open) {
          if (state.chatOpen || state.joinOpen) reportTyping(false)
          if (state.locked) actions.release()
          set({
            settingsOpen: true,
            rosterOpen: false,
            joinOpen: false,
            chatOpen: false,
            chatReturnToPlay: false,
          })
        } else {
          set({ settingsOpen: false })
        }
      },

      toggleSettings() {
        get().setSettingsOpen(!get().settingsOpen)
      },

      setRosterOpen(open) {
        const state = get()
        if (open) {
          if (!state.session) return
          if (state.chatOpen || state.joinOpen) reportTyping(false)
          if (state.locked) actions.release()
          set({
            rosterOpen: true,
            settingsOpen: false,
            chatOpen: false,
            chatReturnToPlay: false,
          })
        } else {
          set({ rosterOpen: false })
        }
      },

      toggleRoster() {
        get().setRosterOpen(!get().rosterOpen)
      },

      setJoinOpen(open) {
        const state = get()
        if (open) {
          if (state.session !== null) return
          if (state.locked) actions.release()
          set({
            joinOpen: true,
            settingsOpen: false,
            rosterOpen: false,
            chatOpen: false,
            chatReturnToPlay: false,
          })
          reportTyping(true)
        } else {
          set({ joinOpen: false })
          reportTyping(false)
        }
      },

      openChat(returnToPlay) {
        const state = get()
        if (!state.session || !state.ready || state.error || state.fitting) return
        set({
          chatOpen: true,
          chatReturnToPlay: state.chatOpen ? state.chatReturnToPlay : returnToPlay,
          settingsOpen: false,
          rosterOpen: false,
          joinOpen: false,
          chatRecent: true,
        })
        clearTimeout(chatFadeTimer)
        reportTyping(true)
      },

      closeChat(restorePlay = false) {
        const state = get()
        const shouldRestore = restorePlay && state.chatReturnToPlay
        if (!state.chatOpen && !typingReported) return
        set({
          chatOpen: false,
          chatReturnToPlay: false,
          chatFeedback: '',
        })
        if (state.chat.length > 0) {
          set({ chatRecent: true })
          scheduleChatFade(CHAT_AFTER_CLOSE_MS)
        }
        reportTyping(false)
        if (shouldRestore) {
          actions.play()
        }
      },

      setChatChannel(channel) {
        const state = get()
        if (channel === 'party' && !state.session?.party) {
          set({
            chatChannel: 'say',
            chatFeedback: 'Not in a party. Join with ?party=Name to use /party chat.',
          })
          return
        }
        set({ chatChannel: channel, chatFeedback: '' })
      },

      clearChatFeedback() {
        if (get().chatFeedback) set({ chatFeedback: '' })
      },

      submitChat(rawInput) {
        const state = get()
        const session = state.session
        if (!session) return { clearInput: false, keepOpen: false }

        const parsed = parseChatSubmission(rawInput, state.chatChannel, session.party)
        if (parsed.kind === 'empty') {
          get().closeChat(true)
          return { clearInput: true, keepOpen: false }
        }
        if (parsed.kind === 'switch') {
          set({ chatChannel: parsed.channel, chatFeedback: '' })
          return { clearInput: true, keepOpen: true }
        }
        if (parsed.kind === 'error') {
          set({ chatFeedback: parsed.message })
          return { clearInput: false, keepOpen: true }
        }

        if (session.phase !== 'online') {
          const message =
            session.phase === 'disconnected'
              ? 'Disconnected. Reconnect before sending messages.'
              : 'Connecting to the clearing. Try again in a moment.'
          set({ chatFeedback: message })
          return { clearInput: false, keepOpen: true }
        }

        set({ chatChannel: parsed.channel, chatFeedback: '' })
        actions.sendChat?.(parsed.channel, parsed.text)
        get().closeChat(true)
        return { clearInput: true, keepOpen: false }
      },

      toggleMute(peerId) {
        const state = get()
        if (!peerId || peerId === state.session?.selfId) return
        const nextMuted = new Set(state.mutedIds)
        if (nextMuted.has(peerId)) {
          nextMuted.delete(peerId)
        } else {
          nextMuted.add(peerId)
        }
        set({ mutedIds: nextMuted })
      },

      retryConnection() {
        actions.retryConnection?.()
      },

      configureSetting(patch) {
        const updated = normalizeSettings(patch, get().settings)
        set({ settings: updated })
        actions.configure(updated)
      },

      triggerReset() {
        set({ settingsOpen: false, rosterOpen: false })
        actions.reset()
        announce('reset', 2400)
      },

      cleanup() {
        clearTimeout(noticeTimer)
        clearTimeout(chatFadeTimer)
        if (typingReported) {
          typingReported = false
          actions.setTyping?.(false)
        }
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

export function useHudStoreApi() {
  return useRuntime().store
}
