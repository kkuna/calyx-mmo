import * as THREE from 'three'
import type { ArenaLayout, ArenaStone } from '@calyx/shared'
import { groundHeight } from '@calyx/shared'
import { lerp, makeRandom, noise, patch, Sculptor, weatheredMaterial, WIND_GLSL } from './kit'
import type { Scope, Shared, Vec3 } from './kit'

const LIMESTONE = [0xd8c7a4, 0xcdb994, 0xc2ae8c, 0xdccfb2, 0xb8a78a].map((c) => new THREE.Color(c))
const VINE = new THREE.Color(0x3c6a22)
const TIMBER = new THREE.Color(0x6e4a2c)

/** Coursed blocks filling a yawed box, staggered per course, never straying past the collider. */
function layCourses(s: Sculptor, stone: ArenaStone, random: () => number): void {
  const tall = stone.hy * 2, courses = Math.max(1, Math.round(tall / 0.56)), ch = tall / courses
  const c = Math.cos(stone.yaw), n = Math.sin(stone.yaw)
  const long = stone.hx >= stone.hz, run = (long ? stone.hx : stone.hz) * 2, deep = long ? stone.hz : stone.hx
  const wide = Math.max(1, Math.round(run / 1.05))
  for (let k = 0; k < courses; k++) {
    const y = stone.y - stone.hy + (k + 0.5) * ch, shift = wide > 1 ? (k % 2 ? 0.5 : 0) : 0
    for (let i = 0; i < wide + (shift ? 1 : 0); i++) {
      const a = Math.max(0, (i - shift) / wide), b = Math.min(1, (i + 1 - shift) / wide)
      if (b - a < 0.02) continue
      const u = ((a + b) / 2 - 0.5) * run, half = ((b - a) / 2) * run - 0.012
      const worn = random() * 0.045, off = (random() - 0.5) * 0.03
      const lx = long ? u : off, lz = long ? off : u
      s.color(LIMESTONE[Math.floor(random() * LIMESTONE.length)]!, 0.84 + random() * 0.26)
      s.at(stone.x + c * lx + n * lz, y, stone.z - n * lx + c * lz, stone.yaw + (random() - 0.5) * 0.014)
      const hy = ch / 2 - 0.008
      if (long) s.box(half, hy, deep - worn, 0.055)
      else s.box(deep - worn, hy, half, 0.055)
    }
  }
}

/** Voussoir ring, spandrel and deck for one arcade bay, trimmed to its surviving span. */
function layArch(s: Sculptor, arch: ArenaLayout['arches'][number], random: () => number): void {
  const { x, z, yaw, radius, springY, deckY, halfWidth, from, to } = arch
  const wedge = 0.56, count = 15
  const left = Math.PI - Math.acos(1 - 2 * Math.min(1, Math.max(0, from))), right = Math.PI - Math.acos(1 - 2 * Math.min(1, Math.max(0, to)))
  s.at(x, springY, z, yaw)
  for (let i = 0; i < count; i++) {
    const a = Math.PI * (i / count), b = Math.PI * ((i + 1) / count), m = (a + b) / 2
    if (m > left + 0.04 || m < right - 0.04) continue
    const key = i === (count - 1) / 2
    s.color(LIMESTONE[(i * 2) % 5]!, 0.9 + random() * 0.22)
    const swell = key ? 0.07 : random() * 0.03
    s.arc(radius - (key ? 0.06 : 0), radius + wedge + swell, -halfWidth - swell, halfWidth + swell, a + 0.008, b - 0.008, 0.05, 1)
  }
  // Spandrel courses: columns of stone from the extrados up to the deck.
  const slices = 10
  for (let i = 0; i < slices; i++) {
    const a = i / slices, b = (i + 1) / slices, mid = (a + b) / 2
    if (mid < from || mid > to) continue
    const u0 = (a * 2 - 1) * radius, u1 = (b * 2 - 1) * radius, um = (u0 + u1) / 2, outer = radius + wedge * 0.7
    const under = springY + Math.sqrt(Math.max(0, outer * outer - um * um)), top = deckY - 0.42
    const courses = Math.max(1, Math.round((top - under) / 0.55))
    if (top - under < 0.1) continue
    for (let k = 0; k < courses; k++) {
      const y0 = lerp(under, top, k / courses), y1 = lerp(under, top, (k + 1) / courses), worn = 0.02 + random() * 0.05
      s.color(LIMESTONE[Math.floor(random() * 5)]!, 0.82 + random() * 0.24)
      s.box((u1 - u0) / 2 - 0.008, (y1 - y0) / 2 - 0.006, halfWidth - worn, 0.05, um, (y0 + y1) / 2 - springY, 0)
    }
  }
  // Overhanging deck slabs with a snapped edge on broken bays.
  const slabs = 5
  for (let i = 0; i < slabs; i++) {
    const a = Math.max(from, i / slabs), b = Math.min(to, (i + 1) / slabs)
    if (b - a < 0.03) continue
    const u = ((a + b) / 2 * 2 - 1) * radius, half = (b - a) * radius - 0.012
    s.color(LIMESTONE[i % 5]!, 0.98 + random() * 0.14)
    s.box(half, 0.2, halfWidth + 0.09, 0.05, u, deckY - 0.2 - springY, 0)
  }
}

