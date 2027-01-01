// Minimal BVH reader, forward kinematics and gait-event detection. No dependencies.

/** Metres per length unit in the CMU skeletons: lengths are inches divided by 0.45. */
export const UNIT = 0.0254 / 0.45
export const RATE = 120

export const sub = (a, b) => [a[0] - b[0], a[1] - b[1], a[2] - b[2]]
export const add = (a, b) => [a[0] + b[0], a[1] + b[1], a[2] + b[2]]
export const mul = (a, k) => [a[0] * k, a[1] * k, a[2] * k]
export const dot = (a, b) => a[0] * b[0] + a[1] * b[1] + a[2] * b[2]
export const cross = (a, b) => [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]]
export const len = (a) => Math.hypot(a[0], a[1], a[2])
export const unit = (a) => mul(a, 1 / (len(a) || 1))
/** 3x3 matrices are arrays of three columns. */
export const apply = (m, v) => [0, 1, 2].map((i) => m[0][i] * v[0] + m[1][i] * v[1] + m[2][i] * v[2])
export const matmul = (a, b) => b.map((column) => apply(a, column))
export const transpose = (m) => [0, 1, 2].map((i) => [m[0][i], m[1][i], m[2][i]])
const axisRotation = (axis, degrees) => {
  const a = (degrees * Math.PI) / 180, c = Math.cos(a), s = Math.sin(a)
  if (axis === 'X') return [[1, 0, 0], [0, c, s], [0, -s, c]]
  if (axis === 'Y') return [[c, 0, -s], [0, 1, 0], [s, 0, c]]
  return [[c, s, 0], [-s, c, 0], [0, 0, 1]]
}

/** Joint positions in metres and world rotations for every captured frame. The added T-pose frame is dropped. */
export function readBvh(text) {
  const words = text.split(/\s+/).filter(Boolean)
  const joints = [], stack = []
  let i = 0
  for (; words[i] !== 'MOTION'; i++) {
    const word = words[i]
    if (word === 'ROOT' || word === 'JOINT') {
      joints.push({ name: words[++i], parent: stack.at(-1) ?? -1, offset: [0, 0, 0], channels: [] })
      stack.push(joints.length - 1)
    } else if (word === 'End') {
      joints.push({ name: `${joints[stack.at(-1)].name}End`, parent: stack.at(-1), offset: [0, 0, 0], channels: [] })
      stack.push(joints.length - 1)
      i++
    } else if (word === 'OFFSET') {
      joints[stack.at(-1)].offset = [1, 2, 3].map((k) => Number(words[i + k]) * UNIT)
      i += 3
    } else if (word === 'CHANNELS') {
      const n = Number(words[i + 1])
      joints[stack.at(-1)].channels = words.slice(i + 2, i + 2 + n)
      i += 1 + n
    } else if (word === '}') stack.pop()
  }
  const count = Number(words[i + 2])
  i += 6 // MOTION Frames: n Frame Time: t
  const names = Object.fromEntries(joints.map((joint, k) => [joint.name, k]))
  const frames = []
  for (let f = 0; f < count; f++) {
    const at = [], rotation = []
    for (const [k, joint] of joints.entries()) {
      let offset = joint.offset, local = [[1, 0, 0], [0, 1, 0], [0, 0, 1]]
      for (const channel of joint.channels) {
        const value = Number(words[i++])
        if (channel.endsWith('position')) offset = add(offset, 'XYZ'.split('').map((axis) => (axis === channel[0] ? value * UNIT : 0)))
        else local = matmul(local, axisRotation(channel[0], value))
      }
      const up = joint.parent
      at[k] = up < 0 ? offset : add(at[up], apply(rotation[up], offset))
      rotation[k] = up < 0 ? local : matmul(rotation[up], local)
    }
    if (f > 0) frames.push({ at, rotation })
  }
  if (frames.some((frame) => frame.at.flat().some((v) => !Number.isFinite(v)))) throw new Error('Bad BVH sample')
  return { joints, names, frames }
}

/** Zero-phase Gaussian smoothing; `sigma` in frames. */
export function smoothed(values, sigma) {
  const reach = Math.ceil(sigma * 3)
  return values.map((_, i) => {
    let sum = 0, weight = 0
    for (let k = -reach; k <= reach; k++) {
      const j = i + k
      if (j < 0 || j >= values.length) continue
      const w = Math.exp(-0.5 * (k / sigma) ** 2)
      sum += values[j] * w; weight += w
    }
    return sum / weight
  })
}

