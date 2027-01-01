import assert from 'node:assert/strict'
import { readFileSync } from 'node:fs'
import test from 'node:test'
import { BufferAttribute, BufferGeometry, DataTexture, Group, Scene, ShaderLib, SkinnedMesh, Vector3, type Material, type MeshStandardMaterial, type Object3D } from 'three'
import { createSeeker, type SeekerPose } from '../src/entities/Seeker'
import { applyIdentity, identityDye, prepareIdentities } from '../src/entities/seeker/identity'
import { reshape } from '../src/entities/seeker/identity/face'
import { FACES, LIMIT, STYLES, traitsOf, type Face, type Feature } from '../src/entities/seeker/identity/traits'
import { bindHead } from '../src/entities/seeker/sculpt'
import { B, EYE, EYE_RADIUS } from '../src/entities/seeker/skeleton'

/* ------------------------------------------------ the sculpt, as it ships */

const file = readFileSync(new URL('../public/models/seeker-head.glb', import.meta.url))
const jsonSize = file.readUInt32LE(12)
const gltf = JSON.parse(file.toString('utf8', 20, 20 + jsonSize))
const bytes = file.subarray(28 + jsonSize), primitive = gltf.meshes[0].primitives[0]

function read(index: number): BufferAttribute {
  const accessor = gltf.accessors[index], view = gltf.bufferViews[accessor.bufferView]
  const [size, get, most] = ({
    5126: [4, (o: number) => bytes.readFloatLE(o), 1], 5125: [4, (o: number) => bytes.readUInt32LE(o), 1], 5123: [2, (o: number) => bytes.readUInt16LE(o), 65535],
    5122: [2, (o: number) => bytes.readInt16LE(o), 32767], 5121: [1, (o: number) => bytes.readUInt8(o), 255], 5120: [1, (o: number) => bytes.readInt8(o), 127],
  } as Record<number, [number, (o: number) => number, number]>)[accessor.componentType]!
  const width = ({ SCALAR: 1, VEC2: 2, VEC3: 3, VEC4: 4 } as Record<string, number>)[accessor.type]!
  const stride = view.byteStride ?? size * width, start = (view.byteOffset ?? 0) + (accessor.byteOffset ?? 0)
  const out = new Float32Array(accessor.count * width)
  for (let i = 0; i < accessor.count; i++) for (let k = 0; k < width; k++) out[i * width + k] = get(start + i * stride + k * size) / (accessor.normalized ? most : 1)
  return new BufferAttribute(out, width)
}

const sculpt = new BufferGeometry()
for (const [name, source] of Object.entries({ position: 'POSITION', normal: 'NORMAL', uv: 'TEXCOORD_0', _lid: '_LID', _shade: '_SHADE' })) sculpt.setAttribute(name, read(primitive.attributes[source]))
sculpt.setIndex(Array.from(read(primitive.indices).array))
bindHead(sculpt)
const position = sculpt.getAttribute('position'), weights = sculpt.getAttribute('skinWeight')

const scene = new Scene()
const hero = createSeeker(scene, { geometry: sculpt, map: new DataTexture(), normalMap: new DataTexture() })
const mesh = (root: Object3D, name: string) => root.getObjectByName(name) as SkinnedMesh<BufferGeometry, MeshStandardMaterial>
const standing: SeekerPose = { x: 0, y: 0, z: 0, yaw: 0, speed: 0, verticalSpeed: 0, grounded: true, roll: -1, groundY: 0, visibility: 1 }

/* ----------------------------------------------------------------- choice */

const PARTIES = [['Mira', 'Tarin', 'Nell'], ['Alice', 'Bram', 'Cora']] as const
const gap = (a: Face, b: Face): number => Math.hypot(...(Object.keys(LIMIT) as Feature[]).map((k) => a[k] - b[k]))

test('a name is the same person on every machine and every visit', () => {
  assert.deepEqual(traitsOf('Mira'), traitsOf('Mira'))
  for (const spelling of ['mira', ' Mira ', 'MIRA', 'Ｍｉｒａ']) {
    assert.deepEqual(traitsOf(spelling), traitsOf('Mira'))
    assert.equal(identityDye(spelling), identityDye('Mira'))
  }
  // Pinned, so a later edit cannot quietly turn friends into strangers.
  const { style, skin, hair } = traitsOf('Mira')
  assert.deepEqual({ style, skin, hair, dye: identityDye('Mira') }, { style: 'half', skin: 0xb5835c, hair: 0x1d1817, dye: 0x52445a })
})

