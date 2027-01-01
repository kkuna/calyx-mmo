import { boss, clamp, loft, mix, ngon, place, shell, smooth, spline, strand, superellipse, tube } from './geometry';
import type { SkinFn, SkinnedMeshBuilder, Surface, V3 } from './geometry';
import { TAU, bump, headSkin, stud } from './body';
import { M } from './palette';
import { B, EYE, EYE_RADIUS } from './skeleton';

/* ------------------------------------------------------------ head surface */

/** The ellipsoid nearest to the sculpted scalp, so hair and headgear can be laid on it by direction. */
export const SKULL = { at: [0, 1.69, 0.0105] as V3, r: [0.0795, 0.1035, 0.0985] as V3 };

/** Below the cheekbones: [y, half width, front z, back z, squareness]. */
const JAW: ReadonlyArray<readonly number[]> = [
  [1.5535, 0.01, -0.076, -0.03, 2],
  [1.5575, 0.0225, -0.0815, -0.004, 2.05],
  [1.566, 0.0325, -0.0845, 0.018, 2.15],
  [1.583, 0.0455, -0.086, 0.044, 2.2],
  [1.606, 0.0565, -0.0865, 0.066, 2.2],
  [1.635, 0.065, -0.087, 0.086, 2.15],
  [1.665, 0.0715, -0.0888, 0.1, 2.1],
  [1.69, 0.0795, -0.088, 0.109, 2],
];

/** Half width, front and back extents, squareness. */
function headRing(y: number): [number, number, number, number] {
  if (y <= SKULL.at[1]) return spline(JAW, y) as [number, number, number, number];
  const k = Math.sqrt(Math.max(0, 1 - ((y - SKULL.at[1]) / SKULL.r[1]) ** 2));
  return [SKULL.r[0] * k, SKULL.at[2] - SKULL.r[2] * k, SKULL.at[2] + SKULL.r[2] * k, 2];
}

/** Forward relief of the face in metres: brow, sockets, nose, cheekbones, lips and chin. */
function relief(x: number, y: number): number {
  const ax = Math.abs(x);
  const ridge = spline([
    [1.62, 0], [1.6275, 0.0006], [1.6325, 0.0095], [1.6385, 0.0175], [1.645, 0.0186], [1.656, 0.0138], [1.67, 0.0085], [1.682, 0.0046], [1.694, 0.0034], [1.706, 0],
  ], clamp(y, 1.62, 1.706))[0]!;
  const width = spline([[1.62, 0.011], [1.637, 0.0094], [1.65, 0.0074], [1.675, 0.006], [1.706, 0.0095]], clamp(y, 1.62, 1.706))[0]!;
  let d = ridge * Math.exp(-Math.pow(ax / width, 1.85));
  d += 0.0058 * bump(ax, 0.0112, 0.0052) * bump(y, 1.6365, 0.0058); // nostril wings
  d += 0.0034 * bump(y, 1.6985, 0.0065) * smooth(0.004, 0.016, ax) * (1 - smooth(0.042, 0.06, ax)); // brow
  d -= 0.0098 * bump(ax, 0.0298, 0.0165) * bump(y, 1.679, 0.0112); // sockets
  d += 0.0056 * bump(ax, 0.0475, 0.015) * bump(y, 1.654, 0.0125); // cheekbones
  d -= 0.0036 * bump(ax, 0.044, 0.014) * bump(y, 1.618, 0.015); // hollow cheek
  const lips = 1 - smooth(0.011, 0.0235, ax);
  d += lips * 0.0034 * bump(y, 1.607, 0.0115);
  d -= 0.0012 * bump(ax, 0, 0.003) * bump(y, 1.62, 0.005); // philtrum
  d -= 0.0032 * bump(y, 1.5905, 0.0045) * (1 - smooth(0.01, 0.028, ax));
  d += 0.0046 * bump(ax, 0, 0.0155) * bump(y, 1.573, 0.0105); // chin
  return d;
}

/** Point on the head at height `y`; `s` is the angle from straight ahead, positive to the right. */
function onHead(s: number, y: number, lift = 0): V3 {
  const [w, front, back, n] = headRing(y);
  const mid = mix(SKULL.at[2], (front + back) / 2, smooth(1.64, 1.57, y));
  const c = Math.cos(s);
  const [x, z] = superellipse(s - Math.PI / 2, w + lift, (c > 0 ? mid - front : back - mid) + lift, n);
  return [x, y, mid + z - (c > 0 ? relief(x, y) * smooth(0.05, 0.45, c) : 0)];
}

