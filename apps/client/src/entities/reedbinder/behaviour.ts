import { clamp, lerp, makeRandom, smooth } from './forge'
import { neutral, SEAM, SHOULDER, TIP } from './rig'
import type { Pose } from './rig'

/** Seconds for one stitch: look, dip, weave, draw the thread through, move along the seam. */
const CYCLE = 11
const DIP = 1.9, BOTTOM = 3.1, RISE = 6.6, CLEAR = 8.3, SHAKE = 8.55
/** Places along the seam, visited there and back so the tines never jump. */
const STATIONS = [-0.3, -0.17, -0.02, 0.14, 0.29, 0.2, 0.06, -0.09, -0.22] as const
/** The machine looks up inside `NOTICE` metres of its bill and settles again past `FORGET`. */
const NOTICE = 6.4, FORGET = 8.4

const ALERT_LIFT = 0, ALERT_TURN = 1, ALERT_REACH = 2, GAZE = 3, BEARING = 4, NEAR = 5, TILT = 6, SPIN = 7, PITCH = 8, CLEARANCE = 9, EASED = 10
const SX = 0, SY = 1, SZ = 2, SPITCH = 3, SROLL = 4, SYAW = 5, SDANCER = 6, SWING_X = 7, SWING_Z = 8, TAIL = 9, SPRINGS = 10

/** Decides what the machine attends to and turns it into a pose. Plain numbers, no allocation. */
export class Behaviour {
  readonly pose: Pose = neutral()
  /** 0 at work, 1 watching. */
  attention = 0
  /** How hard the tines are working under water, 0..1. */
  effort = 0
  /** Rises to 1 as the machine flicks water from its bill. */
  flick = 0
  private phase = 0
  private station = 3
  private engaged = false
  private clock = 0
  private glance = 0
  private tilt = 0
  private servo = 0
  private nudgeX = 0
  private nudgeZ = 0
  private nudgeRoll = 0
  private nudgeYaw = 0
  private readonly value = new Float64Array(EASED)
  private readonly rate = new Float64Array(EASED)
  private readonly place = new Float64Array(SPRINGS)
  private readonly speed = new Float64Array(SPRINGS)
  private readonly random = makeRandom(0x71de)

  constructor() {
    this.value[GAZE] = -0.2
    this.value[PITCH] = 0.95
    this.value[SPIN] = 0.5
  }

  /** Critically damped approach that takes about `time` seconds. */
  private ease(i: number, target: number, time: number, dt: number): number {
    const w = 2 / time, x = w * dt, e = 1 / (1 + x + 0.48 * x * x + 0.235 * x * x * x)
    const d = this.value[i]! - target, t = (this.rate[i]! + w * d) * dt
    this.rate[i] = (this.rate[i]! - w * t) * e
    return this.value[i] = target + (d + t) * e
  }
  /** Slightly loose spring: the small overshoot reads as a servo finding its mark. */
  private spring(i: number, target: number, frequency: number, damping: number, dt: number): number {
    const k = frequency * frequency
    // Semi-implicit, so it stays stable at the longest step the caller allows.
    this.speed[i] = (this.speed[i]! + k * (target - this.place[i]!) * dt) / (1 + 2 * damping * frequency * dt)
    return this.place[i]! += this.speed[i]! * dt
  }

