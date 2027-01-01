import * as THREE from 'three'
import type { ArenaStone } from '@calyx/shared'
import { groundHeight } from '@calyx/shared'
import { buildAged, casingMaterial, hew } from './aging'
import { lerp, makeRandom, Sculptor } from './kit'
import type { Scope, Shared, Vec3 } from './kit'
import { CABLE, cord, IRON, torn } from './salvage'

const HIDE_PLATE = new THREE.Color(0xcdbf9f), FRAME = new THREE.Color(0x575048), BRONZE = new THREE.Color(0xa37245), LENS = new THREE.Color(0x101416)
const STONE = new THREE.Color(0xb39d76)

/**
 * A hauler that was under the aqueduct when it came down: ribs, half its hide, a dark eye.
 * It fills the collider of the fallen block it replaces and never rises above it.
 */
export function buildHusk(scope: Scope, shared: Shared, stone: ArenaStone, rubble: Sculptor, scrap: Sculptor): void {
  const random = makeRandom(774), s = new Sculptor(), floor = stone.y - stone.hy + 0.35, tall = stone.y + stone.hy - floor
  s.edge = 1.08
  const frame = new THREE.Matrix4().makeRotationFromEuler(new THREE.Euler(0.1, stone.yaw, -0.05, 'YXZ')).setPosition(stone.x, floor, stone.z)
  // `arc` sweeps around local Z; ribs want to sweep around the body's long axis.
  const hoop = (x: number, lean: number): THREE.Matrix4 => s.matrix.copy(frame).multiply(new THREE.Matrix4().makeRotationY(Math.PI / 2 + lean).setPosition(x, 0, 0))
  const ry = tall - 0.1, body: [number, number][] = [[-1.32, 0.6], [-1.0, 0.82], [-0.66, 0.96], [-0.3, 1], [0.06, 0.97], [0.4, 0.86], [0.7, 0.66]]
  s.color(FRAME, 0.55); s.matrix.copy(frame)
  hew(s, 0.95, ry * 0.3, 0.42, 0.1, random, { chips: 3, at: [-0.3, ry * 0.28, 0] })
  body.forEach(([x, k], i) => {
    const r = ry * k, lean = (random() - 0.5) * 0.12
    hoop(x, lean); s.flex = random()
    s.color(i % 3 ? FRAME : BRONZE, 0.95 + random() * 0.3)
    s.arc(r - 0.09, r, -0.045, 0.045, -0.35, i === 2 ? 2.1 : Math.PI + 0.35, 0.02, 9)
    s.arc(r - 0.12, r + 0.02, -0.07, 0.07, Math.PI / 2 - 0.13, Math.PI / 2 + 0.13, 0.02, 1)
    const next = body[i + 1]
    if (!next) return
    // Hide plates survive mostly on the weather side.
    const r1 = ry * Math.min(k, next[1]) + 0.035, wide = (next[0] - x) / 2 - 0.02
    for (const [a, b, keep] of [[-0.3, 0.42, 0.75], [0.46, 1.12, 0.72], [1.18, 1.94, 0.5], [2.0, 2.66, 0.85], [2.7, 3.45, 0.9]] as const) {
      if (random() > keep) continue
      hoop((x + next[0]) / 2, lean * 0.5); s.flex = random()
      s.color(HIDE_PLATE, 0.72 + random() * 0.4)
      const slip = random() < 0.25 ? 0.05 : 0
      s.arc(r1 - 0.035 - slip, r1 + 0.012 - slip, -wide, wide, a + slip, b - random() * 0.12, 0.016, 3)
    }
  })
  // Skull: a low wedge, a split halo around one dead lens.
  s.matrix.copy(frame).multiply(new THREE.Matrix4().makeRotationFromEuler(new THREE.Euler(0.24, 0.34, -0.2)).setPosition(1.02, 0.3, 0.06))
  s.color(FRAME, 0.8); hew(s, 0.34, 0.2, 0.25, 0.08, random, { chips: 2 })
  s.color(HIDE_PLATE, 0.92); hew(s, 0.3, 0.07, 0.28, 0.05, random, { chips: 2, at: [-0.02, 0.2, 0] })
  s.color(HIDE_PLATE, 0.78); hew(s, 0.16, 0.14, 0.05, 0.04, random, { chips: 1, at: [-0.1, 0, 0.27] })
  s.matrix.multiply(new THREE.Matrix4().makeRotationY(Math.PI / 2).setPosition(0.34, 0, 0))
  s.color(BRONZE, 1.1); s.arc(0.1, 0.145, -0.03, 0.05, 0.5, 2.9, 0.012, 7); s.arc(0.1, 0.145, -0.03, 0.05, 3.5, 6.1, 0.012, 7)
  s.color(LENS); s.arc(0.005, 0.1, -0.02, 0.02, 0, Math.PI * 2, 0.01, 10)
  // One leg folded flat in the turf.
  s.matrix.copy(frame)
  s.color(FRAME, 1.1); cord(s, [[0.35, 0.3, 0.7], [0.75, 0.13, 0.98], [0.1, 0.05, 1.18]], (t) => lerp(0.1, 0.06, t), 7)
  s.color(HIDE_PLATE, 0.8); hew(s, 0.28, 0.07, 0.1, 0.03, random, { chips: 2, at: [0.44, 0.13, 1.1] })
  scrap.matrix.copy(frame)
  for (let i = 0; i < 7; i++) {
    scrap.flex = random(); scrap.color(i % 3 ? CABLE : IRON, 1.2)
    torn(scrap, [lerp(-0.9, 0.4, random()), ry * 0.6, 0.35], [(random() - 0.5) * 0.6, 0.25, 0.7], 0.5 + random() * 0.4, 0.75, 0.02, random)
  }
  // The block that killed it, still lying across its back, and the bank that is burying it.
  const settle = new THREE.Matrix4(), lump = (at: Vec3, size: Vec3, turn: Vec3): void => {
    rubble.matrix.copy(frame).multiply(settle.makeRotationFromEuler(new THREE.Euler(...turn)).setPosition(...at))
    rubble.color(STONE, 0.85 + random() * 0.3); hew(rubble, ...size, 0.07, random, { chips: 2 })
  }
  lump([-0.95, ry * 0.72, -0.1], [0.42, 0.3, 0.46], [0.2, 0.3, 0.26])
  lump([-1.2, 0.14, 0.48], [0.3, 0.24, 0.26], [0.3, 0.8, 0.1])
  lump([0.2, 0.05, -0.62], [0.5, 0.26, 0.24], [0.1, 0.2, 0.1])
  scope.mesh(buildAged(s, (x, y, z) => y - groundHeight(x, z)), casingMaterial(shared), 'ruins-husk', true)
}