/** Quarried boulder: a blocky mass sheared by random fracture planes, inside its unit box. */
function rockGeometry(seed: number, detail = 3): THREE.BufferGeometry {
  const random = makeRandom(seed), s = new Sculptor(), base = new THREE.Color(0x938b80)
  const planes: { n: THREE.Vector3; d: number }[] = [{ n: new THREE.Vector3((random() - 0.5) * 0.16, 1, (random() - 0.5) * 0.16).normalize(), d: 0.95 }]
  for (let i = 0; i < 13; i++) {
    const a = (i / 13) * Math.PI * 2 * 1.62 + random() * 0.8, n = new THREE.Vector3(Math.cos(a), (random() - 0.32) * 1.5, Math.sin(a)).normalize()
    const support = Math.pow(Math.abs(n.x) ** 1.25 + Math.abs(n.y) ** 1.25 + Math.abs(n.z) ** 1.25, 0.8)
    planes.push({ n, d: support * (0.74 + random() * 0.17) })
  }
  const sphere = new THREE.IcosahedronGeometry(1, detail), at = sphere.getAttribute('position'), v = new THREE.Vector3()
  const corner = (i: number): Vec3 => {
    v.fromBufferAttribute(at, i)
    v.multiplyScalar(Math.pow(Math.abs(v.x) ** 5 + Math.abs(v.y) ** 5 + Math.abs(v.z) ** 5, -0.2))
    for (const { n, d } of planes) { const over = v.dot(n) - d; if (over > 0) v.addScaledVector(n, -over) }
    return [v.x, v.y, v.z]
  }
  for (let i = 0; i < at.count; i += 3) {
    s.color(base, 0.96 + random() * 0.05)
    s.tri(corner(i), corner(i + 1), corner(i + 2), 1, ZERO)
  }
  sphere.dispose()
  return s.build()
}
const ZERO: Vec3 = [0, 0, 0]

