import {
  AdditiveBlending,
  BufferAttribute,
  BufferGeometry,
  DepthTexture,
  HalfFloatType,
  LinearFilter,
  Mesh,
  NoBlending,
  OrthographicCamera,
  RGBAFormat,
  Scene,
  ShaderMaterial,
  UnsignedByteType,
  UnsignedIntType,
  Vector2,
  Vector3,
  WebGLRenderTarget,
} from 'three';
import type { DirectionalLightShadow, IUniform, PerspectiveCamera, Texture, WebGLRenderer } from 'three';
import {
  AIR_FILTER_FRAGMENT,
  AIR_GATHER_FRAGMENT,
  AIR_RESOLVE_GLSL,
  SHAFT_PHASE_GLSL,
  aimAir,
  createAirTarget,
  createAirUniforms,
} from './airPass';
import { SUN_DIRECTION } from './atmosphere';
import type { ViewPreset } from './presets';

const MAX_BLOOM_LEVELS = 5;

const FULLSCREEN_VERTEX = /* glsl */ `
varying vec2 vUv;
void main() {
	vUv = uv;
	gl_Position = vec4( position.xy, 0.0, 1.0 );
}
`;

/**
 * Bright pass. Lit technology (cyan, over 1.0) passes at full strength; warm light such
 * as the sun disc and sunlit cloud rims contributes only a faint glow.
 */
const PREFILTER_FRAGMENT = /* glsl */ `
uniform sampler2D uSource;
uniform vec2 uTexel;
varying vec2 vUv;
vec3 bright( vec3 c ) {
	c = clamp( c, vec3( 0.0 ), vec3( 14.0 ) );
	float peak = max( c.r, max( c.g, c.b ) );
	float soft = clamp( peak - 0.85, 0.0, 0.5 );
	float excess = max( peak - 1.1, soft * soft );
	float cyan = clamp( ( min( c.g, c.b ) - c.r ) / max( peak, 1e-3 ) * 1.7, 0.0, 1.0 );
	float weight = max( cyan, max( 0.12, smoothstep( 2.4, 5.0, peak ) * 0.7 ) );
	return c * excess / max( peak, 1e-3 ) * weight;
}
void main() {
	vec3 a = bright( texture2D( uSource, vUv + uTexel * vec2( - 1.0, - 1.0 ) ).rgb );
	vec3 b = bright( texture2D( uSource, vUv + uTexel * vec2( 1.0, - 1.0 ) ).rgb );
	vec3 c = bright( texture2D( uSource, vUv + uTexel * vec2( - 1.0, 1.0 ) ).rgb );
	vec3 d = bright( texture2D( uSource, vUv + uTexel * vec2( 1.0, 1.0 ) ).rgb );
	// Weighting by inverse brightness stops single hot pixels from flickering.
	vec4 w = 1.0 / ( 1.0 + vec4( dot( a, vec3( 0.333 ) ), dot( b, vec3( 0.333 ) ), dot( c, vec3( 0.333 ) ), dot( d, vec3( 0.333 ) ) ) );
	gl_FragColor = vec4( ( a * w.x + b * w.y + c * w.z + d * w.w ) / ( w.x + w.y + w.z + w.w ), 1.0 );
}
`;

const DOWNSAMPLE_FRAGMENT = /* glsl */ `
uniform sampler2D uSource;
uniform vec2 uTexel;
varying vec2 vUv;
void main() {
	vec3 sum = texture2D( uSource, vUv ).rgb * 4.0;
	sum += texture2D( uSource, vUv + uTexel * vec2( - 1.0, - 1.0 ) ).rgb;
	sum += texture2D( uSource, vUv + uTexel * vec2( 1.0, - 1.0 ) ).rgb;
	sum += texture2D( uSource, vUv + uTexel * vec2( - 1.0, 1.0 ) ).rgb;
	sum += texture2D( uSource, vUv + uTexel * vec2( 1.0, 1.0 ) ).rgb;
	gl_FragColor = vec4( sum * 0.125, 1.0 );
}
`;

const UPSAMPLE_FRAGMENT = /* glsl */ `
uniform sampler2D uSource;
uniform vec2 uTexel;
varying vec2 vUv;
void main() {
	vec3 sum = texture2D( uSource, vUv + uTexel * vec2( - 1.0, 0.0 ) ).rgb;
	sum += texture2D( uSource, vUv + uTexel * vec2( 1.0, 0.0 ) ).rgb;
	sum += texture2D( uSource, vUv + uTexel * vec2( 0.0, - 1.0 ) ).rgb;
	sum += texture2D( uSource, vUv + uTexel * vec2( 0.0, 1.0 ) ).rgb;
	sum += texture2D( uSource, vUv + uTexel * vec2( - 0.5, - 0.5 ) ).rgb * 2.0;
	sum += texture2D( uSource, vUv + uTexel * vec2( 0.5, - 0.5 ) ).rgb * 2.0;
	sum += texture2D( uSource, vUv + uTexel * vec2( - 0.5, 0.5 ) ).rgb * 2.0;
	sum += texture2D( uSource, vUv + uTexel * vec2( 0.5, 0.5 ) ).rgb * 2.0;
	gl_FragColor = vec4( sum / 12.0 * 0.85, 1.0 );
}
`;

