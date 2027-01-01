import * as THREE from 'three'
import { groundHeight } from '@calyx/shared'
import { erode, sample, sampleSmooth, sunlight } from './erosion'
import { fbm, lerp, makeRandom, noise, patch, smooth, WORLD_VARYINGS, WORLD_VERTEX } from './kit'
import type { Edit, Scope, Shared } from './kit'

/**
 * The range that encloses the vale. One eroded heightfield supplies the silhouette, and a baked map
 * of its slopes, ridge shadows and hollows supplies the detail a coarse mesh cannot carry.
 */

const TAU = Math.PI * 2
/** Half extent of the relief map. Stays inside the camera's far plane from anywhere in the vale. */
const HALF = 506
const INNER = 146
const MAP = 512
const BASE = -12
/** Heading 0 is straight ahead of spawn; positive turns right. */
interface Summit { x: number; z: number; rise: number; width: number }

function summit(heading: number, distance: number, rise: number, width: number): Summit {
  return { x: Math.sin(heading) * distance, z: -Math.cos(heading) * distance, rise, width }
}

/**
 * Composed skyline. The high massif stands left of centre and a broken wall answers it on the
 * right. Between them the valley runs out to low blue ridges, so the Relay's ring holds open sky.
 */
const SUMMITS: readonly Summit[] = [
  summit(-0.43, 372, 1.85, 90), summit(-0.2, 408, 1.05, 58), summit(-0.72, 352, 1.3, 80), summit(-0.98, 330, 0.8, 78),
  summit(-0.58, 262, 0.42, 48), summit(-0.24, 276, 0.24, 42), summit(-0.92, 232, 0.46, 46),
  summit(0.64, 386, 1.06, 74), summit(0.8, 342, 1.12, 72), summit(1.02, 300, 0.86, 66), summit(0.6, 268, 0.34, 40), summit(0.86, 238, 0.46, 42),
  summit(-0.02, 462, 0.3, 54), summit(0.17, 474, 0.13, 60), summit(0.36, 466, 0.17, 54),
  summit(1.35, 330, 1.02, 84), summit(1.72, 372, 0.9, 88), summit(2.05, 318, 0.72, 74), summit(2.4, 360, 1.1, 92), summit(2.82, 330, 0.84, 80),
  summit(3.2, 380, 1.08, 92), summit(3.62, 322, 0.74, 78), summit(4.02, 362, 1.12, 90), summit(4.45, 318, 0.82, 78), summit(4.86, 356, 1.04, 84),
  summit(1.5, 236, 0.4, 46), summit(2.2, 240, 0.34, 50), summit(3.0, 236, 0.4, 48), summit(3.9, 238, 0.36, 50), summit(4.7, 234, 0.44, 46),
]
const LIFT = 10.5

function uplift(x: number, z: number): number {
  const r = Math.hypot(x, z)
  if (r < 150 || r > 503) return 0
  const wx = x + (fbm(x * 0.011, z * 0.011 + 40, 3) - 0.5) * 74, wz = z + (fbm(x * 0.011 + 80, z * 0.011, 3) - 0.5) * 74
  // Away from the opening view the peaks share one high shoulder, so they read as a single range.
  let sum = 0.05 + 0.62 * smooth(0.1, -0.45, -z / r) * smooth(210, 310, r)
  for (const s of SUMMITS) {
    const d = ((wx - s.x) ** 2 + (wz - s.z) ** 2) / (s.width * s.width)
    if (d < 7) sum += s.rise * Math.exp(-d)
  }
  // Hard ribs and soft seams, so no summit erodes into a plain cone.
  const rib = 1 - Math.abs(noise(wx * 0.021 + 12, wz * 0.021) * 2 - 1), knot = 1 - Math.abs(noise(wx * 0.047, wz * 0.047 + 33) * 2 - 1)
  return sum * LIFT * (0.38 + 0.8 * rib * rib + 0.5 * knot * knot) * smooth(146, 186, r)
}

