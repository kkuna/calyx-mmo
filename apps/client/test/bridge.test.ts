import assert from 'node:assert/strict'
import { before, test } from 'node:test'
import { Movement, STEP, buildArena, groundHeight, initPhysics, type MovementState } from '@calyx/shared'
import { Controls } from '../src/engine/controls'
import { Fitting } from '../src/engine/fitting'
import { bindInput } from '../src/engine/input'
import { createHudStore } from '../src/ui/store'
import { normalizeSettings } from '../src/ui/types'

before(initPhysics)

type Listener = (event: Record<string, unknown>) => void

class FakeTarget {
  private readonly handlers = new Map<string, Set<Listener>>()

  addEventListener(type: string, fn: Listener, options?: { signal?: AbortSignal }) {
    if (options?.signal?.aborted) return
    let set = this.handlers.get(type)
    if (!set) {
      set = new Set()
      this.handlers.set(type, set)
    }
    set.add(fn)
    options?.signal?.addEventListener('abort', () => {
      set?.delete(fn)
    }, { once: true })
  }

  dispatch(type: string, event: Record<string, unknown> = {}) {
    const payload = {
      defaultPrevented: false,
      preventDefault() { this.defaultPrevented = true },
      ...event,
    }
    for (const fn of [...(this.handlers.get(type) ?? [])]) fn(payload)
    return payload
  }
}

function createFakeDom() {
  const win = new FakeTarget()
  const doc = new FakeTarget() as FakeTarget & {
    body: Record<string, unknown>
    hidden: boolean
    pointerLockElement: unknown
    activeElement: unknown
    exitPointerLock: () => void
    createElement: (tag: string) => Record<string, unknown>
  }
  const attrs = new Map<string, string>()
  let lockRequests = 0

  const canvas = Object.assign(new FakeTarget(), {
    tagName: 'CANVAS',
    dataset: {} as Record<string, string>,
    after() {},
    focus() { doc.activeElement = canvas },
    setAttribute(name: string, value: string) { attrs.set(name, value) },
    removeAttribute(name: string) {
      attrs.delete(name)
      if (name === 'data-active') delete this.dataset.active
    },
    hasAttribute(name: string) { return attrs.has(name) },
    toggleAttribute(name: string) {
      if (attrs.has(name)) { attrs.delete(name); return false }
      attrs.set(name, '')
      return true
    },
    requestPointerLock() {
      lockRequests++
      doc.pointerLockElement = canvas
      doc.dispatch('pointerlockchange')
      return Promise.resolve()
    },
    setPointerCapture() {},
  })

  doc.body = { tagName: 'BODY' }
  doc.hidden = false
  doc.pointerLockElement = null
  doc.activeElement = doc.body
  doc.exitPointerLock = () => {
    if (doc.pointerLockElement) {
      doc.pointerLockElement = null
      doc.dispatch('pointerlockchange')
    }
  }
  doc.createElement = () => ({
    className: '',
    textContent: '',
    hidden: false,
    setAttribute() {},
    remove() {},
  })

  const prevWindow = globalThis.window
  const prevDocument = globalThis.document
  Object.defineProperty(globalThis, 'window', { value: win, configurable: true, writable: true })
  Object.defineProperty(globalThis, 'document', { value: doc, configurable: true, writable: true })

  return {
    win,
    doc,
    canvas,
    get lockRequests() { return lockRequests },
    restore() {
      Object.defineProperty(globalThis, 'window', { value: prevWindow, configurable: true, writable: true })
      Object.defineProperty(globalThis, 'document', { value: prevDocument, configurable: true, writable: true })
    },
  }
}

