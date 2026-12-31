import * as THREE from 'three'
import { BEACONS, groundHeight, SPAWN } from '@calyx/shared'
import type { ArenaLayout } from '@calyx/shared'
import { lerp, makeRandom, noise, patch, smooth, WIND_GLSL } from './kit'
import type { Quality, Scope, Shared } from './kit'
import { polylineDistance } from './terrain'
import type { GroundMask } from './terrain'

/** Density and reach multipliers the quality preset feeds to every plant batch. */
export interface FloraDials { density: number; reach: number }
export const FLORA_DIALS: Record<Quality, FloraDials> = {
  low: { density: 0.34, reach: 0.6 },
  medium: { density: 0.68, reach: 0.82 },
  high: { density: 1, reach: 1 },
}

/** Lit like the meadow it grows from, then lifted by light passing through it from behind. */
const FOLIAGE_NORMAL = 'normal = normalize(vNormal);'
const TRANSLUCENT = /* glsl */ `
{
  vec3 look = normalize(vViewPosition);
  vec3 sunView = normalize((viewMatrix * vec4(uSun, 0.0)).xyz);
  float through = pow(clamp(dot(-look, sunView) * 0.5 + 0.5, 0.0, 1.0), 3.0);
  reflectedLight.directDiffuse *= 1.0 + through * vGlow * 1.05;
}`

// ---------------------------------------------------------------------------------------------
// Meadow grass

const CHUNK = 11.2
const BLADES = 7
/** Index layout of a tuft: single-triangle blades first (far), then the curved ones (near). */
const FAR_INDICES = BLADES * 3, NEAR_INDICES = BLADES * 9

function bladeTuft(): THREE.BufferGeometry {
  const random = makeRandom(77), positions: number[] = [], bend: number[] = [], simple: number[] = [], curved: number[] = []
  for (let b = 0; b < BLADES; b++) {
    const a = (b / BLADES) * Math.PI * 2 + random() * 0.9, out = 0.03 + random() * 0.13
    const x = Math.cos(a) * out, z = Math.sin(a) * out
    const facing = a + Math.PI / 2 + (random() - 0.5) * 1.2, w = 0.024 + random() * 0.014
    const cx = Math.cos(facing) * w, cz = Math.sin(facing) * w
    const tall = 0.62 + random() * 0.42, lean = 0.12 + random() * 0.3
    const lx = Math.cos(a) * lean, lz = Math.sin(a) * lean, base = positions.length / 3
    for (const [t, width] of [[0, 0.85], [0.48, 1], [1, 0]] as const) {
      const px = x + lx * t * t, pz = z + lz * t * t, y = tall * t * (1 - 0.12 * t)
      if (width === 0) { positions.push(px, y, pz); bend.push(t) } else {
        positions.push(px - cx * width, y, pz - cz * width, px + cx * width, y, pz + cz * width)
        bend.push(t, t)
      }
    }
    simple.push(base, base + 1, base + 4)
    curved.push(base, base + 1, base + 3, base, base + 3, base + 2, base + 2, base + 3, base + 4)
  }
  const geometry = new THREE.BufferGeometry()
  geometry.setAttribute('position', new THREE.Float32BufferAttribute(positions, 3))
  geometry.setAttribute('normal', new THREE.Float32BufferAttribute(new Float32Array(positions.length).map((_, i) => i % 3 === 1 ? 1 : 0), 3))
  geometry.setAttribute('bend', new THREE.Float32BufferAttribute(bend, 1))
  geometry.setIndex([...simple, ...curved])
  return geometry
}

