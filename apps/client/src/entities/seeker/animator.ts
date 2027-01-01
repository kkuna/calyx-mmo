import * as THREE from 'three';
import type { Footfall, SeekerPose } from '../Seeker';
import { clamp, mix, smooth } from './geometry';
import { B, BONE_COUNT, HIP_JOINT_Y, HIP_X, HIP_Y, SHIN, SOFT_BONES, THIGH } from './skeleton';
import { Feet } from './motion/feet';
import type { Foot, Ground } from './motion/feet';
import { G, Gait } from './motion/gait';
import { Momentum } from './motion/momentum';

/**
 * Animator. Walking and running replay measured human motion (see `motion/`), blended by speed; the
 * other states are keyed. Every state writes Euler channels (x = pitch, y = twist, z = roll) for all
 * bones; channels are blended, legs are solved with two-bone IK onto feet that hold their prints in
 * the world, then the roll layer is composed on top and floor-resolved from real mesh extremes.
 *
 * Everything but the roll works in the frame of the visible heading, which follows the pose's facing with
 * some inertia (see `motion/momentum.ts`). The hips carry the difference, so the root keeps the exact facing.
 *
 * Sign conventions (character faces -Z, right = +X):
 *   +x swings a hanging limb forward / tips an upright one backward; knees flex negative.
 *   +z leans an upright bone toward the left; right arm abducts +z, left arm -z.
 */

const TAU = Math.PI * 2;
const D = Math.PI / 180;
const RIGHT = new THREE.Vector3(1, 0, 0);
const UP = new THREE.Vector3(0, 1, 0);
/** Trunk channels a running average flattens, and how much of each to give back. */
const LIVELY = [[G.pelvisTwist, 1.35], [G.pelvisRoll, 1.2], [G.chestPitch, 1.7], [G.chestTwist, 1.9], [G.chestRoll, 2.6]] as const;

/** Braking from faster than this waits: easing a sprint back to a jog sheds speed just as hard. */
const COMMIT = 4.45;
/** Seconds of standstill before a runner counts as stopped: a reversal passes through it. */
const PAUSE = 0.05;

const damp = (rate: number, dt: number): number => 1 - Math.exp(-rate * dt);
const wrap = (a: number): number => a - TAU * Math.round(a / TAU);

/** Critically-ish damped spring state: [value, velocity]. */
function spring(s: Float64Array, target: number, stiffness: number, damping: number, dt: number): number {
  const steps = dt > 0.02 ? 3 : 1;
  const h = dt / steps;
  for (let i = 0; i < steps; i++) {
    s[1] = s[1]! + ((target - s[0]!) * stiffness - s[1]! * damping) * h;
    s[0] = s[0]! + s[1]! * h;
  }
  return s[0]!;
}

type Channels = Float64Array;
const channels = (): Channels => new Float64Array(BONE_COUNT * 3);
function set(c: Channels, bone: number, x: number, y = 0, z = 0): void {
  c[bone * 3] = x * D; c[bone * 3 + 1] = y * D; c[bone * 3 + 2] = z * D;
}

/* ------------------------------------------------------------- key poses */

/** Leading knee high, opposite leg trailing, arms thrown up for lift. */
const RISE = channels();
set(RISE, B.spine, 4); set(RISE, B.chest, 6, -9); set(RISE, B.neck, -3); set(RISE, B.head, -3, 5);
set(RISE, B.thighL, 78, 0, -4); set(RISE, B.shinL, -92); set(RISE, B.footL, -22);
set(RISE, B.thighR, -16, 0, 4); set(RISE, B.shinR, -34); set(RISE, B.footR, -38); set(RISE, B.toeR, 10);
set(RISE, B.armR, 72, 10, 30); set(RISE, B.foreR, 62); set(RISE, B.armL, -34, -8, -38); set(RISE, B.foreL, 58);
set(RISE, B.handR, 8); set(RISE, B.handL, 8);

/** Descent: legs reach for the ground, arms spread for balance. */
const FALL = channels();
set(FALL, B.spine, -6); set(FALL, B.chest, -7, 4); set(FALL, B.neck, -4); set(FALL, B.head, -8);
set(FALL, B.thighL, 40, 0, -5); set(FALL, B.shinL, -52); set(FALL, B.footL, -4);
set(FALL, B.thighR, 12, 0, 5); set(FALL, B.shinR, -34); set(FALL, B.footR, -18);
set(FALL, B.armR, 14, 14, 66); set(FALL, B.foreR, 46); set(FALL, B.armL, 4, -14, -62); set(FALL, B.foreL, 50);
set(FALL, B.handR, -12, 0, 8); set(FALL, B.handL, -12, 0, -8); set(FALL, B.clavR, 0, 0, 8); set(FALL, B.clavL, 0, 0, -8);

/** Tight shoulder-roll ball: shins gathered, bow arm across the knees. The trunk does the curling; the neck stops where the chin meets the scarf. */
const TUCK = channels();
set(TUCK, B.spine, -42); set(TUCK, B.chest, -42, 7); set(TUCK, B.neck, -16); set(TUCK, B.head, -8, -8);
set(TUCK, B.clavL, 0, 16, 6); set(TUCK, B.clavR, 0, -16, -6);
set(TUCK, B.thighL, 124, 0, -7); set(TUCK, B.shinL, -140); set(TUCK, B.footL, -24); set(TUCK, B.toeL, -6);
set(TUCK, B.thighR, 116, 0, 7); set(TUCK, B.shinR, -138); set(TUCK, B.footR, -28); set(TUCK, B.toeR, -6);
set(TUCK, B.armL, 50, -44, -16); set(TUCK, B.foreL, 92); set(TUCK, B.handL, 18);
set(TUCK, B.armR, 46, 48, 15); set(TUCK, B.foreR, 100); set(TUCK, B.handR, 18);
// The recurve folds flat behind the shoulders.
set(TUCK, B.bowUp, 0, 0, 116); set(TUCK, B.bowLow, 0, 0, -122); set(TUCK, B.pack, -10);
// Hair and hanging kit gather in against the body.
set(TUCK, B.tuft, 70); set(TUCK, B.tuftMid, -14); set(TUCK, B.tuftTip, -10); set(TUCK, B.blade, 66); set(TUCK, B.rope, 24); set(TUCK, B.lids, -38);
// Reeds are springy: the crown lies back along the head instead of carrying the body.
set(TUCK, B.reed, 100); set(TUCK, B.reedTip, 50);

