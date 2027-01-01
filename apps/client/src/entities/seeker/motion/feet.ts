import { clamp, mix, smooth } from '../geometry';
import { ANKLE, HIP_X } from '../skeleton';
import type { Gait } from './gait';

/**
 * Where the feet are. A planted foot keeps its place in the world while the body travels and turns over
 * it, so it cannot skate; a foot in the air follows the measured swing from its last print to the next.
 * Standing still, each foot steps into place only when the body has left it behind.
 */

const D = Math.PI / 180, TAU = Math.PI * 2;
/** Sole, seen from the ball of the foot: the ankle behind it, its height over the toe hinge, and the heel. */
const BACK = 0.125, HINGE = 0.022, RISE = ANKLE - HINGE, HEEL = 0.082;
/** Relaxed stance: ball of each foot out, ahead, and its turn-out. */
const rest = (ankleX: number, ankleZ: number, yaw: number) => ({ x: ankleX - Math.sin(yaw) * BACK, z: ankleZ - Math.cos(yaw) * BACK, yaw });
const REST = [rest(-HIP_X - 0.034, -0.08, 19 * D), rest(HIP_X + 0.008, 0.035, -10 * D)] as const;
const TOE_OUT = 5 * D;
/** Narrowest track the boots and leg armour allow. */
const TRACK = 0.056;

const wrap = (a: number): number => a - TAU * Math.round(a / TAU);

export interface Foot {
  readonly side: -1 | 1;
  /** Ankle in the body's frame: right, up from the ground under the body, back. */
  x: number; y: number; z: number;
  /** Degrees, toe up positive; `toe` bends the toes back against the ground. */
  pitch: number; toe: number;
  /** The ground's own pitch under the sole, radians, fading as the foot leaves it. */
  incline: number;
  /** Turn relative to the body, radians. */
  yaw: number;
  /** Ground under the foot relative to the body, clearance above it, 1 while it carries weight, and how straight the leg may go. */
  ground: number; clear: number; load: number; straight: number;
  planted: boolean;
  /** Extra heel lift, in degrees, when the leg has run out of length behind the body. Kept until the next print. */
  push: number;
  /** Last print in the world: ball of the foot. */
  px: number; py: number; pz: number; pyaw: number;
}

interface Track extends Foot {
  /** Own stride phase, 0 at touchdown, and the phase it left the ground. */
  p: number; off: number;
  /** Standing step: progress or -1, and the ankle pose it began from in the world. */
  step: number; pace: number; sx: number; sz: number; rise: number; syaw: number; spitch: number;
  /** Fading difference from the pose shown before the gait took over. */
  ex: number; ey: number; ez: number; epitch: number; eyaw: number;
}

const track = (side: -1 | 1): Track => ({
  side, x: 0, y: ANKLE, z: 0, pitch: 0, toe: 0, incline: 0, yaw: 0, ground: 0, clear: 0, load: 1, straight: 1, planted: true, push: 0,
  px: 0, py: 0, pz: 0, pyaw: 0, p: 0, off: 0.6, step: -1, pace: 4, sx: 0, sz: 0, rise: 0, syaw: 0, spitch: 0, ex: 0, ey: 0, ez: 0, epitch: 0, eyaw: 0,
});

/** What the feet need to know about the body this frame. */
export interface Ground {
  x: number; y: number; z: number; yaw: number;
  /** Travel direction in the body's frame. */
  dirX: number; dirZ: number;
  /** Ground gradient in the body's frame. */
  slopeX: number; slopeZ: number;
}

export class Feet {
  readonly left = track(-1);
  readonly right = track(1);
  private readonly both = [this.left, this.right] as const;
  walking = false;
  private sin = 0;
  private cos = 1;
  /** Ankle relative to the ball for the pitch last asked for. */
  private back = BACK;
  private up = ANKLE;

