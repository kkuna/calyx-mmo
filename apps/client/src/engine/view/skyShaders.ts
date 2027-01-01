import { ATMOSPHERE_GLSL } from './atmosphere';

/** Stereographic dome projection: seamless in azimuth and free of a pole pinch. */
const DOME_GLSL = /* glsl */ `
vec2 domeUv( vec3 dir ) {
	return dir.xz / ( 1.0 + max( dir.y, - 0.2 ) ) * 0.48 + 0.5;
}
vec3 domeDir( vec2 uv ) {
	vec2 p = ( uv - 0.5 ) / 0.48;
	float r2 = dot( p, p );
	return vec3( 2.0 * p.x, 1.0 - r2, 2.0 * p.y ) / ( 1.0 + r2 );
}
`;

/**
 * Marches a real slab of cumulus once into a dome texture, lit along the sun's direction.
 * r: cumulus cover, g: cumulus light, b: high veil, a: cumulus thinness for silver linings.
 */
export const CLOUD_BAKE_GLSL = /* glsl */ `
${DOME_GLSL}

float hash13( vec3 p ) {
	p = fract( p * 0.1031 );
	p += dot( p, p.zyx + 31.32 );
	return fract( ( p.x + p.y ) * p.z );
}
float noise3( vec3 p ) {
	vec3 i = floor( p );
	vec3 f = fract( p );
	vec3 u = f * f * ( 3.0 - 2.0 * f );
	return mix(
		mix( mix( hash13( i ), hash13( i + vec3( 1, 0, 0 ) ), u.x ),
			mix( hash13( i + vec3( 0, 1, 0 ) ), hash13( i + vec3( 1, 1, 0 ) ), u.x ), u.y ),
		mix( mix( hash13( i + vec3( 0, 0, 1 ) ), hash13( i + vec3( 1, 0, 1 ) ), u.x ),
			mix( hash13( i + vec3( 0, 1, 1 ) ), hash13( i + vec3( 1, 1, 1 ) ), u.x ), u.y ),
		u.z );
}
const mat3 TWIST = mat3( 0.00, 0.80, 0.60, - 0.80, 0.36, - 0.48, - 0.60, - 0.48, 0.64 );
float fbm3( vec3 p, int octaves ) {
	float sum = 0.0;
	float amp = 0.5;
	float total = 0.0;
	for ( int i = 0; i < octaves; i ++ ) {
		sum += amp * noise3( p );
		total += amp;
		p = TWIST * p * 2.07 + 5.3;
		amp *= 0.5;
	}
	return sum / total;
}

// Kilometres. The slab curves with the ground, so clouds stack up towards the horizon.
const float GROUND_RADIUS = 220.0;
const float SLAB_LOW = 1.5;
const float SLAB_HIGH = 2.65;

float slabDistance( vec3 dir, float height ) {
	float b = GROUND_RADIUS * dir.y;
	return sqrt( b * b + height * ( 2.0 * GROUND_RADIUS + height ) ) - b;
}
float cloudDensity( vec3 p, int octaves ) {
	float height = length( p + vec3( 0.0, GROUND_RADIUS, 0.0 ) ) - GROUND_RADIUS;
	float k = ( height - SLAB_LOW ) / ( SLAB_HIGH - SLAB_LOW );
	if ( k <= 0.0 || k >= 1.0 ) return 0.0;
	// Broad weather decides where clouds gather; billows carve flat bases and round crowns.
	float weather = fbm3( vec3( p.x * 0.30 + 3.7, 0.5, p.z * 0.30 - 1.9 ), 3 );
	float shape = fbm3( p * vec3( 0.95, 1.25, 0.95 ) + 11.0, octaves );
	float profile = smoothstep( 0.0, 0.10, k ) * ( 1.0 - smoothstep( 0.18, 1.0, k ) * 0.9 );
	float mass = shape * 0.72 + weather * 0.66 - 0.775 - 0.10 * ( 1.0 - profile );
	// Fine cells eat into the edges only, leaving solid cores with crisp, lumpy outlines.
	if ( octaves > 3 && mass > 0.0 && mass < 0.16 ) {
		mass -= ( 1.0 - mass / 0.16 ) * 0.11 * fbm3( p * 7.5 + 3.0, 4 );
	}
	return clamp( mass * 9.0, 0.0, 1.0 );
}

vec4 paintClouds( vec3 dir ) {
	// Light where no cloud covers matches lit cloud, so filtering leaves no dark fringe.
	vec4 result = vec4( 0.0, 0.75, 0.0, 1.0 );
	if ( dir.y < 0.02 ) return result;

	float near = slabDistance( dir, SLAB_LOW );
	float far = min( slabDistance( dir, SLAB_HIGH ), near + 7.0 );
	const int STEPS = 48;
	float stride = ( far - near ) / float( STEPS );
	float through = 1.0;
	float light = 0.0;
	for ( int i = 0; i < STEPS; i ++ ) {
		vec3 p = dir * ( near + ( float( i ) + 0.5 ) * stride );
		float density = cloudDensity( p, 5 );
		if ( density <= 0.002 ) continue;
		float shade = 0.0;
		for ( int j = 0; j < 4; j ++ ) {
			float reach = 0.07 * exp2( float( j ) );
			shade += cloudDensity( p + CALYX_SUN * reach * 1.5, 3 ) * reach;
		}
		// Two scattering orders: a crisp lit face over light that soaks deeper into the cloud.
		float sun = 0.66 * exp( - shade * 5.0 ) + 0.34 * exp( - shade * 1.2 );
		float absorbed = 1.0 - exp( - density * stride * 11.0 );
		light += through * absorbed * sun;
		through *= 1.0 - absorbed;
		if ( through < 0.01 ) break;
	}
	float cover = 1.0 - through;
	if ( cover > 0.003 ) {
		float horizon = smoothstep( 0.02, 0.11, dir.y );
		result.g = mix( 0.75, clamp( light / cover, 0.0, 1.0 ), smoothstep( 0.0, 0.12, cover ) );
		result.r = smoothstep( 0.03, 0.97, cover ) * horizon;
		result.a = through;
	}

	// A faint, broken high veil. Warped isotropic noise cannot comb into streaks.
	vec2 plane = dir.xz / ( dir.y + 0.24 );
	vec3 v = vec3( plane * 1.5, 7.0 );
	v.xy += ( vec2( fbm3( v * 0.8, 3 ), fbm3( v * 0.8 + 31.0, 3 ) ) - 0.5 ) * 1.3;
	float veil = smoothstep( 0.46, 0.78, fbm3( v, 5 ) ) * ( 0.45 + 0.55 * smoothstep( 0.35, 0.7, fbm3( v * 4.6, 3 ) ) );
	result.b = veil * smoothstep( 0.10, 0.34, dir.y );
	return result;
}
`;

