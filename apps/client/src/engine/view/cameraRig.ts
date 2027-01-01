import type { PerspectiveCamera } from 'three';
import { Glide } from './glide';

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

/** A closer framing of the hero. The rig glides to it and back along its usual collision sweeps. */
export interface Lens {
  /** Height above the feet, in metres, at the middle of the frame. */
  height: number;
  /** Metres from the hero to the camera. */
  distance: number;
  /** Vertical field of view in degrees. */
  fov: number;
  /** Where the hero stands across the frame: -1 at the left edge, 1 at the right. */
  x: number;
}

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
  /** Leave out for the gameplay camera. */
  lens?: Lens | null;
  /** Arrive at this pose at once, as on a teleport. */
  cut?: boolean;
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
const halfTan = (degrees: number): number => Math.tan((degrees * Math.PI) / 360);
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
  /** Share of the boom that is clear of geometry. */
  private boom = 1;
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
  /** Departures from the gameplay framing. Zoom is the logarithm of the change in frame size. */
  private readonly rise = new Glide();
  private readonly side = new Glide();
  private readonly reach = new Glide();
  private readonly zoom = new Glide();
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

  /** Whether the gameplay camera can orbit to another angle without geometry pushing it in on the way. */
  canOrbit(pose: ViewPose, yaw: number, pitch: number): boolean {
    const radius = this.radius + 0.1;
    const y = pose.y + PIVOT_HEIGHT;
    const clear = (x: number, z: number, dx: number, dy: number, dz: number, length: number): boolean =>
      this.cast(x, y, z, dx, dy, dz, length, radius) > length - 1e-3;
    const steps = Math.ceil(Math.abs(yaw - pose.yaw) / 0.07) + 1;
    for (let i = 0; i <= steps; i++) {
      const a = pose.yaw + ((yaw - pose.yaw) * i) / steps;
      const b = pose.pitch + ((pitch - pose.pitch) * i) / steps;
      const s = Math.sin(a), c = Math.cos(a), level = Math.cos(b);
      if (!clear(pose.x, pose.z, c, 0, -s, SHOULDER_OFFSET)) return false;
      const x = pose.x + c * SHOULDER_OFFSET, z = pose.z - s * SHOULDER_OFFSET;
      if (!clear(x, z, s * level, -Math.sin(b), c * level, BOOM_LENGTH)) return false;
    }
    return true;
  }

  /** Moves the camera and returns hero visibility from 0 to 1. */
  update(pose: ViewPose, frameDt: number): number {
    const dt = clamp(frameDt, 0, 0.1);
    const jump = Math.hypot(pose.x - this.x, pose.y - this.y, pose.z - this.z);
    const snap = !this.started || pose.cut === true || jump > TELEPORT_DISTANCE;

    this.follow(pose, dt, snap);
    this.animate(pose, dt, snap);
    this.focus(pose.lens ?? null, dt, snap);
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

  private focus(lens: Lens | null, dt: number, snap: boolean): void {
    let rise = 0, side = 0, reach = 0, zoom = 0;
    if (lens) {
      zoom = Math.log(halfTan(lens.fov) / halfTan(BASE_FOV));
      rise = lens.height - PIVOT_HEIGHT;
      // Step aside rather than turn, so the hero is seen square on wherever they stand in the frame.
      const halfWidth = halfTan(this.aspectFov) * Math.exp(zoom) * this.camera.aspect * lens.distance;
      side = -lens.x * halfWidth - SHOULDER_OFFSET;
      reach = lens.distance - BOOM_LENGTH;
    }
    const step = snap ? Infinity : dt;
    this.rise.to(rise, step);
    this.side.to(side, step);
    this.reach.to(reach, step);
    this.zoom.to(zoom, step);
  }

  private place(pose: ViewPose, dt: number, snap: boolean): void {
    const { camera, cast, radius } = this;
    const pitch = clamp(pose.pitch, -MAX_PITCH, MAX_PITCH);
    const sinYaw = Math.sin(pose.yaw);
    const cosYaw = Math.cos(pose.yaw);
    const cosPitch = Math.cos(pitch);

    // Sweep one: from inside the hero out to the shoulder pivot.
    const startY = pose.y + CAST_START_HEIGHT;
    const shoulder = SHOULDER_OFFSET + this.side.value;
    let armX = this.x + cosYaw * shoulder - pose.x;
    const pivotHeight = PIVOT_HEIGHT + this.rise.value + LOOK_UP_LIFT * smoothstep(-0.05, 0.6, pitch);
    let armY = this.y + pivotHeight - this.rollDip + this.landing - startY;
    let armZ = this.z - sinYaw * shoulder - pose.z;
    const armLength = Math.max(1e-4, Math.hypot(armX, armY, armZ));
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
    const length = BOOM_LENGTH + this.reach.value;
    const boomHit = cast(pivotX, pivotY, pivotZ, backX, backY, backZ, length + SKIN, radius);
    const boomLimit = clamp((boomHit - SKIN) / length, 0, 1);
    this.clearTime += dt;
    if (snap || boomLimit < this.boom) {
      this.boom = boomLimit;
      this.clearTime = 0;
    } else if (this.clearTime > 0.12) {
      // The short hold stops the lens pumping when it passes a row of trunks.
      this.boom += (boomLimit - this.boom) * damp(4.5, dt);
    }

    camera.position.set(
      pivotX + backX * length * this.boom,
      pivotY + backY * length * this.boom,
      pivotZ + backZ * length * this.boom,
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
    const wide = this.aspectFov + SPRINT_FOV * this.sprint;
    const zoom = this.zoom.value;
    const fov = zoom === 0 ? wide : (Math.atan(halfTan(wide) * Math.exp(zoom)) * 360) / Math.PI;
    if (Math.abs(fov - this.camera.fov) < 0.002) return;
    this.camera.fov = fov;
    this.camera.updateProjectionMatrix();
  }
}
