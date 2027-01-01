import * as THREE from 'three'
import { BEACONS, groundHeight, SPAWN } from '@calyx/shared'
import type { ArenaLayout } from '@calyx/shared'
import { makeFoliageAtlas } from './foliageAtlas'
import type { Spray } from './foliageAtlas'
import { LEAF_LIGHT, plantMaterial, SOFT_NORMAL, treeMaterials } from './foliageMaterial'
import { BARK, DETAILS, DISTANT, FoliageMesh, grow, meshTree } from './foliageTrees'
import type { Habit } from './foliageTrees'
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

const atlases = new WeakMap<Shared, THREE.Texture>()
/** Trees and ground plants of one world draw from the same sheet of leaves. */
function foliageAtlas(scope: Scope, shared: Shared): THREE.Texture {
  let atlas = atlases.get(shared)
  if (!atlas) atlases.set(shared, atlas = scope.own(makeFoliageAtlas()))
  return atlas
}

type Rgb = readonly [number, number, number]
const mix = (a: Rgb, b: Rgb, t: number): Rgb => [lerp(a[0], b[0], t), lerp(a[1], b[1], t), lerp(a[2], b[2], t)]

/** Distances sampled once on a metre grid: metres past the nearest trail's edge, and from the creek's centre line. */
interface Lie { trail(x: number, z: number): number; creek(x: number, z: number): number }
const lies = new WeakMap<ArenaLayout, Lie>()
function lieOfLand(layout: ArenaLayout): Lie {
  const known = lies.get(layout)
  if (known) return known
  const half = layout.terrainHalf, n = half * 2 + 1, trail = new Float32Array(n * n), creek = new Float32Array(n * n)
  for (let j = 0; j < n; j++) {
    for (let i = 0; i < n; i++) {
      let d = Infinity
      for (const t of layout.trails) d = Math.min(d, polylineDistance(t.points, i - half, j - half) - t.halfWidth)
      trail[j * n + i] = d
      creek[j * n + i] = polylineDistance(layout.creek.points, i - half, j - half)
    }
  }
  const sample = (grid: Float32Array) => (x: number, z: number): number => {
    const fx = THREE.MathUtils.clamp(x + half, 0, n - 1.001), fz = THREE.MathUtils.clamp(z + half, 0, n - 1.001), i = Math.floor(fx), j = Math.floor(fz), k = j * n + i
    return lerp(lerp(grid[k]!, grid[k + 1]!, fx - i), lerp(grid[k + n]!, grid[k + n + 1]!, fx - i), fz - j)
  }
  const lie = { trail: sample(trail), creek: sample(creek) }
  lies.set(layout, lie)
  return lie
}
/** Where the meadow stays green: creek flats, trail margins, tree shade and damp hollows. 0..1 */
function lushness(lie: Lie, x: number, z: number, shade: number): number {
  const hollow = smooth(0.47, 0.68, noise(x * 0.1 + 90, z * 0.1 + 14) * 0.72 + noise(x * 0.31 + 4, z * 0.31) * 0.28)
  return THREE.MathUtils.clamp(0.9 * smooth(10.5, 3.5, lie.creek(x, z)) + 0.5 * smooth(2.2, 0.3, lie.trail(x, z)) + 0.8 * hollow + 1.1 * (1 - shade), 0, 1)
}
/** Broad stands of tall late-summer grass, with open turf between them. */
function stand(x: number, z: number): number {
  return smooth(0.38, 0.6, noise(x * 0.085 + 40, z * 0.085 + 7) * 0.68 + noise(x * 0.26, z * 0.26 + 9) * 0.32)
}
function nearFeature(layout: ArenaLayout, x: number, z: number): boolean {
  return Math.hypot(x - layout.relay.x, z - layout.relay.z) < 4.2 || BEACONS.some((q) => Math.hypot(x - q.x, z - q.z) < 1)
}

// ---------------------------------------------------------------------------------------------
// Meadow turf: fine blades, a few of them already straw

const CHUNK = 11.2
/** Each tuft mixes long arching blades with a short green understorey that only matters up close. */
const LONG = 12, SHORT = 36
/** Index layout: long blades as single triangles (far), then long blades curved plus the short ones (near). */
const FAR_INDICES = LONG * 3, NEAR_INDICES = LONG * 15 + SHORT * 3

/** `position` roots each blade; `normal.xz` carries its lean, which the shader scales with height. */
function bladeTuft(): THREE.BufferGeometry {
  const random = makeRandom(77), positions: number[] = [], leans: number[] = [], edges: number[] = [], simple: number[] = [], curved: number[] = []
  for (let b = 0; b < LONG + SHORT; b++) {
    const a = b * 2.4 + random() * 0.9, out = Math.sqrt(random()) * 0.24
    const x = Math.cos(a) * out, z = Math.sin(a) * out, facing = a + Math.PI / 2 + (random() - 0.5) * 1.6
    const long = b < LONG, tall = long ? 0.55 + random() * 0.5 : 0.3 + random() * 0.38, lean = 0.12 + random() * random() * (long ? 0.85 : 0.5), width = 0.7 + random() * 0.6, base = positions.length / 3
    const way = a + (random() - 0.5) * 1.4, lx = Math.cos(way) * lean, lz = Math.sin(way) * lean, hue = random()
    for (const [t, w] of long ? [[0, 0.75], [0.36, 1], [0.7, 0.72], [1, 0]] as const : [[0, 1], [1, 0]] as const) {
      for (const side of w ? [-1, 1] : [0]) {
        positions.push(x, tall * t * (1 - 0.3 * lean * t), z)
        leans.push(lx * t * t, 1, lz * t * t)
        edges.push(Math.cos(facing) * width * w * side, Math.sin(facing) * width * w * side, t, long ? hue : hue * 0.999 - 1)
      }
    }
    if (!long) { curved.push(base, base + 1, base + 2); continue }
    simple.push(base, base + 1, base + 6)
    for (const k of [0, 2]) curved.push(base + k, base + k + 1, base + k + 3, base + k, base + k + 3, base + k + 2)
    curved.push(base + 4, base + 5, base + 6)
  }
  const geometry = new THREE.BufferGeometry()
  geometry.setAttribute('position', new THREE.Float32BufferAttribute(positions, 3))
  geometry.setAttribute('normal', new THREE.Float32BufferAttribute(leans, 3))
  geometry.setAttribute('edge', new THREE.Float32BufferAttribute(edges, 4))
  geometry.setIndex([...simple, ...curved])
  return geometry
}

