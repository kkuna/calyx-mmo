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
  /** Tied hair: root at the knot, then down the tail. */
  tuft: 24, tuftMid: 25, tuftTip: 26,
  /** Kit hanging from the belt. */
  pouch: 27, rope: 28, blade: 29,
  /** Gaze, and the one hinge both upper lids share. */
  eyeL: 30, eyeR: 31, lids: 32,
  /** Reed crown: gives at the root, then toward the tips. */
  reed: 33, reedTip: 34,
  /** Carried weapons ride the pack until a hand takes them. The nock is the middle of the bowstring. */
  bow: 35, nock: 36, arrow: 37,
  spear: 38, spearHead: 39, spearButt: 40,
  /** Shield: the middle plate, then two folding leaves a side. */
  shield: 41, leafL: 42, leafTipL: 43, leafR: 44, leafTipR: 45,
  /** The four fingers close together: at the knuckles, then at the middle joint. */
  fingerL: 46, fingertipL: 47, thumbL: 48,
  fingerR: 49, fingertipR: 50, thumbR: 51,
  /** The shield's hand bar, which runs back on its posts to wherever the fist is. */
  bar: 52,
} as const;

export const BONE_COUNT = 53;

/** The tied knot contacts the ground with the head. The loose tail and hanging kit give way. */
export const SOFT_BONES: ReadonlySet<number> = new Set([B.tuftMid, B.tuftTip, B.rope, B.blade, B.reed, B.reedTip,
  B.nock, B.arrow, B.spear, B.spearHead, B.spearButt, B.shield, B.leafL, B.leafTipL, B.leafR, B.leafTipR, B.bar,
]);

export const UPPER_ARM = 0.285;
export const FOREARM = 0.255;
export const THIGH = 0.43;
export const SHIN = 0.42;
export const ANKLE = 0.08;
export const HIP_Y = 0.98;
export const HIP_X = 0.096;
export const HIP_JOINT_Y = ANKLE + SHIN + THIGH;
export const SHOULDER: V3 = [0.2, 1.425, 0];

/** Centre of the right eyeball. Shared with `art/seeker/build.py`, which shapes the lids around it. */
export const EYE: V3 = [0.0321, 1.6737, -0.0612];
export const EYE_RADIUS = 0.0135;

/** Bow frame: origin on the string, +Y along the bow, +X toward the riser. */
export const BOW_AT: V3 = [0.04, 1.3, 0.24];
export const BOW_TILT = -0.57;
export const BOW_RISER = 0.17;
export const BOW_HINGE = 0.115;

/** Where the string is nocked, above the hand. */
export const NOCK_Y = 0.05;
/** A point of the bow's frame in character space. */
export const bowPoint = (x: number, y: number, z = 0): V3 => {
  const c = Math.cos(BOW_TILT), s = Math.sin(BOW_TILT);
  return [BOW_AT[0] + x * c - y * s, BOW_AT[1] + x * s + y * c, BOW_AT[2] + z];
};

/* The other weapons are stowed along the bow's own axis, so in the bow's frame each needs only a position. */
/** The next arrow stands in the quiver, nock up. */
export const ARROW_AT: V3 = [0.074, 0.47, -0.05];
export const ARROW_LENGTH = 0.74;
/** Middle of the spear's grip, telescoped shut beside the quiver. */
export const SPEAR_AT: V3 = [-0.016, -0.06, -0.076];
/** Middle plate of the shield, folded flat on the quiver. */
export const SHIELD_AT: V3 = [0.079, -0.03, 0.022];
/** Middle of its hand bar, behind the plate. */
export const SHIELD_BAR: V3 = [SHIELD_AT[0] - 0.05, SHIELD_AT[1], SHIELD_AT[2] - 0.037];
/** Half width of the middle plate, where the inner leaves hinge, and the width of an inner leaf. */
export const SHIELD_HINGE = 0.066;
export const LEAF = 0.112;
/** Depth at which each folded leaf lies behind the plate, inner then outer, for the right side. The left lies a little deeper. */
export const LEAF_DEPTH = [0.009, 0.0135] as const;

const stow = (p: V3): V3 => bowPoint(...p);
const leaf = (side: 1 | -1, outer: boolean): V3 => {
  const sink = side < 0 ? 0.0025 : 0;
  return bowPoint(SHIELD_AT[0] + side * (outer ? SHIELD_HINGE - LEAF : SHIELD_HINGE), SHIELD_AT[1], SHIELD_AT[2] - LEAF_DEPTH[outer ? 1 : 0] - sink);
};
/** Joints of the right hand, out from its wrist. */
const WRIST: V3 = [SHOULDER[0], SHOULDER[1] - UPPER_ARM - FOREARM, 0];
const digit = (side: 1 | -1, x: number, y: number, z: number): V3 => [side * (WRIST[0] + x), WRIST[1] + y, z];

/** Parent index and bind position (character space). All bind rotations are identity. The head rests lower: see `HEAD_SEAT`. */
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
  [B.bow, bowPoint(BOW_RISER, BOW_HINGE)],
  [B.bow, bowPoint(BOW_RISER, -BOW_HINGE)],
  [B.head, [0, 1.79, 0.094]],
  [B.tuft, [-0.012, 1.71, 0.17]],
  [B.tuftMid, [-0.028, 1.585, 0.186]],
  [B.hips, [0.17, 1.0, 0.03]],
  [B.hips, [-0.155, 0.985, 0.085]],
  [B.hips, [-0.2, 0.985, -0.02]],
  [B.head, [-EYE[0], EYE[1], EYE[2]]],
  [B.head, [EYE[0], EYE[1], EYE[2]]],
  [B.head, [0, EYE[1], EYE[2]]],
  [B.head, [0, 1.785, 0.032]],
  [B.reed, [-0.03, 1.88, 0.055]],
  [B.pack, BOW_AT],
  [B.bow, bowPoint(0, NOCK_Y)],
  [B.pack, stow(ARROW_AT)],
  [B.pack, stow(SPEAR_AT)],
  [B.spear, stow(SPEAR_AT)],
  [B.spear, stow(SPEAR_AT)],
  [B.pack, stow(SHIELD_AT)],
  [B.shield, leaf(-1, false)],
  [B.leafL, leaf(-1, true)],
  [B.shield, leaf(1, false)],
  [B.leafR, leaf(1, true)],
  [B.handL, digit(-1, -0.005, -0.081, -0.004)],
  [B.fingerL, digit(-1, -0.012, -0.12, -0.004)],
  [B.handL, digit(-1, -0.012, -0.04, -0.046)],
  [B.handR, digit(1, -0.005, -0.081, -0.004)],
  [B.fingerR, digit(1, -0.012, -0.12, -0.004)],
  [B.handR, digit(1, -0.012, -0.04, -0.046)],
  [B.shield, stow(SHIELD_BAR)],
];

export const bindPosition = (bone: number): V3 => BONES[bone]![1];

/**
 * How far the head is carried below the height it is modelled at, in metres. The sculpt, its eyes, hair and headgear
 * are all made round one skull and stay there: only the joint is seated lower, so whatever hangs on it comes down
 * together and the throat between closes up.
 */
export const HEAD_SEAT = 0.03;

export interface Rig {
  bones: THREE.Bone[];
  skeleton: THREE.Skeleton;
}

export function createRig(): Rig {
  const bones = BONES.map(([parent, at], i) => {
    const bone = new THREE.Bone();
    const from: V3 = parent < 0 ? [0, 0, 0] : BONES[parent]![1];
    bone.position.set(at[0] - from[0], at[1] - from[1] - (i === B.head ? HEAD_SEAT : 0), at[2] - from[2]);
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