/** Depth of the face at (x, y), for seating features on it. */
function faceZ(x: number, y: number): number {
  let lo = -1.3, hi = 1.3;
  for (let i = 0; i < 24; i++) {
    const s = (lo + hi) / 2;
    if (onHead(s, y)[0] < x) lo = s; else hi = s;
  }
  return onHead((lo + hi) / 2, y)[2];
}

/** Hairline height by angle from the front: temple recess, over the ear, down to the nape. */
export const hairline = (s: number): number => spline([
  [0, 1.751], [0.5, 1.748], [0.85, 1.733], [1.08, 1.706], [1.3, 1.684], [1.55, 1.694], [1.9, 1.672], [2.3, 1.628], [2.7, 1.604], [Math.PI, 1.598],
], Math.min(Math.PI, Math.abs(s)))[0]!;

/** Direction from the skull centre to the hairline at `s`, for laying hair. */
export function skullDirection(s: number, y: number): V3 {
  const p = onHead(s, y);
  return [(p[0] - SKULL.at[0]) / SKULL.r[0], (p[1] - SKULL.at[1]) / SKULL.r[1], (p[2] - SKULL.at[2]) / SKULL.r[2]];
}

/** Skin colour across the head: lips, warmth, shade in the sockets, and the roots of the hair. */
function complexion(x: number, y: number, z: number): V3 {
  const ax = Math.abs(x), front = smooth(-0.02, -0.06, z);
  const s = Math.atan2(x / SKULL.r[0], -(z - SKULL.at[2]) / SKULL.r[2]);
  let c: V3 = [1, 1, 1];
  const wash = (to: V3, t: number): void => { c = c.map((v, i) => v * mix(1, to[i]!, t)) as V3; };
  wash([1.06, 0.84, 0.8], front * 0.75 * (bump(ax, 0.041, 0.017) * bump(y, 1.643, 0.014) + bump(ax, 0, 0.012) * bump(y, 1.641, 0.008)));
  wash([0.78, 0.68, 0.66], front * 0.7 * bump(ax, 0.03, 0.017) * bump(y, 1.682, 0.01));
  wash([0.86, 0.82, 0.8], 0.6 * smooth(1.578, 1.56, y));
  wash([0.72, 0.56, 0.54], front * 0.75 * bump(y, 1.6325, 0.0042) * (1 - smooth(0.011, 0.018, ax))); // beneath the nose
  wash([0.88, 0.8, 0.79], front * 0.6 * bump(y, 1.5915, 0.005) * (1 - smooth(0.012, 0.024, ax)));
  wash([0.085, 0.115, 0.17], 0.96 * smooth(-0.007, 0.005, y - hairline(s)));
  return c;
}

/* ------------------------------------------------------------------- parts */

