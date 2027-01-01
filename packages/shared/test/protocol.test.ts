import assert from 'node:assert/strict'
import { describe, it } from 'node:test'
import {
  CHAT_LIMIT,
  chatText,
  guestName,
  INPUTS_PER_TICK,
  isInputFrame,
  MAX_GUESTS,
  partyName,
  WORLD_HZ,
  WORLD_ROOM,
  type ChatChannel,
  type ChatLine,
  type InputFrame,
  type Member,
  type MovementCheckpoint,
  type OutfitBits,
  type Peer,
  type Phase,
  type SelfSync,
  type SessionView,
} from '../src'

const BIDI_CONTROLS = [
  '\u061C', // ARABIC LETTER MARK
  '\u200E', // LEFT-TO-RIGHT MARK
  '\u200F', // RIGHT-TO-LEFT MARK
  '\u202A', // LEFT-TO-RIGHT EMBEDDING
  '\u202B', // RIGHT-TO-LEFT EMBEDDING
  '\u202C', // POP DIRECTIONAL FORMATTING
  '\u202D', // LEFT-TO-RIGHT OVERRIDE
  '\u202E', // RIGHT-TO-LEFT OVERRIDE
  '\u2066', // LEFT-TO-RIGHT ISOLATE
  '\u2067', // RIGHT-TO-LEFT ISOLATE
  '\u2068', // FIRST STRONG ISOLATE
  '\u2069', // POP DIRECTIONAL ISOLATE
] as const

const CONTROL_CHARS = [
  '\u0000', // NUL
  '\u0007', // BEL
  '\u0008', // BS
  '\t',     // TAB (0x09)
  '\n',     // LF (0x0A)
  '\u000B', // VT
  '\u000C', // FF
  '\r',     // CR (0x0D)
  '\u001B', // ESC
  '\u001F', // US
  '\u007F', // DEL
  '\u0080', // PAD (C1)
  '\u0085', // NEL (C1)
  '\u009F', // APC (C1)
  '\u2028', // LINE SEPARATOR
  '\u2029', // PARAGRAPH SEPARATOR
] as const

const VALID_FRAME: InputFrame = {
  x: 0,
  z: 0,
  cameraYaw: 0,
  sprint: false,
  jump: false,
  dodge: false,
  seq: 1,
}

describe('Protocol constants and typed contract exports', () => {
  it('exports the exact Part 2 protocol constants', () => {
    assert.equal(WORLD_HZ, 20)
    assert.equal(INPUTS_PER_TICK, 3)
    assert.equal(MAX_GUESTS, 20)
    assert.equal(CHAT_LIMIT, 200)
    assert.equal(WORLD_ROOM, 'world')
  })

  it('supports all contract message and session shapes', () => {
    const outfit: OutfitBits = { crown: true, guards: false }
    const checkpoint: MovementCheckpoint = {
      x: 1,
      y: 2,
      z: 3,
      yaw: 0.5,
      speed: 4.5,
      verticalSpeed: 0,
      grounded: true,
      roll: -1,
      stamina: 85,
      bodyX: 1,
      bodyY: 2.91,
      bodyZ: 3,
      vx: 0,
      vy: 0,
      vz: -4.5,
      coyoteTimer: 0.1,
      jumpBufferTimer: 0,
      dodgeBufferTimer: 0,
      rolling: false,
      rollElapsed: 0,
      rollDirX: 0,
      rollDirZ: -1,
      staminaRegenDelay: 0,
      exhausted: false,
      groundedHelpersEnabled: true,
    }
    const peer: Peer = {
      id: 'sess-1',
      name: 'Alice',
      online: true,
      x: 1,
      y: 2,
      z: 3,
      yaw: 0.5,
      speed: 4.5,
      verticalSpeed: 0,
      grounded: true,
      roll: -1,
      stamina: 85,
      crown: true,
      guards: false,
    }
    const selfSync: SelfSync = {
      id: 'sess-1',
      tick: 42,
      epoch: 1,
      ack: 126,
      state: checkpoint,
      outfit,
    }
    const channel: ChatChannel = 'party'
    const line: ChatLine = {
      id: 1,
      from: 'sess-1',
      name: 'Alice',
      channel,
      text: 'Ready at the bridge',
    }
    const phase: Phase = 'online'
    const member: Member = { id: 'sess-1', name: 'Alice', online: true }
    const view: SessionView = {
      phase,
      selfId: 'sess-1',
      members: [member],
      party: 'Sunreach',
      notice: '',
    }

    assert.equal(peer.id, selfSync.id)
    assert.equal(line.channel, 'party')
    assert.equal(view.members.length, 1)
  })
})

