import {
  groundHeight,
  MAX_GUESTS,
  SPAWN,
  type ArenaPoint,
  type MoveInput,
  type Movement,
} from '@calyx/shared'

const IDLE_SETTLE_INPUT: MoveInput = {
  x: 0,
  z: 0,
  cameraYaw: 0,
  sprint: false,
  jump: false,
  dodge: false,
}

/**
 * 20 distinct spawn slots clustered near SPAWN on clear meadow/trail ground.
 * Slot 0 is always the exact SPAWN center; additional slots fan out in two
 * safe rings (~2.1–5.2 m from center) so guests never overlap on join.
 */
export const SPAWN_SLOTS: readonly ArenaPoint[] = [
  { x: SPAWN.x, z: SPAWN.z },
  { x: SPAWN.x - 2.2, z: SPAWN.z + 0.4 },
  { x: SPAWN.x + 2.2, z: SPAWN.z + 0.4 },
  { x: SPAWN.x - 1.3, z: SPAWN.z + 2.2 },
  { x: SPAWN.x + 1.3, z: SPAWN.z + 2.2 },
  { x: SPAWN.x - 2.0, z: SPAWN.z - 1.9 },
  { x: SPAWN.x + 2.0, z: SPAWN.z - 1.9 },
  { x: SPAWN.x - 4.0, z: SPAWN.z + 0.8 },
  { x: SPAWN.x + 4.0, z: SPAWN.z + 0.8 },
  { x: SPAWN.x - 3.4, z: SPAWN.z + 2.8 },
  { x: SPAWN.x + 3.4, z: SPAWN.z + 2.8 },
  { x: SPAWN.x, z: SPAWN.z + 4.2 },
  { x: SPAWN.x - 3.8, z: SPAWN.z - 1.4 },
  { x: SPAWN.x + 3.8, z: SPAWN.z - 1.4 },
  { x: SPAWN.x - 2.4, z: SPAWN.z + 4.6 },
  { x: SPAWN.x + 2.4, z: SPAWN.z + 4.6 },
  { x: SPAWN.x - 5.8, z: SPAWN.z + 2.0 },
  { x: SPAWN.x + 5.8, z: SPAWN.z + 2.0 },
  { x: SPAWN.x - 1.4, z: SPAWN.z - 3.8 },
  { x: SPAWN.x + 1.4, z: SPAWN.z - 3.8 },
]

export function spawnPointForSlot(slotIndex: number): { x: number; y: number; z: number } {
  const safeIndex = ((slotIndex % SPAWN_SLOTS.length) + SPAWN_SLOTS.length) % SPAWN_SLOTS.length
  const point = SPAWN_SLOTS[safeIndex] ?? SPAWN
  return {
    x: point.x,
    y: groundHeight(point.x, point.z) + 0.08,
    z: point.z,
  }
}

export function allocateSpawnSlot(usedSlots: ReadonlySet<number>): number {
  const limit = Math.min(MAX_GUESTS, SPAWN_SLOTS.length)
  for (let i = 0; i < limit; i++) {
    if (!usedSlots.has(i)) return i
  }
  return usedSlots.size % SPAWN_SLOTS.length
}

/**
 * Drops a newly spawned or reset Movement onto the ground mesh while preserving
 * canonical neutral yaw (0) and full stamina.
 */
export function settleOnGround(movement: Movement): void {
  for (let i = 0; i < 40 && !movement.state.grounded; i++) {
    movement.step(IDLE_SETTLE_INPUT)
  }
}
