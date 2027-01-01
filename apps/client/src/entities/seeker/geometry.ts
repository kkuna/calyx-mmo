import * as THREE from 'three';

/**
 * Tiny modelling kit for the Seeker.
 *
 * Every primitive is an indexed, *closed* polygon solid, so winding can be fixed automatically from
 * its signed volume (mirroring and arbitrary parametrisations "just work"). Parts are accumulated
 * into one skinned, vertex-coloured BufferGeometry. All of this runs once, at construction.
 */

export type V3 = [number, number, number];

/** What a surface is made of; selects grain, bump and wear in the body shader. */
export const KIND = { plain: 0, leather: 1, cloth: 2, metal: 3, hair: 4, skin: 5, bone: 6, cord: 7 } as const;
export type Kind = (typeof KIND)[keyof typeof KIND];

export interface Surface {
  readonly r: number;
  readonly g: number;
  readonly b: number;
  readonly metal: number;
  readonly rough: number;
  /** HDR emissive multiplier of the base colour (values > 1 feed the bloom pass). */
  readonly glow: number;
  readonly kind: Kind;
}

export function surface(hex: number, kind: Kind, rough: number, metal = 0, glow = 0): Surface {
  const c = new THREE.Color(hex);
  return { r: c.r, g: c.g, b: c.b, metal, rough, glow, kind };
}

export interface Part {
  pos: number[];
  tri: number[];
  /** One surface per triangle. */
  mat: Surface[];
  /** Two values per triangle corner, in metres along and across the part, so grain keeps its scale. */
  uv: number[];
  /** Not a closed solid: its winding is already right and must not be judged by volume. */
  open?: boolean;
}

export type SkinWeights = ReadonlyArray<readonly [bone: number, weight: number]>;
export type SkinFn = (x: number, y: number, z: number) => SkinWeights;

export const clamp = (x: number, a: number, b: number): number => (x < a ? a : x > b ? b : x);
export const mix = (a: number, b: number, t: number): number => a + (b - a) * t;
export const smooth = (a: number, b: number, x: number): number => {
  const t = clamp((x - a) / (b - a), 0, 1);
  return t * t * (3 - 2 * t);
};

/** Piecewise Catmull-Rom interpolation through keyed values: [t, ...values]. */
export function spline(keys: ReadonlyArray<readonly number[]>, t: number): number[] {
  const last = keys.length - 1;
  let i = 0;
  while (i < last - 1 && t > keys[i + 1]![0]!) i++;
  const k1 = keys[i]!;
  const k2 = keys[i + 1]!;
  const k0 = keys[Math.max(0, i - 1)]!;
  const k3 = keys[Math.min(last, i + 2)]!;
  const span = k2[0]! - k1[0]! || 1;
  const s = clamp((t - k1[0]!) / span, 0, 1);
  const s2 = s * s;
  const s3 = s2 * s;
  const out: number[] = [];
  for (let c = 1; c < k1.length; c++) {
    const m1 = i === 0 ? k2[c]! - k1[c]! : ((k2[c]! - k0[c]!) / (k2[0]! - k0[0]! || 1)) * span;
    const m2 = i + 2 > last ? k2[c]! - k1[c]! : ((k3[c]! - k1[c]!) / (k3[0]! - k1[0]! || 1)) * span;
    out.push(
      (2 * s3 - 3 * s2 + 1) * k1[c]! + (s3 - 2 * s2 + s) * m1 + (-2 * s3 + 3 * s2) * k2[c]! + (s3 - s2) * m2,
    );
  }
  return out;
}

/** Point on a superellipse; theta 0 = +X, PI/2 = +Z. n = 2 is an ellipse, larger is boxier. */
export function superellipse(theta: number, rx: number, rz: number, n: number): [number, number] {
  const c = Math.cos(theta);
  const s = Math.sin(theta);
  return [
    rx * Math.sign(c) * Math.pow(Math.abs(c), 2 / n),
    rz * Math.sign(s) * Math.pow(Math.abs(s), 2 / n),
  ];
}

/** Reverse every triangle, carrying its texture coordinates along. */
function flip(part: Part): Part {
  const { tri, uv } = part;
  for (let i = 0; i < tri.length; i += 3) {
    const t = tri[i + 1]!;
    tri[i + 1] = tri[i + 2]!;
    tri[i + 2] = t;
    const o = i * 2, u = uv[o + 2]!, v = uv[o + 3]!;
    uv[o + 2] = uv[o + 4]!; uv[o + 3] = uv[o + 5]!;
    uv[o + 4] = u; uv[o + 5] = v;
  }
  return part;
}

