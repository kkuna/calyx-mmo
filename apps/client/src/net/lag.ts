export interface LagClock {
  now(): number
  setTimer(fn: () => void, ms: number): ReturnType<typeof setTimeout>
  clearTimer(id: ReturnType<typeof setTimeout>): void
}

export const defaultLagClock: LagClock = {
  now: () => (typeof performance !== 'undefined' ? performance.now() : Date.now()),
  setTimer: (fn, ms) => globalThis.setTimeout(fn, ms),
  clearTimer: id => globalThis.clearTimeout(id),
}

export const MAX_LAG_QUEUE = 256

interface QueuedTask {
  readonly dueAt: number
  readonly run: () => void
}

/**
 * Bounded, strictly FIFO delay pipe used for optional dev/test simulated RTT.
 * Executes synchronously with zero overhead when delayMs <= 0.
 */
export class DelayPipe {
  private readonly delayMs: number
  private readonly maxQueue: number
  private readonly clock: LagClock
  private readonly queue: QueuedTask[] = []
  private timer: ReturnType<typeof setTimeout> | null = null
  private lastDueAt = -Infinity
  private disposed = false

  constructor(delayMs: number, clock: LagClock = defaultLagClock, maxQueue = MAX_LAG_QUEUE) {
    this.delayMs = Number.isFinite(delayMs) && delayMs > 0 ? delayMs : 0
    this.maxQueue = Math.max(1, maxQueue)
    this.clock = clock
  }

  get pending(): number {
    return this.queue.length
  }

  get oneWayMs(): number {
    return this.delayMs
  }

  enqueue(run: () => void): void {
    if (this.disposed) return
    if (this.delayMs <= 0) {
      run()
      return
    }

    const now = this.clock.now()
    const dueAt = Math.max(this.lastDueAt, now + this.delayMs)
    this.lastDueAt = dueAt

    if (this.queue.length >= this.maxQueue) {
      this.queue.shift()
    }
    this.queue.push({ dueAt, run })
    if (this.timer === null) {
      this.scheduleNext(now)
    }
  }

  /** Drops all queued work and cancels any pending timer without disposing the pipe. */
  clear(): void {
    this.queue.length = 0
    this.lastDueAt = -Infinity
    if (this.timer !== null) {
      this.clock.clearTimer(this.timer)
      this.timer = null
    }
  }

  dispose(): void {
    this.disposed = true
    this.clear()
  }

  private scheduleNext(now: number): void {
    if (this.disposed || this.queue.length === 0) {
      this.timer = null
      return
    }
    const waitMs = Math.max(0, Math.ceil(this.queue[0].dueAt - now))
    this.timer = this.clock.setTimer(() => {
      this.timer = null
      this.flushDue()
    }, waitMs)
  }

  private flushDue(): void {
    if (this.disposed) return
    const now = this.clock.now()
    while (!this.disposed && this.queue.length > 0 && this.queue[0].dueAt <= now + 0.5) {
      const next = this.queue.shift()!
      next.run()
    }
    if (!this.disposed && this.queue.length > 0) {
      this.scheduleNext(this.clock.now())
    }
  }
}

export interface LagPipes {
  readonly inbound: DelayPipe
  readonly outbound: DelayPipe
  readonly rttMs: number
  clear(): void
  dispose(): void
}

/** Splits simulated RTT equally across inbound and outbound gameplay paths. */
export function createLagPipes(rttMs: number, clock: LagClock = defaultLagClock): LagPipes {
  const safeRtt = Number.isFinite(rttMs) && rttMs > 0 ? rttMs : 0
  const half = safeRtt * 0.5
  const inbound = new DelayPipe(half, clock)
  const outbound = new DelayPipe(half, clock)
  return {
    inbound,
    outbound,
    rttMs: safeRtt,
    clear() {
      inbound.clear()
      outbound.clear()
    },
    dispose() {
      inbound.dispose()
      outbound.dispose()
    },
  }
}
