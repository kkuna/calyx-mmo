import * as THREE from 'three';
import type { CombatAction, CombatPose, Weapon } from '@calyx/shared/combat-types';
import type { SeekerPose } from '../../Seeker';
import type { FootState } from '../animator';
import { clamp, mix, smooth } from '../geometry';
import {
  ARROW_AT, B, BOW_RISER, BOW_TILT, HIP_X, NOCK_Y, SHIELD_AT, SHIELD_BAR, SPEAR_AT, THIGH, SHIN, bindPosition, bowPoint,
} from '../skeleton';
import { SPEAR_REACH } from '../spear';
import { DRAW, NOCK_SHARE, limbBend, tipX, tipY } from './bow';
import { ARMS, basis, grip, limb, placeOf, pronate, setTurn, solveArm, solveLeg, turnOf } from './limbs';
import type { Arm } from './limbs';
import { C, CHANNELS, CLIPS, HOLD, HURT, sample } from './poses';
import type { Clip } from './poses';

/**
 * Fighting, laid over the gait. Runs after the animator has posed the body: it turns the trunk, resets the legs on the
 * footprints the gait chose, puts both fists where the work is and hangs the weapons from them. Weapons are only ever
 * in a hand or on the pack, and a hand always travels to the one before the other changes.
 *
 * With nothing drawn it returns at once and the body is exactly as the animator left it.
 */

const D = Math.PI / 180, TAU = Math.PI * 2;
const UP = new THREE.Vector3(0, 1, 0), SPIN = new THREE.Vector3(0, 0, 1);
const damp = (rate: number, dt: number): number => 1 - Math.exp(-rate * dt);
const wrap = (a: number): number => a - TAU * Math.round(a / TAU);

/** Seconds to change weapons, to take one up in a hurry, and to put it away. */
const SWAP = 0.5, SNATCH = 0.2, STOW = 0.75;
/** Seconds from a release until the next arrow is on the string, at ease and when already drawing. */
const RELOAD = 0.78, HASTE = 0.36;
/** Share of the reload at which the hand closes on the next arrow. */
const TAKE = 0.44;
/** Body turns with the aim past this, rather than wringing the waist. */
const WAIST = 0.6;

/** Middle of a closed fist, and the inside of hooked fingers, from the right wrist. */
const FIST = [-0.0375, -0.084, -0.004] as const, HOOK = [-0.021, -0.106, -0.006] as const;
/** Finger joints in degrees for a closed fist and for a hook: knuckle, middle joint, then the thumb across and in. */
const CLOSED = [72, 98, 44, -34] as const, HOOKED = [24, 104, 20, -22] as const;

/** Combat stance, as ankles moved from where the gait rests them: out, back, and turned out (degrees). */
const STANCE = {
  spear: [[0.012, -0.12, -6], [0.055, 0.2, -34]],
  bow: [[0.05, -0.1, -22], [0.02, 0.19, -52]],
} as const;

interface Foot { side: -1 | 1; thigh: number; shin: number; foot: number; stand: number; dx: number; dz: number; turn: number; step: number; at: THREE.Vector3; face: THREE.Quaternion; knee: THREE.Vector3 }
const foot = (side: -1 | 1): Foot => ({
  side, thigh: side < 0 ? B.thighL : B.thighR, shin: side < 0 ? B.shinL : B.shinR, foot: side < 0 ? B.footL : B.footR,
  stand: 0, dx: 0, dz: 0, turn: 0, step: 0, at: new THREE.Vector3(), face: new THREE.Quaternion(), knee: new THREE.Vector3(),
});

const V = (): THREE.Vector3 => new THREE.Vector3();
const Q = (): THREE.Quaternion => new THREE.Quaternion();

/** What the gait tells the rig, beyond the pose itself. */
export interface Gait { tuck: number; lag: number; footL: FootState; footR: FootState }

const LOOSED: ReadonlySet<CombatAction> = new Set(['loose', 'fire', 'frost', 'tear', 'volley']);
const CARRIED = [B.bow, B.bowUp, B.bowLow, B.nock, B.arrow, B.spear, B.spearHead, B.spearButt, B.shield, B.leafL, B.leafTipL, B.leafR, B.leafTipR, B.bar] as const;
/** Axes of the stowed weapons' shared frame in the bind pose. */
const FRAME = new THREE.Quaternion().setFromAxisAngle(SPIN, BOW_TILT), UNFRAME = FRAME.clone().invert();
const LONG = new THREE.Vector3(0, 1, 0).applyQuaternion(FRAME);
/** Places on the stowed weapons, measured from the pack's own joint. */
const onPack = (x: number, y: number, z: number): THREE.Vector3 => {
  const p = bowPoint(x, y, z), at = bindPosition(B.pack);
  return new THREE.Vector3(p[0] - at[0], p[1] - at[1], p[2] - at[2]);
};
/** How far up its shaft the spear is taken hold of on the pack. */
const HIGH = 0.36;
/** Where on its lower limb the bow is. */
const LOWER = [0.15, -0.24] as const;
const STOWED = {
  spear: onPack(SPEAR_AT[0], SPEAR_AT[1] + HIGH, SPEAR_AT[2]),
  shield: onPack(...SHIELD_AT),
  strap: onPack(SHIELD_AT[0] - 0.05, SHIELD_AT[1] - 0.2, SHIELD_AT[2] + 0.02),
  bow: onPack(LOWER[0], LOWER[1], 0.01),
  bar: onPack(...SHIELD_BAR).sub(onPack(...SHIELD_AT)),
  arrow: onPack(ARROW_AT[0], ARROW_AT[1] + 0.008, ARROW_AT[2]),
} as const;
/** What a hand does with what it holds: shuts on a shaft, goes through a strap, or hooks the string. */
type Hold = 'shaft' | 'strap' | 'string';

