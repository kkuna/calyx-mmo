import * as THREE from 'three';
import { EYE_FRAGMENT, EYE_VERTEX } from './eyes';
import { GLOW_RANGE } from './geometry';

/** Uniforms shared by every Seeker material. */
export interface SeekerUniforms {
  uVisibility: { value: number };
  uRimColor: { value: THREE.Color };
  uRimStrength: { value: number };
  uFill: { value: number };
  uPulse: { value: number };
  uDetail: { value: THREE.Texture };
  /** Linear colour the oxblood wool is redyed to, and how far. */
  uDye: { value: THREE.Vector4 };
}

export function createUniforms(detail: THREE.Texture): SeekerUniforms {
  return {
    uDetail: { value: detail },
    uVisibility: { value: 1 },
    uRimColor: { value: new THREE.Color(1, 0.8, 0.56) },
    uRimStrength: { value: 0.34 },
    uFill: { value: 0.27 },
    uPulse: { value: 1 },
    uDye: { value: new THREE.Vector4(0, 0, 0, 0) },
  };
}

const FRAGMENT_HEAD = /* glsl */ `
uniform float uVisibility;
uniform vec3 uRimColor;
uniform float uRimStrength;
uniform float uFill;
uniform float uPulse;
uniform sampler2D uDetail;
uniform vec4 uDye;

/** Redyes oxblood alone: it is the only wool with so little green in its red. Light and dark stay as woven. */
vec3 redye( vec3 c ) {
	float ox = smoothstep( 0.7, 0.8, 1.0 - c.g / max( c.r, 1e-4 ) );
	return mix( c, uDye.rgb * ( c.r / 0.216 ), ox * uDye.a );
}

/** Tilt the normal by a height field given in metres, without tangents. */
vec3 reliefNormal( vec3 n, vec3 at, float h, float facing ) {
	vec3 sx = dFdx( at ), sy = dFdy( at );
	vec3 r1 = cross( sy, n ), r2 = cross( n, sx );
	float det = dot( sx, r1 ) * facing;
	vec3 grad = sign( det ) * ( dFdx( h ) * r1 + dFdy( h ) * r2 );
	return normalize( abs( det ) * n - grad );
}
`;

/**
 * Turns a flat vertex colour into leather, wool, metal, hair, skin, bone or cord.
 * Everything fades to its mean through the mip chain, so distance never makes it crawl.
 */
