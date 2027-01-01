// Inspect local GLB geometry without decoding multi-million-triangle source models.
import { closeSync, fstatSync, openSync, readSync } from 'node:fs'
import { basename } from 'node:path'

function readMetadata(path) {
  const fd = openSync(path, 'r')
  try {
    const bytes = fstatSync(fd).size
    const h = Buffer.alloc(20)
    if (readSync(fd, h) !== 20 || h.toString('ascii', 0, 4) !== 'glTF' ||
        h.readUInt32LE(4) !== 2 || h.readUInt32LE(8) !== bytes || h.toString('ascii', 16, 20) !== 'JSON') {
      throw new Error('Expected a complete glTF 2.0 binary model')
    }
    const length = h.readUInt32LE(12)
    if (length > bytes - 20) throw new Error('Truncated metadata')
    const json = Buffer.alloc(length)
    if (readSync(fd, json) !== length) throw new Error('Incomplete metadata')
    return { bytes, gltf: JSON.parse(json.toString('utf8')) }
  } finally {
    closeSync(fd)
  }
}

const files = process.argv.slice(2)
if (!files.length) {
  console.error('Usage: node art/inspect.mjs <source.glb> [game.glb …]')
  process.exitCode = 1
}
for (const path of files) {
  const { bytes, gltf } = readMetadata(path)
  const parts = (gltf.meshes ?? []).flatMap(mesh => mesh.primitives)
  const attrs = new Set(parts.map(p => p.attributes.POSITION))
  const count = i => gltf.accessors[i].count
  let triangles = 0
  for (const part of parts) {
    const mode = part.mode ?? 4
    const n = count(part.indices ?? part.attributes.POSITION)
    if (mode === 4) triangles += Math.floor(n / 3)
    if (mode === 5 || mode === 6) triangles += Math.max(0, n - 2)
  }
  // Stored geometry, counted once per mesh. Instancing and LOD affect what is drawn.
  const positions = Array.from(attrs).reduce((sum, i) => sum + count(i), 0)
  const imageBytes = (gltf.images ?? []).reduce((sum, image) =>
    sum + (gltf.bufferViews?.[image.bufferView]?.byteLength ?? 0), 0)
  console.log(JSON.stringify({
    file: basename(path), bytes, positions, triangles, primitives: parts.length,
    materials: gltf.materials?.length ?? 0, images: gltf.images?.length ?? 0, embeddedImageBytes: imageBytes,
    skins: gltf.skins?.length ?? 0, extensions: gltf.extensionsUsed ?? [],
  }))
}
