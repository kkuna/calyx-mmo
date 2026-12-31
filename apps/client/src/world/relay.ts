import * as THREE from 'three'
import { BEACONS, groundHeight, SPAWN } from '@calyx/shared'
import type { ArenaLayout } from '@calyx/shared'
import { lerp, makeRandom, noise, patch, Sculptor, weatheredMaterial } from './kit'
import type { Scope, Shared, Vec3 } from './kit'
import { hangVine, vineMaterial } from './masonry'

const IVORY = new THREE.Color(0xe9dfc8), BONE = new THREE.Color(0xcfc2a6), GRAPHITE = new THREE.Color(0x35393f), SLATE = new THREE.Color(0x4d5359)
const COPPER = new THREE.Color(0xc77a43)
const CYAN = new THREE.Color(0.1, 1.55, 1.85), CYAN_CORE = new THREE.Color(0.75, 2.6, 2.75)
const AMBER = new THREE.Color(1.6, 0.46, 0.035), AMBER_CORE = new THREE.Color(2.3, 1, 0.17)
const DEG = Math.PI / 180
const SEED_Y = 2.55

/** A curved sepal: the Calyx motif, a husk opening around its light. */
function sepal(s: Sculptor, yaw: number, scale: number, x: number, y: number, z: number, shell: THREE.Color, rib: THREE.Color): void {
  s.at(x, y, z, yaw)
  const rows = 9, cols = 4
  const at = (i: number, j: number, lift: number): Vec3 => {
    const t = i / rows, v = (j / cols) * 2 - 1
    const wide = 0.52 * Math.pow(Math.sin(Math.PI * Math.min(0.985, 0.2 + 0.79 * t)), 0.8)
    // Opens like a bloom: swells low, then the tip flares outward.
    const r = 0.5 + 0.62 * Math.sin(t * 1.9) + 0.42 * t ** 3 - Math.abs(v) ** 2 * 0.2 + lift
    return [v * wide * scale, (1.85 * t - 0.28 * t ** 3) * scale, r * scale]
  }
  for (let i = 0; i < rows; i++) {
    for (let j = 0; j < cols; j++) {
      const spine = j === 1 || j === 2
      s.color(shell, (spine ? 1.05 : 0.9) * lerp(0.82, 1.08, i / rows))
      s.quad(at(i, j, 0.06), at(i, j + 1, 0.06), at(i + 1, j + 1, 0.06), at(i + 1, j, 0.06))
      s.color(rib, 0.85)
      s.quad(at(i, j + 1, -0.03), at(i, j, -0.03), at(i + 1, j, -0.03), at(i + 1, j + 1, -0.03))
    }
    s.color(rib, 1.3)
    s.quad(at(i, 0, -0.03), at(i, 0, 0.06), at(i + 1, 0, 0.06), at(i + 1, 0, -0.03))
    s.quad(at(i, cols, 0.06), at(i, cols, -0.03), at(i + 1, cols, -0.03), at(i + 1, cols, 0.06))
  }
}

/** Faceted light seed: long hexagonal bipyramid. */
function seedGeometry(radius: number, height: number): THREE.BufferGeometry {
  const s = new Sculptor()
  s.color(new THREE.Color(1, 1, 1))
  const rows = [[0, -0.5], [0.62, -0.26], [1, 0.02], [0.7, 0.26], [0, 0.5]] as const
  s.lathe(rows.map(([r, y]) => [r * radius, y * height] as const), 6, 0.26)
  return s.build()
}

function glowMaterial(color: THREE.Color): THREE.MeshBasicMaterial { return new THREE.MeshBasicMaterial({ color: color.clone() }) }

/** Seed surface: bright facets and a slow internal shimmer instead of a flat blob. */
function coreMaterial(shared: Shared, color: THREE.Color): THREE.MeshBasicMaterial {
  const material = glowMaterial(color)
  patch(material, 'core', { uTime: shared.uTime }, [
    ['common', 'varying vec3 vLocal;\nvarying vec3 vFace;\nvarying vec3 vEye;'],
    ['project_vertex', 'vLocal = position;\nvFace = normalize(normalMatrix * normal);\nvEye = -mvPosition.xyz;'],
  ], [
    ['common', 'varying vec3 vLocal;\nvarying vec3 vFace;\nvarying vec3 vEye;\nuniform float uTime;'],
    ['color_fragment', /* glsl */ `
{
  float facing = clamp(dot(normalize(vFace), normalize(vEye)), 0.0, 1.0);
  float band = 0.5 + 0.5 * sin(vLocal.y * 7.0 - uTime * 2.4);
  diffuseColor.rgb *= mix(0.5, 1.12, facing * facing) * (0.82 + 0.26 * band);
}`],
  ])
  return material
}

