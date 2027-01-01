/**
 * Builds the Bellow-Bull for Unreal. Run from game/, after `python scripts/bull_check.py --rest` in game/unreal:
 *
 *   node_modules/.bin/tsx unreal/assets/bull/export_bull.ts
 *
 * export/bull.lod0..2.bin and bull.json: three skinned meshes in root space, metres, y up. bull_build.py turns them into FBX.
 */
import * as THREE from 'three'
import { readFileSync, writeFileSync } from 'node:fs'
import { join } from 'node:path'
import type { Surface } from '../../../apps/client/src/entities/reedbinder/forge'
import { BONES, buildBull, HEATS, HIDES, SURFACES } from './model'

const OUT = join(import.meta.dirname, 'export'), rest = JSON.parse(readFileSync(join(OUT, 'rest.json'), 'utf8')) as number[][]
if (rest.length !== BONES) throw new Error(`rest.json has ${rest.length} bones, the model has ${BONES}`)
/** Unreal's frame (x, y right, z up, centimetres, left-handed) as one in (x, up, left), metres. */
const mats = rest.map((r) => { const v = (i: number, s = 1): THREE.Vector3 => new THREE.Vector3(r[i]! * s, r[i + 2]! * s, -r[i + 1]! * s); return new THREE.Matrix4().makeBasis(v(0), v(6), v(3, -1)).setPosition(v(9, 0.01)) })
mats.forEach((m, i) => { if (Math.abs(m.determinant() - 1) > 1e-3) throw new Error(`bone ${i} is not a rotation`) })

const traits = SURFACES.map(([, s]: readonly [string, Surface]) => [s.color.r, s.color.g, s.color.b, s.metal, s.rough, s.coat, s.patina]), apart = (a: readonly number[], b: readonly number[]): number => a.reduce((sum, v, i) => sum + Math.abs(v - b[i]!), 0)
traits.forEach((a, i) => traits.forEach((b, j) => { if (i < j && apart(a, b) < 0.03) throw new Error(`${SURFACES[i]![0]} and ${SURFACES[j]![0]} are too alike to tell apart`) }))
const only = process.argv[2] === 'quick' ? [0] as const : [0, 1, 2] as const
const lods = only.map((level) => {
  const g = buildBull(mats, level).geometry, a = (n: string): THREE.BufferAttribute => g.getAttribute(n) as THREE.BufferAttribute, p = a('position'), n = a('normal'), c = a('color'), u = a('aSurf').array, v = a('aAge').array, sk = a('skinIndex').array, w = a('skinWeight').array
  const data: number[] = [], bones: number[] = [], weights: number[] = [], index = g.getIndex()!.array
  for (let i = 0; i < p.array.length; i++) if (!Number.isFinite(p.array[i]!) || !Number.isFinite(n.array[i]!)) throw new Error(`lod${level}: a vertex of bone ${sk[Math.floor(i / 3) * 4]} is not a number`)
  for (let i = 0; i < p.count; i++) {
    const seen = [c.getX(i), c.getY(i), c.getZ(i), u[i * 4]! / 255, u[i * 4 + 1]! / 255, v[i * 4 + 1]! / 255, v[i * 4 + 2]! / 255], id = traits.findIndex((t) => apart(t, seen) < 0.015)
    if (id < 0) throw new Error(`No surface matches ${seen.join(', ')}`)
    data.push(id, u[i * 4 + 3]! / 255, v[i * 4]! / 255); bones.push(sk[i * 4]!, sk[i * 4 + 1]!); weights.push(w[i * 4]! / 255, w[i * 4 + 1]! / 255)
  }
  writeFileSync(join(OUT, `bull.lod${level}.bin`), Buffer.concat([new Float32Array(p.array), new Float32Array(n.array), new Float32Array(data), new Uint32Array(bones), new Float32Array(weights), new Uint32Array(index)].map((b) => Buffer.from(b.buffer))))
  g.computeBoundingBox(); const b = g.boundingBox!, size = (k: 'x' | 'y' | 'z'): string => `${(b.min[k] * 100).toFixed(0)}..${(b.max[k] * 100).toFixed(0)}`
  const per = new Map<number, number>(); for (let i = 0; i < index.length; i += 3) { const k = bones[index[i]! * 2]!; per.set(k, (per.get(k) ?? 0) + 1) }
  console.log(`lod${level}: ${p.count} vertices, ${index.length / 3} triangles, long ${size('x')}, wide ${size('z')}, tall ${size('y')} cm`)
  if (process.argv[2] === 'quick') console.log([...per].sort((x, y) => y[1] - x[1]).slice(0, 14).map(([k, t]) => `${k}:${t}`).join(' '))
  return { vertices: p.count, triangles: index.length / 3 }
})
writeFileSync(join(OUT, 'bull.json'), JSON.stringify({ lods, rest, hides: HIDES, heats: HEATS, surfaces: SURFACES.map(([name, s]) => ({ name, color: s.color.toArray().map((v) => +v.toFixed(5)), metal: s.metal, rough: s.rough, glow: s.glow, coat: s.coat, patina: s.patina })) }))