/** Left hand resting on the blade's hilt while standing: [arm x, y, z, forearm x, y, hand x, z]. */
const REST = [-26.9, -19.6, -21.4, 98.9, -14.1, -17.1, -10.8] as const;

/** Dive reach at the very start of the dodge. */
const DIVE = channels();
set(DIVE, B.spine, -20); set(DIVE, B.chest, -22, 6); set(DIVE, B.neck, 4); set(DIVE, B.head, 4);
set(DIVE, B.thighL, 72, 0, -4); set(DIVE, B.shinL, -84); set(DIVE, B.thighR, 18, 0, 4); set(DIVE, B.shinR, -44); set(DIVE, B.footR, -34);
set(DIVE, B.armL, 112, -12, -14); set(DIVE, B.foreL, 34); set(DIVE, B.armR, 104, 12, 14); set(DIVE, B.foreR, 40);
set(DIVE, B.bowUp, 0, 0, 80); set(DIVE, B.bowLow, 0, 0, -84);

export interface FootState {
  /** Root-space position of the sole centre and clearance above ground, for contact shading. */
  x: number;
  z: number;
  lift: number;
}

export class SeekerAnimator {
  readonly footL: FootState = { x: -HIP_X, z: 0, lift: 0 };
  readonly footR: FootState = { x: HIP_X, z: 0, lift: 0 };
  /** Smoothed values other layers read. */
  speed = 0;
  tuck = 0;
  slopeX = 0;
  slopeZ = 0;
  time = 0;
  teleported = false;
  /** Visible heading less the pose's facing, radians. Near zero except while the body comes round in a sharp turn. */
  lag = 0;
  /** Stride contact made during the latest update. */
  footfall: Footfall = 0;

  private readonly c = channels();
  private readonly gait = new Gait();
  /** Trunk and arms settle into a new gait over a stride or so; only the feet change with the speed itself. */
  private readonly carriage = new Gait();
  private pace = 0;
  /** Trunk channels for this frame, already weighted against standing. */
  private readonly motion = new Float64Array(G.chestRoll + 1);
  private running = 0;
  /** Hips lowered so that both feet can reach, on slopes and long steps. */
  private drop = 0;
  private readonly feet = new Feet();
  private readonly ground: Ground = { x: 0, y: 0, z: 0, yaw: 0, dirX: 0, dirZ: -1, slopeX: 0, slopeZ: 0 };
  /** Feet need placing afresh: after a teleport, a landing or a roll. */
  private unseated = true;
  private readonly lean = new Float64Array(2);
  private readonly shift = new Float64Array(2);
  private readonly shiftZ = new Float64Array(2);
  private phase = 0;
  /** Stride phase still to be made up by the trunk and arms after the feet changed step. */
  private late = 0;
  private readonly momentum = new Momentum();
  /** Pace the stride is sized for. Holds up through a reversal, where the speed itself passes through zero. */
  private stride = 0;
  private resuming = 0;
  private still = 0;
  /** Direction of travel for the trunk. */
  private forward = 1;
  private side = 0;
  /** 0..1 while braking and turning about: lower hips, wider arms. */
  private brace = 0;
  private readonly sink = new Float64Array(2);
  private readonly tip = new Float64Array(2);
  private readonly leadX = new Float64Array(2);
  private readonly wristL = new Float64Array(2);
  private readonly wristR = new Float64Array(2);
  private readonly lastArm = new Float64Array(2);
  private started = false;
  private px = 0;
  private pz = 0;
  private py = 0;
  private turn = 0;
  private bank = 0;
  private move = 0;
  private air = 0;
  private airTime = 0;
  private airSpeed = 0;
  private lastFall = 0;
  private lead = 1;
  private rollAngle = 0;
  private rolling = false;
  private rollEntry = 0;
  private readonly crouch = new Float64Array(2);
  private readonly packX = new Float64Array(2);
  private readonly packZ = new Float64Array(2);
  private readonly hairX = new Float64Array(2);
  private readonly hairZ = new Float64Array(2);
  private readonly reedX = new Float64Array(2);
  private readonly pouchZ = new Float64Array(2);
  private readonly ropeX = new Float64Array(2);
  private readonly ropeZ = new Float64Array(2);
  private readonly bladeX = new Float64Array(2);
  private blink = 0;
  private nextBlink = 2;
  private gazeX = 0;
  private gazeY = 0;
  private hipY = HIP_Y;
  private hipVelocity = 0;

  private readonly qHips = new THREE.Quaternion();
  private readonly qLag = new THREE.Quaternion();
  private readonly qRoll = new THREE.Quaternion();
  private readonly qInv = new THREE.Quaternion();
  private readonly qLeg = new THREE.Quaternion();
  private readonly qFoot = new THREE.Quaternion();
  private readonly euler = new THREE.Euler(0, 0, 0, 'ZXY');
  private readonly v = new THREE.Vector3();
  private readonly axis = new THREE.Vector3();

  /**
   * @param supports per-bone extreme points of the rigid mesh in bone space: [bone, x, y, z] × n.
   *   Replaced when worn pieces change the outline a roll rests on.
   */
  constructor(private readonly bones: readonly THREE.Bone[], public supports: Float32Array) {}

  /** Takes the next pose as a fresh start, as after a teleport. */
  restart(): void {
    this.started = false;
  }

