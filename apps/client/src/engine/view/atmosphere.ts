import { Color, FogExp2, ShaderChunk, Vector3 } from 'three';

/** Direction from the world towards the sun: upper left of the opening view. */
export const SUN_DIRECTION: Readonly<Vector3> = new Vector3(-0.52, 0.54, -0.66).normalize();

const glsl = (n: number): string => n.toFixed(6);

/**
 * Sky gradient and horizon haze. The dome, the image-based light and the fog all
 * share these functions, so distant geometry dissolves into the sky without a seam.
 * All colours are linear.
 */
export const ATMOSPHERE_GLSL = /* glsl */ `
const vec3 CALYX_SUN = vec3( ${glsl(SUN_DIRECTION.x)}, ${glsl(SUN_DIRECTION.y)}, ${glsl(SUN_DIRECTION.z)} );

vec3 calyxHaze( vec3 dir ) {
	vec2 flatDir = dir.xz / max( length( dir.xz ), 1e-4 );
	float toSun = 0.5 + 0.5 * dot( flatDir, normalize( CALYX_SUN.xz ) );
	vec3 away = vec3( 0.66, 0.74, 0.70 );
	vec3 warm = vec3( 1.12, 0.79, 0.44 );
	return mix( away, warm, smoothstep( 0.0, 1.0, toSun ) * 0.92 );
}

vec3 calyxSky( vec3 dir ) {
	float h = max( dir.y, 0.0 );
	vec3 haze = calyxHaze( dir );
	vec3 turquoise = vec3( 0.085, 0.470, 0.600 );
	vec3 azure = vec3( 0.022, 0.215, 0.480 );
	vec3 zenith = vec3( 0.010, 0.100, 0.320 );
	vec3 sky = mix( turquoise, azure, smoothstep( 0.08, 0.46, h ) );
	sky = mix( sky, zenith, smoothstep( 0.40, 1.0, h ) );
	return mix( sky, haze, exp( - h * 11.5 ) );
}

vec3 calyxSunGlow( vec3 dir ) {
	float c = max( dot( dir, CALYX_SUN ), 0.0 );
	float wide = pow( c, 5.0 ) * 0.13;
	float halo = pow( c, 28.0 ) * 0.34;
	float core = pow( c, 260.0 ) * 1.1;
	return vec3( 1.0, 0.62, 0.26 ) * ( wide + halo ) + vec3( 1.0, 0.88, 0.66 ) * core;
}
`;

const FOG_PARS_VERTEX = /* glsl */ `
#ifdef USE_FOG
	varying float vFogDepth;
	varying vec3 vCalyxFogView;
#endif
`;

const FOG_VERTEX = /* glsl */ `
#ifdef USE_FOG
	vFogDepth = - mvPosition.z;
	vCalyxFogView = mvPosition.xyz;
#endif
`;

const FOG_PARS_FRAGMENT = /* glsl */ `
#ifdef USE_FOG
	uniform vec3 fogColor;
	varying float vFogDepth;
	varying vec3 vCalyxFogView;
	#ifdef FOG_EXP2
		uniform float fogDensity;
	#else
		uniform float fogNear;
		uniform float fogFar;
	#endif
	${ATMOSPHERE_GLSL}
	// Aerial perspective: the air tints blue-green first, then fills with sunlit haze.
	// Density thins with altitude, so valleys drown in light while peaks stay crisp.
	vec3 calyxAerial( vec3 color, float density ) {
		vec3 ray = ( vec4( vCalyxFogView, 0.0 ) * viewMatrix ).xyz;
		float dist = length( ray );
		vec3 dir = ray / max( dist, 1e-3 );
		float rise = clamp( ray.y / 85.0, - 0.6, 6.0 );
		float thin = abs( rise ) < 1e-3 ? 1.0 : ( 1.0 - exp( - rise ) ) / rise;
		float x = dist * density;
		float amount = ( 1.0 - exp( - ( x * 0.42 + x * x ) * thin ) ) * 0.96;
		vec3 haze = calyxHaze( dir ) + calyxSunGlow( dir ) * 0.35;
		vec3 cool = vec3( 0.21, 0.45, 0.54 );
		vec3 air = mix( cool, haze, smoothstep( 0.06, 0.72, amount ) );
		return mix( color, air, amount );
	}
#endif
`;

const FOG_FRAGMENT = /* glsl */ `
#ifdef USE_FOG
	#ifdef FOG_EXP2
		gl_FragColor.rgb = calyxAerial( gl_FragColor.rgb, fogDensity );
	#else
		gl_FragColor.rgb = mix( gl_FragColor.rgb, fogColor, smoothstep( fogNear, fogFar, vFogDepth ) );
	#endif
#endif
`;

/*
 * Sun shadow cascade. Shadow light 0 is the sharp map that follows the hero and is
 * drawn every frame; shadow light 1 is the cached arena-wide map and emits no light.
 */
