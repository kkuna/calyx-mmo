import RAPIER from '@dimforge/rapier3d-compat';
import type { ArenaObstacle } from './arena';
import {
  AIR_ACCEL,
  AIR_DRAG,
  AUTOSTEP_MAX_HEIGHT,
  AUTOSTEP_MIN_WIDTH,
  CHAR_HALF_HEIGHT,
  CHAR_RADIUS,
  CONTROLLER_OFFSET,
  COYOTE_TIME,
  DODGE_BUFFER_TIME,
  EXHAUSTED_RECOVERY_THRESHOLD,
  FEET_TO_CENTER,
  GRAVITY,
  GROUND_ACCEL,
  GROUND_DECEL,
  GROUND_STICK_VELOCITY,
  JUMP_BUFFER_TIME,
  JUMP_SPEED,
  MAX_FALL_SPEED,
  MAX_SLOPE_CLIMB_RAD,
  MAX_STAMINA,
  MIN_SLOPE_SLIDE_RAD,
  ROLL_DURATION,
  ROLL_STAMINA_COST,
  ROLL_YAW_TURN_RATE,
  SNAP_TO_GROUND_DISTANCE,
  SPRINT_SPEED,
  SPRINT_STAMINA_DRAIN,
  STAMINA_REGEN_DELAY,
  STAMINA_REGEN_RATE,
  STEP,
  JOG_SPEED,
  WALL_NORMAL_Y_MAX,
  YAW_TURN_RATE,
  clamp,
  decrementTimer,
  rollSpeedAt,
  stepYaw,
  wrapAngle,
  yawFromDirection,
  yawToQuatY,
} from './math/movementMath';

export { STEP };

export interface MovementState {
  x: number;
  y: number;
  z: number;
  yaw: number;
  speed: number;
  verticalSpeed: number;
  grounded: boolean;
  roll: number;
  stamina: number;
}

export interface MovementCheckpoint extends Readonly<MovementState> {
  readonly bodyX: number;
  readonly bodyY: number;
  readonly bodyZ: number;
  readonly vx: number;
  readonly vy: number;
  readonly vz: number;
  readonly coyoteTimer: number;
  readonly jumpBufferTimer: number;
  readonly dodgeBufferTimer: number;
  readonly rolling: boolean;
  readonly rollElapsed: number;
  readonly rollDirX: number;
  readonly rollDirZ: number;
  readonly staminaRegenDelay: number;
  readonly exhausted: boolean;
  readonly groundedHelpersEnabled: boolean;
}

export interface MoveInput {
  x: number;
  z: number;
  cameraYaw: number;
  sprint: boolean;
  jump: boolean;
  dodge: boolean;
}

const GROUP_ENV = 0x0001;
const GROUP_CHAR = 0x0002;
const ENV_COLLISION_GROUPS = (GROUP_ENV << 16) | 0xffff;
const CHAR_COLLISION_GROUPS = (GROUP_CHAR << 16) | GROUP_ENV;
const CAST_COLLISION_GROUPS = (0xffff << 16) | GROUP_ENV;

const ZERO_GRAVITY = { x: 0, y: 0, z: 0 } as const;
const UP_VECTOR = { x: 0, y: 1, z: 0 } as const;
const IDENTITY_ROTATION = { x: 0, y: 0, z: 0, w: 1 } as const;
/** Initial horizontal burst speed (m/s) for grounded spear lunge (~1.85m slide under ground friction). */
const LUNGE_SPEED = 13.2;

let physicsInitPromise: Promise<void> | null = null;

export async function initPhysics(): Promise<void> {
  if (!physicsInitPromise) {
    physicsInitPromise = RAPIER.init().catch((err: unknown) => {
      physicsInitPromise = null;
      throw err;
    });
  }
  await physicsInitPromise;
}

export class Movement {
  readonly state: MovementState;