  update(pose: SeekerPose, dt: number, root: THREE.Object3D): void {
    this.sense(pose, dt);
    this.time += dt;
    const c = this.c;
    c.fill(0);

    const speed = this.speed;
    const move = this.move;
    const run = smooth(5.2, 7.6, this.pace);
    const t = this.time;

    /* ---- stride ---- */
    const gait = this.gait, feet = this.feet, g = this.ground, body = this.momentum;
    this.stride = pose.speed < this.stride && (feet.braking || this.resuming > 0) ? this.stride + (speed - this.stride) * damp(1.5, dt) : this.stride + (speed - this.stride) * damp(40, dt);
    this.resuming = Math.max(0, this.resuming - dt);
    gait.choose(this.stride);
    const r = this.running;
    this.carriage.choose(this.pace, r * r * (3 - 2 * r));
    const jog = this.carriage.running;
    this.place(pose);
    const moving = pose.speed > (feet.walking ? 0.3 : 0.45);
    this.still = moving ? 0 : this.still + dt;
    const walking = moving || (feet.walking && !this.unseated && this.still < PAUSE);
    const shown = this.phase;
    let before = shown;
    if (walking && !this.unseated) {
      const settled = pose.grounded && pose.roll < 0 && this.tuck < 0.01 && this.rollAngle === 0;
      if (!feet.walking) {
        if (body.reversed) { body.turnabout(); this.place(pose); }
        before = feet.start(g, gait);
      } else if (body.reversed ? !feet.reaching : feet.braking && !body.braking && moving && !feet.reaching) {
        const about = body.reversed;
        if (about) { body.turnabout(); this.place(pose); }
        else { this.stride = pose.speed; gait.choose(this.stride); }
        before = feet.drive(g, gait, this.stride);
        if (about) body.through(feet.open);
        this.resuming = about ? 0.3 : 0;
      } else if (settled && !feet.braking && body.braking && pose.speed < COMMIT && pose.speed > 1.2) {
        // Veering off as well: the outside leg should take it, leaving the inside one free to open the turn.
        const veer = (body.ax * Math.cos(body.yaw) - body.az * Math.sin(body.yaw)) * 0.1;
        feet.brake(g, body.stopping(pose.speed), veer > 1 ? -1 : veer < -1 ? 1 : 0);
      }
    }
    if (before !== shown) this.late += shown - before - Math.round(shown - before);
    const after = before + (walking && !feet.braking ? (pose.speed / gait.cycle) * dt : 0);
    this.phase = after % 1;
    if (this.unseated) feet.seat(g, gait, this.phase, walking);
    else if (!walking && feet.walking) feet.stop(g);
    this.unseated = false;
    feet.update(g, gait, this.phase, dt);
    this.footfall = this.contact(pose, before, after);
    this.late = (this.late - Math.round(this.late)) * (1 - damp(9, dt));
    const upper = (this.phase + this.late + 2) % 1;
    const swing = Math.cos(upper * TAU); // +1: left foot forward

    /* ---- pelvis ---- */
    // Judged against where the body will face, so that coming about never passes for running backwards.
    const front = body.yaw + body.ahead, frontS = Math.sin(front), frontC = Math.cos(front), ease = damp(14, dt);
    this.forward += (-(frontS * body.dirX + frontC * body.dirZ) - this.forward) * ease;
    this.side += (frontC * body.dirX - frontS * body.dirZ - this.side) * ease;
    const forward = this.forward; // 1 forward, -1 backpedal
    const side = this.side;
    const breathe = Math.sin(t * 1.75);
    const idle = 1 - move;
    const motion = this.motion;
    const turning = clamp(Math.abs(body.ahead) * 0.7, 0, 1);
    this.brace += (Math.max(feet.braking ? 1 : 0, turning * move) - this.brace) * damp(feet.braking ? 22 : 9, dt);
    const brace = this.brace, measured = move * (1 - this.tuck), calm = 1 - 0.55 * brace;
    for (let channel = 0; channel < motion.length; channel++) motion[channel] = this.carriage.body(channel, upper) * measured;
    // Averaging strides and runners together flattened what each of them did; a run gets its full turn back.
    for (const [channel, gain] of LIVELY) motion[channel] = this.carriage.swung(channel, upper, mix(1, gain, jog) * calm) * measured;
    // At rest the weight stays over the right leg and only drifts.
    const shiftW = (0.85 + 0.35 * Math.sin(t * 0.43)) * idle;
    const compress = clamp(spring(this.crouch, 0, 210, 21, dt), -0.05, 0.34);
    // Effort and hills tip the whole body; the spring lets it arrive late and settle.
    const climb = clamp(-(g.slopeX * g.dirX + g.slopeZ * g.dirZ) * -24, -7, 12) * move;
    const sin = Math.sin(body.yaw), cos = Math.cos(body.yaw), push = -(body.ax * sin + body.az * cos), across = body.ax * cos - body.az * sin;
    const effort = spring(this.lean, clamp(push * 0.95, -17, 21) * (1 - this.tuck) + climb, 190, 20, dt);
    // The whole body tips into the change: hips travel ahead of the feet that drive them, and sink over the bent leg.
    const tipX = spring(this.tip, clamp(across * 0.0026, -0.085, 0.085) * brace, 200, 24, dt);
    const sink = spring(this.sink, brace * (feet.braking ? 0.085 : 0.055) * (1 - this.tuck), 230, 25, dt);
    const lean = -motion[G.chestPitch]! * forward + effort;
    // A body that has just stopped is still over its last prints, and follows the feet in.
    const midX = clamp((feet.left.x + feet.right.x) / 2 + 0.013, -0.12, 0.12) * idle, midZ = clamp((feet.left.z + feet.right.z) / 2 + 0.022, -0.16, 0.16) * idle;
    const hipX = tipX + 0.024 * shiftW + motion[G.x]! + spring(this.shift, midX * 0.6, 120, 20, dt);
    const hipZ = (motion[G.z]! + 0.0012 * climb) * forward - clamp(effort - climb, -20, 20) * 0.0032 * brace + spring(this.shiftZ, midZ * 0.6, 120, 20, dt);
    let hipY = HIP_Y - mix(0.016 + 0.004 * breathe, 0, move) + motion[G.y]! - 0.006 * (1 - jog) * move - compress - sink - 0.03 * Math.min(1, Math.abs(this.bank)) * move;
    const hipPitch = motion[G.pelvisPitch]! - lean * 0.36 - compress * 60;
    const hipTwist = motion[G.pelvisTwist]! * forward - 5 * idle;
    const hipRoll = this.bank * 11 - side * move * 5 + motion[G.pelvisRoll]! + 2.7 * shiftW;

    /* ---- upper body ---- */
    // Measured chest against pelvis, shared out along the back; the shoulder girdle takes the last of the twist.
    const chestTwist = motion[G.chestTwist]! * forward + idle, twist = chestTwist - hipTwist, roll = motion[G.chestRoll]! - motion[G.pelvisRoll]!;
    const girdle = motion[G.chestTwist]! * 0.28 * forward;
    // Eyes, then shoulders, then hips come round.
    const lead = spring(this.leadX, clamp(body.ahead / D, -130, 130) * (1 - this.air) * (1 - this.tuck), 420, 38, dt);
    const shoulders = clamp(lead * 0.24, -24, 24);
    set(c, B.spine, -lean * 0.3 - motion[G.pelvisPitch]! * 0.5 - compress * 38 + 0.7 * breathe * idle, twist * 0.42 - girdle * 0.4 + shoulders * 0.4, roll * 0.5 - (this.bank * 11 - side * move * 5 + 2.7 * shiftW) * 0.4 + this.bank * 3);
    set(c, B.chest, -lean * 0.34 - motion[G.pelvisPitch]! * 0.5 - compress * 30 + 1.3 * breathe * idle, twist * 0.58 - girdle * 0.6 + shoulders * 0.6, roll * 0.5 - (this.bank * 11 - side * move * 5 + 2.7 * shiftW) * 0.45 + this.bank * 5);
    // Head stays level and looks into turns; at rest it idly scans the treeline.
    const scan = (Math.sin(t * 0.31) + Math.sin(t * 0.83 + 1.3) * 0.5) * idle;
    const headLevel = lean * 0.84 + compress * 95;
    const look = clamp(this.turn * 5.5, -24, 24);
    // A little of the shoulders' turn reaches the head, or it looks mounted on a gimbal.
    const face = chestTwist * mix(0.85, 0.72, jog) - girdle, seek = clamp(lead * 0.55, -58, 58) - shoulders;
    set(c, B.neck, headLevel * 0.45, -face * 0.45 + look * 0.4 + seek * 0.45 + scan * 6, -motion[G.chestRoll]! * 0.4);
    set(c, B.head, headLevel * 0.5 + 1.2 * Math.sin(t * 0.57) * idle, -face * 0.55 + look * 0.6 + seek * 0.55 + scan * 9, this.bank * -5 + scan * 1.5 - motion[G.chestRoll]! * 0.4);

    /* ---- arms ---- */
    this.arm(-1, upper, girdle, compress, breathe, run, jog, dt);
    this.arm(1, (upper + 0.5) % 1, girdle, compress, breathe, run, jog, dt);

    /* ---- legs ---- */
    this.euler.set(hipPitch * D, hipTwist * D, hipRoll * D, 'ZXY');
    this.qHips.setFromEuler(this.euler);
    this.qInv.copy(this.qHips).invert();
    const short = Math.max(this.stretch(feet.left, hipX, hipY, hipZ, dt), this.stretch(feet.right, hipX, hipY, hipZ, dt)) * (1 - this.air);
    this.drop += (short - this.drop) * damp(feet.braking ? 40 : 20, dt);
    hipY -= this.drop;
    this.leg(feet.left, hipX, hipY, hipZ, hipTwist);
    this.leg(feet.right, hipX, hipY, hipZ, hipTwist);

    /* ---- airborne ---- */
    if (this.air > 0.001) {
      const fall = smooth(1.6, -3.2, this.airSpeed);
      const pedal = Math.sin(this.airTime * 5) * 5;
      for (let b: number = B.spine; b <= B.toeR; b++) {
        const from = this.lead > 0 ? b : this.twin(b);
        const flip = this.lead > 0 ? 1 : -1;
        for (let a = 0; a < 3; a++) {
          let k = mix(RISE[from * 3 + a]!, FALL[from * 3 + a]!, fall);
          if (a > 0) k *= flip;
          if (a === 0 && (b === B.thighL || b === B.thighR)) k += pedal * D * (b === B.thighL ? 1 : -1);
          c[b * 3 + a] = mix(c[b * 3 + a]!, k, this.air);
        }
      }
    }

    /* ---- springy kit ---- */
    const jolt = clamp((hipY - this.hipY) / Math.max(dt, 1e-3), -4, 4);
    const kick = clamp((jolt - this.hipVelocity) * 7, -26, 26);
    this.hipY = hipY;
    this.hipVelocity = jolt;
    const sway = swing * move;
    c[B.pack * 3] = spring(this.packX, -move * (1.5 + 2 * run) + kick * 0.16, 240, 15, dt) * D;
    c[B.pack * 3 + 2] = spring(this.packZ, sway * -2.4 + this.bank * -9, 200, 15, dt) * D;
    // The tail hangs from a level head while the back leans away beneath it, so it trails with the lean;
    // each joint down its length lags the one above, which is what makes it read as weight.
    const lift = this.air * clamp(this.airSpeed * 4, -34, 20);
    const hairX = Math.min(7, spring(this.hairX, -lean * 0.62 - move * (2 + run * 9) + kick * 0.5 + lift - compress * 60, 105, 8.5, dt));
    const hairZ = clamp(spring(this.hairZ, sway * -7 - this.turn * 6 + scan * -2, 80, 6.5, dt), -46, 46);
    c[B.tuft * 3] = hairX * 0.45 * D;
    c[B.tuft * 3 + 2] = hairZ * 0.45 * D;
    c[B.tuftMid * 3] = Math.min(4, hairX * 0.5 - this.hairX[1]! * 0.02) * D;
    c[B.tuftMid * 3 + 2] = (hairZ * 0.5 - this.hairZ[1]! * 0.025) * D;
    c[B.tuftTip * 3] = Math.min(5, hairX * 0.35 - this.hairX[1]! * 0.045 + 1.2 * Math.sin(t * 1.3)) * D;
    c[B.tuftTip * 3 + 2] = (hairZ * 0.45 - this.hairZ[1]! * 0.05 + 1.5 * Math.sin(t * 0.9 + 1)) * D;
    const reedX = clamp(spring(this.reedX, move * (1 + run * 9) - kick * 0.45 - lift * 0.5, 150, 7.5, dt), -9, 26);
    c[B.reed * 3] = reedX * 0.55 * D;
    c[B.reed * 3 + 2] = hairZ * 0.1 * D;
    c[B.reedTip * 3] = (reedX * 0.7 - this.reedX[1]! * 0.03 + 0.7 * Math.sin(t * 1.9)) * D;
    c[B.reedTip * 3 + 2] = (hairZ * 0.16 + 0.6 * Math.sin(t * 1.4 + 2)) * D;
    c[B.pouch * 3 + 2] = Math.max(-0.03, (spring(this.pouchZ, 3 * move + kick * 0.5 - sway * 3, 180, 9, dt)) * D);
    // Kit hangs plumb: it cancels most of the pelvis pitch, then swings on its own.
    c[B.rope * 3] = clamp(spring(this.ropeX, -hipPitch * 0.55 - move * (3 + run * 8) + sway * 7 + kick * 0.5, 120, 7, dt), -38, 30) * D;
    c[B.rope * 3 + 2] = Math.min(1, spring(this.ropeZ, -move * (1 + run * 4) - hipRoll * 0.6 + kick * 0.25, 130, 8, dt)) * D;
    c[B.blade * 3] = clamp(spring(this.bladeX, -hipPitch * 0.3 - move * run * 8 - sway * 6 + kick * 0.35, 150, 9, dt), -30, 26) * D;
    c[B.blade * 3 + 2] = -move * (1 + 3 * run) * D;

    this.look(c, dt, look, run);

    /* ---- dodge roll layer ---- */
    const tuck = this.tuck;
    const dive = this.rollEntry;
    if (tuck > 0 || dive > 0) {
      for (let i = B.spine * 3; i < BONE_COUNT * 3; i++) {
        c[i] = mix(mix(c[i]!, DIVE[i]!, dive), TUCK[i]!, tuck);
      }
    }
    for (let b = B.spine; b < BONE_COUNT; b++) {
      this.euler.set(c[b * 3]!, c[b * 3 + 1]!, c[b * 3 + 2]!, 'ZXY');
      this.bones[b]!.quaternion.setFromEuler(this.euler);
    }
    const hips = this.bones[B.hips]!;
    const lagS = Math.sin(this.lag), lagC = Math.cos(this.lag);
    hips.position.set(lagC * hipX + lagS * hipZ, hipY, lagC * hipZ - lagS * hipX);
    this.qHips.premultiply(this.qLag.setFromAxisAngle(UP, this.lag));
    for (const foot of [this.footL, this.footR]) { const { x, z } = foot; foot.x = lagC * x + lagS * z; foot.z = lagC * z - lagS * x; }
    if (this.rollAngle !== 0 || tuck > 0) {
      // Over the right shoulder rather than straight over the neck.
      const w = Math.sin(clamp(-this.rollAngle / TAU, 0, 1) * Math.PI);
      this.axis.set(1, 0.16 * w, -0.2 * w).normalize();
      this.qRoll.setFromAxisAngle(this.axis, this.rollAngle);
      hips.quaternion.copy(this.qRoll).multiply(this.qHips);
    } else {
      hips.quaternion.copy(this.qHips);
    }
    root.updateMatrixWorld(true);
    if (this.rollAngle !== 0 || tuck > 0) this.resolveRoll(pose, hips, root, Math.max(tuck, dive * 0.4));
  }