const GRAIN = /* glsl */ `
	#include <color_fragment>
	float wear = vColor.a;
	diffuseColor.a = opacity;
	float kind = floor( vSurf.w + 0.5 );
	if ( uDye.a > 0.0 && ( kind == 1.0 || kind == 2.0 ) ) diffuseColor.rgb = redye( diffuseColor.rgb );
	float rough = vSurf.y / 255.0;
	float metal = vSurf.x / 255.0;
	float relief = 0.0;
	float nap = 0.0;
	float mottle = texture2D( uDetail, vGrain * 4.3 + 0.37 ).b;
	float fine = texture2D( uDetail, vGrain * 17.0 ).b;
	float scuff = wear * smoothstep( 0.3, 0.62, fine * 0.65 + wear * 0.35 );
	// One tap outside the branches keeps its mip selection well defined.
	vec2 grainAt = kind == 1.0 ? vGrain * 11.0 : kind == 2.0 ? vGrain * 15.0 : kind == 3.0 ? vGrain.yx * 9.0
		: kind == 4.0 ? vGrain * vec2( 11.0, 1.1 ) : vGrain * vec2( 5.0, 1.3 );
	vec4 tap = texture2D( uDetail, grainAt );
	float twistWidth = fwidth( vGrain.y );
	// Relief goes before its threads are finer than the screen can draw; the colour of the weave carries on alone.
	float grainWidth = max( length( dFdx( vGrain ) ), length( dFdy( vGrain ) ) );
	if ( kind == 1.0 ) {
		float g = tap.r;
		relief = g * 0.0011 * ( 1.0 - smoothstep( 0.0009, 0.0024, grainWidth ) );
		diffuseColor.rgb *= ( 0.66 + 0.5 * mottle ) * ( 0.73 + 0.38 * g );
		diffuseColor.rgb = mix( diffuseColor.rgb, diffuseColor.rgb * 1.75 + vec3( 0.035, 0.022, 0.012 ), scuff * 0.72 );
		// Handled smooth on the high grain, dry down in the creases.
		rough += ( 1.0 - g ) * 0.22 - mottle * 0.12 - 0.04;
	} else if ( kind == 2.0 ) {
		float g = tap.g;
		relief = g * 0.0008 * ( 1.0 - smoothstep( 0.0003, 0.0009, grainWidth ) );
		diffuseColor.rgb *= ( 0.74 + 0.38 * mottle ) * ( 0.7 + 0.46 * g );
		nap = 1.0;
		diffuseColor.rgb = mix( diffuseColor.rgb, diffuseColor.rgb * 1.35 + 0.012, scuff * 0.55 );
	} else if ( kind == 3.0 ) {
		float g = tap.a;
		relief = g * 0.00022;
		float bare = smoothstep( 0.5, 0.82, wear * 0.75 + fine * 0.5 );
		diffuseColor.rgb *= 0.68 + 0.5 * mottle;
		diffuseColor.rgb = mix( diffuseColor.rgb, vec3( 0.46, 0.45, 0.41 ), bare * 0.62 );
		metal = mix( metal, 0.85, bare );
		rough += ( g - 0.5 ) * 0.2 + ( 1.0 - mottle ) * 0.16 - bare * 0.1;
	} else if ( kind == 4.0 ) {
		float g = tap.a;
		relief = g * 0.0005;
		diffuseColor.rgb *= 0.58 + 0.62 * g + 0.2 * mottle;
		rough += ( 0.5 - g ) * 0.24;
	} else if ( kind == 5.0 ) {
		relief = fine * 0.00022;
		diffuseColor.rgb *= mix( vec3( 0.94, 0.9, 0.88 ), vec3( 1.05, 1.06, 1.07 ), mottle );
		rough += ( fine - 0.5 ) * 0.16;
	} else if ( kind == 6.0 ) {
		float g = tap.a;
		float pit = smoothstep( 0.34, 0.16, g );
		relief = ( g - pit ) * 0.0005;
		diffuseColor.rgb *= mix( vec3( 0.7, 0.62, 0.5 ), vec3( 1.06 ), smoothstep( 0.05, 0.7, mottle ) ) * ( 1.0 - 0.34 * pit );
		diffuseColor.rgb *= 1.0 + 0.16 * scuff;
		rough += pit * 0.2;
	} else if ( kind == 7.0 ) {
		float twist = 0.5 + 0.5 * sin( ( vGrain.y * 620.0 + vGrain.x * 300.0 ) );
		twist = mix( twist, 0.5, smoothstep( 0.0018, 0.006, twistWidth ) );
		relief = twist * 0.0009;
		diffuseColor.rgb *= ( 0.52 + 0.68 * twist ) * ( 0.8 + 0.3 * mottle );
	}
`;

/** Screen-door fade: stays in the opaque pass, so depth, shadows and sorting remain correct. */
const DITHER = /* glsl */ `
	if ( uVisibility < 0.999 ) {
		float ign = fract( 52.9829189 * fract( dot( gl_FragCoord.xy, vec2( 0.06711056, 0.00583715 ) ) ) );
		if ( ign >= uVisibility ) discard;
	}
`;

/**
 * Edge and bounce light. Against the sun the Fresnel edge warms and widens on the sunward side, as
 * light wraps through hair and frayed cloth; a soft fill from behind the lens keeps the shaded back readable.
 */
