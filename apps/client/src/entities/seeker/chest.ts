import { boss, clamp, loft, mirror, mix, ngon, place, shell, smooth, spline, stitches, strand, tube } from './geometry';
import type { CellSurface, Part, SkinFn, SkinnedMeshBuilder, Surface, V3 } from './geometry';
import {
  TAU, armSkin, band, blend, buckle, bump, deg, facing, onTorso, powerCell, strap, stud, torsoOut, torsoPanel, torsoSkin,
} from './body';
import { M } from './palette';
import { B, SHOULDER, UPPER_ARM } from './skeleton';

/** Chest slot: shirt and sleeves, the fitted jerkin with its back lacing, harness and shoulder armour. */
export function buildChest(b: SkinnedMeshBuilder): void {
  shirt(b);
  jerkin(b);
  harness(b);
  sleeve(b, 1);
  sleeve(b, -1);
  pauldron(b);
}

function shirt(b: SkinnedMeshBuilder): void {
  // A few folds gather above the jerkin.
  b.add(tube(14, 4, (v, t) => onTorso(t, mix(0.86, 1.03, v)), M.wool), torsoSkin, 70);
  b.add(tube(26, 9, (v, t) => {
    const y = mix(1.27, 1.485, v);
    return onTorso(t, y, 0.0026 * Math.sin(t * 11 + y * 40) * smooth(1.33, 1.42, y));
  }, M.teal), torsoSkin, 70);
  // Soft collar: climbs the slope of the shoulders to the neck, dipped and notched over the breastbone.
  const collar = (u: number, v: number): V3 => {
    const t = u * TAU, front = Math.max(0, -Math.sin(t)), dip = 0.018 * front ** 2 + 0.009 * bump(t, TAU * 0.75, 0.16);
    const [rx, rz, y] = spline([[0, 0.0545, 0.0535, 1.512], [0.16, 0.0585, 0.0555, 1.506], [0.45, 0.074, 0.065, 1.492], [0.75, 0.095, 0.077, 1.476], [1, 0.115, 0.086, 1.456]], v) as V3;
    const pucker = 0.0011 * Math.sin(t * 17 + 2 * Math.sin(t * 3)) * smooth(0.1, 0.4, v) + 0.0016 * Math.sin(t * 5 + v * 4) * v;
    return [Math.cos(t) * (rx + pucker), y - dip * (1 - 0.75 * v) + 0.012 * (1 - front) * bump(v, 0.42, 0.3) + 0.0012 * Math.sin(t * 3 + 1), 0.0125 + Math.sin(t) * (rz + pucker)];
  };
  b.add(shell(40, 7, collar, { thickness: 0.0026, closedU: true, lean: true, centre: [0, 1.44, 0.0125], face: M.teal, edge: M.tealDeep, edgeV: 0.1, bead: 1.4 }), collarSkin, 65);
  b.add(strand(Array.from({ length: 41 }, (_, i) => collar(i / 40, 0)), 5, 48, 0.0021, M.ochreDull), collarSkin, 70);
}

/** Gives with the neck at its edge and lies on the chest below. */
const collarSkin: SkinFn = (_x, y) => { const k = 0.45 * smooth(1.478, 1.51, y); return [[B.chest, 1 - k], [B.neck, k]]; };

/** Mirror a panel given by (theta, y): angles reflect about the spine. */
const both = (b: SkinnedMeshBuilder, part: Part, crease: number, jitter = 0.02): void => {
  b.add(part, torsoSkin, crease, jitter);
  b.add(mirror(part), torsoSkin, crease, jitter);
};

