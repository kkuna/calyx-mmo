import * as THREE from 'three'
import type { Hue } from './effects'

/**
 * Large shapes that belong to the ground and the air: the strike warning, shock waves, the slam's cone
 * and the husk of light behind a raised shield. Ground shapes are draped over the real slope, and their
 * leading edge physically rises, so a wave still reads through knee-high grass.
 */

const BLEND = {
  transparent: true, depthWrite: false, side: THREE.DoubleSide,
  blending: THREE.CustomBlending, blendEquation: THREE.AddEquation, blendSrc: THREE.OneFactor, blendDst: THREE.OneMinusSrcAlphaFactor,
} as const

const NOISE = /* glsl */ `
float hash(vec2 p) { return fract(sin(dot(p, vec2(41.3, 289.1))) * 43758.5453); }
float vnoise(vec2 p) {
  vec2 i = floor(p), f = fract(p); f = f * f * (3.0 - 2.0 * f);
  return mix(mix(hash(i), hash(i + vec2(1.0, 0.0)), f.x), mix(hash(i + vec2(0.0, 1.0)), hash(i + 1.0), f.x), f.y);
}`

const SECTORS = 84, ROWS = 22

/** WARN fills towards its rim; WAVE runs outward; CONE tears forward along one bearing. */
export const WARN = 0, WAVE = 1, CONE = 2

export class Ground {
  readonly mesh: THREE.Mesh
  private readonly position: THREE.BufferAttribute
  private readonly u
  private life = 0
  private age = 0

