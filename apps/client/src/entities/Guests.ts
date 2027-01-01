import * as THREE from 'three';
import { groundHeight } from '@calyx/shared';
import type { Peer } from '@calyx/shared';
import type { Seeker, SeekerPose, Twin } from './Seeker';
import { clamp, smooth } from './seeker/geometry';

/** The other people in the clearing. */
export interface Guests {
  /**
   * Shows exactly the peers given, keyed by id. Call once a frame, after the camera has moved and before rendering.
   * Nothing in `peers` is kept.
   */
  update(peers: readonly Peer[], dt: number): void;
  dispose(): void;
}

/** Wool dyes from the same muted field palette as the kit, one picked by id so everyone sees the same. */
const DYES = [0x35595c, 0x505a38, 0x7a5c30, 0x52445a, 0x414f66, 0x6a5e52] as const;

/** Metres at which the two lighter versions take over, and how far back someone must step to undo it. */
const LIGHTER = [11, 26] as const;
const LINGER = 1.5;
/** Someone this far out of view can still throw a shadow into it under the low sun. */
const PRESENCE = 6;
/** The nearest few have their cloth simulated every frame, the next every other frame, and the rest of a crowd less. */
const DRAPED = [4, 12] as const;
const DRAPED_WITHIN = 10;

/** Plates are at full strength up to the first distance and gone at the second. */
const PLATE_FADE = [42, 56] as const;
/** Text size in pixels, near and far, and the metres over which it shrinks. */
const PLATE_TEXT = [14, 12] as const;
const PLATE_SHRINK = [6, 24] as const;
/** From the head joint to the underside of the plate, clear of hair or of the Reed crown. */
const OVER_HEAD = 0.34;
const OVER_CROWN = 0.47;

interface Guest {
  id: string;
  body: Twin;
  pose: SeekerPose;
  plate: HTMLElement;
  text: Text;
  name: string;
  crown: boolean;
  guards: boolean;
  /** Metres from the lens. */
  distance: number;
  awake: boolean;
  seen: number;
  /** Height last stood at, for landing shadows on steps and ledges. */
  stood: number;
  /** Head relative to the feet, steadied so the plate does not nod with every step. */
  lean: THREE.Vector3;
  /** What the plate's style currently says, so unchanged values are never written. */
  shown: boolean;
  x: number;
  y: number;
  size: number;
  opacity: number;
  order: number;
}

