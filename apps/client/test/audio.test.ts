import assert from 'node:assert/strict'
import { readdirSync, readFileSync } from 'node:fs'
import test from 'node:test'
import { REEDBINDER_SITE } from '@calyx/shared/arena'
import { createAudio } from '../src/engine/audio'
import { CreekMix } from '../src/engine/audio/creek'
import {
  AMBIENCE_CREEK_FILE, AMBIENCE_FOREST_FILE, CLOTH_SPECS, RELAY_CATCH_SPECS,
  LAND_WATER_SPECS, REEDBINDER_LIFT_SPECS, STEP_GRASS_SPECS, STEP_STONE_SPECS, STEP_WATER_SPECS,
  STEP_TRAIL_SPECS, stepSequence,
} from '../src/engine/audio/samples'

type ParamEvent =
  | { kind: 'set'; value: number; time: number }
  | { kind: 'linear'; value: number; time: number }
  | { kind: 'exp'; value: number; time: number }
  | { kind: 'target'; value: number; time: number; tau: number }
  | { kind: 'cancel'; time: number }

class MockAudioParam {
  value: number
  readonly events: ParamEvent[] = []

  constructor(initial = 0) {
    this.value = initial
  }

  setValueAtTime(value: number, startTime: number) {
    this.events.push({ kind: 'set', value, time: startTime })
    this.value = value
    return this
  }

  linearRampToValueAtTime(value: number, endTime: number) {
    this.events.push({ kind: 'linear', value, time: endTime })
    this.value = value
    return this
  }

  exponentialRampToValueAtTime(value: number, endTime: number) {
    this.events.push({ kind: 'exp', value, time: endTime })
    this.value = value
    return this
  }

  setTargetAtTime(target: number, startTime: number, timeConstant: number) {
    this.events.push({ kind: 'target', value: target, time: startTime, tau: timeConstant })
    this.value = target
    return this
  }

  cancelScheduledValues(cancelTime: number) {
    this.events.push({ kind: 'cancel', time: cancelTime })
    return this
  }
}

class MockNode {
  readonly connections: unknown[] = []
  disconnected = false

  connect(dest: unknown) {
    this.connections.push(dest)
    return dest
  }

  disconnect() {
    this.disconnected = true
    this.connections.length = 0
  }
}

class MockGainNode extends MockNode {
  readonly gain = new MockAudioParam(1)
}

class MockBiquadFilterNode extends MockNode {
  type: BiquadFilterType = 'lowpass'
  readonly frequency = new MockAudioParam(350)
  readonly Q = new MockAudioParam(1)
}

class MockStereoPannerNode extends MockNode {
  readonly pan = new MockAudioParam(0)
}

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
      : this.loop
        ? Infinity
        : when + (this.buffer?.duration ?? 0.1)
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

  start() {
    this.started = true
  }

  stop() {
    this.stopped = true
  }
}

