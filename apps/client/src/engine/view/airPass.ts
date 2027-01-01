import { HalfFloatType, Matrix4, NearestFilter, RGBAFormat, Vector2, WebGLRenderTarget } from 'three';
import type { DepthTexture, DirectionalLightShadow, PerspectiveCamera, Texture } from 'three';

/** Shafts are gathered this far from the lens, in metres; the distance haze takes over beyond. */
const SHAFT_REACH = 75;
const SHAFT_DENSITY = 0.014;

const DEPTH_GLSL = /* glsl */ `
uniform vec2 uClip;
float viewDistance( float depth ) {
	return uClip.x * uClip.y / ( uClip.y - depth * ( uClip.y - uClip.x ) );
}
`;

/**
 * Half-resolution gather. r: ambient occlusion, g: sunlight scattered by clear air along
 * the view ray, b: view depth in metres for the edge-aware filters.
 */
export const AIR_GATHER_FRAGMENT = /* glsl */ `
precision highp sampler2DShadow;
uniform sampler2D uDepth;
uniform sampler2DShadow uShadow;
uniform mat4 uShadowMatrix;
uniform mat4 uCameraWorld;
uniform vec2 uViewTan;
uniform float uShaft;
varying vec2 vUv;
${DEPTH_GLSL}

// Ordered 4x4 dither: the following 4x4 filter averages exactly one full pattern.
float dither() {
	ivec2 p = ivec2( gl_FragCoord.xy ) & 3;
	int a = p.x ^ p.y;
	int v = ( ( a & 1 ) << 3 ) | ( ( p.y & 1 ) << 2 ) | ( ( a & 2 ) ) | ( ( p.y & 2 ) >> 1 );
	return ( float( v ) + 0.5 ) / 16.0;
}
vec3 viewPoint( vec2 uv ) {
	float z = viewDistance( texture2D( uDepth, uv ).r );
	return vec3( ( uv * 2.0 - 1.0 ) * uViewTan * z, - z );
}

float occlusion( vec3 p, float turn, vec2 texel ) {
	// Take the flatter neighbour on each axis, so normals do not bend over silhouettes.
	vec3 r = viewPoint( vUv + vec2( texel.x, 0.0 ) ) - p;
	vec3 l = p - viewPoint( vUv - vec2( texel.x, 0.0 ) );
	vec3 t = viewPoint( vUv + vec2( 0.0, texel.y ) ) - p;
	vec3 b = p - viewPoint( vUv - vec2( 0.0, texel.y ) );
	vec3 n = normalize( cross( abs( r.z ) < abs( l.z ) ? r : l, abs( t.z ) < abs( b.z ) ? t : b ) );

	const float RADIUS = 0.85;
	vec2 spread = min( vec2( RADIUS / - p.z ) / uViewTan * 0.5, vec2( 0.16 ) );
	float sum = 0.0;
	for ( int i = 0; i < CALYX_TAPS; i ++ ) {
		float k = ( float( i ) + turn ) / float( CALYX_TAPS );
		float angle = ( float( i ) + turn ) * 2.399963 + turn * 6.283185;
		vec3 v = viewPoint( vUv + vec2( cos( angle ), sin( angle ) ) * spread * ( 0.06 + 0.94 * k * k ) ) - p;
		float d2 = dot( v, v );
		float range = max( 1.0 - d2 / ( RADIUS * RADIUS ), 0.0 );
		sum += max( dot( v, n ) - 0.012 * - p.z * 0.25 - 0.008, 0.0 ) / sqrt( d2 + 1e-4 ) * range * ( 0.4 + 0.6 * k );
	}
	float open = clamp( 1.0 - sum * 3.4 / float( CALYX_TAPS ), 0.0, 1.0 );
	return mix( open, 1.0, smoothstep( 32.0, 60.0, - p.z ) );
}

float shafts( vec3 p, float jitter ) {
	float span = length( p );
	vec3 origin = uCameraWorld[ 3 ].xyz;
	vec3 dir = mat3( uCameraWorld ) * ( p / span );
	span = min( span, ${SHAFT_REACH.toFixed(1)} );
	// The sun's view is orthographic, so shadow coordinates are linear along the ray.
	vec3 from = ( uShadowMatrix * vec4( origin, 1.0 ) ).xyz;
	vec3 along = ( uShadowMatrix * vec4( dir, 0.0 ) ).xyz;
	float sum = 0.0;
	float before = 0.0;
	for ( int i = 0; i < CALYX_STEPS; i ++ ) {
		float k = ( float( i ) + 1.0 ) / float( CALYX_STEPS );
		float end = span * k * sqrt( k );
		float t = mix( before, end, jitter );
		vec3 c = from + along * t;
		float lit = 1.0;
		if ( all( greaterThan( c, vec3( 0.0 ) ) ) && all( lessThan( c, vec3( 1.0 ) ) ) ) {
			lit = texture( uShadow, vec3( c.xy, c.z - 0.0006 ) );
		}
		// Haze settles in the valley and thins above the treetops.
		float settled = exp( - max( origin.y + dir.y * t - 3.0, 0.0 ) / 8.5 );
		sum += lit * settled * ( end - before ) * exp( - t * ${SHAFT_DENSITY.toFixed(4)} );
		before = end;
	}
	return sum * ${SHAFT_DENSITY.toFixed(4)};
}

void main() {
	vec3 p = viewPoint( vUv );
	vec2 texel = 1.0 / vec2( textureSize( uDepth, 0 ) );
	float noise = dither();
	float open = - p.z < 60.0 ? occlusion( p, noise, texel ) : 1.0;
	float scattered = uShaft > 0.0 ? shafts( p, noise ) : 0.0;
	gl_FragColor = vec4( open, scattered, - p.z, 1.0 );
}
`;