export function buildGrass(scope: Scope, shared: Shared, mask: GroundMask, layout: ArenaLayout, dials: FloraDials): void {
  const tuft = scope.own(bladeTuft())
  const material = scope.own(new THREE.MeshLambertMaterial({ side: THREE.DoubleSide }))
  const uDensity = { value: 1 }, uReach = { value: 1 }
  patch(material, 'grass', { uTime: shared.uTime, uNoise: shared.uNoise, uDensity, uReach }, [
    ['common', /* glsl */ `${WIND_GLSL}
attribute vec4 edge;    /* half-width direction x, z; height along the blade; per-blade random, less one for short blades */
attribute vec4 aSpot;   /* x, y, z, yaw */
attribute vec4 aLook;   /* height, warmth, tone, rank */
uniform float uDensity;
uniform float uReach;
varying vec3 vBlade;
varying float vGlow;`],
    ['beginnormal_vertex', /* glsl */ `
vec2 grassTurn = vec2(cos(aSpot.w), sin(aSpot.w));
mat2 grassSpin = mat2(grassTurn.x, grassTurn.y, -grassTurn.y, grassTurn.x);
vec2 grassFace = grassSpin * vec2(-edge.y, edge.x);
objectNormal = normalize(vec3(grassSpin * normal.xz * 0.7, 0.0).xzy + vec3(grassFace.x * 0.22, 1.0, grassFace.y * 0.22));`],
    ['begin_vertex', /* glsl */ `
{
  vec3 wind = valeWind(aSpot.xz);
  float away = distance(cameraPosition, aSpot.xyz);
  // Rank-ordered thinning: tufts shrink away one by one instead of popping in bands.
  float keep = uDensity * mix(1.0, 0.16, smoothstep(9.0 * uReach, 46.0 * uReach, away));
  float h = aLook.x * smoothstep(keep, keep * 0.8 - 0.02, aLook.w) * smoothstep(0.35, 1.1, away);
  // Blades stay about a pixel wide as they recede, which keeps the meadow from shimmering.
  float half_ = max(0.0026 + 0.0075 * aLook.x, away * 0.0006) * (1.0 + 0.9 * smoothstep(14.0, 46.0, away)) * step(0.01, h);
  float bend = edge.z, sway = bend * bend * h;
  vec2 flat2 = grassSpin * (position.xz * (1.0 + 0.6 * smoothstep(12.0, 40.0, away)) + normal.xz * h * 1.15 + edge.xy * half_);
  transformed = aSpot.xyz + vec3(flat2.x + wind.x * sway * 0.55, position.y * h - sway * wind.z * 0.14, flat2.y + wind.y * sway * 0.55);
  transformed.y -= 0.02;

  float low = step(edge.w, -0.0005), chance = edge.w + low;
  float own = chance * 0.62 + aLook.z * 0.38;
  vec3 green = mix(vec3(0.036, 0.08, 0.018), vec3(0.108, 0.168, 0.042), own);
  vec3 dry = mix(vec3(0.15, 0.115, 0.034), vec3(0.37, 0.265, 0.1), own);
  float turned = clamp(aLook.y * 1.35 - 0.28 - low * 0.4 + (fract(chance * 7.3) - 0.5) * 0.62, 0.0, 1.0);
  vec3 tip = mix(green, dry, turned) * (1.0 + 0.22 * wind.z);
  vec3 root = mix(vec3(0.014, 0.032, 0.007), vec3(0.05, 0.04, 0.014), turned) * (1.0 + 1.2 * low);
  float up = mix(bend, 0.66, smoothstep(14.0, 50.0, away));
  vBlade = mix(root, tip, smoothstep(0.0, 0.8, up));
  vGlow = 0.85 * up;
}`],
  ], [
    ['common', 'varying vec3 vBlade;'],
    ['lights_lambert_pars_fragment', LEAF_LIGHT],
    ['color_fragment', 'diffuseColor.rgb = vBlade;'],
    ['normal_fragment_maps', SOFT_NORMAL],
  ])

  const lie = lieOfLand(layout), random = makeRandom(1337), half = 56, cells = (half * 2) / CHUNK
  const step = 0.21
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
          // Turf bites into the path in tongues and breaks up into stray tufts.
          const trail = mask.read(x, z, 0), bite = noise(x * 1.15 + 5, z * 1.15) * 0.62 + noise(x * 3.1, z * 3.1 + 8) * 0.38
          if (trail > 0.06 + bite * bite * 1.15 + b * 0.12) continue
          const e = 0.45, rise = Math.hypot(groundHeight(x + e, z) - groundHeight(x - e, z), groundHeight(x, z + e) - groundHeight(x, z - e)) / (2 * e)
          if (rise > 1.15 + c * 0.35) continue
          const shade = mask.read(x, z, 3)
          if (shade < 0.52 || nearFeature(layout, x, z)) continue
          const warm = mask.read(x, z, 2), clump = noise(x * 0.62 + 9, z * 0.62), tall = stand(x, z)
          // Bare thin places keep the turf from reading as a carpet.
          if (noise(x * 0.47 + 61, z * 0.47 + 12) < 0.27 && b < 0.72) continue
          let h = lerp(0.1, 0.27, clump * 0.55 + a * 0.45) * lerp(1, 1.8, tall)
          h *= 1 - 0.5 * smooth(0.02, 0.4, trail)
          // A low lawn around spawn keeps the hero's silhouette and feet readable.
          h *= lerp(0.7, 1, smooth(1.2, 3.8, Math.hypot(x - SPAWN.x, (z - SPAWN.z - 0.8) * 0.75)))
          const dry = THREE.MathUtils.clamp(0.16 + warm * 0.42 + tall * 0.34 - lushness(lie, x, z, shade) * 0.78, 0, 1)
          spots.push([x, y, z, random() * 6.283, h, dry, c])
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
      for (const name of ['position', 'normal', 'edge']) geometry.setAttribute(name, tuft.getAttribute(name))
      geometry.setAttribute('aSpot', new THREE.InstancedBufferAttribute(spot, 4))
      geometry.setAttribute('aLook', new THREE.InstancedBufferAttribute(look, 4))
      geometry.instanceCount = count
      const center = new THREE.Vector3(ox + CHUNK / 2, (low + high) / 2 + 0.2, oz + CHUNK / 2)
      geometry.boundingSphere = new THREE.Sphere(center, Math.hypot(CHUNK * 0.71, (high - low) / 2 + 0.7))
      const mesh = new THREE.Mesh(geometry, material)
      mesh.onBeforeRender = (_r, _s, camera) => {
        // Same falloff as the shader, taken at the chunk's nearest point: never draws dead tufts.
        const e = camera.matrixWorld.elements
        const away = Math.max(0, Math.hypot(e[12]! - center.x, e[13]! - center.y, e[14]! - center.z) - CHUNK * 0.75)
        const keep = dials.density * lerp(1, 0.16, smooth(9 * dials.reach, 46 * dials.reach, away))
        geometry.instanceCount = Math.min(count, Math.ceil(count * keep) + 1)
        if (away > 7) geometry.setDrawRange(0, FAR_INDICES)
        else geometry.setDrawRange(FAR_INDICES, NEAR_INDICES)
        uDensity.value = dials.density
        uReach.value = dials.reach
      }
      scope.add(mesh, 'grass')
    }
  }
}

