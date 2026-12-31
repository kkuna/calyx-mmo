import type { ArenaLayout } from '@calyx/shared/arena'

type Creek = ArenaLayout['creek']

/** Distance to the near bank controls level. The nearest stretch of current
 * moves across the stereo field as the listener turns or crosses the stream. */
export class CreekMix {
  level = 0
  pan = 0
  cutoff = 0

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

    const distance = Math.sqrt(nearest)
    const shore = Math.max(0, distance - width)
    const f = Math.max(0, 1 - shore / 14)
    const proximity = f * f * (3 - 2 * f) / (1 + 0.12 * shore)
    this.level = 0.82 * proximity
    this.cutoff = 1450 + 9100 * proximity
    this.pan = 0.72 * (dx * Math.cos(yaw) - dz * Math.sin(yaw)) / Math.max(1, distance + width * 0.6)
  }
}

export function playCreek(ctx: AudioContext, buffer: AudioBuffer, bus: AudioNode, creek: Creek) {
  const mix = new CreekMix(creek)
  const source = ctx.createBufferSource()
  const filter = ctx.createBiquadFilter()
  const level = ctx.createGain()
  const stereo = ctx.createStereoPanner()
  filter.type = 'lowpass'
  filter.Q.value = 0.6
  level.gain.value = 0
  source.buffer = buffer
  source.loop = true
  source.connect(filter).connect(level).connect(stereo).connect(bus)
  source.start()

  return {
    listen(x: number, z: number, yaw: number) {
      const previousLevel = mix.level, previousPan = mix.pan
      mix.sample(x, z, yaw)
      const now = ctx.currentTime
      if (mix.level !== previousLevel) {
        level.gain.setTargetAtTime(mix.level, now, 0.16)
        filter.frequency.setTargetAtTime(mix.cutoff, now, 0.18)
      }
      if (mix.level && (mix.pan !== previousPan || !previousLevel)) {
        stereo.pan.setTargetAtTime(mix.pan, now, 0.1)
      }
    },
    dispose() {
      source.stop()
      source.disconnect()
      filter.disconnect()
      level.disconnect()
      stereo.disconnect()
    },
  }
}
