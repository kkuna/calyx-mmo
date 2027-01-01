import * as THREE from 'three';
import { smooth } from '../geometry';
import { EYE } from '../skeleton';
import { LIMIT } from './traits';
import type { Face } from './traits';

/**
 * Remodels the sculpted face by moving space around it, so lids, lashes, lips and both sides of every texture seam travel
 * together. Nothing moves above the brow wrap, behind the ears or below the throat: headgear, hair and collar fit everyone.
 */

const bell = (x: number, at: number, width: number): number => {
  const d = (x - at) / width;
  return d > 3 || d < -3 ? 0 : Math.exp(-d * d);
};
const lerp = (a: number, b: number, t: number): number => a + (b - a) * t;

/** Landmarks measured on the sculpt. */
const MOUTH = 1.597;
const NOSE = 1.631;
/** Middle of the brow at `t`, 0 by the nose to 1 at the temple. */
const browLine = (t: number): number => (t < 0.63 ? lerp(1.687, 1.6955, smooth(-0.35, 0.63, t)) : lerp(1.6955, 1.6915, (t - 0.63) / 0.37));
const BROW = [0.0145, 0.058] as const;

const TOP = 1.722, BOTTOM = 1.505, BACK = 0.03;

/** Where (x, y, z) in the bind pose goes, given how far it follows the upper lid. Writes three numbers to `out` at `o`. */
export function reshape(face: Face, x: number, y: number, z: number, lid: number, out: Float64Array, o: number): void {
  out[o] = x; out[o + 1] = y; out[o + 2] = z;
  if (y > TOP || y < BOTTOM || z > BACK) return;
  const ax = Math.abs(x), side = x < 0 ? -1 : 1;
  /** Outward is measured from the midline, so both halves mirror. */
  let dx = 0, dy = 0, dz = 0;
  const front = 1 - smooth(-0.05, -0.022, z);
  const ahead = 1 - smooth(-0.015, 0.028, z);

  // Jaw, widest at its angles and leaving the mouth between them alone.
  dx += ax * face.jaw * LIMIT.jaw * smooth(0.016, 0.046, ax) * smooth(1.53, 1.565, y) * (1 - smooth(1.6, 1.655, y)) * ahead;
  // Length is taken up between the eyes and the chin, and given back along the throat.
  if (y < 1.66) dy -= face.length * LIMIT.length * (1.66 - y) * smooth(BOTTOM, 1.56, y) * (1 - smooth(-0.03, BACK, z));

  if (front > 0) {
    const chin = bell(y, 1.567, 0.018) * front;
    dx += ax * face.chin * LIMIT.chin * chin * (1 - smooth(0.022, 0.046, ax));
    dz -= face.chinOut * LIMIT.chinOut * chin * bell(ax, 0, 0.024);

    const bone = face.cheek * LIMIT.cheek * bell(ax, 0.053, 0.019) * bell(y, 1.649, 0.0165) * front;
    dx += bone * 0.75; dz -= bone * 0.55;
    const flesh = face.soft * LIMIT.soft * bell(ax, 0.046, 0.0185) * bell(y, 1.611, 0.021) * front;
    dx += flesh * 0.7; dz -= flesh * 0.65;

    if (ax < 0.03 && y > 1.598 && y < 1.694) {
      const near = (1 - smooth(0.0185, 0.03, ax)) * front;
      dx += ax * face.noseWide * LIMIT.noseWide * near * Math.max(bell(y, NOSE, 0.0155), 0.4 * bell(y, 1.652, 0.014));
      dy -= face.noseLong * LIMIT.noseLong * near * bell(y, NOSE, 0.0145);
      dz -= face.noseOut * LIMIT.noseOut * bell(y, 1.634, 0.0125) * bell(ax, 0, 0.0125) * front;
      dz -= face.bridge * LIMIT.bridge * bell(y, 1.657, 0.0155) * bell(ax, 0, 0.0115) * front;
    }

    dy += face.smile * LIMIT.smile * bell(ax, 0.027, 0.0105) * bell(y, 1.5985, 0.012) * front;
    if (y < 1.63 && y > 1.57) {
      dx += ax * face.mouth * LIMIT.mouth * (1 - smooth(0.026, 0.044, ax)) * bell(y, MOUTH, 0.0175) * front;
      const from = y - MOUTH, within = (1 - smooth(0.02, 0.033, ax)) * (1 - smooth(0.0085, 0.022, Math.abs(from))) * front;
      dy += from * face.lips * LIMIT.lips * within;
      dz -= face.lips * LIMIT.lips * 0.0065 * within * smooth(0, 0.005, Math.abs(from));
    }

    // The eye socket moves as one piece with the globe inside it; see `seatEyes`.
    const ex = ax - EYE[0], ey = y - EYE[1], ez = z - EYE[2], r = Math.hypot(ex, ey * 1.3);
    // Wider than it is high: the brow close above goes its own way.
    const held = (1 - smooth(0.0175, 0.031, r)) * (1 - smooth(-0.042, -0.028, z));
    if (held > 0) {
      const tilt = face.eyeTilt * LIMIT.eyeTilt, size = face.eyeSize * LIMIT.eyeSize;
      const c = Math.cos(tilt) - 1, s = Math.sin(tilt);
      dx += held * (face.eyeGap * LIMIT.eyeGap + ex * (c + size) - ey * s);
      dy += held * (ey * (c + size) + ex * s);
      dz += held * ez * size;
    }
    if (lid > 0 && face.lid !== 0) {
      const a = -face.lid * LIMIT.lid * lid, c = Math.cos(a) - 1, s = Math.sin(a);
      dy += ey * c - ez * s;
      dz += ey * s + ez * c;
    }

    const t = (ax - BROW[0]) / (BROW[1] - BROW[0]), from = y - browLine(Math.max(0, Math.min(1, t)));
    if (from > -0.0125 && from < 0.022 && ax < 0.076) {
      const held = smooth(0.003, 0.012, ax) * (1 - smooth(0.06, 0.076, ax)) * (from < 0 ? smooth(-0.0125, -0.002, from) : 1 - smooth(0.005, 0.022, from)) * front;
      const along = Math.max(0, Math.min(1, t));
      dy += held * (face.brow * LIMIT.brow + face.browTilt * LIMIT.browTilt * (along * 2 - 1) + face.browArch * LIMIT.browArch * (bell(along, 0.62, 0.3) - 0.35) + from * face.browFull * LIMIT.browFull);
      dx += held * face.browGap * LIMIT.browGap * (1 - along);
      dz -= held * face.ridge * LIMIT.ridge;
    }
  }
  out[o] = x + side * dx; out[o + 1] = y + dy; out[o + 2] = z + dz;
}