  constructor(private readonly height: (x: number, z: number) => number, clock: { value: number }) {
    const count = (SECTORS + 1) * (ROWS + 1), geometry = new THREE.BufferGeometry(), polar = new Float32Array(count * 2), index: number[] = []
    for (let j = 0; j <= ROWS; j++) for (let i = 0; i <= SECTORS; i++) {
      const k = j * (SECTORS + 1) + i
      polar[k * 2] = (j / ROWS) * 1.04; polar[k * 2 + 1] = i / SECTORS * Math.PI * 2
      if (i < SECTORS && j < ROWS) index.push(k, k + 1, k + SECTORS + 2, k, k + SECTORS + 2, k + SECTORS + 1)
    }
    this.position = new THREE.BufferAttribute(new Float32Array(count * 3), 3)
    geometry.setAttribute('position', this.position)
    geometry.setAttribute('aPolar', new THREE.BufferAttribute(polar, 2))
    geometry.setIndex(index)
    this.u = {
      uNow: clock, uT: { value: 0 }, uLook: { value: 0 }, uHue: { value: new THREE.Vector3() }, uReach: { value: 1 },
      uRise: { value: 0 }, uLevel: { value: 0 }, uAim: { value: 0 }, uHalf: { value: 9 },
    }
    this.mesh = new THREE.Mesh(geometry, new THREE.ShaderMaterial({
      ...BLEND, name: 'practice-ground', uniforms: this.u, polygonOffset: true, polygonOffsetFactor: -2, polygonOffsetUnits: -4,
      vertexShader: /* glsl */ `
attribute vec2 aPolar;
uniform float uT; uniform float uLook; uniform float uRise; uniform float uLevel; uniform float uAim; uniform float uHalf; uniform float uNow;
varying vec2 vPolar; varying float vCrest;
${NOISE}
void main() {
  vPolar = aPolar;
  float r = aPolar.x, front = uT;
  float off = abs(mod(aPolar.y - uAim + 9.42478, 6.28319) - 3.14159);
  float crest;
  if (uLook < 0.5) crest = smoothstep(0.962, 0.99, r) * (1.0 - smoothstep(0.995, 1.022, r)) + 0.3 * smoothstep(0.1, 0.0, abs(r - front)) * step(r, 0.95);
  else if (uLook < 1.5) crest = smoothstep(front - 0.16, front, r) * (1.0 - smoothstep(front, front + 0.045, r)) * (1.0 - front * 0.45);
  else crest = smoothstep(front - 0.16, front, r) * (1.0 - smoothstep(front, front + 0.05, r)) * (0.2 + 1.1 * vnoise(vec2(aPolar.y * 21.0, 2.0))) * smoothstep(uHalf, uHalf - 0.2, off);
  vCrest = crest;
  vec3 p = position; p.y += 0.035 + crest * uRise * uLevel;
  gl_Position = projectionMatrix * viewMatrix * vec4(p, 1.0);
}`,
      fragmentShader: /* glsl */ `
uniform float uT; uniform float uLook; uniform float uLevel; uniform vec3 uHue; uniform float uReach; uniform float uAim; uniform float uHalf; uniform float uNow;
varying vec2 vPolar; varying float vCrest;
${NOISE}
void main() {
  float r = vPolar.x, q = vPolar.y, m = r * uReach, a = 0.0, cover = 0.3;
  vec3 c = uHue;
  vec2 spot = vec2(cos(q), sin(q)) * m;
  float soil = vnoise(spot * 2.1) * 0.6 + vnoise(spot * 6.7) * 0.4;
  if (uLook < 0.5) {
    // Embers creep outward along furrows. Notches on the rim point away from the machine.
    float cell = fract(q / 6.28319 * 30.0), notch = abs(cell - 0.5) * 2.0;
    float tongue = vnoise(vec2(q * 58.0, uNow * 3.4)) * 0.6 + vnoise(vec2(q * 131.0, uNow * 6.0)) * 0.4;
    float rim = smoothstep(0.962, 0.975, r) * (1.0 - smoothstep(1.0, 1.02, r)) * (0.22 + 0.9 * smoothstep(vCrest * 0.72, vCrest * 0.72 + 0.3, tongue)) * (1.15 - 0.7 * vCrest) + 0.5 * smoothstep(0.009, 0.003, abs(r - 0.968));
    // Barbs taper to a point at the rim, so the way out reads without relying on red.
    float barb = (r - 0.865) / 0.11, teeth = smoothstep(0.0, 0.1, (1.0 - barb) * 0.62 - notch) * step(0.0, barb) * step(barb, 1.0) * (0.35 + 0.65 * soil);
    float fill = smoothstep(uT + 0.02, uT - 0.03, r), lip = smoothstep(0.075, 0.0, abs(r - uT)) * step(r, 1.0);
    float furrow = smoothstep(0.55, 0.9, vnoise(vec2(q * 11.0, m * 0.8 - uNow * 2.2)));
    float hurry = 0.8 + 0.2 * sin(uNow * mix(12.0, 38.0, uT));
    a = rim * hurry + teeth * 0.55 + fill * (0.07 + 0.42 * furrow * soil) * smoothstep(0.1, 0.3, r) + lip * (0.12 + 0.55 * soil * soil);
    c = mix(c, c * vec3(1.25, 3.4, 2.0), rim * smoothstep(0.5, 0.0, vCrest) * 0.6) * (0.85 + 0.45 * uT); cover = 0.8;
  } else if (uLook < 1.5) {
    float trail = smoothstep(uT - 0.34, uT, r) * step(r, uT + 0.05);
    float torn = vnoise(vec2(q * 46.0, r * 5.0)) * 0.6 + vnoise(vec2(q * 17.0, r * 9.0 + 4.0)) * 0.4;
    a = (vCrest * vCrest * (0.25 + 0.9 * smoothstep(0.3, 0.8, torn)) + trail * 0.3 * smoothstep(0.42, 0.85, torn)) * (1.0 - smoothstep(0.5, 1.0, uT));
    cover = 0.16;
  } else {
    float off = abs(mod(q - uAim + 9.42478, 6.28319) - 3.14159), inside = smoothstep(uHalf, uHalf - 0.1, off);
    float crack = 1.0 - smoothstep(0.0, 0.12 + 0.1 * (1.0 - r), abs(vnoise(vec2(q * 7.0, m * 1.1)) - 0.5) * 2.0);
    float fine = 1.0 - smoothstep(0.0, 0.1, abs(vnoise(spot * 2.6) - 0.5) * 2.0);
    float seen = smoothstep(uT + 0.02, uT - 0.06, r) * smoothstep(0.1, 0.22, r), side = smoothstep(0.13, 0.03, abs(off - uHalf + 0.07)) * 0.5;
    a = (seen * (crack * 1.1 + fine * 0.5 + side + 0.07) * (1.0 - smoothstep(0.5, 1.0, uLevel < 1.0 ? 1.0 - uLevel : 0.0)) + vCrest * (0.12 + 0.95 * smoothstep(0.42, 0.85, vnoise(vec2(q * 38.0, r * 4.0)) * 0.65 + vnoise(vec2(q * 90.0, 1.0)) * 0.35))) * inside;
    cover = 0.12;
  }
  a *= uLevel;
  if (a < 0.004) discard;
  gl_FragColor = vec4(c * a, min(1.0, a) * cover);
}`,
    }))
    this.mesh.name = 'practice-ground'
    this.mesh.frustumCulled = false
    this.mesh.matrixAutoUpdate = false
    this.mesh.renderOrder = 3
    this.mesh.visible = false
  }

  get busy(): boolean { return this.life > 0 && this.age < this.life }

  private drape(x: number, z: number, reach: number): void {
    const polar = this.mesh.geometry.getAttribute('aPolar'), p = this.position
    for (let i = 0; i < p.count; i++) {
      const r = polar.getX(i) * reach, q = polar.getY(i), px = x + Math.cos(q) * r, pz = z + Math.sin(q) * r
      p.setXYZ(i, px, this.height(px, pz), pz)
    }
    p.needsUpdate = true
  }

