import * as THREE from 'three'

/**
 * Everything a fight throws into the air. Pieces are launched once and then fly on the GPU, so a
 * frame only advances a clock. Two instanced draws while something moves, none at rest.
 * Shaders write premultiplied colour: `add` near 1 glows, near 0 covers what is behind it.
 */

export const SPARK = 0, PUFF = 1, STRAND = 2, SHARD = 3, STAR = 4, GLOW = 5
export type Look = typeof SPARK | typeof PUFF | typeof STRAND | typeof SHARD | typeof STAR | typeof GLOW
export type Hue = readonly [number, number, number]

const COMMON = {
  transparent: true, depthWrite: false, side: THREE.DoubleSide,
  blending: THREE.CustomBlending, blendEquation: THREE.AddEquation, blendSrc: THREE.OneFactor, blendDst: THREE.OneMinusSrcAlphaFactor,
} as const

const NOISE = /* glsl */ `
float hash(vec2 p) { return fract(sin(dot(p, vec2(41.3, 289.1))) * 43758.5453); }
float vnoise(vec2 p) {
  vec2 i = floor(p), f = fract(p); f = f * f * (3.0 - 2.0 * f);
  return mix(mix(hash(i), hash(i + vec2(1.0, 0.0)), f.x), mix(hash(i + vec2(0.0, 1.0)), hash(i + 1.0), f.x), f.y);
}`

/** Shared bookkeeping: a ring of instances whose attributes upload only where something changed. */
abstract class Pool {
  readonly mesh: THREE.Mesh
  protected readonly data: Float32Array
  protected readonly geometry = new THREE.InstancedBufferGeometry()
  private readonly buffer: THREE.InstancedInterleavedBuffer
  protected next = 0
  /** Clock time at which the last live piece ends. */
  private until = -1
  private dirty = false

  constructor(protected readonly size: number, protected readonly stride: number, layout: readonly (readonly [string, number])[], material: THREE.ShaderMaterial, name: string, order: number) {
    this.data = new Float32Array(size * stride)
    this.buffer = new THREE.InstancedInterleavedBuffer(this.data, stride)
    this.buffer.setUsage(THREE.DynamicDrawUsage)
    let offset = 0
    for (const [key, width] of layout) { this.geometry.setAttribute(key, new THREE.InterleavedBufferAttribute(this.buffer, width, offset)); offset += width }
    this.geometry.instanceCount = size
    this.mesh = new THREE.Mesh(this.geometry, material)
    this.mesh.name = name
    this.mesh.frustumCulled = false
    this.mesh.matrixAutoUpdate = false
    this.mesh.renderOrder = order
  }
  /** Reserves the oldest slot until `end` and returns where its floats begin. */
  protected claim(end: number): number {
    const at = this.next * this.stride
    this.next = (this.next + 1) % this.size
    this.until = Math.max(this.until, end)
    this.dirty = true
    return at
  }
  get idle(): boolean { return !this.mesh.visible }
  /** Sleeps once the last piece has landed. */
  advance(now: number): void {
    if (this.dirty) { this.buffer.needsUpdate = true; this.dirty = false }
    this.mesh.visible = now < this.until
  }
  clear(): void { this.data.fill(0); this.until = -1; this.dirty = true }
  dispose(): void {
    this.mesh.removeFromParent()
    this.geometry.dispose()
    ;(this.mesh.material as THREE.Material).dispose()
  }
}

// ---- bits: sparks, dust, straw, ice, glints ------------------------------------------------------------

