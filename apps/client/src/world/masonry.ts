import * as THREE from 'three'
import { toCreasedNormals } from 'three/examples/jsm/utils/BufferGeometryUtils.js'
import type { ArenaArch, ArenaLayout, ArenaStone } from '@calyx/shared'
import { groundHeight } from '@calyx/shared'
import { agedMaterial, buildAged, hew, HIDE, salvageMaterial } from './aging'
import { buildHusk } from './husk'
import { climbIvy, hangVine, tuft, vineMaterial } from './ivy'
import { lerp, makeRandom, noise, Sculptor } from './kit'
import type { Scope, Shared, Vec3 } from './kit'
import { cord, HEMP, HEMP_INDIGO, HEMP_MADDER, IRON, lash, timber, torn } from './salvage'

export { hangVine, vineMaterial } from './ivy'
export { buildPennants } from './pennants'

/** Weathered ashlar: buff and umber beds from one quarry, with the odd darker replacement. */
const ASHLAR = [0xc2ad86, 0xb39d76, 0xa5926f, 0xcbb892, 0x998a6f, 0xae9a7a].map((c) => new THREE.Color(c))
const MORTAR = new THREE.Color(0x5e5040), TILE = [0x9c6a4b, 0x8c5c43, 0xa67a53].map((c) => new THREE.Color(c))

function ashlar(s: Sculptor, random: () => number, gain = 1): void {
  s.color(ASHLAR[Math.floor(random() ** 1.25 * ASHLAR.length)]!, gain * (0.84 + random() * 0.32))
}

/** Cuts `length` into uneven pieces between `least` and `most`, never leaving a sliver. */
function pieces(length: number, least: number, most: number, random: () => number): [number, number][] {
  const sizes: number[] = []
  for (let used = 0; used < length - 1e-3;) { const n = lerp(least, most, random()); sizes.push(n); used += n }
  const total = sizes.reduce((a, b) => a + b, 0), out: [number, number][] = []
  let at = -length / 2
  for (const n of sizes) { const wide = (n / total) * length; out.push([at + wide / 2, wide / 2]); at += wide }
  return out
}

/** Rope or strap wound around a rectangular shaft, in the current frame. */
function bind(s: Sculptor, hx: number, hz: number, y: number, turns: number, gauge: number, random: () => number): void {
  const points: Vec3[] = [], x = hx + gauge, z = hz + gauge
  for (let i = 0; i <= turns; i++) {
    const sag = (random() - 0.5) * 0.09
    for (const [px, pz, k] of [[-x, z, 0], [0, z - 0.03, 0.12], [x, z, 0.25], [x, -z, 0.5], [-x, -z, 0.75]] as const) {
      if (i === turns && k > 0.2) break
      points.push([px, y + (i + k) * gauge * 2.05 + (px / x) * sag + (random() - 0.5) * gauge * 0.7, pz])
    }
  }
  s.flex = random()
  cord(s, points, gauge, 4)
}

/**
 * Coursed rubble-ashlar around a dark mortar core. Courses and stones vary in size, faces sit at
 * uneven depths and a few have sunk; nothing ever strays past the collider.
 */
