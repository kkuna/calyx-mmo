import assert from 'node:assert/strict'
import test from 'node:test'
import { createHudStore } from '../src/ui/store'
import { RELAY_GUIDE, TOTAL_RELAYS, normalizeSettings } from '../src/ui/types'

const fittingActions = { fit() {}, turn() {}, closeFitting() {} }

test('an idle HUD skips rerenders and keeps the right hint for a nonstandard route', () => {
  const store = createHudStore(normalizeSettings(), {
    ...fittingActions, play() {}, release() {}, configure() {},
    reset() { store.getState().applyUpdate({ target: 0, collected: 0 }) },
  })
  const { applyUpdate, triggerReset, cleanup } = store.getState()
  try {
    assert.equal(RELAY_GUIDE.length, TOTAL_RELAYS)
    applyUpdate({ ready: true, target: 0, distance: 11 })
    const initial = store.getState()
    applyUpdate({ ready: true, target: 0, distance: 11 })
    assert.equal(store.getState(), initial)
    applyUpdate({ target: 1, collected: 1 })
    applyUpdate({ target: 0, collected: 2 })
    const second = store.getState().notice
    assert.equal(second?.kind, 'relay')
    assert.equal(second?.target, 0)
    applyUpdate({ target: -1, collected: 3 })
    assert.equal(store.getState().notice?.kind, 'complete')
    triggerReset()
    assert.equal(store.getState().notice?.kind, 'reset')
    assert.equal(store.getState().notice?.collected, 0)
  } finally {
    cleanup()
  }
})

test('opening settings releases control and changing a preference preserves the others', () => {
  let settings = normalizeSettings({ audio: false, sensitivity: 0.5 })
  const store = createHudStore(settings, {
    ...fittingActions, play() {}, reset() {},
    release() { store.getState().applyUpdate({ locked: false }) },
    configure(patch) { settings = normalizeSettings(patch, settings) },
  })
  const { applyUpdate, setSettingsOpen, configureSetting } = store.getState()
  applyUpdate({ ready: true, locked: true })
  setSettingsOpen(true)
  assert.ok(!store.getState().locked && store.getState().settingsOpen)
  configureSetting({ sensitivity: 50, quality: 'low' })
  assert.deepEqual(settings, { audio: false, sensitivity: 2, quality: 'low', invertY: false })
  applyUpdate({ locked: true })
  assert.equal(store.getState().settingsOpen, false)
  assert.equal(store.getState().hasPlayed, true)
})