/** Leafy strands hanging from an edge; `flex` grows toward the loose end. */
export function hangVine(s: Sculptor, x: number, y: number, z: number, length: number, random: () => number): void {
  s.matrix.identity()
  const yaw = random() * 3.14, c = Math.cos(yaw), d = Math.sin(yaw), steps = Math.max(3, Math.round(length / 0.17))
  let px = x, py = y, pz = z
  for (let i = 0; i < steps; i++) {
    const t = (i + 1) / steps, nx = x + Math.sin(t * 5 + yaw) * 0.05 * t, ny = y - length * t, nz = z + Math.cos(t * 4 + yaw) * 0.05 * t
    s.flex = t
    s.color(VINE, 0.55)
    s.tri([px - c * 0.012, py, pz - d * 0.012], [px + c * 0.012, py, pz + d * 0.012], [nx, ny, nz])
    for (const side of [-1, 1]) {
      if (random() < 0.12) continue
      const a = yaw + side * (0.7 + random() * 1.1), size = (0.12 + random() * 0.08) * (1.1 - t * 0.5), lx = Math.cos(a), lz = Math.sin(a)
      s.color(VINE, 0.75 + random() * 0.75)
      const tip: Vec3 = [nx + lx * size, ny - size * 0.75, nz + lz * size], w = size * 0.42
      s.tri([nx, ny + 0.03, nz], [nx + lx * size * 0.5 - lz * w, ny - size * 0.2, nz + lz * size * 0.5 + lx * w], tip)
      s.tri([nx, ny + 0.03, nz], tip, [nx + lx * size * 0.5 + lz * w, ny - size * 0.2, nz + lz * size * 0.5 - lx * w])
    }
    px = nx; py = ny; pz = nz
  }
  s.flex = 0
}

export function vineMaterial(shared: Shared): THREE.MeshLambertMaterial {
  const material = new THREE.MeshLambertMaterial({ vertexColors: true, side: THREE.DoubleSide })
  patch(material, 'vine', { uTime: shared.uTime, uNoise: shared.uNoise }, [
    ['common', `${WIND_GLSL}\nattribute float flex;`],
    ['begin_vertex', /* glsl */ `
{
  vec3 wind = valeWind(position.xz);
  transformed.xz += (wind.xy * 0.14 + 0.04 * sin(uTime * 1.7 + position.x * 2.0 + position.y)) * flex * flex;
}`],
  ], [])
  return material
}

