/**
 * Writes the web client's own relay, beacons and pennants out for Unreal. Nothing is remodelled here: the
 * builders in apps/client/src/world run as they are and this file only repacks what they make.
 *
 *   node_modules/.bin/tsx unreal/assets/relay/export_relay.ts        (from game/)
 *
 * mesh/*.reach  RCH1, the layout reach_import.py reads: position, normal, uv, colour (sRGB + alpha), triangles.
 *               Centimetres. The side that faced the player on the web is +X, its right hand side is -Y.
 * tex/*.png     the shared noise field, and the pennant shader painted into one cloth sheet.
 */
import * as THREE from 'three'
import { deflateSync } from 'node:zlib'
import { mkdirSync, rmSync, writeFileSync } from 'node:fs'
import { join } from 'node:path'
import { BEACONS, buildArena, groundHeight, SPAWN } from '../../../packages/shared/src/arena'
import { hew } from '../../../apps/client/src/world/aging'
import { lerp, makeNoiseTexture, makeRandom, Scope, Sculptor, smooth, SUN } from '../../../apps/client/src/world/kit'
import type { Shared } from '../../../apps/client/src/world/kit'
import { buildPennants } from '../../../apps/client/src/world/pennants'
import { buildBeacons, buildRelay } from '../../../apps/client/src/world/relay'
import { BONE, GRAPHITE, IVORY, SLATE } from '../../../apps/client/src/world/relayDetail'

const HERE = import.meta.dirname
const PLINTH = 1.2, PLINTH_FOOT = -1.8 // metres from the relay's floor down to the meadow, and to the plinth's buried foot
const GLOW = 2.4 // brightest light value: glow colours are stored divided by this, and the material multiplies it back

// ------------------------------------------------------------------ sections
type V3 = [number, number, number]
interface Vert { p: V3; n: V3; uv: [number, number]; c: [number, number, number, number] }
type Key = 'casing' | 'bronze' | 'salvage' | 'glow' | 'vine' | 'cloth' | 'beam'
type Sections = Map<Key, Vert[]>
const srgb = (v: number): number => { const x = Math.min(1, Math.max(0, v)); return x <= 0.0031308 ? x * 12.92 : 1.055 * x ** (1 / 2.4) - 0.055 }

/** Every triangle of a mesh, in the frame of `into`. `keep` sees the triangle's centre in that frame. */
function pour(out: Sections, key: Key, mesh: THREE.Mesh, into: THREE.Matrix4, make: (i: number, v: Vert, g: THREE.BufferGeometry) => void, keep: (c: THREE.Vector3) => boolean = () => true): void {
  const g = mesh.geometry, at = g.getAttribute('position'), nm = g.getAttribute('normal'), index = g.getIndex(), count = index ? index.count : at.count
  const list = out.get(key) ?? []
  out.set(key, list)
  const copies = mesh instanceof THREE.InstancedMesh ? mesh.count : 1, m = new THREE.Matrix4(), one = new THREE.Matrix4()
  for (let k = 0; k < copies; k++) {
    m.multiplyMatrices(into, mesh.matrixWorld)
    if (mesh instanceof THREE.InstancedMesh) { mesh.getMatrixAt(k, one); m.multiply(one) }
    for (let i = 0; i < count; i += 3) {
      const tri: Vert[] = [], c = new THREE.Vector3()
      for (let j = 0; j < 3; j++) {
        const q = index ? index.getX(i + j) : i + j
        const p = new THREE.Vector3().fromBufferAttribute(at, q).applyMatrix4(m), n = new THREE.Vector3().fromBufferAttribute(nm, q).transformDirection(m)
        const v: Vert = { p: [p.x, p.y, p.z], n: [n.x, n.y, n.z], uv: [0, 0], c: [1, 1, 1, 1] }
        make(q, v, g); c.add(p); tri.push(v)
      }
      if (keep(c.divideScalar(3))) list.push(...tri)
    }
  }
}
const tint = (v: Vert, g: THREE.BufferGeometry, i: number): void => { const c = g.getAttribute('color'); if (c) v.c = [srgb(c.getX(i)), srgb(c.getY(i)), srgb(c.getZ(i)), 1] }
/** uv carries what agedMaterial reads from `age`: damp from the ground, and the piece's own grain. */
const aged = (i: number, v: Vert, g: THREE.BufferGeometry): void => { tint(v, g, i); const a = g.getAttribute('age'); if (a) v.uv = [a.getX(i), a.getY(i)] }
const lit = (r: number, g: number, b: number) => (_i: number, v: Vert): void => { v.c = [srgb(r / GLOW), srgb(g / GLOW), srgb(b / GLOW), 1] }
const INLAY = lit(0.05, 0.84, 1.0), CORE = lit(0.6, 2.1, 2.2), SLOT = lit(0.012, 0.03, 0.036), LINE = lit(0.1, 1.55, 1.85)

