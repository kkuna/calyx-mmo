// Converts Carnegie Mellon walking and running captures into the Seeker's gait tables.
// Usage: node art/locomotion/convert.mjs <folder with .bvh files> [output.ts]
import { readFileSync, writeFileSync } from 'node:fs'
import { join } from 'node:path'
import { RATE, add, analyse, apply, dot, len, mul, readBvh, smoothed, sub, transpose, unit } from './bvh.mjs'

const [folder = '.artifacts/locomotion/cmu/bvh', output = 'apps/client/src/entities/seeker/motion/gaits.ts'] = process.argv.slice(2)

/**
 * `upright` is the actor's own hip-to-neck angle when standing tall, so a lean of zero means upright.
 * `rise` scales the body's rise over the planted leg: these skeletons read a straight knee as about 15 degrees bent.
 * `arms` lists further actors whose arm swing is averaged in, so one person's carriage does not dominate.
 * Only the sprint leaves measured ground: see `stretch`.
 */
const CLIPS = [
  { name: 'walk', files: ['16_47', '16_58'], upright: -6, rise: 1.5 },
  { name: 'stride', files: ['16_21', '16_22'], upright: -7, rise: 1.5 },
  { name: 'jog', files: ['16_35', '16_36'], upright: -6, arms: { '35_17': -3, '09_05': -5 } },
  { name: 'run', files: ['16_45', '16_46'], upright: -6, arms: { '09_01': -5, '09_06': -5, '35_24': -3 } },
  // The fastest genuine 120 fps run reaches 4.9 m/s. Its shape is kept, its timing and size are carried on to 8 m/s.
  { name: 'sprint', files: ['127_07', '127_08'], upright: -6, stretch: { speed: 8, seconds: 0.5, duty: 0.21, lean: 0.58, lift: 1.3, drive: 0.07, bob: 0.9, height: 0.6, reach: 0.84 } },
]

const LEG = 0.85, ANKLE = 0.08, HIP_JOINT = 0.93, BALL = 0.125 // Seeker proportions, from skeleton.ts
const BODY = 32, STANCE = 12, SWING = 24
const DEG = 180 / Math.PI

const rotX = (a) => [[1, 0, 0], [0, Math.cos(a), Math.sin(a)], [0, -Math.sin(a), Math.cos(a)]]
const rotY = (a) => [[Math.cos(a), 0, -Math.sin(a)], [0, 1, 0], [Math.sin(a), 0, Math.cos(a)]]
const rotZ = (a) => [[Math.cos(a), Math.sin(a), 0], [-Math.sin(a), Math.cos(a), 0], [0, 0, 1]]
const times = (...ms) => ms.reduce((a, b) => b.map((c) => apply(a, c)))
const at = (values, t) => { const i = Math.min(values.length - 2, Math.max(0, Math.floor(t))); return values[i] + (values[i + 1] - values[i]) * (t - i) }
const average = (rows) => rows[0].map((_, i) => rows.reduce((sum, row) => sum + row[i], 0) / rows.length)
const mean = (a) => a.reduce((x, y) => x + y, 0) / a.length

