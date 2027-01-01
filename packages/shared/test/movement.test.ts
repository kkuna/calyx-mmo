import { afterEach, before, describe, it } from 'node:test';
import assert from 'node:assert/strict';
import { buildArena, groundHeight, SPAWN } from '../src/arena';
import { initPhysics, Movement, STEP, type MoveInput, type MovementCheckpoint } from '../src/movement';
import {
  decrementTimer,
  rollSpeedAt,
  stepYaw,
  wrapAngle,
  yawFromDirection,
  yawToQuatY,
} from '../src/math/movementMath';

// Local mirror of ArenaObstacle shape for synthetic test fixtures
type TestObstacle =
  | { kind: 'box'; x: number; y: number; z: number; hx: number; hy: number; hz: number; yaw: number }
  | { kind: 'cylinder'; x: number; y: number; z: number; radius: number; halfHeight: number };

interface TestArena {
  vertices: Float32Array;
  indices: Uint32Array;
  obstacles: TestObstacle[];
}

function makeFlatGround(halfSize = 80, y = 0): TestArena {
  const vertices = new Float32Array([
    -halfSize, y, -halfSize,
    halfSize, y, -halfSize,
    halfSize, y, halfSize,
    -halfSize, y, halfSize,
  ]);
  // Counter-clockwise winding viewed from +Y (outward normal = +Y)
  const indices = new Uint32Array([
    0, 3, 2,
    0, 2, 1,
  ]);
  return { vertices, indices, obstacles: [] };
}

/**
 * Builds a subdivided terrain mesh where z >= 0 is flat at y = 0,
 * and z < 0 rises along -Z at the given slope angle (degrees) up to length `rampLength`.
 */
function makeRampArena(angleDeg: number, rampLength = 12, halfWidth = 10): TestArena {
  const slope = Math.tan((angleDeg * Math.PI) / 180);
  const topY = slope * rampLength;
  const vertices = new Float32Array([
    // Flat section: z from +12 to 0 at y = 0
    -halfWidth, 0, 12,        // 0
    halfWidth, 0, 12,         // 1
    halfWidth, 0, 0,          // 2
    -halfWidth, 0, 0,         // 3
    // Ramp section: z from 0 to -rampLength rising to topY
    halfWidth, topY, -rampLength,  // 4
    -halfWidth, topY, -rampLength, // 5
    // Top plateau: z from -rampLength to -(rampLength + 8)
    halfWidth, topY, -(rampLength + 8),  // 6
    -halfWidth, topY, -(rampLength + 8), // 7
  ]);
  const indices = new Uint32Array([
    // Flat (+Y normal)
    3, 0, 1,
    3, 1, 2,
    // Ramp (+Y/+Z normal)
    5, 3, 2,
    5, 2, 4,
    // Top plateau (+Y normal)
    7, 5, 4,
    7, 4, 6,
  ]);
  return { vertices, indices, obstacles: [] };
}

const IDLE: MoveInput = {
  x: 0,
  z: 0,
  cameraYaw: 0,
  sprint: false,
  jump: false,
  dodge: false,
};

function makeInput(overrides: Partial<MoveInput> = {}): MoveInput {
  return { ...IDLE, ...overrides };
}

function stepN(movement: Movement, n: number, input: MoveInput = IDLE): void {
  for (let i = 0; i < n; i++) {
    movement.step(input);
  }
}

const activeMovements: Movement[] = [];

type MovementArena = ConstructorParameters<typeof Movement>[0];

function createMovement(arena: MovementArena, spawn = { x: 0, y: 0.05, z: 0 }): Movement {
  const m = new Movement(arena, spawn);
  activeMovements.push(m);
  return m;
}

before(async () => {
  // Verify concurrent/idempotent initialization
  await Promise.all([initPhysics(), initPhysics()]);
});

afterEach(() => {
  while (activeMovements.length > 0) {
    activeMovements.pop()!.dispose();
  }
});