async function withMockAudioEnv(
  run: (env: {
    ctx: {
      currentTime: number
      state: AudioContextState
      resumeCalls: number
      sources: MockBufferSourceNode[]
      gains: MockGainNode[]
      panners: MockStereoPannerNode[]
      advance(dt: number): void
    }
    played: (sinceIndex?: number) => { file: string; startTime: number; delay: number; source: MockBufferSourceNode }[]
  }) => Promise<void> | void,
) {
  const g = globalThis as typeof globalThis & {
    AudioContext?: typeof AudioContext
    fetch?: typeof fetch
  }
  const prevAudioContext = g.AudioContext
  const prevFetch = g.fetch

  let createdCtx: MockAudioContext | null = null

  class MockAudioContext {
    sampleRate = 48000
    currentTime = 1
    state: AudioContextState = 'running'
    destination = new MockGainNode()
    resumeCalls = 0
    readonly sources: MockBufferSourceNode[] = []
    readonly gains: MockGainNode[] = []
    readonly panners: MockStereoPannerNode[] = []

    constructor() {
      createdCtx = this
    }

    createBuffer(channels: number, length: number, sampleRate: number) {
      const data = Array.from({ length: channels }, () => new Float32Array(length))
      return {
        numberOfChannels: channels,
        length,
        sampleRate,
        duration: length / sampleRate,
        getChannelData: (ch: number) => data[ch]!,
      } as unknown as AudioBuffer
    }

    createGain() {
      const node = new MockGainNode()
      this.gains.push(node)
      return node
    }

    createBiquadFilter() {
      return new MockBiquadFilterNode()
    }

    createStereoPanner() {
      const node = new MockStereoPannerNode()
      this.panners.push(node)
      return node
    }

    createDynamicsCompressor() {
      return new MockCompressorNode()
    }

    createBufferSource() {
      const node = new MockBufferSourceNode()
      this.sources.push(node)
      return node
    }

    createOscillator() {
      return new MockOscillatorNode()
    }

    async decodeAudioData(raw: ArrayBuffer) {
      const file = new TextDecoder().decode(raw)
      return {
        numberOfChannels: 1,
        length: 4800,
        sampleRate: 48000,
        duration: 0.1,
        file,
        getChannelData: () => new Float32Array(4800),
      } as unknown as TaggedBuffer
    }

    async resume() {
      this.resumeCalls++
      this.state = 'running'
    }

    async suspend() {
      this.state = 'suspended'
    }

    async close() {
      this.state = 'closed'
    }

    advance(dt: number) {
      this.currentTime += dt
      for (const src of this.sources) {
        if (src.started && !src.stopped && src.onended && src.endTime <= this.currentTime) {
          const cb = src.onended
          src.onended = null
          cb()
        }
      }
    }
  }

  g.AudioContext = MockAudioContext as unknown as typeof AudioContext
  g.fetch = (async (input: RequestInfo | URL) => {
    const url = String(input)
    const file = url.slice(url.lastIndexOf('/') + 1)
    const encoded = new TextEncoder().encode(file)
    return {
      ok: true,
      async arrayBuffer() {
        return encoded.buffer.slice(encoded.byteOffset, encoded.byteOffset + encoded.byteLength)
      },
    } as Response
  }) as typeof fetch

  try {
    await run({
      get ctx() {
        assert.ok(createdCtx, 'expected AudioContext to be created')
        return createdCtx
      },
      played(sinceIndex = 0) {
        assert.ok(createdCtx, 'expected AudioContext to be created')
        return createdCtx.sources
          .slice(sinceIndex)
          .filter((s) => s.started && !s.loop && typeof s.buffer?.file === 'string')
          .map((source) => ({
            file: source.buffer!.file!,
            startTime: source.startTime,
            delay: source.startTime - createdCtx!.currentTime,
            source,
          }))
      },
    })
  } finally {
    g.AudioContext = prevAudioContext
    g.fetch = prevFetch
  }
}

async function flushMicrotasks() {
  for (let i = 0; i < 6; i++) await Promise.resolve()
}

test('the local sound library contains each Ogg sample exactly once', () => {
  const directory = new URL('../public/sfx/', import.meta.url)
  const samples = [
    ...STEP_GRASS_SPECS, ...STEP_STONE_SPECS, ...STEP_WATER_SPECS, ...LAND_WATER_SPECS,
    ...STEP_TRAIL_SPECS, ...RELAY_CATCH_SPECS, ...CLOTH_SPECS, ...REEDBINDER_LIFT_SPECS,
  ]
  const names = samples.map(sample => sample.file)
  names.push(AMBIENCE_FOREST_FILE, AMBIENCE_CREEK_FILE)
  assert.deepEqual(names.sort(), readdirSync(directory).filter(f => f.endsWith('.ogg')).sort())
  for (const name of names) {
    const data = readFileSync(new URL(name, directory))
    assert.equal(data.toString('ascii', 0, 4), 'OggS', name)
  }
})

test('dry contacts use every take once per shuffle and never double up at its boundary', () => {
  let seed = 27
  const random = () => (seed = seed * 16807 % 2147483647) / 2147483647
  for (const bank of [STEP_GRASS_SPECS, STEP_TRAIL_SPECS, STEP_STONE_SPECS]) {
    const next = stepSequence(bank.length, random)
    let last = -1
    for (let iteration = 0; iteration < 32; iteration++) {
      const heard = new Set<number>()
      for (let i = 0; i < bank.length; i++) {
        const index = next()
        assert.notEqual(index, last)
        assert.ok(bank[index])
        heard.add(index)
        last = index
      }
      assert.equal(heard.size, bank.length)
    }
  }
})

test('the game stays playable without Web Audio', () => {
  const audio = createAudio({ points: [], halfWidths: [] })
  audio.setActive(true)
  audio.update(1 / 60, 4, true, -1, 0, false, false, 0.8)
  audio.footstep(-1, 4, false, true)
  audio.update(1 / 60, 8, false, 0, -3, false, false, 0)
  audio.relay(false, 0)
  audio.reset()
  audio.setActive(false)
  audio.dispose()
  audio.reset()
  audio.dispose()
})

