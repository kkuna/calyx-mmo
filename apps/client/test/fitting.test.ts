import assert from 'node:assert/strict'
import { before, test } from 'node:test'
import { PerspectiveCamera, Scene, Vector3, type SkinnedMesh } from 'three'
import { Movement, STEP, buildArena, initPhysics, type MovementState } from '@calyx/shared'
import { Fitting, type FittingView } from '../src/engine/fitting'
import { CameraRig, type ViewPose } from '../src/engine/view/cameraRig'
import { Glide } from '../src/engine/view/glide'
import { createSeeker } from '../src/entities/Seeker'

before(initPhysics)

const PITCH = -0.12

/** A visitor standing `u`, `v` metres from the centre of the workshop floor, camera and all. */
function visit(player: Movement, u: number, v: number, yaw: number, width = 1440, height = 900) {
  const shop = buildArena().layout.waystation
  const c = Math.cos(shop.yaw), s = Math.sin(shop.yaw)
  const state: MovementState = {
    ...player.state, x: shop.x + c * u + s * v, y: shop.y + 0.03, z: shop.z - s * u + c * v,
    yaw, speed: 0, grounded: true, roll: -1,
  }
  const lens = new PerspectiveCamera(60, width / height, 0.1, 550)
  const rig = new CameraRig(lens, player.cast.bind(player))
  rig.resize()
  const fitting = new Fitting(shop)
  fitting.resize(width, height)
  const pose: ViewPose = { ...state, pitch: PITCH }
  const last = new Vector3()
  const view = { state, lens, fitting, pose, cuts: 0, moved: 0, visibility: 1, frame, run, open }
  function frame(dt = STEP) {
    fitting.update(pose, yaw, PITCH, state.yaw, dt)
    last.copy(lens.position)
    view.visibility = rig.update(pose, dt)
    view.moved = lens.position.distanceTo(last)
    if (pose.cut) view.cuts++
  }
  function run(seconds: number, each?: () => void) {
    for (let i = 0; i < seconds / STEP; i++) {
      frame()
      each?.()
    }
  }
  function open() {
    return fitting.open(state, pose, (to, pitch) => rig.canOrbit(pose, to, pitch))
  }
  return view
}

test('an eased value never overshoots, and lands alike at any frame rate', () => {
  for (const rate of [24, 60, 144]) {
    const glide = new Glide(8)
    for (let i = 0, last = 0; i < rate; i++) {
      const value = glide.to(1, 1 / rate)
      assert.ok(value >= last && value <= 1)
      last = value
      if (i === rate / 4 - 1) assert.ok(Math.abs(value - 0.594) < 1e-3)
    }
    for (let i = 0; i < rate * 2; i++) glide.to(0, 1 / rate)
    assert.equal(glide.value, 0)
  }
})

test('the inspection camera never jerks or fades anywhere at the loom', () => {
  const player = new Movement(buildArena(), { x: 0, y: 3, z: 14 })
  let glided = 0
  try {
    for (const u of [-1.6, -0.8, 0, 0.85]) for (const v of [-1.2, -0.5, 0.2, 0.9]) for (let turn = 0; turn < 8; turn++) {
      const view = visit(player, u, v, turn * Math.PI / 4)
      const { fitting } = view
      view.run(1)
      const where = `at ${u}, ${v} facing ${turn * 45}`
      const arrived = view.visibility
      view.cuts = 0
      assert.ok(view.open())
      // A cut may only be the one frame that opens the fitting.
      view.frame()
      const cut = view.cuts
      if (!cut) glided++
      const steady = () => {
        assert.ok(view.moved < 0.2, `camera jumped ${view.moved} ${where}`)
        assert.ok(view.visibility >= Math.min(arrived, 0.999), `faded to ${view.visibility} ${where}`)
      }
      if (!cut) steady()
      view.run(1.2, cut ? () => { steady(); assert.ok(view.visibility > 0.999) } : steady)
      for (const next of ['face', 'guards', 'outfit', 'face', 'guards'] as FittingView[]) {
        fitting.inspect(next)
        fitting.rotate(1)
        // Change again before the previous move has finished.
        view.run(next === 'outfit' ? 0.2 : 1.2, () => {
          steady()
          assert.ok(view.visibility > 0.999)
        })
        const framing = view.pose.lens
        if (framing) {
          const reach = Math.hypot(view.lens.position.x - view.state.x, view.lens.position.z - view.state.z)
          assert.ok(reach > framing.distance - 0.02, `pushed in to ${reach} ${where}`)
        }
      }
      assert.equal(view.cuts, cut)
      fitting.close(false)
      view.frame()
      assert.equal(view.cuts, cut * 2)
      view.run(2)
      assert.equal(view.pose.yaw, turn * Math.PI / 4)
      assert.equal(view.pose.pitch, PITCH)
      assert.equal(fitting.facing, view.state.yaw)
      assert.ok(Math.abs(view.lens.fov - 53.5) < 0.01)
    }
    assert.ok(glided > 20, `only ${glided} approaches glide in`)
  } finally {
    player.dispose()
  }
})

test('the face, crown and guards stay clear of the frame and the panel through a full turn', () => {
  const player = new Movement(buildArena(), { x: 0, y: 3, z: 14 })
  const scene = new Scene()
  const seeker = createSeeker(scene)
  const point = new Vector3()
  try {
    for (const [width, height] of [[1280, 720], [1440, 900], [1920, 1080], [3440, 1440], [1280, 1024], [1024, 768]]) {
      // Panel width and margins as laid out by wardrobe.css.
      const panel = (Math.min(396, Math.max(360, width * 0.28)) + 32) / width
      const middle = -panel, edge = 1 - 2 * panel
      for (const [name, low, high] of [['face', 1.5, 3], ['guards', 0.8, 1.2]] as const) {
        seeker.fit(name === 'face', name === 'guards')
        const view = visit(player, -0.3, 0.3, 0, width, height)
        view.run(0.5)
        assert.ok(view.open())
        view.fitting.inspect(name)
        for (let step = 0; step < 8; step++) {
          view.run(1.2, () => seeker.update({
            ...view.state, yaw: view.fitting.facing, groundY: view.state.y, visibility: 1,
          }, STEP))
          scene.updateMatrixWorld(true)
          const mesh = scene.getObjectByName('SeekerFinery') as SkinnedMesh
          mesh.skeleton.update()
          const { start, count } = mesh.geometry.drawRange
          let left = 1, right = -1, top = -1, bottom = 1
          for (let i = start; i < start + count; i += 3) {
            mesh.getVertexPosition(mesh.geometry.index!.getX(i), point).applyMatrix4(mesh.matrixWorld)
            const y = point.y - view.state.y
            if (y < low || y > high) continue
            point.project(view.lens)
            left = Math.min(left, point.x)
            right = Math.max(right, point.x)
            top = Math.max(top, point.y)
            bottom = Math.min(bottom, point.y)
          }
          const where = `${name} at ${width}x${height}, turn ${step}: ${[left, right, top, bottom].map(n => n.toFixed(2))}`
          assert.ok(left > -0.95 && right < edge - 0.03, where)
          assert.ok(top < 0.84 && bottom > -0.9, where)
          // On widescreen, large enough to inspect: the head and crown span over half the frame, the guards nearly a third.
          assert.ok(width / height < 1.5 || top - bottom > (name === 'face' ? 1 : 0.6), where)
          assert.ok(Math.abs((left + right) / 2 - middle) < 0.2, where)
          view.fitting.rotate(1)
        }
      }
    }
  } finally {
    seeker.dispose()
    player.dispose()
  }
})
