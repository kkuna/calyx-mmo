import { expect, test, type Browser, type BrowserContext, type Page } from '@playwright/test'
import type { MovementState } from '@calyx/shared'

type Phase = 'connecting' | 'online' | 'reconnecting' | 'disconnected'

interface PeerSnapshot extends MovementState {
  id: string
  name: string
  online: boolean
  crown: boolean
  guards: boolean
}

interface NetworkSnapshot {
  phase: Phase
  selfId: string
  peers: PeerSnapshot[]
  party: string
}

type GuestSnapshot = MovementState & {
  active: boolean
  cameraYaw: number
  pitch: number
  camera: number[]
  visibility: number
  facing: number
  network?: NetworkSnapshot | null
}

interface GuestSession {
  name: string
  party: string
  context: BrowserContext
  page: Page
  pageErrors: string[]
  consoleErrors: string[]
}

interface LinkController {
  drop(): Promise<void>
  restore(): void
  clearOutageWindow(): void
  inOutageWindow(): boolean
}

const EXPECTED_OUTAGE_ERROR_RE = /127\.0\.0\.1:5291|ERR_INTERNET_DISCONNECTED|ERR_CONNECTION|Failed to fetch|NetworkError|WebSocket/i

function wrapAngle(rad: number): number {
  let a = (rad + Math.PI) % (Math.PI * 2)
  if (a < 0) a += Math.PI * 2
  return a - Math.PI
}

function snapshot(page: Page): Promise<GuestSnapshot> {
  return page.evaluate(() => (window as unknown as { calyxSnapshot(): GuestSnapshot }).calyxSnapshot())
}

function guestUrl(name: string, party?: string): string {
  const params = new URLSearchParams({ guest: name })
  if (party) params.set('party', party)
  params.set('lag', '100')
  params.set('inspect', '')
  return `/?${params.toString()}`
}

async function installLinkController(page: Page): Promise<LinkController> {
  let dropped = false
  let outageWindow = false

  await page.route('http://127.0.0.1:5291/**', route => {
    if (dropped) return route.abort('internetdisconnected')
    return route.continue()
  })

  // Colyseus probes the Node constructor signature before opening a browser socket.
  // Keep native overload resolution and frame delivery, including abrupt closes.
  await page.addInitScript(() => {
    let link: WebSocket | undefined
    const NativeSocket = window.WebSocket
    window.WebSocket = class extends NativeSocket {
      constructor(url: string | URL, protocols?: string | string[]) {
        super(url, protocols)
        if (new URL(url, location.href).host === '127.0.0.1:5291') link = this
      }
    }
    Object.defineProperty(window, 'dropTestLink', {
      value() {
        if (link?.readyState !== NativeSocket.OPEN) throw new Error('No active world WebSocket')
        link.close(3001, 'Simulated outage')
      },
    })
  })

  return {
    async drop() {
      dropped = true
      outageWindow = true
      await page.evaluate(() => (window as unknown as { dropTestLink(): void }).dropTestLink())
    },
    restore() {
      dropped = false
    },
    clearOutageWindow() {
      outageWindow = false
    },
    inOutageWindow() {
      return outageWindow
    },
  }
}

async function openGuest(
  browser: Browser,
  name: string,
  options: { party?: string; withLinkControl?: boolean } = {},
): Promise<{ guest: GuestSession; link?: LinkController }> {
  const context = await browser.newContext({ viewport: { width: 1440, height: 900 } })
  const page = await context.newPage()
  const pageErrors: string[] = []
  const consoleErrors: string[] = []
  let link: LinkController | undefined

  page.on('pageerror', error => pageErrors.push(error.message))
  page.on('console', message => {
    if (message.type() !== 'error') return
    const text = message.text()
    if (link?.inOutageWindow() && EXPECTED_OUTAGE_ERROR_RE.test(text)) return
    consoleErrors.push(text)
  })

  if (options.withLinkControl) {
    link = await installLinkController(page)
  }

  await page.goto(guestUrl(name, options.party))
  await expect(page.getByRole('button', { name: 'Click to begin playing' })).toBeVisible()
  await expect(page.getByRole('status').filter({ hasText: 'Awakening' })).toHaveCount(0)

  return {
    guest: { name, party: options.party ?? '', context, page, pageErrors, consoleErrors },
    link,
  }
}

