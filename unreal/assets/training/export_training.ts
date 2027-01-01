/**
 * Writes the web client's practice automaton out for Unreal. Nothing is remodelled: model.ts sculpts it, and each bone
 * becomes one rigid part that TrainingVisualComponent.cpp moves with a port of rig.ts and motion.ts.
 *
 *   node_modules/.bin/tsx unreal/assets/training/export_training.ts        (from game/, about 5 seconds)
 *
 * training.json    parts with offset, counts and bounds, and the terms of the contract with training.ts
 * training.bin     per vertex 16 floats: position, normal, colour (sRGB + occlusion), metal rough, glow edge, glaze patina.
 *                  then uint32 corners. Centimetres in the bone's own frame: web +Z is X, web +X is -Y, web +Y is Z.
 * T_TrainingWear.png   materials.ts wear field in R and G, slope of R in B and A
 * parity.json      a whole round played by the web's own Motion and Rig, for scripts/training_check.py
 */
import * as THREE from 'three'
import { writeFileSync } from 'node:fs'
import { join } from 'node:path'
import { crc32, deflateSync } from 'node:zlib'
import { createReedbinderMaterial } from '../../../apps/client/src/entities/reedbinder/materials'
import { buildAutomaton } from '../../../apps/client/src/world/training/model'
import { Motion } from '../../../apps/client/src/world/training/motion'
import { B, BONES, FEET, Rig, STRIDE } from '../../../apps/client/src/world/training/rig'
import { TRAINING } from '../../../packages/shared/src/combat/training'

const HERE = import.meta.dirname
const srgb = (v: number): number => { const x = Math.min(1, Math.max(0, v)); return x <= 0.0031308 ? x * 12.92 : 1.055 * x ** (1 / 2.4) - 0.055 }
const flat = (): number => 0

// ------------------------------------------------------------------ parts
const rig = new Rig(flat), stance = new Motion()
for (let i = 0; i < 90; i++) rig.solve(stance, 1 / 60)
const { geometry } = buildAutomaton(rig.bones, flat), index = [...geometry.index!.array], at = (k: string): THREE.BufferAttribute => geometry.getAttribute(k) as THREE.BufferAttribute
const P = at('position'), N = at('normal'), C = at('color'), SURF = at('aSurf'), AGE = at('aAge'), SKIN = at('skinIndex')

const NAMES: string[] = []
const name = (bone: number, text: string, count = 1): void => { for (let i = 0; i < count; i++) NAMES[bone + i] = count > 1 ? text + i : text }
name(B.leg, 'Leg', 3); name(B.hip, 'Hip'); name(B.spring, 'Spring'); name(B.trunk, 'Trunk'); name(B.crown, 'Crown'); name(B.petal, 'Petal', 6)
name(B.lamp, 'Lamp'); name(B.reel, 'Reel'); name(B.arm, 'Arm', 2); name(B.haul, 'Haul', 2); name(B.rope, 'Rope', 2); name(B.stone, 'Stone', 2); name(B.sash, 'Sash')

// The feet are one bone on the web, sculpted over its own slope. Here each foot follows the ground it finds.
const root = new Map<string, string>(), key = (v: number): string => [P.getX(v), P.getY(v), P.getZ(v)].map((x) => Math.round(x * 2e4)).join()
const find = (k: string): string => { let r = k; while (root.get(r)! !== r) r = root.get(r)!; while (root.get(k)! !== r) { const n = root.get(k)!; root.set(k, r); k = n } return r }
const foot = new Map<string, { x: number; z: number; n: number }>(), ground: number[] = []
for (let i = 0; i < index.length; i += 3) if (SKIN.getX(index[i]!) === B.ground) {
  ground.push(i)
  const k = [0, 1, 2].map((j) => key(index[i + j]!))
  for (const q of k) if (!root.has(q)) root.set(q, q)
  root.set(find(k[1]!), find(k[0]!)); root.set(find(k[2]!), find(k[0]!))
}
for (const i of ground) for (let j = 0; j < 3; j++) { const v = index[i + j]!, r = find(key(v)), f = foot.get(r) ?? { x: 0, z: 0, n: 0 }; f.x += P.getX(v); f.z += P.getZ(v); f.n++; foot.set(r, f) }
const groundPart = (i: number): string => {
  const f = foot.get(find(key(index[i]!)))!
  for (let k = 0; k < 3; k++) if (Math.hypot(f.x / f.n - Math.sin(FEET[k]!) * STRIDE, f.z / f.n - Math.cos(FEET[k]!) * STRIDE) < 0.35) return `Foot${k}`
  return 'Ties'
}