export function buildGrass(scope: Scope, shared: Shared, mask: GroundMask, layout: ArenaLayout, dials: FloraDials): void {
  const tuft = scope.own(bladeTuft())
  const material = scope.own(new THREE.MeshLambertMaterial({ side: THREE.DoubleSide }))
  const uDensity = { value: 1 }, uReach = { value: 1 }
  patch(material, 'grass', { uTime: shared.uTime, uNoise: shared.uNoise, uSun: shared.uSun, uDensity, uReach }, [
    ['common', /* glsl */ `${WIND_GLSL}
attribute float bend;
attribute vec4 aSpot;   /* x, y, z, yaw */
attribute vec4 aLook;   /* height, warmth, tone, rank */
uniform float uDensity;
uniform float uReach;
varying vec3 vBlade;
varying float vGlow;`],
    ['beginnormal_vertex', /* glsl */ `
vec2 grassTurn = vec2(cos(aSpot.w), sin(aSpot.w));
mat2 grassSpin = mat2(grassTurn.x, grassTurn.y, -grassTurn.y, grassTurn.x);
objectNormal = normalize(vec3(grassSpin * position.xz * 0.9, 0.0).xzy + vec3(-0.22, 1.0, -0.3));`],
    ['begin_vertex', /* glsl */ `
{
  vec3 wind = valeWind(aSpot.xz);
  float away = distance(cameraPosition, aSpot.xyz);
  // Rank-ordered thinning: tufts shrink away one by one instead of popping in bands.
  float keep = uDensity * mix(1.0, 0.16, smoothstep(9.0 * uReach, 46.0 * uReach, away));
  float grown = smoothstep(keep, keep * 0.8 - 0.02, aLook.w);
  float stout = mix(1.0, 2.5, smoothstep(8.0, 40.0, away));
  float h = aLook.x * grown;
  vec2 flat2 = grassSpin * (position.xz * vec2(stout) * (0.55 + 0.75 * aLook.x) * grown);
  float sway = bend * bend * h;
  transformed = aSpot.xyz + vec3(flat2.x + wind.x * sway * 0.62, position.y * h - sway * wind.z * 0.16, flat2.y + wind.y * sway * 0.62);
  transformed.y -= 0.03;

  vec3 lush = mix(vec3(0.026, 0.145, 0.014), vec3(0.07, 0.26, 0.026), aLook.z);
  vec3 dry = mix(vec3(0.125, 0.235, 0.028), vec3(0.36, 0.35, 0.07), aLook.z);
  vec3 tip = mix(lush, dry, aLook.y) * (1.0 + 0.35 * wind.z);
  vec3 root = mix(vec3(0.014, 0.058, 0.007), vec3(0.05, 0.085, 0.012), aLook.y);
  float up = mix(bend, 0.62, smoothstep(14.0, 50.0, away));
  vBlade = mix(root, tip, smoothstep(0.0, 0.95, up));
  vGlow = up;
}`],
  ], [
    ['common', 'varying vec3 vBlade;\nvarying float vGlow;\nuniform vec3 uSun;'],
    ['color_fragment', 'diffuseColor.rgb = vBlade;'],
    ['normal_fragment_maps', FOLIAGE_NORMAL],
    ['lights_fragment_end', TRANSLUCENT],
  ])

  const random = makeRandom(1337), half = 56, cells = (half * 2) / CHUNK
  const step = 0.305
  for (let cj = 0; cj < cells; cj++) {
    for (let ci = 0; ci < cells; ci++) {
      const ox = -half + ci * CHUNK, oz = layout.playCenter.z - half + cj * CHUNK
      const middle = Math.hypot(ox + CHUNK / 2 - layout.playCenter.x, oz + CHUNK / 2 - layout.playCenter.z)
      if (middle > 59) continue
      // Slightly sparser where nobody can walk.
      const n = Math.round(CHUNK / (middle > 50 ? step * 1.5 : step)), pitch = CHUNK / n
      const spots: number[][] = []
      for (let j = 0; j < n; j++) {
        for (let i = 0; i < n; i++) {
          const x = ox + (i + random()) * pitch, z = oz + (j + random()) * pitch
          const a = random(), b = random(), c = random()
          const y = groundHeight(x, z)
          if (y < 0.2 + a * 0.16) continue
          const trail = mask.read(x, z, 0)
          if (trail > 0.16 + b * 0.36) continue
          const e = 0.45, rise = Math.hypot(groundHeight(x + e, z) - groundHeight(x - e, z), groundHeight(x, z + e) - groundHeight(x, z - e)) / (2 * e)
          if (rise > 1.15 + c * 0.35) continue
          const shade = mask.read(x, z, 3)
          if (shade < 0.52) continue
          if (Math.hypot(x - layout.relay.x, z - layout.relay.z) < 4.15) continue
          if (BEACONS.some((q) => Math.hypot(x - q.x, z - q.z) < 0.95)) continue
          const warm = mask.read(x, z, 2), clump = noise(x * 0.42 + 9, z * 0.42), stand = noise(x * 0.13, z * 0.13 + 30)
          let h = lerp(0.24, 0.66, clump * 0.6 + a * 0.4) * lerp(0.72, 1.3, stand) * lerp(0.9, 1.2, warm)
          h *= 1 - 0.55 * smooth(0.02, 0.4, trail)
          // A low lawn around spawn keeps the hero's silhouette and feet readable.
          h *= lerp(0.62, 1, smooth(1.2, 3.8, Math.hypot(x - SPAWN.x, (z - SPAWN.z - 0.8) * 0.75)))
          spots.push([x, y, z, random() * 6.283, h, THREE.MathUtils.clamp(warm + (b - 0.5) * 0.35, 0, 1), c])
        }
      }
      if (spots.length < 4) continue
      const count = spots.length, spot = new Float32Array(count * 4), look = new Float32Array(count * 4)
      let low = Infinity, high = -Infinity
      for (let i = count - 1; i > 0; i--) { const k = Math.floor(random() * (i + 1)); [spots[i], spots[k]] = [spots[k]!, spots[i]!] }
      spots.forEach((s, i) => {
        spot.set([s[0]!, s[1]!, s[2]!, s[3]!], i * 4)
        look.set([s[4]!, s[5]!, s[6]!, (i + 0.5) / count], i * 4)
        low = Math.min(low, s[1]!); high = Math.max(high, s[1]!)
      })
      const geometry = scope.own(new THREE.InstancedBufferGeometry())
      geometry.setIndex(tuft.index)
      for (const name of ['position', 'normal', 'bend']) geometry.setAttribute(name, tuft.getAttribute(name))
      geometry.setAttribute('aSpot', new THREE.InstancedBufferAttribute(spot, 4))
      geometry.setAttribute('aLook', new THREE.InstancedBufferAttribute(look, 4))
      geometry.instanceCount = count
      const center = new THREE.Vector3(ox + CHUNK / 2, (low + high) / 2 + 0.4, oz + CHUNK / 2)
      geometry.boundingSphere = new THREE.Sphere(center, Math.hypot(CHUNK * 0.71, (high - low) / 2 + 0.9))
      const mesh = new THREE.Mesh(geometry, material)
      mesh.onBeforeRender = (_r, _s, camera) => {
        // Same falloff as the shader, taken at the chunk's nearest point: never draws dead tufts.
        const e = camera.matrixWorld.elements
        const away = Math.max(0, Math.hypot(e[12]! - center.x, e[13]! - center.y, e[14]! - center.z) - CHUNK * 0.75)
        const keep = dials.density * lerp(1, 0.16, smooth(9 * dials.reach, 46 * dials.reach, away))
        geometry.instanceCount = Math.min(count, Math.ceil(count * keep) + 1)
        if (away > 11) geometry.setDrawRange(0, FAR_INDICES)
        else geometry.setDrawRange(FAR_INDICES, NEAR_INDICES)
        uDensity.value = dials.density
        uReach.value = dials.reach
      }
      scope.add(mesh, 'grass')
    }
  }
}

// ---------------------------------------------------------------------------------------------
// Wildflowers, plume grass and ferns share one instanced shader

