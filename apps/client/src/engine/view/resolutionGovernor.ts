const LEVELS = [1, 0.86, 0.74, 0.64] as const;
/** Frames slower than this on average (about 53 FPS) call for fewer pixels. */
const SLOW_MS = 18.8;
const FAST_MS = 17.2;
const WINDOW_MS = 1200;

/**
 * Trades scene resolution for frame rate. It only keeps a reduction that actually helped,
 * so a CPU-bound or refresh-capped machine is not left blurry for nothing.
 */
export class ResolutionGovernor {
  private level = 0;
  private last = 0;
  private elapsed = 0;
  private frames = 0;
  private before = 0;
  private pinned = false;
  private calm = 0;
  private calmNeeded = 8;

  get scale(): number {
    return LEVELS[this.level] ?? 1;
  }

  reset(): void {
    this.level = 0;
    this.pinned = false;
    this.calmNeeded = 8;
    this.pause();
  }

  /** Discards timing across a hitch the renderer caused itself, such as a resize. */
  pause(): void {
    this.last = 0;
    this.elapsed = 0;
    this.frames = 0;
    this.before = 0;
    this.calm = 0;
  }

  /** Call once per frame; returns true when the scale changed. */
  tick(now: number): boolean {
    const delta = now - this.last;
    const first = this.last === 0;
    this.last = now;
    // Tab switches and loading stalls say nothing about GPU load.
    if (first || delta > 200) return false;
    this.elapsed += delta;
    this.frames += 1;
    if (this.elapsed < WINDOW_MS) return false;

    const average = this.elapsed / this.frames;
    this.elapsed = 0;
    this.frames = 0;

    if (this.before > 0) {
      const helped = average < this.before * 0.94;
      this.before = 0;
      if (!helped && this.level > 0) {
        this.level -= 1;
        this.pinned = true;
        return true;
      }
    }
    if (average > SLOW_MS) {
      this.calm = 0;
      if (this.pinned || this.level >= LEVELS.length - 1) return false;
      this.before = average;
      this.level += 1;
      this.calmNeeded = Math.min(this.calmNeeded * 2, 120);
      return true;
    }
    this.calm = average < FAST_MS ? this.calm + 1 : 0;
    if (this.level > 0 && this.calm >= this.calmNeeded) {
      this.calm = 0;
      this.level -= 1;
      return true;
    }
    return false;
  }
}