export interface Massif {
  /** Surface elevation; only meaningful outside the vale. */
  height(x: number, z: number): number
  readonly map: THREE.DataTexture
}

/** Hard beds stand proud and soft ones weather back, so cliffs step instead of sloping evenly. */
function bedded(y: number, x: number, z: number, strength: number): number {
  // Uneven bed thickness: some ledges vanish, others stack into a cliff.
  const thick = 17, level = y + x * 0.07 - z * 0.045, tilted = (level + 9 * noise(level * 0.06, 4)) / thick, bed = Math.floor(tilted), t = tilted - bed
  return y + (smooth(0.34, 0.8, t) - t) * thick * strength * noise(bed * 3.1, 8)
}

export function shapeMassif(toSun: THREE.Vector3): Massif {
  const relief = erode({
    half: HALF, coarse: 128, fine: 256, uplift, base: BASE,
    repose: (x, z) => lerp(0.5, 3.2, smooth(0.42, 0.68, fbm(x * 0.022 + 31, z * 0.022, 3) + 0.08 * Math.exp(-((x + 160) ** 2 + (z + 330) ** 2) / 14000)) * smooth(165, 290, Math.hypot(x, z) + 90 * noise(x * 0.02, z * 0.02 + 17))),
  })
  const field = new Float32Array(MAP * MAP).fill(BASE), cell = (HALF * 2) / MAP, ratio = relief.size / MAP
  for (let j = 0; j < MAP; j++) {
    for (let i = 0; i < MAP; i++) {
      const x = (i + 0.5) * cell - HALF, z = (j + 0.5) * cell - HALF, r = Math.hypot(x, z)
      if (r < INNER - 8 || r > HALF) continue
      // A slight warp hides the grid the rivers were routed on.
      const wx = (noise(x * 0.052, z * 0.052) - 0.5) * 3, wz = (noise(x * 0.052 + 60, z * 0.052) - 0.5) * 3
      let y = sampleSmooth(relief.height, relief.size, (i + 0.5) * ratio - 0.5 + wx, (j + 0.5) * ratio - 0.5 + wz)
      const up = smooth(BASE + 6, 60, y)
      if (up > 0) {
        y = bedded(y, x, z, up * 1.3 * smooth(0.36, 0.62, noise(x * 0.014 + 7, z * 0.014 + 90)))
        // Joints and gullies too small for the river network.
        y += up * (10 * (0.5 - Math.abs(noise(x * 0.071, z * 0.071 + 5) * 2 - 1)) + 4.6 * (0.5 - Math.abs(noise(x * 0.163 + 3, z * 0.163) * 2 - 1)))
      }
      field[j * MAP + i] = y
    }
  }

  const lit = sunlight(field, MAP, cell, toSun)
  const data = new Uint8Array(MAP * MAP * 4)
  for (let j = 0; j < MAP; j++) {
    for (let i = 0; i < MAP; i++) {
      if (field[j * MAP + i] === BASE) continue
      const k = j * MAP + i, x0 = Math.max(0, i - 1), x1 = Math.min(MAP - 1, i + 1), z0 = Math.max(0, j - 1), z1 = Math.min(MAP - 1, j + 1)
      const nx = field[j * MAP + x0]! - field[j * MAP + x1]!, nz = field[z0 * MAP + i]! - field[z1 * MAP + i]!, l = Math.hypot(nx, 2 * cell, nz)
      // Openness at two scales: crests catch the sky, ravines hold shade.
      const near = (field[j * MAP + Math.max(0, i - 3)]! + field[j * MAP + Math.min(MAP - 1, i + 3)]! + field[Math.max(0, j - 3) * MAP + i]! + field[Math.min(MAP - 1, j + 3) * MAP + i]!) / 4
      const wide = (field[j * MAP + Math.max(0, i - 11)]! + field[j * MAP + Math.min(MAP - 1, i + 11)]! + field[Math.max(0, j - 11) * MAP + i]! + field[Math.min(MAP - 1, j + 11) * MAP + i]!) / 4
      const open = 0.6 + (field[k]! - near) * 0.085 + (field[k]! - wide) * 0.024
      data[k * 4] = (nx / l * 0.5 + 0.5) * 255
      data[k * 4 + 1] = (nz / l * 0.5 + 0.5) * 255
      data[k * 4 + 2] = lit[k]! * 255
      data[k * 4 + 3] = THREE.MathUtils.clamp(open, 0.06, 1) * 255
    }
  }
  const map = new THREE.DataTexture(data, MAP, MAP, THREE.RGBAFormat)
  map.magFilter = THREE.LinearFilter
  map.minFilter = THREE.LinearMipmapLinearFilter
  map.generateMipmaps = true
  map.anisotropy = 4
  map.needsUpdate = true
  return { map, height: (x, z) => sample(field, MAP, (x + HALF) / cell - 0.5, (z + HALF) / cell - 0.5) }
}