/** Tiny triangle soup writer: position, soft normal, bend, bloom (0 = leaf, 1 = tinted petal), shade. */
class Sprig {
  private readonly p: number[] = []
  private readonly q: number[] = []
  tri(a: number[], b: number[], c: number[], bloom: number, sa: number, sb = sa, sc = sa): void {
    for (const [v, s] of [[a, sa], [b, sb], [c, sc]] as const) {
      this.p.push(v[0]!, v[1]!, v[2]!)
      this.q.push(v[1]!, bloom, s)
    }
  }
  blade(x: number, z: number, y0: number, y1: number, w: number, lx: number, lz: number, a: number, s0: number, s1: number): void {
    const c = Math.cos(a) * w, d = Math.sin(a) * w
    this.tri([x - c, y0, z - d], [x + c, y0, z + d], [x + lx, y1, z + lz], 0, s0, s0, s1)
  }
  stem(x0: number, y0: number, z0: number, x1: number, y1: number, z1: number, w: number): void {
    for (const [dx, dz] of [[w, 0], [0, w]] as const) {
      this.tri([x0 - dx, y0, z0 - dz], [x0 + dx, y0, z0 + dz], [x1 + dx * 0.6, y1, z1 + dz * 0.6], 0, 0.5, 0.5, 0.9)
      this.tri([x0 - dx, y0, z0 - dz], [x1 + dx * 0.6, y1, z1 + dz * 0.6], [x1 - dx * 0.6, y1, z1 - dz * 0.6], 0, 0.5, 0.9, 0.9)
    }
  }
  build(): THREE.BufferGeometry {
    const g = new THREE.BufferGeometry()
    g.setAttribute('position', new THREE.Float32BufferAttribute(this.p, 3))
    g.setAttribute('normal', new THREE.Float32BufferAttribute(new Float32Array(this.p.length).map((_, i) => i % 3 === 1 ? 1 : 0), 3))
    g.setAttribute('sprig', new THREE.Float32BufferAttribute(this.q, 3))
    return g
  }
}

function daisy(petals: number, radius: number, cup: number, height: number, heads: number): THREE.BufferGeometry {
  const s = new Sprig(), random = makeRandom(petals * 97 + heads)
  for (let h = 0; h < heads; h++) {
    const a = h * 2.4 + 0.4, out = h ? 0.07 + random() * 0.08 : 0, y = height * (h ? 0.62 + random() * 0.26 : 1), size = radius * (h ? 0.8 : 1)
    const x = Math.cos(a) * out, z = Math.sin(a) * out, tx = -0.35 + (random() - 0.5) * 0.5, tz = 0.42 + (random() - 0.5) * 0.4
    s.stem(x * 0.3, 0, z * 0.3, x, y, z, 0.007)
    const point = (ang: number, r: number, lift: number): number[] => {
      const px = Math.cos(ang) * r, pz = Math.sin(ang) * r
      return [x + px, y + lift - px * tx - pz * tz, z + pz]
    }
    for (let i = 0; i < petals; i++) {
      const m = (i / petals) * Math.PI * 2, w = (Math.PI / petals) * 0.92
      const c = point(m, size * 0.12, 0), l = point(m - w, size * 0.74, cup * 0.7), r = point(m + w, size * 0.74, cup * 0.7), t = point(m, size, cup)
      s.tri(c, r, l, 1, 0.62, 0.95, 0.95); s.tri(l, r, t, 1, 0.95, 0.95, 1.12)
    }
    for (let i = 0; i < 5; i++) s.tri(point(0, 0, size * 0.26), point(((i + 1) / 5) * 6.283, size * 0.27, size * 0.1), point((i / 5) * 6.283, size * 0.27, size * 0.1), 2, 1.1, 0.8, 0.8)
  }
  for (let i = 0; i < 4; i++) { const a = i * 1.7; s.blade(0, 0, 0, height * 0.42, 0.013, Math.cos(a) * 0.13, Math.sin(a) * 0.13, a + 1.57, 0.4, 0.85) }
  return s.build()
}

function lupine(): THREE.BufferGeometry {
  const s = new Sprig(), random = makeRandom(5)
  for (let h = 0; h < 3; h++) {
    const a = h * 2.2, x = Math.cos(a) * 0.1 * (h ? 1 : 0), z = Math.sin(a) * 0.1 * (h ? 1 : 0), top = [0.78, 0.6, 0.5][h]!, start = top * 0.38
    s.stem(x * 0.4, 0, z * 0.4, x, top * 0.96, z, 0.008)
    const tiers = 7
    for (let t = 0; t < tiers; t++) {
      const k = t / tiers, y = lerp(start, top, k), r = lerp(0.07, 0.016, k ** 1.4), n = 4
      for (let i = 0; i < n; i++) {
        const b = (i / n) * 6.283 + t * 0.65 + random() * 0.2, c = Math.cos(b), d = Math.sin(b), e = 0.55
        const sh = lerp(0.72, 1.3, k)
        s.tri([x + Math.cos(b - e) * r * 0.5, y, z + Math.sin(b - e) * r * 0.5], [x + Math.cos(b + e) * r * 0.5, y, z + Math.sin(b + e) * r * 0.5], [x + c * r, y + 0.052, z + d * r], 1, sh * 0.7, sh * 0.7, sh)
        s.tri([x + Math.cos(b - e) * r * 0.75, y + 0.02, z + Math.sin(b - e) * r * 0.75], [x + c * r * 1.2, y - 0.012, z + d * r * 1.2], [x + Math.cos(b + e) * r * 0.75, y + 0.02, z + Math.sin(b + e) * r * 0.75], 1, sh * 0.85, sh * 1.1, sh * 0.85)
      }
    }
  }
  for (let i = 0; i < 9; i++) { const a = i * 0.7 + 0.2; s.blade(Math.cos(a) * 0.06, Math.sin(a) * 0.06, 0.02, 0.2 + (i % 3) * 0.05, 0.022, Math.cos(a) * 0.17, Math.sin(a) * 0.17, a + 1.57, 0.5, 0.95) }
  return s.build()
}

/** Feathered golden seed heads: the backlit foreground's jewellery. */
function plume(): THREE.BufferGeometry {
  const s = new Sprig(), random = makeRandom(31)
  for (let h = 0; h < 5; h++) {
    const a = h * 2.5, bx = Math.cos(a) * 0.05, bz = Math.sin(a) * 0.05, top = 0.72 + random() * 0.4, lx = Math.cos(a) * (0.1 + random() * 0.12), lz = Math.sin(a) * (0.1 + random() * 0.12)
    const at = (t: number): number[] => [bx + lx * t * t, top * t, bz + lz * t * t]
    const m = at(0.62), e = at(1)
    s.stem(bx, 0, bz, m[0]!, m[1]!, m[2]!, 0.006)
    s.stem(m[0]!, m[1]!, m[2]!, e[0]!, e[1]!, e[2]!, 0.004)
    // Wheat-like ear: slim awns raking up and out in alternating planes.
    for (let i = 0; i < 9; i++) {
      const t = 0.64 + (i / 9) * 0.34, c = at(t), b = a + i * 1.9, long = 0.085 * (1.1 - i * 0.06)
      for (const side of [-1, 1]) {
        const ox = Math.cos(b) * side, oz = Math.sin(b) * side
        s.tri([c[0]! - oz * 0.007, c[1]! - 0.012, c[2]! + ox * 0.007], [c[0]! + oz * 0.007, c[1]! + 0.012, c[2]! - ox * 0.007], [c[0]! + ox * long * 0.42, c[1]! + long, c[2]! + oz * long * 0.42], 1, 0.6, 0.75, 1.15)
      }
    }
  }
  for (let i = 0; i < 7; i++) { const a = i * 0.9; s.blade(Math.cos(a) * 0.04, Math.sin(a) * 0.04, 0, 0.42 + (i % 3) * 0.1, 0.012, Math.cos(a) * 0.22, Math.sin(a) * 0.22, a + 1.57, 0.45, 1) }
  return s.build()
}

