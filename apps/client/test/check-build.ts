import assert from 'node:assert/strict'
import { readFileSync, readdirSync } from 'node:fs'
import { join } from 'node:path'
import { gzipSync } from 'node:zlib'

// The workshop is a runtime dependency. A missing public asset would otherwise
// pass Vite's module check and surface only when the first player tries to join.
const model = readFileSync('dist/models/waystation.glb')
assert.equal(model.toString('ascii', 0, 4), 'glTF')
assert.equal(model.readUInt32LE(4), 2)
assert.equal(model.readUInt32LE(8), model.length)
assert.equal(model.toString('ascii', 16, 20), 'JSON')
const gltf = JSON.parse(model.toString('utf8', 20, 20 + model.readUInt32LE(12)))
assert.ok(gltf.meshes.length > 0 && gltf.images.length > 0, 'Workshop is missing geometry or materials')
for (const resource of [...gltf.buffers, ...gltf.images]) {
  assert.ok(!resource.uri, 'The workshop must include every mesh and texture in its GLB')
}

// Count all shipped files, even optional fonts and sounds that load only on play.
let raw = 0
let compressed = 0
for (const entry of readdirSync('dist', { recursive: true, withFileTypes: true })) {
  if (!entry.isFile()) continue
  const file = readFileSync(join(entry.parentPath, entry.name))
  raw += file.length
  compressed += /\.(ogg|woff2)$/.test(entry.name) ? file.length : gzipSync(file).length
  if (entry.name.endsWith('.js')) {
    assert.ok(!file.includes('calyxSnapshot'), 'The test-only state reader reached production')
    if (!/^(physics|three)-/.test(entry.name)) {
      assert.ok(file.length < 500_000, `${entry.name} exceeds the 500 kB application chunk budget`)
    }
  }
}
const mb = (size: number) => (size / 1e6).toFixed(2) + ' MB'
console.log(`Client files total ${mb(raw)}, about ${mb(compressed)} with gzip.`)
assert.ok(compressed < 10_000_000, 'Initial browser download exceeds 10 MB')
