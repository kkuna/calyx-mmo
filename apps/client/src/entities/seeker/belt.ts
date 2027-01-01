import { boss, loft, mix, ngon, place, shell, smooth, stitches, strand, superellipse } from './geometry';
import type { CellSurface, Part, SkinnedMeshBuilder, Surface, V3 } from './geometry';
import { TAU, blend, buckle, bump, deg, facing, onTorso, pouch, skirtSkin, stud } from './body';
import { M } from './palette';
import { B } from './skeleton';

const hips = blend([B.hips, 1]);

/** Working kit shared by every outfit: tunic skirts, belts, pouches, tool roll and rope. */
export function buildBelt(b: SkinnedMeshBuilder): void {
  skirts(b);
  belts(b);
  kit(b);
}

/** Point on the flared skirt line at a torso angle, `drop` 0 at the waist to 1 at full length. */
function onSkirt(thetaDeg: number, y: number, lift: number, flare: number): V3 {
  const v = smooth(1.0, 0.66, y);
  const [x, z] = superellipse(deg(thetaDeg), mix(0.164, 0.172 + flare, v) + lift, mix(0.118, 0.13 + flare, v) + lift, 2.3);
  return [x, y, 0.013 + z + 0.012 * bump(Math.abs(thetaDeg - 90), 32, 26) * bump(y, 0.91, 0.06)];
}

function skirts(b: SkinnedMeshBuilder): void {
  // Wool tunic, vented at the sides and behind; pleats open toward a worn hem.
  const cloth = (from: number, to: number, bottom: number, wave: number): void => {
    b.add(shell(11, 6, (u, v) => {
      const a = mix(from, to, u), y = mix(1.0, bottom + 0.012 * Math.sin(u * 9 + wave) + 0.007 * Math.sin(u * 23), v);
      return onSkirt(a, y, 0.001 + 0.0085 * v * Math.cos(u * TAU * 2.5 + wave), 0.032);
    }, { thickness: 0.0045, face: (_i, j) => (j > 3 ? M.tealDeep : M.teal), back: M.tealDeep, edge: M.ochreDull, edgeU: 0.02, edgeV: 0.03, bead: 1.25, centre: [0, 0.85, 0.01] }), skirtSkin, 58);
  };
  cloth(92, 176, 0.765, 0.3);
  cloth(4, 88, 0.785, 1.7);
  cloth(184, 268, 0.79, 2.6);
  cloth(272, 356, 0.81, 0.9);

  // Leather tassets of uneven length lapped over it: two behind, two before.
  const tasset = (from: number, to: number, top: number, bottom: number, tip: number, face: CellSurface, edge: Surface, marks: number): void => {
    const at = (u: number, v: number): V3 => {
      const s = u * 2 - 1, c = (from + to) / 2;
      const a = c + ((to - from) / 2) * s * (1 - 0.14 * v), y = mix(top, bottom - tip * (1 - Math.abs(s)), v);
      return onSkirt(a, y, 0.0115 + 0.004 * Math.sin(v * Math.PI) + 0.003 * (1 - s * s), 0.04);
    };
    b.add(shell(7, 6, at, { thickness: 0.0055, face, back: M.leatherDark, edge, edgeU: 0.055, edgeV: 0.045, bead: 1.6, centre: [0, 0.85, 0.01] }), skirtSkin, 48, 0.02);
    const out = (p: V3): V3 => [p[0], 0.1, p[2] * 1.5];
    for (const u of [0.13, 0.87]) b.add(stitches((t) => { const p = at(u, mix(0.12, 0.9, t)), n = out(p), l = Math.hypot(...n); return [p[0] + (n[0] / l) * 0.0062, p[1], p[2] + (n[2] / l) * 0.0062]; }, out, 12, M.sinew, 0.008, 0.0015), skirtSkin, 40);
    // Small bone tallies, one for each relay walked.
    for (let k = 0; k < marks; k++) {
      const s = marks === 1 ? 0 : k / (marks - 1) - 0.5, p = at(0.5 + s * 0.44, 0.74 + 0.13 * (0.5 - Math.abs(s))), n = out(p), l = Math.hypot(...n);
      b.add(place(boss([[0, 0.014], [0.0052, 0.006], [0.004, -0.013], [-0.004, -0.013], [-0.0052, 0.006]], 0.0035, 0.3, k % 2 ? M.boneShade : M.bone),
        { at: [p[0] + (n[0] / l) * 0.0055, p[1], p[2] + (n[2] / l) * 0.0055], rot: [0, Math.atan2(n[0], n[2]), 0] }), skirtSkin, 30);
    }
  };
  tasset(97, 148, 0.985, 0.735, 0.04, M.leather, M.ochreDull, 5);
  tasset(34, 84, 0.985, 0.775, 0.03, M.oxbloodHide, M.ochreDull, 3);
  tasset(208, 256, 0.985, 0.765, 0.035, M.leather, M.leatherLight, 3);
  tasset(284, 326, 0.985, 0.8, 0.03, M.oxbloodHide, M.ochreDull, 0);
}

