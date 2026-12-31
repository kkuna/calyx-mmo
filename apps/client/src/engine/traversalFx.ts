import * as THREE from 'three'
import { STEP, buildArena, groundHeight } from '@calyx/shared'
import type { ArenaPoint } from '@calyx/shared'
import type { Footfall, SeekerPose } from '../entities/Seeker'
import { SUN_DIRECTION } from './view/atmosphere'

/**
 * What the Seeker's feet disturb: rings and droplets in the creek, a few blades, crumbs and
 * pebbles on land. Every piece is launched once and then flies analytically on the GPU, so a frame
 * without a new contact only advances one clock. Two draw calls while something moves, none at rest.
 */
export interface TraversalFx {
  /** `footfall` is the stride contact the hero reported for this pose: -1 left, 1 right, 0 none. */
  update(dt: number, pose: Readonly<SeekerPose>, onStone: boolean, footfall?: Footfall): void
  reset(): void
  dispose(): void
}

const TAU = Math.PI * 2
/** Same pull as the character controller, so spray and hero share one sense of weight. */
const GRAVITY = 24

const BIT_POOL = 128
const BIT_STRIDE = 18
const RING_POOL = 28
const RING_STRIDE = 12

const DROP = 0, PEBBLE = 1, CRUMB = 2, BLADE = 3
type Kind = typeof DROP | typeof PEBBLE | typeof CRUMB | typeof BLADE

const MEADOW = 0, TRAIL = 1, SHORE = 2, STONE = 3
type Ground = typeof MEADOW | typeof TRAIL | typeof SHORE | typeof STONE

/** Linear colour ranges [dark rgb, light rgb], matched to the ground and grass shaders. */
const WATER_TINT = [0.27, 0.45, 0.43, 0.4, 0.58, 0.55] as const
const LUSH_TINT = [0.075, 0.2, 0.02, 0.17, 0.34, 0.035] as const
const DRY_TINT = [0.32, 0.31, 0.055, 0.56, 0.45, 0.12] as const
const SOIL_TINT = [0.1, 0.06, 0.028, 0.24, 0.14, 0.06] as const
const EARTH_TINT = [0.3, 0.165, 0.062, 0.56, 0.36, 0.165] as const
const SHINGLE_TINT = [0.24, 0.19, 0.12, 0.52, 0.45, 0.33] as const
const GRIT_TINT = [0.3, 0.27, 0.22, 0.52, 0.47, 0.39] as const
type Tint = readonly [number, number, number, number, number, number]

const BIT_PARS = /* glsl */ `
uniform float uFxTime;
attribute vec4 aOrigin;   /* xyz, birth */
attribute vec4 aVelocity; /* xyz, drag */
attribute vec4 aShape;    /* half width, half length, half thickness, spin (0 = follows its path) */
attribute vec4 aTint;     /* rgb, roughness */
attribute vec2 aRest;     /* time of contact, seconds spent lying there */
varying vec4 vTint;`

