import assert from 'node:assert/strict'
import { readFileSync } from 'node:fs'
import test from 'node:test'
import { BufferAttribute, BufferGeometry, Matrix4, SkinnedMesh, Vector3 } from 'three'
import { buildSeekerBody } from '../src/entities/seeker/model'
import { bindHead } from '../src/entities/seeker/sculpt'
import { B, EYE, EYE_RADIUS, HEAD_SEAT, bindPosition, createRig } from '../src/entities/seeker/skeleton'

const file = readFileSync(new URL('../public/models/seeker-head.glb', import.meta.url))
const jsonSize = file.readUInt32LE(12)
const gltf = JSON.parse(file.toString('utf8', 20, 20 + jsonSize))
const body = file.subarray(28 + jsonSize)
const primitive = gltf.meshes[0].primitives[0]

/** Values of an accessor as plain numbers, `width` to a vertex. */
function read(index: number): { at: (i: number, k: number) => number; count: number } {
  const accessor = gltf.accessors[index], view = gltf.bufferViews[accessor.bufferView]
  const [bytes, get, most] = ({
    5126: [4, (o: number) => body.readFloatLE(o), 1], 5125: [4, (o: number) => body.readUInt32LE(o), 1], 5123: [2, (o: number) => body.readUInt16LE(o), 65535],
    5122: [2, (o: number) => body.readInt16LE(o), 32767], 5121: [1, (o: number) => body.readUInt8(o), 255], 5120: [1, (o: number) => body.readInt8(o), 127],
  } as Record<number, [number, (o: number) => number, number]>)[accessor.componentType]!
  const width = ({ SCALAR: 1, VEC2: 2, VEC3: 3, VEC4: 4 } as Record<string, number>)[accessor.type]!
  const stride = view.byteStride ?? bytes * width, start = (view.byteOffset ?? 0) + (accessor.byteOffset ?? 0)
  return { count: accessor.count, at: (i, k) => get(start + i * stride + k * bytes) / (accessor.normalized ? most : 1) }
}

const position = read(primitive.attributes.POSITION), lid = read(primitive.attributes._LID), shade = read(primitive.attributes._SHADE)
const points = Array.from({ length: position.count }, (_, i) => new Vector3(position.at(i, 0), position.at(i, 1), position.at(i, 2)))

function geometry(): BufferGeometry {
  const g = new BufferGeometry()
  g.setAttribute('position', new BufferAttribute(Float32Array.from(points.flatMap((p) => [p.x, p.y, p.z])), 3))
  for (const [name, source] of [['_lid', lid], ['_shade', shade]] as const) g.setAttribute(name, new BufferAttribute(Float32Array.from(points, (_, i) => source.at(i, 0)), 1))
  return bindHead(g)
}

test('the head ships small, self-contained and in the rig\'s own space', () => {
  assert.ok(file.length < 1_500_000, `${file.length} bytes`)
  assert.equal(file.readUInt32LE(8), file.length)
  assert.ok(gltf.images.length === 2 && gltf.images.every((image: { uri?: string; mimeType: string }) => image.uri === undefined && image.mimeType === 'image/webp'))
  assert.ok(read(primitive.indices).count / 3 < 30_000)
  const node = gltf.nodes.find((n: { mesh?: number }) => n.mesh === 0)
  assert.ok(!node.matrix && !node.scale && !node.rotation && !node.translation)
  const ys = points.map((p) => p.y)
  assert.ok(Math.max(...ys) > 1.77 && Math.max(...ys) < 1.83)
  // It reaches inside the shirt's collar, so no gap can open below the throat.
  assert.ok(Math.min(...ys) < 1.47)
})

test('the throat is narrower than the face and widens into the collar', () => {
  const width = (y: number): number => 2 * Math.max(...points.filter((p) => Math.abs(p.y - y) < 0.006).map((p) => Math.abs(p.x)))
  const neck = Math.min(...[1.52, 1.53, 1.54].map(width))
  assert.ok(neck > 0.085 && neck < 0.1, `${neck}`)
  assert.ok(neck < 0.86 * width(1.6))
  assert.ok(width(1.475) > neck * 1.3)
})

