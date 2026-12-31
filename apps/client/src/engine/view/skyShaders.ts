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
 * Paints the clouds once into a dome texture.
 * r: cumulus cover, g: cumulus light, b: wisp cover, a: cumulus edge thinness.
 */
export const CLOUD_BAKE_GLSL = /* glsl */ `
${DOME_GLSL}

float hash12( vec2 p ) {
	vec3 q = fract( vec3( p.xyx ) * 0.1031 );
	q += dot( q, q.yzx + 33.33 );
	return fract( ( q.x + q.y ) * q.z );
}
vec2 hash22( vec2 p ) {
	vec3 q = fract( vec3( p.xyx ) * vec3( 0.1031, 0.1030, 0.0973 ) );
	q += dot( q, q.yzx + 33.33 );
	return fract( ( q.xx + q.yz ) * q.zy );
}
float vnoise( vec2 p ) {
	vec2 i = floor( p );
	vec2 f = fract( p );
	vec2 u = f * f * f * ( f * ( f * 6.0 - 15.0 ) + 10.0 );
	return mix(
		mix( hash12( i ), hash12( i + vec2( 1.0, 0.0 ) ), u.x ),
		mix( hash12( i + vec2( 0.0, 1.0 ) ), hash12( i + vec2( 1.0, 1.0 ) ), u.x ),
		u.y );
}
float fbm( vec2 p ) {
	float sum = 0.0;
	float amp = 0.5;
	for ( int i = 0; i < 5; i ++ ) {
		sum += amp * vnoise( p );
		p = mat2( 1.62, 1.18, - 1.18, 1.62 ) * p + 7.3;
		amp *= 0.5;
	}
	return sum;
}
// Rounded cauliflower lobes: a cellular field of domes.
float puffs( vec2 p ) {
	vec2 cell = floor( p );
	vec2 f = fract( p );
	float best = 0.0;
	for ( int y = - 1; y <= 1; y ++ ) {
		for ( int x = - 1; x <= 1; x ++ ) {
			vec2 o = vec2( float( x ), float( y ) );
			vec2 h = hash22( cell + o );
			vec2 d = o + 0.15 + 0.7 * h - f;
			float size = 0.75 + 0.35 * hash12( cell + o + 19.7 );
			best = max( best, 1.0 - dot( d, d ) / ( size * size ) );
		}
	}
	return best;
}
float billow( vec2 p ) {
	p += ( vec2( vnoise( p * 0.9 ), vnoise( p * 0.9 + 41.0 ) ) - 0.5 ) * 0.7;
	return puffs( p ) * 0.56 + puffs( p * 2.13 + 11.0 ) * 0.27 + puffs( p * 4.4 + 27.0 ) * 0.12 + vnoise( p * 9.0 ) * 0.05;
}

// Hand-placed banks: azimuth from north ( - Z, positive right ), base elevation, half width, height; degrees.
const int BANK_COUNT = 16;
const vec4 BANKS[ BANK_COUNT ] = vec4[ BANK_COUNT ](
	vec4( - 43.0, 13.5, 17.0, 6.5 ),
	vec4( - 17.0, 19.5, 9.0, 2.6 ),
	vec4( - 5.0, 12.5, 11.0, 3.2 ),
	vec4( 27.0, 13.0, 19.0, 8.5 ),
	vec4( 57.0, 11.5, 14.0, 5.0 ),
	vec4( 7.0, 24.0, 7.0, 1.7 ),
	vec4( 84.0, 15.0, 20.0, 8.0 ),
	vec4( 114.0, 12.0, 15.0, 5.0 ),
	vec4( 142.0, 16.0, 19.0, 9.0 ),
	vec4( 174.0, 12.5, 17.0, 5.5 ),
	vec4( - 156.0, 16.0, 17.0, 7.5 ),
	vec4( - 126.0, 12.0, 17.0, 5.0 ),
	vec4( - 98.0, 16.5, 15.0, 7.5 ),
	vec4( - 72.0, 12.0, 11.0, 4.0 ),
	vec4( 98.0, 31.0, 11.0, 3.0 ),
	vec4( - 138.0, 34.0, 12.0, 3.0 )
);

// Signed cloud mass at q = ( azimuth, elevation ) in degrees; positive is inside.
float cloudMass( vec2 q ) {
	float mass = - 1.0;
	for ( int i = 0; i < BANK_COUNT; i ++ ) {
		vec4 b = BANKS[ i ];
		float dx = mod( q.x - b.x + 180.0, 360.0 ) - 180.0;
		vec2 p = vec2( dx / b.z, ( q.y - b.y ) / b.w );
		if ( abs( p.x ) > 1.35 || p.y < - 0.5 || p.y > 1.7 ) continue;
		float seed = float( i ) * 13.7;
		// Uneven towers under a tapering dome, resting on a soft flat base.
		float towers = 0.16 + 1.12 * vnoise( vec2( p.x * 2.9 + seed, seed ) );
		float top = sqrt( max( 1.0 - p.x * p.x, 0.0 ) ) * towers;
		float body = min( ( top - p.y ) * 0.9, ( p.y + 0.10 ) * 2.6 );
		body = min( body, ( 1.05 - abs( p.x ) ) * 1.1 );
		vec2 bp = vec2( dx, q.y ) * 0.30 + seed;
		float relief = billow( bp );
		body += ( relief - 0.56 ) * mix( 0.45, 1.0, smoothstep( 0.0, 0.35, p.y ) );
		mass = max( mass, body );
	}
	return mass;
}

vec4 paintClouds( vec3 dir ) {
	float el = degrees( asin( clamp( dir.y, - 1.0, 1.0 ) ) );
	vec4 result = vec4( 0.0 );
	if ( el < 2.0 ) return result;
	float az = degrees( atan( dir.x, - dir.z ) );
	vec2 q = vec2( az, el );

	float mass = el < 48.0 ? cloudMass( q ) : - 1.0;
	float cover = smoothstep( 0.0, 0.17, mass );
	if ( cover > 0.0 ) {
		float sunAz = degrees( atan( CALYX_SUN.x, - CALYX_SUN.z ) );
		float sunEl = degrees( asin( CALYX_SUN.y ) );
		// The sine fades to zero opposite the sun, where left and right would otherwise meet in a seam.
		vec2 toSun = vec2( sin( radians( sunAz - az ) ) * 57.3, sunEl - el );
		// Behind the viewer the light still arrives from above, never from below.
		toSun = normalize( vec2( toSun.x * 0.55, max( toSun.y, 12.0 ) ) );
		float close = cloudMass( q + toSun * 0.55 );
		float wide = cloudMass( q + toSun * 1.7 );
		float light = 0.44 + ( mass - close ) * 1.75 + ( mass - wide ) * 0.62;
		light += ( 0.30 - mass ) * 0.30;
		result.g = clamp( light, 0.0, 1.0 );
		result.a = 1.0 - smoothstep( 0.04, 0.55, mass );
	}
	result.r = cover;

	// Long brushed cirrus combed across a high flat layer.
	vec2 plane = dir.xz / ( dir.y + 0.16 );
	plane = mat2( 0.88, 0.47, - 0.47, 0.88 ) * plane;
	plane += ( vec2( fbm( plane * 0.7 ), fbm( plane * 0.7 + 31.0 ) ) - 0.5 ) * 0.55;
	float sweep = smoothstep( 0.50, 0.80, fbm( vec2( plane.x * 0.34, plane.y * 1.15 ) + 4.0 ) );
	float strands = fbm( vec2( plane.x * 1.1, plane.y * 9.0 ) + 17.0 );
	float hair = fbm( vec2( plane.x * 2.6, plane.y * 24.0 ) + 53.0 );
	float wisp = sweep * smoothstep( 0.34, 0.80, strands * 0.72 + hair * 0.34 );
	result.b = wisp * smoothstep( 7.0, 17.0, el );
	return result;
}
`;

