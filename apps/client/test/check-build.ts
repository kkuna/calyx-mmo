import assert from 'node:assert/strict'
import { readFileSync, readdirSync } from 'node:fs'
import { join } from 'node:path'
import { gzipSync } from 'node:zlib'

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
