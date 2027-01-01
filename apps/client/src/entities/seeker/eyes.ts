import * as THREE from 'three';
import { B, EYE, EYE_RADIUS } from './skeleton';

/**
 * Real eyeballs behind the sculpted lids: a wet globe with a bulging cornea, turned by the gaze bones.
 * The iris is drawn in the shader, set back behind the cornea, so it stays sharp at any distance and
 * shifts with the view the way a real one does.
 */

/** Half angle of the coloured part of the eye, seen from the centre of the globe. */
const LIMBUS = 0.478;
const SEGMENTS = 28;
/** Rings from the pupil outward, radians. Everything past the last one is always inside the head. */
const RINGS = [0.1, 0.2, 0.3, 0.4, 0.48, 0.54, 0.62, 0.76, 0.94, 1.14, 1.36, 1.6];

/** Radius of the globe at `a` from its axis: a sphere with a shallower lens set into the front. */
const globe = (a: number): number => {
  const t = Math.max(0, 1 - a / (LIMBUS * 1.12));
  return EYE_RADIUS * (1 + 0.08 * t * t * (3 - 2 * t));
};

export function buildEyes(): THREE.BufferGeometry {
  const position: number[] = [], local: number[] = [], bones: number[] = [], index: number[] = [];
  for (const side of [-1, 1]) {
    const first = position.length / 3;
    const put = (a: number, t: number): void => {
      const r = globe(a), s = Math.sin(a), x = s * Math.cos(t), y = s * Math.sin(t);
      position.push(side * EYE[0] + x * r, EYE[1] + y * r, EYE[2] - Math.cos(a) * r);
      // The caruncle is on the nose side of each eye, so the third value says which way that is.
      local.push(x, y, -side);
      bones.push(side < 0 ? B.eyeL : B.eyeR, 0, 0, 0);
    };
    put(0, 0);
    for (const a of RINGS) for (let i = 0; i < SEGMENTS; i++) put(a, (i / SEGMENTS) * Math.PI * 2);
    for (let i = 0; i < SEGMENTS; i++) {
      const n = (i + 1) % SEGMENTS;
      index.push(first, first + 1 + n, first + 1 + i);
      for (let j = 0; j < RINGS.length - 1; j++) {
        const a = first + 1 + j * SEGMENTS, b = a + SEGMENTS;
        index.push(a + i, a + n, b + i, a + n, b + n, b + i);
      }
    }
  }
  const count = position.length / 3, weight = new Float32Array(count * 4);
  for (let i = 0; i < count; i++) weight[i * 4] = 1;
  const g = new THREE.BufferGeometry();
  g.setAttribute('position', new THREE.Float32BufferAttribute(position, 3));
  g.setAttribute('aEye', new THREE.Float32BufferAttribute(local, 3));
  g.setAttribute('skinIndex', new THREE.Uint8BufferAttribute(bones, 4));
  g.setAttribute('skinWeight', new THREE.BufferAttribute(weight, 4));
  g.setIndex(index);
  g.computeVertexNormals();
  return g;
}

/** Splices for the eye's own stage of the shared Seeker material. */
export const EYE_VERTEX = {
  head: 'attribute vec3 aEye;\nvarying vec3 vEye;\nvarying vec3 vEyeView;\n',
  /** After skinning: the view direction as the eye itself sees it, whatever way it has turned. */
  body: /* glsl */ `
	vEye = aEye;
	{
		mat3 turn = mat3( modelViewMatrix ) * mat3( bindMatrixInverse ) * mat3( getBoneMatrix( skinIndex.x ) ) * mat3( bindMatrix );
		vEyeView = - mvPosition.xyz * turn;
	}
`,
};