/** Per-frame channels of one capture, in degrees and Seeker metres. `m` = -1 reads the capture in a mirror. */
function channels(motion, upright, m) {
  const { names: n, frames, hips, feet } = motion
  const near = m > 0 ? 'Left' : 'Right', far = m > 0 ? 'Right' : 'Left'
  const flip = (v) => [v[0] * m, v[1], v[2]]
  const first = frames[0].at
  const leg = mean(['Left', 'Right'].map((s) => len(sub(first[n[`${s}UpLeg`]], first[n[`${s}Leg`]])) + len(sub(first[n[`${s}Leg`]], first[n[`${s}Foot`]]))))
  const scale = LEG / leg, ankle = mean(feet.map((f) => f.ankleHeight))
  const out = Object.fromEntries(['x', 'y', 'z', 'pelvisPitch', 'pelvisTwist', 'pelvisRoll', 'chestPitch', 'chestTwist', 'chestRoll', 'armX', 'armY', 'armZ', 'fore'].map((k) => [k, []]))
  const root = n.Hips
  frames.forEach((f, i) => {
    const p = (k) => flip(f.at[n[k]])
    // Right-pointing lines across the hips and shoulders. Mirroring swaps the sides back.
    const hipLine = m > 0 ? sub(p('RightUpLeg'), p('LeftUpLeg')) : sub(p('LeftUpLeg'), p('RightUpLeg'))
    const shoulderLine = m > 0 ? sub(p('RightArm'), p('LeftArm')) : sub(p('LeftArm'), p('RightArm'))
    const twist = (v) => Math.atan2(-v[2], v[0]), roll = (v) => Math.atan2(v[1], Math.hypot(v[0], v[2]))
    const middle = flip(hips[i]), spine = sub(p('Neck'), middle)
    const lean = Math.atan2(-spine[2], spine[1]) - upright / DEG
    out.x.push(middle[0] * scale); out.y.push(ANKLE + (middle[1] - ankle) * scale - HIP_JOINT); out.z.push(middle[2] * scale)
    // Pelvic tilt comes from the root's own forward axis; its constant offset is removed later.
    const fwd = f.rotation[root][2]
    out.pelvisPitch.push(-Math.atan2(-fwd[1], Math.hypot(fwd[0], fwd[2])) * -DEG)
    out.pelvisTwist.push(twist(hipLine) * DEG); out.pelvisRoll.push(roll(hipLine) * DEG)
    out.chestPitch.push(-lean * DEG); out.chestTwist.push(twist(shoulderLine) * DEG); out.chestRoll.push(roll(shoulderLine) * DEG)
    // Arm in the chest's frame, solved for the Seeker's Z-X-Y shoulder and single elbow hinge.
    const chest = transpose(times(rotZ(roll(shoulderLine)), rotX(-lean), rotY(twist(shoulderLine))))
    const upper = apply(chest, unit(sub(p(`${near}ForeArm`), p(`${near}Arm`)))), lower = apply(chest, unit(sub(p(`${near}Hand`), p(`${near}ForeArm`))))
    const x = Math.asin(Math.max(-1, Math.min(1, -upper[2]))), z = Math.atan2(upper[0], -upper[1])
    const local = apply(transpose(times(rotZ(z), rotX(x))), lower)
    out.armX.push(x * DEG); out.armZ.push(z * DEG)
    out.fore.push(Math.acos(Math.max(-1, Math.min(1, dot(upper, lower)))) * DEG)
    out.armY.push(Math.atan2(-local[0], -local[2]) * DEG)
  })
  const foot = feet[m > 0 ? 0 : 1], other = feet[m > 0 ? 1 : 0]
  const scaled = (points, k) => points.map((q) => q[k] * (k === 0 ? m : 1) * scale)
  return {
    body: out, contacts: foot.contacts, opposite: other.contacts, scale,
    ankleX: scaled(foot.ankle, 0), ankleZ: scaled(foot.ankle, 2), ankleY: foot.ankle.map((q) => ANKLE + (q[1] - foot.ankleHeight) * scale),
    ballZ: scaled(foot.ball, 2), ballX: scaled(foot.ball, 0), pitch: foot.pitch.map((v) => v * DEG), far,
  }
}