  /** Puts both feet where they belong, without a step: after a teleport, a landing or a roll. */
  seat(g: Ground, gait: Gait, phase: number, walking: boolean): void {
    this.walking = walking;
    this.face(g);
    for (const f of this.both) {
      f.step = -1;
      f.ex = f.ey = f.ez = f.epitch = f.eyaw = 0;
      if (!walking) { this.print(f, g, REST[f.side < 0 ? 0 : 1].x, REST[f.side < 0 ? 0 : 1].z, REST[f.side < 0 ? 0 : 1].yaw); continue; }
      f.p = f.side < 0 ? phase : (phase + 0.5) % 1;
      f.off = gait.duty;
      this.print(f, g, f.side * Math.max(TRACK, gait.width) + g.dirX * (gait.reach - gait.cycle * f.p), g.dirZ * (gait.reach - gait.cycle * f.p), -f.side * TOE_OUT);
      f.planted = f.p < gait.duty;
    }
  }

  /** Phase to set off on from a stand: the rear foot leaves the ground first. */
  start(g: Ground, gait: Gait): number {
    this.face(g);
    const l = this.left, r = this.right;
    // A foot already stepping carries on as the swinging one.
    const swing = l.step >= 0 ? l : r.step >= 0 ? r : this.along(l, g) < this.along(r, g) ? l : r;
    const stand = swing === l ? r : l;
    swing.p = swing.off = gait.duty + 0.001;
    stand.p = (swing.p + 0.5) % 1;
    stand.off = gait.duty;
    stand.planted = true;
    swing.planted = false;
    const stepping = swing.step >= 0;
    l.step = r.step = -1;
    this.walking = true;
    if (stepping) {
      const x = swing.x, y = swing.y, z = swing.z, pitch = swing.pitch, yaw = swing.yaw;
      this.swing(swing, g, gait);
      swing.ex = x - swing.x; swing.ey = y - swing.y; swing.ez = z - swing.z; swing.epitch = pitch - swing.pitch; swing.eyaw = wrap(yaw - swing.yaw);
    }
    return l.p;
  }

  /** How far ahead of the body a print lies. */
  private along(f: Track, g: Ground): number {
    const x = f.px - g.x, z = f.pz - g.z;
    return (this.cos * x - this.sin * z) * g.dirX + (this.sin * x + this.cos * z) * g.dirZ;
  }

  /** Brings a foot caught in the air down where it will stand. */
  stop(g: Ground): void {
    this.walking = false;
    this.face(g);
    for (const f of this.both) if (!f.planted) this.begin(f, g, 0.24);
  }

  update(g: Ground, gait: Gait, phase: number, dt: number): void {
    this.face(g);
    if (this.walking) this.stride(g, gait, phase, dt); else this.stand(g, dt);
  }

  private stride(g: Ground, gait: Gait, phase: number, dt: number): void {
    const fade = Math.exp(-11 * dt);
    for (const f of this.both) {
      const p = f.side < 0 ? phase : (phase + 0.5) % 1;
      if (p < f.p - 0.5) {
        // Touchdown, back-dated to the instant it happened within the frame.
        const ahead = gait.reach - gait.cycle * p;
        this.print(f, g, f.side * Math.max(TRACK, gait.width) + g.dirX * ahead + f.ex, g.dirZ * ahead + f.ez, -f.side * TOE_OUT);
        f.ex = f.ey = f.ez = f.epitch = f.eyaw = 0;
      } else if (f.planted && p >= gait.duty) {
        f.planted = false;
        f.off = p;
      }
      f.p = p;
      f.ex *= fade; f.ey *= fade; f.ez *= fade; f.epitch *= fade; f.eyaw *= fade;
      if (f.planted) this.stance(f, g, gait, dt); else this.swing(f, g, gait);
      f.x += f.ex; f.y += f.ey; f.z += f.ez; f.pitch += f.epitch; f.yaw += f.eyaw;
    }
  }

  private stance(f: Track, g: Ground, gait: Gait, dt: number): void {
    const s = clamp(f.p / gait.duty, 0, 1);
    this.settle(f, g, dt);
    const forward = this.forward(g);
    f.pitch = gait.stance(s) * forward - f.push * smooth(0.45, 0.85, s);
    this.hold(f, g);
    f.toe = Math.max(0, -f.pitch);
    f.load = f.straight = 1;
  }