const BIT_VERTEX = /* glsl */ `
{
  float age = uFxTime - aOrigin.w;
  float flight = clamp(age, 0.0, aRest.x);
  float drag = aVelocity.w;
  float keep = exp(-drag * flight);
  float reach = (1.0 - keep) / drag;
  float fall = ${GRAVITY.toFixed(1)} / drag;
  vec3 spot = aOrigin.xyz + aVelocity.xyz * reach;
  spot.y += fall * (reach - flight);
  vec3 speed = aVelocity.xyz * keep;
  speed.y -= fall * (1.0 - keep);

  vec3 p = position * aShape.xyz;
  if (aShape.w == 0.0) {
    // Droplet: drawn out along its path, rounding off as it slows.
    float pace = length(speed);
    vec3 along = pace > 0.001 ? speed / pace : vec3(0.0, 1.0, 0.0);
    vec3 across = normalize(cross(abs(along.y) > 0.95 ? vec3(1.0, 0.0, 0.0) : vec3(0.0, 1.0, 0.0), along));
    p.y *= clamp(0.75 + 0.17 * pace, 0.75, 1.7);
    p = across * p.x + along * p.y + cross(across, along) * p.z;
  } else {
    float turn = aShape.w * (flight + 1.0);
    vec3 axis = normalize(vec3(sin(aShape.w * 17.0), 0.45, cos(aShape.w * 17.0)));
    p = p * cos(turn) + cross(axis, p) * sin(turn) + axis * dot(axis, p) * (1.0 - cos(turn));
    // Heavy pieces take one small skip after touching down.
    float skip = clamp((age - aRest.x) / 0.12, 0.0, 1.0) * step(drag, 1.0);
    spot += vec3(speed.x, 0.0, speed.z) * 0.035 * skip * (2.0 - skip);
    spot.y += 0.09 * skip * (1.0 - skip);
  }

  float grown = step(0.0, age) * smoothstep(-0.02, 0.03, age);
  grown *= 1.0 - smoothstep(aRest.x + aRest.y * 0.35, aRest.x + aRest.y + 0.001, age);
  // Never let a stray bit fill the lens when the camera is squeezed against a wall.
  grown *= smoothstep(0.5, 1.3, distance(cameraPosition, spot));
  transformed = spot + p * grown;
  vTint = aTint;
}`

const RING_PARS = /* glsl */ `
uniform float uFxTime;
uniform float uLevel;
attribute vec4 aRing;  /* centre xz, birth, life */
attribute vec4 aWave;  /* height, speed, width, foam */
attribute vec4 aDrift; /* current xz, seed, starting radius */
varying vec2 vLocal;
varying vec4 vWave;    /* front radius, width, height, foam */
varying float vSeed;
varying vec3 vRingPos;`

/** Signed distance from the travelling front, in widths. The front is never a perfect circle. */
const RING_GLSL = /* glsl */ `
float ringPhase(vec2 dir, float r, vec4 wave, float seed) {
  float wobble = sin(dir.x * 2.7 + seed) * cos(dir.y * 3.3 - seed * 1.7);
  return (r - wave.x * (1.0 + 0.055 * wobble)) / wave.y;
}
float ringEnvelope(float q) {
  return smoothstep(-2.3, -0.35, q) * (1.0 - smoothstep(0.1, 1.0, q));
}`

const RING_VERTEX = /* glsl */ `
{
  float age = uFxTime - aRing.z;
  float t = clamp(age / aRing.w, 0.0, 1.0);
  float front = aDrift.w + aWave.y * age / (1.0 + 0.45 * age);
  float width = aWave.z * (1.0 + 0.9 * age);
  float height = aWave.x * smoothstep(0.0, 0.07, age) * pow(1.0 - t, 1.5);
  vWave = vec4(front, width, height, aWave.w * exp(-5.5 * age));
  vSeed = aDrift.z;

  // A narrow band of mesh rides with the wave packet, so a few segments stay smooth.
  float r = mix(max(front * 0.94 - 2.3 * width, 0.0), front * 1.06 + width, position.y);
  vLocal = position.xz * r;
  float q = ringPhase(position.xz, r, vWave, vSeed);
  vec2 centre = aRing.xy + aDrift.xy * age;
  float alive = step(0.0, age) * step(age, aRing.w);
  transformed = vec3(centre.x + vLocal.x, uLevel + 0.014 + height * ringEnvelope(q) * cos(q * 2.7), centre.y + vLocal.y) * alive;
  vRingPos = transformed;
}`

