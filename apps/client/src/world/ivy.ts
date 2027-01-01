import * as THREE from 'three'
import { lerp, patch, WIND_GLSL } from './kit'
import type { Sculptor, Shared, Vec3 } from './kit'

/** Creepers that own the old stone: hanging strands, mats rooted to walls, and grass on ledges. */

const LEAVES = [0x4d5630, 0x5a6034, 0x424c2c, 0x6a6539].map((c) => new THREE.Color(c))
/** The first strands to turn at the end of summer. */
const TURNED = [0x7d4a2e, 0x8c6a38].map((c) => new THREE.Color(c))
const STEM = new THREE.Color(0x4d3d28), STRAW = new THREE.Color(0xa08a4a), BLADE = new THREE.Color(0x6b7032)

function leafTone(s: Sculptor, random: () => number, turned: number): void {
  const lot = random() < turned ? TURNED : LEAVES
  s.color(lot[Math.floor(random() * lot.length)]!, 0.62 + random() * 0.75)
}

/** Leafy strands hanging from an edge; `flex` grows toward the loose end. */
export function hangVine(s: Sculptor, x: number, y: number, z: number, length: number, random: () => number): void {
  s.matrix.identity()
  const yaw = random() * 3.14, c = Math.cos(yaw), d = Math.sin(yaw), steps = Math.max(3, Math.round(length / 0.15)), turned = random() < 0.16 ? 0.7 : 0.05
  let px = x, py = y, pz = z
  for (let i = 0; i < steps; i++) {
    const t = (i + 1) / steps, nx = x + Math.sin(t * 5 + yaw) * 0.07 * t, ny = y - length * t, nz = z + Math.cos(t * 4 + yaw) * 0.07 * t
    s.flex = t
    s.color(STEM, 0.9)
    s.tri([px - c * 0.011, py, pz - d * 0.011], [px + c * 0.011, py, pz + d * 0.011], [nx, ny, nz])
    for (const side of [-1, 1]) {
      if (random() < 0.1 + t * 0.25) continue
      const a = yaw + side * (0.6 + random() * 1.3), size = (0.1 + random() * 0.09) * (1.15 - t * 0.5), lx = Math.cos(a), lz = Math.sin(a)
      leafTone(s, random, turned)
      const tip: Vec3 = [nx + lx * size, ny - size * 0.8, nz + lz * size], w = size * 0.46
      s.tri([nx, ny + 0.03, nz], [nx + lx * size * 0.5 - lz * w, ny - size * 0.2, nz + lz * size * 0.5 + lx * w], tip)
      s.tri([nx, ny + 0.03, nz], tip, [nx + lx * size * 0.5 + lz * w, ny - size * 0.2, nz + lz * size * 0.5 - lx * w], 0.86)
    }
    px = nx; py = ny; pz = nz
  }
  s.flex = 0
}

/**
 * Ivy rooted at `foot`, climbing a wall. `along` runs across the wall and `out` is its normal;
 * `fits` keeps every leaf on surviving stone.
 */
