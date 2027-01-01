// Downloads the captures the gaits are made from and checks them against known hashes.
// Usage: node art/locomotion/fetch.mjs [folder]
import { createHash } from 'node:crypto'
import { existsSync, mkdirSync, readFileSync, writeFileSync } from 'node:fs'
import { join } from 'node:path'

const folder = process.argv[2] ?? '.artifacts/locomotion/cmu/bvh'
const SOURCE = 'https://raw.githubusercontent.com/una-dinosauria/cmu-mocap/09a07f54f3bbb58797325f009282d0b2048a2871/data'
const FILES = {
  '09_01': '90641ccca814b9d8d59f63576a548bb5612477364462d142a9f741268fbe3b78',
  '09_05': 'd2841178b030656661f8e05810487c269563ce2e7cf03799c0129fbf02d935e5',
  '09_06': 'd6470e7caad38c7a687ea84bf147077c7c07c41ac8c8d6126039976f50f6baf7',
  '16_21': 'fa1ac84e2efca453c4cd002b0d908f1e6c1fab4aa237898ac3ee5c80efdddd0e',
  '16_22': 'ad0f1cd8fb4c1d41adabd8c62128b3cdd7362eb99ec45c13ab1eb1befb552553',
  '16_35': 'd20d54a9ccebd7aaf4aa6c4d7662c4905d47009401895de216a914edecf287be',
  '16_36': 'bc99c89352df21f9fed601b4529f430e364c174b6e87527144b6143e04005caf',
  '16_45': '6c179f799f3b2f766ce41cf962caaae08d9342ce73fc32fbc15648bf6589e872',
  '16_46': '3cb60c5b83b15a8ad51e8911e2566d0cdd8dfe4186bdbbe237c19ab97d36bb35',
  '16_47': '2138c2e46a95052a437a71b1bff5680fb490636c989556576b0533754ee61cf6',
  '16_58': 'd687532ff3671fa853fd3a13f2bcff4d254cd800b8f6d7fc8e3e7cd44b32b079',
  '35_17': '50c6469efea1edbba0f7acd46b1fa72e0b74b78e1698aa1b441990bd2a78d730',
  '35_24': '71a7811857caf22c8ae8bb700521a0b3aac350d4173185933ca7c95ad15ce081',
  '127_07': '96e71a06d88239571262fb8df3fda3dfb006f72ee50b57b86c8ae52b877269e2',
  '127_08': 'd8ccef37dc249cb59375a00fa0fa1d148bb980a9f51209d56d053b85d06f62d0',
}

mkdirSync(folder, { recursive: true })
for (const [id, expected] of Object.entries(FILES)) {
  const path = join(folder, `${id}.bvh`)
  let data = existsSync(path) ? readFileSync(path) : undefined
  if (!data) {
    const response = await fetch(`${SOURCE}/${id.split('_')[0].padStart(3, '0')}/${id}.bvh`, { signal: AbortSignal.timeout(60_000) })
    if (!response.ok) throw new Error(`${id}: HTTP ${response.status}`)
    data = Buffer.from(await response.arrayBuffer())
  }
  const hash = createHash('sha256').update(data).digest('hex')
  if (hash !== expected) throw new Error(`${id}: unexpected contents (${hash})`)
  writeFileSync(path, data)
  console.log(`${id}.bvh ok`)
}