export function buildHead(b: SkinnedMeshBuilder): void {
  // Neck: two tendons running to the collarbones and a soft throat.
  b.add(tube(16, 7, (v, t) => {
    const y = mix(1.635, 1.445, v);
    const [rx, rz, cz] = spline([[1.445, 0.072, 0.064, 0.012], [1.475, 0.056, 0.056, 0.012], [1.53, 0.0475, 0.051, 0.009], [1.58, 0.046, 0.05, 0.011], [1.61, 0.045, 0.047, 0.014], [1.635, 0.034, 0.034, 0.016]], y) as V3;
    const front = (((t * 360) / TAU - 270 + 540) % 360) - 180;
    const tendon = 1 + 0.07 * bump(Math.abs(front), mix(62, 26, smooth(1.58, 1.47, y)), 15) + 0.05 * bump(front, 0, 12) * bump(y, 1.548, 0.014);
    const nape = 1 - 0.05 * bump(Math.abs(front), 180, 16);
    return [Math.cos(t) * rx * tendon * nape, y, cz + Math.sin(t) * rz * tendon * nape];
  }, M.skin), headSkin, 75, 0, (_x, y, z) => { const t = 0.85 * smooth(0.03, 0.055, z) * smooth(1.565, 1.6, y); return [1 - 0.66 * t, 1 - 0.66 * t, 1 - 0.64 * t]; });

  // Face and skull, with rows and columns gathered where the features are.
  const row = (v: number): number => spline([[0, 1.5535], [0.1, 1.566], [0.55, 1.642], [0.82, 1.708], [0.93, 1.758], [1, 1.79]], v)[0]!;
  const column = (t: number): number => {
    const s = t > Math.PI ? t - TAU : t;
    return s - 0.6 * Math.sin(s);
  };
  b.add(tube(52, 38, (v, t) => onHead(column(t), row(v)), M.skin), B.head, 72, 0, complexion);

  // Lips: two modelled forms meeting in a shadow, corners just lifted on one side.
  const mouth = (s: number): number => 1.6068 + 0.0016 * s * s + 0.0011 * s;
  const lip = (rise: number, full: number, proud: number, half: number): void => {
    b.add(strand([-1, -0.62, -0.28, 0, 0.28, 0.62, 1].map((s): V3 => {
      const x = s * half, y = mouth(s) + rise * (1 - s * s) - (rise > 0 ? 0.0009 * bump(s, 0, 0.16) : 0);
      return [x, y, faceZ(x, y) - proud * (1 - Math.abs(s) ** 3)];
    }), 7, 14, (v) => { const k = Math.pow(Math.sin(Math.PI * (0.06 + 0.88 * v)), 0.7); return [full * k, 0.0034 * k]; }, M.lip, [0, 1, 0]), B.head, 75);
  };
  lip(0.0034, 0.0036, 0.0008, 0.0215);
  lip(-0.0042, 0.0045, 0.0012, 0.0195);
  b.add(strand([-1, -0.5, 0, 0.5, 1].map((s): V3 => [s * 0.0222, mouth(s), faceZ(s * 0.0222, mouth(s)) - 0.0022 * (1 - s * s)]), 5, 10, (v) => [0.0009 + 0.0004 * Math.sin(Math.PI * v), 0.0022], M.browDark, [0, 1, 0]), B.head, 70);

  for (const side of [-1, 1]) {
    const ex = side * EYE[0], ey = EYE[1], ez = EYE[2], r = EYE_RADIUS;
    // Eyeball, its rings coloured outward from the pupil.
    b.add(tube(12, 9, (v, t) => {
      const a = [0, 0.19, 0.28, 0.45, 0.52, 0.9, 1.3, 1.8, 2.5, 3.1][Math.round(v * 9)]!;
      return [ex + Math.sin(a) * Math.cos(t) * r, ey + Math.sin(a) * Math.sin(t) * r, ez - Math.cos(a) * r];
    }, (_i, j) => (j < 1 ? M.pupil : j < 3 ? M.iris : j < 4 ? M.pupil : M.eye)), side < 0 ? B.eyeL : B.eyeR, 80);
    // A fixed glint high on the cornea, so the eye stays alive in shade.
    b.add(place(boss(ngon(5, 0.0011), 0.0004, 0.3, M.glint), { at: [ex - 0.0032, ey + 0.0034, ez - r + 0.0004], rot: [0, Math.PI, 0] }), side < 0 ? B.eyeL : B.eyeR, 30);
    // Lids wrap the eyeball itself. The upper pair share one hinge, which is how the Seeker blinks.
    const lid = (edge: number, root: number, grow: number, lash: Surface, bone: number): void => {
      b.add(shell(10, 5, (u, v) => {
        const yaw = mix(-1.3, 1.3, u), arc = Math.pow(Math.max(0, Math.cos(yaw * 1.12)), 0.8);
        // The outer corner sits a little higher than the inner.
        const corner = 0.07 * side * Math.sin(yaw);
        const pitch = mix(edge * arc + corner, root, Math.pow(v, 1.15));
        const q = r + grow + 0.0009 * Math.sin(v * Math.PI);
        return [ex + Math.sin(yaw) * Math.cos(pitch) * q, ey + Math.sin(pitch) * q, ez - Math.cos(yaw) * Math.cos(pitch) * q];
      }, { thickness: 0.0014, face: (_i, j) => (j === 0 ? lash : M.skinShade), centre: [ex, ey, ez] }), bone, 75);
    };
    lid(0.3, 2.1, 0.0009, M.browDark, B.lids);
    lid(-0.4, -1.4, 0.0005, M.skinShade, B.head);
    // Brow hair follows the bone beneath it.
    const brow = [[0.0115, 1.6935], [0.023, 1.6975], [0.037, 1.7005], [0.0495, 1.6965]] as const;
    b.add(strand(brow.map(([x, y]): V3 => [side * x, y, faceZ(side * x, y) - 0.0008]), 6, 8, (v) => [0.0009 + 0.0027 * Math.sin(Math.min(1, v * 1.15 + 0.22) * Math.PI * 0.82), 0.0016], M.brow, [0, 1, 0]), B.head, 60);

    // Ear: one cupped shell with a rolled rim, tilted back along the jaw.
    const at: V3 = [side * 0.0705, 1.664, 0.014];
    b.add(shell(14, 5, (u, v) => {
      const a = u * TAU, sin = Math.sin(a);
      // Broad above, narrowing to the lobe.
      const ry = sin > 0 ? 0.03 : 0.0285, rz = mix(0.0115, 0.0185, smooth(-0.9, 0.5, sin));
      const z = Math.cos(a) * rz * v, y = sin * ry * v;
      const cup = [0.004, 0.0008, 0.0035, 0.0072, 0.0068, 0.0098][Math.round(v * 5)]!;
      const c = Math.cos(-0.2), s = Math.sin(-0.2), dz = z * c - y * s;
      return [at[0] + side * (cup + Math.max(0, dz) * 0.5), at[1] + y * c + z * s, at[2] + dz];
    }, { thickness: 0.003, closedU: true, face: (_i, j) => (j < 2 ? M.skinShade : M.skin), centre: [0, 1.664, 0.014] }), B.head, 65);
  }

  // Seeker's marks: two strokes of bone pigment under the left eye, pressed by thumb.
  for (const [x, y, l] of [[-0.046, 1.6535, 0.016], [-0.0395, 1.6455, 0.012]] as const) {
    b.add(shell(5, 2, (u, v) => {
      const px = x + (u - 0.5) * l, py = y + (u - 0.5) * l * -0.3 + (v - 0.5) * 0.0042 * Math.sin(Math.PI * (0.15 + 0.7 * u));
      return [px, py, faceZ(px, py) - 0.0003];
    }, { thickness: 0.0005, face: M.bone, centre: [0, 1.65, 0] }), B.head, 70);
  }
}

