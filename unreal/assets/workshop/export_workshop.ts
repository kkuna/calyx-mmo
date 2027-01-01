/**
 * Writes the web client's weaver workshop out for Unreal. Nothing is remodelled: the GLB is unpacked as it ships, and
 * the terrace, stair, walls and ivy are cut from the ruins that apps/client/src/world/masonry.ts builds.
 *
 *   node_modules/.bin/tsx unreal/assets/workshop/export_workshop.ts        (from game/, after scripts/workshop_bake.py)
 *
 * mesh/*.reach  RCH1, the layout the other importers read: position, normal, uv, colour (sRGB + alpha), triangles.
 *               Centimetres from the centre of the terrace floor. Web +X is -Y here, web +Z is +X, web +Y is +Z.
 * src/*.webp    the five maps exactly as stored in the GLB. scripts/workshop_textures.py turns them into PNG.
 */
import * as THREE from 'three'
import { mkdirSync, readFileSync, rmSync, writeFileSync } from 'node:fs'
import { join } from 'node:path'
import { buildArena } from '../../../packages/shared/src/arena'
import { makeNoiseTexture, Scope, SUN } from '../../../apps/client/src/world/kit'
import { buildRuins } from '../../../apps/client/src/world/masonry'

const HERE = import.meta.dirname
const site = JSON.parse(readFileSync(join(HERE, 'site.json'), 'utf8')) as { floor: number[]; ground: Record<'DrumGround' | 'StoneGroundA' | 'StoneGroundB' | 'StoneGroundC', number> }
type V3 = [number, number, number]
interface Vert { p: V3; n: V3; uv: [number, number]; c: [number, number, number, number] }
const srgb = (v: number): number => { const x = Math.min(1, Math.max(0, v)); return x <= 0.0031308 ? x * 12.92 : 1.055 * x ** (1 / 2.4) - 0.055 }

for (const d of ['mesh', 'src']) { rmSync(join(HERE, d), { recursive: true, force: true }); mkdirSync(join(HERE, d), { recursive: true }) }

/** One section. Corners arrive counter-clockwise in web space, three to a triangle; equal ones are shared. */
function save(name: string, key: string, corners: Vert[]): void {
  const seen = new Map<string, number>(), verts: Vert[] = [], index: number[] = []
  for (const v of corners) {
    const id = [...v.p.map((x) => x.toFixed(5)), ...v.n.map((x) => x.toFixed(3)), ...v.uv.map((x) => x.toFixed(6)), ...v.c.map((x) => x.toFixed(4))].join()
    let at = seen.get(id)
    if (at === undefined) { at = verts.length; seen.set(id, at); verts.push(v) }
    index.push(at)
  }
  const tris: number[] = []
  // The axes mirror the winding. RCH1 stores counter-clockwise corners, and the importer swaps two for Unreal.
  for (let i = 0; i < index.length; i += 3) { const [a, b, c] = [index[i]!, index[i + 1]!, index[i + 2]!]; if (a !== b && b !== c && a !== c) tris.push(a, c, b) }
  const n = verts.length, head = Buffer.alloc(32), lo = [1e9, 1e9, 1e9], hi = [-1e9, -1e9, -1e9]
  head.write('RCH1', 0); head.writeUInt32LE(1, 4); head.write(key, 8); head.writeUInt32LE(n, 24); head.writeUInt32LE(tris.length / 3, 28)
  const p = new Float32Array(n * 3), m = new Float32Array(n * 3), uv = new Float32Array(n * 2), c = new Float32Array(n * 4)
  verts.forEach((v, i) => {
    p.set([v.p[2] * 100, -v.p[0] * 100, v.p[1] * 100], i * 3); m.set([v.n[2], -v.n[0], v.n[1]], i * 3); uv.set(v.uv, i * 2); c.set(v.c, i * 4)
    for (let a = 0; a < 3; a++) { lo[a] = Math.min(lo[a]!, p[i * 3 + a]!); hi[a] = Math.max(hi[a]!, p[i * 3 + a]!) }
  })
  writeFileSync(join(HERE, 'mesh', `${name}.lod0.reach`), Buffer.concat([head, ...[p, m, uv, c, new Uint32Array(tris)].map((a) => Buffer.from(a.buffer))]))
  console.log(name.padEnd(18), String(tris.length / 3).padStart(6), 'triangles', String(n).padStart(6), 'vertices  cm', lo.map(Math.round).join(' '), '..', hi.map(Math.round).join(' '))
}