test('the people in a party look nothing like each other', () => {
  for (const party of PARTIES) {
    const all = party.map((name) => traitsOf(name))
    for (const k of ['style', 'skin', 'hair'] as const) assert.equal(new Set(all.map((t) => t[k])).size, 3, `${party.join()} ${k}`)
    assert.equal(new Set(party.map(identityDye)).size, 3)
    for (let i = 0; i < 3; i++) assert.ok(gap(all[i]!.face, all[(i + 1) % 3]!.face) > 2.2, `${party[i]}`)
  }
  assert.equal(new Set(PARTIES.flat().map((name) => traitsOf(name).style)).size, 6)
  // In a crowd everything gets used, and nobody is anybody's double.
  const crowd = Array.from({ length: 400 }, (_, i) => traitsOf(`Seeker ${i}`))
  assert.equal(new Set(crowd.map((t) => t.style)).size, STYLES.length)
  let doubles = 0
  for (let i = 0; i < crowd.length; i++) for (let k = i + 1; k < crowd.length; k++) {
    const a = crowd[i]!, b = crowd[k]!
    if (a.style === b.style && a.skin === b.skin && a.hair === b.hair && gap(a.face, b.face) < 1.2) doubles++
  }
  assert.ok(doubles / (200 * 399) < 0.002, `${doubles}`)
})

/* ---------------------------------------------------------------- anatomy */

/** Every whole face, and every face pushed as far as anybody's own variation takes it. */
const faces: Face[] = [...FACES]
for (const face of FACES) for (const way of [-1, 1]) {
  faces.push(Object.fromEntries((Object.keys(LIMIT) as Feature[]).map((k, i) => [k, Math.max(-1, Math.min(1, face[k] + (i % 2 ? way : -way) * 0.22))])) as Face)
}
const moved = (face: Face, x: number, y: number, z: number, lid = 0): Vector3 => {
  const out = new Float64Array(3)
  reshape(face, x, y, z, lid, out, 0)
  return new Vector3(...out)
}

test('no face folds, tears or leaves the kit it is worn with', () => {
  const H = 2e-4
  for (const face of faces) {
    for (let i = 0; i < position.count; i += 3) {
      const x = position.getX(i), y = position.getY(i), z = position.getZ(i), at = moved(face, x, y, z), shift = at.distanceTo(new Vector3(x, y, z))
      assert.ok(shift < 0.013, `${shift}`)
      // Wrap, hair, nape and collar sit where they always did.
      if (y > 1.722 || y < 1.505 || z > 0.03) assert.equal(shift, 0)
      if (shift === 0) continue
      const a = moved(face, x + H, y, z).sub(at), b = moved(face, x, y + H, z).sub(at), c = moved(face, x, y, z + H).sub(at)
      const volume = a.dot(b.cross(c)) / H ** 3
      assert.ok(volume > 0.2 && volume < 3.2, `${volume} at ${[x, y, z]}`)
    }
  }
})

test('both halves of a face mirror each other', () => {
  for (const face of FACES) for (const [x, y, z] of [[0.05, 1.6, -0.05], [0.018, 1.631, -0.095], [0.04, 1.694, -0.083], [0.03, 1.56, -0.07]] as const) {
    const right = moved(face, x, y, z), left = moved(face, -x, y, z)
    assert.ok(Math.abs(right.x + left.x) < 1e-9 && Math.abs(right.y - left.y) < 1e-9 && Math.abs(right.z - left.z) < 1e-9)
  }
})

test('lids stay on the eye they belong to, open and shut', () => {
  const X = new Vector3(1, 0, 0), eye = new Vector3(...EYE), blink = (-37 * Math.PI) / 180
  const near: number[] = []
  for (let i = 0; i < position.count; i++) if (Math.hypot(position.getX(i) - EYE[0], position.getY(i) - EYE[1], position.getZ(i) - EYE[2]) < 0.019 && position.getZ(i) < EYE[2] - 0.004) near.push(i)
  const closest = (face: Face, shut: number): number => {
    const size = 1 + face.eyeSize * LIMIT.eyeSize, centre = eye.clone().setX(EYE[0] + face.eyeGap * LIMIT.eyeGap)
    return Math.min(...near.map((i) => {
      const lid = weights.getZ(i)
      // Measured against a globe of its own size, so every face can be held to the sculpt's fit.
      return moved(face, position.getX(i), position.getY(i), position.getZ(i), lid).sub(eye).applyAxisAngle(X, blink * lid * shut).add(eye).distanceTo(centre) / size
    }))
  }
  const plain = Object.fromEntries(Object.keys(LIMIT).map((k) => [k, 0])) as Face
  assert.ok(near.length > 100)
  for (const shut of [0, 1]) for (const face of faces) {
    const room = closest(face, shut)
    assert.ok(room > Math.min(EYE_RADIUS - 0.0016, closest(plain, shut) - 0.0006), `${room}`)
  }
})