// ---------------------------------------------------------------------------------------------
// Understorey: tall grasses, bracken, scrub and wildflowers

const UP = new THREE.Vector3(0, 1, 0)

/** Crossed, outward-leaning cards of one drawn plant. */
function sheaf(spray: Spray, cards: number, width: number, lean: number, seed: number): THREE.BufferGeometry {
  const mesh = new FoliageMesh(), random = makeRandom(seed), clump = new THREE.Vector3(0, -0.5, 0)
  for (let i = 0; i < cards; i++) {
    const a = (i / cards) * Math.PI * 2 + random() * 0.5, out = new THREE.Vector3(Math.cos(a), 0, Math.sin(a))
    mesh.card(out.clone().multiplyScalar(-0.03 - random() * 0.03), out.clone().multiplyScalar(lean * (0.5 + random())).add(UP), new THREE.Vector3().crossVectors(UP, out),
      0.86 + random() * 0.22, width, spray, 2, 0.3, clump, 0.86 + random() * 0.14, 0, random(), random() < 0.5)
  }
  return mesh.rooted(0.9).build()
}
function bracken(seed: number): THREE.BufferGeometry {
  const mesh = new FoliageMesh(), random = makeRandom(seed), clump = new THREE.Vector3(0, -0.35, 0)
  for (let i = 0; i < 9; i++) {
    const a = i * 2.4 + random() * 0.5, out = new THREE.Vector3(Math.cos(a), 0, Math.sin(a)), length = 0.72 + random() * 0.42
    mesh.card(out.clone().multiplyScalar(0.04), out.clone().multiplyScalar(0.3 + random() * 0.45).add(UP), new THREE.Vector3().crossVectors(UP, out),
      length, length * 0.66, 'frond', 4, 0.75 + random() * 0.6, clump, 0.8 + random() * 0.2, 0, random(), random() < 0.5)
  }
  return mesh.rooted(0.7, 0.36).build()
}
/** Knee-high woody scrub with gaps to see through. */
function scrub(spray: Spray, seed: number): THREE.BufferGeometry {
  const mesh = new FoliageMesh(), random = makeRandom(seed), clump = new THREE.Vector3(0, 0.15, 0)
  for (let i = 0; i < 4; i++) {
    const a = i * 1.7, out = new THREE.Vector3(Math.cos(a), 0, Math.sin(a))
    mesh.card(new THREE.Vector3(0, -0.03, 0), out.clone().multiplyScalar(0.35).add(UP), new THREE.Vector3().crossVectors(UP, out), 0.85, 0.8, 'twig', 1, 0, clump, 0.7, 0, random(), i % 2 === 0)
  }
  for (let i = 0; i < 19; i++) {
    const a = i * 2.4, k = (i + 0.5) / 19, r = Math.sqrt(k) * 0.44, out = new THREE.Vector3(Math.cos(a), 0, Math.sin(a))
    const from = out.clone().multiplyScalar(r).setY(0.5 * (1 - k * 0.8) + random() * 0.14)
    const along = out.clone().multiplyScalar(0.35 + k * 0.9).setY(0.9 - k * 0.45 + (random() - 0.5) * 0.5)
    const side = new THREE.Vector3().crossVectors(UP, out).add(new THREE.Vector3(0, random() - 0.5, 0))
    mesh.card(from, along, side, 0.44 + random() * 0.18, 0.46, spray, 1, 0.3, clump, lerp(0.7, 1, k), 0, random(), random() < 0.5)
  }
  return mesh.rooted(0.85, 0.42).build()
}