export function climbIvy(
  s: Sculptor, foot: Vec3, along: Vec3, out: Vec3, tall: number, spread: number, random: () => number,
  fits: (across: number, up: number) => boolean = () => true,
): void {
  s.matrix.identity()
  const turned = random() < 0.3 ? 0.22 : 0.04, at = (u: number, v: number, lift: number): Vec3 => [foot[0] + along[0] * u + out[0] * lift, foot[1] + v, foot[2] + along[2] * u + out[2] * lift]
  const shoot = (u0: number, v0: number, lean: number, length: number, depth: number): void => {
    let u = u0, v = v0, heading = lean
    const steps = Math.max(3, Math.round(length / 0.17))
    for (let i = 0; i < steps; i++) {
      heading = lerp(heading, 0, 0.1) + (random() - 0.5) * 0.75
      const nu = u + Math.sin(heading) * 0.17, nv = v + Math.cos(heading) * 0.17, t = i / steps
      if (!fits(nu, nv) || Math.abs(nu) > spread) return
      const wide = (0.016 * (1 - t) + 0.005) * (depth ? 0.6 : 1)
      s.color(STEM, 0.75 + random() * 0.3)
      s.quad(at(u - wide, v, 0.012), at(u + wide, v, 0.012), at(nu + wide, nv, 0.012), at(nu - wide, nv, 0.012))
      const leaves = 3 + Math.floor(random() * 3)
      for (let k = 0; k < leaves; k++) {
        const size = 0.055 + random() * 0.075, a = random() * 6.28, lu = nu + (random() - 0.5) * 0.24, lv = nv + (random() - 0.5) * 0.22
        if (!fits(lu, lv)) continue
        const du = Math.cos(a) * 0.55, dv = -0.85, lift = 0.02 + random() * 0.03
        leafTone(s, random, turned)
        // Two facets folded along the midrib, tip lifted off the stone.
        const root = at(lu, lv, lift), tip = at(lu + du * size * 1.5, lv + dv * size * 1.5, lift + 0.035), mid = [lu + du * size * 0.6, lv + dv * size * 0.6] as const
        s.tri(root, at(mid[0] + dv * size * 0.62, mid[1] - du * size * 0.62, lift + 0.01), tip)
        s.tri(root, tip, at(mid[0] - dv * size * 0.62, mid[1] + du * size * 0.62, lift + 0.01), 0.84)
      }
      if (depth < 2 && random() < 0.24) shoot(nu, nv, heading + (random() < 0.5 ? -1 : 1) * (0.5 + random() * 0.7), length * (1 - t) * 0.6, depth + 1)
      u = nu; v = nv
    }
  }
  for (let i = 0; i < 4; i++) shoot((random() - 0.5) * spread * 0.5, 0, (random() - 0.5) * 1.2, tall * (0.55 + random() * 0.45), 0)
}

/** Dry grass seeded in a joint. */
export function tuft(s: Sculptor, x: number, y: number, z: number, size: number, random: () => number): void {
  s.matrix.identity()
  for (let i = 0, n = 6 + Math.floor(random() * 5); i < n; i++) {
    const a = random() * 6.28, lean = (0.25 + random() * 0.7) * size, h = size * (0.6 + random() * 0.6), c = Math.cos(a), d = Math.sin(a), w = 0.011 + random() * 0.007
    const bx = x + c * 0.03, bz = z + d * 0.03, mid: Vec3 = [bx + c * lean * 0.3, y + h * 0.62, bz + d * lean * 0.3]
    s.color(random() < 0.55 ? STRAW : BLADE, 0.65 + random() * 0.6)
    s.flex = 0
    s.tri([bx - d * w, y - 0.02, bz + c * w], [bx + d * w, y - 0.02, bz - c * w], mid)
    s.flex = 0.5
    s.tri([mid[0] - d * w * 0.8, mid[1], mid[2] + c * w * 0.8], [mid[0] + d * w * 0.8, mid[1], mid[2] - c * w * 0.8], [bx + c * lean, y + h * (0.95 - lean * 0.3), bz + d * lean], 1.15)
  }
  s.flex = 0
}

export function vineMaterial(shared: Shared): THREE.MeshLambertMaterial {
  const material = new THREE.MeshLambertMaterial({ vertexColors: true, side: THREE.DoubleSide })
  patch(material, 'vine', { uTime: shared.uTime, uNoise: shared.uNoise, uSun: shared.uSun }, [
    ['common', `${WIND_GLSL}\nattribute float flex;`],
    ['begin_vertex', /* glsl */ `
{
  vec3 wind = valeWind(position.xz);
  transformed.xz += (wind.xy * 0.14 + 0.04 * sin(uTime * 1.7 + position.x * 2.0 + position.y)) * flex * flex;
}`],
  ], [
    ['common', 'uniform vec3 uSun;'],
    ['lights_fragment_end', /* glsl */ `
{
  // Leaves are thin: light through them is warmer than light on them.
  vec3 sunView = normalize((viewMatrix * vec4(uSun, 0.0)).xyz);
  totalEmissiveRadiance += diffuseColor.rgb * vec3(1.1, 0.9, 0.4) * clamp(-dot(normal, sunView), 0.0, 1.0) * 0.36;
}`],
  ])
  return material
}