/** Every complete left and mirrored right stride in some captures, resampled. */
function stridesOf(files, upright) {
  const strides = []
  for (const file of files) {
    const motion = analyse(readBvh(readFileSync(join(folder, `${file}.bvh`), 'utf8')))
    for (const side of [1, -1]) {
      const c = channels(motion, upright, side)
      const usable = c.contacts.filter(([a]) => a > 2)
      for (let i = 1; i < usable.length; i++) {
        const [start, off] = usable[i - 1], end = usable[i][0]
        const across = c.opposite.map(([a]) => a).find((a) => a > start + 4 && a < end - 4)
        if (across === undefined) continue
        strides.push({ file, side, c, start, off: off + 1, end, across })
      }
    }
  }
  const rows = strides.map((s) => {
    const { c, start, end, across, off } = s, span = end - start
    // Opposite touchdown sits on the half cycle, so both contacts are exact after blending.
    const time = (p) => (p < 0.5 ? start + (across - start) * p * 2 : across + (end - across) * (p - 0.5) * 2)
    const body = Object.entries(c.body).map(([key, raw]) => {
      const values = smoothed(raw, key.startsWith('arm') || key === 'fore' ? 2.5 : 2)
      const travels = key === 'z' || key === 'x'
      const samples = Array.from({ length: BODY }, (_, i) => {
        const p = i / BODY, t = time(p)
        const steady = travels ? values[start] + ((values[end] - values[start]) * (t - start)) / span : 0
        // Spread what is left between the two ends, so the loop closes.
        return at(values, t) - steady - (travels ? 0 : (values[end] - values[start]) * (p - 0.5))
      })
      const centre = travels || key === 'pelvisPitch' ? mean(samples) : 0
      return samples.map((v) => v - centre)
    })
    // Drift across the capture volume is removed from side-to-side foot placement too.
    const middleX = (t) => c.body.x[start] + ((c.body.x[end] - c.body.x[start]) * (t - start)) / span
    const hipMean = mean(Array.from({ length: BODY }, (_, i) => at(c.body.x, start + (span * i) / BODY) - middleX(start + (span * i) / BODY)))
    const pelvisZ = (t) => c.body.z[start] + ((c.body.z[end] - c.body.z[start]) * (t - start)) / span
    const hipMeanZ = mean(Array.from({ length: BODY }, (_, i) => at(c.body.z, start + (span * i) / BODY) - pelvisZ(start + (span * i) / BODY)))
    const quiet = Math.round(start + (off - start) * 0.4)
    const pitch = smoothed(c.pitch, 1.5), height = smoothed(c.ankleY, 1.5), along = smoothed(c.ankleZ, 1.5)
    const stance = Array.from({ length: STANCE + 1 }, (_, i) => at(pitch, start + ((off - start) * i) / STANCE))
    const swing = (pick) => Array.from({ length: SWING + 1 }, (_, i) => pick(off + ((end - off) * i) / SWING))
    return {
      body, stance,
      width: -(c.ballX[quiet] - middleX(quiet) - hipMean),
      // Where the planted ball sits ahead of the travelling body at touchdown.
      reach: -(c.ballZ[quiet] - pelvisZ(start) - hipMeanZ),
      pitch: swing((t) => at(pitch, t)),
      lift: swing((t) => at(height, t)),
      progress: swing((t) => (at(along, t) - at(along, off)) / (at(along, end) - at(along, off))),
      drift: swing((t) => -(at(c.ankleX, t) - middleX(t) - hipMean)),
    }
  })
  return { strides, rows }
}

function convert({ name, files, upright, rise, arms, stretch }) {
  const own = stridesOf(files, upright), strides = own.strides
  if (strides.length < 2) throw new Error(`${name}: too few strides`)
  const seconds = mean(strides.map((s) => (s.end - s.start) / RATE))
  const duty = mean(strides.map((s) => (s.off - s.start) / (s.end - s.start)))
  const speed = mean(strides.map((s) => ((s.c.body.z[s.start] - s.c.body.z[s.end]) / (s.end - s.start)) * RATE))

  const rows = own.rows
  const merge = (key) => average(rows.map((r) => r[key]))
  const body = rows[0].body.map((_, k) => average(rows.map((r) => r.body[k])))
  const width = mean(rows.map((r) => r.width))
  const clip = {
    name, strides: strides.length, sources: files, speed, seconds, duty, width, reach: mean(rows.map((r) => r.reach)), body,
    stance: merge('stance'), pitch: merge('pitch'), lift: merge('lift'), progress: merge('progress'), drift: merge('drift'),
  }
  // Swing starts and ends in the pose contact leaves and expects; drift is only the detour between two prints.
  const ends = (row, from, to) => row.map((v, i) => { const t = i / SWING; return v + (from - row[0]) * (1 - t) ** 3 + (to - row[SWING]) * t ** 3 })
  clip.pitch = ends(clip.pitch, clip.stance[STANCE], clip.stance[0])
  clip.drift = clip.drift.map((v, i) => v - clip.drift[0] - ((clip.drift[SWING] - clip.drift[0]) * i) / SWING)
  const channel = Object.keys(strides[0].c.body)
  if (arms) {
    // One vote per capture file, this gait's own included.
    const votes = [...files.map((file) => own.rows.filter((_, i) => strides[i].file === file)), ...Object.entries(arms).map(([file, stand]) => stridesOf([file], stand).rows)].filter((v) => v.length)
    channel.forEach((key, k) => { if (key.startsWith('arm') || key === 'fore') body[k] = average(votes.map((v) => average(v.map((row) => row.body[k])))) })
  }
  if (rise) { const k = channel.indexOf('y'), low = Math.min(...body[k]); body[k] = body[k].map((v) => low + (v - low) * rise) }
  // Half-cycle antisymmetry for the trunk: one side's stride mirrored must be the other's.
  const names = Object.keys(strides[0].c.body)
  names.forEach((key, k) => {
    if (key.startsWith('arm') || key === 'fore') return
    const odd = key === 'x' || key.endsWith('Twist') || key.endsWith('Roll'), row = body[k]
    body[k] = row.map((v, i) => (v + (odd ? -1 : 1) * row[(i + BODY / 2) % BODY]) / 2)
  })
  clip.measured = { speed, seconds, duty }
  if (stretch) {
    const row = (key) => names.indexOf(key)
    const about = (key, k, to = k) => { const c = mean(body[row(key)]); body[row(key)] = body[row(key)].map((v) => c * to + (v - c) * k) }
    about('chestPitch', 1, stretch.lean)
    about('y', stretch.bob, stretch.height)
    // Faster running folds the trailing leg tighter and drives the knee higher on the way through.
    clip.lift = clip.lift.map((v, i) => ANKLE + (v - ANKLE) * stretch.lift + stretch.drive * Math.sin(Math.PI * Math.min(1, i / SWING) ** 1.6) ** 2)
    // A longer flight covers more ground, but the leg swings through the same arc under the body.
    const keep = (speed * seconds) / (stretch.speed * stretch.seconds)
    clip.progress = clip.progress.map((v, i) => { const q = i / SWING, inner = Math.min(1, q / 0.2, (1 - q) / 0.15); return q - (q - v) * (1 + (keep - 1) * inner * inner * (3 - 2 * inner)) })
    // Same share of the contact ahead of the body, over the longer contact of the faster stride.
    clip.reach *= stretch.reach
    Object.assign(clip, { speed: stretch.speed, seconds: stretch.seconds, duty: stretch.duty })
  }
  return { clip, names }
}

