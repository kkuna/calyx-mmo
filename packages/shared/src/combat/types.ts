/** Common wire and presentation contracts for the training ground. Times are milliseconds. */
export type Weapon = 'spear' | 'bow'
export type CombatAction =
  | 'idle' | 'swap' | 'thrust1' | 'thrust2' | 'thrust3' | 'guard' | 'draw' | 'loose'
  | 'lunge' | 'taunt' | 'slam' | 'dome' | 'fire' | 'frost' | 'tear' | 'volley' | 'hurt'
export type CombatButton =
  | 'press' | 'release' | 'secondary' | 'lower' | 'swap'
  | 'skill1' | 'skill2' | 'skill3' | 'skill4' | 'aim' | 'cancel'

/** Angles aim a ray from the chest. Zero points north (-Z), positive yaw left, pitch up. */
export interface CombatIntent {
  seq: number
  kind: CombatButton
  yaw: number
  pitch: number
}

export interface CombatPoint { x: number; y: number; z: number }

/** Progress moves from 0 to 1 across one action. During a swap weapon is the destination. */
export interface CombatPose {
  weapon: Weapon
  action: CombatAction
  progress: number
  durationMs: number
  draw: number
  aiming: boolean
  equipped: boolean
  yaw: number
  pitch: number
}

export interface CombatFighter extends CombatPose {
  id: string
  ack: number
  hp: number
  maxHp: number
  charge: number
  shieldMs: number
  iFramesUntilTick: number
  cooldownsMs: number[]
}

export interface TargetState {
  hp: number
  maxHp: number
  respawnMs: number
  /** Countdown to the next strike. Negative means the hazard is quiet. */
  warningMs: number
  exposedMs: number
}

export type CombatEventKind =
  | 'swing' | 'arrow' | 'hit' | 'miss' | 'pulse' | 'block' | 'evade'
  | 'hurt' | 'swap' | 'guard' | 'skill' | 'down' | 'reset'

/** IDs are unique within a world. A target can be a fighter, 'dummy' or '' for open space. */
export interface CombatEvent {
  id: number
  kind: CombatEventKind
  source: string
  target: string
  action: CombatAction
  amount: number
  critical: boolean
  from: CombatPoint
  to: CombatPoint
  flightMs: number
}

export interface CombatFrame {
  tick: number
  fighters: CombatFighter[]
  target: TargetState
  /** Events created in this tick only. */
  events: CombatEvent[]
}

/** Projected coordinates in CSS pixels relative to the game viewport. */
export interface CombatHud {
  self: CombatFighter
  target: TargetState
  distance: number
  targetX: number
  targetY: number
  visible: boolean
  onTarget: boolean
  weak: boolean
  /** The angle in radians from screen up, positive clockwise towards the right. */
  bearing: number
  /** Feedback for the local player, delivered once per event. */
  events: CombatEvent[]
}