function fern(): THREE.BufferGeometry {
  const s = new Sprig(), random = makeRandom(62)
  for (let f = 0; f < 9; f++) {
    const a = (f / 9) * 6.283 + random() * 0.4, len = 0.55 + random() * 0.3, c = Math.cos(a), d = Math.sin(a), arch = 0.5 + random() * 0.18
    const at = (t: number): number[] => [c * len * t, 0.04 + arch * Math.sin(t * 2.25) * (1 - 0.22 * t), d * len * t]
    for (let i = 0; i < 8; i++) {
      const t = 0.12 + (i / 8) * 0.88, p = at(t), n = at(Math.min(1, t + 0.12)), w = 0.135 * Math.sin(Math.PI * (0.18 + 0.8 * (i / 8))), sh = 0.6 + t * 0.5
      for (const side of [-1, 1]) {
        const o = [p[0]! - d * w * side + c * 0.055, p[1]! - 0.035, p[2]! + c * w * side + d * 0.055]
        s.tri(p, side > 0 ? o : n, side > 0 ? n : o, 0, sh * 0.75, sh * 1.1, sh)
      }
    }
  }
  return s.build()
}

const PETAL = {
  rose: 0xe2356f, blush: 0xf59ab5, coral: 0xf2502a, violet: 0x8d5be0, indigo: 0x6a78e8,
  cream: 0xfff2d4, sun: 0xffbe22, gold: 0xcf9a45, leaf: 0x5f9a2c, deepleaf: 0x3a7a2e,
}
type Species = 'cosmos' | 'poppy' | 'lupine' | 'plume' | 'fern'
/** species, tint, x, z, half-length, half-width, heading, count, size */
type Drift = readonly [Species, keyof typeof PETAL, number, number, number, number, number, number, number]

/** Planting plan. Drifts follow the trail's curves and lead the eye: foreground, creek, Relay. */
const DRIFTS: readonly Drift[] = [
  // Foreground sweep, left of the trail
  ['cosmos', 'rose', -4.3, 12.6, 1.9, 0.8, -0.5, 58, 1.1], ['cosmos', 'blush', -5.6, 11.2, 2.2, 1, -0.5, 44, 1.05],
  ['lupine', 'violet', -6.4, 13.3, 1.8, 0.9, -0.3, 40, 1.05], ['lupine', 'indigo', -5.1, 6.2, 2, 0.8, -1.1, 44, 1],
  ['plume', 'gold', -3.4, 14.6, 1.1, 0.7, 0.2, 22, 0.95], ['plume', 'gold', -7.8, 11.8, 2.4, 1.1, -0.4, 40, 1.15],
  ['cosmos', 'cream', -3.9, 9.4, 1.6, 0.6, -1, 44, 0.85],
  // Foreground sweep, right of the trail
  ['poppy', 'coral', 3.9, 13, 1.9, 0.8, 0.45, 56, 1.05], ['poppy', 'sun', 5.4, 11.7, 1.8, 0.8, 0.5, 42, 0.95],
  ['cosmos', 'cream', 3.1, 10.4, 1.7, 0.6, 0.7, 42, 0.85], ['plume', 'gold', 4.8, 14.6, 1.6, 0.8, 0, 32, 1.05],
  ['lupine', 'violet', 6.8, 13.2, 1.7, 0.9, 0.3, 36, 1.05], ['plume', 'gold', 8.6, 9.2, 2.2, 1.2, 0.5, 34, 1.15],
  // Drifts down to the ford
  ['poppy', 'coral', 3, 5.6, 2, 0.8, 0.9, 46, 1], ['cosmos', 'rose', 5.9, 3.7, 2, 1, 0.6, 46, 1],
  ['lupine', 'indigo', 3.7, -2.1, 1.7, 0.9, 1.1, 42, 1.05], ['cosmos', 'cream', -4.6, 1.8, 2, 0.8, -0.8, 40, 0.9],
  ['poppy', 'sun', -5.9, -2.4, 2, 0.7, -0.5, 36, 0.95], ['cosmos', 'blush', -2.4, -3.8, 1.8, 0.7, -0.9, 38, 1],
  ['lupine', 'violet', 8.2, -3.4, 2.2, 0.8, 0.3, 42, 1.05], ['cosmos', 'rose', 13.6, -1.7, 2.2, 0.9, -0.5, 40, 1],
  // Relay terraces: cool blues and creams against ivory
  ['lupine', 'indigo', 0.8, -14.9, 2.3, 0.8, 0.2, 46, 1.1], ['cosmos', 'cream', 9.2, -14.2, 2.4, 0.7, 0.1, 42, 1],
  ['lupine', 'violet', 14.3, -16.2, 2.4, 0.8, -0.2, 42, 1.1], ['cosmos', 'blush', 2, -19, 1.7, 0.8, 0.8, 34, 1],
  ['poppy', 'coral', 12.4, -20.2, 2, 0.6, -0.1, 36, 1.05], ['lupine', 'indigo', 18, -24.4, 1.8, 0.9, -1.2, 36, 1.1],
  ['cosmos', 'cream', 5.2, -28.6, 1.8, 0.9, 1.2, 34, 1], ['cosmos', 'rose', 15.4, -29.6, 2, 0.9, 0.7, 34, 1],
  // Aqueduct meadow and the far banks
  ['poppy', 'coral', -14.5, -4.8, 2.6, 1, 0.4, 48, 1.05], ['lupine', 'violet', -18.4, -6.6, 2.8, 1.1, 0.9, 50, 1.1],
  ['cosmos', 'cream', -21, -13, 2.6, 1.1, 0.9, 46, 1], ['cosmos', 'rose', -17.2, -19.6, 2.6, 1, 1, 46, 1.05],
  ['lupine', 'indigo', -16.4, -25, 2, 0.9, 1, 34, 1.1], ['poppy', 'sun', -27, -17, 2.4, 1, 1, 36, 1],
  ['cosmos', 'blush', 21.5, 1.6, 2.4, 0.9, -0.5, 40, 1], ['poppy', 'coral', 24, -10.4, 2.8, 1.1, -0.2, 46, 1.05],
  ['lupine', 'violet', 25.8, -15, 2.4, 1, 0.4, 40, 1.1], ['cosmos', 'cream', 31, -13.4, 2.6, 1.1, 0.7, 38, 1],
  // Meadow behind spawn, for whoever turns around
  ['cosmos', 'rose', -5.5, 21, 2.6, 1.1, 0.8, 50, 1.05], ['lupine', 'violet', 6.2, 20.6, 2.6, 1.1, -0.6, 48, 1.1],
  ['poppy', 'coral', -2.6, 27.4, 2.4, 1, 1.2, 44, 1], ['cosmos', 'cream', 6, 27.4, 2.4, 1, 0.3, 40, 1], ['poppy', 'sun', -15, 21, 3, 1.3, 0.2, 48, 1],
  ['lupine', 'indigo', 17, 22, 2.8, 1.2, -0.4, 46, 1.1], ['plume', 'gold', -11, 17.5, 3, 1.4, 0.4, 44, 1.2], ['plume', 'gold', 12, 17, 3, 1.4, -0.4, 44, 1.2],
  // Reeds along the water
  ['plume', 'gold', -7.4, -7.2, 2, 0.35, 0.15, 24, 1.25], ['plume', 'gold', 6.8, -6, 2.2, 0.35, 0, 26, 1.25], ['plume', 'gold', -12.6, -17, 1.8, 0.4, 1.5, 22, 1.3],
  ['plume', 'gold', 20.4, -0.6, 2, 0.4, -0.6, 24, 1.25], ['plume', 'gold', -19.6, -31.4, 2, 0.5, -0.6, 22, 1.3],
]

