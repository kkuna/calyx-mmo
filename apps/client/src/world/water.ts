import * as THREE from 'three'
import { groundHeight } from '@calyx/shared'
import type { ArenaLayout } from '@calyx/shared'
import { patch, WORLD_VARYINGS, WORLD_VERTEX } from './kit'
import type { Scope, Shared } from './kit'
import { HEIGHT_MIN, HEIGHT_SPAN } from './terrain'
import type { GroundMask } from './terrain'

/** The creek: a flat ribbon whose shoreline is simply where the sculpted bed rises through it. */
export function buildCreek(scope: Scope, shared: Shared, mask: GroundMask, layout: ArenaLayout): void {
  const { points, halfWidths } = layout.creek, across = 6
  const positions: number[] = [], normals: number[] = [], flow: number[] = [], index: number[] = []
  let along = 0
  points.forEach((p, i) => {
    const a = points[Math.max(0, i - 1)]!, b = points[Math.min(points.length - 1, i + 1)]!
    const len = Math.hypot(b.x - a.x, b.z - a.z), tx = (b.x - a.x) / len, tz = (b.z - a.z) / len
    if (i) along += Math.hypot(p.x - points[i - 1]!.x, p.z - points[i - 1]!.z)
    for (let k = 0; k <= across; k++) {
      const v = ((k / across) * 2 - 1) * (halfWidths[i]! + 1.9)
      const x = p.x - tz * v, z = p.z + tx * v
      positions.push(x, layout.waterLevel, z)
      normals.push(0, 1, 0)
      flow.push(along, v, layout.waterLevel - groundHeight(x, z))
    }
  })
  for (let i = 0; i < points.length - 1; i++) {
    for (let k = 0; k < across; k++) {
      const a = i * (across + 1) + k, b = a + 1, c = a + across + 1, d = c + 1
      index.push(a, b, c, b, d, c)
    }
  }
  const geometry = new THREE.BufferGeometry()
  geometry.setAttribute('position', new THREE.Float32BufferAttribute(positions, 3))
  geometry.setAttribute('normal', new THREE.Float32BufferAttribute(normals, 3))
  geometry.setAttribute('flow', new THREE.Float32BufferAttribute(flow, 3))
  geometry.setIndex(index)

  const material = new THREE.MeshStandardMaterial({
    roughness: 0.07, metalness: 0, transparent: true, depthWrite: false, side: THREE.DoubleSide,
  })
  patch(material, 'creek', {
    uNoise: shared.uNoise, uTime: shared.uTime, uSun: shared.uSun, uMask: { value: mask.texture },
    uHalf: { value: layout.terrainHalf },
  }, [
    ['common', `${WORLD_VARYINGS}\nattribute vec3 flow;\nvarying vec3 vFlow;`],
    ['project_vertex', `${WORLD_VERTEX}\nvFlow = flow;`],
  ], [
    ['common', /* glsl */ `${WORLD_VARYINGS}
varying vec3 vFlow;
uniform sampler2D uNoise;
uniform sampler2D uMask;
uniform float uTime;
uniform float uHalf;
uniform vec3 uSun;
vec3 wNormal;
vec3 wBounce;
float wFoam;
float wNear;`],
    ['color_fragment', /* glsl */ `
{
  vec2 p = vWorldPos.xz;
  vec2 rim = step(abs(p), vec2(uHalf - 1.0));
  float bed = texture2D(uMask, p / (2.0 * uHalf) + 0.5).g * ${HEIGHT_SPAN.toFixed(1)} + ${HEIGHT_MIN.toFixed(1)};
  float depth = mix(vFlow.z, vWorldPos.y - bed, rim.x * rim.y);
  vec3 ray = vWorldPos - cameraPosition;
  float away = length(ray);
  ray /= away;

  // Distant reaches face the low sun edge-on; hold them below the brightness of the sky.
  wNear = 1.0 - smoothstep(28.0, 85.0, away);

  // Long swells slide downstream; shallow water chatters over the stones beneath it.
  vec2 s = vFlow.xy;
  float shallow = 1.0 - smoothstep(0.08, 0.42, depth);
  vec4 a = texture2D(uNoise, s * vec2(0.06, 0.13) - vec2(uTime * 0.055, 0.0));
  vec4 b = texture2D(uNoise, s * vec2(0.19, 0.3) - vec2(uTime * 0.15, uTime * 0.013) + 0.4);
  vec4 c = texture2D(uNoise, p * 0.47 + vec2(uTime * 0.05, -uTime * 0.07));
  vec4 e = texture2D(uNoise, s * vec2(0.7, 1.05) - vec2(uTime * 0.42, -uTime * 0.03));
  vec2 ripple = (a.ba - 0.5) * 0.3 + (b.ba - 0.5) * 0.3 + (c.ba - 0.5) * 0.2;
  ripple += (e.ba - 0.5) * mix(0.1, 0.34, shallow) * (1.0 - smoothstep(6.0, 26.0, away));
  ripple *= mix(1.0, 0.42, smoothstep(10.0, 60.0, away));
  wNormal = normalize(vec3(-ripple.x, 1.0, -ripple.y));

  // Looking along the surface crosses more water than looking down through it.
  float facing = clamp(dot(-ray, wNormal), 0.0, 1.0);
  float path = max(depth, 0.0) * (1.0 + 0.85 / max(facing, 0.3));
  float murk = 1.0 - exp(-path * 1.02);
  vec3 body = mix(vec3(0.08, 0.19, 0.145), vec3(0.012, 0.085, 0.084), smoothstep(0.1, 1.25, path));
  float fresnel = 0.02 + 0.98 * pow(1.0 - facing, 5.0);

  // Sparse foam: broken lace where the current meets stone, streaks where the bed comes up.
  float lace = a.r * 0.35 + e.r * 0.5 + c.g * 0.3;
  float edge = 1.0 - smoothstep(0.01, 0.1, depth);
  float fleck = texture2D(uNoise, p * 2.3 - vec2(uTime * 0.06, 0.0)).r * 0.6 + e.g * 0.4;
  wFoam = edge * smoothstep(0.56, 0.7, lace) * smoothstep(0.5, 0.72, fleck) * 0.7;
  wFoam = max(wFoam, smoothstep(0.69, 0.84, b.r * 0.45 + e.r * 0.3 + a.r * 0.35) * smoothstep(0.03, 0.1, depth) * (1.0 - smoothstep(0.2, 0.44, depth)) * smoothstep(0.46, 0.7, fleck) * 0.55);

  diffuseColor.rgb = mix(body, vec3(0.72, 0.78, 0.74), wFoam);
  float cover = 1.0 - (1.0 - murk) * (1.0 - min(0.8, fresnel));
  diffuseColor.a = max(cover, wFoam) * smoothstep(0.0, 0.035, depth);

  // The banks and tree line stand in the reflection; only steeper glances find open sky.
  vec3 bounce = reflect(ray, wNormal);
  float trees = 1.0 - smoothstep(0.02, 0.44, bounce.y + (a.r - 0.5) * 0.12 + (texture2D(uNoise, bounce.xz * 1.7).r - 0.5) * 0.2);
  wBounce = mix(vec3(1.0), vec3(0.17, 0.21, 0.14), trees * 0.86) * mix(0.3, 1.0, wNear);
}`],
    ['roughnessmap_fragment', 'roughnessFactor = mix(roughnessFactor, 0.85, wFoam);'],
    ['normal_fragment_maps', 'normal = normalize((viewMatrix * vec4(wNormal, 0.0)).xyz);'],
    // Blending scales the whole surface by its opacity, so lift the reflection to survive clear water.
    ['lights_fragment_end', /* glsl */ `
{
  float clear = 1.0 / max(0.12, diffuseColor.a);
  reflectedLight.directSpecular *= 0.05 * clear;
  reflectedLight.indirectSpecular *= wBounce * clear * (1.0 - wFoam) * smoothstep(0.0, 0.1, diffuseColor.a);
}`],
    ['emissivemap_fragment', /* glsl */ `
{
  // Sun glitter: small hard sparks that break apart as the ripples pass.
  vec3 ray = normalize(vWorldPos - cameraPosition);
  float hit = dot(reflect(ray, wNormal), uSun);
  totalEmissiveRadiance += vec3(1.0, 0.9, 0.7) * (smoothstep(0.9925, 0.9992, hit) * 2.4 + smoothstep(0.9, 1.0, hit) * 0.07) * (1.0 - wFoam) * wNear;
}`],
  ])
  const mesh = scope.mesh(geometry, material, 'creek')
  mesh.renderOrder = 2
}
