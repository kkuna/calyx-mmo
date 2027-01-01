export const STEP = 1 / 60;

// Character capsule & KCC geometry (meters / radians)
export const CHAR_RADIUS = 0.35;
export const CHAR_HALF_HEIGHT = 0.55;
export const CONTROLLER_OFFSET = 0.01;
export const FEET_TO_CENTER = CHAR_HALF_HEIGHT + CHAR_RADIUS + CONTROLLER_OFFSET;

export const AUTOSTEP_MAX_HEIGHT = 0.41;
export const AUTOSTEP_MIN_WIDTH = 0.15;
export const MAX_SLOPE_CLIMB_DEG = 45;
export const MAX_SLOPE_CLIMB_RAD = (MAX_SLOPE_CLIMB_DEG * Math.PI) / 180 + 0.001;
export const MIN_SLOPE_SLIDE_RAD = (MAX_SLOPE_CLIMB_DEG * Math.PI) / 180 + 0.01;
export const SNAP_TO_GROUND_DISTANCE = 0.35;
export const WALL_NORMAL_Y_MAX = Math.cos((MAX_SLOPE_CLIMB_DEG * Math.PI) / 180) - 0.02;

// Ground & air locomotion (m/s, m/s^2)
export const WALK_SPEED = 1.5;
export const JOG_SPEED = 4.5;
export const SPRINT_SPEED = 8.0;
export const GROUND_ACCEL = 38.0;
export const GROUND_DECEL = 44.0;
export const AIR_ACCEL = 14.0;
export const AIR_DRAG = 1.5;

// Gravity, jump, coyote time & input buffering (m/s, m/s^2, seconds)
export const GRAVITY = 24.0;
export const MAX_FALL_SPEED = 36.0;
export const JUMP_SPEED = 8.6;
export const GROUND_STICK_VELOCITY = -0.3;
export const COYOTE_TIME = 0.1;
export const JUMP_BUFFER_TIME = 0.12;

// Directional dodge roll (seconds, m/s, stamina)
export const DODGE_BUFFER_TIME = 0.18;
export const ROLL_DURATION = 0.5;
export const ROLL_START_SPEED = 12.5;
export const ROLL_END_SPEED = JOG_SPEED;
export const ROLL_STAMINA_COST = 25;

// Stamina & exhaustion (0..100, units/s, seconds)
export const MAX_STAMINA = 100;
export const SPRINT_STAMINA_DRAIN = 18;
export const STAMINA_REGEN_DELAY = 0.75;
export const STAMINA_REGEN_RATE = 28;
export const EXHAUSTED_RECOVERY_THRESHOLD = 25;

// Facing smoothing (rad/s)
export const YAW_TURN_RATE = 14.0;
export const ROLL_YAW_TURN_RATE = 28.0;

const TWO_PI = Math.PI * 2;
const TIMER_EPSILON = 1e-5;

export function clamp(value: number, min: number, max: number): number {
  if (value < min) return min;
  if (value > max) return max;
  return value;
}

/**
 * Wraps an angle in radians to the range [-PI, PI).
 */
export function wrapAngle(angle: number): number {
  let a = (angle + Math.PI) % TWO_PI;
  if (a < 0) a += TWO_PI;
  return a - Math.PI;
}

/**
 * Computes character yaw in radians from a world XZ direction.
 * Convention: 0 faces -Z, positive turns toward -X (atan2(-dx, -dz)).
 */
export function yawFromDirection(dx: number, dz: number): number {
  return Math.atan2(-dx, -dz);
}

/**
 * Smoothly approaches targetYaw along the shortest arc using exponential damping.
 */
export function stepYaw(
  currentYaw: number,
  targetYaw: number,
  turnRate: number,
  dt: number,
): number {
  const diff = wrapAngle(targetYaw - currentYaw);
  const alpha = 1 - Math.exp(-turnRate * dt);
  return wrapAngle(currentYaw + diff * alpha);
}

/**
 * Smooth cosine ease-out horizontal speed profile for the dodge roll.
 * Starts explosive (ROLL_START_SPEED) and blends smoothly into JOG_SPEED (ROLL_END_SPEED).
 */
export function rollSpeedAt(progress: number): number {
  const u = clamp(progress, 0, 1);
  const blend = 0.5 + 0.5 * Math.cos(Math.PI * u);
  return ROLL_END_SPEED + (ROLL_START_SPEED - ROLL_END_SPEED) * blend;
}

/**
 * Decrements a countdown timer by dt and snaps tiny IEEE-754 remainders to 0.
 */
export function decrementTimer(timer: number, dt: number): number {
  const next = timer - dt;
  return next <= TIMER_EPSILON ? 0 : next;
}

/**
 * Converts a Three.js Y-axis rotation (radians) into a unit quaternion.
 */
export function yawToQuatY(yaw: number): { x: number; y: number; z: number; w: number } {
  const half = yaw * 0.5;
  return { x: 0, y: Math.sin(half), z: 0, w: Math.cos(half) };
}
