import { readdirSync } from 'node:fs'
import { expect, test, type Page } from '@playwright/test'
import type { MovementState } from '@calyx/shared'
import { BEACONS } from '@calyx/shared/arena'

declare global {
  interface Window {
    audioProbe: { decoded: number, played: string[], context?: BaseAudioContext }
    calyxSnapshot(): MovementState & {
      active: boolean
      visited: number
      pitch: number
      cameraYaw: number
      camera: number[]
    }
  }
}

const snapshot = (page: Page) => page.evaluate(() => window.calyxSnapshot())
const settings = (page: Page) => page.getByRole('button', { name: 'Open settings' })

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

test('play, sprint, jump, dodge, wake the first relay and release the mouse', async ({ page }, info) => {
  const errors = await load(page)
  await page.screenshot({ path: info.outputPath('overlook.png') })
  const initial = await snapshot(page)
  expect(initial.grounded).toBe(true)
  expect(initial.visited).toBe(0)
  await page.getByRole('button', { name: 'Click to begin playing' }).click()
  await page.waitForFunction(() => document.pointerLockElement === document.getElementById('game'))
  await page.keyboard.press('h')
  await expect(page.getByLabel('Current objective')).toBeHidden()
  await expect(settings(page)).toBeHidden()
  await page.screenshot({ path: info.outputPath('meadow.png') })
  await page.keyboard.press('h')
  await expect(page.getByLabel('Current objective')).toBeVisible()
  await page.keyboard.down('Shift')
  await page.keyboard.down('w')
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

test('quality, audio and camera preferences survive reload and narrow viewports', async ({ page }) => {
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
  await page.setViewportSize({ width: 360, height: 740 })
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
  await page.keyboard.down('w')
  await page.waitForFunction(() => window.calyxSnapshot().z < -8, undefined, { timeout: 10_000 })
  await page.keyboard.up('w')
  await page.waitForFunction(() => window.calyxSnapshot().speed < 0.03)
  expect((await snapshot(page)).y).toBeLessThan(-0.05)
  const played = await page.evaluate(() => window.audioProbe.played)
  expect(played).toContain('ambience_forest.ogg')
  expect(played).toContain('ambience_creek.ogg')
  expect(played).toContain('impact_soft_1.ogg')
  expect(played.some(name => name.startsWith('step_grass_'))).toBe(true)
  expect(played.some(name => name.startsWith('step_water_'))).toBe(true)
  await page.keyboard.press('e')
  await page.waitForFunction(() => !window.calyxSnapshot().grounded)
  await page.waitForFunction(() => window.calyxSnapshot().grounded)
  await page.waitForFunction(() => window.audioProbe.played.some(name => name.startsWith('land_water_')))
  await page.screenshot({ path: info.outputPath('creek.png') })
  await page.keyboard.press('Tab')
  await page.waitForFunction(() => window.audioProbe.context?.state === 'suspended')
  expect(errors).toEqual([])
})
