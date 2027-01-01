import { clamp, mix } from '../geometry';
import { BOW_HINGE, BOW_RISER, NOCK_Y } from '../skeleton';

/** How far the string comes back from rest at full draw, in metres. */
export const DRAW = 0.47;

/** Limb tip from its hinge, and the string from the nock to either tip. It never stretches. */
const TIP_X = 0.001 - BOW_RISER, TIP_Y = 0.592 - BOW_HINGE;
const UPPER = 0.592 - NOCK_Y, LOWER = 0.592 + NOCK_Y;

/** Angle through which a limb must fold for its tip to stay one string's length from a nock drawn back by `d`. */
function fold(d: number, length: number, nock: number): number {
  let low = -0.25, high = 1.1;
  for (let i = 0; i < 30; i++) {
    const a = (low + high) / 2, c = Math.cos(a), s = Math.sin(a);
    const x = BOW_RISER + TIP_X * c - TIP_Y * s + d, y = BOW_HINGE + TIP_Y * c + TIP_X * s - nock;
    if (Math.hypot(x, y) > length) low = a; else high = a;
  }
  return (low + high) / 2;
}

const STEPS = 48;
const bend = (length: number, nock: number): Float64Array => Float64Array.from({ length: STEPS + 1 }, (_, i) => fold((i / STEPS) * DRAW, length, nock));
const UP = bend(UPPER, NOCK_Y), LOW = bend(LOWER, -NOCK_Y);

/** Limb angle, upper or lower, with the string drawn back by `d` metres. Both fold toward the archer. */
export function limbBend(d: number, upper: boolean): number {
  const row = upper ? UP : LOW, at = clamp(d / DRAW, 0, 1) * STEPS, i = Math.min(STEPS - 1, Math.floor(at));
  return mix(row[i]!, row[i + 1]!, at - i) - row[0]!;
}

/** A limb tip in the bow's frame once its limb has folded by `angle` toward the string. */
export const tipX = (angle: number): number => BOW_RISER + TIP_X * Math.cos(angle) - TIP_Y * Math.sin(angle);
export const tipY = (angle: number): number => BOW_HINGE + TIP_Y * Math.cos(angle) + TIP_X * Math.sin(angle);
/** Where the nock lies between the lower tip and the upper when the string hangs straight. */
export const NOCK_SHARE = LOWER / (UPPER + LOWER);
