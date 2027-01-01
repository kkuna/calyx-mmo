/**
 * Writes the Sower out for Unreal: one rigid mesh per moving part.
 *
 *   node_modules/.bin/tsx unreal/assets/sower/export_sower.ts        (from game/, about 2 seconds)
 *
 * sower.json  parts with offset, counts and bounds, and the joints that SowerMotion.h must agree with
 * sower.bin   per vertex 18 floats: position, normal, colour (sRGB + occlusion), metal rough, glow edge, glaze patina, soil spare.
 *             then uint32 corners. Centimetres in the part's own frame, in Unreal's axes: X forward, Y right, Z up.
 */
import * as THREE from 'three'
import { writeFileSync } from 'node:fs'
import { join } from 'node:path'
import { makeRandom, smooth } from '../../../apps/client/src/entities/reedbinder/forge'
import { ANKLE, buildSower, DRUM_R, FOOT_F, FOOT_R, HIP, NAMES, PIVOT, restPose, SHANK_F, SHANK_R, SHOULDER, SPRING, UPPER_F, UPPER_R } from './sower_model'

const HERE = import.meta.dirname
const srgb = (v: number): number => { const x = Math.min(1, Math.max(0, v)); return x <= 0.0031308 ? x * 12.92 : 1.055 * x ** (1 / 2.4) - 0.055 }
const { geometry } = buildSower(), rest = restPose(), index = geometry.index!.array, at = (k: string): THREE.BufferAttribute => geometry.getAttribute(k) as THREE.BufferAttribute
const P = at('position'), N = at('normal'), C = at('color'), SURF = at('aSurf'), AGE = at('aAge'), SKIN = at('skinIndex')
const groups = new Map<number, number[]>()
for (let i = 0; i < index.length; i += 3) { const b = SKIN.getX(index[i]!); if (!groups.has(b)) groups.set(b, []); groups.get(b)!.push(index[i]!, index[i + 1]!, index[i + 2]!) }

const chunks: Buffer[] = [], parts: Record<string, { offset: number; vertices: number; triangles: number; min: number[]; max: number[] }> = {}
let offset = 0, total = 0
const write = (name: string, rows: number[], corners: number[]): void => {
  const lo = [1e9, 1e9, 1e9], hi = [-1e9, -1e9, -1e9]
  for (let i = 0; i < rows.length; i += 18) for (let a = 0; a < 3; a++) { lo[a] = Math.min(lo[a]!, rows[i + a]!); hi[a] = Math.max(hi[a]!, rows[i + a]!) }
  parts[name] = { offset, vertices: rows.length / 18, triangles: corners.length / 3, min: lo.map((x) => +x.toFixed(3)), max: hi.map((x) => +x.toFixed(3)) }
  for (const a of [new Float32Array(rows), new Uint32Array(corners)]) { const b = Buffer.from(a.buffer); chunks.push(b); offset += b.length }
  console.log(name.padEnd(9), String(corners.length / 3).padStart(6), 'triangles  cm', lo.map(Math.round).join(' '), '..', hi.map(Math.round).join(' '))
}
/** One mesh serves both sides or all four legs where the model has only one. */
const title = (name: string): string => name.replace(/^(Spring|Hoof)FL$/, '$1').replace(/^(Shank[FR])L$/, '$1')
for (const [bone, tris] of [...groups].sort(([a], [b]) => a - b)) {
  const name = NAMES[bone]!, back = rest[bone]!.clone().invert(), turn = new THREE.Matrix3().setFromMatrix4(back), made = new Map<number, number>(), rows: number[] = [], corners: number[] = [], p = new THREE.Vector3(), n = new THREE.Vector3()
  for (const v of tris) {
    if (!made.has(v)) {
      made.set(v, made.size); p.fromBufferAttribute(P, v)
      // Earth: on the feet, the share points and the tips of the reeds, by height above the field.
      const soil = name === 'Plow' ? smooth(0.86, 0.56, p.y) : name.startsWith('Comb') ? smooth(0.3, 0.02, p.y) * 0.8 : smooth(0.62, 0, p.y)
      p.applyMatrix4(back).multiplyScalar(100); n.fromBufferAttribute(N, v).applyMatrix3(turn).normalize()
      rows.push(p.x, p.z, p.y, n.x, n.z, n.y, srgb(C.getX(v)), srgb(C.getY(v)), srgb(C.getZ(v)), AGE.getX(v), SURF.getX(v), SURF.getY(v), SURF.getZ(v), SURF.getW(v), AGE.getY(v), AGE.getZ(v), soil, 0)
    }
    corners.push(made.get(v)!) // swapping two axes turns the corners round, which is the order Unreal wants
  }
  write(title(name), rows, corners); total += corners.length / 3
}
{
  // Falling seed. Every grain sits at the origin and the shader throws it: metal rough glow edge carry four random numbers.
  const random = makeRandom(0x5eed), rows: number[] = [], corners: number[] = []
  for (let i = 0; i < 44; i++) {
    const k = rows.length / 18, r = [random(), random(), random(), i / 44]
    for (const d of [[1, 0, 0], [-1, 0, 0], [0, 1, 0], [0, -1, 0], [0, 0, 1], [0, 0, -1]]) rows.push(d[0]! * 1.5, d[1]! * 0.8, d[2]! * 0.8, ...d, srgb(0.77), srgb(0.43), srgb(0.066), 1, ...r, 0, 0, 0, 0)
    for (const [a, b, c] of [[0, 2, 4], [2, 1, 4], [1, 3, 4], [3, 0, 4], [2, 0, 5], [1, 2, 5], [3, 1, 5], [0, 3, 5]]) corners.push(k + a!, k + c!, k + b!)
  }
  // Two specks widen the culling bounds to the whole fall.
  for (const q of [[-140, -60, 0], [20, 60, 110]]) { const k = rows.length / 18; for (const d of [0, 0.01, 0.02]) rows.push(q[0]! + d, q[1]! + d * d, q[2]!, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, -1, 0, 0, 0, 0); corners.push(k, k + 1, k + 2) }
  write('Seeds', rows, corners)
}
writeFileSync(join(HERE, 'sower.bin'), Buffer.concat(chunks))
const cm = (p: readonly number[]): number[] => [p[0]!, p[2]!, p[1]!].map((x) => +(x * 100).toFixed(3))
writeFileSync(join(HERE, 'sower.json'), JSON.stringify({ triangles: total, joints: { ...Object.fromEntries(Object.entries(PIVOT).map(([k, p]) => [k, cm(p)])), Shoulder: cm(SHOULDER), Hip: cm(HIP) },
  lengths: { UpperF: UPPER_F * 100, UpperR: UPPER_R * 100, ShankF: SHANK_F * 100, ShankR: SHANK_R * 100, Spring: SPRING * 100, Ankle: ANKLE * 100, FootF: FOOT_F * 100, FootR: FOOT_R * 100, DrumR: DRUM_R * 100 },
  // Each part as it stands at rest: the directions its own X, Y and Z point, then where it sits. The check compares the rig with these.
  rest: Object.fromEntries(NAMES.map((name, b) => { const e = rest[b]!.elements, axis = (k: number): number[] => [e[k]!, e[k + 2]!, e[k + 1]!].map((x) => +x.toFixed(5)); return [name, [...axis(0), ...axis(8), ...axis(4), ...axis(12).map((x) => +(x * 100).toFixed(3))]] })),
  parts }, null, 1))
console.log(total, 'triangles in', Object.keys(parts).length, 'meshes')