/** Occlusion, light shafts, bloom, grade, ACES tone mapping, sRGB and dither in one pass. */
const COMPOSITE_FRAGMENT = /* glsl */ `
uniform sampler2D uScene;
#ifdef CALYX_BLOOM
	uniform sampler2D uBloom;
	uniform float uBloomStrength;
#endif
uniform vec3 uSunView;
uniform vec2 uViewTan;
varying vec2 vUv;
#ifdef CALYX_AIR
	${AIR_RESOLVE_GLSL}
#endif
${SHAFT_PHASE_GLSL}

float ign( vec2 p ) {
	return fract( 52.9829189 * fract( dot( p, vec2( 0.06711056, 0.00583715 ) ) ) );
}

void main() {
	vec3 color = texture2D( uScene, vUv ).rgb;
	// A custom shader without the fog chunk can still emit NaN; never show or spread it.
	bool broken = any( greaterThanEqual( floatBitsToUint( color ) & 0x7fffffffu, uvec3( 0x7f800000u ) ) );
	color = broken ? vec3( 0.0 ) : max( color, vec3( 0.0 ) );
	vec2 centred = vUv * 2.0 - 1.0;
	vec3 ray = normalize( vec3( centred * uViewTan, - 1.0 ) );
	float facing = dot( ray, uSunView );
	float luma = dot( color, vec3( 0.2126, 0.7152, 0.0722 ) );

	#ifdef CALYX_AIR
		vec3 air = resolveAir( vUv );
		// Occlusion belongs to skylight, so surfaces in full sun keep most of their light.
		// Shaded warm surfaces lose blue last, as light bouncing in a crevice does.
		float depth = 1.0 - ( 1.0 - air.x ) * mix( 1.0, 0.45, smoothstep( 0.12, 0.9, luma ) );
		color *= pow( vec3( depth ), vec3( 0.94, 1.0, 1.04 ) );
		color += vec3( 1.0, 0.72, 0.42 ) * ( air.y * shaftPhase( facing ) );
	#else
		color += vec3( 1.0, 0.72, 0.42 ) * ( shaftPhase( facing ) * 0.12 );
	#endif
	#ifdef CALYX_BLOOM
		color += texture2D( uBloom, vUv ).rgb * uBloomStrength;
	#endif

	// A touch of contrast around middle grey seats the shadows before the filmic shoulder.
	luma = dot( color, vec3( 0.2126, 0.7152, 0.0722 ) );
	color *= pow( max( luma, 1e-4 ) / 0.18, 0.10 );

	// Gentle split tone: shade leans to the sky, light to the sun. Mid tones stay neutral.
	luma = dot( color, vec3( 0.2126, 0.7152, 0.0722 ) );
	color *= mix( vec3( 0.95, 1.0, 1.08 ), vec3( 1.025, 1.0, 0.965 ), smoothstep( 0.02, 0.45, luma ) );
	// Strong chroma compresses first, which keeps sunlit leaves green rather than neon.
	float peak = max( color.r, max( color.g, color.b ) );
	float chroma = ( peak - min( color.r, min( color.g, color.b ) ) ) / max( peak, 1e-4 );
	color = max( mix( vec3( luma ), color, 1.06 - 0.16 * smoothstep( 0.55, 1.0, chroma ) ), vec3( 0.0 ) );
	color *= 1.0 - 0.20 * smoothstep( 0.35, 1.9, dot( centred, centred ) );

	gl_FragColor = vec4( color, 1.0 );
	#include <tonemapping_fragment>
	#include <colorspace_fragment>
	gl_FragColor.rgb += ( ign( gl_FragCoord.xy ) - 0.5 ) / 255.0;
}
`;

interface PassUniforms {
  [name: string]: { value: Texture | Vector2 | null };
  uSource: { value: Texture | null };
  uTexel: { value: Vector2 };
}

function createPass(name: string, fragmentShader: string, additive: boolean) {
  const uniforms: PassUniforms = { uSource: { value: null }, uTexel: { value: new Vector2() } };
  return { material: createPassMaterial(name, fragmentShader, uniforms, additive), uniforms };
}

