import * as THREE from 'three';

/** Uniforms shared by every Seeker material. */
export interface SeekerUniforms {
  uVisibility: { value: number };
  uRimColor: { value: THREE.Color };
  uRimStrength: { value: number };
  uPulse: { value: number };
}

export function createUniforms(): SeekerUniforms {
  return {
    uVisibility: { value: 1 },
    uRimColor: { value: new THREE.Color(1, 0.8, 0.56) },
    uRimStrength: { value: 0.42 },
    uPulse: { value: 1 },
  };
}

const FRAGMENT_HEAD = /* glsl */ `
uniform float uVisibility;
uniform vec3 uRimColor;
uniform float uRimStrength;
uniform float uPulse;
`;

/** Screen-door fade: stays in the opaque pass, so depth, shadows and sorting remain correct. */
const DITHER = /* glsl */ `
	if ( uVisibility < 0.999 ) {
		float ign = fract( 52.9829189 * fract( dot( gl_FragCoord.xy, vec2( 0.06711056, 0.00583715 ) ) ) );
		if ( ign >= uVisibility ) discard;
	}
`;

/** Soft Fresnel edge, biased to sky-facing normals so it reads as light rather than outline. */
const RIM = /* glsl */ `
	{
		vec3 rimView = normalize( vViewPosition );
		vec3 rimUp = normalize( ( viewMatrix * vec4( 0.0, 1.0, 0.0, 0.0 ) ).xyz );
		float rim = pow( 1.0 - saturate( dot( normal, rimView ) ), 3.2 );
		rim *= 0.35 + 0.65 * saturate( 0.5 + 0.5 * dot( normal, rimUp ) );
		outgoingLight += uRimColor * ( 0.26 + diffuseColor.rgb ) * rim * uRimStrength;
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
      .replace('#include <opaque_fragment>', RIM);
  };
  material.customProgramCacheKey = () => key;
}

/** Vertex-coloured armour/cloth/skin material; metal, roughness and glow travel per vertex. */
export function createBodyMaterial(uniforms: SeekerUniforms): THREE.MeshStandardMaterial {
  const material = new THREE.MeshStandardMaterial({ vertexColors: true, roughness: 1, metalness: 1 });
  decorate(material, uniforms, 'calyx-seeker-body', (shader) => {
    shader.vertexShader = `attribute vec3 aSurf;\nvarying vec3 vSurf;\n${shader.vertexShader}`
      .replace('#include <begin_vertex>', '#include <begin_vertex>\n\tvSurf = aSurf;');
    shader.fragmentShader = `varying vec3 vSurf;\n${shader.fragmentShader}`
      .replace('#include <roughnessmap_fragment>', 'float roughnessFactor = roughness * vSurf.y;')
      .replace('#include <metalnessmap_fragment>', 'float metalnessFactor = metalness * vSurf.x;')
      .replace('#include <emissivemap_fragment>', '#include <emissivemap_fragment>\n\ttotalEmissiveRadiance += diffuseColor.rgb * vSurf.z * uPulse;');
  });
  return material;
}

/** Cloak material: atlas alpha is the metal-thread mask, not opacity. */
export function createClothMaterial(uniforms: SeekerUniforms, map: THREE.Texture): THREE.MeshStandardMaterial {
  const material = new THREE.MeshStandardMaterial({ map, roughness: 1, metalness: 1 });
  decorate(material, uniforms, 'calyx-seeker-cloth', (shader) => {
    shader.fragmentShader = shader.fragmentShader
      .replace('#include <map_fragment>', '#include <map_fragment>\n\tfloat thread = diffuseColor.a;\n\tdiffuseColor.a = 1.0;')
      .replace('#include <roughnessmap_fragment>', 'float roughnessFactor = mix( 0.84, 0.4, thread );')
      .replace('#include <metalnessmap_fragment>', 'float metalnessFactor = 0.55 * thread;');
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
