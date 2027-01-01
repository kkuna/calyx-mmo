import assert from 'node:assert/strict'
import test from 'node:test'
import { BufferAttribute, DataTexture, Group, Mesh, MeshDepthMaterial, MeshStandardMaterial, ShaderLib, Vector3 } from 'three'
import type { Bone, Material } from 'three'
import { SeekerCloth } from '../src/entities/seeker/cloth'
import type { ClothFrame } from '../src/entities/seeker/cloth'
import { B, createRig } from '../src/entities/seeker/skeleton'

const kit = new SeekerCloth()

function hung() {
  const cloth = kit.twin(), mesh = new Mesh(cloth.geometry, new MeshStandardMaterial())
  cloth.hang(mesh)
  return { cloth, mesh, ...compile(mesh.material, ShaderLib.standard!.vertexShader) }
}

function compile(material: Material, vertexShader: string) {
  const shader = { uniforms: {} as Record<string, { value: DataTexture }>, vertexShader, fragmentShader: '' }
  material.onBeforeCompile(shader as never, null as never)
  return { shader, texture: shader.uniforms.uDrape!.value }
}

/** Runs one stride after another, with a roll in the middle. */
function* motion(count: number): Generator<[Bone[], ClothFrame]> {
  const { bones } = createRig(), root = new Group()
  root.add(bones[B.hips]!)
  for (let i = 0; i < count; i++) {
    const time = i / 60, x = 20 + time * 5, yaw = Math.sin(time) * 2, roll = i > count / 2 && i < count / 2 + 30 ? 1 : 0
    root.position.set(x, 3, -7)
    root.rotation.y = yaw
    bones[B.chest]!.rotation.set(0.2 * Math.sin(time * 9), 0.3 * Math.sin(time * 5), 0.1)
    bones[B.armL]!.rotation.x = Math.sin(time * 9) * 0.8
    bones[B.thighL]!.rotation.x = Math.sin(time * 9) * 0.7
    bones[B.thighR]!.rotation.x = -Math.sin(time * 9) * 0.7
    root.updateMatrixWorld(true)
    yield [bones, { x, y: 3, z: -7, yaw, groundY: 3, slopeX: 0.05, slopeZ: 0, speed: 5, time, roll }]
  }
}

