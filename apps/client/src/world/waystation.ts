import type { ArenaLayout } from '@calyx/shared/arena'
import { Mesh, MeshStandardMaterial } from 'three'
import { GLTFLoader } from 'three/addons/loaders/GLTFLoader.js'
import { SceneLoadError } from '../engine/sceneLoadError'

/** The Blender file and Rapier share the same floor origin, metre scale and orientation.
 * The scene owns the loaded geometries, textures and materials until view disposal. */
export async function loadWaystation({ x, y, z, yaw }: ArenaLayout['waystation']) {
  const { scene } = await new GLTFLoader()
    .loadAsync(`${import.meta.env.BASE_URL}models/waystation.glb`)
    .catch(cause => {
      throw new SceneLoadError('The workshop model could not load. Check your connection and reload the clearing.', { cause })
    })
  scene.name = 'Sunreach weaver’s workshop'
  scene.position.set(x, y, z)
  scene.rotation.y = yaw
  scene.updateMatrixWorld(true)
  scene.traverse(object => {
    object.matrixAutoUpdate = false
    if (object instanceof Mesh) {
      object.castShadow = true
      object.receiveShadow = true
      // Preserve the weave on the canopy and mat at grazing angles.
      if (object.material instanceof MeshStandardMaterial) {
        for (const map of [object.material.map, object.material.normalMap, object.material.roughnessMap]) {
          if (map) map.anisotropy = 8
        }
      }
    }
  })
  return scene
}