  /** Eyes lead the head: small jumps between points of interest, held still between, with a blink on the big ones. */
  private look(c: Channels, dt: number, turn: number, run: number): void {
    const t = this.time, held = Math.floor(t * 0.72);
    const pick = (salt: number): number => { const v = Math.sin(held * 12.9898 + salt) * 43758.5453; return (v - Math.floor(v)) * 2 - 1; };
    const wander = 1 - 0.65 * this.move;
    const x = clamp(pick(1.7) * 11 * wander + turn * 0.5, -17, 17), y = pick(4.3) * 4 * wander - 1.5;
    if (Math.abs(x - this.gazeX) > 13 && this.nextBlink > 0.4) this.nextBlink = Math.min(this.nextBlink, 0.05);
    this.gazeX += (x - this.gazeX) * damp(32, dt);
    this.gazeY += (y - this.gazeY) * damp(32, dt);
    this.nextBlink -= dt;
    if (this.nextBlink <= 0) {
      this.blink = 1;
      this.nextBlink = 2.6 + 2.4 * Math.abs(pick(9.1));
    }
    this.blink = Math.max(0, this.blink - dt / 0.17);
    // Shut fast, open slower. Effort and wind narrow the eyes; the lid follows the gaze down.
    const shut = this.blink > 0 ? Math.sin(Math.PI * Math.pow(1 - this.blink, 0.62)) : 0;
    c[B.lids * 3] = mix(this.gazeY * 0.7 - run * 7 - 2 * this.move, -37, shut) * D;
    for (const eye of [B.eyeL, B.eyeR]) {
      c[eye * 3] = this.gazeY * D;
      c[eye * 3 + 1] = this.gazeX * D;
    }
  }

