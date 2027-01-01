import * as THREE from 'three';
import type { CombatPose } from '@calyx/shared/combat-types';
import { SeekerAnimator, collectSupports } from './seeker/animator';
import { SeekerCloth } from './seeker/cloth';
import type { ClothFrame } from './seeker/cloth';
import { ATLAS_METRES, createClothTexture } from './seeker/clothTexture';
import { createDetailTexture } from './seeker/detailTexture';
import { CombatRig } from './seeker/combat/rig';
import { buildEyes } from './seeker/eyes';
import { buildFinery } from './seeker/finery';
import type { Finery } from './seeker/finery';
import { clamp, smooth } from './seeker/geometry';
import { applyIdentity, identityDye, prepareIdentities } from './seeker/identity';
import { createBodyMaterial, createClothMaterial, createContactShadow, createEyeMaterial, createHeadMaterial, createUniforms } from './seeker/materials';
import { buildSeekerBody } from './seeker/model';
import { reduce } from './seeker/reduced';
import type { Reduced } from './seeker/reduced';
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
  /** What the hands are doing. Without it, or with nothing equipped, both weapons ride on the back. */
  combat?: CombatPose;
}

/** A foot meeting the ground this frame: -1 left, 1 right, 0 neither. */
export type Footfall = -1 | 0 | 1;

export interface Seeker {
  root: THREE.Group;
  /** Use the server's display name for the same appearance on every client. Empty returns to the solo kit. */
  identify(name: string): void;
  /** Poses the character and reports the stride contact made in this frame, if any. */
  update(pose: SeekerPose, dt: number): Footfall;
  /** Puts on or takes off the Reed crown and the Spool guards. Both start off. Instant and allocation-free. */
  fit(crown: boolean, guards: boolean): void;
  /**
   * Another person in the same make of kit, with a pose, outfit and cloth of their own. Meshes and textures are
   * shared, and freed with the last Seeker using them, whichever that is.
   */
  twin(scene: THREE.Scene, options?: TwinOptions): Twin;
  dispose(): void;
}

/** How closely a twin is being looked at: 0 up close, 1 across a clearing, 2 far off. */
export type Detail = 0 | 1 | 2;

export interface TwinOptions {
  /** Cloth colour in place of the oxblood. */
  dye?: THREE.ColorRepresentation;
  /** Shadow cameras whose maps are kept between frames. Anyone moving would leave their shadow behind in one. */
  keptShadows?: ReadonlySet<THREE.Camera>;
}