describe('Movement controller core', () => {
  it('cannot gain sprint speed midair or regenerate stamina by chaining sprint jumps', () => {
    const m = createMovement(makeFlatGround());
    stepN(m, 15);
    const sprint = makeInput({ z: -1, sprint: true });
    const jump = { ...sprint, jump: true };
    m.step(jump);
    stepN(m, 30, sprint);
    assert.equal(m.state.grounded, false);
    assert.ok(m.state.speed <= 4.51);
    stepN(m, 40, sprint);
    assert.ok(m.state.speed > 7.9);
    const start = m.state.stamina;
    let launches = 0;
    for (let tick = 0; tick < 135; tick++) {
      const wasGrounded = m.state.grounded;
      // Buffer another jump just before touching down.
      m.step(wasGrounded || m.state.verticalSpeed < -6.5 ? jump : sprint);
      if (wasGrounded && !m.state.grounded) launches++;
      assert.ok(m.state.speed > 7.9);
    }
    assert.ok(launches >= 3);
    assert.ok(m.state.stamina < start - 39);
  });

  it('settles onto flat ground from spawn +0.05 with clean initial state', () => {
    const m = createMovement(makeFlatGround(), { x: 0, y: 0.05, z: 0 });
    assert.equal(m.state.yaw, 0);
    assert.equal(m.state.roll, -1);
    assert.equal(m.state.stamina, 100);
    assert.equal(m.state.grounded, false);

    stepN(m, 15, IDLE);
    assert.equal(m.state.grounded, true);
    assert.ok(Math.abs(m.state.y) < 0.02, `expected feet near y=0, got ${m.state.y}`);
    assert.equal(m.state.verticalSpeed, 0);
    assert.equal(m.state.speed, 0);
    assert.equal(m.state.roll, -1);
    assert.equal(m.state.stamina, 100);
  });

  it('is strictly deterministic across two instances with identical inputs', () => {
    const arena = makeFlatGround();
    arena.obstacles.push(
      { kind: 'box', x: 3, y: 1, z: -4, hx: 1, hy: 1, hz: 1, yaw: 0.4 },
      { kind: 'cylinder', x: -2.5, y: 1, z: -5, radius: 0.9, halfHeight: 1 },
    );

    const a = createMovement(arena, { x: 0, y: 0.05, z: 0 });
    const b = createMovement(arena, { x: 0, y: 0.05, z: 0 });

    for (let tick = 0; tick < 180; tick++) {
      const inp = makeInput({
        x: Math.sin(tick * 0.05),
        z: -Math.cos(tick * 0.03),
        cameraYaw: tick * 0.02,
        sprint: tick >= 20 && tick < 90,
        jump: tick === 45 || tick === 110,
        dodge: tick === 70 || tick === 140,
      });
      a.step(inp);
      b.step(inp);
      assert.deepEqual(a.state, b.state, `diverged at tick ${tick}`);
    }
  });

  it('accelerates smoothly to a 4.5 m/s jog and ~8 m/s sprint, normalizes diagonals, and decelerates via friction', () => {
    const m = createMovement(makeFlatGround());
    stepN(m, 10, IDLE);
    assert.equal(m.state.grounded, true);

    // First tick should accelerate smoothly, not snap immediately to 4.5 m/s
    m.step(makeInput({ z: -1 }));
    assert.ok(m.state.speed > 0.2 && m.state.speed < 2.0, `tick 1 speed=${m.state.speed}`);

    // Reach steady jogging speed of 4.5 m/s
    stepN(m, 30, makeInput({ z: -1 }));
    assert.ok(Math.abs(m.state.speed - 4.5) < 0.05, `expected jog ~4.5, got ${m.state.speed}`);
    assert.equal(m.state.stamina, 100, 'walking must not drain stamina');

    // Unnormalized diagonal (1, 1) must still cap at 4.5 m/s
    stepN(m, 30, makeInput({ x: 1, z: 1 }));
    assert.ok(Math.abs(m.state.speed - 4.5) < 0.05, `diagonal jog speed=${m.state.speed}`);

    // Sprint accelerates to ~8 m/s and drains stamina
    stepN(m, 30, makeInput({ z: -1, sprint: true }));
    assert.ok(Math.abs(m.state.speed - 8.0) < 0.08, `expected sprint ~8.0, got ${m.state.speed}`);
    assert.ok(m.state.stamina < 95, `expected sprint stamina drain, got ${m.state.stamina}`);

    // Friction decelerates smoothly back to 0 when input stops
    m.step(IDLE);
    assert.ok(m.state.speed > 5.0 && m.state.speed < 8.0, `expected smooth decel, got ${m.state.speed}`);
    stepN(m, 30, IDLE);
    assert.ok(m.state.speed < 1e-4, `expected full stop, got ${m.state.speed}`);

    // Holding sprint while idle must NOT drain stamina
    const stamBeforeIdleSprint = m.state.stamina;
    stepN(m, 10, makeInput({ sprint: true }));
    assert.ok(m.state.stamina >= stamBeforeIdleSprint, 'idle sprint must not drain stamina');
  });

  it('smoothly turns yaw toward world motion with 0=-Z and positive toward -X', () => {
    const m = createMovement(makeFlatGround());
    stepN(m, 10, IDLE);
    assert.equal(m.state.yaw, 0);

    // Move toward -X -> target yaw = atan2(1, 0) = +PI/2
    m.step(makeInput({ x: -1, z: 0 }));
    assert.ok(m.state.yaw > 0 && m.state.yaw < Math.PI / 2, `should smoothly approach +PI/2, got ${m.state.yaw}`);

    stepN(m, 45, makeInput({ x: -1, z: 0 }));
    assert.ok(Math.abs(m.state.yaw - Math.PI / 2) < 0.02, `expected +PI/2, got ${m.state.yaw}`);

    // Move toward +X -> target yaw = atan2(-1, 0) = -PI/2
    stepN(m, 60, makeInput({ x: 1, z: 0 }));
    assert.ok(Math.abs(m.state.yaw - (-Math.PI / 2)) < 0.02, `expected -PI/2, got ${m.state.yaw}`);

    // Move toward -Z -> target yaw = 0
    stepN(m, 60, makeInput({ x: 0, z: -1 }));
    assert.ok(Math.abs(m.state.yaw) < 0.02, `expected 0, got ${m.state.yaw}`);
  });

  it('jumps, allows air steering, hits ceiling cleanly, and never tunnels on high falls', () => {
    const arena = makeFlatGround();
    // Low overhang ceiling at z = -10, bottom at y = 2.4 (head height ~1.8 -> ~0.6m clearance)
    arena.obstacles.push({ kind: 'box', x: 0, y: 2.9, z: -10, hx: 3, hy: 0.5, hz: 3, yaw: 0 });
    const m = createMovement(arena, { x: 0, y: 0.05, z: 0 });
    stepN(m, 10, IDLE);

    // Jump from rest
    m.step(makeInput({ jump: true }));
    assert.equal(m.state.grounded, false);
    assert.ok(m.state.verticalSpeed > 7.5, `expected jump launch, got ${m.state.verticalSpeed}`);

    // Steer horizontally in mid-air
    let maxY = m.state.y;
    for (let i = 0; i < 60; i++) {
      m.step(makeInput({ x: 1 }));
      if (m.state.y > maxY) maxY = m.state.y;
    }
    assert.ok(maxY > 1.2 && maxY < 2.0, `expected jump peak ~1.5m, got ${maxY}`);
    assert.ok(m.state.x > 1.0, `expected air steering along +X, got x=${m.state.x}`);
    assert.equal(m.state.grounded, true, 'should have landed');
    assert.ok(Math.abs(m.state.y) < 0.02);

    // Ceiling bonk test under overhang
    m.reset({ x: 0, y: 0.05, z: -10 });
    stepN(m, 10, IDLE);
    m.step(makeInput({ jump: true }));
    let peakUnderCeiling = m.state.y;
    let stuckAtCeilingTicks = 0;
    for (let i = 0; i < 45; i++) {
      m.step(IDLE);
      if (m.state.y > peakUnderCeiling) peakUnderCeiling = m.state.y;
      if (m.state.y > 0.55 && m.state.verticalSpeed > 0.5) stuckAtCeilingTicks++;
    }
    assert.ok(peakUnderCeiling < 0.75, `should be blocked by ceiling at y=2.4 (feet ~0.6), got ${peakUnderCeiling}`);
    assert.ok(stuckAtCeilingTicks < 5, `should not stick to ceiling, stuckTicks=${stuckAtCeilingTicks}`);

    // No tunneling from high drop (y = 40 -> flat trimesh at y = 0)
    m.reset({ x: 0, y: 40, z: 0 });
    stepN(m, 180, IDLE);
    assert.equal(m.state.grounded, true, 'must land on trimesh without tunneling');
    assert.ok(Math.abs(m.state.y) < 0.02, `expected feet on y=0 after 40m fall, got y=${m.state.y}`);
  });
});

