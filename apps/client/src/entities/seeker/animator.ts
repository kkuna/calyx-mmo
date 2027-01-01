import * as THREE from 'three';
import type { Footfall, SeekerPose } from '../Seeker';
import { clamp, mix, smooth } from './geometry';
import { ANKLE, B, BONE_COUNT, HIP_JOINT_Y, HIP_X, HIP_Y, SHIN, SOFT_BONES, THIGH } from './skeleton';

/**
 * Procedural animator. Every state writes Euler channels (x = pitch, y = twist, z = roll) for all
 * bones; channels are blended, legs are solved with two-bone IK against stride-matched foot paths
 * (so planted feet do not skate), then the roll layer is composed on top and floor-resolved from
 * real mesh extremes.
 *
 * Sign conventions (character faces -Z, right = +X):
 *   +x swings a hanging limb forward / tips an upright one backward; knees flex negative.
 *   +z leans an upright bone toward the left; right arm abducts +z, left arm -z.
 */

const TAU = Math.PI * 2;
const D = Math.PI / 180;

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

/** How far the ankle travels forward when the heel lifts `degrees` about a planted ball of the foot. */
const heelOff = (degrees: number): number => 0.125 * (1 - Math.cos(degrees * D)) + (ANKLE - 0.022) * Math.sin(degrees * D);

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

