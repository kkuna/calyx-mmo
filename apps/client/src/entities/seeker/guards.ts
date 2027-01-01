import { mirror, mix, place, shell, smooth, strand } from './geometry';
import type { Part, SkinnedMeshBuilder, Surface, V3 } from './geometry';
import { TAU, deg, relay, spool, stud } from './body';
import { ELBOW, FOREARM_X, WRIST, vambraceRadius } from './gloves';
import { M } from './palette';
import { B } from './skeleton';

/**
 * Spool guards: three enamelled plates lapped down the back of each forearm and wound on with thread, so
 * the arm reads as a bobbin. Fitted over the working bracers and turned toward the elbow, where the
 * camera sees them.
 */

interface Lame { top: number; bottom: number; lift0: number; lift1: number; spread: number; peak: number; point: number }

/** Centre of the plates round the arm: outward and back. */
const FACING = 36;
const LAMES: readonly Lame[] = [
  { top: ELBOW + 0.02, bottom: ELBOW - 0.06, lift0: 0.031, lift1: 0.0225, spread: 76, peak: 0.022, point: 0.01 },
  { top: ELBOW - 0.071, bottom: ELBOW - 0.141, lift0: 0.0255, lift1: 0.0235, spread: 76, peak: 0.006, point: 0.01 },
  { top: ELBOW - 0.152, bottom: WRIST + 0.027, lift0: 0.0245, lift1: 0.029, spread: 72, peak: 0.006, point: 0.018 },
];

/** Plate surface: `s` in -1..1 round the arm, `v` from the upper edge to the lower. */
function onLame(l: Lame, s: number, v: number, proud = 0): V3 {
  const crest = 1 - Math.abs(s);
  const y = mix(l.top + l.peak * crest, l.bottom - l.point * crest, v), [rx, rz] = vambraceRadius(Math.min(y, ELBOW));
  // Waisted like a spool: proud at both rims, drawn in between them.
  const lift = mix(l.lift0, l.lift1, v) + 0.0032 * (2 * v - 1) ** 2 + 0.0042 * crest * crest + proud, a = deg(FACING + l.spread * s);
  return [FOREARM_X + Math.cos(a) * (rx + lift), y, -0.001 + Math.sin(a) * (rz + lift)];
}

export function buildGuards(b: SkinnedMeshBuilder): void {
  for (const side of [1, -1] as const) {
    const fore = side > 0 ? B.foreR : B.foreL;
    const put = (p: Part, crease: number, jitter = 0): void => { b.add(side > 0 ? p : mirror(p), fore, crease, jitter); };
    b.occlusionShift = side * 0.32;
    for (const l of LAMES) lame(put, l);

    // Thread wound into the waists between the plates: it is what ties them on.
    for (const [y, mats] of [[ELBOW - 0.0655, [M.copper, M.ivoryReed, M.petrol]], [ELBOW - 0.1465, [M.petrol, M.ivoryReed, M.copper]], [WRIST + 0.02, [M.ochreCord, M.copper]]] as const) {
      mats.forEach((mat: Surface, k) => put(winding(y + 0.0062 - k * 0.0062, k, mat), 65));
    }

    // Spare bobbins carried in the lip of the elbow plate.
    for (const [k, h] of [0.046, 0.054, 0.046].entries()) {
      const s = (k - 1) * 0.36, a = deg(FACING + LAMES[0]!.spread * s), p = onLame(LAMES[0]!, s, 0.02, -0.0095);
      for (const q of spool(0.0092, h, [M.petrol, M.ivoryReed, M.ochreCord][k]!)) put(place(q, { at: p, rot: [Math.sin(a) * 0.16, 0, -Math.cos(a) * 0.16] }), 42);
    }

    // The same relay as the crown, set in the middle plate.
    const at = onLame(LAMES[1]!, 0, 0.5, 0.005);
    for (const p of relay(0.0185)) put(place(p, { at, rot: [0, Math.PI / 2 - deg(FACING), 0] }), 30);

    // Tie-off: two ends and a bobbin at the inner wrist.
    const knot: V3 = [FOREARM_X + 0.012, WRIST + 0.017, 0.053];
    for (const [dx, l] of [[-0.012, 0.042], [0.008, 0.032]] as const) {
      put(strand([knot, [knot[0] + dx * 0.6, knot[1] - l * 0.5, knot[2] + 0.009], [knot[0] + dx, knot[1] - l, knot[2] + 0.005]], 4, 5, 0.0024, M.ochreCord), 60);
    }
    for (const p of spool(0.0068, 0.016, M.petrol)) put(place(p, { at: [knot[0] - 0.012, knot[1] - 0.046, knot[2] + 0.005] }), 42);
    b.occlusionShift = 0;
  }
}

function lame(put: (p: Part, crease: number, jitter?: number) => void, l: Lame): void {
  put(shell(10, 5, (u, v) => onLame(l, u * 2 - 1, v), {
    thickness: 0.0055, face: M.enamel, back: M.copperDeep, edge: M.copper, edgeU: 0.055, edgeV: 0.11, bead: 1.9, centre: [FOREARM_X, (l.top + l.bottom) / 2, 0],
  }), 30, 0.02);
  // Ribs stand well clear of the enamel, so they catch light as separate lines.
  for (const s of [-0.62, -0.31, 0, 0.31, 0.62]) {
    const a = deg(FACING + l.spread * s), heavy = s === 0 ? 1.3 : 1;
    put(strand([0.05, 0.35, 0.65, 0.95].map((v) => onLame(l, s, v, 0.006)), 5, 4, () => [0.0034 * heavy, 0.0048 * heavy], M.copper, [-Math.sin(a), 0, Math.cos(a)]), 42);
  }
  for (const s of [-0.84, 0.84]) {
    const p = onLame(l, s, 0.5, 0.005);
    put(place(stud(0.0042, M.copperPale), { at: p, rot: [0, Math.PI / 2 - deg(FACING + l.spread * s), 0] }), 25);
  }
}

/** One turn of thread: over the bracer's own plates outside, down tight on the hide within. */
function winding(y: number, k: number, mat: Surface): Part {
  const path: V3[] = [], [rx, rz] = vambraceRadius(y);
  for (let i = 0; i <= 16; i++) {
    const a = (i / 16) * TAU, lift = 0.0045 + 0.0185 * smooth(-0.4, 0.3, Math.cos(a - deg(FACING - 12)));
    path.push([FOREARM_X + Math.cos(a) * (rx + lift), y + 0.0012 * Math.sin(a + k), -0.001 + Math.sin(a) * (rz + lift)]);
  }
  return strand(path, 5, 20, 0.0037, mat);
}
