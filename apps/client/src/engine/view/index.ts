import {
  ACESFilmicToneMapping,
  Color,
  PCFShadowMap,
  PerspectiveCamera,
  SRGBColorSpace,
  Scene,
  WebGLRenderer,
} from 'three';
import type { Object3D } from 'three';
import { createFog, installShaderPatch } from './atmosphere';
import { CameraRig } from './cameraRig';
import type { SphereCast, ViewPose } from './cameraRig';
import { disposeScene } from './disposeScene';
import { PostPipeline } from './postPipeline';
import { VIEW_PRESETS } from './presets';
import type { ViewQuality } from './presets';
import { ResolutionGovernor } from './resolutionGovernor';
import { Sky } from './sky';
import { SunRig } from './sunRig';

export { Glide } from './glide';
export type { Lens, SphereCast, ViewPose } from './cameraRig';
export type { ViewQuality } from './presets';
export { SUN_DIRECTION } from './atmosphere';

export interface View {
  readonly scene: Scene;
  readonly camera: PerspectiveCamera;
  /** Moves camera, sky and shadows; returns hero visibility from 0 (hide) to 1. */
  update(pose: ViewPose, dt: number, timeSeconds: number): number;
  /** Whether the camera can orbit from this pose to another angle without being pushed in. */
  canOrbit(pose: ViewPose, yaw: number, pitch: number): boolean;
  render(): void;
  /** Compiles shaders and uploads all assets. Call after the world and hero are in the scene. */
  warmup(): Promise<void>;
  /** Reads the canvas client size and device pixel ratio. */
  resize(): void;
  setQuality(quality: ViewQuality): void;
  /** Scales the glow on lit technology; 0 turns it off, 0.6 is the default. */
  setBloomStrength(strength: number): void;
  /** Frees the renderer and every GPU resource in the scene. */
  dispose(): void;
}

export function createView(canvas: HTMLCanvasElement, cast: SphereCast, quality: ViewQuality): View {
  const patch = installShaderPatch();
  let renderer: WebGLRenderer;
  try {
    // Antialiasing and depth live in the HDR target; the canvas only receives the composite.
    renderer = new WebGLRenderer({
      canvas,
      antialias: false,
      alpha: false,
      depth: false,
      stencil: false,
      powerPreference: 'high-performance',
    });
  } catch (error) {
    patch.release();
    throw error;
  }
  renderer.outputColorSpace = SRGBColorSpace;
  renderer.toneMapping = ACESFilmicToneMapping;
  renderer.toneMappingExposure = 1;
  renderer.shadowMap.enabled = true;
  renderer.shadowMap.type = PCFShadowMap;
  renderer.setClearColor(new Color(0x9ccfd8), 1);

  const scene = new Scene();
  scene.name = 'calyx-view';
  scene.fog = createFog();
  const camera = new PerspectiveCamera(60, 16 / 9, 0.1, 550);
  camera.name = 'calyx-camera';

  const rig = new CameraRig(camera, cast);
  const sun = new SunRig(scene, patch.cascades);
  const sky = new Sky(renderer, scene);
  const post = new PostPipeline(renderer);
  const governor = new ResolutionGovernor();

  let preset = VIEW_PRESETS[quality];
  let width = 1;
  let height = 1;
  let disposed = false;
  let warming = 0;

  const allocate = (): void => {
    const bufferWidth = canvas.width;
    const bufferHeight = canvas.height;
    const budget = Math.min(1, Math.sqrt(preset.pixelBudget / (bufferWidth * bufferHeight)));
    const scale = budget * governor.scale;
    post.configure(
      Math.max(1, Math.round(bufferWidth * scale)),
      Math.max(1, Math.round(bufferHeight * scale)),
      preset,
    );
  };

  const resize = (): void => {
    if (disposed) return;
    // A collapsed or hidden canvas reports zero; keep the last usable size.
    if (canvas.clientWidth > 0 && canvas.clientHeight > 0) {
      width = canvas.clientWidth;
      height = canvas.clientHeight;
    }
    renderer.setPixelRatio(Math.min(window.devicePixelRatio || 1, preset.maxDpr));
    renderer.setSize(width, height, false);
    camera.aspect = width / height;
    rig.resize();
    camera.updateProjectionMatrix();
    governor.pause();
    allocate();
  };

  const applyPreset = (): void => {
    sun.configure(preset.nearShadowSize, preset.farShadowSize);
    sky.configure(preset.cloudSize, preset.birds);
    governor.reset();
    resize();
  };

  const onContextRestored = (): void => {
    if (disposed) return;
    sky.restore();
    sun.refresh();
  };
  canvas.addEventListener('webglcontextrestored', onContextRestored);

  const teardown = (): void => {
    canvas.removeEventListener('webglcontextrestored', onContextRestored);
    sky.dispose();
    sun.dispose();
    post.dispose();
    disposeScene(scene);
    renderer.setRenderTarget(null);
    renderer.dispose();
    patch.release();
  };

  applyPreset();

  return {
    scene,
    camera,

    update(pose, dt, timeSeconds) {
      if (disposed) return 1;
      const visibility = rig.update(pose, dt);
      sun.update(pose.x, pose.y, pose.z, pose.yaw, dt);
      sky.update(timeSeconds);
      return visibility;
    },

    canOrbit: (pose, yaw, pitch) => rig.canOrbit(pose, yaw, pitch),

    render() {
      if (disposed) return;
      if (warming === 0 && governor.tick(performance.now())) allocate();
      post.render(scene, camera, sun.arenaShadow);
    },

    async warmup() {
      if (disposed) return;
      warming += 1;
      const unculled: Object3D[] = [];
      try {
        // Programs depend on the bound target's colour space, so compile against the HDR one.
        renderer.setRenderTarget(post.sceneTarget);
        const compiled = renderer.compileAsync(scene, camera);
        renderer.setRenderTarget(null);
        await compiled;
        if (disposed) return;

        // One full frame with culling off uploads every buffer and texture and builds the
        // shadow and post programs, so turning around for the first time cannot hitch.
        scene.traverse((object) => {
          if (!object.frustumCulled) return;
          object.frustumCulled = false;
          unculled.push(object);
        });
        sun.refresh();
        post.render(scene, camera, sun.arenaShadow);
        sun.refresh();
      } finally {
        for (const object of unculled) object.frustumCulled = true;
        governor.pause();
        warming -= 1;
        // three polls program state while compiling, so an early dispose waits for it.
        if (disposed && warming === 0) teardown();
      }
    },

    resize,

    setQuality(next) {
      if (disposed || VIEW_PRESETS[next] === preset) return;
      preset = VIEW_PRESETS[next];
      applyPreset();
    },

    setBloomStrength(strength) {
      post.bloomStrength = Math.max(0, strength);
    },

    dispose() {
      if (disposed) return;
      disposed = true;
      if (warming === 0) teardown();
    },
  };
}
