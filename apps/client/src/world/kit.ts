import * as THREE from 'three'

/** Shared building tools for the vale: seeded randomness, faceted solids and shader patches. */

export type Vec3 = [number, number, number]
export type Quality = 'low' | 'medium' | 'high'

// Ground highlights, leaf transmission and water reflections follow the same sky as the shadows.
export { SUN_DIRECTION as SUN } from '../engine/view/atmosphere'

export function makeRandom(seed: number): () => number {
  let s = seed >>> 0
  return () => {
    s = (s + 0x6d2b79f5) >>> 0
    let t = Math.imul(s ^ (s >>> 15), 1 | s)
    t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t
    return ((t ^ (t >>> 14)) >>> 0) / 4294967296
  }
}
export function smooth(a: number, b: number, v: number): number {
  const t = Math.min(1, Math.max(0, (v - a) / (b - a)))
  return t * t * (3 - 2 * t)
}
export function lerp(a: number, b: number, t: number): number { return a + (b - a) * t }

function lattice(ix: number, iz: number, period: number): number {
  const x = ((ix % period) + period) % period, z = ((iz % period) + period) % period
  let h = Math.imul(x, 374761393) + Math.imul(z, 668265263) + Math.imul(period, 974634777)
  h = Math.imul(h ^ (h >>> 13), 1274126177)
  return ((h ^ (h >>> 16)) >>> 0) / 4294967296
}
/** Value noise, 0..1, repeating every `period` lattice cells. */
export function noise(x: number, z: number, period = 4096): number {
  const ix = Math.floor(x), iz = Math.floor(z), fx = x - ix, fz = z - iz
  const ux = fx * fx * (3 - 2 * fx), uz = fz * fz * (3 - 2 * fz)
  return lerp(
    lerp(lattice(ix, iz, period), lattice(ix + 1, iz, period), ux),
    lerp(lattice(ix, iz + 1, period), lattice(ix + 1, iz + 1, period), ux), uz)
}
export function fbm(x: number, z: number, octaves: number): number {
  let sum = 0, amp = 0.5, total = 0
  for (let i = 0; i < octaves; i++) { sum += noise(x, z) * amp; total += amp; amp *= 0.5; x = x * 2.03 + 17.1; z = z * 2.03 + 9.7 }
  return sum / total
}

/** Tileable detail texture. R: fractal noise, G: sharper crackle, BA: gradient of R for relief. */
export function makeNoiseTexture(): THREE.DataTexture {
  const size = 256, field = new Float32Array(size * size), data = new Uint8Array(size * size * 4)
  for (let y = 0; y < size; y++) {
    for (let x = 0; x < size; x++) {
      let sum = 0, amp = 0.5
      for (let o = 0, p = 6; o < 5; o++, p *= 2) { sum += noise((x / size) * p, (y / size) * p, p) * amp; amp *= 0.55 }
      field[y * size + x] = sum / 1.055
    }
  }
  for (let y = 0; y < size; y++) {
    for (let x = 0; x < size; x++) {
      const k = y * size + x, h = field[k]!
      const dx = field[y * size + ((x + 1) % size)]! - field[y * size + ((x + size - 1) % size)]!
      const dy = field[((y + 1) % size) * size + x]! - field[((y + size - 1) % size) * size + x]!
      const crack = 1 - Math.abs(noise((x / size) * 20, (y / size) * 20, 20) * 2 - 1)
      data[k * 4] = THREE.MathUtils.clamp((h - 0.5) * 1.75 + 0.5, 0, 1) * 255
      data[k * 4 + 1] = THREE.MathUtils.clamp(crack * 0.6 + h * 0.4, 0, 1) * 255
      data[k * 4 + 2] = THREE.MathUtils.clamp(dx * 6 + 0.5, 0, 1) * 255
      data[k * 4 + 3] = THREE.MathUtils.clamp(dy * 6 + 0.5, 0, 1) * 255
    }
  }
  const texture = new THREE.DataTexture(data, size, size, THREE.RGBAFormat)
  texture.wrapS = texture.wrapT = THREE.RepeatWrapping
  texture.magFilter = THREE.LinearFilter
  texture.minFilter = THREE.LinearMipmapLinearFilter
  texture.generateMipmaps = true
  texture.anisotropy = 4
  texture.needsUpdate = true
  return texture
}

/** Uniforms every patched material shares, so one write per frame animates the whole vale. */
export interface Shared {
  uTime: { value: number }
  uNoise: { value: THREE.Texture }
  uSun: { value: THREE.Vector3 }
}