export interface Twin extends Omit<Seeker, 'twin'> {
  detail: Detail;
  /**
   * As for any Seeker. `every` is how many frames apart the cloth is simulated, more coarsely when it is over one;
   * in between it rides along as it hung.
   */
  update(pose: SeekerPose, dt: number, every?: number): Footfall;
  /** Hides them at no further cost. The next update takes up their pose afresh. */
  rest(): void;
  /** World position of the head joint as last posed. */
  head(out: THREE.Vector3): THREE.Vector3;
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

/** Merging distance in metres for the two lighter versions: under a pixel at the range each is shown. */
const LIGHTER = [0.012, 0.028] as const;
/** Everything a twin wears stays inside this, in any pose. */
const REACH = new THREE.Sphere(new THREE.Vector3(0, 0.95, 0), 1.6);

/** What all Seekers of one make draw from. */
interface Kit {
  detail: THREE.Texture;
  body: THREE.BufferGeometry;
  finery: Finery;
  cloth: SeekerCloth;
  clothTexture: THREE.Texture;
  head: SeekerHead | undefined;
  eyes: THREE.BufferGeometry | undefined;
  /** Made for the first twin. The player's own Seeker never draws from these. */
  lighter?: { body: Reduced; finery: Reduced; head: Reduced | undefined };
  users: number;
}

function createKit(head?: SeekerHead): Kit {
  const body = buildSeekerBody(head !== undefined), cloth = new SeekerCloth();
  const supports = collectSupports(head ? joinOutline(body, head.geometry) : body, bindPosition);
  return {
    detail: createDetailTexture(), body, finery: buildFinery(supports), cloth, clothTexture: createClothTexture(cloth.charts),
    head, eyes: head && buildEyes(), users: 0,
  };
}

function lighten(kit: Kit): NonNullable<Kit['lighter']> {
  return kit.lighter ??= {
    body: reduce(kit.body, LIGHTER),
    finery: reduce(kit.finery.geometry, LIGHTER, [kit.finery.split]),
    head: kit.head && reduce(kit.head.geometry, LIGHTER),
  };
}

function release(kit: Kit): void {
  if (--kit.users > 0) return;
  const { head, lighter } = kit;
  for (const geometry of [kit.body, kit.finery.geometry, kit.eyes, head?.geometry, lighter?.body.geometry, lighter?.finery.geometry, lighter?.head?.geometry]) {
    geometry?.dispose();
  }
  kit.clothTexture.dispose();
  kit.detail.dispose();
  for (const texture of head ? [head.map, head.normalMap] : []) {
    texture.dispose();
    if (typeof ImageBitmap !== 'undefined' && texture.image instanceof ImageBitmap) texture.image.close();
  }
}

/**
 * The playable Seeker: one skinned body, one mesh for all loose cloth and one contact shadow (3 draw calls), two more for
 * the sculpted head and its eyes, and one more while any workshop piece is fitted.
 *
 * `head` comes from `loadSeekerHead()` and belongs to the Seeker from here on. Without it a plain modelled head stands in.
 */
export function createSeeker(scene: THREE.Scene, head?: SeekerHead, name = ''): Seeker {
  const hero = assemble(scene, createKit(head));
  if (name) {
    prepareIdentities(hero.root);
    hero.identify(name);
  }
  return hero;
}

function assemble(scene: THREE.Scene, kit: Kit, options?: TwinOptions): Twin & Pick<Seeker, 'twin'> {
  kit.users++;
  const lighter = options && lighten(kit);
  const root = new THREE.Group();
  root.name = 'Seeker';

  const uniforms = createUniforms(kit.detail);
  const dye = (colour?: THREE.ColorRepresentation): void => {
    if (colour === undefined) {
      uniforms.uDye.value.set(0, 0, 0, 0);
      return;
    }
    const { r, g, b } = new THREE.Color(colour);
    uniforms.uDye.value.set(r, g, b, 1);
  };
  dye(options?.dye);
  let identity = '';
  let clearIdentity: (() => void) | undefined;
  const { bones, skeleton } = createRig();
  const bodyMaterial = createBodyMaterial(uniforms);
  const body = new THREE.SkinnedMesh(lighter?.body.geometry ?? kit.body, bodyMaterial);
  body.name = 'SeekerBody';
  body.castShadow = true;
  body.receiveShadow = true;
  body.frustumCulled = false;
  body.add(bones[B.hips]!);
  body.bind(skeleton, new THREE.Matrix4());

  const cloth = kit.cloth.twin();
  const clothMaterial = createClothMaterial(uniforms, kit.clothTexture, ATLAS_METRES);
  const cloak = new THREE.Mesh(cloth.geometry, clothMaterial);
  cloak.name = 'SeekerCloak';
  cloak.castShadow = true;
  cloak.receiveShadow = true;
  cloak.frustumCulled = false;
  cloth.hang(cloak);

  const face: THREE.SkinnedMesh<THREE.BufferGeometry, THREE.MeshStandardMaterial>[] = [];
  if (kit.head && kit.eyes) {
    for (const [name, geometry, material] of [
      ['SeekerHead', lighter?.head?.geometry ?? kit.head.geometry, createHeadMaterial(uniforms, kit.head.map, kit.head.normalMap)],
      ['SeekerEyes', kit.eyes, createEyeMaterial(uniforms)],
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

  const { finery } = kit;
  const worn = new THREE.SkinnedMesh(lighter?.finery.geometry ?? finery.geometry, bodyMaterial);
  worn.name = 'SeekerFinery';
  worn.castShadow = true;
  worn.receiveShadow = true;
  worn.frustumCulled = false;
  worn.bind(skeleton, new THREE.Matrix4());
  let fitted = false;
  // Drawn once with nothing in range, during warmup, so its buffers are on the GPU before the first fitting.
  let primed = options !== undefined;
  if (!primed) worn.onAfterRender = () => { primed = true; };

  const contact = createContactShadow();
  contact.mesh.frustumCulled = false;
  root.add(body, cloak, worn, ...face, contact.mesh);
  scene.add(root);

  let detail: Detail = 0;
  /** First and last of the piece boundaries drawn: the body is one piece, the finery is crown then guards. */
  const whole = [0, 1] as const, wears: [number, number] = [1, 1];
  if (options && lighter) {
    // Twins share index buffers, so each names their own part of one as it is drawn.
    const show = (mesh: THREE.Mesh, { geometry, marks }: Reduced, piece: readonly [from: number, to: number]): void => {
      const choose = (level: number): void => {
        const at = marks[level]!, from = at[piece[0]]!;
        geometry.setDrawRange(from, at[piece[1]]! - from);
      };
      mesh.onBeforeRender = () => choose(detail);
      mesh.onBeforeShadow = (_renderer, _object, _camera, sun) => {
        if (options.keptShadows?.has(sun)) geometry.setDrawRange(0, 0);
        // A shadow texel is no finer than the first lighter version.
        else choose(Math.max(1, detail));
      };
    };
    show(body, lighter.body, whole);
    if (lighter.head) show(face[0]!, lighter.head, whole);
    show(worn, lighter.finery, wears);
    cloak.onBeforeRender = () => cloth.geometry.setDrawRange(0, Infinity);
    cloak.onBeforeShadow = (_renderer, _object, _camera, sun) => cloth.geometry.setDrawRange(0, options.keptShadows?.has(sun) ? 0 : Infinity);
    for (const mesh of [body, worn, ...face]) {
      mesh.boundingSphere = REACH.clone();
      mesh.frustumCulled = true;
    }
    cloak.frustumCulled = contact.mesh.frustumCulled = true;
  }

  const animator = new SeekerAnimator(bones, finery.supports(false, false));
  const combat = new CombatRig(bones);
  const frame: ClothFrame = {
    x: 0, y: 0, z: 0, yaw: 0, groundY: 0, slopeX: 0, slopeZ: 0, speed: 0, time: 0, roll: 0,
  };
  const up = new THREE.Vector3(0, 1, 0);
  const slope = new THREE.Vector3();
  let visibility = -1;
  /** Seconds and frames since the cloth was last simulated. */
  let undraped = 0, waited = 0;
  const turn = kit.users % 4;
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
    identify(name) {
      if (disposed || name === identity) return;
      identity = name;
      clearIdentity = applyIdentity(root, name);
      dye(name ? identityDye(name) : options?.dye);
    },
    get detail() { return detail; },
    set detail(level) { detail = level; },
    update(asked, rawDt, every = 1) {
      if (disposed) return 0;
      root.visible = true;
      const dt = clamp(Number.isFinite(rawDt) ? rawDt : 0, 0, MAX_DT);
      const pose = combat.before(asked, dt);
      root.position.set(pose.x, pose.y, pose.z);
      root.rotation.set(0, pose.yaw, 0);

      animator.update(pose, dt, root);
      if (animator.teleported) combat.reset();
      combat.update(pose, animator, dt);
      if (animator.teleported) cloth.reset();

      frame.x = pose.x; frame.y = pose.y; frame.z = pose.z; frame.yaw = pose.yaw;
      frame.groundY = pose.grounded ? pose.y : Math.min(pose.groundY, pose.y);
      frame.slopeX = animator.slopeX; frame.slopeZ = animator.slopeZ;
      frame.speed = animator.speed; frame.time = animator.time; frame.roll = animator.tuck;
      undraped = Math.min(undraped + dt, MAX_DT);
      if (++waited >= every || animator.teleported) {
        cloth.update(bones, frame, undraped, every > 1 ? 50 : undefined);
        undraped = 0;
        // People who come into view together still take turns.
        waited = animator.teleported ? turn : 0;
      }

      const target = clamp(pose.visibility, 0, 1);
      visibility = visibility < 0 ? target : visibility + (target - visibility) * (1 - Math.exp(-18 * dt));
      if (Math.abs(target - visibility) < 0.004) visibility = target;
      uniforms.uVisibility.value = visibility;
      uniforms.uPulse.value = 1 + 0.16 * Math.sin(animator.time * 2.2);
      const shown = visibility > 0.02;
      body.visible = shown;
      cloak.visible = shown;
      for (const mesh of face) mesh.visible = shown;
      // Far off, the eyes are smaller than a pixel.
      if (detail === 2 && face[1]) face[1].visible = false;
      worn.visible = shown && (fitted || !primed);
      contact.mesh.visible = shown;
      shade(pose);
      return animator.footfall;
    },
    fit(crown, guards) {
      if (disposed) return;
      fitted = crown || guards;
      wears[0] = crown ? 0 : 1;
      wears[1] = guards ? 2 : 1;
      animator.supports = options ? finery.supports(crown, guards) : finery.wear(crown, guards);
      worn.visible = body.visible && (fitted || !primed);
    },
    twin(into, choices = {}) {
      if (disposed) throw new Error('This Seeker has been disposed');
      return assemble(into, kit, choices);
    },
    rest() {
      root.visible = false;
      visibility = -1;
      animator.restart();
    },
    head: (out) => out.setFromMatrixPosition(bones[B.head]!.matrixWorld),
    dispose() {
      if (disposed) return;
      disposed = true;
      clearIdentity?.();
      root.removeFromParent();
      bodyMaterial.dispose();
      for (const mesh of face) mesh.material.dispose();
      cloth.geometry.dispose();
      clothMaterial.dispose();
      release(kit);
      contact.mesh.geometry.dispose();
      contact.mesh.material.dispose();
      skeleton.dispose();
      root.clear();
    },
  };
}