  private readonly world: RAPIER.World;
  private readonly controller: RAPIER.KinematicCharacterController;
  private readonly characterBody: RAPIER.RigidBody;
  private readonly characterCollider: RAPIER.Collider;

  // Reusable scratch objects (zero hot-loop allocations)
  private readonly scratchDesired: RAPIER.Vector = { x: 0, y: 0, z: 0 };
  private readonly scratchComputed: RAPIER.Vector = { x: 0, y: 0, z: 0 };
  private readonly scratchPos: RAPIER.Vector = { x: 0, y: 0, z: 0 };
  private readonly scratchCollision: RAPIER.CharacterCollision;
  private readonly castOrigin: RAPIER.Vector = { x: 0, y: 0, z: 0 };
  private readonly castVel: RAPIER.Vector = { x: 0, y: 0, z: 0 };
  private readonly castBall: RAPIER.Ball;
  private readonly castRay: RAPIER.Ray;

  // Simulation state
  private vx = 0;
  private vy = 0;
  private vz = 0;
  private yaw = 0;
  private grounded = false;
  private coyoteTimer = 0;
  private jumpBufferTimer = 0;
  private dodgeBufferTimer = 0;
  private rolling = false;
  private rollElapsed = 0;
  private rollDirX = 0;
  private rollDirZ = -1;
  private stamina = MAX_STAMINA;
  private staminaRegenDelay = 0;
  private exhausted = false;
  private groundedHelpersEnabled = false;
  private disposed = false;

  constructor(
    arena: { vertices: Float32Array; indices: Uint32Array; obstacles: ArenaObstacle[] },
    spawn: { x: number; y: number; z: number },
  ) {
    this.world = new RAPIER.World(ZERO_GRAVITY);
    this.world.timestep = STEP;

    // Terrain trimesh collider
    if (arena.vertices.length >= 9 && arena.indices.length >= 3) {
      const terrainDesc = RAPIER.ColliderDesc.trimesh(
        arena.vertices,
        arena.indices,
        RAPIER.TriMeshFlags.FIX_INTERNAL_EDGES,
      ).setCollisionGroups(ENV_COLLISION_GROUPS);
      this.world.createCollider(terrainDesc);
    }

    // Static obstacle colliders
    for (let i = 0; i < arena.obstacles.length; i++) {
      const obs = arena.obstacles[i];
      let desc: RAPIER.ColliderDesc;
      if (obs.kind === 'stairs') {
        const wedge = RAPIER.ColliderDesc.convexHull(obs.points);
        if (!wedge) throw new Error('Invalid stair geometry');
        desc = wedge.setCollisionGroups(ENV_COLLISION_GROUPS);
      } else if (obs.kind === 'canopy') {
        desc = RAPIER.ColliderDesc.trimesh(obs.points, obs.indices, RAPIER.TriMeshFlags.FIX_INTERNAL_EDGES)
          .setTranslation(obs.x, obs.y, obs.z)
          .setRotation(yawToQuatY(obs.yaw))
          .setCollisionGroups(ENV_COLLISION_GROUPS);
      } else if (obs.kind === 'box') {
        desc = RAPIER.ColliderDesc.cuboid(obs.hx, obs.hy, obs.hz)
          .setTranslation(obs.x, obs.y, obs.z)
          .setRotation(yawToQuatY(obs.yaw))
          .setCollisionGroups(ENV_COLLISION_GROUPS);
      } else {
        desc = RAPIER.ColliderDesc.cylinder(obs.halfHeight, obs.radius)
          .setTranslation(obs.x, obs.y, obs.z)
          .setCollisionGroups(ENV_COLLISION_GROUPS);
      }
      this.world.createCollider(desc);
    }

    // Kinematic character rigid body + capsule collider
    const bodyDesc = RAPIER.RigidBodyDesc.kinematicPositionBased().setTranslation(
      spawn.x,
      spawn.y + FEET_TO_CENTER,
      spawn.z,
    );
    this.characterBody = this.world.createRigidBody(bodyDesc);

    const colliderDesc = RAPIER.ColliderDesc.capsule(CHAR_HALF_HEIGHT, CHAR_RADIUS)
      .setCollisionGroups(CHAR_COLLISION_GROUPS);
    this.characterCollider = this.world.createCollider(colliderDesc, this.characterBody);

    // KinematicCharacterController setup
    this.controller = this.world.createCharacterController(CONTROLLER_OFFSET);
    this.controller.setUp(UP_VECTOR);
    this.controller.setMaxSlopeClimbAngle(MAX_SLOPE_CLIMB_RAD);
    this.controller.setMinSlopeSlideAngle(MIN_SLOPE_SLIDE_RAD);
    this.controller.setSlideEnabled(true);
    this.controller.setApplyImpulsesToDynamicBodies(false);
    this.controller.disableAutostep();
    this.controller.disableSnapToGround();
    this.groundedHelpersEnabled = false;

    this.scratchCollision = new RAPIER.CharacterCollision();
    this.castBall = new RAPIER.Ball(0.25);
    this.castRay = new RAPIER.Ray(this.castOrigin, this.castVel);

    // Build broadphase & query acceleration structures for static arena
    this.world.step();

    this.state = {
      x: spawn.x,
      y: spawn.y,
      z: spawn.z,
      yaw: 0,
      speed: 0,
      verticalSpeed: 0,
      grounded: false,
      roll: -1,
      stamina: MAX_STAMINA,
    };
  }