/* ------------------------------------------------------------ on a Seeker */

test('without a name the Seeker is left exactly as made', () => {
  const twin = hero.twin(scene), head = mesh(twin.root, 'SeekerHead'), { geometry, material } = head, { version } = material
  for (const name of ['', '   ']) applyIdentity(twin.root, name)()
  assert.ok(head.geometry === geometry && material.version === version)
  assert.equal(mesh(twin.root, 'SeekerHair'), undefined)
  assert.equal(identityDye(''), 0x80352c)
  twin.dispose()
  assert.doesNotThrow(() => applyIdentity(new Group(), 'Mira')())
})

test('a person is put on and taken off without touching what Seekers share', () => {
  const before = Float32Array.from(position.array)
  const twin = hero.twin(scene), other = hero.twin(scene)
  const head = mesh(twin.root, 'SeekerHead'), body = mesh(twin.root, 'SeekerBody'), shared = head.geometry, bone = head.skeleton.bones[B.eyeR]!, x = bone.position.x
  const keys = [head, body].map((m) => m.material.customProgramCacheKey())
  const undo = applyIdentity(twin.root, 'Nell')
  const own = head.geometry
  assert.notEqual(own, shared)
  assert.equal(mesh(other.root, 'SeekerHead').geometry, shared)
  // Only shape is their own; whichever version of the head is being shown, theirs is the same one.
  assert.ok(own.index === shared.index && own.getAttribute('uv') === shared.getAttribute('uv') && own.getAttribute('skinWeight') === shared.getAttribute('skinWeight'))
  shared.setDrawRange(6, 9)
  assert.deepEqual(own.drawRange, { start: 6, count: 9 })
  const normal = own.getAttribute('normal')
  for (let i = 0; i < normal.count; i += 50) assert.ok(Math.abs(Math.hypot(normal.getX(i), normal.getY(i), normal.getZ(i)) - 1) < 0.02)
  assert.ok(body.customDepthMaterial && mesh(twin.root, 'SeekerHair').material === body.material)

  // Changing name in place swaps one person for another.
  const again = applyIdentity(twin.root, 'Bram')
  assert.equal(body.children.filter((child) => child.name === 'SeekerHair').length, 1)
  undo()
  assert.notEqual(head.geometry, shared)
  // Freeing theirs must not free buffers that everyone else is drawn from.
  let freed: BufferGeometry | undefined
  const last = head.geometry
  last.addEventListener('dispose', ({ target }) => { freed = (target as BufferGeometry).clone() })
  again()
  again()
  assert.deepEqual(Object.keys(freed!.attributes).sort(), ['aRest', 'normal', 'position'])
  assert.equal(freed!.index, null)
  assert.equal(head.geometry, shared)
  assert.ok(Math.abs(bone.position.x - x) < 1e-12 && Math.abs(bone.scale.x - 1) < 1e-12)
  assert.equal(body.customDepthMaterial, undefined)
  assert.equal(mesh(twin.root, 'SeekerHair'), undefined)
  assert.deepEqual([head, body].map((m) => m.material.customProgramCacheKey()), keys)
  assert.deepEqual(Float32Array.from(position.array), before)

  const late = applyIdentity(twin.root, 'Cora')
  twin.dispose()
  assert.doesNotThrow(late)
  other.dispose()
})

test('the authoritative guest name keeps your face and wool in sync with a friend’s view', () => {
  const local = hero.twin(scene), remote = hero.twin(scene)
  const face = (who: typeof local) => mesh(who.root, 'SeekerHead').geometry
  const cloth = (who: typeof local) => {
    const shader = { uniforms: {} as Record<string, { value: { toArray(): number[] } }>, vertexShader: '', fragmentShader: '' }
    mesh(who.root, 'SeekerCloak').material.onBeforeCompile(shader as never, null as never)
    return shader.uniforms.uDye!.value.toArray()
  }
  const original = face(local)
  local.identify('Mira')
  const first = face(local)
  local.identify('Mira')
  assert.equal(face(local), first, 'roster updates must not remesh the same guest')
  local.identify('Mira 2')
  remote.identify('Mira 2')
  assert.notEqual(face(local), first)
  assert.deepEqual(face(local).getAttribute('position').array, face(remote).getAttribute('position').array)
  assert.deepEqual(cloth(local), cloth(remote))
  assert.equal(cloth(remote)[3], 1)
  local.identify('')
  assert.equal(face(local), original)
  assert.equal(cloth(local)[3], 0)
  assert.equal(cloth(remote)[3], 1)
  local.dispose()
  remote.dispose()
})

