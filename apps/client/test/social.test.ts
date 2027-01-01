import assert from 'node:assert/strict'
import test from 'node:test'
import { createHudStore } from '../src/ui/store'
import {
  MAX_CHAT_LINES,
  buildGuestUrl,
  filterVisibleChat,
  parseChatSubmission,
  sanitizeChatText,
  sanitizeGuestName,
  sanitizePartyName,
  sortMembers,
} from '../src/ui/social'
import {
  normalizeSettings,
  type ChatChannel,
  type ChatLine,
  type HudActions,
  type SessionView,
} from '../src/ui/types'

function makeSession(overrides: Partial<SessionView> = {}): SessionView {
  return {
    phase: 'online',
    selfId: 'p-self',
    party: '',
    notice: '',
    members: [
      { id: 'p-self', name: 'Alice', online: true },
      { id: 'p-bob', name: 'Bob', online: true },
      { id: 'p-cara', name: 'Cara', online: false },
    ],
    ...overrides,
  }
}

function makeActions(overrides: Partial<HudActions> = {}): HudActions {
  return {
    play() {},
    release() {},
    reset() {},
    configure() {},
    fit() {},
    turn() {},
    closeFitting() {},
    ...overrides,
  }
}

test('sanitizers match shared protocol rules for whitespace, length, controls and bidi text', () => {
  assert.equal(sanitizeGuestName('  Ada   Lovelace  '), 'Ada Lovelace')
  assert.equal(sanitizeGuestName('   '), '')
  assert.equal(sanitizeGuestName('A'.repeat(21)), '')
  assert.equal(sanitizeGuestName('Ada\nBob'), '')
  assert.equal(sanitizeGuestName('Ada\u202Ebob'), '')
  assert.equal(sanitizePartyName('  Sunreach   Squad '), 'Sunreach Squad')
  assert.equal(sanitizePartyName('P'.repeat(21)), '')
  assert.equal(sanitizeChatText('  hello\u00A0\u00A0world '), 'hello world')
  assert.equal(sanitizeChatText('x'.repeat(201)), '')
  assert.equal(sanitizeChatText('safe\u2066bidi'), '')
})

test('parseChatSubmission handles /say, /party with and without party, and channel switching', () => {
  assert.deepEqual(parseChatSubmission('   ', 'say', ''), { kind: 'empty' })
  assert.deepEqual(parseChatSubmission('hello  clearing', 'say', ''), {
    kind: 'send',
    channel: 'say',
    text: 'hello clearing',
  })
  assert.deepEqual(parseChatSubmission('/say   meet at creek ', 'party', 'Alpha'), {
    kind: 'send',
    channel: 'say',
    text: 'meet at creek',
  })
  assert.deepEqual(parseChatSubmission('/say', 'party', 'Alpha'), {
    kind: 'switch',
    channel: 'say',
  })
  assert.deepEqual(parseChatSubmission('/party', 'say', 'Alpha'), {
    kind: 'switch',
    channel: 'party',
  })
  assert.deepEqual(parseChatSubmission('/PARTY   ready to climb', 'say', 'Alpha'), {
    kind: 'send',
    channel: 'party',
    text: 'ready to climb',
  })

  const noParty = parseChatSubmission('/party hello?', 'say', '')
  assert.equal(noParty.kind, 'error')
  if (noParty.kind === 'error') {
    assert.match(noParty.message, /not in a party/i)
    assert.match(noParty.message, /\?party=Name/)
  }

  const badCmd = parseChatSubmission('/whisper bob hi', 'say', 'Alpha')
  assert.equal(badCmd.kind, 'error')
})

test('buildGuestUrl creates clean same-origin guest and optional party URLs', () => {
  assert.equal(
    buildGuestUrl('http://127.0.0.1:4173/', '  Alice  ', ''),
    'http://127.0.0.1:4173/?guest=Alice',
  )
  assert.equal(
    buildGuestUrl('http://127.0.0.1:4173/?party=Old', 'Alice', 'Sun Team'),
    'http://127.0.0.1:4173/?party=Sun+Team&guest=Alice',
  )
  assert.equal(
    buildGuestUrl('http://127.0.0.1:4173/?party=Old', 'Alice', ''),
    'http://127.0.0.1:4173/?guest=Alice',
  )
  assert.equal(buildGuestUrl('http://127.0.0.1:4173/', '   ', 'Alpha'), null)
  assert.equal(buildGuestUrl('http://127.0.0.1:4173/', 'Alice', 'Bad\u202EParty'), null)
})

test('mute filters strictly by peer id, never mutes self, and caps chat at 60 lines', () => {
  const lines: ChatLine[] = Array.from({ length: 75 }, (_, i) => ({
    id: i + 1,
    from: i % 3 === 0 ? 'p-self' : i % 3 === 1 ? 'p-bob-1' : 'p-bob-2',
    name: i % 3 === 0 ? 'Alice' : 'Bob',
    channel: 'say',
    text: `line ${i + 1}`,
  }))

  const muted = new Set(['p-bob-1', 'p-self'])
  const visible = filterVisibleChat(lines, muted, 'p-self')
  assert.ok(visible.length <= MAX_CHAT_LINES)
  assert.equal(visible.at(-1)?.id, 75)
  assert.equal(visible[0]?.id, 16)
  // p-bob-1 is filtered out, while same-named p-bob-2 and p-self remain visible
  assert.ok(visible.every((line) => line.from !== 'p-bob-1'))
  assert.ok(visible.some((line) => line.from === 'p-bob-2'))
  assert.ok(visible.some((line) => line.from === 'p-self'))

  const sorted = sortMembers(
    [
      { id: 'c', name: 'Cara', online: false },
      { id: 'b', name: 'Bob', online: true },
      { id: 'a', name: 'Alice', online: true },
      { id: 'self', name: 'Zara', online: true },
    ],
    'self',
  )
  assert.deepEqual(
    sorted.map((m) => m.id),
    ['self', 'a', 'b', 'c'],
  )
})

