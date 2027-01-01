import assert from 'node:assert/strict'
import { describe, it } from 'node:test'
import { buildArena, groundHeight } from '../src/arena'
import { SKILLS } from '../src/combat/catalog'
import { CombatWorld, isCombatIntent, type CombatActor } from '../src/combat/simulation'
import { TRAINING, muzzle, type CombatCast } from '../src/combat/training'
import type { CombatButton, CombatEvent, CombatFrame, CombatIntent } from '../src/combat/types'
import { Movement, initPhysics, type MovementState } from '../src/movement'

const OPEN_CAST: CombatCast = (_x, _y, _z, _dx, _dy, _dz, maxDistance) => maxDistance
const WALL_AT_1M: CombatCast = (_x, _y, _z, _dx, _dy, _dz, maxDistance) => Math.min(maxDistance, 1.0)

function makeState(overrides: Partial<MovementState> = {}): MovementState {
  return {
    x: TRAINING.x,
    y: TRAINING.y,
    z: TRAINING.z + 2.1,
    yaw: 0,
    speed: 0,
    verticalSpeed: 0,
    grounded: true,
    roll: -1,
    stamina: 100,
    ...overrides,
  }
}

function aimAt(fromState: MovementState, targetY: number): { yaw: number; pitch: number } {
  const origin = muzzle({ x: fromState.x, y: fromState.y, z: fromState.z })
  const dx = TRAINING.x - origin.x
  const dy = targetY - origin.y
  const dz = TRAINING.z - origin.z
  const horiz = Math.hypot(dx, dz)
  return {
    yaw: Math.atan2(-dx, -dz),
    pitch: Math.atan2(dy, horiz),
  }
}

function makeActor(
  id: string,
  stateOverrides: Partial<MovementState> = {},
  cast: CombatCast = OPEN_CAST,
  onLunge?: (yaw: number) => void,
): { actor: CombatActor; state: MovementState; lunges: number[] } {
  const state = makeState(stateOverrides)
  const lunges: number[] = []
  const actor: CombatActor = {
    id,
    state,
    cast,
    lunge: (yaw: number) => {
      lunges.push(yaw)
      onLunge?.(yaw)
    },
  }
  return { actor, state, lunges }
}

function stepN(world: CombatWorld, actors: readonly CombatActor[], count: number): {
  last: CombatFrame
  events: CombatEvent[]
  frames: CombatFrame[]
} {
  const events: CombatEvent[] = []
  const frames: CombatFrame[] = []
  let last!: CombatFrame
  for (let i = 0; i < count; i++) {
    last = world.step(actors)
    frames.push(last)
    events.push(...last.events)
  }
  return { last, events, frames }
}

describe('Combat catalog & weapons.json', () => {
  it('exports SKILLS for spear and bow in exact 1..4 order matching docs/02', () => {
    assert.deepEqual(
      SKILLS.spear.map((s) => [s.name, s.action]),
      [
        ['Shock Lunge', 'lunge'],
        ['Pulse Taunt', 'taunt'],
        ['Arc Slam', 'slam'],
        ['Aegis Dome', 'dome'],
      ],
    )
    assert.deepEqual(
      SKILLS.bow.map((s) => [s.name, s.action]),
      [
        ['Fire Arrow', 'fire'],
        ['Frost Arrow', 'frost'],
        ['Tearblast Shot', 'tear'],
        ['Volley Rain', 'volley'],
      ],
    )
    for (const weapon of ['spear', 'bow'] as const) {
      assert.equal(SKILLS[weapon].length, 4)
      for (const skill of SKILLS[weapon]) {
        assert.ok(skill.cooldownMs > 0 && Number.isInteger(skill.cooldownMs))
      }
    }
  })
})

describe('isCombatIntent validation', () => {
  const VALID_BUTTONS: CombatButton[] = [
    'press', 'release', 'secondary', 'lower', 'swap',
    'skill1', 'skill2', 'skill3', 'skill4', 'aim', 'cancel',
  ]

  it('accepts all valid CombatButton intents with finite yaw and clamped pitch', () => {
    for (let i = 0; i < VALID_BUTTONS.length; i++) {
      const intent: CombatIntent = {
        seq: i + 1,
        kind: VALID_BUTTONS[i]!,
        yaw: -12.5 + i * 3.1,
        pitch: i % 2 === 0 ? Math.PI * 0.5 : -Math.PI * 0.5,
      }
      assert.equal(isCombatIntent(intent), true)
    }
  })

  it('rejects malformed, non-positive seq, invalid kind, or non-finite/extreme angles', () => {
    const base: CombatIntent = { seq: 1, kind: 'press', yaw: 0, pitch: 0 }
    for (const bad of [null, undefined, 0, 'press', [], {}]) {
      assert.equal(isCombatIntent(bad), false)
    }
    for (const badSeq of [0, -1, 1.5, NaN, Infinity, Number.MAX_SAFE_INTEGER + 1, '1']) {
      assert.equal(isCombatIntent({ ...base, seq: badSeq }), false)
    }
    for (const badKind of ['', 'attack', 'roll', 'skill5', 1, null]) {
      assert.equal(isCombatIntent({ ...base, kind: badKind }), false)
    }
    for (const badYaw of [NaN, Infinity, -Infinity, '0']) {
      assert.equal(isCombatIntent({ ...base, yaw: badYaw }), false)
    }
    for (const badPitch of [NaN, Infinity, -Infinity, 2.5, -2.5, '0']) {
      assert.equal(isCombatIntent({ ...base, pitch: badPitch }), false)
    }
  })
})