function save(name: string, parts: Sections): void {
  const chunks: Buffer[] = [], lo = [1e9, 1e9, 1e9], hi = [-1e9, -1e9, -1e9]
  let total = 0
  const used = [...parts].filter(([, v]) => v.length)
  chunks.push(Buffer.from('RCH1'), Buffer.from(new Uint32Array([used.length]).buffer))
  for (const [key, verts] of used) {
    const n = verts.length, head = Buffer.alloc(24)
    head.write(key, 0); head.writeUInt32LE(n, 16); head.writeUInt32LE(n / 3, 20)
    const p = new Float32Array(n * 3), m = new Float32Array(n * 3), uv = new Float32Array(n * 2), c = new Float32Array(n * 4), t = new Uint32Array(n)
    verts.forEach((v, i) => {
      // Web x right, y up, z towards the viewer. Unreal x towards the viewer, y to the viewer's left, z up.
      p.set([v.p[2] * 100, -v.p[0] * 100, v.p[1] * 100], i * 3); m.set([v.n[2], -v.n[0], v.n[1]], i * 3); uv.set(v.uv, i * 2); c.set(v.c, i * 4)
      for (let a = 0; a < 3; a++) { lo[a] = Math.min(lo[a]!, p[i * 3 + a]!); hi[a] = Math.max(hi[a]!, p[i * 3 + a]!) }
    })
    // That mirrors the winding. RCH1 stores counter-clockwise corners; the importer swaps two for Unreal.
    for (let i = 0; i < n; i += 3) t.set([i, i + 2, i + 1], i)
    for (const a of [p, m, uv, c, t]) chunks.push(Buffer.from(a.buffer))
    chunks.splice(chunks.length - 5, 0, head)
    total += n / 3
  }
  writeFileSync(join(HERE, 'mesh', `${name}.lod0.reach`), Buffer.concat(chunks))
  console.log(name.padEnd(20), String(total).padStart(6), 'triangles ', used.map(([k, v]) => `${k} ${v.length / 3}`).join(', '), ' cm', lo.map(Math.round).join(' '), '..', hi.map(Math.round).join(' '))
}

// ------------------------------------------------------------------ run the web builders once
rmSync(join(HERE, 'mesh'), { recursive: true, force: true })
for (const d of ['mesh', 'tex']) mkdirSync(join(HERE, d), { recursive: true })
const noiseMap = makeNoiseTexture(), shared: Shared = { uTime: { value: 0 }, uNoise: { value: noiseMap }, uSun: { value: SUN.clone() } }
const { layout } = buildArena(), scope = new Scope()
buildPennants(scope, shared, layout)
buildRelay(scope, shared, layout)(4, 0, 0)
buildBeacons(scope, shared)(4, 0, 0)
scope.root.updateMatrixWorld(true)
const named = (name: string): THREE.Mesh => { const m = scope.root.getObjectByName(name); if (!m) throw new Error(`The web client no longer builds "${name}"`); return m as THREE.Mesh }

