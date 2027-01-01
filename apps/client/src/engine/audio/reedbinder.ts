export interface ReedbinderSite {
  readonly x: number
  readonly z: number
}

export interface ReedbinderAudio {
  peek(x: number, z: number, yaw: number, attention?: number, effort?: number): number
  listen(x: number, z: number, yaw: number, attention?: number, effort?: number, focusScale?: number): void
  silenceTransients(): void
  reset(): void
  dispose(): void
}

/** Distance (metres) at and beyond which the Reedbinder is completely silent. */
export const REEDBINDER_MAX_DISTANCE = 13
/** Peak bus-level gain at zero distance (feeds ambienceBus 0.24 -> limiter -> master 0.74). */
export const REEDBINDER_MAX_LEVEL = 0.46
/** Maximum stereo pan magnitude so close passes feel natural rather than hard-panned. */
export const REEDBINDER_MAX_PAN = 0.74

/** Distance-only notice thresholds used when the caller omits the animation `attention` arg. */
export const REEDBINDER_NOTICE_ENTER_DISTANCE = 7.0
export const REEDBINDER_NOTICE_EXIT_DISTANCE = 10.5

/** Animation-driven notice thresholds used when `attention` (0..1) is supplied. */
export const REEDBINDER_NOTICE_ENTER_ATTENTION = 0.2
export const REEDBINDER_NOTICE_EXIT_ATTENTION = 0.04

const MIN_CUTOFF_HZ = 680
const CUTOFF_SPAN_HZ = 3520
const PAN_SOFT_RADIUS = 1.25
const WHIRR_COOLDOWN_SEC = 4.5
const WHIRR_DURATION_SEC = 0.74
const LEVEL_EPS = 1e-4
const PAN_EPS = 1e-4
const ACTION_EPS = 0.005

function clamp(v: number, min: number, max: number): number {
  return v < min ? min : v > max ? max : v
}

function unit(v: number | undefined): number {
  return typeof v === 'number' && Number.isFinite(v) ? clamp(v, 0, 1) : 0
}

function smoothTarget(param: AudioParam, value: number, now: number, tau: number): void {
  const held = param as AudioParam & { cancelAndHoldAtTime?: (cancelTime: number) => AudioParam }
  if (typeof held.cancelAndHoldAtTime === 'function') {
    held.cancelAndHoldAtTime(now)
  } else {
    param.cancelScheduledValues(now)
  }
  param.setTargetAtTime(value, now, tau)
}

/**
 * Pure positional and behavioral mix math for one Reedbinder site.
 * All fields are plain numbers mutated in place so 20 Hz updates allocate nothing.
 */
export class ReedbinderMix {
  distance = Infinity
  proximity = 0
  level = 0
  pan = 0
  cutoff = MIN_CUTOFF_HZ
  attention = 0
  effort = 0
  bearingGain = 0.26
  spoolGain = 0.2
  spoolFreq = 740
  spoolModDepth = 0.016

  constructor(private readonly site: ReedbinderSite) {}

