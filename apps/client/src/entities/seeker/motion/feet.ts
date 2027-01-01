import { clamp, mix, smooth } from '../geometry';
import { ANKLE, HIP_X } from '../skeleton';
import type { Gait } from './gait';

/**
 * Where the feet are. A planted foot keeps its place in the world while the body travels and turns over
 * it, so it cannot skate; a foot in the air follows the measured swing from its last print to the next.
 * Standing still, each foot steps into place only when the body has left it behind.
 * Braking hard, one foot is thrown out ahead and holds while the weight stops, and the run resumes off it.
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
/** Braking: where the planted foot ends up ahead of the stopped body, and the furthest ahead it is ever set down. */
const BRACE = 0.17, LUNGE = 0.48;
/** Least time in the air, in seconds, for a leg that changes direction. */
const SWING = 0.13;
/** Furthest a planted foot can be turned from the hips before it pivots on its ball. */
const PIVOT = 48 * D;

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
  /** Where a braking step is going in the world; other steps go to the relaxed stance. */
  aimed: boolean; tx: number; tz: number; tyaw: number;
  /** Fading difference from the pose shown before the gait took over, along the world's axes. */
  ex: number; ey: number; ez: number; epitch: number; eyaw: number;
  /** Size of that difference to begin with. */
  span: number;
}

