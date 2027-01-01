import {
  BEACONS, Movement, REEDBINDER_SITE, RelayTrail, SPAWN, STEP, buildArena, groundHeight, initPhysics,
  trailDistance,
} from '@calyx/shared'
import { createReedbinder } from '../entities/Reedbinder'
import { createSeeker, loadSeekerHead, type SeekerPose } from '../entities/Seeker'
import type { HudHandle, Settings } from '../ui'
import { createWorld } from '../world'
import { loadWaystation } from '../world/waystation'
import { createAudio } from './audio'
import { Controls } from './controls'
import { Fitting, type FittingView } from './fitting'
import { bindInput } from './input'
import { createTraversalFx } from './traversalFx'
import { createView, type ViewPose } from './view'

export type Game = Awaited<ReturnType<typeof createGame>>

export async function createGame(
  canvas: HTMLCanvasElement,
  settings: Settings,
  hud: HudHandle,
  fail: (reason: unknown) => void,
) {
  const cleanup: (() => void)[] = []
  function dispose() {
    for (const release of cleanup.reverse()) release()
    cleanup.length = 0
  }

  try {
    const arena = buildArena()
    const loading = Promise.all([initPhysics(), loadWaystation(arena.layout.waystation), loadSeekerHead()])
    const spawn = { ...SPAWN, y: groundHeight(SPAWN.x, SPAWN.z) + 0.05 }
    const trail = new RelayTrail(BEACONS)
    const controls = new Controls()
    const fitting = new Fitting(arena.layout.waystation)
    const [, workshop, head] = await loading
    const player = new Movement(arena, spawn)
    cleanup.push(() => player.dispose())
    const state = player.state
    const view = createView(canvas, player.cast.bind(player), settings.quality)
    cleanup.push(() => view.dispose())
    view.scene.add(workshop)
    const world = createWorld(view.scene, arena)
    cleanup.push(() => world.dispose())
    world.setQuality(settings.quality)
    const hero = createSeeker(view.scene, head)
    cleanup.push(() => hero.dispose())
    const reedbinder = createReedbinder(view.scene, REEDBINDER_SITE)
    cleanup.push(() => reedbinder.dispose())
    const effects = createTraversalFx(view.scene, arena.layout.waterLevel)
    cleanup.push(() => effects.dispose())
    const audio = createAudio(arena.layout.creek)
    cleanup.push(() => audio.dispose())

    // Physics ticks at 60 Hz. Reuse the two poses to interpolate at any display rate.
    const previous = { ...state }
    const pose: SeekerPose = { ...state, groundY: spawn.y, visibility: 1 }
    const camera: ViewPose = { ...state, pitch: controls.pitch }
    let elapsed = 0
    let remaining = 0
    let lastFrame = 0
    let frameId = 0
    let onStone = false

    function resize() {
      view.resize()
      fitting.resize(canvas.clientWidth, canvas.clientHeight)
    }

    function reset() {
      fitting.reset()
      hero.fit(false, false)
      controls.reset()
      player.reset(spawn)
      trail.reset()
      effects.reset()
      onStone = false
      // Settle the capsule before the first frame, including after a manual reset.
      for (let i = 0; i < 30 && !state.grounded; i++) player.step(controls.read(STEP))
      Object.assign(previous, state)
      trail.visit(state.x, state.z)
      remaining = 0
      lastFrame = 0
    }

    function tick() {
      Object.assign(previous, state)
      player.step(controls.read(STEP))
      if (!Number.isFinite(state.y) || state.y < spawn.y - 30) {
        player.reset(spawn)
        Object.assign(previous, state)
      }
      // Retain the takeoff surface while airborne so jumps use the right sound.
      if (state.grounded) onStone = state.y - groundHeight(state.x, state.z) > 0.09
      const wet = state.grounded && state.y < arena.layout.waterLevel - 0.03
      audio.update(STEP, state.speed, state.grounded, state.roll, state.verticalSpeed, onStone, wet)
      if (trail.visit(state.x, state.z)) audio.relay(trail.complete, trail.collected - 1)
    }

    function updateScene(dt: number) {
      const t = remaining / STEP
      camera.x = pose.x = previous.x + (state.x - previous.x) * t
      camera.y = pose.y = previous.y + (state.y - previous.y) * t
      camera.z = pose.z = previous.z + (state.z - previous.z) * t
      camera.speed = pose.speed = previous.speed + (state.speed - previous.speed) * t
      camera.grounded = pose.grounded = state.grounded
      camera.roll = pose.roll = state.roll < 0 ? -1 :
        Math.max(previous.roll, 0) * (1 - t) + state.roll * t
      const turn = state.yaw - previous.yaw
      fitting.update(camera, controls.yaw, controls.pitch,
        previous.yaw + Math.atan2(Math.sin(turn), Math.cos(turn)) * t, dt)
      pose.visibility = view.update(camera, dt, elapsed)
      pose.yaw = fitting.facing
      pose.verticalSpeed = state.verticalSpeed
      // Drop a short ray from the feet so the contact shadow lands on steps as well as grass.
      pose.groundY = pose.grounded ? pose.y :
        pose.y + 0.05 - player.cast(pose.x, pose.y + 0.05, pose.z, 0, -1, 0, 5, 0)
      const footfall = hero.update(pose, dt)
      effects.update(dt, pose, onStone, footfall)
      if (footfall !== 0) {
        const wet = pose.y < arena.layout.waterLevel - 0.03
        // Only sample the path at a real foot plant. Blend across the worn grassy edge.
        const path = wet || onStone ? 0 : Math.max(0, Math.min(1, 0.5 - trailDistance(pose.x, pose.z) * 1.6))
        audio.footstep(footfall, pose.speed, onStone, wet, path)
      }
      reedbinder.update(elapsed, dt, pose.x, pose.z)
      world.update(elapsed, dt, trail.mask)
    }

    function syncHud() {
      audio.listen(state.x, state.z, controls.yaw, reedbinder.attention, reedbinder.effort)
      hud.update({
        yaw: controls.yaw, targetBearing: trail.bearing, distance: Math.round(trail.distance),
        collected: trail.collected, target: trail.target, stamina: Math.floor(state.stamina),
        nearLoom: fitting.available(state), fitting: fitting.preview, fittingView: fitting.view,
      })
    }

    function frame(now: number) {
      try {
        // Bound catch-up after a long frame. A background tab cannot bank movement.
        const dt = lastFrame === 0 ? 0 : Math.min(0.1, (now - lastFrame) / 1000)
        lastFrame = now
        remaining += dt
        elapsed += dt
        while (remaining >= STEP) {
          remaining -= STEP
          tick()
        }
        updateScene(dt)
        view.render()
        frameId = requestAnimationFrame(frame)
      } catch (reason) {
        fail(reason)
      }
    }

    reset()
    resize()
    updateScene(STEP)
    await view.warmup()
    view.render()

    const input = bindInput(canvas, controls, settings, active => {
      audio.setActive(active && settings.audio)
      hud.update({ locked: active })
    }, () => {
      if (!fitting.open(state, camera, (yaw, pitch) => view.canOrbit(camera, yaw, pitch))) return
      input.setEnabled(false)
      syncHud()
    })
    function closeFitting(keep: boolean, resume = true) {
      if (!fitting.preview) return
      const outfit = fitting.close(keep)
      hero.fit(outfit.crown, outfit.guards)
      syncHud()
      if (resume) {
        input.setEnabled(true)
        input.play()
      }
    }
    cleanup.push(() => input.dispose())
    const events = new AbortController()
    const { signal } = events
    window.addEventListener('resize', resize, { signal })
    document.addEventListener('visibilitychange', () => { lastFrame = 0 }, { signal })
    // A GPU reset should keep the current run. Three restores its resources first,
    // then we warm the scene again before accepting an explicit resume gesture.
    let recoveryTimer = 0
    let lossCount = 0
    canvas.addEventListener('webglcontextlost', event => {
      event.preventDefault()
      lossCount++
      cancelAnimationFrame(frameId)
      input.setEnabled(false)
      closeFitting(false, false)
      hud.update({ ready: false })
      clearTimeout(recoveryTimer)
      recoveryTimer = window.setTimeout(() => fail(new Error('Graphics did not recover')), 15_000)
    }, { signal })
    canvas.addEventListener('webglcontextrestored', async () => {
      const generation = lossCount
      try {
        view.resize()
        await view.warmup()
        if (signal.aborted || generation !== lossCount) return
        clearTimeout(recoveryTimer)
        lastFrame = remaining = 0
        input.setEnabled(true)
        hud.update({ ready: true })
        frameId = requestAnimationFrame(frame)
      } catch (reason) {
        if (!signal.aborted && generation === lossCount) fail(reason)
      }
    }, { signal })
    cleanup.push(() => {
      events.abort()
      clearTimeout(recoveryTimer)
    })

    // Sample HUD data outside the render loop. React only sees changes that affect the UI.
    syncHud()
    hud.update({ ready: true })
    const hudTimer = window.setInterval(syncHud, 50)
    frameId = requestAnimationFrame(frame)
    cleanup.push(() => {
      window.clearInterval(hudTimer)
      cancelAnimationFrame(frameId)
    })

    if (import.meta.env.MODE === 'test' && new URLSearchParams(location.search).has('inspect')) {
      // Read-only snapshots for browser tests. No teleport or input hooks.
      Object.defineProperty(window, 'calyxSnapshot', {
        configurable: true,
        value: () => ({
          ...state, active: input.active, cameraYaw: controls.yaw, pitch: controls.pitch,
          camera: view.camera.position.toArray(), visibility: pose.visibility,
          visited: trail.mask, bearing: trail.bearing, distance: trail.distance,
          outfit: fitting.worn, preview: fitting.preview, facing: pose.yaw,
          fittingView: fitting.view, fov: view.camera.fov,
        }),
      })
      cleanup.push(() => { Reflect.deleteProperty(window, 'calyxSnapshot') })
    }

    return {
      play: input.play,
      release: input.release,
      fit(crown: boolean, guards: boolean) {
        if (!fitting.preview) return
        fitting.preview = { crown, guards }
        hero.fit(crown, guards)
        syncHud()
      },
      turn: (direction: -1 | 1) => fitting.rotate(direction),
      inspect(next: FittingView) {
        fitting.inspect(next)
        syncHud()
      },
      closeFitting,
      reset() {
        reset()
        syncHud()
      },
      configure(qualityChanged: boolean) {
        audio.setActive(settings.audio && input.active)
        if (qualityChanged) {
          view.setQuality(settings.quality)
          world.setQuality(settings.quality)
        }
      },
      dispose,
    }
  } catch (reason) {
    dispose()
    throw reason
  }
}
