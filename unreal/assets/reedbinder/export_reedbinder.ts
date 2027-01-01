/**
 * Writes the web client's own Reedbinder out for Unreal. The machine is not remodelled: model.ts builds it on rig.ts
 * exactly as the browser does, and this file repacks the result. New here are the reeds it gathers and the reed beds.
 *
 *   node_modules/.bin/tsx unreal/assets/reedbinder/export_reedbinder.ts        (from game/)
 *
 * export/machine.bin|json  skinned machine in root space (metres, y up). reedbinder_build.py turns it into an FBX
 * export/parity.json       poses solved by rig.ts, which reedbinder_check.py holds the C++ rig to
 * mesh/*.reach             RCH1, the layout reedbinder_import.py reads. Centimetres, z up
 * tex/T_ReedbinderWear.png the same wear noise the browser generates
 */
import * as THREE from 'three'
import { deflateSync } from 'node:zlib'
import { mkdirSync, writeFileSync } from 'node:fs'
import { join } from 'node:path'
import { bar, curve, Forge, lerp, makeRandom, smooth, tube, turned } from '../../../apps/client/src/entities/reedbinder/forge'
import type { Surface, V2, V3 } from '../../../apps/client/src/entities/reedbinder/forge'
import * as M from '../../../apps/client/src/entities/reedbinder/materials'
import { buildReedbinder } from '../../../apps/client/src/entities/reedbinder/model'
import { BONES, LEGS, neutral, Rig } from '../../../apps/client/src/entities/reedbinder/rig'
import type { Pose } from '../../../apps/client/src/entities/reedbinder/rig'

const HERE = import.meta.dirname
for (const d of ['export', 'mesh', 'tex']) mkdirSync(join(HERE, d), { recursive: true })

// ---- shared with ReedbinderMotion.h. reedbinder_check.py compares the joints this produces.
const BED = -95 / 145, REEDS = 3, REACH = 1.9, BEARING = 1.05
const stand = (i: number): V3 => { const a = BEARING + (i - 1) * 0.075, r = REACH + (i === 1 ? 0.05 : 0); return [0.42 + Math.cos(a) * r, 0, Math.sin(a) * r] }

