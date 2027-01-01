import { clamp, mix, smooth } from '../geometry';
import { GAITS } from './gaits';
import type { GaitData } from './gaits';

/**
 * Blends the measured gaits by ground speed. Curves are compared at the same point of the stride, and
 * every gait lands its left foot on phase 0 and its right on 0.5, so mixing them never blurs a footfall.
 */

/** Trunk channels, then the arm on the sampled side. Metres and degrees. */
export const G = { x: 0, y: 1, z: 2, pelvisPitch: 3, pelvisTwist: 4, pelvisRoll: 5, chestPitch: 6, chestTwist: 7, chestRoll: 8, armX: 9, armY: 10, armZ: 11, fore: 12 } as const;
const CHANNELS = 13;

interface Clip { data: GaitData; body: Float64Array; mean: Float64Array; samples: number; stance: Float64Array; pitch: Float64Array; lift: Float64Array; progress: Float64Array; drift: Float64Array }

const scaled = (values: readonly number[], k: number): Float64Array => Float64Array.from(values, (v) => v * k);

const CLIPS: readonly Clip[] = GAITS.map((data) => {
  const samples = data.body.x.length, body = new Float64Array(CHANNELS * samples);
  for (const [name, channel] of Object.entries(G)) body.set(scaled(data.body[name as keyof typeof G], channel < 3 ? 0.001 : 0.1), channel * samples);
  return {
    data, body, samples,
    mean: Float64Array.from({ length: CHANNELS }, (_, k) => body.subarray(k * samples, (k + 1) * samples).reduce((sum, v) => sum + v, 0) / samples),
    stance: scaled(data.stance, 0.1), pitch: scaled(data.pitch, 0.1), lift: scaled(data.lift, 0.001), progress: scaled(data.progress, 0.001), drift: scaled(data.drift, 0.001),
  };
});

/** Catmull-Rom through four neighbouring samples. */
const curve = (a: number, b: number, c: number, d: number, t: number): number =>
  b + 0.5 * t * (c - a + t * (2 * a - 5 * b + 4 * c - d + t * (3 * (b - c) + d - a)));

function loop(row: Float64Array, from: number, n: number, phase: number): number {
  const at = phase * n, i = Math.floor(at), k = (j: number): number => row[from + ((j + n) % n)]!;
  return curve(k(i - 1), k(i), k(i + 1), k(i + 2), at - i);
}

function span(row: Float64Array, t: number): number {
  const last = row.length - 1, at = clamp(t, 0, 1) * last, i = Math.min(last - 1, Math.floor(at));
  const b = row[i]!, c = row[i + 1]!;
  return curve(i > 0 ? row[i - 1]! : 2 * b - c, b, c, i + 2 <= last ? row[i + 2]! : 2 * c - b, at - i);
}

/** People break from a walk into a jog rather than easing between them. */
const BREAK = [1.9, 2.5] as const;
/** The first running gait. Those before it always keep a foot on the ground. */
const RUNS = CLIPS.findIndex((clip) => clip.data.duty < 0.5);
const SLOWEST = CLIPS[0]!.data, FASTEST = CLIPS[CLIPS.length - 1]!.data;

/** Two neighbouring gaits of one kind, mixed. */
class Pair {
  a: Clip;
  b: Clip;
  w = 0;
  constructor(private readonly first: number, private readonly last: number) { this.a = this.b = CLIPS[first]!; }
  choose(speed: number): void {
    let i = this.first;
    while (i < this.last - 1 && speed > CLIPS[i + 1]!.data.speed) i++;
    this.a = CLIPS[i]!; this.b = CLIPS[i + 1]!;
    this.w = clamp((speed - this.a.data.speed) / (this.b.data.speed - this.a.data.speed), 0, 1);
  }
  of(key: 'seconds' | 'duty' | 'reach' | 'width'): number { return mix(this.a.data[key], this.b.data[key], this.w); }
  body(channel: number, phase: number): number {
    return mix(loop(this.a.body, channel * this.a.samples, this.a.samples, phase), loop(this.b.body, channel * this.b.samples, this.b.samples, phase), this.w);
  }
  mean(channel: number): number { return mix(this.a.mean[channel]!, this.b.mean[channel]!, this.w); }
  foot(key: 'stance' | 'pitch' | 'lift' | 'progress' | 'drift', t: number): number { return mix(span(this.a[key], t), span(this.b[key], t), this.w); }
}

export class Gait {
  /** Metres covered per full cycle, and each foot's share of it on the ground. */
  cycle = 1;
  duty = 0.6;
  /** Ball of the foot at touchdown, ahead of the body and out from the centre line. */
  reach = 0;
  width = 0;
  /** 0 walking, 1 running. */
  running = 0;

  private readonly walk = new Pair(0, RUNS - 1);
  private readonly run = new Pair(RUNS, CLIPS.length - 1);

  /** `running` overrides where the speed alone would place the change from walk to run. */
  choose(speed: number, running = smooth(BREAK[0], BREAK[1], speed)): void {
    this.running = running;
    this.walk.choose(speed);
    this.run.choose(speed);
    // Slower than measured: shorter steps as well as slower ones.
    const size = speed < SLOWEST.speed ? Math.sqrt(Math.max(speed, 0.2) / SLOWEST.speed) : 1;
    const seconds = mix(this.walk.of('seconds'), this.run.of('seconds'), running);
    this.cycle = size < 1 ? SLOWEST.speed * SLOWEST.seconds * size : Math.min(speed, FASTEST.speed) * seconds;
    this.duty = mix(this.walk.of('duty'), this.run.of('duty'), running) + 0.08 * (1 - size);
    this.reach = mix(this.walk.of('reach'), this.run.of('reach'), running) * 0.001 * size;
    this.width = mix(this.walk.of('width'), this.run.of('width'), running) * 0.001;
  }

  body(channel: number, phase: number): number {
    const r = this.running;
    return r <= 0 ? this.walk.body(channel, phase) : r >= 1 ? this.run.body(channel, phase) : mix(this.walk.body(channel, phase), this.run.body(channel, phase), r);
  }

  /** The same channel with its movement about the average scaled. */
  swung(channel: number, phase: number, gain: number): number {
    const mean = mix(this.walk.mean(channel), this.run.mean(channel), this.running);
    return mean + (this.body(channel, phase) - mean) * gain;
  }

  /** Foot pitch through contact, `s` from touchdown to toe-off. */
  stance(s: number): number { return this.foot('stance', s); }

  /** The foot in the air, `q` from toe-off to touchdown. */
  pitch(q: number): number { return this.foot('pitch', q); }
  lift(q: number): number { return this.foot('lift', q); }
  progress(q: number): number { return this.foot('progress', q); }
  drift(q: number): number { return this.foot('drift', q); }

  private foot(key: 'stance' | 'pitch' | 'lift' | 'progress' | 'drift', t: number): number {
    const r = this.running;
    return r <= 0 ? this.walk.foot(key, t) : r >= 1 ? this.run.foot(key, t) : mix(this.walk.foot(key, t), this.run.foot(key, t), r);
  }
}