test('what the GPU is given makes the same cloth, point for point', () => {
  const plain = kit.twin(), { cloth, texture } = hung()
  for (const [bones, frame] of motion(120)) {
    plain.update(bones, frame, 1 / 60)
    cloth.update(bones, frame, 1 / 60)
  }
  const of = (name: string) => cloth.geometry.getAttribute(name) as BufferAttribute
  const place = of('position'), facing = of('normal'), lattice = of('aLattice'), pleat = of('aPleat')
  const want = plain.geometry.getAttribute('position'), normals = plain.geometry.getAttribute('normal')
  const particles = texture.image.data as Float32Array
  assert.equal(place.count, want.count)

  // The shader's sum, spelt out: cubic along both ways of the lattice, then pleats, then thickness.
  const curve = (x: number, n: number): [from: number, weight: number[], slope: number[]] => {
    const k = Math.min(Math.floor(x), n - 2), s = x - k, s2 = s * s, s3 = s2 * s
    let w = [(-s3 + 2 * s2 - s) / 2, (3 * s3 - 5 * s2 + 2) / 2, (-3 * s3 + 4 * s2 + s) / 2, (s3 - s2) / 2]
    let d = [(-3 * s2 + 4 * s - 1) / 2, (9 * s2 - 10 * s) / 2, (-9 * s2 + 8 * s + 1) / 2, (3 * s2 - 2 * s) / 2]
    if (n < 4) [w, d] = [[0, 1 - s, s, 0], [0, -1, 1, 0]]
    for (const a of [w, d]) {
      if (k < 1) [a[0], a[1], a[2]] = [0, a[1]! + 2 * a[0]!, a[2]! - a[0]!]
      if (k > n - 3) [a[1], a[2], a[3]] = [a[1]! - a[3]!, a[2]! + 2 * a[3]!, 0]
    }
    return [k - 1, w, d.map(e => e * (n - 1))]
  }
  const p = new Vector3()
  let hems = 0
  for (let i = 0; i < place.count; i++) {
    const first = lattice.getX(i), cols = lattice.getY(i), rows = lattice.getZ(i)
    const [c, wu, du] = curve(place.getX(i), cols), [r, wv, dv] = curve(place.getY(i), rows)
    const at = new Vector3(), across = new Vector3(), down = new Vector3()
    for (let j = 0; j < 4; j++) for (let k = 0; k < 4; k++) {
      const column = Math.min(Math.max(c + k, 0), cols - 1), row = Math.min(Math.max(r + j, 0), rows - 1)
      p.fromArray(particles, (first + row * cols + column) * 4)
      at.addScaledVector(p, wu[k]! * wv[j]!)
      across.addScaledVector(p, du[k]! * wv[j]!)
      down.addScaledVector(p, wu[k]! * dv[j]!)
    }
    across.normalize()
    down.normalize()
    const face = new Vector3().crossVectors(down, across).normalize()
    at.addScaledVector(face, pleat.getX(i))
    face.addScaledVector(across, -pleat.getY(i)).addScaledVector(down, -pleat.getZ(i)).normalize()
    at.addScaledVector(face, place.getZ(i))
    assert.ok(at.distanceTo(p.fromBufferAttribute(want, i)) < 2e-5, `point ${i}`)
    if (facing.getZ(i) === 0) hems++
    else assert.ok(face.multiplyScalar(Math.sign(facing.getZ(i))).dot(p.fromBufferAttribute(normals, i)) > 0.9999, `facing ${i}`)
  }
  assert.ok(hems > 500 && hems < place.count / 2)
})

test('only the lattice is sent again as the cloth moves', () => {
  const { cloth, texture } = hung()
  const sent = texture.version, versions = () => Object.values(cloth.geometry.attributes).map(a => (a as BufferAttribute).version)
  const before = versions()
  for (const [bones, frame] of motion(10)) cloth.update(bones, frame, 1 / 60)
  assert.equal(texture.version, sent + 10)
  assert.deepEqual(versions(), before)
  // Twenty people cost Firefox half its frame rate when this was the whole mesh.
  assert.ok((texture.image.data as Float32Array).byteLength < 4096)
})

test('cloth and its shadow are both drawn from the lattice, and freed with the geometry', () => {
  const one = hung(), two = hung()
  const shadow = one.mesh.customDepthMaterial as MeshDepthMaterial
  const cast = compile(shadow, ShaderLib.depth!.vertexShader)
  assert.equal(cast.texture, one.texture)
  for (const { vertexShader } of [one.shader, cast.shader]) {
    assert.ok(vertexShader.includes('vec3 transformed = clothAt;'))
    assert.ok(!vertexShader.includes('#include <begin_vertex>'))
  }
  // Everyone's program is the same one, apart from that of cloth drawn the plain way.
  assert.equal(one.mesh.material.customProgramCacheKey(), two.mesh.material.customProgramCacheKey())
  assert.notEqual(one.mesh.material.customProgramCacheKey(), new MeshStandardMaterial().customProgramCacheKey())
  assert.notEqual(one.texture, two.texture)
  assert.notEqual(one.cloth.geometry.getAttribute('position'), two.cloth.geometry.getAttribute('position'))

  const freed: string[] = []
  one.texture.addEventListener('dispose', () => freed.push('lattice'))
  shadow.addEventListener('dispose', () => freed.push('shadow'))
  two.texture.addEventListener('dispose', () => freed.push('someone else'))
  one.cloth.geometry.dispose()
  assert.deepEqual(freed.sort(), ['lattice', 'shadow'])
})