const RING_COLOR = /* glsl */ `
vec3 ringNormal;
float ringBand;
{
  float r = max(length(vLocal), 0.0001);
  vec2 dir = vLocal / r;
  float q = ringPhase(dir, r, vWave, vSeed);
  ringBand = ringEnvelope(q);
  float swell = cos(q * 2.7);
  float slope = -vWave.z * ringBand * sin(q * 2.7) * 2.7 / vWave.y;
  ringNormal = normalize(vec3(-slope * dir.x, 1.0, -slope * dir.y));

  // Lace on the leading crest, torn into arcs, gone within a few tenths of a second.
  float torn = sin(dir.x * 9.0 + vSeed * 3.1) + sin(dir.y * 11.0 - vSeed * 2.3) + 0.7 * sin((dir.x + dir.y) * 17.0 + r * 21.0);
  float foam = vWave.w * smoothstep(-0.9, 0.15, q) * (1.0 - smoothstep(0.3, 0.8, q)) * smoothstep(-0.1, 1.1, torn);
  vec3 water = mix(vec3(0.012, 0.23, 0.265), vec3(0.24, 0.6, 0.54), smoothstep(-0.5, 1.0, swell));
  diffuseColor.rgb = mix(water, vec3(0.8, 0.88, 0.85), foam);
  float shown = smoothstep(0.0, 0.011, vWave.z);
  diffuseColor.a = max(ringBand * shown * (0.2 + 0.36 * abs(swell)), foam * 0.75);
}`

const RING_GLINT = /* glsl */ `
{
  vec3 ray = normalize(vRingPos - cameraPosition);
  float hit = dot(reflect(ray, ringNormal), uSun);
  totalEmissiveRadiance += vec3(1.0, 0.93, 0.76) * smoothstep(0.955, 0.992, hit) * 1.5 * ringBand;
}`

function insertAfter(source: string, chunk: string, code: string): string {
  const tag = `#include <${chunk}>`
  if (!source.includes(tag)) throw new Error(`Traversal shader: missing chunk ${chunk}`)
  return source.replace(tag, () => `${tag}\n${code}`)
}

/** Unit band around the origin: x/z hold a direction, y runs 0..1 from inner to outer edge. */
function bandGeometry(segments: number, rows: number): THREE.InstancedBufferGeometry {
  const positions: number[] = [], normals: number[] = [], index: number[] = []
  for (let s = 0; s <= segments; s++) {
    const a = (s % segments) / segments * TAU
    for (let k = 0; k <= rows; k++) {
      positions.push(Math.cos(a), k / rows, Math.sin(a))
      normals.push(0, 1, 0)
    }
  }
  for (let s = 0; s < segments; s++) {
    for (let k = 0; k < rows; k++) {
      const a = s * (rows + 1) + k, b = a + rows + 1
      index.push(a, b, a + 1, b, b + 1, a + 1)
    }
  }
  const geometry = new THREE.InstancedBufferGeometry()
  geometry.setAttribute('position', new THREE.Float32BufferAttribute(positions, 3))
  geometry.setAttribute('normal', new THREE.Float32BufferAttribute(normals, 3))
  geometry.setIndex(index)
  return geometry
}

function bitGeometry(): THREE.InstancedBufferGeometry {
  const facets = new THREE.OctahedronGeometry(1, 0)
  const geometry = new THREE.InstancedBufferGeometry()
  geometry.setAttribute('position', facets.getAttribute('position'))
  geometry.setAttribute('normal', facets.getAttribute('normal'))
  return geometry
}

function instanced(geometry: THREE.InstancedBufferGeometry, pool: number, layout: readonly (readonly [string, number])[]): THREE.InstancedInterleavedBuffer {
  const stride = layout.reduce((sum, [, size]) => sum + size, 0)
  const buffer = new THREE.InstancedInterleavedBuffer(new Float32Array(pool * stride), stride, 1)
  buffer.setUsage(THREE.DynamicDrawUsage)
  let offset = 0
  for (const [name, size] of layout) {
    geometry.setAttribute(name, new THREE.InterleavedBufferAttribute(buffer, size, offset))
    offset += size
  }
  // Zero instances issue no draw, yet the mesh stays visible so warmup compiles and uploads it.
  geometry.instanceCount = 0
  return buffer
}

function smooth(a: number, b: number, v: number): number {
  const t = Math.min(1, Math.max(0, (v - a) / (b - a)))
  return t * t * (3 - 2 * t)
}