test('bindInput blocks movement and shortcuts while typing and yields Enter to HUD online', () => {
  const dom = createFakeDom()
  const controls = new Controls()
  const settings = normalizeSettings()
  const activeLog: boolean[] = []
  let fittings = 0
  let online = true

  const input = bindInput(
    dom.canvas as unknown as HTMLCanvasElement,
    controls,
    settings,
    active => activeLog.push(active),
    () => fittings++,
    () => online,
  )

  try {
    // Enter on body starts play when unlocked
    const startEvt = dom.win.dispatch('keydown', { code: 'Enter', target: dom.doc.body })
    assert.equal(startEvt.defaultPrevented, true)
    assert.equal(input.active, true)
    assert.equal(dom.lockRequests, 1)

    // Online during play: HUD owns Enter (input must neither preventDefault nor call play)
    const chatEnter = dom.win.dispatch('keydown', { code: 'Enter', target: dom.canvas })
    assert.equal(chatEnter.defaultPrevented, false)
    assert.equal(dom.lockRequests, 1)

    // Hold W while playing
    const wDown = dom.win.dispatch('keydown', { code: 'KeyW', target: dom.canvas })
    assert.equal(wDown.defaultPrevented, true)
    assert.ok(controls.read(STEP).z < 0)

    // Disabling input (setTyping(true)) releases pointer lock and clears held keys
    input.setEnabled(false)
    assert.equal(input.active, false)
    assert.equal(dom.doc.pointerLockElement, null)
    const cleared = controls.read(STEP)
    assert.equal(Math.hypot(cleared.x, cleared.z), 0)

    // While disabled, play() is rejected and keys do nothing
    input.play()
    assert.equal(input.active, false)
    const blockedEnter = dom.win.dispatch('keydown', { code: 'Enter', target: dom.doc.body })
    assert.equal(blockedEnter.defaultPrevented, false)

    // Re-enabling (setTyping(false)) does not auto-capture until explicit play()
    input.setEnabled(true)
    assert.equal(input.active, false)
    input.play()
    assert.equal(input.active, true)

    // Typing targets (INPUT / TEXTAREA / contenteditable / IFRAME) never leak movement or shortcuts
    const chatInput = { tagName: 'INPUT' }
    for (const code of ['KeyW', 'KeyC', 'KeyH', 'Tab', 'Escape', 'Enter']) {
      const evt = dom.win.dispatch('keydown', { code, target: chatInput })
      assert.equal(evt.defaultPrevented, false, `expected ${code} ignored on INPUT`)
    }
    assert.equal(fittings, 0)
    assert.equal(dom.canvas.hasAttribute('data-hide-hud'), false)
    const afterTyping = controls.read(STEP)
    assert.equal(Math.hypot(afterTyping.x, afterTyping.z), 0)

    const iframe = { tagName: 'IFRAME' }
    assert.equal(dom.win.dispatch('keydown', { code: 'KeyW', target: iframe }).defaultPrevented, false)

    // Modifier shortcuts never enter gameplay
    for (const mod of ['ctrlKey', 'metaKey', 'altKey']) {
      const evt = dom.win.dispatch('keydown', { code: 'KeyC', [mod]: true, target: dom.canvas })
      assert.equal(evt.defaultPrevented, false)
    }
    assert.equal(fittings, 0)

    // Focusing an input releases active play
    dom.doc.dispatch('focusin', { target: chatInput })
    assert.equal(input.active, false)

    // Solo preserves Enter during active play
    online = false
    input.play()
    assert.equal(input.active, true)
    const soloEnter = dom.win.dispatch('keydown', { code: 'Enter', target: dom.canvas })
    assert.equal(soloEnter.defaultPrevented, true)

    // Blur releases active play and clears held keys
    dom.win.dispatch('keydown', { code: 'KeyD', target: dom.canvas })
    assert.ok(controls.read(STEP).x > 0)
    dom.win.dispatch('blur')
    assert.equal(input.active, false)
    const afterBlur = controls.read(STEP)
    assert.equal(Math.hypot(afterBlur.x, afterBlur.z), 0)
  } finally {
    input.dispose()
    dom.restore()
  }
})

test('HudStore chat typing handshake coordinates with bindInput without races', () => {
  const dom = createFakeDom()
  const controls = new Controls()
  const settings = normalizeSettings()
  const sent: { channel: string; text: string }[] = []
  let typing = false

  const store = createHudStore(settings, {
    play: () => input.play(),
    release: () => input.release(),
    reset() {},
    configure() {},
    fit() {},
    turn() {},
    closeFitting() {},
    sendChat(channel, text) { sent.push({ channel, text }) },
    setTyping(next) {
      typing = next
      input.setEnabled(!typing)
    },
  })

  const input = bindInput(
    dom.canvas as unknown as HTMLCanvasElement,
    controls,
    settings,
    active => store.getState().applyUpdate({ locked: active }),
    () => {},
    () => store.getState().session !== null,
  )

  try {
    store.getState().applyUpdate({
      ready: true,
      session: {
        phase: 'online',
        selfId: 'self-1',
        members: [{ id: 'self-1', name: 'Ari', online: true }],
        party: '',
        notice: '',
      },
    })

    input.play()
    assert.equal(input.active, true)
    assert.equal(store.getState().locked, true)

    // Open chat from active play: releases capture and disables input
    dom.win.dispatch('keydown', { code: 'KeyW', target: dom.canvas })
    store.getState().openChat(true)
    assert.equal(typing, true)
    assert.equal(input.active, false)
    assert.equal(store.getState().locked, false)
    assert.equal(store.getState().chatOpen, true)
    assert.equal(Math.hypot(controls.read(STEP).x, controls.read(STEP).z), 0)

    // Submitting chat sends message, closes chat, re-enables input, and restores play
    const outcome = store.getState().submitChat('hello valley')
    assert.deepEqual(outcome, { clearInput: true, keepOpen: false })
    assert.deepEqual(sent, [{ channel: 'say', text: 'hello valley' }])
    assert.equal(typing, false)
    assert.equal(store.getState().chatOpen, false)
    assert.equal(input.active, true)
    assert.equal(store.getState().locked, true)

    // Opening chat while unlocked and closing via blur does not auto-capture play
    input.release()
    store.getState().openChat(false)
    assert.equal(typing, true)
    store.getState().closeChat(false)
    assert.equal(typing, false)
    assert.equal(input.active, false)
  } finally {
    store.getState().cleanup()
    input.dispose()
    dom.restore()
  }
})