type Plant = 'tussock' | 'straw' | 'bracken' | 'scrub' | 'thicket' | 'yarrow' | 'knapweed' | 'sage'
/** Muted, sun-faded petals. Linear colour. */
const PETAL = {
  cream: [0.62, 0.55, 0.4], rose: [0.58, 0.13, 0.27], lilac: [0.34, 0.17, 0.52], gold: [0.62, 0.34, 0.05], rust: [0.58, 0.15, 0.04], slate: [0.19, 0.18, 0.5],
} satisfies Record<string, Rgb>
/** species, tint, x, z, half-length, half-width, heading, count */
type Drift = readonly ['yarrow' | 'knapweed' | 'sage', keyof typeof PETAL, number, number, number, number, number, number]

/** Planting plan. Loose drifts follow the trail's curves and lead the eye: foreground, creek, Relay. */
const DRIFTS: readonly Drift[] = [
  // Foreground, left of the trail
  ['knapweed', 'rose', -4.6, 12.2, 2.3, 0.8, -0.5, 9], ['yarrow', 'cream', -5.6, 10.2, 2.4, 0.9, -0.6, 8], ['sage', 'lilac', -5.4, 6.4, 2.4, 0.8, -1.1, 10],
  // Foreground, right of the trail
  ['yarrow', 'gold', 4.4, 12.6, 2.1, 0.8, 0.45, 9], ['knapweed', 'rose', 6.2, 10.9, 2, 0.9, 0.5, 6], ['sage', 'lilac', 3.3, 11.6, 1.5, 0.55, 0.6, 7], ['sage', 'slate', -3.5, 10.4, 1.3, 0.5, -0.9, 6], ['yarrow', 'cream', 3.6, 9.8, 1.8, 0.6, 0.7, 6],
  // Down to the ford
  ['knapweed', 'rust', 3.4, 5.2, 2.2, 0.8, 0.9, 8], ['yarrow', 'cream', 5.9, 3.5, 2.2, 1, 0.6, 7], ['sage', 'slate', 4, -2.2, 2, 0.8, 1.1, 8],
  ['yarrow', 'cream', -4.7, 1.6, 2, 0.7, -0.8, 7], ['yarrow', 'gold', -6, -2.2, 2, 0.7, -0.5, 7], ['sage', 'lilac', 8.4, -3.2, 2.3, 0.8, 0.3, 9], ['knapweed', 'rose', 13.6, -1.7, 2.3, 0.9, -0.5, 8],
  // Relay terraces: cooler tones against the stone
  ['sage', 'slate', 0.8, -14.9, 2.5, 0.8, 0.2, 10], ['yarrow', 'cream', 9.2, -14.2, 2.5, 0.7, 0.1, 9], ['sage', 'lilac', 14.3, -16.2, 2.5, 0.8, -0.2, 9],
  ['yarrow', 'cream', 2, -19, 1.8, 0.8, 0.8, 6], ['knapweed', 'rust', 12.4, -20.2, 2, 0.6, -0.1, 6], ['sage', 'slate', 18, -24.4, 1.9, 0.9, -1.2, 8], ['knapweed', 'rose', 15.4, -29.6, 2, 0.9, 0.7, 7],
  // Aqueduct meadow and the far banks
  ['knapweed', 'rust', -14.5, -4.8, 2.8, 1, 0.4, 9], ['sage', 'lilac', -18.4, -6.6, 3, 1.1, 0.9, 12], ['yarrow', 'cream', -21, -13, 2.8, 1.1, 0.9, 10], ['knapweed', 'rose', -17.2, -19.6, 2.8, 1, 1, 10],
  ['yarrow', 'gold', -27, -17, 2.6, 1, 1, 9], ['yarrow', 'cream', 21.5, 1.6, 2.5, 0.9, -0.5, 9], ['knapweed', 'rust', 24, -10.4, 3, 1.1, -0.2, 10], ['sage', 'lilac', 25.8, -15, 2.5, 1, 0.4, 9],
  // Meadow behind spawn, for whoever turns around
  ['knapweed', 'rose', -5.5, 21, 2.8, 1.1, 0.8, 11], ['sage', 'lilac', 6.2, 20.6, 2.8, 1.1, -0.6, 11], ['yarrow', 'cream', -2.6, 27.4, 2.6, 1, 1.2, 9], ['yarrow', 'gold', -15, 21, 3.2, 1.3, 0.2, 11], ['knapweed', 'rust', 17, 22, 3, 1.2, -0.4, 10],
]