/** Lays painted clouds over the gradient. puffs and wisps are the two dome samples. */
export const SKY_COMPOSE_GLSL = /* glsl */ `
vec3 calyxPaintedSky( vec3 dir, vec4 puffs, float wisps ) {
	vec3 sky = calyxSky( dir );
	vec3 haze = calyxHaze( dir );
	vec3 glow = calyxSunGlow( dir );
	float sun = max( dot( dir, CALYX_SUN ), 0.0 );
	float nearSun = pow( sun, 6.0 );
	sky = mix( sky, vec3( 0.95, 0.74, 0.46 ), pow( sun, 9.0 ) * 0.30 );

	vec3 wispColor = mix( vec3( 0.92, 0.86, 0.76 ), vec3( 1.12, 0.84, 0.50 ), nearSun );
	vec3 color = mix( sky, wispColor, wisps * 0.72 ) + glow;

	vec3 shade = mix( vec3( 0.20, 0.36, 0.50 ), vec3( 0.40, 0.38, 0.44 ), nearSun );
	vec3 middle = vec3( 0.56, 0.56, 0.57 );
	vec3 lit = mix( vec3( 1.08, 0.90, 0.66 ), vec3( 1.35, 0.98, 0.58 ), nearSun );
	float light = puffs.g;
	vec3 cloud = mix( shade, middle, smoothstep( 0.10, 0.50, light ) );
	cloud = mix( cloud, lit, smoothstep( 0.44, 0.90, light ) );
	cloud += vec3( 1.0, 0.78, 0.48 ) * puffs.a * ( 0.05 + 0.65 * pow( sun, 9.0 ) );
	cloud = mix( cloud, haze, exp( - max( dir.y, 0.0 ) * 9.0 ) * 0.85 );
	return mix( color, cloud, puffs.r * 0.97 );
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
		// Below the horizon the light probe sees sunlit meadow, giving a warm green bounce.
		vec3 meadow = mix( vec3( 0.20, 0.25, 0.10 ), calyxHaze( dir ) * 0.7, exp( dir.y * 7.0 ) );
		vec3 color = calyxPaintedSky( dir, puffs, wisps );
		gl_FragColor = vec4( dir.y < 0.0 ? meadow : min( color, vec3( 2.5 ) ), 1.0 );
	#else
		gl_FragColor = vec4( calyxPaintedSky( dir, puffs, wisps ), 1.0 );
	#endif
}
`;

