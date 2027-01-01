import type { TargetState } from '@calyx/shared'

/** What the practice automaton is doing, as plain numbers. No scene graph, so tests can run a whole round. */

const clamp = (v: number, a: number, b: number): number => (v < a ? a : v > b ? b : v)
const ease = (t: number): number => t * t * (3 - 2 * t)
const damp = (from: number, to: number, rate: number, dt: number): number => from + (to - from) * (1 - Math.exp(-rate * dt))

/** Lever angles in radians above the horizontal. */
export const ARM_REST = -0.5, ARM_RAISED = 1.12, ARM_STRUCK = -1.3
/** The stones leave the top of their lift this long before they land. */
export const DROP_MS = 150
/** Furthest the trunk may lean while standing, which keeps the crown inside its hit volume. */
export const MAX_LEAN = 0.085

class Spring {
  value = 0
  speed = 0
  constructor(private readonly stiffness: number, private readonly damping: number, private readonly limit: number) {}
  step(dt: number, rest = 0): void {
    this.speed += ((rest - this.value) * this.stiffness - this.speed * this.damping) * dt
    this.value += this.speed * dt
    const edge = this.limit + Math.abs(rest)
    if (Math.abs(this.value) > edge) { this.value = Math.sign(this.value) * edge; this.speed *= -0.25 }
  }
  clear(): void { this.value = this.speed = 0 }
}

export class Motion {
  /** Trunk lean towards +Z and +X, twist about its post, and squat on the hip spring in metres. */
  readonly leanZ = new Spring(210, 11, MAX_LEAN)
  readonly leanX = new Spring(210, 11, MAX_LEAN)
  readonly twist = new Spring(95, 7.5, 0.5)
  readonly squat = new Spring(420, 17, 0.075)
  /** The crown rattles on its own neck, faster than the trunk. */
  readonly nodZ = new Spring(520, 15, 0.16)
  readonly nodX = new Spring(520, 15, 0.16)
  arm = ARM_REST
  /** Turns of the windlass, in radians. */
  reel = 0
  /** Petals: 0 shut, 1 flung wide. */
  open = 0.42
  /** Lamp: 1 at rest, higher when struck or angry, near 0 when it is spent. */
  lamp = 1
  /** 0 warm amber, 1 warning red. */
  anger = 0
  /** Old-world cell charge feeding the windlass. */
  cell = 0.5
  flash = 0
  frost = 0
  heat = 0
  /** 0 standing, 1 slumped over its hip. */
  slump = 0
  /** Milliseconds to impact, negative while quiet. */
  warning = -1
  /** Seconds since the last ground strike. */
  sinceStrike = 99
  private clock = 0
  private exposed = 0
  private spent = false
  private wake = 0

  /** Takes the authoritative target, or null for an untouched range. */
  sync(target: Readonly<TargetState> | null): void {
    if (!target) { this.warning = -1; this.exposed = 0; this.spent = false; return }
    this.warning = target.hp > 0 && target.warningMs >= 0 ? target.warningMs : -1
    this.exposed = Math.max(0, target.exposedMs)
    this.spent = target.hp <= 0
    this.wake = this.spent ? clamp(1 - target.respawnMs / 1100, 0, 1) : 1
  }

  /** A blow travelling along (x, z) in the machine's own frame. Power 1 is an ordinary arrow. */
  hit(x: number, z: number, power: number, weak: boolean): void {
    const k = Math.min(2.6, power), d = Math.hypot(x, z) || 1
    this.leanX.speed += x / d * 0.85 * k
    this.leanZ.speed += z / d * 0.85 * k
    this.twist.speed += (x / d * 1.6 + 0.5) * k * (weak ? 0.5 : 1)
    this.squat.speed -= 0.34 * k
    this.nodX.speed += x / d * (weak ? 3.4 : 1.3) * k
    this.nodZ.speed += z / d * (weak ? 3.4 : 1.3) * k
    this.flash = Math.min(1, this.flash + (weak ? 1 : 0.45))
    if (weak) this.open = Math.min(1.15, this.open + 0.5)
  }