export function buildWildflowers(scope: Scope, shared: Shared, mask: GroundMask, layout: ArenaLayout): (dials: FloraDials) => void {
  const shapes: Record<Species, THREE.BufferGeometry> = {
    cosmos: daisy(8, 0.088, 0.012, 0.52, 3), poppy: daisy(5, 0.092, 0.052, 0.46, 3), lupine: lupine(), plume: plume(), fern: fern(),
  }
  const plants: Record<Species, number[]> = { cosmos: [], poppy: [], lupine: [], plume: [], fern: [] }
  const random = makeRandom(24601), tint = new THREE.Color()
  const plant = (species: Species, hex: number, x: number, z: number, size: number): void => {
    const y = groundHeight(x, z)
    if (y < 0.16 || mask.read(x, z, 0) > 0.22 || mask.read(x, z, 3) < 0.6) return
    if (BEACONS.some((b) => Math.hypot(x - b.x, z - b.z) < 1.1) || Math.hypot(x - layout.relay.x, z - layout.relay.z) < 4.3) return
    tint.setHex(hex).offsetHSL((random() - 0.5) * 0.02, 0, (random() - 0.5) * 0.09)
    plants[species].push(x, y - 0.02, z, random() * 6.283, size * (0.78 + random() * 0.44), tint.r, tint.g, tint.b)
  }
  for (const [species, color, x, z, long, wide, heading, count, size] of DRIFTS) {
    const c = Math.cos(heading), s = Math.sin(heading)
    for (let i = 0; i < count; i++) {
      // Dense heart, loose fringe.
      const a = random() * 6.283, r = Math.pow(random(), 0.72) * 1.25, u = Math.cos(a) * r * long, v = Math.sin(a) * r * wide
      plant(species, PETAL[color], x + c * u - s * v, z + s * u + c * v, size)
    }
  }
  for (const t of layout.trees) {
    for (let i = 0; i < 3; i++) {
      const a = random() * 6.283, r = 0.8 + random() * 1.7 * t.scale
      const x = t.x + Math.cos(a) * r, z = t.z + Math.sin(a) * r
      if (mask.read(x, z, 3) > 0.62) plant('fern', i ? PETAL.leaf : PETAL.deepleaf, x, z, 0.85 + random() * 0.5)
    }
  }
  for (const r of layout.rocks) {
    if (random() < 0.45) continue
    const a = random() * 6.283, d = Math.max(r.hx, r.hz) + 0.35
    plant('fern', PETAL.deepleaf, r.x + Math.cos(a) * d, r.z + Math.sin(a) * d, 0.7 + random() * 0.35)
  }

  const material = scope.own(new THREE.MeshLambertMaterial({ side: THREE.DoubleSide }))
  patch(material, 'sprig', { uTime: shared.uTime, uNoise: shared.uNoise, uSun: shared.uSun }, [
    ['common', `${WIND_GLSL}\nattribute vec3 sprig;\nattribute vec4 aSpot;\nattribute vec4 aTint;\nvarying vec3 vBlade;\nvarying float vGlow;`],
    ['beginnormal_vertex', 'objectNormal = normalize(vec3(-0.2, 1.0, -0.28));'],
    ['begin_vertex', /* glsl */ `
{
  vec3 wind = valeWind(aSpot.xz);
  float c = cos(aSpot.w), s = sin(aSpot.w), size = aTint.w;
  vec3 local = vec3(c * position.x - s * position.z, position.y, s * position.x + c * position.z) * size;
  float sway = sprig.x * sprig.x * size;
  float flutter = sin(uTime * 3.1 + aSpot.x * 4.0 + aSpot.z * 3.0) * 0.025;
  local.xz += (wind.xy * 0.5 + flutter) * sway;
  transformed = aSpot.xyz + local;
  vec3 stalk = vec3(0.1, 0.2, 0.03);
  vec3 leaf = mix(stalk, aTint.rgb * 0.62, step(sprig.y, 0.5) * step(aTint.r, aTint.g));
  vec3 heart = vec3(0.78, 0.42, 0.03);
  vBlade = (sprig.y < 0.5 ? leaf : sprig.y < 1.5 ? aTint.rgb : heart) * sprig.z;
  vGlow = 0.35 + 0.5 * min(sprig.y, 1.0);
}`],
  ], [
    ['common', 'varying vec3 vBlade;\nvarying float vGlow;\nuniform vec3 uSun;'],
    ['color_fragment', 'diffuseColor.rgb = vBlade;'],
    ['normal_fragment_maps', FOLIAGE_NORMAL],
    ['lights_fragment_end', TRANSLUCENT],
  ])

  const batches: { geometry: THREE.InstancedBufferGeometry; count: number }[] = []
  for (const species of Object.keys(plants) as Species[]) {
    const rows = plants[species], count = rows.length / 8, order = Array.from({ length: count }, (_, i) => i)
    for (let i = count - 1; i > 0; i--) { const k = Math.floor(random() * (i + 1)); [order[i], order[k]] = [order[k]!, order[i]!] }
    const spot = new Float32Array(count * 4), colors = new Float32Array(count * 4)
    order.forEach((from, i) => {
      for (let k = 0; k < 4; k++) spot[i * 4 + k] = rows[from * 8 + k]!
      colors.set([rows[from * 8 + 5]!, rows[from * 8 + 6]!, rows[from * 8 + 7]!, rows[from * 8 + 4]!], i * 4)
    })
    const shape = scope.own(shapes[species]), geometry = scope.own(new THREE.InstancedBufferGeometry())
    for (const name of ['position', 'normal', 'sprig']) geometry.setAttribute(name, shape.getAttribute(name))
    geometry.setAttribute('aSpot', new THREE.InstancedBufferAttribute(spot, 4))
    geometry.setAttribute('aTint', new THREE.InstancedBufferAttribute(colors, 4))
    geometry.instanceCount = count
    const mesh = new THREE.Mesh(geometry, material)
    mesh.frustumCulled = false
    scope.add(mesh, `flowers-${species}`)
    batches.push({ geometry, count })
  }
  return (dials) => { for (const b of batches) b.geometry.instanceCount = Math.ceil(b.count * lerp(0.35, 1, dials.density)) }
}