// ------------------------------------------------------------------ the ring
const relay = named('relay') as unknown as THREE.Group, home = relay.matrixWorld.clone().invert(), cy = layout.relay.centerY - layout.relay.y
const ring: Sections = new Map(), vines: Sections = new Map(), arms: Sections = new Map()
for (const [name, key] of [['relay-shell', 'casing'], ['relay-metal', 'bronze'], ['relay-salvage', 'salvage'], ['relay-paint', 'salvage'], ['relay-shards', 'casing']] as const) pour(ring, key, named(name), home, aged)
pour(ring, 'glow', named('relay-inlay'), home, INLAY)
pour(ring, 'glow', named('relay-slots'), home, SLOT)
pour(ring, 'glow', named('relay-seed'), home, CORE)
pour(vines, 'vine', named('relay-creepers'), home, (i, v, g) => { tint(v, g, i); v.c[3] = Math.min(1, g.getAttribute('flex').getX(i) ** 2) })
/** The web terrace was level. Here cables, fallen plates and weeds beyond the plinth drop to the meadow. */
const settle = (parts: Sections): void => { for (const list of parts.values()) for (const v of list) { const [x, , z] = v.p; if (Math.hypot(x, z) > 4.55) v.p[1] -= PLINTH * smooth(1.75, 2.9, Math.abs(z)) } }
settle(ring); settle(vines)
// The inner armature turns, so it is its own mesh, pivoting on the ring's centre.
const orbit = named('relay-armature').parent!, hub = orbit.matrixWorld.clone().invert()
pour(arms, 'bronze', named('relay-armature'), hub, aged)
pour(arms, 'glow', named('relay-armature-lights'), hub, LINE)

// ------------------------------------------------------------------ the plinth: new, in the same hand as the dais
{
  const random = makeRandom(4207), stone = new Sculptor(), light = new Sculptor()
  stone.edge = 1.1; light.color(new THREE.Color(1, 1, 1))
  for (const s of [stone, light]) s.matrix.makeRotationX(-Math.PI / 2)
  const courses = [[-0.42, 0, 4.5, 16, IVORY], [-0.98, -0.44, 4.4, 14, BONE], [PLINTH_FOOT, -1, 4.56, 12, SLATE]] as const
  courses.forEach(([y0, y1, r, count, tone], row) => {
    for (let i = 0; i < count; i++) {
      const a = ((i + row * 0.5) / count) * Math.PI * 2, b = a + (Math.PI * 2) / count, lost = random() < 0.2 ? 0.1 + random() * 0.16 : random() * 0.05
      stone.color(random() < 0.25 ? BONE : tone, 0.76 + random() * 0.28); stone.flex = random()
      stone.arc(3.3, r - lost, y0, y1 - random() * 0.025, a + 0.005 + random() * 0.006, b - 0.005 - random() * 0.006, 0.06, 3)
    }
  })
  stone.color(GRAPHITE, 0.9); stone.arc(0.02, 3.4, -0.5, -0.03, 0, Math.PI * 2, 0.03, 20)
  // The circuit runs on round the plinth's shadow gap, dead in places like the inlay above it.
  for (let i = 0; i < 22; i++) { const a = (i / 22) * Math.PI * 2, b = a + (Math.PI * 2) / 22; if (random() > 0.3) light.arc(4.2, 4.43, -0.475, -0.395, a + 0.02, b - 0.02, 0.008, 2) }
  // Footings under the two buttress shoes, which stand wider than the dais.
  for (const side of [-1, 1]) {
    stone.matrix.identity()
    for (const [y, hy, hx, hz, tone] of [[-0.31, 0.29, 1.5, 1.72, IVORY], [-0.82, 0.24, 1.42, 1.64, BONE], [-1.42, 0.38, 1.6, 1.84, SLATE]] as const) {
      const split = (random() - 0.5) * hz * 0.5
      for (const [z0, z1] of [[-hz, split - 0.01], [split + 0.01, hz]] as const) {
        stone.color(tone, 0.76 + random() * 0.26)
        hew(stone, hx, hy, (z1 - z0) / 2, 0.09, random, { chips: 3, at: [side * 5.55, y, (z0 + z1) / 2] })
      }
    }
  }
  const plinth: Sections = new Map(), from = (s: Sculptor): THREE.Mesh => { const g = s.build(true), n = g.getAttribute('position'), f = g.getAttribute('flex'), a = new Float32Array(n.count * 2); for (let i = 0; i < n.count; i++) { a[i * 2] = 1 - smooth(-0.1, 1.9, n.getY(i) + PLINTH); a[i * 2 + 1] = f.getX(i) } g.setAttribute('age', new THREE.BufferAttribute(a, 2)); return new THREE.Mesh(g) }
  pour(plinth, 'casing', from(stone), new THREE.Matrix4(), aged)
  pour(plinth, 'glow', from(light), new THREE.Matrix4(), INLAY)
  save('SM_RelayPlinth', plinth)
}
save('SM_RelayRing', ring); save('SM_RelayArmature', arms); save('SM_RelayVines', vines)
if (Math.abs(cy - 6) > 1e-6) console.warn(`The ring's centre is now ${cy} m above its floor: update RingCentre in RelayLandmark.cpp`)