const RIM = /* glsl */ `
	{
		vec3 rimView = normalize( vViewPosition );
		vec3 rimUp = normalize( ( viewMatrix * vec4( 0.0, 1.0, 0.0, 0.0 ) ).xyz );
		float graze = 1.0 - saturate( dot( normal, rimView ) );
		float rim = pow( graze, 3.2 ) * ( 0.35 + 0.65 * saturate( 0.5 + 0.5 * dot( normal, rimUp ) ) );
		#if NUM_DIR_LIGHTS > 0
			vec3 rimSun = directionalLights[ 0 ].direction;
			float against = saturate( 0.25 - dot( rimSun, rimView ) );
			rim += pow( graze, 2.0 ) * against * saturate( 0.35 + dot( normal, rimSun ) ) * 1.5;
		#endif
		// Raised fibres of wool catch the light that skims them, so folds turn softly instead of going flat.
		outgoingLight += ( reflectedLight.directDiffuse + reflectedLight.indirectDiffuse ) * ( NAP * 0.55 * graze * graze );
		outgoingLight += uRimColor * ( 0.2 + 1.25 * diffuseColor.rgb ) * rim * uRimStrength * EDGE;
		float fill = 0.25 + 0.75 * saturate( dot( normal, normalize( rimView + rimUp * 0.55 ) ) );
		outgoingLight += diffuseColor.rgb * vec3( 1.0, 0.98, 0.94 ) * ( uFill * fill );
	}
	#include <opaque_fragment>
`;

function decorate(material: THREE.MeshStandardMaterial, uniforms: SeekerUniforms, key: string,
  patch: (shader: { vertexShader: string; fragmentShader: string }) => void): void {
  material.onBeforeCompile = (shader) => {
    Object.assign(shader.uniforms, uniforms);
    patch(shader);
    shader.fragmentShader = FRAGMENT_HEAD + shader.fragmentShader
      .replace('#include <clipping_planes_fragment>', `#include <clipping_planes_fragment>\n${DITHER}`)
      .replace('#include <opaque_fragment>', RIM
        .replace('EDGE', shader.fragmentShader.includes('float edge =') ? 'edge' : '1.0')
        .replace('NAP', shader.fragmentShader.includes('float nap =') ? 'nap' : '0.0'));
  };
  material.customProgramCacheKey = () => key;
}

/** Vertex-coloured armour, cloth, hair and skin; material, metal, roughness and glow travel per vertex. */
export function createBodyMaterial(uniforms: SeekerUniforms): THREE.MeshStandardMaterial {
  const material = new THREE.MeshStandardMaterial({ vertexColors: true, roughness: 1, metalness: 1 });
  decorate(material, uniforms, 'calyx-seeker-body', (shader) => {
    shader.vertexShader = `attribute vec4 aSurf;\nattribute vec2 aGrain;\nvarying vec4 vSurf;\nvarying vec2 vGrain;\n${shader.vertexShader}`
      .replace('#include <begin_vertex>', '#include <begin_vertex>\n\tvSurf = aSurf;\n\tvGrain = aGrain;');
    shader.fragmentShader = `varying vec4 vSurf;\nvarying vec2 vGrain;\n${shader.fragmentShader}`
      .replace('#include <color_fragment>', GRAIN)
      .replace('#include <roughnessmap_fragment>', 'float roughnessFactor = clamp( rough, 0.08, 1.0 );')
      .replace('#include <metalnessmap_fragment>', 'float metalnessFactor = metal;')
      .replace('#include <normal_fragment_maps>', 'normal = reliefNormal( normal, - vViewPosition, relief, faceDirection );')
      .replace('#include <emissivemap_fragment>', `#include <emissivemap_fragment>
	totalEmissiveRadiance += diffuseColor.rgb * vSurf.z * ( ${(GLOW_RANGE / 255).toFixed(6)} * uPulse );
	// Blood under thin skin: shadowed and grazing areas stay warm instead of going grey.
	if ( kind == 5.0 ) totalEmissiveRadiance += diffuseColor.rgb * vec3( 0.16, 0.05, 0.028 );`);
  });
  return material;
}

/**
 * The sculpted head, skin and scalp together: skin keeps blood beneath it and a soft sheen, hair is rougher.
 * `aShade` is how open each point is to the light, baked with the model.
 *
 * The sculpt is painted far more finely than anything worn below it. Blotches and pores are held back to the scale of
 * the leather and wool, while lids, brows and lips, which differ strongly from the skin round them, stay crisp.
 */