// ---------------------------------------------------------------------------------------------
// Pines

interface PineShape { height: number; reach: number; tiers: number; boughs: number; droop: number; lean: number; seed: number }
const PINES: readonly PineShape[] = [
  { height: 10.4, reach: 2.55, tiers: 12, boughs: 9, droop: 0.5, lean: 0.25, seed: 11 },
  { height: 9.2, reach: 2.95, tiers: 10, boughs: 9, droop: 0.38, lean: -0.35, seed: 23 },
  { height: 11.6, reach: 2.1, tiers: 13, boughs: 8, droop: 0.62, lean: 0.12, seed: 37 },
]

/** One hand-shaped conifer: flared trunk, then tiers of separate drooping, needled boughs. */
function pineGeometry(shape: PineShape): THREE.BufferGeometry {
  const random = makeRandom(shape.seed)
  const positions: number[] = [], normals: number[] = [], colors: number[] = [], flex: number[] = []
  const vertex = (p: THREE.Vector3, n: THREE.Vector3, r: number, g: number, b: number, f: number): void => {
    positions.push(p.x, p.y, p.z); normals.push(n.x, n.y, n.z); colors.push(r, g, b); flex.push(f)
  }
  const bow = (y: number): number => shape.lean * Math.sin((y / shape.height) * 2.4) * (y / shape.height)

  // Trunk
  const rings: [number, number][] = [[-0.4, 0.5], [0.05, 0.36], [0.5, 0.25], [1.6, 0.21], [shape.height * 0.45, 0.14], [shape.height * 0.93, 0.03]]
  const a = new THREE.Vector3(), b = new THREE.Vector3(), c = new THREE.Vector3(), d = new THREE.Vector3(), n = new THREE.Vector3(), m = new THREE.Vector3()
  const sides = 8
  const trunk = (out: THREE.Vector3, i: number, s: number): THREE.Vector3 => {
    const [y, r] = rings[i]!, t = (s / sides) * Math.PI * 2, flare = i < 2 ? 1 + 0.28 * Math.sin(s * 2.4 + shape.seed) : 1
    return out.set(Math.cos(t) * r * flare + bow(Math.max(0, y)), y, Math.sin(t) * r * flare)
  }
  for (let i = 0; i < rings.length - 1; i++) {
    for (let s = 0; s < sides; s++) {
      trunk(a, i, s); trunk(b, i, s + 1); trunk(c, i + 1, s + 1); trunk(d, i + 1, s)
      n.subVectors(d, a).cross(m.subVectors(b, a)).normalize()
      const v = 0.78 + random() * 0.4
      for (const p of [a, d, c, a, c, b]) vertex(p, n, 0.15 * v, 0.092 * v, 0.06 * v, 0)
    }
  }

  const spine = new THREE.Vector3(), out = new THREE.Vector3(), side = new THREE.Vector3(), soft = new THREE.Vector3()
  const pt = [0, 1, 2].map(() => new THREE.Vector3())
  for (let t = 0; t < shape.tiers; t++) {
    const k = t / (shape.tiers - 1)
    const y = lerp(shape.height * 0.17, shape.height * 0.94, Math.pow(k, 0.92))
    const len = shape.reach * Math.pow(1 - k * 0.93, 0.86) * (0.9 + random() * 0.2) * (t === 0 ? 0.8 : 1)
    const boughs = Math.max(5, Math.round(shape.boughs * (1 - k * 0.42)))
    for (let q = 0; q < boughs; q++) {
      const ang = (q / boughs) * Math.PI * 2 + t * 1.13 + (random() - 0.5) * 0.3
      const reach = len * (0.8 + random() * 0.32), drop = shape.droop * (0.75 + random() * 0.5) * (1 - k * 0.4), rise = (random() - 0.5) * 0.2
      out.set(Math.cos(ang), 0, Math.sin(ang)); side.set(-out.z, 0, out.x)
      const at = (target: THREE.Vector3, s: number, w: number): THREE.Vector3 => target
        .copy(out).multiplyScalar(reach * s + 0.06)
        .addScaledVector(side, w)
        .setY(y + rise + 0.18 * reach * Math.sin(s * 2.2) - drop * reach * s * s + 0.13 * reach * Math.pow(s, 5) - Math.abs(w) * 0.52)
        .setX(0).add(m.set(out.x * (reach * s + 0.06) + side.x * w + bow(y), 0, out.z * (reach * s + 0.06) + side.z * w))
        .setZ(out.z * (reach * s + 0.06) + side.z * w)
      const width = reach * 0.36 + 0.07, segs = 6
      const tone = 0.82 + random() * 0.36
      for (let g = 0; g < segs; g++) {
        const s0 = Math.max(0, g / segs - 0.07), s1 = Math.min(1, (g + 1.25) / segs)
        const w = width * Math.sin(Math.PI * Math.min(0.97, 0.2 + 0.74 * (g / segs))) * (0.86 + random() * 0.28)
        for (const dir of [-1, 1]) {
          at(pt[0]!, s0, 0); at(pt[1]!, s1, 0); at(pt[2]!, Math.min(1.04, s1 + 0.045), w * dir)
          const tri = dir > 0 ? [0, 1, 2] : [0, 2, 1]
          for (const i of tri) {
            const s = i === 0 ? s0 : s1, tip = i === 2 ? 1 : 0
            spine.copy(pt[i]!)
            // Rounded crown normals with a little per-bough pitch keep tiers distinct but soft.
            soft.set(out.x * 0.75, 0.62 + 0.25 * k, out.z * 0.75).addScaledVector(side, tip * dir * 0.4).normalize()
            const lit = (0.42 + 0.58 * s + tip * 0.22) * tone * (0.82 + 0.3 * k)
            vertex(spine, soft, 0.05 * lit + 0.055 * tip * s, 0.15 * lit + 0.085 * tip * s, 0.058 * lit + 0.006 * tip, s * s * (0.6 + 0.4 * tip))
          }
        }
      }
    }
    // Shadowed heart of each tier closes the crown without hiding the bough silhouettes.
    // The lowest tiers stay open: players walk beneath them and look up.
    if (t < 2) continue
    const r = len * 0.27, base = y - 0.1 * len, top = y + shape.height * 0.1
    for (let s = 0; s < 6; s++) {
      const t0 = (s / 6) * Math.PI * 2 + t, t1 = ((s + 1) / 6) * Math.PI * 2 + t
      a.set(Math.cos(t0) * r + bow(y), base, Math.sin(t0) * r); b.set(Math.cos(t1) * r + bow(y), base, Math.sin(t1) * r); c.set(bow(top), top, 0)
      soft.set(Math.cos((t0 + t1) / 2), 0.4, Math.sin((t0 + t1) / 2)).normalize()
      for (const p of [a, c, b]) vertex(p, soft, 0.016, 0.055, 0.026, 0)
    }
  }
  const geometry = new THREE.BufferGeometry()
  geometry.setAttribute('position', new THREE.Float32BufferAttribute(positions, 3))
  geometry.setAttribute('normal', new THREE.Float32BufferAttribute(normals, 3))
  geometry.setAttribute('color', new THREE.Float32BufferAttribute(colors, 3))
  geometry.setAttribute('flex', new THREE.Float32BufferAttribute(flex, 1))
  return geometry
}