describe('Coyote time, jump buffer, dodge roll & stamina', () => {
  it('supports 100ms coyote time after stepping off a ledge and rejects after >100ms', () => {
    const arena = makeFlatGround();
    // Elevated platform from x=-3..3, z=-3..3, top at y=4.0
    arena.obstacles.push({ kind: 'box', x: 0, y: 2.0, z: 0, hx: 3, hy: 2.0, hz: 3, yaw: 0 });
    const m = createMovement(arena, { x: 0, y: 4.05, z: -2.0 });
    stepN(m, 12, IDLE);
    assert.equal(m.state.grounded, true);
    assert.ok(Math.abs(m.state.y - 4.0) < 0.03);

    // Run off the -Z edge until just airborne
    let ticksToLeave = 0;
    while (m.state.grounded && ticksToLeave < 60) {
      m.step(makeInput({ z: -1, sprint: true }));
      ticksToLeave++;
    }
    assert.equal(m.state.grounded, false, 'should have stepped off platform');

    // Wait 3 ticks (~50ms < 100ms coyote) and press jump -> MUST jump!
    stepN(m, 3, makeInput({ z: -1 }));
    assert.equal(m.state.grounded, false);
    m.step(makeInput({ z: -1, jump: true }));
    assert.ok(m.state.verticalSpeed > 7.0, `coyote jump should fire at ~50ms, got vy=${m.state.verticalSpeed}`);

    // Cannot double-jump 1 tick later while still within 100ms of ledge
    const vyBefore = m.state.verticalSpeed;
    m.step(makeInput({ z: -1, jump: true }));
    assert.ok(m.state.verticalSpeed < vyBefore, 'must not double-jump during coyote window');

    // Now test expiring coyote (>100ms = 8 ticks = 133ms)
    m.reset({ x: 0, y: 4.05, z: -2.0 });
    stepN(m, 12, IDLE);
    while (m.state.grounded) {
      m.step(makeInput({ z: -1, sprint: true }));
    }
    stepN(m, 8, makeInput({ z: -1 }));
    const vyBeforeExpired = m.state.verticalSpeed;
    m.step(makeInput({ z: -1, jump: true }));
    assert.ok(m.state.verticalSpeed < vyBeforeExpired, 'coyote jump must expire after 100ms');
  });

  it('supports 120ms jump buffering before landing and expires past 120ms', () => {
    const m = createMovement(makeFlatGround(), { x: 0, y: 0.05, z: 0 });
    stepN(m, 10, IDLE);

    // Measure exact jump duration until landing
    m.step(makeInput({ jump: true }));
    let airTicks = 0;
    while (!m.state.grounded && airTicks < 100) {
      m.step(IDLE);
      airTicks++;
    }
    assert.ok(airTicks > 30 && airTicks < 60, `unexpected airtime ${airTicks}`);

    // Test 1: Press jump 5 ticks (~83ms <= 120ms) before landing -> MUST auto-jump on landing!
    m.reset({ x: 0, y: 0.05, z: 0 });
    stepN(m, 10, IDLE);
    m.step(makeInput({ jump: true }));
    stepN(m, airTicks - 5, IDLE);
    assert.equal(m.state.grounded, false);
    m.step(makeInput({ jump: true })); // buffered 5 ticks early
    stepN(m, 6, IDLE);
    assert.equal(m.state.grounded, false, 'buffered jump should immediately launch again on landing');
    assert.ok(m.state.verticalSpeed > 6.5, `expected buffered launch vy, got ${m.state.verticalSpeed}`);

    // Test 2: Press jump 12 ticks (200ms > 120ms) before landing -> MUST NOT auto-jump
    m.reset({ x: 0, y: 0.05, z: 0 });
    stepN(m, 10, IDLE);
    m.step(makeInput({ jump: true }));
    stepN(m, airTicks - 12, IDLE);
    m.step(makeInput({ jump: true })); // too early (200ms > 120ms)
    stepN(m, 16, IDLE);
    assert.equal(m.state.grounded, true, 'expired jump buffer must not trigger on landing');
  });

  it('executes ~0.5s directional dodge roll (input dir or camera forward when idle) and 180ms dodge buffering', () => {
    const m = createMovement(makeFlatGround(), { x: 0, y: 0.05, z: 0 });
    stepN(m, 10, IDLE);

    // 1. Directional roll along +X
    const startX = m.state.x;
    m.step(makeInput({ x: 1, z: 0, dodge: true }));
    assert.ok(m.state.roll >= 0 && m.state.roll <= 1, `expected active roll progress, got ${m.state.roll}`);
    assert.equal(m.state.stamina, 75, 'roll should cost 25 stamina');

    let prevRoll = m.state.roll;
    let rollTicks = 1;
    while (m.state.roll >= 0 && rollTicks < 60) {
      m.step(IDLE);
      rollTicks++;
      if (m.state.roll >= 0) {
        assert.ok(m.state.roll > prevRoll, 'roll progress should increase monotonically');
        prevRoll = m.state.roll;
      }
    }
    assert.equal(rollTicks, 30, `expected 0.5s = 30 ticks roll duration, got ${rollTicks}`);
    assert.equal(m.state.roll, -1);
    assert.ok(m.state.x - startX > 3.5, `expected substantial roll burst distance, got ${m.state.x - startX}`);

    // 2. Idle roll uses camera forward (-sin(cameraYaw), -cos(cameraYaw))
    m.reset({ x: 0, y: 0.05, z: 0 });
    stepN(m, 10, IDLE);
    // cameraYaw = +PI/2 -> forward is (-1, 0) (-X)
    m.step(makeInput({ cameraYaw: Math.PI / 2, dodge: true }));
    stepN(m, 30, makeInput({ cameraYaw: Math.PI / 2 }));
    assert.ok(m.state.x < -3.5, `idle roll with cameraYaw=+PI/2 should move along -X, got x=${m.state.x}`);
    assert.ok(Math.abs(m.state.z) < 0.05, `idle roll along -X should keep z~0, got z=${m.state.z}`);

    // 3. 180ms dodge buffer: press dodge 6 ticks (~100ms <= 180ms) before roll ends -> chains immediately!
    m.reset({ x: 0, y: 0.05, z: 0 });
    stepN(m, 10, IDLE);
    m.step(makeInput({ z: -1, dodge: true })); // tick 1 of roll 1 (stamina=75)
    stepN(m, 23, IDLE); // tick 24 of roll 1 (6 ticks remaining = 100ms)
    assert.ok(m.state.roll > 0.7 && m.state.roll < 1.0);
    m.step(makeInput({ x: -1, dodge: true })); // tick 25: buffer 2nd dodge
    stepN(m, 5, IDLE); // ticks 26..30: roll 1 finishes on tick 30
    assert.equal(m.state.roll, -1);
    m.step(makeInput({ x: -1 })); // tick 31: buffered 2nd roll must start automatically!
    assert.ok(m.state.roll >= 0 && m.state.roll < 0.1, `buffered 2nd roll should fire immediately, got ${m.state.roll}`);
    assert.equal(m.state.stamina, 50, '2nd roll should spend another 25 stamina');

    // 4. Dodge pressed > 180ms early (15 ticks = 250ms before end) must NOT chain
    m.reset({ x: 0, y: 0.05, z: 0 });
    stepN(m, 10, IDLE);
    m.step(makeInput({ z: -1, dodge: true })); // tick 1
    stepN(m, 13, IDLE); // tick 14
    m.step(makeInput({ z: -1, dodge: true })); // tick 15: 15 ticks (250ms) before end
    stepN(m, 16, IDLE); // finish roll 1 + 1 extra tick
    assert.equal(m.state.roll, -1, 'expired dodge buffer must not trigger 2nd roll');

    // 5. Landing dodge buffer: press dodge ~100ms before landing from a jump -> rolls on landing!
    m.reset({ x: 0, y: 0.05, z: 0 });
    stepN(m, 10, IDLE);
    m.step(makeInput({ jump: true }));
    let airTicks = 0;
    while (!m.state.grounded && airTicks < 100) {
      m.step(IDLE);
      airTicks++;
    }
    m.reset({ x: 0, y: 0.05, z: 0 });
    stepN(m, 10, IDLE);
    m.step(makeInput({ jump: true }));
    stepN(m, airTicks - 6, IDLE); // 6 ticks = 100ms before landing (<= 180ms buffer)
    assert.equal(m.state.grounded, false);
    m.step(makeInput({ z: -1, dodge: true }));
    assert.equal(m.state.roll, -1, 'cannot roll while airborne');
    stepN(m, 8, makeInput({ z: -1 }));
    assert.ok(m.state.roll >= 0 && m.state.roll < 0.3, `buffered dodge must trigger on landing, got roll=${m.state.roll}`);
    assert.equal(m.state.stamina, 75);
  });

  it('handles stamina regen delay, regen rate, exhaustion lockout, and recovery', () => {
    const m = createMovement(makeFlatGround(), { x: 0, y: 0.05, z: 0 });
    stepN(m, 10, IDLE);

    // Spend 25 stamina via roll -> check regen delay holds stamina steady before regen starts
    m.step(makeInput({ z: -1, dodge: true }));
    assert.equal(m.state.stamina, 75);
    stepN(m, 40, IDLE); // 40 ticks (~0.67s < 0.75s regen delay)
    assert.equal(m.state.stamina, 75, 'stamina must not regen during regen delay');
    stepN(m, 30, IDLE); // now past 0.75s delay -> should have regenerated
    assert.ok(m.state.stamina > 80, `expected stamina regen after delay, got ${m.state.stamina}`);

    // Sprint continuously until exhausted (stamina hits 0)
    m.reset({ x: 0, y: 0.05, z: 0 });
    stepN(m, 10, IDLE);
    let ticks = 0;
    while (m.state.stamina > 0 && ticks < 500) {
      m.step(makeInput({ z: -1, sprint: true }));
      ticks++;
    }
    assert.equal(m.state.stamina, 0, 'continuous sprint should drain stamina to 0');

    // Keep holding sprint while exhausted: speed must drop to walk speed and dodge must be blocked
    stepN(m, 35, makeInput({ z: -1, sprint: true }));
    assert.ok(m.state.speed <= 4.6, `exhausted player must drop to walk speed, got ${m.state.speed}`);

    m.step(makeInput({ z: -1, sprint: true, dodge: true }));
    assert.equal(m.state.roll, -1, 'exhausted player cannot dodge roll');

    // Even while holding sprint, exhausted state allows stamina to regenerate after delay
    stepN(m, 65, makeInput({ z: -1, sprint: true }));
    assert.ok(m.state.stamina > 0, `stamina should regen while exhausted, got ${m.state.stamina}`);

    // Wait until fully recovered past exhaustion threshold (25) -> sprinting resumes!
    let recovered = false;
    for (let i = 0; i < 120; i++) {
      m.step(makeInput({ z: -1, sprint: true }));
      if (m.state.speed > 6.5) {
        recovered = true;
        break;
      }
    }
    assert.equal(recovered, true, 'sprinting should resume once exhaustion clears');
  });
});