export type Edit = readonly [chunk: string, code: string, where?: 'after' | 'before' | 'replace']

/** Layers GLSL onto a built-in material around named chunks, keeping lights, shadows and fog. */
export function patch(
  material: THREE.Material, key: string, uniforms: Record<string, THREE.IUniform>,
  vertex: readonly Edit[], fragment: readonly Edit[],
): void {
  const apply = (source: string, edits: readonly Edit[]): string => {
    for (const [chunk, code, where = 'after'] of edits) {
      const tag = `#include <${chunk}>`
      if (!source.includes(tag)) throw new Error(`World shader "${key}": missing chunk ${chunk}`)
      source = source.replace(tag, () => where === 'after' ? `${tag}\n${code}` : where === 'before' ? `${code}\n${tag}` : code)
    }
    return source
  }
  material.onBeforeCompile = (shader) => {
    Object.assign(shader.uniforms, uniforms)
    shader.vertexShader = apply(shader.vertexShader, vertex)
    shader.fragmentShader = apply(shader.fragmentShader, fragment)
  }
  material.customProgramCacheKey = () => `calyx-${key}`
}

export const WIND_GLSL = /* glsl */ `
uniform float uTime;
uniform sampler2D uNoise;
/* Broad gusts rolling downwind. xy: horizontal push, z: gust strength 0..1. */
vec3 valeWind(vec2 p) {
  float gust = textureLod(uNoise, p * 0.0085 - uTime * vec2(0.021, 0.012), 0.0).r;
  float ripple = sin(p.x * 0.7 + p.y * 0.45 - uTime * 2.3);
  gust = smoothstep(0.22, 0.85, gust);
  float push = 0.16 + gust * 0.95 + ripple * (0.07 + 0.12 * gust);
  return vec3(vec2(0.86, 0.5) * push, gust);
}`

export const WORLD_VARYINGS = 'varying vec3 vWorldPos;\nvarying vec3 vWorldNormal;'
/** Appended to project_vertex: world position and normal, instancing-aware. */
export const WORLD_VERTEX = /* glsl */ `
{
  vec4 wp = vec4(transformed, 1.0);
  vec3 wn = objectNormal;
  #ifdef USE_INSTANCING
    wp = instanceMatrix * wp;
    mat3 im = mat3(instanceMatrix);
    wn = im * (wn / vec3(dot(im[0], im[0]), dot(im[1], im[1]), dot(im[2], im[2])));
  #endif
  vWorldPos = (modelMatrix * wp).xyz;
  vWorldNormal = normalize(mat3(modelMatrix) * wn);
}`

/** Triplanar lookup: xy = fractal/crackle, zw unused; relief accumulates into a world normal push. */
export const TRIPLANAR_GLSL = /* glsl */ `
vec2 stoneNoise(vec3 p, vec3 w) {
  return texture2D(uNoise, p.zy).rg * w.x + texture2D(uNoise, p.xz).rg * w.y + texture2D(uNoise, p.xy).rg * w.z;
}
vec3 stoneRelief(vec3 p, vec3 w) {
  vec2 x = texture2D(uNoise, p.zy).ba - 0.5, y = texture2D(uNoise, p.xz).ba - 0.5, z = texture2D(uNoise, p.xy).ba - 0.5;
  return vec3(0.0, x.y, x.x) * w.x + vec3(y.x, 0.0, y.y) * w.y + vec3(z.x, z.y, 0.0) * w.z;
}`

export interface WeatherOptions {
  key: string
  roughness: number
  metalness?: number
  /** How readily moss settles on upward faces (0 disables). */
  moss: number
  /** Strength of stains and mottling. */
  grime: number
  /** Tilted sediment bands. */
  strata?: number
  /** Verdigris blooming over copper. */
  patina?: number
}