const track = (side: -1 | 1): Track => ({
  side, x: 0, y: ANKLE, z: 0, pitch: 0, toe: 0, incline: 0, yaw: 0, ground: 0, clear: 0, load: 1, straight: 1, planted: true, push: 0,
  px: 0, py: 0, pz: 0, pyaw: 0, p: 0, off: 0.6, step: -1, pace: 4, sx: 0, sz: 0, rise: 0, syaw: 0, spitch: 0, aimed: false, tx: 0, tz: 0, tyaw: 0, ex: 0, ey: 0, ez: 0, epitch: 0, eyaw: 0, span: 0,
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
  /** The foot that took the weight in the latest braking, and whether braking goes on. */
  brace: Track | null = null;
  braking = false;
  open: -1 | 1 = 1;
  /** A braking step that came down during the latest update. */
  landed: -1 | 0 | 1 = 0;
  private sin = 0;
  private cos = 1;
  /** Ankle relative to the ball for the pitch last asked for. */
  private back = BACK;
  private up = ANKLE;

  /** Puts both feet where they belong, without a step: after a teleport, a landing or a roll. */
  seat(g: Ground, gait: Gait, phase: number, walking: boolean): void {
    this.walking = walking;
    this.braking = false;
    this.brace = null;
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
    l.step = r.step = -1;
    this.walking = true;
    this.braking = false;
    // It peels off the ground from however it was standing.
    this.join(swing, g, gait);
    return l.p;
  }

  /** Carries a foot over from the pose it is in to the stride's own path for its phase. */
  private join(f: Track, g: Ground, gait: Gait): void {
    const x = f.x, y = f.y, z = f.z, pitch = f.pitch, yaw = f.yaw;
    this.swing(f, g, gait);
    const dx = x - f.x, dz = z - f.z;
    f.ex = this.cos * dx + this.sin * dz; f.ez = this.cos * dz - this.sin * dx;
    f.ey = y - f.y; f.epitch = pitch - f.pitch; f.eyaw = wrap(yaw - f.yaw);
    f.span = Math.hypot(dx, dz);
  }

  /**
   * Hard braking, with `stop` metres still to go. A foot already far enough ahead takes the weight;
   * otherwise the free one is thrown out in front. `side` is the leg to prefer, if either would do.
   */
  brake(g: Ground, stop: number, side: -1 | 0 | 1): void {
    this.face(g);
    this.braking = true;
    const l = this.left, r = this.right;
    for (const f of this.both) { f.step = -1; f.ex = f.ey = f.ez = f.epitch = f.eyaw = 0; }
    const ahead = (f: Track): number => (f.planted ? this.along(f, g) - stop : -9);
    const held = ahead(l) > ahead(r) ? l : r;
    if (ahead(held) > -0.1) { this.brace = held; return; }
    // Moving sideways the outer leg is the only one that can reach without crossing.
    const outer = g.dirX < 0 ? l : r, reach = (f: Track): number => f.x * g.dirX + f.z * g.dirZ;
    const f = Math.abs(g.dirX) > 0.6 ? outer : l.planted ? r : r.planted ? l : side !== 0 ? (side < 0 ? l : r) : reach(l) > reach(r) ? l : r;
    this.lunge(f, g, stop);
  }

  private lunge(f: Track, g: Ground, stop: number): void {
    const behind = Math.max(0, 0.3 - (f.x * g.dirX + f.z * g.dirZ)), seconds = clamp(0.055 + 0.07 * behind, 0.055, 0.105);
    this.begin(f, g, seconds);
    // The body covers some of the distance while the foot is on its way down.
    const covered = stop * (1 - (1 - Math.min(1, seconds / 0.118)) ** 2);
    const far = Math.min(stop + BRACE, covered + LUNGE), x = f.side * TRACK * 1.5 + g.dirX * far, z = g.dirZ * far;
    f.aimed = true;
    f.tx = g.x + this.cos * x + this.sin * z; f.tz = g.z - this.sin * x + this.cos * z;
    f.tyaw = g.yaw - f.side * TOE_OUT * 2;
    this.brace = f;
  }

  /** The braking foot is still in the air. */
  get reaching(): boolean { return this.braking && this.brace !== null && this.brace.step >= 0; }

  /**
   * Takes up the stride in the direction now travelled, off whichever planted foot can push that way.
   * Returns the left foot's phase; `open` is then the way to turn that keeps the legs from crossing: 1 left, -1 right.
   */
  drive(g: Ground, gait: Gait, speed: number): number {
    this.face(g);
    const l = this.left, r = this.right, room = gait.duty - 0.02;
    const phase = (f: Track): number => Math.max(0, (gait.reach - this.along(f, g)) / gait.cycle);
    const can = (f: Track | null): f is Track => f !== null && f.planted && phase(f) < room;
    // Running, the braced leg springs back. Walking, the weight passes straight to the foot that now leads.
    const first = this.along(l, g) > this.along(r, g) ? l : r, second = first === l ? r : l;
    const push = gait.running > 0.5 && can(this.brace) ? this.brace : can(first) ? first : can(second) ? second : null;
    this.braking = false;
    this.brace = push;
    // With nothing to push from, the foot on the side of travel is brought down soonest.
    const lead = push ? (push === l ? r : l) : Math.abs(g.dirX) > 0.3 ? (g.dirX < 0 ? l : r) : first;
    // However late in its contact the pushing foot is, the other needs time to come round.
    const p = push ? Math.min((phase(push) + 0.5) % 1, 1 - (SWING * speed) / gait.cycle) : 0.84;
    // The standing foot should pass the body on its own side. Pushing off in front, that leaves the other leg to open
    // toward the new direction.
    this.open = push ? (this.along(push, g) < 0 ? push.side : push === l ? 1 : -1) : lead === l ? 1 : -1;
    for (const f of this.both) {
      f.p = f === lead ? p : (p + 0.5) % 1;
      f.off = gait.duty;
      f.step = -1;
      if (f === push) continue;
      if (f.planted) this.hold(f, g);
      f.planted = f.p < gait.duty && f.planted;
      if (f.planted) continue;
      // As if it had left the ground where a steady stride would have left it.
      const gone = gait.reach - gait.cycle * f.p, x = f.side * Math.max(TRACK, gait.width) + g.dirX * gone, z = g.dirZ * gone;
      f.px = g.x + this.cos * x + this.sin * z; f.pz = g.z - this.sin * x + this.cos * z;
      f.py = g.y + f.ground; f.pyaw = g.yaw - f.side * TOE_OUT; f.push = 0;
      this.join(f, g, gait);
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
    this.walking = this.braking = false;
    this.face(g);
    for (const f of this.both) if (!f.planted && f.step < 0) this.begin(f, g, 0.24);
  }

  update(g: Ground, gait: Gait, phase: number, dt: number): void {
    this.face(g);
    this.landed = 0;
    if (this.walking && !this.braking) this.stride(g, gait, phase, dt); else if (this.walking) this.skid(g, dt); else this.stand(g, dt);
  }

  private stride(g: Ground, gait: Gait, phase: number, dt: number): void {
    const fade = Math.exp(-13 * dt);
    for (const f of this.both) {
      const p = f.side < 0 ? phase : (phase + 0.5) % 1;
      if (p < f.p - 0.5) {
        // Touchdown, back-dated to the instant it happened within the frame.
        const ahead = gait.reach - gait.cycle * p;
        const ex = this.cos * f.ex - this.sin * f.ez, ez = this.sin * f.ex + this.cos * f.ez;
        this.print(f, g, this.beside(f, g, gait) + g.dirX * ahead + ex, this.across(f, g) + g.dirZ * ahead + ez, -f.side * TOE_OUT);
        f.ex = f.ey = f.ez = f.epitch = f.eyaw = 0;
      } else if (f.planted && p >= gait.duty) {
        f.planted = false;
        f.off = p;
      }
      f.p = p;
      f.ex *= fade; f.ey *= fade; f.ez *= fade; f.epitch *= fade; f.eyaw *= fade;
      if (f.planted) this.stance(f, g, gait, dt); else this.swing(f, g, gait);
      if (f.planted) continue;
      // How much of the distance is still to be made up. The foot is picked up clear of the ground for it.
      const left = f.span > 0.02 ? Math.min(1, Math.hypot(f.ex, f.ez) / f.span) : 0;
      f.x += this.cos * f.ex - this.sin * f.ez; f.z += this.sin * f.ex + this.cos * f.ez;
      // The toes bend only as far as the heel has really come up.
      if (f.pitch < 0) f.toe *= clamp((f.pitch + f.epitch) / f.pitch, 0, 1);
      f.pitch += f.epitch; f.yaw += f.eyaw;
      if (left > 0) this.skirt(f, f === this.left ? this.right : this.left, Math.min(1, left * 3));
      this.hinge(f.pitch);
      f.y = Math.max(f.y + f.ey, f.ground + this.up) + 0.4 * Math.min(f.span, 0.5) * left * (1 - left);
      f.clear = f.y - f.ground - this.up;
    }
  }

  /** A leg changing direction goes around the standing one, on its own side, and not through it. */
  private skirt(f: Track, other: Track, amount: number): void {
    const x = f.x - other.x + f.side * 0.08, z = f.z - other.z, away = Math.hypot(x, z) || 1, short = Math.max(0, 0.22 - away) * amount;
    f.x += (x / away) * short; f.z += (z / away) * short;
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
    const toX = this.beside(f, g, gait) + g.dirX * ahead + Math.sin(yaw) * this.back, toZ = this.across(f, g) + g.dirZ * ahead + Math.cos(yaw) * this.back;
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

  /** Out from the centre line: wider when travelling sideways, where the legs would otherwise meet. */
  private beside(f: Track, g: Ground, gait: Gait): number { return f.side * (Math.max(TRACK, gait.width) + 0.05 * Math.abs(g.dirX)); }
  /** Sidestepping, the leg that has to cross passes in front of the other. */
  private across(f: Track, g: Ground): number { return g.dirX * f.side < 0 ? 0.13 * g.dirX * f.side : 0.06 * g.dirX * f.side; }

  /** Braking: the brace holds, and the other leg stays down for as long as it can before gathering in under the hips. */
  private skid(g: Ground, dt: number): void {
    for (const f of this.both) {
      if (f.step >= 0) {
        this.advance(f, g, dt);
        if (f.planted) this.landed = f.side;
        continue;
      }
      const trail = -this.along(f, g);
      if (f.planted && (f === this.brace || trail < 0.36)) {
        this.settle(f, g, dt);
        f.pitch += (-clamp((trail - 0.08) * 130, 0, 42) - f.pitch) * (1 - Math.exp(-24 * dt));
        f.toe = Math.max(0, -f.pitch);
        f.load = f === this.brace ? 1 : smooth(0.36, 0.2, trail);
        f.straight = 1;
        this.hold(f, g);
        continue;
      }
      f.planted = false;
      const k = 1 - Math.exp(-13 * dt), x = f.side * 0.13 - g.dirX * 0.16, z = BACK - g.dirZ * 0.16;
      f.x += (x - f.x) * k; f.z += (z - f.z) * k;
      f.pitch += (-30 - f.pitch) * k; f.yaw += wrap(-f.side * TOE_OUT - f.yaw) * k;
      f.clear += (0.09 - f.clear) * k;
      f.toe *= 1 - k; f.load = 0; f.straight += (0.3 - f.straight) * k;
      f.ground = f.py - g.y;
      this.hinge(f.pitch);
      f.y = f.ground + this.up + f.clear;
    }
  }

  /** Standing: hold the prints, and step one foot at a time once the body has moved or turned off them. */
  private stand(g: Ground, dt: number): void {
    const l = this.left, r = this.right;
    for (const f of this.both) {
      if (f.step >= 0) { this.advance(f, g, dt); continue; }
      this.settle(f, g, dt);
      f.pitch += (0 - f.pitch) * (1 - Math.exp(-16 * dt));
      f.toe = Math.max(0, -f.pitch);
      f.load = f.straight = 1;
      this.hold(f, g);
    }
    // One foot keeps the weight until the other is nearly down.
    if (Math.max(l.step, r.step) >= 0 && Math.max(l.step, r.step) < 0.8 || (l.step >= 0 && r.step >= 0)) return;
    const a = l.step < 0 ? this.stray(l, g) : 0, b = r.step < 0 ? this.stray(r, g) : 0, f = a > b ? l : r, worst = Math.max(a, b);
    if (worst > 1) this.begin(f, g, clamp(0.3 - 0.05 * (worst - 1), 0.15, 0.3));
  }

  /** One frame of a single step, ending in a print. */
  private advance(f: Track, g: Ground, dt: number): void {
    const rest = REST[f.side < 0 ? 0 : 1];
    let restX = rest.x, restZ = rest.z, restYaw = rest.yaw;
    if (f.aimed) {
      const x = f.tx - g.x, z = f.tz - g.z;
      restX = this.cos * x - this.sin * z; restZ = this.sin * x + this.cos * z; restYaw = wrap(f.tyaw - g.yaw);
    }
    f.step = Math.min(1, f.step + dt * f.pace);
    // A braking leg is already moving: it only slows into its print.
    const t = f.aimed ? f.step * (1.4 - 0.4 * f.step) : smooth(0, 1, f.step), x0 = f.sx - g.x, z0 = f.sz - g.z;
    const fromX = this.cos * x0 - this.sin * z0, fromZ = this.sin * x0 + this.cos * z0;
    const toX = restX + Math.sin(restYaw) * BACK, toZ = restZ + Math.cos(restYaw) * BACK;
    const far = Math.min(0.5, Math.hypot(toX - fromX, toZ - fromZ));
    f.x = mix(fromX, toX, t); f.z = mix(fromZ, toZ, t);
    f.ground = mix(f.py - g.y, this.slope(g, restX, restZ), t);
    f.clear = f.aimed ? mix(f.rise, 0, f.step * f.step) + 0.14 * far * (1 - smooth(0.02, 0.12, f.rise)) * Math.sin(Math.PI * f.step) : mix(f.rise, 0, t) + (0.03 + 0.12 * far) * Math.sin(Math.PI * f.step);
    f.pitch = f.aimed ? mix(f.spitch, 9 * this.forward(g), smooth(0, 0.8, f.step))
      : mix(f.spitch, 0, smooth(0, 0.8, f.step)) - 14 * Math.sin(Math.PI * Math.min(1, f.step * 1.3)) * Math.min(1, far * 6);
    f.yaw = wrap(mix(0, wrap(restYaw - wrap(f.syaw - g.yaw)), t) + wrap(f.syaw - g.yaw));
    this.hinge(f.pitch);
    f.y = f.ground + this.up + f.clear;
    this.tilt(f, g);
    f.toe *= Math.exp(-14 * dt);
    f.load = smooth(f.aimed ? 0.5 : 0.8, 1, f.step);
    f.straight = 1;
    if (f.step < 1) return;
    f.step = -1;
    this.print(f, g, restX, restZ, restYaw);
    if (f.aimed) this.hold(f, g);
  }

  /** How far a print is from where the foot would rest; above 1 it is worth a step. */
  private stray(f: Track, g: Ground): number {
    const rest = REST[f.side < 0 ? 0 : 1], x = f.px - g.x, z = f.pz - g.z;
    return Math.hypot(this.cos * x - this.sin * z - rest.x, this.sin * x + this.cos * z - rest.z) / 0.06 + Math.abs(wrap(f.pyaw - g.yaw - rest.yaw)) / (28 * D);
  }

  private begin(f: Track, g: Ground, seconds: number): void {
    f.step = 0; f.pace = 1 / seconds; f.planted = f.aimed = false;
    f.sx = g.x + this.cos * f.x + this.sin * f.z; f.sz = g.z - this.sin * f.x + this.cos * f.z;
    f.rise = f.clear; f.syaw = g.yaw + f.yaw; f.spitch = f.pitch;
    f.py = g.y + f.ground;
  }

  /** The ankle over its print. */
  private hold(f: Track, g: Ground): void {
    this.hinge(f.pitch);
    const x = f.px - g.x, z = f.pz - g.z;
    f.yaw = wrap(f.pyaw - g.yaw);
    // The ball stays put while the heel comes round with the hips.
    if (Math.abs(f.yaw) > PIVOT) { f.yaw = Math.sign(f.yaw) * PIVOT; f.pyaw = g.yaw + f.yaw; }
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