/** Mist pools in the valleys while the crests stand clear of it. */
const HIGH_AIR: readonly Edit[] = [
  ['fog_fragment', 'vec3 mClear = gl_FragColor.rgb;', 'before'],
  ['fog_fragment', 'gl_FragColor.rgb = max(vec3(0.0), mix(mClear, gl_FragColor.rgb, mix(1.06, 0.44, smoothstep(0.0, 125.0, vWorldPos.y))));'],
]

function rockMaterial(shared: Shared, map: THREE.Texture): THREE.MeshStandardMaterial {
  const material = new THREE.MeshStandardMaterial({ roughness: 0.94, metalness: 0 })
  patch(material, 'massif', { uNoise: shared.uNoise, uRelief: { value: map } }, [
    ['common', WORLD_VARYINGS],
    ['project_vertex', WORLD_VERTEX],
  ], [
    ['common', /* glsl */ `${WORLD_VARYINGS}
uniform sampler2D uNoise;
uniform sampler2D uRelief;
/* Triplanar fractal and crackle in xy; the same three reads also give the surface push. */
vec2 stone(vec3 p, vec3 w, out vec3 push) {
  vec4 x = texture2D(uNoise, p.zy), y = texture2D(uNoise, p.xz), z = texture2D(uNoise, p.xy);
  push = vec3(0.0, x.a - 0.5, x.b - 0.5) * w.x + vec3(y.b - 0.5, 0.0, y.a - 0.5) * w.y + vec3(z.b - 0.5, z.a - 0.5, 0.0) * w.z;
  return x.rg * w.x + y.rg * w.y + z.rg * w.z;
}
vec3 mNormal;
float mSun;
float mOpen;
float mSnow;`],
    ['color_fragment', /* glsl */ `
{
  vec3 p = vWorldPos;
  vec4 relief = texture2D(uRelief, p.xz / ${(HALF * 2).toFixed(1)} + 0.5);
  vec3 n = vec3(relief.r * 2.0 - 1.0, 0.0, relief.g * 2.0 - 1.0);
  n.y = sqrt(max(0.02, 1.0 - dot(n.xz, n.xz)));
  mSun = relief.b;
  mOpen = relief.a;
  float away = length(cameraPosition - p);
  float close = 1.0 - smoothstep(190.0, 430.0, away);

  vec3 w = pow(abs(n), vec3(4.0)); w /= w.x + w.y + w.z;
  vec3 broadPush, finePush, jointPush;
  vec2 broad = stone(p * 0.0125, w, broadPush);
  vec2 fine = stone(p * 0.061 + 0.37, w, finePush);
  float steep = 1.0 - n.y;

  // Tilted sediment: broad colour beds, thin dark partings, and rain streaks running down them.
  float level = p.y + p.x * 0.07 - p.z * 0.045 + (broad.x - 0.5) * 7.0;
  float beds = texture2D(uNoise, vec2((p.x + p.z) * 0.0016, level * 0.021)).r;
  float thin = texture2D(uNoise, vec2((p.x - p.z) * 0.005, level * 0.093)).r;
  float along = dot(p.xz, vec2(-n.z, n.x)) / max(0.15, length(n.xz));
  float streak = texture2D(uNoise, vec2(along * 0.034, p.y * 0.0052)).g;
  vec3 rock = mix(vec3(0.062, 0.058, 0.058), vec3(0.3, 0.252, 0.2), clamp(beds * 0.85 + fine.x * 0.5 - 0.2, 0.0, 1.0));
  rock = mix(rock, vec3(0.25, 0.152, 0.09), smoothstep(0.52, 0.74, beds * 0.5 + broad.x * 0.5) * 0.6);
  float bedding = smoothstep(0.3, 0.7, broad.y);
  rock *= mix(1.0, 0.66 + 0.6 * smoothstep(0.26, 0.66, thin), bedding);
  rock *= 1.0 - 0.36 * smoothstep(0.55, 0.86, streak) * smoothstep(0.2, 0.5, steep);
  rock *= 1.0 - 0.4 * smoothstep(0.74, 0.95, fine.y) * mix(0.5, 1.0, close);

  // Scree fans, then turf and scrub where soil can hold.
  vec3 scree = mix(vec3(0.13, 0.118, 0.1), vec3(0.27, 0.238, 0.19), fine.x);
  vec3 col = mix(scree, rock, smoothstep(0.2, 0.36, steep + (fine.x - 0.5) * 0.16));
  vec3 turf = mix(vec3(0.04, 0.056, 0.018), vec3(0.15, 0.142, 0.05), clamp(broad.x * 0.8 + fine.x * 0.4 - 0.1, 0.0, 1.0));
  float high = p.y + (broad.x - 0.5) * 46.0;
  float soil = (1.0 - smoothstep(0.24, 0.46, steep + (fine.x - 0.5) * 0.34)) * (1.0 - smoothstep(84.0, 128.0, high));
  col = mix(col, turf, soil);
  // Conifer stands, mottled into crowns and the dark between them. Real trees take over nearby.
  float crown = texture2D(uNoise, p.xz * 0.083).g;
  float stand = smoothstep(0.36, 0.52, broad.y * 0.55 + broad.x * 0.5 + (fine.x - 0.5) * 0.2);
  float wood = stand * (1.0 - smoothstep(0.34, 0.54, steep)) * (1.0 - smoothstep(58.0, 96.0, high));
  col = mix(col, mix(vec3(0.012, 0.026, 0.014), vec3(0.06, 0.092, 0.034), crown), wood * 0.92);

  // Old snow: only the highest ground, lying on ledges and in shaded gullies.
  float cold = p.y + (broad.x - 0.5) * 34.0 + (fine.x - 0.5) * 20.0 - mSun * 7.0;
  mSnow = smoothstep(112.0, 134.0, cold) * (1.0 - smoothstep(0.26, 0.46, steep + (thin - 0.5) * 0.24));
  col = mix(col, vec3(0.74, 0.79, 0.85), mSnow);
  diffuseColor.rgb = col * mix(0.5, 1.14, mOpen);

  // Vertical joints split the faces into buttresses.
  vec3 tall = p * vec3(0.033, 0.0075, 0.033) + 0.61;
  float joint = stone(tall, w, jointPush).y;
  float cliff = smoothstep(0.22, 0.5, steep) * (1.0 - mSnow);
  diffuseColor.rgb *= 1.0 - 0.5 * smoothstep(0.66, 0.92, joint) * cliff;
  vec3 push = jointPush * vec3(1.5, 0.4, 1.5) * cliff + broadPush * 0.4 + finePush * mix(0.25, 0.8, close);
  push.y += (thin - 0.5) * 0.55 * bedding * smoothstep(0.2, 0.5, steep);
  mNormal = normalize(n - push * mix(1.0, 0.35, max(mSnow, wood * 0.4)));
}`],
    ['normal_fragment_maps', 'normal = normalize((viewMatrix * vec4(mNormal, 0.0)).xyz);'],
    // Ridge shadows are baked, so the range never touches the shadow maps.
    ['lights_fragment_end', /* glsl */ `
reflectedLight.directDiffuse *= mSun;
reflectedLight.directSpecular *= mSun * 0.4;
reflectedLight.indirectDiffuse *= mix(0.3, 1.2, mOpen);`],
    ...HIGH_AIR,
  ])
  return material
}

