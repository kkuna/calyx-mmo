import assert from 'node:assert/strict'
import test from 'node:test'
import { REEDBINDER_SITE } from '@calyx/shared/arena'
import type { CombatAction, CombatEvent, CombatEventKind, CombatFighter, CombatFrame, CombatPoint } from '@calyx/shared/combat-types'
import { createAudio } from '../src/engine/audio'
import {
  COMBAT_MAX_DISTANCE,
  COMBAT_REMOTE_SCALE,
  computeCombatSpatial,
  type CombatSpatialResult,
} from '../src/engine/audio/combat'
import { AMBIENCE_CREEK_FILE, AMBIENCE_FOREST_FILE } from '../src/engine/audio/samples'

type ParamEvent =
  | { kind: 'set'; value: number; time: number }
  | { kind: 'linear'; value: number; time: number }
  | { kind: 'exp'; value: number; time: number }
  | { kind: 'target'; value: number; time: number; tau: number }
  | { kind: 'cancel'; time: number }

class MockAudioParam {
  value: number
  readonly events: ParamEvent[] = []
  constructor(initial = 0) { this.value = initial }
  setValueAtTime(value: number, time: number) { this.events.push({ kind: 'set', value, time }); this.value = value; return this }
  linearRampToValueAtTime(value: number, time: number) { this.events.push({ kind: 'linear', value, time }); this.value = value; return this }
  exponentialRampToValueAtTime(value: number, time: number) { this.events.push({ kind: 'exp', value, time }); this.value = value; return this }
  setTargetAtTime(value: number, time: number, tau: number) { this.events.push({ kind: 'target', value, time, tau }); this.value = value; return this }
  cancelScheduledValues(time: number) { this.events.push({ kind: 'cancel', time }); return this }
}

class MockNode {
  readonly connections: unknown[] = []
  disconnected = false
  connect(dest: unknown) { this.connections.push(dest); return dest }
  disconnect() { this.disconnected = true; this.connections.length = 0 }
}

class MockGainNode extends MockNode { readonly gain = new MockAudioParam(1) }
class MockBiquadFilterNode extends MockNode {
  type: BiquadFilterType = 'lowpass'
  readonly frequency = new MockAudioParam(350)
  readonly Q = new MockAudioParam(1)
}
class MockStereoPannerNode extends MockNode { readonly pan = new MockAudioParam(0) }
class MockCompressorNode extends MockNode {
  readonly threshold = new MockAudioParam(-24)
  readonly knee = new MockAudioParam(30)
  readonly ratio = new MockAudioParam(12)
  readonly attack = new MockAudioParam(0.003)
  readonly release = new MockAudioParam(0.25)
}

type TaggedBuffer = AudioBuffer & { readonly file?: string }

class MockBufferSourceNode extends MockNode {
  buffer: TaggedBuffer | null = null
  loop = false
  readonly playbackRate = new MockAudioParam(1)
  onended: (() => void) | null = null
  started = false
  stopped = false
  startTime = 0
  endTime = Infinity

  start(when = 0, _offset?: number, duration?: number) {
    this.started = true
    this.startTime = when
    this.endTime = duration !== undefined
      ? when + duration
      : this.loop ? Infinity : when + (this.buffer?.duration ?? 0.12)
  }

  stop() {
    this.stopped = true
    this.endTime = Infinity
  }
}

class MockOscillatorNode extends MockNode {
  type: OscillatorType = 'sine'
  readonly frequency = new MockAudioParam(440)
  onended: (() => void) | null = null
  started = false
  stopped = false
  startTime = 0
  endTime = Infinity

  start(when = 0) { this.started = true; this.startTime = when }
  stop(when?: number) {
    if (when !== undefined && when > this.startTime) {
      this.endTime = when
    } else {
      this.stopped = true
      this.endTime = Infinity
    }
  }
}