export const EYE_FRAGMENT = {
  head: /* glsl */ `
varying vec3 vEye;
varying vec3 vEyeView;

float eyeHash( vec2 p ) { return fract( sin( dot( p, vec2( 127.1, 311.7 ) ) ) * 43758.5453 ); }
float eyeNoise( vec2 p ) {
	vec2 i = floor( p ), f = fract( p );
	f = f * f * ( 3.0 - 2.0 * f );
	return mix( mix( eyeHash( i ), eyeHash( i + vec2( 1, 0 ) ), f.x ), mix( eyeHash( i + vec2( 0, 1 ) ), eyeHash( i + 1.0 ), f.x ), f.y );
}
`,
  /** The iris lies on a shallow bowl behind the cornea; the line of sight bends on its way in. */
  color: /* glsl */ `
	#include <color_fragment>
	const float LIMBUS = ${Math.sin(LIMBUS).toFixed(4)};
	float eyeR = length( vEye.xy );
	vec3 eyeView = normalize( vEyeView );
	vec2 bend = eyeView.xy / max( 0.45, - eyeView.z ) * 0.66;
	float inside = 1.0 - smoothstep( LIMBUS * 0.9, LIMBUS * 1.05, eyeR );
	vec2 seat = ( vEye.xy - bend * 0.17 * ( 1.0 - smoothstep( 0.0, LIMBUS * 1.05, eyeR ) ) ) / LIMBUS;
	float ir = length( seat );
	float ia = atan( seat.y, seat.x );
	// Detail fades before it can shimmer.
	float eyePixel = fwidth( eyeR ) / LIMBUS;
	float crisp = 1.0 - smoothstep( 0.02, 0.09, eyePixel );
	// Noise is sampled round a circle, so the fibres have no seam.
	vec2 spin = vec2( cos( ia ), sin( ia ) );
	float fibre = eyeNoise( spin * 15.0 + ir * 1.4 ) * 0.55 + eyeNoise( spin * 34.0 - ir * 2.2 ) * 0.45;
	float fleck = eyeNoise( seat * 7.0 + 3.1 );
	fibre = mix( 0.5, fibre, crisp );
	float pupil = 0.33 + 0.012 * eyeNoise( spin * 3.0 );
	// Hazel, as painted in the portrait: warm brown round the pupil, olive toward a dark rim.
	vec3 iris = mix( vec3( 0.115, 0.046, 0.014 ), vec3( 0.050, 0.037, 0.017 ), smoothstep( 0.4, 0.82, ir + ( fleck - 0.5 ) * 0.28 ) );
	iris *= 0.5 + 1.05 * fibre;
	iris *= 1.0 - 0.82 * smoothstep( 0.76, 1.02, ir );
	float soft = max( 0.035, eyePixel );
	iris = mix( vec3( 0.0022 ), iris, smoothstep( pupil - soft, pupil + soft, ir ) );
	// Living sclera is never white: ivory, pinker toward the corners, with a few fine vessels.
	float corner = smoothstep( 0.34, 0.92, abs( vEye.x ) );
	float inner = smoothstep( 0.5, 0.86, vEye.x * vEye.z );
	vec3 sclera = mix( vec3( 0.37, 0.32, 0.28 ), vec3( 0.31, 0.185, 0.145 ), corner * 0.72 );
	float vessel = smoothstep( 0.05, 0.0, abs( eyeNoise( vec2( vEye.x * 6.0, vEye.y * 17.0 ) + 5.0 ) - 0.5 ) ) * corner * crisp;
	sclera *= 1.0 - vec3( 0.06, 0.28, 0.28 ) * vessel;
	sclera = mix( sclera, vec3( 0.34, 0.125, 0.095 ), inner * 0.8 );
	diffuseColor.rgb = mix( sclera, iris, inside );
	diffuseColor.a = opacity;
	// Lids and lashes shade the globe, most of all along the upper edge.
	float lidShade = ( 1.0 - 0.62 * smoothstep( 0.02, 0.36, vEye.y ) ) * ( 1.0 - 0.3 * smoothstep( 0.12, 0.4, - vEye.y ) ) * ( 1.0 - 0.4 * smoothstep( 0.45, 0.95, abs( vEye.x ) ) );
	diffuseColor.rgb *= lidShade;
`,
  /** Light through the cornea pools on the far side of the iris. */
  light: /* glsl */ `
	#include <emissivemap_fragment>
	#if NUM_DIR_LIGHTS > 0
		vec3 eyeSide = normalize( vViewPosition );
		vec3 eyeSun = directionalLights[ 0 ].direction;
		float pool = saturate( dot( eyeSun, eyeSide ) * 0.5 + 0.5 );
		totalEmissiveRadiance += diffuseColor.rgb * inside * pool * ( 0.12 + 0.4 * smoothstep( 0.35, 0.8, ir ) );
	#endif
`,
};