export function createTraversalFx(scene: THREE.Scene, waterLevel: number): TraversalFx {
  const { creek, trails } = buildArena().layout
  const uFxTime = { value: 0 }

  // ---- solid bits: droplets, pebbles, crumbs and blades share one faceted mesh
  const bits = bitGeometry()
  const bitBuffer = instanced(bits, BIT_POOL, [['aOrigin', 4], ['aVelocity', 4], ['aShape', 4], ['aTint', 4], ['aRest', 2]])
  const bitData = bitBuffer.array as Float32Array
  const bitMaterial = new THREE.MeshStandardMaterial({ metalness: 0, flatShading: true })
  bitMaterial.onBeforeCompile = (shader) => {
    shader.uniforms.uFxTime = uFxTime
    shader.vertexShader = insertAfter(shader.vertexShader, 'common', BIT_PARS)
    shader.vertexShader = insertAfter(shader.vertexShader, 'begin_vertex', BIT_VERTEX)
    shader.fragmentShader = insertAfter(shader.fragmentShader, 'common', 'varying vec4 vTint;')
    shader.fragmentShader = insertAfter(shader.fragmentShader, 'color_fragment', 'diffuseColor.rgb = vTint.rgb;')
    shader.fragmentShader = insertAfter(shader.fragmentShader, 'roughnessmap_fragment', 'roughnessFactor = vTint.a;')
  }
  bitMaterial.customProgramCacheKey = () => 'calyx-traversal-bits'

  // ---- surface rings
  const rings = bandGeometry(40, 9)
  const ringBuffer = instanced(rings, RING_POOL, [['aRing', 4], ['aWave', 4], ['aDrift', 4]])
  const ringData = ringBuffer.array as Float32Array
  const ringMaterial = new THREE.MeshStandardMaterial({ roughness: 0.12, metalness: 0, transparent: true, depthWrite: false })
  ringMaterial.onBeforeCompile = (shader) => {
    shader.uniforms.uFxTime = uFxTime
    shader.uniforms.uLevel = { value: waterLevel }
    shader.uniforms.uSun = { value: SUN_DIRECTION }
    shader.vertexShader = insertAfter(shader.vertexShader, 'common', RING_PARS + RING_GLSL)
    shader.vertexShader = insertAfter(shader.vertexShader, 'begin_vertex', RING_VERTEX)
    shader.fragmentShader = insertAfter(shader.fragmentShader, 'common', /* glsl */ `
uniform vec3 uSun;
varying vec2 vLocal;
varying vec4 vWave;
varying float vSeed;
varying vec3 vRingPos;${RING_GLSL}`)
    shader.fragmentShader = insertAfter(shader.fragmentShader, 'color_fragment', RING_COLOR)
    shader.fragmentShader = insertAfter(shader.fragmentShader, 'normal_fragment_maps', 'normal = normalize((viewMatrix * vec4(ringNormal, 0.0)).xyz);')
    shader.fragmentShader = insertAfter(shader.fragmentShader, 'emissivemap_fragment', RING_GLINT)
  }
  ringMaterial.customProgramCacheKey = () => 'calyx-traversal-rings'

  const bitMesh = new THREE.Mesh(bits, bitMaterial)
  bitMesh.name = 'traversal-bits'
  const ringMesh = new THREE.Mesh(rings, ringMaterial)
  ringMesh.name = 'traversal-rings'
  ringMesh.renderOrder = 3 // over the creek (2), which writes no depth
  for (const mesh of [bitMesh, ringMesh]) {
    mesh.frustumCulled = false
    mesh.receiveShadow = true
    mesh.matrixAutoUpdate = false
    scene.add(mesh)
  }

  // ---- pools and motion memory: plain numbers only, nothing below allocates
  let clock = 0
  let bitNext = 0, bitUsed = 0, bitsEnd = 0
  let ringNext = 0, ringUsed = 0, ringsEnd = 0
  let landX = 0, landZ = 0
  let segX = 0, segZ = 0
  let rng = 0x51f15e

  let primed = false
  let px = 0, py = 0, pz = 0
  let dirX = 0, dirZ = -1
  let wasGrounded = true, airTime = 0, fall = 0, entered = false, impact = 0, settle = 0
  let lastRoll = -1
  let sprinting = false, dig = 0
  let disposed = false

  function random(): number {
    rng ^= rng << 13; rng ^= rng >>> 17; rng ^= rng << 5
    return (rng >>> 0) / 4294967296
  }
  function between(a: number, b: number): number { return a + (b - a) * random() }

  function submerged(x: number, z: number): boolean { return groundHeight(x, z) < waterLevel - 0.03 }

  /** Distance to a path; leaves the direction of its nearest segment in segX/segZ. */
  function nearest(points: readonly ArenaPoint[], x: number, z: number): number {
    let best = Infinity
    for (let i = 0; i < points.length - 1; i++) {
      const a = points[i], b = points[i + 1]
      const ex = b.x - a.x, ez = b.z - a.z, len = ex * ex + ez * ez
      const t = Math.min(1, Math.max(0, ((x - a.x) * ex + (z - a.z) * ez) / len))
      const ox = x - a.x - ex * t, oz = z - a.z - ez * t, d = ox * ox + oz * oz
      if (d < best) {
        best = d
        const inv = 1 / Math.sqrt(len)
        segX = ex * inv; segZ = ez * inv
      }
    }
    return Math.sqrt(best)
  }

  function groundAt(x: number, y: number, z: number, onStone: boolean): Ground {
    if (onStone) return STONE
    if (y < waterLevel + 0.26) return SHORE
    for (let i = 0; i < trails.length; i++) {
      if (nearest(trails[i].points, x, z) < trails[i].halfWidth + 0.1) return TRAIL
    }
    return MEADOW
  }

  /** Sends one ring across the creek. `delay` lets falling droplets book theirs in advance. */
  function ripple(x: number, z: number, height: number, speed: number, width: number, life: number, foam: number, delay: number): void {
    if (!submerged(x, z)) return
    nearest(creek.points, x, z)
    const o = ringNext * RING_STRIDE
    ringData[o] = x; ringData[o + 1] = z
    ringData[o + 2] = clock + delay; ringData[o + 3] = life
    ringData[o + 4] = height; ringData[o + 5] = speed; ringData[o + 6] = width; ringData[o + 7] = foam
    ringData[o + 8] = segX * 0.38; ringData[o + 9] = segZ * 0.38 // carried by the current
    ringData[o + 10] = random() * TAU; ringData[o + 11] = width * 0.5
    ringNext = (ringNext + 1) % RING_POOL
    ringUsed = Math.max(ringUsed, ringNext === 0 ? RING_POOL : ringNext)
    ringsEnd = Math.max(ringsEnd, clock + delay + life)
    ringBuffer.needsUpdate = true
  }

  /** Whether a bit has come down by time `t`; leaves its position in landX/landZ. */
  function landed(
    t: number, x: number, y: number, z: number,
    vx: number, vy: number, vz: number, drag: number, onStone: boolean,
  ): boolean {
    const reach = (1 - Math.exp(-drag * t)) / drag
    landX = x + vx * reach; landZ = z + vz * reach
    const height = y + vy * reach + GRAVITY / drag * (reach - t)
    return height <= (onStone ? y - 0.03 : Math.max(groundHeight(landX, landZ), waterLevel))
  }

  /** Launches one bit and solves where it meets the ground or water. Returns its flight time. */
  function launch(
    kind: Kind, tint: Tint, x: number, y: number, z: number,
    vx: number, vy: number, vz: number, size: number, onStone: boolean,
  ): number {
    let drag = 0.5, wide = 0, long = 0, thick = 0, rest = 0, rough = 0.95
    if (kind === DROP) {
      wide = thick = between(0.009, 0.019) * size; long = wide * 1.45; rough = 0.3
    } else if (kind === PEBBLE) {
      wide = between(0.012, 0.023) * size; long = wide * between(0.6, 0.85); thick = wide * between(0.7, 1); rest = between(0.35, 0.6)
    } else if (kind === CRUMB) {
      wide = between(0.006, 0.014) * size; long = wide * between(0.6, 1.1); thick = wide * between(0.7, 1); rest = between(0.12, 0.3); drag = between(3.5, 7)
    } else {
      wide = between(0.006, 0.01) * size; long = between(0.035, 0.07) * size; thick = 0.0025; rest = between(0.2, 0.45); drag = between(8, 11)
    }
    // Light pieces lose their speed at once, so they leave faster to clear the turf.
    const kick = 1 + drag * 0.16
    vx *= kick; vy *= kick; vz *= kick

    // March the same closed form the shader uses, then bisect the crossing.
    let early = 0, hit = 0
    for (let i = 0; i < 28; i++) {
      hit += 0.035
      if (landed(hit, x, y, z, vx, vy, vz, drag, onStone)) break
      early = hit
    }
    for (let i = 0; i < 6; i++) {
      const mid = (early + hit) / 2
      if (landed(mid, x, y, z, vx, vy, vz, drag, onStone)) hit = mid
      else early = mid
    }

    const o = bitNext * BIT_STRIDE, shade = random()
    bitData[o] = x; bitData[o + 1] = y; bitData[o + 2] = z; bitData[o + 3] = clock
    bitData[o + 4] = vx; bitData[o + 5] = vy; bitData[o + 6] = vz; bitData[o + 7] = drag
    bitData[o + 8] = wide; bitData[o + 9] = long; bitData[o + 10] = thick
    bitData[o + 11] = kind === DROP ? 0 : between(7, 19) * (random() < 0.5 ? -1 : 1)
    bitData[o + 12] = tint[0] + (tint[3] - tint[0]) * shade
    bitData[o + 13] = tint[1] + (tint[4] - tint[1]) * shade
    bitData[o + 14] = tint[2] + (tint[5] - tint[2]) * shade
    bitData[o + 15] = rough
    bitData[o + 16] = hit; bitData[o + 17] = rest
    bitNext = (bitNext + 1) % BIT_POOL
    bitUsed = Math.max(bitUsed, bitNext === 0 ? BIT_POOL : bitNext)
    bitsEnd = Math.max(bitsEnd, clock + hit + rest)
    bitBuffer.needsUpdate = true
    return hit
  }

  /** Droplets thrown up around a point, biased along the travel direction. */
  function spray(x: number, z: number, count: number, out: number, up: number, carry: number, radius: number, size: number): void {
    const turn = random() * TAU
    for (let i = 0; i < count; i++) {
      const a = turn + (i + random() * 0.8) / count * TAU, c = Math.cos(a), s = Math.sin(a)
      const push = out * between(0.55, 1.1), drift = carry * between(0.5, 1.1)
      const hit = launch(
        DROP, WATER_TINT, x + c * radius, waterLevel + 0.02, z + s * radius,
        c * push + dirX * drift, up * between(0.5, 1), s * push + dirZ * drift, size * between(0.75, 1.2), false,
      )
      // The first couple leave their own small rings where they fall back in.
      if (i < 2 && hit > 0.1) ripple(landX, landZ, 0.0055, 0.55, 0.05, 0.55, 0, hit)
    }
  }

  function splash(x: number, z: number, strength: number, carry: number): void {
    ripple(x, z, 0.014 + 0.017 * strength, 1.15 + 0.75 * strength, 0.12 + 0.06 * strength, 1.1 + 0.6 * strength, 0.45 + 0.5 * strength, 0)
    ripple(x, z, 0.008 + 0.01 * strength, 0.8 + 0.4 * strength, 0.1, 1 + 0.4 * strength, 0.15 * strength, 0.15)
    spray(x, z, Math.round(5 + 13 * strength), 0.7 + 1.2 * strength, 2.3 + 2.4 * strength, carry, 0.17, 1 + 0.25 * strength)
  }

  /** Loose ground knocked free. `push` follows (ax, az); `spread` scatters it in every direction. */
  function scuff(
    x: number, y: number, z: number, ground: Ground, count: number,
    ax: number, az: number, push: number, spread: number, up: number,
  ): void {
    const turn = random() * TAU, stone = ground === STONE
    for (let i = 0; i < count; i++) {
      const a = turn + (i + random() * 0.8) / count * TAU, c = Math.cos(a), s = Math.sin(a), pick = random()
      let kind: Kind = CRUMB, tint: Tint = EARTH_TINT
      if (ground === MEADOW) {
        if (pick < 0.64) { kind = BLADE; tint = random() < 0.6 ? LUSH_TINT : DRY_TINT } else tint = SOIL_TINT
      } else if (ground === TRAIL) {
        if (pick < 0.28) kind = PEBBLE
      } else if (ground === SHORE) {
        tint = SHINGLE_TINT
        if (pick < 0.5) kind = PEBBLE
      } else {
        tint = GRIT_TINT
        if (pick < 0.2) kind = PEBBLE
      }
      const throwing = push * between(0.5, 1.1), scatter = spread * between(0.4, 1.1)
      launch(
        kind, tint, x + c * 0.1, y + 0.03, z + s * 0.1,
        ax * throwing + c * scatter, up * between(0.5, 1.1), az * throwing + s * scatter, stone ? 0.75 : 1, stone,
      )
    }
  }

  function tread(foot: -1 | 1, pose: Readonly<SeekerPose>, depth: number, onStone: boolean): void {
    const speed = pose.speed, side = foot * 0.08
    const wading = depth > 0.03
    // Reach of the leading foot at touchdown; in deeper water the shin breaks the surface instead.
    const ahead = Math.min(0.55 + 0.035 * speed, 0.84) * 0.42 * (1 - 0.6 * smooth(0.12, 0.5, depth))
    const x = pose.x + dirX * ahead + Math.cos(pose.yaw) * side
    const z = pose.z + dirZ * ahead - Math.sin(pose.yaw) * side
    if (wading) {
      const s = smooth(1.5, 8, speed)
      ripple(x, z, 0.01 + 0.012 * s, 0.85 + 0.45 * s, 0.1 + 0.03 * s, 0.95 + 0.35 * s, 0.12 + 0.5 * s, 0)
      spray(x, z, Math.round(1 + 6 * s), 0.45 + 0.65 * s, 1.5 + 2 * s, speed * 0.2, 0.08, 0.85 + 0.2 * s)
    } else if (dig > 0.15) {
      // Only the first strides of a sprint bite; settled running leaves the air clean.
      const ground = groundAt(x, pose.y, z, onStone)
      if (ground !== STONE) scuff(x - dirX * 0.2, pose.y, z - dirZ * 0.2, ground, Math.round(5 * dig), -dirX, -dirZ, 1.3, 0.35, 2.1)
      dig *= 0.45
    }
  }

  function clearPools(): void {
    clock = 0
    bitNext = bitUsed = bitsEnd = 0
    ringNext = ringUsed = ringsEnd = 0
    uFxTime.value = 0
    bits.instanceCount = 0
    rings.instanceCount = 0
  }

  /** Adopts the pose without reacting to it: first frame, respawn or teleport. */
  function adopt(pose: Readonly<SeekerPose>): void {
    primed = true
    px = pose.x; py = pose.y; pz = pose.z
    dirX = -Math.sin(pose.yaw); dirZ = -Math.cos(pose.yaw)
    wasGrounded = pose.grounded
    airTime = 0; fall = 0; entered = false; impact = 0
    lastRoll = pose.roll
    sprinting = false; dig = 0
  }

  function react(dt: number, pose: Readonly<SeekerPose>, onStone: boolean, footfall: Footfall): void {
    const { x, y, z, speed, grounded, roll } = pose
    const mx = x - px, mz = z - pz, moved = Math.hypot(mx, mz)
    if (moved > 0.002) { dirX = mx / moved; dirZ = mz / moved }
    else if (moved === 0 && speed < 0.1) { dirX = -Math.sin(pose.yaw); dirZ = -Math.cos(pose.yaw) }
    const depth = waterLevel - y

    if (!grounded) {
      if (wasGrounded) {
        airTime = 0; fall = 0; entered = false; impact = 0
        // Legs pull a little water up with them.
        if (waterLevel - py > 0.03 && pose.verticalSpeed > 2 && submerged(x, z)) {
          ripple(x, z, 0.014, 1, 0.12, 1.1, 0.35, 0)
          spray(x, z, 6, 0.5, 3, speed * 0.25, 0.12, 0.9)
        }
      }
      airTime += dt
      fall = Math.max(fall, -pose.verticalSpeed)
      if (!entered && depth > 0 && pose.verticalSpeed < -1 && submerged(x, z)) {
        entered = true
        splash(x, z, smooth(2, 14, fall), speed * 0.16)
      }
    } else if (!wasGrounded && airTime > 0.07) {
      if (!onStone && submerged(x, z)) {
        if (!entered) splash(x, z, smooth(2, 14, fall), speed * 0.16)
      } else if (fall > 5.5) {
        // The rendered pose trails physics by up to one tick; wait for the feet to arrive.
        impact = fall
        settle = STEP
      }
    } else if (impact > 0) {
      settle -= dt
      if (settle <= 0) {
        const weight = smooth(4.5, 17, impact), ground = groundAt(x, y, z, onStone)
        const count = Math.round((3 + 15 * weight) * (ground === STONE ? 0.5 : 1))
        scuff(x, y, z, ground, count, dirX, dirZ, speed * 0.12, 0.9 + 1.1 * weight, 1.7 + 1.6 * weight)
        impact = 0
      }
    }

    const rolling = roll >= 0
    if (rolling) {
      const began = lastRoll < 0 || roll < lastRoll - 0.2
      const beat = !began && ((lastRoll < 0.32 && roll >= 0.32) || (lastRoll < 0.64 && roll >= 0.64))
      if (grounded && depth > 0.03) {
        if (began) {
          ripple(x, z, 0.02, 1.35, 0.14, 1.3, 0.7, 0)
          spray(x, z, 9, 0.9, 2.9, 1.6, 0.15, 1.05)
        } else if (beat) {
          ripple(x, z, 0.017, 1.15, 0.13, 1.15, 0.5, 0)
          spray(x, z, 6, 1.1, 2.4, 1.2, 0.2, 1)
        }
      } else if (grounded && began) {
        // The back foot shoves off, so the ground goes the other way.
        const ground = groundAt(x, y, z, onStone)
        scuff(x - dirX * 0.18, y, z - dirZ * 0.18, ground, ground === STONE ? 3 : 7, -dirX, -dirZ, 1.7, 0.45, 2.2)
      }
      dig = 0
    } else {
      if (speed > 6.2 && !sprinting) { sprinting = true; dig = 1 }
      else if (speed < 4.9) { sprinting = false; dig = 0 }
    }

    if (footfall !== 0) tread(footfall, pose, depth, onStone)

    lastRoll = roll
    wasGrounded = grounded
    px = x; py = y; pz = z
  }

  return {
    update(rawDt, pose, onStone, footfall = 0) {
      if (disposed) return
      const dt = Number.isFinite(rawDt) ? Math.min(0.1, Math.max(0, rawDt)) : 0
      clock += dt
      if (Number.isFinite(pose.x + pose.y + pose.z)) {
        if (!primed || Math.hypot(pose.x - px, pose.z - pz) > 3 || Math.abs(pose.y - py) > 6) adopt(pose)
        else if (dt > 0) react(dt, pose, onStone, footfall)
      }
      // Rewinding the clock whenever everything has settled keeps shader time precise.
      if (clock >= bitsEnd) bitNext = bitUsed = 0
      if (clock >= ringsEnd) ringNext = ringUsed = 0
      if (bitUsed === 0 && ringUsed === 0) clock = bitsEnd = ringsEnd = 0
      uFxTime.value = clock
      bits.instanceCount = bitUsed
      rings.instanceCount = ringUsed
    },
    reset() {
      if (disposed) return
      clearPools()
      primed = false
    },
    dispose() {
      if (disposed) return
      disposed = true
      scene.remove(bitMesh, ringMesh)
      bits.dispose()
      rings.dispose()
      bitMaterial.dispose()
      ringMaterial.dispose()
    },
  }
}
