import type { PerspectiveCamera } from 'three';

export type SphereCast = (
  x: number,
  y: number,
  z: number,
  dx: number,
  dy: number,
  dz: number,
  maxDistance: number,
  radius: number,
) => number;

export interface ViewPose {
  /** Feet position in metres. */
  x: number;
  y: number;
  z: number;
  /** Camera yaw in radians: zero looks along -Z, positive turns towards -X. */
  yaw: number;
  /** Camera pitch in radians, positive looks up. */
  pitch: number;
  /** Horizontal speed in metres per second. */
  speed: number;
  grounded: boolean;
  /** Dodge-roll progress from 0 to 1, or -1 when not rolling. */
  roll: number;
}

/**
 * Chest-high orbit close behind the shoulder. At the resting pitch of -7 degrees the hero
 * fills about 58% of a 16:9 frame, standing at 41% of its width, with the feet and trail
 * in view below and the halo's crown clear above.
 */
const PIVOT_HEIGHT = 1.27;
const SHOULDER_OFFSET = 0.47;
const BOOM_LENGTH = 3.04;
/** Looking up raises the pivot, which keeps the lens out of the grass. */
const LOOK_UP_LIFT = 0.42;
/** Casts begin inside the hero's capsule, which physics keeps clear of walls. */
const CAST_START_HEIGHT = 1.25;
const SKIN = 0.04;

const BASE_FOV = 53.5;
const SPRINT_FOV = 5.5;
const WIDEST_FOV = 78;
const MIN_HORIZONTAL_TAN = Math.tan((33 * Math.PI) / 180);
const MAX_PITCH = 1.4;
const TELEPORT_DISTANCE = 4;

const damp = (rate: number, dt: number): number => 1 - Math.exp(-rate * dt);
const clamp = (v: number, lo: number, hi: number): number => (v < lo ? lo : v > hi ? hi : v);
const smoothstep = (lo: number, hi: number, v: number): number => {
  const t = clamp((v - lo) / (hi - lo), 0, 1);
  return t * t * (3 - 2 * t);
};

/**
 * Over-the-shoulder spring arm. Rotation follows the input exactly; only position is
 * damped. Every point the lens can occupy is reached by an unbroken chain of sphere
 * sweeps starting inside the hero, so neither the pivot nor the lens can enter geometry.
 */
export class CameraRig {
  private x = 0;
  private y = 0;
  private z = 0;
  private shoulder = 1;
  private boom = BOOM_LENGTH;
  private clearTime = 1;
  private sprint = 0;
  private rollDip = 0;
  private landing = 0;
  private landingVelocity = 0;
  private lastFeetY = 0;
  private fallSpeed = 0;
  private visibility = 1;
  private radius = 0.25;
  private aspectFov = BASE_FOV;
  private started = false;

  constructor(
    private readonly camera: PerspectiveCamera,
    private readonly cast: SphereCast,
  ) {
    camera.rotation.order = 'YXZ';
  }

  /** Call after the camera aspect changes. */
  resize(): void {
    const { camera } = this;
    // Tall windows widen the vertical field so the off-centre hero stays in frame.
    const needed = (2 * Math.atan(MIN_HORIZONTAL_TAN / camera.aspect) * 180) / Math.PI;
    this.aspectFov = clamp(needed, BASE_FOV, WIDEST_FOV - SPRINT_FOV);
    // The swept sphere must contain the near plane at the widest field of view.
    const top = camera.near * Math.tan(((this.aspectFov + SPRINT_FOV) * Math.PI) / 360);
    this.radius = Math.max(0.22, Math.hypot(camera.near, top, top * camera.aspect) + 0.025);
    this.applyFov();
  }

  /** Moves the camera and returns hero visibility from 0 to 1. */
  update(pose: ViewPose, frameDt: number): number {
    const dt = clamp(frameDt, 0, 0.1);
    const jump = Math.hypot(pose.x - this.x, pose.y - this.y, pose.z - this.z);
    const snap = !this.started || jump > TELEPORT_DISTANCE;

    this.follow(pose, dt, snap);
    this.animate(pose, dt, snap);
    this.place(pose, dt, snap);
    this.started = true;
    return this.visibility;
  }

  private follow(pose: ViewPose, dt: number, snap: boolean): void {
    if (snap) {
      this.x = pose.x;
      this.y = pose.y;
      this.z = pose.z;
      return;
    }
    const dx = pose.x - this.x;
    const dy = pose.y - this.y;
    const dz = pose.z - this.z;
    // Following stiffens with distance, so sprints trail gently and rolls never outrun the lens.
    const horizontal = damp(20 + 26 * (dx * dx + dz * dz), dt);
    const vertical = damp(12 + 34 * dy * dy, dt);
    this.x += dx * horizontal;
    this.z += dz * horizontal;
    this.y += dy * vertical;
  }