const SECTORS = 12

function buildRange(scope: Scope, material: THREE.Material, massif: Massif): void {
  const segments = 84, rings = 104, outer = HALF - 4
  // The material reads its normals from the relief map; this one only satisfies the vertex stage.
  const upright = new THREE.BufferAttribute(new Float32Array((segments + 1) * (rings + 1) * 3).map((_, i) => (i % 3 === 1 ? 1 : 0)), 3)
  for (let s = 0; s < SECTORS; s++) {
    const positions = new Float32Array((segments + 1) * (rings + 1) * 3)
    const index = new Uint16Array(segments * rings * 6)
    let v = 0, t = 0
    for (let r = 0; r <= rings; r++) {
      const radius = INNER + (outer - INNER) * Math.pow(r / rings, 1.25)
      for (let i = 0; i <= segments; i++, v += 3) {
        const a = ((s + i / segments) / SECTORS) * TAU, x = Math.sin(a) * radius, z = -Math.cos(a) * radius
        positions[v] = x; positions[v + 1] = massif.height(x, z); positions[v + 2] = z
      }
    }
    for (let r = 0; r < rings; r++) {
      for (let i = 0; i < segments; i++) {
        const a = r * (segments + 1) + i, b = a + 1, c = a + segments + 1, d = c + 1
        index[t++] = a; index[t++] = b; index[t++] = c; index[t++] = b; index[t++] = d; index[t++] = c
      }
    }
    const geometry = new THREE.BufferGeometry()
    geometry.setAttribute('position', new THREE.BufferAttribute(positions, 3))
    geometry.setAttribute('normal', upright)
    geometry.setIndex(new THREE.BufferAttribute(index, 1))
    scope.mesh(geometry, material, 'massif', false, false)
  }
}

