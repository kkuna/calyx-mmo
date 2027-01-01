import {
  BEACONS, Movement, REEDBINDER_SITE, RelayTrail, SPAWN, STEP, buildArena, groundHeight, guestName,
  initPhysics, partyName, trailDistance,
  type ChatChannel, type ChatLine, type OutfitBits, type Peer, type SessionView,
} from '@calyx/shared'
import type { Guests } from '../entities/Guests'
import { createReedbinder } from '../entities/Reedbinder'
import { createSeeker, loadSeekerHead, type SeekerPose } from '../entities/Seeker'
import type { Session, SessionEvents } from '../net/session'
import type { HudHandle, Settings } from '../ui'
import { createWorld } from '../world'
import { loadWaystation } from '../world/waystation'
import { createAudio } from './audio'
import { Controls } from './controls'
import { Fitting, type FittingView } from './fitting'
import { bindInput } from './input'
import { createTraversalFx } from './traversalFx'
import { createView, type ViewPose } from './view'

const MAX_CHAT_LINES = 60

export interface Game {
  play(): void
  release(): void
  fit(crown: boolean, guards: boolean): void
  turn(direction: -1 | 1): void
  inspect(next: FittingView): void
  closeFitting(keep: boolean, resume?: boolean): void
  reset(): void
  configure(qualityChanged: boolean): void
  sendChat(channel: ChatChannel, text: string): void
  retryConnection(): void
  setTyping(typing: boolean): void
  dispose(): void
}

