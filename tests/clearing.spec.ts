import { readdirSync } from 'node:fs'
import { expect, test, type Page } from '@playwright/test'
import type { MovementState } from '@calyx/shared'
import { BEACONS, REEDBINDER_SITE } from '@calyx/shared/arena'
import type { FittingView, Outfit } from '../apps/client/src/engine/fitting'

declare global {
  interface Window {
    audioProbe: { decoded: number, played: string[], context?: BaseAudioContext }
    calyxSnapshot(): MovementState & {
      active: boolean
      visited: number
      pitch: number
      cameraYaw: number
      camera: number[]
      visibility: number
      outfit: Outfit
      preview: Outfit | null
      facing: number
      fittingView: FittingView
      fov: number
    }
  }
}

const snapshot = (page: Page) => page.evaluate(() => window.calyxSnapshot())
const settings = (page: Page) => page.getByRole('button', { name: 'Open settings' })

async function checkLens(page: Page, name: FittingView) {
  await expect.poll(() => page.evaluate(async name => {
    const a = window.calyxSnapshot()
    if (a.fittingView !== name || !a.preview || a.visibility < 0.99) return false
    if (name === 'outfit' ? a.fov < 50 : name === 'face' ? a.fov > 17 : a.fov < 18 || a.fov > 26) return false
    for (let i = 0; i < 5; i++) await new Promise(requestAnimationFrame)
    const b = window.calyxSnapshot()
    return Math.abs(a.fov - b.fov) < 0.01 && Math.abs(a.facing - b.facing) < 0.002
  }, name), { intervals: [100, 150, 250] }).toBe(true)
}

// Turn through the same input path used to walk the trail. Leave the character facing
// the direction of the last stride so the two views also exercise a stationary orbit.
async function lookToward(page: Page, yaw: number) {
  const { cameraYaw } = await snapshot(page)
  const movementX = Math.round((cameraYaw - yaw) / 0.0023)
  await page.evaluate(movementX => {
    document.dispatchEvent(new MouseEvent('mousemove', { movementX }))
  }, movementX)
  await page.waitForFunction(yaw => Math.abs(window.calyxSnapshot().cameraYaw - yaw) < 0.003, yaw)
}

async function load(page: Page) {
  const errors: string[] = []
  page.on('pageerror', error => errors.push(error.message))
  page.on('console', message => {
    if (message.type() === 'error') errors.push(message.text())
  })
  await page.goto('/?inspect')
  await expect(page.getByRole('button', { name: 'Click to begin playing' })).toBeVisible()
  await expect(page.getByRole('status').filter({ hasText: 'Awakening' })).toHaveCount(0)
  return errors
}

// Cross the same ford as the Node simulation, entirely through browser input.
// A mouse movement corrects heading each frame, including after sliding along a rock.
async function walkTo(page: Page, point: { x: number, z: number }, radius = 0.65) {
  await page.keyboard.down('w')
  try {
    await page.waitForFunction(({ point, radius }) => {
      const { x, z, cameraYaw } = window.calyxSnapshot()
      const dx = point.x - x, dz = point.z - z
      if (Math.hypot(dx, dz) < radius) return true
      const angle = cameraYaw - Math.atan2(-dx, -dz)
      document.dispatchEvent(new MouseEvent('mousemove', {
        movementX: Math.round(Math.atan2(Math.sin(angle), Math.cos(angle)) / 0.0023),
      }))
      return false
    }, { point, radius }, { timeout: 8000 })
  } catch (error) {
    const { x, y, z, cameraYaw } = await snapshot(page)
    throw new Error(`Failed to walk to (${point.x},${point.z}) from (${x},${y},${z}), yaw ${cameraYaw}`, { cause: error })
  } finally {
    await page.keyboard.up('w')
  }
  await page.waitForFunction(() => window.calyxSnapshot().speed < 0.03)
}