describe('CombatWorld initial state, auto-holster, swap & peaceful practice site', () => {
  it('keeps the camera facing after many turns while publishing bounded aim angles', () => {
    const world = new CombatWorld()
    world.join('scout')
    const { actor } = makeActor('scout')
    let seq = 0
    for (const yaw of [0.72, 50 * Math.PI + 0.72, -50 * Math.PI - 0.72, 1e14]) {
      world.command('scout', { seq: ++seq, kind: 'aim', yaw, pitch: 0 })
      const pose = world.step([actor]).fighters[0]!
      assert.ok(Math.abs(pose.yaw) <= Math.PI)
      assert.ok(Math.abs(Math.cos(pose.yaw) - Math.cos(yaw)) < 1e-10)
      assert.ok(Math.abs(Math.sin(pose.yaw) - Math.sin(yaw)) < 1e-10)
    }
  })

  it('starts holstered on spear, keeps unused dummy quiet, and auto-holsters after 5s idle', () => {
    const world = new CombatWorld()
    world.join('solo')
    const { actor } = makeActor('solo')

    // Walking right next to an unused dummy for 3 seconds must never trigger hazards or hurt player
    const initial = stepN(world, [actor], 60)
    assert.equal(initial.last.tick, 60)
    assert.equal(initial.last.target.warningMs, -1)
    assert.equal(initial.last.target.hp, initial.last.target.maxHp)
    assert.equal(initial.events.length, 0)

    const self = initial.last.fighters[0]!
    assert.equal(self.id, 'solo')
    assert.equal(self.weapon, 'spear')
    assert.equal(self.equipped, false)
    assert.equal(self.action, 'idle')
    assert.equal(self.hp, 100)
    assert.equal(self.charge, 0)

    // Continuous aim steering updates direction without equipping holstered weapon
    world.command('solo', { seq: 1, kind: 'aim', yaw: 0.75, pitch: 0.2 })
    const aimed = world.step([actor])
    assert.equal(aimed.fighters[0]!.equipped, false)
    assert.equal(aimed.fighters[0]!.yaw, 0.75)
    assert.equal(aimed.fighters[0]!.pitch, 0.2)
    assert.equal(aimed.fighters[0]!.ack, 1)

    // Swap takes 500ms (10 ticks), names destination weapon immediately, emits 'swap'
    world.command('solo', { seq: 2, kind: 'swap', yaw: 0.75, pitch: 0 })
    const swapStart = world.step([actor])
    assert.equal(swapStart.fighters[0]!.weapon, 'bow')
    assert.equal(swapStart.fighters[0]!.action, 'swap')
    assert.equal(swapStart.fighters[0]!.equipped, true)
    assert.equal(swapStart.fighters[0]!.durationMs, 500)
    assert.equal(swapStart.fighters[0]!.progress, 0)
    assert.ok(swapStart.events.some((e) => e.kind === 'swap' && e.source === 'solo'))

    // Mid-swap at 250ms (5 ticks later)
    const midSwap = stepN(world, [actor], 5).last
    assert.equal(midSwap.fighters[0]!.action, 'swap')
    assert.ok(Math.abs(midSwap.fighters[0]!.progress - 0.5) < 1e-6)

    // Swap finishes at 500ms (5 more ticks)
    const swapDone = stepN(world, [actor], 5).last
    assert.equal(swapDone.fighters[0]!.action, 'idle')
    assert.equal(swapDone.fighters[0]!.weapon, 'bow')
    assert.equal(swapDone.fighters[0]!.equipped, true)

    // Auto-holster after 5000ms (100 ticks) of idle disengage
    const almostHolstered = stepN(world, [actor], 99).last
    assert.equal(almostHolstered.fighters[0]!.equipped, true)
    const holstered = world.step([actor])
    assert.equal(holstered.fighters[0]!.equipped, false)
  })
})

