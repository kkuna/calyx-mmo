// Decodes the Tripo export and welds and thins it to a size Blender can edit quickly.
// node art/seeker/reduce.mjs <head-meshopt.glb> <out folder>
import { mkdirSync, readFileSync, writeFileSync } from 'node:fs'
import { join } from 'node:path'
import { MeshoptDecoder } from 'three/examples/jsm/libs/meshopt_decoder.module.js'
import { MeshoptSimplifier } from 'three/examples/jsm/libs/meshopt_simplifier.module.js'

const [source, out] = process.argv.slice(2)
mkdirSync(out, { recursive: true })
await MeshoptDecoder.ready
await MeshoptSimplifier.ready

const file = readFileSync(source)
const size = file.readUInt32LE(12)
const gltf = JSON.parse(file.toString('utf8', 20, 20 + size))
const blob = file.subarray(28 + size)
const view = (i) => {
  const v = gltf.bufferViews[i], packed = v.extensions?.EXT_meshopt_compression
  if (!packed) return blob.subarray(v.byteOffset ?? 0, (v.byteOffset ?? 0) + v.byteLength)
  const data = new Uint8Array(packed.count * packed.byteStride), from = packed.byteOffset ?? 0
  MeshoptDecoder.decodeGltfBuffer(data, packed.count, packed.byteStride, blob.subarray(from, from + packed.byteLength), packed.mode, packed.filter)
  return data
}
gltf.images.forEach((image, i) => {
  writeFileSync(join(out, ['color', 'orm', 'normal'][i] + (image.mimeType === 'image/png' ? '.png' : '.jpg')), view(image.bufferView))
})
const part = gltf.meshes[0].primitives[0]
const array = (Kind, i) => { const d = view(gltf.accessors[i].bufferView); return new Kind(d.slice().buffer) }
const position = array(Float32Array, part.attributes.POSITION)
const uv = array(Float32Array, part.attributes.TEXCOORD_0)
const index = array(Uint32Array, part.indices)
writeFileSync(join(out, 'full.position'), position)
writeFileSync(join(out, 'full.uv'), uv)
writeFileSync(join(out, 'full.index'), index)

// Texture seams split vertices; the shape itself has none, so join them before thinning.
const ids = new Map(), points = [], sheet = [], remap = new Uint32Array(position.length / 3)
for (let i = 0; i < remap.length; i++) {
  const key = `${position[i * 3].toFixed(5)},${position[i * 3 + 1].toFixed(5)},${position[i * 3 + 2].toFixed(5)}`
  let id = ids.get(key)
  if (id === undefined) { ids.set(key, id = ids.size); points.push(position[i * 3], position[i * 3 + 1], position[i * 3 + 2]); sheet.push(uv[i * 2], uv[i * 2 + 1]) }
  remap[i] = id
}
const welded = new Float32Array(points)
const [thin, error] = MeshoptSimplifier.simplify(index.map((i) => remap[i]), welded, 3, 420_000 * 3, 1)
const used = new Map(), kept = [], keptUv = []
const compact = thin.map((i) => {
  let id = used.get(i)
  if (id === undefined) { used.set(i, id = used.size); kept.push(welded[i * 3], welded[i * 3 + 1], welded[i * 3 + 2]); keptUv.push(sheet[i * 2], sheet[i * 2 + 1]) }
  return id
})
writeFileSync(join(out, 'mid.position'), new Float32Array(kept))
writeFileSync(join(out, 'mid.uv'), new Float32Array(keptUv))
writeFileSync(join(out, 'mid.index'), compact)
console.log({ source: index.length / 3, welded: ids.size, mid: compact.length / 3, vertices: used.size, error })
