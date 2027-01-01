import './base.css'
import { mountHud } from './ui'
import { normalizeSettings } from './ui/types'
import type { Game } from './engine/game'
import { SceneLoadError } from './engine/sceneLoadError'

const storageKey = 'calyx.preferences.v1'
function loadPreferences() {
  try {
    return normalizeSettings(JSON.parse(localStorage.getItem(storageKey) ?? '{}'))
  } catch {
    return normalizeSettings()
  }
}

const canvas = document.querySelector<HTMLCanvasElement>('#game')!
const settings = loadPreferences()
let game: Game | undefined
let disposed = false
let pendingTyping = false
const hud = mountHud(document.querySelector<HTMLElement>('#hud')!, {
  play: () => game?.play(),
  release: () => game?.release(),
  reset: () => game?.reset(),
  fit: (crown, guards) => game?.fit(crown, guards),
  turn: direction => game?.turn(direction),
  inspect: view => game?.inspect(view),
  closeFitting: keep => game?.closeFitting(keep),
  sendChat: (channel, text) => game?.sendChat(channel, text),
  retryConnection: () => game?.retryConnection(),
  setTyping(typing) {
    pendingTyping = typing
    game?.setTyping(typing)
  },
  configure(patch) {
    const previousQuality = settings.quality
    Object.assign(settings, normalizeSettings(patch, settings))
    game?.configure(previousQuality !== settings.quality)
    try {
      localStorage.setItem(storageKey, JSON.stringify(settings))
    } catch {
      // A private browsing session can still change settings for the current run.
    }
  },
}, settings)

function fail(reason: unknown) {
  if (disposed) return
  console.error('Calyx could not run the scene.', reason)
  game?.dispose()
  game = undefined
  pendingTyping = false
  hud.update({
    ready: false, locked: false, fitting: null, session: null, chat: [],
    error: reason instanceof SceneLoadError ? reason.message :
      'The clearing could not load. Check that hardware acceleration and WebGL 2 are available, then reload.',
  })
}

async function start() {
  // Paint the light HUD while Three and Rapier load in their own cached chunks.
  const { createGame } = await import('./engine/game')
  if (disposed) return
  const created = await createGame(canvas, settings, hud, fail)
  if (disposed) {
    created.dispose()
    return
  }
  game = created
  if (pendingTyping) game.setTyping(true)
}

function dispose() {
  if (disposed) return
  disposed = true
  game?.dispose()
  game = undefined
  hud.dispose()
}

window.addEventListener('pagehide', event => {
  if (!event.persisted) dispose()
})
if (import.meta.hot) import.meta.hot.dispose(dispose)
void start().catch(fail)
