import * as THREE from 'three'
import { makeRandom, type Surface } from './forge'

const paint = (hex: number, metal: number, rough: number, more: Partial<Surface> = {}): Surface =>
  ({ color: new THREE.Color(hex), metal, rough, glow: 0, coat: 0, patina: 0, ...more })

export const IVORY = paint(0xdccdaa, 0, 0.52, { coat: 1 })
export const IVORY_DEEP = paint(0xc3b08a, 0, 0.56, { coat: 1 })
export const TERRA = paint(0xa25535, 0, 0.5, { coat: 1 })
export const TERRA_DEEP = paint(0x7c3821, 0, 0.55, { coat: 1 })
export const GRAPHITE = paint(0x565c5e, 0.5, 0.48)
export const SOOT = paint(0x2b2f31, 0.35, 0.62)
export const STEEL = paint(0xd2cdc0, 1, 0.2)
export const BRUSHED = paint(0x9f9a8e, 1, 0.36)
export const BRONZE = paint(0xa87c43, 1, 0.38, { patina: 0.18 })
export const COPPER = paint(0xd08350, 0.7, 0.38, { patina: 0.4 })
export const THREAD = paint(0xd08a55, 0.4, 0.46, { patina: 0.12 })
/** Fresh wire, kept dull enough to read as copper in the shade. */
export const TWINE = paint(0xe3a06a, 0.1, 0.5)
export const COPPER_OLD = paint(0xa8663f, 0.45, 0.5, { patina: 0.7 })
export const RUBBER = paint(0x26282a, 0, 0.66)
export const CABLE_RUST = paint(0x83391f, 0, 0.6)
export const CABLE_TEAL = paint(0x2c5f5d, 0, 0.6)
export const LIGHT = paint(0x38e2cf, 0, 0.4, { glow: 2.1 })
export const LIGHT_SOFT = paint(0x2fc9bb, 0, 0.4, { glow: 1.1 })
export const REED = paint(0xb9a260, 0, 0.86)
export const REED_GREEN = paint(0x838c48, 0, 0.84)
export const REED_HEAD = paint(0x5b3a20, 0, 0.95)
export const WOOD = paint(0x8a6a48, 0, 0.88)
export const HEMP = paint(0xa98f60, 0, 0.94)
export const MADDER = paint(0x9c3022, 0, 0.9)
export const INDIGO = paint(0x2f5f6c, 0, 0.9)
export const BONE = paint(0xe6dabb, 0, 0.55)
export const CHALK = paint(0xefe5cb, 0, 0.92)

/** Tileable wear: R soft fractal, G fine crackle. Two octave families keep both readable up close. */
function wearTexture(): THREE.DataTexture {
  const size = 256, data = new Uint8Array(size * size * 2), random = makeRandom(0x2eedb1)
  const layer = (periods: readonly number[], falloff: number): Float32Array => {
    const out = new Float32Array(size * size)
    let amp = 1, total = 0
    for (const period of periods) {
      const grid = Float32Array.from({ length: period * period }, random), cells = size / period
      total += amp
      for (let y = 0; y < size; y++) {
        const gy = y / cells, iy = Math.floor(gy), fy = gy - iy, v = fy * fy * (3 - 2 * fy), r0 = iy * period, r1 = ((iy + 1) % period) * period
        for (let x = 0; x < size; x++) {
          const gx = x / cells, ix = Math.floor(gx), fx = gx - ix, u = fx * fx * (3 - 2 * fx), jx = (ix + 1) % period
          const a = grid[r0 + ix]!, b = grid[r0 + jx]!, c = grid[r1 + ix]!, d = grid[r1 + jx]!
          out[y * size + x]! += amp * (a + (b - a) * u + (c + (d - c) * u - a - (b - a) * u) * v)
        }
      }
      amp *= falloff
    }
    for (let i = 0; i < out.length; i++) out[i]! /= total
    return out
  }
  const broad = layer([8, 16, 32, 64, 128], 0.6), fine = layer([16, 32], 0.5)
  for (let i = 0; i < size * size; i++) {
    data[i * 2] = THREE.MathUtils.clamp((broad[i]! - 0.5) * 2.1 + 0.5, 0, 1) * 255
    data[i * 2 + 1] = (1 - Math.min(1, Math.abs(fine[i]! - 0.5) * 9)) * 255
  }
  const texture = new THREE.DataTexture(data, size, size, THREE.RGFormat)
  texture.wrapS = texture.wrapT = THREE.RepeatWrapping
  texture.magFilter = THREE.LinearFilter
  texture.minFilter = THREE.LinearMipmapLinearFilter
  texture.generateMipmaps = true
  texture.anisotropy = 4
  texture.needsUpdate = true
  return texture
}