/* ---------------------------------------------------------------- headgear */

const HALO = { tilt: 0.36, front: 1.7365 };

/** How far the sculpted head stands proud of the ellipsoid along the wrap, millimetres every 15° from the right side backward. */
const WRAP_FIT = [3.4, 4.9, 2, 0, -1.5, 0, 0.5, 0, 2.5, 4.3, 4.6, 5, 3.5, 2, 0.5, -1, -1, 1.9, 3, 2, 0.5, -0.8, 2.5, 4.5];

function wrapFit(t: number): number {
  const n = WRAP_FIT.length, k = (((t / TAU) % 1) + 1) % 1 * n, i = Math.floor(k);
  return mix(WRAP_FIT[i % n]!, WRAP_FIT[(i + 1) % n]!, smooth(0, 1, k - i)) / 1000;
}

/** A point on the tilted line where the headwrap sits, `across` metres up its width. */
export function onWrap(t: number, across: number, lift: number): V3 {
  // Front sits on the brow, back drops toward the nape.
  const z = Math.sin(t), y = HALO.front - HALO.tilt * 0.1 * (1 + z) * 0.72 + across;
  const k = Math.sqrt(Math.max(0.02, 1 - ((y - SKULL.at[1]) / SKULL.r[1]) ** 2));
  const out = lift + wrapFit(t) - 0.0052;
  return [Math.cos(t) * (SKULL.r[0] * k + out), y, SKULL.at[2] + z * (SKULL.r[2] * k + out)];
}