test('follow the creek, climb the steps and awaken the ring', async ({ page }, info) => {
  const errors = await load(page)
  const objective = page.getByLabel('Current objective')
  await expect(objective).toContainText('Meadow')
  await page.keyboard.press('Enter')
  await page.waitForFunction(() => document.pointerLockElement === document.getElementById('game'))
  await walkTo(page, BEACONS[0], 1.5)
  await expect(objective).toContainText('Creek bend')
  await walkTo(page, BEACONS[1], 1.5)
  await expect(objective).toContainText('High terrace')
  await page.screenshot({ path: info.outputPath('riverbank.png') })
  const bank = await snapshot(page)
  await lookToward(page, Math.atan2(bank.x - REEDBINDER_SITE.x, bank.z - REEDBINDER_SITE.z) + 0.19)
  await page.keyboard.press('h')
  await expect(objective).toBeHidden()
  await page.screenshot({ path: info.outputPath('reedbinder.png') })
  await page.keyboard.press('h')
  expect((await snapshot(page)).visited).toBe(3)
  await walkTo(page, { x: 1.9, z: -5.5 })
  await walkTo(page, { x: 2.7, z: -9 })
  await walkTo(page, { x: 4.7, z: -12.7 })
  await walkTo(page, { x: 8.3, z: -20.6 })
  await walkTo(page, BEACONS[2], 1.5)
  await expect(objective).toContainText('3/3')
  await expect(objective).toContainText('Free roam')
  await expect(page.getByRole('status')).toContainText('Emerald Reach Restored')
  const summit = await snapshot(page)
  expect(summit.visited).toBe(7)
  expect(summit.y).toBeGreaterThan(4)
  expect(Math.hypot(summit.x - summit.camera[0], summit.z - summit.camera[2])).toBeGreaterThan(3)
  await page.screenshot({ path: info.outputPath('terrace.png') })
  await page.keyboard.press('Tab')
  await page.keyboard.press('Tab')
  await expect(page.getByRole('button', { name: 'Mute audio' })).toBeFocused()
  await page.keyboard.press('Tab')
  await page.keyboard.press('Enter')
  await page.getByRole('button', { name: 'Reset Trail' }).click()
  await expect(objective).toContainText('Meadow')
  expect((await snapshot(page)).visited).toBe(0)
  expect(errors).toEqual([])
})

