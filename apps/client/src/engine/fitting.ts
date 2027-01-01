import type { ArenaLayout, MovementState } from '@calyx/shared'
import type { Lens, ViewPose } from './view/cameraRig'
import { Glide } from './view/glide'

export type Outfit = Readonly<{ crown: boolean; guards: boolean }>
export type FittingView = 'outfit' | 'face' | 'guards'

const TRAVELER: Outfit = { crown: false, guards: false }
const PITCH = -0.105
/** Nearly level with the eyes, so the crown stands clear behind the brow. */
const FACE_PITCH = -0.035
const FACE_FOV = 15.2
const GUARDS_FOV = 19
/** The close views need this much width beside the panel, as a share of the window height. */
const ROOM = 1.1
/** Swinging further than this to reach the loom is more dizzying than a clean cut. */
const WIDEST_SWING = 1.5
const TURN = Math.PI * 2
const wrap = (angle: number) => Math.atan2(Math.sin(angle), Math.cos(angle))

/** This run's cosmetic choices. A fitting never changes the simulation or grants items. */
export class Fitting {
  worn = TRAVELER
  preview: Outfit | null = null
  view: FittingView = 'outfit'
  cameraYaw = 0
  /** Where the body faces on screen. */
  facing = 0
  private target = 0
  // Angles are offsets from the live controls and body, so opening and closing both ease.
  private readonly swing = new Glide()
  private readonly tilt = new Glide()
  private readonly turn = new Glide(12)
  private glides = true
  private cut = false
  // Long portrait lenses: a face keeps its proportions and hardly shifts against the loom.
  private readonly lenses: Record<FittingView, Lens | null> = {
    outfit: null,
    face: { height: 1.69, distance: 2.7, fov: FACE_FOV, x: 0 },
    guards: { height: 1.06, distance: 2.7, fov: GUARDS_FOV, x: 0 },
  }
  private readonly workshop: ArenaLayout['waystation']
  private readonly c: number
  private readonly s: number

  constructor(workshop: ArenaLayout['waystation']) {
    this.workshop = workshop
    this.c = Math.cos(workshop.yaw)
    this.s = Math.sin(workshop.yaw)
    this.resize(1440, 900)
  }

  /** Centres the close views in the space left of the wardrobe panel. Widths match wardrobe.css. */
  resize(width: number, height: number) {
    if (width <= 0 || height <= 0) return
    const panel = Math.min(396, Math.max(360, width * 0.28)) + 32
    const x = -Math.min(0.5, panel / width)
    // Near-square windows leave a narrow space, so step the zoom back to fit the shoulders.
    const wider = Math.max(1, ROOM * height / (width * (1 + x)))
    const widen = (fov: number) => Math.atan(Math.tan(fov * Math.PI / 360) * wider) * 360 / Math.PI
    const { face, guards } = this.lenses
    if (face) Object.assign(face, { x, fov: widen(FACE_FOV) })
    if (guards) Object.assign(guards, { x, fov: widen(GUARDS_FOV) })
  }

  available(state: MovementState) {
    if (!state.grounded || state.roll >= 0 || state.speed >= 0.35 || Math.abs(state.y - this.workshop.y) > 0.12) return false
    const dx = state.x - this.workshop.x, dz = state.z - this.workshop.z
    const u = this.c * dx - this.s * dz, v = this.s * dx + this.c * dz
    return u > -1.65 && u < 0.9 && v > -1.25 && v < 0.93
  }

  /**
   * @param camera the camera's present pose.
   * @param clear whether it can orbit to an angle unobstructed. Otherwise the view cuts, both here
   *   and on closing, because a pillar in the way would jerk the lens in and fade the character.
   */
  open(state: MovementState, camera: ViewPose, clear: (yaw: number, pitch: number) => boolean) {
    if (this.preview || !this.available(state)) return false
    this.preview = { ...this.worn }
    this.view = 'outfit'
    // Look in through the open side of the shade. Account for the shoulder offset
    // so neither entrance post comes between the camera and the outfit.
    const dx = state.x - this.workshop.x, dz = state.z - this.workshop.z
    const u = this.c * dx - this.s * dz, v = this.s * dx + this.c * dz
    this.cameraYaw = this.workshop.yaw - Math.PI / 2 - Math.atan2(v + 0.47, u + 2.8)
    const arc = wrap(this.cameraYaw - camera.yaw)
    this.glides = Math.abs(arc) < WIDEST_SWING && clear(camera.yaw + arc, PITCH)
    this.cut = !this.glides
    // Turn the short way round from wherever the body faces now.
    const facing = state.yaw + this.turn.value
    this.target = facing + wrap(this.cameraYaw + Math.PI - 0.25 - facing)
    return true
  }

  rotate(direction: -1 | 1) {
    if (this.preview) this.target += direction * Math.PI / 4
  }

  inspect(view: FittingView) {
    if (this.preview) this.view = view
  }

  /**
   * Once per frame: points the camera and turns the body, given the player's own aim and heading.
   * Both are passed through unchanged once a closed fitting has eased out.
   */
  update(camera: ViewPose, yaw: number, pitch: number, heading: number, dt: number) {
    const step = this.cut ? Infinity : dt
    const from = yaw + this.swing.value
    const swing = this.preview ? this.swing.value + wrap(this.cameraYaw - from) : 0
    const tilt = this.preview ? (this.view === 'face' ? FACE_PITCH : PITCH) - pitch : 0
    camera.yaw = yaw + this.swing.to(swing, step)
    camera.pitch = pitch + this.tilt.to(tilt, step)
    camera.lens = this.preview && this.lenses[this.view]
    camera.cut = this.cut
    this.facing = heading + this.turn.to(this.preview ? this.target - heading : 0, step)
    this.cut = false
  }

  close(keep: boolean) {
    if (keep && this.preview) this.worn = { crown: this.preview.crown, guards: this.preview.guards }
    // Drop whole turns, so closing never unwinds them.
    if (this.preview) {
      this.turn.shift(-Math.round(this.turn.value / TURN) * TURN)
      this.cut = !this.glides
    }
    this.preview = null
    return this.worn
  }

  /** Updates the authoritative worn outfit without clobbering an active local preview. */
  sync(outfit: Outfit) {
    this.worn = { crown: outfit.crown, guards: outfit.guards }
    return this.preview ?? this.worn
  }

  reset() {
    this.worn = TRAVELER
    this.preview = null
    this.view = 'outfit'
    this.cut = true
  }
}