/** Head slot: a woven brow wrap knotted behind, with a salvaged listening shell over the left ear. */
export function buildHeadgear(b: SkinnedMeshBuilder): void {
  const ring = (from: number, to: number, lift: number, face: Surface, edge: Surface, wave: number): void => {
    b.add(shell(30, 3, (u, v) => {
      const t = u * TAU;
      const back = smooth(-0.3, 1, Math.sin(t));
      return onWrap(t, mix(from, to, v) * (1 - 0.3 * back) + wave * Math.sin(t * 3 + 1), lift + 0.0045 * back + 0.0012 * Math.sin(t * 9 + v * 5));
    }, { thickness: 0.0034, closedU: true, lean: true, face, edge, edgeV: 0.2, bead: 1.3, centre: SKULL.at }), B.head, 60);
  };
  ring(0.0125, -0.0095, 0.0068, M.oxblood, M.ochreDull, 0.0008);
  ring(-0.004, -0.0135, 0.0086, M.ochre, M.ochreDull, 0.0016);

  // Listening shell: machine enamel, a bone cheek-piece and one antenna vane raked back.
  const hub: V3 = [-0.0872, 1.69, 0.012];
  const turn: V3 = [0, -Math.PI / 2 - 0.1, 0];
  b.add(place(boss(ngon(8, 0.022, 0.026), 0.012, 0.24, M.verdigris, M.steelDark), { at: hub, rot: turn }), B.head, 24);
  b.add(place(boss(ngon(6, 0.0105), 0.008, 0.3, M.brass, M.steel), { at: [hub[0] - 0.011, hub[1] + 0.003, hub[2]], rot: turn }), B.head, 24);
  b.add(place(boss(ngon(6, 0.0042), 0.004, 0.3, M.glow), { at: [hub[0] - 0.018, hub[1] + 0.003, hub[2]], rot: turn }), B.head, 24);
  b.add(shell(5, 6, (u, v) => {
    const s = u * 2 - 1;
    return [hub[0] - 0.002 + 0.016 * v * v, hub[1] - 0.012 - v * 0.05, hub[2] - 0.006 - v * 0.034 + s * mix(0.013, 0.0045, v)];
  }, { thickness: 0.004, face: M.bone, edge: M.boneShade, edgeU: 0.14, edgeV: 0.08, centre: [0, 1.66, 0] }), B.head, 28);
  b.add(strand([[hub[0] - 0.004, hub[1] + 0.014, hub[2] + 0.006], [hub[0] - 0.012, hub[1] + 0.045, hub[2] + 0.03], [hub[0] - 0.013, hub[1] + 0.082, hub[2] + 0.07]],
    6, 7, (v) => [0.0052 * (1 - v * 0.85), 0.0018], (_i, j) => (j < 2 ? M.steelDark : j === 5 ? M.ochreCord : M.bone), [0, 1, -0.6]), B.head, 34);

  // Knot and two short tails at the nape of the wrap.
  const back = onWrap(Math.PI / 2, -0.001, 0.012);
  b.add(strand([[-0.014, back[1] + 0.003, back[2] - 0.003], [0, back[1] + 0.001, back[2] + 0.006], [0.014, back[1] - 0.003, back[2] - 0.003]], 8, 6, (v) => [0.0085 * Math.sin(Math.PI * (0.2 + 0.6 * v)), 0.0065], M.oxblood), B.head, 60);
  for (const [x, l, m] of [[-0.016, 0.07, M.oxblood], [0.012, 0.055, M.ochre]] as const) {
    b.add(strand([[x * 0.3, back[1], back[2] + 0.002], [x, back[1] - l * 0.4, back[2] + 0.011], [x * 1.7, back[1] - l, back[2] + 0.004]], 6, 6, (v) => [0.005 + 0.0035 * v, 0.0016], m, [1, 0, 0]), B.head, 50);
  }
  b.add(place(stud(0.0055, M.bone), { at: [0, back[1] + 0.001, back[2] + 0.011] }), B.head, 30);
}

/** Rough volume of the sculpted head, only there to shade the kit that touches it. */
export function buildHeadForm(b: SkinnedMeshBuilder): void {
  const [x, y, z] = SKULL.at, [rx, ry, rz] = SKULL.r;
  b.add(loft([-1, -0.7, 0, 0.7, 1].map((k) => [y + ry * k, rx * Math.sqrt(1 - k * k), rz * Math.sqrt(1 - k * k), x, z, 2]), 12, 8, M.hair), B.head);
  b.add(loft([[1.445, 0.075, 0.054, 0, 0.012, 2], [1.5, 0.053, 0.049, 0, 0.0125, 2], [1.62, 0.046, 0.047, 0, 0.016, 2]], 12, 6, M.skin), B.neck);
}

/* -------------------------------------------------------------------- hair */

/** Deterministic scatter in -1..1, so every build of the Seeker is the same person. */
function scatter(seed: number): () => number {
  let s = seed;
  return () => {
    s = (s * 16807) % 2147483647;
    return (s / 2147483647) * 2 - 1;
  };
}