function orientOutward(part: Part): Part {
  const { pos, tri } = part;
  let volume = 0;
  for (let i = 0; i < tri.length; i += 3) {
    const a = tri[i]! * 3;
    const b = tri[i + 1]! * 3;
    const c = tri[i + 2]! * 3;
    const ax = pos[a]!, ay = pos[a + 1]!, az = pos[a + 2]!;
    const bx = pos[b]!, by = pos[b + 1]!, bz = pos[b + 2]!;
    const cx = pos[c]!, cy = pos[c + 1]!, cz = pos[c + 2]!;
    volume += ax * (by * cz - bz * cy) + ay * (bz * cx - bx * cz) + az * (bx * cy - by * cx);
  }
  return volume < 0 ? flip(part) : part;
}

export type CellSurface = Surface | ((i: number, j: number) => Surface);
const cell = (m: CellSurface, i: number, j: number): Surface => (typeof m === 'function' ? m(i, j) : m);

const gap = (pos: readonly number[], a: number, b: number): number =>
  Math.hypot(pos[a * 3]! - pos[b * 3]!, pos[a * 3 + 1]! - pos[b * 3 + 1]!, pos[a * 3 + 2]! - pos[b * 3 + 2]!);

const sub = (a: V3, b: V3): V3 => [a[0] - b[0], a[1] - b[1], a[2] - b[2]];

/** Closed tube: `ring(v, theta)` for v in 0..1, capped at both ends. */
export function tube(
  segments: number,
  rows: number,
  ring: (v: number, theta: number) => V3,
  mat: CellSurface,
): Part {
  const part: Part = { pos: [], tri: [], mat: [], uv: [] };
  for (let j = 0; j <= rows; j++) {
    for (let i = 0; i < segments; i++) part.pos.push(...ring(j / rows, (i / segments) * Math.PI * 2));
  }
  // Widest girth and mean length give one undistorted scale for the whole part.
  let girth = 0, length = 0;
  for (let j = 0; j <= rows; j++) {
    let g = 0;
    for (let i = 0; i < segments; i++) g += gap(part.pos, j * segments + i, j * segments + ((i + 1) % segments));
    girth = Math.max(girth, g);
    if (j > 0) for (let i = 0; i < segments; i += 2) length += gap(part.pos, j * segments + i, (j - 1) * segments + i) / Math.ceil(segments / 2);
  }
  const du = girth / segments, dv = length / rows;
  for (let j = 0; j < rows; j++) {
    for (let i = 0; i < segments; i++) {
      const i1 = (i + 1) % segments;
      const a = j * segments + i, b = j * segments + i1;
      const c = a + segments, d = b + segments;
      const m = cell(mat, i, j);
      part.tri.push(a, c, b, b, c, d);
      part.mat.push(m, m);
      const u0 = i * du, u1 = u0 + du, v0 = j * dv, v1 = v0 + dv;
      part.uv.push(u0, v0, u0, v1, u1, v0, u1, v0, u0, v1, u1, v1);
    }
  }
  for (const j of [0, rows]) {
    let x = 0, y = 0, z = 0;
    for (let i = 0; i < segments; i++) {
      const k = (j * segments + i) * 3;
      x += part.pos[k]!; y += part.pos[k + 1]!; z += part.pos[k + 2]!;
    }
    const centre = part.pos.length / 3;
    part.pos.push(x / segments, y / segments, z / segments);
    for (let i = 0; i < segments; i++) {
      const a = j * segments + i, b = j * segments + ((i + 1) % segments);
      if (j === 0) part.tri.push(centre, a, b);
      else part.tri.push(centre, b, a);
      part.mat.push(cell(mat, i, j === 0 ? 0 : rows - 1));
      const r = du * segments * 0.16, t0 = (i / segments) * Math.PI * 2, t1 = ((i + 1) / segments) * Math.PI * 2;
      const e0 = [Math.cos(t0) * r, Math.sin(t0) * r], e1 = [Math.cos(t1) * r, Math.sin(t1) * r];
      part.uv.push(0, 0, ...(j === 0 ? [...e0, ...e1] : [...e1, ...e0]));
    }
  }
  return orientOutward(part);
}

/** Vertical loft through keyed rings [y, rx, rz, cx, cz, n], spline interpolated. */
export function loft(
  rings: ReadonlyArray<readonly number[]>,
  segments: number,
  rows: number,
  mat: CellSurface,
  warp?: (theta: number, y: number) => number,
): Part {
  const first = rings[0]![0]!;
  const last = rings[rings.length - 1]![0]!;
  // Spline wants ascending keys.
  const keys = first < last ? rings : [...rings].reverse();
  return tube(
    segments,
    rows,
    (v, theta) => {
      const y = mix(first, last, v);
      const [rx, rz, cx, cz, n] = spline(keys, y) as [number, number, number, number, number];
      const [x, z] = superellipse(theta, Math.max(rx, 0.002), Math.max(rz, 0.002), n);
      const k = warp ? warp(theta, y) : 1;
      return [cx + x * k, y, cz + z * k];
    },
    mat,
  );
}

