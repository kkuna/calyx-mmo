import type * as THREE from 'three';
import { collectSupports } from './animator';
import { buildCrown } from './crown';
import { SkinnedMeshBuilder, loft } from './geometry';
import { ELBOW, FOREARM_X, WRIST, vambraceRadius } from './gloves';
import { buildGuards } from './guards';
import { SKULL } from './head';
import { M } from './palette';
import { B, bindPosition } from './skeleton';

const CROWN = 1, GUARDS = 2;

/**
 * The workshop pieces share one geometry on the Seeker's own skeleton, crown first and guards after it, so
 * any combination is a single contiguous range: one draw call however many are worn.
 */
export interface Finery {
  geometry: THREE.BufferGeometry;
  /** Where the guards begin in the index. */
  split: number;
  /** Roll supports for an outfit. */
  supports(crown: boolean, guards: boolean): Float32Array;
  /** Selects what is drawn and returns the roll supports for that outfit. */
  wear(crown: boolean, guards: boolean): Float32Array;
}

export function buildFinery(body: Float32Array): Finery {
  const b = new SkinnedMeshBuilder();
  // Stand-ins for the head and bracers, so the pieces are shaded where they sit against the wearer.
  const [x, y, z] = SKULL.at, [rx, ry, rz] = SKULL.r;
  b.add(loft([-1, -0.7, 0, 0.7, 1].map((k) => [y + ry * k, rx * Math.sqrt(1 - k * k), rz * Math.sqrt(1 - k * k), x, z, 2]), 12, 8, M.hair), B.head);
  for (const side of [1, -1]) {
    b.occlusionShift = side * 0.32;
    b.add(loft([ELBOW, WRIST].map((h) => [h, ...vambraceRadius(h), side * FOREARM_X, 0, 2]), 10, 4, M.leather), B.hips);
  }
  b.occlusionShift = 0;
  b.asBackdrop();
  buildCrown(b);
  const split = b.drawn * 3;
  buildGuards(b);
  const geometry = b.build(), total = geometry.index!.count;
  geometry.setDrawRange(0, 0);

  const join = (...sets: Float32Array[]): Float32Array => {
    const out = new Float32Array(sets.reduce((n, s) => n + s.length, 0));
    sets.reduce((at, s) => { out.set(s, at); return at + s.length; }, 0);
    return out;
  };
  const worn = collectSupports(geometry, bindPosition);
  const pick = (bones: readonly number[]): Float32Array => worn.filter((_, i) => bones.includes(worn[i - (i % 4)]!));
  const crown = pick([B.head]), guards = pick([B.foreL, B.foreR]);
  const sets = [body, join(body, crown), join(body, guards), join(body, crown, guards)] as const;
  const supports = (hasCrown: boolean, hasGuards: boolean): Float32Array => sets[(hasCrown ? CROWN : 0) | (hasGuards ? GUARDS : 0)]!;

  return {
    geometry,
    split,
    supports,
    wear(hasCrown, hasGuards) {
      const start = hasCrown ? 0 : split, end = hasGuards ? total : split;
      geometry.setDrawRange(start, Math.max(0, end - start));
      return supports(hasCrown, hasGuards);
    },
  };
}
