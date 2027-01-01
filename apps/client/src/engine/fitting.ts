import type { ArenaLayout, MovementState } from '@calyx/shared'

export type Outfit = Readonly<{ crown: boolean; guards: boolean }>
const TRAVELER: Outfit = { crown: false, guards: false }

/** This run's cosmetic choices. A fitting never changes the simulation or grants items. */
export class Fitting {
  worn = TRAVELER
  preview: Outfit | null = null
  cameraYaw = 0
  private turn = 0
  private target = 0
  private readonly workshop: ArenaLayout['waystation']
  private readonly c: number
  private readonly s: number

  constructor(workshop: ArenaLayout['waystation']) {
    this.workshop = workshop
    this.c = Math.cos(workshop.yaw)
    this.s = Math.sin(workshop.yaw)
  }

  available(state: MovementState) {
    if (!state.grounded || state.roll >= 0 || Math.abs(state.y - this.workshop.y) > 0.12) return false
    const dx = state.x - this.workshop.x, dz = state.z - this.workshop.z
    const u = this.c * dx - this.s * dz, v = this.s * dx + this.c * dz
    return u > -1.65 && u < 0.9 && v > -1.25 && v < 0.93
  }

  open(state: MovementState) {
    if (this.preview || !this.available(state)) return false
    this.preview = this.worn
    // Look in through the open side of the shade. Account for the shoulder offset
    // so neither entrance post comes between the camera and the outfit.
    const dx = state.x - this.workshop.x, dz = state.z - this.workshop.z
    const u = this.c * dx - this.s * dz, v = this.s * dx + this.c * dz
    this.cameraYaw = this.workshop.yaw - Math.PI / 2 - Math.atan2(v + 0.47, u + 2.8)
    this.turn = this.target = this.cameraYaw + Math.PI - 0.25
    return true
  }

  rotate(direction: -1 | 1) {
    if (this.preview) this.target += direction * Math.PI / 4
  }

  facing(dt: number) {
    this.turn += (this.target - this.turn) * (1 - Math.exp(-15 * dt))
    return this.turn
  }

  close(keep: boolean) {
    if (keep && this.preview) this.worn = this.preview
    this.preview = null
    return this.worn
  }

  reset() {
    this.worn = TRAVELER
    this.preview = null
  }
}