test('follow the eastern path into the workshop and return to the overlook', async ({ page }, info) => {
  const model = page.waitForResponse(r => r.url().endsWith('/models/waystation.glb'))
  const head = page.waitForResponse(r => r.url().endsWith('/models/seeker-head.glb'))
  const errors = await load(page)
  expect((await model).ok()).toBe(true)
  expect((await head).ok()).toBe(true)
  const initial = await snapshot(page)
  await page.keyboard.press('Enter')
  await page.waitForFunction(() => document.pointerLockElement === document.getElementById('game'))
  const fitting = page.getByRole('dialog')
  await page.keyboard.press('c')
  await expect(fitting).toBeHidden()
  await page.keyboard.press('h')
  await walkTo(page, { x: 4.6, z: 8.6 })
  await walkTo(page, { x: 9.4, z: 6.4 })
  await lookToward(page, -1.21)
  await page.screenshot({ path: info.outputPath('waystation.png') })
  await walkTo(page, { x: 11.1, z: 6.1 }, 0.45)
  await walkTo(page, { x: 15.2, z: 5.25 }, 0.45)
  const platform = await snapshot(page)
  expect(platform.y).toBeGreaterThan(2.5)
  expect(platform.grounded).toBe(true)
  expect(platform.visited).toBe(0)
  await page.screenshot({ path: info.outputPath('workshop.png') })
  await page.keyboard.press('h')
  const prompt = page.getByText('Try on gear')
  await expect(prompt).toBeVisible()
  await page.keyboard.press('c')
  await expect(fitting).toBeVisible()
  await page.waitForFunction(() => !document.pointerLockElement && !window.calyxSnapshot().active)
  const crown = fitting.getByRole('switch', { name: /Reed crown/i })
  const guards = fitting.getByRole('switch', { name: /Spool guards/i })
  const full = fitting.getByRole('button', { name: 'View full outfit' })
  const face = fitting.getByRole('button', { name: 'View face and crown' })
  const arms = fitting.getByRole('button', { name: 'View forearms and guards' })
  await expect(crown).toBeFocused()
  await expect(guards).not.toBeChecked()
  await expect(full).toHaveAttribute('aria-pressed', 'true')
  await page.keyboard.press('v')
  await expect(face).toHaveAttribute('aria-pressed', 'true')
  await checkLens(page, 'face')
  await page.screenshot({ path: info.outputPath('portrait.png') })
  await expect(crown).toBeFocused()
  await page.keyboard.press('Space')
  await expect(crown).toBeChecked()
  await expect(guards).not.toBeChecked()
  await checkLens(page, 'face')
  await page.screenshot({ path: info.outputPath('crown.png') })
  const first = await snapshot(page)
  expect(first.preview).toEqual({ crown: true, guards: false })
  expect(first.outfit).toEqual({ crown: false, guards: false })
  await page.keyboard.press('d')
  await page.waitForFunction(yaw => Math.abs(window.calyxSnapshot().facing - yaw) > 0.7, first.facing)
  await guards.click()
  await expect(guards).toBeChecked()
  await expect(crown).toBeChecked()
  await arms.click()
  await checkLens(page, 'guards')
  await page.screenshot({ path: info.outputPath('guards.png') })
  await full.click()
  await checkLens(page, 'outfit')
  await page.screenshot({ path: info.outputPath('fitting.png') })
  await fitting.getByRole('button', { name: 'Wear', exact: true }).click()
  await expect(fitting).toBeHidden()
  await page.waitForFunction(() => window.calyxSnapshot().active)
  const worn = await snapshot(page)
  expect(worn.preview).toBeNull()
  expect(worn.outfit).toEqual({ crown: true, guards: true })
  expect(Math.hypot(platform.x - worn.x, platform.z - worn.z)).toBeLessThan(0.02)
  expect(worn.cameraYaw).toBe(platform.cameraYaw)
  await page.keyboard.press('c')
  await expect(crown).toBeChecked()
  await expect(full).toHaveAttribute('aria-pressed', 'true')
  await face.click()
  await checkLens(page, 'face')
  await crown.click()
  await expect(crown).not.toBeChecked()
  await expect(guards).toBeChecked()
  await page.keyboard.press('Escape')
  await expect(fitting).toBeHidden()
  await page.waitForFunction(() => window.calyxSnapshot().active)
  await page.waitForFunction(fov => Math.abs(window.calyxSnapshot().fov - fov) < 0.05, initial.fov)
  expect((await snapshot(page)).outfit).toEqual(worn.outfit)
  await walkTo(page, { x: 11.1, z: 6.1 })
  await expect(prompt).toBeHidden()
  await walkTo(page, { x: 4.6, z: 8.6 })
  await walkTo(page, initial)
  expect((await snapshot(page)).visited).toBe(0)
  expect((await snapshot(page)).outfit).toEqual(worn.outfit)
  await lookToward(page, 0)
  await page.keyboard.press('h')
  await page.screenshot({ path: info.outputPath('worn.png') })
  await page.keyboard.press('Tab')
  await settings(page).click()
  await page.getByRole('button', { name: 'Reset Trail' }).click()
  expect((await snapshot(page)).outfit).toEqual({ crown: false, guards: false })
  expect(errors).toEqual([])
})

for (const [file, label] of [['waystation', 'workshop model'], ['seeker-head', 'Seeker']]) {
  test(`a missing ${label} shows a recoverable asset error`, async ({ page }) => {
    await page.route(`**/models/${file}.glb`, route => route.fulfill({ status: 503 }), { times: 1 })
    await page.goto('/?inspect')
    const dialog = page.getByRole('alertdialog')
    await expect(dialog).toContainText(label)
    await expect(dialog).not.toContainText('WebGL')
    await dialog.getByRole('button', { name: 'Reload', exact: true }).click()
    await expect(page.getByRole('button', { name: 'Click to begin playing' })).toBeVisible()
    await expect(dialog).toBeHidden()
  })
}