  /** Lays the shape once; the warning keeps its ground for good. */
  lay(look: number, x: number, z: number, reach: number, hue: Hue, gain: number, rise: number, aimX = 0, aimZ = 0, half = 9): void {
    this.drape(x, z, reach)
    const { u } = this
    u.uLook.value = look; u.uReach.value = reach; u.uRise.value = rise; u.uHalf.value = half
    u.uHue.value.set(hue[0], hue[1], hue[2]).multiplyScalar(gain)
    u.uAim.value = Math.atan2(aimZ, aimX)
  }
  /** Runs the laid shape for `life` seconds. */
  run(life: number): void { this.life = life; this.age = 0; this.step(0) }
  step(dt: number): void {
    if (this.life <= 0) return
    this.age += dt
    const t = this.age / this.life
    if (t >= 1) { this.life = 0; this.mesh.visible = false; return }
    const cone = this.u.uLook.value === CONE
    this.hold(cone ? 1 - (1 - Math.min(1, t * 3.4)) ** 2 : 1 - (1 - t) ** 1.9, cone ? Math.min(1, (1 - t) * 1.35) : 1)
  }
  /** Poses the shape directly, as the warning does. */
  hold(front: number, level: number): void {
    this.u.uT.value = front
    this.u.uLevel.value = level
    this.mesh.visible = level > 0.01
  }
  stop(): void { this.life = 0; this.mesh.visible = false }
  dispose(): void { this.mesh.removeFromParent(); this.mesh.geometry.dispose(); (this.mesh.material as THREE.Material).dispose() }
}

// ---- husks of light ----------------------------------------------------------------------------------

/**
 * Six overlapping sepals of light, the shape the old network gave everything it sheltered. A full
 * husk is the Aegis Dome. Limited to a cap facing a blow, it is a raised shield taking the strain.
 */
export class Husk {
  readonly mesh: THREE.Mesh
  private readonly u
  private life = 0
  private age = 0

  constructor(geometry: THREE.BufferGeometry, clock: { value: number }) {
    this.u = {
      uNow: clock, uGrow: { value: 0 }, uFade: { value: 0 }, uHue: { value: new THREE.Vector3() },
      uFace: { value: new THREE.Vector3(0, 1, 0) }, uCap: { value: -2 }, uBlow: { value: 0 },
    }
    this.mesh = new THREE.Mesh(geometry, new THREE.ShaderMaterial({
      ...BLEND, name: 'practice-husk', uniforms: this.u,
      vertexShader: /* glsl */ `
varying vec3 vBall; varying vec3 vNormalView; varying vec3 vEye;
void main() {
  vBall = position;
  vec4 eye = modelViewMatrix * vec4(position, 1.0);
  vNormalView = normalMatrix * position; vEye = -eye.xyz;
  gl_Position = projectionMatrix * eye;
}`,
      fragmentShader: /* glsl */ `
uniform float uNow; uniform float uGrow; uniform float uFade; uniform vec3 uHue; uniform vec3 uFace; uniform float uCap; uniform float uBlow;
varying vec3 vBall; varying vec3 vNormalView; varying vec3 vEye;
${NOISE}
// Distance inside a sepal centred on a bearing, widest low down and closing to a point overhead.
float sepal(float q, float rise, float turn) {
  float k = abs(fract((q + turn) / 1.0472 + 0.5) - 0.5) * 2.0;
  return 1.3 * (1.0 - pow(max(rise, 0.0), 2.1)) - k;
}
void main() {
  vec3 b = normalize(vBall);
  float facing = min(1.0, abs(dot(normalize(vNormalView), normalize(vEye)))), rim = pow(1.0 - facing, 2.6), near = smoothstep(0.5, 1.6, length(vEye));
  float a;
  if (uCap > -1.5) {
    float reach = dot(b, uFace), inside = smoothstep(uCap, uCap + 0.05, reach);
    vec3 side = normalize(cross(uFace, vec3(0.0, 1.0, 0.001))), up = cross(side, uFace);
    float q = atan(dot(b, up), dot(b, side)), out_ = acos(clamp(reach, -1.0, 1.0)) / acos(uCap);
    // Six points, folded like the closed bud, with a seam running out to each notch.
    float k = abs(fract((q + 0.5236) / 1.0472 + 0.5) - 0.5) * 2.0, tip = mix(0.98, 0.7, pow(k, 0.75)), inner = tip * 0.62;
    float ring = smoothstep(0.12, 0.0, abs(out_ - uBlow)) * step(out_, tip);
    a = inside * (smoothstep(0.035, 0.0, abs(out_ - tip)) + 0.55 * smoothstep(0.03, 0.0, abs(out_ - inner)) + step(out_, tip) * (0.13 + 0.14 * k + 0.16 * smoothstep(0.35, 0.7, vnoise(b.xy * 9.0 + uNow)))
      + smoothstep(0.9, 1.0, k) * step(out_, tip) * 0.4 + ring * 0.7 + smoothstep(0.3, 0.0, out_) * max(0.0, 1.0 - uBlow) * 0.8);
  } else {
    float rise = clamp(b.y, 0.0, 1.0), q = atan(b.z, b.x), cut = uGrow;
    float one = sepal(q, rise / max(cut, 0.01), 0.0), two = sepal(q, rise / max(cut * 0.86, 0.01), 0.5236);
    float veins = smoothstep(0.75, 1.0, vnoise(vec2(q * 14.0, rise * 5.0 - uNow * 0.6)));
    float edge = smoothstep(0.055, 0.0, abs(one)) + 0.5 * smoothstep(0.045, 0.0, abs(two));
    a = (edge * 0.5 + max(step(0.0, one), step(0.0, two)) * (0.02 + 0.13 * rim + 0.05 * veins)) * (1.0 - 0.35 * rise);
    a += smoothstep(0.07, 0.0, b.y) * step(0.0, b.y) * 0.35;
  }
  a *= uFade * near;
  if (a < 0.004) discard;
  gl_FragColor = vec4(uHue * a * (1.0 + rim), a * 0.1);
}`,
    }))
    this.mesh.name = 'practice-husk'
    this.mesh.visible = false
    this.mesh.renderOrder = 4
  }