test('store handles typing transitions, Escape restoring play, chat sending, and reconnect', () => {
  const sent: { channel: ChatChannel; text: string }[] = []
  const typingEvents: boolean[] = []
  let playCalls = 0
  let retryCalls = 0

  const store = createHudStore(
    normalizeSettings(),
    makeActions({
      play() {
        playCalls++
        store.getState().applyUpdate({ locked: true })
      },
      release() {
        store.getState().applyUpdate({ locked: false })
      },
      setTyping(typing) {
        typingEvents.push(typing)
        if (typing) store.getState().applyUpdate({ locked: false })
      },
      sendChat(channel, text) {
        sent.push({ channel, text })
      },
      retryConnection() {
        retryCalls++
      },
    }),
  )

  try {
    const api = store.getState()
    assert.equal(api.session, null)
    assert.deepEqual(api.chat, [])

    // Going online and locking into gameplay
    api.applyUpdate({ ready: true, locked: true, session: makeSession({ party: 'Alpha' }) })
    assert.equal(store.getState().locked, true)

    // Opening chat from active play disables gameplay input via setTyping(true)
    store.getState().openChat(true)
    assert.equal(store.getState().chatOpen, true)
    assert.equal(store.getState().locked, false)
    assert.deepEqual(typingEvents, [true])

    // Unrelated yaw/stamina updates do not prematurely close chat
    store.getState().applyUpdate({ yaw: 1.25, stamina: 84 })
    assert.equal(store.getState().chatOpen, true)

    // Escape leaves chat and restores play
    store.getState().closeChat(true)
    assert.equal(store.getState().chatOpen, false)
    assert.equal(store.getState().locked, true)
    assert.equal(playCalls, 1)
    assert.deepEqual(typingEvents, [true, false])

    // Open chat from active play, switch to /party, then send a party message
    store.getState().openChat(true)
    const switchOutcome = store.getState().submitChat('/party')
    assert.deepEqual(switchOutcome, { clearInput: true, keepOpen: true })
    assert.equal(store.getState().chatChannel, 'party')

    const sendOutcome = store.getState().submitChat('meet at terrace')
    assert.deepEqual(sendOutcome, { clearInput: true, keepOpen: false })
    assert.deepEqual(sent, [{ channel: 'party', text: 'meet at terrace' }])
    assert.equal(store.getState().locked, true)
    assert.equal(playCalls, 2)

    // Losing party resets channel to /say and explains /party rejection without sending
    store.getState().applyUpdate({ session: makeSession({ party: '' }) })
    assert.equal(store.getState().chatChannel, 'say')
    store.getState().openChat(false)
    const failParty = store.getState().submitChat('/party anyone?')
    assert.deepEqual(failParty, { clearInput: false, keepOpen: true })
    assert.match(store.getState().chatFeedback, /not in a party/i)
    assert.equal(sent.length, 1)
    store.getState().closeChat(false)

    // Opening chat while unlocked does NOT force play on close
    const playsBefore = playCalls
    store.getState().applyUpdate({ locked: false })
    store.getState().openChat(false)
    store.getState().closeChat(true)
    assert.equal(playCalls, playsBefore)

    // Disconnected state blocks sending and exposes retryConnection
    store.getState().applyUpdate({ session: makeSession({ phase: 'disconnected' }) })
    store.getState().openChat(false)
    const offlineSend = store.getState().submitChat('still here')
    assert.deepEqual(offlineSend, { clearInput: false, keepOpen: true })
    assert.match(store.getState().chatFeedback, /disconnected/i)
    store.getState().retryConnection()
    assert.equal(retryCalls, 1)
  } finally {
    store.getState().cleanup()
  }
})

test('store caps chat at 60 lines, protects self from mute, and ignores muted lines for fade wake', () => {
  const store = createHudStore(normalizeSettings(), makeActions())

  try {
    store.getState().applyUpdate({ ready: true, session: makeSession() })

    // Cannot mute self, can toggle mute for peers by id
    store.getState().toggleMute('p-self')
    assert.equal(store.getState().mutedIds.has('p-self'), false)
    store.getState().toggleMute('p-bob')
    assert.equal(store.getState().mutedIds.has('p-bob'), true)

    // Message from muted peer does not wake chatRecent
    store.getState().applyUpdate({
      chat: [{ id: 1, from: 'p-bob', name: 'Bob', channel: 'say', text: 'spam' }],
    })
    assert.equal(store.getState().chatRecent, false)

    // Message from unmuted peer wakes chatRecent and store caps > 60 lines
    const flood: ChatLine[] = Array.from({ length: 65 }, (_, idx) => ({
      id: idx + 2,
      from: 'p-cara',
      name: 'Cara',
      channel: 'say',
      text: `msg ${idx + 2}`,
    }))
    store.getState().applyUpdate({ chat: flood })
    assert.equal(store.getState().chat.length, MAX_CHAT_LINES)
    assert.equal(store.getState().chat[0]?.id, 7)
    assert.equal(store.getState().chatRecent, true)

    // Idle empty chat update skips rerender when chat is already empty
    store.getState().applyUpdate({ session: null, chat: [] })
    const snap = store.getState()
    store.getState().applyUpdate({ session: null, chat: [] })
    assert.equal(store.getState(), snap)
  } finally {
    store.getState().cleanup()
  }
})
