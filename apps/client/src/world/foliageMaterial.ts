import * as THREE from 'three'
import { LEAF_CUTOFF } from './foliageAtlas'
import { patch, WIND_GLSL } from './kit'
import type { Edit, Shared } from './kit'

/** Replaces Lambert's direct term: leaves wrap light and pass it through from behind, in shadow-map shade. */
export const LEAF_LIGHT = /* glsl */ `
varying float vGlow;
void RE_Direct_Leaf(const in IncidentLight directLight, const in vec3 geometryPosition, const in vec3 geometryNormal, const in vec3 geometryViewDir, const in vec3 geometryClearcoatNormal, const in LambertMaterial material, inout ReflectedLight reflectedLight) {
  float facing = dot(geometryNormal, directLight.direction);
  float wrap = 0.3 * min(1.0, vGlow * 2.0);
  float front = clamp((facing + wrap) / (1.0 + wrap), 0.0, 1.0);
  float toward = clamp(dot(-geometryViewDir, directLight.direction), 0.0, 1.0);
  float through = vGlow * (0.5 * clamp(0.5 - facing * 0.5, 0.0, 1.0) + 1.1 * toward * toward * toward);
  reflectedLight.directDiffuse += directLight.color * BRDF_Lambert(material.diffuseColor) * (front + through * vec3(1.18, 1.1, 0.55));
}
#undef RE_Direct
#define RE_Direct RE_Direct_Leaf`

/** Soft normals face the sky from both sides, so cards never flash as the camera orbits. */
export const SOFT_NORMAL = 'normal = normalize(vNormal);'

const VARYINGS = /* glsl */ `
varying vec3 vLeaf;
varying vec3 vAccent;
varying float vShade;
varying float vBark;
varying vec2 vGrain;`

const COMMON = /* glsl */ `${WIND_GLSL}
attribute vec4 leaf;   /* flex, occlusion, bark (below zero: foliage), phase */
attribute vec2 grain;`

/** Trees sway from the root, boughs nod on their own beat, leaves shiver. Shared with the shadow pass. */
const TREE_WIND = /* glsl */ `
{
  #ifdef USE_BATCHING
    mat4 own = batchingMatrix;
  #else
    mat4 own = instanceMatrix;
  #endif
  vec3 root = own[3].xyz;
  vec3 wind = valeWind(root.xz + position.xz * 0.6);
  // Undo the instance yaw so every tree leans downwind together.
  vec3 downwind = normalize(vec3(wind.x, 0.0, wind.y) * mat3(own));
  float tall = max(0.0, position.y) * 0.1;
  float beat = sin(uTime * 1.15 + root.x * 0.5 + root.z * 0.3);
  transformed += downwind * tall * tall * (0.1 * wind.z + 0.03 * beat);
  float nod = sin(uTime * 1.7 + leaf.w * 6.283 + root.x);
  transformed += leaf.x * (downwind * (0.1 * wind.z + 0.03 * nod) + vec3(0.0, 0.045 * nod * (0.4 + wind.z), 0.0));
  if (leaf.z < 0.0) transformed += normal * sin(uTime * 4.3 + dot(position, vec3(5.0, 3.0, 4.0))) * 0.014 * leaf.x * (0.4 + wind.z);
}`

const PLANT_COMMON = /* glsl */ `
attribute vec4 aSpot;    /* x, y, z, yaw */
attribute vec4 aTint;    /* foliage colour, size */
attribute vec4 aAccent;  /* seed head, petal or stem colour, rank */
uniform float uDensity;
uniform float uReach;`
const PLANT_PLACE = /* glsl */ `
{
  vec3 wind = valeWind(aSpot.xz);
  float away = distance(cameraPosition, aSpot.xyz);
  // Rank-ordered thinning: plants sink away one by one instead of popping in bands.
  float keep = uDensity * mix(1.0, 0.5, smoothstep(18.0 * uReach, 62.0 * uReach, away));
  float size = aTint.w * smoothstep(keep, keep * 0.84 - 0.02, aAccent.w) * mix(1.0, 1.35, smoothstep(20.0, 60.0, away)) * smoothstep(0.8, 2.3, away);
  vec2 turn = vec2(cos(aSpot.w), sin(aSpot.w));
  vec3 local = vec3(turn.x * position.x - turn.y * position.z, position.y, turn.y * position.x + turn.x * position.z) * size;
  float sway = leaf.x * size;
  float flutter = sin(uTime * 2.6 + aSpot.x * 3.1 + aSpot.z * 2.3 + leaf.w * 6.283) * 0.03;
  local.xz += (wind.xy * 0.34 + flutter) * sway;
  local.y -= sway * wind.z * 0.1;
  transformed = aSpot.xyz + local;
}`