/** Inserts GLSL after (or in place of) a named shader chunk; a renamed chunk fails loudly. */
export function splice(source: string, chunk: string, code: string, replace = false): string {
  const tag = `#include <${chunk}>`
  if (!source.includes(tag)) throw new Error(`Reedbinder shader: missing chunk ${chunk}`)
  return source.replace(tag, () => replace ? code : `${tag}\n${code}`)
}

const AGE_COLOR = /* glsl */ `
float gWear; float gDull; float gWet; float gHeight;
{
  vec3 bn = normalize(vRestNormal), w = bn * bn; w *= w; w /= w.x + w.y + w.z;
  vec3 p = vRest;
  vec2 broad = texture2D(uWear, p.zy * 0.9).rg * w.x + texture2D(uWear, p.xz * 0.9).rg * w.y + texture2D(uWear, p.xy * 0.9).rg * w.z;
  vec2 fine = texture2D(uWear, p.zy * 4.3 + 0.31).rg * w.x + texture2D(uWear, p.xz * 4.3 + 0.31).rg * w.y + texture2D(uWear, p.xy * 4.3 + 0.31).rg * w.z;
  // Long hand-rubbed scratches and rain tracks share one stretched lookup.
  vec2 across = vec2(p.x * 0.7 + p.z * 0.7, p.y);
  float scratch = texture2D(uWear, across * vec2(0.8, 9.0)).g;
  float run = texture2D(uWear, across * vec2(7.0, 0.55)).r * (1.0 - abs(bn.y));
  float ao = vAge.x, coat = vAge.y, hidden = 1.0 - ao, metal = vSurf.x, edge = vSurf.w;
  float grime = smoothstep(0.1, 0.75, hidden + (broad.r - 0.5) * 0.55);
  vec3 c = diffuseColor.rgb;

  // Fired glaze: uneven tone, chips that show buff clay, crackle that holds dirt.
  float chip = edge * smoothstep(0.34, 0.52, fine.r * 0.65 + broad.r * 0.35);
  float flake = smoothstep(0.69, 0.72, fine.r * 0.5 + broad.r * 0.5);
  float craze = smoothstep(0.86, 1.0, fine.g) * smoothstep(0.45, 0.7, broad.r);
  vec3 glaze = c * (0.8 + 0.36 * broad.r) * mix(vec3(1.0), vec3(1.05, 0.98, 0.86), fine.r);
  glaze = mix(glaze, glaze * vec3(0.42, 0.35, 0.27), craze * 0.5);
  glaze = mix(glaze, vec3(0.56, 0.44, 0.3) * (0.7 + 0.5 * fine.r), max(chip * 0.8, flake * 0.55));
  glaze = mix(glaze, glaze * vec3(0.5, 0.4, 0.3), smoothstep(0.52, 0.86, run) * 0.75);
  glaze = mix(glaze, glaze * vec3(0.34, 0.27, 0.19), grime * 0.85);

  // Metal: oxide in the corners, bright where hands, water and joints have rubbed it.
  float rub = edge * smoothstep(0.22, 0.5, fine.r * 0.6 + broad.r * 0.45);
  vec3 bare = c * (0.72 + 0.5 * broad.r);
  bare = mix(bare, bare * vec3(1.0, 0.56, 0.34) * 0.8, grime * smoothstep(0.35, 0.7, fine.r) * 0.8);
  bare *= 1.0 - 0.45 * grime;
  bare = mix(bare, max(c, vec3(0.5, 0.48, 0.43)), rub * 0.85 * step(0.3, metal));
  bare = mix(bare, bare * 1.35 + 0.03, smoothstep(0.8, 1.0, scratch) * 0.35 * metal);
  float bloom = smoothstep(0.62, 0.3, broad.r * 0.55 + fine.r * 0.45 + 0.28 * (1.0 - vAge.z) - hidden * 0.2) * min(1.0, vAge.z * 1.6);
  bare = mix(bare, mix(vec3(0.07, 0.2, 0.17), vec3(0.26, 0.47, 0.4), fine.r), bloom);
  c = mix(bare, glaze, coat);

  // A tide mark of silt and algae where the creek has stood for years.
  gWet = 1.0 - smoothstep(0.02, 0.16 + 0.16 * broad.r, vHeight);
  float slime = smoothstep(0.0, 0.05, vHeight) * (1.0 - smoothstep(0.06, 0.3 + 0.2 * run, vHeight)) * (1.0 - step(2.0, vSurf.z * 4.0));
  c = mix(c, vec3(0.1, 0.105, 0.045) * (0.6 + fine.r), slime * 0.5 * smoothstep(0.3, 0.62, broad.r + 0.2 * hidden));
  c *= 1.0 - 0.42 * gWet;
  gWear = mix(rub, 0.0, coat);
  gDull = max(bloom * (1.0 - coat), max(chip, grime * 0.6) * coat);
  float fibrous = (1.0 - coat) * step(0.8, vSurf.y);
  gWet *= 1.0 - 0.7 * fibrous;
  gHeight = (fine.r - 0.5) * 0.0008 * (1.0 - fibrous) - craze * coat * 0.0008 - max(flake, chip * 0.6) * coat * 0.0011 + rub * 0.0006;
  diffuseColor.rgb = mix(c, diffuseColor.rgb, step(0.02, vSurf.z));
}`