class EventHub {
  readonly listeners = new Map<string, Set<() => void>>()
  addEventListener(type: string, fn: () => void) {
    let set = this.listeners.get(type)
    if (!set) { set = new Set(); this.listeners.set(type, set) }
    set.add(fn)
  }
  removeEventListener(type: string, fn: () => void) {
    this.listeners.get(type)?.delete(fn)
  }
  emit(type: string) {
    for (const fn of [...(this.listeners.get(type) ?? [])]) fn()
  }
  count(type: string) { return this.listeners.get(type)?.size ?? 0 }
}

async function withMockBrowserAudio(
  opts: { loadSamples?: boolean },
  run: (env: {
    getCtx: () => {
      currentTime: number
      state: AudioContextState
      resumeCalls: number
      suspendCalls: number
      sources: MockBufferSourceNode[]
      oscillators: MockOscillatorNode[]
      gains: MockGainNode[]
      advance(dt: number): void
    } | null
    doc: EventHub & { hidden: boolean }
    win: EventHub
    played: (sinceIndex?: number) => { file: string; source: MockBufferSourceNode }[]
  }) => Promise<void> | void,
) {
  const g = globalThis as {
    AudioContext?: typeof AudioContext
    fetch?: typeof fetch
    document?: unknown
    window?: unknown
  }
  const prevAudioContext = g.AudioContext
  const prevFetch = g.fetch
  const prevDocument = g.document
  const prevWindow = g.window

  const doc = Object.assign(new EventHub(), { hidden: false })
  const win = new EventHub()
  let createdCtx: MockAudioContext | null = null

  class MockAudioContext {
    sampleRate = 48000
    currentTime = 1
    state: AudioContextState = 'running'
    destination = new MockGainNode()
    resumeCalls = 0
    suspendCalls = 0
    readonly sources: MockBufferSourceNode[] = []
    readonly oscillators: MockOscillatorNode[] = []
    readonly gains: MockGainNode[] = []

    constructor() { createdCtx = this }
    createBuffer(channels: number, length: number, sampleRate: number) {
      const data = Array.from({ length: channels }, () => new Float32Array(length))
      return {
        numberOfChannels: channels, length, sampleRate, duration: length / sampleRate,
        getChannelData: (ch: number) => data[ch]!,
      } as unknown as AudioBuffer
    }
    createGain() { const n = new MockGainNode(); this.gains.push(n); return n }
    createBiquadFilter() { return new MockBiquadFilterNode() }
    createStereoPanner() { return new MockStereoPannerNode() }
    createDynamicsCompressor() { return new MockCompressorNode() }
    createBufferSource() { const n = new MockBufferSourceNode(); this.sources.push(n); return n }
    createOscillator() { const n = new MockOscillatorNode(); this.oscillators.push(n); return n }
    async decodeAudioData(raw: ArrayBuffer) {
      const file = new TextDecoder().decode(raw)
      return {
        numberOfChannels: 1, length: 5760, sampleRate: 48000, duration: 0.12, file,
        getChannelData: () => new Float32Array(5760),
      } as unknown as TaggedBuffer
    }
    async resume() { this.resumeCalls++; this.state = 'running' }
    async suspend() { this.suspendCalls++; this.state = 'suspended' }
    async close() { this.state = 'closed' }
    advance(dt: number) {
      this.currentTime += dt
      for (const src of this.sources) {
        if (src.started && !src.stopped && src.onended && src.endTime <= this.currentTime) {
          const cb = src.onended; src.onended = null; cb()
        }
      }
      for (const osc of this.oscillators) {
        if (osc.started && !osc.stopped && osc.onended && osc.endTime <= this.currentTime) {
          const cb = osc.onended; osc.onended = null; cb()
        }
      }
    }
  }

  g.AudioContext = MockAudioContext as unknown as typeof AudioContext
  g.document = doc
  g.window = win
  g.fetch = opts.loadSamples === false
    ? (async () => ({ ok: false, async arrayBuffer() { return new ArrayBuffer(0) } }) as Response)
    : (async (input: RequestInfo | URL) => {
        const url = String(input)
        const file = url.slice(url.lastIndexOf('/') + 1)
        const encoded = new TextEncoder().encode(file)
        return {
          ok: true,
          async arrayBuffer() { return encoded.buffer.slice(encoded.byteOffset, encoded.byteOffset + encoded.byteLength) },
        } as Response
      }) as typeof fetch

  try {
    await run({
      getCtx: () => createdCtx,
      doc,
      win,
      played(sinceIndex = 0) {
        assert.ok(createdCtx)
        return createdCtx.sources
          .slice(sinceIndex)
          .filter((s) => s.started && !s.loop && typeof s.buffer?.file === 'string')
          .map((source) => ({ file: source.buffer!.file!, source }))
      },
    })
  } finally {
    g.AudioContext = prevAudioContext
    g.fetch = prevFetch
    g.document = prevDocument
    g.window = prevWindow
  }
}

