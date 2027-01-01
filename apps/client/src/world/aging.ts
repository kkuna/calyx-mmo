import * as THREE from 'three'
import { ORIGIN, patch, smooth, WORLD_VARYINGS, WORLD_VERTEX } from './kit'
import type { Sculptor, Shared, Vec3 } from './kit'

/** Surfaces and solids that have stood outdoors for centuries: hewn stone, chipped coatings, rust. */

export interface AgeOptions {
  key: string
  roughness: number
  metalness?: number
  /** Dry moss settling on ledges and in damp feet. */
  moss: number
  /** Mineral mottling, rain streaks and soot. */
  stain: number
  /** Pale and ochre lichen rosettes. */
  lichen?: number
  /** Hairline fractures. */
  cracks?: number
  /** Tilted sediment bands, for living rock. */
  strata?: number
  /** Coating flaked away to a dark substrate. */
  flake?: number
  /** Verdigris over bronze. */
  patina?: number
  /** Iron bleeding down and blooming across the surface. */
  rust?: number
  relief?: number
  /** Geometry carries the baked `age` attribute (see `buildAged`); instanced rocks do not. */
  baked?: boolean
}

/**
 * Vertex-coloured solid aged in world space. Every hewn piece offsets its own grain, so a wall reads
 * as many stones rather than one texture wrapped over a box. Eleven texture reads, no extra maps.
 */