  private swing(f: Track, g: Ground, gait: Gait): void {
    const q = clamp((f.p - f.off) / (1 - f.off), 0, 1), forward = this.forward(g);
    // From: the ankle as contact left it. To: as the coming touchdown expects it, on ground the body has yet to reach.
    this.hinge(gait.stance(1) * forward - f.push);
    const x0 = f.px - g.x, z0 = f.pz - g.z, turn = wrap(f.pyaw - g.yaw), up0 = this.up;
    let fromX = this.cos * x0 - this.sin * z0 + Math.sin(turn) * this.back, fromZ = this.sin * x0 + this.cos * z0 + Math.cos(turn) * this.back;
    // In a turn the old print falls away to the outside. The leg follows the hips through instead of trailing out to it.
    const aside = ((fromX - f.side * Math.max(TRACK, gait.width)) * g.dirZ - fromZ * g.dirX) * smooth(0, 0.22, q);
    fromX -= aside * g.dirZ; fromZ += aside * g.dirX;
    this.hinge(gait.stance(0) * forward);
    const ahead = gait.reach + gait.cycle * (1 - f.p), yaw = -f.side * TOE_OUT;
    const toX = f.side * Math.max(TRACK, gait.width) + g.dirX * ahead + Math.sin(yaw) * this.back, toZ = g.dirZ * ahead + Math.cos(yaw) * this.back;
    const t = gait.progress(q), up1 = this.up;
    f.x = mix(fromX, toX, t) + f.side * gait.drift(q);
    f.z = mix(fromZ, toZ, t);
    f.yaw = mix(turn, yaw, smooth(0, 0.6, q));
    f.pitch = gait.pitch(q) * forward - f.push * (1 - smooth(0, 0.35, q));
    this.hinge(f.pitch);
    const lift = Math.max(this.up + 0.05 * q * (1 - q), gait.lift(q) + (up0 - gait.lift(0)) * (1 - q) + (up1 - gait.lift(1)) * q);
    f.ground = mix(f.py - g.y, this.slope(g, f.side * TRACK + g.dirX * gait.reach, g.dirZ * gait.reach), t);
    f.y = f.ground + lift;
    f.toe = Math.max(0, -f.pitch) * (1 - smooth(0, 0.35, q));
    f.clear = lift - this.up;
    this.tilt(f, g);
    f.load = smooth(0.93, 1, q);
    f.straight = Math.max(1 - smooth(0, 0.35, q), smooth(0.7, 1, q));
  }

  /** Standing: hold the prints, and step one foot at a time once the body has moved or turned off them. */
  private stand(g: Ground, dt: number): void {
    const l = this.left, r = this.right;
    for (const f of this.both) {
      const rest = REST[f.side < 0 ? 0 : 1];
      if (f.step < 0) {
        this.settle(f, g, dt);
        f.pitch += (0 - f.pitch) * (1 - Math.exp(-16 * dt));
        f.toe = Math.max(0, -f.pitch);
        f.load = f.straight = 1;
        this.hold(f, g);
        continue;
      }
      f.step = Math.min(1, f.step + dt * f.pace);
      const t = smooth(0, 1, f.step), x0 = f.sx - g.x, z0 = f.sz - g.z;
      const fromX = this.cos * x0 - this.sin * z0, fromZ = this.sin * x0 + this.cos * z0;
      const toX = rest.x + Math.sin(rest.yaw) * BACK, toZ = rest.z + Math.cos(rest.yaw) * BACK;
      const far = Math.min(0.5, Math.hypot(toX - fromX, toZ - fromZ));
      f.x = mix(fromX, toX, t); f.z = mix(fromZ, toZ, t);
      f.ground = mix(f.py - g.y, this.slope(g, rest.x, rest.z), t);
      f.clear = mix(f.rise, 0, t) + (0.03 + 0.12 * far) * Math.sin(Math.PI * f.step);
      f.pitch = mix(f.spitch, 0, smooth(0, 0.8, f.step)) - 14 * Math.sin(Math.PI * Math.min(1, f.step * 1.3)) * Math.min(1, far * 6);
      f.yaw = mix(wrap(f.syaw - g.yaw), rest.yaw, t);
      this.hinge(f.pitch);
      f.y = f.ground + this.up + f.clear;
      this.tilt(f, g);
      f.toe *= Math.exp(-14 * dt);
      f.load = smooth(0.8, 1, f.step);
      f.straight = 1;
      if (f.step >= 1) { f.step = -1; f.planted = true; this.print(f, g, rest.x, rest.z, rest.yaw); }
    }
    // One foot keeps the weight until the other is nearly down.
    if (Math.max(l.step, r.step) >= 0 && Math.max(l.step, r.step) < 0.8 || (l.step >= 0 && r.step >= 0)) return;
    const a = l.step < 0 ? this.stray(l, g) : 0, b = r.step < 0 ? this.stray(r, g) : 0, f = a > b ? l : r, worst = Math.max(a, b);
    if (worst > 1) this.begin(f, g, clamp(0.3 - 0.05 * (worst - 1), 0.15, 0.3));
  }

