import * as THREE from 'three';
import { KIND } from '../geometry';
import { M } from '../palette';
import { B } from '../skeleton';
import type { Traits } from './traits';

/**
 * Recolours skin, hair and eyes where they are, by what each point already is. Spliced in after whatever the shared
 * Seeker materials do to themselves, at stages every three.js surface has, and shared by everyone as one program each.
 */

/** Colour and hide settings of one person. Written once; nothing here changes from frame to frame. */
export interface Complexion {
  uIdSkin: { value: THREE.Vector4 };
  uIdLip: { value: THREE.Vector3 };
  uIdHair: { value: THREE.Vector3 };
  uIdBrow: { value: THREE.Vector3 };
  uIdFreckles: { value: number };
  uIdMarks: { value: [THREE.Vector4, THREE.Vector4] };
  uIdPigment: { value: THREE.Vector4 };
  uIdIris: { value: [THREE.Vector3, THREE.Vector3] };
  /** 0 keeps the modelled hair, 1 takes off the loose tail, 2 the tie and gathers as well. */
  uIdShorn: { value: number };
}

const linear = (hex: number): THREE.Color => new THREE.Color(hex);
const luminance = (c: THREE.Color): number => 0.2126 * c.r + 0.7152 * c.g + 0.0722 * c.b;
const vec = (c: { r: number; g: number; b: number }): THREE.Vector3 => new THREE.Vector3(c.r, c.g, c.b);

export function complexionOf(t: Traits, shorn: number): Complexion {
  const skin = linear(t.skin), hair = linear(t.hair);
  const [a, b] = t.marks?.strokes ?? [[0, 0, 0, 0], [0, 0, 0, 0]];
  // Under fair and silver hair brows stay a darker, warmer brown, as they grow, and always read against the skin.
  const light = luminance(hair), brow = hair.clone().lerp(new THREE.Color(M.hair.r, M.hair.g, M.hair.b).multiplyScalar(1.9), 0.8 * THREE.MathUtils.smoothstep(light, 0.05, 0.3)).lerp(skin, 0.1);
  brow.multiplyScalar(Math.min(1, (0.3 * luminance(skin)) / luminance(brow)));
  const paint = linear(t.marks?.colour ?? 0);
  return {
    // Pale skin shows its blush and shadows less steeply than the sculpt's own, or it turns sunburnt.
    uIdSkin: { value: new THREE.Vector4(skin.r, skin.g, skin.b, THREE.MathUtils.clamp(1.12 - 0.5 * skin.r, 0.78, 1.05)) },
    uIdLip: { value: vec(linear(t.lip)) },
    uIdHair: { value: vec(hair) },
    uIdBrow: { value: vec(brow) },
    uIdFreckles: { value: t.freckles },
    uIdMarks: { value: [new THREE.Vector4(...a), new THREE.Vector4(...b)] },
    uIdPigment: { value: new THREE.Vector4(paint.r, paint.g, paint.b, t.marks ? 0.78 : 0) },
    uIdIris: { value: [new THREE.Vector3(...t.iris[0]), new THREE.Vector3(...t.iris[1])] },
    uIdShorn: { value: shorn },
  };
}

const rgb = (s: { r: number; g: number; b: number }): string => `vec3( ${s.r.toFixed(5)}, ${s.g.toFixed(5)}, ${s.b.toFixed(5)} )`;

const SKIN = /* glsl */ `
uniform vec4 uIdSkin;
/** Everything that makes this point lighter, darker or ruddier than plain skin, kept and laid over theirs. */
vec3 idSkin( vec3 c ) { return uIdSkin.rgb * pow( max( c, vec3( 1e-4 ) ) / ${rgb(M.skin)}, vec3( uIdSkin.a ) ); }
`;

const HAIR = /* glsl */ `
/** Strands of the sculpt and the tail differ from their own brown only in how light they are. */
vec3 idStrand( vec3 c, vec3 to ) { return to * min( 1.5, dot( c, vec3( 0.3, 0.6, 0.1 ) ) / ${(0.3 * M.hair.r + 0.6 * M.hair.g + 0.1 * M.hair.b).toFixed(5)} ); }
`;

/**
 * Hair modelled with the body: gathers and braids, their cords and beads. Streamers of the Reed crown hang on the same
 * bones, but always beside the head. Hair made for a style says so with a trace of metal no other surface has.
 */
export const ADDED = 1;
const SHEAR = /* glsl */ `
uniform float uIdShorn;
bool idIs( float bone ) { return dot( step( abs( skinIndex - bone ), vec4( 0.5 ) ), skinWeight ) > 0.02; }
bool idCut() {
	if ( uIdShorn < 0.5 || abs( aSurf.x - ${ADDED}.0 ) < 0.5 ) return false;
	bool hair = abs( aSurf.w - ${KIND.hair}.0 ) < 0.5;
	if ( idIs( ${B.tuft}.0 ) || idIs( ${B.tuftMid}.0 ) || idIs( ${B.tuftTip}.0 ) ) return hair || position.z > 0.125 || position.x > - 0.05;
	if ( uIdShorn < 1.5 || ! idIs( ${B.head}.0 ) ) return false;
	return hair || ( abs( position.x ) < 0.034 && position.y > 1.752 && position.y < 1.83 && position.z > 0.052 && position.z < 0.125 );
}
`;
/** Folded away inside the skull, where every triangle has no size. */
const FOLD = '\tif ( idCut() ) transformed = vec3( 0.0, 1.69, 0.0105 );';