// ------------------------------------------------------------------ the machine
const rig = new Rig(LEGS.map(() => BED))
rig.solve(neutral())
const rest = rig.bones.map((m) => m.clone())
for (let i = 0; i < REEDS; i++) rest.push(new THREE.Matrix4().makeTranslation(...stand(i)))
const parts = [buildReedbinder(rest.slice(0, BONES)).geometry]
{
  // The three reeds it cuts. Each is a bone of its own, standing at the water line, a whole stem long.
  const f = new Forge(rest), random = makeRandom(0x4ee1)
  for (let i = 0; i < REEDS; i++) {
    const b = BONES + i, tall = 1.16 + random() * 0.06
    f.add(b, tube(curve([[0, -0.06, 0], [0.004, 0.4, 0.003], [-0.004, 0.8, 0], [0.006, tall, 0.004]], 9), (t): V2 => [lerp(0.0098, 0.0045, t), lerp(0.0098, 0.0045, t)], 7), i === 1 ? M.REED : M.REED_GREEN)
    for (const y of [0.16, 0.36, 0.7]) f.add(b, bar([0, y, 0], [0, y + 0.014, 0], 0.0118 - y * 0.004, undefined, 8, 0.002), M.REED)
    f.add(b, turned([0.006, tall, 0.004], [0.007, tall + 1, 0.004], [[-0.17, 0.005], [-0.16, 0.0175], [-0.03, 0.0185], [-0.016, 0.006], [0.07, 0.0016]], 9, 0), M.REED_HEAD)
    for (const [q, from, len, bend] of [[0.6, 0.18, 0.62, 0.2], [3.4, 0.34, 0.5, 0.24], [5.1, 0.08, 0.5, 0.16]] as const) {
      const c = Math.cos(q + i), s = Math.sin(q + i), p = (t: number): V3 => [c * bend * t ** 2.2, from + len * t - 0.1 * t ** 3, s * bend * t ** 2.2]
      f.add(b, tube(Array.from({ length: 8 }, (_, k) => p(k / 7)), (t): V2 => [0.0018, 0.0115 * (1 - t) ** 0.7 * (0.5 + 0.5 * smooth(0, 0.2, t)) + 0.0006], 6, 2.2, [c, 0.2, s]), M.REED_GREEN)
    }
  }
  parts.push(f.build().geometry)
}
// Every vertex carries the index of its surface, so the material can look up colour, metal and wear in one table.
const surfaces = Object.entries(M).filter((e): e is [string, Surface] => typeof e[1] === 'object' && 'rough' in e[1])
const traits = surfaces.map(([, s]) => [s.color.r, s.color.g, s.color.b, s.metal, s.rough, s.coat, s.patina]), apart = (a: readonly number[], b: readonly number[]): number => a.reduce((sum, v, i) => sum + Math.abs(v - b[i]!), 0)
traits.forEach((a, i) => traits.forEach((b, j) => { if (i < j && apart(a, b) < 0.03) throw new Error(`${surfaces[i]![0]} and ${surfaces[j]![0]} are too alike to tell apart`) }))
function surfaceOf(seen: readonly number[]): number {
  const id = traits.findIndex((t) => apart(t, seen) < 0.015)
  if (id < 0) throw new Error(`No surface matches ${seen.join(', ')}`)
  return id
}
const position: number[] = [], normal: number[] = [], data: number[] = [], bones: number[] = [], weights: number[] = [], index: number[] = []
for (const g of parts) {
  const a = (n: string): THREE.BufferAttribute => g.getAttribute(n) as THREE.BufferAttribute, p = a('position'), n = a('normal'), c = a('color'), u = a('aSurf').array, v = a('aAge').array, sk = a('skinIndex').array, w = a('skinWeight').array, base = position.length / 3
  for (let i = 0; i < p.count; i++) {
    const id = surfaceOf([c.getX(i), c.getY(i), c.getZ(i), u[i * 4]! / 255, u[i * 4 + 1]! / 255, v[i * 4 + 1]! / 255, v[i * 4 + 2]! / 255])
    position.push(p.getX(i), p.getY(i), p.getZ(i)); normal.push(n.getX(i), n.getY(i), n.getZ(i)); data.push(id, u[i * 4 + 3]! / 255, v[i * 4]! / 255)
    bones.push(sk[i * 4]!, sk[i * 4 + 1]!); weights.push(w[i * 4]! / 255, w[i * 4 + 1]! / 255)
  }
  for (const t of g.getIndex()!.array) index.push(t + base)
}
const frame = (m: THREE.Matrix4): number[] => { const e = m.elements; return [0, 1, 2, 4, 5, 6, 8, 9, 10, 12, 13, 14].map((i) => e[i]!) }
writeFileSync(join(HERE, 'export', 'machine.bin'), Buffer.concat([new Float32Array(position), new Float32Array(normal), new Float32Array(data), new Uint32Array(bones), new Float32Array(weights), new Uint32Array(index)].map((a) => Buffer.from(a.buffer))))
writeFileSync(join(HERE, 'export', 'machine.json'), JSON.stringify({
  vertices: position.length / 3, triangles: index.length / 3, bed: BED, rest: rest.map(frame),
  surfaces: surfaces.map(([name, s]) => ({ name, color: s.color.toArray().map((v) => +v.toFixed(5)), metal: s.metal, rough: s.rough, glow: s.glow, coat: s.coat, patina: s.patina })),
}))
console.log(`machine ${position.length / 3} vertices, ${index.length / 3} triangles, ${rest.length} bones, ${surfaces.length} surfaces`)

// ------------------------------------------------------------------ poses for the C++ rig to match, in FPose order
{
  const random = makeRandom(77), r = (v: number): number => (random() - 0.5) * 2 * v, poses: number[][] = [], solved: number[][][] = []
  for (let i = 0; i < 60; i++) {
    const b = r(1.3), d = 0.5 + random() * 0.8, high = i % 2, p: Pose = i ? {
      x: r(0.03), y: r(0.04), z: r(0.04), pitch: r(0.04), yaw: r(0.06), roll: r(0.04), jx: 0.42 + Math.cos(b) * d, jy: high ? 2.1 + r(0.3) : 0.9 + r(0.2), jz: -Math.sin(b) * d, neckPitch: high ? 1 + r(0.5) : -1.2 + r(0.2), headPitch: r(1.4), headYaw: r(1.2), headRoll: r(1.5),
      open: random() * 0.2, shear: r(0.013), spool: r(3), dancer: r(0.2), swingX: r(0.2), swingZ: r(0.2), tailX: r(0.3), matY: r(0.02), matPitch: r(0.01), matRoll: r(0.01),
    } : neutral()
    rig.solve(p)
    poses.push([p.x, p.y, p.z, p.pitch, p.yaw, p.roll, p.jx, p.jy, p.jz, p.neckPitch, p.headPitch, p.headYaw, p.headRoll, p.open, p.shear, p.spool, p.dancer, p.swingX, p.swingZ, p.tailX, p.matY, p.matPitch, p.matRoll])
    solved.push(rig.bones.map(frame))
  }
  writeFileSync(join(HERE, 'export', 'parity.json'), JSON.stringify({ poses, bones: solved }))
}