  /** How far a print is from where the foot would rest; above 1 it is worth a step. */
  private stray(f: Track, g: Ground): number {
    const rest = REST[f.side < 0 ? 0 : 1], x = f.px - g.x, z = f.pz - g.z;
    return Math.hypot(this.cos * x - this.sin * z - rest.x, this.sin * x + this.cos * z - rest.z) / 0.06 + Math.abs(wrap(f.pyaw - g.yaw - rest.yaw)) / (28 * D);
  }

  private begin(f: Track, g: Ground, seconds: number): void {
    f.step = 0; f.pace = 1 / seconds; f.planted = false;
    f.sx = g.x + this.cos * f.x + this.sin * f.z; f.sz = g.z - this.sin * f.x + this.cos * f.z;
    f.rise = f.clear; f.syaw = g.yaw + f.yaw; f.spitch = f.pitch;
    f.py = g.y + f.ground;
  }

  /** The ankle over its print. */
  private hold(f: Track, g: Ground): void {
    this.hinge(f.pitch);
    const x = f.px - g.x, z = f.pz - g.z;
    f.yaw = wrap(f.pyaw - g.yaw);
    f.x = this.cos * x - this.sin * z + Math.sin(f.yaw) * this.back;
    f.z = this.sin * x + this.cos * z + Math.cos(f.yaw) * this.back;
    f.ground = f.py - g.y;
    f.y = f.ground + this.up;
    f.clear = 0;
    this.tilt(f, g);
  }

  /** Lays the sole along the slope, turning about its print. Follows `hinge` for the same pitch. */
  private tilt(f: Track, g: Ground): void {
    f.incline = Math.atan(clamp(-g.slopeZ, -0.6, 0.6)) * (1 - smooth(0, 0.1, f.clear));
    const s = Math.sin(-f.incline), c = Math.cos(f.incline);
    f.y += this.up * (c - 1) + this.back * s;
    f.z += this.back * (c - 1) - this.up * s;
  }

  /** As the body passes over a print the real ground height there is known, which beats the slope it was placed by. */
  private settle(f: Track, g: Ground, dt: number): void {
    const x = f.px - g.x, z = f.pz - g.z, lx = this.cos * x - this.sin * z, lz = this.sin * x + this.cos * z;
    const along = lx * g.dirX + lz * g.dirZ, near = Math.exp(-((along / 0.16) ** 2));
    f.py += (g.y + this.slope(g, lx, lz) - f.py) * (1 - Math.exp(-26 * near * dt));
  }

  private print(f: Track, g: Ground, x: number, z: number, yaw: number): void {
    f.px = g.x + this.cos * x + this.sin * z; f.pz = g.z - this.sin * x + this.cos * z;
    f.py = g.y + this.slope(g, x, z); f.pyaw = g.yaw + yaw;
    f.planted = true;
    f.push = 0;
  }

  /** Heel lift turns about the ball of the foot and toe lift about the heel, never through the turf. */
  private hinge(pitch: number): void {
    const a = Math.abs(pitch) * D, s = Math.sin(a), c = Math.cos(a);
    if (pitch <= 0) { this.back = BACK * c - RISE * s; this.up = BACK * s + RISE * c + HINGE; }
    else { this.back = BACK + HEEL - (HEEL * c - ANKLE * s); this.up = HEEL * s + ANKLE * c; }
  }

  private slope(g: Ground, x: number, z: number): number { return clamp(g.slopeX * x + g.slopeZ * z, -0.3, 0.3); }
  /** Backpedalling and sidestepping land flatter. */
  private forward(g: Ground): number { return g.dirZ < 0 ? -g.dirZ : 0.3 * g.dirZ; }
  private face(g: Ground): void { this.sin = Math.sin(g.yaw); this.cos = Math.cos(g.yaw); }
}
