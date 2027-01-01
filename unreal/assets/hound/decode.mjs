// Turns the Tripo Studio meshopt GLB into a plain GLB Blender can open. Keeps quantized attributes and the original images.
// node assets/hound/decode.mjs <in.glb> <out.glb>   (uses the meshopt decoder already installed with three)
import { readFileSync, writeFileSync } from 'node:fs'
import { createRequire } from 'node:module'
import { pathToFileURL } from 'node:url'
const load = createRequire(new URL('../../../apps/client/package.json', import.meta.url))
const { MeshoptDecoder } = await import(pathToFileURL(load.resolve('three/examples/jsm/libs/meshopt_decoder.module.js')))
await MeshoptDecoder.ready
const [source, out] = process.argv.slice(2)
const file = readFileSync(source), size = file.readUInt32LE(12)
const gltf = JSON.parse(file.toString('utf8', 20, 20 + size)), blob = file.subarray(28 + size)
const chunks = []; let at = 0
gltf.bufferViews = gltf.bufferViews.map((v) => {
  const p = v.extensions?.EXT_meshopt_compression
  let data = blob.subarray(v.byteOffset ?? 0, (v.byteOffset ?? 0) + v.byteLength)
  if (p) {
    data = new Uint8Array(p.count * p.byteStride)
    MeshoptDecoder.decodeGltfBuffer(data, p.count, p.byteStride, blob.subarray(p.byteOffset ?? 0, (p.byteOffset ?? 0) + p.byteLength), p.mode, p.filter)
  }
  const view = { buffer: 0, byteOffset: at, byteLength: data.length }
  if (v.target) view.target = v.target
  if (p?.mode === 'ATTRIBUTES') view.byteStride = p.byteStride
  const pad = (4 - (data.length % 4)) % 4
  chunks.push(data, new Uint8Array(pad)); at += data.length + pad
  return view
})
gltf.buffers = [{ byteLength: at }]
for (const k of ['extensionsUsed', 'extensionsRequired']) gltf[k] = (gltf[k] ?? []).filter((e) => e !== 'EXT_meshopt_compression')
let json = Buffer.from(JSON.stringify(gltf)); json = Buffer.concat([json, Buffer.alloc((4 - (json.length % 4)) % 4, 32)])
const head = Buffer.alloc(20), mid = Buffer.alloc(8)
head.write('glTF'); head.writeUInt32LE(2, 4); head.writeUInt32LE(28 + json.length + at, 8); head.writeUInt32LE(json.length, 12); head.write('JSON', 16)
mid.writeUInt32LE(at, 0); mid.write('BIN\0', 4)
writeFileSync(out, Buffer.concat([head, json, mid, ...chunks]))
console.log(JSON.stringify({ out, bytes: 28 + json.length + at, images: gltf.images?.map((i) => i.mimeType), materials: gltf.materials }))