/** Vertex-coloured solid with world-space mottling, rain streaks, relief and moss. */
export function weatheredMaterial(shared: Shared, options: WeatherOptions): THREE.MeshStandardMaterial {
  const material = new THREE.MeshStandardMaterial({
    vertexColors: true, roughness: options.roughness, metalness: options.metalness ?? 0,
  })
  const f = (v: number): string => v.toFixed(3)
  patch(material, `weather-${options.key}`, { uNoise: shared.uNoise }, [
    ['common', WORLD_VARYINGS],
    ['project_vertex', WORLD_VERTEX],
  ], [
    ['common', `${WORLD_VARYINGS}\nuniform sampler2D uNoise;\n${TRIPLANAR_GLSL}\nfloat vMoss; vec3 vRelief;`],
    ['color_fragment', /* glsl */ `
{
  vec3 wn = normalize(vWorldNormal);
  vec3 w = pow(abs(wn), vec3(5.0)); w /= w.x + w.y + w.z;
  vec2 broad = stoneNoise(vWorldPos * 0.11, w);
  vec2 fine = stoneNoise(vWorldPos * 0.62 + 0.37, w);
  vRelief = stoneRelief(vWorldPos * 0.62 + 0.37, w) + 0.5 * stoneRelief(vWorldPos * 2.1, w);
  float across = dot(vWorldPos.xz, vec2(-wn.z, wn.x));
  float streak = texture2D(uNoise, vec2(across * 0.42, vWorldPos.y * 0.035)).r * (1.0 - abs(wn.y));
  float mottled = 0.62 * broad.x + 0.38 * fine.x;
  diffuseColor.rgb *= mix(1.0, 0.62 + 0.8 * mottled, ${f(options.grime)});
  diffuseColor.rgb = mix(diffuseColor.rgb, diffuseColor.rgb * vec3(0.55, 0.52, 0.45), smoothstep(0.5, 0.85, streak) * ${f(options.grime * 0.75)});
  diffuseColor.rgb *= 1.0 - smoothstep(0.86, 0.98, fine.y) * 0.3 * ${f(options.grime)};
  float bed = texture2D(uNoise, vec2((vWorldPos.x + vWorldPos.z) * 0.02, (vWorldPos.y + vWorldPos.x * 0.16 - vWorldPos.z * 0.1) * 0.34)).r;
  diffuseColor.rgb *= mix(vec3(1.0), mix(vec3(0.6, 0.6, 0.64), vec3(1.34, 1.27, 1.14), smoothstep(0.3, 0.7, bed)), ${f(options.strata ?? 0)} * (1.0 - 0.6 * abs(wn.y)));
  diffuseColor.rgb = mix(diffuseColor.rgb, vec3(0.13, 0.36, 0.31), smoothstep(0.52, 0.78, broad.x * 0.6 + fine.x * 0.5) * ${f(options.patina ?? 0)});
  vMoss = smoothstep(0.38, 0.72, wn.y * 0.72 + (broad.x - 0.5) * 1.15 + (fine.x - 0.5) * 0.5) * ${f(options.moss)};
  vec3 mossTone = mix(vec3(0.105, 0.17, 0.028), vec3(0.27, 0.34, 0.06), fine.x);
  diffuseColor.rgb = mix(diffuseColor.rgb, mossTone, vMoss);
}`],
    ['roughnessmap_fragment', 'roughnessFactor = mix(roughnessFactor, 0.97, vMoss);'],
    ['metalnessmap_fragment', 'metalnessFactor *= 1.0 - vMoss;'],
    ['normal_fragment_maps', 'normal = normalize(normal - (viewMatrix * vec4(vRelief, 0.0)).xyz * 0.55);'],
  ])
  return material
}

const ZERO: Vec3 = [0, 0, 0]

/** Accumulates flat-shaded solids into one geometry. Colours are linear working space. */
export class Sculptor {
  readonly matrix = new THREE.Matrix4()
  /** Per-vertex sway weight, written to the optional `flex` attribute. */
  flex = 0
  /** Brightness lift on chamfers: catches the eye like worn, sun-bleached edges. */
  edge = 1.16
  private readonly positions: number[] = []
  private readonly normals: number[] = []
  private readonly colors: number[] = []
  private readonly flexes: number[] = []
  private r = 1
  private g = 1
  private b = 1
  private readonly va = new THREE.Vector3()
  private readonly vb = new THREE.Vector3()
  private readonly vc = new THREE.Vector3()
  private readonly vn = new THREE.Vector3()
  private readonly ve = new THREE.Vector3()

  color(color: THREE.Color, gain = 1): this {
    this.r = color.r * gain; this.g = color.g * gain; this.b = color.b * gain
    return this
  }
  at(x: number, y: number, z: number, yaw = 0, pitch = 0, roll = 0): this {
    this.matrix.makeRotationFromEuler(new THREE.Euler(pitch, yaw, roll, 'YXZ')).setPosition(x, y, z)
    return this
  }
  get triangles(): number { return this.positions.length / 9 }