  sample(x: number, z: number, yaw: number, attention = 0, effort = 0): void {
    const att = unit(attention)
    const eff = unit(effort)
    this.attention = att
    this.effort = eff

    // Spool and bearing texture respond to weaving effort and hush when watching the visitor.
    // Minimum spoolGain (~0.088) stays safely above spoolModDepth (0.016) so LFO never inverts gain.
    this.bearingGain = 0.26 * (1 + 0.16 * eff - 0.26 * att)
    this.spoolGain = 0.2 * (1 + 0.7 * eff) * (1 - 0.56 * att)
    this.spoolFreq = 740 + 120 * eff - 80 * att
    this.spoolModDepth = 0.016 + 0.032 * eff * (1 - att)

    if (!Number.isFinite(x) || !Number.isFinite(z)) {
      this.distance = Infinity
      this.proximity = 0
      this.level = 0
      this.pan = 0
      this.cutoff = MIN_CUTOFF_HZ
      return
    }

    const dx = this.site.x - x
    const dz = this.site.z - z
    const distance = Math.hypot(dx, dz)
    this.distance = distance

    if (distance >= REEDBINDER_MAX_DISTANCE) {
      this.proximity = 0
      this.level = 0
      this.pan = 0
      this.cutoff = MIN_CUTOFF_HZ
      return
    }

    const f = 1 - distance / REEDBINDER_MAX_DISTANCE
    const proximity = (f * f * (3 - 2 * f)) / (1 + 0.18 * distance)
    this.proximity = proximity
    this.level = REEDBINDER_MAX_LEVEL * proximity
    this.cutoff = MIN_CUTOFF_HZ + CUTOFF_SPAN_HZ * proximity

    const safeYaw = Number.isFinite(yaw) ? yaw : 0
    // Matches controls.ts & creek.ts: listener right axis is (cos(yaw), -sin(yaw)).
    const right = dx * Math.cos(safeYaw) - dz * Math.sin(safeYaw)
    this.pan = clamp(
      (REEDBINDER_MAX_PAN * right) / Math.max(PAN_SOFT_RADIUS, distance),
      -REEDBINDER_MAX_PAN,
      REEDBINDER_MAX_PAN,
    )
  }
}

/**
 * Positional ambient mechanical layer for a creekside Reedbinder.
 *
 * Uses a single pre-allocated Web Audio graph driven by the shared looping pink-noise buffer:
 * - Warm oil-damped bearing roll + slowly rotating copper-wire spool friction (no tonal drone)
 * - Subtle pawl ticks & occasional 2-tap linkage rattles paced by weaving `effort` and `attention`
 * - One hydraulic sweep and an optional recorded lift as it notices a nearby visitor
 *
 * Only the one-shot recording needs a new source. The ambient graph stays connected.
 */
