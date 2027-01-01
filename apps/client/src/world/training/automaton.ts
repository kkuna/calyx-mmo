import * as THREE from 'three'
import type { Motion } from './motion'
import { buildAutomaton } from './model'
import { createPaint } from './paint'
import { Rig } from './rig'

/** Past this distance bolts, stitches and stray straws are smaller than a pixel. */
const DETAIL_RANGE = 15

/** The machine itself: one skinned mesh in one draw call, plus its shadow. */
export class Automaton {
  readonly rig: Rig
  readonly mesh: THREE.SkinnedMesh
  private readonly mark = new THREE.Vector3()
  private readonly paint = createPaint(this.mark)
  private readonly skeleton: THREE.Skeleton
  private time = 0

  /** Poses `motion` once, then sculpts the machine around that stance. */
  constructor(ground: (x: number, z: number) => number, motion: Motion) {
    this.rig = new Rig(ground)
    for (let i = 0; i < 90; i++) this.rig.solve(motion, 1 / 60)
    const { geometry, bold } = buildAutomaton(this.rig.bones, ground), whole = geometry.index!.count
    const bones = this.rig.bones.map((matrix) => {
      const bone = new THREE.Bone()
      bone.matrixAutoUpdate = false
      bone.matrix = matrix // the rig writes straight into the scene graph
      return bone
    })
    this.skeleton = new THREE.Skeleton(bones, this.rig.bones.map((matrix) => matrix.clone().invert()))
    this.mesh = new THREE.SkinnedMesh(geometry, this.paint.material)
    this.mesh.name = 'practice-automaton'
    this.mesh.castShadow = this.mesh.receiveShadow = true
    // Covers every reachable pose, levers overhead included.
    this.mesh.boundingSphere = new THREE.Sphere(new THREE.Vector3(0, 1.2, 0), 1.75)
    this.mesh.add(...bones)
    this.mesh.bind(this.skeleton, new THREE.Matrix4())
    this.mesh.onBeforeRender = (_renderer, _scene, camera) => {
      const e = this.mesh.matrixWorld.elements, c = camera.matrixWorld.elements
      const away = Math.hypot(e[12]! - c[12]!, e[13]! - c[13]!, e[14]! - c[14]!)
      geometry.setDrawRange(0, away > DETAIL_RANGE ? bold : whole)
    }
  }

  update(motion: Motion, dt: number): void {
    this.rig.solve(motion, dt)
    for (const bone of this.skeleton.bones) bone.matrixWorldNeedsUpdate = true
    this.time = (this.time + dt) % 3600
    this.paint.time.value = this.time
    this.paint.lamp.value = motion.lamp + motion.flash * 0.8
    this.paint.cell.value = motion.cell
    this.paint.anger.value = motion.anger
    this.mark.set(motion.flash, motion.frost, motion.heat)
  }

  dispose(): void {
    this.mesh.removeFromParent()
    this.mesh.geometry.dispose()
    this.skeleton.dispose()
    this.paint.dispose()
  }
}