  /** Read motion from the pose stream: local travel direction, turn rate, acceleration, slope. */
  private sense(pose: SeekerPose, dt: number): void {
    const ds = Math.max(dt, 1e-4);
    const dx = pose.x - this.px, dz = pose.z - this.pz, dy = pose.y - this.py;
    const step = Math.sqrt(dx * dx + dz * dz);
    this.teleported = !this.started || step > Math.max(2.5, 30 * dt) || Math.abs(dy) > Math.max(3, 60 * dt);
    if (this.teleported) {
      this.unseated = true;
      this.speed = pose.speed;
      this.pace = pose.speed;
      this.running = pose.speed > 2.2 ? 1 : 0;
      this.slopeX = this.slopeZ = 0;
      // Whatever the body was in the middle of stays behind: no landing, bank or roll carries over.
      this.airTime = this.airSpeed = this.lastFall = this.air = 0;
      this.rolling = false;
      this.rollAngle = this.rollEntry = this.tuck = 0;
      this.turn = this.bank = this.late = this.brace = this.resuming = this.still = this.lag = 0;
      this.stride = pose.speed;
      this.momentum.seat(pose.yaw);
      for (const s of [this.sink, this.tip, this.leadX, this.wristL, this.wristR, this.lean]) s.fill(0);
      this.move = smooth(0.15, 1.3, pose.speed);
      this.crouch.fill(0);
      this.started = true;
    } else if (dt > 0) {
      if (step > 0.25 * dt) {
        // Recover the ground gradient from successive footfalls (projection update).
        if (pose.grounded && step > 0.004 && Math.abs(dy) < step * 1.2) {
          const error = dy - this.slopeX * dx - this.slopeZ * dz;
          const g = (damp(14, dt) * error) / (step * step);
          this.slopeX = clamp(this.slopeX + g * dx, -0.8, 0.8);
          this.slopeZ = clamp(this.slopeZ + g * dz, -0.8, 0.8);
        }
      }
      const body = this.momentum;
      body.travel(dx, dz, ds);
      body.turn(pose.yaw, pose.roll >= 0 || this.tuck > 0 ? 45 : pose.grounded ? 24 : 18, dt);
      this.lag = wrap(body.yaw - pose.yaw);
      this.turn += (clamp(body.rate, -12, 12) - this.turn) * damp(10, dt);
      this.speed += (pose.speed - this.speed) * damp(16, dt);
    }
    this.px = pose.x; this.pz = pose.z; this.py = pose.y;
    if (dt <= 0) return;

    const left = -(this.momentum.ax * Math.cos(this.momentum.yaw) - this.momentum.az * Math.sin(this.momentum.yaw));
    this.bank += (clamp(left * 0.045, -1.5, 1.5) * (pose.grounded ? 1 : 0.4) * (1 - this.tuck) - this.bank) * damp(12, dt);
    const going = smooth(0.15, 1.3, this.speed);
    this.pace += (this.speed - this.pace) * damp(8, dt);
    this.running = clamp(this.running + (this.speed > 2.2 ? dt : -dt) / 0.32, 0, 1);
    this.move += (going - this.move) * damp(going > this.move ? 14 : 9, dt);

    /* air / landing */
    if (!pose.grounded) {
      if (this.airTime === 0) this.lead = Math.cos(this.phase * TAU) >= 0 ? 1 : -1;
      this.airTime += dt;
      this.airSpeed += (pose.verticalSpeed - this.airSpeed) * damp(22, dt);
      this.lastFall = Math.min(0, pose.verticalSpeed);
      if (this.airTime < dt * 1.5 && pose.verticalSpeed > 2) this.crouch[1] = -1.2; // spring off the toes
    } else {
      if (this.airTime > 0.09) {
        // Fall speed becomes knee compression; the spring returns it.
        this.crouch[1] = this.crouch[1]! + clamp(-this.lastFall * 0.42, 0.5, 5.2);
        // Meet the ground mid-stride instead of restarting the gait.
        this.phase = this.lead > 0 ? 0.02 : 0.52;
      }
      if (this.airTime > 0) this.unseated = true;
      this.airTime = 0;
      this.airSpeed += (0 - this.airSpeed) * damp(12, dt);
      this.lastFall = 0;
    }
    const airborne = !pose.grounded && (this.airTime > 0.05 || pose.verticalSpeed > 1.5) ? 1 : 0;
    this.air += (airborne - this.air) * damp(airborne ? 13 : 20, dt);
    if (this.air < 0.001) this.air = 0;

    /* roll: follow the supplied progress, but always finish the turn if it is cut short */
    let tuck = 0, dive = 0;
    if (pose.roll >= 0) {
      const r = clamp(pose.roll, 0, 1);
      if (!this.rolling) { this.rolling = true; this.rollAngle = 0; }
      this.rollAngle = -TAU * smooth(0.03, 0.9, r * 0.98 + 0.01);
      tuck = smooth(0.06, 0.26, r) * (1 - smooth(0.7, 0.97, r));
      dive = smooth(0, 0.1, r) * (1 - smooth(0.12, 0.3, r));
      // Once tucked the legs are free: come out of the roll on the left foot.
      if (this.tuck > 0.6) { this.phase = 0.04; this.unseated = true; }
      this.tuck += (tuck - this.tuck) * damp(45, dt);
      this.rollEntry += (dive - this.rollEntry) * damp(45, dt);
    } else {
      if (this.rolling) {
        this.rolling = false;
        this.crouch[0] = Math.max(this.crouch[0]!, 0.1);
        this.crouch[1] = 0.25;
      }
      this.tuck += (0 - this.tuck) * damp(17, dt);
      this.rollEntry += (0 - this.rollEntry) * damp(17, dt);
      if (this.tuck < 0.002) this.tuck = 0;
      if (this.rollEntry < 0.002) this.rollEntry = 0;
      if (this.rollAngle !== 0) {
        this.rollAngle -= 15 * dt;
        if (this.rollAngle <= -TAU || this.rollAngle > -0.02) this.rollAngle = 0;
      }
    }
  }