function createPassMaterial(
  name: string,
  fragmentShader: string,
  uniforms: Record<string, IUniform>,
  additive = false,
): ShaderMaterial {
  return new ShaderMaterial({
    name,
    uniforms,
    vertexShader: FULLSCREEN_VERTEX,
    fragmentShader,
    depthTest: false,
    depthWrite: false,
    blending: additive ? AdditiveBlending : NoBlending,
  });
}

/** Renders the scene in HDR, then resolves bloom, grading and tone mapping to the canvas. */
export class PostPipeline {
  /** Overall bloom amount; 0 hides it without touching shaders. */
  bloomStrength = 0.6;

  private target: WebGLRenderTarget | null = null;
  private readonly bloom: WebGLRenderTarget[] = [];
  private bloomLevels = 0;
  private readonly hdrType: typeof HalfFloatType | typeof UnsignedByteType;
  private readonly prefilter = createPass('calyx-bloom-prefilter', PREFILTER_FRAGMENT, false);
  private readonly downsample = createPass('calyx-bloom-down', DOWNSAMPLE_FRAGMENT, false);
  private readonly upsample = createPass('calyx-bloom-up', UPSAMPLE_FRAGMENT, true);
  private readonly airUniforms = createAirUniforms();
  private readonly airGather = createPassMaterial('calyx-air-gather', AIR_GATHER_FRAGMENT, this.airUniforms);
  private readonly airFilter = createPass('calyx-air-filter', AIR_FILTER_FRAGMENT, false);
  private readonly airRaw = createAirTarget('calyx-air-raw');
  private readonly airSmooth = createAirTarget('calyx-air');
  private airEnabled = false;
  private readonly compositeUniforms = {
    uScene: { value: null as Texture | null },
    uBloom: { value: null as Texture | null },
    uBloomStrength: { value: 0 },
    uSunView: { value: new Vector3(0, 0, 1) },
    uViewTan: this.airUniforms.uViewTan,
    uClip: this.airUniforms.uClip,
    uDepth: this.airUniforms.uDepth,
    uAir: { value: null as Texture | null },
  };
  private readonly composite = createPassMaterial('calyx-composite', COMPOSITE_FRAGMENT, this.compositeUniforms);
  private readonly geometry = new BufferGeometry();
  private readonly triangle: Mesh<BufferGeometry, ShaderMaterial>;
  private readonly passScene = new Scene();
  private readonly passCamera = new OrthographicCamera(-1, 1, 1, -1, 0, 1);

  constructor(private readonly renderer: WebGLRenderer) {
    const { extensions } = renderer;
    const hdr = extensions.has('EXT_color_buffer_float') || extensions.has('EXT_color_buffer_half_float');
    this.hdrType = hdr ? HalfFloatType : UnsignedByteType;

    this.geometry.setAttribute(
      'position',
      new BufferAttribute(new Float32Array([-1, -1, 0, 3, -1, 0, -1, 3, 0]), 3),
    );
    this.geometry.setAttribute('uv', new BufferAttribute(new Float32Array([0, 0, 2, 0, 0, 2]), 2));
    this.triangle = new Mesh(this.geometry, this.composite);
    this.triangle.frustumCulled = false;
    this.triangle.matrixAutoUpdate = false;
    this.passScene.matrixWorldAutoUpdate = false;
    this.passScene.add(this.triangle);
  }

  get sceneTarget(): WebGLRenderTarget | null {
    return this.target;
  }

  configure(width: number, height: number, preset: ViewPreset): void {
    const samples = Math.min(preset.msaa, this.renderer.capabilities.maxSamples);
    // The gather stores metres of depth, which needs a float target.
    const air = preset.occlusionTaps > 0 && this.hdrType === HalfFloatType;
    if (this.target === null || this.target.samples !== samples || air !== this.airEnabled) {
      this.target?.dispose();
      this.target = new WebGLRenderTarget(width, height, {
        type: this.hdrType,
        format: RGBAFormat,
        minFilter: LinearFilter,
        magFilter: LinearFilter,
        generateMipmaps: false,
        samples,
        resolveDepthBuffer: air,
        depthTexture: air ? new DepthTexture(width, height, UnsignedIntType) : null,
      });
      this.target.texture.name = 'calyx-scene';
    } else {
      this.target.setSize(width, height);
    }
    this.compositeUniforms.uScene.value = this.target.texture;
    this.configureAir(air, width, height, preset);

    // Mips below a few pixels add nothing, so small windows use a shorter chain.
    const usable = Math.max(1, Math.floor(Math.log2(Math.min(width, height))) - 2);
    this.bloomLevels = Math.min(preset.bloomLevels, MAX_BLOOM_LEVELS, usable);
    while (this.bloom.length > this.bloomLevels) this.bloom.pop()?.dispose();
    for (let i = 0; i < this.bloomLevels; i++) {
      const w = Math.max(1, width >> (i + 1));
      const h = Math.max(1, height >> (i + 1));
      const existing = this.bloom[i];
      if (existing !== undefined) {
        existing.setSize(w, h);
        continue;
      }
      const level = new WebGLRenderTarget(w, h, {
        type: this.hdrType,
        format: RGBAFormat,
        minFilter: LinearFilter,
        magFilter: LinearFilter,
        generateMipmaps: false,
        depthBuffer: false,
      });
      level.texture.name = `calyx-bloom-${i}`;
      this.bloom.push(level);
    }

    const first = this.bloom[0];
    this.compositeUniforms.uBloom.value = first?.texture ?? null;
    this.define('CALYX_BLOOM', first !== undefined);
  }

