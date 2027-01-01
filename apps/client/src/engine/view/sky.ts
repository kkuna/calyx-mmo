import {
  BackSide,
  BoxGeometry,
  BufferAttribute,
  BufferGeometry,
  DoubleSide,
  Group,
  InstancedBufferAttribute,
  InstancedBufferGeometry,
  LinearFilter,
  Mesh,
  OrthographicCamera,
  PMREMGenerator,
  RGBAFormat,
  Scene,
  ShaderMaterial,
  UniformsLib,
  UniformsUtils,
  Vector2,
  WebGLRenderTarget,
} from 'three';
import type { WebGLRenderer } from 'three';
import {
  BIRD_FRAGMENT,
  BIRD_VERTEX,
  CLOUD_BAKE_FRAGMENT,
  CLOUD_BAKE_VERTEX,
  SKY_FRAGMENT,
  SKY_VERTEX,
} from './skyShaders';

const MAX_BIRDS = 7;
/** The bake is split into tiles so no single draw can stall a weak GPU. */
const BAKE_TILES = 8;
const ENVIRONMENT_SIZE = 128;

function createBirdGeometry(): InstancedBufferGeometry {
  const geometry = new InstancedBufferGeometry();
  // A flat silhouette in the screen plane: two tapered, bent wings around a slim body.
  const wing = (side: number): number[] => {
    const shoulderTop = [0, 0.1, 0];
    const shoulderLow = [0, -0.13, 0];
    const wristTop = [0.58 * side, 0.14, 0];
    const wristLow = [0.54 * side, -0.08, 0];
    const tip = [1.35 * side, -0.02, 0];
    return [shoulderTop, shoulderLow, wristLow, shoulderTop, wristLow, wristTop, wristTop, wristLow, tip].flat();
  };
  const body = [-0.13, 0, 0, 0.13, 0, 0, 0, 0.17, 0, -0.13, 0, 0, 0, -0.21, 0, 0.13, 0, 0];
  geometry.setAttribute(
    'position',
    new BufferAttribute(new Float32Array([...wing(-1), ...wing(1), ...body]), 3),
  );

  const orbits = new Float32Array(MAX_BIRDS * 4);
  const scales = new Float32Array(MAX_BIRDS);
  for (let i = 0; i < MAX_BIRDS; i++) {
    // Two loose flocks on staggered orbits.
    const flock = i % 3 === 2 ? 1 : 0;
    const spread = (i * 0.618034) % 1;
    orbits[i * 4] = (flock === 0 ? 46 : 70) + spread * 9;
    orbits[i * 4 + 1] = (flock === 0 ? 40 : 54) + ((i * 0.37) % 1) * 8;
    orbits[i * 4 + 2] = (flock === 0 ? 1.1 : 3.7) + i * 0.085 + spread * 0.05;
    orbits[i * 4 + 3] = flock === 0 ? 0.082 : 0.061;
    scales[i] = 0.95 + spread * 0.4;
  }
  geometry.setAttribute('aOrbit', new InstancedBufferAttribute(orbits, 4));
  geometry.setAttribute('aScale', new InstancedBufferAttribute(scales, 1));
  return geometry;
}

/** Sky dome with baked volumetric clouds, distant birds and the image-based light derived from them. */
export class Sky {
  readonly group = new Group();

  private readonly domeUniforms = {
    uClouds: { value: null as WebGLRenderTarget['texture'] | null },
    uDrift: { value: new Vector2() },
  };
  private readonly domeGeometry = new BoxGeometry(2, 2, 2);
  private readonly domeMaterial: ShaderMaterial;
  private readonly birdGeometry = createBirdGeometry();
  private readonly birdMaterial: ShaderMaterial;
  private readonly birdTime = { value: 0 };
  private readonly birds: Mesh;
  private clouds: WebGLRenderTarget | null = null;
  private environment: WebGLRenderTarget | null = null;

  constructor(
    private readonly renderer: WebGLRenderer,
    private readonly scene: Scene,
  ) {
    this.group.name = 'calyx-sky';

    this.domeMaterial = new ShaderMaterial({
      name: 'calyx-sky',
      uniforms: this.domeUniforms,
      vertexShader: SKY_VERTEX,
      fragmentShader: SKY_FRAGMENT,
      side: BackSide,
      depthWrite: false,
    });
    const dome = new Mesh(this.domeGeometry, this.domeMaterial);
    dome.name = 'calyx-sky-dome';
    dome.frustumCulled = false;
    dome.matrixAutoUpdate = false;
    // Drawn after the opaque world so hidden sky pixels are never shaded.
    dome.renderOrder = 1000;
    dome.raycast = () => {};

    this.birdMaterial = new ShaderMaterial({
      name: 'calyx-birds',
      uniforms: { ...UniformsUtils.clone(UniformsLib.fog), uTime: this.birdTime },
      vertexShader: BIRD_VERTEX,
      fragmentShader: BIRD_FRAGMENT,
      side: DoubleSide,
      fog: true,
    });
    this.birds = new Mesh(this.birdGeometry, this.birdMaterial);
    this.birds.name = 'calyx-birds';
    this.birds.frustumCulled = false;
    this.birds.matrixAutoUpdate = false;
    this.birds.raycast = () => {};

    this.group.add(dome, this.birds);
    scene.add(this.group);
  }

