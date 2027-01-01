import type { CombatAction } from '@calyx/shared/combat-types';
import { clamp } from '../geometry';

/**
 * Key poses for fighting. Positions are metres in the aim frame: its origin is between the shoulders, +X is right, +Y up
 * and -Z runs at the target. Angles are degrees: yaw turns left, pitch lifts, and a negative lean is forward.
 */
const NAMES = [
  // Pelvis: shift, and how far it turns, tips and rolls against the aim.
  'hx', 'hy', 'hz', 'ht', 'hp', 'hr',
  // Chest against the aim: lean, turn, tilt. Then the head's tilt and nod.
  'sp', 'st', 'sr', 'nr', 'np',
  // Right fist, the spear's direction, and where its elbow points.
  'rx', 'ry', 'rz', 'ryaw', 'rpitch', 'rpx', 'rpy', 'rpz',
  // Left fist. Its direction is the face of the shield, or the way the bow points and how far its top cants right.
  'lx', 'ly', 'lz', 'lyaw', 'lpitch', 'lcant', 'lpx', 'lpy', 'lpz',
  // How far the arms leave the body's frame for the aim's, the chest leaves the gait, the bow comes up to the eye,
  // and the leading foot steps out.
  'aim', 'torso', 'raise', 'step',
] as const;
type Name = (typeof NAMES)[number];
export type Pose = Record<Name, number>;
export const C = Object.fromEntries(NAMES.map((name, i) => [name, i])) as Record<Name, number>;
export const CHANNELS = NAMES.length;

const pack = (pose: Pose): Float64Array => Float64Array.from(NAMES, (name) => pose[name]);

/* ------------------------------------------------------------------ holding */

/** Bladed behind the shield, weight low, point on the target. */
const SPEAR_READY: Pose = {
  hx: 0.01, hy: -0.058, hz: 0.01, ht: -24, hp: -3, hr: 0,
  sp: -7, st: -34, sr: 1, nr: 0, np: -2,
  rx: 0.27, ry: -0.35, rz: 0.06, ryaw: 5, rpitch: 5, rpx: 0.32, rpy: -0.35, rpz: 0.9,
  lx: 0.03, ly: -0.2, lz: -0.39, lyaw: 14, lpitch: 5, lcant: 0, lpx: -0.75, lpy: -0.7, lpz: 0.1,
  aim: 0.7, torso: 0.92, raise: 0, step: 0,
};
/** At a run the spear trails level by the hip and the shield rides the forearm. */
const SPEAR_CARRY: Pose = {
  ...SPEAR_READY, hx: 0, hy: -0.012, hz: 0, ht: 0, hp: 0, sp: -4, st: -5, sr: 0, np: 0,
  rx: 0.3, ry: -0.4, rz: 0.04, ryaw: -3, rpitch: 9, rpx: 0.5, rpy: -0.2, rpz: 0.85,
  lx: -0.2, ly: -0.27, lz: -0.3, lyaw: 62, lpitch: 8, lpx: -0.5, lpy: -0.75, lpz: 0.45,
  aim: 0.1, torso: 0.22,
};
const SPEAR_GUARD: Pose = {
  ...SPEAR_READY, hx: 0, hy: -0.115, hz: 0.015, ht: -20, hp: -7, sp: -13, st: -27, sr: 0, np: -4,
  rx: 0.29, ry: -0.17, rz: 0.1, ryaw: 5, rpitch: -2, rpx: 0.5, rpy: -0.45, rpz: 0.75,
  lx: 0.11, ly: -0.05, lz: -0.41, lyaw: 3, lpitch: 7, lpx: -0.8, lpy: -0.65, lpz: 0,
  aim: 1, torso: 1,
};

/** An arrow on the string, the bow slanted low across the thighs. */
const BOW_READY: Pose = {
  hx: 0.006, hy: -0.03, hz: 0.005, ht: -22, hp: -1, hr: 0,
  sp: -5, st: -30, sr: 0, nr: 0, np: 0,
  rx: 0.2, ry: -0.35, rz: 0, ryaw: 0, rpitch: 0, rpx: 0.7, rpy: -0.45, rpz: 0.6,
  lx: -0.13, ly: -0.33, lz: -0.36, lyaw: -8, lpitch: -30, lcant: 36, lpx: -0.75, lpy: -0.5, lpz: 0.35,
  aim: 0.35, torso: 0.9, raise: 0, step: 0,
};
/** At a run the bow hand swings and holds the arrow on the string with a finger. */
const BOW_CARRY: Pose = {
  ...BOW_READY, hx: 0, hy: 0, hz: 0, ht: 0, hp: 0, sp: -4, st: -3,
  lx: -0.34, ly: -0.42, lz: -0.17, lyaw: 6, lpitch: -18, lcant: 54, lpx: -0.4, lpy: -0.2, lpz: 0.9,
  aim: 0.05, torso: 0.2,
};
/** Side on, back working, string to the corner of the mouth. */
const BOW_DRAWN: Pose = {
  ...BOW_READY, hx: 0, hy: -0.045, hz: 0.01, ht: -38, hp: 0, sp: -1, st: -66, sr: 0, nr: -5, np: -2,
  rpx: 0.8, rpy: -0.22, rpz: 0.62,
  lx: -0.02, ly: 0.12, lz: -0.68, lyaw: 0, lpitch: 0, lcant: 9, lpx: -0.75, lpy: -0.55, lpz: 0.1,
  aim: 1, torso: 1, raise: 1,
};