export class Bits extends Pool {
  constructor(clock: { value: number }) {
    super(320, 18, [['iFrom', 4], ['iMove', 4], ['iTint', 4], ['iForm', 4], ['iTurn', 2]], new THREE.ShaderMaterial({
      ...COMMON, name: 'practice-bits', uniforms: { uNow: clock },
      vertexShader: /* glsl */ `
attribute vec4 iFrom; attribute vec4 iMove; attribute vec4 iTint; attribute vec4 iForm; attribute vec2 iTurn;
uniform float uNow;
varying vec2 vAt; varying vec4 vTint; varying vec3 vKind;
void main() {
  // iFrom: start, birth. iMove: velocity, life. iForm: size, drag, gravity, look. iTurn: seed, floor.
  float age = uNow - iFrom.w, t = iMove.w > 0.0 ? age / iMove.w : 2.0;
  vAt = position.xy; vTint = iTint; vKind = vec3(t, iForm.w, iTurn.x);
  if (t < 0.0 || t >= 1.0) { gl_Position = vec4(0.0, 0.0, 2.0, 1.0); return; }
  float drag = max(iForm.y, 0.01), glide = (1.0 - exp(-drag * age)) / drag;
  vec3 p = iFrom.xyz + iMove.xyz * glide; p.y -= 0.5 * iForm.z * age * age;
  vec3 v = iMove.xyz * exp(-drag * age); v.y -= iForm.z * age;
  if (p.y < iTurn.y) { p.y = iTurn.y; v *= 0.05; }
  vec4 eye = viewMatrix * vec4(p, 1.0);
  float look = iForm.w, size = iForm.x;
  vec2 box = position.xy * size;
  if (look < 0.5) {
    vec3 ev = mat3(viewMatrix) * v;
    vec2 along = length(ev.xy) > 0.02 ? normalize(ev.xy) : vec2(0.0, 1.0);
    float stretch = size * (1.0 + min(length(ev.xy) * 0.62, 9.0)) * (1.0 - t * 0.6);
    box = along * position.y * stretch + vec2(-along.y, along.x) * position.x * size * (1.0 - t);
  } else {
    float turn = iTurn.x * 6.283 + (look > 1.5 && look < 3.5 ? age * (iTurn.x - 0.5) * 22.0 * step(iTurn.y + 0.001, p.y) : age * (iTurn.x - 0.5) * 0.8);
    if (look > 3.5) turn = look > 4.5 ? 0.0 : iTurn.x * 1.2;
    if (look > 0.5 && look < 1.5) box *= 0.45 + 1.5 * sqrt(t);
    if (look > 1.5 && look < 2.5) box.x *= 0.09;
    if (look > 2.5 && look < 3.5) box.x *= 0.36 * (0.35 + 0.65 * abs(sin(age * 9.0 * iTurn.x + iTurn.x * 20.0)));
    if (look > 3.5 && look < 4.5) box *= sin(min(1.0, t * 1.5 + 0.25) * 3.1416) * 0.5 + 0.55;
    float c = cos(turn), s = sin(turn);
    box = vec2(box.x * c - box.y * s, box.x * s + box.y * c);
  }
  // Light sources sit a little in front of whatever they are burning on.
  if (look > 3.5) eye.xyz *= 1.0 - 0.16 / max(1.0, length(eye.xyz));
  eye.xy += box;
  gl_Position = projectionMatrix * eye;
}`,
      fragmentShader: /* glsl */ `
varying vec2 vAt; varying vec4 vTint; varying vec3 vKind;
${NOISE}
void main() {
  float t = vKind.x, look = vKind.y, r = length(vAt), a = 0.0, heat = 1.0;
  if (look < 0.5) { a = (1.0 - smoothstep(0.15, 1.0, abs(vAt.x))) * smoothstep(-1.0, 0.5, vAt.y) * (1.0 - smoothstep(0.7, 1.0, vAt.y)); heat = 1.0 + a * 1.4; }
  else if (look < 1.5) {
    float n = vnoise(vAt * 2.4 + vKind.z * 37.0) * 0.65 + vnoise(vAt * 5.3 - vKind.z * 11.0) * 0.35;
    a = smoothstep(1.0, 0.25, r + (n - 0.5) * 0.9) * (1.0 - t) * (1.0 - t) * smoothstep(0.0, 0.08, t); heat = 0.72 + 0.5 * n;
  }
  else if (look < 2.5) { a = 1.0 - smoothstep(0.85, 1.0, t); heat = 0.75 + 0.35 * step(0.0, vAt.x); }
  else if (look < 3.5) { a = step(abs(vAt.x) + abs(vAt.y), 1.0) * (1.0 - smoothstep(0.75, 1.0, t)); heat = 0.65 + 0.7 * step(0.0, vAt.x) + 0.5 * step(0.55, vAt.y); }
  else if (look < 4.5) { vec2 q = abs(vAt); a = max(0.0, 1.0 - r) * (0.025 / (q.x * q.y * 6.0 + 0.02) + 0.6 * smoothstep(0.34, 0.0, r)); a = min(a, 1.6) * (1.0 - t); heat = 1.0 + smoothstep(0.3, 0.0, r); }
  else { float g = max(0.0, 1.0 - r); a = g * g * g * (1.0 - t) ; }
  if (a < 0.004) discard;
  float add = vTint.a;
  gl_FragColor = vec4(vTint.rgb * heat * a, min(a, 1.0) * (1.0 - add));
}`,
    }), 'practice-bits', 6)
    const quad = new Float32Array([-1, -1, 0, 1, -1, 0, 1, 1, 0, -1, 1, 0])
    this.geometry.setAttribute('position', new THREE.BufferAttribute(quad, 3))
    this.geometry.setIndex([0, 1, 2, 0, 2, 3])
  }

