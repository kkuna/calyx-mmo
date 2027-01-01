import { InstancedMesh, SkinnedMesh, Texture } from 'three';
import type { BufferGeometry, Material, Object3D, Scene } from 'three';

interface Renderable extends Object3D {
  geometry?: BufferGeometry;
  material?: Material | Material[];
}

/** Frees every GPU resource reachable from the scene, each exactly once. */
export function disposeScene(scene: Scene): void {
  const geometries = new Set<BufferGeometry>();
  const materials = new Set<Material>();
  const textures = new Set<Texture>();

  const collect = (value: unknown): void => {
    if (value instanceof Texture) textures.add(value);
    else if (Array.isArray(value)) value.forEach(collect);
  };

  scene.traverse((object: Renderable) => {
    if (object.geometry !== undefined) geometries.add(object.geometry);
    const own = object.material;
    if (Array.isArray(own)) own.forEach((material) => materials.add(material));
    else if (own !== undefined) materials.add(own);
    if (object.customDepthMaterial !== undefined) materials.add(object.customDepthMaterial);
    if (object.customDistanceMaterial !== undefined) materials.add(object.customDistanceMaterial);
    if (object instanceof SkinnedMesh) object.skeleton.dispose();
    if (object instanceof InstancedMesh) object.dispose();
  });

  for (const material of materials) {
    Object.values(material).forEach(collect);
    if ('uniforms' in material) {
      const uniforms = material.uniforms as Record<string, { value: unknown } | undefined>;
      for (const uniform of Object.values(uniforms)) collect(uniform?.value);
    }
    material.dispose();
  }
  collect(scene.background);
  for (const geometry of geometries) geometry.dispose();
  // GLTFLoader can share one decoded WebP bitmap between several sampler views.
  // Releasing the GPU texture alone leaves that decoded image in memory.
  const bitmaps = new Set<ImageBitmap>();
  for (const texture of textures) {
    if (typeof ImageBitmap !== 'undefined' && texture.image instanceof ImageBitmap) bitmaps.add(texture.image);
    texture.dispose();
  }
  for (const bitmap of bitmaps) bitmap.close();
  scene.clear();
}
