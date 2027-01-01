import * as THREE from 'three'
import type { ArenaBanner, ArenaLayout } from '@calyx/shared'
import { BEACONS, groundHeight, SPAWN } from '@calyx/shared'
import { buildAged, hew, salvageMaterial } from './aging'
import { lerp, makeRandom, patch, Sculptor, WIND_GLSL } from './kit'
import type { Scope, Shared, Vec3 } from './kit'
import { cord, HEMP, HEMP_INDIGO, HEMP_MADDER, lash, sling, slung, timber, WOOD } from './salvage'

/** Wayfinding cloth of the people who keep the trail: no two cut, dyed or worn alike. */

const DYES = [[0xb04a30, 0x9c422e, 0xb85c36], [0x3f757b, 0x4a7f76, 0x3a6776]].map((lot) => lot.map((c) => new THREE.Color(c)))
const SCRAPS = [0xb04a30, 0x3f757b, 0xc29c56, 0xc4b694, 0x8a6e52].map((c) => new THREE.Color(c))
const BRASS = new THREE.Color(0xa67b48), CAIRN = new THREE.Color(0xae9c7c)

interface Cloth { p: number[]; n: number[]; c: number[]; f: number[]; q: number[]; i: number[] }

/**
 * One woven piece. `place(t, v)` gives its resting shape: t runs away from the fixing, v across.
 * Kind 0 flies from a pole, kind 1 hangs from a yard, kind 2 is a knotted strip.
 */
function weave(cloth: Cloth, kind: 0 | 1 | 2, long: number, tall: number, color: THREE.Color, gain: number, seed: number, wear: number,
  place: (t: number, v: number) => { at: Vec3; reach: number; normal?: Vec3 }): void {
  const start = cloth.p.length / 3
  for (let i = 0; i <= long; i++) {
    for (let j = 0; j <= tall; j++) {
      const t = i / long, v = j / tall, { at, reach, normal = [0, 0, 1] } = place(t, v)
      cloth.p.push(...at); cloth.n.push(...normal); cloth.f.push(reach, t, v); cloth.q.push(seed * 7.31, seed, kind, wear)
      cloth.c.push(color.r * gain, color.g * gain, color.b * gain)
    }
  }
  for (let i = 0; i < long; i++) {
    for (let j = 0; j < tall; j++) { const a = start + i * (tall + 1) + j, c = a + tall + 1; cloth.i.push(a, a + 1, c, a + 1, c + 1, c) }
  }
}

function strip(cloth: Cloth, at: Vec3, yaw: number, length: number, wide: number, random: () => number): void {
  const c = Math.cos(yaw), n = Math.sin(yaw)
  weave(cloth, 2, 5, 1, SCRAPS[Math.floor(random() * SCRAPS.length)]!, 0.7 + random() * 0.5, random(), 0.5 + random() * 0.5, (t, v) => ({
    at: [at[0] + c * (v - 0.5) * wide * (1 - t * 0.25), at[1] - t * length, at[2] - n * (v - 0.5) * wide * (1 - t * 0.25)], reach: length, normal: [n, 0, c],
  }))
}

/** Split ring and seed cut from a dead machine's collar: the trail sign, readable in silhouette. */
function finial(s: Sculptor, b: ArenaBanner, random: () => number): void {
  s.at(b.x, b.y + b.height + 0.17, b.z, b.yaw + 0.3, 0, (random() - 0.5) * 0.24)
  s.flex = random(); s.color(BRASS, 1.1)
  s.arc(0.125, 0.172, -0.018, 0.018, -1.3, 1.02, 0.007, 7)
  s.color(BRASS, 0.8); s.arc(0.125, 0.172, -0.018, 0.018, 1.45, 4.6, 0.007, 9)
  s.color(SCRAPS[3]!, 0.9); hew(s, 0.028, 0.075, 0.018, 0.02, random)
}