/** Tube swept along a keyed path [t, x, y, z, ra, rb]; `ra` lies along `side`, `rb` across it. */
export function sweep(
  keys: ReadonlyArray<readonly number[]>,
  segments: number,
  rows: number,
  side: V3,
  mat: CellSurface,
  n = 2,
): Part {
  const T = new THREE.Vector3(), S = new THREE.Vector3(), N = new THREE.Vector3();
  return tube(
    segments,
    rows,
    (v, theta) => {
      const p = spline(keys, v);
      const e = 0.004;
      const a = spline(keys, Math.max(0, v - e));
      const b = spline(keys, Math.min(1, v + e));
      T.set(b[0]! - a[0]!, b[1]! - a[1]!, b[2]! - a[2]!).normalize();
      N.crossVectors(T, S.set(...side)).normalize();
      S.crossVectors(N, T).normalize();
      const [ca, cb] = superellipse(theta, Math.max(p[3]!, 0.0012), Math.max(p[4]!, 0.0012), n);
      return [
        p[0]! + S.x * ca + N.x * cb,
        p[1]! + S.y * ca + N.y * cb,
        p[2]! + S.z * ca + N.z * cb,
      ];
    },
    mat,
  );
}

/**
 * Tube along a free path with a rotation-minimising frame: cords, rope coils and hair locks.
 * `size(v)` returns the half-width along the frame's side and across it; `side` seeds that frame.
 */
export function strand(
  path: ReadonlyArray<V3>,
  segments: number,
  rows: number,
  size: number | ((v: number) => readonly [number, number]),
  mat: CellSurface,
  side?: V3,
): Part {
  const keys = path.map((p, i) => [i / (path.length - 1), ...p]);
  const at: THREE.Vector3[] = [], S: THREE.Vector3[] = [], N: THREE.Vector3[] = [];
  for (let j = 0; j <= rows; j++) at.push(new THREE.Vector3(...(spline(keys, j / rows) as V3)));
  const T = new THREE.Vector3();
  for (let j = 0; j <= rows; j++) {
    T.subVectors(at[Math.min(rows, j + 1)]!, at[Math.max(0, j - 1)]!).normalize();
    const s = j > 0 ? S[j - 1]!.clone()
      : side ? new THREE.Vector3(...side) : Math.abs(T.y) < 0.9 ? new THREE.Vector3(0, 1, 0) : new THREE.Vector3(1, 0, 0);
    s.addScaledVector(T, -s.dot(T)).normalize();
    S.push(s);
    N.push(new THREE.Vector3().crossVectors(T, s));
  }
  return tube(segments, rows, (v, theta) => {
    const j = Math.round(v * rows);
    const [ra, rb] = typeof size === 'number' ? [size, size] : size(v);
    const a = Math.cos(theta) * Math.max(ra, 0.0008), b = Math.sin(theta) * Math.max(rb, 0.0008);
    const p = at[j]!, s = S[j]!, n = N[j]!;
    return [p.x + s.x * a + n.x * b, p.y + s.y * a + n.y * b, p.z + s.z * a + n.z * b];
  }, mat);
}

/** A run of raised stitches along `path(t)`; `out(p)` is the surface normal beneath them. */
export function stitches(path: (t: number) => V3, out: (p: V3) => V3, count: number, mat: Surface, length = 0.007, width = 0.0016): Part {
  const part: Part = { pos: [], tri: [], mat: [], uv: [] };
  const T = new THREE.Vector3(), N = new THREE.Vector3(), W = new THREE.Vector3();
  for (let k = 0; k < count; k++) {
    const t = (k + 0.5) / count;
    const p = path(t), a = path(Math.max(0, t - 0.01)), b = path(Math.min(1, t + 0.01));
    T.set(b[0] - a[0], b[1] - a[1], b[2] - a[2]).normalize();
    N.set(...out(p)).normalize();
    W.crossVectors(T, N).normalize();
    const o = part.pos.length / 3;
    const put = (l: number, w: number, h: number): void => {
      part.pos.push(p[0] + T.x * l + W.x * w + N.x * h, p[1] + T.y * l + W.y * w + N.y * h, p[2] + T.z * l + W.z * w + N.z * h);
    };
    const l = length / 2;
    put(-l, -width, 0); put(l, -width, 0); put(l, width, 0); put(-l, width, 0);
    put(-l * 0.6, 0, width * 1.3); put(l * 0.6, 0, width * 1.3);
    for (const f of [[0, 1, 5], [0, 5, 4], [2, 3, 4], [2, 4, 5], [1, 2, 5], [3, 0, 4]] as const) {
      part.tri.push(o + f[0], o + f[1], o + f[2]);
      part.mat.push(mat);
      part.uv.push(0, 0, 0, 0, 0, 0);
    }
  }
  // Open underneath, so outward is decided by the first ridge rather than by volume.
  const q = (i: number): THREE.Vector3 => new THREE.Vector3(part.pos[i * 3], part.pos[i * 3 + 1], part.pos[i * 3 + 2]);
  const face = q(1).sub(q(0)).cross(q(5).sub(q(0)));
  part.open = true;
  return face.dot(new THREE.Vector3(...out(path(0.5 / count)))) < 0 ? flip(part) : part;
}