  step(input: MoveInput): void {
    if (this.disposed) return;

    // 1. Sanitize & clamp horizontal movement intent (supports unit WASD and analog input)
    let ix = Number.isFinite(input.x) ? input.x : 0;
    let iz = Number.isFinite(input.z) ? input.z : 0;
    const rawLenSq = ix * ix + iz * iz;
    let inputMag = 0;
    let hasMoveInput = false;
    if (rawLenSq > 1e-8) {
      const rawLen = Math.sqrt(rawLenSq);
      hasMoveInput = true;
      if (rawLen > 1) {
        const inv = 1 / rawLen;
        ix *= inv;
        iz *= inv;
        inputMag = 1;
      } else {
        inputMag = rawLen;
      }
    } else {
      ix = 0;
      iz = 0;
    }

    const cameraYaw = Number.isFinite(input.cameraYaw) ? input.cameraYaw : 0;

    // 2. Buffer one-tick action presses
    if (input.jump) {
      this.jumpBufferTimer = JUMP_BUFFER_TIME;
    }
    if (input.dodge) {
      this.dodgeBufferTimer = DODGE_BUFFER_TIME;
    }

    const wasGrounded = this.grounded;
    if (wasGrounded) {
      this.coyoteTimer = COYOTE_TIME;
    }

    let spentStamina = false;

    // 3. Initiate directional dodge roll (uses 180ms buffer, grounded, stamina & exhaustion check)
    if (
      !this.rolling &&
      this.dodgeBufferTimer > 0 &&
      wasGrounded &&
      !this.exhausted &&
      this.stamina >= ROLL_STAMINA_COST
    ) {
      this.dodgeBufferTimer = 0;
      this.rolling = true;
      this.rollElapsed = 0;

      if (hasMoveInput) {
        const inv = 1 / inputMag;
        this.rollDirX = ix * inv;
        this.rollDirZ = iz * inv;
      } else {
        this.rollDirX = -Math.sin(cameraYaw);
        this.rollDirZ = -Math.cos(cameraYaw);
      }

      this.stamina -= ROLL_STAMINA_COST;
      this.staminaRegenDelay = STAMINA_REGEN_DELAY;
      spentStamina = true;
      if (this.stamina <= 0) {
        this.stamina = 0;
        this.exhausted = true;
      }
    }

    // 4. Initiate jump (100ms coyote time + 120ms jump buffer)
    let jumpedThisTick = false;
    if (
      !this.rolling &&
      this.jumpBufferTimer > 0 &&
      (wasGrounded || this.coyoteTimer > 0)
    ) {
      this.jumpBufferTimer = 0;
      this.coyoteTimer = 0;
      this.vy = JUMP_SPEED;
      this.grounded = false;
      jumpedThisTick = true;
    }

    // 5. Compute horizontal velocity & sprint stamina drain
    if (this.rolling) {
      const midProgress = (this.rollElapsed + 0.5 * STEP) / ROLL_DURATION;
      const speed = rollSpeedAt(midProgress);
      this.vx = this.rollDirX * speed;
      this.vz = this.rollDirZ * speed;
    } else {
      const pushingOffGround = wasGrounded && !jumpedThisTick;
      const carryingSprint = this.vx * this.vx + this.vz * this.vz > JOG_SPEED * JOG_SPEED + 1e-5;
      const sprinting = input.sprint && hasMoveInput && !this.exhausted && this.stamina > 0
        && (pushingOffGround || carryingSprint);

      // Keeping sprint momentum costs stamina even across buffered jumps.
      if (sprinting) {
        this.stamina -= SPRINT_STAMINA_DRAIN * STEP;
        this.staminaRegenDelay = STAMINA_REGEN_DELAY;
        spentStamina = true;
        if (this.stamina <= 0) {
          this.stamina = 0;
          this.exhausted = true;
        }
      }

      const maxSpeed = sprinting && !this.exhausted ? SPRINT_SPEED : JOG_SPEED;

      if (pushingOffGround) {
        if (hasMoveInput) {
          const targetVx = ix * maxSpeed;
          const targetVz = iz * maxSpeed;
          const dvx = targetVx - this.vx;
          const dvz = targetVz - this.vz;
          const dvLenSq = dvx * dvx + dvz * dvz;
          if (dvLenSq > 1e-10) {
            const curSpeedSq = this.vx * this.vx + this.vz * this.vz;
            const targetSpeedSq = targetVx * targetVx + targetVz * targetVz;
            const dot = this.vx * targetVx + this.vz * targetVz;
            const accel = dot < 0 || curSpeedSq > targetSpeedSq ? GROUND_DECEL : GROUND_ACCEL;
            const maxDelta = accel * STEP;
            const dvLen = Math.sqrt(dvLenSq);
            if (dvLen <= maxDelta) {
              this.vx = targetVx;
              this.vz = targetVz;
            } else {
              const scale = maxDelta / dvLen;
              this.vx += dvx * scale;
              this.vz += dvz * scale;
            }
          }
        } else {
          // Ground friction deceleration
          const speedSq = this.vx * this.vx + this.vz * this.vz;
          if (speedSq > 1e-10) {
            const speed = Math.sqrt(speedSq);
            const drop = GROUND_DECEL * STEP;
            if (speed <= drop) {
              this.vx = 0;
              this.vz = 0;
            } else {
              const scale = (speed - drop) / speed;
              this.vx *= scale;
              this.vz *= scale;
            }
          } else {
            this.vx = 0;
            this.vz = 0;
          }
        }
      } else {
        // Airborne control: responsive steering while preserving sprint-jump momentum
        const curSpeedSq = this.vx * this.vx + this.vz * this.vz;
        const curSpeed = curSpeedSq > 1e-10 ? Math.sqrt(curSpeedSq) : 0;

        if (hasMoveInput) {
          // Steering can retain launch speed, but Shift can't build new sprint speed in midair.
          const desiredSpeed = inputMag * Math.max(JOG_SPEED, Math.min(curSpeed, maxSpeed));
          const airCap = curSpeed > desiredSpeed
            ? Math.max(desiredSpeed, curSpeed - AIR_DRAG * STEP)
            : desiredSpeed;
          const dirScale = airCap / inputMag;
          const airTargetVx = ix * dirScale;
          const airTargetVz = iz * dirScale;

          const dvx = airTargetVx - this.vx;
          const dvz = airTargetVz - this.vz;
          const dvLenSq = dvx * dvx + dvz * dvz;
          if (dvLenSq > 1e-10) {
            const maxDelta = AIR_ACCEL * STEP;
            const dvLen = Math.sqrt(dvLenSq);
            if (dvLen <= maxDelta) {
              this.vx = airTargetVx;
              this.vz = airTargetVz;
            } else {
              const scale = maxDelta / dvLen;
              this.vx += dvx * scale;
              this.vz += dvz * scale;
            }
          }
        } else if (curSpeed > 0) {
          const drop = AIR_DRAG * STEP;
          if (curSpeed <= drop) {
            this.vx = 0;
            this.vz = 0;
          } else {
            const scale = (curSpeed - drop) / curSpeed;
            this.vx *= scale;
            this.vz *= scale;
          }
        }
      }
    }

    // 6. Stamina regeneration delay & recovery
    if (!spentStamina) {
      if (this.staminaRegenDelay > 0) {
        this.staminaRegenDelay = decrementTimer(this.staminaRegenDelay, STEP);
      } else if (this.stamina < MAX_STAMINA) {
        this.stamina = Math.min(MAX_STAMINA, this.stamina + STAMINA_REGEN_RATE * STEP);
        if (this.exhausted && this.stamina >= EXHAUSTED_RECOVERY_THRESHOLD) {
          this.exhausted = false;
        }
      }
    }

    // 7. Vertical velocity & grounded KCC helpers (autostep + snap-to-ground only when grounded)
    let desiredDy: number;
    if (wasGrounded && !jumpedThisTick) {
      if (!this.groundedHelpersEnabled) {
        this.controller.enableAutostep(AUTOSTEP_MAX_HEIGHT, AUTOSTEP_MIN_WIDTH, false);
        this.controller.enableSnapToGround(SNAP_TO_GROUND_DISTANCE);
        this.groundedHelpersEnabled = true;
      }
      desiredDy = GROUND_STICK_VELOCITY * STEP;
    } else {
      if (this.groundedHelpersEnabled) {
        this.controller.disableAutostep();
        this.controller.disableSnapToGround();
        this.groundedHelpersEnabled = false;
      }
      const vyPrev = this.vy;
      this.vy = Math.max(-MAX_FALL_SPEED, this.vy - GRAVITY * STEP);
      desiredDy = 0.5 * (vyPrev + this.vy) * STEP;
    }

    // 8. Rapier KinematicCharacterController sweep & slide
    this.scratchDesired.x = this.vx * STEP;
    this.scratchDesired.y = desiredDy;
    this.scratchDesired.z = this.vz * STEP;

    this.controller.computeColliderMovement(
      this.characterCollider,
      this.scratchDesired,
      undefined,
      CHAR_COLLISION_GROUPS,
    );
    this.controller.computedMovement(this.scratchComputed);

    // The tiny ground probe can push an idle capsule downhill a few millimetres
    // each second. Discard that drift only on a walkable, stationary contact.
    if (wasGrounded && !jumpedThisTick && this.vx === 0 && this.vz === 0 &&
        this.controller.computedGrounded() && Math.abs(this.scratchComputed.y) < 0.001) {
      this.scratchComputed.x = this.scratchComputed.y = this.scratchComputed.z = 0;
    }

    this.characterCollider.translation(this.scratchPos);
    this.scratchPos.x += this.scratchComputed.x;
    this.scratchPos.y += this.scratchComputed.y;
    this.scratchPos.z += this.scratchComputed.z;
    this.characterBody.setTranslation(this.scratchPos, true);
    this.world.propagateModifiedBodyPositionsToColliders();

    // 9. Resolve grounded state, ceiling bonk, and wall velocity clipping
    const nowGrounded = !jumpedThisTick && this.vy <= 0 && this.controller.computedGrounded();
    const numCollisions = this.controller.numComputedCollisions();

    if (nowGrounded) {
      this.vy = 0;
      this.coyoteTimer = COYOTE_TIME;
    } else if (this.vy > 0 && desiredDy > 1e-4 && this.scratchComputed.y < desiredDy * 0.5) {
      // Check for ceiling hit so upward velocity does not stick the character to overhangs
      for (let i = 0; i < numCollisions; i++) {
        const col = this.controller.computedCollision(i, this.scratchCollision);
        if (col && col.normal1.y < -0.5) {
          this.vy = Math.min(this.vy, Math.max(0, this.scratchComputed.y / STEP));
          break;
        }
      }
    }

    // Project out inward horizontal velocity only when blocked by a steep wall (not when auto-stepping)
    if (!this.rolling && numCollisions > 0 && this.scratchComputed.y <= 0.01) {
      for (let i = 0; i < numCollisions; i++) {
        const col = this.controller.computedCollision(i, this.scratchCollision);
        if (!col) continue;
        const ny = col.normal1.y;
        if (ny > -0.5 && ny < WALL_NORMAL_Y_MAX) {
          const nx = col.normal1.x;
          const nz = col.normal1.z;
          const nLenSq = nx * nx + nz * nz;
          if (nLenSq > 1e-6) {
            const invN = 1 / Math.sqrt(nLenSq);
            const hnx = nx * invN;
            const hnz = nz * invN;
            const desiredInto = this.scratchDesired.x * hnx + this.scratchDesired.z * hnz;
            const actualInto = this.scratchComputed.x * hnx + this.scratchComputed.z * hnz;
            if (desiredInto < -1e-4 && actualInto > desiredInto * 0.25) {
              const intoWall = this.vx * hnx + this.vz * hnz;
              if (intoWall < 0) {
                this.vx -= intoWall * hnx;
                this.vz -= intoWall * hnz;
              }
            }
          }
        }
      }
    }

    this.grounded = nowGrounded;

    // 10. Advance dodge roll & input/coyote timers
    if (this.rolling) {
      this.rollElapsed += STEP;
      if (this.rollElapsed >= ROLL_DURATION - 1e-5) {
        this.rolling = false;
        this.rollElapsed = 0;
        this.state.roll = -1;
      } else {
        this.state.roll = clamp(this.rollElapsed / ROLL_DURATION, 0, 1);
      }
    } else {
      this.state.roll = -1;
    }

    if (!this.grounded) {
      this.coyoteTimer = decrementTimer(this.coyoteTimer, STEP);
    }
    this.jumpBufferTimer = decrementTimer(this.jumpBufferTimer, STEP);
    this.dodgeBufferTimer = decrementTimer(this.dodgeBufferTimer, STEP);

    // 11. Smooth facing toward world motion
    const actualVx = this.scratchComputed.x / STEP;
    const actualVz = this.scratchComputed.z / STEP;
    const actualSpeed = Math.hypot(actualVx, actualVz);

    if (this.rolling) {
      const dirX = actualSpeed > 0.2 ? actualVx : this.rollDirX;
      const dirZ = actualSpeed > 0.2 ? actualVz : this.rollDirZ;
      this.yaw = stepYaw(this.yaw, yawFromDirection(dirX, dirZ), ROLL_YAW_TURN_RATE, STEP);
    } else if (actualSpeed > 0.08) {
      this.yaw = stepYaw(this.yaw, yawFromDirection(actualVx, actualVz), YAW_TURN_RATE, STEP);
    } else if (hasMoveInput) {
      this.yaw = stepYaw(this.yaw, yawFromDirection(ix, iz), YAW_TURN_RATE, STEP);
    }

    // 12. Write state in-place
    this.state.x = this.scratchPos.x;
    this.state.y = this.scratchPos.y - FEET_TO_CENTER;
    this.state.z = this.scratchPos.z;
    this.state.yaw = this.yaw;
    this.state.speed = actualSpeed;
    this.state.verticalSpeed = this.grounded ? 0 : this.vy;
    this.state.grounded = this.grounded;
    this.state.stamina = this.stamina;
  }