function layCourses(s: Sculptor, stone: ArenaStone, random: () => number): void {
  const tall = stone.hy * 2, slim = Math.min(stone.hx, stone.hz) < 0.3
  const long = stone.hx >= stone.hz, run = long ? stone.hx : stone.hz, deep = long ? stone.hz : stone.hx
  s.at(stone.x, stone.y - stone.hy, stone.z, stone.yaw)
  s.color(MORTAR, 1)
  const inset = Math.min(0.15, deep * 0.24)
  s.box(stone.hx - inset, stone.hy - 0.03, stone.hz - inset, 0.01, 0, stone.hy - 0.03, 0)

  const courses: { h: number; tile: boolean }[] = []
  const banded = tall > 2.4 && !slim, body = tall - (banded ? 0.2 : 0)
  const beds = tall < 0.8 ? [[0, tall / 2]] as [number, number][] : pieces(body, 0.3, 0.62, random)
  beds.forEach(([, half], i) => {
    courses.push({ h: half * 2, tile: false })
    if (banded && i === Math.floor(beds.length * 0.58)) courses.push({ h: 0.1, tile: true }, { h: 0.1, tile: true })
  })
  let y = 0
  courses.forEach(({ h, tile }, k) => {
    const top = k === courses.length - 1, mid = y + h / 2
    y += h
    for (const [u, half] of pieces(run * 2, tile ? 0.34 : 0.5, tile ? 0.6 : 1.25, random)) {
      const split = !tile && deep > 0.5 && random() < 0.72 ? lerp(-0.3, 0.3, random()) * deep : undefined
      const leaves: readonly [number, number][] = split === undefined ? [[-deep, deep]] : [[-deep, split], [split, deep]]
      for (const [d0, d1] of leaves) {
        const sunk = !top && !slim && random() < 0.07 ? 0.075 : 0, wear = tile ? 0.01 : slim ? 0.028 : 0.05
        let u0 = u - half + 0.007, u1 = u + half - 0.007, v0 = d0 + 0.006, v1 = d1 - 0.006, hide = k ? HIDE.ny : 0
        const give = (): number => (slim ? 0.012 : tile ? 0.02 : 0.045) * random() + sunk
        const first = u - half < -run + 0.01, last = u + half > run - 0.01
        if (first) u0 += give(); else hide |= long ? HIDE.nx : HIDE.nz
        if (last) u1 -= give(); else hide |= long ? HIDE.px : HIDE.pz
        if (d0 === -deep) v0 += give(); else hide |= long ? HIDE.nz : HIDE.nx
        if (d1 === deep) v1 -= give(); else hide |= long ? HIDE.pz : HIDE.px
        if (tile) s.color(TILE[Math.floor(random() * 3)]!, 0.8 + random() * 0.35)
        else ashlar(s, random, sunk ? 0.7 : 1)
        const a = (u0 + u1) / 2, b = (v0 + v1) / 2, hu = (u1 - u0) / 2, hv = (v1 - v0) / 2
        hew(s, long ? hu : hv, h / 2 - 0.006, long ? hv : hu, wear, random, {
          chips: !tile && random() < (slim ? 0.2 : 0.42) ? 1 : 0, hide, at: long ? [a, mid, b] : [b, mid, a],
        })
      }
    }
  })
}

/** Voussoirs under a tile course, coursed spandrels cut to the curve, a dentilled cornice and deck. */
function layArch(s: Sculptor, arch: ArenaArch, random: () => number): void {
  const { x, z, yaw, radius, springY, deckY, halfWidth, from, to } = arch
  const wedge = 0.5, count = 15, outer = radius + wedge, rise = deckY - springY
  const frame = (): void => { s.at(x, springY, z, yaw) }
  const left = Math.PI - Math.acos(1 - 2 * from), right = Math.PI - Math.acos(1 - 2 * to), turn = new THREE.Matrix4()
  for (let i = 0; i < count; i++) {
    const m = Math.PI * ((i + 0.5) / count)
    if (m > left + 0.04 || m < right - 0.04) continue
    const key = i === (count - 1) / 2, slip = random() < 0.16 ? 0.05 : 0, swell = key ? 0.06 : random() * 0.03
    frame()
    s.matrix.multiply(turn.makeRotationZ(m - Math.PI / 2))
    ashlar(s, random, key ? 1.1 : 1)
    const mid = radius + wedge / 2, half = (Math.PI / count) * mid / 2 - 0.007
    hew(s, half, wedge / 2 + swell, halfWidth + swell - 0.01, 0.045, random, {
      chips: random() < 0.5 ? 1 : 0, at: [0, mid - slip, 0], warp: ([px, py, pz]) => [px * (1 + py / mid), py, pz],
    })
  }
  frame()
  s.color(MORTAR)
  const a0 = Math.max(0.01, right + 0.03), a1 = Math.min(Math.PI - 0.01, left - 0.03)
  s.arc(radius + 0.06, outer - 0.03, 0.07 - halfWidth, halfWidth - 0.07, a0, a1, 0.01, 12)
  for (let i = 0; i < 26; i++) {
    const a = Math.PI * (i / 26), b = Math.PI * ((i + 1) / 26)
    if (a < a0 || b > a1 || random() < 0.07) continue
    s.color(TILE[Math.floor(random() * 3)]!, 0.78 + random() * 0.36); s.flex = random()
    s.arc(outer, outer + 0.09 + random() * 0.02, -halfWidth - 0.01, halfWidth + 0.01, a + 0.004, b - 0.004, 0.012, 1)
  }

  // Spandrel: real courses, each stone dressed to the back of the arch ring.
  const back = outer + 0.05, top = rise - 0.42, beds = pieces(top, 0.34, 0.58, random)
  const survives = (u0: number, u1: number): boolean => u0 > (from * 2 - 1) * radius - 0.18 && u1 < (to * 2 - 1) * radius + 0.18
  for (const [centre, hy] of beds) {
    const v = centre + top / 2, upper = v + hy
    const reach = upper < back ? Math.sqrt(back * back - upper * upper) : 0
    const runs: [number, number][] = reach > 0 ? [[-radius, -reach], [reach, radius]] : [[-radius, radius]]
    for (const [r0, r1] of runs) {
      if (r1 - r0 < 0.12) continue
      for (const [u, half] of pieces(r1 - r0, 0.48, 1.1, random)) {
        const cx = (r0 + r1) / 2 + u
        if (!survives(cx - half, cx + half)) continue
        const d = Math.hypot(cx, v), worn = random() * 0.045
        const cuts = Math.hypot(Math.max(0, Math.abs(cx) - half), v - hy) < back ? [[-cx / d, -v / d, 0, d - back] as const] : undefined
        ashlar(s, random)
        hew(s, half - 0.007, hy - 0.006, halfWidth - worn, 0.045, random, { chips: random() < 0.35 ? 1 : 0, at: [cx, v, 0], cuts })
      }
    }
  }
  s.color(MORTAR)
  for (let i = 0; i < 12; i++) {
    const u0 = (i / 6 - 1) * radius, u1 = ((i + 1) / 6 - 1) * radius, um = Math.max(Math.abs(u0), Math.abs(u1))
    if ((i + 1) / 12 > to || i / 12 < from) continue
    const low = Math.sqrt(Math.max(0, outer * outer - um * um))
    if (top - low > 0.1) s.box((u1 - u0) / 2, (top - low) / 2, halfWidth - 0.08, 0.005, (u0 + u1) / 2, (top + low) / 2, 0)
  }

  // Cornice and deck. Slabs are laid in two uneven rows; the outer arris is chewed by frost.
  const span = (to - from) * 2 * radius, start = (from + to - 1) * radius
  for (const [v0, v1] of [[-halfWidth - 0.09, 0.14], [0.14, halfWidth + 0.09]] as const) {
    for (const [u, half] of pieces(span, 0.7, 1.25, random)) {
      ashlar(s, random, 1.06)
      hew(s, half - 0.008, 0.2 - random() * 0.006, (v1 - v0) / 2 - 0.006, 0.04, random, { chips: random() < 0.5 ? 1 : 0, at: [start + u, rise - 0.2, (v0 + v1) / 2] })
    }
  }
  for (const side of [-1, 1]) {
    for (let u = start - span / 2 + 0.16; u < start + span / 2 - 0.1; u += 0.34) {
      if (noise(u * 1.3 + x, side * 5 + z) < 0.36) continue
      ashlar(s, random, 0.95)
      hew(s, 0.085, 0.075, 0.06, 0.018, random, { at: [u, rise - 0.475, side * (halfWidth + 0.02)], hide: HIDE.py })
    }
  }
  // Imposts: the worn mouldings the arch springs from.
  for (const side of [-1, 1]) {
    if (side < 0 ? from > 0 : to < 1) continue
    for (const [tall, out, v] of [[0.07, 0.1, -0.07], [0.06, 0.055, -0.2]] as const) {
      ashlar(s, random, 1.04)
      hew(s, 0.3 + out / 2, tall, halfWidth + out, 0.03, random, { chips: 2, at: [side * (radius + 0.3 - out / 2), v, 0] })
    }
  }
}

