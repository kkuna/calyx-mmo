import * as THREE from 'three';
import { clamp } from '../geometry';
import { B, FOREARM, SHIN, THIGH, UPPER_ARM } from '../skeleton';

/**
 * Two-bone limbs and gripping hands, solved in world space on the posed skeleton. Nothing here allocates once built.
 *
 * Every limb bone hangs along its own -Y. An elbow bends toward local -Z and a knee toward +Z. A hand's fingers run along
 * -Y and its thumb side is -Z, so one basis serves both hands: the palms are mirrored in the mesh.
 */

const D = Math.PI / 180;
const X = new THREE.Vector3(), Y = new THREE.Vector3(), Z = new THREE.Vector3();
const u = new THREE.Vector3(), v = new THREE.Vector3(), w = new THREE.Vector3();
const matrix = new THREE.Matrix4();
const q0 = new THREE.Quaternion(), q1 = new THREE.Quaternion();

/** World rotation of a bone without its scale, which is always 1 here. */
export const turnOf = (out: THREE.Quaternion, bone: THREE.Object3D): THREE.Quaternion => out.setFromRotationMatrix(bone.matrixWorld);
export const placeOf = (out: THREE.Vector3, bone: THREE.Object3D): THREE.Vector3 => out.setFromMatrixPosition(bone.matrixWorld);

/** Rotation whose Y axis is `y` and whose Z axis is as near `z` as that allows. */
export function basis(out: THREE.Quaternion, y: THREE.Vector3, z: THREE.Vector3): THREE.Quaternion {
  Y.copy(y).normalize();
  X.crossVectors(Y, z);
  if (X.lengthSq() < 1e-8) X.set(1, 0, 0).addScaledVector(Y, -Y.x);
  X.normalize();
  Z.crossVectors(X, Y);
  return out.setFromRotationMatrix(matrix.makeBasis(X, Y, Z));
}

/** Result of the latest solve, in world space. */
export interface Limb {
  upper: THREE.Quaternion;
  lower: THREE.Quaternion;
  /** Unit direction of the lower bone, and where it ends. */
  along: THREE.Vector3;
  end: THREE.Vector3;
}
export const limb = (): Limb => ({ upper: new THREE.Quaternion(), lower: new THREE.Quaternion(), along: new THREE.Vector3(), end: new THREE.Vector3() });

/** `bend` is +1 for an elbow, whose joint points away from the way it folds, and -1 for a knee. `pole` is a direction. */
function solve(out: Limb, root: THREE.Vector3, target: THREE.Vector3, pole: THREE.Vector3, a: number, b: number, slack: number, bend: 1 | -1): void {
  u.subVectors(target, root);
  const reach = u.length() || 1e-6;
  u.divideScalar(reach);
  // Ease into full extension, so joints never snap straight.
  const max = a + b - 0.004, soft = max - slack;
  const d = clamp(reach < soft ? reach : max - slack * Math.exp(-(reach - soft) / slack), Math.abs(a - b) + 0.03, max);
  v.copy(pole).addScaledVector(u, -pole.dot(u));
  if (v.lengthSq() < 1e-6) v.set(0, -1, 0).addScaledVector(u, u.y);
  v.normalize();
  const cos = clamp((a * a + d * d - b * b) / (2 * a * d), -1, 1), sin = Math.sqrt(1 - cos * cos);
  // Upper bone, then the lower from the joint to the end.
  w.copy(u).multiplyScalar(cos).addScaledVector(v, sin);
  out.end.copy(root).addScaledVector(u, d);
  out.along.copy(out.end).addScaledVector(root, -1).addScaledVector(w, -a).normalize();
  v.addScaledVector(w, -v.dot(w)).normalize().multiplyScalar(bend);
  w.negate();
  basis(out.upper, w, v);
  // The hinge shares its axis, so the lower bone only ever bends.
  X.set(1, 0, 0).applyQuaternion(out.upper);
  Y.copy(out.along).negate();
  Z.crossVectors(X, Y).normalize();
  X.crossVectors(Y, Z);
  out.lower.setFromRotationMatrix(matrix.makeBasis(X, Y, Z));
}