  lunge(yaw: number): void {
    if (this.disposed || !this.grounded || this.rolling) return;
    const angle = Number.isFinite(yaw) ? wrapAngle(yaw) : this.yaw;
    const vx = -Math.sin(angle) * LUNGE_SPEED;
    const vz = -Math.cos(angle) * LUNGE_SPEED;
    this.vx = vx === 0 ? 0 : vx;
    this.vz = vz === 0 ? 0 : vz;
    this.yaw = angle === 0 ? 0 : angle;
    this.state.yaw = this.yaw;
    this.state.speed = LUNGE_SPEED;
  }

  reset(spawn: { x: number; y: number; z: number }): void {
    if (this.disposed) return;

    this.scratchPos.x = spawn.x;
    this.scratchPos.y = spawn.y + FEET_TO_CENTER;
    this.scratchPos.z = spawn.z;
    this.characterBody.setTranslation(this.scratchPos, true);
    this.world.propagateModifiedBodyPositionsToColliders();

    if (this.groundedHelpersEnabled) {
      this.controller.disableAutostep();
      this.controller.disableSnapToGround();
      this.groundedHelpersEnabled = false;
    }

    this.vx = 0;
    this.vy = 0;
    this.vz = 0;
    this.yaw = 0;
    this.grounded = false;
    this.coyoteTimer = 0;
    this.jumpBufferTimer = 0;
    this.dodgeBufferTimer = 0;
    this.rolling = false;
    this.rollElapsed = 0;
    this.rollDirX = 0;
    this.rollDirZ = -1;
    this.stamina = MAX_STAMINA;
    this.staminaRegenDelay = 0;
    this.exhausted = false;

    this.state.x = spawn.x;
    this.state.y = spawn.y;
    this.state.z = spawn.z;
    this.state.yaw = 0;
    this.state.speed = 0;
    this.state.verticalSpeed = 0;
    this.state.grounded = false;
    this.state.roll = -1;
    this.state.stamina = MAX_STAMINA;
  }