function belts(b: SkinnedMeshBuilder): void {
  // Ochre sash twisted beneath the main belt.
  b.add(shell(30, 4, (u, v) => {
    const t = u * TAU, y = 1.062 - v * 0.06;
    return onTorso(t, y, 0.014 + 0.007 * Math.sin(v * Math.PI) + 0.0024 * Math.sin(v * 15 + t * 5));
  }, { thickness: 0.004, closedU: true, lean: true, face: (i) => ((i >> 2) % 4 === 2 ? M.ochreDull : M.ochre), centre: [0, 1.03, 0] }), hips, 62);
  // Main belt, studded, with bone keepers.
  b.add(shell(30, 4, (u, v) => onTorso(u * TAU, mix(1.036, 0.99, v), 0.026), {
    thickness: 0.007, closedU: true, lean: true, face: M.leatherDark, edge: M.leatherLight, edgeV: 0.13, bead: 1.3, centre: [0, 1.01, 0],
  }), hips, 42, 0.02);
  for (let k = 0; k < 18; k++) {
    const a = k * 20 + 10;
    if (Math.abs(a - 270) < 22) continue;
    b.add(place(stud(0.0046, k % 3 ? M.brass : M.steel), { at: onTorso(deg(a), 1.013, 0.0325), rot: [0, facing(a), 0] }), hips, 25);
  }
  // Slung belt, dropping to the right hip.
  b.add(shell(30, 4, (u, v) => {
    const t = u * TAU;
    return onTorso(t, 0.976 - 0.034 * Math.cos(t) - v * 0.03, 0.036);
  }, { thickness: 0.006, closedU: true, lean: true, face: M.leather, edge: M.leatherDark, edgeV: 0.16, bead: 1.25, centre: [0, 0.96, 0] }), hips, 42, 0.02);
  for (const p of buckle(0.03, 0.04, M.steel)) b.add(place(p, { at: onTorso(deg(306), 0.941, 0.0435), rot: [0, facing(306), -0.14] }), hips, 40);

  // Buckle: a carved bone seed in a brass husk, the settlement's sign.
  const at = onTorso(deg(270), 1.013, 0.034), rot: V3 = [0, Math.PI, 0];
  b.add(place(boss([[-0.036, 0.022], [0, 0.03], [0.036, 0.022], [0.046, 0], [0.03, -0.026], [0, -0.036], [-0.03, -0.026], [-0.046, 0]], 0.009, 0.18, M.brass, M.steelDark), { at, rot }), hips, 24);
  b.add(place(boss([[0, 0.021], [0.0125, 0], [0, -0.025], [-0.0125, 0]], 0.0085, 0.4, M.bone), { at: [at[0], at[1], at[2] - 0.0075], rot }), hips, 24);
  for (const s of [-1, 1]) b.add(place(boss(ngon(5, 0.0055), 0.004, 0.3, M.verdigris), { at: [s * 0.026, at[1] - 0.001, at[2] - 0.0085], rot }), hips, 24);
}

