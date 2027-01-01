// Thins each cut part with meshoptimizer. It keeps a subset of the original vertices, so normals and UVs stay exact.
// node assets/hound/simplify.mjs <work folder>   reads simplify.json: [{name, vertices, indices, target}]
import { readFileSync, writeFileSync } from 'node:fs'
import { join } from 'node:path'
import { pathToFileURL } from 'node:url'
const root = new URL('../../../node_modules/meshoptimizer/meshopt_simplifier.js', import.meta.url)
const { MeshoptSimplifier } = await import(pathToFileURL((await import('node:url')).fileURLToPath(root)))
await MeshoptSimplifier.ready
const dir = process.argv[2]
for (const p of JSON.parse(readFileSync(join(dir, 'simplify.json')))) {
  const raw = readFileSync(join(dir, p.name + '.hi')), f = new Float32Array(raw.buffer.slice(raw.byteOffset, raw.byteOffset + p.vertices * 32))
  const index = new Uint32Array(raw.buffer.slice(raw.byteOffset + p.vertices * 32, raw.byteOffset + raw.length))
  const pos = new Float32Array(p.vertices * 3), attr = new Float32Array(p.vertices * 5)
  for (let i = 0; i < p.vertices; i++) { pos.set(f.subarray(i * 8, i * 8 + 3), i * 3); attr.set(f.subarray(i * 8 + 3, i * 8 + 8), i * 5) }
  const [out, error] = MeshoptSimplifier.simplifyWithAttributes(index, pos, 3, attr, 5, [0.6, 0.6, 0.6, 1.5, 1.5], null, p.target * 3, 0.02, [])
  writeFileSync(join(dir, p.name + '.lo'), out)
  console.log(`${p.name} ${index.length / 3} -> ${out.length / 3} error ${error.toFixed(5)}`)
}
