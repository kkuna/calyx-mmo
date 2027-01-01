import { boss, clamp, loft, mix, ngon, place, shell, smooth, strand, superellipse, sweep } from './geometry';
import type { Part, SkinFn, SkinWeights, SkinnedMeshBuilder, V3 } from './geometry';
import { TAU, buckle, powerCell, serving, stud } from './body';
import { M } from './palette';
import { ARROW_AT, ARROW_LENGTH, B, BOW_AT, BOW_HINGE, BOW_RISER, BOW_TILT, NOCK_Y } from './skeleton';

/** First carried weapon: a laminated recurve and its quiver, modelled in the bow's own frame. */
export function buildBow(b: SkinnedMeshBuilder): void {
  const at = { at: BOW_AT, rot: [0, 0, BOW_TILT] as V3 };
  const put = (p: Part, s: number | SkinFn, crease: number, jitter = 0): void => { b.add(place(p, at), s, crease, jitter); };
  quiver(put);

  // Riser: a salvaged machine rib, its grip bound in hide.
  const R = BOW_RISER;
  put(sweep([
    [0, R + 0.002, 0.14, 0, 0.011, 0.013], [0.2, R - 0.005, 0.088, 0, 0.0155, 0.021], [0.38, R + 0.012, 0.035, 0, 0.0125, 0.014],
    [0.55, R + 0.014, -0.012, 0, 0.0125, 0.014], [0.78, R - 0.005, -0.082, 0, 0.0155, 0.022], [1, R + 0.002, -0.14, 0, 0.011, 0.013],
  ], 9, 14, [0, 0, 1], M.verdigris, 2.8), B.bow, 34);
  put(serving([[R + 0.012, 0.05, 0], [R + 0.0145, 0.008, 0], [R + 0.011, -0.036, 0]], 11, 0.0155, 0.0142, M.leatherLight, [1, 0, 0]), B.bow, 50);
  for (const s of [1, -1]) {
    put(place(boss(ngon(6, 0.0075, 0.013), 0.005, 0.3, M.steelDark, M.glowSoft), { at: [R - 0.004, s * 0.083, 0.0135] }), B.bow, 22);
    // Cradle joining bow to quiver.
    put(sweep([[0, 0.098, s * 0.07, -0.04, 0.009, 0.006], [1, R - 0.008, s * 0.07, -0.006, 0.008, 0.006]], 6, 2, [0, 1, 0], M.steelDark, 3), B.pack, 30);
  }

  // Limbs hinge on their own bones, so the bow folds flat during a roll.
  for (const s of [1, -1] as const) {
    const bone = s > 0 ? B.bowUp : B.bowLow;
    const limb: ReadonlyArray<readonly number[]> = [
      [0, R + 0.002, s * 0.11, 0, 0.0165, 0.0095], [0.18, R + 0.01, s * 0.195, 0, 0.0195, 0.0078], [0.42, R - 0.018, s * 0.325, 0, 0.017, 0.0066],
      [0.66, R - 0.086, s * 0.445, 0, 0.0135, 0.0056], [0.84, 0.028, s * 0.535, 0, 0.0105, 0.005], [0.93, 0.003, s * 0.592, 0, 0.0085, 0.0046], [1, 0.028, s * 0.648, 0, 0.0035, 0.003],
    ];
    put(sweep(limb, 7, 18, [0, 0, 1], (_i, j) => (j < 1 ? M.steel : j > 15 ? M.bone : M.wood), 2.6), bone, 42);
    // Pale sinew-backed lamination along the outer face.
    const backing = limb.slice(0, 5).map(([t, x, y, , ra]) => [t! / 0.84, x! + 0.0062 - 0.004 * t!, y!, 0, ra! * 0.72, 0.0034]);
    put(sweep(backing, 6, 16, [0, 0, 1], M.woodLight, 2.4), bone, 42);
    put(sweep([[0, R - 0.015, s * 0.12, 0, 0.01, 0.0055], [0.5, R - 0.02, s * 0.235, 0, 0.0105, 0.004], [1, R - 0.048, s * 0.36, 0, 0.006, 0.003]], 6, 8, [0, 0, 1], M.steelDark, 3), bone, 34);
    put(place(boss(ngon(8, 0.0155), 0.044, 0.12, M.brass, M.steelDark), { at: [R, s * BOW_HINGE, -0.022] }), bone, 25);
    // Cord servings where the laminations are bound.
    const serve = (x: number, y: number, angle: number, w: number, turns: number, mat = M.ochreCord): void => {
      const l = turns * 0.0027, c = Math.cos(angle) * l, n = -Math.sin(angle) * l;
      put(serving([[x - n, y - c, 0], [x + n, y + c, 0]], turns, 0.0098, w, mat, [1, 0, 0]), bone, 50);
    };
    serve(R + 0.006, s * 0.262, s * 0.1, 0.0185, 5);
    serve(R - 0.05, s * 0.386, s * 0.5, 0.0155, 4, M.oxbloodHide);
    serve(0.046, s * 0.515, s * 0.86, 0.0115, 4);
  }
  // A charm of feather and bone swings from the upper limb.
  put(strand([[R - 0.08, 0.43, 0.006], [R - 0.07, 0.405, 0.012], [R - 0.066, 0.372, 0.012]], 5, 4, 0.0017, M.sinew), B.bowUp, 70);
  put(strand([[R - 0.066, 0.378, 0.012], [R - 0.06, 0.34, 0.014], [R - 0.05, 0.298, 0.012]], 5, 6, (v) => [0.0092 * Math.sin(Math.PI * Math.min(0.97, v * 0.86 + 0.1)), 0.0012], (_i, j) => (j > 3 ? M.hairDeep : M.bone), [1, 0.3, 0]), B.bowUp, 50);
  // Each end of the string is owned by its limb and the middle by the nock, so it always spans the tips.
  const string = (_x: number, y: number): SkinWeights => {
    const along = (y - BOW_AT[1]) / Math.cos(BOW_TILT);
    return [[along > NOCK_Y + 0.03 ? B.bowUp : along < NOCK_Y - 0.03 ? B.bowLow : B.nock, 1]];
  };
  put(sweep([[0, 0.001, -0.592, 0, 0.0021, 0.0021], [0.5, 0.001, NOCK_Y, 0, 0.0021, 0.0021], [1, 0.001, 0.592, 0, 0.0021, 0.0021]], 5, 2, [0, 0, 1], M.sinew), string, 80);
  put(serving([[0.001, NOCK_Y - 0.024, 0], [0.001, NOCK_Y + 0.024, 0]], 9, 0.0028, 0.0028, M.oxbloodHide, [1, 0, 0]), B.nock, 60);
}