  save(): MovementCheckpoint {
    const clean = (n: number): number => (n === 0 ? 0 : n);
    let bodyX = this.state.x;
    let bodyY = this.state.y + FEET_TO_CENTER;
    let bodyZ = this.state.z;
    if (!this.disposed) {
      this.characterCollider.translation(this.scratchPos);
      bodyX = this.scratchPos.x;
      bodyY = this.scratchPos.y;
      bodyZ = this.scratchPos.z;
    }

    return {
      x: clean(this.state.x),
      y: clean(this.state.y),
      z: clean(this.state.z),
      yaw: clean(this.state.yaw),
      speed: clean(this.state.speed),
      verticalSpeed: clean(this.state.verticalSpeed),
      grounded: this.state.grounded,
      roll: clean(this.state.roll),
      stamina: clean(this.state.stamina),
      bodyX: clean(bodyX),
      bodyY: clean(bodyY),
      bodyZ: clean(bodyZ),
      vx: clean(this.vx),
      vy: clean(this.vy),
      vz: clean(this.vz),
      coyoteTimer: clean(this.coyoteTimer),
      jumpBufferTimer: clean(this.jumpBufferTimer),
      dodgeBufferTimer: clean(this.dodgeBufferTimer),
      rolling: this.rolling,
      rollElapsed: clean(this.rollElapsed),
      rollDirX: clean(this.rollDirX),
      rollDirZ: clean(this.rollDirZ),
      staminaRegenDelay: clean(this.staminaRegenDelay),
      exhausted: this.exhausted,
      groundedHelpersEnabled: this.groundedHelpersEnabled,
    };
  }