test('Fitting requires near-stationary speed and syncs authoritative outfit without clobbering preview', () => {
  const arena = buildArena()
  const shop = arena.layout.waystation
  const fitting = new Fitting(shop)
  const baseState: MovementState = {
    x: shop.x,
    y: shop.y + 0.02,
    z: shop.z,
    yaw: 0,
    speed: 0,
    verticalSpeed: 0,
    grounded: true,
    roll: -1,
    stamina: 100,
  }

  assert.equal(fitting.available(baseState), true)
  assert.equal(fitting.available({ ...baseState, speed: 0.34 }), true)
  assert.equal(fitting.available({ ...baseState, speed: 0.35 }), false)
  assert.equal(fitting.available({ ...baseState, speed: 6.5 }), false)

  // Authoritative sync outside preview updates worn immediately
  const synced = fitting.sync({ crown: true, guards: false })
  assert.deepEqual(synced, { crown: true, guards: false })
  assert.deepEqual(fitting.worn, { crown: true, guards: false })

  // Open preview, toggle guards, then receive server sync: preview stays intact
  assert.equal(fitting.open(baseState, { ...baseState, pitch: -0.1 }, () => true), true)
  fitting.preview = { crown: true, guards: true }
  const duringPreview = fitting.sync({ crown: false, guards: false })
  assert.deepEqual(duringPreview, { crown: true, guards: true })
  assert.deepEqual(fitting.worn, { crown: false, guards: false })
  assert.deepEqual(fitting.preview, { crown: true, guards: true })

  // Cancelling preview restores the latest authoritative worn state
  assert.deepEqual(fitting.close(false), { crown: false, guards: false })
  assert.equal(fitting.preview, null)
})

test('downward raycast separates steep grass slopes from stonework', () => {
  const arena = buildArena()
  const shop = arena.layout.waystation
  const player = new Movement(arena, { x: shop.x, y: shop.y + 0.1, z: shop.z })
  const idle = { x: 0, z: 0, cameraYaw: 0, sprint: false, jump: false, dodge: false }

  try {
    // 1. Standing on the workshop deck (stone/wood structure elevated above terrain)
    for (let i = 0; i < 30 && !player.state.grounded; i++) player.step(idle)
    assert.equal(player.state.grounded, true)
    const deckHit = player.cast(player.state.x, player.state.y + 0.25, player.state.z, 0, -1, 0, 0.7, 0)
    assert.ok(deckHit < 0.7)
    const deckAbove = player.state.y + 0.25 - deckHit - groundHeight(player.state.x, player.state.z)
    assert.ok(deckAbove > 0.05, `expected workshop deck above ground, got ${deckAbove}`)

    // 2. Find a steep grass slope in the arena where no stonework sits
    let foundSlope = false
    for (let x = -28; x <= 28 && !foundSlope; x += 2) {
      for (let z = -28; z <= 28 && !foundSlope; z += 2) {
        const g0 = groundHeight(x, z)
        if (g0 < 0.3) continue
        const grad = Math.hypot(
          groundHeight(x + 0.5, z) - groundHeight(x - 0.5, z),
          groundHeight(x, z + 0.5) - groundHeight(x, z - 0.5),
        )
        if (grad < 0.45 || grad > 0.85) continue
        // Confirm no obstacle sits here by casting straight down from well above
        const clearHit = player.cast(x, g0 + 0.5, z, 0, -1, 0, 1.0, 0)
        if (Math.abs(g0 + 0.5 - clearHit - g0) > 0.02) continue

        player.reset({ x, y: g0 + 0.25, z })
        for (let i = 0; i < 40 && !player.state.grounded; i++) player.step(idle)
        if (!player.state.grounded) continue
        const { x: sx, y: sy, z: sz } = player.state
        const ground = groundHeight(sx, sz)
        const hit = player.cast(sx, sy + 0.25, sz, 0, -1, 0, 0.7, 0)
        if (hit < 0.7) {
          const surfaceAbove = sy + 0.25 - hit - ground
          assert.ok(surfaceAbove <= 0.05, `steep grass misidentified as stone: ${surfaceAbove}`)
          foundSlope = true
        }
      }
    }
    assert.ok(foundSlope, 'expected to sample at least one steep grass slope')
  } finally {
    player.dispose()
  }
})