  /**
   * Foot paths touch down at phase 0 (left) and 0.5 (right). Landings and rolls re-seat the phase in
   * `sense`, before the stride advances, so only real strides cross those marks here.
   */
  private contact(pose: SeekerPose, before: number, after: number): Footfall {
    if (this.teleported || !pose.grounded || pose.roll >= 0 || this.rollAngle !== 0) return 0;
    // Below this the feet barely leave the ground: settling, starting off or turning on the spot.
    // A braking foot stamps down however little speed is left.
    if (this.feet.landed !== 0) return this.feet.landed;
    if (pose.speed <= 0.6 || this.move <= 0.3) return 0;
    if (after >= 1) return -1;
    return before < 0.5 && after >= 0.5 ? 1 : 0;
  }

  /** Where the feet find the body this frame, in the frame of its visible heading. */
  private place(pose: SeekerPose): void {
    const g = this.ground, body = this.momentum, s = Math.sin(body.yaw), k = Math.cos(body.yaw);
    g.x = pose.x; g.y = pose.y; g.z = pose.z; g.yaw = body.yaw;
    g.dirX = k * body.dirX - s * body.dirZ; g.dirZ = s * body.dirX + k * body.dirZ;
    g.slopeX = this.slopeX * k - this.slopeZ * s; g.slopeZ = this.slopeX * s + this.slopeZ * k;
  }