export interface ReedbinderMaterial {
  material: THREE.MeshStandardMaterial
  /** Brightness of the status lights. */
  pulse: { value: number }
  time: { value: number }
  dispose(): void
}

/** One program for the whole machine: every surface property travels per vertex, wear is procedural. */
export function createReedbinderMaterial(): ReedbinderMaterial {
  const wear = wearTexture(), pulse = { value: 1 }, time = { value: 0 }
  const material = new THREE.MeshStandardMaterial({ vertexColors: true, roughness: 1, metalness: 1 })
  material.onBeforeCompile = (shader) => {
    Object.assign(shader.uniforms, { uWear: { value: wear }, uPulse: pulse, uGlowTime: time })
    shader.vertexShader = splice(shader.vertexShader, 'common', /* glsl */ `
attribute vec4 aSurf; attribute vec4 aAge;
varying vec4 vSurf; varying vec4 vAge; varying vec3 vRest; varying vec3 vRestNormal; varying float vHeight;`)
    shader.vertexShader = splice(shader.vertexShader, 'project_vertex', /* glsl */ `
vSurf = aSurf; vAge = aAge; vRest = position; vRestNormal = normal;
// The root sits on the water surface, so its local height is the height above the creek.
vHeight = transformed.y;`)
    let f = shader.fragmentShader
    f = splice(f, 'common', /* glsl */ `
uniform sampler2D uWear; uniform float uPulse; uniform float uGlowTime;
varying vec4 vSurf; varying vec4 vAge; varying vec3 vRest; varying vec3 vRestNormal; varying float vHeight;`)
    f = splice(f, 'color_fragment', AGE_COLOR)
    f = splice(f, 'roughnessmap_fragment', /* glsl */ `
float roughnessFactor = mix(vSurf.y, 0.3, gWear * 0.8);
roughnessFactor = mix(roughnessFactor, 0.86, gDull);
roughnessFactor = mix(roughnessFactor, 0.16, gWet * 0.75);`, true)
    f = splice(f, 'metalnessmap_fragment', 'float metalnessFactor = max(vSurf.x, gWear) * (1.0 - gDull);', true)
    f = splice(f, 'normal_fragment_maps', /* glsl */ `
{
  // Relief from screen derivatives; it dissolves with distance before it can shimmer.
  vec3 sx = dFdx(-vViewPosition), sy = dFdy(-vViewPosition), r1 = cross(sy, normal), r2 = cross(normal, sx);
  float det = dot(sx, r1), fade = 1.0 - smoothstep(3.5, 9.0, length(vViewPosition));
  vec3 g = sign(det) * (dFdx(gHeight) * r1 + dFdy(gHeight) * r2) * fade;
  normal = normalize(abs(det) * normal - g);
}`)
    f = splice(f, 'emissivemap_fragment', /* glsl */ `
{
  float breath = 0.82 + 0.18 * sin(uGlowTime * 2.1 - vRest.x * 3.2 - vRest.y * 1.7);
  totalEmissiveRadiance += diffuseColor.rgb * vSurf.z * 4.0 * uPulse * breath;
}`)
    f = splice(f, 'lights_fragment_end', /* glsl */ `
reflectedLight.indirectDiffuse *= vAge.x; reflectedLight.indirectSpecular *= vAge.x;
reflectedLight.directDiffuse *= 0.45 + 0.55 * vAge.x; reflectedLight.directSpecular *= 0.3 + 0.7 * vAge.x;`)
    f = splice(f, 'opaque_fragment', /* glsl */ `
{
  vec3 up = normalize((viewMatrix * vec4(0.0, 1.0, 0.0, 0.0)).xyz);
  float rim = pow(1.0 - saturate(dot(normal, normalize(vViewPosition))), 3.4) * (0.3 + 0.7 * saturate(0.5 + 0.5 * dot(normal, up)));
  outgoingLight += vec3(1.0, 0.82, 0.6) * (0.2 + diffuseColor.rgb) * rim * 0.34 * vAge.x;
}
#include <opaque_fragment>`, true)
    shader.fragmentShader = f
  }
  material.customProgramCacheKey = () => 'calyx-reedbinder'
  return { material, pulse, time, dispose() { material.dispose(); wear.dispose() } }
}