// ------------------------------------------------------------------ cloth
/** Row of the cloth sheet for each pennant; the last row is plain weave for knotted strips. */
const SHEET = 1024, ROW = 320, FLAGS = [{ banner: 0 }, { banner: 2 }, { banner: 1, ivory: true }] as const
const nd = noiseMap.image.data as Uint8Array
/** texture2D(uNoise, uv).rg, bilinear and wrapped. */
function noise2(u: number, v: number): [number, number] {
  const x = (u - Math.floor(u)) * 256 - 0.5, y = (v - Math.floor(v)) * 256 - 0.5, ix = Math.floor(x), iy = Math.floor(y), fx = x - ix, fy = y - iy
  const s = (i: number, j: number, k: number): number => nd[(((j + 256) % 256) * 256 + ((i + 256) % 256)) * 4 + k]! / 255
  return [0, 1].map((k) => lerp(lerp(s(ix, iy, k), s(ix + 1, iy, k), fx), lerp(s(ix, iy + 1, k), s(ix + 1, iy + 1, k), fx), fy)) as [number, number]
}
const clamp01 = (v: number): number => Math.min(1, Math.max(0, v)), fract = (v: number): number => v - Math.floor(v), step = (e: number, v: number): number => v < e ? 0 : 1
const mix = (a: V3, b: V3, t: number): V3 => [lerp(a[0], b[0], t), lerp(a[1], b[1], t), lerp(a[2], b[2], t)]
const sstep = (a: number, b: number, v: number): number => { const t = clamp01((v - a) / (b - a)); return t * t * (3 - 2 * t) }