export class CombatRig {
  /** Weapon in the hands or on the way there: what came from, what goes to, and how far between, 0..1. */
  private from: Weapon | '' = '';
  private to: Weapon | '' = '';
  private x = 1;
  /** Current clip and progress through it. */
  private action: CombatAction = 'idle';
  private clip: Clip | undefined;
  private p = 0;
  private pace = 1;
  private hurt = 9;
  private hurtPace = 1;
  /** Arrow: 0 just released, 1 on the string. */
  private load = 1;
  private tension = 0;
  private readonly string = { d: 0, v: 0 };
  private yaw = 0;
  /** Where the body is shown to face: the gait turns with some inertia behind the pose. */
  private facing = 0;
  private pitch = 0;
  private turn = 0;
  private run = 0;
  private still = 1;
  private ground = 1;
  /** Which pose the body is in. A change of it starts a fresh blend. 0 before the first. */
  private state = 0;
  private blow = 0;
  private clipFor: Weapon = 'spear';
  private raised = false;
  private time = 0;
  private dt = 0;
  /** 1 while changing weapons, when wrists and elbows take their time, then soon 0. */
  private ease = 0;

  /** Pose asked for, pose shown, and the difference between them that is still dying away. */
  private readonly goal = new Float64Array(CHANNELS);
  private readonly now = new Float64Array(CHANNELS);
  private readonly rate = new Float64Array(CHANNELS);
  private readonly off = new Float64Array(CHANNELS);
  private readonly offRate = new Float64Array(CHANNELS);
  private readonly flinch = new Float64Array(CHANNELS);
  private settle = 12;

  private readonly feet = [foot(-1), foot(1)] as const;
  /** Where the pack carries each weapon bone, by bone. */
  private readonly home: THREE.Vector3[] = [];
  private readonly stance: SeekerPose;
  private moved = false;

  // Scratch, named for what it holds while a frame is worked out.
  private readonly body = Q();
  private readonly aim = Q();
  private readonly frame = Q();
  private readonly pack = Q();
  private readonly origin = V();
  private readonly gaitR = V();
  private readonly gaitL = V();
  private readonly fistR = V();
  private readonly fistL = V();
  private readonly poleR = V();
  private readonly poleL = V();
  private readonly shaft = V();
  private readonly flight = V();
  private readonly face = V();
  private readonly nock = V();
  private readonly spearTurn = Q();
  private readonly bowTurn = Q();
  private readonly shieldTurn = Q();
  private readonly arrowTurn = Q();
  private readonly handR = Q();
  private readonly handL = Q();
  private readonly limb = limb();
  private readonly a = V();
  private readonly b = V();
  private readonly c = V();
  private readonly d = V();
  private readonly q = Q();
  private readonly r = Q();
  private readonly s = Q();
  private readonly parent = Q();
  private readonly euler = new THREE.Euler(0, 0, 0, 'YXZ');

  constructor(private readonly bones: readonly THREE.Bone[]) {
    for (const bone of CARRIED) this.home[bone] = bones[bone]!.position.clone();
    this.stance = { x: 0, y: 0, z: 0, yaw: 0, speed: 0, verticalSpeed: 0, grounded: true, roll: -1, groundY: 0, visibility: 1 };
  }

  /** 1 while a weapon is fully in hand. */
  get armed(): number { return this.from === '' ? smooth(0, 0.4, this.x) : this.to === '' ? 1 - smooth(0.62, 1, this.x) : 1; }

  /** Everything back on the pack at once, as after a teleport. */
  reset(): void {
    this.from = this.to = '';
    this.x = 1;
    this.action = 'idle';
    this.clip = undefined;
    this.state = 0;
    this.load = 1;
    this.hurt = 9;
    this.turn = this.tension = this.string.d = this.string.v = 0;
    this.off.fill(0); this.offRate.fill(0); this.rate.fill(0);
    for (const f of this.feet) f.stand = f.step = f.dx = f.dz = f.turn = 0;
  }

  /**
   * Call before the animator. Weapons go back to the pack, where the animator expects them, and the body is turned
   * toward a target that lies too far round for the waist.
   */
  before(pose: SeekerPose, dt: number): SeekerPose {
    if (this.moved) {
      for (const bone of CARRIED) this.bones[bone]!.position.copy(this.home[bone]!);
      this.moved = false;
    }
    const combat = pose.combat, { stance } = this;
    const busy = combat !== undefined && pose.roll < 0 && this.armed > 0.3
      && (combat.aiming || this.clip !== undefined || combat.action === 'draw' || combat.action === 'guard');
    const away = busy ? wrap(combat.yaw - pose.yaw) : 0;
    const target = away - clamp(away, -WAIST, WAIST);
    this.turn = wrap(this.turn + wrap(target - this.turn) * damp(busy ? 16 : 9, dt));
    if (!busy && Math.abs(this.turn) < 0.002) this.turn = 0;
    if (this.turn === 0) return pose;
    Object.assign(stance, pose);
    stance.yaw = pose.yaw + this.turn;
    return stance;
  }

  /** Call after the animator, with the pose `before` returned. */
  update(pose: SeekerPose, gait: Gait, dt: number): void {
    this.facing = pose.yaw + gait.lag;
    this.sense(pose, dt);
    if (this.from === '' && this.to === '') { this.state = 0; return; }
    this.time += dt;
    this.dt = dt;
    this.ease = this.x < 1 ? 1 : this.ease < 0.01 ? 0 : this.ease * Math.exp(-12 * dt);
    this.choose(pose, dt);
    this.moved = true;

    const { bones, now } = this, weight = this.armed * this.ground;
    const tuck = gait.tuck;
    this.body.setFromAxisAngle(UP, this.facing);
    this.aim.setFromEuler(this.euler.set(this.pitch, this.facing + this.yaw, 0, 'YXZ'));
    // Where the gait would have the hands, kept for the swing of a run.
    const chest = bones[B.chest]!;
    this.shoulders(this.origin);
    placeOf(this.gaitR, bones[B.handR]!).sub(this.origin);
    placeOf(this.gaitL, bones[B.handL]!).sub(this.origin);

    this.trunk(pose, gait, weight * (1 - tuck), dt);

    const arms = this.armed * (1 - smooth(0.08, 0.7, tuck));
    this.shoulders(this.origin);
    this.frame.copy(this.body).slerp(this.aim, clamp(now[C.aim]!, 0, 1));
    turnOf(this.pack, bones[B.pack]!);
    const roll = smooth(0.02, 0.6, tuck);
    if (this.held === 'spear') this.spear(arms, roll); else this.bow(arms, roll);
    chest.updateMatrixWorld(true);
    this.hang(roll);
    bones[B.pack]!.updateMatrixWorld(true);
  }