const OLIVE: Rgb = [0.07, 0.142, 0.03], SAGE: Rgb = [0.115, 0.165, 0.062], OCHRE: Rgb = [0.255, 0.186, 0.068], BRONZE: Rgb = [0.27, 0.125, 0.035], STRAW: Rgb = [0.47, 0.34, 0.15]

export function buildWildflowers(scope: Scope, shared: Shared, mask: GroundMask, layout: ArenaLayout): (dials: FloraDials) => void {
  const shapes: Record<Plant, THREE.BufferGeometry> = {
    tussock: sheaf('tussock', 4, 0.95, 0.26, 3), straw: sheaf('straw', 4, 0.9, 0.18, 8), bracken: bracken(21), scrub: scrub('beech', 33), thicket: scrub('birch', 47),
    yarrow: sheaf('umbel', 3, 0.9, 0.16, 12), knapweed: sheaf('daisy', 3, 0.9, 0.18, 15), sage: sheaf('spike', 3, 0.88, 0.14, 19),
  }
  /** x, y, z, yaw, leaf rgb, size, accent rgb */
  const rows = Object.fromEntries(Object.keys(shapes).map((k) => [k, []])) as unknown as Record<Plant, number[][]>
  const random = makeRandom(24601)
  const plant = (kind: Plant, x: number, z: number, size: number, leaf: Rgb, accent: Rgb): void => {
    const y = groundHeight(x, z)
    if (y < 0.18 || mask.read(x, z, 3) < 0.58 || mask.read(x, z, 0) > 0.1 || nearFeature(layout, x, z)) return
    // Upright plants on a steep bank would hang in the air on its lower side.
    if (Math.hypot(groundHeight(x + 0.5, z) - groundHeight(x - 0.5, z), groundHeight(x, z + 0.5) - groundHeight(x, z - 0.5)) > 0.62) return
    const tone = 0.82 + random() * 0.36
    rows[kind].push([x, y - 0.03, z, random() * 6.283, leaf[0] * tone, leaf[1] * tone, leaf[2] * tone, size * (0.8 + random() * 0.4), accent[0] * tone, accent[1] * tone, accent[2] * tone])
  }

  // Flower clumps crowd the tall grass out, so their colour is not lost among the stems.
  const inDrift = (x: number, z: number): boolean => DRIFTS.some(([, , dx, dz, long, wide, heading]) => {
    const c = Math.cos(heading), s = Math.sin(heading), u = (x - dx) * c + (z - dz) * s, v = (z - dz) * c - (x - dx) * s
    return (u / long) ** 2 + (v / (wide + 0.3)) ** 2 < 1
  })
  // Standing grasses fill the meadow in belts; the turf between them stays open to walk and look across.
  const { playCenter } = layout, lie = lieOfLand(layout), pitch = 0.56, half = 56
  for (let gz = -half; gz < half; gz += pitch) {
    for (let gx = -half; gx < half; gx += pitch) {
      const x = playCenter.x + gx + random() * pitch, z = playCenter.z + gz + random() * pitch, roll = random()
      if (Math.hypot(x - playCenter.x, z - playCenter.z) > half) continue
      const tall = stand(x, z), shade = mask.read(x, z, 3)
      if (roll > tall * 0.94 * smooth(0.62, 0.92, shade) + 0.018) continue
      const edge = lie.trail(x, z)
      if (edge < 0.3 || (inDrift(x, z) && random() < 0.8)) continue
      const lush = lushness(lie, x, z, shade)
      // Short beside the trail and around spawn, so the route and the hero's feet stay in view.
      const open = smooth(0.2, 2.6, edge) * smooth(1.5, 5, Math.hypot(x - SPAWN.x, z - SPAWN.z - 2))
      const warm = mask.read(x, z, 2)
      const ripe = THREE.MathUtils.clamp(0.4 + warm * 0.62 + (random() - 0.5) * 0.4 - lush * 0.85, 0, 1)
      const kind = open > 0.55 && random() < lerp(0.16, 0.8, ripe) * lerp(0.45, 1, tall) ? 'straw' : 'tussock'
      plant(kind, x, z, lerp(0.32, kind === 'straw' ? 0.94 : 0.7, open) * lerp(0.62, 1.14, tall * (0.55 + 0.45 * random())), mix(mix(OLIVE, SAGE, random()), OCHRE, ripe * 0.9), mix(mix(SAGE, OCHRE, smooth(0, 0.4, ripe)), STRAW, kind === 'straw' ? 0.4 + ripe * 0.6 : ripe * 0.8))
    }
  }
  // Sedge along the water.
  for (let i = 0; i < 900; i++) {
    const points = layout.creek.points, k = Math.floor(random() * (points.length - 1)), side = random() < 0.5 ? 1 : -1
    const a = points[k]!, b = points[k + 1]!, l = Math.hypot(b.x - a.x, b.z - a.z), off = side * (layout.creek.halfWidths[k]! + 0.55 + random() * 1.1), t = random()
    const x = lerp(a.x, b.x, t) - ((b.z - a.z) / l) * off, z = lerp(a.z, b.z, t) + ((b.x - a.x) / l) * off
    if (Math.hypot(x - playCenter.x, z - playCenter.z) > half || noise(x * 0.3 + 3, z * 0.3) < 0.46 || lie.trail(x, z) < 0.9) continue
    plant('tussock', x, z, 0.6 + random() * 0.35, mix(OLIVE, SAGE, random()), mix(SAGE, OCHRE, random() * 0.7))
  }
  for (const [kind, color, x, z, long, wide, heading, count] of DRIFTS) {
    const c = Math.cos(heading), s = Math.sin(heading)
    for (let i = 0; i < count * 2.4; i++) {
      // Self-sown: a denser heart and a few strays well outside it.
      const a = random() * 6.283, r = Math.pow(random(), 0.9) * 1.25, u = Math.cos(a) * r * long, v = Math.sin(a) * r * wide
      const px = x + c * u - s * v, pz = z + s * u + c * v
      plant(kind, px, pz, 0.68 * lerp(0.7, 1, smooth(0, 1.6, lie.trail(px, pz))), mix(OLIVE, SAGE, random()), PETAL[color])
    }
  }
  // Bracken and scrub gather under the groves and in the lee of boulders.
  for (const t of layout.trees) {
    const lush = noise(t.x * 0.06 + 12, t.z * 0.06 + 31), count = Math.round(lerp(1, 8, lush))
    for (let i = 0; i < count; i++) {
      const a = random() * 6.283, r = (0.7 + Math.sqrt(random()) * 3) * t.scale, x = t.x + Math.cos(a) * r, z = t.z + Math.sin(a) * r
      if (lie.trail(x, z) < 1) continue
      plant('bracken', x, z, 0.72 + random() * 0.42, mix(OLIVE, BRONZE, smooth(0.35, 0.85, noise(x * 0.11 + 5, z * 0.11) + (random() - 0.5) * 0.3)), BRONZE)
    }
    if (random() < 0.62) {
      const a = random() * 6.283, r = (1.5 + random() * 2.2) * t.scale, x = t.x + Math.cos(a) * r, z = t.z + Math.sin(a) * r
      if (lie.trail(x, z) > 1.8) plant(random() < 0.5 ? 'scrub' : 'thicket', x, z, 0.95 + random() * 0.65, mix(OLIVE, BRONZE, random() * random()), [0.13, 0.095, 0.065])
    }
  }
  for (const r of layout.rocks) {
    for (let i = 0; i < 3; i++) {
      const a = random() * 6.283, d = Math.max(r.hx, r.hz) + 0.3 + random() * 0.4, x = r.x + Math.cos(a) * d, z = r.z + Math.sin(a) * d
      if (lie.trail(x, z) < 0.8) continue
      const roll = random()
      if (roll < 0.34) plant('bracken', x, z, 0.55 + random() * 0.3, mix(OLIVE, BRONZE, random() * 0.7), BRONZE)
      else if (roll < 0.5) plant('thicket', x, z, 0.6 + random() * 0.35, mix(SAGE, BRONZE, random() * 0.5), [0.13, 0.095, 0.065])
      else plant('tussock', x, z, 0.5 + random() * 0.25, mix(OLIVE, OCHRE, random()), OCHRE)
    }
  }

  const uDensity = { value: 1 }, uReach = { value: 1 }
  const material = scope.own(plantMaterial(shared, foliageAtlas(scope, shared), uDensity, uReach))
  for (const kind of Object.keys(rows) as Plant[]) {
    const shape = scope.own(shapes[kind]), cell = kind === 'tussock' || kind === 'straw' ? 19 : 38
    const cells = new Map<string, number[][]>()
    for (const row of rows[kind]) {
      const key = `${Math.floor((row[0]! - 9) / cell)},${Math.floor((row[2]! - 9) / cell)}`, bin = cells.get(key)
      if (bin) bin.push(row)
      else cells.set(key, [row])
    }
    for (const bin of cells.values()) {
      for (let i = bin.length - 1; i > 0; i--) { const k = Math.floor(random() * (i + 1)); [bin[i], bin[k]] = [bin[k]!, bin[i]!] }
      const count = bin.length, spot = new Float32Array(count * 4), tint = new Float32Array(count * 4), accent = new Float32Array(count * 4), box = new THREE.Box3(), p = new THREE.Vector3()
      bin.forEach((row, i) => {
        spot.set(row.slice(0, 4), i * 4)
        tint.set(row.slice(4, 8), i * 4)
        accent.set([...row.slice(8, 11), (i + 0.5) / count], i * 4)
        box.expandByPoint(p.set(row[0]!, row[1]! + 0.4, row[2]!))
      })
      const geometry = scope.own(new THREE.InstancedBufferGeometry())
      geometry.setIndex(shape.index)
      for (const name of ['position', 'normal', 'uv', 'leaf', 'grain']) geometry.setAttribute(name, shape.getAttribute(name))
      geometry.setAttribute('aSpot', new THREE.InstancedBufferAttribute(spot, 4))
      geometry.setAttribute('aTint', new THREE.InstancedBufferAttribute(tint, 4))
      geometry.setAttribute('aAccent', new THREE.InstancedBufferAttribute(accent, 4))
      geometry.instanceCount = count
      const sphere = geometry.boundingSphere = box.getBoundingSphere(new THREE.Sphere())
      sphere.radius += 1.3
      const mesh = new THREE.Mesh(geometry, material)
      mesh.onBeforeRender = (_r, _s, camera) => {
        const e = camera.matrixWorld.elements
        const away = Math.max(0, Math.hypot(e[12]! - sphere.center.x, e[13]! - sphere.center.y, e[14]! - sphere.center.z) - sphere.radius)
        const keep = uDensity.value * lerp(1, 0.5, smooth(18 * uReach.value, 62 * uReach.value, away))
        geometry.instanceCount = Math.min(count, Math.ceil(count * keep) + 1)
      }
      scope.add(mesh, `plants-${kind}`)
    }
  }
  return (dials) => { uDensity.value = lerp(0.2, 1, dials.density); uReach.value = dials.reach }
}