export const BIRD_VERTEX = /* glsl */ `
uniform float uTime;
attribute vec4 aOrbit; // radius, height, phase, speed
attribute float aScale;
#include <fog_pars_vertex>
void main() {
	float flapClock = uTime * 5.2 + aOrbit.z * 9.0;
	// Alternate bursts of wingbeats with long glides.
	float effort = smoothstep( - 0.1, 0.55, sin( uTime * 0.42 + aOrbit.z * 5.0 ) );
	float flap = mix( 0.16, sin( flapClock ) * 0.62 + 0.12, effort );
	float wing = abs( position.x );
	vec3 p = position;
	p.y += flap * wing - effort * sin( flapClock ) * 0.10 - wing * wing * flap * 0.12;
	p *= aScale;

	float angle = aOrbit.z + uTime * aOrbit.w;
	float bank = 0.28;
	p.xy = mat2( cos( bank ), sin( bank ), - sin( bank ), cos( bank ) ) * p.xy;
	float s = sin( angle );
	float c = cos( angle );
	vec3 centre = vec3( - 18.0 + c * aOrbit.x, aOrbit.y + sin( uTime * 0.23 + aOrbit.z * 3.0 ) * 2.5, - 95.0 - s * aOrbit.x * 0.7 );
	vec3 world = centre + vec3( c * p.x + s * p.z, p.y, - s * p.x + c * p.z );
	vec4 mvPosition = viewMatrix * vec4( world, 1.0 );
	gl_Position = projectionMatrix * mvPosition;
	#include <fog_vertex>
}
`;

export const BIRD_FRAGMENT = /* glsl */ `
#include <fog_pars_fragment>
void main() {
	gl_FragColor = vec4( 0.035, 0.055, 0.075, 1.0 );
	#include <fog_fragment>
}
`;