  /** The weapon nearer the hands at this moment. */
  private get held(): Weapon {
    const near = this.x < 0.5 ? this.from : this.to;
    return near !== '' ? near : this.from !== '' ? this.from : (this.to as Weapon);
  }
  /** Whether `weapon` is off the pack. */
  private has(weapon: Weapon): boolean { return (this.x < 0.5 ? this.from : this.to) === weapon; }
  /** 0 in the hands, 1 at the pack. */
  private get reach(): number { return this.x < 0.5 ? smooth(0.06, 0.47, this.x) : 1 - smooth(0.54, 0.96, this.x); }

  /* ------------------------------------------------------------- what to do */

  private sense(pose: SeekerPose, dt: number): void {
    const combat = pose.combat;
    const want: Weapon | '' = combat && (combat.equipped || combat.action !== 'idle') ? combat.weapon : '';
    if (this.x >= 1) {
      this.from = this.to;
      if (want !== this.to) { this.to = want; this.x = 0; }
    } else if (want !== this.to && this.x < 0.46) {
      // Changed their mind on the way: turn back, or take the other one instead.
      if (want === this.from) { this.to = this.from; this.from = ''; this.x = 1 - this.x; }
      else this.to = want;
    }
    const urgent = combat !== undefined && combat.action !== 'idle' && combat.action !== 'swap';
    if (this.x < 1) this.x = Math.min(1, this.x + dt / (this.to === '' ? STOW : urgent ? SNATCH : SWAP));
    if (this.x >= 1) this.from = this.to;

    this.run += (smooth(1.9, 4, pose.speed) - this.run) * damp(8, dt);
    this.still += (1 - smooth(0.2, 1.4, pose.speed) - this.still) * damp(pose.speed > 0.3 ? 14 : 8, dt);
    this.ground += ((pose.grounded ? 1 : 0.45) - this.ground) * damp(12, dt);
    if (!combat || want === '') return;
    // The wire runs at 20 Hz. The aim follows it closely without showing the steps.
    const near = damp(26, dt), yaw = wrap(combat.yaw - this.facing);
    if (this.armed < 0.05) { this.yaw = yaw; this.pitch = combat.pitch; }
    this.yaw = wrap(this.yaw + wrap(yaw - this.yaw) * near);
    this.yaw = clamp(this.yaw, -1.5, 1.5);
    this.pitch += (clamp(combat.pitch, -1.2, 1.2) - this.pitch) * near;
  }

  private choose(pose: SeekerPose, dt: number): void {
    const combat: CombatPose | undefined = pose.combat, { goal, now, rate, off, offRate } = this, weapon = this.held;
    const action = combat?.action ?? 'idle', progress = combat?.progress ?? 0;

    /* ---- clips keep their own time, nudged toward the simulation's ---- */
    const seconds = Math.max(0.05, (combat?.durationMs ?? 0) / 1000);
    const clip = CLIPS[action];
    const again = clip !== undefined && clip === this.clip && this.p < 1 && progress < this.p - 0.45, fresh = action !== this.action || again;
    if (action === 'hurt' && fresh) { this.hurt = 0; this.hurtPace = 1 / seconds; }
    this.hurt += dt * this.hurtPace;
    if (fresh) {
      this.action = action;
      if (clip) {
        this.clip = clip;
        this.clipFor = combat!.weapon;
        this.p = progress;
        this.pace = 1 / seconds;
        this.blow++;
        if (LOOSED.has(action)) this.release();
      // A held stance or a hit takes over at once. Coming to rest lets the follow-through finish.
      } else if (action !== 'idle') this.clip = undefined;
    } else if (this.clip) {
      this.p += dt * this.pace;
      if (clip && progress > 0) this.p += clamp(progress - this.p, -0.12, 0.12) * damp(9, dt);
    }

    /* ---- arrow and string ---- */
    const drawing = action === 'draw' && weapon === 'bow';
    if (this.has('bow')) {
      // Changing weapons, the arrow comes out of the quiver, or goes back in the way it came.
      const way = Math.abs(this.x - 0.5) * 2;
      if (this.x >= 1) this.load = Math.min(1, this.load + (this.load < 1 ? dt / (drawing ? HASTE : RELOAD) : 0));
      else if (this.x >= 0.5) this.load = mix(TAKE, 1, way);
      else this.load = this.load >= TAKE ? Math.min(this.load, mix(TAKE, 1, way)) : Math.max(this.load, (TAKE - 0.001) * (1 - way));
    } else this.load = TAKE - 0.001;
    const pull = drawing ? clamp(combat?.draw ?? 0, 0, 1) : 0;
    // Most of the travel comes early; the last of it is the back closing.
    const full = (1 - (1 - pull) ** 1.5) * smooth(0.86, 1, this.load);
    if (drawing) { this.tension += (full - this.tension) * damp(30, dt); this.string.d = this.tension; this.string.v = 0; }
    else {
      // Let down when a draw is broken off; loosed, it snaps home and sings.
      if (this.tension > 0) this.tension = this.load >= 1 ? Math.max(0, this.tension - dt * 4) : 0;
      if (this.tension > 0) this.string.d = this.tension;
      else {
        const h = Math.min(dt, 0.02) / 4;
        for (let i = 0; i < 4; i++) { this.string.v += (-26000 * this.string.d - 46 * this.string.v) * h; this.string.d += this.string.v * h; }
        this.string.d = clamp(this.string.d, -0.03, 1);
      }
    }

    /* ---- pose asked for ---- */
    const aiming = combat?.aiming === true || drawing;
    const guard = weapon === 'spear' && (action === 'guard' || aiming);
    const raised = this.raised = guard || (weapon === 'bow' && aiming);
    const rest = weapon === 'spear' ? (raised ? HOLD.spearGuard : HOLD.spearReady) : raised ? HOLD.bowDrawn : HOLD.bowReady;
    const carry = weapon === 'spear' ? HOLD.spearCarry : HOLD.bowCarry, run = raised ? 0 : this.run;
    for (let i = 0; i < CHANNELS; i++) goal[i] = mix(rest[i]!, carry[i]!, run);
    if (this.clip && (this.p >= this.clip.end || (raised && this.p > 1) || (combat && combat.weapon !== this.clipFor))) this.clip = undefined;
    if (this.clip && weapon === this.clipFor) {
      // The follow-through gives way early to a run.
      const { end } = this.clip, keep = mix(1 - smooth(end * 0.7, end, this.p), 1 - smooth(1, 1.5, this.p), this.run);
      sample(this.flinch, this.clip, this.p);
      for (let i = 0; i < CHANNELS; i++) goal[i] = mix(goal[i]!, this.flinch[i]!, keep);
    }

    /* ---- what was on screen fades into it, speed and all ---- */
    const state = (this.clip ? this.blow * 8 : 0) + (raised ? 4 : 0) + (weapon === 'spear' ? 1 : 2);
    if (state !== this.state) {
      const first = this.state === 0;
      this.state = state;
      this.settle = clip && fresh ? 30 : raised ? 20 : 11;
      for (let i = 0; i < CHANNELS; i++) {
        off[i] = first ? 0 : now[i]! - goal[i]!;
        offRate[i] = first ? 0 : clamp(rate[i]!, -12, 12) * 0.6;
      }
    }
    const w = this.settle, decay = Math.exp(-w * dt);
    if (this.hurt < HURT.end) sample(this.flinch, HURT, this.hurt); else this.flinch.fill(0);
    for (let i = 0; i < CHANNELS; i++) {
      const j = offRate[i]! + off[i]! * w;
      off[i] = (off[i]! + j * dt) * decay;
      offRate[i] = (offRate[i]! - j * w * dt) * decay;
      const value = goal[i]! + off[i]!;
      rate[i] = dt > 0 ? clamp((value - now[i]!) / dt, -400, 400) : 0;
      now[i] = value;
    }
    for (let i = 0; i < CHANNELS; i++) this.flinch[i] = now[i]! + this.flinch[i]!;
  }