// ---------------------------------------------------------------------------------------------
// Trees

type Species = 'oak' | 'beech' | 'birch' | 'spruce' | 'pine' | 'snag'
const broad = { kind: 'broad', lean: 0.1, sparse: 0.12, droop: 0.05 } as const
const HABITS: Record<Species, readonly Habit[]> = {
  oak: [
    { ...broad, seed: 11, height: 8.6, trunk: 0.3, bark: BARK.oak, clear: 0.3, limbs: 11, spread: 3.7, open: 1.15, reach: 0.5, dome: 0.75, sprays: ['oak', 'beech'], size: 0.95, density: 1, lean: 0.16 },
    { ...broad, seed: 29, height: 7.8, trunk: 0.32, bark: BARK.oak, clear: 0.34, limbs: 10, spread: 4.1, open: 1.25, reach: 0.6, dome: 0.9, sprays: ['oak'], size: 1, density: 1, lean: 0.22 },
  ],
  beech: [
    { ...broad, seed: 43, height: 10.2, trunk: 0.27, bark: BARK.oak, clear: 0.28, limbs: 13, spread: 3.1, open: 0.95, reach: 0.9, dome: 0.3, sprays: ['beech'], size: 0.95, density: 1 },
    { ...broad, seed: 58, height: 9.2, trunk: 0.25, bark: BARK.oak, clear: 0.33, limbs: 11, spread: 3.3, open: 1.05, reach: 0.7, dome: 0.5, sprays: ['beech', 'birch'], size: 0.9, density: 0.9, lean: 0.2, sparse: 0.25 },
  ],
  birch: [
    { ...broad, seed: 71, height: 10.4, trunk: 0.16, bark: BARK.birch, clear: 0.32, limbs: 13, spread: 2, open: 0.75, reach: 0.5, dome: 0.1, sprays: ['birch'], size: 0.82, density: 0.85, droop: 0.4, sparse: 0.2 },
    { ...broad, seed: 86, height: 9.2, trunk: 0.14, bark: BARK.birch, clear: 0.36, limbs: 11, spread: 2.1, open: 0.8, reach: 0.4, dome: 0.15, sprays: ['birch'], size: 0.8, density: 0.8, droop: 0.5, lean: 0.24, sparse: 0.28 },
  ],
  spruce: [
    { kind: 'conifer', seed: 97, height: 11.4, trunk: 0.24, bark: BARK.oak, clear: 0.14, boughs: 72, spread: 2.5, droop: 0.75, lean: 0.03, ragged: 0.6 },
    { kind: 'conifer', seed: 113, height: 9.8, trunk: 0.23, bark: BARK.oak, clear: 0.17, boughs: 58, spread: 2.9, droop: 0.55, lean: 0.07, ragged: 1 },
  ],
  pine: [
    { ...broad, seed: 131, height: 11, trunk: 0.25, bark: BARK.pine, clear: 0.5, limbs: 10, spread: 2.7, open: 1.3, reach: 0.7, dome: 0.55, sprays: ['needle'], size: 0.84, density: 1.05, lean: 0.14 },
    { ...broad, seed: 149, height: 9.4, trunk: 0.25, bark: BARK.pine, clear: 0.42, limbs: 9, spread: 3.1, open: 1.4, reach: 0.6, dome: 0.7, sprays: ['needle'], size: 0.84, density: 1.05, lean: 0.3 },
  ],
  snag: [
    { ...broad, seed: 163, height: 7.6, trunk: 0.26, bark: BARK.dead, clear: 0.34, limbs: 9, spread: 3, open: 1.05, reach: 0.9, dome: 0.5, sprays: ['twig'], size: 0.9, density: 0.55, lean: 0.24, sparse: 0.3 },
  ],
}