/** A far conifer in 21 triangles: three ragged skirts, dark inside and paler at the tips. */
function farConifer(): THREE.BufferGeometry {
  const positions: number[] = [], normals: number[] = [], colors: number[] = [], sides = 7
  for (let t = 0; t < 3; t++) {
    const y = [1.1, 4, 7.2][t]!, radius = [2.5, 1.85, 1.15][t]!, top = [6.2, 9, 12][t]!, tone = 0.72 + t * 0.2
    for (let s = 0; s < sides; s++) {
      const a = ((s + t * 0.37) / sides) * TAU, b = ((s + 1 + t * 0.37) / sides) * TAU, m = (a + b) / 2
      const ra = radius * (0.72 + 0.5 * noise(s * 1.9, t * 3.3)), rb = radius * (0.72 + 0.5 * noise(((s + 1) % sides) * 1.9, t * 3.3))
      const sag = (s % 2) * 0.7, next = (((s + 1) % sides) % 2) * 0.7
      positions.push(0, top, 0, Math.cos(b) * rb, y - next, Math.sin(b) * rb, Math.cos(a) * ra, y - sag, Math.sin(a) * ra)
      for (const q of [m, b, a]) normals.push(Math.cos(q) * 0.82, 0.57, Math.sin(q) * 0.82)
      for (const k of [0.72, 1.25, 1.1]) colors.push(k * tone, k * tone, k * tone)
    }
  }
  const geometry = new THREE.BufferGeometry()
  geometry.setAttribute('position', new THREE.Float32BufferAttribute(positions, 3))
  geometry.setAttribute('normal', new THREE.Float32BufferAttribute(normals, 3))
  geometry.setAttribute('color', new THREE.Float32BufferAttribute(colors, 3))
  return geometry
}

