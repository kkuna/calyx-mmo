import * as THREE from 'three'
import { groundHeight } from '@calyx/shared'
import type { ArenaLayout, ArenaPoint } from '@calyx/shared'
import { fbm, lerp, makeRandom, noise, patch, smooth, weatheredMaterial, WORLD_VARYINGS, WORLD_VERTEX } from './kit'
import type { Scope, Shared } from './kit'
import { buildMassif } from './massif'
import { makeGrit, makeTurf } from './soil'

export const MASK_SIZE = 512

/**
 * Painted ground data covering the terrain square.
 * R: trail, G: surface height for the waterline, B: warm/dry meadow drift, A: contact occlusion.
 */
export interface GroundMask {
  data: Uint8Array
  texture: THREE.DataTexture
  /** Nearest texel channel, 0..1. */
  read(x: number, z: number, channel: 0 | 1 | 2 | 3): number
}

export const HEIGHT_MIN = -1
export const HEIGHT_SPAN = 2.5

/** Slow, art-directed drift between lush and sun-dried meadow. Shared by ground and grass. */
export function warmth(x: number, z: number): number {
  const drift = fbm(x * 0.055 + 3.1, z * 0.055 + 8.4, 3)
  // Sunny knoll in the foreground; cooler and lusher toward the water and the terraces.
  const knoll = Math.exp(-((x + 1) ** 2 + (z - 13) ** 2) / 260) * 0.2
  return THREE.MathUtils.clamp((drift - 0.5) * 2.1 + 0.33 + knoll, 0, 1)
}