export function buildRuins(scope: Scope, shared: Shared, layout: ArenaLayout): void {
  const random = makeRandom(5150), s = new Sculptor()
  for (const stone of layout.stones) {
    if (stone.style === 'masonry') { layCourses(s, stone, random); continue }
    s.color(LIMESTONE[Math.floor(random() * 5)]!, 0.86 + random() * 0.24)
    s.at(stone.x, stone.y, stone.z, stone.yaw, stone.tilt * 0.6, stone.tilt)
    s.box(stone.hx, stone.hy, stone.hz, Math.min(0.11, stone.hx * 0.3))
  }
  for (const arch of layout.arches) layArch(s, arch, random)
  for (const c of layout.columns) {
    s.at(c.x, c.y - c.halfHeight, c.z)
    s.color(LIMESTONE[1]!, 1)
    const h = c.halfHeight * 2, r = c.radius, drums = Math.max(1, Math.round(h / 0.75))
    for (let i = 0; i < drums; i++) {
      const y0 = (i / drums) * h, y1 = ((i + 1) / drums) * h, w = r * (i ? 0.93 : 1.06)
      s.color(LIMESTONE[i % 5]!, 0.9 + random() * 0.2)
      s.lathe([[0, y0], [w - 0.03, y0], [w, y0 + 0.05], [w, y1 - 0.05], [w - 0.03, y1 - 0.01], [0, y1 - 0.01]], 12, 0)
    }
  }
  for (const c of layout.steppingStones) {
    s.at(c.x, c.y - c.halfHeight, c.z, random() * 3)
    s.color(LIMESTONE[2]!, 0.72 + random() * 0.2)
    const r = c.radius, h = c.halfHeight * 2
    s.lathe([[r * 0.8, 0], [r * 1.03, h * 0.6], [r * 0.95, h * 0.93], [r * 0.78, h], [0, h]], 8, 0.05)
  }
  scope.mesh(s.build(), weatheredMaterial(shared, { key: 'ruins', roughness: 0.93, moss: 0.92, grime: 0.8 }), 'ruins', true)

  const rockMaterial = weatheredMaterial(shared, { key: 'rocks', roughness: 0.94, moss: 0.86, grime: 0.8, strata: 0.5 })
  const matrix = new THREE.Matrix4(), turn = new THREE.Quaternion(), up = new THREE.Vector3(0, 1, 0), at = new THREE.Vector3(), size = new THREE.Vector3(), tint = new THREE.Color()
  for (let v = 0; v < 4; v++) {
    const members = layout.rocks.filter((r) => r.variant === v)
    const mesh = scope.instanced(rockGeometry(100 + v * 7), rockMaterial, members.length, `rocks-${v}`, true)
    members.forEach((r, i) => {
      mesh.setMatrixAt(i, matrix.compose(at.set(r.x, r.y, r.z), turn.setFromAxisAngle(up, r.yaw), size.set(r.hx, r.hy, r.hz)))
      const k = 0.9 + random() * 0.24
      mesh.setColorAt(i, tint.setRGB(k * 1.03, k, k * 0.96))
    })
    mesh.computeBoundingSphere()
  }

  // Loose shingle on banks and trail margins; ankle-high, so purely visual.
  const pebbles: [number, number, number, number][] = []
  for (let tries = 0; tries < 5000 && pebbles.length < 420; tries++) {
    const p = layout.creek.points[24 + Math.floor(random() * 78)]
    if (!p) continue
    const a = random() * 6.283, d = 1.6 + random() * 2.4, x = p.x + Math.cos(a) * d, z = p.z + Math.sin(a) * d
    const y = groundHeight(x, z)
    if (y < -0.32 || y > 0.4 || noise(x * 0.4, z * 0.4) < 0.42) continue
    pebbles.push([x, y, z, 0.06 + random() ** 3 * 0.17])
  }
  const main = layout.trails[0]!
  for (let i = 8; i < main.points.length - 8; i++) {
    for (let k = 0; k < 2; k++) {
      const p = main.points[i]!, side = random() < 0.5 ? -1 : 1, d = main.halfWidth * (0.75 + random() * 0.5)
      const x = p.x + side * d, z = p.z + (random() - 0.5) * 1.4
      pebbles.push([x, groundHeight(x, z), z, 0.03 + random() ** 2.5 * 0.08])
    }
  }
  const shingle = scope.instanced(rockGeometry(333, 1), weatheredMaterial(shared, { key: 'shingle', roughness: 0.9, moss: 0.12, grime: 0.6 }), pebbles.length, 'shingle')
  pebbles.forEach(([x, y, z, r], i) => {
    shingle.setMatrixAt(i, matrix.compose(at.set(x, y + r * 0.2, z), turn.setFromAxisAngle(up, random() * 6.283), size.set(r * (1 + random() * 0.5), r * 0.62, r)))
    const k = 0.8 + random() * 0.5
    shingle.setColorAt(i, tint.setRGB(k * 1.06, k, k * 0.93))
  })
  shingle.computeBoundingSphere()

  // Creepers spilling from deck edges and arch crowns.
  const vines = new Sculptor()
  for (const arch of layout.arches) {
    const c = Math.cos(arch.yaw), n = Math.sin(arch.yaw)
    for (const side of [-1, 1]) {
      for (let i = 0; i < 15; i++) {
        const t = random()
        if (t < arch.from + 0.02 || t > arch.to - 0.02 || noise(t * 6 + arch.x, side * 3 + arch.z) < 0.42) continue
        const u = (t * 2 - 1) * arch.radius, v = side * (arch.halfWidth + 0.11)
        hangVine(vines, arch.x + c * u + n * v, arch.deckY - 0.02, arch.z - n * u + c * v, 0.7 + random() * 2.3, random)
      }
    }
    // Torn ends trail the longest growth.
    for (const [end, open] of [[arch.from, arch.from > 0], [arch.to, arch.to < 1]] as const) {
      if (!open) continue
      for (let i = 0; i < 9; i++) {
        const u = (end * 2 - 1) * arch.radius + (random() - 0.5) * 0.12, v = (random() * 2 - 1) * arch.halfWidth
        hangVine(vines, arch.x + c * u + n * v, arch.deckY - 0.35, arch.z - n * u + c * v, 1 + random() * 2.1, random)
      }
    }
  }
  for (const stone of layout.stones) {
    if (stone.style !== 'masonry' || stone.hy < 1.1) continue
    const c = Math.cos(stone.yaw), n = Math.sin(stone.yaw), top = stone.y + stone.hy
    for (let i = 0; i < 4; i++) {
      if (random() < 0.45) continue
      const side = random() < 0.5 ? -1 : 1, across = random() < 0.5
      const u = across ? side * (stone.hx + 0.03) : (random() * 2 - 1) * stone.hx, v = across ? (random() * 2 - 1) * stone.hz : side * (stone.hz + 0.03)
      hangVine(vines, stone.x + c * u + n * v, top - 0.03, stone.z - n * u + c * v, Math.min(stone.hy * 1.5, 0.6 + random() * 1.6), random)
    }
  }
  scope.mesh(vines.build(true), vineMaterial(shared), 'creepers')
}

