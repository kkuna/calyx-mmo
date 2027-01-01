import * as THREE from 'three';
import { clamp, smooth } from './geometry';

/**
 * One small tiling map that gives every vertex-coloured surface its material scale:
 * R leather pebble and creases, G plain weave, B broad mottling, A fine parallel strands.
 */
const SIZE = 256;
const TAU = Math.PI * 2;

function lattice(seed: number, nx: number, ny: number): (x: number, y: number) => number {
  const values = new Float32Array(nx * ny);
  for (let i = 0; i < values.length; i++) {
    seed = (seed * 16807) % 2147483647;
    values[i] = seed / 2147483647;
  }
  // x and y run 0..1 and wrap, so the map tiles.
  return (x, y) => {
    const px = x * nx, py = y * ny;
    const ix = Math.floor(px), iy = Math.floor(py);
    const fx = px - ix, fy = py - iy;
    const u = fx * fx * (3 - 2 * fx), v = fy * fy * (3 - 2 * fy);
    const right = ix + 1 === nx ? 0 : ix + 1, top = iy * nx, low = iy + 1 === ny ? 0 : top + nx;
    const a = values[top + ix]!, b = values[low + ix]!;
    const c = a + (values[top + right]! - a) * u;
    return c + (b + (values[low + right]! - b) * u - c) * v;
  };
}

function paintDetail(): Uint8Array<ArrayBuffer> {
  const data = new Uint8Array(SIZE * SIZE * 4);
  const octaves = [lattice(11, 4, 4), lattice(23, 9, 9), lattice(37, 21, 21), lattice(53, 47, 47)];
  const crease = [lattice(71, 7, 5), lattice(83, 15, 13)];
  const strands = [lattice(97, 128, 3), lattice(101, 54, 2), lattice(131, 20, 2)];
  // Jittered feature points for the pebbled grain.
  const CELLS = 22;
  const jitter = new Float32Array(CELLS * CELLS * 2);
  for (let i = 0, seed = 5; i < jitter.length; i++) {
    seed = (seed * 48271) % 2147483647;
    jitter[i] = seed / 2147483647;
  }
  const pebble = (x: number, y: number): number => {
    const px = x * CELLS, py = y * CELLS, ix = Math.floor(px), iy = Math.floor(py);
    let first = 9, second = 9;
    for (let j = -1; j <= 1; j++) {
      for (let i = -1; i <= 1; i++) {
        const c = (((iy + j) % CELLS) + CELLS) % CELLS * CELLS + ((((ix + i) % CELLS) + CELLS) % CELLS);
        const dx = ix + i + jitter[c * 2]! - px, dy = iy + j + jitter[c * 2 + 1]! - py, d = dx * dx + dy * dy;
        if (d < first) { second = first; first = d; } else if (d < second) second = d;
      }
    }
    return smooth(0, 0.38, Math.sqrt(second) - Math.sqrt(first));
  };
  for (let j = 0; j < SIZE; j++) {
    for (let i = 0; i < SIZE; i++) {
      const x = i / SIZE, y = j / SIZE, o = (j * SIZE + i) * 4;
      const broad = octaves[0]!(x, y) * 0.42 + octaves[1]!(x, y) * 0.28 + octaves[2]!(x, y) * 0.18 + octaves[3]!(x, y) * 0.12;
      // Long creases are where folded noise crosses its midline.
      const fold = Math.min(Math.abs(crease[0]!(x, y) - 0.5) * 7, Math.abs(crease[1]!(x, y) - 0.5) * 6 + 0.25);
      const leather = pebble(x, y) * 0.5 + 0.5 * smooth(0, 0.9, fold);
      const warp = Math.sin(x * TAU * 16), weft = Math.sin(y * TAU * 16);
      const over = (Math.floor(x * 32) + Math.floor(y * 32)) & 1;
      const weave = (over ? Math.abs(warp) : Math.abs(weft)) * 0.72 + octaves[3]!(x, y) * 0.28;
      const strand = strands[0]!(x, y) * 0.45 + strands[1]!(x, y) * 0.35 + strands[2]!(x, y) * 0.2;
      data[o] = clamp(leather, 0, 1) * 255;
      data[o + 1] = clamp(weave, 0, 1) * 255;
      data[o + 2] = smooth(0.24, 0.76, broad) * 255;
      data[o + 3] = smooth(0.2, 0.8, strand) * 255;
    }
  }
  return data;
}

export function createDetailTexture(): THREE.DataTexture {
  const texture = new THREE.DataTexture(paintDetail(), SIZE, SIZE, THREE.RGBAFormat, THREE.UnsignedByteType);
  texture.name = 'SeekerDetail';
  texture.wrapS = texture.wrapT = THREE.RepeatWrapping;
  texture.magFilter = THREE.LinearFilter;
  texture.minFilter = THREE.LinearMipmapLinearFilter;
  texture.generateMipmaps = true;
  texture.anisotropy = 4;
  texture.needsUpdate = true;
  return texture;
}