/** Distant conifer: ragged star-shaped skirts, cheap enough to forest whole hillsides. */
function farPine(): THREE.BufferGeometry {
  const positions: number[] = [], normals: number[] = [], colors: number[] = [], points = 7, tiers = 5
  const push = (p: readonly number[], m: number, lift: number): void => {
    positions.push(p[0]!, p[1]!, p[2]!)
    normals.push(Math.cos(m) * 0.75, 0.66, Math.sin(m) * 0.75)
    colors.push(0.05 * lift, 0.14 * lift, 0.056 * lift)
  }
  for (let t = 0; t < tiers; t++) {
    const k = t / (tiers - 1), y = lerp(1.7, 8, k), r = lerp(2.5, 0.8, k), top = [0, y + lerp(2.9, 2.5, k), 0], tone = 0.8 + k * 0.4
    for (let s = 0; s < points; s++) {
      const m = ((s + t * 0.45) / points) * Math.PI * 2, w = Math.PI / points, long = r * (0.85 + ((s * 5 + t * 3) % 7) * 0.045)
      const tip = [Math.cos(m) * long, y - 0.62, Math.sin(m) * long]
      for (const side of [-1, 1]) {
        const notch = [Math.cos(m + w * side) * r * 0.55, y + 0.12, Math.sin(m + w * side) * r * 0.55]
        push(tip, m, 1.35 * tone); push(top, m, 0.62 * tone); push(notch, m + w * side, 0.55 * tone)
      }
    }
  }
  const geometry = new THREE.BufferGeometry()
  geometry.setAttribute('position', new THREE.Float32BufferAttribute(positions, 3))
  geometry.setAttribute('normal', new THREE.Float32BufferAttribute(normals, 3))
  geometry.setAttribute('color', new THREE.Float32BufferAttribute(colors, 3))
  return geometry
}