test('the creek is quiet at distance and moves across the stereo field as the player turns', () => {
  const mix = new CreekMix({ points: [{ x: 0, z: -15 }, { x: 0, z: 15 }], halfWidths: [2, 2] })
  mix.sample(-22, 0, 0)
  assert.equal(mix.level, 0)
  mix.sample(-8, 0, 0)
  const distant = mix.level
  assert.ok(mix.pan > 0)
  mix.sample(-8, 0, Math.PI)
  assert.ok(mix.pan < 0)
  mix.sample(0, 0, 0)
  assert.equal(mix.pan, 0)
  assert.ok(mix.level > distant && distant > 0)
  mix.sample(2, 0, 0)
  assert.ok(mix.pan < 0)
})

test('retained path layers trail grit on takeoff, roll, and landing, but never on stone or water', async () => {
  await withMockAudioEnv(async (env) => {
    const dt = 1 / 60
    const audio = createAudio({ points: [{ x: 0, z: -15 }, { x: 0, z: 15 }], halfWidths: [2, 2] })
    audio.setActive(true)
    await flushMicrotasks()

    const step = (grounded: boolean, roll: number, vy: number, onStone: boolean, wet: boolean, path = 0) => {
      env.ctx.advance(dt)
      audio.update(dt, 4, grounded, roll, vy, onStone, wet, path)
    }

    // Latch grounded on trail, then jump with path = 0 on takeoff tick (retains grounded path)
    step(true, -1, 0, false, false, 0.85)
    let mark = env.ctx.sources.length
    step(false, -1, 8.6, false, false, 0)
    let files = env.played(mark).map((p) => p.file)
    assert.ok(files.some((f) => f.startsWith('step_grass_')), 'takeoff should play grass boot')
    assert.ok(files.some((f) => f.startsWith('step_trail_')), 'takeoff should retain grounded trail grit')

    // Fall and land on plain grass (path = 0): no trail grit should carry over from takeoff
    for (let i = 0; i < 8; i++) step(false, -1, -7, false, false, 0)
    mark = env.ctx.sources.length
    step(true, -1, 0, false, false, 0)
    for (let i = 0; i < 6; i++) step(true, -1, 0, false, false, 0)
    files = env.played(mark).map((p) => p.file)
    assert.equal(files.filter((f) => f.startsWith('step_grass_')).length, 2)
    assert.equal(files.filter((f) => f.startsWith('step_trail_')).length, 0)

    // Roll start and mid-roll on trail both include trail grit
    step(true, -1, 0, false, false, 0.8)
    mark = env.ctx.sources.length
    step(true, 0.05, 0, false, false, 0.8)
    files = env.played(mark).map((p) => p.file)
    assert.ok(files.some((f) => f.startsWith('step_trail_')), 'roll start on trail should include grit')

    mark = env.ctx.sources.length
    step(true, 0.56, 0, false, false, 0.8)
    files = env.played(mark).map((p) => p.file)
    assert.ok(files.some((f) => f.startsWith('step_trail_')), 'mid-roll settle on trail should include grit')
    step(true, -1, 0, false, false, 0.8)

    // Landing on trail layers trail grit on both first boot and grounded second boot
    for (let i = 0; i < 16; i++) step(true, -1, 0, false, false, 0.8)
    step(false, -1, 8.6, false, false, 0.8)
    for (let i = 0; i < 8; i++) step(false, -1, -7, false, false, 0.8)
    mark = env.ctx.sources.length
    step(true, -1, 0, false, false, 0.8)
    const firstLandFiles = env.played(mark).map((p) => p.file)
    assert.equal(firstLandFiles.filter((f) => f.startsWith('step_trail_')).length, 1)
    for (let i = 0; i < 6; i++) step(true, -1, 0, false, false, 0.8)
    const allLandFiles = env.played(mark).map((p) => p.file)
    assert.equal(allLandFiles.filter((f) => f.startsWith('step_trail_')).length, 2)

    // Stone suppresses trail grit even if a positive path value is passed
    for (let i = 0; i < 16; i++) step(true, -1, 0, true, false, 0.9)
    mark = env.ctx.sources.length
    step(false, -1, 8.6, true, false, 0.9)
    for (let i = 0; i < 8; i++) step(false, -1, -7, true, false, 0.9)
    step(true, -1, 0, true, false, 0.9)
    for (let i = 0; i < 6; i++) step(true, -1, 0, true, false, 0.9)
    step(true, 0.05, 0, true, false, 0.9)
    step(true, 0.56, 0, true, false, 0.9)
    files = env.played(mark).map((p) => p.file)
    assert.ok(files.some((f) => f.startsWith('step_stone_')))
    assert.equal(files.filter((f) => f.startsWith('step_trail_')).length, 0)

    // Water suppresses trail grit on takeoff, landing, roll, and footstep
    for (let i = 0; i < 16; i++) step(true, -1, 0, false, true, 0.9)
    mark = env.ctx.sources.length
    step(false, -1, 8.6, false, false, 0.9) // wet takeoff via prevInWater
    for (let i = 0; i < 8; i++) step(false, -1, -7, false, false, 0.9)
    step(true, -1, 0, false, true, 0.9)
    for (let i = 0; i < 16; i++) step(true, -1, 0, false, true, 0.9)
    step(true, 0.05, 0, false, true, 0.9)
    step(true, 0.56, 0, false, true, 0.9)
    audio.footstep(-1, 5, false, true, 0.9)
    files = env.played(mark).map((p) => p.file)
    assert.ok(files.some((f) => f.startsWith('step_water_') || f.startsWith('land_water_')))
    assert.equal(files.filter((f) => f.startsWith('step_trail_')).length, 0)

    audio.dispose()
  })
})

