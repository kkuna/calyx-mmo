import { JOG_SPEED, WALK_SPEED, type MoveInput } from '@calyx/shared'
import type { Settings } from '../ui/types'

const PITCH_AT_SPAWN = -7 * Math.PI / 180
const LOOK_SPEED = 0.0023
const bindings = new Set([
  'KeyW', 'KeyA', 'KeyS', 'KeyD', 'KeyX', 'KeyE', 'Space', 'ShiftLeft', 'ShiftRight',
  'ArrowLeft', 'ArrowRight', 'ArrowUp', 'ArrowDown',
])

export class Controls {
  yaw = 0
  pitch = PITCH_AT_SPAWN
  private keys = new Set<string>()
  private jump = false
  private dodge = false
  private readonly input: MoveInput = {
    x: 0, z: 0, cameraYaw: 0, jump: false, dodge: false, sprint: false,
  }

  down(code: string, repeat = false) {
    if (!bindings.has(code)) return false
    if (repeat) return true
    if (!this.keys.has(code)) {
      if (code === 'KeyE') this.jump = true
      if (code === 'Space') this.dodge = true
      this.keys.add(code)
    }
    return true
  }

  up(code: string) {
    this.keys.delete(code)
  }

  look(dx: number, dy: number, settings: Settings) {
    const scale = LOOK_SPEED * settings.sensitivity
    this.yaw -= dx * scale
    this.pitch = Math.max(-1.22, Math.min(1.12,
      this.pitch + dy * scale * (settings.invertY ? 1 : -1)))
  }

  private axis(positive: string, negative: string) {
    return Number(this.keys.has(positive)) - Number(this.keys.has(negative))
  }

  /** Read once per physics tick. A press and release between two ticks still fires. */
  read(dt: number): MoveInput {
    this.yaw += this.axis('ArrowLeft', 'ArrowRight') * 2.1 * dt
    this.pitch = Math.max(-1.22, Math.min(1.12,
      this.pitch + this.axis('ArrowUp', 'ArrowDown') * 1.4 * dt))
    const right = this.axis('KeyD', 'KeyA')
    const forward = this.axis('KeyW', 'KeyS')
    // Feed the same analog intent to the simulation for straight and diagonal walks.
    this.input.sprint = this.keys.has('ShiftLeft') || this.keys.has('ShiftRight')
    const pace = !this.input.sprint && this.keys.has('KeyX') ? WALK_SPEED / JOG_SPEED : 1
    const magnitude = right && forward ? pace * Math.SQRT1_2 : pace
    const c = Math.cos(this.yaw) * magnitude
    const s = Math.sin(this.yaw) * magnitude
    this.input.x = right * c - forward * s
    this.input.z = -right * s - forward * c
    this.input.cameraYaw = this.yaw
    this.input.jump = this.jump
    this.input.dodge = this.dodge
    this.jump = this.dodge = false
    return this.input
  }

  clearActions() {
    this.jump = this.dodge = false
  }

  clear() {
    this.keys.clear()
    this.clearActions()
  }

  reset() {
    this.clear()
    this.yaw = 0
    this.pitch = PITCH_AT_SPAWN
  }
}
