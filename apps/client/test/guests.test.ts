import assert from 'node:assert/strict'
import test from 'node:test'
import { DirectionalLight, PerspectiveCamera, Scene, Vector3, type BufferGeometry, type Mesh, type Object3D } from 'three'
import { groundHeight, type Peer } from '@calyx/shared'
import { createGuests } from '../src/entities/Guests'
import { createSeeker, type SeekerPose } from '../src/entities/Seeker'
import { reduce } from '../src/entities/seeker/reduced'

/** Just enough of a document for the nameplates. It has no way to set HTML, so a name can only arrive as text. */
class FakeElement {
  style: Record<string, string> = {}
  attributes = new Map<string, string>()
  children: (FakeElement | { data: string })[] = []
  parent: FakeElement | null = null
  className = ''
  hidden = false
  clientWidth = 1440
  clientHeight = 900
  get ownerDocument() { return fakeDocument }
  setAttribute(name: string, value: string) { this.attributes.set(name, value) }
  hasAttribute(name: string) { return this.attributes.has(name) }
  append(...nodes: (FakeElement | { data: string })[]) {
    for (const node of nodes) {
      this.children.push(node)
      if (node instanceof FakeElement) node.parent = this
    }
  }
  after(node: FakeElement) { this.parent!.append(node) }
  remove() {
    if (this.parent) this.parent.children = this.parent.children.filter(child => child !== this)
    this.parent = null
  }
  get text(): string { return this.children.map(child => child instanceof FakeElement ? child.text : child.data).join('') }
}
const fakeDocument = {
  defaultView: { devicePixelRatio: 1 },
  createElement: () => new FakeElement(),
  createTextNode: (data: string) => ({ data }),
}

const scene = new Scene()
const kept = new DirectionalLight()
kept.castShadow = true
kept.shadow.autoUpdate = false
scene.add(kept)
const hero = createSeeker(scene)
const STEP = 1 / 60

const standing: SeekerPose = { x: 0, y: 0, z: 0, yaw: 0, speed: 0, verticalSpeed: 0, grounded: true, roll: -1, groundY: 0, visibility: 1 }
const peer = (id: string, x: number, z: number, more: Partial<Peer> = {}): Peer => ({
  id, name: id, online: true, x, y: groundHeight(x, z), z, yaw: 0, speed: 0, verticalSpeed: 0, grounded: true, roll: -1, stamina: 100,
  crown: false, guards: false, ...more,
})
const part = (root: Object3D, name: string) => root.getObjectByName(name) as Mesh
const people = () => scene.children.filter(child => child.name === 'Seeker').length
/** The index range a mesh draws, through the same hooks the renderer calls. */
function drawn(mesh: Mesh, sun?: object) {
  const call = (sun ? mesh.onBeforeShadow : mesh.onBeforeRender) as (...args: unknown[]) => void
  call.call(mesh, null, null, null, sun)
  return { ...mesh.geometry.drawRange }
}

function stage() {
  const main = new FakeElement(), canvas = new FakeElement()
  main.append(canvas)
  const camera = new PerspectiveCamera(53.5, 1.6, 0.1, 550)
  camera.position.set(0, groundHeight(0, 14) + 1.6, 14)
  camera.updateMatrixWorld()
  const guests = createGuests(scene, camera, canvas as unknown as HTMLCanvasElement, hero)
  const layer = main.children[1] as FakeElement
  return {
    main, canvas, camera, guests, layer,
    plates: () => layer.children as FakeElement[],
    plate: (id: string) => (layer.children as FakeElement[]).find(child => child.attributes.get('data-peer-id') === id)!,
    run(peers: Peer[], frames = 4) { for (let i = 0; i < frames; i++) guests.update(peers, STEP) },
  }
}