/** Spine of the tied tail: up out of the knot, over, then down to the collar. Braids run past t = 1. */
const TAIL: ReadonlyArray<readonly number[]> = [
  [0, 0, 1.778, 0.078], [0.12, 0, 1.812, 0.108], [0.26, -0.004, 1.81, 0.15], [0.42, -0.01, 1.765, 0.182], [0.62, -0.017, 1.675, 0.195],
  [0.82, -0.026, 1.565, 0.19], [1, -0.032, 1.465, 0.182], [1.25, -0.038, 1.335, 0.166],
];

const tailSkin: SkinFn = (_x, y, z) => {
  const root = z < 0.1 ? smooth(0.1, 0.075, z) : 0;
  const mid = z > 0.14 ? smooth(1.765, 1.66, y) : 0, tip = smooth(1.64, 1.51, y);
  return [[B.tuft, (1 - mid) * (1 - root)], [B.tuftMid, mid * (1 - tip)], [B.tuftTip, mid * tip], [B.head, root * (1 - mid)]];
};

/** Dark hair drawn up off the whole hairline into a high bound tail, with two working braids. */
export function buildHair(b: SkinnedMeshBuilder): void {
  const rnd = scatter(9173);
  const knot: V3 = [0, 0.8, 0.68];
  const norm = (v: V3): V3 => { const l = Math.hypot(...v); return [v[0] / l, v[1] / l, v[2] / l]; };
  const onSkull = (d: V3, lift: number): V3 => {
    const n = norm(d);
    return [0, 1, 2].map((a) => SKULL.at[a]! + n[a]! * (SKULL.r[a]! + lift)) as V3;
  };

  // Combed sections, laid side by side from the hairline to the knot.
  const count = 30;
  for (let k = 0; k < count; k++) {
    const s = ((k + 0.5) / count) * TAU - Math.PI + rnd() * 0.035;
    // Roots along the brow tuck in under the headwrap.
    const from = norm(skullDirection(s, hairline(s) - 0.011 * smooth(0.95, 0.7, Math.abs(s)) + 0.002 + rnd() * 0.003)), to = norm(knot);
    const front = smooth(0.95, 0.1, Math.abs(s));
    const sweep = 0.055 * Math.sin(s) * front + 0.02 * rnd();
    const path: V3[] = [];
    for (let i = 0; i <= 8; i++) {
      const t = i / 8, a = Math.acos(clamp(from[0] * to[0] + from[1] * to[1] + from[2] * to[2], -1, 1));
      const p = Math.sin((1 - t) * a) / Math.sin(a), q = Math.sin(t * a) / Math.sin(a);
      const arch = Math.sin(Math.PI * Math.min(1, t * 1.1));
      path.push(onSkull([from[0] * p + to[0] * q + sweep * arch, from[1] * p + to[1] * q, from[2] * p + to[2] * q],
        0.0015 + arch * (0.0042 + 0.0075 * front + 0.0022 * rnd()) + 0.008 * smooth(0.75, 1, t)));
    }
    const side: V3 = [from[1] * to[2] - from[2] * to[1], from[2] * to[0] - from[0] * to[2], from[0] * to[1] - from[1] * to[0]];
    const w = 0.0118 + 0.0012 * rnd() + 0.0015 * front;
    const tone = rnd();
    b.add(strand(path, 6, 8, (v) => [w * mix(1, 0.46, smooth(0.25, 1, v)) * smooth(-0.14, 0.1, v), mix(0.0042, 0.0062, v) * smooth(-0.2, 0.14, v)],
      tone > 0.45 ? M.hairLight : tone < -0.55 ? M.hairDeep : M.hair, side), B.head, 62);
  }

  buildTail(b);

  // Wisps that escaped the tie: temples and nape.
  for (const [s, y, dx, dy, dz] of [
    [1.02, 1.716, 0.006, -0.075, 0.006], [-1.04, 1.712, -0.006, -0.07, 0.006],
    [2.75, 1.606, 0.01, -0.045, 0.006], [-2.8, 1.604, -0.012, -0.04, 0.006], [3.1, 1.6, 0.003, -0.034, 0.01],
  ] as const) {
    const p = onHead(s, y, 0.003);
    b.add(strand([p, [p[0] + dx * 1.3, p[1] + dy * 0.45, p[2] + dz], [p[0] + dx * 0.6, p[1] + dy, p[2] + dz * 0.4]], 5, 7, (v) => [0.0042 * (1 - v * 0.9), 0.0022 * (1 - v * 0.85)], M.hair, [0, 0, 1]), B.head, 60);
  }
}