async function flushMicrotasks() {
  for (let i = 0; i < 6; i++) await Promise.resolve()
}

function makeFighter(id: string, overrides: Partial<CombatFighter> = {}): CombatFighter {
  return {
    id, ack: 1, hp: 100, maxHp: 100, charge: 0, shieldMs: 0, iFramesUntilTick: 0,
    cooldownsMs: [0, 0, 0, 0], weapon: 'spear', action: 'idle',
    progress: 0, durationMs: 0, draw: 0, aiming: false, equipped: true, yaw: 0, pitch: 0,
    ...overrides,
  }
}

function makeEvent(
  id: number,
  kind: CombatEventKind,
  source: string,
  target: string,
  action: CombatAction,
  from: CombatPoint,
  to: CombatPoint,
  critical = false,
): CombatEvent {
  return { id, kind, source, target, action, amount: kind === 'hit' ? 25 : 0, critical, from, to, flightMs: kind === 'arrow' ? 120 : 0 }
}

function makeFrame(tick: number, events: CombatEvent[], overrides?: Partial<CombatFrame>): CombatFrame {
  return {
    tick,
    fighters: [makeFighter('self')],
    target: { hp: 200, maxHp: 300, respawnMs: 0, warningMs: -1, exposedMs: 0 },
    events,
    ...overrides,
  }
}

test('computeCombatSpatial enforces clean distance falloff, remote attenuation, and stereo yaw', () => {
  const out: CombatSpatialResult = { distance: 0, gainScale: 0, pan: 0, cutoffHz: 0, audible: false }

  // Local events always stay full foreground scale with gentle pan cap
  computeCombatSpatial({ x: 10, y: 1, z: 0 }, 0, 0, 0, true, true, false, out)
  assert.equal(out.audible, true)
  assert.equal(out.gainScale, 1)
  assert.ok(out.pan > 0 && out.pan <= 0.32)

  // Remote events beyond COMBAT_MAX_DISTANCE are silent
  computeCombatSpatial({ x: COMBAT_MAX_DISTANCE, y: 1, z: 0 }, 0, 0, 0, true, false, false, out)
  assert.equal(out.audible, false)
  assert.equal(out.gainScale, 0)

  // Monotonic falloff & darkening with distance, attenuated by COMBAT_REMOTE_SCALE
  let prevGain = Infinity
  let prevCutoff = Infinity
  for (const d of [1, 3, 6, 10, 14]) {
    computeCombatSpatial({ x: d, y: 1, z: 0 }, 0, 0, 0, true, false, false, out)
    assert.equal(out.audible, true)
    assert.ok(out.gainScale <= COMBAT_REMOTE_SCALE)
    assert.ok(out.gainScale < prevGain)
    assert.ok(out.cutoffHz < prevCutoff)
    prevGain = out.gainScale
    prevCutoff = out.cutoffHz
  }

  // Stereo pan convention: +X is right at yaw=0, left at yaw=PI
  computeCombatSpatial({ x: 6, y: 1, z: 0 }, 0, 0, 0, true, false, false, out)
  const rightPan = out.pan
  assert.ok(rightPan > 0.5)
  computeCombatSpatial({ x: 6, y: 1, z: 0 }, 0, 0, Math.PI, true, false, false, out)
  assert.ok(Math.abs(out.pan + rightPan) < 1e-9)
})