export async function createGame(
  canvas: HTMLCanvasElement,
  settings: Settings,
  hud: HudHandle,
  fail: (reason: unknown) => void,
): Promise<Game> {
  const cleanup: (() => void)[] = []
  let disposed = false
  function dispose() {
    if (disposed) return
    disposed = true
    for (const release of cleanup.reverse()) release()
    cleanup.length = 0
  }

  try {
    const params = new URLSearchParams(location.search)
    const onlineRequested = guestName(params.get('guest')).length > 0
    const initialParty = partyName(params.get('party'))

    // Only fetch multiplayer/Colyseus/Guests chunks when ?guest=Name is active.
    const onlinePreload = onlineRequested
      ? Promise.all([import('../net/session'), import('../entities/Guests')])
      : null
    onlinePreload?.catch(() => {})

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
    let onPath = 0
    let snapCamera = false

    let session: Session | null = null
    let guests: Guests | null = null
    let sessionView: SessionView | null = null
    let chatLines: readonly ChatLine[] = []
    let onlineStarting = false

    let typing = false
    let contextLost = false

    function sampleGround(wet: boolean) {
      const ground = groundHeight(state.x, state.z)
      const hit = player.cast(state.x, state.y + 0.25, state.z, 0, -1, 0, 0.7, 0)
      onStone = hit < 0.7 ? state.y + 0.25 - hit - ground > 0.05 : state.y - ground > 0.09
      onPath = wet || onStone ? 0 : Math.max(0, Math.min(1, 0.5 - trailDistance(state.x, state.z) * 1.6))
    }

    function resize() {
      view.resize()
      fitting.resize(canvas.clientWidth, canvas.clientHeight)
    }

    function resetLocal() {
      fitting.reset()
      hero.fit(false, false)
      controls.reset()
      player.reset(spawn)
      trail.reset()
      effects.reset()
      audio.reset()
      onStone = false
      onPath = 0
      // Settle the capsule before the first frame, including after a manual reset.
      for (let i = 0; i < 30 && !state.grounded; i++) player.step(controls.read(STEP))
      if (state.grounded) sampleGround(state.y < arena.layout.waterLevel - 0.03)
      Object.assign(previous, state)
      trail.visit(state.x, state.z)
      remaining = 0
      lastFrame = 0
      snapCamera = true
    }

    function tick() {
      Object.assign(previous, state)
      const moveInput = controls.read(STEP)
      if (session) {
        session.step(moveInput)
      } else if (!onlineRequested) {
        player.step(moveInput)
        if (!Number.isFinite(state.y) || state.y < spawn.y - 30) {
          player.reset(spawn)
          Object.assign(previous, state)
          onStone = false
          onPath = 0
          effects.reset()
          audio.reset()
          snapCamera = true
        }
      }
      const wet = state.grounded && state.y < arena.layout.waterLevel - 0.03
      // Retain the takeoff surface while airborne so jumps and landings use the right sound.
      if (state.grounded) sampleGround(wet)
      audio.update(STEP, state.speed, state.grounded, state.roll, state.verticalSpeed, onStone, wet, onPath)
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
      if (snapCamera) {
        camera.cut = true
        snapCamera = false
      }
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
        audio.footstep(footfall, pose.speed, onStone, wet, wet ? 0 : onPath)
      }
      reedbinder.update(elapsed, dt, pose.x, pose.z)
      world.update(elapsed, dt, trail.mask)
      if (guests && session) {
        guests.update(session.sample(performance.now()), dt)
      }
    }

    function syncHud() {
      audio.listen(state.x, state.z, controls.yaw, reedbinder.attention, reedbinder.effort)
      hud.update({
        yaw: controls.yaw, targetBearing: trail.bearing, distance: Math.round(trail.distance),
        collected: trail.collected, target: trail.target, stamina: Math.floor(state.stamina),
        nearLoom: fitting.available(state), fitting: fitting.preview, fittingView: fitting.view,
        session: sessionView, chat: chatLines,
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

    resetLocal()
    resize()
    updateScene(STEP)
    await view.warmup()
    view.render()

    const input = bindInput(
      canvas,
      controls,
      settings,
      active => {
        audio.setActive(active && settings.audio)
        hud.update({ locked: active })
      },
      () => {
        if (typing || contextLost) return
        if (!fitting.open(state, camera, (yaw, pitch) => view.canOrbit(camera, yaw, pitch))) return
        syncInputEnabled()
        syncHud()
      },
      () => Boolean(session || sessionView),
    )

    function syncInputEnabled() {
      const waiting = sessionView?.phase === 'connecting' || sessionView?.phase === 'disconnected'
      input.setEnabled(!waiting && !contextLost && !typing && !fitting.preview)
    }

    function closeFitting(keep: boolean, resume = true) {
      if (!fitting.preview) return
      const commit = keep && (!session || session.phase === 'online')
      const outfit = fitting.close(commit)
      hero.fit(outfit.crown, outfit.guards)
      if (commit && session) {
        session.wear({ crown: outfit.crown, guards: outfit.guards })
      }
      syncInputEnabled()
      syncHud()
      if (resume && !contextLost && !typing) {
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
      contextLost = true
      cancelAnimationFrame(frameId)
      closeFitting(false, false)
      syncInputEnabled()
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
        contextLost = false
        syncInputEnabled()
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

    const sessionEvents: SessionEvents = {
      status(nextView) {
        if (disposed) return
        const lost = sessionView?.phase === 'online' && nextView.phase !== 'online'
        sessionView = nextView
        if (lost) {
          if (fitting.preview) closeFitting(false, false)
          // Prediction is paused. Rest while waiting for an authoritative rejoin.
          state.speed = state.verticalSpeed = 0
          state.roll = -1
          Object.assign(previous, state)
          effects.reset()
          audio.reset()
        }
        syncInputEnabled()
        hud.update({ session: sessionView })
      },
      chat(line) {
        if (disposed) return
        chatLines = chatLines.length >= MAX_CHAT_LINES
          ? [...chatLines.slice(chatLines.length - MAX_CHAT_LINES + 1), line]
          : [...chatLines, line]
        hud.update({ chat: chatLines })
      },
      outfit(gear: OutfitBits) {
        if (disposed) return
        const shown = fitting.sync(gear)
        hero.fit(shown.crown, shown.guards)
        syncHud()
      },
      snap() {
        if (disposed) return
        if (fitting.preview) closeFitting(false, false)
        // Corrections can arrive halfway through a continuous run.
        controls.clearActions()
        onStone = false
        onPath = 0
        if (state.grounded) sampleGround(state.y < arena.layout.waterLevel - 0.03)
        Object.assign(previous, state)
        effects.reset()
        audio.reset()
        trail.visit(state.x, state.z)
        remaining = 0
        lastFrame = 0
        snapCamera = true
        syncHud()
      },
    }

    cleanup.push(() => {
      session?.dispose()
      session = null
    })
    cleanup.push(() => {
      guests?.dispose()
      guests = null
    })

    async function startOnline(
      preload?: Promise<[typeof import('../net/session'), typeof import('../entities/Guests')]>,
    ) {
      if (disposed || session || onlineStarting) return
      onlineStarting = true
      const connectingView: SessionView = {
        phase: 'connecting',
        selfId: '',
        members: [],
        party: initialParty,
        notice: '',
      }
      sessionView = connectingView
      syncInputEnabled()
      hud.update({ session: sessionView })
      try {
        const [{ connectSession }, { createGuests }] = await (
          preload ?? Promise.all([import('../net/session'), import('../entities/Guests')])
        )
        if (disposed) return
        const nextSession = connectSession(player, sessionEvents)
        if (!nextSession) {
          sessionView = null
          hud.update({ session: null })
          return
        }
        session = nextSession
        try {
          guests = createGuests(view.scene, view.camera, canvas, hero)
        } catch (error) {
          session.dispose()
          session = null
          throw error
        }
        if (sessionView === connectingView) {
          sessionView = {
            phase: session.phase,
            selfId: session.selfId,
            members: [],
            party: initialParty,
            notice: '',
          }
          hud.update({ session: sessionView })
        }
      } catch (reason) {
        if (disposed) return
        console.error('Calyx could not start the multiplayer session.', reason)
        sessionView = {
          phase: 'disconnected',
          selfId: '',
          members: [],
          party: initialParty,
          notice: 'Could not start multiplayer session. Click Reconnect to try again.',
        }
        hud.update({ session: sessionView })
      } finally {
        onlineStarting = false
        if (!disposed) syncInputEnabled()
      }
    }

    if (onlineRequested) {
      await startOnline(onlinePreload ?? undefined)
    }

    // Sample HUD data outside the render loop. React only sees changes that affect the UI.
    syncHud()
    hud.update({ ready: true })
    const hudTimer = window.setInterval(syncHud, 50)
    frameId = requestAnimationFrame(frame)
    cleanup.push(() => {
      window.clearInterval(hudTimer)
      cancelAnimationFrame(frameId)
    })

    if (import.meta.env.MODE === 'test' && params.has('inspect')) {
      // Read-only snapshots for browser tests. No teleport or input hooks.
      Object.defineProperty(window, 'calyxSnapshot', {
        configurable: true,
        value: () => ({
          ...state, active: input.active, cameraYaw: controls.yaw, pitch: controls.pitch,
          camera: view.camera.position.toArray(), visibility: pose.visibility,
          visited: trail.mask, bearing: trail.bearing, distance: trail.distance,
          outfit: fitting.worn, preview: fitting.preview, facing: pose.yaw,
          fittingView: fitting.view, fov: view.camera.fov,
          network: session || sessionView ? {
            phase: sessionView?.phase ?? session?.phase ?? 'disconnected',
            selfId: sessionView?.selfId ?? session?.selfId ?? '',
            peers: (session ? Array.from(session.sample(performance.now())) : []) as Peer[],
            party: sessionView?.party ?? initialParty,
          } : null,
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
        if (session) {
          if (fitting.preview) closeFitting(false, false)
          controls.reset()
          trail.reset()
          effects.reset()
          audio.reset()
          session.reset()
          syncHud()
          return
        }
        if (onlineRequested) {
          if (fitting.preview) closeFitting(false, false)
          controls.reset()
          trail.reset()
          effects.reset()
          audio.reset()
          syncHud()
          return
        }
        resetLocal()
        syncInputEnabled()
        syncHud()
      },
      configure(qualityChanged: boolean) {
        audio.setActive(settings.audio && input.active)
        if (qualityChanged) {
          view.setQuality(settings.quality)
          world.setQuality(settings.quality)
        }
      },
      sendChat(channel: ChatChannel, text: string) {
        session?.send(channel, text)
      },
      retryConnection() {
        if (session) {
          session.retry()
        } else if (onlineRequested) {
          void startOnline()
        }
      },
      setTyping(next: boolean) {
        if (typing === next) return
        typing = next
        syncInputEnabled()
      },
      dispose,
    }
  } catch (reason) {
    dispose()
    throw reason
  }
}