export function agedMaterial(shared: Shared, o: AgeOptions): THREE.MeshStandardMaterial {
  const material = new THREE.MeshStandardMaterial({ vertexColors: true, roughness: o.roughness, metalness: o.metalness ?? 0 })
  const f = (v = 0): string => v.toFixed(3)
  const baked = o.baked !== false
  patch(material, `aged-${o.key}`, { uNoise: shared.uNoise }, [
    ['common', `${WORLD_VARYINGS}\n${baked ? 'attribute vec2 age;' : ''}\nvarying vec2 vAge;`],
    ['project_vertex', `${WORLD_VERTEX}\nvAge = ${baked ? 'age' : 'vec2(0.0)'};`],
  ], [
    ['common', /* glsl */ `${WORLD_VARYINGS}
uniform sampler2D uNoise;
varying vec2 vAge;
float gMoss; float gBare; vec3 gRelief;
vec2 agedSample(vec3 p, vec3 w, out vec3 relief) {
  vec4 x = texture2D(uNoise, p.zy), y = texture2D(uNoise, p.xz), z = texture2D(uNoise, p.xy);
  relief = vec3(0.0, x.a - 0.5, x.b - 0.5) * w.x + vec3(y.b - 0.5, 0.0, y.a - 0.5) * w.y + vec3(z.b - 0.5, z.a - 0.5, 0.0) * w.z;
  return x.rg * w.x + y.rg * w.y + z.rg * w.z;
}`],
    ['color_fragment', /* glsl */ `
{
  vec3 wn = normalize(vWorldNormal);
  vec3 w = pow(abs(wn), vec3(5.0)); w /= w.x + w.y + w.z;
  vec3 own = vWorldPos + vAge.y * vec3(37.1, 19.7, 53.3);
  vec3 r0, r1, r2;
  vec2 broad = agedSample(vWorldPos * 0.105, w, r0);
  vec2 fine = agedSample(own * 0.47, w, r1);
  vec2 grit = agedSample(own * 2.1 + 0.37, w, r2);
  gRelief = r1 * 0.9 + r2 * 1.15;
  vec3 c = diffuseColor.rgb;

  // Flaked coating first: everything after it stains both coat and substrate.
  gBare = smoothstep(0.625, 0.655, fine.x * 0.6 + broad.x * 0.3 + grit.x * 0.16 - 0.02) * ${f(o.flake)};
  float lip = smoothstep(0.585, 0.625, fine.x * 0.6 + broad.x * 0.3 + grit.x * 0.16 - 0.02) * ${f(o.flake)} - gBare;
  c = mix(c, c * 1.14, max(lip, 0.0));
  c = mix(c, vec3(0.205, 0.165, 0.122) * (0.6 + 0.8 * grit.x), gBare * 0.88);

  // Mineral mottling, pitting and hairline fractures.
  float mottled = 0.4 * broad.x + 0.36 * fine.x + 0.24 * grit.x;
  c *= mix(1.0, 0.6 + 0.84 * mottled, ${f(o.stain)});
  c *= 1.0 - (1.0 - smoothstep(0.16, 0.38, grit.x)) * 0.3 * ${f(o.stain)};
  float vein = abs(fine.x - 0.5 + (grit.x - 0.5) * 0.12);
  c *= 1.0 - (1.0 - smoothstep(0.004, 0.02, vein)) * smoothstep(0.46, 0.62, broad.y) * 0.62 * ${f(o.cracks)};
  float bed = texture2D(uNoise, vec2((vWorldPos.x + vWorldPos.z) * 0.018, (vWorldPos.y + vWorldPos.x * 0.14 - vWorldPos.z * 0.09) * 0.42)).r;
  c *= mix(vec3(1.0), mix(vec3(0.58, 0.55, 0.53), vec3(1.3, 1.2, 1.04), smoothstep(0.32, 0.68, bed)), ${f(o.strata)} * (1.0 - 0.55 * abs(wn.y)));

  // Water runs: long soot tails on walls, a tide of damp earth climbing from the ground.
  float wall = 1.0 - abs(wn.y);
  float across = dot(vWorldPos.xz, vec2(-wn.z, wn.x));
  vec2 run = texture2D(uNoise, vec2(across * 0.37, vWorldPos.y * 0.028)).rg;
  float tail = smoothstep(0.5, 0.8, run.x * 0.8 + broad.x * 0.3) * wall;
  c = mix(c, c * vec3(0.46, 0.41, 0.36), tail * ${f(o.stain * 0.78)});
  float salt = smoothstep(0.62, 0.8, run.y * 0.75 + fine.x * 0.25) * wall * (1.0 - tail);
  c = mix(c, c * 1.28 + 0.018, salt * ${f(o.stain * 0.4)});
  float damp = smoothstep(0.25, 0.95, vAge.x + (fine.x - 0.5) * 0.7);
  c = mix(c, c * vec3(0.56, 0.51, 0.4), damp * 0.8);

  float bleed = smoothstep(0.5, 0.72, run.x * 0.52 + fine.x * 0.34 + grit.x * 0.2);
  c = mix(c, mix(vec3(0.105, 0.036, 0.014), vec3(0.3, 0.115, 0.034), grit.x), bleed * ${f(o.rust)});
  float verdigris = smoothstep(0.5, 0.72, broad.x * 0.42 + fine.x * 0.5 + run.x * 0.12);
  c = mix(c, mix(vec3(0.075, 0.17, 0.145), vec3(0.2, 0.34, 0.27), grit.x), verdigris * ${f(o.patina)});

  // Lichen keeps to sun and edges; moss keeps to ledges and damp.
  float rosette = smoothstep(0.64, 0.7, fine.y * 0.62 + grit.y * 0.2 + broad.y * 0.2) * (0.35 + 0.65 * grit.x);
  c = mix(c, mix(vec3(0.36, 0.34, 0.24), vec3(0.44, 0.24, 0.05), smoothstep(0.5, 0.64, broad.x)), rosette * ${f(o.lichen)});
  gMoss = smoothstep(0.42, 0.86, wn.y * 0.56 + damp * 0.24 + (broad.x - 0.5) * 1.1 + (fine.x - 0.5) * 0.55 + (grit.x - 0.5) * 0.2) * ${f(o.moss)};
  c = mix(c, mix(vec3(0.085, 0.095, 0.028), vec3(0.24, 0.225, 0.068), grit.x * 0.75 + fine.x * 0.25), gMoss);
  diffuseColor.rgb = c;
}`],
    ['roughnessmap_fragment', `roughnessFactor = mix(roughnessFactor, 0.97, max(max(gMoss, gBare), ${f(Math.max(o.rust ?? 0, o.patina ?? 0) * 0.5)}));`],
    ['metalnessmap_fragment', 'metalnessFactor *= 1.0 - max(gMoss, gBare);'],
    ['normal_fragment_maps', `normal = normalize(normal - (viewMatrix * vec4(gRelief, 0.0)).xyz * ${f(o.relief ?? 0.8)});`],
  ])
  return material
}

/**
 * Finishes a sculpted solid for `agedMaterial`. x: damp, from height above the local ground;
 * y: the piece's own grain offset, taken from `flex`.
 */