describe('Slopes, 0.4m auto-step, and rock/wall sliding', () => {
  it('climbs a 30-degree slope smoothly and stays grounded going down', () => {
    const m = createMovement(makeRampArena(30), { x: 0, y: 0.05, z: 2 });
    stepN(m, 10, IDLE);
    assert.equal(m.state.grounded, true);

    // Walk up the 30-degree ramp toward -Z
    stepN(m, 180, makeInput({ z: -1, sprint: false }));
    assert.ok(m.state.y > 3.5, `should climb 30-deg slope smoothly, got y=${m.state.y}, z=${m.state.z}`);
    assert.equal(m.state.grounded, true);

    // Walk back down the ramp and verify snap-to-ground keeps character grounded
    let airborneCount = 0;
    for (let i = 0; i < 100; i++) {
      m.step(makeInput({ z: 1 }));
      if (!m.state.grounded) airborneCount++;
    }
    assert.equal(airborneCount, 0, `should stay grounded descending 30-deg slope, airborneTicks=${airborneCount}`);
    assert.ok(m.state.y < 1.5, `should have descended slope, got y=${m.state.y}`);
  });

  it('refuses to climb a steep 60-degree slope (>45 deg limit)', () => {
    const m = createMovement(makeRampArena(60), { x: 0, y: 0.05, z: 2 });
    stepN(m, 10, IDLE);

    stepN(m, 150, makeInput({ z: -1, sprint: true }));
    assert.ok(m.state.y < 0.8, `must not climb 60-deg cliff, got y=${m.state.y}, z=${m.state.z}`);
  });

  it('auto-steps onto a 0.4m curb without jumping, and blocks a 0.7m ledge until jumped', () => {
    const arena = makeFlatGround();
    // 0.4m tall step platform at z = -3..-9 (center y = 0.2, hy = 0.2 -> top at y = 0.4)
    arena.obstacles.push({ kind: 'box', x: 0, y: 0.2, z: -6, hx: 3, hy: 0.2, hz: 3, yaw: 0 });
    // 0.7m tall ledge at x = 6, z = -3..-9 (center y = 0.35, hy = 0.35 -> top at y = 0.7)
    arena.obstacles.push({ kind: 'box', x: 6, y: 0.35, z: -6, hx: 2, hy: 0.35, hz: 3, yaw: 0 });

    const m = createMovement(arena, { x: 0, y: 0.05, z: -1.5 });
    stepN(m, 10, IDLE);

    // Walk straight into 0.4m step -> should auto-step smoothly onto y = 0.4
    stepN(m, 60, makeInput({ z: -1 }));
    assert.ok(Math.abs(m.state.y - 0.4) < 0.04, `expected to auto-step onto y=0.4, got y=${m.state.y}, z=${m.state.z}`);
    assert.equal(m.state.grounded, true);

    // Walk straight into 0.7m ledge -> must be blocked (stays at y ~ 0)
    m.reset({ x: 6, y: 0.05, z: -1.5 });
    stepN(m, 10, IDLE);
    stepN(m, 60, makeInput({ z: -1 }));
    assert.ok(m.state.y < 0.1, `must not auto-step onto 0.7m ledge, got y=${m.state.y}`);
    assert.ok(m.state.z > -3.1, `must be stopped in front of 0.7m ledge, got z=${m.state.z}`);

    // Jumping onto the 0.7m ledge succeeds cleanly
    m.step(makeInput({ z: -1, jump: true }));
    stepN(m, 45, makeInput({ z: -1 }));
    assert.ok(Math.abs(m.state.y - 0.7) < 0.05, `should land on 0.7m ledge after jump, got y=${m.state.y}`);
    assert.equal(m.state.grounded, true);
  });

  it('climbs a consecutive multi-step staircase (0.34m rise, 0.44m tread) smoothly', () => {
    const arena = makeFlatGround();
    const stepCount = 6;
    const rise = 0.34;
    const tread = 0.44;
    for (let i = 0; i < stepCount; i++) {
      const top = rise * (i + 1);
      arena.obstacles.push({
        kind: 'box',
        x: 0,
        y: top / 2,
        z: -3 - i * tread,
        hx: 2,
        hy: top / 2,
        hz: tread / 2,
        yaw: 0,
      });
    }
    // Top landing beyond the staircase
    const topY = rise * stepCount;
    arena.obstacles.push({
      kind: 'box',
      x: 0,
      y: topY / 2,
      z: -3 - stepCount * tread - 1.5,
      hx: 2,
      hy: topY / 2,
      hz: 1.5,
      yaw: 0,
    });

    const m = createMovement(arena, { x: 0, y: 0.05, z: -1.5 });
    stepN(m, 10, IDLE);
    stepN(m, 80, makeInput({ z: -1 }));
    assert.ok(Math.abs(m.state.y - topY) < 0.05, `expected to climb staircase to y=${topY}, got y=${m.state.y}`);
    assert.equal(m.state.grounded, true);
  });

  it('slides cleanly along angled box walls and cylindrical rocks without snagging', () => {
    const arena = makeFlatGround();
    // Angled box wall rotated 35 deg around Y
    arena.obstacles.push({
      kind: 'box',
      x: 0,
      y: 1.5,
      z: -3,
      hx: 4,
      hy: 1.5,
      hz: 0.5,
      yaw: (35 * Math.PI) / 180,
    });
    // Cylindrical boulder at (10, 1.5, -3)
    arena.obstacles.push({
      kind: 'cylinder',
      x: 10,
      y: 1.5,
      z: -3,
      radius: 1.2,
      halfHeight: 1.5,
    });

    // 1. Walk straight -Z into angled wall -> should slide sideways along the wall
    const m = createMovement(arena, { x: 0, y: 0.05, z: -0.5 });
    stepN(m, 10, IDLE);
    stepN(m, 80, makeInput({ z: -1 }));
    assert.ok(Math.abs(m.state.x) > 1.5, `expected lateral slide along angled wall, got x=${m.state.x}, z=${m.state.z}`);

    // 2. Walk off-center into cylindrical boulder -> should slide around it and pass z < -3
    m.reset({ x: 10.6, y: 0.05, z: 0 });
    stepN(m, 10, IDLE);
    stepN(m, 100, makeInput({ z: -1 }));
    assert.ok(m.state.x > 11.2, `should slide around boulder +X side, got x=${m.state.x}`);
    assert.ok(m.state.z < -4.0, `should continue past boulder after sliding, got z=${m.state.z}`);
  });
});