export function paintMask(layout: ArenaLayout): GroundMask {
  const size = MASK_SIZE, half = layout.terrainHalf, scale = size / (half * 2)
  const data = new Uint8Array(size * size * 4)
  const trail = new Float32Array(size * size)
  const shade = new Float32Array(size * size).fill(1)
  const height = new Float32Array(size * size)

  const each = (x: number, z: number, radius: number, visit: (k: number, wx: number, wz: number) => void): void => {
    const i0 = Math.max(0, Math.floor((x - radius + half) * scale)), i1 = Math.min(size - 1, Math.ceil((x + radius + half) * scale))
    const j0 = Math.max(0, Math.floor((z - radius + half) * scale)), j1 = Math.min(size - 1, Math.ceil((z + radius + half) * scale))
    for (let j = j0; j <= j1; j++) for (let i = i0; i <= i1; i++) visit(j * size + i, (i + 0.5) / scale - half, (j + 0.5) / scale - half)
  }

  for (let j = 0; j < size; j++) {
    for (let i = 0; i < size; i++) height[j * size + i] = groundHeight((i + 0.5) / scale - half, (j + 0.5) / scale - half)
  }
  for (const { points, halfWidth } of layout.trails) {
    for (let s = 0; s < points.length - 1; s++) {
      const a = points[s]!, b = points[s + 1]!, dx = b.x - a.x, dz = b.z - a.z, len = dx * dx + dz * dz
      each((a.x + b.x) / 2, (a.z + b.z) / 2, Math.sqrt(len) / 2 + halfWidth + 1, (k, x, z) => {
        const t = THREE.MathUtils.clamp(((x - a.x) * dx + (z - a.z) * dz) / len, 0, 1)
        // Feet wander: the margins swell and pinch around a steady centre line.
        const stray = (noise(x * 0.34 + 5, z * 0.34) - 0.5) * 0.62 + (noise(x * 1.3, z * 1.3 + 8) - 0.5) * 0.5
        const d = Math.hypot(x - a.x - dx * t, z - a.z - dz * t) + stray * halfWidth
        trail[k] = Math.max(trail[k]!, 1 - smooth(halfWidth - 0.45, halfWidth + 0.65, d))
      })
    }
  }
  const occlude = (x: number, z: number, core: number, reach: number, strength: number): void => {
    each(x, z, reach, (k, wx, wz) => {
      const d = Math.hypot(wx - x, wz - z)
      shade[k] = Math.min(shade[k]!, 1 - strength * (1 - smooth(core, reach, d)))
    })
  }
  const occludeBox = (x: number, z: number, hx: number, hz: number, yaw: number, strength: number, raise?: number): void => {
    const c = Math.cos(yaw), s = Math.sin(yaw)
    each(x, z, Math.hypot(hx, hz) + 0.9, (k, wx, wz) => {
      const dx = wx - x, dz = wz - z
      const u = Math.abs(dx * c - dz * s) - hx, v = Math.abs(dx * s + dz * c) - hz
      const d = Math.hypot(Math.max(u, 0), Math.max(v, 0))
      shade[k] = Math.min(shade[k]!, 1 - strength * (1 - smooth(0, 0.85, d)))
      if (raise !== undefined && d < 0.05) height[k] = Math.max(height[k]!, raise)
    })
  }
  for (const t of layout.trees) occlude(t.x, t.z, 0.35 * t.scale, 2.7 * t.scale, 0.5)
  for (const r of layout.rocks) occludeBox(r.x, r.z, r.hx * 0.85, r.hz * 0.85, r.yaw, 0.6, r.y + r.hy)
  for (const s of layout.stones) occludeBox(s.x, s.z, s.hx, s.hz, s.yaw, 0.6, s.y + s.hy)
  for (const c of [...layout.columns, ...layout.steppingStones]) {
    occlude(c.x, c.z, c.radius * 0.9, c.radius + 0.6, 0.55)
    each(c.x, c.z, c.radius, (k, x, z) => { if (Math.hypot(x - c.x, z - c.z) < c.radius) height[k] = Math.max(height[k]!, c.y + c.halfHeight) })
  }
  occlude(layout.relay.x, layout.relay.z, 4, 5.4, 0.45)

  for (let j = 0; j < size; j++) {
    for (let i = 0; i < size; i++) {
      const k = j * size + i, x = (i + 0.5) / scale - half, z = (j + 0.5) / scale - half
      data[k * 4] = trail[k]! * 255
      data[k * 4 + 1] = THREE.MathUtils.clamp((height[k]! - HEIGHT_MIN) / HEIGHT_SPAN, 0, 1) * 255
      data[k * 4 + 2] = warmth(x, z) * 255
      data[k * 4 + 3] = shade[k]! * 255
    }
  }
  const texture = new THREE.DataTexture(data, size, size, THREE.RGBAFormat)
  texture.magFilter = THREE.LinearFilter
  texture.minFilter = THREE.LinearMipmapLinearFilter
  texture.generateMipmaps = true
  texture.anisotropy = 8
  texture.needsUpdate = true
  return {
    data, texture,
    read: (x, z, channel) => {
      const i = Math.floor((x + half) * scale), j = Math.floor((z + half) * scale)
      if (i < 0 || j < 0 || i >= size || j >= size) return channel === 3 ? 1 : 0
      return data[(j * size + i) * 4 + channel]! / 255
    },
  }
}

const GROUND_GLSL = /* glsl */ `
uniform sampler2D uNoise;
uniform sampler2D uMask;
uniform sampler2D uGrit;
uniform sampler2D uTurf;
uniform float uHalf;
uniform float uTime;
float gRough;
float gShine;
vec3 gPush;
const mat2 TURN = mat2(0.8, 0.6, -0.6, 0.8);
/* Two scales of one tile, traded by a slow noise so the repeat never lines up. */
vec4 weave(sampler2D tile, vec2 p, float scale, float blend) {
  vec4 a = texture2D(tile, p * scale), b = texture2D(tile, TURN * p * scale * 0.61 + 0.37);
  b.ba = (b.ba - 0.5) * TURN + 0.5;
  return mix(a, b, blend);
}`

