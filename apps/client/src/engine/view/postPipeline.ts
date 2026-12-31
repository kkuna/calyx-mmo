import {
  AdditiveBlending,
  BufferAttribute,
  BufferGeometry,
  HalfFloatType,
  LinearFilter,
  Mesh,
  NoBlending,
  OrthographicCamera,
  RGBAFormat,
  Scene,
  ShaderMaterial,
  UnsignedByteType,
  Vector2,
  Vector3,
  WebGLRenderTarget,
} from 'three';
import type { PerspectiveCamera, Texture, WebGLRenderer } from 'three';
import { SUN_DIRECTION } from './atmosphere';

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

/** Bloom, sun veil, colour grade, ACES tone mapping, sRGB and dither in one pass. */
const COMPOSITE_FRAGMENT = /* glsl */ `
uniform sampler2D uScene;
#ifdef CALYX_BLOOM
	uniform sampler2D uBloom;
	uniform float uBloomStrength;
#endif
uniform vec3 uSunView;
uniform vec2 uViewTan;
varying vec2 vUv;

float ign( vec2 p ) {
	return fract( 52.9829189 * fract( dot( p, vec2( 0.06711056, 0.00583715 ) ) ) );
}

void main() {
	vec3 color = max( texture2D( uScene, vUv ).rgb, vec3( 0.0 ) );
	#ifdef CALYX_BLOOM
		color += texture2D( uBloom, vUv ).rgb * uBloomStrength;
	#endif

	// Warm light scattering in the lens and air when facing the sun.
	vec2 centred = vUv * 2.0 - 1.0;
	vec3 ray = normalize( vec3( centred * uViewTan, - 1.0 ) );
	float facing = max( dot( ray, uSunView ), 0.0 );
	color += vec3( 1.0, 0.66, 0.32 ) * ( pow( facing, 4.0 ) * 0.045 );

	// Split tone: deep blue-green shadows, honeyed highlights.
	float luma = dot( color, vec3( 0.2126, 0.7152, 0.0722 ) );
	color *= mix( vec3( 0.89, 1.01, 1.15 ), vec3( 1.045, 1.0, 0.945 ), smoothstep( 0.02, 0.5, luma ) );
	color += vec3( 0.0012, 0.0040, 0.0062 );
	luma = dot( color, vec3( 0.2126, 0.7152, 0.0722 ) );
	color = max( mix( vec3( luma ), color, 1.09 ), vec3( 0.0 ) );
	color *= 1.0 - 0.13 * smoothstep( 0.45, 1.9, dot( centred, centred ) );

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
  const material = new ShaderMaterial({
    name,
    uniforms,
    vertexShader: FULLSCREEN_VERTEX,
    fragmentShader,
    depthTest: false,
    depthWrite: false,
    blending: additive ? AdditiveBlending : NoBlending,
  });
  return { material, uniforms };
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
  private readonly compositeUniforms = {
    uScene: { value: null as Texture | null },
    uBloom: { value: null as Texture | null },
    uBloomStrength: { value: 0 },
    uSunView: { value: new Vector3(0, 0, 1) },
    uViewTan: { value: new Vector2(1, 1) },
  };
  private readonly composite = new ShaderMaterial({
    name: 'calyx-composite',
    uniforms: this.compositeUniforms,
    vertexShader: FULLSCREEN_VERTEX,
    fragmentShader: COMPOSITE_FRAGMENT,
    depthTest: false,
    depthWrite: false,
    blending: NoBlending,
  });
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

  configure(width: number, height: number, msaa: number, bloomLevels: number): void {
    const samples = Math.min(msaa, this.renderer.capabilities.maxSamples);
    if (this.target === null || this.target.samples !== samples) {
      this.target?.dispose();
      this.target = new WebGLRenderTarget(width, height, {
        type: this.hdrType,
        format: RGBAFormat,
        minFilter: LinearFilter,
        magFilter: LinearFilter,
        generateMipmaps: false,
        samples,
        resolveDepthBuffer: false,
      });
      this.target.texture.name = 'calyx-scene';
    } else {
      this.target.setSize(width, height);
    }
    this.compositeUniforms.uScene.value = this.target.texture;

    // Mips below a few pixels add nothing, so small windows use a shorter chain.
    const usable = Math.max(1, Math.floor(Math.log2(Math.min(width, height))) - 2);
    this.bloomLevels = Math.min(bloomLevels, MAX_BLOOM_LEVELS, usable);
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
    const enabled = first !== undefined;
    if (('CALYX_BLOOM' in this.composite.defines) !== enabled) {
      if (enabled) this.composite.defines.CALYX_BLOOM = '';
      else delete this.composite.defines.CALYX_BLOOM;
      this.composite.needsUpdate = true;
    }
  }

  render(scene: Scene, camera: PerspectiveCamera): void {
    const { renderer, target, bloom, compositeUniforms } = this;
    if (target === null) return;

    renderer.autoClear = true;
    renderer.setRenderTarget(target);
    renderer.render(scene, camera);
    renderer.autoClear = false;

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
    const tan = Math.tan((camera.fov * Math.PI) / 360);
    compositeUniforms.uViewTan.value.set(tan * camera.aspect, tan);
    this.triangle.material = this.composite;
    renderer.setRenderTarget(null);
    renderer.render(this.passScene, this.passCamera);
    renderer.autoClear = true;
  }

  dispose(): void {
    this.target?.dispose();
    this.target = null;
    for (const level of this.bloom) level.dispose();
    this.bloom.length = 0;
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
    this.triangle.material = pass.material;
    this.renderer.setRenderTarget(destination);
    this.renderer.render(this.passScene, this.passCamera);
  }
}