  private release(): void {
    this.string.d = Math.max(this.tension, 0.5);
    this.string.v = 0;
    this.tension = 0;
    this.load = 0;
  }

  /* -------------------------------------------------------- trunk and legs */

  private shoulders(out: THREE.Vector3): THREE.Vector3 { return out.set(0, 0.175, -0.005).applyMatrix4(this.bones[B.chest]!.matrixWorld); }

  private trunk(pose: SeekerPose, gait: Gait, weight: number, dt: number): void {
    const { bones, aim, q, r, s, a, b } = this, now = this.flinch, still = this.still * weight;
    const hips = bones[B.hips]!;
    const stance = STANCE[this.held];

    for (const f of this.feet) {
      placeOf(f.at, bones[f.foot]!);
      turnOf(f.face, bones[f.foot]!);
      // The knee keeps the line the gait gave it.
      f.knee.set(0, 0, -1).applyQuaternion(turnOf(q, bones[f.shin]!));
      // Into the stance one foot at a time, rear foot first, and out of it in the stride.
      const other = this.feet[f.side < 0 ? 1 : 0], wants = this.still > 0.6 && pose.grounded && gait.tuck < 0.05 && this.armed > 0.5 ? 1 : 0;
      const waiting = wants === 1 && f.side < 0 && other.stand < 0.75;
      if (!waiting) f.stand = clamp(f.stand + (wants ? dt / 0.24 : -dt / 0.16), 0, 1);
      const k = damp(wants ? 18 : 26, dt), print = stance[f.side < 0 ? 0 : 1], t = smooth(0, 1, f.stand);
      const ahead = f.side < 0 ? now[C.step]! * this.still : 0;
      const lift = 0.05 * Math.sin(Math.PI * f.stand) * (wants ? 1 : 0.4) + Math.min(0.055, Math.abs(ahead - f.step) / Math.max(dt, 1e-3) * 0.02) * weight;
      f.step = ahead;
      f.dx += (print[0] - f.dx) * k; f.dz += (print[1] - f.dz) * k; f.turn += (print[2] - f.turn) * k;
      // Offsets hang from the print itself, so a foot that holds its ground goes on holding it as the body turns.
      this.euler.setFromQuaternion(f.face, 'YXZ');
      const from = this.euler.y - (f.side < 0 ? 19 : -10) * D * this.still, sin = Math.sin(from), cos = Math.cos(from);
      const ox = f.dx * t * weight, oz = (f.dz * t - f.step) * weight;
      f.at.x += cos * ox + sin * oz;
      f.at.z += cos * oz - sin * ox;
      f.at.y += lift * weight;
      const state = f.side < 0 ? gait.footL : gait.footR;
      const px = f.at.x - pose.x, pz = f.at.z - pose.z, sy = Math.sin(pose.yaw), cy = Math.cos(pose.yaw);
      if (weight > 0.01) { state.x = cy * px - sy * pz; state.z = sy * px + cy * pz - 0.04; state.lift += lift * weight; }
      q.setFromAxisAngle(UP, f.turn * D * t * weight);
      f.face.premultiply(q);
      f.knee.applyQuaternion(r.setFromAxisAngle(UP, f.turn * D * t * weight * 0.7));
    }

    /* ---- pelvis ---- */
    const square = this.yaw * clamp(now[C.aim]!, 0, 1);
    a.set(now[C.hx]!, 0, now[C.hz]!).applyAxisAngle(UP, square * 0.6);
    hips.position.x += a.x * still;
    hips.position.z += a.z * still;
    hips.position.y += now[C.hy]! * mix(0.35 * weight, 1 * weight, this.still) + this.pulse() * still;
    q.setFromAxisAngle(UP, (now[C.ht]! * D * mix(0.3, 1, this.still) + square * 0.45) * weight);
    hips.quaternion.premultiply(q);
    r.setFromEuler(this.euler.set(now[C.hp]! * D * still, 0, now[C.hr]! * D * still, 'ZXY'));
    hips.quaternion.multiply(r);

    /* ---- back ---- */
    // Lean in the line of the aim, then turn within that lean, so a side-on archer bends at the waist and not the neck.
    const lead = clamp(now[C.torso]!, 0, 1) * weight;
    turnOf(q, bones[B.chest]!);
    r.setFromAxisAngle(UP, this.facing + square);
    s.setFromEuler(this.euler.set(now[C.sp]! * D + this.pitch * 0.5 * clamp(now[C.aim]!, 0, 1), 0, now[C.sr]! * D, 'ZXY'));
    r.multiply(s).multiply(s.setFromAxisAngle(UP, now[C.st]! * D));
    q.slerp(r, lead);
    // Share that turn between the two joints of the back.
    hips.updateMatrixWorld(true);
    turnOf(s, hips);
    r.copy(s).invert().multiply(q);
    bones[B.spine]!.quaternion.identity().slerp(r, 0.45);
    bones[B.chest]!.quaternion.copy(bones[B.spine]!.quaternion).invert().multiply(r);

    /* ---- head stays on the target ---- */
    const watch = weight * mix(0.55, 1, clamp(now[C.aim]!, 0, 1)) * mix(1, 0.8, this.run);
    s.copy(q).multiply(bones[B.neck]!.quaternion).multiply(bones[B.head]!.quaternion);
    r.copy(aim).slerp(this.body, 1 - clamp(0.4 + now[C.aim]!, 0, 1));
    r.multiply(this.q2.setFromEuler(this.euler.set(now[C.np]! * D, 0, now[C.nr]! * D, 'ZXY')));
    s.slerp(r, watch);
    r.copy(q).invert().multiply(s);
    bones[B.neck]!.quaternion.slerp(this.q2.identity().slerp(r, 0.45), watch);
    bones[B.head]!.quaternion.copy(bones[B.neck]!.quaternion).invert().multiply(r);

    /* ---- legs, back onto their prints ---- */
    let short = 0;
    turnOf(s, hips);
    for (const f of this.feet) {
      b.set(f.side * HIP_X, -0.05, 0).applyQuaternion(s).add(placeOf(a, hips));
      const flat = Math.hypot(f.at.x - b.x, f.at.z - b.z), most = THIGH + SHIN - 0.02;
      short = Math.max(short, b.y - f.at.y - Math.sqrt(Math.max(0.05, most * most - flat * flat)));
    }
    if (weight > 0.01 && short > 0) hips.position.y -= Math.min(0.16, short) * weight;
    hips.updateMatrixWorld(true);
    for (const f of this.feet) {
      placeOf(b, bones[f.thigh]!);
      solveLeg(this.limb, b, f.at, f.knee);
      setTurn(bones[f.thigh]!, s, this.limb.upper, weight);
      setTurn(bones[f.shin]!, this.limb.upper, this.limb.lower, weight);
      setTurn(bones[f.foot]!, this.limb.lower, f.face, weight);
    }
    hips.updateMatrixWorld(true);
  }
  private readonly q2 = Q();