export interface ShellOptions {
  thickness: number;
  face: CellSurface;
  back?: Surface;
  /** Border cells use this surface (copper edging, gold hem…). */
  edge?: Surface;
  /** Width of that border as a fraction of the u / v extent. */
  edgeU?: number;
  edgeV?: number;
  /** Extra height of the border bead relative to `thickness`. */
  bead?: number;
  closedU?: boolean;
  /** Leave the v = 1 end free of edging. */
  openEnd?: boolean;
  /** Omit the inner face of plates that lie against the body and can never be seen from behind. */
  lean?: boolean;
  /** Thickness is always added away from this point. */
  centre?: V3;
}

/**
 * A curved plate / garment: surface point function over (u, v) in 0..1, given thickness and an
 * optional raised edge bead. Always a closed solid, so silhouettes and shadows have real body.
 */
export function shell(
  nu: number,
  nv: number,
  fn: (u: number, v: number) => V3,
  o: ShellOptions,
): Part {
  const closed = o.closedU === true;
  const edged = o.edge !== undefined;
  const eu = o.edgeU ?? 0.06;
  const ev = o.edgeV ?? 0.06;
  const param = (i: number, n: number, e: number, wrap: boolean): number => {
    if (!edged || wrap || n < 3) return i / n;
    if (i === 0) return 0;
    if (i === n) return 1;
    return e + ((1 - 2 * e) * (i - 1)) / (n - 2);
  };
  const cols = closed ? nu : nu + 1;
  const P: V3[] = [];
  for (let j = 0; j <= nv; j++) {
    for (let i = 0; i < cols; i++) P.push(fn(param(i, nu, eu, closed), param(j, nv, ev, false)));
  }
  const at = (i: number, j: number): V3 => {
    const ii = closed ? (i + nu) % nu : clamp(i, 0, nu);
    return P[clamp(j, 0, nv) * cols + ii]!;
  };
  const part: Part = { pos: [], tri: [], mat: [], uv: [] };
  const du = new THREE.Vector3(), dv = new THREE.Vector3(), nn = new THREE.Vector3();
  const normalAt = (i: number, j: number): void => {
    const a = at(i - 1, j), b = at(i + 1, j), c = at(i, j - 1), d = at(i, j + 1);
    du.set(b[0] - a[0], b[1] - a[1], b[2] - a[2]);
    dv.set(d[0] - c[0], d[1] - c[1], d[2] - c[2]);
    nn.crossVectors(du, dv).normalize();
  };
  let facing = 0;
  if (o.centre) {
    for (let j = 0; j <= nv; j++) {
      for (let i = 0; i < cols; i++) {
        const p = at(i, j);
        normalAt(i, j);
        facing += nn.x * (p[0] - o.centre[0]) + nn.y * (p[1] - o.centre[1]) + nn.z * (p[2] - o.centre[2]);
      }
    }
  }
  const sign = facing < 0 ? -1 : 1;
  const under: number[] = [];
  for (let j = 0; j <= nv; j++) {
    for (let i = 0; i < cols; i++) {
      const p = at(i, j);
      normalAt(i, j);
      const ring = Math.min(closed ? 9 : Math.min(i, nu - i), Math.min(j, nv - j));
      const h = !edged ? 1 : ring === 0 ? 0.75 : ring === 1 ? (o.bead ?? 1.5) : 1;
      const t = o.thickness * h * sign;
      part.pos.push(p[0] + nn.x * t, p[1] + nn.y * t, p[2] + nn.z * t);
      under.push(p[0], p[1], p[2]);
    }
  }
  const base = part.pos.length / 3;
  for (const value of under) part.pos.push(value);
  let lu = 0, lv = 0;
  for (let j = 0; j <= nv; j++) for (let i = 0; i < nu; i++) lu += Math.hypot(...sub(at(i, j), at(i + 1, j))) / (nv + 1);
  for (let j = 0; j < nv; j++) for (let i = 0; i < cols; i++) lv += Math.hypot(...sub(at(i, j), at(i, j + 1))) / cols;
  const pu = (i: number): number => param(i, nu, eu, closed) * lu;
  const pv = (j: number): number => param(j, nv, ev, false) * lv;
  const id = (i: number, j: number): number => j * cols + (closed ? i % nu : i);
  const back = o.back;
  for (let j = 0; j < nv; j++) {
    for (let i = 0; i < nu; i++) {
      const border = edged && ((!closed && (i === 0 || i === nu - 1)) || j === 0 || (j === nv - 1 && !o.openEnd));
      const m = border ? o.edge! : cell(o.face, i, j);
      const a = id(i, j), b = id(i + 1, j), c = id(i, j + 1), d = id(i + 1, j + 1);
      part.tri.push(a, b, c, b, d, c);
      part.mat.push(m, m);
      part.tri.push(base + a, base + c, base + b, base + b, base + c, base + d);
      const k = back ?? m;
      part.mat.push(k, k);
      const u0 = pu(i), u1 = pu(i + 1), v0 = pv(j), v1 = pv(j + 1);
      part.uv.push(u0, v0, u1, v0, u0, v1, u1, v0, u1, v1, u0, v1, u0, v0, u0, v1, u1, v0, u1, v0, u0, v1, u1, v1);
    }
  }
  const wall = (a: number, b: number, m: Surface): void => {
    part.tri.push(a, base + a, b, b, base + a, base + b);
    part.mat.push(m, m);
    const l = gap(part.pos, a, b), t = o.thickness;
    part.uv.push(0, 0, 0, t, l, 0, l, 0, 0, t, l, t);
  };
  for (let i = 0; i < nu; i++) {
    wall(id(i, 0), id(i + 1, 0), o.edge ?? cell(o.face, i, 0));
    wall(id(i + 1, nv), id(i, nv), o.edge && !o.openEnd ? o.edge : cell(o.face, i, nv - 1));
  }
  if (!closed) {
    for (let j = 0; j < nv; j++) {
      wall(id(0, j + 1), id(0, j), o.edge ?? cell(o.face, 0, j));
      wall(id(nu, j), id(nu, j + 1), o.edge ?? cell(o.face, nu - 1, j));
    }
  }
  orientOutward(part);
  if (o.lean) {
    // Faces were emitted as [outer, outer, inner, inner] per cell.
    const keep = (f: number): boolean => f >= nu * nv * 4 || f % 4 < 2;
    part.tri = part.tri.filter((_, i) => keep(Math.floor(i / 3)));
    part.uv = part.uv.filter((_, i) => keep(Math.floor(i / 6)));
    part.mat = part.mat.filter((_, i) => keep(i));
    part.open = true;
  }
  return part;
}