/** Tight shoulder-roll ball: chin in, shins gathered, bow arm across the knees. */
const TUCK = channels();
set(TUCK, B.spine, -34); set(TUCK, B.chest, -34, 7); set(TUCK, B.neck, -26); set(TUCK, B.head, -30, -8);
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
  /** Stride contact made during the latest update. */
  footfall: Footfall = 0;

  private readonly c = channels();
  private readonly foot = new Float64Array(5); // along, height, pitch, toe, heel-off shift
  private phase = 0;
  private started = false;
  private px = 0;
  private pz = 0;
  private pyaw = 0;
  private py = 0;
  private dirX = 0;
  private dirZ = -1;
  private accel = 0;
  private lastSpeed = 0;
  private turn = 0;
  private bank = 0;
  private move = 0;
  private air = 0;
  private airTime = 0;
  private airSpeed = 0;
  private lastFall = 0;
  private lead = 1;
  private pivot = 0;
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
  private readonly qRoll = new THREE.Quaternion();
  private readonly qInv = new THREE.Quaternion();
  private readonly euler = new THREE.Euler(0, 0, 0, 'ZXY');
  private readonly v = new THREE.Vector3();
  private readonly axis = new THREE.Vector3();

  /**
   * @param supports per-bone extreme points of the rigid mesh in bone space: [bone, x, y, z] × n.
   *   Replaced when worn pieces change the outline a roll rests on.
   */
  constructor(private readonly bones: readonly THREE.Bone[], public supports: Float32Array) {}

  update(pose: SeekerPose, dt: number, root: THREE.Object3D): void {
    this.sense(pose, dt);
    this.time += dt;
    const c = this.c;
    c.fill(0);

    const speed = this.speed;
    const move = this.move;
    const run = smooth(5.2, 7.6, speed);
    const jog = smooth(1.6, 4, speed);
    const t = this.time;

    /* ---- stride ---- */
    const cycle = 0.95 + 0.37 * speed; // metres travelled per full gait cycle
    const stride = Math.min(0.55 + 0.035 * speed, 0.77);
    const duty = clamp(stride / cycle, 0.18, 0.62);
    const before = this.phase;
    const after = before + (Math.max(speed, this.pivot * 1.3) / cycle) * dt;
    this.phase = after % 1;
    this.footfall = this.contact(pose, before, after);
    const ph = this.phase * TAU;
    const swing = Math.cos(ph); // +1: left foot forward

    /* ---- pelvis ---- */
    const forward = -this.dirZ; // 1 forward, -1 backpedal
    const side = this.dirX;
    const bobPhase = Math.cos(2 * (ph - duty * Math.PI));
    const breathe = Math.sin(t * 1.75);
    // At rest the weight stays over the right leg and only drifts.
    const shiftW = (0.85 + 0.35 * Math.sin(t * 0.43)) * (1 - move);
    const drop = mix(0.016 + 0.004 * breathe, mix(0.03, mix(0.05, 0.078, run), jog), move);
    const bob = move * mix(0.012, mix(-0.026, -0.036, run), jog) * bobPhase;
    const compress = clamp(spring(this.crouch, 0, 210, 21, dt), -0.05, 0.34);
    const hipY = HIP_Y - drop + bob - compress - 0.04 * Math.abs(this.bank) * move;
    const lean = move * forward * mix(3, mix(8, 17, run), jog) + clamp(this.accel * 1.05, -13, 13);
    const hipX = 0.024 * shiftW + move * 0.012 * -Math.cos(ph - duty * Math.PI);
    const hipPitch = -(lean * 0.42 + compress * 60);
    const hipTwist = -swing * move * mix(6, 9, run) - 5 * (1 - move);
    const hipRoll = (this.bank * 11 - side * move * 5) + move * 3.2 * Math.cos(ph - duty * Math.PI) + 2.7 * shiftW;

    /* ---- upper body ---- */
    set(c, B.spine, -lean * 0.3 - compress * 38 + 0.7 * breathe * (1 - move), swing * move * 5, -hipRoll * 0.4 + this.bank * 3);
    set(c, B.chest, -lean * 0.28 - compress * 30 + 1.3 * breathe * (1 - move), swing * move * mix(9, 15, run) + 4 * (1 - move), -hipRoll * 0.45 + this.bank * 5);
    // Head stays level and looks into turns; at rest it idly scans the treeline.
    const scan = (Math.sin(t * 0.31) + Math.sin(t * 0.83 + 1.3) * 0.5) * (1 - move);
    const headLevel = lean * 0.72 + compress * 95;
    const look = clamp(this.turn * 5.5, -24, 24);
    set(c, B.neck, headLevel * 0.45, -swing * move * 4 + look * 0.4 + scan * 6, 0);
    set(c, B.head, headLevel * 0.5 + 1.2 * Math.sin(t * 0.57) * (1 - move), -swing * move * 6 + look * 0.6 + scan * 9, this.bank * -5 + scan * 1.5);

    /* ---- arms: counter-swing, elbows whip slightly late ---- */
    const amp = mix(20, mix(31, 54, run), jog);
    const late = Math.cos(ph - 0.45);
    const bend = mix(20, mix(66, 92, run), jog);
    const outward = mix(9, mix(13, 15, run), jog);
    const idleArm = 1 - move;
    // Backswing is held short on both sides: rope and drape hang behind the left arm, the quiver behind the right.
    const armL = -swing * amp * (swing > 0 ? 0.5 : 0.92) + mix(0, 3, jog);
    const armR = swing * amp * (swing < 0 ? 0.66 : 0.95) + mix(0, 1, jog);
    set(c, B.clavL, 0, -swing * move * 5, -1.2 * breathe * idleArm - move * run * 3);
    set(c, B.clavR, 0, -swing * move * 5, 1.2 * breathe * idleArm + move * run * 3);
    set(c, B.armL, mix(REST[0], armL, move), mix(REST[1], -20 - 12 * run, move), mix(REST[2], -outward - 6 * Math.max(0, swing), move) - compress * 60);
    set(c, B.armR, mix(1 - 1.2 * breathe, armR, move), mix(19, 20 + 12 * run, move), mix(9, outward + 7 * Math.max(0, -swing), move) + compress * 60);
    set(c, B.foreL, mix(REST[3], bend - late * bend * 0.24, move) + compress * 90 * move, mix(REST[4], 0, move));
    set(c, B.foreR, mix(24 - 2 * breathe, bend + late * bend * 0.24, move) + compress * 90);
    set(c, B.handL, mix(REST[5], 10, move), 0, mix(REST[6], 4, move));
    set(c, B.handR, mix(6, 10, move), 0, mix(0, -4, move));

    /* ---- legs ---- */
    this.euler.set(hipPitch * D, hipTwist * D, hipRoll * D, 'ZXY');
    this.qHips.setFromEuler(this.euler);
    this.qInv.copy(this.qHips).invert();
    this.leg(-1, this.phase, duty, stride, hipX, hipY, hipPitch, hipTwist, run, jog);
    this.leg(1, (this.phase + 0.5) % 1, duty, stride, hipX, hipY, hipPitch, hipTwist, run, jog);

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

    // The draped arm never swings far enough back to throw the cloth over the bow.
    c[B.armL * 3] = Math.max(c[B.armL * 3]!, mix(REST[0], -15, move) * D);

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
    hips.position.set(hipX, hipY, 0);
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
      this.pyaw = pose.yaw;
      this.speed = pose.speed;
      this.lastSpeed = pose.speed;
      this.slopeX = this.slopeZ = 0;
      this.started = true;
    } else if (dt > 0) {
      if (step > 0.25 * dt) {
        const s = Math.sin(pose.yaw), k = Math.cos(pose.yaw);
        const lx = (k * dx - s * dz) / step, lz = (s * dx + k * dz) / step;
        const a = damp(12, dt);
        this.dirX += (lx - this.dirX) * a;
        this.dirZ += (lz - this.dirZ) * a;
        // Recover the ground gradient from successive footfalls (projection update).
        if (pose.grounded && step > 0.004 && Math.abs(dy) < step * 1.2) {
          const error = dy - this.slopeX * dx - this.slopeZ * dz;
          const g = (damp(14, dt) * error) / (step * step);
          this.slopeX = clamp(this.slopeX + g * dx, -0.8, 0.8);
          this.slopeZ = clamp(this.slopeZ + g * dz, -0.8, 0.8);
        }
      }
      const rate = clamp(wrap(pose.yaw - this.pyaw) / ds, -12, 12);
      this.turn += (rate - this.turn) * damp(10, dt);
      this.speed += (pose.speed - this.speed) * damp(16, dt);
      const accel = clamp((pose.speed - this.lastSpeed) / ds, -40, 40);
      this.accel += (accel * -this.dirZ - this.accel) * damp(9, dt);
      this.lastSpeed = pose.speed;
    }
    this.px = pose.x; this.pz = pose.z; this.py = pose.y; this.pyaw = pose.yaw;
    if (dt <= 0) return;

    this.bank += (clamp(this.turn * this.speed * 0.045, -1, 1) - this.bank) * damp(9, dt);
    const spin = smooth(1.2, 4, Math.abs(this.turn)) * (1 - smooth(0.3, 1.2, this.speed));
    this.pivot += (spin - this.pivot) * damp(12, dt);
    this.move += (smooth(0.15, 1.3, this.speed) - this.move) * damp(14, dt);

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
      this.phase = 0.04;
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
    if (pose.speed <= 0.6 || this.move <= 0.3) return 0;
    if (after >= 1) return -1;
    return before < 0.5 && after >= 0.5 ? 1 : 0;
  }

  private twin(b: number): number {
    if (b >= B.clavL && b <= B.handL) return b + 4;
    if (b >= B.clavR && b <= B.handR) return b - 4;
    if (b >= B.thighL && b <= B.toeL) return b + 4;
    if (b >= B.thighR && b <= B.toeR) return b - 4;
    return b;
  }

  /** Foot path over one gait cycle; `p` = 0 at touchdown. Writes along / height / pitch / toe / heel-off shift. */
  private footPath(p: number, duty: number, stride: number, run: number, jog: number): void {
    const f = this.foot;
    const trail = stride * mix(0.02, 0.085, run); // sprinting pushes further behind the hips
    if (p < duty) {
      const s = p / duty;
      const peel = smooth(0.5, 1, s);
      f[0] = stride * (0.5 - s) - trail;
      f[1] = 0;
      f[2] = mix(mix(15, 5, jog), 0, smooth(0, 0.22, s)) - 38 * peel;
      f[3] = 30 * peel;
      f[4] = heelOff(38 * peel);
      return;
    }
    const q = (p - duty) / (1 - duty);
    const q2 = q * q, q3 = q2 * q;
    const a = -stride / 2 - trail, b = stride / 2 - trail;
    // Leaves and meets the ground moving backwards, like a real foot.
    const m = -stride * Math.min((1 - duty) / duty, 1.25);
    f[0] = (2 * q3 - 3 * q2 + 1) * a + (q3 - 2 * q2 + q) * m + (-2 * q3 + 3 * q2) * b + (q3 - q2) * m;
    const lift = mix(0.055, mix(0.13, 0.25, run), jog);
    f[1] = lift * Math.pow(Math.sin(Math.PI * Math.pow(q, 0.78)), 1.35);
    f[2] = mix(-38, mix(15, 5, jog), smooth(0.1, 0.9, q)) - (16 * jog + 26 * run) * Math.sin(Math.PI * Math.pow(q, 0.7));
    f[3] = 30 * (1 - smooth(0, 0.3, q));
    f[4] = heelOff(38) * (1 - smooth(0, 0.4, q));
  }

  private leg(
    side: 1 | -1, p: number, duty: number, stride: number,
    hipX: number, hipY: number, hipPitch: number, hipTwist: number, run: number, jog: number,
  ): void {
    const c = this.c, f = this.foot, move = this.move;
    this.footPath(p, duty, stride, run, jog);
    // Idle: relaxed contrapposto, one foot slightly ahead and turned out.
    const width = mix(HIP_X + (side > 0 ? 0.008 : 0.034), mix(HIP_X, HIP_X * 0.55, run), move);
    const length = Math.sqrt(this.dirX * this.dirX + this.dirZ * this.dirZ) || 1;
    const dx = this.dirX / length, dz = this.dirZ / length;
    let x = side * width + dx * f[0]! * move;
    let z = mix(side > 0 ? 0.035 : -0.08, dz * f[0]!, move);
    let height = f[1]! * move;
    let pitch = f[2]! * move * Math.abs(dz) * (dz > 0 ? -0.35 : 1);
    const toe = f[3]! * move * Math.max(0, -dz);
    // Carry the ankle over the planted ball as the heel peels, or the toes would scrape backwards.
    z -= f[4]! * move * Math.max(0, -dz);
    if (this.pivot > 0.01) {
      // Turning on the spot: step the feet round instead of spinning them.
      const step = Math.max(0, Math.sin((this.phase + (side > 0 ? 0.5 : 0)) * TAU));
      height += step * 0.075 * this.pivot * (1 - move);
      pitch -= step * 14 * this.pivot * (1 - move);
    }
    // Pitching pivots about the heel or the ball of the foot, never through the turf.
    height += pitch > 0 ? 0.082 * Math.sin(pitch * D) : 0.128 * Math.sin(-pitch * D);
    const state = side > 0 ? this.footR : this.footL;
    // Plant on the estimated slope (root space).
    const s = Math.sin(this.pyaw), k = Math.cos(this.pyaw);
    const gx = this.slopeX * k - this.slopeZ * s, gz = this.slopeX * s + this.slopeZ * k;
    const ground = clamp(gx * x + gz * z, -0.22, 0.22) * (1 - this.air);
    // Leg swings under a banked pelvis.
    x += -this.bank * 0.02 * move;
    state.x = x; state.z = z - 0.04; state.lift = height + this.air * 0.12;

    const v = this.v.set(x - hipX, height + ground + ANKLE - hipY, z).applyQuaternion(this.qInv);
    v.x -= side * HIP_X;
    v.y -= HIP_JOINT_Y - HIP_Y;
    const roll = Math.atan2(v.x, -v.y);
    const down = Math.sqrt(v.x * v.x + v.y * v.y);
    const reach = Math.sqrt(down * down + v.z * v.z);
    // Soft limit: ease into full extension so knees never snap straight.
    const max = THIGH + SHIN - 0.004, knee = 0.05;
    const d = reach < max - knee ? reach : max - knee * Math.exp(-(reach - max + knee) / knee);
    const alpha = Math.atan2(-v.z, down);
    const inner = Math.acos(clamp((THIGH * THIGH + d * d - SHIN * SHIN) / (2 * THIGH * d), -1, 1));
    const bendAngle = Math.PI - Math.acos(clamp((THIGH * THIGH + SHIN * SHIN - d * d) / (2 * THIGH * SHIN), -1, 1));
    const chain = side > 0 ? R_LEG : L_LEG;
    const thigh = chain[0], shin = chain[1], foot = chain[2], toeBone = chain[3];
    c[thigh * 3] = alpha + inner;
    c[thigh * 3 + 2] = roll;
    c[shin * 3] = -bendAngle;
    const incline = Math.atan(clamp(-gz, -0.6, 0.6)) * (1 - smooth(0, 0.1, height)) * (1 - this.air);
    c[foot * 3] = pitch * D + incline - hipPitch * D - (alpha + inner) + bendAngle;
    c[foot * 3 + 1] = -side * mix(side > 0 ? 10 : 19, 4, move) * D - hipTwist * D;
    c[foot * 3 + 2] = -roll * 0.8;
    c[toeBone * 3] = toe * D;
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

const L_LEG = [B.thighL, B.shinL, B.footL, B.toeL] as const;
const R_LEG = [B.thighR, B.shinR, B.footR, B.toeR] as const;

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