test('walk, jog, sprint, jump, dodge, wake the first relay and release the mouse', async ({ page }, info) => {
  const errors = await load(page)
  await page.screenshot({ path: info.outputPath('overlook.png') })
  const initial = await snapshot(page)
  expect(initial.grounded).toBe(true)
  expect(initial.visited).toBe(0)
  await page.getByRole('button', { name: 'Click to begin playing' }).click()
  await page.waitForFunction(() => document.pointerLockElement === document.getElementById('game'))
  await expect(settings(page)).toBeHidden()
  await expect(page.getByLabel('Controls', { exact: true })).toBeHidden()
  await expect(page.getByLabel('Current objective')).toBeVisible()
  await page.screenshot({ path: info.outputPath('in-play.png') })
  await page.keyboard.press('h')
  await expect(page.getByLabel('Current objective')).toBeHidden()
  await expect(settings(page)).toBeHidden()
  await page.screenshot({ path: info.outputPath('meadow.png') })
  await lookToward(page, Math.PI)
  await page.screenshot({ path: info.outputPath('seeker.png') })
  expect((await snapshot(page)).visibility).toBe(1)
  await lookToward(page, 0)
  await page.keyboard.press('h')
  await expect(page.getByLabel('Current objective')).toBeVisible()
  await page.keyboard.down('x')
  await page.keyboard.down('w')
  await page.waitForFunction(z => window.calyxSnapshot().z < z - 0.68, initial.z)
  expect((await snapshot(page)).speed).toBeCloseTo(1.5, 1)
  await page.keyboard.up('x')
  await page.waitForFunction(() => window.calyxSnapshot().speed > 4.45)
  expect((await snapshot(page)).stamina).toBe(100)
  await page.keyboard.down('Shift')
  await page.waitForFunction(() => window.calyxSnapshot().speed > 6)
  expect((await snapshot(page)).stamina).toBeLessThan(100)
  await page.keyboard.press('e')
  await page.waitForFunction(() => !window.calyxSnapshot().grounded)
  await page.waitForFunction(() => window.calyxSnapshot().grounded)
  await page.keyboard.up('Shift')
  await page.keyboard.press('Space')
  await page.waitForFunction(() => window.calyxSnapshot().roll >= 0)
  await page.waitForFunction(() => window.calyxSnapshot().visited === 1)
  await page.keyboard.up('w')
  await expect(page.getByLabel('Current objective')).toContainText('1/3')
  await page.keyboard.down('ArrowRight')
  await page.waitForFunction(() => window.calyxSnapshot().cameraYaw < -0.6)
  await page.keyboard.up('ArrowRight')
  await page.keyboard.down('w')
  await page.keyboard.press('Tab')
  await page.waitForFunction(() => !document.pointerLockElement && !window.calyxSnapshot().active)
  await page.keyboard.up('w')
  await page.waitForFunction(() => window.calyxSnapshot().speed < 0.03)
  await expect(page.getByRole('button', { name: 'Click to resume playing' })).toBeVisible()
  await expect(page.getByLabel('Controls', { exact: true })).toBeVisible()
  await settings(page).click()
  await page.getByRole('button', { name: 'Reset Trail' }).click()
  await expect(page.getByLabel('Current objective')).toContainText('0/3')
  const reset = await snapshot(page)
  expect(reset.x).toBeCloseTo(initial.x)
  expect(reset.z).toBeCloseTo(initial.z)
  expect(reset.stamina).toBe(100)
  expect(reset.cameraYaw).toBe(0)
  expect(errors).toEqual([])
})