/**
 * Turns a capture to face -Z with +X to its right, like the Seeker, and finds each foot's contacts.
 * A foot is down while the lowest point of its sole is near its own floor level and nearly still.
 */
export function analyse(motion) {
  const { names: n, frames } = motion
  const last = frames.length - 1
  const hips = frames.map((f) => mul(add(f.at[n.LeftUpLeg], f.at[n.RightUpLeg]), 0.5))
  const travel = sub(hips[last], hips[0]), distance = Math.hypot(travel[0], travel[2])
  const heading = [travel[0] / distance, 0, travel[2] / distance]
  // World to travel frame: right, up, back.
  const back = mul(heading, -1), right = cross([0, 1, 0], back)
  const toTravel = transpose([right, [0, 1, 0], back])
  const place = (v) => apply(toTravel, v)
  const turned = frames.map((f) => ({ at: f.at.map(place), rotation: f.rotation.map((m) => matmul(toTravel, m)) }))

  const feet = ['Left', 'Right'].map((side) => {
    const ankle = turned.map((f) => f.at[n[`${side}Foot`]])
    const ball = turned.map((f) => f.at[n[`${side}ToeBase`]])
    const tip = turned.map((f) => f.at[n[`${side}ToeBaseEnd`]])
    const speedOf = (points) => points.map((_, i) => {
      const a = points[Math.max(0, i - 2)], b = points[Math.min(last, i + 2)]
      return (len(sub(b, a)) * RATE) / (Math.min(last, i + 2) - Math.max(0, i - 2))
    })
    // Flat-foot reference: the frames where the whole foot is stillest.
    const ankleSpeed = speedOf(ankle), ballSpeedRaw = speedOf(ball)
    const still = ankleSpeed.map((v, i) => [v + ballSpeedRaw[i], i])
      .sort((a, b) => a[0] - b[0]).slice(0, Math.max(4, Math.round(frames.length * 0.03))).map(([, i]) => i)
    const mean = (pick) => still.reduce((sum, i) => sum + pick(i), 0) / still.length
    const ankleHeight = mean((i) => ankle[i][1]), ballHeight = mean((i) => ball[i][1])
    const pitchOf = (i) => { const d = sub(ball[i], ankle[i]); return Math.atan2(d[1], Math.hypot(d[0], d[2])) }
    const flat = mean(pitchOf)
    // Heel: behind and below the ankle, carried rigidly by the foot.
    const heelLocal = still.map((i) => apply(transpose(turned[i].rotation[n[`${side}Foot`]]), [0, -ankleHeight, 0.045]))
      .reduce(add, [0, 0, 0]).map((v) => v / still.length)
    const heel = turned.map((f, i) => add(ankle[i], apply(f.rotation[n[`${side}Foot`]], heelLocal)))
    const ballDrop = ball.map((p) => [p[0], p[1] - ballHeight, p[2]])
    return { ankle, ball: ballDrop, heel, tip, pitch: turned.map((_, i) => pitchOf(i) - flat), ankleHeight, heelSpeed: speedOf(heel), ballSpeed: speedOf(ballDrop) }
  })

  const speed = (distance / last) * RATE
  for (const foot of feet) {
    const limit = Math.max(0.45, speed * 0.35)
    const down = turned.map((_, i) => (foot.heel[i][1] < 0.03 && foot.heelSpeed[i] < limit) || (foot.ball[i][1] < 0.04 && foot.ballSpeed[i] < limit))
    // Close dropouts shorter than 40 ms, then discard contacts shorter than 60 ms.
    const runs = []
    down.forEach((v, i) => { if (v && !down[i - 1]) runs.push([i, i]); if (v) runs.at(-1)[1] = i })
    const joined = []
    for (const run of runs) if (joined.length && run[0] - joined.at(-1)[1] < 6) joined.at(-1)[1] = run[1]; else joined.push(run)
    // Trim to the frames where the sole really holds its print: that is what the game plants.
    foot.contacts = joined.filter(([a, b]) => b - a > 6).map(([a, b]) => {
      const mid = Math.round(a + (b - a) * 0.45), held = (points, i) => len(sub(points[i], points[mid])) < 0.03
      let start = mid, end = mid
      while (start > a && (held(foot.ball, start - 1) || held(foot.heel, start - 1))) start--
      while (end < b && held(foot.ball, end + 1)) end++
      return [start, end]
    })
  }
  return { ...motion, frames: turned, hips: hips.map(place), feet, speed }
}