describe('Spear 3-hit combo, 180ms buffering, roll recovery cancel & cover occlusion', () => {
  it('chains thrust1 -> thrust2 -> thrust3 via 180ms buffer and builds charge', () => {
    const world = new CombatWorld()
    world.join('p1')
    const { actor, state } = makeActor('p1')
    const aim = aimAt(state, TRAINING.y + TRAINING.bodyHeight)

    // Trigger thrust1
    world.command('p1', { seq: 1, kind: 'press', yaw: aim.yaw, pitch: 0 })
    const f0 = world.step([actor])
    assert.equal(f0.fighters[0]!.action, 'thrust1')

    // Hit lands after 100ms windup (2 ticks)
    const hit1 = stepN(world, [actor], 2)
    assert.ok(hit1.events.some((e) => e.kind === 'swing' && e.action === 'thrust1'))
    const dmg1 = hit1.events.find((e) => e.kind === 'hit' && e.action === 'thrust1')
    assert.ok(dmg1 && dmg1.amount > 0 && dmg1.target === 'dummy')
    assert.ok(hit1.last.fighters[0]!.charge > 0)
    // First hit engages dummy and starts 1150ms telegraph
    assert.equal(hit1.last.target.warningMs, TRAINING.windupMs)

    // Buffer second press at 150ms (150ms before chainMs=300ms -> within 180ms buffer!)
    stepN(world, [actor], 1) // elapsed = 150ms
    world.command('p1', { seq: 2, kind: 'press', yaw: aim.yaw, pitch: 0 })
    const chained = stepN(world, [actor], 3) // reaches elapsed=300ms -> chains into thrust2
    assert.equal(chained.last.fighters[0]!.action, 'thrust2')

    // Land thrust2 hit and buffer thrust3 within 180ms of chainMs
    const hit2 = stepN(world, [actor], 3) // elapsed=150ms (hit landed at 100ms)
    assert.ok(hit2.events.some((e) => e.kind === 'hit' && e.action === 'thrust2'))
    world.command('p1', { seq: 3, kind: 'press', yaw: aim.yaw, pitch: 0 })
    const chained3 = stepN(world, [actor], 3) // chains into thrust3
    assert.equal(chained3.last.fighters[0]!.action, 'thrust3')

    // Land thrust3 finisher (150ms windup = 3 ticks)
    const hit3 = stepN(world, [actor], 3)
    const dmg3 = hit3.events.find((e) => e.kind === 'hit' && e.action === 'thrust3')
    assert.ok(dmg3 && dmg3.amount > dmg1.amount)
  })

  it('roll interrupts attack recovery immediately without cancelling swap', () => {
    const world = new CombatWorld()
    world.join('p1')
    const { actor, state } = makeActor('p1')
    const aim = aimAt(state, TRAINING.y + TRAINING.bodyHeight)

    world.command('p1', { seq: 1, kind: 'press', yaw: aim.yaw, pitch: 0 })
    stepN(world, [actor], 4) // 150ms elapsed: hit fired, now in recovery
    assert.equal(world.step([actor]).fighters[0]!.action, 'thrust1')

    // Start rolling -> immediately interrupts recovery to idle and grants i-frames
    state.roll = 0.05
    const rolled = world.step([actor])
    assert.equal(rolled.fighters[0]!.action, 'idle')
    assert.ok(rolled.fighters[0]!.iFramesUntilTick >= rolled.tick)

    // Swapping during a roll must NOT be interrupted by rolling
    world.command('p1', { seq: 2, kind: 'swap', yaw: aim.yaw, pitch: 0 })
    state.roll = 0.25
    const swapInRoll = world.step([actor])
    assert.equal(swapInRoll.fighters[0]!.action, 'swap')
    state.roll = 0.45
    const stillSwapping = world.step([actor])
    assert.equal(stillSwapping.fighters[0]!.action, 'swap')
  })

  it('never hits the dummy from behind cover with melee or taunt', () => {
    const world = new CombatWorld()
    world.join('p1')
    const { actor, state } = makeActor('p1', {}, WALL_AT_1M)
    const aim = aimAt(state, TRAINING.y + TRAINING.bodyHeight)

    // Spear thrust behind cover -> swing + miss, zero dummy damage
    world.command('p1', { seq: 1, kind: 'press', yaw: aim.yaw, pitch: 0 })
    const res1 = stepN(world, [actor], 6)
    assert.ok(res1.events.some((e) => e.kind === 'swing'))
    assert.ok(res1.events.some((e) => e.kind === 'miss'))
    assert.equal(res1.events.some((e) => e.kind === 'hit'), false)
    assert.equal(res1.last.target.hp, res1.last.target.maxHp)
    assert.equal(res1.last.target.warningMs, -1)

    // Pulse Taunt behind cover -> shield granted, but no hit and dummy stays quiet
    world.command('p1', { seq: 2, kind: 'skill2', yaw: aim.yaw, pitch: 0 })
    const res2 = stepN(world, [actor], 6)
    assert.ok(res2.last.fighters[0]!.shieldMs > 0)
    assert.equal(res2.events.some((e) => e.kind === 'hit'), false)
    assert.equal(res2.last.target.hp, res2.last.target.maxHp)
    assert.equal(res2.last.target.warningMs, -1)
  })
})