export function createGuests(scene: THREE.Scene, camera: THREE.PerspectiveCamera, canvas: HTMLCanvasElement, hero: Seeker): Guests {
  const document = canvas.ownerDocument;
  // Between the canvas and the HUD, so panels and the compass always cover names.
  const layer = document.createElement('div');
  layer.className = 'calyx-nameplates';
  layer.setAttribute('aria-hidden', 'true');
  layer.style.cssText = 'position:fixed;inset:0;overflow:hidden;pointer-events:none;isolation:isolate;contain:strict';
  canvas.after(layer);

  // The arena-wide shadow map is redrawn only now and then, and would keep showing where people used to be.
  const keptShadows = new Set<THREE.Camera>();
  scene.traverse((object) => {
    const light = object as THREE.DirectionalLight;
    if (light.isDirectionalLight && light.castShadow && !light.shadow.autoUpdate) keptShadows.add(light.shadow.camera);
  });

  // Has the shared lighter meshes made now, while the clearing is loading, rather than as the first person arrives.
  hero.twin(scene).dispose();

  const guests = new Map<string, Guest>();
  /** Nearest first. */
  const order: Guest[] = [];
  const frustum = new THREE.Frustum();
  const clip = new THREE.Matrix4();
  const presence = new THREE.Sphere(new THREE.Vector3(), PRESENCE);
  const head = new THREE.Vector3();
  let frame = 0;
  let disposed = false;

  const admit = (peer: Peer): Guest => {
    const dye = DYES[pick(peer.id, DYES.length)]!;
    const plate = document.createElement('div'), pip = document.createElement('span');
    plate.className = 'calyx-nameplate';
    plate.setAttribute('data-peer-id', peer.id);
    plate.style.cssText = PLATE;
    plate.style.display = 'none';
    pip.style.cssText = PIP;
    const { h, s } = new THREE.Color(dye).getHSL({ h: 0, s: 0, l: 0 });
    pip.style.backgroundColor = `#${new THREE.Color().setHSL(h, Math.min(1, s * 1.8), 0.62).getHexString()}`;
    const label = document.createElement('bdi');
    label.style.cssText = 'overflow:hidden;text-overflow:ellipsis';
    const text = document.createTextNode('');
    label.append(text);
    plate.append(pip, label);
    layer.append(plate);
    const body = hero.twin(scene, { dye, keptShadows });
    // Out of the scene until they have been posed.
    body.rest();
    return {
      id: peer.id, body, plate, text, name: '', crown: false, guards: false,
      pose: { x: 0, y: 0, z: 0, yaw: 0, speed: 0, verticalSpeed: 0, grounded: true, roll: -1, groundY: 0, visibility: 1 },
      distance: 0, awake: false, seen: 0, stood: peer.y, lean: new THREE.Vector3(),
      shown: false, x: NaN, y: NaN, size: 0, opacity: -1, order: -1,
    };
  };

  const dismiss = (guest: Guest): void => {
    guest.body.dispose();
    guest.plate.remove();
    guests.delete(guest.id);
  };

  /** Takes over the peer's latest state. */
  const follow = (guest: Guest, peer: Peer): void => {
    const { pose } = guest;
    pose.x = peer.x; pose.y = peer.y; pose.z = peer.z; pose.yaw = peer.yaw;
    pose.speed = peer.speed; pose.verticalSpeed = peer.verticalSpeed;
    pose.grounded = peer.grounded; pose.roll = peer.roll;
    if (peer.grounded) guest.stood = peer.y;
    // Until they drop below it, whatever they left is still beneath them. After that only the land is known here.
    const land = groundHeight(peer.x, peer.z);
    pose.groundY = peer.grounded ? peer.y : peer.y > guest.stood - 0.05 ? Math.max(land, guest.stood) : land;
    // To the nearest part of the body rather than the feet, and dissolved when the lens is about to enter it.
    const eye = camera.position, up = clamp(eye.y, peer.y + 0.3, peer.y + 1.65);
    guest.distance = Math.hypot(eye.x - peer.x, eye.y - up, eye.z - peer.z);
    pose.visibility = smooth(0.45, 1.1, guest.distance);
    if (peer.name !== guest.name) guest.text.data = guest.name = peer.name;
    if (peer.crown !== guest.crown || peer.guards !== guest.guards) {
      guest.crown = peer.crown;
      guest.guards = peer.guards;
      guest.body.fit(peer.crown, peer.guards);
    }
  };

  const animate = (guest: Guest, rank: number, dt: number): void => {
    const { body, pose, distance, lean } = guest;
    presence.center.set(pose.x, pose.y + 0.95, pose.z);
    if (!frustum.intersectsSphere(presence)) {
      if (guest.awake) body.rest();
      guest.awake = false;
      return;
    }
    const near = LIGHTER[0] + (body.detail > 0 ? -LINGER : 0), far = LIGHTER[1] + (body.detail > 1 ? -LINGER : 0);
    body.detail = distance > far ? 2 : distance > near ? 1 : 0;
    const every = rank < DRAPED[0] && distance < DRAPED_WITHIN ? 1 : distance > LIGHTER[1] ? 4 : rank < DRAPED[1] ? 2 : 3;
    body.update(pose, dt, every);
    body.head(head);
    head.x -= pose.x; head.y -= pose.y; head.z -= pose.z;
    if (guest.awake) lean.lerp(head, 1 - Math.exp(-9 * dt));
    else lean.copy(head);
    guest.awake = true;
  };

  const label = (guest: Guest, rank: number, width: number, height: number, density: number): void => {
    const { pose, lean, plate, distance } = guest, { style } = plate;
    let opacity = guest.awake ? pose.visibility * (1 - smooth(PLATE_FADE[0], PLATE_FADE[1], distance)) : 0;
    if (opacity > 0) {
      head.set(pose.x + lean.x, pose.y + lean.y + (guest.crown ? OVER_CROWN : OVER_HEAD), pose.z + lean.z).applyMatrix4(camera.matrixWorldInverse);
      // Behind the lens a projection comes out mirrored, and looks like a place on screen.
      if (head.z > -camera.near) opacity = 0;
      else {
        head.applyMatrix4(camera.projectionMatrix);
        if (Math.abs(head.x) > 1.15 || Math.abs(head.y) > 1.1) opacity = 0;
      }
    }
    opacity = Math.round(opacity * 50) / 50;
    if (opacity > 0 !== guest.shown) {
      guest.shown = opacity > 0;
      style.display = guest.shown ? 'flex' : 'none';
    }
    if (!guest.shown) return;
    if (opacity !== guest.opacity) style.opacity = String(guest.opacity = opacity);
    // Whole sizes and whole device pixels keep the lettering crisp. It only changes size once well past the halfway mark.
    const size = PLATE_TEXT[0] + (PLATE_TEXT[1] - PLATE_TEXT[0]) * clamp((distance - PLATE_SHRINK[0]) / (PLATE_SHRINK[1] - PLATE_SHRINK[0]), 0, 1);
    if (Math.abs(size - guest.size) > 0.65) style.fontSize = `${guest.size = Math.round(size)}px`;
    const x = Math.round((head.x * 0.5 + 0.5) * width * density) / density;
    const y = Math.round((0.5 - head.y * 0.5) * height * density) / density;
    if (x !== guest.x || y !== guest.y) {
      guest.x = x;
      guest.y = y;
      style.transform = `translate3d(${x}px,${y}px,0)`;
    }
    // Nearer names lie over farther ones.
    const over = order.length - rank;
    if (over !== guest.order) style.zIndex = String(guest.order = over);
  };

  return {
    update(peers, dt) {
      if (disposed) return;
      frame++;
      let admitted = false;
      for (const peer of peers) {
        if (!peer.online || !Number.isFinite(peer.x + peer.y + peer.z + peer.yaw)) continue;
        let guest = guests.get(peer.id);
        if (!guest) {
          // One newcomer a frame, so a full party arriving together does not hitch.
          if (admitted) continue;
          admitted = true;
          guest = admit(peer);
          guests.set(peer.id, guest);
          order.push(guest);
        }
        guest.seen = frame;
        follow(guest, peer);
      }
      let kept = 0;
      for (const guest of order) {
        if (guest.seen !== frame) dismiss(guest);
        else order[kept++] = guest;
      }
      order.length = kept;
      if (kept === 0) return;

      // Insertion sort: almost always in order already, and it allocates nothing.
      for (let i = 1; i < kept; i++) {
        const guest = order[i]!;
        let at = i;
        for (; at > 0 && order[at - 1]!.distance > guest.distance; at--) order[at] = order[at - 1]!;
        order[at] = guest;
      }

      frustum.setFromProjectionMatrix(clip.multiplyMatrices(camera.projectionMatrix, camera.matrixWorldInverse));
      for (let i = 0; i < kept; i++) animate(order[i]!, i, dt);

      const hidden = canvas.hasAttribute('data-hide-hud');
      if (layer.hidden !== hidden) {
        layer.hidden = hidden;
        layer.style.display = hidden ? 'none' : '';
      }
      if (hidden) return;
      const width = canvas.clientWidth, height = canvas.clientHeight, density = document.defaultView?.devicePixelRatio || 1;
      for (let i = 0; i < kept; i++) label(order[i]!, i, width, height, density);
    },
    dispose() {
      if (disposed) return;
      disposed = true;
      for (const guest of order) dismiss(guest);
      order.length = 0;
      layer.remove();
    },
  };
}

const PLATE = [
  // Centred over the anchor and sitting on it, on whole pixels where the browser can round.
  'position:absolute', 'left:0', 'top:0', 'translate:-50% -100%', 'translate:round(-50%,1px) round(-100%,1px)',
  'align-items:center', 'gap:0.5em', 'box-sizing:border-box', 'max-width:16em', 'padding:0.28em 0.7em 0.3em 0.6em',
  'color:#f7f1e6', 'font-weight:600', 'line-height:1.25', 'letter-spacing:0.01em', 'white-space:nowrap',
  'background:#09141bdb', 'border:1px solid #f5efe42e', 'border-radius:4px', 'box-shadow:0 1px 5px #050a0e59',
  'pointer-events:none', 'user-select:none', 'will-change:transform',
].join(';');

/** A chip of the wearer's own cloth. */
const PIP = 'flex:none;width:0.5em;height:0.5em;rotate:45deg;border-radius:1px';

/** The same choice for the same id on every machine. */
function pick(id: string, count: number): number {
  let hash = 2166136261;
  for (let i = 0; i < id.length; i++) hash = Math.imul(hash ^ id.charCodeAt(i), 16777619);
  return ((hash ^ (hash >>> 15)) >>> 0) % count;
}