/** Where a bay tore away: rubble fill, bent reinforcing bars and a snapped rail beam. */
function tearEnd(stone: Sculptor, scrap: Sculptor, arch: ArenaArch, end: number, dir: number, beam: boolean, random: () => number): void {
  const u = (end * 2 - 1) * arch.radius, outer = arch.radius + 0.5, low = Math.sqrt(Math.max(0, outer * outer - u * u)) + 0.05, high = arch.deckY - arch.springY - 0.42
  stone.at(arch.x, arch.springY, arch.z, arch.yaw); scrap.matrix.copy(stone.matrix)
  const base = stone.matrix.clone(), spin = new THREE.Matrix4(), euler = new THREE.Euler()
  for (let i = 0; i < 22; i++) {
    const t = random(), size = 0.1 + random() * 0.15, v = (random() * 2 - 1) * (arch.halfWidth - 0.2)
    stone.matrix.copy(base).multiply(spin.makeRotationFromEuler(euler.set(random() * 3, random() * 3, random() * 3)).setPosition(u + dir * (random() * 0.16 - 0.05) * (1 - t * 0.3), lerp(low, high, t), v))
    ashlar(stone, random, random() < 0.3 ? 0.55 : 0.85)
    hew(stone, size * 1.3, size * 0.8, size, 0.05, random, { chips: 2 })
  }
  scrap.color(IRON, 1)
  for (let i = 0; i < 9; i++) {
    scrap.flex = random()
    const v = lerp(0.18 - arch.halfWidth, arch.halfWidth - 0.18, (i + 0.5) / 9), y = i % 2 ? high - 0.08 : high + 0.22
    const tip = torn(scrap, [u - dir * 0.3, y, v], [dir, (random() - 0.4) * 0.3, 0], 0.6 + random() * 1.05, 0.15 + random() * 0.6, 0.016, random)
    if (i === 3 || i === 6) {
      // A lump of fill still hangs from its bar.
      stone.matrix.copy(base).multiply(spin.makeRotationFromEuler(euler.set(random(), random() * 3, random())).setPosition(tip[0], tip[1] - 0.06, tip[2]))
      ashlar(stone, random, 0.8)
      hew(stone, 0.17, 0.13, 0.15, 0.05, random, { chips: 3 })
    }
  }
  if (!beam) return
  // Rail beam: web and flanges, sheared on a slant and sagging under its own weight.
  scrap.matrix.copy(base).multiply(spin.makeRotationZ(-dir * 0.17).setPosition(u, high - 0.2, -0.42))
  scrap.flex = random(); scrap.color(IRON, 1.1)
  const length = 1.05
  for (const [hy, hz, y] of [[0.018, 0.13, 0.17], [0.018, 0.13, -0.17], [0.17, 0.014, 0]] as const) {
    hew(scrap, length, hy, hz, 0.006, random, { at: [dir * (length - 0.45), y, 0], cuts: [[dir * 0.86, 0.5, 0.1, 0.86 * (length - 0.12) - 0.5 * y]] })
  }
}