test('real release on blur, hidden tab, and pagehide prevents inactive-tab double audio', async () => {
  await withMockBrowserAudio({ loadSamples: true }, async (env) => {
    const audio = createAudio({ points: [], halfWidths: [] })

    // 1. Hidden tab cannot create or activate AudioContext
    env.doc.hidden = true
    audio.setActive(true)
    assert.equal(env.getCtx(), null, 'must not create AudioContext while tab is hidden')

    // 2. Visible tab activates cleanly
    env.doc.hidden = false
    audio.setActive(true)
    await flushMicrotasks()
    const ctx = env.getCtx()!
    assert.ok(ctx)
    assert.equal(ctx.state, 'running')

    // 3. Window blur performs a real release: stops scheduling new sounds and does not auto-resume on focus
    const beforeBlurMark = ctx.sources.length
    audio.footstep(-1, 5, false, false, 0)
    assert.equal(env.played(beforeBlurMark).length, 1)

    env.win.emit('blur')
    const afterBlurMark = ctx.sources.length
    ctx.advance(0.4)
    audio.update(0.4, 5, true, -1, 0, false, false, 0)
    audio.footstep(1, 5, false, false, 0)
    audio.combat(makeFrame(1, [makeEvent(1, 'hit', 'self', 'dummy', 'thrust1', { x: 0, y: 1, z: 0 }, { x: 0, y: 1, z: -2 })]), 'self')
    assert.equal(env.played(afterBlurMark).length, 0, 'blurred window must not play new sounds')

    // Returning focus alone must NOT auto-resume without explicit setActive(true)
    env.win.emit('focus')
    for (let i = 0; i < 4; i++) {
      ctx.advance(0.1)
      audio.update(0.1, 5, true, -1, 0, false, false, 0)
    }
    audio.footstep(-1, 5, false, false, 0)
    assert.equal(env.played(afterBlurMark).length, 0, 'focus without explicit setActive(true) must remain released')

    // Explicit gesture re-activates cleanly
    audio.setActive(true)
    const resumedMark = ctx.sources.length
    audio.footstep(-1, 5, false, false, 0)
    assert.equal(env.played(resumedMark).length, 1)

    // 4. Tab hidden immediately zeroes master gain, stops active one-shots, and suspends synchronously
    const activeBeforeHide = env.played(resumedMark)[0]!.source
    const suspendsBefore = ctx.suspendCalls
    env.doc.hidden = true
    env.doc.emit('visibilitychange')
    assert.equal(activeBeforeHide.stopped, true, 'active one-shots must stop immediately when tab hides')
    assert.equal(ctx.suspendCalls, suspendsBefore + 1, 'hidden tab must suspend immediately without waiting on throttled timers')
    assert.equal(ctx.state, 'suspended')

    // Returning visible without setActive(true) stays silent and suspended
    const resumesBeforeUnhide = ctx.resumeCalls
    env.doc.hidden = false
    env.doc.emit('visibilitychange')
    assert.equal(ctx.resumeCalls, resumesBeforeUnhide)
    assert.equal(ctx.state, 'suspended')

    // 5. pagehide also immediately suspends
    audio.setActive(true)
    assert.equal(ctx.state, 'running')
    env.win.emit('pagehide')
    assert.equal(ctx.state, 'suspended')

    // 6. dispose removes all document and window listeners cleanly
    audio.dispose()
    assert.equal(env.doc.count('visibilitychange'), 0)
    assert.equal(env.win.count('blur'), 0)
    assert.equal(env.win.count('focus'), 0)
    assert.equal(env.win.count('pagehide'), 0)
  })
})