/** pennants.ts clothMaterial, one texel at a time. `mark` is the paint used for the trail sign and bands. */
function weave(t: number, v: number, dye: V3, seed: number, kind: number, wear: number, mark: V3): [number, number, number, number] {
  const m = kind < 0.5 ? [t * 2, v * 0.8] as const : [t * 1.2, v * 0.95] as const
  const rot = noise2(m[0] * 0.42 + seed * 3.7, m[1] * 0.42 + seed * 9.1), thread = noise2(m[0] * 0.16 + seed * 5.3, m[1] * 2.6 + seed * 5.3), edge = Math.min(v, 1 - v)
  const fray = (0.03 + 0.17 * wear) * sstep(0.25, 0.8, thread[0]) + 0.05 * thread[1]
  const gone = t > 1 - fray || edge < 0.05 * wear * sstep(0.45, 0.8, rot[1]) * sstep(0.1, 0.6, t) || rot[0] + 0.16 * (1 - t) < 0.13 + 0.12 * wear
  const dark: V3 = [0.055, 0.045, 0.045], gold: V3 = [0.42, 0.235, 0.07], q = kind < 0.5 ? [(t - 0.36) * 2.35, v - 0.5] as const : [v - 0.5, (0.45 - t) * 1.32] as const
  const px = 0.006, run = kind < 0.5 ? q[1] : q[0], brush = (thread[1] - 0.5) * 0.035 + (rot[1] - 0.5) * 0.03, ink = (d: number, w: number): number => 1 - sstep(w, w + px, Math.abs(d))
  let c = dye
  const teeth = Math.abs(fract(v * 7 + seed) - 0.5) * 2, band = step(t, 0.155), tooth = sstep(-0.06, 0.06, (0.145 - t) / 0.1 - teeth)
  c = mix(c, mix(dark, gold, tooth), band); c = mix(c, mark, ink(t - 0.165, 0.008)); c = mix(c, gold, ink(t - 0.19, 0.004))
  c = mix(c, mix(dye, dark, 0.7), ink(Math.abs(run) - 0.43 - brush * 0.5, 0.022) * step(0.2, t))
  const along = t + Math.abs(run) * 0.24, chevron = fract((along - 0.74) * 11 + brush * 2)
  c = mix(c, seed > 0.5 ? gold : mark, step(0.69, along) * step(along, 0.92) * ink(chevron - 0.5, 0.2) * 0.85)
  const turn = Math.atan2(q[1], q[0]), gap = sstep(0.13, 0.2, Math.abs(turn - 1.15)) * sstep(0.13, 0.2, Math.abs(turn + 1.75))
  const sign = Math.max(ink(Math.hypot(...q) - 0.235 - brush, 0.03 + brush * 0.35) * gap, 1 - sstep(1, 1 + px * 9, Math.abs(q[0]) / 0.055 + Math.abs(q[1]) / 0.13 + brush * 1.2))
  c = mix(c, mark, sign * sstep(0.24, 0.42, rot[1] * 0.6 + thread[0] * 0.4))
  const sx = kind < 0.5 ? 2 : 1.2, sy = kind < 0.5 ? 0.8 : 0.95, d0 = [(t - 0.52 - 0.3 * fract(seed * 7.7)) * sx, (v - 0.2 - 0.55 * fract(seed * 3.3)) * sy] as const
  const d = [d0[0] + d0[1] * 0.2 * (seed - 0.5), d0[1] - d0[0] * 0.2 * (seed - 0.5)] as const, inside = Math.max(Math.abs(d[0]) / 0.125, Math.abs(d[1]) / 0.095)
  c = mix(c, mix(seed > 0.45 ? [0.2, 0.17, 0.12] : [0.11, 0.17, 0.17], gold, 0.3 * step(0.5, fract(d[0] * 26))), step(inside, 1))
  c = mix(c, mark, step(Math.abs(inside - 0.88), 0.045) * step(0.45, fract((d[0] + d[1]) * 34)))
  const shade = 0.9 + 0.3 * (thread[0] - 0.5), bleach = Math.min(0.72, clamp01(0.16 + 0.5 * t * wear + (rot[0] - 0.5) * 0.9))
  c = c.map((x) => x * shade) as V3
  const grey = c[0] * 0.34 + c[1] * 0.5 + c[2] * 0.16
  c = mix(c, [grey * 1.5 + 0.035, grey * 1.28 + 0.028, grey * 0.98 + 0.018], bleach)
  const grime = 1 - 0.45 * sstep(0.52, 0.8, rot[1]) * (1 - sstep(0.2, 0.7, rot[0]))
  return [c[0] * grime, c[1] * grime, c[2] * grime, gone ? 0 : 1]
}

function png(name: string, size: number, rgba: Uint8Array): void {
  const table = Array.from({ length: 256 }, (_, n) => { let c = n; for (let k = 0; k < 8; k++) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1; return c >>> 0 })
  const chunk = (type: string, body: Buffer): Buffer => { const b = Buffer.concat([Buffer.from(type), body]); let c = 0xffffffff; for (const x of b) c = table[(c ^ x) & 255]! ^ (c >>> 8); const out = Buffer.alloc(b.length + 8); out.writeUInt32BE(body.length, 0); b.copy(out, 4); out.writeUInt32BE((c ^ 0xffffffff) >>> 0, b.length + 4); return out }
  const head = Buffer.alloc(13); head.writeUInt32BE(size, 0); head.writeUInt32BE(size, 4); head.set([8, 6, 0, 0, 0], 8)
  const raw = Buffer.alloc(size * (size * 4 + 1)); for (let y = 0; y < size; y++) Buffer.from(rgba.buffer, rgba.byteOffset + y * size * 4, size * 4).copy(raw, y * (size * 4 + 1) + 1)
  writeFileSync(join(HERE, 'tex', `${name}.png`), Buffer.concat([Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]), chunk('IHDR', head), chunk('IDAT', deflateSync(raw, { level: 9 })), chunk('IEND', Buffer.alloc(0))]))
}
png('T_RelayNoise', 256, nd)