export function buildAged(s: Sculptor, above: (x: number, y: number, z: number) => number): THREE.BufferGeometry {
  const geometry = s.build(true), at = geometry.getAttribute('position'), seed = geometry.getAttribute('flex')
  const age = new Float32Array(at.count * 2)
  for (let i = 0; i < at.count; i++) {
    age[i * 2] = 1 - smooth(-0.1, 1.9, above(at.getX(i), at.getY(i), at.getZ(i)))
    age[i * 2 + 1] = seed.getX(i)
  }
  geometry.deleteAttribute('flex')
  geometry.setAttribute('age', new THREE.BufferAttribute(age, 2))
  return geometry
}

// -------------------------------------------------------------------------------------------------
// Hewn blocks: a box split by fracture planes. Only ever cuts inward, so colliders keep their fit.

interface Face { points: Vec3[]; gain: number; side: number }
const SIDES: readonly Vec3[] = [[1, 0, 0], [-1, 0, 0], [0, 1, 0], [0, -1, 0], [0, 0, 1], [0, 0, -1]]
/** Bits for faces buried in a wall, in `SIDES` order. */
export const HIDE = { px: 1, nx: 2, py: 4, ny: 8, pz: 16, nz: 32 } as const

function boxFaces(hx: number, hy: number, hz: number): Face[] {
  return SIDES.map((n, side) => {
    const axis = side >> 1, u = (axis + 1) % 3, v = (axis + 2) % 3, half = [hx, hy, hz]
    const points = ([[-1, -1], [1, -1], [1, 1], [-1, 1]] as const).map(([a, b]): Vec3 => {
      const p: Vec3 = [0, 0, 0]
      p[axis] = n[axis]! * half[axis]!; p[u] = a * half[u]!; p[v] = b * half[v]!
      return p
    })
    return { points, gain: 1, side }
  })
}

function cut(faces: Face[], nx: number, ny: number, nz: number, d: number, gain: number): Face[] {
  let over = false
  for (const f of faces) for (const p of f.points) if (p[0] * nx + p[1] * ny + p[2] * nz > d + 1e-5) { over = true; break }
  if (!over) return faces
  const out: Face[] = [], rim: Vec3[] = []
  for (const f of faces) {
    const kept: Vec3[] = [], count = f.points.length
    for (let i = 0; i < count; i++) {
      const a = f.points[i]!, b = f.points[(i + 1) % count]!
      const da = a[0] * nx + a[1] * ny + a[2] * nz - d, db = b[0] * nx + b[1] * ny + b[2] * nz - d
      if (da <= 0) kept.push(a)
      if (da < 0 !== db < 0 && Math.abs(da - db) > 1e-9) {
        const t = da / (da - db), p: Vec3 = [a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t]
        kept.push(p); rim.push(p)
      }
    }
    if (kept.length > 2) out.push({ ...f, points: kept })
  }
  if (rim.length > 2) {
    // Order the cut's rim around its centre, in the plane of the cut.
    const c: Vec3 = [0, 0, 0]
    for (const p of rim) { c[0] += p[0] / rim.length; c[1] += p[1] / rim.length; c[2] += p[2] / rim.length }
    const u = new THREE.Vector3(ny, -nx, 0)
    if (u.lengthSq() < 0.01) u.set(0, nz, -ny)
    u.normalize()
    const v = new THREE.Vector3(nx, ny, nz).cross(u)
    const angle = (p: Vec3): number => Math.atan2((p[0] - c[0]) * v.x + (p[1] - c[1]) * v.y + (p[2] - c[2]) * v.z, (p[0] - c[0]) * u.x + (p[1] - c[1]) * u.y + (p[2] - c[2]) * u.z)
    const ordered = rim.map((p) => [angle(p), p] as const).sort((a, b) => a[0] - b[0]).map(([, p]) => p)
    const points = ordered.filter((p, i) => { const q = ordered[(i + 1) % ordered.length]!; return Math.abs(p[0] - q[0]) + Math.abs(p[1] - q[1]) + Math.abs(p[2] - q[2]) > 1e-4 })
    if (points.length > 2) out.push({ points, gain, side: -1 })
  }
  return out
}