  /** One triangle; pass `inside` to orient it away from a solid's interior point. */
  tri(a: Vec3, b: Vec3, c: Vec3, gain = 1, inside?: Vec3): void {
    const { va, vb, vc, vn, ve } = this
    va.set(...a); vb.set(...b); vc.set(...c)
    vn.subVectors(vb, va).cross(ve.subVectors(vc, va))
    let flip = false
    if (inside) {
      ve.set((a[0] + b[0] + c[0]) / 3 - inside[0], (a[1] + b[1] + c[1]) / 3 - inside[1], (a[2] + b[2] + c[2]) / 3 - inside[2])
      flip = vn.dot(ve) < 0
      if (flip) vn.negate()
    }
    if (vn.lengthSq() < 1e-14) return
    vn.transformDirection(this.matrix)
    va.applyMatrix4(this.matrix); vb.applyMatrix4(this.matrix); vc.applyMatrix4(this.matrix)
    for (const v of flip ? [va, vc, vb] : [va, vb, vc]) {
      this.positions.push(v.x, v.y, v.z)
      this.normals.push(vn.x, vn.y, vn.z)
      this.colors.push(this.r * gain, this.g * gain, this.b * gain)
      this.flexes.push(this.flex)
    }
  }
  quad(a: Vec3, b: Vec3, c: Vec3, d: Vec3, gain = 1, inside?: Vec3): void {
    this.tri(a, b, c, gain, inside)
    this.tri(a, c, d, gain, inside)
  }

  /** Chamfered box centred on the current transform. */
  box(hx: number, hy: number, hz: number, bevel: number, ox = 0, oy = 0, oz = 0): void {
    const k = Math.min(bevel, hx * 0.48, hy * 0.48, hz * 0.48), o: Vec3 = [ox, oy, oz], e = this.edge
    const p = (x: number, y: number, z: number): Vec3 => [ox + x, oy + y, oz + z]
    const ix = hx - k, iy = hy - k, iz = hz - k
    for (const s of [-1, 1]) {
      this.quad(p(s * hx, -iy, -iz), p(s * hx, iy, -iz), p(s * hx, iy, iz), p(s * hx, -iy, iz), 1, o)
      this.quad(p(-ix, s * hy, -iz), p(ix, s * hy, -iz), p(ix, s * hy, iz), p(-ix, s * hy, iz), 1, o)
      this.quad(p(-ix, -iy, s * hz), p(ix, -iy, s * hz), p(ix, iy, s * hz), p(-ix, iy, s * hz), 1, o)
      for (const t of [-1, 1]) {
        this.quad(p(s * hx, t * iy, -iz), p(s * hx, t * iy, iz), p(s * ix, t * hy, iz), p(s * ix, t * hy, -iz), e, o)
        this.quad(p(s * hx, -iy, t * iz), p(s * hx, iy, t * iz), p(s * ix, iy, t * hz), p(s * ix, -iy, t * hz), e, o)
        this.quad(p(-ix, s * hy, t * iz), p(ix, s * hy, t * iz), p(ix, s * iy, t * hz), p(-ix, s * iy, t * hz), e, o)
        for (const u of [-1, 1]) this.tri(p(s * hx, t * iy, u * iz), p(s * ix, t * hy, u * iz), p(s * ix, t * iy, u * hz), e, o)
      }
    }
  }

  /** Chamfered block swept around +Z: radii r0..r1, depth z0..z1, angles a0..a1 (radians). */
  arc(r0: number, r1: number, z0: number, z1: number, a0: number, a1: number, bevel: number, segments: number, cx = 0, cy = 0): void {
    const k = Math.min(bevel, (r1 - r0) * 0.45, (z1 - z0) * 0.45)
    const section: [number, number][] = [
      [r0 + k, z0], [r1 - k, z0], [r1, z0 + k], [r1, z1 - k], [r1 - k, z1], [r0 + k, z1], [r0, z1 - k], [r0, z0 + k],
    ]
    const rm = (r0 + r1) / 2, zm = (z0 + z1) / 2
    const p = (i: number, a: number): Vec3 => [cx + Math.cos(a) * section[i]![0], cy + Math.sin(a) * section[i]![0], section[i]![1]]
    for (let s = 0; s < segments; s++) {
      const a = lerp(a0, a1, s / segments), b = lerp(a0, a1, (s + 1) / segments), m = (a + b) / 2
      const inside: Vec3 = [cx + Math.cos(m) * rm, cy + Math.sin(m) * rm, zm]
      for (let i = 0; i < 8; i++) {
        const n = (i + 1) % 8
        this.quad(p(i, a), p(n, a), p(n, b), p(i, b), i % 2 ? this.edge : 1, inside)
      }
    }
    if (a1 - a0 > Math.PI * 1.999) return
    for (const [a, m] of [[a0, a0 + 0.02], [a1, a1 - 0.02]] as const) {
      const inside: Vec3 = [cx + Math.cos(m) * rm, cy + Math.sin(m) * rm, zm]
      for (let i = 1; i < 7; i++) this.tri(p(0, a), p(i, a), p(i + 1, a), 0.92, inside)
    }
  }