describe('Text normalizers: guestName, partyName, chatText', () => {
  for (const [label, fn, maxLen] of [
    ['guestName', guestName, 20],
    ['partyName', partyName, 20],
    ['chatText', chatText, CHAT_LIMIT],
  ] as const) {
    describe(label, () => {
      it('rejects non-strings and empty or whitespace-only strings', () => {
        for (const bad of [null, undefined, 0, 42, true, false, {}, [], Symbol('x'), '', '   ', '\u00A0\u2002\u2003\u3000']) {
          assert.equal(fn(bad), '', `${label} should reject ${String(bad)}`)
        }
      })

      it('trims outer spaces and collapses internal space runs including Unicode Zs spaces', () => {
        assert.equal(fn('  Alice  '), 'Alice')
        assert.equal(fn('  Sunreach   Ridge  '), 'Sunreach Ridge')
        assert.equal(fn('A\u00A0\u00A0B\u2003C\u3000D'), 'A B C D')
        assert.equal(fn('  Calyx-01_OK!  '), 'Calyx-01_OK!')
        assert.equal(fn('  Élodie  森  '), 'Élodie 森')
      })

      it(`enforces max length ${maxLen} after trimming and collapsing`, () => {
        const exact = 'a'.repeat(maxLen)
        assert.equal(fn(exact), exact)
        assert.equal(fn(`   ${exact}   `), exact)
        assert.equal(fn(`${'a'.repeat(maxLen - 2)}   b`), `${'a'.repeat(maxLen - 2)} b`)
        assert.equal(fn('a'.repeat(maxLen + 1)), '')
        assert.equal(fn(`  ${'a'.repeat(maxLen + 1)}  `), '')
      })

      it('disallows all C0/DEL/C1 control characters and line/paragraph separators', () => {
        for (const ctrl of CONTROL_CHARS) {
          assert.equal(fn(`hello${ctrl}world`), '', `${label} must reject U+${ctrl.codePointAt(0)!.toString(16)}`)
          assert.equal(fn(`${ctrl}hello`), '', `${label} must reject leading control`)
          assert.equal(fn(`hello${ctrl}`), '', `${label} must reject trailing control`)
        }
        assert.equal(fn('line1\r\nline2'), '')
      })

      it('disallows all Unicode bidi control characters', () => {
        for (const bidi of BIDI_CONTROLS) {
          assert.equal(fn(`Al${bidi}ice`), '', `${label} must reject bidi U+${bidi.codePointAt(0)!.toString(16)}`)
          assert.equal(fn(`${bidi}Alice`), '', `${label} must reject leading bidi`)
          assert.equal(fn(`Alice${bidi}`), '', `${label} must reject trailing bidi`)
        }
      })
    })
  }

  it('distinguishes name max length (20) from chat max length (200)', () => {
    const fiftyChars = 'x'.repeat(50)
    assert.equal(guestName(fiftyChars), '')
    assert.equal(partyName(fiftyChars), '')
    assert.equal(chatText(fiftyChars), fiftyChars)
  })
})