  /** `add` 1 is light, 0 is matter. Bits never fall through `floor`. */
  launch(now: number, look: Look, x: number, y: number, z: number, vx: number, vy: number, vz: number, life: number, size: number, drag: number, gravity: number, hue: Hue, gain: number, add: number, seed: number, floor = -1e3): void {
    const o = this.claim(now + life), d = this.data
    d[o] = x; d[o + 1] = y; d[o + 2] = z; d[o + 3] = now
    d[o + 4] = vx; d[o + 5] = vy; d[o + 6] = vz; d[o + 7] = life
    d[o + 8] = hue[0] * gain; d[o + 9] = hue[1] * gain; d[o + 10] = hue[2] * gain; d[o + 11] = add
    d[o + 12] = size; d[o + 13] = drag; d[o + 14] = gravity; d[o + 15] = look
    d[o + 16] = seed; d[o + 17] = floor
  }
}

// ---- ribbons: thrusts, sweeps, arrow wakes and arcs of current -------------------------------------------

export const BLADE = 0, WAKE = 1, CURRENT = 2
export type Stroke = typeof BLADE | typeof WAKE | typeof CURRENT
const SEGMENTS = 26

export class Ribbons extends Pool {
  constructor(clock: { value: number }) {
    super(40, 20, [['iA', 4], ['iB', 4], ['iBend', 4], ['iTint', 4], ['iForm', 4]], new THREE.ShaderMaterial({
      ...COMMON, name: 'practice-ribbons', uniforms: { uNow: clock },
      vertexShader: /* glsl */ `
attribute vec4 iA; attribute vec4 iB; attribute vec4 iBend; attribute vec4 iTint; attribute vec4 iForm;
uniform float uNow;
varying vec2 vAt; varying vec4 vTint; varying vec4 vRun;
${NOISE}
vec3 path(float s) { return mix(iA.xyz, iB.xyz, s) + iBend.xyz * 4.0 * s * (1.0 - s); }
void main() {
  // iA: start, birth. iB: end, life. iBend: bow of the curve, width. iForm: travel time, stroke, tail length, seed.
  float age = uNow - iA.w, t = iB.w > 0.0 ? age / iB.w : 2.0, s = position.x;
  vAt = vec2(s, position.y); vTint = iTint; vRun = vec4(t, iForm.x > 0.0 ? age / iForm.x : 1e3, iForm.y, iForm.z);
  if (t < 0.0 || t >= 1.0) { gl_Position = vec4(0.0, 0.0, 2.0, 1.0); return; }
  float head = min(vRun.y, 1.0);
  // A wake only ever spans the stretch it is drawing.
  float q = iForm.y > 0.5 && iForm.y < 1.5 ? mix(max(0.0, head - iForm.z), head, s) : s;
  vec3 p = path(q), dir = path(min(1.0, q + 0.02)) - path(max(0.0, q - 0.02));
  if (iForm.y > 1.5) {
    float beat = floor(uNow * 34.0) + iForm.w * 9.0, pin = sin(3.1416 * s);
    p += (vec3(hash(vec2(floor(s * 13.0), beat)), hash(vec2(floor(s * 13.0), beat + 3.0)), hash(vec2(floor(s * 13.0), beat + 7.0))) - 0.5) * 0.34 * pin;
  }
  vec3 eye = (viewMatrix * vec4(p, 1.0)).xyz, flow = mat3(viewMatrix) * dir;
  vec3 side = cross(flow, eye); side = length(side) > 1e-5 ? normalize(side) : vec3(1.0, 0.0, 0.0);
  float shape = iForm.y < 0.5 ? pow(max(0.0, sin(3.1416 * pow(s, 1.5))), 0.7) : iForm.y < 1.5 ? 0.25 + 0.75 * s : 1.0;
  eye += side * position.y * iBend.w * shape;
  gl_Position = projectionMatrix * vec4(eye, 1.0);
}`,
      fragmentShader: /* glsl */ `
varying vec2 vAt; varying vec4 vTint; varying vec4 vRun;
${NOISE}
void main() {
  // Varyings overshoot past triangle edges under MSAA; a negative base would make pow() return NaN.
  float t = vRun.x, edge = clamp(1.0 - abs(vAt.y), 0.0, 1.0), a;
  vec3 c = vTint.rgb;
  if (vRun.z < 0.5) {
    // Steel passing: a hard leading lip, a body torn into streaks, then nothing.
    float head = min(vRun.y, 1.0), drawn = smoothstep(head, head - 0.1, vAt.x), worn = smoothstep((t - 0.25) * 1.5 - 0.3, (t - 0.25) * 1.5 + 0.12, vAt.x);
    float grain = vnoise(vec2(vAt.x * 5.0 - t * 2.0, vAt.y * 9.0)) * 0.6 + vnoise(vec2(vAt.x * 11.0, vAt.y * 23.0)) * 0.4;
    float core = smoothstep(0.55, 1.0, edge), lip = smoothstep(0.3, 0.0, abs(vAt.y - 0.55)) * 0.9;
    a = (core + lip * 0.7 + 0.5 * smoothstep(0.35, 0.8, grain) * smoothstep(0.0, 0.4, edge)) * drawn * worn * (1.0 - t * 0.55);
    c = mix(c, vec3(max(c.r, max(c.g, c.b))) * vec3(0.95, 1.0, 1.0), core * 0.55 * (1.0 - t));
  } else if (vRun.z < 1.5) {
    a = pow(edge, 1.6) * vAt.x * vAt.x * (1.0 - smoothstep(0.55, 1.0, t)) * (0.75 + 0.5 * vnoise(vec2(vAt.x * 14.0, t * 9.0)));
    c *= 0.8 + 1.2 * smoothstep(0.75, 1.0, vAt.x);
  } else {
    a = (smoothstep(0.72, 1.0, edge) * 1.5 + pow(edge, 3.0) * 0.4) * (1.0 - t) * step(0.18, hash(vec2(floor(t * 11.0), vRun.w)));
  }
  a *= vTint.a;
  if (a < 0.004) discard;
  gl_FragColor = vec4(c * a, a * 0.12);
}`,
    }), 'practice-ribbons', 5)
    const position: number[] = [], index: number[] = []
    for (let i = 0; i <= SEGMENTS; i++) {
      position.push(i / SEGMENTS, -1, 0, i / SEGMENTS, 1, 0)
      if (i) { const k = i * 2; index.push(k - 2, k, k - 1, k - 1, k, k + 1) }
    }
    this.geometry.setAttribute('position', new THREE.Float32BufferAttribute(position, 3))
    this.geometry.setIndex(index)
  }

  /** `delay` lets one blow follow another without a timer. */
  draw(now: number, stroke: Stroke, ax: number, ay: number, az: number, bx: number, by: number, bz: number, cx: number, cy: number, cz: number, width: number, travel: number, life: number, tail: number, hue: Hue, gain: number, delay = 0, alpha = 1): void {
    const o = this.claim(now + delay + life), d = this.data
    d[o] = ax; d[o + 1] = ay; d[o + 2] = az; d[o + 3] = now + delay
    d[o + 4] = bx; d[o + 5] = by; d[o + 6] = bz; d[o + 7] = life
    d[o + 8] = cx; d[o + 9] = cy; d[o + 10] = cz; d[o + 11] = width
    d[o + 12] = hue[0] * gain; d[o + 13] = hue[1] * gain; d[o + 14] = hue[2] * gain; d[o + 15] = alpha
    d[o + 16] = travel; d[o + 17] = stroke; d[o + 18] = tail; d[o + 19] = (o * 0.37) % 1
  }
}