/** Fallen pieces break along their old joints. */
function layFallen(s: Sculptor, stone: ArenaStone, random: () => number): void {
  s.at(stone.x, stone.y, stone.z, stone.yaw, stone.tilt * 0.6, stone.tilt)
  const long = stone.hx >= stone.hz, run = long ? stone.hx : stone.hz, deep = long ? stone.hz : stone.hx
  s.color(MORTAR)
  s.box(stone.hx - 0.16, stone.hy - 0.16, stone.hz - 0.16, 0.05)
  let index = 0
  for (const [v, hy] of stone.hy > 0.52 ? pieces(stone.hy * 2, 0.45, 0.8, random) : [[0, stone.hy] as const]) {
    const shrink = index++ ? random() * 0.1 : 0
    for (const [u, half] of pieces(run * 2, 0.7, 1.5, random)) {
      ashlar(s, random, 0.96)
      const hu = half - 0.012 - shrink, hv = deep - random() * 0.05 - shrink
      hew(s, long ? hu : hv, hy - 0.006, long ? hv : hu, 0.085, random, { chips: 2, at: long ? [u, v, 0] : [0, v, u] })
    }
  }
}

/** Treads: two or three stones each, hollowed at the nosing by traffic but level underfoot. */
function layTread(s: Sculptor, stone: ArenaStone, random: () => number): void {
  s.at(stone.x, stone.y, stone.z, stone.yaw)
  for (const [u, half] of pieces(stone.hz * 2, 0.62, 1.3, random)) {
    ashlar(s, random, 0.94)
    const drop = random() * 0.012
    hew(s, stone.hx - random() * 0.012, stone.hy - drop, half - 0.009, 0.042, random, { chips: random() < 0.6 ? 1 : 0, hide: HIDE.ny, at: [0, -drop, u] })
  }
}

/** Fluted drum with a chipped bed; the topmost is sheared. */
function layDrum(s: Sculptor, r: number, y0: number, y1: number, broken: boolean, random: () => number): void {
  const flutes = 13, sides = flutes * 2, slant = broken ? 0.14 + random() * 0.1 : 0, way = random() * 6.28, bite = random() * 6.28
  const at = (k: number, [v, pinch]: readonly [number, number]): Vec3 => {
    const a = (k / sides) * Math.PI * 2, gap = Math.max(0, Math.cos(a - bite) - 0.8) * 0.3
    const radius = r * (k % 2 ? 0.925 : 1) * pinch - gap * r
    return [Math.cos(a) * radius, v - (v > y0 + 0.1 ? slant * (0.5 + 0.5 * Math.cos(a - way)) : 0), Math.sin(a) * radius]
  }
  const rows = [[y0 + 0.006, 0.95], [y0 + 0.045, 1], [y1 - 0.045, 1], [y1 - 0.006, 0.95]] as const, mid: Vec3 = [0, (y0 + y1) / 2, 0]
  s.flex = random()
  for (let k = 0; k < sides; k++) {
    for (let i = 0; i < 3; i++) s.quad(at(k, rows[i]!), at(k + 1, rows[i]!), at(k + 1, rows[i + 1]!), at(k, rows[i + 1]!), i === 1 ? 1 : 0.9, mid)
    s.tri([0, y1 - 0.006 - slant * 0.5, 0], at(k, rows[3]), at(k + 1, rows[3]), 0.9, mid)
  }
}

/**
 * Natural boulder: a mass sheared by fracture planes, then eaten back along its beds and pocked by
 * frost. Stays inside its unit box. Creased normals keep the breaks sharp and the faces soft.
 */