function jerkin(b: SkinnedMeshBuilder): void {
  // Body of the jerkin; the top edge is scooped for the arms.
  const top = (t: number): number => {
    const side = Math.abs(Math.cos(t));
    return 1.412 - 0.1 * smooth(0.62, 0.98, side) - 0.03 * Math.max(0, -Math.sin(t)) * bump(Math.cos(t), 0, 0.5);
  };
  b.add(shell(36, 9, (u, v) => {
    const t = u * TAU;
    return onTorso(t, mix(top(t), 1.02, v), 0.005 + 0.0025 * v + 0.0016 * Math.sin(t * 8 + v * 9) * v);
  }, {
    thickness: 0.005, closedU: true, lean: true, centre: [0, 1.18, 0], edge: M.leatherLight, edgeV: 0.022, bead: 1.5,
    face: (i) => (i % 9 === 4 ? M.leatherDark : M.leather),
  }), torsoSkin, 55, 0.02);

  // Flank lames: three lapped strips drawing the waist in toward the spine.
  for (let k = 0; k < 3; k++) {
    const y = 1.2 - k * 0.054;
    both(b, torsoPanel(8, 3, (u, v) => {
      const a = mix(74, -8, u);
      return [a, mix(y + 0.012 + 0.03 * (1 - u), y - 0.05 + 0.03 * (1 - u) - 0.012 * Math.sin(u * Math.PI), v), 0.0098 + 0.0042 * v + k * 0.0006];
    }, k === 1 ? M.hide : M.leatherLight, M.leatherDark, { edgeU: 0.03, edgeV: 0.14, bead: 1.35 }), 38);
  }

  // Shoulder-blade yoke: quilted oxblood hide, piped in ochre.
  const yoke = (u: number, v: number): readonly [number, number, number] => {
    const inner = mix(77, 72, v), outer = mix(38, 22, v);
    const quilt = 0.0022 * Math.abs(Math.sin(u * Math.PI * 3)) * Math.sin(Math.PI * clamp(v, 0.02, 0.98));
    return [mix(inner, outer, u), mix(1.424 - 0.012 * u, 1.262 + 0.05 * u * u - 0.016 * Math.sin(u * Math.PI), v), 0.011 + quilt];
  };
  both(b, torsoPanel(9, 6, yoke, M.oxbloodHide, M.ochreDull, { edgeU: 0.045, edgeV: 0.05, bead: 1.55 }), 50);
  for (const u of [0.335, 0.665]) {
    both(b, stitches((t) => {
      const [a, y, l] = yoke(u, mix(0.1, 0.9, t));
      return onTorso(deg(a), y, l + 0.0062);
    }, torsoOut, 11, M.sinew, 0.0075, 0.0015), 40, 0);
  }

  // Spine panel, laced shut over the shirt with waxed cord.
  const half = (v: number): number => spline([[0, 9], [0.3, 11.5], [0.7, 15], [1, 12]], v)[0]!;
  const flap = (u: number, v: number): readonly [number, number, number] => [90 - mix(3.4, 3.6 + half(v), u), mix(1.418, 1.05, v), 0.0145 - 0.002 * u];
  both(b, torsoPanel(4, 8, flap, M.leatherDark, M.leatherLight, { edgeU: 0.18, edgeV: 0.025, bead: 1.7 }), 40);
  both(b, stitches((t) => {
    const [a, y, l] = flap(0.78, mix(0.05, 0.95, t));
    return onTorso(deg(a), y, l + 0.0072);
  }, torsoOut, 20, M.sinew, 0.0078, 0.0014), 40, 0);
  const rungs = 9;
  const eye = (k: number, s: number, lift: number): V3 => {
    const v = (k + 0.5) / rungs;
    const [a, y] = flap(0.3, v);
    return onTorso(deg(90 + s * (90 - a)), y, lift - 0.003);
  };
  for (let k = 0; k < rungs; k++) {
    for (const s of [-1, 1]) {
      const e = eye(k, s, 0.0235);
      b.add(place(stud(0.0046), { at: e, rot: [0, s * -0.16, 0] }), torsoSkin, 25);
      if (k + 1 === rungs) continue;
      const q = eye(k + 1, -s, 0.0275), m = onTorso(deg(90), (e[1] + q[1]) / 2, 0.04 + (s > 0 ? 0.003 : 0));
      b.add(strand([[e[0], e[1], e[2] + 0.004], m, q], 5, 4, 0.0027, M.ochreCord), torsoSkin, 70);
    }
  }
  // Tied off in a loose bow at the small of the back.
  const tie = onTorso(deg(90), 1.072, 0.034);
  for (const s of [-1, 1]) {
    b.add(strand([tie, [s * 0.022, tie[1] + 0.012, tie[2] + 0.008], [s * 0.032, tie[1] - 0.006, tie[2] + 0.006], [s * 0.008, tie[1] - 0.003, tie[2] + 0.002]], 5, 9, 0.0026, M.ochreCord), torsoSkin, 70);
    b.add(strand([tie, [s * 0.012, tie[1] - 0.03, tie[2] + 0.01], [s * 0.02, tie[1] - 0.065, tie[2] + 0.012]], 5, 6, 0.0025, M.ochreCord), torsoSkin, 70);
  }

  // Front: a lapped breast flap closed with bone toggles, off centre.
  b.add(torsoPanel(8, 8, (u, v) => {
    const edge = mix(292, 281, smooth(0, 0.7, v));
    return [mix(222 + 8 * v, edge, u), mix(1.368 + 0.006 * u, 1.045, v), 0.0105];
  }, (i) => (i > 5 ? M.leatherDark : M.leather), M.leatherLight, { edgeU: 0.035, edgeV: 0.03, bead: 1.6 }), torsoSkin, 45, 0.02);
  for (let k = 0; k < 5; k++) {
    const y = 1.33 - k * 0.062, a = mix(290, 281, smooth(0, 0.7, (1.39 - y) / 0.35));
    const p = onTorso(deg(a), y, 0.0205), q = onTorso(deg(a + 13), y - 0.003, 0.013);
    b.add(strand([[p[0] - 0.003, p[1] + 0.014, p[2]], [p[0], p[1], p[2] - 0.0035], [p[0] + 0.003, p[1] - 0.014, p[2]]], 7, 5, (v) => [0.0036 + 0.0018 * Math.sin(v * Math.PI), 0.0036 + 0.0014 * Math.sin(v * Math.PI)], M.bone), torsoSkin, 50);
    b.add(strand([p, [(p[0] + q[0]) / 2, y + 0.004, Math.min(p[2], q[2]) - 0.004], q], 5, 4, 0.0024, M.ochreCord), torsoSkin, 70);
  }
  b.add(stitches((t) => onTorso(deg(mix(229, 235, t)), mix(1.34, 1.07, t), 0.0165), torsoOut, 20, M.sinew), torsoSkin, 40);
}