  get busy(): boolean { return this.life > 0 }
  /** `cap` is the cosine of the shield's half angle; leave it out for a whole dome. */
  raise(x: number, y: number, z: number, radius: number, life: number, hue: Hue, gain: number, faceX = 0, faceY = 1, faceZ = 0, cap = -2): void {
    this.mesh.position.set(x, y, z)
    this.mesh.scale.setScalar(radius)
    this.u.uHue.value.set(hue[0], hue[1], hue[2]).multiplyScalar(gain)
    this.u.uFace.value.set(faceX, faceY, faceZ).normalize()
    this.u.uCap.value = cap
    this.life = life; this.age = 0
    this.step(0)
  }
  step(dt: number): void {
    if (this.life <= 0) return
    this.age += dt
    const { age, life, u } = this
    if (age >= life) { this.life = 0; this.mesh.visible = false; return }
    this.mesh.visible = true
    if (u.uCap.value > -1.5) {
      u.uBlow.value = Math.min(1.2, age / life * 1.6)
      u.uFade.value = (1 - age / life) ** 1.4
      return
    }
    const open = Math.min(1, age / 0.42), shut = Math.min(1, (life - age) / 0.5)
    u.uGrow.value = (1 - (1 - open) ** 3) * (0.35 + 0.65 * shut)
    u.uFade.value = Math.min(1, age / 0.1) * shut * (1 + 0.9 * Math.max(0, 1 - age / 0.5))
  }
  stop(): void { this.life = 0; this.mesh.visible = false }
  dispose(): void { this.mesh.removeFromParent(); (this.mesh.material as THREE.Material).dispose() }
}

/** Warm light caught in the air around the crown lamp. */
export class Halo {
  readonly mesh: THREE.Mesh
  private readonly u = { uHue: { value: new THREE.Vector3() }, uSize: { value: 0.3 } }
  constructor() {
    this.mesh = new THREE.Mesh(new THREE.PlaneGeometry(2, 2), new THREE.ShaderMaterial({
      ...BLEND, name: 'practice-halo', uniforms: this.u,
      vertexShader: /* glsl */ `
uniform float uSize; varying vec2 vAt;
void main() {
  vAt = position.xy;
  vec4 eye = modelViewMatrix * vec4(0.0, 0.0, 0.0, 1.0);
  eye.xyz *= 1.0 - 0.2 / max(1.0, length(eye.xyz));
  eye.xy += position.xy * uSize;
  gl_Position = projectionMatrix * eye;
}`,
      fragmentShader: /* glsl */ `
uniform vec3 uHue; varying vec2 vAt;
void main() {
  float g = max(0.0, 1.0 - length(vAt)), a = g * g * (0.35 + 0.65 * g);
  gl_FragColor = vec4(uHue * a, a * 0.08);
}`,
    }))
    this.mesh.name = 'practice-halo'
    this.mesh.renderOrder = 4
  }
  set(power: number, anger: number): void {
    this.u.uHue.value.set(1.25, 0.62 - 0.42 * anger, 0.18 - 0.13 * anger).multiplyScalar(power * (0.42 + 0.3 * anger))
    this.u.uSize.value = 0.3 + 0.1 * Math.min(2, power)
    this.mesh.visible = power > 0.03
  }
  dispose(): void { this.mesh.removeFromParent(); this.mesh.geometry.dispose(); (this.mesh.material as THREE.Material).dispose() }
}