test('a twin has its own pose and outfit, and leaves the hero as they were', () => {
  hero.fit(false, false)
  hero.update(standing, STEP)
  const before = hero.root.getObjectByName('hips')!.position.toArray()
  const ada = hero.twin(scene), bo = hero.twin(scene, { dye: 0x35595c })
  assert.equal(part(ada.root, 'SeekerBody').geometry, part(bo.root, 'SeekerBody').geometry)
  assert.equal(part(ada.root, 'SeekerBody').geometry.getAttribute('position'), part(hero.root, 'SeekerBody').geometry.getAttribute('position'))
  assert.notEqual(part(ada.root, 'SeekerCloak').geometry, part(bo.root, 'SeekerCloak').geometry)
  ada.fit(true, true)
  bo.fit(false, true)
  for (let i = 0; i < 30; i++) {
    ada.update({ ...standing, x: 5, z: -i / 12, speed: 5 }, STEP)
    bo.update(standing, STEP)
  }
  const both = drawn(part(ada.root, 'SeekerFinery')), guards = drawn(part(bo.root, 'SeekerFinery'))
  assert.ok(both.start === 0 && guards.start > 0 && guards.count > 0)
  assert.equal(both.count, guards.start + guards.count)
  assert.equal(part(hero.root, 'SeekerFinery').geometry.drawRange.count, 0)
  assert.deepEqual(hero.root.getObjectByName('hips')!.position.toArray(), before)
  assert.ok(part(ada.root, 'thighL').quaternion.angleTo(part(bo.root, 'thighL').quaternion) > 0.05)
  ada.dispose()
  bo.dispose()
})

test('shared meshes outlive whoever leaves first and are freed once by the last', () => {
  const place = new Scene(), first = createSeeker(place), second = first.twin(place), third = first.twin(place)
  const freed = new Map<BufferGeometry, number>()
  const watch = (root: Object3D, name: string) => {
    const { geometry } = part(root, name)
    freed.set(geometry, 0)
    geometry.addEventListener('dispose', () => freed.set(geometry, freed.get(geometry)! + 1))
  }
  for (const name of ['SeekerBody', 'SeekerFinery']) {
    watch(first.root, name)
    watch(second.root, name)
  }
  third.dispose()
  third.dispose()
  first.dispose()
  assert.deepEqual([...freed.values()], [0, 0, 0, 0])
  second.update(standing, STEP)
  assert.throws(() => first.twin(place))
  second.dispose()
  assert.deepEqual([...freed.values()], [1, 1, 1, 1])
  assert.equal(place.children.length, 0)
})

test('someone warped out of a fall or a roll arrives standing', () => {
  const home: SeekerPose = { ...standing, x: 40, z: 40 }
  const settled = hero.twin(scene)
  settled.update(home, STEP)
  const hips = (root: Object3D) => root.getObjectByName('hips')!
  for (const mishap of [{ grounded: false, verticalSpeed: -18 }, { roll: 0.5, speed: 9 }]) {
    const twin = hero.twin(scene)
    for (let i = 0; i < 40; i++) twin.update({ ...standing, ...mishap, y: mishap.verticalSpeed ? 20 - i * 0.3 : 0, z: -i * 0.1 }, STEP)
    for (let i = 0; i < 20; i++) {
      assert.equal(twin.update(home, STEP), 0)
      assert.ok(Math.abs(hips(twin.root).position.y - hips(settled.root).position.y) < 0.02, `hips at ${hips(twin.root).position.y} on frame ${i}`)
      assert.ok(hips(twin.root).quaternion.angleTo(hips(settled.root).quaternion) < 0.12, `turned on frame ${i}`)
    }
    twin.dispose()
  }
  settled.dispose()
})

test('lighter versions only thin the index, piece by piece', () => {
  const body = part(hero.root, 'SeekerFinery').geometry, half = body.index!.count / 6 * 3
  const { geometry, marks } = reduce(body, [0.012, 0.028], [half])
  assert.equal(geometry.getAttribute('position'), body.getAttribute('position'))
  assert.deepEqual(marks[0], [0, half, body.index!.count])
  const size = marks.map(at => at[2]! - at[0]!)
  assert.ok(size[1]! < size[0]! * 0.6 && size[2]! < size[1]! * 0.6 && size[2]! > 1000, `${size}`)
  const index = geometry.index!, position = geometry.getAttribute('position'), a = new Vector3(), b = new Vector3()
  assert.equal(index.count, marks[2]![2])
  // A corner moves less than the diagonal of its cell, so no triangle can stretch far.
  for (let i = marks[2]![0]!; i < marks[2]![2]!; i += 3) for (const k of [1, 2]) {
    assert.notEqual(index.getX(i), index.getX(i + k))
    a.fromBufferAttribute(position, index.getX(i))
    b.fromBufferAttribute(position, index.getX(i + k))
    assert.ok(a.distanceTo(b) < 0.16)
  }
})