describe('Hazard pulse counterplay: dodge i-frames, Kinetic Guard, Aegis Dome & nonlethal recovery', () => {
  it('supports evade via roll i-frames, block+charge via guard, team protection via Aegis Dome, and hurt when unprotected', () => {
    const world = new CombatWorld()
    for (const id of ['dodger', 'tank', 'ally', 'bystander', 'far']) world.join(id)

    const dodger = makeActor('dodger', { x: TRAINING.x + 2.0, z: TRAINING.z })
    const tank = makeActor('tank', { x: TRAINING.x - 2.0, z: TRAINING.z })
    const ally = makeActor('ally', { x: TRAINING.x - 2.5, z: TRAINING.z + 1.0 })
    const bystander = makeActor('bystander', { x: TRAINING.x, z: TRAINING.z + 2.2 })
    const far = makeActor('far', { x: TRAINING.x + 6.0, z: TRAINING.z })
    const actors = [dodger.actor, tank.actor, ally.actor, bystander.actor, far.actor]

    // Bystander hits dummy to engage and start 1150ms telegraph
    const aim = aimAt(bystander.state, TRAINING.y + TRAINING.bodyHeight)
    world.command('bystander', { seq: 1, kind: 'press', yaw: aim.yaw, pitch: 0 })
    const engaged = stepN(world, actors, 3) // tick 3: hit lands, warningMs = 1150
    assert.equal(engaged.last.target.warningMs, TRAINING.windupMs)

    // Tank raises Kinetic Shield (RMB)
    world.command('tank', { seq: 1, kind: 'secondary', yaw: 0, pitch: 0 })
    // Step 20 ticks (1000ms elapsed of 1150ms warning -> 150ms left)
    stepN(world, actors, 20)
    assert.equal(world.step(actors).target.warningMs, 100) // tick 24: 100ms left

    // Dodger starts roll right before impact (i-frames cover impact!)
    dodger.state.roll = 0.05
    stepN(world, actors, 1) // warningMs = 50
    dodger.state.roll = 0.15
    const pulseFrame = world.step(actors) // warningMs reaches 0 -> radial pulse!

    assert.ok(pulseFrame.events.some((e) => e.kind === 'pulse' && e.source === 'dummy'))
    assert.ok(pulseFrame.events.some((e) => e.kind === 'evade' && e.target === 'dodger'))
    assert.ok(pulseFrame.events.some((e) => e.kind === 'block' && e.target === 'tank' && e.amount > 0))
    assert.ok(pulseFrame.events.some((e) => e.kind === 'hurt' && e.target === 'bystander' && e.amount === 25))
    assert.ok(pulseFrame.events.some((e) => e.kind === 'hurt' && e.target === 'ally'))
    assert.equal(pulseFrame.events.some((e) => e.target === 'far'), false)

    const fDodger = pulseFrame.fighters.find((f) => f.id === 'dodger')!
    const fTank = pulseFrame.fighters.find((f) => f.id === 'tank')!
    const fBystander = pulseFrame.fighters.find((f) => f.id === 'bystander')!
    const fFar = pulseFrame.fighters.find((f) => f.id === 'far')!
    assert.equal(fDodger.hp, 100)
    assert.equal(fFar.hp, 100)
    assert.equal(fTank.hp, 95) // 80% reduced chip damage
    assert.equal(fTank.charge, 30) // built Kinetic Charge from blocking!
    assert.equal(fBystander.hp, 75)

    // Now test Aegis Dome protecting nearby ally on the next pulse!
    dodger.state.roll = -1
    world.command('tank', { seq: 2, kind: 'lower', yaw: 0, pitch: 0 })
    // Wait for next periodic pulse telegraph to start
    let warningStarted = false
    for (let i = 0; i < 80; i++) {
      const f = world.step(actors)
      if (f.target.warningMs > 0) {
        warningStarted = true
        break
      }
    }
    assert.equal(warningStarted, true)

    // Tank casts Aegis Dome (skill4) protecting both tank and nearby ally (within 4.5m)
    world.command('tank', { seq: 3, kind: 'skill4', yaw: 0, pitch: 0 })
    const allyHpBefore = world.step(actors).fighters.find((f) => f.id === 'ally')!.hp
    const domePulse = stepN(world, actors, 24)
    assert.ok(domePulse.events.some((e) => e.kind === 'pulse'))
    assert.ok(domePulse.events.some((e) => e.kind === 'block' && e.target === 'ally'))
    assert.ok(domePulse.events.some((e) => e.kind === 'block' && e.target === 'tank'))
    const allyHpAfter = domePulse.last.fighters.find((f) => f.id === 'ally')!.hp
    assert.ok(allyHpAfter >= allyHpBefore)
  })

  it('recovers trainee nonlethally at 1 HP without requiring respawn', () => {
    const world = new CombatWorld()
    world.join('trainee')
    const { actor, state } = makeActor('trainee')
    const aim = aimAt(state, TRAINING.y + TRAINING.bodyHeight)

    // Poke dummy periodically and stand still taking pulses until hitting 1 HP
    let seq = 1
    let sawDown = false
    let sawReset = false
    let minHp = 100
    for (let i = 0; i < 500; i++) {
      if (i % 60 === 0) {
        world.command('trainee', { seq: seq++, kind: 'press', yaw: aim.yaw, pitch: 0 })
      }
      const f = world.step([actor])
      const self = f.fighters[0]!
      minHp = Math.min(minHp, self.hp)
      assert.ok(self.hp >= 1, 'training must remain nonlethal (hp >= 1)')
      if (f.events.some((e) => e.kind === 'down' && e.target === 'trainee')) sawDown = true
      if (sawDown && f.events.some((e) => e.kind === 'reset' && e.target === 'trainee')) {
        sawReset = true
        assert.equal(self.hp, self.maxHp)
        break
      }
    }
    assert.equal(minHp, 1)
    assert.equal(sawDown, true)
    assert.equal(sawReset, true)
  })
})