/** Scalp height over the ellipsoid round the knot, millimetres: rows at 0, 20, 35, 50 and 65° from it, columns every 45°. */
const CROWN_FIT = [
  [2.4, 2.4, 2.4, 2.4, 2.4, 2.4, 2.4, 2.4], [0.5, 2.8, 1.9, -1.2, -2.3, -2.3, 0.6, 3], [-1.7, 2.9, 5.3, -0.5, 1.3, -2.8, 4.3, 0.6],
  [-2.9, 1.8, 6, -1.3, -0.4, -0.3, 3.3, 1.2], [0.4, 6.4, 5.9, 0.5, -2.3, -0.1, 3.3, 2.9],
] as const;
const CROWN_AT = [0, 20, 35, 50, 65] as const;

/** Over the sculpted scalp: sections drawn up into the binding. */
export function buildGather(b: SkinnedMeshBuilder): void {
  const rnd = scatter(4421);
  const l = Math.hypot(0.8, 0.68), K: V3 = [0, 0.8 / l, 0.68 / l], U: V3 = [0, K[2], -K[1]], W: V3 = [-1, 0, 0];
  const onScalp = (away: number, turn: number, lift: number): V3 => {
    const row = Math.min(3, CROWN_AT.findIndex((_, i) => away < (CROWN_AT[i + 1] ?? 90))), v = clamp((away - CROWN_AT[row]!) / (CROWN_AT[row + 1]! - CROWN_AT[row]!), 0, 1);
    const q = (((turn / TAU) % 1) + 1) % 1 * 8, c = Math.floor(q) % 8, u = q - Math.floor(q);
    const at = (r: number): number => mix(CROWN_FIT[r]![c]!, CROWN_FIT[r]![(c + 1) % 8]!, u);
    const out = lift + mix(at(row), at(row + 1), v) / 1000, a = (away * Math.PI) / 180;
    return [0, 1, 2].map((k) => SKULL.at[k]! + (K[k]! * Math.cos(a) + (U[k]! * Math.cos(turn) + W[k]! * Math.sin(turn)) * Math.sin(a)) * (SKULL.r[k]! + out)) as V3;
  };
  const sections = 30;
  for (let k = 0; k < sections; k++) {
    const turn = ((k + 0.5 + rnd() * 0.25) / sections) * TAU, far = 50 + 9 * rnd(), sway = 0.1 * rnd();
    const path = [1, 0.8, 0.6, 0.42].map((t, i) => onScalp(far * t, turn + sway * t, [-0.0036, 0.0002, 0.0021, 0.0042][i]! + 0.0007 * rnd()));
    // Up through the cord: the ring stands square to the tail's first direction.
    const ring = (r: number, along: number): V3 => [-Math.sin(turn) * r, 1.776 + 0.6816 * along + Math.cos(turn) * r * 0.7317, 0.074 + 0.7317 * along - Math.cos(turn) * r * 0.6816];
    path.push(ring(0.0215, -0.0035), ring(0.0165, 0.012));
    const w = 0.0068 + 0.0012 * rnd(), tone = rnd(), a = path[0]!, z = path[3]!, d: V3 = [z[0] - a[0], z[1] - a[1], z[2] - a[2]], n: V3 = [a[0] - SKULL.at[0], a[1] - SKULL.at[1], a[2] - SKULL.at[2]];
    const side: V3 = [d[1] * n[2] - d[2] * n[1], d[2] * n[0] - d[0] * n[2], d[0] * n[1] - d[1] * n[0]];
    b.add(strand(path, 6, 10, (v) => [w * smooth(0, 0.55, v) * mix(1, 0.5, smooth(0.55, 1, v)), 0.0031 * smooth(-0.05, 0.6, v)],
      tone > 0.5 ? M.hairLight : tone < -0.5 ? M.hairDeep : M.hair, side), B.head, 62);
  }
}

