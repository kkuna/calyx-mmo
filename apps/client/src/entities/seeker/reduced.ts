import * as THREE from 'three';

/**
 * Lighter versions of a skinned mesh for people seen from further off. Points of one material that share a small cell,
 * a bone and a facing are drawn as the one nearest their middle, so every version reads the same vertex buffers and
 * only adds indices.
 */
export interface Reduced {
  /** Shares the source's attributes. Dispose it together with the source, never on its own. */
  geometry: THREE.BufferGeometry;
  /** For each version, finest first, where its pieces begin and end in the index. */
  marks: readonly (readonly number[])[];
}

/**
 * @param cells edge of the merging cell for each lighter version, in metres.
 * @param cuts where the source's index divides into pieces that can be drawn apart.
 */
export function reduce(source: THREE.BufferGeometry, cells: readonly number[], cuts: readonly number[] = []): Reduced {
  const index = source.index!.array;
  const pieces = [0, ...cuts, index.length];
  const out: number[] = Array.from(index);
  const marks: number[][] = [pieces];
  for (const cell of cells) {
    const stand = merge(source, cell), at: number[] = [out.length];
    for (let k = 1; k < pieces.length; k++) {
      for (let i = pieces[k - 1]!; i < pieces[k]!; i += 3) {
        const a = stand[index[i]!]!, b = stand[index[i + 1]!]!, c = stand[index[i + 2]!]!;
        if (a !== b && b !== c && c !== a) out.push(a, b, c);
      }
      at.push(out.length);
    }
    marks.push(at);
  }
  const geometry = new THREE.BufferGeometry();
  for (const [name, attribute] of Object.entries(source.attributes)) geometry.setAttribute(name, attribute);
  geometry.setIndex(new THREE.BufferAttribute(Uint32Array.from(out), 1));
  return { geometry, marks };
}

/** The vertex that stands in for each vertex. */
function merge(source: THREE.BufferGeometry, cell: number): Uint32Array {
  const position = source.getAttribute('position'), bones = source.getAttribute('skinIndex'), weights = source.getAttribute('skinWeight');
  const normal = source.getAttribute('normal'), color = source.getAttribute('color'), surface = source.getAttribute('aSurf');
  const n = position.count, home = new Uint32Array(n), ids = new Map<number, number>();
  const sums: number[] = [];
  for (let i = 0; i < n; i++) {
    let bone = 0, most = -1;
    for (let k = 0; k < 4; k++) {
      const w = weights.getComponent(i, k);
      if (w > most) { most = w; bone = bones.getComponent(i, k); }
    }
    const x = position.getX(i), y = position.getY(i), z = position.getZ(i);
    // Six facings: a plate's edge never lends its light to the face beside it.
    const nx = normal.getX(i), ny = normal.getY(i), nz = normal.getZ(i), ax = Math.abs(nx), ay = Math.abs(ny), az = Math.abs(nz);
    const facing = ax > ay && ax > az ? (nx > 0 ? 0 : 1) : ay > az ? (ny > 0 ? 2 : 3) : nz > 0 ? 4 : 5;
    // Hue and kind tell materials apart; brightness varies within one.
    let material = 0;
    if (color && surface) {
      const r = color.getX(i) + 1e-4, hue = (c: number): number => Math.min(3, Math.floor((c / r) * 2.5));
      material = (hue(color.getY(i)) * 4 + hue(color.getZ(i))) * 8 + Math.round(surface.getW(i)) % 8;
    }
    const at = ((Math.floor(x / cell) + 512) * 1024 + Math.floor(y / cell) + 512) * 1024 + Math.floor(z / cell) + 512;
    const key = ((at * 64 + bone) * 8 + facing) * 128 + material;
    let id = ids.get(key);
    if (id === undefined) { id = ids.size; ids.set(key, id); sums.push(0, 0, 0, 0); }
    home[i] = id;
    const o = id * 4;
    sums[o] = sums[o]! + x; sums[o + 1] = sums[o + 1]! + y; sums[o + 2] = sums[o + 2]! + z; sums[o + 3] = sums[o + 3]! + 1;
  }
  const best = new Uint32Array(ids.size), gap = new Float32Array(ids.size).fill(Infinity);
  for (let i = 0; i < n; i++) {
    const id = home[i]!, o = id * 4, k = 1 / sums[o + 3]!;
    const d = (position.getX(i) - sums[o]! * k) ** 2 + (position.getY(i) - sums[o + 1]! * k) ** 2 + (position.getZ(i) - sums[o + 2]! * k) ** 2;
    if (d < gap[id]!) { gap[id] = d; best[id] = i; }
  }
  return home.map((id) => best[id]!);
}
