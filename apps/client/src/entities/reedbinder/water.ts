import * as THREE from 'three'
import { SUN_DIRECTION } from '../../engine/view/atmosphere'
import { lerp, makeRandom } from './forge'
import { splice } from './materials'

const RINGS = 28, DROPS = 56, GRAVITY = 9.8, TAU = Math.PI * 2
/** The creek carries every ring gently downstream, along the machine's own +X. */
const CURRENT = 0.16

const WAVE_GLSL = /* glsl */ `
/* Several crests trail the leading front, fading inwards. */
float waveEnvelope(float q) { return smoothstep(-6.2, -0.4, q) * (1.0 - smoothstep(0.1, 1.0, q)); }`

/**
 * What the machine does to the surface: quiet concentric rings and droplets that fall from its bill.
 * Everything lives in the machine's root space, where y = 0 is the water. Two draw calls.
 */
export class Disturbance {
  readonly rings: THREE.Mesh<THREE.InstancedBufferGeometry, THREE.MeshStandardMaterial>
  readonly drops: THREE.Mesh<THREE.InstancedBufferGeometry, THREE.MeshStandardMaterial>
  private readonly time = { value: 0 }
  private readonly ring = new Float32Array(RINGS * 8).fill(-1e3)
  private readonly drop = new Float32Array(DROPS * 8).fill(-1e3)
  private readonly ringBuffer: THREE.InstancedInterleavedBuffer
  private readonly dropBuffer: THREE.InstancedInterleavedBuffer
  private readonly random = makeRandom(0x3b9d)
  private nextRing = 0
  private nextDrop = 0

  constructor() {
    const positions: number[] = [], normals: number[] = [], index: number[] = [], around = 32, rows = 13
    for (let s = 0; s <= around; s++) for (let k = 0; k <= rows; k++) {
      const a = (s % around) / around * TAU
      positions.push(Math.cos(a), k / rows, Math.sin(a)); normals.push(0, 1, 0)
      if (s < around && k < rows) { const i = s * (rows + 1) + k, j = i + rows + 1; index.push(i, j, i + 1, j, j + 1, i + 1) }
    }
    const band = new THREE.InstancedBufferGeometry()
    band.setAttribute('position', new THREE.Float32BufferAttribute(positions, 3))
    band.setAttribute('normal', new THREE.Float32BufferAttribute(normals, 3))
    band.setIndex(index)
    this.ringBuffer = new THREE.InstancedInterleavedBuffer(this.ring, 8, 1).setUsage(THREE.DynamicDrawUsage)
    band.setAttribute('aRing', new THREE.InterleavedBufferAttribute(this.ringBuffer, 4, 0)) // x, z, birth, life
    band.setAttribute('aWave', new THREE.InterleavedBufferAttribute(this.ringBuffer, 4, 4)) // height, speed, wavelength, start
    band.instanceCount = RINGS
    const water = new THREE.MeshStandardMaterial({ roughness: 0.12, metalness: 0, transparent: true, depthWrite: false })
    water.onBeforeCompile = (shader) => {
      Object.assign(shader.uniforms, { uFxTime: this.time, uSun: { value: SUN_DIRECTION } })
      shader.vertexShader = splice(shader.vertexShader, 'common', /* glsl */ `
uniform float uFxTime; attribute vec4 aRing; attribute vec4 aWave;
varying vec2 vLocal; varying vec3 vFront; varying vec3 vWorld;${WAVE_GLSL}`)
      shader.vertexShader = splice(shader.vertexShader, 'begin_vertex', /* glsl */ `
{
  float age = uFxTime - aRing.z, t = clamp(age / aRing.w, 0.0, 1.0);
  float front = aWave.w + aWave.y * age / (1.0 + 0.3 * age), width = aWave.z * (1.0 + 0.5 * age);
  vFront = vec3(front, width, aWave.x * smoothstep(0.0, 0.12, age) * (1.0 - t) * (1.0 - t));
  float r = mix(max(front - 6.2 * width, 0.0), front + width, position.y);
  vLocal = position.xz * r;
  float q = (r - front) / width, alive = step(0.0, age) * step(age, aRing.w);
  transformed = vec3(aRing.x + vLocal.x + ${CURRENT} * age, 0.005 + 0.35 * vFront.z * waveEnvelope(q) * cos(q * 2.7), aRing.y + vLocal.y) * alive;
  vWorld = (modelMatrix * vec4(transformed, 1.0)).xyz;
}`)
      let f = splice(shader.fragmentShader, 'common', `uniform vec3 uSun; uniform mat3 normalMatrix; varying vec2 vLocal; varying vec3 vFront; varying vec3 vWorld;${WAVE_GLSL}`)
      f = splice(f, 'color_fragment', /* glsl */ `
vec3 waveNormal; float waveBand;
{
  float r = max(length(vLocal), 1e-4), q = (r - vFront.x) / vFront.y;
  vec2 dir = vLocal / r;
  waveBand = waveEnvelope(q);
  float swell = cos(q * 2.7), slope = -vFront.z * waveBand * sin(q * 2.7) * 2.7 / vFront.y;
  waveNormal = normalize(vec3(-slope * dir.x, 1.0, -slope * dir.y));
  diffuseColor.rgb = mix(vec3(0.012, 0.2, 0.235), vec3(0.3, 0.62, 0.57), smoothstep(-0.5, 1.0, swell));
  diffuseColor.a = waveBand * smoothstep(0.0, 0.006, vFront.z) * (0.08 + 0.27 * abs(swell));
}`)
      f = splice(f, 'normal_fragment_maps', 'normal = normalize(normalMatrix * waveNormal);')
      f = splice(f, 'emissivemap_fragment', /* glsl */ `
{
  vec3 ray = normalize(vWorld - cameraPosition), lifted = normalize((vec4(normal, 0.0) * viewMatrix).xyz);
  totalEmissiveRadiance += vec3(1.0, 0.93, 0.76) * smoothstep(0.95, 0.992, dot(reflect(ray, lifted), uSun)) * 0.7 * waveBand;
}`)
      shader.fragmentShader = f
    }
    water.customProgramCacheKey = () => 'calyx-reedbinder-rings'
    this.rings = new THREE.Mesh(band, water)
    this.rings.name = 'reedbinder-rings'
    this.rings.renderOrder = 3 // above the creek, which writes no depth

    const bead = new THREE.InstancedBufferGeometry(), facets = new THREE.IcosahedronGeometry(1, 0)
    bead.setAttribute('position', facets.getAttribute('position'))
    bead.setAttribute('normal', facets.getAttribute('normal'))
    this.dropBuffer = new THREE.InstancedInterleavedBuffer(this.drop, 8, 1).setUsage(THREE.DynamicDrawUsage)
    bead.setAttribute('aOrigin', new THREE.InterleavedBufferAttribute(this.dropBuffer, 4, 0)) // xyz, birth
    bead.setAttribute('aFlight', new THREE.InterleavedBufferAttribute(this.dropBuffer, 4, 4)) // velocity, size
    bead.instanceCount = DROPS
    const glass = new THREE.MeshStandardMaterial({ color: 0x9fd2cb, roughness: 0.08, metalness: 0.1 })
    glass.onBeforeCompile = (shader) => {
      shader.uniforms.uFxTime = this.time
      shader.vertexShader = splice(shader.vertexShader, 'common', 'uniform float uFxTime; attribute vec4 aOrigin; attribute vec4 aFlight;')
      shader.vertexShader = splice(shader.vertexShader, 'begin_vertex', /* glsl */ `
{
  float age = uFxTime - aOrigin.w, fall = aFlight.y - ${GRAVITY.toFixed(1)} * age;
  vec3 spot = aOrigin.xyz + aFlight.xyz * age; spot.y -= ${(GRAVITY / 2).toFixed(2)} * age * age;
  // Beads cling round, then draw out as they gather speed.
  float drawn = 1.0 + min(1.6, abs(fall) * 0.42), size = aFlight.w * step(0.0, age) * step(0.0, spot.y) * smoothstep(0.0, 0.06, age);
  transformed = spot + vec3(position.x, position.y * drawn, position.z) * size;
}`)
    }
    glass.customProgramCacheKey = () => 'calyx-reedbinder-drops'
    this.drops = new THREE.Mesh(bead, glass)
    this.drops.name = 'reedbinder-drops'
    facets.dispose()
    for (const mesh of [this.rings, this.drops]) {
      mesh.receiveShadow = mesh === this.rings
      mesh.matrixAutoUpdate = false
      // Instances move in the shader, so cull by the reach of the work instead.
      mesh.geometry.boundingSphere = new THREE.Sphere(new THREE.Vector3(0.8, 0.4, 0), 3.6)
    }
  }

