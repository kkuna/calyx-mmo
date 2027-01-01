import { boss, mix, ngon, place, shell, smooth, stitches, strand } from './geometry';
import type { Part, SkinFn, SkinnedMeshBuilder, Surface, V3 } from './geometry';
import { buckle, relay, serving, stud } from './body';
import { M } from './palette';
import { B, BOW_AT, BOW_TILT, LEAF, LEAF_DEPTH, SHIELD_AT, SHIELD_HINGE, bowPoint } from './skeleton';

/** Outer leaf width. */
const TIP = 0.098;
/** Half height of the open shield at a distance from its middle line, in metres. */
const half = (x: number): number => 0.238 - 0.62 * x * x - 9.5 * Math.max(0, x - 0.1) ** 3;

/**
 * Kinetic shield: a middle plate and two hinged leaves a side, cut from one machine's shell. Modelled as stowed, with the
 * leaves folded behind the plate. +Y is up when carried and +Z faces outward.
 */
export function buildShield(b: SkinnedMeshBuilder): void {
  const tilt = (p: Part, at: V3): Part => place(p, { at: bowPoint(SHIELD_AT[0] + at[0], SHIELD_AT[1] + at[1], SHIELD_AT[2] + at[2]), rot: [0, 0, BOW_TILT] });
  const put = (p: Part, crease: number, jitter = 0): void => { b.add(tilt(p, [0, 0, 0]), B.shield, crease, jitter); };
  b.occlusionShift = 0.62;

  // Middle plate, bowed like the shell it came from.
  const H = SHIELD_HINGE, bow = (x: number, y: number): number => 0.012 - 1.9 * x * x - 0.16 * y * y;
  put(shell(8, 12, (u, v) => {
    const x = mix(-H, H, u), y = mix(1, -1, v) * (half(x) + 0.014 * (1 - Math.abs(x) / H));
    return [x, y, bow(x, y)];
  }, { thickness: 0.006, face: M.verdigris, back: M.leather, edge: M.brass, edgeU: 0.055, edgeV: 0.022, bead: 1.55, centre: [0, 0, -0.5] }), 34, 0.015);
  // A carved bone keel top and bottom, lashed through the plate.
  for (const s of [-1, 1]) {
    put(shell(4, 8, (u, v) => {
      const w = mix(0.0185, 0.0055, v ** 1.4), x = (u * 2 - 1) * w, y = s * mix(0.055, 0.226, v);
      return [x, y, bow(x, y) + 0.006 + 0.0075 * (1 - (u * 2 - 1) ** 2) * (1 - v * 0.45)];
    }, { thickness: 0.003, face: M.bone, edge: M.boneShade, edgeU: 0.14, edgeV: 0.03, bead: 1.2, centre: [0, 0, -0.5] }), 40);
    for (const y of [0.098, 0.168]) put(serving([[-0.021, s * y, bow(0.021, y) + 0.0075], [0, s * y, bow(0, y) + 0.0172], [0.021, s * y, bow(0.021, y) + 0.0075]], 8, 0.0068, 0.0022, M.oxbloodHide, [0, 1, 0]), 50);
    // Hide let in beside the keel, stitched down.
    for (const e of [-1, 1]) {
      const at = (u: number, v: number): V3 => {
        const x = e * mix(0.026, 0.055, u), y = s * mix(0.05, 0.205 - 0.02 * u, v);
        return [x, y, bow(x, y) + 0.0058];
      };
      put(shell(3, 5, at, { thickness: 0.0026, face: M.oxbloodHide, edge: M.ochreDull, edgeU: 0.1, edgeV: 0.05, bead: 1.4, centre: [0, 0, -0.5] }), 45, 0.02);
      put(stitches((t) => { const p = at(0.5, mix(0.08, 0.92, t)); return [p[0], p[1], p[2] + 0.0028]; }, () => [0, 0, 1], 9, M.sinew), 40);
    }
  }
  // The lens that drinks a blow, in a collar of machine teeth.
  put(place(boss(ngon(12, 0.045), 0.012, 0.16, M.steelDark, M.brass), { at: [0, 0, 0.0155] }), 24);
  for (const p of relay(0.033)) put(place(p, { at: [0, 0, 0.0262] }), 26);
  for (let k = 0; k < 6; k++) {
    const a = (k / 6) * Math.PI * 2 + 0.52;
    put(place(boss([[0.006, -0.009], [0.0045, 0.01], [0, 0.0145], [-0.0045, 0.01], [-0.006, -0.009]], 0.006, 0.3, M.bone), { at: [Math.cos(a) * 0.0465, Math.sin(a) * 0.0465, 0.0205], rot: [0, 0, a - Math.PI / 2] }), 30);
  }
  // Behind: a bar for the fist and a strap for the forearm. Both are let out to the arm when the shield is carried.
  const out = (most: number): SkinFn => (_x, _y, z) => {
    const k = most * smooth(0, -0.027, z - BOW_AT[2] - SHIELD_AT[2]);
    return [[B.shield, 1 - k], [B.bar, k]];
  };
  b.add(tilt(strand([[-0.05, -0.036, 0.004], [-0.05, -0.034, -0.03], [-0.05, 0, -0.037], [-0.05, 0.034, -0.03], [-0.05, 0.036, 0.004]], 7, 14, 0.0068, M.leather), [0, 0, 0]), out(1), 55);
  b.add(tilt(strand([[0.045, -0.062, 0.004], [0.045, -0.058, -0.05], [0.045, 0, -0.082], [0.045, 0.058, -0.05], [0.045, 0.062, 0.004]], 6, 16, () => [0.0115, 0.0026], M.leatherDark, [1, 0, 0]), [0, 0, 0]), out(0.8), 50);
  for (const p of buckle(0.024, 0.03)) put(place(p, { at: [0.045, 0.0615, -0.03], rot: [-Math.PI / 2, 0, 0] }), 40);

  for (const side of [1, -1] as const) for (const outer of [false, true]) {
    const width = outer ? TIP : LEAF, from = outer ? H + LEAF * 0.96 : H;
    const bone = side > 0 ? (outer ? B.leafTipR : B.leafR) : (outer ? B.leafTipL : B.leafL);
    const sink = side < 0 ? 0.0025 : 0;
    // Folded, an inner leaf lies face down behind the plate and the outer one face up behind that.
    const at: V3 = [side * (outer ? H - LEAF : H), 0, -LEAF_DEPTH[outer ? 1 : 0] - sink];
    const fold = (p: Part): Part => tilt(outer ? p : place(p, { rot: [0, Math.PI, 0] }), at);
    const add = (p: Part, crease: number, jitter = 0): void => { b.add(fold(p), bone, crease, jitter); };
    const plate = (x: number, y: number): number => 0.0035 * Math.sin((x / width) * Math.PI) - 0.16 * y * y;
    const tall = (x: number): number => half(from + x) - 0.004;
    const face: Surface = outer ? M.hide : M.verdigris, rim: Surface = outer ? M.leatherDark : M.brass;
    const skin = (lift: number, u0: number, u1: number, v0: number, v1: number) => (u: number, v: number): V3 => {
      const x = mix(u0, u1, u) * width, y = mix(v0, v1, v) * tall(x);
      return [side * x, y, plate(x, y) + lift];
    };
    add(shell(6, 11, skin(0, -0.035, 1, 1, -1), { thickness: 0.0045, face, back: M.hide, edge: rim, edgeU: 0.07, edgeV: 0.022, bead: 1.5, centre: [0, 0, -0.5] }), 34, 0.02);
    if (outer) {
      // Ribs of bone carry the hide out to the rim.
      for (const y of [-0.62, 0, 0.62]) {
        const line = skin(0.0055, 0.1, 0.9, y, y);
        add(strand([line(0, 0), line(0.5, 0), line(1, 0)], 6, 6, (v) => [0.0062 * (1 - 0.45 * v), 0.0032], M.bone, [0, 1, 0]), 45);
        add(place(stud(0.0042), { at: line(0.06, 0) }), 25);
      }
    } else {
      for (const v of [-1, 1]) {
        add(shell(3, 3, skin(0.0044, 0.24, 0.84, v * 0.28, v * 0.8), { thickness: 0.002, face: v > 0 ? M.verdigrisPale : M.oxbloodHide, edge: M.steelDark, edgeU: 0.06, edgeV: 0.05, bead: 1.3, centre: [0, 0, -0.5] }), 32, 0.03);
      }
      for (const v of [-0.88, -0.14, 0.14, 0.88]) add(place(stud(0.0046), { at: skin(0.0046, 0.54, 0.54, v, v)(0, 0) }), 25);
    }
    // Knuckles of the hinge.
    const reach = outer ? 0.14 : 0.19;
    for (const y of [-1, -0.33, 0.33, 1]) add(serving([[0, y * reach - 0.017, 0.001], [0, y * reach + 0.017, 0.001]], 4, 0.0056, 0.0056, M.steelDark, [1, 0, 0]), 40);
  }
  b.occlusionShift = 0;
}