test('quality, audio and camera preferences survive a reload on a laptop', async ({ page }) => {
  await page.setViewportSize({ width: 1366, height: 768 })
  const errors = await load(page)
  await page.getByRole('button', { name: 'Mute audio' }).click()
  await settings(page).click()
  const dialog = page.getByRole('dialog')
  await expect(dialog).toBeVisible()
  await dialog.getByRole('radio', { name: 'Medium' }).focus()
  await page.keyboard.press('ArrowLeft')
  await expect(dialog.getByRole('radio', { name: 'Low' })).toBeFocused()
  for (const name of ['High', 'Low']) {
    const preset = dialog.getByRole('radio', { name })
    await preset.click()
    await expect(preset).toBeChecked()
  }
  await dialog.getByRole('switch', { name: /Invert/ }).click()
  await page.keyboard.press('Escape')
  await expect(dialog).toBeHidden()
  await page.reload()
  await expect(page.getByRole('button', { name: 'Enable audio' })).toBeVisible()
  await settings(page).click()
  await expect(dialog.getByRole('radio', { name: 'Low' })).toBeChecked()
  await expect(dialog.getByRole('switch', { name: /Invert/ })).toBeChecked()
  await expect(dialog.getByRole('button', { name: 'Resume' })).toBeInViewport()
  await dialog.getByRole('button', { name: 'Resume' }).click()
  await page.waitForFunction(() => window.calyxSnapshot().active)
  await page.keyboard.press('h')
  await expect(page.getByLabel('Current objective')).toBeHidden()
  await page.keyboard.press('Escape')
  await page.waitForFunction(() => !window.calyxSnapshot().active)
  await expect(page.getByLabel('Current objective')).toBeVisible()
  expect(errors).toEqual([])
})

test('drag to look when capture fails, then retry on the next click without sticking keys', async ({ page }) => {
  await page.addInitScript(() => {
    // Simulate a single rejected gesture, as can happen after a native Escape release.
    const capture = HTMLCanvasElement.prototype.requestPointerLock
    HTMLCanvasElement.prototype.requestPointerLock = () => {
      HTMLCanvasElement.prototype.requestPointerLock = capture
      return Promise.reject(new Error('Temporarily unavailable'))
    }
  })
  const errors = await load(page)
  await page.locator('#game').click({ position: { x: 550, y: 400 } })
  await expect(page.getByText('Drag or use the arrow keys to look')).toBeVisible()
  await page.mouse.down()
  await page.mouse.move(760, 470, { steps: 5 })
  await page.mouse.up()
  expect((await snapshot(page)).cameraYaw).toBeLessThan(-0.2)
  await expect(page.getByText('Drag or use the arrow keys to look')).toBeVisible()
  await page.keyboard.down('w')
  await page.waitForFunction(() => window.calyxSnapshot().x > 0.5)
  await page.keyboard.up('w')
  await page.getByRole('button', { name: 'Mute audio' }).click()
  await expect(page.locator('#game')).toBeFocused()
  await page.keyboard.down('Space')
  await page.keyboard.down('Space')
  await page.keyboard.up('Space')
  await expect(page.getByRole('button', { name: 'Enable audio' })).toBeVisible()
  await page.locator('#game').click({ position: { x: 600, y: 410 } })
  await page.waitForFunction(() => document.pointerLockElement === document.getElementById('game'))
  await expect(page.getByText('Drag or use the arrow keys to look')).toBeHidden()
  await page.keyboard.press('Escape')
  expect((await snapshot(page)).active).toBe(false)
  expect(errors).toEqual([])
})

test('a graphics reset suspends play without erasing trail progress', async ({ page }) => {
  const errors = await load(page)
  await page.getByRole('button', { name: 'Click to begin playing' }).click()
  await page.keyboard.down('w')
  await page.waitForFunction(() => window.calyxSnapshot().visited === 1)
  const supported = await page.evaluate(() => {
    const canvas = document.querySelector('canvas')!
    const lose = canvas.getContext('webgl2')!.getExtension('WEBGL_lose_context')
    if (!lose) return false
    canvas.addEventListener('webglcontextlost', () => {
      window.setTimeout(() => lose.restoreContext(), 600)
    }, { once: true })
    lose.loseContext()
    return true
  })
  test.skip(!supported, 'The browser does not expose the graphics reset test extension.')
  await page.waitForFunction(() => !window.calyxSnapshot().active)
  await page.keyboard.up('w')
  const frozen = await snapshot(page)
  await expect(page.getByRole('button', { name: 'Click to resume playing' })).toBeVisible()
  await expect(page.getByLabel('Current objective')).toContainText('1/3')
  await page.waitForFunction(() => window.calyxSnapshot().speed < 0.03)
  expect(Math.abs((await snapshot(page)).z - frozen.z)).toBeLessThan(0.5)
  await page.getByRole('button', { name: 'Click to resume playing' }).click()
  await page.keyboard.down('a')
  await page.waitForFunction(() => window.calyxSnapshot().x < -1)
  await page.keyboard.up('a')
  expect(errors).toEqual([])
})

