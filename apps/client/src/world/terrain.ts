import * as THREE from 'three'
import { groundHeight } from '@calyx/shared'
import type { ArenaLayout, ArenaPoint } from '@calyx/shared'
import { fbm, lerp, noise, patch, smooth, WORLD_VARYINGS, WORLD_VERTEX } from './kit'
import type { Scope, Shared } from './kit'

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
        const d = Math.hypot(x - a.x - dx * t, z - a.z - dz * t)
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
uniform float uHalf;
float gRough;
vec3 gPush;
vec3 meadow(float warm, float fine) {
  vec3 lush = mix(vec3(0.022, 0.088, 0.012), vec3(0.07, 0.185, 0.02), fine);
  vec3 dry = mix(vec3(0.075, 0.13, 0.018), vec3(0.2, 0.235, 0.04), fine);
  return mix(lush, dry, warm);
}`

function groundMaterial(shared: Shared, mask: GroundMask, half: number): THREE.MeshStandardMaterial {
  const material = new THREE.MeshStandardMaterial({ roughness: 0.96, metalness: 0 })
  patch(material, 'ground', { uNoise: shared.uNoise, uMask: { value: mask.texture }, uHalf: { value: half } }, [
    ['common', WORLD_VARYINGS],
    ['project_vertex', WORLD_VERTEX],
  ], [
    ['common', `${WORLD_VARYINGS}\n${GROUND_GLSL}`],
    ['color_fragment', /* glsl */ `
{
  vec2 p = vWorldPos.xz;
  vec2 uv = p / (2.0 * uHalf) + 0.5;
  vec2 rim = smoothstep(vec2(uHalf), vec2(uHalf - 4.0), abs(p));
  float near = rim.x * rim.y;
  vec4 mask = texture2D(uMask, uv);
  vec4 broad = texture2D(uNoise, p * 0.021);
  vec4 mid = texture2D(uNoise, p * 0.13 + 0.31);
  vec4 fine = texture2D(uNoise, p * 0.71);
  float warm = mix(clamp(0.3 + (broad.r - 0.5) * 1.3, 0.0, 1.0), mask.b, near);
  float thatch = texture2D(uNoise, p * vec2(2.3, 1.7)).g;
  vec3 col = meadow(warm, clamp(mid.r * 0.5 + fine.r * 0.35 + (thatch - 0.4) * 0.5, 0.0, 1.0));

  // Trail: trodden ochre with a ragged, grass-bitten edge, wheel-worn paler centre and grit.
  float trail = mask.r * near;
  float worn = smoothstep(0.3, 0.62, trail + (mid.r - 0.5) * 0.45 + (fine.r - 0.5) * 0.35);
  vec3 earth = mix(vec3(0.3, 0.165, 0.062), vec3(0.56, 0.36, 0.165), clamp(fine.r * 0.7 + mid.r * 0.5 - 0.1, 0.0, 1.0));
  earth *= 0.86 + 0.24 * smoothstep(0.6, 1.0, trail);
  float grit = smoothstep(0.72, 0.8, texture2D(uNoise, p * 1.9 + 0.13).r);
  earth = mix(earth, vec3(0.62, 0.5, 0.33), grit * 0.55);
  col = mix(col, earth, worn);

  // Steep ground breaks through to layered warm slate.
  float steep = 1.0 - normalize(vWorldNormal).y;
  float crag = smoothstep(0.2, 0.38, steep + (mid.r - 0.5) * 0.2);
  float strata = texture2D(uNoise, vec2((p.x + p.y) * 0.05, vWorldPos.y * 0.42)).r;
  vec3 rock = mix(vec3(0.16, 0.145, 0.125), vec3(0.4, 0.36, 0.3), clamp(strata * 0.7 + fine.r * 0.45 - 0.05, 0.0, 1.0));
  col = mix(col, rock, crag * (1.0 - worn));

  // Shoreline: damp sand and shingle, sinking to pale turquoise-lit gravel.
  float y = vWorldPos.y;
  float shore = 1.0 - smoothstep(0.1, 0.36, y + (mid.r - 0.5) * 0.24);
  vec3 shingle = mix(vec3(0.3, 0.24, 0.155), vec3(0.58, 0.51, 0.38), clamp(fine.g * 0.9 - 0.15, 0.0, 1.0));
  float pebble = texture2D(uNoise, p * 1.45).g;
  shingle *= 0.66 + 0.6 * smoothstep(0.35, 0.8, pebble);
  float wet = 1.0 - smoothstep(-0.02, 0.13, y);
  shingle *= mix(1.0, 0.6, wet);
  col = mix(col, shingle, shore);

  col *= mix(1.0, mask.a, near);
  diffuseColor.rgb = col;
  gRough = mix(0.97, 0.5, wet * shore);
  float relief = mix(0.35, 1.0, max(worn, max(crag, shore)));
  gPush = vec3(fine.b - 0.5, 0.0, fine.a - 0.5) * relief + vec3(mid.b - 0.5, 0.0, mid.a - 0.5) * 0.6;
}`],
    ['roughnessmap_fragment', 'roughnessFactor = gRough;'],
    ['normal_fragment_maps', 'normal = normalize(normal - (viewMatrix * vec4(gPush, 0.0)).xyz * 0.75);'],
  ])
  return material
}

/** Physics-exact arena mesh plus a coarse skirt that shares its rim and rolls out to the hills. */
export function buildGround(scope: Scope, shared: Shared, mask: GroundMask, layout: ArenaLayout, vertices: Float32Array, indices: Uint32Array): void {
  const material = groundMaterial(shared, mask, layout.terrainHalf)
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
}

// ---------------------------------------------------------------------------------------------
// Mountains

const TAU = Math.PI * 2
interface Peak { x: number; z: number; height: number; width: number; spin: number; spurs: number }

/** Alpine massif as overlapping spurred cones, broken up by ridged detail. */
function range(peaks: readonly Peak[], inner: number, outer: number, segments: number, rings: number, seed: number, roughness: number): THREE.BufferGeometry {
  const positions: number[] = [], index: number[] = []
  const height = (x: number, z: number): number => {
    let h = 0
    for (const p of peaks) {
      const dx = x - p.x, dz = z - p.z, d = Math.hypot(dx, dz) / p.width
      if (d > 1.35) continue
      const a = Math.atan2(dz, dx) + p.spin + d * 0.7
      // Aretes run down from the summit; gullies bite deeper between them.
      const spur = 1 - Math.abs(Math.sin(a * p.spurs * 0.5)), q = d * (1.2 - 0.42 * spur)
      h = Math.max(h, p.height * Math.pow(Math.max(0, 1 - q), 1.22))
    }
    const broken = noise(x * 0.022 + seed, z * 0.022) - 0.5, fine = 1 - Math.abs(noise(x * 0.05 + seed, z * 0.05 + 7) * 2 - 1)
    return h * (1 + broken * 0.5 * roughness) + (fine - 0.45) * roughness * (3 + h * 0.16)
  }
  for (let r = 0; r <= rings; r++) {
    for (let i = 0; i < segments; i++) {
      const heading = ((i + (r % 2) * 0.5 + (noise(i * 3.7 + seed, r * 5.1) - 0.5) * 0.5) / segments) * TAU
      const radius = lerp(inner, outer, (r + (r > 0 && r < rings ? noise(i * 2.3, r * 4.7 + seed) - 0.5 : 0) * 0.6) / rings)
      const x = Math.sin(heading) * radius, z = -Math.cos(heading) * radius
      positions.push(x, r === 0 || r === rings ? -14 : height(x, z) - 4, z)
    }
  }
  for (let r = 0; r < rings; r++) {
    for (let i = 0; i < segments; i++) {
      const n = (i + 1) % segments, a = r * segments + i, b = r * segments + n, c = a + segments, d = b + segments
      if (r % 2) index.push(a, d, c, a, b, d)
      else index.push(a, b, c, b, d, c)
    }
  }
  const geometry = new THREE.BufferGeometry()
  geometry.setAttribute('position', new THREE.Float32BufferAttribute(positions, 3))
  geometry.setIndex(index)
  geometry.computeVertexNormals()
  return geometry
}

/** Heading 0 is straight ahead of spawn; positive turns right. */
function peak(heading: number, distance: number, height: number, width: number, spurs = 5): Peak {
  return { x: Math.sin(heading) * distance, z: -Math.cos(heading) * distance, height, width, spin: heading * 7.3, spurs }
}

/**
 * Composed skyline. One great massif stands left of centre against the Relay on the right; the
 * range dips to low blue ridges behind the halo so its ring frames sky.
 */
export function buildMountains(scope: Scope, shared: Shared): void {
  const far: Peak[] = [
    peak(-0.37, 392, 132, 118, 5), peak(-0.24, 410, 92, 84, 4), peak(-0.52, 400, 94, 92, 5), peak(-0.68, 410, 70, 90),
    peak(-0.1, 420, 50, 80), peak(0.08, 415, 32, 90, 4), peak(0.26, 425, 40, 84), peak(0.42, 415, 58, 80, 4),
    peak(0.6, 395, 104, 100, 5), peak(0.74, 400, 122, 108, 4), peak(0.93, 410, 84, 96),
  ]
  const near: Peak[] = [
    peak(-0.62, 268, 44, 78), peak(-0.12, 285, 25, 80, 4), peak(0.2, 280, 13, 90), peak(0.56, 270, 34, 72), peak(0.9, 262, 50, 80),
  ]
  for (let i = 0; i < 13; i++) {
    const a = 1.15 + (i / 12) * 4.0
    far.push(peak(a, 390 + 34 * noise(i * 1.7, 3), 72 + 62 * noise(i * 2.9, 8), 88 + 26 * noise(i, 5), 4 + (i % 2)))
    if (i % 2) near.push(peak(a + 0.1, 268, 30 + 26 * noise(i * 1.3, 2), 82))
  }
  const material = (key: string, snowline: number, clear: number): THREE.MeshStandardMaterial => {
    const m = new THREE.MeshStandardMaterial({ roughness: 0.95, metalness: 0, flatShading: true })
    patch(m, `mountain-${key}`, { uNoise: shared.uNoise, uSnow: { value: snowline }, uClear: { value: clear } }, [
      ['common', WORLD_VARYINGS],
      ['project_vertex', WORLD_VERTEX],
    ], [
      ['common', `${WORLD_VARYINGS}\nuniform sampler2D uNoise;\nuniform float uSnow;\nuniform float uClear;\nfloat gSnow;`],
      ['color_fragment', /* glsl */ `
{
  vec3 facet = normalize(cross(dFdx(vWorldPos), dFdy(vWorldPos)));
  facet *= sign(facet.y);
  float grain = texture2D(uNoise, vWorldPos.xz * 0.008).r;
  float strata = texture2D(uNoise, vec2((vWorldPos.x - vWorldPos.z) * 0.003, (vWorldPos.y + vWorldPos.x * 0.12) * 0.03)).r;
  vec3 rock = mix(vec3(0.03, 0.055, 0.105), vec3(0.15, 0.17, 0.225), strata * 0.75 + grain * 0.25);
  vec3 forest = mix(vec3(0.02, 0.07, 0.035), vec3(0.06, 0.125, 0.035), grain);
  float tree = 1.0 - smoothstep(uSnow * 0.3, uSnow * 0.55, vWorldPos.y + (grain - 0.5) * 30.0 - (facet.y - 0.6) * 26.0);
  vec3 col = mix(rock, forest, tree);
  float snow = smoothstep(uSnow * 0.9, uSnow * 1.06, vWorldPos.y + (grain - 0.5) * 30.0 + (facet.y - 0.6) * 70.0);
  diffuseColor.rgb = mix(col, vec3(0.78, 0.89, 1.0), snow);
  gSnow = snow;
}`],
      // Snowfields scatter skylight, so shaded faces stay pale blue rather than grey.
      ['emissivemap_fragment', 'totalEmissiveRadiance += vec3(0.1, 0.17, 0.25) * gSnow;'],
      // Peaks stay legible through the haze: whatever fog is configured, some silhouette survives.
      ['fog_fragment', 'vec3 unfogged = gl_FragColor.rgb;', 'before'],
      ['fog_fragment', 'gl_FragColor.rgb = mix(gl_FragColor.rgb, unfogged, uClear * smoothstep(-5.0, 70.0, vWorldPos.y));'],
    ])
    return m
  }
  scope.mesh(range(near, 190, 345, 190, 11, 13.7, 0.9), material('near', 90, 0.35), 'mountains-near', false, false)
  scope.mesh(range(far, 300, 476, 250, 15, 41.3, 1), material('far', 58, 0.78), 'mountains-far', false, false)
}

export function polylineDistance(points: readonly ArenaPoint[], x: number, z: number): number {
  let best = Infinity
  for (let i = 0; i < points.length - 1; i++) {
    const a = points[i]!, b = points[i + 1]!, dx = b.x - a.x, dz = b.z - a.z
    const t = Math.min(1, Math.max(0, ((x - a.x) * dx + (z - a.z) * dz) / (dx * dx + dz * dz)))
    best = Math.min(best, (x - a.x - dx * t) ** 2 + (z - a.z - dz * t) ** 2)
  }
  return Math.sqrt(best)
}