export function createHeadMaterial(uniforms: SeekerUniforms, map: THREE.Texture, normalMap: THREE.Texture): THREE.MeshStandardMaterial {
  const material = new THREE.MeshStandardMaterial({ map, normalMap, roughness: 1, metalness: 0 });
  decorate(material, uniforms, 'calyx-seeker-head', (shader) => {
    shader.vertexShader = `attribute float aShade;\nvarying float vShade;\n${shader.vertexShader}`
      .replace('#include <begin_vertex>', '#include <begin_vertex>\n\tvShade = aShade;');
    shader.fragmentShader = `varying float vShade;\n${shader.fragmentShader}`
      .replace('#include <map_fragment>', `#include <map_fragment>
	// Nothing on the face is as dark as hair, so the colour itself says which is which.
	float hairy = 1.0 - smoothstep( 0.045, 0.12, dot( diffuseColor.rgb, vec3( 0.3, 0.6, 0.1 ) ) );
	vec3 broad = texture2D( map, vMapUv, 3.0 ).rgb;
	float feature = smoothstep( 0.2, 0.55, length( diffuseColor.rgb - broad ) / ( dot( broad, vec3( 0.5, 0.7, 0.3 ) ) + 0.03 ) );
	diffuseColor.rgb = mix( diffuseColor.rgb, broad, 0.7 * ( 1.0 - feature ) * ( 1.0 - hairy ) );
	// Cavities fill with warm bounce, so skin darkens toward red and never toward grey.
	diffuseColor.rgb *= mix( pow( vec3( mix( vShade, 1.0, 0.16 ) ), vec3( 0.7, 1.12, 1.2 ) ), vec3( vShade ), hairy );
	// The same broad weathering as the bare arms.
	float mottle = texture2D( uDetail, vMapUv * 2.6 + 0.37 ).b;
	diffuseColor.rgb *= mix( mix( vec3( 0.94, 0.9, 0.88 ), vec3( 1.05, 1.06, 1.07 ), mottle ), vec3( 1.0 ), hairy );`)
      .replace('#include <normal_fragment_maps>', `vec3 form = normal;
	#include <normal_fragment_maps>
	normal = normalize( mix( normal, form, 0.5 * ( 1.0 - hairy ) ) );`)
      .replace('#include <roughnessmap_fragment>', `float roughnessFactor = mix( 0.7 + ( 0.5 - mottle ) * 0.1 + 0.16 * ( 1.0 - vShade ), 0.7, hairy );`)
      .replace('#include <emissivemap_fragment>', `#include <emissivemap_fragment>
	totalEmissiveRadiance += diffuseColor.rgb * vec3( 0.16, 0.05, 0.028 ) * ( 1.0 - hairy );`)
      // Edge light reaches neither into cavities nor between lashes.
      .replace('#include <opaque_fragment>', 'float edge = vShade * vShade;\n#include <opaque_fragment>');
  });
  return material;
}

/** Wet globes: a tight highlight over the iris drawn in `eyes.ts`. */
export function createEyeMaterial(uniforms: SeekerUniforms): THREE.MeshStandardMaterial {
  const material = new THREE.MeshStandardMaterial({ roughness: 0.09, metalness: 0 });
  decorate(material, uniforms, 'calyx-seeker-eye', (shader) => {
    shader.vertexShader = EYE_VERTEX.head + shader.vertexShader.replace('#include <project_vertex>', `#include <project_vertex>${EYE_VERTEX.body}`);
    shader.fragmentShader = EYE_FRAGMENT.head + shader.fragmentShader
      .replace('#include <color_fragment>', EYE_FRAGMENT.color)
      .replace('#include <emissivemap_fragment>', EYE_FRAGMENT.light);
  });
  return material;
}