  strike(): void {
    this.sinceStrike = 0
    this.arm = ARM_STRUCK
    this.warning = -1
    this.squat.speed -= 1.5
  }

  update(dt: number): void {
    this.clock += dt
    this.sinceStrike += dt
    if (this.warning >= 0) this.warning = Math.max(0, this.warning - dt * 1000)
    const before = this.arm, winding = this.warning >= 0 && !this.spent
    if (this.spent) {
      // The ratchet lets go: levers drop, then haul themselves level again just before it wakes.
      this.arm = damp(this.arm, -1.25 + (1.25 + ARM_REST) * ease(this.wake), 7, dt)
    } else if (winding) {
      const left = this.warning
      if (left > DROP_MS) {
        // Hauled up in pawl-clicks, then held shaking at the top.
        const k = clamp(1 - (left - 380) / 770, 0, 1), notch = (Math.floor(k * 7) + ease(clamp(k * 7 % 1 * 1.7, 0, 1))) / 7
        const top = ARM_REST + (ARM_RAISED - ARM_REST) * Math.min(1, notch) + (k >= 1 ? Math.sin(this.clock * 74) * 0.014 : 0)
        this.arm = damp(this.arm, top, 26, dt)
      } else {
        const t = 1 - left / DROP_MS
        this.arm = Math.min(this.arm, ARM_RAISED + (ARM_STRUCK - ARM_RAISED) * t * t)
      }
    } else if (this.sinceStrike > 0.16) this.arm = damp(this.arm, ARM_REST + Math.sin(this.clock * 0.9) * 0.018, 3.4, dt)
    this.reel += (this.arm - before) * 5.2 + dt * 0.12

    const angry = winding ? 0.45 + 0.55 * clamp(1 - this.warning / 1150, 0, 1) : 0
    this.anger = damp(this.anger, angry, winding ? 16 : 5, dt)
    this.cell = damp(this.cell, this.spent ? 0.08 + 0.9 * this.wake : winding ? 1.7 : 0.55, 6, dt)
    this.slump = damp(this.slump, this.spent ? 1 - ease(this.wake) : 0, this.spent ? 5.5 : 9, dt)
    const wide = this.spent ? 0.05 + 0.35 * this.wake : this.exposed > 0 ? 1 : 0.42 + Math.sin(this.clock * 1.15) * 0.035 - this.anger * 0.16
    this.open = damp(this.open, wide, this.exposed > 0 ? 11 : 6, dt)
    const lit = this.spent ? 0.04 + this.wake * 0.7 : 1 + (this.exposed > 0 ? 0.65 : 0) + this.anger * (0.35 + 0.3 * Math.sin(this.clock * 26))
    this.lamp = damp(this.lamp, lit, 12, dt)
    this.flash *= Math.exp(-dt * 11)
    this.frost = Math.max(0, this.frost - dt / 4.5)
    this.heat = Math.max(0, this.heat - dt / 3.2)

    // Springs run in short steps, so a slow frame cannot throw the trunk about.
    for (let left = dt; left > 1e-6; left -= 1 / 120) {
      const h = Math.min(left, 1 / 120)
      this.leanX.step(h); this.leanZ.step(h); this.twist.step(h, Math.sin(this.clock * 0.37) * 0.06)
      this.squat.step(h, this.anger * 0.03); this.nodX.step(h); this.nodZ.step(h)
    }
  }

  /** Back on its feet with nothing left over from the last round. */
  reset(): void {
    this.leanX.clear(); this.leanZ.clear(); this.twist.clear(); this.squat.clear(); this.nodX.clear(); this.nodZ.clear()
    this.frost = this.heat = this.flash = this.exposed = 0
    this.warning = -1
    this.spent = false
    this.sinceStrike = 99
  }
}
