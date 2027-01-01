import type { ArenaLayout } from '@calyx/shared/arena'

type Creek = ArenaLayout['creek']

const CREEK_MAX_DISTANCE = 12
const CREEK_MAX_LEVEL = 0.5
const MIN_CUTOFF_HZ = 1100
const CUTOFF_SPAN_HZ = 4900

function clamp(v: number, min: number, max: number): number {
  return v < min ? min : v > max ? max : v
}

/** Distance to the near bank controls level. The nearest stretch of current
 * moves across the stereo field as the listener turns or crosses the stream. */
export class CreekMix {
  proximity = 0
  level = 0
  pan = 0
  cutoff = MIN_CUTOFF_HZ

  constructor(private readonly creek: Creek) {}

  sample(x: number, z: number, yaw: number) {
    const { points, halfWidths } = this.creek
    let nearest = Infinity, dx = 0, dz = 0, width = 0
    for (let i = 1; i < points.length; i++) {
      const a = points[i - 1], b = points[i]
      const vx = b.x - a.x, vz = b.z - a.z
      const lenSq = vx * vx + vz * vz
      if (!lenSq) continue
      const t = Math.max(0, Math.min(1, ((x - a.x) * vx + (z - a.z) * vz) / lenSq))
      const sx = a.x + t * vx - x, sz = a.z + t * vz - z
      const d = sx * sx + sz * sz
      if (d >= nearest) continue
      nearest = d
      dx = sx
      dz = sz
      width = halfWidths[i - 1] + (halfWidths[i] - halfWidths[i - 1]) * t
    }

    if (!Number.isFinite(nearest)) {
      this.proximity = 0
      this.level = 0
      this.pan = 0
      this.cutoff = MIN_CUTOFF_HZ
      return
    }

    const distance = Math.sqrt(nearest)
    const shore = Math.max(0, distance - width)
    const f = Math.max(0, 1 - shore / CREEK_MAX_DISTANCE)
    const proximity = (f * f * (3 - 2 * f)) / (1 + 0.16 * shore)
    this.proximity = proximity
    this.level = CREEK_MAX_LEVEL * proximity
    this.cutoff = MIN_CUTOFF_HZ + CUTOFF_SPAN_HZ * proximity
    this.pan = 0.68 * (dx * Math.cos(yaw) - dz * Math.sin(yaw)) / Math.max(1, distance + width * 0.6)
  }
}

function smoothTarget(param: AudioParam, value: number, now: number, tau: number) {
  const held = param as AudioParam & { cancelAndHoldAtTime?: (cancelTime: number) => AudioParam }
  if (typeof held.cancelAndHoldAtTime === 'function') {
    held.cancelAndHoldAtTime(now)
  } else {
    param.cancelScheduledValues(now)
  }
  param.setTargetAtTime(value, now, tau)
}

export function playCreek(ctx: AudioContext, buffer: AudioBuffer, bus: AudioNode, creek: Creek) {
  const mix = new CreekMix(creek)
  const source = ctx.createBufferSource()
  const filter = ctx.createBiquadFilter()
  const level = ctx.createGain()
  const stereo = ctx.createStereoPanner()
  filter.type = 'lowpass'
  filter.Q.value = 0.6
  filter.frequency.value = MIN_CUTOFF_HZ
  level.gain.value = 0
  source.buffer = buffer
  source.loop = true
  source.connect(filter).connect(level).connect(stereo).connect(bus)
  source.start()

  let disposed = false
  let lastAppliedLevel = 0
  let lastAppliedPan = 0

  return {
    peek(x: number, z: number, yaw: number): number {
      if (disposed) return 0
      mix.sample(x, z, yaw)
      return mix.proximity
    },
    listen(x: number, z: number, yaw: number, focusScale = 1) {
      if (disposed) return
      mix.sample(x, z, yaw)
      const targetLevel = mix.level * clamp(focusScale, 0, 1)
      const now = ctx.currentTime
      if (Math.abs(targetLevel - lastAppliedLevel) > 1e-4) {
        level.gain.setTargetAtTime(targetLevel, now, 0.18)
        filter.frequency.setTargetAtTime(mix.cutoff, now, 0.2)
        lastAppliedLevel = targetLevel
      }
      if (targetLevel > 0 && (Math.abs(mix.pan - lastAppliedPan) > 1e-4 || lastAppliedLevel === 0)) {
        stereo.pan.setTargetAtTime(mix.pan, now, 0.12)
        lastAppliedPan = mix.pan
      }
    },
    reset() {
      if (disposed) return
      mix.proximity = 0
      mix.level = 0
      mix.pan = 0
      mix.cutoff = MIN_CUTOFF_HZ
      lastAppliedLevel = 0
      lastAppliedPan = 0
      const now = ctx.currentTime
      const tau = ctx.state === 'suspended' ? 0.01 : 0.05
      smoothTarget(level.gain, 0, now, tau)
      smoothTarget(filter.frequency, MIN_CUTOFF_HZ, now, tau)
      smoothTarget(stereo.pan, 0, now, tau)
    },
    dispose() {
      if (disposed) return
      disposed = true
      try { source.stop() } catch { /* already stopped */ }
      source.disconnect()
      filter.disconnect()
      level.disconnect()
      stereo.disconnect()
    },
  }
}