/** Young and turned leaf colour for each species. Linear. */
const LEAF: Record<Species, readonly [Rgb, Rgb]> = {
  oak: [[0.072, 0.138, 0.03], [0.235, 0.165, 0.036]], beech: [[0.092, 0.162, 0.034], [0.33, 0.145, 0.034]], birch: [[0.15, 0.198, 0.046], [0.4, 0.27, 0.055]],
  spruce: [[0.034, 0.078, 0.038], [0.062, 0.1, 0.042]], pine: [[0.052, 0.098, 0.043], [0.095, 0.122, 0.046]], snag: [[0.15, 0.12, 0.09], [0.15, 0.12, 0.09]],
}
function leafColor(out: THREE.Color, species: Species, x: number, z: number, roll: number): THREE.Color {
  const [young, turned] = LEAF[species]
  // Neighbours turn together; the odd tree runs ahead of its grove.
  const turn = smooth(0.58, 0.84, noise(x * 0.05 + 21, z * 0.05 + 4) + (roll - 0.5) * 0.34), c = mix(young, turned, turn), tone = 0.84 + ((roll * 7.3) % 1) * 0.34
  return out.setRGB(c[0] * tone, c[1] * tone, c[2] * tone)
}
/** Woodland in coherent stands: conifers on the cool flanks, birch at the edges, oak and beech between. */
function speciesAt(x: number, z: number, roll: number): Species {
  const cool = noise(x * 0.042 + 3, z * 0.042 + 17), airy = noise(x * 0.06 + 80, z * 0.06 + 2)
  if (roll < 0.055) return 'snag'
  if (cool + (roll - 0.5) * 0.16 > 0.6) return roll < 0.66 ? 'spruce' : 'pine'
  if (airy + (roll - 0.5) * 0.2 > 0.6) return 'birch'
  return roll < 0.5 ? 'oak' : 'beech'
}
/** The first trees in the layout frame the opening view, so each is cast by hand. */
const CAST: readonly Species[] = ['oak', 'birch', 'beech', 'birch', 'beech', 'oak', 'snag', 'birch', 'spruce', 'birch', 'pine', 'spruce']