describe('Camera sphere sweep cast() and reset()/dispose()', () => {
  it('casts against terrain, boxes, and cylinders while excluding the character collider', () => {
    const arena = makeFlatGround();
    // Wall box centered at z = -6, hz = 0.5 -> front face at z = -5.5
    arena.obstacles.push({ kind: 'box', x: 0, y: 2, z: -6, hx: 3, hy: 2, hz: 0.5, yaw: 0 });
    // Cylinder centered at x = 6, z = 0, radius = 1 -> near surface at x = 5
    arena.obstacles.push({ kind: 'cylinder', x: 6, y: 2, z: 0, radius: 1, halfHeight: 2 });

    const m = createMovement(arena, { x: 0, y: 0.05, z: 0 });
    stepN(m, 10, IDLE);

    // 1. Open sky miss returns maxDistance
    assert.equal(m.cast(0, 1.5, 0, 0, 1, 0, 10, 0.25), 10);

    // 2. Sweep toward wall at z = -5.5 from z = 0 with radius 0.25 -> TOI = 5.5 - 0.25 = 5.25
    const wallToi = m.cast(0, 1.5, 0, 0, 0, -1, 10, 0.25);
    assert.ok(Math.abs(wallToi - 5.25) < 0.03, `expected wall TOI ~5.25, got ${wallToi}`);

    // 3. Sweep toward cylinder at x = 5 from x = 0 with radius 0.25 -> TOI = 5.0 - 0.25 = 4.75
    const cylToi = m.cast(0, 1.5, 0, 1, 0, 0, 10, 0.25);
    assert.ok(Math.abs(cylToi - 4.75) < 0.03, `expected cylinder TOI ~4.75, got ${cylToi}`);

    // 4. Sweep downward toward terrain at y = 0 from y = 3 with radius 0.25 -> TOI = 2.75
    const groundToi = m.cast(0, 3, 2, 0, -1, 0, 10, 0.25);
    assert.ok(Math.abs(groundToi - 2.75) < 0.03, `expected terrain TOI ~2.75, got ${groundToi}`);

    // 5. Sweep directly THROUGH character capsule at (0, ~0.9, 0) must ignore character!
    const throughChar = m.cast(-2, 0.9, 0, 1, 0, 0, 4, 0.2);
    assert.equal(throughChar, 4, `cast must exclude character collider, got ${throughChar}`);

    // 6. Starting inside an obstacle returns nonnegative 0
    const insideWall = m.cast(0, 2, -6, 0, 0, -1, 5, 0.25);
    assert.equal(insideWall, 0);

    // 7. Zero radius falls back to exact raycast (wall at 5.5)
    const rayToi = m.cast(0, 1.5, 0, 0, 0, -1, 10, 0);
    assert.ok(Math.abs(rayToi - 5.5) < 0.02, `expected ray TOI ~5.5, got ${rayToi}`);

    // 8. Non-positive maxDistance returns 0
    assert.equal(m.cast(0, 1.5, 0, 0, 0, -1, 0, 0.25), 0);

    // 9. Rotated box obstacle (45 deg yaw) matches Three.js Y-rotation orientation
    const rotArena = makeFlatGround();
    // Thin wall of hx=4, hz=0.25 rotated 45 deg around Y at (0, 2, -6):
    // local +Z rotates toward (+sin 45, +cos 45); ray along -Z hits front face at z = -6 + 0.25 * sqrt(2)
    rotArena.obstacles.push({
      kind: 'box',
      x: 0,
      y: 2,
      z: -6,
      hx: 4,
      hy: 2,
      hz: 0.25,
      yaw: Math.PI / 4,
    });
    const rm = createMovement(rotArena, { x: 0, y: 0.05, z: 0 });
    const rotRayToi = rm.cast(0, 2, 0, 0, 0, -1, 10, 0);
    const expectedRotToi = 6 - 0.25 * Math.SQRT2;
    assert.ok(
      Math.abs(rotRayToi - expectedRotToi) < 0.02,
      `expected 45-deg rotated box ray TOI ~${expectedRotToi.toFixed(3)}, got ${rotRayToi.toFixed(3)}`,
    );
  });

  it('reset() clears position, velocity, roll, stamina, and buffered inputs while keeping state identity', () => {
    const m = createMovement(makeFlatGround(), { x: 0, y: 0.05, z: 0 });
    const stateRef = m.state;
    stepN(m, 10, IDLE);

    // Enter roll, drain stamina, turn yaw, buffer jump & dodge
    m.step(makeInput({ x: 1, z: 0, dodge: true }));
    stepN(m, 5, makeInput({ x: 1, sprint: true, jump: true, dodge: true }));
    assert.ok(m.state.roll >= 0);
    assert.ok(m.state.stamina < 100);
    assert.ok(Math.abs(m.state.yaw) > 0.1);

    // Reset to new spawn
    m.reset({ x: 12, y: 0.05, z: -8 });
    assert.equal(m.state, stateRef, 'readonly state object identity must be preserved');
    assert.equal(m.state.x, 12);
    assert.equal(m.state.y, 0.05);
    assert.equal(m.state.z, -8);
    assert.equal(m.state.yaw, 0);
    assert.equal(m.state.speed, 0);
    assert.equal(m.state.verticalSpeed, 0);
    assert.equal(m.state.grounded, false);
    assert.equal(m.state.roll, -1);
    assert.equal(m.state.stamina, 100);

    // Stepping IDLE after reset must NOT fire stale buffered jump or dodge!
    stepN(m, 15, IDLE);
    assert.equal(m.state.grounded, true);
    assert.equal(m.state.roll, -1);
    assert.equal(m.state.stamina, 100);
    assert.ok(Math.abs(m.state.x - 12) < 0.01);
    assert.ok(Math.abs(m.state.z - (-8)) < 0.01);

    // Double dispose is safe
    m.dispose();
    m.dispose();
  });

  it('uses STEP = 1/60', () => {
    assert.equal(STEP, 1 / 60);
  });

  it('pure math helpers satisfy angle, quaternion, timer, and roll curve invariants', () => {
    assert.ok(Math.abs(wrapAngle(Math.PI * 2)) < 1e-12);
    assert.ok(Math.abs(wrapAngle(-Math.PI * 3 / 2) - Math.PI / 2) < 1e-12);
    assert.ok(Math.abs(yawFromDirection(0, -1)) < 1e-12);
    assert.ok(Math.abs(yawFromDirection(-1, 0) - Math.PI / 2) < 1e-12);
    assert.ok(Math.abs(yawFromDirection(1, 0) - (-Math.PI / 2)) < 1e-12);

    // Shortest-arc wrap across +/-PI boundary
    const stepped = stepYaw(Math.PI - 0.1, -Math.PI + 0.1, 14, STEP);
    assert.ok(Math.abs(stepped) > Math.PI - 0.2, `expected shortest arc across PI, got ${stepped}`);

    assert.ok(rollSpeedAt(0) > rollSpeedAt(0.5));
    assert.ok(rollSpeedAt(0.5) > rollSpeedAt(1));
    assert.equal(decrementTimer(1e-6, 0), 0);

    const q = yawToQuatY(Math.PI / 2);
    assert.ok(Math.abs(q.x) < 1e-12 && Math.abs(q.z) < 1e-12);
    assert.ok(Math.abs(q.y - Math.SQRT1_2) < 1e-12 && Math.abs(q.w - Math.SQRT1_2) < 1e-12);
  });
});