/** Soft vertical light: additive, denser at its foot, thinning away upward and at its edges. */
function beamMaterial(shared: Shared, color: THREE.Color): THREE.MeshBasicMaterial {
  const material = glowMaterial(color)
  material.transparent = true
  material.depthWrite = false
  material.blending = THREE.AdditiveBlending
  material.side = THREE.DoubleSide
  material.fog = false
  patch(material, 'beam', { uTime: shared.uTime }, [
    ['common', 'varying vec3 vFace;\nvarying vec3 vEye;\nvarying float vRise;'],
    ['project_vertex', 'vRise = uv.y;\nvFace = normalize(normalMatrix * normal);\nvEye = -mvPosition.xyz;'],
  ], [
    ['common', 'varying vec3 vFace;\nvarying vec3 vEye;\nvarying float vRise;\nuniform float uTime;'],
    ['color_fragment', /* glsl */ `
{
  float core = pow(abs(dot(normalize(vFace), normalize(vEye))), 2.4);
  float lift = pow(1.0 - vRise, 1.7) * smoothstep(0.0, 0.05, vRise);
  diffuseColor.a *= core * lift * (0.86 + 0.14 * sin(vRise * 26.0 - uTime * 2.0));
}`],
  ])
  return material
}

const damp = (from: number, to: number, rate: number, dt: number): number => lerp(from, to, 1 - Math.exp(-rate * dt))