const FRAGMENT: readonly Edit[] = [
  ['common', `${VARYINGS}\nuniform sampler2D uNoise;`],
  ['lights_lambert_pars_fragment', LEAF_LIGHT],
  ['map_fragment', /* glsl */ `
vec4 blade = texture2D(map, vMapUv);
{
  vec3 body = mix(vLeaf, vLeaf * vec3(1.5, 1.14, 0.62), smoothstep(0.35, 1.0, blade.g));
  body *= 0.86 + 0.28 * fract(blade.g * 7.0);
  body = mix(body, vAccent, blade.b) * (0.26 + 1.5 * blade.r);
  float alpha = blade.a;
  #ifndef FOLIAGE_PLANT
    // Cards seen edge-on dissolve before they turn into lines.
    vec3 flatNormal = normalize(cross(dFdx(vViewPosition), dFdy(vViewPosition)));
    alpha *= smoothstep(0.04, 0.3, abs(dot(flatNormal, normalize(vViewPosition))));
    // Bark: plated ridges stretched along the limb, lichen on the weather side.
    vec2 ridge = texture2D(uNoise, vGrain * vec2(2.2, 0.46)).rg;
    vec2 flake = texture2D(uNoise, vGrain * vec2(3.6, 1.1) + 0.37).rg;
    float crack = smoothstep(0.24, 0.78, ridge.r * 0.55 + flake.g * 0.45);
    vec3 bark = vAccent * (0.5 + 0.85 * crack) * (0.82 + 0.36 * flake.r);
    bark = mix(bark, vec3(0.13, 0.15, 0.065), smoothstep(0.58, 0.8, texture2D(uNoise, vGrain * 0.17 + 0.6).r) * 0.5);
    body = mix(body, bark, vBark);
    alpha = mix(alpha, 1.0, vBark);
  #endif
  diffuseColor = vec4(body * vShade, alpha);
}`, 'replace'],
  ['color_fragment', '', 'replace'],
  ['normal_fragment_maps', /* glsl */ `${SOFT_NORMAL}
normal = normalize(normal + (viewMatrix * vec4(blade.g - 0.5, 0.0, blade.r - 0.5, 0.0)).xyz * (1.0 - vBark) * 0.75);`],
]

const SHADE = /* glsl */ `
vShade = leaf.y;
vBark = step(0.0, leaf.z);
vGrain = grain;
vGlow = (1.0 - vBark) * (0.35 + 0.65 * smoothstep(0.4, 1.0, leaf.y));`

function lambert(atlas: THREE.Texture): THREE.MeshLambertMaterial {
  // Coverage from alpha resolves leaf edges in the multisampled target, so they hold still in motion.
  return new THREE.MeshLambertMaterial({ map: atlas, alphaTest: LEAF_CUTOFF, alphaToCoverage: true, side: THREE.DoubleSide })
}

export interface TreeMaterials { surface: THREE.Material; shadow: THREE.Material }
export function treeMaterials(shared: Shared, atlas: THREE.Texture): TreeMaterials {
  const uniforms = { uTime: shared.uTime, uNoise: shared.uNoise }
  const surface = lambert(atlas)
  patch(surface, 'tree', uniforms, [
    ['common', `${COMMON}\n${VARYINGS}\nvarying float vGlow;`],
    ['begin_vertex', `${TREE_WIND}\n${SHADE}
{
  #ifdef USE_BATCHING_COLOR
    vLeaf = vColor.rgb;
  #elif defined(USE_INSTANCING_COLOR)
    vLeaf = vColor.rgb;
  #else
    vLeaf = vec3(0.1, 0.12, 0.03);
  #endif
  float kind = leaf.z;
  vec3 bark = kind < 0.5 ? vec3(0.125, 0.098, 0.072) : kind < 1.5 ? vec3(0.25, 0.125, 0.066) : kind < 2.5 ? vec3(0.44, 0.4, 0.34) : vec3(0.27, 0.235, 0.195);
  vAccent = kind < 0.0 ? vec3(0.15, 0.11, 0.075) : bark;
}`],
  ], FRAGMENT)
  const shadow = new THREE.MeshDepthMaterial({ map: atlas, alphaTest: LEAF_CUTOFF, side: THREE.DoubleSide })
  patch(shadow, 'tree-shadow', uniforms, [
    ['common', `${COMMON}\nvarying float vBark;`],
    ['begin_vertex', `${TREE_WIND}\nvBark = step(0.0, leaf.z);`],
  ], [
    ['common', 'varying float vBark;'],
    ['map_fragment', 'diffuseColor.a = mix(texture2D(map, vMapUv).a, 1.0, step(0.5, vBark));', 'replace'],
  ])
  return { surface, shadow }
}

export function plantMaterial(shared: Shared, atlas: THREE.Texture, uDensity: THREE.IUniform, uReach: THREE.IUniform): THREE.Material {
  const material = lambert(atlas)
  material.defines = { ...material.defines, FOLIAGE_PLANT: '' }
  patch(material, 'plant', { uTime: shared.uTime, uNoise: shared.uNoise, uDensity, uReach }, [
    ['common', `${COMMON}\n${PLANT_COMMON}\n${VARYINGS}\nvarying float vGlow;`],
    ['beginnormal_vertex', /* glsl */ `
objectNormal = normalize(vec3(cos(aSpot.w) * normal.x - sin(aSpot.w) * normal.z, normal.y, sin(aSpot.w) * normal.x + cos(aSpot.w) * normal.z) + vec3(0.0, 0.9, 0.0));`],
    ['begin_vertex', `${PLANT_PLACE}\n${SHADE}\nvGlow *= 0.62;\nvLeaf = aTint.rgb;\nvAccent = aAccent.rgb;`],
  ], FRAGMENT)
  return material
}