describe('All 4 Spear skills: Shock Lunge, Pulse Taunt, Arc Slam, Aegis Dome', () => {
  it('calls actor.lunge on Shock Lunge windup, exposes & staggers on Arc Slam, and provokes on Pulse Taunt', () => {
    const world = new CombatWorld()
    world.join('vanguard')
    // Start 4.2m away from dummy (outside normal reach)
    const { actor, state, lunges } = makeActor('vanguard', { x: TRAINING.x, z: TRAINING.z + 4.2 }, OPEN_CAST, (yaw) => {
      // Simulate Movement.lunge pushing forward 1.9m
      state.x += -Math.sin(yaw) * 1.9
      state.z += -Math.cos(yaw) * 1.9
    })
    const aim = aimAt(state, TRAINING.y + TRAINING.bodyHeight)

    // Skill 1: Shock Lunge invokes lunge callback immediately on windup and hits from new position
    world.command('vanguard', { seq: 1, kind: 'skill1', yaw: aim.yaw, pitch: 0 })
    const startLunge = world.step([actor])
    assert.equal(lunges.length, 1)
    assert.equal(lunges[0], aim.yaw)
    assert.equal(startLunge.fighters[0]!.action, 'lunge')
    assert.ok(startLunge.fighters[0]!.cooldownsMs[0]! > 0)

    const lungeRes = stepN(world, [actor], 4)
    assert.ok(lungeRes.events.some((e) => e.kind === 'hit' && e.action === 'lunge'))
    assert.ok(lungeRes.last.target.warningMs > 0)

    // Wait for lunge recovery to complete, then use Skill 3: Arc Slam to stagger & expose
    stepN(world, [actor], 6)
    world.command('vanguard', { seq: 2, kind: 'skill3', yaw: aim.yaw, pitch: 0 })
    const slamRes = stepN(world, [actor], 6)
    assert.ok(slamRes.events.some((e) => e.kind === 'hit' && e.action === 'slam'))
    assert.ok(slamRes.last.target.exposedMs > 0, 'Arc Slam must expose weakpoint')
    assert.equal(slamRes.last.target.warningMs, -1, 'Arc Slam must stagger active telegraph')

    // Skill 2: Pulse Taunt grants shield and provokes dummy telegraph back on!
    stepN(world, [actor], 8)
    world.command('vanguard', { seq: 3, kind: 'skill2', yaw: aim.yaw, pitch: 0 })
    const tauntRes = stepN(world, [actor], 4)
    assert.ok(tauntRes.events.some((e) => e.kind === 'hit' && e.action === 'taunt'))
    assert.ok(tauntRes.last.fighters[0]!.shieldMs > 0)
    assert.ok(tauntRes.last.target.warningMs > 0, 'Pulse Taunt must provoke dummy telegraph')
  })
})