test('second landing boot uses a grounded non-rolling countdown and cancels on buffered jump or roll', async () => {
  await withMockAudioEnv(async (env) => {
    const dt = 1 / 60
    const audio = createAudio({ points: [], halfWidths: [] })
    audio.setActive(true)
    await flushMicrotasks()

    const step = (grounded: boolean, roll: number, vy: number) => {
      env.ctx.advance(dt)
      audio.update(dt, 4, grounded, roll, vy, false, false, 0)
    }

    // 1. Grounded landing fires 1st boot immediately (no future pre-schedule) and 2nd boot after countdown
    step(true, -1, 0)
    for (let i = 0; i < 10; i++) step(false, -1, -7)
    let mark = env.ctx.sources.length
    step(true, -1, 0)
    const onLand = env.played(mark).filter((p) => p.file.startsWith('step_grass_'))
    assert.equal(onLand.length, 1, 'second landing boot must not be pre-scheduled on the landing tick')
    assert.equal(onLand[0]!.delay, 0)

    for (let i = 0; i < 6; i++) step(true, -1, 0)
    const afterWait = env.played(mark).filter((p) => p.file.startsWith('step_grass_'))
    assert.equal(afterWait.length, 2, 'second landing boot should fire once grounded countdown completes')

    // 2. Buffered immediate jump cancels the pending second boot (no midair ghost boot)
    for (let i = 0; i < 15; i++) step(true, -1, 0)
    for (let i = 0; i < 10; i++) step(false, -1, -7)
    mark = env.ctx.sources.length
    step(true, -1, 0) // landing tick -> 1 boot
    assert.equal(env.played(mark).filter((p) => p.file.startsWith('step_grass_')).length, 1)

    const jumpMark = env.ctx.sources.length
    step(false, -1, 8.6) // buffered jump next tick -> 1 takeoff boot, cancels pending 2nd boot
    assert.equal(env.played(jumpMark).filter((p) => p.file.startsWith('step_grass_')).length, 1)

    const airMark = env.ctx.sources.length
    for (let i = 0; i < 8; i++) step(false, -1, 4 - i)
    assert.equal(
      env.played(airMark).filter((p) => p.file.startsWith('step_grass_')).length,
      0,
      'no ghost landing boot should fire in midair',
    )

    // 3. Buffered immediate roll cancels the pending second boot
    for (let i = 0; i < 10; i++) step(false, -1, -7)
    mark = env.ctx.sources.length
    step(true, -1, 0) // landing tick -> 1 boot
    assert.equal(env.played(mark).filter((p) => p.file.startsWith('step_grass_')).length, 1)

    const rollStartMark = env.ctx.sources.length
    step(true, 0.04, 0) // buffered roll next tick -> 1 roll push-off boot, cancels pending 2nd boot
    assert.equal(env.played(rollStartMark).filter((p) => p.file.startsWith('step_grass_')).length, 1)

    const rollingMark = env.ctx.sources.length
    for (let i = 0; i < 6; i++) step(true, 0.08 + i * 0.06, 0) // stays below ROLL_MID_PROGRESS (0.52)
    assert.equal(
      env.played(rollingMark).filter((p) => p.file.startsWith('step_grass_')).length,
      0,
      'no ghost landing boot should fire while rolling',
    )

    audio.dispose()
  })
})

