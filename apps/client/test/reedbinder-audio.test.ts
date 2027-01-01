import assert from 'node:assert/strict'
import test from 'node:test'
import {
  REEDBINDER_MAX_DISTANCE,
  REEDBINDER_MAX_LEVEL,
  REEDBINDER_MAX_PAN,
  ReedbinderMix,
  playReedbinder,
} from '../src/engine/audio/reedbinder'
import { createLoopingPinkNoiseBuffer } from '../src/engine/audio/synth'

type ParamEvent =
  | { kind: 'set'; value: number; time: number }
  | { kind: 'linear'; value: number; time: number }
  | { kind: 'exp'; value: number; time: number }
  | { kind: 'target'; value: number; time: number; tau: number }
  | { kind: 'cancel'; time: number }

class FakeAudioParam {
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
    assert.ok(value > 0, `exponentialRampToValueAtTime requires positive value, got ${value}`)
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

class FakeNode {
  readonly kind: string
  readonly connections: unknown[] = []
  disconnected = false

  constructor(kind: string) {
    this.kind = kind
  }

  connect(dest: unknown) {
    this.connections.push(dest)
    return dest
  }

  disconnect() {
    this.disconnected = true
    this.connections.length = 0
  }
}

class FakeGainNode extends FakeNode {
  readonly gain = new FakeAudioParam(1)
  constructor() {
    super('gain')
  }
}

class FakeBiquadFilterNode extends FakeNode {
  type: BiquadFilterType = 'lowpass'
  readonly frequency = new FakeAudioParam(350)
  readonly Q = new FakeAudioParam(1)
  constructor() {
    super('biquad')
  }
}

class FakeStereoPannerNode extends FakeNode {
  readonly pan = new FakeAudioParam(0)
  constructor() {
    super('panner')
  }
}

class FakeBufferSourceNode extends FakeNode {
  buffer: AudioBuffer | null = null
  loop = false
  readonly playbackRate = new FakeAudioParam(1)
  started = false
  stopped = false
  startArgs: number[] = []

  constructor() {
    super('bufferSource')
  }

  start(...args: number[]) {
    this.started = true
    this.startArgs = args
  }

  stop() {
    if (this.stopped) throw new Error('already stopped')
    this.stopped = true
  }
}

class FakeOscillatorNode extends FakeNode {
  type: OscillatorType = 'sine'
  readonly frequency = new FakeAudioParam(440)
  started = false
  stopped = false

  constructor() {
    super('oscillator')
  }

  start() {
    this.started = true
  }