function rockGeometry(seed: number, detail = 4): THREE.BufferGeometry {
  const random = makeRandom(seed), planes: { n: THREE.Vector3; d: number }[] = [{ n: new THREE.Vector3((random() - 0.5) * 0.3, 1, (random() - 0.5) * 0.3).normalize(), d: 0.93 }]
  for (let i = 0; i < 15; i++) {
    const a = (i / 15) * Math.PI * 2 * 1.62 + random() * 0.8, n = new THREE.Vector3(Math.cos(a), (random() - 0.3) * 1.7, Math.sin(a)).normalize()
    const support = Math.pow(Math.abs(n.x) ** 1.25 + Math.abs(n.y) ** 1.25 + Math.abs(n.z) ** 1.25, 0.8)
    planes.push({ n, d: support * (0.7 + random() * 0.2) })
  }
  const shape = new THREE.IcosahedronGeometry(1, detail), at = shape.getAttribute('position') as THREE.BufferAttribute, v = new THREE.Vector3()
  const dipX = (random() - 0.5) * 0.5, dipZ = (random() - 0.5) * 0.5, shift = random() * 50
  const colors = new Float32Array(at.count * 3)
  for (let i = 0; i < at.count; i++) {
    v.fromBufferAttribute(at, i)
    const dx = v.x, dy = v.y, dz = v.z
    v.multiplyScalar(Math.pow(Math.abs(v.x) ** 5 + Math.abs(v.y) ** 5 + Math.abs(v.z) ** 5, -0.2))
    for (const { n, d } of planes) { const over = v.dot(n) - d; if (over > 0) v.addScaledVector(n, -over) }
    // Softer beds weather back into shallow ledges; hollows stay a little darker.
    const bed = (v.y + v.x * dipX + v.z * dipZ) * 3.4 + shift, soft = noise(Math.floor(bed), shift), ledge = soft * Math.min(1, (bed - Math.floor(bed)) * 5)
    const pock = noise(dx * 3.1 + dy * 1.7 + shift, dz * 3.1 - dy * 2.3 + shift) * 0.11 + noise(dx * 7 - dy * 4 + shift, dz * 7 + dy * 5) * 0.045
    const flat = Math.sqrt(Math.max(0, 1 - dy * dy)), eaten = detail > 1 ? 1 - pock - ledge * 0.1 * flat : 1
    v.set(v.x * eaten, v.y * (1 - pock * 0.5), v.z * eaten)
    at.setXYZ(i, v.x, v.y, v.z)
    const tone = 1.1 - pock * 1.9 - ledge * 0.16
    colors[i * 3] = 0.43 * tone; colors[i * 3 + 1] = 0.375 * tone; colors[i * 3 + 2] = 0.3 * tone
  }
  shape.deleteAttribute('uv')
  shape.setAttribute('color', new THREE.BufferAttribute(colors, 3))
  const out = toCreasedNormals(shape, detail > 1 ? 0.5 : 0.2)
  if (out !== shape) shape.dispose()
  out.computeBoundingSphere()
  return out
}

/** Timber centring left under a gate that would otherwise have dropped its crown. Well overhead. */
function propArch(s: Sculptor, arch: ArenaArch, random: () => number): void {
  s.at(arch.x, arch.springY, arch.z, arch.yaw)
  const r = arch.radius, on = (deg: number, k = 1): [number, number] => [Math.cos(deg * Math.PI / 180) * r * k, Math.sin(deg * Math.PI / 180) * r * k]
  for (const z of [-0.5, 0.52]) {
    timber(s, [-r - 0.1, 0.12, z], [r + 0.1, 0.06, z], 0.115, 0.1, random, 0.01)
    timber(s, [0.06, 0.1, z + 0.02], [-0.04, r - 0.12, z + 0.02], 0.085, 0.075, random)
    for (const side of [-1, 1]) {
      const [hx, hy] = on(side < 0 ? 128 : 50, 0.93)
      timber(s, [side * 0.55, 0.14, z + side * 0.07], [hx, hy, z + side * 0.07], 0.075, 0.06, random)
      lash(s, [side * 0.62, 0.14, z], [1, 0, 0], 0.15, 4, random, side < 0 ? HEMP : HEMP_MADDER, 0.017)
    }
    lash(s, [0.03, 0.12, z], [1, 0, 0], 0.15, 5, random, HEMP, 0.018)
  }
  for (const deg of [24, 50, 76, 104, 128, 156]) {
    const [x, y] = on(deg, 0.955)
    timber(s, [x, y, -arch.halfWidth - 0.1 - random() * 0.15], [x, y, arch.halfWidth + 0.08 + random() * 0.2], 0.062, 0.055, random, 0.01)
  }
}