export function buildPennants(scope: Scope, shared: Shared, layout: ArenaLayout): void {
  const random = makeRandom(2718), poles = new Sculptor(), cloth: Cloth = { p: [], n: [], c: [], f: [], q: [], i: [] }
  layout.banners.forEach((b, index) => {
    const dye = DYES[b.hue]![index % 3]!, hung = index % 2 === 1, seed = (index * 0.381 + 0.17) % 1, head = b.y + b.height
    // Three lengths of whatever wood was to hand, scarfed and bound where they meet.
    const splice = b.height * (0.4 + random() * 0.12)
    poles.matrix.identity()
    timber(poles, [b.x, b.y - 0.4, b.z], [b.x + 0.012, b.y + splice + 0.24, b.z], 0.074, 0.06, random, 0.006)
    timber(poles, [b.x + 0.03, b.y + splice - 0.2, b.z + 0.018], [b.x, head, b.z], 0.056, 0.04, random, 0.012)
    lash(poles, [b.x + 0.015, b.y + splice - 0.1, b.z], [0, 1, 0], 0.074, 4, random, b.hue ? HEMP_INDIGO : HEMP_MADDER, 0.013, false)
    lash(poles, [b.x + 0.015, b.y + splice + 0.14, b.z], [0, 1, 0], 0.07, 5, random, HEMP, 0.013)
    finial(poles, b, random)
    for (let i = 0; i < 7; i++) {
      const a = (i / 7) * 6.28 + random() * 0.5, r = 0.15 + random() * 0.07, size = 0.075 + random() * 0.055, x = b.x + Math.cos(a) * r, z = b.z + Math.sin(a) * r
      poles.at(x, groundHeight(x, z) + size * 0.35, z, random() * 6, (random() - 0.5) * 0.4, (random() - 0.5) * 0.4)
      poles.color(CAIRN, 0.8 + random() * 0.4); hew(poles, size * 1.25, size * 0.75, size, 0.035, random, { chips: 1 })
    }
    poles.matrix.identity()
    if (hung) {
      // A bough lashed across the pole; the cloth hangs crooked because the bough does.
      const yaw = b.yaw - 0.25, c = Math.cos(yaw), n = Math.sin(yaw), y = head - 0.24, tilt = (random() - 0.5) * 0.12, half = 0.56, drop = 1.28
      const on = (u: number): Vec3 => [b.x + c * u + n * 0.07, y + u * tilt + 0.05 * (1 - (u / half) ** 2), b.z - n * u + c * 0.07]
      poles.color(WOOD, 0.95); poles.flex = random()
      cord(poles, [-half - 0.1, -0.35, -0.1, 0.15, 0.4, half + 0.16].map(on), (t) => lerp(0.036, 0.024, t), 7, random)
      lash(poles, [b.x, y + 0.03, b.z], [0, 1, 0], 0.062, 5, random, HEMP, 0.012)
      for (const u of [-0.4, -0.14, 0.16, 0.42]) lash(poles, on(u), [c, 0, -n], 0.032, 3, random, HEMP, 0.008, false)
      weave(cloth, 1, 14, 8, dye, 1, seed, 0.75, (t, v) => {
        const u = (v - 0.5) * 2 * half * 0.86 * (1 - 0.1 * t), edge = on(u), sag = 0.035 * Math.abs(Math.sin(v * Math.PI * 3)) * (1 - t)
        // Cut to a soft point, with one corner long gone.
        const length = drop * (1 - 0.2 * Math.abs(v - 0.5) * 2 - (v > 0.7 ? (v - 0.7) * 0.5 : 0))
        const clear = 0.03 + 0.1 * Math.min(1, t * 3)
        return { at: [edge[0] + n * clear, edge[1] - 0.035 - sag - t * length, edge[2] + c * clear], reach: length, normal: [n, 0, c] }
      })
    } else {
      const length = index === 0 ? 1.9 : 2.25, drop = index === 2 ? 0.62 : 0.84, top = head - 0.16
      for (const v of [0.02, 0.5, 0.98]) lash(poles, [b.x, top - drop * v, b.z], [0, 1, 0], 0.048, 3, random, HEMP, 0.009, v < 0.1)
      weave(cloth, 0, 16, 8, dye, 1, seed, index === 0 ? 0.55 : 0.85, (t, v) => {
        const notch = t > 0.62 ? (t - 0.62) / 0.38 : 0, centre = Math.abs(v - 0.5) * 2
        // The lower tail is always the first to go.
        const torn = v > 0.55 ? 0.24 * (index % 3 ? 1 : 0.6) * t : 0
        return { at: [b.x, top - drop * lerp(v, 0.5 + (v - 0.5) * 0.66, t), b.z], reach: (t - notch * 0.3 * (1 - centre) * t - torn) * length }
      })
    }
    for (let i = 0; i < 3; i++) strip(cloth, [b.x + 0.02, head - (hung ? 0.06 : 1.02 + i * 0.05), b.z + 0.05], random() * 3, 0.34 + random() * 0.4, 0.045 + random() * 0.03, random)
  })

  // Each beacon wears a few strips knotted to its halo.
  BEACONS.forEach((b, i) => {
    const yaw = i === 1 ? Math.atan2(-1.6 - b.x, 5 - b.z) : Math.atan2(SPAWN.x + 0.8 - b.x, SPAWN.z + 3 - b.z), y = groundHeight(b.x, b.z) + 1.52
    for (const deg of [200, 212, -24]) {
      const a = deg * Math.PI / 180, x = Math.cos(a) * 0.6
      strip(cloth, [b.x + Math.cos(yaw) * x + Math.sin(yaw) * 0.1, y + Math.sin(a) * 0.6, b.z - Math.sin(yaw) * x + Math.cos(yaw) * 0.1], yaw + random() * 0.4, 0.26 + random() * 0.26, 0.05 + random() * 0.025, random)
    }
  })

  // Lines strung to keep count of repairs. Every strip is somebody's; all of it hangs out of reach.
  const line = (a: Vec3, b: Vec3, sag: number, count: number, from = 0.06, to = 0.94): void => {
    poles.matrix.identity(); poles.flex = random(); poles.color(HEMP, 0.8)
    sling(poles, a, b, sag, 0.017, 18)
    const yaw = Math.atan2(-(b[2] - a[2]), b[0] - a[0])
    for (let i = 0; i < count; i++) {
      if (random() < 0.14) continue
      strip(cloth, slung(a, b, sag, lerp(from, to, (i + random() * 0.55) / count)), yaw + (random() - 0.5) * 0.5, 0.22 + random() * 0.36, 0.09 + random() * 0.1, random)
    }
  }
  const { relay } = layout, c = Math.cos(relay.yaw), n = Math.sin(relay.yaw)
  const ring = (deg: number, r: number, z: number): Vec3 => { const a = deg * Math.PI / 180, x = Math.cos(a) * r; return [relay.x + c * x + n * z, relay.centerY + Math.sin(a) * r, relay.z - n * x + c * z] }
  const guard = layout.banners.reduce((a, b) => b.x - b.z > a.x - a.z ? b : a)
  line(ring(27, 7.62, 0.9), [guard.x, guard.y + guard.height - 0.06, guard.z], 0.9, 15)
  // All that remains of a footbridge over the aqueduct's missing bay.
  const broken = layout.arches.find((arch) => arch.to > 0.3 && arch.to < 1), far = layout.arches.filter((arch) => arch.to === 1 && arch.halfWidth > 1).at(-1)
  if (broken && far) {
    const ends = (arch: typeof broken, u: number, v: number): Vec3 => [arch.x + Math.cos(arch.yaw) * u + Math.sin(arch.yaw) * v, arch.deckY - 0.05, arch.z - Math.sin(arch.yaw) * u + Math.cos(arch.yaw) * v]
    const a = ends(broken, (broken.to * 2 - 1) * broken.radius - 0.1, 0.55), b = ends(far, -far.radius - 1.5, 0.55), a2 = ends(broken, (broken.to * 2 - 1) * broken.radius - 0.1, -0.5), b2 = ends(far, -far.radius - 1.5, -0.45)
    line(a, b, 1.5, 9, 0.3)
    poles.color(HEMP, 0.7); poles.flex = random()
    sling(poles, a2, b2, 2.0, 0.022, 20)
    for (const t of [0.07, 0.11, 0.16, 0.2, 0.9, 0.95]) {
      const p = slung(a, b, 1.5, t), q = slung(a2, b2, 2.0, t)
      timber(poles, [p[0], p[1] - 0.03, p[2]], t === 0.2 ? [p[0] + 0.1, p[1] - 1.0, p[2] + 0.1] : [q[0], q[1] - 0.03, q[2]], 0.05, 0.045, random, 0.01)
    }
  }
  scope.mesh(buildAged(poles, (x, y, z) => y - groundHeight(x, z)), salvageMaterial(shared), 'pennant-poles', true)

  const geometry = new THREE.BufferGeometry()
  geometry.setAttribute('position', new THREE.Float32BufferAttribute(cloth.p, 3))
  geometry.setAttribute('normal', new THREE.Float32BufferAttribute(cloth.n, 3))
  geometry.setAttribute('color', new THREE.Float32BufferAttribute(cloth.c, 3))
  geometry.setAttribute('cloth', new THREE.Float32BufferAttribute(cloth.f, 3))
  geometry.setAttribute('lot', new THREE.Float32BufferAttribute(cloth.q, 4))
  geometry.setIndex(cloth.i)
  const mesh = scope.mesh(geometry, clothMaterial(shared), 'pennants')
  mesh.frustumCulled = false
}