/** Averages one dither tile, rejecting samples from other surfaces. */
export const AIR_FILTER_FRAGMENT = /* glsl */ `
uniform sampler2D uSource;
varying vec2 vUv;
void main() {
	ivec2 base = ivec2( gl_FragCoord.xy );
	ivec2 last = textureSize( uSource, 0 ) - 1;
	vec3 centre = texelFetch( uSource, base, 0 ).rgb;
	vec2 sum = vec2( 0.0 );
	vec2 total = vec2( 0.0 );
	for ( int y = - 2; y < 2; y ++ ) {
		for ( int x = - 2; x < 2; x ++ ) {
			vec3 s = texelFetch( uSource, clamp( base + ivec2( x, y ), ivec2( 0 ), last ), 0 ).rgb;
			float gap = abs( s.b - centre.b ) / centre.b;
			// Occlusion needs tight edges; light in the air tolerates a softer match.
			vec2 w = vec2( max( 1.0 - gap * 22.0, 0.0 ), max( 1.0 - gap * 4.0, 0.0 ) ) + 1e-4;
			sum += s.rg * w;
			total += w;
		}
	}
	gl_FragColor = vec4( sum / total, centre.b, 1.0 );
}
`;

/** Depth-aware upsample for the composite: returns occlusion and scattered light. */
export const AIR_RESOLVE_GLSL = /* glsl */ `
uniform sampler2D uAir;
uniform sampler2D uDepth;
${DEPTH_GLSL}
vec3 resolveAir( vec2 uv ) {
	float z = viewDistance( texture2D( uDepth, uv ).r );
	vec2 size = vec2( textureSize( uAir, 0 ) );
	vec2 at = uv * size - 0.5;
	ivec2 base = ivec2( floor( at ) );
	vec2 f = at - floor( at );
	ivec2 last = ivec2( size ) - 1;
	vec2 sum = vec2( 0.0 );
	float total = 0.0;
	for ( int i = 0; i < 4; i ++ ) {
		ivec2 o = ivec2( i & 1, i >> 1 );
		vec3 s = texelFetch( uAir, clamp( base + o, ivec2( 0 ), last ), 0 ).rgb;
		float w = ( o.x == 1 ? f.x : 1.0 - f.x ) * ( o.y == 1 ? f.y : 1.0 - f.y );
		w = ( w + 0.01 ) / ( 0.01 + abs( s.b - z ) / z );
		sum += s.rg * w;
		total += w;
	}
	return vec3( sum / total, z );
}
`;

export function createAirUniforms() {
  return {
    uDepth: { value: null as DepthTexture | null },
    uShadow: { value: null as Texture | null },
    uShadowMatrix: { value: new Matrix4() },
    uCameraWorld: { value: new Matrix4() },
    uViewTan: { value: new Vector2(1, 1) },
    uClip: { value: new Vector2(0.1, 550) },
    uShaft: { value: 0 },
  };
}
export type AirUniforms = ReturnType<typeof createAirUniforms>;

/** Points the gather at this frame's camera and the cached sun shadow. Allocation-free. */
export function aimAir(uniforms: AirUniforms, camera: PerspectiveCamera, shadow: DirectionalLightShadow | null): void {
  const tan = Math.tan((camera.fov * Math.PI) / 360);
  uniforms.uViewTan.value.set(tan * camera.aspect, tan);
  uniforms.uClip.value.set(camera.near, camera.far);
  uniforms.uCameraWorld.value.copy(camera.matrixWorld);
  const map = shadow?.map?.depthTexture ?? null;
  uniforms.uShadow.value = map;
  uniforms.uShaft.value = map === null ? 0 : 1;
  if (shadow !== null) uniforms.uShadowMatrix.value.copy(shadow.matrix);
}

export function createAirTarget(name: string): WebGLRenderTarget {
  const target = new WebGLRenderTarget(1, 1, {
    type: HalfFloatType,
    format: RGBAFormat,
    minFilter: NearestFilter,
    magFilter: NearestFilter,
    generateMipmaps: false,
    depthBuffer: false,
  });
  target.texture.name = name;
  return target;
}

/** The brightness of a shaft for a view ray at this angle to the sun, in linear light. */
export const SHAFT_PHASE_GLSL = /* glsl */ `
float shaftPhase( float facing ) {
	const float g = 0.62;
	return min( ( 1.0 - g * g ) / pow( 1.0 + g * g - 2.0 * g * facing, 1.5 ), 4.0 ) * 0.135;
}
`;