const groups = new Map<string, { bone: number; tris: number[] }>()
for (let i = 0; i < index.length; i += 3) {
  const bone = SKIN.getX(index[i]!), part = bone === B.ground ? groundPart(i) : NAMES[bone]!
  if (!groups.has(part)) groups.set(part, { bone, tris: [] })
  groups.get(part)!.tris.push(index[i]!, index[i + 1]!, index[i + 2]!)
}
const chunks: Buffer[] = [], parts: Record<string, object> = {}
let offset = 0, total = 0, bolts = 0
const put = (a: Float32Array | Uint32Array): void => { const b = Buffer.from(a.buffer); chunks.push(b); offset += b.length }
for (const [part, { bone, tris }] of [...groups].sort(([a], [b]) => a.localeCompare(b))) {
  // Cords and hauls are the same on both sides, and one mesh serves both.
  if (part === 'Haul1' || part === 'Rope1') continue
  const back = rig.bones[bone]!.clone().invert(), turn = new THREE.Matrix3().setFromMatrix4(rig.bones[bone]!).transpose(), made = new Map<number, number>(), rows: number[] = [], corners: number[] = []
  const lo = [1e9, 1e9, 1e9], hi = [-1e9, -1e9, -1e9], p = new THREE.Vector3(), n = new THREE.Vector3()
  for (const v of tris) {
    if (!made.has(v)) {
      made.set(v, made.size)
      p.fromBufferAttribute(P, v).applyMatrix4(back).multiplyScalar(100); n.fromBufferAttribute(N, v).applyMatrix3(turn).normalize()
      const q: [number, number, number] = [p.z, -p.x, p.y]
      // On the web the bolt on each petal hovers a centimetre off the husk, which shows once the crown is flung open.
      if (bone >= B.petal && bone < B.lamp && q[0] > 12.35 && q[2] > 10.4 && q[2] < 12.7 && Math.abs(q[1]) < 1.4) { q[0] -= 1.16; q[2] += 0.58; bolts++ }
      q.forEach((x, a) => { lo[a] = Math.min(lo[a]!, x); hi[a] = Math.max(hi[a]!, x) })
      rows.push(...q, n.z, -n.x, n.y, srgb(C.getX(v)), srgb(C.getY(v)), srgb(C.getZ(v)), AGE.getX(v), SURF.getX(v), SURF.getY(v), SURF.getZ(v), SURF.getW(v), AGE.getY(v), AGE.getZ(v))
    }
    corners.push(made.get(v)!)
  }
  // The axes mirror the winding, which is the order Unreal wants.
  const mesh = part.replace(/^(Haul|Rope)0$/, '$1')
  parts[mesh] = { offset, vertices: made.size, triangles: corners.length / 3, min: lo.map((x) => +x.toFixed(3)), max: hi.map((x) => +x.toFixed(3)) }
  put(new Float32Array(rows)); put(new Uint32Array(corners)); total += corners.length / 3
  console.log(mesh.padEnd(8), String(corners.length / 3).padStart(6), 'triangles  cm', lo.map(Math.round).join(' '), '..', hi.map(Math.round).join(' '))
}

if (bolts < 6 * 70 || bolts > 6 * 80) throw new Error(`${bolts} bolt corners on six petals: model.ts has changed`)