// ------------------------------------------------------------------ the shade, loom and bench, straight from the GLB
{
  const file = readFileSync(join(HERE, '../../../apps/client/public/models/waystation.glb')), size = file.readUInt32LE(12), bin = file.subarray(28 + size)
  const gltf = JSON.parse(file.toString('utf8', 20, 20 + size))
  const KIND = { 5120: [1, (b: Buffer, o: number) => b.readInt8(o), 127], 5121: [1, (b: Buffer, o: number) => b.readUInt8(o), 255], 5123: [2, (b: Buffer, o: number) => b.readUInt16LE(o), 65535], 5126: [4, (b: Buffer, o: number) => b.readFloatLE(o), 1] } as const
  const read = (i: number): number[][] => {
    const a = gltf.accessors[i], view = gltf.bufferViews[a.bufferView], [bytes, get, top] = KIND[a.componentType as keyof typeof KIND], width = { SCALAR: 1, VEC2: 2, VEC3: 3, VEC4: 4 }[a.type as 'SCALAR']
    const from = (view.byteOffset ?? 0) + (a.byteOffset ?? 0), stride = view.byteStride ?? bytes * width
    return Array.from({ length: a.count }, (_, k) => Array.from({ length: width }, (_, j) => { const v = get(bin, from + k * stride + j * bytes); return a.normalized ? Math.max(-1, v / top) : v }))
  }
  for (const node of gltf.nodes) {
    if (node.translation || node.rotation || node.scale || node.matrix) throw new Error(`${node.name} is no longer placed at the origin`)
    const { attributes: a, indices } = gltf.meshes[node.mesh].primitives[0], p = read(a.POSITION), n = read(a.NORMAL), uv = read(a.TEXCOORD_0), c = read(a.COLOR_0), cloth = node.name === 'waystation-cloth'
    save(cloth ? 'SM_WorkshopCloth' : 'SM_WorkshopFrame', cloth ? 'cloth' : 'frame', read(indices).map(([i]) => {
      const l = Math.hypot(...n[i!]!), d = c[i!]!
      return { p: p[i!] as V3, n: n[i!]!.map((x) => x / l) as V3, uv: uv[i!] as [number, number], c: [srgb(d[0]!), srgb(d[1]!), srgb(d[2]!), 1] }
    }))
  }
  for (const image of gltf.images) { const v = gltf.bufferViews[image.bufferView]; writeFileSync(join(HERE, 'src', `${image.name}.webp`), bin.subarray(v.byteOffset, v.byteOffset + v.byteLength)) }
}