/** Extruded convex-ish profile with a bevelled front, facing +Z. Used for buckles, gems, studs. */
export function boss(
  profile: ReadonlyArray<readonly [number, number]>,
  depth: number,
  bevel: number,
  rim: Surface,
  face: Surface = rim,
): Part {
  const n = profile.length;
  const part: Part = { pos: [], tri: [], mat: [], uv: [] };
  const layer = (scale: number, z: number): void => {
    for (const [x, y] of profile) part.pos.push(x * scale, y * scale, z);
  };
  layer(1, 0);
  layer(1, depth * 0.55);
  layer(1 - bevel, depth);
  for (let l = 0; l < 2; l++) {
    for (let i = 0; i < n; i++) {
      const a = l * n + i, b = l * n + ((i + 1) % n);
      part.tri.push(a, b, a + n, b, b + n, a + n);
      part.mat.push(rim, rim);
      part.uv.push(0, 0, depth, 0, 0, depth, depth, 0, depth, depth, 0, depth);
    }
  }
  for (const l of [0, 2]) {
    const c = part.pos.length / 3;
    part.pos.push(0, 0, l === 0 ? 0 : depth);
    for (let i = 0; i < n; i++) {
      const a = l * n + i, b = l * n + ((i + 1) % n);
      if (l === 0) part.tri.push(c, b, a);
      else part.tri.push(c, a, b);
      part.mat.push(l === 0 ? rim : face);
      const p = profile[i]!, q = profile[(i + 1) % n]!;
      part.uv.push(0, 0, ...(l === 0 ? [...q, ...p] : [...p, ...q]));
    }
  }
  return orientOutward(part);
}

export function ngon(n: number, rx: number, ry = rx, phase = 0): Array<[number, number]> {
  const out: Array<[number, number]> = [];
  for (let i = 0; i < n; i++) {
    const a = phase + (i / n) * Math.PI * 2;
    out.push([Math.cos(a) * rx, Math.sin(a) * ry]);
  }
  return out;
}

export interface Placement {
  at?: V3;
  /** Euler XYZ, radians. */
  rot?: V3;
  scale?: number | V3;
}

export function place(part: Part, p: Placement): Part {
  const s = p.scale ?? 1;
  const m = new THREE.Matrix4().compose(
    new THREE.Vector3(...(p.at ?? [0, 0, 0])),
    new THREE.Quaternion().setFromEuler(new THREE.Euler(...(p.rot ?? [0, 0, 0]))),
    typeof s === 'number' ? new THREE.Vector3(s, s, s) : new THREE.Vector3(...s),
  );
  const v = new THREE.Vector3();
  const pos: number[] = [];
  for (let i = 0; i < part.pos.length; i += 3) {
    v.set(part.pos[i]!, part.pos[i + 1]!, part.pos[i + 2]!).applyMatrix4(m);
    pos.push(v.x, v.y, v.z);
  }
  const out: Part = { pos, tri: part.tri.slice(), mat: part.mat, uv: part.uv.slice(), open: part.open };
  if (!part.open) return orientOutward(out);
  if (m.determinant() < 0) flip(out);
  return out;
}