const clothMesh = named('pennants'), cg = clothMesh.geometry, lot = cg.getAttribute('lot'), bolt = cg.getAttribute('cloth'), dyeAt = cg.getAttribute('color')
const seedOf = (banner: number): number => (banner * 0.381 + 0.17) % 1
{
  const sheet = new Uint8Array(SHEET * SHEET * 4), looms = FLAGS.map((flag) => {
    const seed = seedOf(flag.banner)
    for (let i = 0; i < lot.count; i++) if (Math.abs(lot.getY(i) - seed) < 1e-4 && lot.getZ(i) < 1.5) return { seed, i }
    throw new Error(`Banner ${flag.banner} has no cloth`)
  })
  for (let y = 0; y < SHEET; y++) for (let x = 0; x < SHEET; x++) {
    const row = Math.floor(y / ROW), flag = FLAGS[row], o = (y * SHEET + x) * 4
    let c: [number, number, number, number]
    if (flag) {
      const { seed, i } = looms[row]!
      const ivory = 'ivory' in flag, madder: V3 = [0.36, 0.055, 0.025]
      c = weave((x + 0.5) / SHEET, (y - row * ROW + 0.5) / ROW, ivory ? [0.60, 0.50, 0.34] : [dyeAt.getX(i), dyeAt.getY(i), dyeAt.getZ(i)], seed, lot.getZ(i), lot.getW(i), ivory ? madder : [0.62, 0.53, 0.38])
    } else { const n = noise2(x / 90, y / 24)[0]; c = [0.72 + 0.4 * n, 0.72 + 0.4 * n, 0.72 + 0.4 * n, x / SHEET > 0.72 + 0.28 * noise2(y / 9, x / 700)[0] ? 0 : 1] }
    sheet.set([srgb(c[0]) * 255, srgb(c[1]) * 255, srgb(c[2]) * 255, c[3] * 255], o)
  }
  png('T_RelayCloth', SHEET, sheet)
}

/** The pennant vertex shader at one windy instant, so cloth holds its flying shape; the material adds only a ripple. */
function blown(i: number, v: Vert): void {
  const reach = bolt.getX(i), t = bolt.getY(i), across = bolt.getZ(i), phase = lot.getX(i), kind = lot.getZ(i), gust = 0.62, time = 4.2 * 1.3 + phase, fx = 0.9 / Math.hypot(0.9, 0.32), fz = 0.32 / Math.hypot(0.9, 0.32)
  if (kind < 0.5) {
    const amp = 0.15 * t, wave = amp * Math.sin(reach * 4.4 - time), slope = amp * 4.4 * Math.cos(reach * 4.4 - time) + 0.05 * Math.cos(reach * 9 - time * 1.7)
    v.p[0] += fx * reach * (0.9 + 0.07 * gust) - fz * wave; v.p[2] += fz * reach * (0.9 + 0.07 * gust) + fx * wave; v.p[1] -= reach * reach * lerp(0.2, 0.06, gust)
    v.n = new THREE.Vector3(-fz - fx * slope, 0.15, fx - fz * slope).normalize().toArray()
  } else {
    const lean = t * t * reach * (0.08 + 0.3 * gust), curl = 0.34 * Math.sin(across * 6.6 + phase) * (0.35 + t), push = -0.05 * Math.cos(across * 6.6 + phase) * (0.35 + t) * (kind < 1.5 ? 1 : 0), [nx, , nz] = v.n
    v.p[0] += nx * push + fx * lean; v.p[2] += nz * push + fz * lean; v.p[1] += lean * 0.32
    v.n = new THREE.Vector3(nx + nz * curl, 0.12 * Math.cos(t * 5 - time * 0.45) * (0.3 + t), nz - nx * curl).normalize().toArray()
  }
  v.c[3] = Math.min(1, t * Math.min(1, reach / 1.4))
}
function clothFor(row: number): (i: number, v: Vert, g: THREE.BufferGeometry) => void {
  return (i, v, g) => {
    blown(i, v)
    const t = bolt.getY(i), a = bolt.getZ(i), strip = lot.getZ(i) > 1.5
    if (strip) { tint(v, g, i); v.c[3] = t * 0.5; v.uv = [t, (3 * ROW + 6 + a * (SHEET - 3 * ROW - 12)) / SHEET] } else { v.c = [1, 1, 1, v.c[3]]; v.uv = [t, (row * ROW + 2 + a * (ROW - 4)) / SHEET] }
  }
}