  restore(cp: MovementCheckpoint): void {
    if (this.disposed) return;

    this.scratchPos.x = cp.bodyX;
    this.scratchPos.y = cp.bodyY;
    this.scratchPos.z = cp.bodyZ;
    this.characterBody.setTranslation(this.scratchPos, true);
    this.world.propagateModifiedBodyPositionsToColliders();

    if (cp.groundedHelpersEnabled) {
      if (!this.groundedHelpersEnabled) {
        this.controller.enableAutostep(AUTOSTEP_MAX_HEIGHT, AUTOSTEP_MIN_WIDTH, false);
        this.controller.enableSnapToGround(SNAP_TO_GROUND_DISTANCE);
        this.groundedHelpersEnabled = true;
      }
    } else if (this.groundedHelpersEnabled) {
      this.controller.disableAutostep();
      this.controller.disableSnapToGround();
      this.groundedHelpersEnabled = false;
    }

    this.vx = cp.vx;
    this.vy = cp.vy;
    this.vz = cp.vz;
    this.yaw = cp.yaw;
    this.grounded = cp.grounded;
    this.coyoteTimer = cp.coyoteTimer;
    this.jumpBufferTimer = cp.jumpBufferTimer;
    this.dodgeBufferTimer = cp.dodgeBufferTimer;
    this.rolling = cp.rolling;
    this.rollElapsed = cp.rollElapsed;
    this.rollDirX = cp.rollDirX;
    this.rollDirZ = cp.rollDirZ;
    this.stamina = cp.stamina;
    this.staminaRegenDelay = cp.staminaRegenDelay;
    this.exhausted = cp.exhausted;

    this.state.x = cp.x;
    this.state.y = cp.y;
    this.state.z = cp.z;
    this.state.yaw = cp.yaw;
    this.state.speed = cp.speed;
    this.state.verticalSpeed = cp.verticalSpeed;
    this.state.grounded = cp.grounded;
    this.state.roll = cp.roll;
    this.state.stamina = cp.stamina;
  }