test('every style hides with the body, thins with distance and keeps out of kept shadows', () => {
  prepareIdentities(hero.root)
  const sun = {}, seen = new Set<string>()
  for (let i = 0; seen.size < STYLES.length; i++) {
    const name = `Seeker ${i}`, { style } = traitsOf(name)
    if (seen.has(style)) continue
    seen.add(style)
    const twin = hero.twin(scene, { keptShadows: new Set([sun]) as never }), undo = applyIdentity(twin.root, name)
    const hair = mesh(twin.root, 'SeekerHair'), body = mesh(twin.root, 'SeekerBody')
    if (style === 'tail') { assert.equal(hair, undefined); undo(); twin.dispose(); continue }
    twin.update(standing, 1 / 60)
    twin.root.updateMatrixWorld(true)
    assert.ok(hair.parent === body && hair.skeleton === body.skeleton)
    const count = (z: number): number => {
      const camera = { matrixWorld: { elements: [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 1, z, 1] } };
      (hair.onBeforeRender as (...a: unknown[]) => void)(null, null, camera)
      return hair.geometry.drawRange.count / 3
    }
    const [near, mid, far] = [count(3), count(15), count(40)]
    assert.ok(near < 9000 && mid < near * 0.75 && far < near * 0.35, `${style} ${[near, mid, far]}`)
    const cast = (from: object): number => { (hair.onBeforeShadow as (...a: unknown[]) => void)(null, hair, null, from); return hair.geometry.drawRange.count }
    assert.equal(cast(sun), 0)
    assert.ok(cast({}) > 0)
    // On the head or swinging from it, and below the nameplate.
    const at = hair.geometry.getAttribute('position'), bones = hair.geometry.getAttribute('skinIndex')
    for (let v = 0; v < at.count; v++) {
      assert.ok(at.getY(v) < 1.9 && at.getY(v) > 1.38 && Math.abs(at.getX(v)) < 0.11, style)
      assert.ok([B.head, B.tuft, B.tuftMid, B.tuftTip].includes(bones.getX(v) as 4))
    }
    undo()
    twin.dispose()
  }
})

test('colours are spliced into the materials as they are now', () => {
  const twin = hero.twin(scene)
  const compiled = (material: Material) => {
    const shader = { uniforms: {} as Record<string, unknown>, vertexShader: ShaderLib.standard.vertexShader, fragmentShader: ShaderLib.standard.fragmentShader }
    material.onBeforeCompile(shader as never, null as never)
    return shader
  }
  const parts = ['SeekerBody', 'SeekerHead', 'SeekerEyes'].map((name) => mesh(twin.root, name)), plain = parts.map((m) => compiled(m.material))
  const undo = applyIdentity(twin.root, 'Tarin')
  const [body, head, eyes] = parts.map((m) => compiled(m.material))
  assert.match(body!.vertexShader, /begin_vertex>\s+vIdentity =[\s\S]*if \( idCut\(\) \) transformed/)
  assert.match(body!.fragmentShader, /color_fragment>\s+if \( vIdentity/)
  assert.match(head!.vertexShader, /vRest = aRest;/)
  assert.match(head!.fragmentShader, /map_fragment>\s+vec3 idWas[\s\S]*color_fragment>\s+diffuseColor\.rgb \*= idFace/)
  assert.match(eyes!.fragmentShader, /iris = mix\( uIdIris/)
  // What the Seeker's own materials do is all still there.
  parts.forEach((_, i) => { for (const name of Object.keys(plain[i]!.uniforms)) assert.ok(name in [body, head, eyes][i]!.uniforms) })
  // One program for everybody, whoever they are.
  const key = parts.map((m) => m.material.customProgramCacheKey())
  applyIdentity(twin.root, 'Alice')
  assert.deepEqual(parts.map((m) => m.material.customProgramCacheKey()), key)
  undo()
  twin.dispose()
})
