import * as THREE from 'three';
import { SeekerAnimator, collectSupports } from './seeker/animator';
import { SeekerCloth } from './seeker/cloth';
import type { ClothFrame } from './seeker/cloth';
import { ATLAS_METRES, createClothTexture } from './seeker/clothTexture';
import { createDetailTexture } from './seeker/detailTexture';
import { buildEyes } from './seeker/eyes';
import { buildFinery } from './seeker/finery';
import { clamp, smooth } from './seeker/geometry';
import { createBodyMaterial, createClothMaterial, createContactShadow, createEyeMaterial, createHeadMaterial, createUniforms } from './seeker/materials';
import { buildSeekerBody } from './seeker/model';
import type { SeekerHead } from './seeker/sculpt';
import { B, bindPosition, createRig } from './seeker/skeleton';

export { loadSeekerHead } from './seeker/sculpt';
export type { SeekerHead } from './seeker/sculpt';

export interface SeekerPose {
  /** World position of the feet. */
  x: number;
  y: number;
  z: number;
  /** Smoothed facing in radians: 0 faces -Z, positive turns toward -X. */
  yaw: number;
  /** Horizontal speed, m/s. */
  speed: number;
  verticalSpeed: number;
  grounded: boolean;
  /** Dodge progress 0..1, or -1 when not rolling. */
  roll: number;
  /** Terrain height beneath the feet. */
  groundY: number;
  /** 1 = fully visible, 0 = hidden (camera obstruction). */
  visibility: number;
}

/** A foot meeting the ground this frame: -1 left, 1 right, 0 neither. */
export type Footfall = -1 | 0 | 1;

export interface Seeker {
  root: THREE.Group;
  /** Poses the character and reports the stride contact made in this frame, if any. */
  update(pose: SeekerPose, dt: number): Footfall;
  /** Puts on or takes off the Reed crown and the Spool guards. Both start off. Instant and allocation-free. */
  fit(crown: boolean, guards: boolean): void;
  dispose(): void;
}

const MAX_DT = 0.05;

/** What a roll rests on is measured over the body and the separately drawn head together. */
function joinOutline(...parts: THREE.BufferGeometry[]): THREE.BufferGeometry {
  const joined = new THREE.BufferGeometry();
  for (const [name, size] of [['position', 3], ['skinIndex', 4], ['skinWeight', 4]] as const) {
    const sources = parts.map((part) => part.getAttribute(name));
    const out = new Float32Array(sources.reduce((n, source) => n + source.count, 0) * size);
    let at = 0;
    for (const source of sources) {
      for (let i = 0; i < source.count; i++) for (let c = 0; c < size; c++) out[at++] = source.getComponent(i, c);
    }
    joined.setAttribute(name, new THREE.BufferAttribute(out, size));
  }
  return joined;
}

/**
 * The playable Seeker: one skinned body, one mesh for all loose cloth and one contact shadow (3 draw calls), two more for
 * the sculpted head and its eyes, and one more while any workshop piece is fitted.
 *
 * `head` comes from `loadSeekerHead()` and belongs to the Seeker from here on. Without it a plain modelled head stands in.
 */