function groundMaterial(scope: Scope, shared: Shared, mask: GroundMask, half: number): THREE.MeshStandardMaterial {
  const material = new THREE.MeshStandardMaterial({ roughness: 0.96, metalness: 0 })
  patch(material, 'ground', {
    uNoise: shared.uNoise, uTime: shared.uTime, uMask: { value: mask.texture }, uHalf: { value: half },
    uGrit: { value: scope.own(makeGrit()) }, uTurf: { value: scope.own(makeTurf()) },
  }, [
    ['common', WORLD_VARYINGS],
    ['project_vertex', WORLD_VERTEX],
  ], [
    ['common', `${WORLD_VARYINGS}\n${GROUND_GLSL}`],
    ['color_fragment', /* glsl */ `
{
  vec2 p = vWorldPos.xz;
  float y = vWorldPos.y;
  vec2 rim = smoothstep(vec2(uHalf), vec2(uHalf - 4.0), abs(p));
  float near = rim.x * rim.y;
  float away = length(cameraPosition - vWorldPos);
  vec4 mask = mix(vec4(0.0, 0.0, 0.0, 1.0), texture2D(uMask, p / (2.0 * uHalf) + 0.5), near);
  vec4 broad = texture2D(uNoise, p * 0.021);
  vec4 mid = texture2D(uNoise, p * 0.13 + 0.31);
  float trade = smoothstep(0.4, 0.6, mid.g);
  vec4 turf = weave(uTurf, p, 0.44, trade);
  vec4 grit = weave(uGrit, p, 0.52, trade);
  float warm = mix(clamp(0.3 + (broad.r - 0.5) * 1.3, 0.0, 1.0), mask.b, near);

  // Meadow floor: moss in the hollows of the sward, olive stems, bleached straw on the dry rises.
  float straw = clamp(turf.g * 0.75 + (warm - 0.45) * 0.55 + (mid.r - 0.5) * 0.5, 0.0, 1.0);
  vec3 green = mix(vec3(0.036, 0.058, 0.013), vec3(0.125, 0.14, 0.032), smoothstep(0.05, 0.5, straw));
  vec3 col = mix(green, vec3(0.3, 0.245, 0.095), smoothstep(0.5, 0.95, straw));
  col *= 0.42 + 1.05 * turf.r;
  vec2 slope = (turf.ba - 0.5) * 1.5;

  // Soil: dark and crumbly beneath, pale dust where it has been trodden dry.
  float dust = clamp(grit.r * 1.7 - 0.16 + (mid.r - 0.5) * 0.7, 0.0, 1.0);
  vec3 soil = mix(vec3(0.082, 0.053, 0.031), vec3(0.345, 0.238, 0.142), dust);
  float stone = smoothstep(0.14, 0.27, grit.g);
  vec3 pebble = mix(vec3(0.15, 0.132, 0.112), vec3(0.47, 0.405, 0.315), clamp(grit.g * 1.1 - 0.12, 0.0, 1.0));
  pebble = mix(pebble, pebble * vec3(1.12, 0.86, 0.66), smoothstep(0.5, 0.56, grit.g) * (1.0 - smoothstep(0.68, 0.74, grit.g)));

  // Soil shows through thin turf in scattered scrapes, and shed needles gather beneath the trees.
  float shelter = 1.0 - mask.a;
  float scrape = smoothstep(0.66, 0.84, mid.r * 0.62 + broad.g * 0.3 + (0.5 - turf.r) * 0.42 + 0.06);
  vec3 litter = mix(vec3(0.055, 0.034, 0.018), vec3(0.2, 0.118, 0.05), turf.r * 0.8 + grit.r * 0.3);
  col = mix(col, soil * 0.72, scrape * 0.85);
  col = mix(col, litter, smoothstep(0.1, 0.42, shelter + (mid.r - 0.5) * 0.3) * 0.72);
  slope = mix(slope, (grit.ba - 0.5) * 1.5, scrape * 0.85);

  // Trail: stems cling to its margins, moss and stones gather at the lip, feet polish the middle.
  float lane = mask.r;
  float worn = smoothstep(0.34, 0.6, lane + (mid.r - 0.5) * 0.34 + (grit.r - turf.r) * 0.42);
  float middle = smoothstep(0.72, 1.0, lane + (mid.g - 0.5) * 0.3);
  vec3 path = mix(soil, vec3(0.43, 0.31, 0.19) * (0.5 + grit.r * 1.3), middle * 0.66);
  path *= 0.8 + 0.42 * smoothstep(0.28, 0.72, broad.g * 0.5 + mid.r * 0.5);
  path = mix(path, pebble, stone * mix(0.95, 0.72, middle));
  float lip = worn * (1.0 - middle);
  path = mix(path, mix(vec3(0.05, 0.062, 0.017), vec3(0.14, 0.135, 0.042), turf.r), lip * smoothstep(0.46, 0.66, mid.b * 0.5 + turf.r * 0.5 + 0.06) * (1.0 - stone) * 0.7);
  col = mix(col, path, worn);
  slope = mix(slope, (grit.ba - 0.5) * mix(2.1, 1.5, middle), worn);

  // Steep banks break through to bedded rock and root-bound earth.
  float steep = 1.0 - normalize(vWorldNormal).y;
  float crag = smoothstep(0.2, 0.36, steep + (mid.r - 0.5) * 0.24 + (turf.r - 0.4) * 0.12) * (1.0 - worn);
  float beds = texture2D(uNoise, vec2((p.x + p.y) * 0.06, y * 0.34 + mid.r * 0.16)).r;
  float seam = texture2D(uNoise, vec2((p.x - p.y) * 0.13, y * 1.15 + mid.r * 0.3)).g;
  vec3 rock = mix(vec3(0.085, 0.074, 0.062), vec3(0.34, 0.285, 0.215), clamp(beds * 0.8 + grit.r * 0.45 - 0.14, 0.0, 1.0));
  rock *= 0.6 + 0.7 * smoothstep(0.35, 0.75, seam);
  rock = mix(rock, vec3(0.07, 0.085, 0.022), smoothstep(0.55, 0.75, mid.g * 0.6 + turf.r * 0.4) * 0.6);
  col = mix(col, rock, crag * 0.9);

  // Shore: silt and shingle, then rounded cobbles on the bed, slick with weed below the waterline.
  float bank = y + (mid.r - 0.5) * 0.26 + (turf.r - 0.4) * 0.1;
  float shore = 1.0 - smoothstep(0.12, 0.34, bank);
  vec4 cobble = texture2D(uGrit, TURN * p * 0.17 + 0.2);
  cobble.ba = (cobble.ba - 0.5) * TURN + 0.5;
  float big = smoothstep(0.14, 0.27, cobble.g);
  vec3 silt = mix(vec3(0.115, 0.088, 0.055), vec3(0.335, 0.27, 0.178), clamp(grit.r * 0.9 + mid.r * 0.3, 0.0, 1.0));
  vec3 bed = mix(silt, pebble, stone * 0.9);
  vec3 round = mix(vec3(0.1, 0.1, 0.092), vec3(0.44, 0.395, 0.315), clamp(cobble.g * 1.3 - 0.35, 0.0, 1.0)) * (0.55 + 0.75 * cobble.r);
  bed = mix(bed, round, big);
  float under = 1.0 - smoothstep(-0.12, 0.0, y);
  bed = mix(bed, bed * vec3(0.52, 0.62, 0.34), under * smoothstep(0.4, 0.66, mid.g * 0.6 + grit.r * 0.5) * 0.8);
  float wet = 1.0 - smoothstep(0.015, 0.15, y + (mid.b - 0.5) * 0.16);
  bed *= mix(1.0, 0.52, wet);
  col = mix(col, bed, shore);
  slope = mix(slope, (mix(grit.ba, cobble.ba, big) - 0.5) * 2.0, shore);
  // Damp spreads into the turf and trail before the shingle starts.
  float damp = (1.0 - smoothstep(0.2, 0.62, bank)) * (1.0 - shore);
  col *= 1.0 - 0.38 * damp;

  if (y < -0.02 && away < 40.0) {
    // Sunlight focused through the ripples.
    float a = textureLod(uNoise, p * 0.47 + uTime * vec2(0.033, 0.02), 0.0).r;
    float b = textureLod(uNoise, TURN * p * 0.56 - uTime * vec2(0.026, 0.037), 0.0).r;
    float net = pow(1.0 - min(1.0, abs(a - b) * 2.6), 5.0);
    col *= 0.84 + 0.95 * net * smoothstep(-0.02, -0.2, y) * (1.0 - smoothstep(18.0, 40.0, away));
  }

  // Far hills: scrub in the folds and broken ground, so the slopes do not read as felt.
  float far = 1.0 - near;
  float scrub = texture2D(uNoise, p * 0.057).g;
  col = mix(col, vec3(0.03, 0.041, 0.014), far * smoothstep(0.55, 0.74, scrub * 0.7 + broad.r * 0.35) * 0.75);

  col *= mix(1.0, mask.a, 0.85);
  diffuseColor.rgb = col;
  gRough = mix(mix(0.97, 0.84, middle * worn), 0.44, wet * shore);
  gRough = mix(gRough, 0.72, damp);
  gShine = mix(0.45, 0.8, wet * shore) * smoothstep(-0.05, 0.01, y) * (1.0 - 0.9 * smoothstep(12.0, 38.0, away));
  gPush = vec3(slope.x, 0.0, slope.y) * (1.0 - 0.6 * smoothstep(20.0, 70.0, away)) + vec3(mid.b - 0.5, 0.0, mid.a - 0.5) * 0.5;
  gPush.y += (seam - 0.5) * crag * 0.8;
}`],
    ['roughnessmap_fragment', 'roughnessFactor = gRough;'],
    ['normal_fragment_maps', 'normal = normalize(normal - (viewMatrix * vec4(gPush, 0.0)).xyz);'],
    ['lights_fragment_end', 'reflectedLight.directSpecular *= gShine;\nreflectedLight.indirectSpecular *= gShine;'],
  ])
  return material
}

