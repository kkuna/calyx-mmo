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
    roughness: 0.14, metalness: 0, transparent: true, depthWrite: false, side: THREE.DoubleSide,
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
float wFoam;`],
    ['color_fragment', /* glsl */ `
{
  vec2 p = vWorldPos.xz;
  vec2 rim = step(abs(p), vec2(uHalf - 1.0));
  float bed = texture2D(uMask, p / (2.0 * uHalf) + 0.5).g * ${HEIGHT_SPAN.toFixed(1)} + ${HEIGHT_MIN.toFixed(1)};
  float depth = mix(vFlow.z, vWorldPos.y - bed, rim.x * rim.y);
  vec2 s = vec2(vFlow.x, vFlow.y);
  vec4 a = texture2D(uNoise, s * vec2(0.085, 0.15) - vec2(uTime * 0.075, 0.0));
  vec4 b = texture2D(uNoise, s * vec2(0.23, 0.31) - vec2(uTime * 0.19, uTime * 0.013) + 0.4);
  vec4 c = texture2D(uNoise, p * 0.52 + vec2(uTime * 0.05, -uTime * 0.07));
  vec2 ripple = (a.ba - 0.5) * 0.55 + (b.ba - 0.5) * 0.6 + (c.ba - 0.5) * 0.4;
  float away = length(cameraPosition - vWorldPos);
  ripple *= mix(0.8, 0.4, smoothstep(12.0, 60.0, away));
  wNormal = normalize(vec3(-ripple.x, 1.0, -ripple.y));

  float d = clamp(depth / 0.62, 0.0, 1.0);
  vec3 water = mix(vec3(0.16, 0.6, 0.52), vec3(0.012, 0.25, 0.29), smoothstep(0.05, 0.95, d));
  // Sunlit caustic net on the shallows.
  float net = pow(1.0 - abs(b.r * 2.0 - 1.0), 5.0) + pow(1.0 - abs(c.r * 2.0 - 1.0), 6.0);
  water += vec3(0.16, 0.3, 0.24) * net * 0.3 * (1.0 - d * 0.7);

  // Foam laps the banks and wraps every stone, broken into moving lace.
  float lace = a.r * 0.55 + c.r * 0.6;
  float edge = 1.0 - smoothstep(0.0, 0.13, depth);
  float lap = smoothstep(0.75, 0.98, sin(depth * 42.0 - uTime * 1.5 + a.r * 6.0)) * (1.0 - smoothstep(0.08, 0.26, depth));
  wFoam = clamp(smoothstep(0.42, 0.78, edge * 0.85 + lace * 0.45 - 0.08) * step(0.002, edge) + lap * 0.45 * smoothstep(0.4, 0.62, lace), 0.0, 1.0);
  wFoam = max(wFoam, smoothstep(0.71, 0.83, a.r * 0.6 + b.r * 0.45) * 0.55 * (1.0 - smoothstep(0.2, 0.5, depth)));
  diffuseColor.rgb = mix(water, vec3(0.88, 0.95, 0.92), wFoam);
  diffuseColor.a = max(mix(0.42, 0.93, smoothstep(0.02, 0.7, d)), wFoam * 0.92) * smoothstep(-0.015, 0.02, depth);
}`],
    ['roughnessmap_fragment', 'roughnessFactor = mix(roughnessFactor, 0.85, wFoam);'],
    ['normal_fragment_maps', 'normal = normalize((viewMatrix * vec4(wNormal, 0.0)).xyz);'],
    // The raw sun lobe would bleach the whole reach white; keep the turquoise and add sparkle.
    ['lights_fragment_end', 'reflectedLight.directSpecular *= 0.22;'],
    ['emissivemap_fragment', /* glsl */ `
{
  // Hard sun glitter: tight sparkles that survive any environment lighting setup.
  vec3 ray = normalize(vWorldPos - cameraPosition);
  float hit = dot(reflect(ray, wNormal), uSun);
  totalEmissiveRadiance += vec3(1.0, 0.93, 0.76) * (smoothstep(0.972, 0.995, hit) * 1.5 + smoothstep(0.75, 0.98, hit) * 0.05) * (1.0 - wFoam);
}`],
  ])
  const mesh = scope.mesh(geometry, material, 'creek')
  mesh.renderOrder = 2
}