/** The great split halo and its opened calyx. Returns the per-frame animator. */
export function buildRelay(scope: Scope, shared: Shared, layout: ArenaLayout): (time: number, delta: number, awake: number) => void {
  const { relay } = layout, random = makeRandom(1212)
  const group = new THREE.Group()
  group.position.set(relay.x, relay.y, relay.z)
  group.rotation.y = relay.yaw
  group.name = 'relay'
  scope.root.add(group)
  const place = (geometry: THREE.BufferGeometry, material: THREE.Material, name: string, cast: boolean): THREE.Mesh => {
    const mesh = scope.mesh(geometry, material, name, cast)
    group.add(mesh)
    return mesh
  }

  const shell = new Sculptor(), metal = new Sculptor(), glow = new Sculptor(), slots = new Sculptor(), vines = new Sculptor()
  const cy = relay.centerY - relay.y
  glow.color(new THREE.Color(1, 1, 1)); slots.color(new THREE.Color(1, 1, 1))
  shell.edge = 1.22

  const half = (from: number, to: number, ivory: number, dx: number, dy: number): void => {
    for (const s of [shell, metal, glow, slots]) s.at(dx, cy + dy, 0)
    const a0 = from * DEG, a1 = to * DEG, segs = Math.round((to - from) / 6)
    shell.color(GRAPHITE)
    shell.arc(5.78, 7.05, -0.72, 0.72, a0, a1, 0.06, segs)
    glow.arc(6.11, 6.27, -0.775, 0.775, a0 + 0.02, a1 - 0.02, 0.01, segs)
    // Cut panels: long and short plates in an irregular but repeating rhythm, some torn away.
    const rhythm = [17, 9, 21, 12]
    for (const [r0, r1, depth, tone] of [[6.33, 7.5, 1, IVORY], [5.45, 6.05, 0.88, BONE]] as const) {
      for (let a = from + 0.6, k = 0; a < to - 2; k++) {
        const b = Math.min(to - 0.5, a + rhythm[(k + (r0 < 6 ? 2 : 0)) % 4]!), wide = b - a
        const keep = noise(a * 0.09 + r0 * 3, ivory * 10 + 4) < ivory
        const outer = keep ? r1 : r1 - 0.2, d = keep ? depth : depth - 0.13
        shell.color(keep ? tone : SLATE, 0.9 + random() * 0.18)
        shell.arc(r0, outer, -d, d, (a + 0.35) * DEG, (b - 0.35) * DEG, 0.09, Math.max(1, Math.round(wide / 5)))
        if (r0 > 6 && keep && wide > 10) {
          // Recessed service slot milled through the plate.
          const m = (a + b) / 2
          shell.color(GRAPHITE, 0.75)
          shell.arc(6.78, 7.06, -d - 0.018, d + 0.018, (m - wide * 0.24) * DEG, (m + wide * 0.24) * DEG, 0.015, 3)
          slots.arc(6.86, 6.98, -d - 0.03, d + 0.03, (m - wide * 0.2) * DEG, (m + wide * 0.2) * DEG, 0.01, 3)
          metal.color(COPPER, 1.05)
          metal.arc(7.2, 7.26, -d - 0.02, d + 0.02, (a + 1.4) * DEG, (b - 1.4) * DEG, 0.01, 4)
        }
        if (r0 > 6 && !keep) {
          // Exposed copper windings under the missing plate.
          metal.color(COPPER)
          for (let q = a + 1.4; q < b - 1; q += 1.9) metal.arc(6.42, outer + 0.05, -d - 0.05, d + 0.05, q * DEG, (q + 0.95) * DEG, 0.03, 1)
        }
        a = b
      }
    }
    // Copper clamps bind both rows at a steady beat.
    for (let a = from + 13; a < to - 5; a += 27) {
      metal.color(COPPER, 0.95)
      metal.arc(5.36, 7.64, -1.08, 1.08, a * DEG, (a + 2.5) * DEG, 0.07, 1)
      shell.color(GRAPHITE, 0.9)
      shell.arc(7.45, 7.86, -0.5, 0.5, (a - 0.7) * DEG, (a + 3.2) * DEG, 0.07, 1)
    }
    // Torn ends: stepped graphite, a copper collar, and light leaking from the cut.
    for (const [end, dir] of [[from, 1], [to, -1]] as const) {
      metal.color(COPPER, 1.1)
      const c0 = Math.min(end, end + dir * 1.8), c1 = Math.max(end, end + dir * 1.8)
      metal.arc(5.55, 7.25, -0.92, 0.92, c0 * DEG, c1 * DEG, 0.05, 1)
      const g0 = Math.min(end, end - dir * 0.9), g1 = Math.max(end, end - dir * 0.9)
      glow.arc(5.98, 6.75, -0.5, 0.5, g0 * DEG, g1 * DEG, 0.04, 1)
    }
  }
  half(79, 268, 0.8, -0.06, 0)
  half(-88, 60, 0.42, 0.1, -0.06)

  // Buttress shoes gripping the ring where it meets the stone.
  for (const side of [-1, 1]) {
    for (const s of [shell, metal, glow, slots]) s.at(side * 5.6, 0, 0)
    shell.color(GRAPHITE, 1.05); shell.box(1.2, 0.55, 1.5, 0.12, 0, 0.2, 0)
    shell.color(IVORY, 0.96); shell.box(0.95, 0.52, 1.28, 0.16, -side * 0.08, 1.2, 0)
    shell.color(BONE); shell.box(0.62, 0.3, 1.05, 0.12, -side * 0.02, 1.95, 0)
    metal.color(COPPER); metal.box(1.02, 0.07, 1.34, 0.03, -side * 0.06, 0.73, 0)
    glow.box(0.5, 0.045, 1.32, 0.01, -side * 0.08, 1.38, 0)
    slots.box(0.32, 0.05, 1.07, 0.01, -side * 0.02, 1.95, 0)
  }

  // Dais: concentric paving with an inlaid circuit of light.
  const flat = (s: Sculptor, y: number): void => { s.matrix.makeRotationX(-Math.PI / 2).setPosition(0, y, 0) }
  for (const s of [shell, metal, glow, slots]) flat(s, 0)
  for (let i = 0; i < 16; i++) {
    const a = (i / 16) * Math.PI * 2, b = ((i + 1) / 16) * Math.PI * 2
    shell.color(i % 4 === 0 ? SLATE : BONE, 0.88 + random() * 0.18)
    shell.arc(3.2, 4.1, -0.6, 0.2 + random() * 0.02, a + 0.008, b - 0.008, 0.05, 2)
    shell.color(i % 2 ? IVORY : BONE, 0.88 + random() * 0.16)
    shell.arc(1.95, 3.2, -0.6, 0.53, a + 0.106, b + 0.09, 0.05, 2)
  }
  shell.color(GRAPHITE); shell.arc(0.02, 1.8, -0.6, 0.53, 0, Math.PI * 2, 0.04, 20)
  glow.arc(1.79, 1.96, -0.5, 0.505, 0, Math.PI * 2, 0.01, 32)
  // Spokes of the circuit wake with the first beacon.
  for (let i = 0; i < 8; i++) { const a = ((i + 0.5) / 8) * Math.PI * 2 + 0.1; slots.arc(2.15, 3.02, 0.3, 0.545, a - 0.012, a + 0.012, 0.004, 1) }
  metal.color(COPPER); metal.arc(1.28, 1.5, 0, 0.62, 0, Math.PI * 2, 0.05, 20)

  // The calyx itself.
  for (let i = 0; i < 5; i++) {
    const a = (i / 5) * Math.PI * 2 + Math.PI / 5
    sepal(shell, a, i % 2 ? 0.92 : 1.02, 0, 0.5, 0, IVORY, SLATE)
    metal.at(0, 0, 0, a + Math.PI / 5); metal.color(COPPER)
    metal.box(0.06, 0.62, 0.05, 0.02, 0, 1.0, 0.86)
  }

  // Heavy conduits draped from the shoes into the turf.
  metal.matrix.identity(); metal.color(GRAPHITE, 1.3)
  const c = Math.cos(relay.yaw), n = Math.sin(relay.yaw)
  for (const [side, front, spread] of [[-1, 1, 1.9], [-1, 1, 3], [1, 1, 2.4], [1, -1, 2.1]] as const) {
    const points: Vec3[] = []
    for (let i = 0; i <= 9; i++) {
      const t = i / 9, x = side * (5.7 + spread * t * 0.7) + Math.sin(t * 5 + spread) * 0.22 * t, z = front * (1.2 + spread * t)
      const ground = groundHeight(relay.x + c * x + n * z, relay.z - n * x + c * z) - relay.y
      points.push([x, Math.max(lerp(1.1, ground - 0.05, Math.min(1, t * 1.9)), ground + (t > 0.9 ? -0.2 : 0.02)), z])
    }
    metal.tube(points, 0.085, 6)
  }
  // Life reclaiming the left half.
  for (let i = 0; i < 46; i++) {
    const a = lerp(100, 205, random()) * DEG, inner = Math.sin(a) > 0 && random() < 0.6, r = inner ? 5.43 : 7.5
    if (!inner && Math.sin(a) > -0.1 && random() < 0.6) continue
    const front = random() < 0.7 ? 1 : -1
    hangVine(vines, Math.cos(a) * r - 0.06, cy + Math.sin(a) * r, front * (0.25 + random() * 0.72), 0.5 + random() * 2, random)
  }

  const shellMaterial = weatheredMaterial(shared, { key: 'relay-shell', roughness: 0.6, moss: 0.5, grime: 0.5 })
  const metalMaterial = weatheredMaterial(shared, { key: 'relay-metal', roughness: 0.42, metalness: 0.55, moss: 0.08, grime: 0.55, patina: 0.6 })
  place(shell.build(), shellMaterial, 'relay-shell', true)
  place(metal.build(), metalMaterial, 'relay-metal', true)
  place(vines.build(true), vineMaterial(shared), 'relay-creepers', false)
  const glowMat = scope.own(glowMaterial(CYAN))
  // Light climbs the halo with every beacon; the last one sends a crest over the crown.
  const uFill = { value: 0 }, uCrest = { value: 9 }
  const circuit = (key: string, dormant: string, awake: string): THREE.MeshBasicMaterial => {
    const material = new THREE.MeshBasicMaterial()
    patch(material, `circuit-${key}`, { uFill, uCrest, uTime: shared.uTime }, [
      ['common', 'varying float vClimb;'],
      ['project_vertex', `vClimb = clamp((position.y + 0.4) / ${(cy + relay.outerRadius + 0.4).toFixed(2)}, 0.0, 1.0);`],
    ], [
      ['common', 'varying float vClimb;\nuniform float uFill;\nuniform float uCrest;\nuniform float uTime;'],
      ['color_fragment', /* glsl */ `
{
  float filled = smoothstep(-0.03, 0.03, uFill * 1.08 - 0.04 - vClimb);
  float current = 0.86 + 0.14 * sin(vClimb * 34.0 - uTime * 2.6);
  float crest = exp(-pow((vClimb - uCrest) * 9.0, 2.0));
  diffuseColor.rgb = mix(${dormant}, ${awake}, filled) * current + vec3(1.5, 2.6, 2.5) * crest;
}`],
    ])
    return scope.own(material)
  }
  place(glow.build(), circuit('inlay', 'vec3(0.05, 0.84, 1.0)', 'vec3(0.18, 1.75, 2.0)'), 'relay-inlay', false)
  place(slots.build(), circuit('slots', 'vec3(0.012, 0.03, 0.036)', 'vec3(1.9, 0.6, 0.05)'), 'relay-slots', false)

  const coreMat = scope.own(coreMaterial(shared, CYAN_CORE))
  const core = place(seedGeometry(0.44, 2.5), coreMat, 'relay-seed', false)
  core.position.y = SEED_Y

  // Slender inner armature, still turning after centuries.
  const orbit = new THREE.Group()
  orbit.position.set(0, cy, 0)
  group.add(orbit)
  const arms = new Sculptor(), ticks = new Sculptor()
  ticks.color(new THREE.Color(1, 1, 1))
  for (let i = 0; i < 3; i++) {
    const a = i * 120
    arms.color(COPPER); arms.arc(4.62, 4.74, -0.1, 0.1, a * DEG, (a + 84) * DEG, 0.03, 16)
    arms.color(GRAPHITE, 1.2); arms.arc(4.5, 4.86, -0.15, 0.15, (a + 38) * DEG, (a + 46) * DEG, 0.04, 2)
    for (const q of [6, 14, 22, 62, 70, 78]) ticks.arc(4.66, 4.7, -0.115, 0.115, (a + q) * DEG, (a + q + 3) * DEG, 0.005, 1)
  }
  orbit.add(scope.mesh(arms.build(), metalMaterial, 'relay-armature', true), scope.mesh(ticks.build(), glowMat, 'relay-armature-lights', false, false))

  // Fragments of the missing crown still hang in the gap.
  const chips = new Sculptor()
  chips.edge = 1.22; chips.color(IVORY); chips.box(0.3, 0.22, 0.34, 0.08)
  const shards = scope.instanced(chips.build(), shellMaterial, 7, 'relay-shards', true)
  group.add(shards)
  const drift = Array.from({ length: 7 }, (_, i) => {
    const a = lerp(61.5, 77.5, (i + 0.5) / 7) * DEG, r = 5.75 + ((i * 5) % 7) / 7 * 1.7
    return { x: Math.cos(a) * r, y: cy + Math.sin(a) * r, z: (random() - 0.5) * 1.3, s: 0.45 + random() * 0.75, p: random() * 6 }
  })
  shards.frustumCulled = false

  const beamMat = scope.own(beamMaterial(shared, CYAN))
  // A thread of light, not a searchlight: the sky inside the ring stays open.
  const beamShape = new THREE.CylinderGeometry(0.5, 0.16, 36, 16, 1, true)
  beamShape.translate(0, 18, 0)
  const beam = place(beamShape, beamMat, 'relay-beam', false)
  beam.position.y = SEED_Y
  beam.renderOrder = 3
  beam.visible = false

  // Awakened Relay: one shockwave over the terraces, then embers lifting through the ring.
  const waveMat = scope.own(new THREE.MeshBasicMaterial({ color: new THREE.Color(0.5, 1.7, 1.8), transparent: true, opacity: 0, depthWrite: false, blending: THREE.AdditiveBlending, side: THREE.DoubleSide }))
  const waveShape = new THREE.RingGeometry(0.93, 1, 72)
  waveShape.rotateX(-Math.PI / 2)
  const wave = place(waveShape, waveMat, 'relay-wave', false)
  wave.position.y = 0.75
  wave.renderOrder = 3
  wave.visible = false
  const embers = buildEmbers(scope, shared)
  group.add(embers.points)

  const matrix = new THREE.Matrix4(), at = new THREE.Vector3(), spin = new THREE.Quaternion(), size = new THREE.Vector3(), euler = new THREE.Euler()
  let level = 0, angle = 0.4, lit = 0, since = 99, before = 0
  return (time, delta, awake) => {
    level = damp(level, awake / BEACONS.length, 1.6, delta)
    const complete = awake >= BEACONS.length
    if (complete && before < BEACONS.length) since = 0
    if (!complete) since = 99
    before = awake
    since += delta
    lit = damp(lit, complete ? 1 : 0, complete ? 1.1 : 3.5, delta)
    const surge = Math.exp(-since * 1.1)
    angle += delta * (0.05 + level * 0.3 + surge * 1.6)
    uFill.value = level
    uCrest.value = since * 0.62 - 0.1
    orbit.rotation.z = angle
    const breath = 0.5 + 0.5 * Math.sin(time * 1.15)
    glowMat.color.copy(CYAN).multiplyScalar(0.62 + 0.14 * breath + 0.5 * level + surge)
    coreMat.color.copy(CYAN_CORE).multiplyScalar(0.8 + 0.14 * breath + 0.3 * level + surge * 1.2)
    core.rotation.y = time * 0.35
    core.position.y = SEED_Y + 0.35 * lit + Math.sin(time * 0.8) * 0.07
    core.scale.setScalar(1 + 0.03 * breath + 0.1 * level + 0.35 * surge)
    beam.visible = embers.points.visible = lit > 0.01
    beamMat.opacity = lit * 0.34 + surge * 0.4
    embers.uniforms.uLit.value = lit
    const spread = Math.min(1, since / 1.9)
    wave.visible = spread < 1
    wave.scale.setScalar(1.6 + 17 * (1 - (1 - spread) ** 2.4))
    waveMat.opacity = (1 - spread) ** 1.4 * 0.85
    for (let i = 0; i < drift.length; i++) {
      const d = drift[i]!, wobble = Math.sin(time * 0.6 + d.p)
      euler.set(d.p + time * 0.11, d.p * 2 + time * 0.16, wobble * 0.3)
      shards.setMatrixAt(i, matrix.compose(at.set(d.x, d.y + wobble * 0.11, d.z), spin.setFromEuler(euler), size.setScalar(d.s)))
    }
    shards.instanceMatrix.needsUpdate = true
  }
}