/** Lays the baked clouds over the gradient. puffs and wisps are the two dome samples. */
export const SKY_COMPOSE_GLSL = /* glsl */ `
vec3 calyxPaintedSky( vec3 dir, vec4 puffs, float wisps ) {
	vec3 sky = calyxSky( dir );
	vec3 haze = calyxHaze( dir );
	float sun = max( dot( dir, CALYX_SUN ), 0.0 );
	float nearSun = pow( sun, 5.0 );

	vec3 wispColor = mix( vec3( 0.48, 0.52, 0.56 ), vec3( 0.95, 0.72, 0.46 ), nearSun );
	vec3 color = mix( sky, wispColor, wisps * 0.34 ) + calyxSunGlow( dir );

	vec3 shade = mix( vec3( 0.16, 0.21, 0.29 ), vec3( 0.30, 0.27, 0.28 ), nearSun );
	vec3 lit = mix( vec3( 0.90, 0.76, 0.60 ), vec3( 1.25, 0.90, 0.55 ), nearSun );
	vec3 cloud = mix( shade, lit, smoothstep( 0.06, 0.80, puffs.g ) );
	// Thin edges scatter the sun straight at the eye.
	cloud += vec3( 1.0, 0.76, 0.46 ) * puffs.a * ( 0.04 + 1.1 * pow( sun, 10.0 ) );
	cloud = mix( cloud, haze, 0.08 + 0.80 * exp( - max( dir.y, 0.0 ) * 7.5 ) );
	return mix( color, cloud, puffs.r * 0.95 );
}
`;

export const CLOUD_BAKE_VERTEX = /* glsl */ `
varying vec2 vUv;
void main() {
	vUv = uv;
	gl_Position = vec4( position.xy, 0.0, 1.0 );
}
`;

