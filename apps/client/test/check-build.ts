import assert from 'node:assert/strict'
import { readFileSync, readdirSync } from 'node:fs'
import { join } from 'node:path'
import { gzipSync } from 'node:zlib'

// Public assets bypass Vite's module checks. Fail the build if either model is
// missing, corrupted or relies on an external mesh or texture.
for (const name of ['waystation', 'seeker-head']) {
  const model = readFileSync(`dist/models/${name}.glb`)
  assert.equal(model.toString('ascii', 0, 4), 'glTF', name)
  assert.equal(model.readUInt32LE(4), 2, name)
  assert.equal(model.readUInt32LE(8), model.length, name)
  assert.equal(model.toString('ascii', 16, 20), 'JSON', name)
  const gltf = JSON.parse(model.toString('utf8', 20, 20 + model.readUInt32LE(12)))
  assert.ok(gltf.meshes?.length && gltf.images?.length, `${name} is missing geometry or materials`)
  for (const resource of [...gltf.buffers, ...gltf.images]) {
    assert.ok(!resource.uri, `${name} must include every mesh and texture in its GLB`)
  }
  if (name === 'seeker-head') {
    const material = gltf.materials[gltf.meshes[0].primitives[0].material]
    assert.ok(material.pbrMetallicRoughness.baseColorTexture, 'The Seeker needs a colour map')
    assert.ok(material.normalTexture, 'The Seeker needs a normal map')
  }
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
