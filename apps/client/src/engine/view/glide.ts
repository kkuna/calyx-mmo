/** Critically damped follower: eases in and out, never overshoots, and can be redirected at any moment. */
export class Glide {
  value = 0;
  private velocity = 0;

  /** @param rate settling speed; about 98% of the way after `6 / rate` seconds. */
  constructor(private readonly rate = 7) {}

  /** Exact for any time step. An infinite step arrives at once. */
  to(goal: number, dt: number): number {
    const offset = this.value - goal;
    if (dt === Infinity || (Math.abs(offset) < 1e-4 && Math.abs(this.velocity) < 1e-3)) {
      this.velocity = 0;
      return (this.value = goal);
    }
    const drive = (this.velocity + this.rate * offset) * dt;
    const decay = Math.exp(-this.rate * dt);
    this.value = goal + (offset + drive) * decay;
    this.velocity = (this.velocity - this.rate * drive) * decay;
    return this.value;
  }

  /** Restates the same motion from another origin. */
  shift(by: number): void {
    this.value += by;
  }
}