  private pulse(): number { return 0.0035 * Math.sin(this.time * 2.1); }

  /* ------------------------------------------------------------------ arms */

  /** A direction in the aim frame from yaw and pitch in degrees. */
  private heading(out: THREE.Vector3, yaw: number, pitch: number): THREE.Vector3 {
    const cos = Math.cos(pitch * D);
    return out.set(-Math.sin(yaw * D) * cos, Math.sin(pitch * D), -Math.cos(yaw * D) * cos).applyQuaternion(this.frame);
  }

  /** A place on the stowed weapons, as the pack carries them now. */
  private stowed(out: THREE.Vector3, at: THREE.Vector3): THREE.Vector3 { return out.copy(at).applyMatrix4(this.bones[B.pack]!.matrixWorld); }

  /** Fists and elbows as the pose has them, with a share of the gait's own swing at a run. */
  private reachFor(swing: number): void {
    const { flinch: now, origin, frame, fistR, fistL, poleR, poleL, a } = this;
    fistR.set(now[C.rx]!, now[C.ry]!, now[C.rz]!).applyQuaternion(frame);
    fistL.set(now[C.lx]!, now[C.ly]!, now[C.lz]!).applyQuaternion(frame);
    a.copy(this.gaitR).sub(fistR); fistR.addScaledVector(a, swing);
    a.copy(this.gaitL).sub(fistL); fistL.addScaledVector(a, swing * 0.7);
    fistR.add(origin); fistL.add(origin);
    poleR.set(now[C.rpx]!, now[C.rpy]!, now[C.rpz]!).applyQuaternion(frame);
    poleL.set(now[C.lpx]!, now[C.lpy]!, now[C.lpz]!).applyQuaternion(frame);
  }

  /** Bends both hands' paths round the body on their way to the pack and back. */
  private toPack(right: THREE.Vector3, left: THREE.Vector3): void {
    const k = this.reach, arc = 4 * k * (1 - k), { body, a } = this;
    if (k <= 0) return;
    // Right goes up and over the shoulder; left goes round behind the hip.
    this.fistR.lerp(right, k).add(a.set(0.24, 0.17, -0.1).applyQuaternion(body).multiplyScalar(arc));
    this.fistL.lerp(left, k).add(a.set(-0.24, 0.02, 0.04).applyQuaternion(body).multiplyScalar(arc));
    this.poleR.normalize().lerp(a.set(0.75, 0.55, -0.35).applyQuaternion(body), smooth(0.1, 0.8, k));
    // Elbows swing out round the ribs, never in through them.
    this.poleR.add(a.set(0.9, 0, 0).applyQuaternion(body).multiplyScalar(arc));
    this.poleL.normalize().lerp(a.set(-0.95, 0.1, 0.45).applyQuaternion(body), smooth(0, 0.6, k));
  }

  /** Points where each weapon is taken hold of on the pack, blended over as the hands let go of one for the other. */
  private handles(): void {
    const late = this.from === 'bow' ? 0.05 : 0, over = smooth(0.4 + late, 0.5 + late, this.x), first = this.from !== '' ? this.from : this.to, last = this.to !== '' ? this.to : this.from;
    const spearness = mix(first === 'spear' ? 1 : 0, last === 'spear' ? 1 : 0, over);
    this.stowed(this.a, STOWED.spear);
    this.stowed(this.b, STOWED.arrow);
    this.c.copy(this.b).lerp(this.a, spearness);
    this.stowed(this.a, STOWED.strap);
    this.stowed(this.b, STOWED.bow);
    this.d.copy(this.b).lerp(this.a, spearness);
    this.toPack(this.c, this.d);
  }

