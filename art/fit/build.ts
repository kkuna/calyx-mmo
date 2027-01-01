// Rebuilds the local fitting reference from the live Seeker source. See README.md.
//   node --import tsx art/fit/build.ts [--head <candidate.glb> | --head proxy] [--out <folder>]
import { spawnSync } from 'node:child_process'
import { existsSync, mkdirSync, readFileSync, rmSync, writeFileSync } from 'node:fs'
import { join, relative, resolve } from 'node:path'
import { parseArgs } from 'node:util'
import * as THREE from 'three'
import { GLTFLoader } from 'three/addons/loaders/GLTFLoader.js'
import { buildBelt } from '../../apps/client/src/entities/seeker/belt'
import { TAU, TORSO, onTorso } from '../../apps/client/src/entities/seeker/body'
import { buildChest } from '../../apps/client/src/entities/seeker/chest'
import { buildCloak } from '../../apps/client/src/entities/seeker/cloak'
import { SeekerCloth } from '../../apps/client/src/entities/seeker/cloth'
import { buildEyes } from '../../apps/client/src/entities/seeker/eyes'
import { buildFinery } from '../../apps/client/src/entities/seeker/finery'
import { SkinnedMeshBuilder, mix, type V3 } from '../../apps/client/src/entities/seeker/geometry'
import { ELBOW, FOREARM_X, WRIST, buildGloves, vambraceRadius } from '../../apps/client/src/entities/seeker/gloves'
import { SKULL, buildHeadgear, onWrap } from '../../apps/client/src/entities/seeker/head'
import { buildLegs } from '../../apps/client/src/entities/seeker/legs'
import { buildSeekerBody } from '../../apps/client/src/entities/seeker/model'
import { OXBLOOD } from '../../apps/client/src/entities/seeker/palette'
import { bindHead } from '../../apps/client/src/entities/seeker/sculpt'
import { buildShield } from '../../apps/client/src/entities/seeker/shield'
import { ARROW_AT, B, BOW_AT, BOW_TILT, EYE, SHIELD_AT, SPEAR_AT, bindPosition, bowPoint, createRig } from '../../apps/client/src/entities/seeker/skeleton'
import { buildSpear } from '../../apps/client/src/entities/seeker/spear'
import { buildBlade, buildBow } from '../../apps/client/src/entities/seeker/weapons'

const ROOT = resolve(import.meta.dirname, '../..')
const BLENDER = process.env.BLENDER ?? 'C:/Program Files/Blender Foundation/Blender 5.3/blender.exe'
const { values } = parseArgs({ options: { head: { type: 'string' }, out: { type: 'string' } } })
const OUT = values.out ? resolve(values.out) : join(ROOT, '.artifacts/fit')
const shipped = join(ROOT, 'apps/client/public/models/seeker-head.glb')
const headFile = values.head === 'proxy' ? undefined : values.head ? resolve(values.head) : existsSync(shipped) ? shipped : undefined

mkdirSync(OUT, { recursive: true })

/* ------------------------------------------------------------------ meshes, in the game's bind pose */

const pack = (a: Float32Array | Uint32Array): string => Buffer.from(a.buffer, a.byteOffset, a.byteLength).toString('base64')

function floats(g: THREE.BufferGeometry, name: string): string | undefined {
  const a = g.getAttribute(name)
  if (!a) return undefined
  const out = new Float32Array(a.count * a.itemSize)
  for (let i = 0; i < a.count; i++) for (let c = 0; c < a.itemSize; c++) out[i * a.itemSize + c] = a.getComponent(i, c)
  return pack(out)
}

interface Look { tint?: number; image?: string }
const meshes: object[] = []
function put(name: string, group: string, g: THREE.BufferGeometry, look: Look = {}, start = 0, count = g.index!.count): void {
  meshes.push({
    name, group, ...look, index: pack(Uint32Array.from(g.index!.array.slice(start, start + count))),
    position: floats(g, 'position'), normal: floats(g, 'normal'), color: floats(g, 'color'), uv: look.image && floats(g, 'uv'),
    skinIndex: floats(g, 'skinIndex'), skinWeight: floats(g, 'skinWeight'),
  })
}