  ripple(x: number, z: number, height: number, speed: number, wavelength: number, life: number, delay = 0, start = 0.02): void {
    const o = this.nextRing * 8, r = this.ring
    r[o] = x; r[o + 1] = z; r[o + 2] = this.time.value + delay; r[o + 3] = life
    r[o + 4] = height; r[o + 5] = speed; r[o + 6] = wavelength; r[o + 7] = start
    this.nextRing = (this.nextRing + 1) % RINGS
    this.ringBuffer.needsUpdate = true
  }

  /** Releases one droplet and books the small ring it makes when it lands. */
  drip(x: number, y: number, z: number, vx: number, vy: number, vz: number, size: number): void {
    if (y <= 0.01) return
    const o = this.nextDrop * 8, d = this.drop
    d[o] = x; d[o + 1] = y; d[o + 2] = z; d[o + 3] = this.time.value
    d[o + 4] = vx; d[o + 5] = vy; d[o + 6] = vz; d[o + 7] = size
    this.nextDrop = (this.nextDrop + 1) % DROPS
    this.dropBuffer.needsUpdate = true
    if (this.random() < 0.45) {
      const t = (vy + Math.sqrt(vy * vy + 2 * GRAVITY * y)) / GRAVITY
      this.ripple(x + vx * t, z + vz * t, 0.0045, 0.3, 0.02, 0.9, t, 0.006)
    }
  }

  scatter(x: number, y: number, z: number, count: number, out: number, up: number): void {
    for (let i = 0; i < count; i++) {
      const a = this.random() * TAU, k = out * lerp(0.4, 1, this.random())
      this.drip(x, y, z, Math.cos(a) * k, up * lerp(0.5, 1, this.random()), Math.sin(a) * k, lerp(0.003, 0.0062, this.random()))
    }
  }

  update(dt: number): void {
    this.time.value += dt
    if (this.time.value < 512) return
    // Keep shader time small enough to stay precise through a long session.
    for (let i = 0; i < RINGS; i++) this.ring[i * 8 + 2]! -= 512
    for (let i = 0; i < DROPS; i++) this.drop[i * 8 + 3]! -= 512
    this.time.value -= 512
    this.ringBuffer.needsUpdate = this.dropBuffer.needsUpdate = true
  }

  dispose(): void {
    for (const mesh of [this.rings, this.drops]) { mesh.removeFromParent(); mesh.geometry.dispose(); mesh.material.dispose() }
  }
}