  private spear(weight: number, roll: number): void {
    const { flinch: now, shaft, face } = this;
    const quiet = this.clip ? smooth(1, 1.5, this.p) : 1;
    this.reachFor(this.run * 0.42 * quiet * (this.raised ? 0 : 1));
    this.heading(shaft, now[C.ryaw]!, now[C.rpitch]!);
    this.heading(face, now[C.lyaw]!, now[C.lpitch]!);
    this.handles();
    const mine = this.has('spear'), k = this.reach;
    // Blade flat to the ground; stowed, the way it was modelled.
    basis(this.spearTurn, shaft, UP).multiply(UNFRAME);
    this.stow(this.spearTurn, k, roll);
    shaft.copy(LONG).applyQuaternion(this.spearTurn);

    this.arm(ARMS.right, this.fistR, this.poleR, weight, FIST, 'shaft', mine ? 1 : smooth(0.4, 1, k));
    this.close(ARMS.right, mine ? 1 : 0, 0, mine ? 0 : k);
    this.arm(ARMS.left, this.fistL, this.poleL, weight, FIST, k > 0.6 ? 'shaft' : 'strap', mine ? 1 : smooth(0.4, 1, k));
    this.close(ARMS.left, mine ? 1 : 0, 0, mine ? 0 : k);
  }

  private bow(weight: number, roll: number): void {
    const { flinch: now, bones, shaft, flight, nock, a, b, origin } = this;
    const mine = this.has('bow'), k = this.reach, raise = clamp(now[C.raise]!, 0, 1);
    const free = this.run * (1 - raise) * smooth(0.9, 1, this.load);
    this.reachFor(0);
    a.copy(this.gaitL).add(origin); this.fistL.lerp(a, this.run * (1 - raise) * 0.4);

    /* ---- the bow: where it points, and how its top leans ---- */
    this.heading(flight, now[C.lyaw]!, now[C.lpitch]!);
    a.copy(UP).applyQuaternion(this.frame);
    a.addScaledVector(flight, -a.dot(flight)).normalize().applyAxisAngle(flight, now[C.lcant]! * D);
    shaft.copy(a);
    b.crossVectors(flight, shaft);
    basis(this.bowTurn, shaft, b).multiply(UNFRAME);
    // At full draw the string meets the corner of the mouth, so the bow is hung from the head.
    const head = bones[B.head]!;
    a.set(0.043, 0.05, -0.072).applyMatrix4(head.matrixWorld);
    a.addScaledVector(flight, DRAW + BOW_RISER + 0.012).addScaledVector(shaft, -NOCK_Y);
    this.fistL.lerp(a, raise);
    this.handles();
    this.stow(this.bowTurn, k, roll);
    shaft.copy(LONG).applyQuaternion(this.bowTurn);

    this.arm(ARMS.left, this.fistL, this.poleL, weight, FIST, 'shaft', mine ? 1 : smooth(0.4, 1, k));
    this.close(ARMS.left, mine ? 1 : 0, 0, mine ? 0 : k);
    bones[B.clavL]!.updateMatrixWorld(true);
    this.hangBow();

    /* ---- the string hand, by way of the quiver ---- */
    const load = this.load;
    placeOf(nock, bones[B.nock]!);
    flight.set(1, 0, 0).applyQuaternion(FRAME).applyQuaternion(this.bowTurn);
    b.copy(LONG).applyQuaternion(this.bowTurn);
    const hand = this.c, thumb = this.b, quiver = this.stowed(this.d, STOWED.arrow);
    hand.copy(nock);
    this.e.copy(LONG).negate().applyQuaternion(this.pack);
    const { e: down, g: way } = this;
    way.copy(flight);
    if (load < 1) {
      // The hand flies back off the string, goes up to the quiver, and brings the arrow round outside the shoulder.
      a.copy(this.recoil).applyQuaternion(this.frame).add(origin);
      if (load < TAKE) hand.copy(this.loosed).applyQuaternion(this.frame).add(origin);
      const back = smooth(0, 0.14, load), up = smooth(0.13, TAKE - 0.02, load), home = smooth(TAKE + 0.02, 1, load), out = Math.sin(Math.PI * home);
      if (load < TAKE) hand.lerp(a, back);
      hand.lerp(quiver, load < TAKE ? up : 1 - home);
      hand.add(a.set(0.17, 0.1, -0.02).applyQuaternion(this.body).multiplyScalar(load < TAKE ? 0.6 * Math.sin(Math.PI * up) : out));
      way.copy(flight).lerp(down, load < TAKE ? up : 1 - smooth(TAKE + 0.06, 0.97, load));
      way.add(a.set(0.5, -0.25, 0).applyQuaternion(this.body).multiplyScalar(load < TAKE ? 0 : out)).normalize();
      thumb.lerp(a.set(-1, 0.1, -0.2).applyQuaternion(this.body), load < TAKE ? up : 1 - home);
    } else {
      this.loosed.copy(nock).sub(origin).applyQuaternion(this.r.copy(this.frame).invert());
      this.recoil.copy(this.loosed).add(a.set(0.06, -0.02, 0.15));
    }
    a.copy(this.poleR).lerp(this.p0.set(0.8, 0.45, -0.1).applyQuaternion(this.body), load < 1 ? Math.sin(Math.PI * clamp(load / (TAKE * 2), 0, 1)) * 0.9 : 0);
    this.p0.copy(a);
    if (!mine && this.x < 0.5) hand.copy(this.fistR);
    const holding = mine ? 1 - free : smooth(0.4, 1, k);
    this.arm(ARMS.right, hand, this.p0, weight * (mine ? 1 - free : 1), HOOK, 'string', holding);
    this.close(ARMS.right, 0, mine ? 1 - free : 0, 0);
    this.way.copy(way);
  }
  private readonly e = V();
  private readonly g = V();
  private readonly p0 = V();
  private readonly a2 = V();
  private readonly way = V();
  /** Where the string hand last let go, and where that throws it, in the aim frame. */
  private readonly loosed = new THREE.Vector3(0.06, 0.2, -0.03);
  private readonly recoil = new THREE.Vector3(0.12, 0.18, 0.12);

