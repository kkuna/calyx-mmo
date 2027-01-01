import { clamp } from '../geometry';

/**
 * How the body carries its weight. The simulation reverses a run in a quarter of a second and its facing flips
 * in less; a person leans against the change, turns with some inertia, and looks where they are going first.
 * The facing itself is never altered: `yaw` is only where the body is shown to be on its way there.
 */

const TAU = Math.PI * 2;
/** Hard braking, m/s²: between easing off uphill and the ground deceleration of the movement model. */
const BRAKING = 24;
/** Radians a second of steady steering the body follows without falling behind. */
const STEADY = 5;
/** A turn this wide could go either way round. */
const ABOUT = 2.3;

const damp = (rate: number, dt: number): number => 1 - Math.exp(-rate * dt);
const wrap = (a: number): number => a - TAU * Math.round(a / TAU);

export class Momentum {
  /** Visible heading, and how fast it turns. */
  yaw = 0;
  rate = 0;
  /** Left to turn, signed the way the body is going round. */
  ahead = 0;
  /** Unit direction of travel in the world. Held while still, and through a reversal until `turnabout`. */
  dirX = 0;
  dirZ = -1;
  /** Smoothed acceleration in the world. */
  ax = 0;
  az = 0;
  /** Speed is being shed as fast as legs can. */
  braking = false;
  /** Now moving against `dirX`, `dirZ`. */
  reversed = false;

  private vx = 0;
  private vz = 0;
  private fx = 0;
  private fz = 0;
  private facing = 0;
  private spin = 0;
  private way = 0;
  /** Seconds left of leading the facing round toward the new travel. */
  private leading = 0;

  seat(yaw: number): void {
    this.yaw = this.facing = yaw;
    this.dirX = -Math.sin(yaw); this.dirZ = -Math.cos(yaw);
    this.rate = this.ahead = this.ax = this.az = this.vx = this.vz = this.fx = this.fz = this.spin = this.way = this.leading = 0;
    this.braking = this.reversed = false;
  }

  /** Takes the distance moved in the world since the last frame. */
  travel(dx: number, dz: number, dt: number): void {
    const vx = this.vx = dx / dt, vz = this.vz = dz / dt, k = damp(70, dt), smooth = damp(16, dt);
    const ax = ((vx - this.fx) * k) / dt, az = ((vz - this.fz) * k) / dt;
    this.fx += (vx - this.fx) * k; this.fz += (vz - this.fz) * k;
    const size = Math.sqrt(ax * ax + az * az), fit = size > 45 ? 45 / size : 1;
    this.ax += (ax * fit - this.ax) * smooth; this.az += (az * fit - this.az) * smooth;
    const speed = Math.sqrt(vx * vx + vz * vz), along = vx * this.dirX + vz * this.dirZ;
    this.braking = along > 0 && -(ax * vx + az * vz) > BRAKING * speed;
    this.reversed = speed > 0.3 && along < -0.2 * speed;
    if (speed < 0.3 || this.reversed) return;
    const a = damp(18, dt), x = this.dirX + (vx / speed - this.dirX) * a, z = this.dirZ + (vz / speed - this.dirZ) * a, n = Math.sqrt(x * x + z * z) || 1;
    this.dirX = x / n; this.dirZ = z / n;
  }

  /** Metres until the body comes to rest, braking as it is. */
  stopping(speed: number): number {
    return (speed * speed) / (2 * clamp(Math.sqrt(this.ax * this.ax + this.az * this.az), 30, 45));
  }

  /** Accepts the new direction of travel. */
  turnabout(): void {
    const speed = Math.sqrt(this.vx * this.vx + this.vz * this.vz) || 1;
    this.dirX = this.vx / speed; this.dirZ = this.vz / speed;
    this.reversed = false;
    this.leading = 0.4;
    this.way = 0;
  }

  /** With nothing much between the two ways round, turns through this side: 1 left, -1 right. */
  through(way: number): void {
    if (Math.abs(wrap(this.heading() - this.yaw)) > ABOUT) this.way = way;
  }

  /** Turns the body toward its facing. `grip` is how directly: higher leaves less of a swing. */
  turn(facing: number, grip: number, dt: number): void {
    const spin = wrap(facing - this.facing) / dt;
    this.facing = facing;
    this.spin += (spin - this.spin) * damp(60, dt);
    let target = facing;
    // The facing flips a moment before the feet are ready to go with it.
    if (this.reversed && Math.abs(this.spin) > 1.5) target = this.yaw;
    else if (this.leading > 0) {
      this.leading -= dt;
      const travel = this.heading(), off = Math.abs(wrap(travel - facing));
      // Only when the facing is itself on its way round. Someone stepping sideways while aiming keeps their aim.
      if (Math.abs(this.spin) > 1.5 || off < 0.5) { target = travel; grip = Math.min(grip, 17); } else this.leading = this.way = 0;
    }
    let left = wrap(target - this.yaw);
    if (this.way !== 0 && Math.abs(left) > ABOUT) { if (left * this.way < 0) left += TAU * this.way; } else this.way = 0;
    const steps = dt > 0.02 ? 3 : 1, h = dt / steps, steer = clamp(this.leading > 0 || this.reversed ? 0 : spin, -STEADY, STEADY);
    for (let i = 0; i < steps; i++) {
      this.rate += (left * grip * grip + (steer - this.rate) * 2 * grip) * h;
      this.yaw += this.rate * h;
      left -= this.rate * h;
    }
    this.yaw = wrap(this.yaw);
    this.ahead = left;
  }

  private heading(): number { return Math.atan2(-this.dirX, -this.dirZ); }
}