function roundTripCheckpoint(cp: MovementCheckpoint): MovementCheckpoint {
  return JSON.parse(JSON.stringify(cp)) as MovementCheckpoint;
}

function makeProgressedPolluted(arena: MovementArena, spawn: { x: number; y: number; z: number }): Movement {
  const m = createMovement(arena, spawn);
  stepN(m, 15, IDLE);
  // Drive into sprint, exhaust stamina, recover past exhaustion, enter roll, and buffer jump + dodge
  for (let i = 0; i < 360; i++) {
    m.step(makeInput({ x: Math.SQRT1_2, z: -Math.SQRT1_2, cameraYaw: 1.2, sprint: true }));
    if (m.state.stamina <= 0) break;
  }
  stepN(m, 110, IDLE);
  m.step(makeInput({ x: -1, z: 0, cameraYaw: 0.7, dodge: true }));
  stepN(m, 6, makeInput({ x: -1, z: 0, cameraYaw: 0.7, jump: true, dodge: true }));
  return m;
}

describe('Movement save() / restore() checkpointing', () => {
  it('produces a flat JSON-serializable checkpoint, retains state identity on restore, and handles dispose safely', () => {
    const m = createMovement(makeFlatGround(), { x: 0, y: 0.05, z: 0 });
    const stateRef = m.state;
    stepN(m, 12, IDLE);
    // Idle roll at cameraYaw=0 exercises -Math.sin(0) === -0 normalization
    m.step(makeInput({ cameraYaw: 0, dodge: true }));
    stepN(m, 5, makeInput({ x: 0.5, z: -0.5, sprint: true, jump: true }));

    const cp = m.save();
    for (const [k, v] of Object.entries(cp)) {
      assert.ok(
        (typeof v === 'number' && Number.isFinite(v)) || typeof v === 'boolean',
        `checkpoint field ${k} must be flat finite number or boolean, got ${String(v)}`,
      );
    }

    const serialized = roundTripCheckpoint(cp);
    assert.deepEqual(serialized, cp, 'checkpoint must survive JSON round-trip identically');

    // Mutate instance away, then restore and confirm state object identity and values
    stepN(m, 40, makeInput({ x: 1, z: 0, sprint: true }));
    assert.notDeepEqual(m.state, {
      x: cp.x,
      y: cp.y,
      z: cp.z,
      yaw: cp.yaw,
      speed: cp.speed,
      verticalSpeed: cp.verticalSpeed,
      grounded: cp.grounded,
      roll: cp.roll,
      stamina: cp.stamina,
    });

    m.restore(serialized);
    assert.equal(m.state, stateRef, 'restore() must retain readonly state reference');
    assert.deepEqual(m.save(), serialized, 'restored checkpoint must match immediately');

    // Disposed instances ignore restore and do not crash on save
    m.dispose();
    const afterDispose = m.save();
    assert.equal(afterDispose.x, serialized.x);
    m.restore(serialized);
  });

  it('restores fresh unstepped checkpoint into a progressed instance and vice versa with bit-exact replay', () => {
    const arena = makeFlatGround();
    arena.obstacles.push(
      { kind: 'box', x: 2.5, y: 1, z: -4, hx: 1, hy: 1, hz: 1, yaw: 0.35 },
      { kind: 'cylinder', x: -2, y: 1, z: -6, radius: 0.8, halfHeight: 1 },
    );

    const freshRef = createMovement(arena, { x: 0, y: 0.05, z: 0 });
    const freshCp = roundTripCheckpoint(freshRef.save());
    assert.equal(freshCp.groundedHelpersEnabled, false);

    // Progressed instance (groundedHelpersEnabled=true, active roll/buffers) restores fresh checkpoint
    const progressed = makeProgressedPolluted(arena, { x: 12, y: 0.05, z: 8 });
    assert.equal(progressed.save().groundedHelpersEnabled, true);
    progressed.restore(freshCp);
    assert.deepEqual(progressed.state, freshRef.state);

    const script: MoveInput[] = [];
    for (let t = 0; t < 150; t++) {
      const angle = t * 0.04;
      script.push(makeInput({
        x: Math.sin(angle) * 0.9,
        z: -Math.cos(angle) * 0.9,
        cameraYaw: angle,
        sprint: t >= 15 && t < 80,
        jump: t === 30 || t === 95,
        dodge: t === 55 || t === 120,
      }));
    }

    for (let t = 0; t < script.length; t++) {
      freshRef.step(script[t]);
      progressed.step(script[t]);
      assert.deepEqual(progressed.state, freshRef.state, `progressed->fresh diverged at tick ${t}`);
    }
    assert.deepEqual(progressed.save(), freshRef.save());

    // Conversely, fresh instance at another spawn restores progressed checkpoint mid-run
    const midCp = roundTripCheckpoint(freshRef.save());
    const freshRestore = createMovement(arena, { x: -18, y: 4, z: 15 });
    freshRestore.restore(midCp);

    for (let t = 0; t < 120; t++) {
      const inp = makeInput({
        x: Math.cos(t * 0.07),
        z: -Math.sin(t * 0.05),
        cameraYaw: t * 0.03,
        sprint: t < 50,
        jump: t === 10 || t === 65,
        dodge: t === 35 || t === 90,
      });
      freshRef.step(inp);
      freshRestore.step(inp);
      assert.deepEqual(freshRestore.state, freshRef.state, `fresh->progressed diverged at tick ${t}`);
    }
    assert.deepEqual(freshRestore.save(), freshRef.save());
  });

  it('replays coyote time, jump buffer, dodge buffer, exhaustion/regen, and slope/autostep helpers identically', () => {
    // 1. Coyote time preservation after stepping off a ledge
    {
      const arena = makeFlatGround();
      arena.obstacles.push({ kind: 'box', x: 0, y: 2.0, z: 0, hx: 3, hy: 2.0, hz: 3, yaw: 0 });
      const ref = createMovement(arena, { x: 0, y: 4.05, z: -2.0 });
      stepN(ref, 12, IDLE);
      while (ref.state.grounded) {
        ref.step(makeInput({ z: -1, sprint: true }));
      }
      stepN(ref, 2, makeInput({ z: -1 }));
      const cp = roundTripCheckpoint(ref.save());
      assert.ok(cp.coyoteTimer > 0 && !cp.grounded);

      const fresh = createMovement(arena, { x: 10, y: 0.05, z: 10 });
      const polluted = makeProgressedPolluted(arena, { x: -10, y: 0.05, z: 10 });
      fresh.restore(cp);
      polluted.restore(cp);

      const tail = [
        makeInput({ z: -1 }),
        makeInput({ z: -1, jump: true }),
        ...Array.from({ length: 45 }, () => makeInput({ x: 0.4, z: -0.8 })),
      ];
      let maxY = ref.state.y;
      for (let i = 0; i < tail.length; i++) {
        ref.step(tail[i]);
        fresh.step(tail[i]);
        polluted.step(tail[i]);
        if (ref.state.y > maxY) maxY = ref.state.y;
        assert.deepEqual(fresh.state, ref.state, `coyote fresh diverged at ${i}`);
        assert.deepEqual(polluted.state, ref.state, `coyote polluted diverged at ${i}`);
      }
      assert.ok(maxY > 5.0, `coyote jump should have launched cleanly above 5m, got maxY=${maxY}`);
    }

    // 2. Jump buffer preservation before landing
    {
      const arena = makeFlatGround();
      const ref = createMovement(arena, { x: 0, y: 0.05, z: 0 });
      stepN(ref, 10, IDLE);
      ref.step(makeInput({ jump: true }));
      while (ref.state.verticalSpeed > -7.0) {
        ref.step(IDLE);
      }
      ref.step(makeInput({ jump: true })); // buffer jump near touchdown
      const cp = roundTripCheckpoint(ref.save());
      assert.ok(cp.jumpBufferTimer > 0 && !cp.grounded);

      const fresh = createMovement(arena, { x: 5, y: 0.05, z: 5 });
      const polluted = makeProgressedPolluted(arena, { x: -5, y: 0.05, z: 5 });
      fresh.restore(cp);
      polluted.restore(cp);

      let launched = false;
      for (let i = 0; i < 30; i++) {
        ref.step(IDLE);
        fresh.step(IDLE);
        polluted.step(IDLE);
        if (ref.state.verticalSpeed > 6.5) launched = true;
        assert.deepEqual(fresh.state, ref.state, `jump buffer fresh diverged at ${i}`);
        assert.deepEqual(polluted.state, ref.state, `jump buffer polluted diverged at ${i}`);
      }
      assert.equal(launched, true, 'buffered jump must fire after restore');
    }

    // 3. Dodge buffer + mid-roll chaining preservation
    {
      const arena = makeFlatGround();
      const ref = createMovement(arena, { x: 0, y: 0.05, z: 0 });
      stepN(ref, 10, IDLE);
      ref.step(makeInput({ z: -1, dodge: true }));
      stepN(ref, 23, IDLE);
      ref.step(makeInput({ x: -1, dodge: true })); // buffer 2nd roll
      const cp = roundTripCheckpoint(ref.save());
      assert.ok(cp.rolling && cp.dodgeBufferTimer > 0);

      const fresh = createMovement(arena, { x: 8, y: 0.05, z: 8 });
      const polluted = makeProgressedPolluted(arena, { x: -8, y: 0.05, z: 8 });
      fresh.restore(cp);
      polluted.restore(cp);

      let secondRollSeen = false;
      for (let i = 0; i < 45; i++) {
        const inp = makeInput({ x: -1 });
        ref.step(inp);
        fresh.step(inp);
        polluted.step(inp);
        if (i >= 5 && ref.state.roll >= 0) secondRollSeen = true;
        assert.deepEqual(fresh.state, ref.state, `dodge buffer fresh diverged at ${i}`);
        assert.deepEqual(polluted.state, ref.state, `dodge buffer polluted diverged at ${i}`);
      }
      assert.equal(secondRollSeen, true, 'buffered 2nd roll must fire after restore');
    }

    // 4. Exhaustion lockout & stamina regen delay preservation
    {
      const arena = makeFlatGround();
      const ref = createMovement(arena, { x: 0, y: 0.05, z: 0 });
      stepN(ref, 10, IDLE);
      while (ref.state.stamina > 0) {
        ref.step(makeInput({ z: -1, sprint: true }));
      }
      stepN(ref, 15, makeInput({ z: -1, sprint: true }));
      const cpDelay = roundTripCheckpoint(ref.save());
      assert.equal(cpDelay.exhausted, true);
      assert.ok(cpDelay.staminaRegenDelay > 0);

      const fresh = createMovement(arena, { x: 4, y: 0.05, z: 4 });
      const polluted = makeProgressedPolluted(arena, { x: -4, y: 0.05, z: 4 });
      fresh.restore(cpDelay);
      polluted.restore(cpDelay);

      for (let i = 0; i < 160; i++) {
        const inp = makeInput({ z: -1, sprint: true, dodge: i === 20 });
        ref.step(inp);
        fresh.step(inp);
        polluted.step(inp);
        assert.deepEqual(fresh.state, ref.state, `exhaustion fresh diverged at ${i}`);
        assert.deepEqual(polluted.state, ref.state, `exhaustion polluted diverged at ${i}`);
      }
      assert.equal(ref.save().exhausted, false, 'should have recovered from exhaustion');
      assert.ok(ref.state.speed > 7.5, 'sprint should resume after exhaustion recovery');
    }

    // 5. Slope descent & 0.4m autostep (groundedHelpersEnabled synced to Rapier controller)
    {
      const rampArena = makeRampArena(30);
      const ref = createMovement(rampArena, { x: 0, y: 0.05, z: 2 });
      stepN(ref, 10, IDLE);
      stepN(ref, 140, makeInput({ z: -1 }));
      stepN(ref, 10, makeInput({ z: 1 })); // start descending 30-deg slope
      const cp = roundTripCheckpoint(ref.save());
      assert.equal(cp.groundedHelpersEnabled, true);
      assert.equal(cp.grounded, true);

      // Fresh instance has groundedHelpersEnabled=false on its KCC before restore
      const fresh = createMovement(rampArena, { x: 0, y: 5, z: 5 });
      fresh.restore(cp);

      for (let i = 0; i < 90; i++) {
        const inp = makeInput({ z: 1 });
        ref.step(inp);
        fresh.step(inp);
        assert.equal(fresh.state.grounded, true, `slope descent lost ground at ${i}`);
        assert.deepEqual(fresh.state, ref.state, `slope descent diverged at ${i}`);
      }

      const stepArena = makeFlatGround();
      stepArena.obstacles.push({ kind: 'box', x: 0, y: 0.2, z: -6, hx: 3, hy: 0.2, hz: 3, yaw: 0 });
      const sRef = createMovement(stepArena, { x: 0, y: 0.05, z: -2.2 });
      stepN(sRef, 10, IDLE);
      stepN(sRef, 8, makeInput({ z: -1 }));
      const sCp = roundTripCheckpoint(sRef.save());
      assert.equal(sCp.groundedHelpersEnabled, true);

      const sFresh = createMovement(stepArena, { x: 10, y: 5, z: 10 });
      sFresh.restore(sCp);
      for (let i = 0; i < 45; i++) {
        const inp = makeInput({ z: -1 });
        sRef.step(inp);
        sFresh.step(inp);
        assert.deepEqual(sFresh.state, sRef.state, `autostep diverged at ${i}`);
      }
      assert.ok(Math.abs(sFresh.state.y - 0.4) < 0.04, `should auto-step onto 0.4m curb, got y=${sFresh.state.y}`);
    }
  });

  it('replays deterministically against the real Emerald Reach collision map across many phases from fresh and progressed instances', () => {
    const arena = buildArena();
    const spawn = { ...SPAWN, y: groundHeight(SPAWN.x, SPAWN.z) + 0.08 };
    const farSpawn = { x: -18, y: groundHeight(-18, 12) + 0.5, z: 12 };
    const otherSpawn = { x: 14, y: groundHeight(14, 10) + 0.1, z: 10 };

    // Build a rich 600-tick input script covering settle, jog, sprint, jump, roll, slopes, exhaustion, regen
    const inputs: MoveInput[] = [];
    for (let t = 0; t < 600; t++) {
      if (t < 15) {
        inputs.push(IDLE);
      } else if (t < 60) {
        // Jog north-northwest along terrain slope
        inputs.push(makeInput({ x: -0.35, z: -Math.sqrt(1 - 0.35 * 0.35), cameraYaw: 0.35 }));
      } else if (t < 140) {
        // Sprint with a jump mid-way
        inputs.push(makeInput({
          x: -0.25,
          z: -Math.sqrt(1 - 0.25 * 0.25),
          cameraYaw: 0.25,
          sprint: true,
          jump: t === 85,
        }));
      } else if (t < 195) {
        // Directional dodge roll + buffered chain roll
        inputs.push(makeInput({
          x: Math.SQRT1_2,
          z: -Math.SQRT1_2,
          cameraYaw: -Math.PI / 4,
          dodge: t === 140 || t === 165,
        }));
      } else if (t < 245) {
        // Idle regen delay then active stamina regen
        inputs.push(IDLE);
      } else if (t < 500) {
        // Continuous curved sprint across uneven terrain to drive exhaustion + slope climb/descent
        const angle = (t - 245) * 0.025;
        inputs.push(makeInput({
          x: Math.sin(angle),
          z: -Math.cos(angle),
          cameraYaw: -angle,
          sprint: true,
          jump: t === 320 || t === 410,
          dodge: t === 360,
        }));
      } else {
        // Recovery jog + final roll & jump
        inputs.push(makeInput({
          x: 0.6,
          z: 0.8,
          cameraYaw: 2.2,
          sprint: t > 550,
          jump: t === 535,
          dodge: t === 565,
        }));
      }
    }

    // Record full reference trajectory and checkpoints at many distinct phases
    const captureTicks = new Set([
      0,   // fresh unstepped spawn
      15,  // settled idle on terrain
      30,  // mid-acceleration jog on slope
      75,  // sprinting with stamina drain
      92,  // mid-jump ascending
      112, // mid-jump descending
      142, // early roll
      155, // mid roll
      166, // roll with buffered 2nd dodge
      205, // stamina regen delay
      235, // active stamina regeneration
      325, // sprint-jump airborne
      450, // exhausted / low-stamina curved slope traversal
      520, // recovering jog on terrain
    ]);

    const ref = createMovement(arena, spawn);
    const statesByTick: ReturnType<Movement['save']>[] = [];
    const checkpoints = new Map<number, MovementCheckpoint>();

    if (captureTicks.has(0)) {
      checkpoints.set(0, roundTripCheckpoint(ref.save()));
    }
    for (let t = 0; t < inputs.length; t++) {
      ref.step(inputs[t]);
      statesByTick.push(ref.save());
      if (captureTicks.has(t + 1)) {
        checkpoints.set(t + 1, roundTripCheckpoint(ref.save()));
      }
    }

    // Sanity-check that we actually hit all expected gameplay phases on the real map
    assert.equal(checkpoints.get(0)!.grounded, false);
    assert.equal(checkpoints.get(15)!.grounded, true);
    assert.ok(checkpoints.get(75)!.speed > 7.5, 'expected sprint phase');
    assert.ok(!checkpoints.get(92)!.grounded && checkpoints.get(92)!.verticalSpeed > 0, 'expected ascending jump phase');
    assert.ok(!checkpoints.get(112)!.grounded && checkpoints.get(112)!.verticalSpeed < 0, 'expected descending jump phase');
    assert.ok(checkpoints.get(142)!.rolling && checkpoints.get(142)!.roll >= 0, 'expected active roll phase');
    assert.ok(checkpoints.get(166)!.dodgeBufferTimer > 0, 'expected buffered dodge phase');
    assert.ok(checkpoints.get(205)!.staminaRegenDelay > 0, 'expected stamina regen delay phase');
    assert.ok(checkpoints.get(235)!.staminaRegenDelay === 0 && checkpoints.get(235)!.stamina < 100, 'expected active stamina regen phase');
    assert.equal(checkpoints.get(450)!.exhausted, true, 'expected exhausted phase');

    // Replay from EVERY captured checkpoint into BOTH a fresh instance and a progressed instance
    const replayWindow = 80;
    const progressed = makeProgressedPolluted(arena, otherSpawn);

    for (const [startTick, cp] of checkpoints) {
      const fresh = createMovement(arena, farSpawn);
      fresh.restore(cp);
      progressed.restore(cp);

      const endTick = Math.min(inputs.length, startTick + replayWindow);
      for (let t = startTick; t < endTick; t++) {
        const inp = inputs[t];
        fresh.step(inp);
        progressed.step(inp);

        const expected = statesByTick[t];
        assert.deepEqual(
          fresh.save(),
          expected,
          `real-map fresh replay from phase tick ${startTick} diverged at tick ${t}`,
        );
        assert.deepEqual(
          progressed.save(),
          expected,
          `real-map progressed replay from phase tick ${startTick} diverged at tick ${t}`,
        );
      }
      fresh.dispose();
      // Remove disposed fresh instance from activeMovements bookkeeping
      const idx = activeMovements.indexOf(fresh);
      if (idx >= 0) activeMovements.splice(idx, 1);
    }
  });
});