/** Reads the shipped GLB without its images, which Node cannot decode, and hangs it on the rig with the game's own code. */
async function readHead(path: string): Promise<{ geometry: THREE.BufferGeometry; image: string }> {
  const file = readFileSync(path), size = file.readUInt32LE(12), blob = file.subarray(20 + size)
  const gltf = JSON.parse(file.toString('utf8', 20, 20 + size))
  const material = gltf.materials[gltf.meshes[0].primitives[0].material]
  const texture = gltf.textures[material.pbrMetallicRoughness.baseColorTexture.index]
  const source = gltf.images[texture.extensions?.EXT_texture_webp?.source ?? texture.source]
  const view = gltf.bufferViews[source.bufferView], from = 8 + (view.byteOffset ?? 0)
  const image = join(OUT, `head-color.${source.mimeType.split('/')[1]}`)
  writeFileSync(image, blob.subarray(from, from + view.byteLength))

  for (const key of ['materials', 'textures', 'images', 'samplers']) delete gltf[key]
  for (const mesh of gltf.meshes) for (const part of mesh.primitives) delete part.material
  for (const key of ['extensionsUsed', 'extensionsRequired']) gltf[key] = gltf[key]?.filter((name: string) => name !== 'EXT_texture_webp')
  let json = Buffer.from(JSON.stringify(gltf))
  json = Buffer.concat([json, Buffer.alloc(-json.length & 3, ' ')])
  const top = Buffer.from(file.subarray(0, 20))
  top.writeUInt32LE(20 + json.length + blob.length, 8)
  top.writeUInt32LE(json.length, 12)
  const { scene } = await new GLTFLoader().parseAsync(Uint8Array.from(Buffer.concat([top, json, blob])).buffer, '')
  const found: THREE.Mesh[] = []
  scene.updateMatrixWorld(true)
  scene.traverse((o) => { if (o instanceof THREE.Mesh) found.push(o) })
  // The game uses the geometry as stored, so a transform on the node would be lost there.
  if (found.length !== 1 || !found[0]!.matrixWorld.equals(new THREE.Matrix4())) throw new Error('The head GLB must hold one mesh with its transform applied')
  return { geometry: bindHead(found[0]!.geometry), image }
}

const head = headFile ? await readHead(headFile) : undefined
if (head) {
  put('head', 'Body', head.geometry, { image: head.image })
  // The game draws the iris in a shader. Here each ring of the globe takes the colour it would show.
  const eyes = buildEyes(), local = eyes.getAttribute('aEye'), color = new Float32Array(local.count * 4)
  for (let i = 0; i < local.count; i++) {
    const r = Math.hypot(local.getX(i), local.getY(i))
    color.set(r < 0.15 ? [0.003, 0.003, 0.003, 1] : r < 0.43 ? [0.085, 0.05, 0.02, 1] : r < 0.48 ? [0.02, 0.014, 0.008, 1] : [0.36, 0.31, 0.27, 1], i * 4)
  }
  eyes.setAttribute('color', new THREE.BufferAttribute(color, 4))
  put('eyes', 'Body', eyes)
}

// Cut the game's own body mesh back into its slots. Whatever comes before the headgear is the person, and a piece
// this list does not know yet keeps its place as "extra".
const slots: ReadonlyArray<readonly [string, (b: SkinnedMeshBuilder) => void]> = [
  ['headgear', buildHeadgear], ['chest', buildChest], ['gloves', buildGloves], ['legs', buildLegs],
  ['scarf', buildCloak], ['bow', buildBow], ['blade', buildBlade], ['belt', buildBelt],
  ['spear', buildSpear], ['shield', buildShield],
]
const body = buildSeekerBody(head !== undefined), total = body.index!.count
const corner = (g: THREE.BufferGeometry, i: number): THREE.Vector3 => new THREE.Vector3().fromBufferAttribute(g.getAttribute('position'), g.index!.getX(i))
let cut = 0, extras = 0
const rest = (end: number): void => {
  if (end > cut) put(cut === 0 ? (head ? 'hair' : 'head') : `extra ${++extras}`, cut === 0 ? 'Body' : 'Outfit', body, {}, cut, end - cut)
}
for (const [name, build] of slots) {
  const b = new SkinnedMeshBuilder()
  build(b)
  const alone = b.build(), count = alone.index!.count, samples = Array.from({ length: 60 }, (_, k) => Math.floor((k / 60) * count))
  const want = samples.map((i) => corner(alone, i))
  let start = cut
  while (start + count <= total && !samples.every((i, k) => corner(body, start + i).distanceTo(want[k]!) < 1e-5)) start += 3
  if (start + count > total) throw new Error(`Slot "${name}" is missing or out of order in model.ts: update the list here`)
  rest(start)
  put(name, 'Outfit', body, {}, start, count)
  cut = start + count
}
rest(total)