export const CLOUD_BAKE_FRAGMENT = /* glsl */ `
varying vec2 vUv;
${ATMOSPHERE_GLSL}
${CLOUD_BAKE_GLSL}
void main() {
	gl_FragColor = paintClouds( domeDir( vUv ) );
}
`;

export const SKY_VERTEX = /* glsl */ `
varying vec3 vDirection;
void main() {
	vDirection = position;
	vec4 clip = projectionMatrix * vec4( mat3( viewMatrix ) * position, 1.0 );
	gl_Position = clip.xyww;
}
`;

export const SKY_FRAGMENT = /* glsl */ `
uniform sampler2D uClouds;
uniform vec2 uDrift;
varying vec3 vDirection;
${ATMOSPHERE_GLSL}
${DOME_GLSL}
${SKY_COMPOSE_GLSL}
vec3 turn( vec3 d, float angle ) {
	float s = sin( angle );
	float c = cos( angle );
	return vec3( c * d.x + s * d.z, d.y, c * d.z - s * d.x );
}
void main() {
	vec3 dir = normalize( vDirection );
	vec4 puffs = texture2D( uClouds, domeUv( turn( dir, uDrift.x ) ) );
	float wisps = texture2D( uClouds, domeUv( turn( dir, uDrift.y ) ) ).b;
	#ifdef CALYX_ENV
		// Everything opposite the sun is lit face-on and throws warm light back. This keeps
		// backs and shaded armour readable when the view looks into the light.
		vec2 flatDir = dir.xz / max( length( dir.xz ), 1e-4 );
		float facing = smoothstep( 0.0, 1.0, - dot( flatDir, normalize( CALYX_SUN.xz ) ) );
		vec3 meadow = mix( vec3( 0.17, 0.19, 0.095 ), calyxHaze( dir ) * 0.7, exp( dir.y * 7.0 ) );
		vec3 color = dir.y < 0.0 ? meadow : min( calyxPaintedSky( dir, puffs, wisps ), vec3( 2.2 ) );
		color += vec3( 0.62, 0.55, 0.45 ) * facing * exp( - abs( dir.y - 0.12 ) * 2.6 );
		gl_FragColor = vec4( color, 1.0 );
	#else
		gl_FragColor = vec4( calyxPaintedSky( dir, puffs, wisps ), 1.0 );
	#endif
}
`;

/**
 * Birds face the lens, so wings seen edge-on never thin out into broken specks. Turning
 * narrows the silhouette without ever collapsing it.
 */
export const BIRD_VERTEX = /* glsl */ `
uniform float uTime;
attribute vec4 aOrbit; // radius, height, phase, speed
attribute float aScale;
#include <fog_pars_vertex>
void main() {
	float flapClock = uTime * 4.1 + aOrbit.z * 9.0;
	// Alternate bursts of wingbeats with long glides.
	float effort = smoothstep( - 0.1, 0.55, sin( uTime * 0.42 + aOrbit.z * 5.0 ) );
	float flap = mix( 0.20, sin( flapClock ) * 0.50 + 0.12, effort );
	float wing = abs( position.x );
	vec2 p = position.xy;
	p.y += flap * wing - wing * wing * ( 0.10 + flap * 0.16 ) - effort * sin( flapClock ) * 0.08;

	float angle = aOrbit.z + uTime * aOrbit.w;
	float s = sin( angle );
	float c = cos( angle );
	vec3 centre = vec3( - 18.0 + c * aOrbit.x, aOrbit.y + sin( uTime * 0.23 + aOrbit.z * 3.0 ) * 2.5, - 95.0 - s * aOrbit.x * 0.7 );
	p *= aScale;
	p.x *= 0.62 + 0.38 * abs( s );
	// Bank gently into the turn.
	p = mat2( 0.985, 0.17, - 0.17, 0.985 ) * p;
	vec4 mvPosition = viewMatrix * vec4( centre, 1.0 );
	mvPosition.xy += p;
	gl_Position = projectionMatrix * mvPosition;
	#include <fog_vertex>
}
`;

export const BIRD_FRAGMENT = /* glsl */ `
#include <fog_pars_fragment>
void main() {
	gl_FragColor = vec4( 0.10, 0.11, 0.13, 1.0 );
	#include <fog_fragment>
}
`;