function quiver(put: (p: Part, s: number | SkinFn, crease: number, jitter?: number) => void): void {
  const Q = 0.072, qz = -0.062;
  const girth = (y: number): readonly [number, number] => [mix(0.034, 0.0465, clamp((y + 0.27) / 0.5, 0, 1)), mix(0.028, 0.037, clamp((y + 0.27) / 0.5, 0, 1))];
  // Bark-tanned body, seamed down the back, flared and rolled at the mouth.
  put(loft([
    [0.238, 0.05, 0.04, Q, qz, 2.3], [0.2, ...girth(0.2), Q, qz, 2.3], [0, ...girth(0), Q, qz, 2.3], [-0.2, ...girth(-0.2), Q, qz, 2.3], [-0.262, 0.03, 0.025, Q, qz, 2.3], [-0.276, 0.016, 0.014, Q, qz, 2],
  ], 14, 9, (i) => (i === 3 || i === 2 ? M.leatherDark : M.leather), (t, y) => 1 + 0.012 * Math.sin(t * 5 + y * 24)), B.pack, 52, 0.02);
  const wrap = (top: number, height: number, lift: number, face: typeof M.leather, edge: typeof M.leather, dip = 0): void => {
    put(shell(14, 4, (u, v) => {
      const t = u * TAU, y = top - v * height;
      const [rx, rz] = girth(y), [x, z] = superellipse(t, rx + lift, rz + lift, 2.3);
      return [Q + x, y - dip * Math.max(0, Math.sin(t)) * v, qz + z];
    }, { thickness: 0.0045, closedU: true, lean: true, face, edge, edgeV: 0.16, bead: 1.4, centre: [Q, top - height / 2, qz] }), B.pack, 40, 0.02);
  };
  wrap(0.244, 0.05, 0.003, M.hide, M.leatherLight, 0.022);
  wrap(0.118, 0.06, 0.0025, M.oxbloodHide, M.ochreDull);
  wrap(-0.06, 0.02, 0.0025, M.leatherDark, M.leatherLight);
  wrap(-0.19, 0.056, 0.0025, M.verdigris, M.steel, -0.014);
  for (let k = 0; k < 5; k++) put(place(boss([[0, 0.0105], [0.0055, 0], [0, -0.0105], [-0.0055, 0]], 0.0035, 0.35, M.bone), { at: [Q + (k - 2) * 0.0145, 0.088, qz + 0.0365 - 0.0034 * (k - 2) ** 2], rot: [0, (k - 2) * 0.34, 0] }), B.pack, 28);
  for (const p of buckle(0.02, 0.026)) put(place(place(p, { rot: [0, 0, Math.PI / 2] }), { at: [Q + 0.004, -0.07, qz + 0.0385] }), B.pack, 40);
  for (const c of powerCell(0.0078, 6, M.glowSoft)) put(place(c, { at: [Q, -0.216, qz + 0.0315] }), B.pack, 22);

  // Arrows: barred fletching bound at both ends, each leaning its own way.
  const arrows = [[-0.026, -0.006, 0.42], [-0.01, 0.014, 0.455], [0.008, -0.012, 0.438], [0.02, 0.012, 0.47], [0.031, -0.004, 0.415], [-0.004, -0.022, 0.462]] as const;
  arrows.forEach(([x, z, top], k) => {
    // One stands straight, whole down to its head: the next to be taken.
    const next = k === 3, bone = next ? B.arrow : B.pack;
    const ax = (y: number): number => (next ? ARROW_AT[0] : Q + x + x * 0.55 * smooth(0.2, 0.48, y)), az = (y: number): number => (next ? ARROW_AT[2] : qz + z + z * 0.4 * smooth(0.2, 0.48, y));
    if (next) {
      const head = ARROW_AT[1] - ARROW_LENGTH;
      put(sweep([[0, ax(0), 0.21, az(0), 0.0031, 0.0031], [1, ax(0), head + 0.05, az(0), 0.0031, 0.0031]], 6, 1, [1, 0, 0], M.woodLight), bone, 65);
      put(serving([[ax(0), head + 0.076, az(0)], [ax(0), head + 0.05, az(0)]], 7, 0.0043, 0.0043, M.sinew, [1, 0, 0]), bone, 60);
      put(sweep([[0, ax(0), head + 0.058, az(0), 0.004, 0.003], [0.3, ax(0), head + 0.044, az(0), 0.0115, 0.0036], [1, ax(0), head, az(0), 0.0012, 0.0012]], 4, 4, [1, 0, 0], M.steel), bone, 25);
    }
    put(sweep([[0, ax(0.2), 0.2, az(0.2), 0.0031, 0.0031], [1, ax(top), top, az(top), 0.0031, 0.0031]], 6, 2, [1, 0, 0], M.woodLight), bone, 65);
    put(sweep([[0, ax(top), top, az(top), 0.0042, 0.0042], [1, ax(top), top + 0.013, az(top), 0.0032, 0.0022]], 6, 1, [1, 0, 0], k === 3 ? M.glowSoft : M.bone), bone, 40);
    for (const y of [top - 0.016, top - 0.103]) put(sweep([[0, ax(y), y, az(y), 0.0039, 0.0039], [1, ax(y), y - 0.011, az(y), 0.0039, 0.0039]], 6, 2, [1, 0, 0], M.ochreCord), bone, 60);
    for (let f = 0; f < 3; f++) {
      const a = f * (TAU / 3) + k * 0.8;
      put(shell(4, 1, (u, v) => {
        const y = top - 0.018 - u * 0.08 + v * 0.013 * (1 - u);
        const r = 0.0028 + v * 0.0165 * Math.sin(Math.min(1, u * 1.5 + 0.3) * Math.PI * 0.6) * (1 - 0.1 * ((u * 5) % 2));
        return [ax(y) + Math.cos(a) * r, y, az(y) + Math.sin(a) * r];
      }, { thickness: 0.0011, face: (i) => (f === 0 ? M.oxblood : i % 3 === 1 ? M.woolDark : M.bone) }), bone, 30);
    }
  });
}