/** Cyan and amber sparks spiralling up out of the dais and through the halo. */
function buildEmbers(scope: Scope, shared: Shared): { points: THREE.Points; uniforms: { uLit: { value: number } } } {
  const random = makeRandom(616), count = 170, seeds = new Float32Array(count * 3)
  for (let i = 0; i < seeds.length; i++) seeds[i] = random()
  const geometry = scope.own(new THREE.BufferGeometry())
  geometry.setAttribute('position', new THREE.BufferAttribute(seeds, 3))
  const material = scope.own(new THREE.PointsMaterial({ size: 0.13, transparent: true, depthWrite: false, blending: THREE.AdditiveBlending, fog: false }))
  const uniforms = { uLit: { value: 0 } }
  patch(material, 'embers', { ...uniforms, uTime: shared.uTime }, [
    ['common', 'uniform float uTime;\nuniform float uLit;\nvarying vec4 vEmber;'],
    ['begin_vertex', /* glsl */ `
{
  float life = fract(position.x + uTime * (0.045 + 0.05 * position.z));
  float around = position.y * 6.2832 + life * (2.2 + position.z * 2.0) + uTime * 0.12;
  float reach = mix(3.7, 1.1, smoothstep(0.0, 0.45, life)) + 3.1 * smoothstep(0.35, 1.0, life) * position.z;
  transformed = vec3(cos(around) * reach, 0.6 + life * 15.5, sin(around) * reach * 0.55);
  vEmber.rgb = position.z > 0.62 ? vec3(2.0, 0.75, 0.1) : vec3(0.4, 1.7, 1.9);
  vEmber.a = uLit * smoothstep(0.0, 0.08, life) * (1.0 - smoothstep(0.6, 1.0, life)) * (0.55 + 0.45 * sin(uTime * 4.0 + position.y * 40.0));
}`],
  ], [
    ['common', 'varying vec4 vEmber;'],
    ['color_fragment', 'diffuseColor = vec4(vEmber.rgb, vEmber.a * smoothstep(0.5, 0.08, length(gl_PointCoord - 0.5)));'],
  ])
  const points = new THREE.Points(geometry, material)
  points.name = 'relay-embers'
  points.frustumCulled = false
  points.visible = false
  points.renderOrder = 4
  return { points, uniforms }
}