const BEGIN = '#include <begin_vertex>', TINT = '#include <color_fragment>';

/** Keeps what a material already does, then does `patch`. Returns what undoes it. */
function extend(material: THREE.Material, uniforms: Complexion, key: string, patch: (shader: { vertexShader: string; fragmentShader: string }) => void): () => void {
  const compile = material.onBeforeCompile, cacheKey = material.customProgramCacheKey;
  const named = cacheKey.call(material);
  material.onBeforeCompile = function (shader, renderer) {
    compile.call(this, shader, renderer);
    Object.assign(shader.uniforms, uniforms);
    patch(shader);
  };
  material.customProgramCacheKey = () => `${named}+identity-${key}`;
  material.needsUpdate = true;
  return () => {
    material.onBeforeCompile = compile;
    material.customProgramCacheKey = cacheKey;
    material.needsUpdate = true;
  };
}

/** Arms, hands and hair, whatever mesh of the outfit they are in. */
export const colourBody = (material: THREE.Material, uniforms: Complexion): (() => void) => extend(material, uniforms, 'body', (shader) => {
  shader.vertexShader = shader.vertexShader
    .replace('#include <common>', `#include <common>\nvarying vec2 vIdentity;`)
    .replace('void main() {', `${SHEAR}void main() {`)
    .replace(BEGIN, `${BEGIN}
	vIdentity = vec2( abs( aSurf.w - ${KIND.skin}.0 ) < 0.5, abs( aSurf.w - ${KIND.hair}.0 ) < 0.5 && ( idIs( ${B.head}.0 ) || idIs( ${B.tuft}.0 ) || idIs( ${B.tuftMid}.0 ) || idIs( ${B.tuftTip}.0 ) ) );
${FOLD}`);
  shader.fragmentShader = `varying vec2 vIdentity;\nuniform vec3 uIdHair;\n${SKIN}${HAIR}${shader.fragmentShader}`.replace(TINT, `${TINT}
	if ( vIdentity.x > 0.5 ) diffuseColor.rgb = idSkin( diffuseColor.rgb );
	else if ( vIdentity.y > 0.5 ) diffuseColor.rgb = idStrand( diffuseColor.rgb, uIdHair );`);
});