export interface HewOptions {
  /** Knocked-off corners. */
  chips?: number
  /** Faces nobody can see, from `HIDE`. */
  hide?: number
  at?: Vec3
  /** Extra half-spaces [nx, ny, nz, d] the block is dressed to, relative to its own centre. */
  cuts?: readonly (readonly [number, number, number, number])[]
  /** Reshapes finished corners, relative to the block's centre (wedges, swept plates). */
  warp?: (p: Vec3) => Vec3
}

/** One worn block at the current transform. `wear` is the depth of edge erosion in metres. */
export function hew(s: Sculptor, hx: number, hy: number, hz: number, wear: number, random: () => number, options: HewOptions = {}): void {
  const { chips = 0, hide = 0, at = ORIGIN, cuts, warp } = options
  let faces = boxFaces(hx, hy, hz)
  const small = Math.min(hx, hy, hz), most = Math.min(wear, small * 0.5)
  if (cuts) for (const [nx, ny, nz, d] of cuts) faces = cut(faces, nx, ny, nz, d, 0.8)
  for (let axis = 0; axis < 3; axis++) {
    const u = (axis + 1) % 3, v = (axis + 2) % 3
    for (const a of [-1, 1]) {
      for (const b of [-1, 1]) {
        // Edges between two buried faces never show.
        if (hide & (1 << (u * 2 + (a < 0 ? 1 : 0))) && hide & (1 << (v * 2 + (b < 0 ? 1 : 0)))) continue
        const lean = 0.5 + random() * 0.9, n: Vec3 = [0, 0, 0]
        n[u] = a * lean; n[v] = b * (1.9 - lean); n[axis] = (random() - 0.5) * 0.09
        const len = Math.hypot(...n), reach = (Math.abs(n[0]) * hx + Math.abs(n[1]) * hy + Math.abs(n[2]) * hz) / len
        faces = cut(faces, n[0] / len, n[1] / len, n[2] / len, reach - most * (0.22 + random() * 0.55), 0.84 + random() * 0.3)
      }
    }
  }
  for (let i = 0; i < chips; i++) {
    const n = [hx, hy, hz].map((h) => (random() < 0.5 ? -1 : 1) * (0.35 + random() * 0.75) / Math.max(0.45, h)) as Vec3
    const len = Math.hypot(...n), reach = (Math.abs(n[0]) * hx + Math.abs(n[1]) * hy + Math.abs(n[2]) * hz) / len
    faces = cut(faces, n[0] / len, n[1] / len, n[2] / len, reach - Math.min(small * 0.85, wear * (1.3 + random() * 2.1)), 0.72 + random() * 0.3)
  }
  const before = s.flex
  s.flex = random()
  const place = (p: Vec3): Vec3 => { const q = warp ? warp(p) : p; return [q[0] + at[0], q[1] + at[1], q[2] + at[2]] }
  const centre = place([0, 0, 0])
  for (const f of faces) {
    if (f.side >= 0 && hide & (1 << f.side)) continue
    const ring = f.points.map(place)
    for (let i = 1; i < ring.length - 1; i++) s.tri(ring[0]!, ring[i]!, ring[i + 1]!, f.gain, centre)
  }
  s.flex = before
}

/** The old builders' ceramic casing: once ivory, now crazed, stained and flaking to its substrate. */
export function casingMaterial(shared: Shared): THREE.MeshStandardMaterial {
  return agedMaterial(shared, { key: 'casing', roughness: 0.68, moss: 0.46, stain: 0.9, lichen: 0.34, cracks: 0.75, flake: 0.95, rust: 0.16, relief: 0.5 })
}
/** Their bronze: dull where hands and weather reach it, verdigris everywhere else. */
export function bronzeMaterial(shared: Shared): THREE.MeshStandardMaterial {
  return agedMaterial(shared, { key: 'bronze', roughness: 0.5, metalness: 0.5, moss: 0.12, stain: 0.75, patina: 0.78, rust: 0.1, relief: 0.4 })
}
/** Timber, rope, bent iron and cable. One program for every mended thing in the vale. */
export function salvageMaterial(shared: Shared): THREE.MeshStandardMaterial {
  return agedMaterial(shared, { key: 'salvage', roughness: 0.9, moss: 0.1, stain: 0.7, rust: 0.12 })
}
