import type { CombatIntent } from './types'

/** Preserve the viewing direction even after the camera has made many turns. */
export function wrapCombatAngle(angle: number): number {
  if (!Number.isFinite(angle)) return 0
  if (angle >= -Math.PI && angle < Math.PI) return angle
  const yaw = Math.atan2(Math.sin(angle), Math.cos(angle))
  return yaw === Math.PI ? -Math.PI : yaw
}

/** A fresh copy of the four validated fields shared by solo and online combat. */
export function canonicalCombatIntent({ seq, kind, yaw, pitch }: CombatIntent): CombatIntent {
  const halfPi = Math.PI / 2
  return {
    seq,
    kind,
    yaw: wrapCombatAngle(yaw),
    pitch: pitch === 0 ? 0 : Math.max(-halfPi, Math.min(halfPi, pitch)),
  }
}
