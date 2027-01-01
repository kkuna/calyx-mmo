export interface FixedStepOptions {
  /** Fixed simulation tick duration in milliseconds (e.g. 50 ms for 20 Hz). */
  stepMs: number
  /** Maximum ticks executed in a single wake-up after an event-loop stall. */
  maxCatchupTicks?: number
  /** Minimum delay passed to setTimeout to avoid busy-spinning. */
  minDelayMs?: number
  /** Monotonic millisecond clock (defaults to performance.now). */
  now?: () => number
}

export const DEFAULT_MAX_CATCHUP_TICKS = 4
export const DEFAULT_MIN_DELAY_MS = 1

/**
 * Bounded monotonic elapsed-time accumulator for fixed-step server ticks.
 *
 * Advances only whole `stepMs` intervals backed by real monotonic elapsed time
 * (never extra steps ahead of elapsed time), preserves fractional carry-over
 * across coarse OS timer quanta (such as Windows' 15.625 ms timer tick), and
 * clamps long stalls to `maxCatchupTicks` so the loop never enters a catch-up
 * spiral or busy-spins.
 */
export class FixedStepAccumulator {
  readonly stepMs: number
  readonly maxCatchupTicks: number
  readonly minDelayMs: number

  private readonly nowFn: () => number
  private readonly maxAccumulatorMs: number
  private lastNow = 0
  private accumulatorMs = 0
  private started = false

  constructor(options: FixedStepOptions) {
    if (!Number.isFinite(options.stepMs) || options.stepMs <= 0) {
      throw new Error(`Invalid stepMs: ${options.stepMs}`)
    }
    const maxCatchup = options.maxCatchupTicks ?? DEFAULT_MAX_CATCHUP_TICKS
    if (!Number.isInteger(maxCatchup) || maxCatchup < 1) {
      throw new Error(`Invalid maxCatchupTicks: ${maxCatchup}`)
    }
    const minDelay = options.minDelayMs ?? DEFAULT_MIN_DELAY_MS
    if (!Number.isFinite(minDelay) || minDelay < 1) {
      throw new Error(`Invalid minDelayMs: ${minDelay}`)
    }

    this.stepMs = options.stepMs
    this.maxCatchupTicks = maxCatchup
    this.minDelayMs = minDelay
    this.nowFn = options.now ?? (() => performance.now())
    this.maxAccumulatorMs = this.stepMs * this.maxCatchupTicks
  }

  /** Resets the clock baseline to the current monotonic timestamp. */
  reset(now = this.nowFn()): void {
    this.lastNow = now
    this.accumulatorMs = 0
    this.started = true
  }

  /**
   * Advances elapsed time up to `now` and returns the number of whole fixed
   * ticks due (`0..maxCatchupTicks`). Excess stall time beyond
   * `stepMs * maxCatchupTicks` is bounded and discarded.
   */
  consume(now = this.nowFn()): number {
    if (!this.started) {
      this.reset(now)
      return 0
    }
    const rawDelta = now - this.lastNow
    this.lastNow = now
    if (rawDelta > 0 && Number.isFinite(rawDelta)) {
      this.accumulatorMs = Math.min(this.accumulatorMs + rawDelta, this.maxAccumulatorMs)
    }

    const ticks = Math.floor(this.accumulatorMs / this.stepMs)
    if (ticks > 0) {
      this.accumulatorMs -= ticks * this.stepMs
    }
    return ticks
  }

  /**
   * Computes the next `setTimeout` delay in milliseconds from `afterWorkNow`,
   * automatically subtracting tick body execution time so tick work does not
   * drift the long-term rate.
   */
  nextDelayMs(afterWorkNow = this.nowFn()): number {
    if (!this.started) return Math.ceil(this.stepMs)
    const workMs = Math.max(0, afterWorkNow - this.lastNow)
    const remainingMs = this.stepMs - this.accumulatorMs - workMs
    return Math.max(this.minDelayMs, Math.ceil(remainingMs))
  }

  /** Remaining unconsumed fractional time in milliseconds (for diagnostics/tests). */
  get remainderMs(): number {
    return this.accumulatorMs
  }
}

export interface FixedStepLoopHandle {
  stop(): void
}

/**
 * Runs a fixed-step callback on a self-adjusting monotonic `setTimeout` loop.
 * Calls `onAfterTicks` once per wake-up whenever at least one fixed tick ran,
 * keeping Colyseus schema patch broadcasts aligned to ~20 Hz without double-patching.
 */
export function startFixedStepLoop(
  options: FixedStepOptions,
  onTick: () => void,
  onAfterTicks?: (ticksRan: number) => void,
): FixedStepLoopHandle {
  const accumulator = new FixedStepAccumulator(options)
  const nowFn = options.now ?? (() => performance.now())
  let timer: ReturnType<typeof setTimeout> | null = null
  let stopped = false

  const schedule = (delayMs: number) => {
    if (stopped) return
    timer = setTimeout(pump, delayMs)
  }

  const pump = () => {
    timer = null
    if (stopped) return

    const ticks = accumulator.consume(nowFn())
    for (let i = 0; i < ticks; i++) {
      if (stopped) return
      onTick()
    }
    if (ticks > 0 && !stopped && onAfterTicks) {
      onAfterTicks(ticks)
    }
    if (!stopped) {
      schedule(accumulator.nextDelayMs(nowFn()))
    }
  }

  accumulator.reset(nowFn())
  schedule(accumulator.nextDelayMs(nowFn()))

  return {
    stop() {
      if (stopped) return
      stopped = true
      if (timer !== null) {
        clearTimeout(timer)
        timer = null
      }
    },
  }
}
