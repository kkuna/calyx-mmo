import * as THREE from 'three';

/**
 * The loose cloth's surface, worked out on the GPU. Only the lattice is simulated, and it is some forty times smaller than
 * the mesh drawn from it, so each step sends a couple of kilobytes in place of a hundred. That matters most in Firefox,
 * which passes everything to another process and waits for it within the frame.
 *
 * Shape, pleats and thickness are those of `SeekerCloth.skin`, which the tests hold this to.
 */

/** The cut of the garments. The same for everyone who wears them. */
export interface Pattern {
  /** Lattice column and row of each point, then how far it stands off the middle of the cloth in metres. */
  place: Float32Array;
  /** Which way each point faces: ±1 in z for a face, or for a hem the run of its edge over the whole garment in xy. */
  facing: Int8Array;
  /** First particle of the garment, its columns and its rows. */
  lattice: Uint8Array;
  /** Height of the pleats in metres, and their slope across and down. */
  pleat: Float32Array;
}

const HEAD = /* glsl */ `
attribute vec4 aLattice;
attribute vec3 aPleat;
uniform highp sampler2D uDrape;

/** Catmull-Rom weights and slopes at x on a line of n points, which runs on straight past either end. */
float clothCurve( float x, float n, out vec4 w, out vec4 d ) {
	float k = min( floor( x ), n - 2.0 ), s = x - k, s2 = s * s, s3 = s2 * s;
	if ( n < 4.0 ) {
		w = vec4( 0.0, 1.0 - s, s, 0.0 );
		d = vec4( 0.0, - 1.0, 1.0, 0.0 );
	} else {
		w = 0.5 * vec4( - s3 + 2.0 * s2 - s, 3.0 * s3 - 5.0 * s2 + 2.0, - 3.0 * s3 + 4.0 * s2 + s, s3 - s2 );
		d = 0.5 * vec4( - 3.0 * s2 + 4.0 * s - 1.0, 9.0 * s2 - 10.0 * s, - 9.0 * s2 + 8.0 * s + 1.0, 3.0 * s2 - 2.0 * s );
	}
	if ( k < 0.5 ) {
		w = vec4( 0.0, w.y + 2.0 * w.x, w.z - w.x, w.w );
		d = vec4( 0.0, d.y + 2.0 * d.x, d.z - d.x, d.w );
	}
	if ( k > n - 2.5 ) {
		w = vec4( w.x, w.y - w.w, w.z + 2.0 * w.w, 0.0 );
		d = vec4( d.x, d.y - d.w, d.z + 2.0 * d.w, 0.0 );
	}
	d *= n - 1.0;
	return k;
}

void clothSurface( out vec3 at, out vec3 facing ) {
	float cols = aLattice.y, rows = aLattice.z;
	vec4 wu, du, wv, dv;
	float c = clothCurve( position.x, cols, wu, du ), r = clothCurve( position.y, rows, wv, dv );
	at = vec3( 0.0 );
	vec3 across = vec3( 0.0 ), down = vec3( 0.0 );
	for ( int j = 0; j < 4; j ++ ) {
		float row = aLattice.x + clamp( r + float( j ) - 1.0, 0.0, rows - 1.0 ) * cols;
		vec3 line = vec3( 0.0 ), slope = vec3( 0.0 );
		for ( int i = 0; i < 4; i ++ ) {
			vec3 p = texelFetch( uDrape, ivec2( int( row + clamp( c + float( i ) - 1.0, 0.0, cols - 1.0 ) + 0.5 ), 0 ), 0 ).xyz;
			line += p * wu[ i ];
			slope += p * du[ i ];
		}
		at += line * wv[ j ];
		across += slope * wv[ j ];
		down += line * dv[ j ];
	}
	float wide = max( length( across ), 1e-6 ), tall = max( length( down ), 1e-6 );
	across /= wide;
	down /= tall;
	vec3 out0 = normalize( cross( down, across ) );
	at += out0 * aPleat.x;
	vec3 face = normalize( out0 - across * aPleat.y - down * aPleat.z );
	at += face * position.z;
	// A hem faces away from the cloth, square to its edge.
	vec2 run = normal.xy * vec2( wide, tall );
	facing = normal.z != 0.0 ? face * sign( normal.z )
		: normalize( cross( across * run.x + down * run.y + out0 * dot( run, aPleat.yz ), face ) );
}
`;

const SURFACE = '\n\tvec3 clothAt, clothFacing;\n\tclothSurface( clothAt, clothFacing );';

interface Shader { vertexShader: string; uniforms: Record<string, THREE.IUniform> }

function weave(shader: Shader, drape: THREE.IUniform, lit: boolean): void {
  shader.uniforms.uDrape = drape;
  const swap = (chunk: string, by: string): void => {
    if (!shader.vertexShader.includes(chunk)) throw new Error(`Cloth shader has no ${chunk}`);
    shader.vertexShader = shader.vertexShader.replace(chunk, by);
  };
  if (lit) swap('#include <beginnormal_vertex>', `${SURFACE}\n\tvec3 objectNormal = clothFacing;`);
  swap('#include <begin_vertex>', `${lit ? '' : SURFACE}\n\tvec3 transformed = clothAt;`);
  shader.vertexShader = HEAD + shader.vertexShader;
}

/** One wearer's cloth on the GPU. */
export class Drape {
  /** Particles in the wearer's own space, four numbers each. Fill this, then call `send`. */
  readonly particles: Float32Array;
  private readonly texture: THREE.DataTexture;

  /** Takes over how `mesh` is drawn, and is freed along with its geometry. */
  constructor(mesh: THREE.Mesh<THREE.BufferGeometry, THREE.Material>, pattern: Pattern, count: number) {
    this.particles = new Float32Array(count * 4);
    this.texture = new THREE.DataTexture(this.particles, count, 1, THREE.RGBAFormat, THREE.FloatType);
    this.texture.needsUpdate = true;
    const drape = { value: this.texture };

    // Attributes wrap the shared arrays afresh, so disposing one wearer's buffers leaves the others alone.
    const { geometry, material } = mesh;
    geometry.setAttribute('position', new THREE.BufferAttribute(pattern.place, 3));
    geometry.setAttribute('normal', new THREE.BufferAttribute(pattern.facing, 4, true));
    geometry.setAttribute('aLattice', new THREE.BufferAttribute(pattern.lattice, 4));
    geometry.setAttribute('aPleat', new THREE.BufferAttribute(pattern.pleat, 3));

    const dress = material.onBeforeCompile, key = material.customProgramCacheKey;
    material.onBeforeCompile = (shader, renderer) => {
      dress.call(material, shader, renderer);
      weave(shader, drape, true);
    };
    material.customProgramCacheKey = () => `${key.call(material)}-drape`;

    const shadow = new THREE.MeshDepthMaterial();
    shadow.onBeforeCompile = (shader) => weave(shader, drape, false);
    shadow.customProgramCacheKey = () => 'calyx-seeker-drape-shadow';
    mesh.customDepthMaterial = shadow;

    geometry.addEventListener('dispose', () => {
      this.texture.dispose();
      shadow.dispose();
    });
  }

  send(): void {
    this.texture.needsUpdate = true;
  }
}