/** Three hand-high kin of the Relay. Cyan until touched, then warm amber. */
export function buildBeacons(scope: Scope, shared: Shared): (time: number, delta: number, mask: number) => void {
  const shell = new Sculptor(), metal = new Sculptor()
  shell.edge = metal.edge = 1.25
  const EYE = 1.52
  const placed = BEACONS.map((b, i) => {
    // The second faces the trail junction; the others look back toward arriving players.
    const yaw = i === 1 ? Math.atan2(-1.6 - b.x, 5 - b.z) : Math.atan2(SPAWN.x + 0.8 - b.x, SPAWN.z + 3 - b.z)
    return { x: b.x, y: groundHeight(b.x, b.z), z: b.z, yaw }
  })
  for (const b of placed) {
    const flat = new THREE.Matrix4().makeRotationY(b.yaw).setPosition(b.x, b.y, b.z).multiply(new THREE.Matrix4().makeRotationX(-Math.PI / 2))
    shell.matrix.copy(flat)
    for (let i = 0; i < 6; i++) {
      const a = (i / 6) * Math.PI * 2, e = ((i + 1) / 6) * Math.PI * 2
      shell.color(i % 2 ? IVORY : BONE, 0.95)
      shell.arc(0.56, 0.85, -0.4, 0.13, a + 0.02, e - 0.02, 0.03, 3)
    }
    shell.color(GRAPHITE); shell.arc(0.01, 0.48, -0.4, 0.135, 0, Math.PI * 2, 0.03, 12)
    shell.at(b.x, b.y, b.z, b.yaw)
    metal.at(b.x, b.y, b.z, b.yaw)
    shell.color(GRAPHITE, 1.15)
    shell.lathe([[0.2, 0.12], [0.19, 0.2], [0.085, 0.42], [0.07, 0.8], [0.12, 0.93], [0.02, 0.96]], 6)
    metal.color(COPPER, 1.1)
    metal.lathe([[0.075, 0.5], [0.105, 0.52], [0.105, 0.58], [0.072, 0.6]], 6)
    metal.lathe([[0.2, 0.135], [0.235, 0.14], [0.235, 0.19], [0.17, 0.2]], 12)
    for (let i = 0; i < 4; i++) sepal(shell, b.yaw + (i / 4) * Math.PI * 2 + Math.PI / 4, 0.215, b.x, b.y + 0.88, b.z, IVORY, SLATE)
    // Split halo, scaled kin of the great ring.
    shell.at(b.x, b.y + EYE, b.z, b.yaw); metal.at(b.x, b.y + EYE, b.z, b.yaw)
    for (const [from, to, tone] of [[82, 262, IVORY], [-82, 58, SLATE]] as const) {
      const step = (to - from) / 3
      for (let k = 0; k < 3; k++) {
        shell.color(tone, 1)
        shell.arc(0.53, 0.63, -0.075, 0.075, (from + step * k + 1) * DEG, (from + step * (k + 1) - 1) * DEG, 0.02, 5)
      }
      metal.color(COPPER, 1.1)
      for (const a of [from, to - 5]) metal.arc(0.44, 0.65, -0.092, 0.092, a * DEG, (a + 5) * DEG, 0.015, 1)
    }
  }
  scope.mesh(shell.build(), weatheredMaterial(shared, { key: 'beacon-shell', roughness: 0.55, moss: 0.12, grime: 0.3 }), 'beacon-shells', true)
  scope.mesh(metal.build(), weatheredMaterial(shared, { key: 'beacon-metal', roughness: 0.4, metalness: 0.55, moss: 0, grime: 0.35, patina: 0.35 }), 'beacon-metal', true)

  const inlay = new Sculptor()
  inlay.color(new THREE.Color(1, 1, 1))
  inlay.arc(0.475, 0.518, -0.055, 0.055, 84 * DEG, 260 * DEG, 0.008, 18, 0, EYE)
  inlay.arc(0.475, 0.518, -0.055, 0.055, -80 * DEG, 56 * DEG, 0.008, 14, 0, EYE)
  inlay.matrix.makeRotationX(-Math.PI / 2)
  inlay.arc(0.485, 0.555, -0.1, 0.122, 0, Math.PI * 2, 0.008, 24)
  const inlayShape = scope.own(inlay.build()), seedShape = scope.own(seedGeometry(0.15, 0.62))
  const ringShape = scope.own(new THREE.RingGeometry(0.9, 1, 48)), beamShape = scope.own(new THREE.CylinderGeometry(0.15, 0.09, 4.6, 12, 1, true))
  ringShape.rotateX(-Math.PI / 2)
  beamShape.translate(0, 2.3, 0)

  const units = placed.map((b) => {
    const group = new THREE.Group()
    group.position.set(b.x, b.y, b.z)
    group.rotation.y = b.yaw
    scope.root.add(group)
    const line = scope.own(glowMaterial(CYAN)), core = scope.own(coreMaterial(shared, CYAN_CORE)), light = scope.own(beamMaterial(shared, CYAN))
    const wave = scope.own(new THREE.MeshBasicMaterial({ color: CYAN.clone(), transparent: true, depthWrite: false, blending: THREE.AdditiveBlending, side: THREE.DoubleSide }))
    const seed = new THREE.Mesh(seedShape, core), ring = new THREE.Mesh(ringShape, wave), beam = new THREE.Mesh(beamShape, light)
    seed.position.y = EYE; ring.position.y = 0.2; beam.position.y = EYE
    ring.renderOrder = beam.renderOrder = 3
    group.add(new THREE.Mesh(inlayShape, line), seed, ring, beam)
    return { line, core, light, wave, seed, ring, warm: 0, burst: 9 }
  })
  let previous = 0
  return (time, delta, mask) => {
    for (let i = 0; i < units.length; i++) {
      const u = units[i]!, on = (mask >> i) & 1
      if (on && !((previous >> i) & 1)) u.burst = 0
      u.burst += delta
      u.warm = damp(u.warm, on, 5, delta)
      const pulse = 0.5 + 0.5 * Math.sin(time * 2.2 + i * 1.9), flash = Math.exp(-u.burst * 3.2)
      u.line.color.lerpColors(CYAN, AMBER, u.warm).multiplyScalar(0.9 + 0.35 * pulse + flash * 1.8)
      u.core.color.lerpColors(CYAN_CORE, AMBER_CORE, u.warm).multiplyScalar(0.9 + 0.25 * pulse + flash * 1.6)
      u.light.color.lerpColors(CYAN, AMBER, u.warm)
      u.light.opacity = lerp(0.24 + 0.08 * pulse, 0.13, u.warm) + flash * 0.6
      u.seed.position.y = EYE + Math.sin(time * 1.6 + i) * 0.03
      u.seed.rotation.y = time * (0.9 + flash * 9)
      u.seed.scale.setScalar(1 + 0.06 * pulse + flash * 0.55)
      // Idle: a slow sonar ripple inviting approach. Touched: one wide amber shockwave.
      const cycle = (time * 0.42 + i * 0.37) % 1, blast = Math.min(1, u.burst / 0.9)
      if (blast < 1) {
        u.ring.scale.setScalar(0.6 + 5.2 * (1 - (1 - blast) ** 3))
        u.wave.opacity = (1 - blast) * 0.9
      } else {
        u.ring.scale.setScalar(0.75 + cycle * 0.75)
        u.wave.opacity = Math.sin(cycle * Math.PI) * 0.34 * (1 - u.warm)
      }
      u.wave.color.copy(u.light.color)
    }
    previous = mask
  }
}