/** Conifers climbing the lower slopes. They set the scale of the walls above them. */
function buildTreeline(scope: Scope, massif: Massif): void {
  const random = makeRandom(5150), groves: number[][] = Array.from({ length: SECTORS }, () => [])
  for (let tries = 0; tries < 42000; tries++) {
    const a = random() * TAU, r = 158 + Math.pow(random(), 1.25) * 250, x = Math.sin(a) * r, z = -Math.cos(a) * r
    const y = massif.height(x, z), e = 3.5
    if (y < -4 || (r < 214 && y < groundHeight(x, z) + 0.5)) continue
    const slope = Math.hypot(massif.height(x + e, z) - massif.height(x - e, z), massif.height(x, z + e) - massif.height(x, z - e)) / (2 * e)
    // Stands thin out with height and cling to ledges between the cliffs.
    const stand = noise(x * 0.024 + 11, z * 0.024) * 0.62 + noise(x * 0.075, z * 0.075 + 40) * 0.38
    const limit = 92 + (noise(x * 0.02, z * 0.02 + 70) - 0.5) * 44
    if (slope > 1.2 + random() * 0.5 || stand < lerp(0.3, 0.66, smooth(limit * 0.35, limit, y)) + random() * 0.09 || y > limit) continue
    // Nothing roots on a bare spire.
    if (y > 6 + (massif.height(x + 13, z) + massif.height(x - 13, z) + massif.height(x, z + 13) + massif.height(x, z - 13)) / 4) continue
    groves[Math.min(SECTORS - 1, Math.floor((a / TAU) * SECTORS))]!.push(x, y, z, (0.7 + random() * 0.7) * lerp(1.12, 0.62, smooth(20, limit, y)), random())
  }
  const geometry = farConifer(), material = new THREE.MeshLambertMaterial({ vertexColors: true })
  patch(material, 'treeline', {}, [['common', WORLD_VARYINGS], ['project_vertex', WORLD_VERTEX]], [['common', WORLD_VARYINGS], ...HIGH_AIR])
  const matrix = new THREE.Matrix4(), turn = new THREE.Quaternion(), up = new THREE.Vector3(0, 1, 0), at = new THREE.Vector3(), size = new THREE.Vector3(), tint = new THREE.Color()
  for (const grove of groves) {
    const count = grove.length / 5
    if (!count) continue
    const trees = scope.instanced(geometry, material, count, 'treeline', false, false)
    for (let i = 0; i < count; i++) {
      const k = i * 5, s = grove[k + 3]!, v = grove[k + 4]!
      trees.setMatrixAt(i, matrix.compose(at.set(grove[k]!, grove[k + 1]! - 0.9, grove[k + 2]!), turn.setFromAxisAngle(up, v * 40), size.set(s * (0.8 + v * 0.3), s * (0.85 + ((v * 7) % 1) * 0.4), s * (0.8 + v * 0.3))))
      // Mostly deep olive spruce, with rust and straw where the broadleaves have turned.
      const turned = (v * 53) % 1
      if (turned < 0.07) tint.setRGB(0.2, 0.115, 0.034)
      else if (turned < 0.13) tint.setRGB(0.165, 0.15, 0.045)
      else tint.setRGB(0.036 + v * 0.026, 0.064 + v * 0.026, 0.028 + v * 0.008)
      trees.setColorAt(i, tint)
    }
    trees.computeBoundingSphere()
  }
}

export function buildMassif(scope: Scope, shared: Shared): void {
  const massif = shapeMassif(shared.uSun.value)
  scope.own(massif.map)
  buildRange(scope, rockMaterial(shared, massif.map), massif)
  buildTreeline(scope, massif)
}