// ------------------------------------------------------------------ the ground shape: fields.ts's polar grid, flat
{
  const SECTORS = 128, ROWS = 30, reach = TRAINING.pulseRadius * 104, rows: number[] = [], corners: number[] = []
  // Rows gather at the rim, where the edge rises. Unused attributes stay zero; u is distance over radius, v the turn.
  for (let j = 0; j <= ROWS; j++) for (let i = 0; i <= SECTORS; i++) {
    const r = j <= 16 ? j / 16 * 0.94 : 0.94 + (j - 16) / 14 * 0.1, q = i / SECTORS * Math.PI * 2
    rows.push(Math.cos(q) * r / 1.04 * reach, Math.sin(q) * r / 1.04 * reach, 0, 0, 0, 1, 1, 1, 1, 1, r, i / SECTORS, 0, 0, 0, 0)
    if (i < SECTORS && j < ROWS) { const k = j * (SECTORS + 1) + i, w = SECTORS + 1; corners.push(k, k + w, k + w + 1, k, k + w + 1, k + 1) }
  }
  // Two specks far above and below widen the culling bounds, because the shader lifts the grid onto the terrain.
  for (const z of [-120, 120]) { const k = rows.length / 16; for (const [x, y] of [[0, 0], [0.02, 0], [0, 0.02]]) rows.push(x!, y!, z, 0, 0, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0); corners.push(k, k + 1, k + 2) }
  parts.Ring = { offset, vertices: rows.length / 16, triangles: corners.length / 3, min: [-reach, -reach, -120], max: [reach, reach, 120] }
  put(new Float32Array(rows)); put(new Uint32Array(corners))
}
writeFileSync(join(HERE, 'training.bin'), Buffer.concat(chunks))
const { bodyHeight, bodyRadius, weakHeight, weakRadius, pulseRadius, windupMs } = TRAINING
writeFileSync(join(HERE, 'training.json'), JSON.stringify({ triangles: total, contract: { bodyHeight, bodyRadius, weakHeight, weakRadius, pulseRadius, windupMs }, parts }, null, 1))

// ------------------------------------------------------------------ wear
{
  const shader = { uniforms: {} as Record<string, { value: THREE.DataTexture }>, vertexShader: THREE.ShaderLib.standard.vertexShader, fragmentShader: THREE.ShaderLib.standard.fragmentShader }
  const base = createReedbinderMaterial(); base.material.onBeforeCompile(shader as never, null as never)
  const { data, width: w, height: h } = shader.uniforms.uWear!.value.image as { data: Uint8Array; width: number; height: number }, raw = Buffer.alloc((w * 4 + 1) * h)
  const r = (x: number, y: number): number => data[(((y + h) % h) * w + (x + w) % w) * 2]!, slope = (d: number): number => Math.max(0, Math.min(255, Math.round(127.5 + d)))
  for (let y = 0; y < h; y++) for (let x = 0; x < w; x++) raw.set([r(x, y), data[(y * w + x) * 2 + 1]!, slope(r(x + 1, y) - r(x - 1, y)), slope(r(x, y + 1) - r(x, y - 1))], y * (w * 4 + 1) + 1 + x * 4)
  const chunk = (type: string, body: Buffer): Buffer => { const b = Buffer.concat([Buffer.from(type), body]), out = Buffer.alloc(b.length + 8); out.writeUInt32BE(body.length); b.copy(out, 4); out.writeUInt32BE(crc32(b), b.length + 4); return out }
  const head = Buffer.alloc(13); head.writeUInt32BE(w); head.writeUInt32BE(h, 4); head.set([8, 6, 0, 0, 0], 8)
  writeFileSync(join(HERE, 'T_TrainingWear.png'), Buffer.concat([Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]), chunk('IHDR', head), chunk('IDAT', deflateSync(raw, { level: 9 })), chunk('IEND', Buffer.alloc(0))]))
}

// ------------------------------------------------------------------ a round for the check script
{
  const motion = new Motion(), live = new Rig(flat), dt = 1 / 60, frames: object[] = [], windup = TRAINING.windupMs
  let warning = -1, exposed = 0, down = 0
  for (let i = 0; i < 60 * 14; i++) {
    const t = i * dt
    if (i === 60) motion.hit(0, -1, 1, false)
    if (i === 90) motion.hit(Math.SQRT1_2, -Math.SQRT1_2, 1, true)
    warning = i >= 150 && i < 150 + 69 ? windup - (i - 150) * dt * 1000 : -1
    exposed = i > 260 && i < 380 ? 1 : 0
    if (i === 219) motion.strike()
    const was = down
    down = i < 440 ? 0 : t < 11 ? 1 : Math.max(0, +(1 - (t - 11) / 1.1).toFixed(6))
    if (was > 0 && down === 0) motion.reset()
    motion.sync({ hp: down > 0 ? 0 : 1, warningMs: warning, exposedMs: exposed, respawnMs: down * 1100 } as never)
    motion.update(dt); live.solve(motion, dt)
    if (i % 5 === 0) frames.push({ i, lamp: motion.lamp, cell: motion.cell, anger: motion.anger, flash: motion.flash, bones: Array.from({ length: BONES }, (_, b) => live.bones[b]!.elements.map((x) => +x.toFixed(5))) })
  }
  writeFileSync(join(HERE, 'parity.json'), JSON.stringify(frames))
}
console.log(total, 'triangles in', Object.keys(parts).length, 'parts')