test('guests arrive one a frame, leave completely and never double up', () => {
  const { guests, plates, main, run } = stage(), alone = people()
  const party = ['ada', 'bo', 'cy'].map((id, i) => peer(id, i - 1, 6))
  run(party, 1)
  assert.equal(people(), alone + 1)
  run(party, 5)
  assert.equal(people(), alone + 3)
  run([party[0]!, { ...party[1]!, online: false }, party[2]!])
  assert.equal(people(), alone + 2)
  run([...party].reverse())
  assert.equal(people(), alone + 3)
  assert.deepEqual(plates().map(plate => plate.attributes.get('data-peer-id')).sort(), ['ada', 'bo', 'cy'])
  run([], 1)
  assert.equal(people(), alone)
  assert.equal(plates().length, 0)
  run(party)
  guests.dispose()
  guests.dispose()
  guests.update(party, STEP)
  assert.equal(people(), alone)
  assert.equal(main.children.length, 1)
})

test('names stand over heads as plain text, and only where they belong', () => {
  const { guests, camera, canvas, layer, plate, run } = stage()
  const name = '<b onload=x>Ada</b>', ada = peer('ada', 0, 8, { name })
  const at = (id: string) => plate(id).style.transform!.match(/-?[\d.]+(?=px)/g)!.map(Number) as [number, number]
  const behind = peer('bo', 0, 20), far = peer('cy', 0, -60), odd = peer('dee', NaN, 0)
  run([ada, behind, far, odd], 30)
  assert.equal(plate('ada').text, name)
  assert.equal(plate('ada').className, 'calyx-nameplate')
  assert.equal(plate('ada').style.display, 'flex')
  for (const id of ['bo', 'cy']) assert.equal(plate(id).style.display, 'none')
  assert.equal(plate('dee'), undefined)
  // Above the hair, level with the head across the screen.
  const top = new Vector3(0, ada.y + 1.8, 8).project(camera), [x, y] = at('ada')
  assert.ok(Math.abs(x - (top.x + 1) * 720) < 12, `${x}`)
  assert.ok(y < (1 - top.y) * 450 && y > (1 - top.y) * 450 - 40, `${y}`)
  // Higher again over the crown.
  run([{ ...ada, crown: true }], 30)
  assert.ok(at('ada')[1] < y - 5)
  run([{ ...ada, name: 'Ada' }])
  assert.equal(plate('ada').text, 'Ada')
  canvas.setAttribute('data-hide-hud', '')
  run([ada])
  assert.equal(layer.style.display, 'none')
  canvas.attributes.delete('data-hide-hud')
  run([ada])
  assert.equal(layer.style.display, '')
  guests.dispose()
})

test('people out of sight cost nothing, and a kept shadow map never catches anyone', () => {
  const { guests, run } = stage()
  run([peer('ada', 0, 8), peer('bo', 0, 40), peer('cy', 0, -30)], 6)
  const [ada, bo, cy] = scene.children.filter(child => child.name === 'Seeker' && child !== hero.root)
  assert.deepEqual([ada!.visible, bo!.visible, cy!.visible], [true, false, true])
  for (const name of ['SeekerBody', 'SeekerFinery', 'SeekerCloak']) {
    assert.equal(drawn(part(ada!, name), kept.shadow.camera).count, 0)
  }
  const near = drawn(part(ada!, 'SeekerBody')), distant = drawn(part(cy!, 'SeekerBody')), shadow = drawn(part(ada!, 'SeekerBody'), {})
  assert.ok(near.start === 0 && distant.count < near.count / 2)
  assert.ok(shadow.count < near.count && shadow.count > distant.count)
  run([peer('ada', 0, 8), peer('bo', 1, 9)], 2)
  assert.ok(bo!.visible)
  guests.dispose()
})

test.after(() => hero.dispose())