/** Tall swallow-tailed trail pennants, two dye lots. */
export function buildPennants(scope: Scope, shared: Shared, layout: ArenaLayout): void {
  const poles = new Sculptor(), cloth: { p: number[]; c: number[]; f: number[]; q: number[]; i: number[] } = { p: [], c: [], f: [], q: [], i: [] }
  const dyes = [
    new THREE.Color(0xb5301f), new THREE.Color(0x176f7c),
  ]
  const copper = new THREE.Color(0xb9713c)
  for (const b of layout.banners) {
    poles.at(b.x, b.y, b.z, b.yaw)
    poles.color(TIMBER)
    poles.lathe([[0.075, -0.4], [0.065, b.height * 0.5], [0.045, b.height]], 7)
    poles.color(copper, 1.1)
    poles.lathe([[0.05, b.height], [0.1, b.height + 0.07], [0.02, b.height + 0.34], [0, b.height + 0.36]], 6)
    poles.lathe([[0.066, b.height * 0.42], [0.1, b.height * 0.42 + 0.02], [0.1, b.height * 0.42 + 0.09], [0.064, b.height * 0.42 + 0.11]], 7)
    const dye = dyes[b.hue]!, long = 14, tall = 6, start = cloth.p.length / 3, length = 1.95, drop = 0.86
    for (let i = 0; i <= long; i++) {
      for (let j = 0; j <= tall; j++) {
        const t = i / long, v = j / tall, notch = t > 0.72 ? (t - 0.72) / 0.28 : 0
        const centre = Math.abs(v - 0.5) * 2, reach = t - notch * 0.3 * (1 - centre) * t
        cloth.p.push(b.x, b.y + b.height - 0.14 - drop * lerp(v, 0.5 + (v - 0.5) * 0.72, t), b.z)
        cloth.f.push(reach * length, t, v)
        cloth.q.push(b.x * 1.7 + b.z)
        cloth.c.push(dye.r, dye.g, dye.b)
      }
    }
    for (let i = 0; i < long; i++) {
      for (let j = 0; j < tall; j++) { const a = start + i * (tall + 1) + j, c = a + tall + 1; cloth.i.push(a, a + 1, c, a + 1, c + 1, c) }
    }
  }
  scope.mesh(poles.build(), weatheredMaterial(shared, { key: 'timber', roughness: 0.85, moss: 0.15, grime: 0.5 }), 'pennant-poles', true)
  const geometry = new THREE.BufferGeometry()
  geometry.setAttribute('position', new THREE.Float32BufferAttribute(cloth.p, 3))
  geometry.setAttribute('normal', new THREE.Float32BufferAttribute(new Float32Array(cloth.p.length).map((_, i) => i % 3 === 2 ? 1 : 0), 3))
  geometry.setAttribute('color', new THREE.Float32BufferAttribute(cloth.c, 3))
  geometry.setAttribute('cloth', new THREE.Float32BufferAttribute(cloth.f, 3))
  geometry.setAttribute('phase', new THREE.Float32BufferAttribute(cloth.q, 1))
  geometry.setIndex(cloth.i)
  const material = new THREE.MeshLambertMaterial({ vertexColors: true, side: THREE.DoubleSide })
  patch(material, 'pennant', { uTime: shared.uTime, uNoise: shared.uNoise, uSun: shared.uSun }, [
    ['common', `${WIND_GLSL}\nattribute vec3 cloth;\nattribute float phase;\nvarying vec2 vCloth;`],
    // Travelling wave along the fly; the normal follows its slope analytically.
    ['beginnormal_vertex', /* glsl */ `
float flagTime = uTime * 4.2 + phase;
vec2 flagDir = normalize(vec2(0.9, 0.32));
float flagWave = 0.16 * cloth.y;
float flagSlope = flagWave * 4.4 * cos(cloth.x * 4.4 - flagTime) + 0.05 * cos(cloth.x * 9.0 - flagTime * 1.7);
objectNormal = normalize(vec3(-flagDir.y, 0.15, flagDir.x) - vec3(flagDir.x, 0.0, flagDir.y) * flagSlope);`],
    ['begin_vertex', /* glsl */ `
{
  float gust = valeWind(position.xz).z;
  float wave = flagWave * sin(cloth.x * 4.4 - flagTime) + 0.012 * sin(cloth.x * 9.0 - flagTime * 1.7);
  transformed.xz += flagDir * cloth.x * (0.93 + 0.05 * gust) + vec2(-flagDir.y, flagDir.x) * wave;
  transformed.y -= cloth.x * cloth.x * mix(0.17, 0.05, gust);
  vCloth = cloth.yz;
}`],
  ], [
    ['common', 'varying vec2 vCloth;\nuniform vec3 uSun;'],
    ['color_fragment', /* glsl */ `
{
  // Woven border and the split-halo sign, drawn in the shader so edges stay crisp.
  vec2 q = vec2((vCloth.x - 0.38) * 2.27, vCloth.y - 0.5);
  float px = max(fwidth(q.x) + fwidth(q.y), 0.002);
  float border = smoothstep(0.405, 0.405 + px, abs(q.y)) * (1.0 - smoothstep(0.445, 0.445 + px, abs(q.y)));
  border = max(border, 1.0 - smoothstep(0.018, 0.018 + px, abs(vCloth.x - 0.075)));
  border = max(border, 1.0 - smoothstep(0.03, 0.03 + px, abs(vCloth.x - 0.72 + abs(q.y) * 0.2)));
  float turnAt = atan(q.y, q.x);
  float gap = smoothstep(0.12, 0.17, abs(turnAt - 1.15)) * smoothstep(0.12, 0.17, abs(turnAt + 1.75));
  float ring = (1.0 - smoothstep(0.034, 0.034 + px, abs(length(q) - 0.255))) * gap;
  float seed = 1.0 - smoothstep(1.0, 1.0 + px * 9.0, abs(q.x) / 0.062 + abs(q.y) / 0.15);
  diffuseColor.rgb = mix(diffuseColor.rgb, vec3(0.8, 0.62, 0.36), max(border, max(ring, seed)));
  diffuseColor.rgb *= 0.9 + 0.1 * sin(vCloth.y * 210.0) * sin(vCloth.x * 420.0) * (1.0 - smoothstep(0.002, 0.012, px));
}`],
    ['lights_fragment_end', /* glsl */ `
{
  // Thin dyed cloth glows when the sun is behind it.
  vec3 sunView = normalize((viewMatrix * vec4(uSun, 0.0)).xyz);
  totalEmissiveRadiance += diffuseColor.rgb * clamp(-dot(normal, sunView), 0.0, 1.0) * 0.45;
}`],
  ])
  const mesh = scope.mesh(geometry, material, 'pennants')
  mesh.frustumCulled = false
}