export function buildPines(scope: Scope, shared: Shared, layout: ArenaLayout): (dials: FloraDials) => void {
  const material = scope.own(new THREE.MeshLambertMaterial({ vertexColors: true, side: THREE.DoubleSide }))
  patch(material, 'pine', { uTime: shared.uTime, uNoise: shared.uNoise, uSun: shared.uSun }, [
    ['common', `${WIND_GLSL}\nattribute float flex;\nvarying float vGlow;`],
    ['begin_vertex', /* glsl */ `
#ifdef USE_INSTANCING
{
  vec3 root = instanceMatrix[3].xyz;
  vec3 wind = valeWind(root.xz);
  float tall = max(0.0, position.y) * 0.1;
  float beat = sin(uTime * 1.25 + root.x * 0.5 + root.z * 0.3);
  // Undo the instance yaw so every tree leans downwind together.
  vec3 downwind = normalize(vec3(wind.x, 0.0, wind.y) * mat3(instanceMatrix));
  transformed += downwind * tall * tall * (0.13 * wind.z + 0.035 * beat);
  transformed.y += flex * (sin(uTime * 2.1 + position.x * 1.7 + position.z * 1.3 + root.x) * 0.05 + 0.04 * wind.z);
}
#endif
vGlow = flex * 0.55;`],
  ], [
    ['common', 'varying float vGlow;\nuniform vec3 uSun;'],
    ['normal_fragment_maps', FOLIAGE_NORMAL],
    ['lights_fragment_end', TRANSLUCENT],
  ])
  const matrix = new THREE.Matrix4(), turn = new THREE.Quaternion(), up = new THREE.Vector3(0, 1, 0), tint = new THREE.Color()
  const position = new THREE.Vector3(), scale = new THREE.Vector3(), random = makeRandom(808)
  // Batched per variant and compass sector, so the view and the hero's shadow box can cull groves.
  const SECTORS = 5
  const sector = (x: number, z: number): number => Math.floor(((Math.atan2(z - layout.playCenter.z, x - layout.playCenter.x) / (Math.PI * 2) + 1) % 1) * SECTORS)
  const shapes = PINES.map(pineGeometry)
  for (let batch = 0; batch < PINES.length * SECTORS; batch++) {
    const variant = Math.floor(batch / SECTORS)
    const members = layout.trees.filter((t) => t.variant === variant && sector(t.x, t.z) === batch % SECTORS)
    if (!members.length) continue
    const mesh = scope.instanced(shapes[variant]!, material, members.length, `pines-${variant}`, true)
    members.forEach((t, i) => {
      matrix.compose(position.set(t.x, t.y - 0.05, t.z), turn.setFromAxisAngle(up, t.yaw), scale.set(t.scale * 0.98, t.scale, t.scale * 0.98))
      mesh.setMatrixAt(i, matrix)
      // Mostly blue-green pines, with the odd sun-gold larch as an accent.
      const larch = random() < 0.1 && Math.hypot(t.x, t.z - 14) > 16
      tint.setRGB(larch ? 3.4 : 0.92 + random() * 0.4, larch ? 1.75 : 0.95 + random() * 0.22, larch ? 0.55 : 0.85 + random() * 0.35)
      mesh.setColorAt(i, tint)
    })
    mesh.computeBoundingSphere()
  }

  // Forested hills beyond the rim. The sector behind the Relay stays low so its ring holds sky.
  const farMaterial = new THREE.MeshLambertMaterial({ vertexColors: true, side: THREE.DoubleSide })
  patch(farMaterial, 'far-pine', {}, [], [['normal_fragment_maps', FOLIAGE_NORMAL]])
  const spots: number[] = []
  for (let tries = 0; tries < 9000 && spots.length < 1500 * 5; tries++) {
    const a = random() * Math.PI * 2, r = 50.5 + Math.pow(random(), 1.2) * 150
    const x = layout.playCenter.x + Math.cos(a) * r, z = layout.playCenter.z + Math.sin(a) * r
    const grove = noise(x * 0.028 + 70, z * 0.028) * 0.7 + noise(x * 0.09, z * 0.09 + 20) * 0.3
    if (grove < 0.44 + random() * 0.16) continue
    if (polylineDistance(layout.creek.points, x, z) < 6 + r * 0.045) continue
    const y = groundHeight(x, z), size = (0.55 + random() * 0.6) * lerp(0.9, 1.35, smooth(55, 120, r))
    const depth = 17.75 - z, across = depth > 0 ? (x - 0.8) / depth : 9
    // Ceiling on treetops as seen from spawn: open behind the Relay, modest under the great peak.
    const ceiling = across > -0.02 && across < 0.47 ? 0.085 : across > -0.75 && across <= -0.02 ? 0.155 : 9
    if ((y + 10.5 * size - 4.8) / depth > ceiling) continue
    spots.push(x, y, z, size, random())
  }
  const count = spots.length / 5
  const far = scope.instanced(farPine(), farMaterial, count, 'forest', false, false)
  for (let i = 0; i < count; i++) {
    const [x, y, z, size, v] = spots.slice(i * 5, i * 5 + 5) as [number, number, number, number, number]
    matrix.compose(position.set(x, y - 0.3, z), turn.setFromAxisAngle(up, v * 6.283), scale.set(size, size * (0.92 + v * 0.28), size))
    far.setMatrixAt(i, matrix)
    const larch = (v * 37) % 1 < 0.07
    tint.setRGB(larch ? 3.2 : 0.85 + v * 0.5, larch ? 1.7 : 0.9 + v * 0.25, larch ? 0.5 : 1)
    far.setColorAt(i, tint)
  }
  far.computeBoundingSphere()
  return (dials) => { far.count = Math.ceil(count * lerp(0.45, 1, dials.density)) }
}

/** Sunlit pollen adrift over the meadow. */
export function buildMotes(scope: Scope, shared: Shared): THREE.Points {
  const random = makeRandom(4), count = 260, positions = new Float32Array(count * 3)
  for (let i = 0; i < count; i++) positions.set([random() * 40, random() * 7, random() * 40], i * 3)
  const geometry = scope.own(new THREE.BufferGeometry())
  geometry.setAttribute('position', new THREE.BufferAttribute(positions, 3))
  const material = scope.own(new THREE.PointsMaterial({ size: 0.055, color: new THREE.Color(1.5, 1.2, 0.68), transparent: true, opacity: 0.6, depthWrite: false, blending: THREE.AdditiveBlending, fog: false }))
  patch(material, 'motes', { uTime: shared.uTime }, [
    ['common', 'uniform float uTime;\nvarying float vTwinkle;'],
    ['begin_vertex', /* glsl */ `
{
  // An endless 40 m box of drift that wraps around the viewer.
  vec3 drift = vec3(uTime * 0.42, sin(uTime * 0.5 + position.x * 3.0) * 0.4, uTime * 0.24);
  vec3 cell = position + drift + vec3(sin(uTime * 0.6 + position.y * 5.0), 0.0, cos(uTime * 0.5 + position.y * 4.0)) * 0.5;
  transformed.xz = mod(cell.xz - cameraPosition.xz, 40.0) - 20.0 + cameraPosition.xz;
  transformed.y = cell.y + 0.5;
  vTwinkle = 0.35 + 0.65 * abs(sin(uTime * 1.3 + position.x * 9.0));
}`],
  ], [
    ['common', 'varying float vTwinkle;'],
    ['color_fragment', 'diffuseColor.a *= vTwinkle * smoothstep(0.5, 0.05, length(gl_PointCoord - 0.5));'],
  ])
  const points = new THREE.Points(geometry, material)
  points.frustumCulled = false
  points.renderOrder = 4
  scope.add(points, 'motes', false, false)
  return points
}