export const HOLD = {
  spearReady: pack(SPEAR_READY), spearCarry: pack(SPEAR_CARRY), spearGuard: pack(SPEAR_GUARD),
  bowReady: pack(BOW_READY), bowCarry: pack(BOW_CARRY), bowDrawn: pack(BOW_DRAWN),
} as const;

/* ------------------------------------------------------------------- clips */

/**
 * One action. Keys are placed by its progress, so blows land on the simulation's own tick. Keys past 1 are follow-through
 * that plays out after the action is over, unless something else is asked for first.
 */
export interface Clip { times: Float64Array; values: Float64Array; slopes: Float64Array; end: number }

type Key = readonly [at: number, change: Partial<Pose>];

/** Each key changes what the one before it held. The clip ends at `home`, and starts there unless a key is set at 0. */
function clip(home: Pose, end: number, ...keys: Key[]): Clip {
  const poses: Array<[number, Pose]> = keys[0]![0] === 0 ? [] : [[0, home]];
  for (const [at, change] of keys) poses.push([at, { ...(poses[poses.length - 1]?.[1] ?? home), ...change }]);
  poses.push([end, home]);
  const n = poses.length, times = Float64Array.from(poses, ([at]) => at), values = new Float64Array(n * CHANNELS), slopes = new Float64Array(n * CHANNELS);
  poses.forEach(([, pose], k) => values.set(pack(pose), k * CHANNELS));
  // Monotone cubic: limbs ease through the keys and never swing past one that was not asked for.
  for (let c = 0; c < CHANNELS; c++) {
    const rise = (k: number): number => (values[(k + 1) * CHANNELS + c]! - values[k * CHANNELS + c]!) / (times[k + 1]! - times[k]!);
    for (let k = 1; k < n - 1; k++) {
      const a = rise(k - 1), b = rise(k);
      if (a * b <= 0) continue;
      const h0 = times[k]! - times[k - 1]!, h1 = times[k + 1]! - times[k]!, w0 = 2 * h1 + h0, w1 = h1 + 2 * h0;
      slopes[k * CHANNELS + c] = (w0 + w1) / (w0 / a + w1 / b);
    }
  }
  return { times, values, slopes, end };
}

export function sample(out: Float64Array, { times, values, slopes }: Clip, at: number): void {
  const last = times.length - 1;
  let k = 0;
  while (k < last - 1 && at > times[k + 1]!) k++;
  const h = times[k + 1]! - times[k]!, t = clamp((at - times[k]!) / h, 0, 1), t2 = t * t, t3 = t2 * t;
  const a = 2 * t3 - 3 * t2 + 1, b = (t3 - 2 * t2 + t) * h, c = 3 * t2 - 2 * t3, d = (t3 - t2) * h, o = k * CHANNELS, n = o + CHANNELS;
  for (let i = 0; i < CHANNELS; i++) out[i] = a * values[o + i]! + b * slopes[o + i]! + c * values[n + i]! + d * slopes[n + i]!;
}

const strike = { aim: 1, torso: 1 } as const;
/** The bow answers every release the same way: it rolls forward in an open hand while the back carries on. */
const release = (lift = 0): Clip => clip(BOW_READY, 3.1,
  [0, { ...BOW_DRAWN, lpitch: lift, sp: -1 + lift * 0.25 }],
  [0.3, { st: -72, hz: -0.004, lpitch: lift - 9, lcant: 3, np: -1 }],
  [0.75, { st: -71, lpitch: lift * 0.8 - 20, lcant: -3 }],
  [1.5, { st: -62, lpitch: -14, lcant: 6, raise: 0.85, sp: -2 }],
);

