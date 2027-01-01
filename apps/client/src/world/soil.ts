import * as THREE from 'three'
import { lerp, makeRandom, noise } from './kit'

/**
 * Close-range ground detail, painted once at load. Every stone and grass stem is stamped into a
 * tiling height map, so relief, colour and wear all line up.
 */
const SIZE = 512

/** R height, G tint, BA surface slope. */
function finish(height: Float32Array, tint: Float32Array, relief: number): THREE.DataTexture {
  const data = new Uint8Array(SIZE * SIZE * 4), m = SIZE - 1
  for (let y = 0; y < SIZE; y++) {
    const up = ((y - 1) & m) * SIZE, down = ((y + 1) & m) * SIZE, row = y * SIZE
    for (let x = 0; x < SIZE; x++) {
      const k = row + x
      data[k * 4] = Math.min(255, Math.max(0, height[k]! * 255))
      data[k * 4 + 1] = Math.min(255, Math.max(0, tint[k]! * 255))
      data[k * 4 + 2] = Math.min(255, Math.max(0, ((height[row + ((x + 1) & m)]! - height[row + ((x - 1) & m)]!) * relief + 0.5) * 255))
      data[k * 4 + 3] = Math.min(255, Math.max(0, ((height[down + x]! - height[up + x]!) * relief + 0.5) * 255))
    }
  }
  const texture = new THREE.DataTexture(data, SIZE, SIZE, THREE.RGBAFormat)
  texture.wrapS = texture.wrapT = THREE.RepeatWrapping
  texture.magFilter = THREE.LinearFilter
  texture.minFilter = THREE.LinearMipmapLinearFilter
  texture.generateMipmaps = true
  texture.anisotropy = 8
  texture.needsUpdate = true
  return texture
}

/** Packed dirt, scuffs and embedded stones. Tint is 0 for soil and 0.3..1 for the shade of a stone. */
export function makeGrit(): THREE.DataTexture {
  const height = new Float32Array(SIZE * SIZE), tint = new Float32Array(SIZE * SIZE), random = makeRandom(7121), m = SIZE - 1
  for (let y = 0; y < SIZE; y++) {
    for (let x = 0; x < SIZE; x++) {
      const u = x / SIZE, v = y / SIZE
      height[y * SIZE + x] = 0.1 + 0.18 * noise(u * 7, v * 7, 7) + 0.13 * noise(u * 31, v * 31, 31) + 0.12 * noise(u * 127, v * 127, 127) + 0.07 * random()
    }
  }
  // Heel marks and drag: long shallow dents with a pushed-up lip.
  for (let i = 0; i < 46; i++) {
    const cx = random() * SIZE, cy = random() * SIZE, long = 16 + random() * 34, wide = 7 + random() * 9, a = random() * Math.PI, c = Math.cos(a), s = Math.sin(a), deep = 0.05 + random() * 0.07
    for (let dy = -long; dy <= long; dy++) for (let dx = -long; dx <= long; dx++) {
      const d = ((dx * c + dy * s) / long) ** 2 + ((-dx * s + dy * c) / wide) ** 2
      if (d < 1) height[((cy + dy) & m) * SIZE + ((cx + dx) & m)]! += deep * (d > 0.62 ? (1 - d) * 1.4 : -(0.62 - d) * 1.3)
    }
  }
  // Stones are convex chips: the overlap of six or so half-planes, softened at the shoulder.
  const plane = new Float32Array(21)
  for (let i = 0; i < 2100; i++) {
    const radius = i < 7 ? 13 + random() * 7 : i < 90 ? 5 + random() * 6 : 1.5 + random() ** 2 * 4
    const cx = Math.floor(random() * SIZE), cy = Math.floor(random() * SIZE), shade = 0.3 + random() * 0.7, sides = 5 + Math.floor(random() * 3)
    const tall = Math.min(0.5, 0.15 + radius * 0.02), reach = Math.ceil(radius * 1.15), turn = random() * 6.28
    for (let n = 0; n < sides; n++) {
      const a = turn + ((n + (random() - 0.5) * 0.7) / sides) * 6.283, off = radius * (0.56 + random() * 0.4)
      plane[n * 3] = Math.cos(a) / off; plane[n * 3 + 1] = Math.sin(a) / off
    }
    const base = height[cy * SIZE + cx]! * 0.5 + 0.06, tiltX = (random() - 0.5) * 0.5 / radius, tiltY = (random() - 0.5) * 0.5 / radius
    for (let dy = -reach; dy <= reach; dy++) for (let dx = -reach; dx <= reach; dx++) {
      if (dx * dx + dy * dy > reach * reach) continue
      let d = 0
      for (let n = 0; n < sides; n++) d = Math.max(d, dx * plane[n * 3]! + dy * plane[n * 3 + 1]!)
      const k = ((cy + dy) & m) * SIZE + ((cx + dx) & m)
      if (d < 1) {
        const h = base + tall * (1 - d * d * d) * (1 + tiltX * dx + tiltY * dy) + (radius > 4 ? 0.05 * noise((cx + dx) * 0.35, (cy + dy) * 0.35) : 0)
        if (h > height[k]!) { height[k] = h; tint[k] = shade }
      } else if (radius > 5 && d < 1.3 && tint[k] === 0) height[k]! -= 0.2 * (1.3 - d)
    }
  }
  return finish(height, tint, 1.25)
}

/** Matted grass, moss and dead stems. Tint runs from moss at 0 to bleached straw at 1. */
export function makeTurf(): THREE.DataTexture {
  const height = new Float32Array(SIZE * SIZE), tint = new Float32Array(SIZE * SIZE), random = makeRandom(4409), m = SIZE - 1
  for (let y = 0; y < SIZE; y++) {
    for (let x = 0; x < SIZE; x++) {
      const u = x / SIZE, v = y / SIZE, k = y * SIZE + x
      height[k] = 0.06 + 0.2 * noise(u * 11, v * 11, 11) + 0.13 * noise(u * 61, v * 61, 61)
      tint[k] = 0.12 + 0.3 * noise(u * 9 + 3, v * 9, 9)
    }
  }
  for (let i = 0; i < 8200; i++) {
    let x = random() * SIZE, y = random() * SIZE
    const clump = noise((x / SIZE) * 8, (y / SIZE) * 8, 8), length = 9 + random() * 24, straw = random() < 0.24 + clump * 0.2
    let a = noise((x / SIZE) * 5, (y / SIZE) * 5 + 2, 5) * 9 + (random() - 0.5) * 2.6
    const curl = (random() - 0.5) * 0.09, top = 0.34 + random() * 0.55, hue = straw ? 0.66 + random() * 0.34 : 0.1 + clump * 0.4 + random() * 0.15
    for (let t = 0; t < length; t++) {
      const along = t / length, h = top * (0.45 + 0.55 * along)
      x += Math.cos(a); y += Math.sin(a); a += curl
      for (let w = 0; w < (along < 0.7 ? 2 : 1); w++) {
        const k = ((y - w * Math.cos(a)) & m) * SIZE + ((x + w * Math.sin(a)) & m), v = h * lerp(1, 0.78, w)
        if (v > height[k]!) { height[k] = v; tint[k] = hue }
      }
    }
  }
  return finish(height, tint, 0.85)
}