/** Distances, in tree scales, at which each tree drops a level; it must come closer to climb back. */
const STEP_DOWN = [25, 52] as const, STEP_UP = [21, 45] as const

export function buildPines(scope: Scope, shared: Shared, layout: ArenaLayout): (dials: FloraDials) => void {
  const { surface, shadow } = treeMaterials(shared, foliageAtlas(scope, shared))
  scope.own(surface); scope.own(shadow)
  const matrix = new THREE.Matrix4(), turn = new THREE.Quaternion(), tint = new THREE.Color()
  const position = new THREE.Vector3(), scale = new THREE.Vector3(), random = makeRandom(808)
  let reach = 1

  const kinds = Object.keys(HABITS) as Species[]
  const skeletons = Object.fromEntries(kinds.map((k) => [k, HABITS[k].map(grow)])) as unknown as Record<Species, ReturnType<typeof grow>[]>
  const forms = kinds.flatMap((kind) => skeletons[kind].map((skeleton, variant) => ({ kind, variant, levels: DETAILS.map((d) => meshTree(skeleton, d).build()) })))
  let vertices = 0, indices = 0
  for (const form of forms) for (const g of form.levels) { vertices += g.getAttribute('position').count; indices += g.index!.count }

  // One multi-draw batch: every tree is culled and detailed on its own, for the eye and for the sun.
  const trees = scope.own(new THREE.BatchedMesh(layout.trees.length, vertices, indices, surface))
  trees.customDepthMaterial = shadow
  const ids = new Map(forms.map((form) => [`${form.kind}${form.variant}`, form.levels.map((g) => { const id = trees.addGeometry(g); g.dispose(); return id })]))
  const placed = layout.trees.map((t, i) => {
    const roll = random(), kind = CAST[i] ?? speciesAt(t.x, t.z, roll), variant = Math.floor(random() * HABITS[kind].length)
    const levels = ids.get(`${kind}${variant}`)!, id = trees.addInstance(levels[2]!)
    matrix.compose(position.set(t.x, t.y, t.z), turn.setFromAxisAngle(UP, t.yaw), scale.set(t.scale * (0.94 + random() * 0.12), t.scale * (0.92 + random() * 0.14), t.scale))
    trees.setMatrixAt(id, matrix)
    trees.setColorAt(id, leafColor(tint, kind, t.x, t.z, roll))
    return { id, levels, level: 2, x: t.x, y: t.y + 4 * t.scale, z: t.z, size: t.scale }
  })
  trees.computeBoundingSphere()
  const cull = trees.onBeforeRender
  trees.onBeforeRender = function (this: THREE.BatchedMesh, renderer, scene, camera, geometry, material, group) {
    const e = camera.matrixWorld.elements
    for (const t of placed) {
      const away = Math.hypot(e[12]! - t.x, e[13]! - t.y, e[14]! - t.z) / (t.size * reach)
      let level = t.level
      while (level < 2 && away > STEP_DOWN[level]!) level++
      while (level > 0 && away < STEP_UP[level - 1]!) level--
      if (level !== t.level) { t.level = level; trees.setGeometryIdAt(t.id, t.levels[level]!) }
    }
    cull.call(this, renderer, scene, camera, geometry, material, group)
  }
  scope.add(trees, 'trees', true)

  // Wooded hills beyond the rim. The sector behind the Relay stays low so its ring holds sky.
  const spots: { x: number; y: number; z: number; size: number; roll: number }[] = []
  for (let tries = 0; tries < 9000 && spots.length < 1500; tries++) {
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
    spots.push({ x, y, z, size, roll: random() })
  }
  const far: { mesh: THREE.InstancedMesh; count: number }[] = [], SECTORS = 4
  const bins = new Map<string, typeof spots>()
  for (const s of spots) {
    const sector = Math.floor((Math.atan2(s.z - layout.playCenter.z, s.x - layout.playCenter.x) / (Math.PI * 2) + 1) * SECTORS) % SECTORS
    const key = `${speciesAt(s.x, s.z, s.roll)}|${sector}`, bin = bins.get(key)
    if (bin) bin.push(s)
    else bins.set(key, [s])
  }
  const shapes = new Map(kinds.map((kind) => [kind, meshTree(skeletons[kind][0]!, DISTANT).build()]))
  for (const [key, bin] of bins) {
    const kind = key.split('|')[0] as Species, mesh = scope.instanced(shapes.get(kind)!, surface, bin.length, `forest-${kind}`, false, false)
    bin.forEach((s, i) => {
      matrix.compose(position.set(s.x, s.y - 0.3, s.z), turn.setFromAxisAngle(UP, s.roll * 40), scale.set(s.size, s.size * (0.9 + s.roll * 0.25), s.size))
      mesh.setMatrixAt(i, matrix)
      mesh.setColorAt(i, leafColor(tint, kind, s.x, s.z, s.roll))
    })
    mesh.computeBoundingSphere()
    far.push({ mesh, count: bin.length })
  }
  return (dials) => {
    reach = lerp(0.35, 1, dials.reach)
    for (const f of far) f.mesh.count = Math.ceil(f.count * lerp(0.45, 1, dials.density))
  }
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