describe('Hunter Bow: draw/loose, tap shot, cancel, zoom crit, cover occlusion & all 4 skills', () => {
  function setupBow(cast: CombatCast = OPEN_CAST) {
    const world = new CombatWorld()
    world.join('archer')
    const { actor, state } = makeActor('archer', { x: TRAINING.x, z: TRAINING.z + 10 }, cast)
    world.command('archer', { seq: 1, kind: 'swap', yaw: 0, pitch: 0 })
    stepN(world, [actor], 11) // finish 500ms swap to bow
    return { world, actor, state, nextSeq: 2 }
  }

  it('draws, supports aim steering, cancels without firing, and fires quick-tap & full-draw weakpoint crits', () => {
    const { world, actor, state } = setupBow()
    let seq = 2
    const bodyAim = aimAt(state, TRAINING.y + TRAINING.bodyHeight)
    const weakAim = aimAt(state, TRAINING.y + TRAINING.weakHeight)

    // Start draw, steer with 'aim', then 'cancel' -> must NOT fire arrow
    world.command('archer', { seq: seq++, kind: 'press', yaw: bodyAim.yaw, pitch: bodyAim.pitch })
    stepN(world, [actor], 4)
    world.command('archer', { seq: seq++, kind: 'aim', yaw: weakAim.yaw, pitch: weakAim.pitch })
    const drawing = world.step([actor])
    assert.equal(drawing.fighters[0]!.action, 'draw')
    assert.ok(drawing.fighters[0]!.draw > 0)
    assert.equal(drawing.fighters[0]!.pitch, weakAim.pitch)

    world.command('archer', { seq: seq++, kind: 'cancel', yaw: weakAim.yaw, pitch: weakAim.pitch })
    const cancelled = stepN(world, [actor], 3)
    assert.equal(cancelled.last.fighters[0]!.action, 'idle')
    assert.equal(cancelled.last.fighters[0]!.draw, 0)
    assert.equal(cancelled.events.some((e) => e.kind === 'arrow'), false)

    // Same-tick quick tap (press + release) fires immediately at ~30m/s
    world.command('archer', { seq: seq++, kind: 'press', yaw: bodyAim.yaw, pitch: bodyAim.pitch })
    world.command('archer', { seq: seq++, kind: 'release', yaw: bodyAim.yaw, pitch: bodyAim.pitch })
    const tapLaunch = world.step([actor])
    const tapArrow = tapLaunch.events.find((e) => e.kind === 'arrow' && e.action === 'loose')
    assert.ok(tapArrow, 'quick tap must launch arrow')
    assert.ok(tapArrow.flightMs >= 200 && tapArrow.flightMs <= 450)
    const tapImpact = stepN(world, [actor], 10)
    const tapHit = tapImpact.events.find((e) => e.kind === 'hit' && e.action === 'loose')
    assert.ok(tapHit && !tapHit.critical && tapHit.amount > 0)

    // Full draw + RMB zoom weakpoint headshot deals higher critical damage
    world.command('archer', { seq: seq++, kind: 'secondary', yaw: weakAim.yaw, pitch: weakAim.pitch })
    world.command('archer', { seq: seq++, kind: 'press', yaw: weakAim.yaw, pitch: weakAim.pitch })
    const fullDraw = stepN(world, [actor], 14).last
    assert.equal(fullDraw.fighters[0]!.aiming, true)
    assert.equal(fullDraw.fighters[0]!.draw, 1)

    world.command('archer', { seq: seq++, kind: 'release', yaw: weakAim.yaw, pitch: weakAim.pitch })
    const critLaunch = world.step([actor])
    assert.ok(critLaunch.events.some((e) => e.kind === 'arrow'))
    const critImpact = stepN(world, [actor], 10)
    const critHit = critImpact.events.find((e) => e.kind === 'hit' && e.critical)
    assert.ok(critHit && critHit.amount >= tapHit.amount * 3, 'zoomed full-draw weakpoint crit must hit much harder')
  })

  it('launches all 4 bow skills immediately (Fire burn, Frost brittle, Tearblast sonic blast, Volley 3-arrow rain) and respects cover', () => {
    // 1. Cover check
    const covered = setupBow(WALL_AT_1M)
    const aimCov = aimAt(covered.state, TRAINING.y + TRAINING.bodyHeight)
    covered.world.command('archer', { seq: 2, kind: 'skill1', yaw: aimCov.yaw, pitch: aimCov.pitch })
    const covRes = stepN(covered.world, [covered.actor], 10)
    assert.ok(covRes.events.some((e) => e.kind === 'arrow'))
    assert.ok(covRes.events.some((e) => e.kind === 'miss'))
    assert.equal(covRes.events.some((e) => e.kind === 'hit'), false)

    // 2. Open line of sight: all 4 skills
    const { world, actor, state } = setupBow()
    let seq = 2
    const aim = aimAt(state, TRAINING.y + TRAINING.bodyHeight)

    // Fire Arrow: immediate launch + direct hit + burn DoT ticks
    world.command('archer', { seq: seq++, kind: 'skill1', yaw: aim.yaw, pitch: aim.pitch })
    const fireLaunch = world.step([actor])
    assert.ok(fireLaunch.events.some((e) => e.kind === 'skill' && e.action === 'fire'))
    assert.ok(fireLaunch.events.some((e) => e.kind === 'arrow' && e.action === 'fire'))
    const fireFollow = stepN(world, [actor], 45)
    const fireHits = fireFollow.events.filter((e) => e.kind === 'hit' && e.action === 'fire')
    assert.ok(fireHits.length >= 3, 'Fire Arrow must deal direct hit plus burn DoT ticks')

    // Frost Arrow: immediate launch + applies Brittle (exposedMs > 0)
    world.command('archer', { seq: seq++, kind: 'skill2', yaw: aim.yaw, pitch: aim.pitch })
    const frostLaunch = world.step([actor])
    assert.ok(frostLaunch.events.some((e) => e.kind === 'arrow' && e.action === 'frost'))
    const frostRes = stepN(world, [actor], 12)
    assert.ok(frostRes.events.some((e) => e.kind === 'hit' && e.action === 'frost'))
    assert.ok(frostRes.last.target.exposedMs > 0)

    // Tearblast Shot: immediate launch + direct hit + delayed sonic blast
    world.command('archer', { seq: seq++, kind: 'skill3', yaw: aim.yaw, pitch: aim.pitch })
    const tearLaunch = world.step([actor])
    assert.ok(tearLaunch.events.some((e) => e.kind === 'arrow' && e.action === 'tear'))
    const tearRes = stepN(world, [actor], 20)
    const tearHits = tearRes.events.filter((e) => e.kind === 'hit' && e.action === 'tear')
    assert.equal(tearHits.length, 2, 'Tearblast must deal direct impact + delayed sonic detonation')

    // Volley Rain: launches 3 arrows immediately and lands multiple hits
    world.command('archer', { seq: seq++, kind: 'skill4', yaw: aim.yaw, pitch: aim.pitch })
    const volleyLaunch = world.step([actor])
    const volleyArrows = volleyLaunch.events.filter((e) => e.kind === 'arrow' && e.action === 'volley')
    assert.equal(volleyArrows.length, 3)
    const volleyRes = stepN(world, [actor], 15)
    const volleyHits = volleyRes.events.filter((e) => e.kind === 'hit' && e.action === 'volley')
    assert.ok(volleyHits.length >= 2)
  })
})