function kit(b: SkinnedMeshBuilder): void {
  const hang = (parts: Part[], thetaDeg: number, y: number, lift: number, skin: number, tilt = 0, crease = 48): void => {
    for (const p of parts) b.add(place(p, { at: onTorso(deg(thetaDeg), y, lift), rot: [0, facing(thetaDeg), tilt] }), skin, crease, 0.02);
  };
  // Swinging pouch on the right hip, saddle pouch behind it, a pair of small ones at the left.
  hang(pouch(0.041, 0.1, 0.025, M.leather, M.leatherDark, M.leatherLight), 6, 0.945, 0.07, B.pouch);
  const saddle = pouch(0.056, 0.112, 0.03, M.hide, M.leather, M.leatherDark);
  hang(saddle, 52, 0.968, 0.073, B.hips, 0.07);
  hang([
    stitches((t) => [mix(-0.046, 0.046, t), -0.05 - 0.019 * (1 - (t * 2 - 1) ** 2), 0.0405], () => [0, 0, 1], 11, M.sinew, 0.007, 0.0015),
    boss([[0, 0.012], [0.0075, 0], [0, -0.014], [-0.0075, 0]], 0.006, 0.35, M.verdigrisPale),
  ].map((p, i) => (i ? place(p, { at: [0, -0.026, 0.036] }) : p)), 52, 0.968, 0.073, B.hips, 0.07, 35);
  hang(pouch(0.03, 0.068, 0.02, M.leatherDark, M.oxbloodHide, M.ochreDull), 226, 0.968, 0.061, B.hips, -0.05);
  hang(pouch(0.026, 0.06, 0.018, M.leather, M.leatherDark, M.leatherLight), 322, 0.958, 0.058, B.hips, 0.05);

  // Canvas tool roll buckled across the small of the back.
  const roll: V3 = [-0.012, 0.963, 0.181], tilt = 0.09;
  const canvas = loft([[-0.087, 0.006, 0.006, 0, 0, 2], [-0.086, 0.029, 0.027, 0, 0, 2], [-0.05, 0.0325, 0.0305, 0, 0, 2], [0, 0.031, 0.029, 0, 0, 2], [0.05, 0.0325, 0.0305, 0, 0, 2], [0.086, 0.029, 0.027, 0, 0, 2], [0.087, 0.006, 0.006, 0, 0, 2]],
    14, 14, (_i, j) => (j < 1 || j > 12 ? M.linen : M.ochre), (t, y) => 1 + 0.03 * Math.sin(t * 5 + y * 30) - 0.1 * bump(Math.abs(y), 0.046, 0.012));
  b.add(place(canvas, { at: roll, rot: [0, 0, Math.PI / 2 + tilt] }), B.hips, 55);
  // The rolled edge showing as a spiral at each end, and the flap's free lip.
  for (const s of [-1, 1]) {
    const path: V3[] = [];
    for (let i = 0; i <= 18; i++) { const a = (i / 18) * TAU * 2.1, r = 0.0045 + (i / 18) * 0.019; path.push([s * 0.0875, Math.cos(a) * r, Math.sin(a) * r]); }
    b.add(place(strand(path, 3, 18, () => [0.0022, 0.0022], M.ochreDull), { at: roll, rot: [0, 0, tilt] }), B.hips, 60);
    const r = 0.0312;
    b.add(place(shell(16, 1, (u, v) => [s * 0.046 + (v - 0.5) * 0.015, Math.cos(u * TAU) * r, Math.sin(u * TAU) * r * 0.95], { thickness: 0.0045, closedU: true, lean: true, face: M.leatherDark, centre: [s * 0.046, 0, 0] }), { at: roll, rot: [0, 0, tilt] }), B.hips, 45);
    for (const p of buckle(0.02, 0.023)) b.add(place(place(p, { rot: [0, 0, Math.PI / 2] }), { at: [roll[0] + s * 0.046, roll[1] + s * 0.046 * tilt + 0.004, roll[2] + 0.034], rot: [-0.08, 0, 0] }), B.hips, 40);
    // Carried on two hangers from the main belt.
    b.add(strand([[roll[0] + s * 0.046, 1.03, 0.138], [roll[0] + s * 0.046, 1.012, 0.152], [roll[0] + s * 0.046, roll[1] + 0.03, roll[2] - 0.004]], 6, 5, () => [0.0075, 0.0028], M.leatherDark, [1, 0, 0]), B.hips, 45);
  }
  b.add(place(shell(10, 1, (u, v) => [mix(-0.078, 0.078, u), 0.012 - v * 0.013, 0.0315 + 0.002 * Math.sin(u * 11)], { thickness: 0.003, face: M.ochreDull, centre: [0, 0, 0] }), { at: roll, rot: [0, 0, tilt] }), B.hips, 50);

  // Climbing rope: hanging loops gathered by three turns.
  const top: V3 = [-0.15, 0.985, 0.108];
  for (let k = 0; k < 5; k++) {
    const w = 0.03 + 0.0042 * k, drop = 0.2 + 0.018 * ((k * 3) % 5), z = (k - 2) * 0.0085;
    const path: V3[] = [];
    for (let i = 0; i <= 14; i++) {
      const a = (i / 14) * TAU, narrow = mix(0.32, 1, smooth(0, 0.55, (1 - Math.cos(a)) / 2));
      // Loops hang in a plane turned to face back and left.
      const across = Math.sin(a) * w * narrow, out = z + 0.006 * Math.sin(a * 2 + k);
      path.push([top[0] - 0.012 + across * 0.72 - out * 0.7 - 0.02 * (1 - Math.cos(a)) * 0.5, top[1] - (drop * (1 - Math.cos(a))) / 2, top[2] + 0.018 + across * 0.69 + out * 0.72]);
    }
    b.add(strand(path, 5, 18, 0.0055, k === 3 ? M.hide : M.hemp), B.rope, 70);
  }
  for (let k = 0; k < 4; k++) {
    const path: V3[] = [];
    for (let i = 0; i <= 10; i++) { const a = (i / 10) * TAU; path.push([top[0] - 0.014 + Math.cos(a) * 0.021, top[1] - 0.034 - k * 0.0095 + 0.003 * Math.sin(a + k), top[2] + 0.018 + Math.sin(a) * 0.0235]); }
    b.add(strand(path, 5, 10, 0.0056, M.hemp), B.rope, 70);
  }
  b.add(strand([[top[0] + 0.022, 1.005, top[2] - 0.006], [top[0] - 0.012, 1.0, top[2] + 0.02], [top[0] - 0.018, 0.968, top[2] + 0.02]], 6, 6, () => [0.009, 0.0032], M.leatherDark, [0.7, 0, -0.7]), B.rope, 45);

  // Salvaged charge phials in a stitched sleeve, front of the right hip.
  for (const k of [0, 1]) {
    const a = 336 + k * 13, p = onTorso(deg(a), 0.962, 0.056);
    b.add(place(loft([[-0.042, 0.009, 0.009, 0, 0, 2], [-0.038, 0.0125, 0.0125, 0, 0, 2], [0.036, 0.0125, 0.0125, 0, 0, 2], [0.043, 0.008, 0.008, 0, 0, 2]], 9, 9,
      (_i, j) => (j === 6 ? M.glowSoft : j < 1 || j > 7 ? M.brass : j > 5 ? M.steelDark : M.leatherDark)), { at: p }), hips, 38);
  }
}