  /** Turns a held weapon toward its place on the pack, or across the body for a roll, which passes over its axis. */
  private stow(turn: THREE.Quaternion, reach: number, roll: number): void {
    const { a, b, q } = this;
    if (roll > 0) {
      turnOf(q, this.bones[B.hips]!);
      basis(q, a.set(-1, 0, 0).applyQuaternion(q), b.set(0, 0, 1).applyQuaternion(this.r.copy(q))).multiply(UNFRAME);
      turn.slerp(q, roll);
    }
    if (reach > 0) turn.slerp(this.pack, smooth(0.15, 0.95, reach));
  }

  /**
   * One arm to a point held `inside` the hand. How the hand turns depends on the line of the forearm, so wrist and arm
   * are found together.
   */
  private arm(arm: Arm, target: THREE.Vector3, pole: THREE.Vector3, weight: number, inside: readonly [number, number, number],
    kind: Hold, hold: number): void {
    const { bones, limb: out, parent, q, r, s, wrist, joint } = this, { side } = arm;
    const hand = side > 0 ? this.handR : this.handL;
    const chest = bones[B.chest]!, clav = bones[arm.clav]!;
    /* ---- the shoulder girdle goes with the reach ---- */
    turnOf(parent, chest);
    placeOf(joint, bones[arm.arm]!);
    wrist.copy(target).sub(joint).applyQuaternion(r.copy(parent).invert());
    const ahead = clamp((-wrist.z - 0.2) * 52, -12, 21), above = clamp((wrist.y + 0.12) * 42, -4, 22);
    q.setFromEuler(this.euler.set(0, side * ahead * D, side * above * D, 'ZXY'));
    clav.quaternion.slerp(q, weight);
    s.copy(parent).multiply(clav.quaternion);
    joint.copy(bones[arm.arm]!.position).applyQuaternion(s).add(placeOf(wrist, clav));
    const clavicle = this.clavicle.copy(s);

    /* ---- the elbow swings round the arm, and never flips through it ---- */
    const elbow = side > 0 ? this.elbowR : this.elbowL, line = this.a2.copy(target).sub(joint).normalize();
    wrist.copy(pole).addScaledVector(line, -pole.dot(line)).normalize();
    if (elbow.lengthSq() > 0) {
      elbow.addScaledVector(line, -elbow.dot(line)).normalize();
      const across = this.p1.crossVectors(line, elbow);
      let angle = Math.atan2(across.dot(wrist), elbow.dot(wrist));
      // From nearly opposite it goes by the outside.
      if (Math.abs(angle) > 2 && across.dot(this.p2.set(side * angle, 0, 0).applyQuaternion(this.body)) < 0) angle -= TAU * Math.sign(angle);
      const step = mix(1, damp(18, this.dt), this.ease) * angle, most = mix(44, 24, this.ease) * this.dt;
      wrist.copy(elbow).applyAxisAngle(line, clamp(step, -most, most));
    }
    pole = elbow.copy(wrist);

    /* ---- wrist and forearm agree within a few passes ---- */
    for (let i = 0; i < 4; i++) {
      wrist.set(side * inside[0], inside[1], inside[2]).applyQuaternion(hand).negate().add(target);
      solveArm(out, joint, wrist, pole);
      this.shape(kind, hand, out.along);
    }
    // Letting go of one thing and closing on another takes the wrist a moment. The arm allows for it.
    const was = side > 0 ? this.wasR : this.wasL;
    if (this.ease > 0) {
      hand.copy(was.slerp(hand, mix(1, damp(26, this.dt), this.ease)));
      wrist.set(side * inside[0], inside[1], inside[2]).applyQuaternion(hand).negate().add(target);
      solveArm(out, joint, wrist, pole);
    }
    was.copy(hand);
    pronate(out.lower, hand, 0.7);
    setTurn(bones[arm.arm]!, clavicle, out.upper, weight);
    setTurn(bones[arm.fore]!, out.upper, out.lower, weight);
    // Close the hand on what the arm really reached.
    q.copy(clavicle).multiply(bones[arm.arm]!.quaternion).multiply(bones[arm.fore]!.quaternion);
    if (weight < 0.999) this.shape(kind, hand, wrist.set(0, -1, 0).applyQuaternion(q));
    setTurn(bones[arm.hand]!, q, hand, hold * this.armed);
  }
  private readonly elbowR = V();
  private readonly elbowL = V();
  private readonly p1 = V();
  private readonly p2 = V();
  private readonly wasR = Q();
  private readonly wasL = Q();

  /** Turns a hand to what it holds, given the line of its forearm. */
  private shape(kind: Hold, out: THREE.Quaternion, along: THREE.Vector3): void {
    if (kind === 'shaft') return grip(out, this.shaft, along, UP);
    const { a, a2 } = this;
    if (kind === 'string') { basis(out, a.copy(this.g).negate(), a2.copy(this.b).negate()); return; }
    // The shield is strapped to the forearm, so its face turns the arm: back of the arm outward, -X on the left.
    a.copy(this.face).addScaledVector(along, -this.face.dot(along)).normalize();
    basis(out, this.c.copy(along).negate(), a2.crossVectors(a, along));
  }
  private readonly wrist = V();
  private readonly joint = V();
  private readonly clavicle = Q();

  /** Fingers: shut round a grip, hooked on a string, or opening to take hold. */
  private close(arm: Arm, fist: number, hook: number, open: number): void {
    const { bones, euler } = this, { side } = arm, w = this.armed * D, curl = (side > 0 ? this.curlR : this.curlL).lerp(this.a.set(fist, hook, open), damp(28, this.dt));
    fist = curl.x; hook = curl.y; open = curl.z;
    bones[arm.finger]!.quaternion.setFromEuler(euler.set(0, 0, -side * w * (CLOSED[0] * fist + HOOKED[0] * hook - 12 * open), 'ZXY'));
    bones[arm.tip]!.quaternion.setFromEuler(euler.set(0, 0, -side * w * (CLOSED[1] * fist + HOOKED[1] * hook - 12 * open), 'ZXY'));
    bones[arm.thumb]!.quaternion.setFromEuler(euler.set(w * (CLOSED[3] * fist + HOOKED[3] * hook), 0, -side * w * (CLOSED[2] * fist + HOOKED[2] * hook), 'ZXY'));
  }