describe('Lifecycle: temporary disconnect/rejoin, reset(), cooldown integrity & dummy respawn', () => {
  it('preserves ack/hp/charge/weapon/cooldowns across temporary disconnect and clears held actions', () => {
    const world = new CombatWorld()
    world.join('guest-1')
    const { actor, state } = makeActor('guest-1')
    const aim = aimAt(state, TRAINING.y + TRAINING.bodyHeight)

    // Hit dummy to build charge, cast skill1 for cooldown, raise guard
    world.command('guest-1', { seq: 1, kind: 'skill1', yaw: aim.yaw, pitch: 0 })
    stepN(world, [actor], 10) // lunge hits -> charge > 0, skill1 on cooldown
    world.command('guest-1', { seq: 2, kind: 'secondary', yaw: aim.yaw, pitch: 0 })
    const beforeDc = world.step([actor])
    const fBefore = beforeDc.fighters[0]!
    assert.equal(fBefore.ack, 2)
    assert.equal(fBefore.action, 'guard')
    assert.ok(fBefore.charge > 0)
    assert.ok(fBefore.cooldownsMs[0]! > 0)

    // Temporary disconnect: omit from actors for 5 ticks (do NOT call leave)
    const offline = stepN(world, [], 5)
    assert.equal(offline.last.fighters.length, 0)

    // Rejoin: back in actors with same id -> state preserved, held guard cleared!
    const rejoined = world.step([actor])
    const fAfter = rejoined.fighters[0]!
    assert.equal(fAfter.id, 'guest-1')
    assert.equal(fAfter.ack, 2)
    assert.equal(fAfter.charge, fBefore.charge)
    assert.equal(fAfter.weapon, fBefore.weapon)
    assert.equal(fAfter.action, 'idle', 'held guard must be cleared on temporary disconnect')
    assert.ok(fAfter.cooldownsMs[0]! > 0 && fAfter.cooldownsMs[0]! < fBefore.cooldownsMs[0]!)

    // reset(id) restores fresh combat state while preserving ack & rejecting stale seq
    world.reset('guest-1')
    world.command('guest-1', { seq: 2, kind: 'swap', yaw: 0, pitch: 0 }) // stale seq <= ack=2
    const afterReset = world.step([actor])
    assert.equal(afterReset.fighters[0]!.ack, 2)
    assert.equal(afterReset.fighters[0]!.weapon, 'spear')
    assert.equal(afterReset.fighters[0]!.equipped, false)
    assert.equal(afterReset.fighters[0]!.charge, 0)
    assert.deepEqual(afterReset.fighters[0]!.cooldownsMs, [0, 0, 0, 0])
    assert.ok(afterReset.events.some((e) => e.kind === 'reset' && e.target === 'guest-1'))

    // Next monotonic seq=3 succeeds
    world.command('guest-1', { seq: 3, kind: 'swap', yaw: 0, pitch: 0 })
    const afterNext = world.step([actor])
    assert.equal(afterNext.fighters[0]!.ack, 3)
    assert.equal(afterNext.fighters[0]!.weapon, 'bow')

    // Swap back & cancel cannot bypass cooldowns
    stepN(world, [actor], 10)
    world.command('guest-1', { seq: 4, kind: 'skill1', yaw: aim.yaw, pitch: 0 })
    const cdStart = world.step([actor]).fighters[0]!.cooldownsMs[0]!
    assert.ok(cdStart > 5000)
    world.command('guest-1', { seq: 5, kind: 'cancel', yaw: 0, pitch: 0 })
    const cdAfterCancel = world.step([actor]).fighters[0]!.cooldownsMs[0]!
    assert.ok(cdAfterCancel >= cdStart - 50)
  })

  it('downs and respawns the training dummy cleanly', () => {
    const world = new CombatWorld()
    world.join('slayer')
    const { actor, state } = makeActor('slayer')
    const aim = aimAt(state, TRAINING.y + TRAINING.bodyHeight)

    let seq = 1
    let sawDown = false
    for (let i = 0; i < 200; i++) {
      if (i % 7 === 0) {
        world.command('slayer', { seq: seq++, kind: 'press', yaw: aim.yaw, pitch: 0 })
      }
      const f = world.step([actor])
      if (f.events.some((e) => e.kind === 'down' && e.target === 'dummy')) {
        sawDown = true
        assert.equal(f.target.hp, 0)
        assert.equal(f.target.warningMs, -1)
        assert.equal(f.target.respawnMs, 4000)
        break
      }
    }
    assert.equal(sawDown, true)

    // Wait 4000ms (80 ticks) for respawn
    const respawned = stepN(world, [actor], 80)
    assert.ok(respawned.events.some((e) => e.kind === 'reset' && e.target === 'dummy'))
    assert.equal(respawned.last.target.hp, respawned.last.target.maxHp)
    assert.equal(respawned.last.target.respawnMs, 0)
    assert.equal(respawned.last.target.warningMs, -1)
  })
})