/** Second carried weapon: a broad salvage blade in a laced scabbard, slung low on the left hip. */
export function buildBlade(b: SkinnedMeshBuilder): void {
  const at = { at: [-0.238, 0.955, -0.052] as V3, rot: [-0.66, 0.12, -0.13] as V3 };
  const put = (p: Part, crease: number, jitter = 0): void => { b.add(place(p, at), B.blade, crease, jitter); };
  // Scabbard: +Y toward the hilt, the edge facing -Z, raked so the grip meets the hand.
  const spine = (y: number): number => 0.02 * smooth(-0.1, -0.46, y);
  const sheath = (v: number, t: number): V3 => {
    const y = mix(0.02, -0.46, v), w = mix(0.03, 0.019, v) * (v > 0.9 ? mix(1, 0.15, (v - 0.9) / 0.1) : 1);
    const [x, z] = superellipse(t, 0.011 * (v > 0.9 ? 0.8 : 1), w, 2.6);
    return [x, y, spine(y) + z];
  };
  put(shell(12, 9, (u, v) => sheath(v, u * TAU), { thickness: 0.003, closedU: true, lean: true, face: (i) => (i > 1 && i < 4 ? M.leatherDark : M.leather), centre: [0, -0.22, 0.01] }), 45, 0.02);
  const fitting = (top: number, height: number, lift: number, mat: typeof M.leather, edge: typeof M.leather): void => {
    put(shell(14, 3, (u, v) => {
      const p = sheath((0.02 - top + v * height) / 0.48, u * TAU), c = spine(p[1]);
      return [p[0] * (1 + lift / 0.011), p[1], c + (p[2] - c) * (1 + lift / 0.026)];
    }, { thickness: 0.0035, closedU: true, lean: true, face: mat, edge, edgeV: 0.18, bead: 1.35, centre: [0, top - height / 2, spine(top)] }), 40);
  };
  fitting(0.022, 0.042, 0.004, M.verdigris, M.steel);
  fitting(-0.13, 0.026, 0.0035, M.hide, M.leatherDark);
  fitting(-0.37, 0.06, 0.003, M.brass, M.steelDark);
  for (let k = 0; k < 9; k++) {
    const y = -0.165 - k * 0.021;
    for (const s of [-1, 1]) put(strand([[s * 0.0125, y, spine(y) - 0.014], [s * 0.0145, y - 0.005, spine(y)], [s * 0.0125, y - 0.011, spine(y) + 0.014]], 4, 3, 0.0019, M.sinew), 70);
  }
  // Hilt: cross-piece, cord-bound grip, curled machine-tooth pommel.
  put(loft([[0.022, 0.015, 0.038, 0, 0, 3.4], [0.029, 0.018, 0.043, 0, 0, 3.4], [0.037, 0.014, 0.036, 0, 0, 3.4]], 12, 3, M.steel), 35);
  put(loft([[0.036, 0.0105, 0.0145, 0, 0, 2.3], [0.085, 0.012, 0.016, 0, 0.002, 2.3], [0.14, 0.0105, 0.0145, 0, 0, 2.3]], 10, 5, M.leatherDark), 60);
  put(serving([[0, 0.041, 0.001], [0, 0.137, 0.001]], 15, 0.0132, 0.0172, M.ochreCord, [1, 0, 0]), 50);
  put(strand([[0, 0.136, 0], [0, 0.156, 0.002], [0, 0.17, 0.014], [0, 0.164, 0.03]], 8, 8, (v) => [0.0135 * (1 - v * 0.75), 0.013 * (1 - v * 0.7)], M.bone, [1, 0, 0]), 45);
  put(place(stud(0.006, M.verdigrisPale), { at: [-0.0165, 0.03, 0], rot: [0, -Math.PI / 2, 0] }), 25);
  // Slings to the belt.
  for (const y of [0.002, -0.14]) {
    put(strand([[0.006, y, spine(y) - 0.01], [0.026, y + 0.03, -0.006 - y * 0.25], [0.05, y + 0.062, -0.012 - y * 0.62]], 5, 5, () => [0.007, 0.0026], M.leatherDark, [0, 0.5, 0.8]), 50);
  }
}