export const mirror = (part: Part): Part => place(part, { scale: [-1, 1, 1] });

/** Exact packed key for a point on a 0.05 mm lattice (3 x 17 bits fits a double). */
const pointKey = (x: number, y: number, z: number): number =>
  (Math.round(x * 2e4) + 65536) * 17179869184 + (Math.round(y * 2e4) + 65536) * 131072 + Math.round(z * 2e4) + 65536;

const WHITE: V3 = [1, 1, 1];
const length3 = (x: number, y: number, z: number): number => Math.sqrt(x * x + y * y + z * z);

/** Emissive strength stored as 255 in the packed surface attribute. */
export const GLOW_RANGE = 4;

/** Accumulates parts and bakes them into a single skinned geometry with voxel ambient occlusion. */
export class SkinnedMeshBuilder {
  private readonly position: number[] = [];
  private readonly normal: number[] = [];
  private readonly color: number[] = [];
  private readonly surf: number[] = [];
  private readonly uv: number[] = [];
  private readonly wear: number[] = [];
  private readonly skinIndex: number[] = [];
  private readonly skinWeight: number[] = [];
  private readonly shift: number[] = [];
  private seed = 1;
  private ghosts = 0;
  /** Parts added while set are baked this far aside, so bind-pose arms do not occlude the hips. */
  occlusionShift = 0;

  /**
   * @param crease faces meeting at less than this angle (degrees) are smooth shaded. Low values give
   *   crisp faceted armour, high values give soft cloth and skin.
   * @param paint colour multiplier by position, for markings softer than the mesh is fine.
   */
  add(part: Part, skin: number | SkinFn, crease = 40, jitter = 0, paint?: (x: number, y: number, z: number) => V3): this {
    const { pos, tri } = part;
    const count = tri.length / 3;
    const fn = new Float64Array(tri.length);
    const area = new Float64Array(count);
    const weld = new Map<number, number>();
    const vid = new Int32Array(pos.length / 3);
    for (let i = 0; i < vid.length; i++) {
      const key = pointKey(pos[i * 3]!, pos[i * 3 + 1]!, pos[i * 3 + 2]!);
      let id = weld.get(key);
      if (id === undefined) weld.set(key, (id = weld.size));
      vid[i] = id;
    }
    const fan: number[][] = Array.from({ length: weld.size }, () => []);
    for (let f = 0; f < count; f++) {
      const a = tri[f * 3]! * 3, b = tri[f * 3 + 1]! * 3, c = tri[f * 3 + 2]! * 3;
      const ux = pos[b]! - pos[a]!, uy = pos[b + 1]! - pos[a + 1]!, uz = pos[b + 2]! - pos[a + 2]!;
      const vx = pos[c]! - pos[a]!, vy = pos[c + 1]! - pos[a + 1]!, vz = pos[c + 2]! - pos[a + 2]!;
      const x = uy * vz - uz * vy, y = uz * vx - ux * vz, z = ux * vy - uy * vx;
      const l = length3(x, y, z);
      area[f] = l;
      if (l < 1e-10) continue;
      fn[f * 3] = x / l; fn[f * 3 + 1] = y / l; fn[f * 3 + 2] = z / l;
      for (let k = 0; k < 3; k++) fan[vid[tri[f * 3 + k]!]!]!.push(f);
    }
    // Convexity per welded vertex: proud edges are where real kit is rubbed pale.
    const proud = new Float64Array(weld.size);
    for (let i = 0; i < vid.length; i++) {
      const id = vid[i]!;
      if (proud[id] !== 0) continue;
      const faces = fan[id]!;
      let nx = 0, ny = 0, nz = 0;
      for (const f of faces) { nx += fn[f * 3]! * area[f]!; ny += fn[f * 3 + 1]! * area[f]!; nz += fn[f * 3 + 2]! * area[f]!; }
      const l = length3(nx, ny, nz) || 1;
      let dip = 0, total = 0;
      for (const f of faces) {
        let x = 0, y = 0, z = 0;
        for (let k = 0; k < 3; k++) { const o = tri[f * 3 + k]! * 3; x += pos[o]! / 3; y += pos[o + 1]! / 3; z += pos[o + 2]! / 3; }
        x -= pos[i * 3]!; y -= pos[i * 3 + 1]!; z -= pos[i * 3 + 2]!;
        dip -= ((x * nx + y * ny + z * nz) / (l * (length3(x, y, z) || 1))) * area[f]!;
        total += area[f]!;
      }
      proud[id] = smooth(0.14, 0.55, dip / (total || 1)) + 1e-9;
    }
    const limit = Math.cos((crease * Math.PI) / 180);
    for (let f = 0; f < count; f++) {
      if (area[f]! < 1e-10) continue;
      const m = part.mat[f]!;
      this.seed = (this.seed * 16807) % 2147483647;
      const shade = 1 + (this.seed / 2147483647 - 0.5) * 2 * jitter;
      const nx = fn[f * 3]!, ny = fn[f * 3 + 1]!, nz = fn[f * 3 + 2]!;
      for (let k = 0; k < 3; k++) {
        const v = tri[f * 3 + k]!;
        let x = 0, y = 0, z = 0;
        for (const g of fan[vid[v]!]!) {
          const gx = fn[g * 3]!, gy = fn[g * 3 + 1]!, gz = fn[g * 3 + 2]!;
          if (gx * nx + gy * ny + gz * nz < limit) continue;
          x += gx * area[g]!; y += gy * area[g]!; z += gz * area[g]!;
        }
        const l = length3(x, y, z) || 1;
        const px = pos[v * 3]!, py = pos[v * 3 + 1]!, pz = pos[v * 3 + 2]!;
        this.position.push(px + this.occlusionShift, py, pz);
        this.shift.push(this.occlusionShift);
        this.normal.push(x / l, y / l, z / l);
        const tint = paint ? paint(px, py, pz) : WHITE;
        this.color.push(Math.min(1, m.r * shade * tint[0]), Math.min(1, m.g * shade * tint[1]), Math.min(1, m.b * shade * tint[2]));
        this.surf.push(m.metal, m.rough, m.glow, m.kind);
        this.uv.push(part.uv[(f * 3 + k) * 2]!, part.uv[(f * 3 + k) * 2 + 1]!);
        this.wear.push(proud[vid[v]!]!);
        const w = typeof skin === 'number' ? null : skin(px, py, pz);
        let sum = 0;
        if (w) for (let q = 0; q < Math.min(4, w.length); q++) sum += w[q]![1];
        for (let q = 0; q < 4; q++) {
          if (w === null) {
            this.skinIndex.push(q === 0 ? (skin as number) : 0);
            this.skinWeight.push(q === 0 ? 1 : 0);
          } else {
            const e = w[q];
            this.skinIndex.push(e ? e[0] : 0);
            this.skinWeight.push(e ? e[1] / sum : 0);
          }
        }
      }
    }
    return this;
  }

