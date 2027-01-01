import { Controls } from './controls'
import type { Settings } from '../ui/types'

function isTypingTarget(target: EventTarget | null): boolean {
  if (!target || typeof target !== 'object') return false
  const element = target as {
    tagName?: unknown
    isContentEditable?: unknown
    getAttribute?: (name: string) => string | null
  }
  if (element.isContentEditable === true) return true
  const tag = typeof element.tagName === 'string' ? element.tagName.toUpperCase() : ''
  if (tag === 'INPUT' || tag === 'TEXTAREA' || tag === 'SELECT' || tag === 'IFRAME') return true
  const editable = typeof element.getAttribute === 'function' ? element.getAttribute('contenteditable') : null
  return editable === '' || editable === 'true' || editable === 'plaintext-only'
}

/** The cursor is free until an explicit player gesture. A restricted embed can still
 * use click-and-drag or the arrow keys when the browser denies pointer lock. */
export function bindInput(
  canvas: HTMLCanvasElement,
  controls: Controls,
  settings: Settings,
  onPlay: (active: boolean) => void,
  onFitting: () => void,
  isOnline: () => boolean = () => false,
) {
  const listeners = new AbortController()
  const { signal } = listeners
  let active = false
  let enabled = true
  let pending = false
  let dragging = false
  let dragged = false
  let downX = 0, downY = 0

  const hint = document.createElement('div')
  hint.className = 'drag-hint'
  hint.setAttribute('role', 'status')
  hint.textContent = 'Drag or use the arrow keys to look. Click to retry mouse capture.'
  hint.hidden = true
  canvas.after(hint)

  function release() {
    pending = false
    dragging = false
    dragged = false
    canvas.removeAttribute('data-hide-hud')
    controls.clear()
    if (document.pointerLockElement === canvas) document.exitPointerLock()
    if (!active) return
    active = false
    hint.hidden = true
    canvas.removeAttribute('data-active')
    onPlay(false)
  }

  function dragMode() {
    if (!pending) return
    pending = false
    canvas.removeAttribute('data-active')
    hint.hidden = false
  }

  function play() {
    if (!enabled || pending || (active && hint.hidden) || signal.aborted || document.hidden) return
    pending = true
    hint.hidden = true
    canvas.focus({ preventScroll: true })
    canvas.dataset.active = ''
    if (!active) {
      active = true
      onPlay(true)
    }
    try {
      // Firefox can return void and report the result through pointerlockchange.
      canvas.requestPointerLock()?.catch(dragMode)
    } catch {
      dragMode()
    }
  }

  document.addEventListener('pointerlockchange', () => {
    if (document.pointerLockElement === canvas) {
      if (!active) document.exitPointerLock()
      pending = false
    } else if (active && !pending && hint.hidden) {
      release()
    }
  }, { signal })
  document.addEventListener('pointerlockerror', dragMode, { signal })
  document.addEventListener('mousemove', event => {
    if (active && document.pointerLockElement === canvas) {
      controls.look(event.movementX, event.movementY, settings)
    }
  }, { signal })
  canvas.addEventListener('click', () => {
    // Rejected capture may be temporary. A fresh click retries. A drag only looks.
    if (!dragged) play()
    dragged = false
  }, { signal })
  canvas.addEventListener('pointerdown', event => {
    if (!active || hint.hidden || event.button !== 0) return
    canvas.setPointerCapture(event.pointerId)
    downX = event.clientX
    downY = event.clientY
    dragged = false
    dragging = true
  }, { signal })
  canvas.addEventListener('pointermove', event => {
    if (!dragging) return
    if (Math.hypot(event.clientX - downX, event.clientY - downY) > 4) dragged = true
    controls.look(event.movementX, event.movementY, settings)
  }, { signal })
  canvas.addEventListener('lostpointercapture', () => { dragging = false }, { signal })

  document.addEventListener('focusin', event => {
    if (active && isTypingTarget(event.target)) release()
  }, { signal })

  window.addEventListener('keydown', event => {
    if (
      !enabled ||
      event.defaultPrevented ||
      event.isComposing ||
      event.ctrlKey ||
      event.metaKey ||
      event.altKey ||
      isTypingTarget(event.target) ||
      isTypingTarget(document.activeElement)
    ) return
    if (!active) {
      if (event.repeat || (event.target !== canvas && event.target !== document.body)) return
      // Once the cursor is free, let Tab move focus through the HUD.
      if (event.code === 'Enter') {
        event.preventDefault()
        play()
      }
      return
    }
    if (event.code === 'Escape' || event.code === 'Tab') {
      event.preventDefault()
      if (!event.repeat) release()
    } else if (event.code === 'Enter') {
      // Online: HUD owns Enter during active play to open chat.
      if (!isOnline()) {
        event.preventDefault()
        if (!event.repeat) play()
      }
    } else if (event.code === 'KeyC' && !event.repeat) {
      event.preventDefault()
      onFitting()
    } else if (event.code === 'KeyH' && !event.repeat) {
      canvas.toggleAttribute('data-hide-hud')
      event.preventDefault()
    } else if (controls.down(event.code, event.repeat)) {
      event.preventDefault()
    }
  }, { signal })
  window.addEventListener('keyup', event => controls.up(event.code), { signal })
  window.addEventListener('blur', release, { signal })
  document.addEventListener('visibilitychange', () => {
    if (document.hidden) release()
  }, { signal })

  return {
    play,
    release,
    get active() { return active },
    setEnabled(value: boolean) {
      enabled = value
      if (!enabled) release()
    },
    dispose() {
      release()
      listeners.abort()
      hint.remove()
    },
  }
}