// ------------------------------------------------------------------ static pieces, straight into Unreal's axes
interface Vert { p: V3; n: V3; uv: V2; c: readonly [number, number, number, number] }
function save(name: string, section: string, tris: readonly Vert[]): void {
  const n = tris.length, head = Buffer.alloc(24), f = (w: number, get: (v: Vert) => readonly number[]): Buffer => Buffer.from(new Float32Array(tris.flatMap((v) => get(v).slice(0, w))).buffer)
  head.write(section, 0); head.writeUInt32LE(n, 16); head.writeUInt32LE(n / 3, 20)
  // RCH1 stores corners counter-clockwise seen with y mirrored; the importer swaps two for Unreal.
  writeFileSync(join(HERE, 'mesh', `${name}.lod0.reach`), Buffer.concat([Buffer.from('RCH1'), Buffer.from(new Uint32Array([1]).buffer), head, f(3, (v) => v.p), f(3, (v) => v.n), f(2, (v) => v.uv), f(4, (v) => v.c), Buffer.from(new Uint32Array(n).map((_, i) => i).buffer)]))
  console.log(name.padEnd(22), n / 3, 'triangles')
}
const WHITE = [1, 1, 1, 1] as const, UP: V3 = [0, 0, 1]
{
  const q = (x: number, y: number): Vert => ({ p: [x * 50, y * 50, 0], n: UP, uv: [x, y], c: WHITE })
  save('SM_ReedbinderRing', 'ring', [q(-1, -1), q(1, -1), q(1, 1), q(-1, -1), q(1, 1), q(-1, 1)])
  const g = new THREE.IcosahedronGeometry(50, 1), p = g.getAttribute('position')
  save('SM_ReedbinderDrop', 'drop', Array.from({ length: p.count }, (_, i): Vert => { const v = new THREE.Vector3().fromBufferAttribute(p, i), n = v.clone().normalize(); return { p: [v.x, v.y, v.z], n: [n.x, n.y, n.z], uv: [0, 0], c: WHITE } }))
}