  /** Faceted solid of revolution around +Y from [radius, height] pairs, bottom to top. */
  lathe(profile: readonly (readonly [number, number])[], sides: number, twist = 0): void {
    const p = (i: number, s: number): Vec3 => {
      const a = (s / sides) * Math.PI * 2 + twist * i
      return [Math.cos(a) * profile[i]![0], profile[i]![1], Math.sin(a) * profile[i]![0]]
    }
    for (let i = 0; i < profile.length - 1; i++) {
      for (let s = 0; s < sides; s++) {
        const a = p(i, s), b = p(i, s + 1), c = p(i + 1, s + 1), d = p(i + 1, s)
        this.quad(a, d, c, b)
      }
    }
  }

  tube(points: readonly Vec3[], radius: number, sides: number): void {
    const dir = new THREE.Vector3(), side = new THREE.Vector3(), up = new THREE.Vector3()
    const rings = points.map((pt, i): Vec3[] => {
      const a = points[Math.max(0, i - 1)]!, b = points[Math.min(points.length - 1, i + 1)]!
      dir.set(b[0] - a[0], b[1] - a[1], b[2] - a[2]).normalize()
      side.set(-dir.z, 0, dir.x)
      if (side.lengthSq() < 1e-4) side.set(1, 0, 0)
      side.normalize(); up.crossVectors(side, dir)
      return Array.from({ length: sides }, (_, s): Vec3 => {
        const t = (s / sides) * Math.PI * 2, c = Math.cos(t) * radius, n = Math.sin(t) * radius
        return [pt[0] + side.x * c + up.x * n, pt[1] + side.y * c + up.y * n, pt[2] + side.z * c + up.z * n]
      })
    })
    for (let i = 0; i < rings.length - 1; i++) {
      const mid: Vec3 = [(points[i]![0] + points[i + 1]![0]) / 2, (points[i]![1] + points[i + 1]![1]) / 2, (points[i]![2] + points[i + 1]![2]) / 2]
      for (let s = 0; s < sides; s++) {
        const n = (s + 1) % sides
        this.quad(rings[i]![s]!, rings[i]![n]!, rings[i + 1]![n]!, rings[i + 1]![s]!, 1, mid)
      }
    }
  }

  build(withFlex = false): THREE.BufferGeometry {
    const geometry = new THREE.BufferGeometry()
    geometry.setAttribute('position', new THREE.Float32BufferAttribute(this.positions, 3))
    geometry.setAttribute('normal', new THREE.Float32BufferAttribute(this.normals, 3))
    geometry.setAttribute('color', new THREE.Float32BufferAttribute(this.colors, 3))
    if (withFlex) geometry.setAttribute('flex', new THREE.Float32BufferAttribute(this.flexes, 1))
    geometry.computeBoundingSphere()
    return geometry
  }
}
export const ORIGIN = ZERO

/** Everything a world part creates, so disposal is one sweep. */
export class Scope {
  readonly root = new THREE.Group()
  private readonly trash: { dispose(): void }[] = []
  own<T extends { dispose(): void }>(item: T): T { this.trash.push(item); return item }
  mesh(geometry: THREE.BufferGeometry, material: THREE.Material, name: string, cast = false, receive = true): THREE.Mesh {
    const mesh = new THREE.Mesh(this.own(geometry), this.own(material))
    this.add(mesh, name, cast, receive)
    return mesh
  }
  instanced(geometry: THREE.BufferGeometry, material: THREE.Material, count: number, name: string, cast = false, receive = true): THREE.InstancedMesh {
    const mesh = new THREE.InstancedMesh(this.own(geometry), this.own(material), count)
    this.own(mesh)
    this.add(mesh, name, cast, receive)
    return mesh
  }
  add(object: THREE.Object3D, name: string, cast = false, receive = true): void {
    object.name = name
    object.castShadow = cast
    object.receiveShadow = receive
    this.root.add(object)
  }
  dispose(): void {
    this.root.removeFromParent()
    for (const item of new Set(this.trash)) item.dispose()
    this.trash.length = 0
    this.root.clear()
  }
}