/** The bound tail and its braids, which swing with the hair bones. */
export function buildTail(b: SkinnedMeshBuilder): void {
  const rnd = scatter(1253733024);
  // Binding: cord, a carved bone ring, cord.
  const out: V3 = [0, 0.68 / Math.hypot(0.68, 0.73), 0.73 / Math.hypot(0.68, 0.73)];
  const collar = (along: number, r: number, thick: number, mat: Surface): void => {
    const path: V3[] = [];
    for (let i = 0; i <= 14; i++) {
      const a = (i / 14) * TAU;
      const u = Math.cos(a) * r, w = Math.sin(a) * r;
      path.push([u, 1.776 + out[1] * along - w * out[2], 0.074 + out[2] * along + w * out[1]]);
    }
    b.add(strand(path, 6, 16, thick, mat), B.head, 55);
  };
  collar(0.004, 0.0235, 0.0046, M.ochreCord);
  collar(0.011, 0.022, 0.0044, M.ochreCord);
  collar(0.0195, 0.0215, 0.006, M.bone);
  collar(0.0275, 0.0205, 0.0042, M.oxbloodHide);

  // The tail itself: loose tapered locks of uneven length, spilling wider than the tie.
  const locks = 20;
  for (let k = 0; k < locks; k++) {
    const a = k * 2.399963 + rnd() * 0.4, q = Math.sqrt((k + 0.5) / locks);
    const length = 1.02 - q * 0.2 + rnd() * 0.13;
    const drift = rnd(), curl = rnd(), swing = rnd() * 0.5;
    const path: V3[] = [];
    for (let i = 0; i <= 8; i++) {
      const t = (i / 8) * length;
      const [x, y, z] = spline(TAIL, t) as V3;
      // Bound tight past the head, so skull, ears and neck stay readable; it spills open at the shoulders.
      const open = mix(0.3, 0.56, smooth(0.08, 0.3, t)) + 0.5 * smooth(0.5, 1, t);
      const wave = Math.sin(t * 8.5 + k * 1.9) * 0.008 * smooth(0.25, 0.7, t);
      path.push([
        x + Math.cos(a) * q * 0.06 * open + wave + drift * 0.03 * t * t,
        y + Math.sin(a) * q * 0.032 * open * (1 - smooth(0.3, 0.6, t)) + 0.01 * (1 - q) * smooth(0.05, 0.3, t),
        z + Math.sin(a) * q * 0.03 * open + curl * 0.014 * t * t,
      ]);
    }
    const w = 0.0165 + 0.004 * rnd();
    const tone = rnd(), root = tone > 0.3 ? M.hairLight : tone < -0.5 ? M.hairDeep : M.hair;
    b.add(strand(path, 6, 13, (v) => {
      const body = smooth(-0.1, 0.25, v) * (1 - Math.pow(v, 2.6) * 0.95);
      return [w * body, 0.0085 * body];
    }, (_i, j) => (j > 9 && tone > -0.2 ? M.hairLight : root), [Math.cos(swing), 0, Math.sin(swing)]), tailSkin, 62);
  }
  // Braids: three crossing plaits each, capped with a bead and wrapped tip.
  const braid = (dx: number, dz: number, end: number, bead: Surface): void => {
    const centre = (t: number): V3 => {
      const [x, y, z] = spline(TAIL, mix(0.14, end, t)) as V3;
      const o = 0.62 * smooth(0, 0.3, t) + 0.38 * smooth(0.5, 1, t);
      return [x + dx * o, y, z + dz * o];
    };
    const turns = 5 * end;
    for (let p = 0; p < 3; p++) {
      const phase = (p / 3) * TAU, path: V3[] = [];
      for (let i = 0; i <= 34; i++) {
        const t = i / 34, c = centre(t), a = t * turns * TAU + phase;
        path.push([c[0] + Math.sin(a) * 0.0082, c[1], c[2] + Math.sin(a * 2) * 0.0042]);
      }
      b.add(strand(path, 4, 34, (v) => [0.0072 * (1 - 0.25 * v), 0.0062 * (1 - 0.25 * v)], p === 1 ? M.hairLight : M.hair), tailSkin, 60);
    }
    const c = centre(1);
    b.add(strand([[c[0], c[1] + 0.022, c[2]], [c[0], c[1] - 0.006, c[2]]], 8, 5, (v) => [0.0115 - 0.002 * Math.cos(v * TAU), 0.0115 - 0.002 * Math.cos(v * TAU)], bead), tailSkin, 30);
    b.add(strand([[c[0], c[1], c[2]], [c[0] + 0.002, c[1] - 0.022, c[2]], [c[0] - 0.002, c[1] - 0.046, c[2] - 0.003]], 6, 5, (v) => [0.008 * (1 - v * 0.9), 0.006 * (1 - v * 0.9)], M.hair), tailSkin, 60);
  };
  braid(0.046, 0.016, 1.16, M.brass);
  braid(-0.044, 0.02, 1.02, M.bone);
}