test('footstep cooldown prevents rapid drumming while preserving normal strides', async () => {
  await withMockBrowserAudio({ loadSamples: true }, async (env) => {
    const audio = createAudio({ points: [], halfWidths: [] })
    audio.setActive(true)
    await flushMicrotasks()
    const ctx = env.getCtx()!

    const tick = (dt: number) => {
      ctx.advance(dt)
      audio.update(dt, 7.2, true, -1, 0, false, false, 0)
    }
    tick(1 / 60)

    const mark = ctx.sources.length
    // Rapid jitter triggers 50ms apart (must not drum)
    audio.footstep(-1, 7.2, false, false, 0)
    tick(0.05)
    audio.footstep(1, 7.2, false, false, 0)
    tick(0.05)
    audio.footstep(-1, 7.2, false, false, 0)
    tick(0.05)
    audio.footstep(1, 7.2, false, false, 0)
    assert.equal(env.played(mark).filter(p => p.file.startsWith('step_grass_')).length, 1, 'rapid <220ms jitter must collapse to one step')

    // Normal sprint stride ~260ms later plays cleanly
    for (let i = 0; i < 3; i++) tick(0.09)
    audio.footstep(1, 7.2, false, false, 0)
    assert.equal(env.played(mark).filter(p => p.file.startsWith('step_grass_')).length, 2)

    audio.dispose()
  })
})

test('ambient focus priority ducks overlapping creek and forest beds near the Reedbinder and during combat', async () => {
  await withMockBrowserAudio({ loadSamples: true }, async (env) => {
    const audio = createAudio({
      points: [
        { x: REEDBINDER_SITE.x, z: REEDBINDER_SITE.z - 12 },
        { x: REEDBINDER_SITE.x, z: REEDBINDER_SITE.z + 12 },
      ],
      halfWidths: [2, 2],
    })
    audio.setActive(true)
    await flushMicrotasks()
    const ctx = env.getCtx()!

    const creekSrc = ctx.sources.find(s => s.buffer?.file === AMBIENCE_CREEK_FILE)!
    const creekGain = (creekSrc.connections[0] as MockBiquadFilterNode).connections[0] as MockGainNode
    const forestSrc = ctx.sources.find(s => s.buffer?.file === AMBIENCE_FOREST_FILE)!
    const forestHp = forestSrc.connections[0] as MockBiquadFilterNode
    const forestLp = forestHp.connections[0] as MockBiquadFilterNode
    const forestGain = forestLp.connections[0] as MockGainNode
    const ambienceBus = forestGain.connections[0] as MockGainNode

    // Standing by the creek far from Reedbinder: creek is un-ducked focus, forest is tucked
    ctx.advance(0.1)
    audio.listen(REEDBINDER_SITE.x, REEDBINDER_SITE.z - 15, 0, 0, 0)
    const creekSoloLevel = creekGain.gain.value
    assert.ok(creekSoloLevel > 0.2)

    // Standing right beside the Reedbinder on the creek bank: creek ducks beneath Reedbinder focus
    ctx.advance(0.1)
    audio.listen(REEDBINDER_SITE.x, REEDBINDER_SITE.z, 0, 0.9, 0.5)
    const creekDuckedLevel = creekGain.gain.value
    assert.ok(creekDuckedLevel < creekSoloLevel * 0.75, `expected creek (${creekDuckedLevel}) to duck below solo (${creekSoloLevel}) near Reedbinder`)
    assert.ok(forestGain.gain.value < 0.3, 'forest bed should tuck gently when close spatial ambience is active')

    // Local combat event ducks ambienceBus smoothly and releases after quiet period
    const ambienceBeforeCombat = ambienceBus.gain.value
    ctx.advance(0.1)
    audio.combat(makeFrame(1, [
      makeEvent(10, 'hit', 'self', 'dummy', 'thrust3', { x: 0, y: 1, z: 0 }, { x: -4.2, y: 1.4, z: 5.4 }, true),
    ]), 'self')
    assert.ok(ambienceBus.gain.value < ambienceBeforeCombat * 0.8, 'ambienceBus should duck during foreground combat')

    // After combat quiets (>1.6s), ambienceBus releases back to baseline
    ctx.advance(2.0)
    audio.listen(REEDBINDER_SITE.x, REEDBINDER_SITE.z, 0, 0, 0)
    assert.ok(ambienceBus.gain.value > ambienceBeforeCombat * 0.95, 'ambienceBus should release once combat quiets')

    audio.dispose()
  })
})