// ------------------------------------------------------------------ the stonework, cut from the ruins
const noise = makeNoiseTexture(), { layout } = buildArena(), scope = new Scope(), w = layout.waystation
buildRuins(scope, { uTime: { value: 0 }, uNoise: { value: noise }, uSun: { value: SUN.clone() } }, layout)
scope.root.updateMatrixWorld(true)
const home = new THREE.Matrix4().makeRotationY(w.yaw).setPosition(w.x, w.y, w.z).invert()
/** The pieces buildWaystation lays, in its own frame. Loose ones are lowered or raised onto the meadow here. */
interface Piece { name: string; x: number; z: number; y0: number; y1: number; hx: number; hz: number; turn: number; lift: number; found: number }
const pieces: Piece[] = [], spot = new THREE.Vector3(), rest = (ground: number, foot: number): number => (ground - site.floor[2]!) / 100 - foot
for (const s of layout.stones) {
  spot.set(s.x, s.y, s.z).applyMatrix4(home)
  if (Math.hypot(spot.x, spot.z) > 6) continue
  const tread = s.style === 'block' && s.hx < 0.3, loose = s.style === 'block' && !tread && spot.y < 0, foot = spot.y - s.hy + 0.45
  const ground = !loose ? 0 : spot.x < 0 ? site.ground.StoneGroundC : spot.z < 2 ? site.ground.StoneGroundA : site.ground.StoneGroundB
  pieces.push({ name: tread ? 'tread' : loose ? 'loose' : s.hx > 2 ? 'terrace' : 'wall', x: spot.x, z: spot.z, y0: spot.y - s.hy, y1: spot.y + s.hy, hx: s.hx, hz: s.hz, turn: s.yaw - w.yaw, lift: loose ? rest(ground, foot) : 0, found: 0 })
}
for (const c of layout.columns) {
  spot.set(c.x, c.y, c.z).applyMatrix4(home)
  if (Math.hypot(spot.x, spot.z) > 6) continue
  const drum = spot.x < -4
  pieces.push({ name: drum ? 'drum' : 'column', x: spot.x, z: spot.z, y0: spot.y - c.halfHeight, y1: spot.y + c.halfHeight, hx: c.radius, hz: c.radius, turn: 0, lift: drum ? rest(site.ground.DrumGround, spot.y - 0.2) : 0, found: 0 })
}
if (pieces.length !== 15) throw new Error(`arena.ts lays ${pieces.length} workshop pieces, not 15: update this file and the tables in WeaverWorkshop.cpp`)
/** How far a point lies outside a piece. Negative inside, so nested pieces sort by depth. */
const outside = (q: Piece, x: number, y: number, z: number): number => {
  const c = Math.cos(q.turn), s = Math.sin(q.turn), dx = x - q.x, dz = z - q.z
  return Math.max(Math.abs(c * dx - s * dz) - q.hx, Math.abs(s * dx + c * dz) - q.hz, q.y0 - y, y - q.y1)
}
function gather(mesh: string, reach: number, make: (i: number, v: Vert, g: THREE.BufferGeometry) => void): { at: Piece; tri: Vert[] }[] {
  const source = scope.root.getObjectByName(mesh) as THREE.Mesh | undefined
  if (!source) throw new Error(`The web client no longer builds "${mesh}"`)
  const g = source.geometry, pos = g.getAttribute('position'), nor = g.getAttribute('normal'), index = g.getIndex(), count = index ? index.count : pos.count, m = new THREE.Matrix4().multiplyMatrices(home, source.matrixWorld), out: { at: Piece; tri: Vert[] }[] = []
  for (let i = 0; i < count; i += 3) {
    const tri = [0, 1, 2].map((j): Vert => {
      const q = index ? index.getX(i + j) : i + j, p = new THREE.Vector3().fromBufferAttribute(pos, q).applyMatrix4(m), n = new THREE.Vector3().fromBufferAttribute(nor, q).transformDirection(m), col = g.getAttribute('color')
      const v: Vert = { p: [p.x, p.y, p.z], n: [n.x, n.y, n.z], uv: [0, 0], c: [srgb(col.getX(q)), srgb(col.getY(q)), srgb(col.getZ(q)), 1] }
      make(q, v, g); return v
    })
    const [x, y, z] = [0, 1, 2].map((a) => (tri[0]!.p[a]! + tri[1]!.p[a]! + tri[2]!.p[a]!) / 3) as V3
    if (Math.hypot(x, z) > 7) continue
    // A tread belongs to the stair even where it touches the terrace, so the terrace only takes what is left.
    let at: Piece | undefined, best = reach
    for (const q of pieces) { const d = outside(q, x, y, z) + (q.name === 'terrace' ? 0.02 : 0); if (d < best) { best = d; at = q } }
    if (at) { at.found++; out.push({ at, tri }) }
  }
  return out
}
const settle = ({ at, tri }: { at: Piece; tri: Vert[] }): Vert[] => tri.map((v) => ({ ...v, p: [v.p[0], v.p[1] + at.lift, v.p[2]] }))
// uv carries what the aged stone reads: damp from the ground, and the piece's own grain.
const ruins = gather('ruins', 0.1, (i, v, g) => { const a = g.getAttribute('age'); v.uv = [a.getX(i), a.getY(i)] }), stone = ruins.flatMap(settle)
for (const q of pieces) console.log(' ', q.name.padEnd(8), q.x.toFixed(2).padStart(6), q.z.toFixed(2).padStart(6), ' top', (q.y1 + q.lift).toFixed(2).padStart(6), String(q.found).padStart(6), 'triangles')
if (pieces.some((q) => !q.found)) throw new Error('a stone has no geometry')
// The meadow lies a little lower than the web's, so the stair needs one more step: the second tread again, turned end for end.
const treads = pieces.filter((q) => q.name === 'tread').sort((a, b) => b.x - a.x), run = treads[0]!.x - treads[1]!.x, rise = treads[0]!.y1 - treads[1]!.y1
if (treads.length !== 4 || Math.abs(run - 0.44) > 1e-3 || Math.abs(rise - 0.3) > 1e-3) throw new Error('the web stair has changed: update Climb in WeaverWorkshop.cpp')
for (const { at, tri } of ruins) if (at === treads[1]) stone.push(...[tri[0]!, tri[2]!, tri[1]!].map((v): Vert => ({ ...v, p: [v.p[0] - 3 * run, v.p[1] - 3 * rise, 2 * at.z - v.p[2]], n: [v.n[0], v.n[1], -v.n[2]], uv: [Math.min(1, v.uv[0] + 0.3), (v.uv[1] + 0.37) % 1] })))
save('SM_WorkshopStone', 'stone', stone)
save('SM_WorkshopVines', 'vine', gather('creepers', 0.45, (i, v, g) => { v.c[3] = Math.min(1, g.getAttribute('flex').getX(i) ** 2) }).flatMap(settle))
scope.dispose()