  /** Player position in root space; `top` is the height of their head above the water. */
  update(dt: number, playerX: number, playerZ: number, top: number): void {
    const { pose, value } = this
    const t = this.clock += dt
    const dx = playerX - SHOULDER.x, dz = playerZ - SHOULDER.z, away = Math.hypot(dx, dz)
    const near = Math.min(away, Math.hypot(playerX - SEAM.x, playerZ - SEAM.z))
    this.engaged = near < (this.engaged ? FORGET : NOTICE)
    const on = this.engaged ? 1 : 0, hurry = on ? lerp(0.5, 1, smooth(2, 5.5, near)) : 1
    // Waking, the bill leaves the water before it turns. Settling, it swings back first and then sinks.
    const lift = this.ease(ALERT_LIFT, on, on ? 0.42 * hurry : 1.7, dt)
    const turn = this.ease(ALERT_TURN, on, on ? 0.62 * hurry : 1.05, dt)
    const reach = this.ease(ALERT_REACH, on, on ? 0.72 * hurry : 1.15, dt)
    this.attention = lift

    // ---- work
    if (!this.engaged && lift < 0.35) this.phase += dt * (1 - lift)
    // Start a fresh stitch, but only once no part of the old one still shows in the pose.
    else if (Math.min(lift, turn, reach) > 0.998) this.phase = 0
    if (this.phase >= CYCLE) { this.phase -= CYCLE; this.station = (this.station + 1) % STATIONS.length }
    const p = this.phase, here = STATIONS[this.station]!, next = STATIONS[(this.station + 1) % STATIONS.length]!
    const down = smooth(DIP, BOTTOM, p), up = smooth(RISE, CLEAR, p)
    const weave = smooth(BOTTOM - 0.35, BOTTOM + 0.35, p) * (1 - smooth(RISE - 0.5, RISE + 0.1, p))
    const beat = (p - BOTTOM) / (RISE - BOTTOM) * Math.PI * 6
    const ready = smooth(DIP - 0.9, DIP - 0.25, p) * (1 - smooth(DIP - 0.2, DIP + 0.4, p))
    let tipY = lerp(lerp(0.27, -0.115, down), 0.47, up)
    tipY = lerp(tipY, 0.27, smooth(CLEAR + 0.9, CYCLE, p)) + ready * 0.05 - weave * 0.05 * Math.sin(beat) + 0.008 * Math.sin(t * 1.3) * (1 - weave)
    const look = (1 - down) * (1 - smooth(1.1, 1.8, p)), since = p - SHAKE
    const shake = since > 0 ? Math.sin(since * 41) * Math.exp(-since * 5.5) * smooth(0, 0.08, since) : 0
    this.flick = since > 0 && since < 0.5 ? 1 - since * 2 : 0
    this.effort = weave * (1 - lift)
    const tipX = SEAM.x + 0.022 * weave * Math.cos(beat) + 0.03 * look * Math.sin(p * 2.6)
    const tipZ = lerp(here, next, smooth(CLEAR, CYCLE - 0.5, p)) + 0.035 * look * Math.sin(p * 3.4) + 0.012 * weave * Math.sin(beat * 0.5)
    const workPitch = -1.47 + 0.05 * weave * Math.sin(beat + 0.8) + 0.16 * up * (1 - smooth(CLEAR + 0.6, CYCLE, p)) + 0.05 * look * Math.sin(p * 2.1)
    const side = Math.atan2(-(tipZ - SHOULDER.z), tipX - SHOULDER.x), flat = Math.cos(workPitch) * TIP
    const workX = tipX - Math.cos(side) * flat, workZ = tipZ + Math.sin(side) * flat, workY = tipY - Math.sin(workPitch) * TIP

    // ---- watch: the boom swings towards the visitor and the head finishes the turn
    const bearing = Math.atan2(-dz, dx), steady = this.engaged && away > 0.5
    const close = this.ease(NEAR, on * (1 - smooth(1.9, 4.2, near)), 0.45, dt)
    const swing = this.ease(BEARING, steady ? clamp(bearing * 0.72, -1.35, 1.35) : value[BEARING]!, 0.55, dt)
    const gaze = this.ease(GAZE, steady ? clamp(bearing - swing, -1.2, 1.2) : 0, 0.3, dt)
    if (t > this.glance) {
      this.glance = t + 1.3 + this.random() * 2.6
      this.tilt = (this.random() - 0.5) * 0.62
    }
    const tilt = this.ease(TILT, this.tilt, 0.24, dt)
    const stretch = lerp(1.02, 0.5, close), watchX = SHOULDER.x + Math.cos(swing) * stretch, watchZ = -Math.sin(swing) * stretch
    // Only someone close enough to touch pushes the head higher; distant hills do not.
    const level = lerp(2.42, 2.36, close), watchY = level + this.ease(CLEARANCE, on * close * clamp(top + 0.45 - level, 0, 0.5), 0.3, dt) + 0.018 * Math.sin(t * 1.15)
    const drop = Math.atan2(top - 0.2 - watchY, Math.max(1, away - stretch))
    const watchPitch = this.ease(PITCH, lerp(clamp(drop, -0.6, 0.3), 0.3, close), 0.35, dt)

    pose.jx = lerp(workX, watchX, reach)
    pose.jz = lerp(workZ, watchZ, reach)
    pose.jy = lerp(workY, watchY, lift)
    pose.neckPitch = lerp(-1.3 - 0.06 * up + 0.04 * weave * Math.sin(beat), lerp(0.92, 1.85, close), turn)
    pose.headPitch = lerp(workPitch, watchPitch, turn)
    pose.headYaw = gaze * turn
    pose.headRoll = (weave * 0.42 * Math.sin(beat * 0.5 + 0.6) + shake * 0.34) * (1 - turn) + tilt * turn
    pose.open = lerp(lerp(0.1 + 0.04 * look * Math.sin(p * 5), 0.045 + 0.05 * weave * (0.5 + 0.5 * Math.cos(beat * 2)), Math.max(down - up, 0)), 0.02 + 0.03 * Math.max(0, Math.sin(t * 0.9)) ** 6, turn)
    pose.shear = 0.013 * weave * Math.sin(beat * 2) * (1 - turn)

    // ---- balance: the chassis answers the boom and keeps making small corrections
    if (t > this.servo) {
      this.servo = t + 1.5 + this.random() * 2.3
      this.nudgeX = (this.random() - 0.5) * 0.022
      this.nudgeZ = (this.random() - 0.5) * 0.034
      this.nudgeRoll = (this.random() - 0.5) * 0.022
      this.nudgeYaw = (this.random() - 0.5) * 0.02
    }
    const load = (down - up) * (1 - lift), breath = Math.sin(t * 0.95)
    pose.x = this.spring(SX, this.nudgeX - (pose.jx - 1.3) * 0.05 + 0.012 * load * Math.sin(beat), 5.2, 0.5, dt)
    pose.y = this.spring(SY, 0.008 * breath - 0.034 * load + 0.022 * lift, 4.4, 0.6, dt)
    pose.z = this.spring(SZ, this.nudgeZ - pose.jz * 0.06, 4.8, 0.5, dt)
    pose.pitch = this.spring(SPITCH, -0.028 * load + 0.03 * lift + 0.005 * Math.sin(t * 0.7), 5, 0.55, dt)
    pose.roll = this.spring(SROLL, this.nudgeRoll - pose.jz * 0.035 + 0.004 * breath, 5.6, 0.5, dt)
    pose.yaw = this.spring(SYAW, this.nudgeYaw + swing * 0.05 * turn, 4.2, 0.6, dt)

    // ---- running gear
    const pull = up * (1 - smooth(CLEAR - 0.2, CLEAR + 0.9, p)) * (1 - lift)
    const spin = this.ease(SPIN, lerp(0.42 + 1.7 * pull + 0.35 * weave * (1 + Math.sin(beat)), 0.14, lift), 0.5, dt)
    pose.spool -= spin * dt
    if (pose.spool < -Math.PI * 2) pose.spool += Math.PI * 2
    pose.dancer = this.spring(SDANCER, 0.16 * pull - 0.07 * weave * Math.sin(beat) + 0.02 * Math.sin(t * 2.3), 9, 0.3, dt)
    const gust = 0.5 + 0.5 * Math.sin(t * 0.37) * Math.sin(t * 0.83 + 1)
    pose.swingZ = this.spring(SWING_Z, 0.05 + 0.13 * gust * Math.sin(t * 2.1) - this.speed[SX]! * 1.6, 7.5, 0.14, dt)
    pose.swingX = this.spring(SWING_X, 0.07 * gust * Math.sin(t * 1.7 + 2) + this.speed[SZ]! * 1.6, 7.1, 0.14, dt)
    pose.tailX = this.spring(TAIL, pose.swingX * 1.5 + 0.1 * gust * Math.sin(t * 3.3), 8.5, 0.2, dt)

    // ---- the mat rides the creek and gives under each stitch
    pose.matY = 0.016 + 0.006 * Math.sin(t * 1.25) - 0.01 * weave * (0.5 + 0.5 * Math.sin(beat)) * (1 - lift)
    pose.matPitch = 0.009 * Math.sin(t * 1.05 + 0.6) + 0.01 * weave * Math.sin(beat) * (1 - lift)
    pose.matRoll = 0.012 * Math.sin(t * 0.85 + 2)
  }
}