/** Hand-loomed, resist-dyed and sun-rotted. Pattern, patches, holes and fraying live in the shader. */
function clothMaterial(shared: Shared): THREE.MeshLambertMaterial {
  const material = new THREE.MeshLambertMaterial({ vertexColors: true, side: THREE.DoubleSide })
  patch(material, 'pennant', { uTime: shared.uTime, uNoise: shared.uNoise, uSun: shared.uSun }, [
    ['common', `${WIND_GLSL}\nattribute vec3 cloth;\nattribute vec4 lot;\nvarying vec2 vCloth;\nvarying vec3 vLot;`],
    // Travelling wave along the fly; the normal follows its slope analytically.
    ['beginnormal_vertex', /* glsl */ `
float flagTime = uTime * 4.2 + lot.x;
vec2 flagDir = normalize(vec2(0.9, 0.32));
float flagWave = (lot.z < 0.5 ? 0.15 : 0.05) * cloth.y;
float flagSlope = flagWave * 4.4 * cos(cloth.x * 4.4 - flagTime) + 0.05 * cos(cloth.x * 9.0 - flagTime * 1.7);
float flagCurl = 0.34 * sin(cloth.z * 6.6 + lot.x) * (0.35 + cloth.y);
if (lot.z < 0.5) objectNormal = normalize(vec3(-flagDir.y, 0.15, flagDir.x) - vec3(flagDir.x, 0.0, flagDir.y) * flagSlope);
else {
  float hungSlope = 0.12 * cos(cloth.y * 5.0 - flagTime * 0.45) * (0.3 + cloth.y);
  objectNormal = normalize(normal + vec3(normal.z, 0.0, -normal.x) * flagCurl + vec3(0.0, hungSlope, 0.0));
}`],
    ['begin_vertex', /* glsl */ `
{
  float gust = valeWind(position.xz).z;
  if (lot.z < 0.5) {
    float wave = flagWave * sin(cloth.x * 4.4 - flagTime) + 0.012 * sin(cloth.x * 9.0 - flagTime * 1.7);
    transformed.xz += flagDir * cloth.x * (0.9 + 0.07 * gust) + vec2(-flagDir.y, flagDir.x) * wave;
    transformed.y -= cloth.x * cloth.x * mix(0.2, 0.06, gust);
  } else {
    // Hung cloth leans from its fixing, belly first.
    float lean = cloth.y * cloth.y * cloth.x * (0.08 + 0.3 * gust);
    float flutter = cloth.y * (lot.z > 1.5 ? 0.09 : 0.035) * sin(flagTime * (lot.z > 1.5 ? 1.0 : 0.45) - cloth.y * 5.0);
    transformed += normal * (flutter - 0.05 * cos(cloth.z * 6.6 + lot.x) * (0.35 + cloth.y) * step(lot.z, 1.5));
    transformed.xz += flagDir * lean;
    transformed.y += lean * 0.32;
  }
  vCloth = cloth.yz;
  vLot = lot.yzw;
}`],
  ], [
    ['common', 'varying vec2 vCloth;\nvarying vec3 vLot;\nuniform vec3 uSun;\nuniform sampler2D uNoise;'],
    ['color_fragment', /* glsl */ `
{
  float seed = vLot.x, kind = vLot.y, wear = vLot.z, t = vCloth.x, v = vCloth.y;
  // Metres on the cloth, so weave and damage keep one scale on every cut.
  vec2 m = kind < 0.5 ? vec2(t * 2.0, v * 0.8) : kind < 1.5 ? vec2(t * 1.2, v * 0.95) : vec2(t * 0.4, v * 0.12);
  vec4 rot = texture2D(uNoise, m * 0.42 + seed * vec2(3.7, 9.1));
  vec2 thread = texture2D(uNoise, vec2(m.x * 0.16, m.y * 2.6) + seed * 5.3).rg;
  float edge = min(v, 1.0 - v);
  if (kind < 1.5) {
    float fray = (0.03 + 0.17 * wear) * smoothstep(0.25, 0.8, thread.x) + 0.05 * thread.y;
    if (t > 1.0 - fray || edge < 0.05 * wear * smoothstep(0.45, 0.8, rot.g) * smoothstep(0.1, 0.6, t)) discard;
    if (rot.r + 0.16 * (1.0 - t) < 0.13 + 0.12 * wear) discard;
  } else if (t > 0.72 + 0.28 * thread.x) discard;

  vec3 dye = diffuseColor.rgb, bone = vec3(0.62, 0.53, 0.38), dark = vec3(0.055, 0.045, 0.045), gold = vec3(0.42, 0.235, 0.07);
  vec2 q = kind < 0.5 ? vec2((t - 0.36) * 2.35, v - 0.5) : vec2(v - 0.5, (0.45 - t) * 1.32);
  float px = max(fwidth(q.x) + fwidth(q.y), 0.002), run = kind < 0.5 ? q.y : q.x, brush = (thread.y - 0.5) * 0.035 + (rot.g - 0.5) * 0.03;
  #define INK(d, w) (1.0 - smoothstep((w), (w) + px, abs(d)))
  vec3 c = dye;
  if (kind < 1.5) {
    // Woven bands at the fixing: teeth, a dark ground and two weft stripes.
    float teeth = abs(fract(v * 7.0 + seed) - 0.5) * 2.0;
    float band = step(t, 0.155), tooth = smoothstep(-0.06, 0.06, (0.145 - t) / 0.1 - teeth);
    c = mix(c, mix(dark, gold, tooth), band);
    c = mix(c, bone, INK(t - 0.165, 0.008));
    c = mix(c, gold, INK(t - 0.19, 0.004));
    // A loose edge stripe, and chevrons drawn towards the tail.
    c = mix(c, mix(dye, dark, 0.7), INK(abs(run) - 0.43 - brush * 0.5, 0.022) * step(0.2, t));
    float chevron = fract((t - 0.74 + abs(run) * 0.24) * 11.0 + brush * 2.0);
    c = mix(c, seed > 0.5 ? gold : bone, step(0.69, t + abs(run) * 0.24) * step(t + abs(run) * 0.24, 0.92) * INK(chevron - 0.5, 0.2) * 0.85);
    // The split-halo sign, laid on with a broad brush and a shaking hand.
    float turnAt = atan(q.y, q.x), gap = smoothstep(0.13, 0.2, abs(turnAt - 1.15)) * smoothstep(0.13, 0.2, abs(turnAt + 1.75));
    float sign = max(INK(length(q) - 0.235 - brush, 0.03 + brush * 0.35) * gap, 1.0 - smoothstep(1.0, 1.0 + px * 9.0, abs(q.x) / 0.055 + abs(q.y) / 0.13 + brush * 1.2));
    c = mix(c, bone, sign * smoothstep(0.24, 0.42, rot.g * 0.6 + thread.x * 0.4));
    // Patches: borrowed cloth, turned grain, long stitches.
    vec2 patchAt = vec2(0.52 + 0.3 * fract(seed * 7.7), 0.2 + 0.55 * fract(seed * 3.3)), d = (vec2(t, v) - patchAt) * (kind < 0.5 ? vec2(2.0, 0.8) : vec2(1.2, 0.95));
    d += d.yx * vec2(0.2, -0.2) * (seed - 0.5);
    float inside = max(abs(d.x) / 0.125, abs(d.y) / 0.095);
    c = mix(c, mix(seed > 0.45 ? vec3(0.2, 0.17, 0.12) : vec3(0.11, 0.17, 0.17), gold, 0.3 * step(0.5, fract(d.x * 26.0))), step(inside, 1.0));
    c = mix(c, bone, step(abs(inside - 0.88), 0.045) * step(0.45, fract((d.x + d.y) * 34.0)));
  }
  // Loom, sun and rain: bleached toward the tail, grimed along the folds.
  float weft = sin(m.y * 900.0) * sin(m.x * 760.0) * (1.0 - smoothstep(0.0015, 0.008, fwidth(m.x) + fwidth(m.y)));
  c *= 0.9 + 0.13 * weft + 0.3 * (thread.x - 0.5);
  float bleach = clamp(0.16 + 0.5 * t * wear + (rot.r - 0.5) * 0.9, 0.0, 0.72);
  c = mix(c, vec3(dot(c, vec3(0.34, 0.5, 0.16))) * vec3(1.5, 1.28, 0.98) + vec3(0.035, 0.028, 0.018), bleach);
  c *= 1.0 - 0.45 * smoothstep(0.52, 0.8, rot.g) * (1.0 - smoothstep(0.2, 0.7, rot.r));
  diffuseColor.rgb = c;
}`],
    ['lights_fragment_end', /* glsl */ `
{
  // Thin dyed cloth glows when the sun is behind it.
  vec3 sunView = normalize((viewMatrix * vec4(uSun, 0.0)).xyz);
  totalEmissiveRadiance += diffuseColor.rgb * clamp(-dot(normal, sunView), 0.0, 1.0) * 0.6;
}`],
  ])
  return material
}
