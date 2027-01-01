import { Color, DirectionalLight, Group, HemisphereLight, Vector3 } from 'three';
import type { DirectionalLightShadow, Scene } from 'three';
import { SUN_DIRECTION } from './atmosphere';

const SUN_COLOR = new Color('#ffcb8f');
/** A low sun grazes the ground, so it needs more power to keep the meadow bright. */
const SUN_INTENSITY = 6.8;

/** Half extents of the hero-following shadow box, in metres across and along the light view. */
const NEAR_WIDTH = 15;
const NEAR_HEIGHT = 12.5;
/** Half extents of the cached arena shadow box. */
const FAR_WIDTH = 62;
const FAR_HEIGHT = 50;
const FAR_CENTRE = new Vector3(0, 2, -6);
/** The near box leans this far ahead of the camera, where shadows are seen most. */
const LOOK_AHEAD = 4;
/**
 * The cached map also contains the hero as they stood when it was drawn. Refreshing
 * within this distance keeps that stale silhouette inside the near box, where it is unused.
 */
const FAR_REFRESH_DISTANCE = 4.5;
/** Times after start at which the cached map is redrawn to catch late-loading props. */
const SETTLE_TIMES = [0.25, 1, 3] as const;

const AXIS_RIGHT = new Vector3(0, 1, 0).cross(SUN_DIRECTION).normalize();
const AXIS_UP = new Vector3().crossVectors(SUN_DIRECTION, AXIS_RIGHT).normalize();
const scratch = new Vector3();

function createShadowLight(name: string, width: number, height: number, reach: number): DirectionalLight {
  const light = new DirectionalLight(SUN_COLOR, 0);
  light.name = name;
  light.castShadow = true;
  const { camera } = light.shadow;
  camera.left = -width;
  camera.right = width;
  camera.top = height;
  camera.bottom = -height;
  camera.near = 1;
  camera.far = reach * 2;
  camera.updateProjectionMatrix();
  return light;
}

function setShadowSize(light: DirectionalLight, size: number, width: number, softness: number): void {
  const { shadow } = light;
  if (shadow.mapSize.x !== size) {
    shadow.mapSize.set(size, size);
    shadow.map?.dispose();
    shadow.map = null;
  }
  const texel = (width * 2) / size;
  shadow.radius = softness;
  shadow.normalBias = 0.012 + texel * 1.1;
  shadow.bias = -(0.006 + texel * 0.45) / (shadow.camera.far - shadow.camera.near);
  shadow.needsUpdate = true;
}

/** Golden sun with a sharp hero shadow map, a cached arena map and cool sky fill. */
export class SunRig {
  readonly group = new Group();

  private readonly near = createShadowLight('calyx-sun', NEAR_WIDTH, NEAR_HEIGHT, 90);
  private readonly far: DirectionalLight | null;
  private readonly farCapture = new Vector3(Infinity, Infinity, Infinity);
  private elapsed = 0;
  private settleStep = 0;

  constructor(scene: Scene, cascades: boolean) {
    this.group.name = 'calyx-light-rig';
    const sky = new HemisphereLight('#a3c4e0', '#8c7f58', 0.40);
    sky.name = 'calyx-sky-fill';
    this.near.intensity = SUN_INTENSITY;
    // The near light must stay first: the cascade shader reads shadow light 0 as the sharp map.
    this.group.add(sky, this.near, this.near.target);

    if (cascades) {
      this.far = createShadowLight('calyx-sun-arena-shadow', FAR_WIDTH, FAR_HEIGHT, 150);
      this.far.shadow.autoUpdate = false;
      this.far.target.position.copy(FAR_CENTRE);
      this.far.position.copy(FAR_CENTRE).addScaledVector(SUN_DIRECTION, 150);
      this.group.add(this.far, this.far.target);
    } else {
      this.far = null;
      const { camera } = this.near.shadow;
      camera.left = -FAR_WIDTH;
      camera.right = FAR_WIDTH;
      camera.top = FAR_HEIGHT;
      camera.bottom = -FAR_HEIGHT;
      camera.far = 300;
      camera.updateProjectionMatrix();
      this.near.target.position.copy(FAR_CENTRE);
      this.near.position.copy(FAR_CENTRE).addScaledVector(SUN_DIRECTION, 150);
    }
    scene.add(this.group);
    scene.environmentIntensity = 0.76;
  }

  configure(nearSize: number, farSize: number): void {
    if (this.far === null) {
      setShadowSize(this.near, farSize, FAR_WIDTH, 1.2);
      return;
    }
    setShadowSize(this.near, nearSize, NEAR_WIDTH, 1.7);
    setShadowSize(this.far, farSize, FAR_WIDTH, 1.1);
  }

  /** The cached arena map with its world-to-shadow matrix, for light shafts; null without cascades. */
  get arenaShadow(): DirectionalLightShadow | null {
    return this.far?.shadow ?? null;
  }

  refresh(): void {
    if (this.far !== null) this.far.shadow.needsUpdate = true;
  }

  update(x: number, y: number, z: number, yaw: number, dt: number): void {
    if (this.far === null) return;

    // Move the box in whole texels so shadow edges never crawl.
    const texel = (NEAR_WIDTH * 2) / this.near.shadow.mapSize.x;
    const texelUp = (NEAR_HEIGHT * 2) / this.near.shadow.mapSize.y;
    scratch.set(x - Math.sin(yaw) * LOOK_AHEAD, y + 1, z - Math.cos(yaw) * LOOK_AHEAD);
    const right = scratch.dot(AXIS_RIGHT);
    const up = scratch.dot(AXIS_UP);
    scratch
      .addScaledVector(AXIS_RIGHT, Math.round(right / texel) * texel - right)
      .addScaledVector(AXIS_UP, Math.round(up / texelUp) * texelUp - up);
    this.near.target.position.copy(scratch);
    this.near.position.copy(scratch).addScaledVector(SUN_DIRECTION, 90);

    this.elapsed += dt;
    const settle = SETTLE_TIMES[this.settleStep];
    const settling = settle !== undefined && this.elapsed >= settle;
    if (settling) this.settleStep += 1;
    const moved = Math.hypot(x - this.farCapture.x, y - this.farCapture.y, z - this.farCapture.z);
    if (settling || moved > FAR_REFRESH_DISTANCE) {
      this.farCapture.set(x, y, z);
      this.far.shadow.needsUpdate = true;
    }
  }

  dispose(): void {
    this.group.removeFromParent();
    this.near.dispose();
    this.far?.dispose();
  }
}
