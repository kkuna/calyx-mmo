import * as THREE from 'three';
import { discard, remodel, seatEyes } from './identity/face';
import { SHORN, dressHair, prepareHair } from './identity/hair';
import { colourBody, colourEyes, colourHead, complexionOf, shearShadow } from './identity/shading';
import { dyeOf, person, traitsOf } from './identity/traits';
import { OXBLOOD } from './palette';
import { B } from './skeleton';

/**
 * Who a Seeker is beneath the kit: a face, a complexion and a way of wearing their hair, all picked by display name, so
 * friends recognise each other on every screen and every visit. The kit, its dyes and the rig are not touched.
 */

const worn = new WeakMap<THREE.Group, () => void>();

/**
 * Makes the Seeker under `root` the person of that name. Call once its meshes are in place and before it is first drawn.
 * Returns what gives back the original, safe to call at any time and before or after the Seeker is disposed.
 * Without a name nothing is changed.
 */
export function applyIdentity(root: THREE.Group, identity: string): () => void {
  worn.get(root)?.();
  if (!person(identity)) return () => {};
  const part = (name: string): THREE.SkinnedMesh | undefined => {
    const found = root.getObjectByName(name);
    return found instanceof THREE.SkinnedMesh ? found : undefined;
  };
  const body = part('SeekerBody'), head = part('SeekerHead'), eyes = part('SeekerEyes'), finery = part('SeekerFinery');
  const traits = traitsOf(identity);
  // Without the sculpt there is a plain modelled stand-in, whose hair is one piece with its brows.
  const style = head ? traits.style : 'tail';
  const uniforms = complexionOf(traits, SHORN[style]);
  const undo: (() => void)[] = [];

  for (const material of new Set([body, finery].map((mesh) => mesh?.material))) if (material && !Array.isArray(material)) undo.push(colourBody(material, uniforms));
  if (eyes && !Array.isArray(eyes.material)) undo.push(colourEyes(eyes.material, uniforms));
  if (head && !Array.isArray(head.material)) {
    undo.push(colourHead(head.material, uniforms));
    const sculpt = head.geometry, own = remodel(sculpt, traits.face, B.lids);
    head.geometry = own;
    undo.push(() => { if (head.geometry === own) head.geometry = sculpt; discard(own, sculpt); });
    const { bones } = head.skeleton;
    undo.push(seatEyes(bones[B.eyeL], bones[B.eyeR], traits.face));
    if (body) {
      undo.push(dressHair(style, body, sculpt));
      if (SHORN[style] > 0) {
        const before = body.customDepthMaterial, shadow = shearShadow(uniforms);
        body.customDepthMaterial = shadow;
        undo.push(() => { if (body.customDepthMaterial === shadow) body.customDepthMaterial = before; shadow.dispose(); });
      }
    }
  }

  let done = false;
  const restore = (): void => {
    if (done) return;
    done = true;
    if (worn.get(root) === restore) worn.delete(root);
    for (const step of undo.reverse()) step();
  };
  worn.set(root, restore);
  return restore;
}

/** Colour of the wool somebody wears, for their cloth and the pip beside their name alike. */
export function identityDye(name: string): number {
  return person(name) ? dyeOf(name) : OXBLOOD;
}

/** Optional: models all hairstyles while the clearing loads, so nobody's arrival has to. */
export function prepareIdentities(root: THREE.Group): void {
  const head = root.getObjectByName('SeekerHead');
  if (head instanceof THREE.SkinnedMesh && !worn.has(root)) prepareHair(head.geometry);
}