/** Physics-exact arena mesh plus a coarse skirt that shares its rim and rolls out to the hills. */
export function buildGround(scope: Scope, shared: Shared, mask: GroundMask, layout: ArenaLayout, vertices: Float32Array, indices: Uint32Array): void {
  const material = groundMaterial(scope, shared, mask, layout.terrainHalf)
  const slope = (x: number, z: number, e: number): [number, number, number] => {
    const nx = groundHeight(x - e, z) - groundHeight(x + e, z), nz = groundHeight(x, z - e) - groundHeight(x, z + e)
    const l = Math.hypot(nx, 2 * e, nz)
    return [nx / l, (2 * e) / l, nz / l]
  }
  const near = new THREE.BufferGeometry()
  const normals = new Float32Array(vertices.length)
  for (let i = 0; i < vertices.length; i += 3) normals.set(slope(vertices[i]!, vertices[i + 2]!, 0.7), i)
  near.setAttribute('position', new THREE.BufferAttribute(vertices, 3))
  near.setAttribute('normal', new THREE.BufferAttribute(normals, 3))
  near.setIndex(new THREE.BufferAttribute(indices, 1))
  scope.mesh(near, material, 'vale-ground')

  const half = layout.terrainHalf, perSide = (half * 2) / layout.terrainCell, around = perSide * 4, rings = 22, reach = 215
  const positions: number[] = [], outerNormals: number[] = [], index: number[] = []
  for (let r = 0; r <= rings; r++) {
    const size = half + (reach - half) * Math.pow(r / rings, 1.7)
    for (let i = 0; i < around; i++) {
      const side = Math.floor(i / perSide), t = ((i % perSide) / perSide) * 2 - 1
      const [u, v] = side === 0 ? [t, -1] : side === 1 ? [1, t] : side === 2 ? [-t, 1] : [-1, -t]
      // Round the square rings off as they leave the arena.
      const round = lerp(1, 1 / Math.hypot(u!, v!) * 1.12, smooth(0.1, 0.8, r / rings))
      const x = u! * size * round, z = v! * size * round
      positions.push(x, groundHeight(x, z), z)
      outerNormals.push(...slope(x, z, r === 0 ? 0.7 : 2))
    }
  }
  for (let r = 0; r < rings; r++) {
    for (let i = 0; i < around; i++) {
      const n = (i + 1) % around, a = r * around + i, b = r * around + n, c = a + around, d = b + around
      index.push(a, b, c, b, d, c)
    }
  }
  const outer = new THREE.BufferGeometry()
  outer.setAttribute('position', new THREE.Float32BufferAttribute(positions, 3))
  outer.setAttribute('normal', new THREE.Float32BufferAttribute(outerNormals, 3))
  outer.setIndex(index)
  scope.mesh(outer, material, 'vale-hills')
  buildCobbles(scope, shared, layout)
}