function harness(b: SkinnedMeshBuilder): void {
  // Carries the quiver: over the right shoulder, across the chest, round the left ribs and home.
  const front = [[0, 318, 1.428], [0.35, 285, 1.335], [0.7, 243, 1.2], [1, 196, 1.1]] as const;
  const rear = [[0, 38, 1.44], [0.35, 74, 1.34], [0.7, 118, 1.205], [1, 166, 1.1]] as const;
  for (const path of [front, rear]) b.add(strap(path, 0.038, 0.0205, 15, M.leatherDark, M.leatherLight), torsoSkin, 38);
  for (const t of [0.56, 0.68]) {
    const [a, y] = spline(front, t) as [number, number];
    for (const c of powerCell(0.0082, 6, M.glowSoft)) b.add(place(c, { at: onTorso(deg(a), y, 0.03), rot: [0, facing(a), 0] }), torsoSkin, 22);
  }
  const [ba, by] = spline(front, 0.3) as [number, number];
  for (const p of buckle(0.034, 0.046)) b.add(place(p, { at: onTorso(deg(ba), by, 0.031), rot: [0, facing(ba), 0.62] }), torsoSkin, 40);
  // Small kit strap crossing the other way, low on the right flank where the back is open.
  const cross = [[0, 146, 1.428], [0.4, 103, 1.3], [0.75, 62, 1.17], [1, 24, 1.075]] as const;
  b.add(strap(cross, 0.022, 0.0255, 14, M.hide, M.leatherDark), torsoSkin, 38);
  const [ra, ry] = spline(cross, 0.8) as [number, number];
  for (const p of buckle(0.024, 0.031)) b.add(place(p, { at: onTorso(deg(ra), ry, 0.036), rot: [0, facing(ra), -0.72] }), torsoSkin, 40);
}

/** A gathered sleeve ending above the elbow, and the bare arm that shows below it. */
function sleeve(b: SkinnedMeshBuilder, side: 1 | -1): void {
  const right = side > 0;
  const [clav, arm, fore] = right ? [B.clavR, B.armR, B.foreR] : [B.clavL, B.armL, B.foreL];
  const [X, Y] = SHOULDER;
  const elbow = Y - UPPER_ARM;
  const skin = armSkin(arm, fore, clav);
  const put = (p: Part, s: number | SkinFn, crease: number, jitter = 0): void => { b.add(right ? p : mirror(p), s, crease, jitter); };
  b.occlusionShift = side * 0.32;
  // Bare arm: biceps, the narrowing at the elbow, and the swell of the forearm.
  put(loft([
    [elbow + 0.13, 0.043, 0.048, X, -0.003, 2.1], [elbow + 0.06, 0.0395, 0.043, X, 0, 2.1], [elbow + 0.008, 0.0375, 0.0405, X, 0.004, 2.2],
    [elbow - 0.03, 0.0415, 0.0425, X + 0.001, 0, 2.15], [elbow - 0.075, 0.0425, 0.0435, X + 0.001, -0.002, 2.1], [elbow - 0.14, 0.036, 0.038, X, -0.002, 2.1],
  ], 13, 9, M.skin, (t, y) => 1 + 0.07 * bump(Math.sin(t), 1, 0.5) * bump(y, elbow + 0.002, 0.016)), skin, 75);
  put(loft([
    [Y + 0.05, 0.03, 0.036, X - 0.016, 0, 2], [Y + 0.032, 0.05, 0.056, X - 0.012, 0, 2.1], [Y - 0.018, 0.0595, 0.064, X - 0.002, 0, 2.2],
    [Y - 0.085, 0.0545, 0.059, X + 0.001, 0, 2.1], [Y - 0.15, 0.052, 0.056, X + 0.001, 0, 2.1], [Y - 0.192, 0.053, 0.057, X, 0.001, 2.1], [Y - 0.21, 0.046, 0.05, X, 0.001, 2.1],
  ], 16, 15, M.teal, (t, y) => 1 + smooth(Y + 0.01, Y - 0.14, y) * (0.045 * Math.sin(t * 4 + y * 88) + 0.03 * Math.sin(t * 7 - y * 60))), skin, 62);
  put(band([X, 0.001], Y - 0.192, 0.026, 0.0475, 0.0515, M.ochreDull, { edge: M.oxblood, segments: 16, slant: 0.003 }), skin, 50);
  b.occlusionShift = 0;
}