const { bones } = createRig()
bones[B.hips]!.updateMatrixWorld(true)
const cloth = new SeekerCloth(), still = { x: 0, y: 0, z: 0, yaw: 0, groundY: 0, slopeX: 0, slopeZ: 0, speed: 0, time: 0, roll: 0 }
for (let i = 0; i < 180; i++) cloth.update(bones, { ...still, time: i / 60 }, 1 / 60)
put('cloth', 'Outfit', cloth.geometry, { tint: OXBLOOD })

const finery = buildFinery(new Float32Array(0))
for (const [name, crown] of [['crown', true], ['guards', false]] as const) {
  finery.wear(crown, !crown)
  put(`worn ${name}`, 'Examples', finery.geometry, {}, finery.geometry.drawRange.start, finery.geometry.drawRange.count)
}

/* ------------------------------------------------------------------------------- mounts and guides */

type Bone = keyof typeof B
const at = (bone: Bone): V3 => bindPosition(B[bone])
const between = (a: Bone, b: Bone, t: number): V3 => at(a).map((v, i) => mix(v, at(b)[i]!, t)) as V3
const FRONT: V3 = [0, 0, -1], BACK: V3 = [0, 0, 1], UP: V3 = [0, 1, 0]
/** Along the bow, which every stowed weapon lies parallel to. */
const ALONG: V3 = [-Math.sin(BOW_TILT), Math.cos(BOW_TILT), 0]
const SKIN = head ? ['head', 'hair'] : ['head']
const WORN = ['chest', 'gloves', 'legs', 'belt']

/** `over`: slide the mount along `out` until it rests on these meshes. Without it the point is exact. */
interface Mount { name: string; bone: Bone; at: V3; out: V3; up: V3; over?: string[] }
const mounts: Mount[] = [
  { name: 'helm', bone: 'head', at: SKULL.at, out: FRONT, up: UP },
  { name: 'brow', bone: 'head', at: onWrap(-TAU / 4, 0, 0), out: FRONT, up: UP, over: SKIN },
  { name: 'chest', bone: 'chest', at: between('chest', 'neck', 0.4), out: FRONT, up: UP, over: WORN },
  { name: 'back', bone: 'chest', at: between('chest', 'neck', 0.4), out: BACK, up: UP, over: WORN },
  // The bow's own frame: up runs along the bow, +X to the riser, and the origin lies on the string.
  { name: 'bow', bone: 'pack', at: BOW_AT, out: FRONT, up: ALONG },
  // Each of these is the exact point its weapon turns about: nock, middle of the grip, middle of the plate.
  { name: 'arrow', bone: 'arrow', at: bowPoint(...ARROW_AT), out: BACK, up: ALONG },
  { name: 'spear', bone: 'spear', at: bowPoint(...SPEAR_AT), out: BACK, up: ALONG },
  { name: 'shield', bone: 'shield', at: bowPoint(...SHIELD_AT), out: BACK, up: ALONG },
  { name: 'belt front', bone: 'hips', at: at('hips'), out: FRONT, up: UP, over: WORN },
  { name: 'belt back', bone: 'hips', at: at('hips'), out: BACK, up: UP, over: WORN },
]
const hulls: { name: string; bones: Bone[] }[] = [
  { name: 'head', bones: ['head'] }, { name: 'torso', bones: ['spine', 'chest', 'clavL', 'clavR'] }, { name: 'hips', bones: ['hips'] },
]
const ring = (point: (t: number) => V3): V3[] => Array.from({ length: 48 }, (_, i) => point((i / 48) * TAU))
const rings = (from: number, to: number, count: number, point: (t: number, y: number) => V3): V3[][] =>
  Array.from({ length: count }, (_, i) => ring((t) => point(t, mix(from, to, i / (count - 1)))))
