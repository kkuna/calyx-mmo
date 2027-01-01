import * as THREE from 'three';
import { GLTFLoader } from 'three/addons/loaders/GLTFLoader.js';
import { SceneLoadError } from '../../engine/sceneLoadError';
import { smooth } from './geometry';
import { B } from './skeleton';

/** The sculpted head in the Seeker's bind pose, ready to be skinned. Owned by the Seeker it is given to. */
export interface SeekerHead {
  geometry: THREE.BufferGeometry;
  map: THREE.Texture;
  normalMap: THREE.Texture;
}

/** Fetches `models/seeker-head.glb`. See `art/seeker/README.md` for how it is made. */
export async function loadSeekerHead(): Promise<SeekerHead> {
  const { scene } = await new GLTFLoader()
    .loadAsync(`${import.meta.env.BASE_URL}models/seeker-head.glb`)
    .catch((cause) => {
      throw new SceneLoadError('The Seeker could not load. Check your connection and reload the clearing.', { cause });
    });
  let mesh: THREE.Mesh<THREE.BufferGeometry, THREE.MeshStandardMaterial> | undefined;
  scene.traverse((o) => { if (o instanceof THREE.Mesh) mesh = o; });
  if (!mesh?.material.map || !mesh.material.normalMap) throw new SceneLoadError('The Seeker model is damaged. Reload the clearing.');
  const { map, normalMap } = mesh.material;
  mesh.material.dispose();
  map.anisotropy = normalMap.anisotropy = 8;
  return { geometry: bindHead(mesh.geometry), map, normalMap };
}

/**
 * Hangs the sculpt on the rig. The file stores one weight, `_lid`: how far a point follows the hinge of
 * the upper lids. Down the throat the head gives way to the neck bone, which has all of it at the collar.
 */
export function bindHead(geometry: THREE.BufferGeometry): THREE.BufferGeometry {
  const position = geometry.getAttribute('position'), lid = geometry.getAttribute('_lid'), shade = geometry.getAttribute('_shade');
  const index = new Uint8Array(position.count * 4), weight = new Float32Array(position.count * 4);
  for (let i = 0; i < position.count; i++) {
    const o = i * 4, l = lid.getX(i);
    const neck = l > 0 ? 0 : 1 - smooth(1.5, 1.57, position.getY(i));
    index[o] = B.head; index[o + 1] = B.neck; index[o + 2] = B.lids;
    weight[o] = 1 - neck - l; weight[o + 1] = neck; weight[o + 2] = l;
  }
  geometry.setAttribute('skinIndex', new THREE.BufferAttribute(index, 4));
  geometry.setAttribute('skinWeight', new THREE.BufferAttribute(weight, 4));
  geometry.setAttribute('aShade', shade);
  geometry.deleteAttribute('_lid');
  geometry.deleteAttribute('_shade');
  return geometry;
}