/** Water-rounded stone: a subdivided icosahedron pushed about by noise, sitting low. */
function cobbleGeometry(): THREE.BufferGeometry {
  const geometry = new THREE.IcosahedronGeometry(1, 1), at = geometry.getAttribute('position'), v = new THREE.Vector3()
  const normals = new Float32Array(at.count * 3), colors = new Float32Array(at.count * 3).fill(1)
  for (let i = 0; i < at.count; i++) {
    v.fromBufferAttribute(at, i)
    normals.set([v.x, v.y * 1.5, v.z], i * 3)
    v.multiplyScalar(0.8 + 0.4 * noise(v.x * 1.4 + 5, v.z * 1.4 + v.y * 2.1 + 9))
    at.setXYZ(i, v.x, v.y * 0.62, v.z)
  }
  geometry.setAttribute('normal', new THREE.BufferAttribute(normals, 3))
  geometry.setAttribute('color', new THREE.BufferAttribute(colors, 3))
  geometry.deleteAttribute('uv')
  return geometry
}

/** Loose stones along the creek. Everything proud of the ground stays below ankle height. */
function buildCobbles(scope: Scope, shared: Shared, layout: ArenaLayout): void {
  const random = makeRandom(6007), spots: number[] = [], { points, halfWidths } = layout.creek
  for (let tries = 0; tries < 6000 && spots.length < 620 * 4; tries++) {
    const i = Math.floor(random() * points.length), p = points[i]!
    if (Math.hypot(p.x - layout.playCenter.x, p.z - layout.playCenter.z) > layout.playRadius) continue
    const a = random() * 6.283, d = Math.sqrt(random()) * (halfWidths[i]! + 1.9), x = p.x + Math.cos(a) * d, z = p.z + Math.sin(a) * d
    const y = groundHeight(x, z), drift = noise(x * 0.55 + 30, z * 0.55)
    if (y > 0.26 || drift < 0.5) continue
    // Floods sort the bed: big stones lie deep, gravel is thrown up on the banks.
    const size = (0.035 + random() ** 2.6 * 0.2) * lerp(1, 0.5, smooth(-0.2, 0.15, y)) * lerp(0.8, 1.35, drift)
    spots.push(x, y, z, size)
  }
  const count = spots.length / 4, tint = new THREE.Color(), matrix = new THREE.Matrix4(), turn = new THREE.Quaternion(), tilt = new THREE.Euler(), at = new THREE.Vector3(), size = new THREE.Vector3()
  const stones = scope.instanced(cobbleGeometry(), weatheredMaterial(shared, { key: 'cobbles', roughness: 0.72, moss: 0.3, grime: 0.75 }), count, 'cobbles')
  for (let i = 0; i < count; i++) {
    const y = spots[i * 4 + 1]!, r = spots[i * 4 + 3]!
    turn.setFromEuler(tilt.set((random() - 0.5) * 0.5, random() * 6.283, (random() - 0.5) * 0.5))
    stones.setMatrixAt(i, matrix.compose(at.set(spots[i * 4]!, y + r * 0.12, spots[i * 4 + 2]!), turn, size.set(r * (0.9 + random() * 0.6), r, r)))
    const wet = lerp(0.55, 1, smooth(0.02, 0.14, y)), k = (0.16 + random() * 0.2) * wet, warm = random()
    stones.setColorAt(i, tint.setRGB(k * (1 + warm * 0.16), k * 0.97, k * (0.95 - warm * 0.22)))
  }
  stones.computeBoundingSphere()
}

/** The mountain wall beyond the hills. */
export function buildMountains(scope: Scope, shared: Shared): void { buildMassif(scope, shared) }

export function polylineDistance(points: readonly ArenaPoint[], x: number, z: number): number {
  let best = Infinity
  for (let i = 0; i < points.length - 1; i++) {
    const a = points[i]!, b = points[i + 1]!, dx = b.x - a.x, dz = b.z - a.z
    const t = Math.min(1, Math.max(0, ((x - a.x) * dx + (z - a.z) * dz) / (dx * dx + dz * dz)))
    best = Math.min(best, (x - a.x - dx * t) ** 2 + (z - a.z - dz * t) ** 2)
  }
  return Math.sqrt(best)
}