test('combat(frame, selfId) layers bundled samples, deduplicates IDs, caps crowds, and handles draw/warning edges', async () => {
  await withMockBrowserAudio({ loadSamples: true }, async (env) => {
    const audio = createAudio({ points: [], halfWidths: [] })
    audio.setActive(true)
    await flushMicrotasks()
    const ctx = env.getCtx()!

    const selfPos = { x: -2.2, y: 1.4, z: 7.4 }
    const dummyPos = { x: -4.2, y: 1.5, z: 5.4 }
    audio.listen(selfPos.x, selfPos.z, 0.3, 0, 0)

    // 1. All CombatEventKinds play layered bundled recordings and never throw
    const cases: [CombatEventKind, CombatAction, boolean][] = [
      ['swap', 'swap', false],
      ['guard', 'guard', false],
      ['swing', 'thrust1', false],
      ['hit', 'thrust3', true],
      ['miss', 'thrust1', false],
      ['arrow', 'fire', false],
      ['arrow', 'frost', false],
      ['arrow', 'tear', false],
      ['arrow', 'volley', false],
      ['skill', 'lunge', false],
      ['skill', 'taunt', false],
      ['skill', 'slam', false],
      ['skill', 'dome', false],
      ['pulse', 'slam', false],
      ['block', 'guard', false],
      ['evade', 'slam', false],
      ['hurt', 'slam', false],
      ['down', 'thrust3', false],
      ['reset', 'idle', false],
    ]
    let nextId = 1
    let tick = 1
    for (const [kind, action, crit] of cases) {
      ctx.advance(0.4)
      const mark = ctx.sources.length
      const src = kind === 'pulse' || kind === 'block' || kind === 'evade' || kind === 'hurt' || kind === 'reset' ? 'dummy' : 'self'
      const tgt = kind === 'block' || kind === 'evade' || kind === 'hurt' ? 'self' : 'dummy'
      audio.combat(makeFrame(tick++, [makeEvent(nextId++, kind, src, tgt, action, selfPos, dummyPos, crit)]), 'self')
      const played = env.played(mark)
      assert.ok(played.length >= 1, `expected bundled sample for combat event ${kind}/${action}`)
    }

    // 2. Deduplication: re-delivering the exact same event ID produces zero duplicate sounds
    ctx.advance(0.4)
    const dupEvent = makeEvent(500, 'hit', 'self', 'dummy', 'thrust1', selfPos, dummyPos, false)
    let mark = ctx.sources.length
    audio.combat(makeFrame(tick++, [dupEvent]), 'self')
    assert.ok(env.played(mark).length >= 1)

    ctx.advance(0.4)
    mark = ctx.sources.length
    audio.combat(makeFrame(tick++, [dupEvent]), 'self')
    assert.equal(env.played(mark).length, 0, 'duplicate event ID must not replay')

    // 3. Crowd anti-piling: 4 remote players firing 8 events in one tick only plays the single closest remote focus
    ctx.advance(0.5)
    mark = ctx.sources.length
    const crowdEvents: CombatEvent[] = [
      makeEvent(601, 'hit', 'p1', 'dummy', 'thrust1', { x: -3.0, y: 1.4, z: 6.5 }, { x: -3.5, y: 1.4, z: 6.0 }),
      makeEvent(602, 'swing', 'p1', 'dummy', 'thrust1', { x: -3.0, y: 1.4, z: 6.5 }, dummyPos),
      makeEvent(603, 'hit', 'p2', 'dummy', 'thrust2', { x: -8.0, y: 1.4, z: 4.0 }, { x: -8.0, y: 1.4, z: 4.0 }),
      makeEvent(604, 'arrow', 'p3', 'dummy', 'fire', { x: 6.0, y: 1.4, z: 12.0 }, dummyPos),
      makeEvent(605, 'swing', 'p4', '', 'thrust3', { x: 30.0, y: 1.4, z: 30.0 }, { x: 30.0, y: 1.4, z: 30.0 }),
    ]
    audio.combat(makeFrame(tick++, crowdEvents), 'self')
    const crowdPlayed = env.played(mark)
    assert.ok(crowdPlayed.length >= 1 && crowdPlayed.length <= 2, `crowd tick must cap to one focal cue (got ${crowdPlayed.length} sources)`)

    // 4. Bow draw edge fires once on entering 'draw' and does not repeat while held
    ctx.advance(0.5)
    mark = ctx.sources.length
    const drawFrame = (t: number) => makeFrame(t, [], {
      fighters: [makeFighter('self', { weapon: 'bow', action: 'draw', draw: 0.5 })],
    })
    audio.combat(drawFrame(tick++), 'self')
    const onEnterDraw = env.played(mark).length
    assert.ok(onEnterDraw >= 1, 'entering bow draw should play subtle draw cue')

    ctx.advance(0.3)
    const heldMark = ctx.sources.length
    audio.combat(drawFrame(tick++), 'self')
    assert.equal(env.played(heldMark).length, 0, 'holding bow draw must not spam cues every tick')

    // 5. Dummy warningMs telegraph fires once per windup when nearby and stays silent when far (>14m)
    ctx.advance(1.0)
    mark = ctx.sources.length
    audio.combat(makeFrame(tick++, [], {
      target: { hp: 200, maxHp: 300, respawnMs: 0, warningMs: 1150, exposedMs: 0 },
    }), 'self')
    assert.ok(env.played(mark).some(p => p.file === 'reedbinder_lift.ogg'), 'nearby dummy warning should play telegraph cue')

    ctx.advance(0.2)
    const warnHoldMark = ctx.sources.length
    audio.combat(makeFrame(tick++, [], {
      target: { hp: 200, maxHp: 300, respawnMs: 0, warningMs: 950, exposedMs: 0 },
    }), 'self')
    assert.equal(env.played(warnHoldMark).length, 0, 'ongoing warning countdown must not repeat telegraph')

    // Clear warning, move far away (25m), re-arm -> silent
    audio.combat(makeFrame(tick++, [], {
      target: { hp: 200, maxHp: 300, respawnMs: 0, warningMs: -1, exposedMs: 0 },
    }), 'self')
    audio.listen(25, 25, 0, 0, 0)
    ctx.advance(1.0)
    const farWarnMark = ctx.sources.length
    audio.combat(makeFrame(tick++, [], {
      target: { hp: 200, maxHp: 300, respawnMs: 0, warningMs: 1150, exposedMs: 0 },
    }), 'self')
    assert.equal(env.played(farWarnMark).length, 0, 'distant dummy warning beyond 14m must stay silent')

    // 6. reset() clears dedup state so event IDs can play cleanly in a fresh run
    audio.listen(selfPos.x, selfPos.z, 0.3, 0, 0)
    audio.reset()
    ctx.advance(0.4)
    mark = ctx.sources.length
    audio.combat(makeFrame(1, [dupEvent]), 'self')
    assert.ok(env.played(mark).length >= 1, 'reset should clear combat dedup history')

    audio.dispose()
  })
})

test('combat(frame, selfId) degrades cleanly with fallback synthesis before samples finish loading', async () => {
  await withMockBrowserAudio({ loadSamples: false }, async (env) => {
    const audio = createAudio({ points: [], halfWidths: [] })
    audio.setActive(true)
    await flushMicrotasks()
    const ctx = env.getCtx()!

    const sourcesBefore = ctx.sources.length
    const oscBefore = ctx.oscillators.length
    audio.combat(makeFrame(1, [
      makeEvent(1, 'hit', 'self', 'dummy', 'thrust3', { x: 0, y: 1, z: 0 }, { x: 0, y: 1, z: -2 }, true),
    ]), 'self')
    assert.ok(ctx.sources.length > sourcesBefore || ctx.oscillators.length > oscBefore, 'fallback combat synth should still provide crisp feedback')

    audio.dispose()
  })
})