  private animate(pose: ViewPose, dt: number, snap: boolean): void {
    if (snap || dt === 0) {
      if (snap) {
        this.landing = 0;
        this.landingVelocity = 0;
        this.fallSpeed = 0;
        this.lastFeetY = pose.y;
      }
      return;
    }

    // A dodge briefly exceeds sprint speed; hold the field of view through it.
    if (pose.roll < 0) {
      this.sprint += (smoothstep(5.2, 7.6, pose.speed) - this.sprint) * damp(4.5, dt);
    }
    const dip = pose.roll >= 0 ? Math.sin(clamp(pose.roll, 0, 1) * Math.PI) * 0.13 : 0;
    this.rollDip += (dip - this.rollDip) * damp(16, dt);

    if (pose.grounded) {
      if (this.fallSpeed > 4) this.landingVelocity -= Math.min(this.fallSpeed, 16) * 0.3;
      this.fallSpeed = 0;
    } else {
      this.fallSpeed = Math.max(0, (this.lastFeetY - pose.y) / dt);
    }
    this.lastFeetY = pose.y;
    // Exact critically damped spring: stable at any frame rate.
    const omega = 15;
    const decay = Math.exp(-omega * dt);
    const drive = (this.landingVelocity + omega * this.landing) * dt;
    this.landing = (this.landing + drive) * decay;
    this.landingVelocity = (this.landingVelocity - omega * drive) * decay;
  }

  private place(pose: ViewPose, dt: number, snap: boolean): void {
    const { camera, cast, radius } = this;
    const pitch = clamp(pose.pitch, -MAX_PITCH, MAX_PITCH);
    const sinYaw = Math.sin(pose.yaw);
    const cosYaw = Math.cos(pose.yaw);
    const cosPitch = Math.cos(pitch);

    // Sweep one: from inside the hero out to the shoulder pivot.
    const startY = pose.y + CAST_START_HEIGHT;
    let armX = this.x + cosYaw * SHOULDER_OFFSET - pose.x;
    const pivotHeight = PIVOT_HEIGHT + LOOK_UP_LIFT * smoothstep(-0.05, 0.6, pitch);
    let armY = this.y + pivotHeight - this.rollDip + this.landing - startY;
    let armZ = this.z - sinYaw * SHOULDER_OFFSET - pose.z;
    const armLength = Math.hypot(armX, armY, armZ);
    armX /= armLength;
    armY /= armLength;
    armZ /= armLength;
    const armHit = cast(pose.x, startY, pose.z, armX, armY, armZ, armLength + SKIN, radius);
    const armLimit = clamp((armHit - SKIN) / armLength, 0, 1);
    if (snap || armLimit < this.shoulder) this.shoulder = armLimit;
    else this.shoulder += (armLimit - this.shoulder) * damp(8, dt);
    const reach = armLength * this.shoulder;
    const pivotX = pose.x + armX * reach;
    const pivotY = startY + armY * reach;
    const pivotZ = pose.z + armZ * reach;

    // Sweep two: from the pivot straight back along the view axis.
    const backX = sinYaw * cosPitch;
    const backY = -Math.sin(pitch);
    const backZ = cosYaw * cosPitch;
    const boomHit = cast(pivotX, pivotY, pivotZ, backX, backY, backZ, BOOM_LENGTH + SKIN, radius);
    const boomLimit = clamp(boomHit - SKIN, 0, BOOM_LENGTH);
    this.clearTime += dt;
    if (snap || boomLimit < this.boom) {
      this.boom = boomLimit;
      this.clearTime = 0;
    } else if (this.clearTime > 0.12) {
      // The short hold stops the lens pumping when it passes a row of trunks.
      this.boom += (boomLimit - this.boom) * damp(4.5, dt);
    }

    camera.position.set(
      pivotX + backX * this.boom,
      pivotY + backY * this.boom,
      pivotZ + backZ * this.boom,
    );
    camera.rotation.set(pitch, pose.yaw, 0);
    this.applyFov();
    camera.updateMatrixWorld();

    // Fade by distance to the hero's body axis rather than to their feet.
    const nearestY = clamp(camera.position.y, pose.y + 0.3, pose.y + 1.65);
    const distance = Math.hypot(
      camera.position.x - pose.x,
      camera.position.y - nearestY,
      camera.position.z - pose.z,
    );
    const target = smoothstep(0.55, 1.2, distance);
    this.visibility = snap ? target : this.visibility + (target - this.visibility) * damp(18, dt);
    if (Math.abs(target - this.visibility) < 0.004) this.visibility = target;
  }

  private applyFov(): void {
    const fov = this.aspectFov + SPRINT_FOV * this.sprint;
    if (Math.abs(fov - this.camera.fov) < 0.002) return;
    this.camera.fov = fov;
    this.camera.updateProjectionMatrix();
  }
}