  cast(
    x: number,
    y: number,
    z: number,
    dx: number,
    dy: number,
    dz: number,
    maxDistance: number,
    radius: number,
  ): number {
    if (this.disposed || maxDistance <= 0) return 0;

    const lenSq = dx * dx + dy * dy + dz * dz;
    if (lenSq < 1e-12) return maxDistance;

    let ndx = dx;
    let ndy = dy;
    let ndz = dz;
    if (Math.abs(lenSq - 1) > 1e-5) {
      const invLen = 1 / Math.sqrt(lenSq);
      ndx *= invLen;
      ndy *= invLen;
      ndz *= invLen;
    }

    this.castOrigin.x = x;
    this.castOrigin.y = y;
    this.castOrigin.z = z;
    this.castVel.x = ndx;
    this.castVel.y = ndy;
    this.castVel.z = ndz;

    if (radius <= 0) {
      const hit = this.world.castRay(
        this.castRay,
        maxDistance,
        true,
        undefined,
        CAST_COLLISION_GROUPS,
        this.characterCollider,
      );
      if (!hit) return maxDistance;
      return clamp(hit.timeOfImpact, 0, maxDistance);
    }

    this.castBall.radius = radius;
    const hit = this.world.castShape(
      this.castOrigin,
      IDENTITY_ROTATION,
      this.castVel,
      this.castBall,
      0,
      maxDistance,
      true,
      undefined,
      CAST_COLLISION_GROUPS,
      this.characterCollider,
    );
    if (!hit) return maxDistance;
    return clamp(hit.time_of_impact, 0, maxDistance);
  }

  dispose(): void {
    if (this.disposed) return;
    this.disposed = true;
    this.world.removeCharacterController(this.controller);
    this.world.free();
  }
}