FLAGS.forEach(({ banner }, row) => {
  const b = layout.banners[banner]!, into = new THREE.Matrix4().makeTranslation(-b.x, -b.y, -b.z), out: Sections = new Map(), seed = seedOf(banner)
  const own: Vert[] = [], all: Sections = new Map()
  pour(out, 'salvage', named('pennant-poles'), into, aged, (c) => Math.hypot(c.x, c.z) < 0.95)
  // Whole pieces only: this pennant's own cloth by its seed, and strips by where they are knotted.
  pour(all, 'cloth', clothMesh, into, (i, v, g) => { const near = Math.hypot(v.p[0], v.p[2]) < 0.45 && lot.getZ(i) > 1.5; const mine = near || (lot.getZ(i) < 1.5 && Math.abs(lot.getY(i) - seed) < 1e-4); clothFor(row)(i, v, g); if (!mine) v.p[1] = NaN })
  const list = all.get('cloth')!
  for (let i = 0; i < list.length; i += 3) if (![0, 1, 2].some((j) => Number.isNaN(list[i + j]!.p[1]))) own.push(list[i]!, list[i + 1]!, list[i + 2]!)
  out.set('cloth', own)
  save(`SM_RelayPennant${'ABC'[row]}`, out)
})

// ------------------------------------------------------------------ guide beacons, each turned to face its visitor
const halo = scope.root.children.filter((o): o is THREE.Group => o instanceof THREE.Group && o !== relay as unknown)
BEACONS.forEach((b, k) => {
  const yaw = k === 1 ? Math.atan2(-1.6 - b.x, 5 - b.z) : Math.atan2(SPAWN.x + 0.8 - b.x, SPAWN.z + 3 - b.z), out: Sections = new Map()
  const into = new THREE.Matrix4().makeRotationY(yaw).setPosition(b.x, groundHeight(b.x, b.z), b.z).invert(), near = (c: THREE.Vector3): boolean => Math.hypot(c.x, c.z) < 1.6
  for (const [name, key] of [['beacon-shells', 'casing'], ['beacon-metal', 'bronze'], ['beacon-salvage', 'salvage']] as const) pour(out, key, named(name), into, aged, near)
  const [inlay, seed] = halo[k]!.children as THREE.Mesh[]
  pour(out, 'glow', inlay!, into, LINE); pour(out, 'glow', seed!, into, CORE)
  pour(out, 'cloth', clothMesh, into, clothFor(0), (c) => Math.hypot(c.x, c.z) < 1.1 && c.y < 2.4)
  save(`SM_RelayBeacon${'ABC'[k]}`, out)
  if (k) return
  // The soft shaft over every beacon and the ripple at its foot. uv.x 2 marks the ripple, which has no fade.
  const beam: Sections = new Map(), [, , ripple, shaft] = halo[k]!.children as THREE.Mesh[]
  pour(beam, 'beam', shaft!, into, (i, v, g) => { const uv = g.getAttribute('uv'); v.uv = [0, uv.getY(i)] })
  pour(beam, 'beam', ripple!, into, (_i, v) => { v.uv = [2, 0] })
  save('SM_RelayBeam', beam)
})