  /** Everything added so far only shades what follows: the wearer under a separately drawn piece. */
  asBackdrop(): void {
    this.ghosts = this.position.length / 3;
  }

  /** Triangles that will be drawn so far. */
  get drawn(): number {
    return (this.position.length / 3 - this.ghosts) / 3;
  }

  /** Occupancy-grid AO: nearly free to bake, and grounds every overlapping plate and strap. */
  private bakeOcclusion(): void {
    const { position, normal, color, surf } = this;
    const size = 0.018;
    const ox = -1.2, oy = -0.1, oz = -0.8;
    const nx = Math.ceil(2.4 / size), ny = Math.ceil(2.4 / size), nz = Math.ceil(1.6 / size);
    const grid = new Uint8Array(nx * ny * nz);
    const index = (x: number, y: number, z: number): number => {
      const i = Math.floor((x - ox) / size), j = Math.floor((y - oy) / size), k = Math.floor((z - oz) / size);
      return i < 0 || j < 0 || k < 0 || i >= nx || j >= ny || k >= nz ? -1 : (j * nz + k) * nx + i;
    };
    for (let i = 0; i < position.length; i += 9) {
      const longest = Math.max(
        length3(position[i]! - position[i + 3]!, position[i + 1]! - position[i + 4]!, position[i + 2]! - position[i + 5]!),
        length3(position[i]! - position[i + 6]!, position[i + 1]! - position[i + 7]!, position[i + 2]! - position[i + 8]!),
      );
      const steps = Math.max(1, Math.ceil(longest / (size * 0.8)));
      for (let a = 0; a <= steps; a++) {
        for (let b = 0; b <= steps - a; b++) {
          const u = a / steps, v = b / steps, w = 1 - u - v;
          const g = index(
            position[i]! * w + position[i + 3]! * u + position[i + 6]! * v,
            position[i + 1]! * w + position[i + 4]! * u + position[i + 7]! * v,
            position[i + 2]! * w + position[i + 5]! * u + position[i + 8]! * v,
          );
          if (g >= 0) grid[g] = 1;
        }
      }
    }
    const dirs: V3[] = [];
    for (let i = 0; i < 40; i++) {
      const y = 1 - (2 * (i + 0.5)) / 40;
      const r = Math.sqrt(1 - y * y);
      dirs.push([Math.cos(i * 2.399963) * r, y, Math.sin(i * 2.399963) * r]);
    }
    const cache = new Map<number, number>();
    for (let i = this.ghosts * 3; i < position.length; i += 3) {
      if (surf[(i / 3) * 4 + 2]! > 0) continue;
      const px = position[i]!, py = position[i + 1]!, pz = position[i + 2]!;
      const ax = normal[i]!, ay = normal[i + 1]!, az = normal[i + 2]!;
      const key = (((Math.round(px * 1000) + 2048) * 4096 + Math.round(py * 1000) + 1024) * 4096 + Math.round(pz * 1000) + 2048) * 9261
        + (Math.round(ax * 10) + 10) * 441 + (Math.round(ay * 10) + 10) * 21 + Math.round(az * 10) + 10;
      let k = cache.get(key);
      if (k === undefined) {
        let open = 0, total = 0;
        for (const d of dirs) {
          const c = d[0] * ax + d[1] * ay + d[2] * az;
          if (c < 0.12) continue;
          total += c;
          let hit = 0;
          for (let s = 0; s < 5; s++) {
            const t = size * (0.6 + s * 1.25);
            const off = size * 1.35;
            const g = index(px + ax * off + d[0] * t, py + ay * off + d[1] * t, pz + az * off + d[2] * t);
            if (g >= 0 && grid[g] === 1) { hit = 1 - s * 0.16; break; }
          }
          open += c * (1 - hit);
        }
        k = 0.42 + 0.58 * Math.pow(total > 0 ? open / total : 1, 0.8);
        cache.set(key, k);
      }
      color[i] = color[i]! * k;
      color[i + 1] = color[i + 1]! * k;
      color[i + 2] = color[i + 2]! * k;
    }
  }