/** Cloak material: atlas alpha is the worked-thread mask, not opacity. */
export function createClothMaterial(uniforms: SeekerUniforms, map: THREE.Texture, metresPerTile: number): THREE.MeshStandardMaterial {
  const material = new THREE.MeshStandardMaterial({ map, roughness: 1, metalness: 1 });
  decorate(material, uniforms, 'calyx-seeker-cloth', (shader) => {
    shader.fragmentShader = shader.fragmentShader
      .replace('#include <map_fragment>', `#include <map_fragment>
	float thread = diffuseColor.a;
	diffuseColor.a = 1.0;
	if ( uDye.a > 0.0 ) diffuseColor.rgb = redye( diffuseColor.rgb );
	// Linings sit one tile to the right: the same weave seen from its faded reverse.
	float lining = step( 1.0, vMapUv.x );
	diffuseColor.rgb = mix( diffuseColor.rgb, diffuseColor.rgb * 0.45 + vec3( 0.012, 0.007, 0.005 ), lining );
	thread *= 1.0 - lining;
	float nap = 1.0 - thread;
	vec2 grain = vMapUv * ${metresPerTile.toFixed(4)};
	float weave = texture2D( uDetail, grain * 13.0 ).g;
	diffuseColor.rgb *= ( 0.74 + 0.4 * weave ) * ( 0.76 + 0.36 * texture2D( uDetail, grain * 3.1 ).b );`)
      .replace('#include <roughnessmap_fragment>', 'float roughnessFactor = mix( 0.92, 0.6, thread );')
      .replace('#include <metalnessmap_fragment>', 'float metalnessFactor = 0.2 * thread;')
      .replace('#include <normal_fragment_maps>', 'normal = reliefNormal( normal, - vViewPosition, weave * 0.0008 * ( 1.0 - smoothstep( 0.0003, 0.0009, max( length( dFdx( grain ) ), length( dFdy( grain ) ) ) ) ) + thread * 0.0006, faceDirection );');
  });
  return material;
}

export interface ContactShadow {
  mesh: THREE.Mesh<THREE.PlaneGeometry, THREE.ShaderMaterial>;
  footL: THREE.Vector3;
  footR: THREE.Vector3;
  body: THREE.Vector4;
}

/** One quad: a broad body occlusion ellipse plus two tight foot contacts. */
export function createContactShadow(): ContactShadow {
  const footL = new THREE.Vector3(), footR = new THREE.Vector3(), body = new THREE.Vector4(0, 0, 0.4, 0.4);
  const geometry = new THREE.PlaneGeometry(2, 2);
  geometry.rotateX(-Math.PI / 2);
  const material = new THREE.ShaderMaterial({
    transparent: true,
    depthWrite: false,
    toneMapped: false,
    polygonOffset: true,
    polygonOffsetFactor: -2,
    polygonOffsetUnits: -6,
    uniforms: { uFootL: { value: footL }, uFootR: { value: footR }, uBody: { value: body } },
    vertexShader: /* glsl */ `
      varying vec2 vPlane;
      void main() {
        vPlane = position.xz;
        gl_Position = projectionMatrix * modelViewMatrix * vec4( position, 1.0 );
      }
    `,
    fragmentShader: /* glsl */ `
      uniform vec3 uFootL;
      uniform vec3 uFootR;
      uniform vec4 uBody; // centre xz, radius, strength
      varying vec2 vPlane;
      float blob( vec2 p, vec2 r ) {
        float d = clamp( 1.0 - length( p / r ), 0.0, 1.0 );
        return d * d * ( 3.0 - 2.0 * d );
      }
      void main() {
        float a = uBody.w * blob( vPlane - uBody.xy, vec2( uBody.z ) );
        float l = uFootL.z * blob( vPlane - uFootL.xy, vec2( 0.15, 0.24 ) );
        float r = uFootR.z * blob( vPlane - uFootR.xy, vec2( 0.15, 0.24 ) );
        float o = 1.0 - ( 1.0 - a ) * ( 1.0 - l ) * ( 1.0 - r );
        if ( o < 0.004 ) discard;
        gl_FragColor = vec4( 0.035, 0.045, 0.07, o );
      }
    `,
  });
  const mesh = new THREE.Mesh(geometry, material);
  mesh.name = 'SeekerContactShadow';
  mesh.renderOrder = 1;
  mesh.castShadow = false;
  mesh.receiveShadow = false;
  return { mesh, footL, footR, body };
}