  private readonly curlR = V();
  private readonly curlL = V();

  /* --------------------------------------------------------------- weapons */

  /** Stands a bone of the pack at a place in the world. */
  private put(bone: number, at: THREE.Vector3, turn: THREE.Quaternion, stowed: number): void {
    const b = this.bones[bone]!, pack = this.bones[B.pack]!;
    const home = this.home[bone]!;
    b.position.copy(pack.worldToLocal(at));
    b.quaternion.copy(this.parent.copy(this.pack).invert()).multiply(turn);
    if (stowed > 0) { b.position.lerp(home, stowed); b.quaternion.slerp(this.parent.identity(), stowed); }
  }

  /** The point a closed fist holds. */
  private inFist(out: THREE.Vector3, arm: Arm): THREE.Vector3 {
    return out.set(arm.side * FIST[0], FIST[1], FIST[2]).applyMatrix4(this.bones[arm.hand]!.matrixWorld);
  }

  private hangBow(): void {
    if (!this.has('bow')) return;
    const { bones, a, b } = this, k = this.reach;
    // The hand slides along to the grip as the bow comes round.
    const x = mix(BOW_RISER + 0.012, LOWER[0], k), y = mix(0.004, LOWER[1], k);
    b.set(x, y, 0).applyQuaternion(FRAME).applyQuaternion(this.bowTurn);
    this.put(B.bow, this.inFist(a, ARMS.left).sub(b), this.bowTurn, smooth(0.82, 1, k));

    const up = bones[B.bowUp]!, low = bones[B.bowLow]!, d = Math.max(0, this.string.d) * DRAW;
    const sing = Math.min(0, this.string.d) * DRAW;
    // The animator has already folded the limbs if this is a roll.
    const foldUp = 2 * Math.atan2(up.quaternion.z, up.quaternion.w) + limbBend(d, true), foldLow = -2 * Math.atan2(low.quaternion.z, low.quaternion.w) + limbBend(d, false);
    up.quaternion.setFromAxisAngle(SPIN, foldUp);
    low.quaternion.setFromAxisAngle(SPIN, -foldLow);
    const nx = mix(tipX(foldLow), tipX(foldUp), NOCK_SHARE), ny = mix(-tipY(foldLow), tipY(foldUp), NOCK_SHARE), pulled = smooth(0, 0.02, d);
    b.set(mix(nx - sing, -d, pulled), mix(ny, NOCK_Y, pulled), 0).applyQuaternion(FRAME);
    bones[B.nock]!.position.copy(b);
    bones[B.bow]!.updateMatrixWorld(true);
  }

  private hang(roll: number): void {
    const { bones, a, b, q, shaft } = this, k = this.reach;
    // Shut for the pack and for a roll, run out with a snap once clear of the shoulder.
    const open = (this.x < 0.5 ? 1 - smooth(0.02, 0.24, this.x) : smooth(0.7, 0.98, this.x)) * (1 - roll);
    if (this.has('spear')) {
      b.copy(shaft).multiplyScalar(-HIGH * k);
      this.put(B.spear, this.inFist(a, ARMS.right).add(b), this.spearTurn, smooth(0.9, 1, k));
      bones[B.spearHead]!.position.copy(LONG).multiplyScalar(SPEAR_REACH[0] * open);
      bones[B.spearButt]!.position.copy(LONG).multiplyScalar(-SPEAR_REACH[1] * open);

      // Along the forearm, its face square to the arm.
      const fore = bones[B.foreL]!;
      turnOf(q, fore);
      b.set(-1, 0, 0).applyQuaternion(q);
      a.set(0, -1, 0).applyQuaternion(q);
      this.c.crossVectors(a, b);
      // Its straps give enough for it to hang upright across a slanting arm.
      this.d.copy(UP).addScaledVector(b, -b.y);
      this.c.addScaledVector(this.d, 1.6 * (1 - roll));
      basis(this.shieldTurn, this.c, b).multiply(UNFRAME).slerp(this.pack, smooth(0.25, 0.95, k));
      this.d.copy(placeOf(this.d, fore)).addScaledVector(a, 0.262).addScaledVector(b, 0.116);
      this.stowed(this.e, STOWED.shield);
      this.d.lerp(this.e, smooth(0.35, 1, k));
      this.put(B.shield, this.d, this.shieldTurn, smooth(0.85, 1, k));
      for (const leaf of LEAVES) bones[leaf[0]]!.quaternion.setFromAxisAngle(LONG, leaf[1] * D * smooth(leaf[2], leaf[2] + 0.7, open));
      // The bar comes back to the fist.
      const plate = bones[B.shield]!;
      plate.updateMatrixWorld(true);
      bones[B.bar]!.position.copy(STOWED.bar).lerp(plate.worldToLocal(this.inFist(a, ARMS.left)), smooth(0.2, 0.8, open));
      return;
    }
    if (!this.has('bow') || this.load < TAKE) return;
    // On the string and the shelf, or between two fingers on its way there.
    placeOf(a, bones[B.nock]!);
    const set = smooth(0.9, 1, this.load);
    b.set(BOW_RISER + 0.01, NOCK_Y + 0.006, -0.0195).sub(this.c.set(0, NOCK_Y, 0)).applyQuaternion(FRAME).applyQuaternion(this.bowTurn);
    this.c.set(0, NOCK_Y, 0).applyQuaternion(FRAME).applyQuaternion(this.bowTurn).add(placeOf(this.d, bones[B.bow]!)).add(b).sub(a).normalize();
    this.d.set(HOOK[0], HOOK[1], HOOK[2]).applyMatrix4(bones[B.handR]!.matrixWorld);
    a.lerp(this.d, 1 - set);
    this.c.lerp(this.way, 1 - set).normalize();
    this.arrowTurn.setFromUnitVectors(this.e.copy(LONG).negate(), this.c);
    this.put(B.arrow, a, this.arrowTurn, 0);
  }
}

/** Shield leaves: how far each swings from folded, and when. The elbow's side lies flatter, to clear a bulky guard. */
const LEAVES = [
  [B.leafR, 183, 0], [B.leafL, -198, 0.06], [B.leafTipR, -178, 0.24], [B.leafTipL, 164, 0.3],
] as const;