  build(): THREE.BufferGeometry {
    this.bakeOcclusion();
    this.shift.forEach((dx, i) => { this.position[i * 3] = this.position[i * 3]! - dx; });
    const n = this.position.length / 3;
    const buckets = new Map<number, number[]>();
    const index: number[] = [];
    const keep: number[] = [];
    const same = (a: number, b: number): boolean => {
      for (let c = 0; c < 3; c++) {
        if (Math.abs(this.normal[a * 3 + c]! - this.normal[b * 3 + c]!) > 0.004) return false;
        if (Math.abs(this.color[a * 3 + c]! - this.color[b * 3 + c]!) > 0.002) return false;
        if (this.surf[a * 4 + c] !== this.surf[b * 4 + c]) return false;
      }
      if (this.surf[a * 4 + 3] !== this.surf[b * 4 + 3]) return false;
      if (Math.abs(this.uv[a * 2]! - this.uv[b * 2]!) + Math.abs(this.uv[a * 2 + 1]! - this.uv[b * 2 + 1]!) > 1e-4) return false;
      return this.skinIndex[a * 4] === this.skinIndex[b * 4]
        && Math.abs(this.skinWeight[a * 4]! - this.skinWeight[b * 4]!) < 0.003;
    };
    for (let i = this.ghosts; i < n; i++) {
      const key = pointKey(this.position[i * 3]!, this.position[i * 3 + 1]!, this.position[i * 3 + 2]!);
      let bucket = buckets.get(key);
      if (!bucket) buckets.set(key, (bucket = []));
      let id = -1;
      for (let k = 0; k < bucket.length && id < 0; k++) if (same(keep[bucket[k]!]!, i)) id = bucket[k]!;
      if (id < 0) {
        id = keep.length;
        keep.push(i);
        bucket.push(id);
      }
      index.push(id);
    }
    const take = <T extends Float32Array | Uint8Array | Uint16Array>(out: T, src: readonly number[], width: number, scale = 1, stride = width): T => {
      keep.forEach((v, i) => {
        for (let c = 0; c < width; c++) out[i * stride + c] = src[v * width + c]! * scale;
      });
      return out;
    };
    const N = keep.length;
    // Packed attributes: 60 bytes a vertex. Colour carries edge wear in its fourth channel.
    const color = take(new Uint16Array(N * 4), this.color, 3, 65535, 4);
    keep.forEach((v, i) => { color[i * 4 + 3] = this.wear[v]! * 65535; });
    const surf = new Uint8Array(N * 4);
    keep.forEach((v, i) => {
      surf[i * 4] = Math.round(this.surf[v * 4]! * 255);
      surf[i * 4 + 1] = Math.round(this.surf[v * 4 + 1]! * 255);
      surf[i * 4 + 2] = Math.round((this.surf[v * 4 + 2]! / GLOW_RANGE) * 255);
      surf[i * 4 + 3] = this.surf[v * 4 + 3]!;
    });
    const g = new THREE.BufferGeometry();
    g.setAttribute('position', new THREE.BufferAttribute(take(new Float32Array(N * 3), this.position, 3), 3));
    g.setAttribute('normal', new THREE.BufferAttribute(take(new Float32Array(N * 3), this.normal, 3), 3));
    g.setAttribute('color', new THREE.BufferAttribute(color, 4, true));
    g.setAttribute('aSurf', new THREE.BufferAttribute(surf, 4));
    g.setAttribute('aGrain', new THREE.BufferAttribute(take(new Float32Array(N * 2), this.uv, 2), 2));
    g.setAttribute('skinIndex', new THREE.BufferAttribute(take(new Uint8Array(N * 4), this.skinIndex, 4), 4));
    g.setAttribute('skinWeight', new THREE.BufferAttribute(take(new Float32Array(N * 4), this.skinWeight, 4), 4));
    g.setIndex(index);
    return g;
  }
}