/**
 * The same head on another face. Shares everything but shape with `source`, down to which part of it is being drawn.
 * `aRest` keeps where each point was, for what is painted on.
 */
export function remodel(source: THREE.BufferGeometry, face: Face, lidBone: number): THREE.BufferGeometry {
  const position = source.getAttribute('position'), normal = source.getAttribute('normal');
  const bones = source.getAttribute('skinIndex'), weights = source.getAttribute('skinWeight');
  const n = position.count, moved = new Float32Array(n * 3), turned = new Float32Array(n * 3), rest = new Float32Array(n * 3);
  const at = new Float64Array(12), H = 2e-4;
  for (let i = 0; i < n; i++) {
    const x = position.getX(i), y = position.getY(i), z = position.getZ(i), o = i * 3;
    const nx = normal.getX(i), ny = normal.getY(i), nz = normal.getZ(i);
    rest[o] = x; rest[o + 1] = y; rest[o + 2] = z;
    let lid = 0;
    for (let k = 0; k < 4; k++) if (bones.getComponent(i, k) === lidBone) lid += weights.getComponent(i, k);
    reshape(face, x, y, z, lid, at, 0);
    moved[o] = at[0]!; moved[o + 1] = at[1]!; moved[o + 2] = at[2]!;
    if (at[0] === x && at[1] === y && at[2] === z) {
      turned[o] = nx; turned[o + 1] = ny; turned[o + 2] = nz;
      continue;
    }
    // How the space around the point is stretched says how its normal turns: by the cofactors of the gradient.
    reshape(face, x + H, y, z, lid, at, 3);
    reshape(face, x, y + H, z, lid, at, 6);
    reshape(face, x, y, z + H, lid, at, 9);
    const a = at[3]! - at[0]!, b = at[4]! - at[1]!, c = at[5]! - at[2]!;
    const d = at[6]! - at[0]!, e = at[7]! - at[1]!, f = at[8]! - at[2]!;
    const g = at[9]! - at[0]!, h = at[10]! - at[1]!, k = at[11]! - at[2]!;
    const tx = (e * k - f * h) * nx + (h * c - k * b) * ny + (b * f - c * e) * nz;
    const ty = (f * g - d * k) * nx + (k * a - g * c) * ny + (c * d - a * f) * nz;
    const tz = (d * h - e * g) * nx + (g * b - h * a) * ny + (a * e - b * d) * nz;
    const l = Math.hypot(tx, ty, tz) || 1;
    turned[o] = tx / l; turned[o + 1] = ty / l; turned[o + 2] = tz / l;
  }
  const geometry = new THREE.BufferGeometry();
  for (const [name, attribute] of Object.entries(source.attributes)) geometry.setAttribute(name, attribute);
  geometry.setAttribute('position', new THREE.BufferAttribute(moved, 3));
  geometry.setAttribute('normal', new THREE.BufferAttribute(turned, 3));
  geometry.setAttribute('aRest', new THREE.BufferAttribute(rest, 3));
  geometry.setIndex(source.index);
  // One object, so whoever chooses a lighter version of the source chooses it here too.
  geometry.drawRange = source.drawRange;
  return geometry;
}

/** Frees only what `remodel` made: disposing a geometry takes all its buffers with it, the shared ones included. */
export function discard(geometry: THREE.BufferGeometry, source: THREE.BufferGeometry): void {
  for (const [name, attribute] of Object.entries(source.attributes)) if (geometry.getAttribute(name) === attribute) geometry.deleteAttribute(name);
  geometry.setIndex(null);
  geometry.dispose();
}

/** Moves the gaze bones with their sockets. Returns what puts them back. */
export function seatEyes(left: THREE.Object3D | undefined, right: THREE.Object3D | undefined, face: Face): () => void {
  const gap = face.eyeGap * LIMIT.eyeGap, size = 1 + face.eyeSize * LIMIT.eyeSize;
  const seat = (bone: THREE.Object3D | undefined, by: number, scale: number): void => {
    if (!bone) return;
    bone.position.x += by;
    bone.scale.multiplyScalar(scale);
  };
  seat(left, -gap, size);
  seat(right, gap, size);
  return () => { seat(left, gap, 1 / size); seat(right, -gap, 1 / size); };
}
