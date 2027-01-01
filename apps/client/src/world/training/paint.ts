import type * as THREE from 'three'
import { createReedbinderMaterial } from '../../entities/reedbinder/materials'

/** Lamp, cell, and the marks a fight leaves on the machine. One program covers every part. */
export interface Paint {
  material: THREE.MeshStandardMaterial
  lamp: { value: number }
  cell: { value: number }
  anger: { value: number }
  /** x: struck flash, y: frost cover, z: smoulder. */
  mark: { value: THREE.Vector3 }
  time: { value: number }
  dispose(): void
}

function swap(source: string, from: string, to: string): string {
  if (!source.includes(from)) throw new Error(`Practice automaton shader: missing "${from.slice(0, 40)}"`)
  return source.replace(from, () => to)
}

/** Ages like the Reedbinder's casing, minus the creek, with warm and cold lights driven apart. */
export function createPaint(mark: THREE.Vector3): Paint {
  const base = createReedbinderMaterial(), { material, time } = base, compile = material.onBeforeCompile
  const lamp = { value: 1 }, cell = { value: 0.5 }, anger = { value: 0 }, marks = { value: mark }
  material.onBeforeCompile = (shader, renderer) => {
    compile.call(material, shader, renderer)
    Object.assign(shader.uniforms, { uLamp: lamp, uCell: cell, uAnger: anger, uMark: marks })
    shader.vertexShader = swap(shader.vertexShader, 'vHeight = transformed.y;', 'vHeight = 9.0;')
    let f = shader.fragmentShader
    f = swap(f, 'uniform float uPulse;', 'uniform float uPulse; uniform float uLamp; uniform float uCell; uniform float uAnger; uniform vec3 uMark;')
    f = swap(f, 'diffuseColor.rgb = mix(c, diffuseColor.rgb, step(0.02, vSurf.z));', /* glsl */ `
  // Straw rope: fibres wind around each coil. The boss spirals about the chest, the keg about its post.
  if (vSurf.y > 0.97) {
    vec2 q = p.xy - vec2(0.0, 1.16);
    bool front = p.z > 0.1;
    float along = front ? atan(q.y, q.x) : atan(p.x, p.z), reach = front ? length(q) : 0.3;
    float lay = front ? reach / 0.0481 + along * 0.159 : p.y / 0.0525;
    float wind = along * reach * 52.0 + lay * 2.6;
    float fibre = texture2D(uWear, vec2(wind * 0.9, lay * 0.07 + along * 0.05)).r * 0.6 + texture2D(uWear, vec2(wind * 2.7, lay * 0.19)).r * 0.4;
    float strand = abs(fract(wind * 0.42) - 0.5) * 2.0;
    c *= (0.5 + 0.95 * fibre) * mix(0.72, 1.06, smoothstep(0.0, 0.3, strand));
    gHeight += (fibre - 0.5) * 0.0011 + smoothstep(0.0, 0.4, strand) * 0.0008;
  }
  // Rime spreads from high, exposed faces; scorching settles on the chest.
  float rime = smoothstep(1.02 - uMark.y * 0.95, 1.2 - uMark.y * 0.8, fine.r * 0.55 + broad.r * 0.4 + 0.3 * bn.y + 0.15 * edge);
  c = mix(c, vec3(0.62, 0.8, 0.9) * (0.75 + 0.4 * fine.r), rime * 0.68);
  float char_ = uMark.z * smoothstep(0.55, 0.12, length(p.xy - vec2(0.0, 1.16)) + (broad.r - 0.5) * 0.5) * step(0.0, p.z);
  c *= 1.0 - 0.7 * char_;
  gDull = max(gDull, rime * 0.5);
  gEmber = char_ * smoothstep(0.56, 0.72, fine.r * 0.6 + broad.r * 0.4 + 0.07 * sin(uGlowTime * 9.0 + p.y * 30.0));
  diffuseColor.rgb = mix(c, diffuseColor.rgb, step(0.02, vSurf.z));`)
    f = swap(f, 'float gWear; float gDull;', 'float gEmber; float gWear; float gDull;')
    f = swap(f, 'totalEmissiveRadiance += diffuseColor.rgb * vSurf.z * 4.0 * uPulse * breath;', /* glsl */ `
  float warm = step(diffuseColor.b, diffuseColor.r);
  vec3 hue = mix(diffuseColor.rgb, vec3(1.0, 0.1, 0.02), warm * uAnger * 0.8);
  totalEmissiveRadiance += hue * vSurf.z * 4.0 * mix(uCell, uLamp, warm) * breath;
  totalEmissiveRadiance += vec3(3.2, 0.72, 0.1) * gEmber;
  totalEmissiveRadiance += vec3(1.0, 0.82, 0.55) * uMark.x * (0.1 + 0.5 * pow(1.0 - saturate(dot(normal, normalize(vViewPosition))), 2.0));`)
    shader.fragmentShader = f
  }
  material.customProgramCacheKey = () => 'calyx-practice'
  return { material, lamp, cell, anger, mark: marks, time, dispose: base.dispose }
}