  stop() {
    if (this.stopped) throw new Error('already stopped')
    this.stopped = true
  }
}

function createFakeAudioContext(withPanner = true) {
  const nodes: FakeNode[] = []
  const gains: FakeGainNode[] = []
  const filters: FakeBiquadFilterNode[] = []
  const panners: FakeStereoPannerNode[] = []
  const sources: FakeBufferSourceNode[] = []
  const oscillators: FakeOscillatorNode[] = []

  const ctx = {
    sampleRate: 48000,
    currentTime: 0,
    state: 'running' as AudioContextState,
    createBuffer(channels: number, length: number, sampleRate: number) {
      const data = Array.from({ length: channels }, () => new Float32Array(length))
      return {
        numberOfChannels: channels,
        length,
        sampleRate,
        duration: length / sampleRate,
        getChannelData: (ch: number) => data[ch]!,
      } as unknown as AudioBuffer
    },
    createGain() {
      const node = new FakeGainNode()
      nodes.push(node)
      gains.push(node)
      return node
    },
    createBiquadFilter() {
      const node = new FakeBiquadFilterNode()
      nodes.push(node)
      filters.push(node)
      return node
    },
    createBufferSource() {
      const node = new FakeBufferSourceNode()
      nodes.push(node)
      sources.push(node)
      return node
    },
    createOscillator() {
      const node = new FakeOscillatorNode()
      nodes.push(node)
      oscillators.push(node)
      return node
    },
    ...(withPanner
      ? {
          createStereoPanner() {
            const node = new FakeStereoPannerNode()
            nodes.push(node)
            panners.push(node)
            return node
          },
        }
      : {}),
  }

  const destination = new FakeGainNode()
  return {
    ctx: ctx as unknown as AudioContext,
    rawCtx: ctx,
    destination: destination as unknown as AudioNode,
    nodes,
    gains,
    filters,
    panners,
    sources,
    oscillators,
  }
}

function measureBandpassRms(samples: Float32Array, sampleRate: number, fc: number, Q: number): number {
  const w0 = (2 * Math.PI * fc) / sampleRate
  const alpha = Math.sin(w0) / (2 * Q)
  const b0 = alpha
  const b2 = -alpha
  const a0 = 1 + alpha
  const a1 = -2 * Math.cos(w0)
  const a2 = 1 - alpha
  let x1 = 0, x2 = 0, y1 = 0, y2 = 0
  let sumSq = 0
  const warmup = Math.min(2000, Math.floor(samples.length * 0.1))
  for (let i = 0; i < samples.length; i++) {
    const x = samples[i]!
    const y = (b0 * x + b2 * x2 - a1 * y1 - a2 * y2) / a0
    x2 = x1
    x1 = x
    y2 = y1
    y1 = y
    if (i >= warmup) sumSq += y * y
  }
  return Math.sqrt(sumSq / (samples.length - warmup))
}

test('ReedbinderMix stays silent beyond 13 m and attenuates smoothly with distance', () => {
  const mix = new ReedbinderMix({ x: 10, z: -4 })

  for (const dist of [REEDBINDER_MAX_DISTANCE, REEDBINDER_MAX_DISTANCE + 0.001, 16, 40]) {
    mix.sample(10 + dist, -4, 0)
    assert.equal(mix.level, 0, `expected silence at ${dist} m`)
    assert.equal(mix.proximity, 0)
    assert.equal(mix.pan, 0)
  }

  // Non-finite listener coordinates also stay silent cleanly
  mix.sample(Number.NaN, -4, 0)
  assert.equal(mix.level, 0)
  mix.sample(10, Number.POSITIVE_INFINITY, 0)
  assert.equal(mix.level, 0)

  // Monotonic distance falloff and air-absorption darkening
  const distances = [0, 1.5, 3, 6, 9, 12]
  let prevLevel = Infinity
  let prevCutoff = Infinity
  for (const d of distances) {
    mix.sample(10 + d, -4, 0)
    assert.ok(mix.level > 0 && mix.level <= REEDBINDER_MAX_LEVEL)
    assert.ok(mix.level < prevLevel, `level should drop at ${d} m`)
    assert.ok(mix.cutoff < prevCutoff, `cutoff should darken at ${d} m`)
    prevLevel = mix.level
    prevCutoff = mix.cutoff
  }
  // Exact edge at 0 m
  mix.sample(10, -4, 0)
  assert.equal(mix.level, REEDBINDER_MAX_LEVEL)
})

test('ReedbinderMix panning matches controls.ts and creek.ts yaw convention', () => {
  const mix = new ReedbinderMix({ x: 0, z: 0 })

  // Listener at (-6, 0), facing north (-Z, yaw = 0): machine at (0, 0) is to the right (+X)
  mix.sample(-6, 0, 0)
  const rightPan = mix.pan
  assert.ok(rightPan > 0.7 && rightPan <= REEDBINDER_MAX_PAN)

  // Turning 180 deg (yaw = PI, facing +Z) flips machine to the left
  mix.sample(-6, 0, Math.PI)
  assert.ok(Math.abs(mix.pan + rightPan) < 1e-9)

  // Turning right 90 deg (yaw = -PI/2, facing +X directly toward machine) centers it
  mix.sample(-6, 0, -Math.PI / 2)
  assert.ok(Math.abs(mix.pan) < 1e-9)

  // Turning left 90 deg (yaw = +PI/2, facing -X directly away) also centers it
  mix.sample(-6, 0, Math.PI / 2)
  assert.ok(Math.abs(mix.pan) < 1e-9)

  // Machine ahead (-Z) at yaw = 0 is centered; turning left (+PI/2, facing -X) puts -Z on the right
  mix.sample(0, 5, 0)
  assert.ok(Math.abs(mix.pan) < 1e-9)
  mix.sample(0, 5, Math.PI / 2)
  assert.ok(mix.pan > 0.7 && mix.pan <= REEDBINDER_MAX_PAN)

  // Directly on top of the site is centered (no NaN or sudden pan snap)
  mix.sample(0, 0, 0.7)
  assert.equal(mix.pan, 0)
})

test('ReedbinderMix ties spool and bearing intensity to effort and attention safely', () => {
  const mix = new ReedbinderMix({ x: 0, z: 0 })

  mix.sample(2, 0, 0, 0, 0)
  const idleSpool = mix.spoolGain
  const idleBearing = mix.bearingGain
  const idleFreq = mix.spoolFreq

  // Active weaving under water lifts spool intensity and frequency modestly
  mix.sample(2, 0, 0, 0, 1)
  const workSpool = mix.spoolGain
  const workBearing = mix.bearingGain
  const workFreq = mix.spoolFreq
  assert.ok(workSpool > idleSpool)
  assert.ok(workBearing > idleBearing)
  assert.ok(workFreq > idleFreq)
  assert.ok(workSpool - mix.spoolModDepth > 0)

  // Watching the visitor hushes spool & bearing without inverting LFO modulation
  mix.sample(2, 0, 0, 1, 0)
  assert.ok(mix.spoolGain < idleSpool)
  assert.ok(mix.bearingGain < idleBearing)
  assert.ok(mix.spoolFreq < idleFreq)
  assert.ok(mix.spoolGain - mix.spoolModDepth > 0, 'LFO modulation must never cross zero gain')

  // Clamping out-of-range and non-finite inputs
  mix.sample(2, 0, 0, 5, -3)
  assert.equal(mix.attention, 1)
  assert.equal(mix.effort, 0)
  mix.sample(2, 0, 0, Number.NaN, Number.POSITIVE_INFINITY)
  assert.equal(mix.attention, 0)
  assert.equal(mix.effort, 0)
})

test('actual mix levels on the shared pink-noise buffer stay restrained through ambience bus', () => {
  const { ctx } = createFakeAudioContext()
  const noiseBuffer = createLoopingPinkNoiseBuffer(ctx)
  const mono = noiseBuffer.getChannelData(0)

  // Downstream staging from engine/audio/index.ts: ambienceBus 0.24 -> limiter (-14 dB) -> master 0.74
  const downstreamGain = 0.24 * 0.74
  const bearingBandRms = measureBandpassRms(mono, ctx.sampleRate, 195, 1.55)
  const spoolBandRms = measureBandpassRms(mono, ctx.sampleRate, 740, 1.95)
  const hydroFluidRms = measureBandpassRms(mono, ctx.sampleRate, 480, 2.4)
  const hydroBodyRms = measureBandpassRms(mono, ctx.sampleRate, 185, 2.0)

  const mix = new ReedbinderMix({ x: 0, z: 0 })

  // Close-up (1.5 m) weaving bed
  mix.sample(1.5, 0, 0, 0, 1)
  const weavingRms =
    Math.hypot(bearingBandRms * mix.bearingGain, spoolBandRms * mix.spoolGain) *
    mix.level *
    downstreamGain
  const weavingDb = 20 * Math.log10(weavingRms)
  assert.ok(weavingDb > -64 && weavingDb < -46, `expected calm rebalanced weaving bed, got ${weavingDb.toFixed(1)} dBFS`)

  // Close-up (1.5 m) watching bed is softer than weaving
  mix.sample(1.5, 0, 0, 1, 0)
  const watchingRms =
    Math.hypot(bearingBandRms * mix.bearingGain, spoolBandRms * mix.spoolGain) *
    mix.level *
    downstreamGain
  assert.ok(watchingRms < weavingRms * 0.75)

  // Soft hydraulic whirr at 3 m stays well below the -14 dB limiter threshold
  mix.sample(3, 0, 0, 0.5, 0)
  const whirrPeakRms =
    Math.hypot(hydroFluidRms * 0.68, hydroBodyRms * 0.6) * 0.68 * mix.level * downstreamGain
  const whirrDb = 20 * Math.log10(whirrPeakRms)
  assert.ok(whirrDb > -68 && whirrDb < -44, `expected gentle hydraulic whirr at 3 m, got ${whirrDb.toFixed(1)} dBFS`)
})

test('playReedbinder has no initial burst, no timers, no tonal output, no per-frame allocations, and disposes cleanly', () => {
  const { ctx, rawCtx, destination, nodes, gains, panners, sources, oscillators } =
    createFakeAudioContext(true)
  const noiseBuffer = createLoopingPinkNoiseBuffer(ctx)

  let timerCalls = 0
  const origSetTimeout = globalThis.setTimeout
  const origSetInterval = globalThis.setInterval
  globalThis.setTimeout = ((..._args: unknown[]) => {
    timerCalls++
    return 0
  }) as unknown as typeof setTimeout
  globalThis.setInterval = ((..._args: unknown[]) => {
    timerCalls++
    return 0
  }) as unknown as typeof setInterval

  try {
    const rb = playReedbinder(ctx, noiseBuffer, destination, { x: 0, z: 0 })
    const initialNodeCount = nodes.length

    // No initial noise burst: master gain, tick envelope, and hydraulic envelope start at 0
    const panner = panners[0]!
    const masterGain = gains.find((g) => g.connections.includes(panner))!
    assert.ok(masterGain, 'master gain must connect to stereo panner')
    assert.equal(masterGain.gain.value, 0)
    assert.ok(panner.connections.includes(destination))

    const zeroInitGains = gains.filter((g) => g.gain.value === 0)
    assert.equal(zeroInitGains.length, 3, 'masterGain, tickEnv, and hydroEnv must initialize at 0')

    // All oscillators are strictly sub-audio LFOs routed only to AudioParams (no tonal output)
    assert.ok(oscillators.length > 0)
    for (const osc of oscillators) {
      assert.ok(osc.frequency.value < 1, `expected sub-audio LFO, got ${osc.frequency.value} Hz`)
      assert.ok(osc.started)
      for (const modGain of osc.connections as FakeGainNode[]) {
        for (const target of modGain.connections) {
          assert.ok(target instanceof FakeAudioParam, 'LFO must only modulate AudioParams, never audio output')
        }
      }
    }

    // Beyond 13 m: stays completely silent at 20 Hz
    for (let i = 0; i < 40; i++) {
      rawCtx.currentTime += 0.05
      rb.listen(18, 0, 0, 0, 0.8)
    }
    assert.equal(masterGain.gain.value, 0)
    assert.equal(masterGain.gain.events.filter((e) => e.kind === 'target' && e.value > 0).length, 0)

    // Approach, weave, notice, watch, leave, and return at 20 Hz
    for (let i = 0; i < 120; i++) {
      rawCtx.currentTime += 0.05
      const dist = i < 40 ? 4 : i < 80 ? 4 : 15
      const att = i >= 40 && i < 80 ? 0.85 : 0
      const eff = i < 40 ? 0.9 : 0
      rb.listen(dist, 0, 0.25, att, eff)
    }

    // Zero AudioNode allocations during 160 listen() calls and zero timers ever
    assert.equal(nodes.length, initialNodeCount, 'listen() must not allocate Web Audio nodes')
    assert.equal(timerCalls, 0, 'playReedbinder must not use setTimeout or setInterval')

    // Graceful, idempotent disposal
    rb.dispose()
    rb.dispose()
    for (const src of sources) assert.equal(src.stopped, true)
    for (const osc of oscillators) assert.equal(osc.stopped, true)
    for (const node of nodes) assert.equal(node.disconnected, true)

    // Post-dispose listen is a safe no-op
    const eventCountAfterDispose = masterGain.gain.events.length
    rawCtx.currentTime += 0.05
    rb.listen(2, 0, 0, 1, 1)
    assert.equal(masterGain.gain.events.length, eventCountAfterDispose)
  } finally {
    globalThis.setTimeout = origSetTimeout
    globalThis.setInterval = origSetInterval
  }
})

test('hydraulic notice whirr fires once on notice (both 5-arg attention and 3-arg distance modes)', () => {
  // Mode 1: 5-arg animation attention edge
  {
    const { ctx, rawCtx, destination, gains, filters } = createFakeAudioContext(true)
    const noiseBuffer = createLoopingPinkNoiseBuffer(ctx)
    let lifts = 0
    const rb = playReedbinder(ctx, noiseBuffer, destination, { x: 0, z: 0 }, (input, rate, delay) => {
      assert.equal(input, highpass)
      assert.ok(rate >= 0.94 && rate <= 1.06 && Math.abs(delay - 0.015) < 1e-6)
      lifts++
    })

    // Identify hydroEnv: the gain node connected from two bandpass gains that sweeps to ~1.12
    const highpass = filters.find((f) => f.type === 'highpass')!
    const hydroEnv = gains.find(
      (g) => g.connections.includes(highpass) && g.gain.value === 0 && gains.filter((src) => src.connections.includes(g)).length === 2,
    )!
    assert.ok(hydroEnv, 'expected pre-allocated hydraulic envelope gain')

    const countWhirrs = () => hydroEnv.gain.events.filter((e) => e.kind === 'linear' && e.value > 0.55).length

    // Close by while weaving (attention = 0): no notice whirr yet
    for (let i = 0; i < 20; i++) {
      rawCtx.currentTime += 0.05
      rb.listen(4, 0, 0, 0, 0.8)
    }
    assert.equal(countWhirrs(), 0)
    assert.equal(lifts, 0)

    // Machine lifts its boom to watch (attention rises and stays high): fires ONCE
    for (let i = 0; i < 40; i++) {
      rawCtx.currentTime += 0.05
      const att = Math.min(1, 0.25 + i * 0.05)
      rb.listen(4, 0, 0, att, 0)
    }
    assert.equal(countWhirrs(), 1)
    assert.equal(lifts, 1)
    const lastWhirrEvent = hydroEnv.gain.events[hydroEnv.gain.events.length - 1]
    assert.ok(
      lastWhirrEvent?.kind === 'set' && lastWhirrEvent.value === 0,
      'whirr envelope must return cleanly to 0',
    )

    // Walking away lets attention fall back to 0; returning after cooldown notices once more
    for (let i = 0; i < 100; i++) {
      rawCtx.currentTime += 0.05
      rb.listen(10, 0, 0, 0, 0)
    }
    rawCtx.currentTime += 0.05
    rb.listen(4, 0, 0, 0.6, 0)
    assert.equal(countWhirrs(), 2)
    assert.equal(lifts, 2)
    rb.dispose()
  }

  // Mode 2: 3-arg legacy listen(x, z, yaw) distance hysteresis
  {
    const { ctx, rawCtx, destination, gains, filters } = createFakeAudioContext(true)
    const noiseBuffer = createLoopingPinkNoiseBuffer(ctx)
    const rb = playReedbinder(ctx, noiseBuffer, destination, { x: 0, z: 0 })

    const highpass = filters.find((f) => f.type === 'highpass')!
    const hydroEnv = gains.find(
      (g) => g.connections.includes(highpass) && g.gain.value === 0 && gains.filter((src) => src.connections.includes(g)).length === 2,
    )!
    const countWhirrs = () => hydroEnv.gain.events.filter((e) => e.kind === 'linear' && e.value > 0.55).length

    // At 9 m (audible, outside notice radius): no whirr
    for (let i = 0; i < 20; i++) {
      rawCtx.currentTime += 0.05
      rb.listen(9, 0, 0)
    }
    assert.equal(countWhirrs(), 0)

    // Step inside 7 m and linger between 5 m and 8 m (within hysteresis): fires ONCE
    for (let i = 0; i < 60; i++) {
      rawCtx.currentTime += 0.05
      rb.listen(i % 2 === 0 ? 5 : 8, 0, 0)
    }
    assert.equal(countWhirrs(), 1)
    rb.dispose()
  }
})

test('working ticks are more active under weaving effort and hush when watching', () => {
  function runSpan(attention: number, effort: number) {
    const { ctx, rawCtx, destination, gains, filters } = createFakeAudioContext(true)
    const noiseBuffer = createLoopingPinkNoiseBuffer(ctx)
    const rb = playReedbinder(ctx, noiseBuffer, destination, { x: 0, z: 0 })

    const highpass = filters.find((f) => f.type === 'highpass')!
    const tickEnv = gains.find(
      (g) =>
        g.connections.includes(highpass) &&
        g.gain.value === 0 &&
        gains.filter((src) => src.connections.includes(g)).length === 0,
    )!
    assert.ok(tickEnv, 'expected pre-allocated tick envelope gain')

    // Skip the first 1.5 s if watching so the one-shot whirr valve-seat click isn't counted
    for (let i = 0; i < 30; i++) {
      rawCtx.currentTime += 0.05
      rb.listen(2.5, 0, 0, attention, effort)
    }
    const baselineIndex = tickEnv.gain.events.length

    // Simulate 12 seconds at 20 Hz
    for (let i = 0; i < 240; i++) {
      rawCtx.currentTime += 0.05
      rb.listen(2.5, 0, 0, attention, effort)
    }
    const spanEvents = tickEnv.gain.events.slice(baselineIndex)
    const taps = spanEvents.filter((e) => e.kind === 'linear')
    const maxPeak = taps.reduce((m, e) => Math.max(m, e.value), 0)
    const lastEvent = spanEvents[spanEvents.length - 1]
    assert.ok(lastEvent && lastEvent.kind === 'set' && lastEvent.value === 0, 'tick envelope must end at exact 0')
    rb.dispose()
    return { count: taps.length, maxPeak }
  }

  const weaving = runSpan(0, 1)
  const watching = runSpan(1, 0)
  assert.ok(weaving.count > watching.count * 2, `expected more weaving ticks (${weaving.count}) than watching (${watching.count})`)
  assert.ok(weaving.maxPeak > watching.maxPeak, `expected crisper weaving ticks (${weaving.maxPeak}) than watching (${watching.maxPeak})`)
})

test('playReedbinder still connects cleanly when StereoPannerNode is unavailable', () => {
  const { ctx, rawCtx, destination, gains } = createFakeAudioContext(false)
  const noiseBuffer = createLoopingPinkNoiseBuffer(ctx)
  const rb = playReedbinder(ctx, noiseBuffer, destination, { x: 0, z: 0 })

  const masterGain = gains.find((g) => g.connections.includes(destination))
  assert.ok(masterGain, 'masterGain should connect directly to destination without StereoPannerNode')
  rawCtx.currentTime = 0.05
  rb.listen(3, 0, 0, 0, 0.5)
  assert.ok(masterGain.gain.value > 0)
  rb.dispose()
})

test('playReedbinder.reset clears levels, envelopes, and notice state cleanly even while suspended', () => {
  const { ctx, rawCtx, destination, nodes, gains, filters, panners } = createFakeAudioContext(true)
  const noiseBuffer = createLoopingPinkNoiseBuffer(ctx)
  const rb = playReedbinder(ctx, noiseBuffer, destination, { x: 0, z: 0 })
  const initialNodeCount = nodes.length

  const panner = panners[0]!
  const masterGain = gains.find((g) => g.connections.includes(panner))!
  const highpass = filters.find((f) => f.type === 'highpass')!
  const hydroEnv = gains.find(
    (g) =>
      g.connections.includes(highpass) &&
      g.gain.value === 0 &&
      gains.filter((src) => src.connections.includes(g)).length === 2,
  )!
  const tickEnv = gains.find(
    (g) =>
      g.connections.includes(highpass) &&
      g.gain.value === 0 &&
      gains.filter((src) => src.connections.includes(g)).length === 0,
  )!

  // Approach and trigger a notice whirr
  rawCtx.currentTime = 1.0
  rb.listen(2, 0, 0, 0.9, 0.8)
  assert.ok(masterGain.gain.value > 0)
  const whirrsBefore = hydroEnv.gain.events.filter((e) => e.kind === 'linear' && e.value > 0.55).length
  assert.equal(whirrsBefore, 1)

  // Reset while suspended: smoothly zeros master gain and cancels scheduled whirr/tick envelopes
  rawCtx.state = 'suspended'
  rb.reset()
  assert.equal(masterGain.gain.value, 0)
  const lastMasterEvent = masterGain.gain.events.at(-1)
  assert.ok(lastMasterEvent?.kind === 'target' && lastMasterEvent.value === 0)
  assert.equal(hydroEnv.gain.events.at(-1)?.kind, 'target')
  assert.equal(hydroEnv.gain.value, 0)
  assert.equal(tickEnv.gain.events.at(-1)?.kind, 'target')
  assert.equal(tickEnv.gain.value, 0)
  assert.equal(nodes.length, initialNodeCount, 'reset() must not allocate Web Audio nodes')

  // Resuming and approaching again triggers notice fresh without stale cooldown
  rawCtx.state = 'running'
  rawCtx.currentTime += 0.05
  rb.listen(2, 0, 0, 0.9, 0.4)
  const whirrsAfter = hydroEnv.gain.events.filter((e) => e.kind === 'linear' && e.value > 0.55).length
  assert.equal(whirrsAfter, 2)

  // Safe no-op after dispose
  rb.dispose()
  const eventsAtDispose = masterGain.gain.events.length
  rb.reset()
  assert.equal(masterGain.gain.events.length, eventsAtDispose)
})