const SHADOW_ANCHOR = `directLight.color *= ( directLight.visible && receiveShadow ) ? getShadow( directionalShadowMap[ i ], directionalLightShadow.shadowMapSize, directionalLightShadow.shadowIntensity, directionalLightShadow.shadowBias, directionalLightShadow.shadowRadius, vDirectionalShadowCoord[ i ] ) : 1.0;`;

const SHADOW_CASCADE = /* glsl */ `
		#if NUM_DIR_LIGHT_SHADOWS == 2 && UNROLLED_LOOP_INDEX == 0
			if ( receiveShadow ) {
				vec3 nearCoord = vDirectionalShadowCoord[ 0 ].xyz / vDirectionalShadowCoord[ 0 ].w;
				vec2 nearEdge = abs( nearCoord.xy * 2.0 - 1.0 );
				float farMix = smoothstep( 0.84, 0.97, max( nearEdge.x, nearEdge.y ) );
				float sunShadow = 0.0;
				if ( farMix < 1.0 ) {
					sunShadow += ( 1.0 - farMix ) * getShadow( directionalShadowMap[ 0 ], directionalLightShadows[ 0 ].shadowMapSize, directionalLightShadows[ 0 ].shadowIntensity, directionalLightShadows[ 0 ].shadowBias, directionalLightShadows[ 0 ].shadowRadius, vDirectionalShadowCoord[ 0 ] );
				}
				if ( farMix > 0.0 ) {
					sunShadow += farMix * getShadow( directionalShadowMap[ 1 ], directionalLightShadows[ 1 ].shadowMapSize, directionalLightShadows[ 1 ].shadowIntensity, directionalLightShadows[ 1 ].shadowBias, directionalLightShadows[ 1 ].shadowRadius, vDirectionalShadowCoord[ 1 ] );
				}
				directLight.color *= sunShadow;
			}
		#elif NUM_DIR_LIGHT_SHADOWS != 2
			${SHADOW_ANCHOR}
		#endif`;

const DIRECT_CALL =
  'RE_Direct( directLight, geometryPosition, geometryNormal, geometryViewDir, geometryClearcoatNormal, material, reflectedLight );';

/** Splices the cascade into the directional loop, or returns null if the chunk has changed. */
function cascadeLightChunk(source: string): string | null {
  const shadowAt = source.indexOf(SHADOW_ANCHOR);
  if (shadowAt < 0) return null;
  const shadowEnd = shadowAt + SHADOW_ANCHOR.length;
  const directAt = source.indexOf(DIRECT_CALL, shadowEnd);
  if (directAt < 0) return null;
  return (
    source.slice(0, shadowAt) +
    SHADOW_CASCADE +
    source.slice(shadowEnd, directAt) +
    // The arena-wide light only carries a shadow map, so skip its BRDF entirely.
    `#if NUM_DIR_LIGHT_SHADOWS != 2 || UNROLLED_LOOP_INDEX != 1
			${DIRECT_CALL}
		#endif` +
    source.slice(directAt + DIRECT_CALL.length)
  );
}

type PatchedChunk =
  | 'fog_pars_vertex'
  | 'fog_vertex'
  | 'fog_pars_fragment'
  | 'fog_fragment'
  | 'lights_fragment_begin';

interface ShaderPatch {
  /** False when this three build no longer matches the shadow chunk; use one shadow map. */
  readonly cascades: boolean;
  release(): void;
}

let originals: Record<PatchedChunk, string> | null = null;
let cascadesPatched = false;
let users = 0;

/**
 * Installs the aerial fog and shadow cascade into three's shared shader chunks, so
 * every built-in material, and any shader including the fog chunks, picks them up.
 * Must run before the first material compiles.
 */
export function installShaderPatch(): ShaderPatch {
  users += 1;
  if (originals === null) {
    originals = {
      fog_pars_vertex: ShaderChunk.fog_pars_vertex,
      fog_vertex: ShaderChunk.fog_vertex,
      fog_pars_fragment: ShaderChunk.fog_pars_fragment,
      fog_fragment: ShaderChunk.fog_fragment,
      lights_fragment_begin: ShaderChunk.lights_fragment_begin,
    };
    ShaderChunk.fog_pars_vertex = FOG_PARS_VERTEX;
    ShaderChunk.fog_vertex = FOG_VERTEX;
    ShaderChunk.fog_pars_fragment = FOG_PARS_FRAGMENT;
    ShaderChunk.fog_fragment = FOG_FRAGMENT;
    const lights = cascadeLightChunk(originals.lights_fragment_begin);
    cascadesPatched = lights !== null;
    if (lights !== null) ShaderChunk.lights_fragment_begin = lights;
  }

  let released = false;
  return {
    cascades: cascadesPatched,
    release() {
      if (released) return;
      released = true;
      users -= 1;
      if (users === 0 && originals !== null) {
        Object.assign(ShaderChunk, originals);
        originals = null;
      }
    },
  };
}

export function createFog(): FogExp2 {
  // The colour is only used by shaders that bypass the shared fog chunks.
  return new FogExp2(new Color().setRGB(0.9, 0.78, 0.6).getHex(), 0.003);
}