export function buildRuins(scope: Scope, shared: Shared, layout: ArenaLayout): void {
  const random = makeRandom(5150), s = new Sculptor(), scrap = new Sculptor(), vines = new Sculptor()
  s.edge = 0.92
  const fallen = layout.stones.filter((stone) => stone.style === 'block' && Math.min(stone.hx, stone.hz) > 0.4)
  // The bulkiest piece of the collapsed bays is not stone at all.
  const husk = fallen.reduce((a, b) => b.hx * b.hy * b.hz > a.hx * a.hy * a.hz ? b : a)
  for (const stone of layout.stones) {
    if (stone.style === 'masonry') layCourses(s, stone, random)
    else if (stone === husk) buildHusk(scope, shared, stone, s, scrap)
    else if (Math.min(stone.hx, stone.hz) > 0.4) layFallen(s, stone, random)
    else layTread(s, stone, random)
  }
  for (const arch of layout.arches) {
    layArch(s, arch, random)
    if (arch.to < 1) tearEnd(s, scrap, arch, arch.to, 1, arch.to > 0.3, random)
    if (arch.from > 0) tearEnd(s, scrap, arch, arch.from, -1, true, random)
  }
  for (const c of layout.columns) {
    const h = c.halfHeight * 2, drums = Math.max(1, Math.round(h / 0.75)), yaw = random() * 6
    for (let i = 0; i < drums; i++) {
      s.at(c.x + (random() - 0.5) * 0.02, c.y - c.halfHeight, c.z + (random() - 0.5) * 0.02, yaw + random() * 0.12)
      ashlar(s, random, 1.05)
      layDrum(s, c.radius * (i ? 0.95 : 1.02), (i / drums) * h, ((i + 1) / drums) * h, i === drums - 1 && h > 0.9, random)
    }
  }
  for (const c of layout.steppingStones) {
    // Flat river slabs: irregular in plan, level on top.
    s.at(c.x, c.y - c.halfHeight, c.z, random() * 3)
    s.color(ASHLAR[2]!, 0.78 + random() * 0.24); s.flex = random()
    const sides = 11, h = c.halfHeight * 2, lobes = Array.from({ length: sides }, () => 0.9 + random() * 0.14), mid: Vec3 = [0, h * 0.4, 0]
    const at = (k: number, [r, y]: readonly [number, number]): Vec3 => { const a = (k / sides) * Math.PI * 2, w = c.radius * r * lobes[k % sides]!; return [Math.cos(a) * w, y, Math.sin(a) * w] }
    const rows = [[0.82, 0], [1.06, h * 0.55], [1.02, h * 0.88], [0.9, h * 0.985], [0.3, h]] as const
    for (let k = 0; k < sides; k++) {
      for (let i = 0; i < 4; i++) s.quad(at(k, rows[i]!), at(k + 1, rows[i]!), at(k + 1, rows[i + 1]!), at(k, rows[i + 1]!), i === 2 ? 1.12 : 1, mid)
      s.tri([0, h, 0], at(k, rows[4]), at(k + 1, rows[4]), 1, mid)
    }
  }

  // Spalls shed at the foot of every pier and fallen stone. Ankle-high, so purely visual.
  const spin = new THREE.Euler()
  for (const stone of layout.stones) {
    if (Math.min(stone.hx, stone.hz) < 0.4 || stone.y - stone.hy > groundHeight(stone.x, stone.z) + 0.3) continue
    const c = Math.cos(stone.yaw), n = Math.sin(stone.yaw), most = stone.style === 'block' ? 8 : 5
    for (let i = 0; i < most; i++) {
      const across = random() < 0.5, side = random() < 0.5 ? -1 : 1, out = 0.06 + random() ** 2 * 0.9
      const u = across ? side * (stone.hx + out) : (random() * 2 - 1) * stone.hx, v = across ? (random() * 2 - 1) * stone.hz : side * (stone.hz + out)
      const x = stone.x + c * u + n * v, z = stone.z - n * u + c * v, size = 0.045 + random() ** 2 * 0.12, y = groundHeight(x, z)
      if (y < 0) continue
      s.matrix.makeRotationFromEuler(spin.set((random() - 0.5) * 0.8, random() * 6.28, (random() - 0.5) * 0.8)).setPosition(x, y + size * 0.3, z)
      if (random() < 0.2) s.color(TILE[0]!, 0.8 + random() * 0.3); else ashlar(s, random, 0.95)
      hew(s, size * (1 + random() * 0.7), size * 0.62, size, 0.04, random, { chips: 2, hide: HIDE.ny })
    }
  }

  // Mended places: the lone pier splinted like a broken limb, and the gate on its centring.
  const gate = layout.arches.reduce((a, b) => b.x > a.x ? b : a)
  propArch(scrap, gate, random)
  const shafts = layout.stones.filter((stone) => stone.style === 'masonry' && stone.hy > 1.7 && Math.min(stone.hx, stone.hz) > 0.6)
  const lone = shafts.reduce((a, b) => b.y + b.hy < a.y + a.hy ? b : a)
  const ground = (x: number, y: number, z: number): number => y - groundHeight(x, z)
  for (const stone of shafts) {
    scrap.at(stone.x, stone.y - stone.hy, stone.z, stone.yaw)
    const tall = stone.hy * 2
    if (stone === lone) {
      for (const [sx, sz, over] of [[-1, 1, 0.5], [1, 1, 0.22], [1, -1, 0.62]] as const) timber(scrap, [sx * (stone.hx - 0.1), 0.02, sz * (stone.hz + 0.05)], [sx * (stone.hx - 0.16), tall + over, sz * (stone.hz + 0.04)], 0.075, 0.055, random, 0.006)
      for (const [t, tone, turns] of [[0.2, HEMP, 5], [0.52, HEMP_INDIGO, 4], [0.8, HEMP, 6]] as const) { scrap.color(tone); bind(scrap, stone.hx + 0.02, stone.hz + 0.11, tall * t, turns, 0.02, random) }
    } else if (noise(stone.x * 0.7, stone.z * 0.7) > 0.45) {
      // Old iron hoops, bolted where the shaft had begun to split.
      for (const t of [0.34, 0.5]) {
        scrap.color(IRON, 1.15); scrap.flex = random()
        for (const side of [-1, 1]) {
          scrap.box(stone.hx + 0.018, 0.055, 0.011, 0.004, 0, tall * t, side * (stone.hz + 0.006))
          scrap.box(0.011, 0.055, stone.hz + 0.018, 0.004, side * (stone.hx + 0.006), tall * t, 0)
          scrap.box(0.05, 0.085, 0.035, 0.012, side * stone.hx * 0.45, tall * t, stone.hz + 0.02)
        }
      }
    }
  }
  const stoneAge = { roughness: 0.94, moss: 0.72, stain: 0.95, lichen: 0.5, cracks: 0.9 }
  scope.mesh(buildAged(s, ground), agedMaterial(shared, { key: 'ruins', ...stoneAge }), 'ruins', true)
  scope.mesh(buildAged(scrap, ground), salvageMaterial(shared), 'ruins-salvage', true)

  const rockMaterial = agedMaterial(shared, { key: 'rocks', ...stoneAge, moss: 0.62, strata: 0.62, relief: 0.95, baked: false })
  const matrix = new THREE.Matrix4(), turn = new THREE.Quaternion(), up = new THREE.Vector3(0, 1, 0), at = new THREE.Vector3(), size = new THREE.Vector3(), tint = new THREE.Color()
  for (let v = 0; v < 4; v++) {
    const members = layout.rocks.filter((r) => r.variant === v)
    const mesh = scope.instanced(rockGeometry(100 + v * 7), rockMaterial, members.length, `rocks-${v}`, true)
    members.forEach((r, i) => {
      mesh.setMatrixAt(i, matrix.compose(at.set(r.x, r.y, r.z), turn.setFromAxisAngle(up, r.yaw), size.set(r.hx, r.hy, r.hz)))
      const k = 0.88 + random() * 0.3
      mesh.setColorAt(i, tint.setRGB(k * 1.04, k, k * 0.95))
    })
    mesh.computeBoundingSphere()
  }

  // Loose shingle on banks and trail margins; ankle-high, so purely visual.
  const pebbles: [number, number, number, number][] = []
  for (let tries = 0; tries < 5000 && pebbles.length < 420; tries++) {
    const p = layout.creek.points[24 + Math.floor(random() * 78)]
    if (!p) continue
    const a = random() * 6.283, d = 1.6 + random() * 2.4, x = p.x + Math.cos(a) * d, z = p.z + Math.sin(a) * d
    const y = groundHeight(x, z)
    if (y < -0.32 || y > 0.4 || noise(x * 0.4, z * 0.4) < 0.42) continue
    pebbles.push([x, y, z, 0.06 + random() ** 3 * 0.17])
  }
  const main = layout.trails[0]!
  for (let i = 8; i < main.points.length - 8; i++) {
    for (let k = 0; k < 2; k++) {
      const p = main.points[i]!, side = random() < 0.5 ? -1 : 1, d = main.halfWidth * (0.75 + random() * 0.5)
      const x = p.x + side * d, z = p.z + (random() - 0.5) * 1.4
      pebbles.push([x, groundHeight(x, z), z, 0.03 + random() ** 2.5 * 0.08])
    }
  }
  const shingle = scope.instanced(rockGeometry(333, 1), agedMaterial(shared, { key: 'shingle', roughness: 0.92, moss: 0.08, stain: 0.6, baked: false }), pebbles.length, 'shingle')
  pebbles.forEach(([x, y, z, r], i) => {
    shingle.setMatrixAt(i, matrix.compose(at.set(x, y + r * 0.2, z), turn.setFromAxisAngle(up, random() * 6.283), size.set(r * (1 + random() * 0.5), r * 0.62, r)))
    const k = 0.95 + random() * 0.6
    shingle.setColorAt(i, tint.setRGB(k * 1.08, k, k * 0.9))
  })
  shingle.computeBoundingSphere()

  growOver(vines, layout, husk, random)
  scope.mesh(vines.build(true), vineMaterial(shared), 'creepers')
}