/** A clump of reedmace: arching blades round a few brown heads. Vertex colour is sRGB, alpha is how far the wind moves it. */
function bed(name: string, seed: number, blades: number, heads: number, spread: number, tall: number): void {
  const random = makeRandom(seed), out: Vert[] = [], tone = (a: V3, b: V3, t: number, k: number): V3 => [0, 1, 2].map((i) => Math.min(1, lerp(a[i]!, b[i]!, t) * k)) as unknown as V3
  const root = (): readonly [number, number, number] => { const a = random() * Math.PI * 2, r = Math.sqrt(random()) * spread; return [Math.cos(a) * r, Math.sin(a) * r, a] }
  const soft = (x: number, y: number, z: number): V3 => { const l = Math.hypot(x * 0.02, y * 0.02, 1, z * 0); return [x * 0.02 / l, y * 0.02 / l, 1 / l] }
  const quad = (a: Vert, b: Vert, c: Vert, d: Vert): void => { out.push(a, b, c, a, c, d) }
  for (let i = 0; i < blades; i++) {
    const [x, y, a] = root(), h = tall * (0.62 + 0.5 * random()), lean = a + (random() - 0.5) * 1.8, bend = h * (0.12 + 0.34 * random()), w = 1.5 + random() * 0.9, turn = lean + Math.PI / 2 + (random() - 0.5), k = 0.8 + 0.35 * random(), dry = random() < 0.16, fold = random() < 0.2
    const rows = 8, edge = (j: number, s: number): Vert => {
      // Blades start well under the water, which hides their roots at any depth of shallows.
      const t = j / rows, z = -100 + (h + 100) * t, up = Math.max(0, z) / h, out2 = bend * up ** 2.1, sag = fold && up > 0.7 ? (up - 0.7) * h * 0.9 : 0, half = w * (1 - up ** 3) * (0.7 + 0.3 * smooth(0, 0.2, t)) + 0.06
      const px = x + Math.cos(lean) * (out2 + sag * 0.5) + Math.cos(turn) * half * s, py = y + Math.sin(lean) * (out2 + sag * 0.5) + Math.sin(turn) * half * s
      return { p: [px, py, z - sag], n: soft(px, py, z), uv: [s * 0.5 + 0.5, t], c: [...tone(dry ? [0.45, 0.36, 0.17] : [0.15, 0.24, 0.08], dry ? [0.74, 0.62, 0.34] : [0.50, 0.60, 0.21], up, k), up ** 1.6] as unknown as Vert['c'] }
    }
    for (let j = 0; j < rows; j++) quad(edge(j, -1), edge(j, 1), edge(j + 1, 1), edge(j + 1, -1))
  }
  for (let i = 0; i < heads; i++) {
    const [x, y, a] = root(), h = tall * (0.92 + 0.3 * random()), lean = 4 + random() * 9, sides = 6, k = 0.85 + 0.3 * random()
    const ring = (z: number, r: number, c: V3): ((q: number) => Vert) => (q) => { const s = (q % sides) / sides * Math.PI * 2, up = Math.max(0, z) / h, px = x + Math.cos(a) * lean * up * up + Math.cos(s) * r, py = y + Math.sin(a) * lean * up * up + Math.sin(s) * r; return { p: [px, py, z], n: [Math.cos(s) * 0.7, Math.sin(s) * 0.7, 0.71], uv: [q / sides, up], c: [...tone(c, c, 0, k), up ** 1.6] as unknown as Vert['c'] } }
    const stem: V3 = [0.42, 0.45, 0.20], brown: V3 = [0.33, 0.19, 0.10], pale: V3 = [0.70, 0.60, 0.36], rows = [ring(-100, 0.85, stem), ring(h * 0.45, 0.75, stem), ring(h - 17, 0.6, stem), ring(h - 16.5, 1.75, brown), ring(h - 2, 1.85, brown), ring(h - 0.5, 0.5, brown), ring(h + 9, 0.12, pale)]
    for (let j = 0; j + 1 < rows.length; j++) for (let q = 0; q < sides; q++) quad(rows[j]!(q), rows[j]!(q + 1), rows[j + 1]!(q + 1), rows[j + 1]!(q))
  }
  save(name, 'plant', out)
}
bed('SM_ReedbinderBedA', 0x1b5d, 46, 9, 38, 168)
bed('SM_ReedbinderBedB', 0x77a1, 30, 4, 27, 118)

// ------------------------------------------------------------------ the browser's wear map: R soft grain, G fine crackle
{
  const wear = M.createReedbinderMaterial(), shader = { uniforms: {} as Record<string, { value: unknown }>, vertexShader: '', fragmentShader: '' }
  for (const c of ['common', 'project_vertex']) shader.vertexShader += `#include <${c}>\n`
  for (const c of ['common', 'color_fragment', 'roughnessmap_fragment', 'metalnessmap_fragment', 'normal_fragment_maps', 'emissivemap_fragment', 'lights_fragment_end', 'opaque_fragment']) shader.fragmentShader += `#include <${c}>\n`
  ;(wear.material.onBeforeCompile as unknown as (s: typeof shader) => void)(shader)
  const { data: src, width: size } = (shader.uniforms.uWear!.value as THREE.DataTexture).image as { data: Uint8Array; width: number }
  const table2 = Array.from({ length: 256 }, (_, n) => { let c = n; for (let k = 0; k < 8; k++) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1; return c >>> 0 })
  const chunk = (type: string, body: Buffer): Buffer => { const b = Buffer.concat([Buffer.from(type), body]); let c = 0xffffffff; for (const x of b) c = table2[(c ^ x) & 255]! ^ (c >>> 8); const o = Buffer.alloc(b.length + 8); o.writeUInt32BE(body.length, 0); b.copy(o, 4); o.writeUInt32BE((c ^ 0xffffffff) >>> 0, b.length + 4); return o }
  const head = Buffer.alloc(13); head.writeUInt32BE(size, 0); head.writeUInt32BE(size, 4); head.set([8, 2, 0, 0, 0], 8)
  const raw = Buffer.alloc(size * (size * 3 + 1)); for (let y = 0; y < size; y++) for (let x = 0; x < size; x++) { const o = y * (size * 3 + 1) + 1 + x * 3, i = (y * size + x) * 2; raw[o] = src[i]!; raw[o + 1] = src[i + 1]! }
  writeFileSync(join(HERE, 'tex', 'T_ReedbinderWear.png'), Buffer.concat([Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]), chunk('IHDR', head), chunk('IDAT', deflateSync(raw, { level: 9 })), chunk('IEND', Buffer.alloc(0))]))
}