async function expectConnectionPhase(page: Page, phase: Phase | readonly Phase[], timeout = 20_000) {
  const allowed = Array.isArray(phase) ? [...phase] : [phase]
  await page.waitForFunction(
    phases => {
      const current = (window as unknown as { calyxSnapshot(): GuestSnapshot }).calyxSnapshot().network?.phase
      return !!current && phases.includes(current)
    },
    allowed,
    { polling: 50, timeout },
  )
  const badge = page.locator('[data-connection]').first()
  await expect(badge).toBeVisible()
  await expect.poll(async () => badge.evaluate((el, phases) => {
    const attr = (el.getAttribute('data-connection') ?? '').toLowerCase()
    const phaseAttr = (el.getAttribute('data-phase') ?? '').toLowerCase()
    const text = (el.textContent ?? '').toLowerCase()
    return phases.some(p => attr === p || phaseAttr === p || text.includes(p))
  }, allowed), { timeout }).toBe(true)
}

async function enterPlay(page: Page) {
  await page.bringToFront()
  if ((await snapshot(page)).active) return
  const cue = page.getByRole('button', { name: /Click to (begin|resume) playing/i })
  if (await cue.isVisible()) {
    await cue.click()
  } else {
    await page.locator('#game').click({ position: { x: 720, y: 450 } })
  }
  await page.waitForFunction(
    () => (window as unknown as { calyxSnapshot(): GuestSnapshot }).calyxSnapshot().active,
    undefined,
    { polling: 50, timeout: 10_000 },
  )
}

async function lookToward(page: Page, targetYaw: number) {
  await enterPlay(page)
  const locked = await page.evaluate(() => document.pointerLockElement === document.getElementById('game'))
  for (let attempt = 0; attempt < 6; attempt++) {
    const { cameraYaw } = await snapshot(page)
    const delta = wrapAngle(cameraYaw - targetYaw)
    if (Math.abs(delta) < 0.04) return
    const movementX = Math.round(delta / 0.0023)
    if (locked) {
      await page.evaluate(dx => {
        document.dispatchEvent(new MouseEvent('mousemove', { movementX: dx }))
      }, movementX)
      await page.waitForFunction(
        yaw => {
          const cur = (window as unknown as { calyxSnapshot(): GuestSnapshot }).calyxSnapshot().cameraYaw
          let diff = (cur - yaw + Math.PI) % (Math.PI * 2)
          if (diff < 0) diff += Math.PI * 2
          return Math.abs(diff - Math.PI) < 0.04
        },
        targetYaw,
        { polling: 50, timeout: 5_000 },
      )
      return
    }
    const step = Math.max(-320, Math.min(320, movementX))
    await page.mouse.move(720, 450)
    await page.mouse.down()
    await page.mouse.move(720 + step, 450, { steps: 6 })
    await page.mouse.up()
  }
}

async function waitForPeerNear(
  observer: Page,
  peerId: string,
  target: { x: number; z: number },
  tolerance = 0.85,
) {
  await expect.poll(async () => {
    const remote = (await snapshot(observer)).network?.peers.find(p => p.id === peerId)
    if (!remote?.online) return 'absent'
    const metres = Math.hypot(remote.x - target.x, remote.z - target.z)
    if (metres < tolerance && remote.speed < 0.35) return 'settled'
    return { name: remote.name, metres, speed: remote.speed, x: remote.x, z: remote.z,
      expectedX: target.x, expectedZ: target.z }
  }, { intervals: [80, 160, 250], timeout: 15_000 }).toBe('settled')
}