export const solveArm = (out: Limb, shoulder: THREE.Vector3, wrist: THREE.Vector3, pole: THREE.Vector3): void =>
  solve(out, shoulder, wrist, pole, UPPER_ARM, FOREARM, 0.03, 1);
export const solveLeg = (out: Limb, hip: THREE.Vector3, ankle: THREE.Vector3, pole: THREE.Vector3): void =>
  solve(out, hip, ankle, pole, THIGH, SHIN, 0.018, -1);

/** Least and greatest angle between the fingers and a shaft held in the fist. */
const GRIP = [34 * D, 84 * D] as const;

/**
 * Turns a fist round a shaft. The shaft may lie at any natural slant across the palm, and the wrist only makes up what
 * is left. `shaft` points out of the thumb side; `up` decides where the thumb lies when the shaft runs along the arm.
 */
export function grip(out: THREE.Quaternion, shaft: THREE.Vector3, along: THREE.Vector3, up: THREE.Vector3): void {
  // Thumb side of the forearm: the part of the shaft across it.
  const cos = clamp(shaft.dot(along), -1, 1);
  u.copy(shaft).addScaledVector(along, -cos);
  v.copy(up).addScaledVector(along, -up.dot(along));
  u.addScaledVector(v, 0.35 * Math.max(0, 1 - u.length() / 0.5)).normalize();
  const slant = clamp(Math.acos(cos), GRIP[0], GRIP[1]);
  // Fingers in the plane of shaft and thumb, at that slant from the shaft.
  w.copy(u).addScaledVector(shaft, -u.dot(shaft));
  if (w.lengthSq() < 1e-6) w.copy(along).addScaledVector(shaft, -cos).negate();
  w.normalize();
  v.copy(shaft).multiplyScalar(Math.cos(slant)).addScaledVector(w, -Math.sin(slant)).normalize();
  // u: thumb, v: fingers.
  u.copy(shaft).addScaledVector(v, -shaft.dot(v)).normalize();
  basis(out, v.negate(), u.negate());
}

/** Writes a world rotation into a bone whose parent stands at `parent`. */
export function setTurn(bone: THREE.Object3D, parent: THREE.Quaternion, world: THREE.Quaternion, weight = 1): void {
  q0.copy(parent).invert().multiply(world);
  if (weight >= 1) bone.quaternion.copy(q0);
  else bone.quaternion.slerp(q0, weight);
}

/** Part of `q` that turns about its own Y axis. */
export function twist(out: THREE.Quaternion, q: THREE.Quaternion): THREE.Quaternion {
  const l = Math.hypot(q.y, q.w);
  return l < 1e-6 ? out.identity() : out.set(0, q.y / l, 0, q.w / l);
}

/** Pronation: the forearm takes its share of what the hand turns about it. Returns nothing; the hand keeps its world turn. */
export function pronate(fore: THREE.Quaternion, hand: THREE.Quaternion, share: number): void {
  q0.copy(fore).invert().multiply(hand);
  if (q0.w < 0) q0.set(-q0.x, -q0.y, -q0.z, -q0.w);
  twist(q1, q0);
  const angle = clamp(2 * Math.atan2(q1.y, q1.w), -Math.PI, Math.PI) * share;
  q1.set(0, Math.sin(angle / 2), 0, Math.cos(angle / 2));
  fore.multiply(q1);
}

/** Right-hand bones and their left twins. */
export const ARMS = {
  right: { side: 1, clav: B.clavR, arm: B.armR, fore: B.foreR, hand: B.handR, finger: B.fingerR, tip: B.fingertipR, thumb: B.thumbR },
  left: { side: -1, clav: B.clavL, arm: B.armL, fore: B.foreL, hand: B.handL, finger: B.fingerL, tip: B.fingertipL, thumb: B.thumbL },
} as const;
export type Arm = (typeof ARMS)[keyof typeof ARMS];