/** The sculpted head: one picture of skin, lips, brows, lashes and scalp, told apart by colour and by place. */
export const colourHead = (material: THREE.Material, uniforms: Complexion): (() => void) => extend(material, uniforms, 'head', (shader) => {
  shader.vertexShader = `attribute vec3 aRest;\nvarying vec3 vRest;\n${shader.vertexShader}`.replace(BEGIN, `${BEGIN}\n\tvRest = aRest;`);
  shader.fragmentShader = `varying vec3 vRest;
uniform vec3 uIdLip;
uniform vec3 uIdHair;
uniform vec3 uIdBrow;
uniform float uIdFreckles;
uniform vec4 uIdMarks[ 2 ];
uniform vec4 uIdPigment;
${SKIN}${HAIR}
float idHash( vec2 p ) { return fract( sin( dot( p, vec2( 127.1, 311.7 ) ) ) * 43758.5453 ); }
float idNoise( vec2 p ) {
	vec2 i = floor( p ), f = fract( p );
	f = f * f * ( 3.0 - 2.0 * f );
	return mix( mix( idHash( i ), idHash( i + vec2( 1, 0 ) ), f.x ), mix( idHash( i + vec2( 0, 1 ) ), idHash( i + 1.0 ), f.x ), f.y );
}
/** One small spot somewhere in each cell, most of them faint. */
float idSpots( vec2 p ) {
	vec2 i = floor( p );
	float seed = idHash( i );
	vec2 at = vec2( 0.3 + 0.4 * seed, 0.3 + 0.4 * idHash( i + 17.0 ) );
	return smoothstep( 0.12 + 0.16 * seed, 0.04, length( p - i - at ) ) * seed * seed;
}
float idStroke( vec4 s, float width ) {
	vec2 along = s.zw - s.xy, from = vRest.xy - s.xy;
	float t = clamp( dot( from, along ) / max( dot( along, along ), 1e-9 ), 0.0, 1.0 );
	float ragged = idNoise( vRest.xy * 900.0 ) * 0.0007 + idNoise( vRest.xy * 260.0 ) * 0.0007;
	return smoothstep( 0.0004, - 0.0004, length( from - along * t ) + ragged - width * ( 1.0 - 0.45 * t ) );
}
/** What replaces a colour of the sculpt. */
vec3 idFace( vec3 c ) {
	float ax = abs( vRest.x ), y = vRest.y;
	// The sculpt's brows fray into scratches at the temple, which any other hair colour would show up.
	float frayed = smoothstep( 0.0485, 0.0535, ax ) * ( 1.0 - smoothstep( 0.0605, 0.064, ax ) ) * smoothstep( 1.681, 1.6845, y ) * ( 1.0 - smoothstep( 1.7, 1.704, y ) ) * step( vRest.z, - 0.03 );
	c = mix( c, max( c, ${rgb(M.skin)} * 0.97 ), frayed );
	// Nothing on the face is as dark as hair; what is, and is not hair, is a lash, a nostril or the line of the mouth.
	float dark = 1.0 - smoothstep( 0.028, 0.06, dot( c, vec3( 0.3, 0.6, 0.1 ) ) );
	float ahead = 1.0 - smoothstep( - 0.05, - 0.035, vRest.z );
	float brow = smoothstep( 1.6785, 1.682, y - 0.1 * ax + 0.0012 ) * ( 1.0 - smoothstep( 1.709, 1.713, y ) ) * ahead * ( 1.0 - smoothstep( 0.059, 0.063, ax ) );
	float feature = ( 1.0 - smoothstep( 0.055, 0.0575, ax ) ) * ahead * ( 1.0 - brow ) * ( 1.0 - smoothstep( 1.709, 1.713, y ) );
	vec3 skin = idSkin( c );
	// Lips are ruddier than the skin round them at any shade.
	float ruddy = smoothstep( 0.37, 0.315, c.g / max( c.r, 1e-4 ) ) * ahead
		* ( 1.0 - smoothstep( 0.027, 0.031, ax ) ) * smoothstep( 1.578, 1.583, y ) * ( 1.0 - smoothstep( 1.607, 1.611, y ) );
	skin = mix( skin, uIdLip * pow( dot( c, vec3( 0.3, 0.6, 0.1 ) ) / 0.225, 1.1 ), ruddy * 0.85 );
	if ( uIdFreckles > 0.0 ) {
		float where = ( 1.0 - smoothstep( 0.03, 0.062, ax ) ) * smoothstep( 1.612, 1.64, y ) * ( 1.0 - smoothstep( 1.655, 1.668, y ) ) * ahead;
		where += 0.35 * smoothstep( 1.698, 1.706, y ) * ahead;
		vec2 p = vec2( vRest.x - 0.35 * vRest.z * sign( vRest.x ), y );
		float spots = idSpots( p * 290.0 ) + 0.8 * idSpots( p.yx * 410.0 + 31.0 );
		spots = mix( spots, 0.07, smoothstep( 0.25, 0.9, length( fwidth( p ) ) * 290.0 ) );
		skin *= 1.0 - vec3( 0.34, 0.56, 0.64 ) * min( 1.0, spots * where * uIdFreckles * 1.5 );
	}
	if ( uIdPigment.a > 0.0 ) {
		float mark = max( idStroke( uIdMarks[ 0 ], 0.0024 ), idStroke( uIdMarks[ 1 ], 0.002 ) ) * ahead;
		skin = mix( skin, uIdPigment.rgb * ( 0.8 + 0.3 * idNoise( vRest.xy * 1400.0 ) ), mark * uIdPigment.a );
	}
	// The scalp is painted a little deeper than the tail.
	vec3 hair = mix( idStrand( c * mix( 1.25, 1.0, brow ), mix( uIdHair, uIdBrow, brow ) ), c, feature );
	return mix( skin, hair, dark );
}
${shader.fragmentShader}`
    .replace('#include <map_fragment>', '#include <map_fragment>\n\tvec3 idWas = diffuseColor.rgb;')
    // Later than the material's own work on the colour it expects, and by ratio, so that work still shows.
    .replace(TINT, `${TINT}\n\tdiffuseColor.rgb *= idFace( idWas ) / max( idWas, vec3( 1e-4 ) );`);
});

/** The line in `eyes.ts` the iris colour is decided before. */
const IRIS = 'iris *= 0.5 + 1.05 * fibre;';

export const colourEyes = (material: THREE.Material, uniforms: Complexion): (() => void) => extend(material, uniforms, 'eye', (shader) => {
  shader.fragmentShader = `uniform vec3 uIdIris[ 2 ];\n${shader.fragmentShader}`
    .replace(IRIS, `iris = mix( uIdIris[ 0 ], uIdIris[ 1 ], smoothstep( 0.4, 0.82, ir + ( fleck - 0.5 ) * 0.28 ) );\n\t${IRIS}`);
});

/** Shadows of hair that is no longer there would still fall, so the body casts through the same cut. */
export function shearShadow(uniforms: Complexion): THREE.MeshDepthMaterial {
  const material = new THREE.MeshDepthMaterial();
  material.onBeforeCompile = (shader) => {
    shader.uniforms.uIdShorn = uniforms.uIdShorn;
    shader.vertexShader = shader.vertexShader
      .replace('void main() {', `attribute vec4 aSurf;\n${SHEAR}void main() {`)
      .replace(BEGIN, `${BEGIN}\n${FOLD}`);
  };
  material.customProgramCacheKey = () => 'calyx-seeker-shorn';
  return material;
}