/** Strands from deck edges, mats rooted on the damp faces, straw in the joints. */
function growOver(vines: Sculptor, layout: ArenaLayout, husk: ArenaStone, random: () => number): void {
  for (const arch of layout.arches) {
    const c = Math.cos(arch.yaw), n = Math.sin(arch.yaw)
    const world = (u: number, v: number): [number, number] => [arch.x + c * u + n * v, arch.z - n * u + c * v]
    for (const side of [-1, 1]) {
      for (let i = 0; i < 20; i++) {
        // Growth gathers in a few heavy curtains and leaves the rest of the wall bare.
        const t = random()
        if (t < arch.from + 0.02 || t > arch.to - 0.02 || noise(t * 5 + arch.x, side * 3 + arch.z) < 0.56) continue
        const [x, z] = world((t * 2 - 1) * arch.radius, side * (arch.halfWidth + 0.11))
        hangVine(vines, x, arch.deckY - 0.02, z, 0.6 + random() ** 1.5 * 3, random)
      }
      for (let i = 0; i < 9; i++) {
        const t = lerp(arch.from, arch.to, random()), [x, z] = world((t * 2 - 1) * arch.radius, side * (arch.halfWidth - 0.05 - random() * 0.3))
        tuft(vines, x, arch.deckY, z, 0.16 + random() * 0.26, random)
      }
    }
    for (const [end, open] of [[arch.from, arch.from > 0], [arch.to, arch.to < 1]] as const) {
      if (!open) continue
      for (let i = 0; i < 9; i++) {
        const [x, z] = world((end * 2 - 1) * arch.radius + (random() - 0.5) * 0.12, (random() * 2 - 1) * arch.halfWidth)
        hangVine(vines, x, arch.deckY - 0.35, z, 1 + random() * 2.1, random)
      }
    }
  }
  for (const stone of layout.stones) {
    if (stone === husk) continue
    const c = Math.cos(stone.yaw), n = Math.sin(stone.yaw), top = stone.y + stone.hy, broad = Math.min(stone.hx, stone.hz) > 0.4
    const world = (u: number, v: number): [number, number] => [stone.x + c * u + n * v, stone.z - n * u + c * v]
    if (broad || stone.hy < 0.45) {
      for (let i = 0, most = broad ? 3 : 1; i < most; i++) {
        if (random() < 0.45) continue
        const side = random() < 0.5 ? -1 : 1, [x, z] = world((random() * 2 - 1) * stone.hx * 0.9, side * stone.hz * (broad ? 0.92 : 1))
        tuft(vines, x, top - (broad ? 0.03 : 0.1), z, 0.13 + random() * 0.2, random)
      }
    }
    if (stone.style !== 'masonry' || stone.hy < 1.1 || !broad) continue
    const faces: readonly [Vec3, Vec3, number, number][] = [
      [[c, 0, -n], [n, 0, c], stone.hx, stone.hz], [[c, 0, -n], [-n, 0, -c], stone.hx, stone.hz],
      [[n, 0, c], [c, 0, -n], stone.hz, stone.hx], [[n, 0, c], [-c, 0, n], stone.hz, stone.hx],
    ]
    faces.forEach(([along, out, half, reach], i) => {
      if (random() > (i === 0 ? 0.72 : 0.4)) return
      const tall = stone.hy * 2, lean = (random() - 0.5) * half * 1.1
      const foot: Vec3 = [stone.x + out[0] * (reach - 0.01) + along[0] * lean, stone.y - stone.hy, stone.z + out[2] * (reach - 0.01) + along[2] * lean]
      climbIvy(vines, foot, along, out, Math.min(tall * 0.95, 1.6 + random() * 3.6), 1.3, random, (u, v) => Math.abs(u + lean) < half - 0.04 && v < tall)
    })
    for (let i = 0; i < 3; i++) {
      if (random() < 0.5) continue
      const side = random() < 0.5 ? -1 : 1, [x, z] = world((random() * 2 - 1) * stone.hx, side * (stone.hz + 0.03))
      hangVine(vines, x, top - 0.03, z, Math.min(stone.hy * 1.5, 0.6 + random() * 1.8), random)
    }
  }
}