const results = CLIPS.map(convert)
const names = results[0].names
const whole = (values, k) => `[${values.map((v) => Math.round(v * k) + 0).join(', ')}]`
const metres = new Set(['x', 'y', 'z'])
const text = `// Generated by art/locomotion/convert.mjs. Do not edit: change the converter and run it again.
// Measured human motion. The data used in this project was obtained from mocap.cs.cmu.edu.
// The database was created with funding from NSF EIA-0196217. See art/locomotion/README.md.

/** One gait: lengths in millimetres, angles in tenths of a degree, all in the Seeker's proportions and axes. */
export interface GaitData {
  /** Ground speed in m/s, seconds per full cycle, and the share of it each foot spends planted. */
  speed: number; seconds: number; duty: number
  /** Ball of the foot at touchdown: ahead of the body and out from the centre line. */
  reach: number; width: number
  /** Loops of ${BODY} samples from the left foot's touchdown; the right foot lands on sample ${BODY / 2}. Arms follow the left side. */
  body: Readonly<Record<${names.map((k) => `'${k}'`).join(' | ')}, readonly number[]>>
  /** Foot pitch through contact, toe up positive: ${STANCE + 1} samples. */
  stance: readonly number[]
  /** From toe-off to touchdown, ${SWING + 1} samples: pitch, ankle height, thousandths of the way to the next print, sideways path. */
  pitch: readonly number[]; lift: readonly number[]; progress: readonly number[]; drift: readonly number[]
}

export const GAITS: readonly GaitData[] = [
${results.map(({ clip: c }) => `  { // ${c.name}: CMU ${c.sources.join(' and ')}, ${c.strides} strides averaged, measured at ${c.measured.speed.toFixed(2)} m/s, ${c.measured.seconds.toFixed(3)} s, duty ${c.measured.duty.toFixed(2)}
    speed: ${c.speed.toFixed(2)}, seconds: ${c.seconds.toFixed(3)}, duty: ${c.duty.toFixed(3)}, reach: ${Math.round(c.reach * 1000)}, width: ${Math.round(c.width * 1000)},
    body: {
${c.body.map((row, k) => `      ${names[k]}: ${whole(row, metres.has(names[k]) ? 1000 : 10)},`).join('\n')}
    },
    stance: ${whole(c.stance, 10)},
    pitch: ${whole(c.pitch, 10)},
    lift: ${whole(c.lift, 1000)},
    progress: ${whole(c.progress, 1000)},
    drift: ${whole(c.drift, 1000)},
  },`).join('\n')}
]
`
writeFileSync(output, text)
for (const { clip } of results) {
  const range = (k) => { const r = clip.body[names.indexOf(k)]; return `${k} ${Math.min(...r).toFixed(k.length < 2 ? 3 : 0)}..${Math.max(...r).toFixed(k.length < 2 ? 3 : 0)}` }
  console.log(`${clip.name}: ${clip.strides} strides, ${clip.measured.speed.toFixed(2)} m/s, ${clip.measured.seconds.toFixed(3)} s, duty ${clip.measured.duty.toFixed(2)}, reach ${clip.reach.toFixed(3)}, width ${clip.width.toFixed(3)}\n  ${names.map(range).join(', ')}`)
}