  private twin(b: number): number {
    if (b >= B.clavL && b <= B.handL) return b + 4;
    if (b >= B.clavR && b <= B.handR) return b - 4;
    if (b >= B.thighL && b <= B.toeL) return b + 4;
    if (b >= B.thighR && b <= B.toeR) return b - 4;
    return b;
  }

  /** One arm from the measured swing, in the chest's frame. `p` is the stride phase of the foot on the same side. */
  private arm(side: 1 | -1, p: number, girdle: number, compress: number, breathe: number, run: number, jog: number, dt: number): void {
    const c = this.c, gait = this.carriage, move = this.move, left = side < 0, brace = this.brace * move;
    const clav = left ? B.clavL : B.clavR, arm = clav + 1, fore = clav + 2, hand = clav + 3;
    const calm = 1 - 0.5 * brace, middle = gait.swung(G.armX, p, 0);
    let x = gait.swung(G.armX, p, mix(1.1, mix(1.5, 1.15, run), jog) * calm);
    // The drape over the left shoulder only covers so much swing at a sprint.
    if (left) x = -18 + (x + 18) * (1 - 0.32 * run);
    // Behind the right one hangs the quiver, which the elbow eases off before and passes wide of.
    else if (x < -30) x = -30 - 11 * (1 - Math.exp((x + 30) / 11));
    // The shoulder itself goes with the arm, forward and up in front, drawn back behind.
    const reach = (x - middle) * 0.16 * jog;
    const y = gait.body(G.armY, p), z = gait.body(G.armZ, p), bend = gait.swung(G.fore, p, mix(1.1, 1.3, jog) * calm) - 16 * brace * jog;
    // Armour is thicker than the actor: the elbow rides a little wider, most of all where it passes the ribs.
    const behind = left ? 0 : Math.max(0, -24 - x) * 0.6;
    const out = mix(8, 9 + 3 * run, jog) - Math.min(0, z * 0.6) + 15 * brace + behind + Math.max(0, x) * 0.18 * jog;
    // Hands trail the forearm a touch, as loose wrists do.
    const last = left ? 0 : 1, speed = clamp((x - this.lastArm[last]!) / Math.max(dt, 1e-3), -700, 700);
    this.lastArm[last] = x;
    const flick = spring(left ? this.wristL : this.wristR, -speed * 0.022 * move, 260, 19, dt);
    set(c, clav, 0, girdle + side * reach, side * (1.2 * breathe * (1 - move) + move * run * 2 + Math.max(0, reach) * 0.5));
    set(c, arm, mix(left ? REST[0] : 1 - 1.2 * breathe, x, move), mix(left ? REST[1] : 19, -side * y, move), mix(left ? REST[2] : 9, side * out, move) + side * compress * 60);
    set(c, fore, mix(left ? REST[3] : 24 - 2 * breathe, bend, move) + compress * 90 * (left ? move : 1), mix(left ? REST[4] : 0, 0, move));
    set(c, hand, mix(left ? REST[5] : 6, 8, move) + flick, 0, mix(left ? REST[6] : 0, -4 * side, move));
  }

  /** How much the hips must drop for a loaded foot to stay on its print. A trailing foot rolls further onto its toes first. */
  private stretch(f: Foot, hipX: number, hipY: number, hipZ: number, dt: number): number {
    const v = this.v.set(f.side * HIP_X, HIP_JOINT_Y - HIP_Y, 0).applyQuaternion(this.qHips);
    const x = f.x - hipX - v.x, z = f.z - hipZ - v.z, max = THIGH + SHIN - 0.007;
    const short = clamp(hipY + v.y - f.y - Math.sqrt(Math.max(0.16, max * max - x * x - z * z)), 0, 0.11) * f.load;
    if (f.planted && this.feet.walking && x * this.ground.dirX + z * this.ground.dirZ < 0) f.push = Math.min(24, f.push + short * 9000 * dt);
    return short;
  }