test('the lids close over an eye that fits behind them', () => {
  for (const side of [-1, 1]) {
    const eye = new Vector3(side * EYE[0], EYE[1], EYE[2])
    const near = points.map((p, i) => ({ q: p.clone().sub(eye), w: lid.at(i, 0) })).filter(({ q }) => q.length() < 0.019 && q.z < -0.004)
    const upper = near.filter(({ w }) => w > 0.5), lower = near.filter(({ q, w }) => w === 0 && q.y < -0.003)
    assert.ok(upper.length > 30 && lower.length > 30)
    // At full closure the middle of the upper lid comes down to the lower one, clear of the globe.
    const turned = upper.map(({ q, w }) => q.clone().applyAxisAngle(new Vector3(1, 0, 0), (-37 * Math.PI * w) / 180)).filter((q) => Math.abs(q.x) < 0.006)
    assert.ok(Math.min(...turned.map((q) => q.y)) < -0.0045)
    assert.ok(Math.min(...turned.map((q) => q.length())) > EYE_RADIUS - 0.0016)
  }
})

test('every point of the head hangs wholly on the head, neck or lids', () => {
  const g = geometry(), index = g.getAttribute('skinIndex'), weight = g.getAttribute('skinWeight')
  assert.deepEqual([index.getX(0), index.getY(0), index.getZ(0)], [B.head, B.neck, B.lids])
  let moving = 0
  for (let i = 0; i < points.length; i++) {
    const [h, n, l] = [weight.getX(i), weight.getY(i), weight.getZ(i)]
    assert.ok(Math.abs(h + n + l - 1) < 1e-5 && Math.min(h, n, l) > -1e-6)
    if (points[i]!.y < 1.49) assert.ok(n > 0.99)
    if (points[i]!.y > 1.6) assert.equal(n, 0)
    if (l > 0) moving++
  }
  assert.ok(moving > 500)
  assert.ok(g.getAttribute('aShade') && !g.getAttribute('_shade') && !g.getAttribute('_lid'))
})

test('cloth rests on the shoulders and leaves the throat bare', () => {
  const g = buildSeekerBody(true), p = g.getAttribute('position'), c = g.getAttribute('skinIndex'), w = g.getAttribute('skinWeight')
  let low = Infinity
  for (let i = 0; i < p.count; i++) {
    const x = p.getX(i), y = p.getY(i), z = p.getZ(i)
    // Nothing worn stands in front of the throat between the collar and the chin.
    if (z < -0.02 && Math.abs(x) < 0.05 && y > 1.515 && y < 1.56) low = Math.min(low, y)
    // Scarf and brooch over the collarbones: the neck carries none of them.
    if (z < -0.06 && y > 1.4 && y < 1.47 && Math.abs(x) < 0.1) for (let k = 0; k < 4; k++) if (c.getComponent(i, k) === B.neck) assert.ok(w.getComponent(i, k) < 0.01)
  }
  assert.equal(low, Infinity)
})

test('the head is carried low on the shoulders, whole, with its eyes, hair and crown', () => {
  const { bones, skeleton } = createRig()
  bones[B.hips]!.updateMatrixWorld(true)
  skeleton.update()
  const seat = new Vector3(), at = new Vector3()
  const drop = (bone: number): number => bindPosition(bone)[1] - at.setFromMatrixPosition(bones[bone]!.matrixWorld).y
  for (const bone of [B.head, B.eyeL, B.eyeR, B.lids, B.tuft, B.tuftTip, B.reed, B.reedTip]) assert.ok(Math.abs(drop(bone) - HEAD_SEAT) < 1e-6)
  for (const bone of [B.neck, B.chest, B.clavL, B.clavR, B.pack]) assert.ok(Math.abs(drop(bone)) < 1e-6)

  const g = geometry(), p = g.getAttribute('position')
  const mesh = new SkinnedMesh(g)
  mesh.bind(skeleton, new Matrix4())
  const throat: Vector3[] = []
  let chin = Infinity
  for (let i = 0; i < p.count; i++) {
    mesh.getVertexPosition(i, seat)
    // Face and jaw come down as one piece.
    if (points[i]!.y > 1.56 || points[i]!.z < -0.065) assert.ok(Math.abs(points[i]!.y - HEAD_SEAT - seat.y) < 1e-4)
    if (points[i]!.z < -0.07) chin = Math.min(chin, seat.y)
    if (points[i]!.y > 1.46 && points[i]!.y < 1.55) throat.push(new Vector3(points[i]!.y, seat.y, 0))
  }
  // Skin between the notch of the collar (1.485 m) and the chin: short, and never closed up.
  assert.ok(chin - 1.485 > 0.025 && chin - 1.485 < 0.05, `${chin}`)
  // The throat is gathered evenly and never folds over itself.
  const level = new Map<number, number>()
  for (const { x, y } of throat) level.set(Math.round(x * 200), Math.min(level.get(Math.round(x * 200)) ?? Infinity, y))
  const rows = [...level].sort(([a], [b]) => a - b)
  for (let i = 1; i < rows.length; i++) assert.ok(rows[i]![1] > rows[i - 1]![1] - 1e-4)
})