describe('isInputFrame validation', () => {
  it('accepts legitimate idle, cardinal, normalized diagonal, walk, and large-yaw frames', () => {
    assert.equal(isInputFrame(VALID_FRAME), true)
    assert.equal(isInputFrame({ ...VALID_FRAME, x: 1, z: 0, sprint: true, seq: 2 }), true)
    assert.equal(isInputFrame({ ...VALID_FRAME, x: -1, z: 0, jump: true, seq: 3 }), true)
    assert.equal(isInputFrame({ ...VALID_FRAME, x: 0, z: -1, dodge: true, seq: 4 }), true)
    assert.equal(isInputFrame({ ...VALID_FRAME, x: Math.SQRT1_2, z: -Math.SQRT1_2, seq: 5 }), true)
    assert.equal(isInputFrame({ ...VALID_FRAME, x: -Math.SQRT1_2, z: Math.SQRT1_2, seq: 6 }), true)
    // Walk/analog sub-unit inputs
    assert.equal(isInputFrame({ ...VALID_FRAME, x: 0.25, z: -0.25, seq: 7 }), true)
    // Up to 1.001 normalized magnitude tolerance
    assert.equal(isInputFrame({ ...VALID_FRAME, x: 1.001, z: 0, seq: 8 }), true)
    assert.equal(isInputFrame({ ...VALID_FRAME, x: 0, z: -1.001, seq: 9 }), true)
    assert.equal(isInputFrame({ ...VALID_FRAME, x: 0.7078, z: 0.7078, seq: 10 }), true)
    // Unrestricted finite cameraYaw (unwrapped or wrapped)
    assert.equal(isInputFrame({ ...VALID_FRAME, cameraYaw: Math.PI, seq: 11 }), true)
    assert.equal(isInputFrame({ ...VALID_FRAME, cameraYaw: -Math.PI, seq: 12 }), true)
    assert.equal(isInputFrame({ ...VALID_FRAME, cameraYaw: 1234.567, seq: 13 }), true)
    assert.equal(isInputFrame({ ...VALID_FRAME, cameraYaw: -98765.432, seq: 14 }), true)
    // Max safe integer seq
    assert.equal(isInputFrame({ ...VALID_FRAME, seq: Number.MAX_SAFE_INTEGER }), true)
  })

  it('rejects non-objects, arrays, and missing fields', () => {
    for (const bad of [null, undefined, 0, 'frame', true, [], {}]) {
      assert.equal(isInputFrame(bad), false)
    }
    const keys = Object.keys(VALID_FRAME) as (keyof InputFrame)[]
    for (const key of keys) {
      const partial = { ...VALID_FRAME }
      delete partial[key]
      assert.equal(isInputFrame(partial), false, `missing ${key} must be rejected`)
    }
  })

  it('rejects out-of-range or non-finite x and z axes', () => {
    // Unnormalized diagonal (1, 1) has magnitude ~1.414 > 1.001
    assert.equal(isInputFrame({ ...VALID_FRAME, x: 1, z: 1 }), false)
    assert.equal(isInputFrame({ ...VALID_FRAME, x: -1, z: -1 }), false)
    assert.equal(isInputFrame({ ...VALID_FRAME, x: 1.0011, z: 0 }), false)
    assert.equal(isInputFrame({ ...VALID_FRAME, x: 0, z: -1.002 }), false)
    assert.equal(isInputFrame({ ...VALID_FRAME, x: 0.708, z: 0.708 }), false)
    assert.equal(isInputFrame({ ...VALID_FRAME, x: NaN, z: 0 }), false)
    assert.equal(isInputFrame({ ...VALID_FRAME, x: 0, z: NaN }), false)
    assert.equal(isInputFrame({ ...VALID_FRAME, x: Infinity, z: 0 }), false)
    assert.equal(isInputFrame({ ...VALID_FRAME, x: 0, z: -Infinity }), false)
    assert.equal(isInputFrame({ ...VALID_FRAME, x: '0', z: 0 }), false)
    assert.equal(isInputFrame({ ...VALID_FRAME, x: 0, z: null }), false)
  })

  it('rejects non-finite or non-numeric cameraYaw', () => {
    for (const badYaw of [NaN, Infinity, -Infinity, '0', null, undefined, false]) {
      assert.equal(isInputFrame({ ...VALID_FRAME, cameraYaw: badYaw }), false)
    }
  })

  it('rejects non-boolean action flags', () => {
    for (const flag of ['sprint', 'jump', 'dodge'] as const) {
      for (const bad of [0, 1, 'true', 'false', null, undefined, {}]) {
        assert.equal(isInputFrame({ ...VALID_FRAME, [flag]: bad }), false, `${flag}=${String(bad)} must fail`)
      }
    }
  })

  it('rejects non-positive, fractional, unsafe, or non-numeric seq', () => {
    for (const badSeq of [0, -1, -42, 0.5, 1.5, NaN, Infinity, -Infinity, Number.MAX_SAFE_INTEGER + 1, '1', null, undefined, true]) {
      assert.equal(isInputFrame({ ...VALID_FRAME, seq: badSeq }), false, `seq=${String(badSeq)} must fail`)
    }
  })
})
