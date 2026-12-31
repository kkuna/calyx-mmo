import * as THREE from 'three';
import type { V3 } from './geometry';

/** Bone indices. The character faces -Z, so R is +X and L is -X. */
export const B = {
  hips: 0, spine: 1, chest: 2, neck: 3, head: 4,
  clavL: 5, armL: 6, foreL: 7, handL: 8,
  clavR: 9, armR: 10, foreR: 11, handR: 12,
  thighL: 13, shinL: 14, footL: 15, toeL: 16,
  thighR: 17, shinR: 18, footR: 19, toeR: 20,
  pack: 21, bowUp: 22, bowLow: 23,
  braid: 24, braidTip: 25, pouch: 26,
} as const;

export const BONE_COUNT = 27;

export const UPPER_ARM = 0.285;
export const FOREARM = 0.255;
export const THIGH = 0.43;
export const SHIN = 0.42;
export const ANKLE = 0.08;
export const HIP_Y = 0.98;
export const HIP_X = 0.096;
export const HIP_JOINT_Y = ANKLE + SHIN + THIGH;
export const SHOULDER: V3 = [0.2, 1.425, 0];

/** Bow frame: origin on the string, +Y along the bow, +X toward the riser. */
export const BOW_AT: V3 = [0.045, 1.29, 0.262];
export const BOW_TILT = -0.5;
export const BOW_RISER = 0.17;
export const BOW_HINGE = 0.115;

const bowPoint = (x: number, y: number): V3 => {
  const c = Math.cos(BOW_TILT), s = Math.sin(BOW_TILT);
  return [BOW_AT[0] + x * c - y * s, BOW_AT[1] + x * s + y * c, BOW_AT[2]];
};

/** Parent index and bind position (character space). All bind rotations are identity. */
const BONES: ReadonlyArray<readonly [parent: number, at: V3]> = [
  [-1, [0, HIP_Y, 0]],
  [B.hips, [0, 1.07, 0.005]],
  [B.spine, [0, 1.25, 0.005]],
  [B.chest, [0, 1.475, 0.01]],
  [B.neck, [0, 1.565, 0]],
  [B.chest, [-0.05, 1.42, 0]],
  [B.clavL, [-SHOULDER[0], SHOULDER[1], 0]],
  [B.armL, [-SHOULDER[0], SHOULDER[1] - UPPER_ARM, 0]],
  [B.foreL, [-SHOULDER[0], SHOULDER[1] - UPPER_ARM - FOREARM, 0]],
  [B.chest, [0.05, 1.42, 0]],
  [B.clavR, [SHOULDER[0], SHOULDER[1], 0]],
  [B.armR, [SHOULDER[0], SHOULDER[1] - UPPER_ARM, 0]],
  [B.foreR, [SHOULDER[0], SHOULDER[1] - UPPER_ARM - FOREARM, 0]],
  [B.hips, [-HIP_X, HIP_JOINT_Y, 0]],
  [B.thighL, [-HIP_X, ANKLE + SHIN, 0]],
  [B.shinL, [-HIP_X, ANKLE, 0]],
  [B.footL, [-HIP_X, 0.022, -0.125]],
  [B.hips, [HIP_X, HIP_JOINT_Y, 0]],
  [B.thighR, [HIP_X, ANKLE + SHIN, 0]],
  [B.shinR, [HIP_X, ANKLE, 0]],
  [B.footR, [HIP_X, 0.022, -0.125]],
  [B.chest, [0.06, 1.36, 0.14]],
  [B.pack, bowPoint(BOW_RISER, BOW_HINGE)],
  [B.pack, bowPoint(BOW_RISER, -BOW_HINGE)],
  [B.chest, [-0.078, 1.5, -0.105]],
  [B.braid, [-0.1, 1.39, -0.15]],
  [B.hips, [0.17, 1.0, 0.03]],
];

export const bindPosition = (bone: number): V3 => BONES[bone]![1];

export interface Rig {
  bones: THREE.Bone[];
  skeleton: THREE.Skeleton;
}

export function createRig(): Rig {
  const bones = BONES.map(([parent, at], i) => {
    const bone = new THREE.Bone();
    const from: V3 = parent < 0 ? [0, 0, 0] : BONES[parent]![1];
    bone.position.set(at[0] - from[0], at[1] - from[1], at[2] - from[2]);
    // Roll about Z applied last, then pitch about X, twist about Y first.
    bone.rotation.order = 'ZXY';
    bone.name = Object.keys(B)[i]!;
    return bone;
  });
  BONES.forEach(([parent], i) => {
    if (parent >= 0) bones[parent]!.add(bones[i]!);
  });
  const inverses = BONES.map(([, at]) => new THREE.Matrix4().makeTranslation(-at[0], -at[1], -at[2]));
  return { bones, skeleton: new THREE.Skeleton(bones, inverses) };
}