  private leg(f: Foot, hipX: number, hipY: number, hipZ: number, hipTwist: number): void {
    const c = this.c, side = f.side;
    const state = side > 0 ? this.footR : this.footL;
    state.x = f.x; state.z = f.z - 0.04; state.lift = f.clear + this.air * 0.12;

    const v = this.v.set(f.x - hipX, f.y - hipY, f.z - hipZ).applyQuaternion(this.qInv);
    v.x -= side * HIP_X;
    v.y -= HIP_JOINT_Y - HIP_Y;
    const reach = v.length();
    // Soft limit: ease into full extension so knees never snap straight.
    const max = THIGH + SHIN - 0.004, knee = mix(0.05, 0.012, f.straight);
    const d = reach < max - knee ? reach : max - knee * Math.exp(-(reach - max + knee) / knee);
    const bend = Math.PI - Math.acos(clamp((THIGH * THIGH + SHIN * SHIN - d * d) / (2 * THIGH * SHIN), -1, 1));
    // The knee faces where the body travels, not where the pelvis has turned to.
    const turn = -hipTwist * D * 0.8 + f.yaw * 0.35;
    // Ankle from the hip with the thigh hanging: bend first, then twist; then find the pitch and roll that bring it to the foot.
    const fold = SHIN * Math.sin(bend), wy = -THIGH - SHIN * Math.cos(bend), wx = Math.sin(turn) * fold, wz = Math.cos(turn) * fold;
    const arm = Math.sqrt(wy * wy + wz * wz), sin = clamp((v.z * d) / (reach * arm), -1, 1);
    const pitch = Math.PI - Math.asin(sin) - Math.atan2(wz, wy);
    const roll = wrap(Math.atan2(v.y, v.x) - Math.atan2(-arm * Math.sqrt(1 - sin * sin), wx));
    const thigh = side > 0 ? B.thighR : B.thighL;
    c[thigh * 3] = wrap(pitch);
    c[thigh * 3 + 1] = turn;
    c[thigh * 3 + 2] = roll;
    c[thigh * 3 + 3] = -bend;
    // The sole lies along the ground whatever the leg above it is doing.
    const near = (1 - smooth(0, 0.1, f.clear)) * (1 - this.air), g = this.ground;
    const incline = f.incline * (1 - this.air), tilt = Math.atan(clamp(g.slopeX, -0.4, 0.4)) * near;
    this.qFoot.copy(this.qHips).multiply(this.qLeg.setFromEuler(this.euler.set(c[thigh * 3]!, turn, roll, 'ZXY')))
      .multiply(this.qLeg.setFromAxisAngle(RIGHT, -bend)).invert()
      .multiply(this.qLeg.setFromEuler(this.euler.set(incline, 0, tilt, 'ZXY')))
      .multiply(this.qLeg.setFromEuler(this.euler.set(f.pitch * D, f.yaw, 0, 'YXZ')));
    this.euler.setFromQuaternion(this.qFoot, 'ZXY');
    c[thigh * 3 + 6] = this.euler.x; c[thigh * 3 + 7] = this.euler.y; c[thigh * 3 + 8] = this.euler.z;
    c[thigh * 3 + 9] = f.toe * D;
  }

  /** Keep the ball centred over the capsule and rest its true lowest point on the turf. */
  private resolveRoll(pose: SeekerPose, hips: THREE.Object3D, root: THREE.Object3D, weight: number): void {
    const s = this.supports;
    let low = Infinity, cx = 0, cz = 0;
    const n = s.length / 4;
    for (let i = 0; i < n; i++) {
      const o = i * 4;
      const m = this.bones[s[o]!]!.matrixWorld.elements;
      const x = s[o + 1]!, y = s[o + 2]!, z = s[o + 3]!;
      const wx = m[0]! * x + m[4]! * y + m[8]! * z + m[12]! - pose.x;
      const wy = m[1]! * x + m[5]! * y + m[9]! * z + m[13]! - pose.y;
      const wz = m[2]! * x + m[6]! * y + m[10]! * z + m[14]! - pose.z;
      low = Math.min(low, wy - this.slopeX * wx - this.slopeZ * wz);
      cx += wx; cz += wz;
    }
    cx /= n; cz /= n;
    const w = clamp(weight, 0, 1);
    const sin = Math.sin(pose.yaw), cos = Math.cos(pose.yaw);
    hips.position.x -= (cos * cx - sin * cz) * w;
    hips.position.z -= (sin * cx + cos * cz) * w;
    // Re-centring slides along the slope, which changes the clearance too.
    low += (this.slopeX * cx + this.slopeZ * cz) * w;
    // Lift out of the ground unconditionally; settle down onto it as the tuck takes over.
    hips.position.y += low < 0.004 ? 0.004 - low : (0.004 - low) * w;
    root.updateMatrixWorld(true);
  }
}

/** Extreme points per dominant bone: a compact convex proxy that is exact for rigid armour. */
export function collectSupports(geometry: THREE.BufferGeometry, bind: (bone: number) => readonly number[]): Float32Array {
  const position = geometry.getAttribute('position'), index = geometry.getAttribute('skinIndex'), weight = geometry.getAttribute('skinWeight');
  const DIRS = 32;
  const dirs = new Float64Array(DIRS * 3);
  for (let i = 0; i < DIRS; i++) {
    const y = 1 - (2 * (i + 0.5)) / DIRS, r = Math.sqrt(1 - y * y);
    dirs[i * 3] = Math.cos(i * 2.399963) * r; dirs[i * 3 + 1] = y; dirs[i * 3 + 2] = Math.sin(i * 2.399963) * r;
  }
  // Best score and bone-space point per [bone][direction]; bones keep their order of appearance.
  const score = new Float64Array(BONE_COUNT * DIRS).fill(-Infinity);
  const at = new Float64Array(BONE_COUNT * DIRS * 3);
  const order = new Set<number>();
  for (let i = 0; i < position.count; i++) {
    let bone = 0, w = -1;
    for (let k = 0; k < 4; k++) {
      const wk = weight.getComponent(i, k);
      if (wk > w) { w = wk; bone = index.getComponent(i, k); }
    }
    const b = bind(bone);
    const x = position.getX(i) - b[0]!, y = position.getY(i) - b[1]!, z = position.getZ(i) - b[2]!;
    if (SOFT_BONES.has(bone)) continue;
    order.add(bone);
    for (let k = 0; k < DIRS; k++) {
      const s = x * dirs[k * 3]! + y * dirs[k * 3 + 1]! + z * dirs[k * 3 + 2]!;
      const o = bone * DIRS + k;
      if (s <= score[o]!) continue;
      score[o] = s;
      at[o * 3] = x; at[o * 3 + 1] = y; at[o * 3 + 2] = z;
    }
  }
  const seen = new Set<string>();
  const out: number[] = [];
  for (const bone of order) {
    for (let k = 0; k < DIRS; k++) {
      const o = (bone * DIRS + k) * 3;
      const x = at[o]!, y = at[o + 1]!, z = at[o + 2]!;
      const id = `${bone}:${x.toFixed(4)},${y.toFixed(4)},${z.toFixed(4)}`;
      if (seen.has(id)) continue;
      seen.add(id);
      out.push(bone, x, y, z);
    }
  }
  return Float32Array.from(out);
}