test('audio.reset clears pending movement, air/roll latch, footsteps, and stale creek/machine levels even while suspended', async () => {
  await withMockAudioEnv(async (env) => {
    const dt = 1 / 60
    const audio = createAudio({
      points: [
        { x: REEDBINDER_SITE.x, z: REEDBINDER_SITE.z - 10 },
        { x: REEDBINDER_SITE.x, z: REEDBINDER_SITE.z + 10 },
      ],
      halfWidths: [2, 2],
    })
    audio.setActive(true)
    await flushMicrotasks()

    const creekSrc = env.ctx.sources.find((s) => s.buffer?.file === AMBIENCE_CREEK_FILE)
    assert.ok(creekSrc, 'creek loop source should exist')
    const creekGain = (creekSrc.connections[0] as MockBiquadFilterNode).connections[0] as MockGainNode
    assert.ok(creekGain instanceof MockGainNode)

    // Raise both creek and Reedbinder levels simultaneously
    env.ctx.advance(0.1)
    audio.listen(REEDBINDER_SITE.x - 1, REEDBINDER_SITE.z, 0, 0.8, 0.9)
    const machineGain = env.ctx.gains.find(
      (g) => g !== creekGain && g.connections.some((c) => c instanceof MockStereoPannerNode) && g.gain.value > 0,
    )
    assert.ok(creekGain.gain.value > 0, 'creek gain should be raised near creek')
    assert.ok(machineGain && machineGain.gain.value > 0, 'Reedbinder gain should be raised near site')

    const step = (grounded: boolean, roll: number, vy: number) => {
      env.ctx.advance(dt)
      audio.update(dt, 4, grounded, roll, vy, false, false, 0.8)
    }

    // Arm a mid-air fall, a mid-roll latch, and an active footstep right before suspending + reset
    step(true, -1, 0)
    const footMark = env.ctx.sources.length
    audio.footstep(-1, 5, false, false, 0.8)
    const footSources = env.played(footMark).map((p) => p.source)
    assert.ok(footSources.length >= 2, 'footstep on trail should start grass + grit sources')

    step(false, 0.25, -7)
    audio.setActive(false)
    env.ctx.state = 'suspended'
    const resumesBeforeReset = env.ctx.resumeCalls

    audio.reset()

    // Even while suspended: active foley stopped, creek & machine smoothly targeted to 0, ctx not resumed
    for (const src of footSources) {
      assert.equal(src.stopped, true, 'reset should stop active foley voices')
    }
    assert.equal(creekGain.gain.value, 0, 'creek gain should be smoothly targeted to 0 while suspended')
    assert.equal(creekGain.gain.events.at(-1)?.kind, 'target')
    assert.equal(machineGain.gain.value, 0, 'Reedbinder gain should be smoothly targeted to 0 while suspended')
    assert.equal(machineGain.gain.events.at(-1)?.kind, 'target')
    assert.equal(env.ctx.resumeCalls, resumesBeforeReset, 'reset must not resume a suspended AudioContext')

    // Re-activate at spawn (grounded): no phantom landing or mid-roll settle from pre-reset state
    audio.setActive(true)
    const postResetMark = env.ctx.sources.length
    step(true, -1, 0)
    for (let i = 0; i < 6; i++) step(true, -1, 0)
    assert.equal(
      env.played(postResetMark).filter((p) => p.file.startsWith('step_')).length,
      0,
      'grounded update after mid-air/roll reset must not fire phantom edge sounds',
    )

    // Footstep cooldown was cleared by reset, so a footstep plays immediately
    const postFootMark = env.ctx.sources.length
    audio.footstep(1, 4, false, false, 0)
    assert.equal(
      env.played(postFootMark).filter((p) => p.file.startsWith('step_grass_')).length,
      1,
      'footstep should play immediately after reset without stale cooldown blocking it',
    )

    // Pending 2nd landing boot is also cleared by an active teleport reset
    for (let i = 0; i < 10; i++) step(false, -1, -7)
    step(true, -1, 0) // arms pending 2nd boot
    audio.reset()
    const afterBootResetMark = env.ctx.sources.length
    for (let i = 0; i < 8; i++) step(true, -1, 0)
    assert.equal(
      env.played(afterBootResetMark).filter((p) => p.file.startsWith('step_')).length,
      0,
      'reset must cancel pending second landing boot',
    )

    audio.dispose()
  })
})