export function playReedbinder(
  ctx: AudioContext,
  noiseBuffer: AudioBuffer,
  destination: AudioNode,
  site: ReedbinderSite,
  onLift?: (spatialInput: AudioNode, rate: number, delay: number) => void,
): ReedbinderAudio {
  const mix = new ReedbinderMix(site)
  const initTime = ctx.currentTime

  // 1. Decorrelated continuous pink-noise sources (reused across all branches; never re-allocated)
  const bedSource = ctx.createBufferSource()
  bedSource.buffer = noiseBuffer
  bedSource.loop = true
  bedSource.playbackRate.value = 0.89

  const tickSource = ctx.createBufferSource()
  tickSource.buffer = noiseBuffer
  tickSource.loop = true
  tickSource.playbackRate.value = 1.13

  // 2. Bearing & copper-wire spool texture (moderate Q bandpass pairs; no dominant pitch)
  const bearingFilter = ctx.createBiquadFilter()
  bearingFilter.type = 'bandpass'
  bearingFilter.frequency.value = 195
  bearingFilter.Q.value = 1.55

  const bearingGain = ctx.createGain()
  bearingGain.gain.value = mix.bearingGain

  const spoolFilter = ctx.createBiquadFilter()
  spoolFilter.type = 'bandpass'
  spoolFilter.frequency.value = mix.spoolFreq
  spoolFilter.Q.value = 1.95

  const spoolGain = ctx.createGain()
  spoolGain.gain.value = mix.spoolGain

  // Sub-audio LFOs only modulate filter cutoffs and spool breath (never routed to audio output)
  const lfoSpool = ctx.createOscillator()
  lfoSpool.type = 'sine'
  lfoSpool.frequency.value = 0.23

  const lfoSpoolFreq = ctx.createGain()
  lfoSpoolFreq.gain.value = 48

  const lfoSpoolAmp = ctx.createGain()
  lfoSpoolAmp.gain.value = mix.spoolModDepth

  const lfoBearing = ctx.createOscillator()
  lfoBearing.type = 'sine'
  lfoBearing.frequency.value = 0.11

  const lfoBearingFreq = ctx.createGain()
  lfoBearingFreq.gain.value = 22

  // 3. Pre-allocated tick / linkage rattle voice (automated via AudioParams; zero node churn)
  const tickFilter = ctx.createBiquadFilter()
  tickFilter.type = 'bandpass'
  tickFilter.frequency.value = 1950
  tickFilter.Q.value = 3.8

  const tickEnv = ctx.createGain()
  tickEnv.gain.value = 0
  tickEnv.gain.setValueAtTime(0, initTime)

  // 4. Pre-allocated soft hydraulic notice whirr (two swept noise bands, zero tonal whistle)
  const hydroFluidFilter = ctx.createBiquadFilter()
  hydroFluidFilter.type = 'bandpass'
  hydroFluidFilter.frequency.value = 330
  hydroFluidFilter.Q.value = 2.4

  const hydroFluidGain = ctx.createGain()
  hydroFluidGain.gain.value = 0.68

  const hydroBodyFilter = ctx.createBiquadFilter()
  hydroBodyFilter.type = 'bandpass'
  hydroBodyFilter.frequency.value = 155
  hydroBodyFilter.Q.value = 2.0

  const hydroBodyGain = ctx.createGain()
  hydroBodyGain.gain.value = 0.6

  const hydroEnv = ctx.createGain()
  hydroEnv.gain.value = 0
  hydroEnv.gain.setValueAtTime(0, initTime)

  // 5. Master sub-bus: sub-bass trim -> distance air-absorption lowpass -> silent-at-init gain -> pan
  const highpass = ctx.createBiquadFilter()
  highpass.type = 'highpass'
  highpass.frequency.value = 90
  highpass.Q.value = 0.7

  const distanceFilter = ctx.createBiquadFilter()
  distanceFilter.type = 'lowpass'
  distanceFilter.frequency.value = MIN_CUTOFF_HZ
  distanceFilter.Q.value = 0.65

  const masterGain = ctx.createGain()
  masterGain.gain.value = 0
  masterGain.gain.setValueAtTime(0, initTime)

  const stereo: StereoPannerNode | null =
    typeof ctx.createStereoPanner === 'function' ? ctx.createStereoPanner() : null
  if (stereo) {
    stereo.pan.value = 0
  }

  // Wire graph
  bedSource.connect(bearingFilter)
  bearingFilter.connect(bearingGain)
  bearingGain.connect(highpass)

  bedSource.connect(spoolFilter)
  spoolFilter.connect(spoolGain)
  spoolGain.connect(highpass)

  lfoSpool.connect(lfoSpoolFreq)
  lfoSpoolFreq.connect(spoolFilter.frequency)
  lfoSpool.connect(lfoSpoolAmp)
  lfoSpoolAmp.connect(spoolGain.gain)

  lfoBearing.connect(lfoBearingFreq)
  lfoBearingFreq.connect(bearingFilter.frequency)

  tickSource.connect(tickFilter)
  tickFilter.connect(tickEnv)
  tickEnv.connect(highpass)

  bedSource.connect(hydroFluidFilter)
  hydroFluidFilter.connect(hydroFluidGain)
  hydroFluidGain.connect(hydroEnv)

  bedSource.connect(hydroBodyFilter)
  hydroBodyFilter.connect(hydroBodyGain)
  hydroBodyGain.connect(hydroEnv)

  hydroEnv.connect(highpass)

  highpass.connect(distanceFilter)
  distanceFilter.connect(masterGain)
  if (stereo) {
    masterGain.connect(stereo)
    stereo.connect(destination)
  } else {
    masterGain.connect(destination)
  }

  const tickOffset = noiseBuffer.duration > 0.2 ? noiseBuffer.duration * 0.37 : 0
  bedSource.start(initTime)
  if (tickOffset > 0) {
    tickSource.start(initTime, tickOffset)
  } else {
    tickSource.start(initTime)
  }
  lfoSpool.start(initTime)
  lfoBearing.start(initTime)

  // Hot-path state (primitives only -> zero allocations during listen)
  let disposed = false
  let noticed = false
  let rngState = 0x51a7c3d1
  let lastAppliedLevel = 0
  let lastAppliedPan = 0
  let lastAppliedAttention = -1
  let lastAppliedEffort = -1
  let nextTickTime = -1
  let lastWhirrTime = -Infinity
  let whirrEndTime = -Infinity

  function nextRand(): number {
    let x = rngState | 0
    x ^= x << 13
    x ^= x >>> 17
    x ^= x << 5
    rngState = x
    return (x >>> 0) / 0x100000000
  }

  function scheduleTickTap(startTime: number, freqHz: number, peak: number, decaySec: number): void {
    tickFilter.frequency.setValueAtTime(freqHz, startTime)
    tickEnv.gain.setValueAtTime(0.0001, startTime)
    tickEnv.gain.linearRampToValueAtTime(peak, startTime + 0.003)
    tickEnv.gain.exponentialRampToValueAtTime(0.0001, startTime + decaySec)
    tickEnv.gain.setValueAtTime(0, startTime + decaySec + 0.004)
  }

  function scheduleTickOrRattle(startTime: number, attention: number, effort: number): void {
    const workScale = (1 + 0.38 * effort) * (1 - 0.48 * attention)
    const basePeak = (0.21 + nextRand() * 0.09) * workScale
    const baseFreq = 1520 + nextRand() * 1020 + effort * 150 - attention * 180
    const decay1 = 0.02 + nextRand() * 0.012

    tickEnv.gain.cancelScheduledValues(startTime)
    tickFilter.frequency.cancelScheduledValues(startTime)
    scheduleTickTap(startTime, baseFreq, basePeak, decay1)

    // Occasional soft double-tap linkage rattle, restrained so it never drums
    const rattleChance = (0.08 + 0.2 * effort) * (1 - 0.7 * attention)
    if (nextRand() < rattleChance) {
      const gap = 0.056 + nextRand() * 0.032
      const freq2 = clamp(baseFreq + (nextRand() * 2 - 1) * 280, 1250, 2900)
      const peak2 = basePeak * (0.48 + nextRand() * 0.18)
      const decay2 = 0.018 + nextRand() * 0.01
      scheduleTickTap(startTime + gap, freq2, peak2, decay2)
    }
  }

  function scheduleNoticeWhirr(now: number): void {
    const t0 = now + 0.015
    const end = t0 + WHIRR_DURATION_SEC
    const pitchJitter = 0.94 + nextRand() * 0.12
    // Share the spatial bus so the servo moves with the head even through a camera turn.
    onLift?.(highpass, pitchJitter, t0 - now)

    hydroFluidFilter.frequency.cancelScheduledValues(t0)
    hydroFluidFilter.frequency.setValueAtTime(300 * pitchJitter, t0)
    hydroFluidFilter.frequency.exponentialRampToValueAtTime(660 * pitchJitter, t0 + 0.28)
    hydroFluidFilter.frequency.exponentialRampToValueAtTime(410 * pitchJitter, t0 + 0.70)

    hydroBodyFilter.frequency.cancelScheduledValues(t0)
    hydroBodyFilter.frequency.setValueAtTime(145 * pitchJitter, t0)
    hydroBodyFilter.frequency.exponentialRampToValueAtTime(230 * pitchJitter, t0 + 0.26)
    hydroBodyFilter.frequency.exponentialRampToValueAtTime(160 * pitchJitter, t0 + 0.70)

    hydroEnv.gain.cancelScheduledValues(t0)
    hydroEnv.gain.setValueAtTime(0.0001, t0)
    hydroEnv.gain.linearRampToValueAtTime(0.68, t0 + 0.17)
    hydroEnv.gain.linearRampToValueAtTime(0.52, t0 + 0.42)
    hydroEnv.gain.exponentialRampToValueAtTime(0.0001, t0 + 0.72)
    hydroEnv.gain.setValueAtTime(0, end)

    // Tiny damped valve-seat click as the folding boom settles into its watching pose.
    const seatTime = t0 + 0.67
    tickEnv.gain.cancelScheduledValues(seatTime)
    tickFilter.frequency.cancelScheduledValues(seatTime)
    scheduleTickTap(seatTime, 1480 * pitchJitter, 0.18, 0.022)

    lastWhirrTime = now
    whirrEndTime = end + 0.05
    nextTickTime = end + 0.6 + nextRand() * 0.65
  }

  return {
    peek(x: number, z: number, yaw: number, attention?: number, effort?: number): number {
      if (disposed) return 0
      mix.sample(x, z, yaw, attention ?? 0, effort ?? 0)
      return mix.proximity
    },

    listen(x: number, z: number, yaw: number, attention?: number, effort?: number, focusScale = 1): void {
      if (disposed) return

      const hasExplicitAttention = attention !== undefined
      mix.sample(x, z, yaw, attention ?? 0, effort ?? 0)
      const now = ctx.currentTime
      const targetLevel = mix.level * clamp(focusScale, 0, 1)

      // Hysteresis reset for the one-shot hydraulic notice whirr
      if (noticed) {
        if (hasExplicitAttention) {
          if (mix.attention <= REEDBINDER_NOTICE_EXIT_ATTENTION) noticed = false
        } else if (mix.distance >= REEDBINDER_NOTICE_EXIT_DISTANCE) {
          noticed = false
        }
      }

      if (targetLevel <= 0) {
        if (lastAppliedLevel > 0) {
          masterGain.gain.setTargetAtTime(0, now, 0.16)
          distanceFilter.frequency.setTargetAtTime(MIN_CUTOFF_HZ, now, 0.18)
          lastAppliedLevel = 0
        }
        nextTickTime = -1
        return
      }

      const wasSilent = lastAppliedLevel === 0
      if (wasSilent || Math.abs(targetLevel - lastAppliedLevel) > LEVEL_EPS) {
        masterGain.gain.setTargetAtTime(targetLevel, now, 0.16)
        distanceFilter.frequency.setTargetAtTime(mix.cutoff, now, 0.18)
        lastAppliedLevel = targetLevel
      }

      if (stereo && (wasSilent || Math.abs(mix.pan - lastAppliedPan) > PAN_EPS)) {
        if (wasSilent) {
          // Place pan immediately while masterGain is still at 0 so fade-in starts on azimuth.
          stereo.pan.setValueAtTime(mix.pan, now)
        } else {
          stereo.pan.setTargetAtTime(mix.pan, now, 0.12)
        }
        lastAppliedPan = mix.pan
      }

      if (
        wasSilent ||
        Math.abs(mix.attention - lastAppliedAttention) > ACTION_EPS ||
        Math.abs(mix.effort - lastAppliedEffort) > ACTION_EPS
      ) {
        bearingGain.gain.setTargetAtTime(mix.bearingGain, now, 0.18)
        spoolGain.gain.setTargetAtTime(mix.spoolGain, now, 0.16)
        spoolFilter.frequency.setTargetAtTime(mix.spoolFreq, now, 0.2)
        lfoSpoolAmp.gain.setTargetAtTime(mix.spoolModDepth, now, 0.22)
        lastAppliedAttention = mix.attention
        lastAppliedEffort = mix.effort
      }

      // Trigger one soft hydraulic whirr when the Reedbinder notices the visitor
      if (!noticed) {
        const shouldNotice = hasExplicitAttention
          ? mix.attention >= REEDBINDER_NOTICE_ENTER_ATTENTION
          : mix.distance <= REEDBINDER_NOTICE_ENTER_DISTANCE
        if (shouldNotice) {
          noticed = true
          if (now - lastWhirrTime >= WHIRR_COOLDOWN_SEC) {
            scheduleNoticeWhirr(now)
          }
        }
      }

      // Drive subtle pawl ticks & linkage rattles from 20 Hz listen ticks (no timers).
      // Suppress random ticks when ducked behind another nearby focus.
      if (focusScale < 0.6) {
        return
      }
      if (nextTickTime < 0) {
        nextTickTime = now + 0.55 + nextRand() * 0.65
      } else if (now >= nextTickTime && now >= whirrEndTime) {
        const t = now + 0.01
        scheduleTickOrRattle(t, mix.attention, mix.effort)
        const workPace = 1 - 0.48 * mix.effort
        const watchSlow = 1 + 1.2 * mix.attention
        const minGap = 1.15 * workPace * watchSlow
        const spanGap = 1.05 * workPace * watchSlow
        nextTickTime = t + minGap + nextRand() * spanGap
      }
    },

    silenceTransients(): void {
      if (disposed) return
      const now = ctx.currentTime
      smoothTarget(hydroEnv.gain, 0, now, 0.015)
      smoothTarget(tickEnv.gain, 0, now, 0.015)
      hydroFluidFilter.frequency.cancelScheduledValues(now)
      hydroBodyFilter.frequency.cancelScheduledValues(now)
      tickFilter.frequency.cancelScheduledValues(now)
      nextTickTime = -1
    },

    reset(): void {
      if (disposed) return

      mix.distance = Infinity
      mix.proximity = 0
      mix.level = 0
      mix.pan = 0
      mix.cutoff = MIN_CUTOFF_HZ
      mix.attention = 0
      mix.effort = 0
      mix.bearingGain = 0.26
      mix.spoolGain = 0.2
      mix.spoolFreq = 740
      mix.spoolModDepth = 0.016

      noticed = false
      lastAppliedLevel = 0
      lastAppliedPan = 0
      lastAppliedAttention = -1
      lastAppliedEffort = -1
      nextTickTime = -1
      lastWhirrTime = -Infinity
      whirrEndTime = -Infinity

      const now = ctx.currentTime
      const tau = ctx.state === 'suspended' ? 0.01 : 0.05
      smoothTarget(masterGain.gain, 0, now, tau)
      smoothTarget(distanceFilter.frequency, MIN_CUTOFF_HZ, now, tau)
      if (stereo) {
        smoothTarget(stereo.pan, 0, now, tau)
      }
      smoothTarget(bearingGain.gain, mix.bearingGain, now, tau)
      smoothTarget(spoolGain.gain, mix.spoolGain, now, tau)
      smoothTarget(spoolFilter.frequency, mix.spoolFreq, now, tau)
      smoothTarget(lfoSpoolAmp.gain, mix.spoolModDepth, now, tau)

      smoothTarget(hydroEnv.gain, 0, now, 0.02)
      smoothTarget(tickEnv.gain, 0, now, 0.02)
      hydroFluidFilter.frequency.cancelScheduledValues(now)
      hydroBodyFilter.frequency.cancelScheduledValues(now)
      tickFilter.frequency.cancelScheduledValues(now)
    },

    dispose(): void {
      if (disposed) return
      disposed = true

      try { bedSource.stop() } catch { /* already stopped */ }
      try { tickSource.stop() } catch { /* already stopped */ }
      try { lfoSpool.stop() } catch { /* already stopped */ }
      try { lfoBearing.stop() } catch { /* already stopped */ }

      bedSource.disconnect()
      tickSource.disconnect()
      bearingFilter.disconnect()
      bearingGain.disconnect()
      spoolFilter.disconnect()
      spoolGain.disconnect()
      lfoSpool.disconnect()
      lfoSpoolFreq.disconnect()
      lfoSpoolAmp.disconnect()
      lfoBearing.disconnect()
      lfoBearingFreq.disconnect()
      tickFilter.disconnect()
      tickEnv.disconnect()
      hydroFluidFilter.disconnect()
      hydroFluidGain.disconnect()
      hydroBodyFilter.disconnect()
      hydroBodyGain.disconnect()
      hydroEnv.disconnect()
      highpass.disconnect()
      distanceFilter.disconnect()
      masterGain.disconnect()
      if (stereo) stereo.disconnect()
    },
  }
}