export function createSeeker(scene: THREE.Scene, head?: SeekerHead): Seeker {
  const root = new THREE.Group();
  root.name = 'Seeker';

  const detail = createDetailTexture();
  const uniforms = createUniforms(detail);
  const { bones, skeleton } = createRig();
  const bodyGeometry = buildSeekerBody(head !== undefined);
  const bodyMaterial = createBodyMaterial(uniforms);
  const body = new THREE.SkinnedMesh(bodyGeometry, bodyMaterial);
  body.name = 'SeekerBody';
  body.castShadow = true;
  body.receiveShadow = true;
  body.frustumCulled = false;
  body.add(bones[B.hips]!);
  body.bind(skeleton, new THREE.Matrix4());

  const cloth = new SeekerCloth();
  const clothTexture = createClothTexture(cloth.charts);
  const clothMaterial = createClothMaterial(uniforms, clothTexture, ATLAS_METRES);
  const cloak = new THREE.Mesh(cloth.geometry, clothMaterial);
  cloak.name = 'SeekerCloak';
  cloak.castShadow = true;
  cloak.receiveShadow = true;
  cloak.frustumCulled = false;

  const face: THREE.SkinnedMesh<THREE.BufferGeometry, THREE.MeshStandardMaterial>[] = [];
  if (head) {
    for (const [name, geometry, material] of [
      ['SeekerHead', head.geometry, createHeadMaterial(uniforms, head.map, head.normalMap)],
      ['SeekerEyes', buildEyes(), createEyeMaterial(uniforms)],
    ] as const) {
      const mesh = new THREE.SkinnedMesh(geometry, material);
      mesh.name = name;
      mesh.castShadow = name === 'SeekerHead';
      mesh.receiveShadow = true;
      mesh.frustumCulled = false;
      mesh.bind(skeleton, new THREE.Matrix4());
      face.push(mesh);
    }
  }

  const supports = collectSupports(head ? joinOutline(bodyGeometry, head.geometry) : bodyGeometry, bindPosition);
  const finery = buildFinery(supports);
  const worn = new THREE.SkinnedMesh(finery.geometry, bodyMaterial);
  worn.name = 'SeekerFinery';
  worn.castShadow = true;
  worn.receiveShadow = true;
  worn.frustumCulled = false;
  worn.bind(skeleton, new THREE.Matrix4());
  let fitted = false;
  // Drawn once with nothing in range, during warmup, so its buffers are on the GPU before the first fitting.
  let primed = false;
  worn.onAfterRender = () => { primed = true; };

  const contact = createContactShadow();
  contact.mesh.frustumCulled = false;
  root.add(body, cloak, worn, ...face, contact.mesh);
  scene.add(root);

  const animator = new SeekerAnimator(bones, supports);
  const frame: ClothFrame = {
    x: 0, y: 0, z: 0, yaw: 0, groundY: 0, slopeX: 0, slopeZ: 0, speed: 0, time: 0, roll: 0,
  };
  const up = new THREE.Vector3(0, 1, 0);
  const slope = new THREE.Vector3();
  let visibility = -1;
  let disposed = false;

  const shade = (pose: SeekerPose): void => {
    const base = pose.grounded ? pose.y : Math.min(pose.groundY, pose.y);
    const height = Math.max(0, pose.y - base);
    // World slope → root space normal.
    const s = Math.sin(pose.yaw), c = Math.cos(pose.yaw);
    const gx = animator.slopeX * c - animator.slopeZ * s, gz = animator.slopeX * s + animator.slopeZ * c;
    slope.set(-gx, 1, -gz).normalize();
    contact.mesh.quaternion.setFromUnitVectors(up, slope);
    contact.mesh.position.set(0, base - pose.y + 0.018, 0);
    const air = 1 - smooth(0.05, 2.6, height);
    const tuck = animator.tuck;
    const l = animator.footL, r = animator.footR;
    const near = visibility * (1 - tuck) * (1 - smooth(0, 0.5, height));
    contact.footL.set(l.x, l.z, 0.62 * near * (1 - smooth(0.0, 0.22, l.lift)));
    contact.footR.set(r.x, r.z, 0.62 * near * (1 - smooth(0.0, 0.22, r.lift)));
    contact.body.set(0, 0, 0.5 + height * 0.16 + tuck * 0.1, visibility * (0.34 + 0.3 * tuck) * air);
  };

  return {
    root,
    update(pose, rawDt) {
      if (disposed) return 0;
      const dt = clamp(Number.isFinite(rawDt) ? rawDt : 0, 0, MAX_DT);
      root.position.set(pose.x, pose.y, pose.z);
      root.rotation.set(0, pose.yaw, 0);

      animator.update(pose, dt, root);
      if (animator.teleported) cloth.reset();

      frame.x = pose.x; frame.y = pose.y; frame.z = pose.z; frame.yaw = pose.yaw;
      frame.groundY = pose.grounded ? pose.y : Math.min(pose.groundY, pose.y);
      frame.slopeX = animator.slopeX; frame.slopeZ = animator.slopeZ;
      frame.speed = animator.speed; frame.time = animator.time; frame.roll = animator.tuck;
      cloth.update(bones, frame, dt);

      const target = clamp(pose.visibility, 0, 1);
      visibility = visibility < 0 ? target : visibility + (target - visibility) * (1 - Math.exp(-18 * dt));
      if (Math.abs(target - visibility) < 0.004) visibility = target;
      uniforms.uVisibility.value = visibility;
      uniforms.uPulse.value = 1 + 0.16 * Math.sin(animator.time * 2.2);
      const shown = visibility > 0.02;
      body.visible = shown;
      cloak.visible = shown;
      for (const mesh of face) mesh.visible = shown;
      worn.visible = shown && (fitted || !primed);
      contact.mesh.visible = shown;
      shade(pose);
      return animator.footfall;
    },
    fit(crown, guards) {
      if (disposed) return;
      fitted = crown || guards;
      animator.supports = finery.wear(crown, guards);
      worn.visible = body.visible && (fitted || !primed);
    },
    dispose() {
      if (disposed) return;
      disposed = true;
      root.removeFromParent();
      bodyGeometry.dispose();
      finery.geometry.dispose();
      bodyMaterial.dispose();
      for (const mesh of face) {
        mesh.geometry.dispose();
        mesh.material.dispose();
      }
      if (head) {
        for (const texture of [head.map, head.normalMap]) {
          texture.dispose();
          if (typeof ImageBitmap !== 'undefined' && texture.image instanceof ImageBitmap) texture.image.close();
        }
      }
      cloth.geometry.dispose();
      clothMaterial.dispose();
      clothTexture.dispose();
      detail.dispose();
      contact.mesh.geometry.dispose();
      contact.mesh.material.dispose();
      skeleton.dispose();
      root.clear();
    },
  };
}
