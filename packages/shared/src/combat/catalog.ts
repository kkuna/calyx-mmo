import type { CombatAction, Weapon } from './types'
import weaponsData from '../content/weapons.json'

export interface SkillEntry {
  readonly name: string
  readonly action: CombatAction
  readonly cooldownMs: number
}

function toSkillEntries(
  skills: readonly { readonly name: string; readonly action: string; readonly cooldownMs: number }[],
): readonly SkillEntry[] {
  return Object.freeze(
    skills.map((skill) =>
      Object.freeze({
        name: skill.name,
        action: skill.action as CombatAction,
        cooldownMs: skill.cooldownMs,
      }),
    ),
  )
}

/** Ordered skill metadata (slots 1..4) per weapon, kept runtime-light for HUD imports. */
export const SKILLS: Record<Weapon, readonly SkillEntry[]> = Object.freeze({
  spear: toSkillEntries(weaponsData.weapons.spear.skills),
  bow: toSkillEntries(weaponsData.weapons.bow.skills),
})