  configure(cloudSize: number, birds: number): void {
    this.birds.visible = birds > 0;
    this.birdGeometry.instanceCount = Math.min(birds, MAX_BIRDS);
    const size = Math.min(cloudSize, this.renderer.capabilities.maxTextureSize);
    if (this.clouds !== null && this.clouds.width === size) return;
    this.bake(size);
  }

  /** Repaints GPU-only textures, which a lost WebGL context discards. */
  restore(): void {
    if (this.clouds !== null) this.bake(this.clouds.width);
  }

  update(time: number): void {
    this.birdTime.value = time;
    // A slow bounded sway keeps the composed skyline and its painted light aligned with the sun.
    this.domeUniforms.uDrift.value.set(Math.sin(time * 0.0031) * 0.16, Math.sin(time * 0.0047 + 0.6) * 0.2 - 0.113);
  }

  dispose(): void {
    this.scene.remove(this.group);
    this.scene.environment = null;
    this.domeGeometry.dispose();
    this.domeMaterial.dispose();
    this.birdGeometry.dispose();
    this.birdMaterial.dispose();
    this.clouds?.dispose();
    this.environment?.dispose();
    this.clouds = null;
    this.environment = null;
  }

  private bake(size: number): void {
    const { renderer } = this;
    this.clouds?.dispose();
    const target = new WebGLRenderTarget(size, size, {
      format: RGBAFormat,
      minFilter: LinearFilter,
      magFilter: LinearFilter,
      generateMipmaps: false,
      depthBuffer: false,
    });
    target.texture.name = 'calyx-clouds';

    const geometry = new BufferGeometry();
    geometry.setAttribute('position', new BufferAttribute(new Float32Array([-1, -1, 0, 3, -1, 0, -1, 3, 0]), 3));
    geometry.setAttribute('uv', new BufferAttribute(new Float32Array([0, 0, 2, 0, 0, 2]), 2));
    const material = new ShaderMaterial({
      name: 'calyx-cloud-bake',
      vertexShader: CLOUD_BAKE_VERTEX,
      fragmentShader: CLOUD_BAKE_FRAGMENT,
      depthTest: false,
      depthWrite: false,
    });
    const triangle = new Mesh(geometry, material);
    triangle.frustumCulled = false;
    const bakeScene = new Scene();
    bakeScene.add(triangle);
    const camera = new OrthographicCamera(-1, 1, 1, -1, 0, 1);

    const previousTarget = renderer.getRenderTarget();
    const previousAutoClear = renderer.autoClear;
    renderer.autoClear = false;
    target.scissorTest = true;
    const tile = Math.ceil(size / BAKE_TILES);
    for (let y = 0; y < BAKE_TILES; y++) {
      for (let x = 0; x < BAKE_TILES; x++) {
        target.scissor.set(x * tile, y * tile, tile, tile);
        renderer.setRenderTarget(target);
        renderer.render(bakeScene, camera);
      }
    }
    renderer.autoClear = previousAutoClear;
    geometry.dispose();
    material.dispose();

    this.clouds = target;
    this.domeUniforms.uClouds.value = target.texture;
    this.captureEnvironment();
    renderer.setRenderTarget(previousTarget);
  }

  private captureEnvironment(): void {
    this.environment?.dispose();
    const material = new ShaderMaterial({
      name: 'calyx-sky-environment',
      defines: { CALYX_ENV: '' },
      uniforms: { uClouds: this.domeUniforms.uClouds, uDrift: { value: new Vector2() } },
      vertexShader: SKY_VERTEX,
      fragmentShader: SKY_FRAGMENT,
      side: BackSide,
      depthWrite: false,
    });
    const probe = new Mesh(this.domeGeometry, material);
    probe.frustumCulled = false;
    const probeScene = new Scene();
    probeScene.add(probe);
    const generator = new PMREMGenerator(this.renderer);
    this.environment = generator.fromScene(probeScene, 0, 0.1, 10, { size: ENVIRONMENT_SIZE });
    generator.dispose();
    material.dispose();
    this.scene.environment = this.environment.texture;
  }
}