const guides: { name: string; bone: Bone; rings: V3[][] }[] = [
  {
    name: 'skull', bone: 'head', rings: rings(-0.96, 0.96, 9, (t, k) => {
      const r = Math.sqrt(1 - k * k), [x, y, z] = SKULL.at
      return [x + Math.cos(t) * SKULL.r[0] * r, y + SKULL.r[1] * k, z + Math.sin(t) * SKULL.r[2] * r]
    }),
  },
  { name: 'brow line', bone: 'head', rings: [ring((t) => onWrap(t, 0, 0))] },
  { name: 'torso', bone: 'chest', rings: rings(TORSO[0]![0]!, TORSO.at(-1)![0]!, 14, (t, y) => onTorso(t, y)) },
]
for (const [s, x] of [['L', -1], ['R', 1]] as const) {
  const side: V3 = [x, 0, 0]
  mounts.push(
    { name: `ear.${s}`, bone: 'head', at: SKULL.at, out: side, up: UP, over: SKIN },
    { name: `shoulder.${s}`, bone: `arm${s}`, at: at(`arm${s}`), out: side, up: UP, over: WORN },
    { name: `elbow.${s}`, bone: `fore${s}`, at: at(`fore${s}`), out: BACK, up: UP, over: WORN },
    { name: `guard.${s}`, bone: `fore${s}`, at: between(`fore${s}`, `hand${s}`, 0.5), out: side, up: UP, over: WORN },
    { name: `palm.${s}`, bone: `hand${s}`, at: between(`hand${s}`, `finger${s}`, 0.75), out: [-x, 0, 0], up: UP, over: ['gloves'] },
    { name: `hip.${s}`, bone: 'hips', at: at('hips'), out: side, up: UP, over: ['chest', 'legs', 'belt'] },
    { name: `knee.${s}`, bone: `shin${s}`, at: at(`shin${s}`), out: FRONT, up: UP, over: WORN },
    { name: `shin.${s}`, bone: `shin${s}`, at: between(`shin${s}`, `foot${s}`, 0.5), out: FRONT, up: UP, over: WORN },
  )
  hulls.push(
    { name: `upper arm.${s}`, bones: [`arm${s}`] }, { name: `forearm.${s}`, bones: [`fore${s}`] },
    { name: `hand.${s}`, bones: [`hand${s}`, `finger${s}`, `fingertip${s}`, `thumb${s}`] },
    { name: `thigh.${s}`, bones: [`thigh${s}`] }, { name: `shin.${s}`, bones: [`shin${s}`] }, { name: `boot.${s}`, bones: [`foot${s}`, `toe${s}`] },
  )
  guides.push({
    name: `bracer.${s}`, bone: `fore${s}`, rings: rings(WRIST, ELBOW, 7, (t, y) => {
      const [rx, rz] = vambraceRadius(y)
      return [x * FOREARM_X + Math.cos(t) * rx, y, Math.sin(t) * rz]
    }),
  })
}

const source = headFile ? relative(ROOT, headFile).replaceAll('\\', '/') : 'modelled proxy'
/** `at`: where the joint is modelled. `worn`: where the standing Seeker carries it, which for the head is lower. */
const joints = bones.map((bone, i) => ({
  name: bone.name, parent: bone.parent instanceof THREE.Bone ? bone.parent.name : null, at: bindPosition(i),
  worn: new THREE.Vector3().setFromMatrixPosition(bone.matrixWorld).toArray(),
}))
const data = join(OUT, 'seeker.json')
writeFileSync(data, JSON.stringify({ head: source, sculpted: head !== undefined, eye: EYE, skull: SKULL, skin: [...SKIN, ...WORN], joints, meshes, mounts, hulls, guides }))

const run = spawnSync(BLENDER, [
  '--background', '--quiet', '--factory-startup', '--disable-autoexec', '--offline-mode', '--python-exit-code', '1',
  '--python', join(import.meta.dirname, 'blend.py'), '--', data,
], { stdio: 'inherit' })
rmSync(data)
if (run.error) throw new Error(`Could not start Blender at ${BLENDER}. Set BLENDER to its path.`, { cause: run.error })
if (run.status !== 0) throw new Error('Blender did not finish the fitting reference')