export const CLIPS: Partial<Record<CombatAction, Clip>> = {
  // A straight jab off the back foot, out from behind the shield.
  thrust1: clip(SPEAR_READY, 2.1,
    [0.13, { ...strike, ht: -36, st: -57, sp: -4, hz: 0.045, hy: -0.085, rx: 0.3, ry: -0.24, rz: 0.27, ryaw: 1, rpitch: -1, ly: -0.15, lz: -0.43, lyaw: 6 }],
    [0.35, { ht: 10, st: 24, sp: -15, sr: -3, hz: -0.16, hx: -0.01, hy: -0.115, hp: -6, step: 0.17, rx: 0.05, ry: -0.06, rz: -0.67, ryaw: 0, rpitch: -1, rpx: 0.7, rpy: -0.65, rpz: 0.2, lx: -0.3, ly: -0.27, lz: -0.08, lyaw: 62, lpx: -0.65, lpy: -0.5, lpz: 0.6 }],
    [0.55, { st: 27, hz: -0.172, rz: -0.675, lz: -0.05 }],
    [1, { ht: -8, st: -10, sp: -10, hz: -0.07, step: 0.1, rx: 0.2, ry: -0.24, rz: -0.24, rpitch: 3, lx: -0.1, ly: -0.22, lz: -0.28, lyaw: 32 }],
  ),
  // Up from the hip and across, rising through the legs.
  thrust2: clip(SPEAR_READY, 2.1,
    [0.13, { ...strike, ht: -30, st: -50, sp: -13, sr: -9, hz: 0, hy: -0.145, hx: 0.03, step: 0.1, rx: 0.33, ry: -0.47, rz: 0.17, ryaw: 6, rpitch: 15, lx: -0.06, ly: -0.1, lz: -0.42 }],
    [0.35, { ht: 18, st: 36, sp: -8, sr: 9, hz: -0.15, hx: -0.03, hy: -0.06, hp: -3, hr: 4, step: 0.2, rx: -0.03, ry: 0.09, rz: -0.63, ryaw: -3, rpitch: 5, rpx: 0.75, rpy: -0.55, rpz: 0.3, lx: -0.36, ly: -0.08, lz: 0.02, lyaw: 78, lpitch: 16, lpx: -0.7, lpy: -0.35, lpz: 0.6 }],
    [0.55, { st: 39, ry: 0.115, rz: -0.63, hz: -0.155 }],
    [1, { ht: -4, st: -6, sp: -9, sr: 2, hx: 0, hr: 0, hz: -0.08, hy: -0.07, step: 0.12, rx: 0.2, ry: -0.14, rz: -0.24, ryaw: 3, lx: -0.14, ly: -0.16, lz: -0.27, lyaw: 38, lpitch: 8 }],
  ),
  // Coiled right back over the rear leg, then everything goes in behind the point.
  thrust3: clip(SPEAR_READY, 2.2,
    [0.17, { ...strike, ht: -48, st: -78, sp: 1, sr: 4, hz: 0.1, hy: -0.15, hx: 0.03, hp: 3, step: 0.06, rx: 0.34, ry: -0.17, rz: 0.34, ryaw: 1, rpitch: -2, rpx: 0.8, rpy: 0.1, rpz: 0.6, lx: 0.02, ly: -0.05, lz: -0.46, lyaw: 4 }],
    [0.37, { ht: 24, st: 42, sp: -25, sr: -4, hz: -0.27, hy: -0.2, hx: -0.02, hp: -12, step: 0.4, rx: 0.02, ry: -0.06, rz: -0.69, ryaw: 0, rpitch: -2, rpx: 0.7, rpy: -0.65, rpz: 0.15, lx: -0.44, ly: -0.16, lz: 0.16, lyaw: 105, lpitch: 12, lpx: -0.6, lpy: -0.2, lpz: 0.75 }],
    [0.68, { st: 45, hz: -0.285, hy: -0.207, rz: -0.695, lz: 0.19 }],
    [1.1, { ht: 6, st: 12, sp: -15, hz: -0.17, hy: -0.13, hp: -6, step: 0.28, rx: 0.17, ry: -0.2, rz: -0.34, rpitch: 7, lx: -0.25, ly: -0.22, lz: -0.14, lyaw: 58 }],
  ),
  // Behind the shield until the last stride.
  lunge: clip(SPEAR_READY, 2.3,
    [0.22, { ...strike, ht: -34, st: -54, sp: -20, hz: 0.02, hy: -0.16, hp: -8, rx: 0.3, ry: -0.2, rz: 0.27, ryaw: 1, rpitch: -2, lx: 0.1, ly: -0.05, lz: -0.43, lyaw: 2 }],
    [0.4, { ht: 20, st: 38, sp: -28, hz: -0.24, hy: -0.18, hp: -12, step: 0.34, rx: 0.03, ry: -0.03, rz: -0.69, ryaw: 0, rpitch: 0, rpx: 0.7, rpy: -0.65, rpz: 0.2, lx: -0.4, ly: -0.15, lz: 0.12, lyaw: 95, lpx: -0.6, lpy: -0.25, lpz: 0.7 }],
    [0.85, { st: 41, hz: -0.25, rz: -0.69 }],
    [1.3, { ht: 2, st: 6, sp: -14, hz: -0.13, hy: -0.12, step: 0.2, rx: 0.2, ry: -0.22, rz: -0.28, rpitch: 6, lx: -0.2, ly: -0.2, lz: -0.2, lyaw: 50 }],
  ),
  // Shaft against shield, once and hard, then open-chested at whatever heard it.
  taunt: clip(SPEAR_READY, 2.7,
    [0.1, { ...strike, sp: -2, st: -40, rx: 0.4, ry: -0.08, rz: -0.16, ryaw: 22, rpitch: 44, rpx: 0.8, rpy: -0.5, rpz: 0.3, lx: 0.02, ly: -0.16, lz: -0.36, lyaw: 0 }],
    [0.25, { sp: -12, st: -12, ht: -12, hy: -0.1, hz: -0.05, rx: 0.17, ry: -0.13, rz: -0.47, ryaw: 62, rpitch: 30, lx: 0.1, ly: -0.1, lz: -0.34, lyaw: -12 }],
    [0.4, { rx: 0.21, ry: -0.1, rz: -0.45, ryaw: 54 }],
    [0.95, { sp: 9, st: -14, ht: -14, hy: -0.07, hz: -0.03, np: 7, rx: 0.47, ry: -0.06, rz: -0.14, ryaw: -16, rpitch: 52, rpx: 0.6, rpy: -0.75, rpz: 0.3, lx: -0.44, ly: -0.06, lz: -0.2, lyaw: 26, lpitch: 12, lpx: -0.6, lpy: -0.7, lpz: 0.3 }],
    [1.6, { sp: 6, np: 5, rx: 0.45, ry: -0.09 }],
  ),
  // Overhead and down in front, the weight dropping with it.
  slam: clip(SPEAR_READY, 2.1,
    [0.22, { ...strike, ht: -30, st: -48, sp: 6, hz: 0.03, hy: -0.035, hp: 3, rx: 0.21, ry: 0.38, rz: 0.12, ryaw: -4, rpitch: 38, rpx: 0.8, rpy: 0.2, rpz: -0.35, lx: 0, ly: 0.02, lz: -0.44, lyaw: 4, lpitch: 18, np: 4 }],
    [0.4, { ht: 14, st: 24, sp: -28, hz: -0.17, hy: -0.2, hp: -13, step: 0.3, np: 6, rx: 0.09, ry: -0.27, rz: -0.58, ryaw: 1, rpitch: -32, rpx: 0.75, rpy: -0.3, rpz: 0.4, lx: -0.38, ly: -0.14, lz: 0.02, lyaw: 84, lpitch: 20, lpx: -0.65, lpy: -0.3, lpz: 0.7 }],
    [0.52, { sp: -27, ry: -0.255, rpitch: -29 }],
    [0.85, { sp: -28, ry: -0.27, rpitch: -32 }],
    [1.3, { ht: -6, st: -6, sp: -16, hz: -0.1, hy: -0.12, hp: -6, np: 0, step: 0.16, rx: 0.22, ry: -0.3, rz: -0.24, rpitch: 0, lx: -0.16, ly: -0.2, lz: -0.24, lyaw: 40, lpitch: 8 }],
  ),
  // The butt goes to ground and the shield over everyone.
  dome: clip(SPEAR_READY, 3.2,
    [0.16, { ...strike, sp: -8, st: -30, hy: -0.03, rx: 0.33, ry: -0.3, rz: -0.18, ryaw: 0, rpitch: 78, rpx: 0.7, rpy: -0.6, rpz: 0.4, lx: 0.02, ly: -0.14, lz: -0.4, lyaw: 2, lpitch: 16 }],
    [0.34, { sp: -4, st: -20, ht: -16, hy: -0.17, hp: -6, np: 9, rx: 0.34, ry: -0.5, rz: -0.24, rpitch: 88, lx: 0.1, ly: 0.27, lz: -0.3, lyaw: 0, lpitch: 46, lpx: -0.85, lpy: -0.5, lpz: -0.15, step: 0.08 }],
    [1.8, { hy: -0.165, ly: 0.26 }],
  ),
  loose: release(), fire: release(), frost: release(), tear: release(3), volley: release(34),
};

/** Staggered: the chest gives first and the guard comes back last. Added to whatever is held. */
export const HURT: Clip = (() => {
  const still = Object.fromEntries(NAMES.map((name) => [name, 0])) as Pose;
  return clip(still, 3.4,
    [0.35, { sp: 15, st: 15, sr: -7, hz: 0.07, hy: -0.05, hp: 5, nr: 8, np: -14, lx: 0.02, ly: -0.05, lz: 0.1, rx: 0.06, ry: -0.06, rz: 0.07, rpitch: 12 }],
    [1.1, { sp: 6, st: 6, sr: -3, hz: 0.055, hy: -0.08, np: -8 }],
  );
})();