async function openChatInput(page: Page) {
  await page.bringToFront()
  const chatInput = page.getByRole('textbox', { name: 'Chat message' })
  if (await chatInput.isVisible()) {
    const focused = await chatInput.evaluate(el => document.activeElement === el)
    if (!focused) await chatInput.click()
  } else {
    await enterPlay(page)
    await page.keyboard.press('Enter')
  }
  await expect(chatInput).toBeVisible()
  await expect(chatInput).toBeFocused()
  return chatInput
}

async function sendChat(page: Page, text: string) {
  const chatInput = await openChatInput(page)
  await chatInput.fill('')
  await page.keyboard.type(text, { delay: 12 })
  await page.keyboard.press('Enter')
}

test('three guests sync movement, sprint, roll, nameplates, chat, leave, and reconnect under 100ms lag', async ({ browser }, info) => {
  const sessions: GuestSession[] = []
  try {
    const { guest: alice, link: aliceLink } = await openGuest(browser, 'Alice', { party: 'Reach', withLinkControl: true })
    sessions.push(alice)
    const { guest: bram } = await openGuest(browser, 'Bram', { party: 'Reach' })
    sessions.push(bram)
    const { guest: cora } = await openGuest(browser, 'Cora')
    sessions.push(cora)

    // 1. All three guests connect online with distinct server identities, correct parties, and separated spawns.
    for (const guest of sessions) {
      await expectConnectionPhase(guest.page, 'online')
      await guest.page.waitForFunction(
        () => (window as unknown as { calyxSnapshot(): GuestSnapshot }).calyxSnapshot().network?.peers.length === 2,
        undefined,
        { polling: 50, timeout: 15_000 },
      )
    }

    const [a0, b0, c0] = await Promise.all(sessions.map(s => snapshot(s.page)))
    const aliceId = a0.network!.selfId
    const bramId = b0.network!.selfId
    const coraId = c0.network!.selfId

    expect(aliceId).toBeTruthy()
    expect(new Set([aliceId, bramId, coraId]).size).toBe(3)
    expect(a0.network!.party.toLowerCase()).toBe('reach')
    expect(b0.network!.party.toLowerCase()).toBe('reach')
    expect(c0.network!.party).toBe('')
    expect(a0.network!.peers.every(p => p.id !== aliceId)).toBe(true)
    expect(Math.hypot(a0.x - b0.x, a0.z - b0.z)).toBeGreaterThan(0.5)
    expect(Math.hypot(a0.x - c0.x, a0.z - c0.z)).toBeGreaterThan(0.5)
    expect(Math.hypot(b0.x - c0.x, b0.z - c0.z)).toBeGreaterThan(0.5)

    // 2. Bram jogs, sprints, and dodge-rolls forward down the meadow trail; Alice and Cora observe it at 100ms RTT.
    await enterPlay(bram.page)
    const aliceSawSprint = alice.page.waitForFunction(
      id => {
        const peer = (window as unknown as { calyxSnapshot(): GuestSnapshot })
          .calyxSnapshot().network?.peers.find(p => p.id === id)
        return !!peer && peer.speed > 5.2
      },
      bramId,
      { polling: 50, timeout: 15_000 },
    )

    await bram.page.keyboard.down('w')
    try {
      await bram.page.waitForFunction(
        z => (window as unknown as { calyxSnapshot(): GuestSnapshot }).calyxSnapshot().z < z - 1.2,
        b0.z,
        { polling: 50, timeout: 8_000 },
      )
      await bram.page.keyboard.down('Shift')
      try {
        await bram.page.waitForFunction(
          () => {
            const s = (window as unknown as { calyxSnapshot(): GuestSnapshot }).calyxSnapshot()
            return s.speed > 6.0 && s.stamina < 100
          },
          undefined,
          { polling: 50, timeout: 8_000 },
        )
        await aliceSawSprint
      } finally {
        await bram.page.keyboard.up('Shift')
      }

      const aliceSawRoll = alice.page.waitForFunction(
        id => {
          const peer = (window as unknown as { calyxSnapshot(): GuestSnapshot })
            .calyxSnapshot().network?.peers.find(p => p.id === id)
          return !!peer && peer.roll >= 0
        },
        bramId,
        { polling: 50, timeout: 15_000 },
      )
      await bram.page.keyboard.press('Space')
      await bram.page.waitForFunction(
        () => (window as unknown as { calyxSnapshot(): GuestSnapshot }).calyxSnapshot().roll >= 0,
        undefined,
        { polling: 30, timeout: 5_000 },
      )
      await aliceSawRoll
    } finally {
      await bram.page.keyboard.up('w')
    }
    await bram.page.waitForFunction(
      () => (window as unknown as { calyxSnapshot(): GuestSnapshot }).calyxSnapshot().speed < 0.05,
      undefined,
      { polling: 50, timeout: 8_000 },
    )
    const bramMoved = await snapshot(bram.page)
    expect(Math.hypot(bramMoved.x - b0.x, bramMoved.z - b0.z)).toBeGreaterThan(3.5)
    await Promise.all([
      waitForPeerNear(alice.page, bramId, bramMoved),
      waitForPeerNear(cora.page, bramId, bramMoved),
    ])

    // 3. Cora stays on the east side of the trail so she doesn't hide Bram behind her.
    await enterPlay(cora.page)
    await cora.page.keyboard.down('w')
    try {
      await cora.page.waitForFunction(
        start => {
          const s = (window as unknown as { calyxSnapshot(): GuestSnapshot }).calyxSnapshot()
          return Math.hypot(s.x - start.x, s.z - start.z) > 3.2
        },
        { x: c0.x, z: c0.z },
        { polling: 50, timeout: 8_000 },
      )
    } finally {
      await cora.page.keyboard.up('w')
    }
    await cora.page.waitForFunction(
      () => (window as unknown as { calyxSnapshot(): GuestSnapshot }).calyxSnapshot().speed < 0.05,
      undefined,
      { polling: 50, timeout: 8_000 },
    )
    const coraMoved = await snapshot(cora.page)
    await Promise.all([
      waitForPeerNear(alice.page, coraId, coraMoved),
      waitForPeerNear(bram.page, coraId, coraMoved),
    ])

    // 4. Alice looks toward Bram & Cora: both remote nameplates are visible, non-interactive, and hide with HUD.
    const midX = (bramMoved.x + coraMoved.x) / 2
    const midZ = (bramMoved.z + coraMoved.z) / 2
    // Leave room for the local Seeker on the left of the shoulder camera.
    await lookToward(alice.page, Math.atan2(-(midX - a0.x), -(midZ - a0.z)) + 0.44)

    const bramPlate = alice.page.locator(`.calyx-nameplate[data-peer-id="${bramId}"]`)
    const coraPlate = alice.page.locator(`.calyx-nameplate[data-peer-id="${coraId}"]`)
    await expect(bramPlate).toBeVisible()
    await expect(coraPlate).toBeVisible()
    await expect(bramPlate).toContainText('Bram')
    await expect(coraPlate).toContainText('Cora')
    await expect(bramPlate).toHaveCSS('pointer-events', 'none')
    await expect(alice.page.locator(`.calyx-nameplate[data-peer-id="${aliceId}"]`)).toHaveCount(0)

    await alice.page.screenshot({ path: info.outputPath('three-guests-meadow.png') })

    await alice.page.keyboard.press('h')
    await expect(bramPlate).toBeHidden()
    await expect(coraPlate).toBeHidden()
    await alice.page.keyboard.press('h')
    await expect(bramPlate).toBeVisible()
    await expect(coraPlate).toBeVisible()

    // 5. Enter while playing opens chat; typing WASD/Space inside chat does not move Alice; /say reaches everyone.
    const beforeTyping = await snapshot(alice.page)
    await alice.page.keyboard.press('Enter')
    const aliceChatInput = alice.page.getByRole('textbox', { name: 'Chat message' })
    await expect(aliceChatInput).toBeVisible()
    await expect(aliceChatInput).toBeFocused()
    await alice.page.waitForFunction(
      () => !(window as unknown as { calyxSnapshot(): GuestSnapshot }).calyxSnapshot().active,
      undefined,
      { polling: 50, timeout: 5_000 },
    )

    const sayText = 'wasd meet by the creek'
    await alice.page.keyboard.type(`/say ${sayText}`, { delay: 20 })
    await expect(aliceChatInput).toHaveValue(new RegExp(sayText))

    const whileTyping = await snapshot(alice.page)
    expect(Math.hypot(whileTyping.x - beforeTyping.x, whileTyping.z - beforeTyping.z)).toBeLessThan(0.05)
    expect(whileTyping.speed).toBeLessThan(0.05)
    expect(whileTyping.roll).toBeLessThan(0)

    await alice.page.keyboard.press('Enter')
    for (const guest of sessions) {
      await expect(guest.page.locator('[data-chat-line]', { hasText: sayText })).toBeVisible()
    }

    // 6. /party stays inside party "Reach" (Alice + Bram) and does not leak to Cora outside the party.
    const partyText = 'reach scouts head north'
    const barrierText = 'open trail check'
    await sendChat(alice.page, `/party ${partyText}`)
    await expect(alice.page.locator('[data-chat-line]', { hasText: partyText })).toBeVisible()
    await expect(bram.page.locator('[data-chat-line]', { hasText: partyText })).toBeVisible()

    // Send a subsequent /say as an ordered delivery barrier before checking Cora never received /party.
    await sendChat(alice.page, `/say ${barrierText}`)
    await expect(cora.page.locator('[data-chat-line]', { hasText: barrierText })).toBeVisible()
    await expect(cora.page.locator('[data-chat-line]', { hasText: partyText })).toHaveCount(0)

    // Cora (outside any party) trying /party does not broadcast to Alice or Bram.
    const soloPartyAttempt = 'cora private attempt'
    const coraSayBarrier = 'cora say check'
    await sendChat(cora.page, `/party ${soloPartyAttempt}`)
    await sendChat(cora.page, `/say ${coraSayBarrier}`)
    await expect(alice.page.locator('[data-chat-line]', { hasText: coraSayBarrier })).toBeVisible()
    await expect(bram.page.locator('[data-chat-line]', { hasText: coraSayBarrier })).toBeVisible()
    await expect(alice.page.locator('[data-chat-line]', { hasText: soloPartyAttempt })).toHaveCount(0)
    await expect(bram.page.locator('[data-chat-line]', { hasText: soloPartyAttempt })).toHaveCount(0)

    // Check Esc exits chat cleanly without moving, and chat stays visible when cursor is released.
    await enterPlay(alice.page)
    await alice.page.keyboard.press('Enter')
    await expect(aliceChatInput).toBeFocused()
    await alice.page.keyboard.type('ww', { delay: 15 })
    await alice.page.keyboard.press('Escape')
    // Returning to play unmounts the composer when pointer capture succeeds.
    await expect(alice.page.locator('input[aria-label="Chat message"]:focus')).toHaveCount(0)
    await expect(alice.page.getByRole('button', { name: 'Click to resume playing' })).toBeVisible()
    const afterEsc = await snapshot(alice.page)
    expect(Math.hypot(afterEsc.x - beforeTyping.x, afterEsc.z - beforeTyping.z)).toBeLessThan(0.05)

    // Release cursor (if active) and confirm chat stays unblocked plus the Players roster lists all guests.
    if (afterEsc.active) {
      await alice.page.keyboard.press('Tab')
      await alice.page.waitForFunction(
        () => !(window as unknown as { calyxSnapshot(): GuestSnapshot }).calyxSnapshot().active,
        undefined,
        { polling: 50, timeout: 5_000 },
      )
    }
    await expect(alice.page.locator('[data-chat-line]', { hasText: barrierText })).toBeVisible()
    await alice.page.screenshot({ path: info.outputPath('sprint-roll-chat.png') })

    const playersButton = alice.page.getByRole('button', { name: 'Players', exact: true })
    await expect(playersButton).toBeVisible()
    await playersButton.click()
    const roster = alice.page.getByRole('region', { name: 'Players roster' })
    await expect(roster.locator('[data-member-id]')).toHaveCount(3)
    await expect(roster.locator(`[data-member-id="${aliceId}"]`)).toContainText('You')
    await expect(roster.getByRole('button', { name: 'Mute Alice' })).toHaveCount(0)
    await roster.getByRole('button', { name: 'Mute Bram', exact: true }).click()
    await alice.page.screenshot({ path: info.outputPath('three-guests-roster.png') })
    const mutedLine = 'meet at the workshop'
    await sendChat(bram.page, '/say ' + mutedLine)
    await expect(cora.page.locator('[data-chat-line]', { hasText: mutedLine })).toBeVisible()
    // A second sender provides a delivery barrier on the muted tab.
    await sendChat(cora.page, '/say see you there')
    await expect(alice.page.locator('[data-chat-line]', { hasText: 'see you there' })).toBeVisible()
    await expect(alice.page.locator('[data-chat-line]', { hasText: mutedLine })).toHaveCount(0)
    await alice.page.bringToFront()
    if (!await roster.isVisible()) await playersButton.click()
    await roster.getByRole('button', { name: 'Unmute Bram', exact: true }).click()
    await roster.getByRole('button', { name: 'Close players' }).click()
    await expect(roster).toHaveCount(0)
    await sendChat(bram.page, '/say ready to head out')
    await expect(alice.page.locator('[data-chat-line]', { hasText: 'ready to head out' })).toBeVisible()

    // 7. Cora leaves; Alice and Bram despawn Cora cleanly.
    await cora.page.close()
    await cora.context.close()
    sessions.splice(sessions.indexOf(cora), 1)

    for (const remaining of [alice, bram]) {
      await remaining.page.waitForFunction(
        leftId => {
          const peers = (window as unknown as { calyxSnapshot(): GuestSnapshot }).calyxSnapshot().network?.peers ?? []
          return peers.length === 1 && peers.every(p => p.id !== leftId)
        },
        coraId,
        { polling: 50, timeout: 20_000 },
      )
      await expect(remaining.page.locator(`.calyx-nameplate[data-peer-id="${coraId}"]`)).toHaveCount(0)
    }

    // 8. Move Alice away from spawn, then simulate a network outage and reconnect without duplicates.
    await enterPlay(alice.page)
    await alice.page.keyboard.down('w')
    try {
      await alice.page.waitForFunction(
        start => {
          const s = (window as unknown as { calyxSnapshot(): GuestSnapshot }).calyxSnapshot()
          return Math.hypot(s.x - start.x, s.z - start.z) > 2.6
        },
        { x: beforeTyping.x, z: beforeTyping.z },
        { polling: 50, timeout: 8_000 },
      )
    } finally {
      await alice.page.keyboard.up('w')
    }
    await alice.page.waitForFunction(
      () => (window as unknown as { calyxSnapshot(): GuestSnapshot }).calyxSnapshot().speed < 0.05,
      undefined,
      { polling: 50, timeout: 8_000 },
    )
    const aliceBeforeDrop = await snapshot(alice.page)
    await waitForPeerNear(bram.page, aliceId, aliceBeforeDrop)

    await aliceLink!.drop()
    await expectConnectionPhase(alice.page, ['reconnecting', 'disconnected'], 15_000)
    await alice.page.screenshot({ path: info.outputPath('alice-reconnecting.png') })

    // Bram sees Alice drop out of active remotes during the outage.
    await bram.page.waitForFunction(
      () => (window as unknown as { calyxSnapshot(): GuestSnapshot }).calyxSnapshot().network?.peers.length === 0,
      undefined,
      { polling: 50, timeout: 15_000 },
    )
    await expect(bram.page.locator(`.calyx-nameplate[data-peer-id="${aliceId}"]`)).toHaveCount(0)

    // Restore link within the server's ~12s reconnection window.
    aliceLink!.restore()
    await expect.poll(async () => {
      const phase = (await snapshot(alice.page)).network?.phase
      if (phase === 'disconnected') {
        const reconnectButton = alice.page.getByRole('button', { name: 'Reconnect' })
        if (await reconnectButton.isVisible()) await reconnectButton.click()
      }
      return phase
    }, { intervals: [150, 250, 500], timeout: 20_000 }).toBe('online')
    await expectConnectionPhase(alice.page, 'online', 10_000)
    aliceLink!.clearOutageWindow()

    const aliceReconnected = await snapshot(alice.page)
    expect(aliceReconnected.network!.selfId).toBe(aliceId)
    expect(Math.hypot(aliceReconnected.x - aliceBeforeDrop.x, aliceReconnected.z - aliceBeforeDrop.z)).toBeLessThan(1.0)
    await alice.page.waitForFunction(
      id => {
        const peers = (window as unknown as { calyxSnapshot(): GuestSnapshot }).calyxSnapshot().network?.peers ?? []
        return peers.length === 1 && peers[0]!.id === id && peers[0]!.online
      },
      bramId,
      { polling: 50, timeout: 15_000 },
    )

    // Bram sees exactly one Alice (no duplicate peer or nameplate).
    await bram.page.waitForFunction(
      id => {
        const peers = (window as unknown as { calyxSnapshot(): GuestSnapshot }).calyxSnapshot().network?.peers ?? []
        return peers.length === 1 && peers[0]!.id === id && peers[0]!.online
      },
      aliceId,
      { polling: 50, timeout: 15_000 },
    )
    await expect(bram.page.locator('.calyx-nameplate')).toHaveCount(1)
    await expect(alice.page.locator('.calyx-nameplate')).toHaveCount(1)

    // Post-reconnect movement and chat continue syncing cleanly.
    await enterPlay(alice.page)
    await alice.page.keyboard.down('d')
    try {
      await alice.page.waitForFunction(
        start => {
          const s = (window as unknown as { calyxSnapshot(): GuestSnapshot }).calyxSnapshot()
          return Math.hypot(s.x - start.x, s.z - start.z) > 1.6
        },
        { x: aliceReconnected.x, z: aliceReconnected.z },
        { polling: 50, timeout: 8_000 },
      )
    } finally {
      await alice.page.keyboard.up('d')
    }
    await alice.page.waitForFunction(
      () => (window as unknown as { calyxSnapshot(): GuestSnapshot }).calyxSnapshot().speed < 0.05,
      undefined,
      { polling: 50, timeout: 8_000 },
    )
    const aliceAfterMove = await snapshot(alice.page)
    await waitForPeerNear(bram.page, aliceId, aliceAfterMove)

    const rejoinedText = 'reconnected and moving'
    await sendChat(alice.page, `/say ${rejoinedText}`)
    await expect(bram.page.locator('[data-chat-line]', { hasText: rejoinedText })).toBeVisible()

    // Frame Alice from Bram's camera to capture the clean two-guest post-reconnect state.
    const bramNow = await snapshot(bram.page)
    await lookToward(bram.page, Math.atan2(-(aliceAfterMove.x - bramNow.x), -(aliceAfterMove.z - bramNow.z)))
    await expect(bram.page.locator(`.calyx-nameplate[data-peer-id="${aliceId}"]`)).toBeVisible()
    await bram.page.screenshot({ path: info.outputPath('bram-after-reconnect.png') })

    for (const guest of [alice, bram]) {
      expect(guest.pageErrors).toEqual([])
      expect(guest.consoleErrors).toEqual([])
    }
    expect(cora.pageErrors).toEqual([])
    expect(cora.consoleErrors).toEqual([])
  } finally {
    await Promise.all(sessions.map(s => s.context.close().catch(() => {})))
  }
})