test('the first gesture enables local audio and the creek changes footsteps and landings', async ({ page }, info) => {
  // Observe the browser's actual Ogg decodes and sample scheduling. No sound APIs are stubbed.
  await page.addInitScript(() => {
    const probe: Window['audioProbe'] = window.audioProbe = { decoded: 0, played: [] }
    const sources = new WeakMap<ArrayBuffer | AudioBuffer, string>()
    const arrayBuffer = Response.prototype.arrayBuffer
    Response.prototype.arrayBuffer = async function () {
      const data = await arrayBuffer.call(this)
      if (this.url.endsWith('.ogg')) sources.set(data, this.url.split('/').pop()!)
      return data
    }
    const decode = BaseAudioContext.prototype.decodeAudioData
    BaseAudioContext.prototype.decodeAudioData = async function (data, success, failure) {
      const buffer = await decode.call(this, data, success, failure)
      const file = sources.get(data)
      if (file) {
        sources.set(buffer, file)
        probe.decoded++
        probe.context = this
      }
      return buffer
    }
    const start = AudioBufferSourceNode.prototype.start
    AudioBufferSourceNode.prototype.start = function (...args) {
      const file = this.buffer && sources.get(this.buffer)
      if (file) probe.played.push(file)
      start.apply(this, args)
    }
  })
  const errors = await load(page)
  expect(await page.evaluate(() => performance.getEntriesByType('resource')
    .some(entry => entry.name.endsWith('.ogg')))).toBe(false)
  await page.getByRole('button', { name: 'Click to begin playing' }).click()
  const samples = readdirSync(new URL('../apps/client/public/sfx/', import.meta.url))
    .filter(name => name.endsWith('.ogg'))
  await page.waitForFunction(count => window.audioProbe.decoded === count, samples.length, { timeout: 10_000 })
  await page.keyboard.down('x')
  await page.keyboard.down('w')
  await page.waitForFunction(() => window.calyxSnapshot().z < 11.5)
  await page.keyboard.up('x')
  await page.waitForFunction(() => window.calyxSnapshot().z < 2)
  await page.keyboard.down('Shift')
  await page.waitForFunction(() => window.calyxSnapshot().z < -8, undefined, { timeout: 10_000 })
  await page.keyboard.up('Shift')
  await page.keyboard.up('w')
  await page.waitForFunction(() => window.calyxSnapshot().speed < 0.03)
  expect((await snapshot(page)).y).toBeLessThan(-0.05)
  const played = await page.evaluate(() => window.audioProbe.played)
  expect(played).toContain('ambience_forest.ogg')
  expect(played).toContain('ambience_creek.ogg')
  expect(played).toContain('relay_catch.ogg')
  expect(played.some(name => name.startsWith('step_trail_'))).toBe(true)
  expect(played.some(name => name.startsWith('step_grass_'))).toBe(true)
  expect(played.some(name => name.startsWith('step_water_'))).toBe(true)
  const boots = played.filter(name => name.startsWith('step_grass_'))
  expect(new Set(boots.slice(0, 5)).size).toBe(5)
  expect(boots.every((name, i) => name !== boots[i - 1])).toBe(true)
  await page.keyboard.press('e')
  await page.waitForFunction(() => !window.calyxSnapshot().grounded)
  await page.waitForFunction(() => window.calyxSnapshot().grounded)
  await page.waitForFunction(() => window.audioProbe.played.some(name => name.startsWith('land_water_')))
  await page.screenshot({ path: info.outputPath('creek.png') })
  await walkTo(page, { x: -5.36, z: -6.5 })
  await page.waitForFunction(() => window.audioProbe.played.includes('reedbinder_lift.ogg'))
  await lookToward(page, Math.PI / 2)
  expect(await page.evaluate(() => window.audioProbe.played.filter(name => name === 'reedbinder_lift.ogg'))).toHaveLength(1)
  await page.keyboard.press('Tab')
  await page.waitForFunction(() => window.audioProbe.context?.state === 'suspended')
  expect(errors).toEqual([])
})