describe('Integration with real Rapier Movement & arena geometry', () => {
  it('blocks shots through real arena cover and connects with real Movement.lunge', async () => {
    await initPhysics()
    const arena = buildArena()

    // Position directly behind the tall framing pine trunk at (-12.8, 4.8) (radius 0.45, height 5.6m)
    // along the line from dummy (-4.2, 5.4) through (-12.8, 4.8)
    const dirX = -12.8 - TRAINING.x
    const dirZ = 4.8 - TRAINING.z
    const dirLen = Math.hypot(dirX, dirZ)
    const bx = -12.8 + (dirX / dirLen) * 2.5
    const bz = 4.8 + (dirZ / dirLen) * 2.5
    const moveBehindCover = new Movement(arena, { x: bx, y: groundHeight(bx, bz), z: bz })
    // Settle onto ground
    for (let i = 0; i < 20; i++) {
      moveBehindCover.step({ x: 0, z: 0, cameraYaw: 0, sprint: false, jump: false, dodge: false })
    }

    const world = new CombatWorld()
    world.join('covered')
    const covActor: CombatActor = {
      id: 'covered',
      state: moveBehindCover.state,
      cast: (x, y, z, dx, dy, dz, maxDist, r) => moveBehindCover.cast(x, y, z, dx, dy, dz, maxDist, r),
      lunge: (yaw) => moveBehindCover.lunge(yaw),
    }

    world.command('covered', { seq: 1, kind: 'swap', yaw: 0, pitch: 0 })
    stepN(world, [covActor], 11)
    const aimThruCover = aimAt(moveBehindCover.state, TRAINING.y + TRAINING.bodyHeight)
    world.command('covered', { seq: 2, kind: 'skill1', yaw: aimThruCover.yaw, pitch: aimThruCover.pitch })
    const coverRes = stepN(world, [covActor], 12)
    assert.equal(coverRes.events.some((e) => e.kind === 'hit'), false, 'pine trunk cover must block arrow hits')
    assert.ok(coverRes.events.some((e) => e.kind === 'miss'), 'blocked arrow must emit miss')
    moveBehindCover.dispose()

    // Real Shock Lunge from 4.0m south of dummy using real Movement.lunge + 60Hz substeps
    const lx = TRAINING.x
    const lz = TRAINING.z + 4.0
    const moveLunge = new Movement(arena, { x: lx, y: groundHeight(lx, lz), z: lz })
    for (let i = 0; i < 20; i++) {
      moveLunge.step({ x: 0, z: 0, cameraYaw: 0, sprint: false, jump: false, dodge: false })
    }

    const world2 = new CombatWorld()
    world2.join('lunger')
    const lungeActor: CombatActor = {
      id: 'lunger',
      state: moveLunge.state,
      cast: (x, y, z, dx, dy, dz, maxDist, r) => moveLunge.cast(x, y, z, dx, dy, dz, maxDist, r),
      lunge: (yaw) => moveLunge.lunge(yaw),
    }

    const startZ = moveLunge.state.z
    const aimDummy = aimAt(moveLunge.state, TRAINING.y + TRAINING.bodyHeight)
    world2.command('lunger', { seq: 1, kind: 'skill1', yaw: aimDummy.yaw, pitch: 0 })

    let landedLunge = false
    for (let tick = 0; tick < 8; tick++) {
      for (let sub = 0; sub < 3; sub++) {
        moveLunge.step({ x: 0, z: 0, cameraYaw: aimDummy.yaw, sprint: false, jump: false, dodge: false })
      }
      const frame = world2.step([lungeActor])
      if (frame.events.some((e) => e.kind === 'hit' && e.action === 'lunge')) {
        landedLunge = true
      }
    }
    assert.ok(startZ - moveLunge.state.z > 1.2, 'Movement.lunge should close the gap toward the dummy')
    assert.equal(landedLunge, true, 'Shock Lunge must connect after Movement.lunge closes distance')
    moveLunge.dispose()
  })
})
