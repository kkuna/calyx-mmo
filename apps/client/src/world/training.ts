import * as THREE from 'three'
import { groundHeight, SPAWN, TRAINING } from '@calyx/shared'
import type { CombatFrame } from '@calyx/shared'
import { Automaton } from './training/automaton'
import { Cues } from './training/cues'
import { Motion } from './training/motion'

export interface Range {
  /**
   * Call every rendered frame with the latest combat frame, and with `dt` 0 as each new one arrives.
   * Null leaves the automaton idling at its post. Allocation-free between events.
   */
  update(dt: number, frame: CombatFrame | null): void
  dispose(): void
}

/** The automaton watches the trail from the spawn knoll, as its hit volumes do. */
const FACING = Math.atan2(SPAWN.x - TRAINING.x, SPAWN.z - TRAINING.z)
const MAX_DT = 0.1

/** The practice ground beside the trail: a Seeker-built sparring automaton and everything it provokes. */
export function createRange(scene: THREE.Scene): Range {
  const root = new THREE.Group(), c = Math.cos(FACING), s = Math.sin(FACING)
  root.name = 'practice-range'
  root.position.set(TRAINING.x, TRAINING.y, TRAINING.z)
  root.rotation.y = FACING
  const ground = (x: number, z: number): number => groundHeight(TRAINING.x + x * c + z * s, TRAINING.z - x * s + z * c) - TRAINING.y
  const motion = new Motion(), machine = new Automaton(ground, motion)
  root.add(machine.mesh)
  scene.add(root)
  root.updateMatrixWorld(true)
  const cues = new Cues(scene, root, machine.rig, motion)
  let seen = NaN, quiet = true, disposed = false

  return {
    update(rawDt, frame) {
      if (disposed) return
      const dt = Number.isFinite(rawDt) ? Math.min(MAX_DT, Math.max(0, rawDt)) : 0
      if (!frame) {
        if (!quiet) { motion.sync(null); seen = NaN; quiet = true }
      } else if (frame.tick !== seen) {
        // A far earlier tick means another world: solo to shared, or a restarted room.
        if (quiet || frame.tick < seen - 40) cues.forget()
        quiet = false
        // Late duplicates may still carry an unseen event, but never an older target.
        if (!(frame.tick < seen && frame.tick >= seen - 40)) { seen = frame.tick; motion.sync(frame.target) }
        for (const event of frame.events) cues.play(event)
      }
      motion.update(dt)
      machine.update(motion, dt)
      cues.update(dt)
    },
    dispose() {
      if (disposed) return
      disposed = true
      cues.dispose()
      machine.dispose()
      root.removeFromParent()
    },
  }
}