const lame = (
  S: V3, from: number, to: number, r0: number, r1: number, depth: number, span: number, point: number, face: CellSurface, edge: Surface, thickness = 0.008,
): Part => shell(8, 4, (u, v) => {
  const s = u * 2 - 1;
  const q = deg(span) * s;
  const crest = 1 - Math.abs(s);
  const p = deg(mix(from, to + point * crest, v));
  const r = mix(r0, r1, v * v) * (0.55 + 0.45 * Math.cos(q));
  return [S[0] + Math.sin(p) * r, S[1] + Math.cos(p) * r, Math.sin(q) * depth * mix(0.92, 1.05, v)];
}, { thickness, face, back: M.leatherDark, edge, edgeU: 0.05, edgeV: 0.1, bead: 1.5, centre: S });

/** Right shoulder: bone and salvaged enamel lapped over hide, the armoured side of the silhouette. */
function pauldron(b: SkinnedMeshBuilder): void {
  const S: V3 = [SHOULDER[0] - 0.012, SHOULDER[1] - 0.008, 0];
  const low = blend([B.armR, 0.9], [B.clavR, 0.1]);
  const high = blend([B.clavR, 0.75], [B.chest, 0.15], [B.armR, 0.1]);
  // Fringe of hide tabs beneath the plates.
  for (let k = 0; k < 7; k++) {
    const q = deg(mix(-64, 64, k / 6)), r = 0.1 * (0.55 + 0.45 * Math.cos(q));
    const x = S[0] + Math.sin(deg(100)) * r, z = Math.sin(q) * 0.088;
    b.add(shell(2, 4, (u, v) => {
      const w = (u - 0.5) * 0.023 * (1 - 0.35 * v * v);
      return [x - 0.005 * v + 0.006 * Math.sin(v * 3) - Math.abs(Math.sin(q)) * 0.006 * v, S[1] - 0.012 - v * (0.07 + 0.016 * ((k * 5) % 3)), z + w * Math.cos(q * 0.6)];
    }, { thickness: 0.003, face: k % 2 ? M.hide : M.leather, centre: [SHOULDER[0], 1.35, 0] }), B.armR, 45, 0.04);
  }
  b.add(lame(S, 66, 104, 0.088, 0.113, 0.086, 62, 9, M.leatherDark, M.leatherLight), low, 30, 0.02);
  b.add(lame(S, 36, 80, 0.092, 0.122, 0.096, 64, 8, M.verdigris, M.steel), blend([B.armR, 0.5], [B.clavR, 0.5]), 26, 0.02);
  b.add(lame(S, -26, 50, 0.08, 0.126, 0.104, 66, 10, M.bone, M.brass, 0.0095), high, 28, 0.02);
  // Carved channel, rivets and a low ember of old-world power.
  const a = deg(25);
  for (const k of [-1, 1]) {
    b.add(place(boss(ngon(4, 0.011, 0.005), 0.005, 0.3, M.steelDark), { at: [S[0] + Math.sin(a) * 0.1, S[1] + Math.cos(a) * 0.1, k * 0.047], rot: [-Math.PI / 2, a, 0] }), high, 22);
    for (const e of [0.34, 0.86]) {
      const p = deg(mix(-20, 52, e)), r = 0.117 * 0.8;
      b.add(place(stud(0.0048), { at: [S[0] + Math.sin(p) * r, S[1] + Math.cos(p) * r, k * 0.078], rot: [-Math.PI / 2 + k * 0.5, p, 0] }), high, 25);
    }
  }
  for (const c of powerCell(0.0095, 6, M.glowSoft)) b.add(place(c, { at: [S[0] + Math.sin(a) * 0.107, S[1] + Math.cos(a) * 0.107, 0.002], rot: [-Math.PI / 2, a, 0] }), high, 22);
  b.add(band([SHOULDER[0], 0], 1.322, 0.019, 0.061, 0.0645, M.leatherDark, { slant: 0.004, edge: M.leatherLight }), B.armR, 45);
}