  private configureAir(enabled: boolean, width: number, height: number, preset: ViewPreset): void {
    this.airEnabled = enabled;
    this.airUniforms.uDepth.value = this.target?.depthTexture ?? null;
    this.compositeUniforms.uAir.value = enabled ? this.airSmooth.texture : null;
    this.define('CALYX_AIR', enabled);
    if (!enabled) return;
    const w = Math.max(1, width >> 1);
    const h = Math.max(1, height >> 1);
    this.airRaw.setSize(w, h);
    this.airSmooth.setSize(w, h);
    const { defines } = this.airGather;
    if (defines.CALYX_TAPS !== preset.occlusionTaps || defines.CALYX_STEPS !== preset.shaftSteps) {
      defines.CALYX_TAPS = preset.occlusionTaps;
      defines.CALYX_STEPS = preset.shaftSteps;
      this.airGather.needsUpdate = true;
    }
  }

  private define(name: string, enabled: boolean): void {
    const { defines } = this.composite;
    if (name in defines === enabled) return;
    if (enabled) defines[name] = '';
    else delete defines[name];
    this.composite.needsUpdate = true;
  }

  render(scene: Scene, camera: PerspectiveCamera, sunShadow: DirectionalLightShadow | null): void {
    const { renderer, target, bloom, compositeUniforms } = this;
    if (target === null) return;

    renderer.autoClear = true;
    renderer.setRenderTarget(target);
    renderer.render(scene, camera);
    renderer.autoClear = false;

    aimAir(this.airUniforms, camera, sunShadow);
    if (this.airEnabled) {
      this.drawMaterial(this.airGather, this.airRaw);
      this.draw(this.airFilter, this.airRaw, this.airSmooth);
    }

    if (this.bloomLevels > 0) {
      for (let i = 0; i < this.bloomLevels; i++) {
        const source = i === 0 ? target : bloom[i - 1];
        const destination = bloom[i];
        if (source === undefined || destination === undefined) break;
        this.draw(i === 0 ? this.prefilter : this.downsample, source, destination);
      }
      for (let i = this.bloomLevels - 1; i > 0; i--) {
        const source = bloom[i];
        const destination = bloom[i - 1];
        if (source === undefined || destination === undefined) break;
        this.draw(this.upsample, source, destination);
      }
    }

    compositeUniforms.uBloomStrength.value = this.bloomStrength;
    compositeUniforms.uSunView.value.copy(SUN_DIRECTION).transformDirection(camera.matrixWorldInverse);
    this.drawMaterial(this.composite, null);
    renderer.autoClear = true;
  }

  dispose(): void {
    this.target?.dispose();
    this.target = null;
    for (const level of this.bloom) level.dispose();
    this.bloom.length = 0;
    this.airRaw.dispose();
    this.airSmooth.dispose();
    this.airGather.dispose();
    this.airFilter.material.dispose();
    this.prefilter.material.dispose();
    this.downsample.material.dispose();
    this.upsample.material.dispose();
    this.composite.dispose();
    this.geometry.dispose();
  }

  private draw(
    pass: ReturnType<typeof createPass>,
    source: WebGLRenderTarget,
    destination: WebGLRenderTarget,
  ): void {
    pass.uniforms.uSource.value = source.texture;
    pass.uniforms.uTexel.value.set(1 / source.width, 1 / source.height);
    this.drawMaterial(pass.material, destination);
  }

  private drawMaterial(material: ShaderMaterial, destination: WebGLRenderTarget | null): void {
    this.triangle.material = material;
    this.renderer.setRenderTarget(destination);
    this.renderer.render(this.passScene, this.passCamera);
  }
}
