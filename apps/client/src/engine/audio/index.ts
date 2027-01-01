import { SPRINT_SPEED, WALK_SPEED } from '@calyx/shared';
import { REEDBINDER_SITE, type ArenaLayout } from '@calyx/shared/arena';
import type { CombatFrame } from '@calyx/shared/combat-types';
import { createCombatAudio, type VoiceCategory } from './combat';
import { CreekMix, playCreek } from './creek';
import { playReedbinder } from './reedbinder';
import { createEmptySampleLibrary, loadSampleLibrary, stepSequence } from './samples';
import {
  createLoopingPinkNoiseBuffer,
  createWindRig,
  playFallbackStep,
  playFallbackWaterSplash,
  playJumpAir,
  playRelaySignal,
  playRollWhoosh,
} from './synth';
import type { WindRig } from './synth';
import type { CalyxAudio, LoadedSample } from './types';

export type { CalyxAudio } from './types';

type AudioContextCtor = typeof AudioContext;

// Rebalanced Part 3 staging: appreciably calmer default loudness with generous headroom.
const MASTER_GAIN = 0.74;
const FOLEY_BUS_GAIN = 0.68;
const COMBAT_BUS_GAIN = 0.84;
const AMBIENCE_BUS_GAIN = 0.24;
const FOREST_BED_GAIN = 0.42;
const RELAY_BUS_GAIN = 0.56;

const FADE_IN_SEC = 0.085;
const FADE_OUT_SEC = 0.055;
const BLUR_FADE_OUT_SEC = 0.02;
const SUSPEND_DELAY_MS = 70;
const BLUR_SUSPEND_DELAY_MS = 28;

// Strict total and per-category voice caps prevent piling and secondary-layer clutter.
const MAX_ACTIVE_VOICES = 8;
const CATEGORY_CAPS: Record<VoiceCategory, number> = {
  foleyPrimary: 3,
  foleySecondary: 3,
  combatPrimary: 3,
  combatSecondary: 2,
  relay: 2,
  world: 1,
};

// Per-cue cooldown gates (seconds) prevent drumming and duplicate foley on jitter.
const MIN_STEP_GAP_WALK = 0.28;
const MIN_STEP_GAP_SPRINT = 0.22;
const MIN_JUMP_GAP = 0.26;
const MIN_LAND_GAP = 0.22;
const MIN_ROLL_GAP = 0.28;
const MIN_ROLL_MID_GAP = 0.28;
const MIN_RELAY_GAP = 0.14;

// Wind builds after walking speed. A boot contact has its own, gentler speed response.
const WIND_START = 3.2;
const JUMP_TAKEOFF_VY = 1.4;
const LAND_MIN_AIR_TIME = 0.085;
const LAND_MIN_IMPACT_SPEED = 2.2;
const ROLL_MID_PROGRESS = 0.52;
const MAX_DT = 0.1;

function getAudioContextCtor(): AudioContextCtor | null {
  if (typeof globalThis === 'undefined') return null;
  const g = globalThis as typeof globalThis & {
    webkitAudioContext?: AudioContextCtor;
  };
  return g.AudioContext ?? g.webkitAudioContext ?? null;
}

function clamp(v: number, min: number, max: number): number {
  return v < min ? min : v > max ? max : v;
}

function clampUnit(v: number): number {
  return Number.isFinite(v) ? clamp(v, 0, 1) : 0;
}

function isDocumentHidden(): boolean {
  return typeof document !== 'undefined' && document.hidden === true;
}

export function createAudio(creek: ArenaLayout['creek']): CalyxAudio {
  // Audio graph references (lazily created on first visible setActive(true))
  let ctx: AudioContext | null = null;
  let masterGain: GainNode | null = null;
  let foleyBus: GainNode | null = null;
  let combatBus: GainNode | null = null;
  let ambienceBus: GainNode | null = null;
  let relayBus: GainNode | null = null;
  let limiter: DynamicsCompressorNode | null = null;
  let noiseBuffer: AudioBuffer | null = null;
  let windRig: WindRig | null = null;
  let stream: ReturnType<typeof playCreek> | undefined;
  let machine: ReturnType<typeof playReedbinder> | undefined;
  let forestSource: AudioBufferSourceNode | null = null;
  let forestHighpass: BiquadFilterNode | null = null;
  let forestLowpass: BiquadFilterNode | null = null;
  let forestGain: GainNode | null = null;
  let abortController: AbortController | null = null;
  let suspendTimer: ReturnType<typeof setTimeout> | null = null;

  const library = createEmptySampleLibrary();
  const creekProbe = new CreekMix(creek);

  // Lifecycle state
  let desiredActive = false;
  let windowBlurred = false;
  let audioUnavailable = false;
  let disposed = false;
  let lifecycleAttached = false;
  let samplesRequested = false;

  // Voice tracking & deterministic fast PRNG (zero allocation in hot path)
  let activeVoices = 0;
  const categoryVoices: Record<VoiceCategory, number> = {
    foleyPrimary: 0,
    foleySecondary: 0,
    combatPrimary: 0,
    combatSecondary: 0,
    relay: 0,
    world: 0,
  };
  let rngState = 0x2f6e2b1;
  const activeOneShotCancels = new Set<() => void>();

  const nextGrass = stepSequence(library.stepGrass.length, nextRand);
  const nextStone = stepSequence(library.stepStone.length, nextRand);
  const nextTrail = stepSequence(library.stepTrail.length, nextRand);
  let lastWaterStepIdx = -1;
  let lastWaterLandIdx = -1;
  let lastClothIdx = -1;

  // Listener pose (for spatial combat & ambient focus arbitration)
  let listenerX = 0;
  let listenerZ = 0;
  let listenerYaw = 0;
  let hasListener = false;

  // Ambient focus ducking state
  let lastAmbienceBusTarget = AMBIENCE_BUS_GAIN;
  let lastForestTarget = FOREST_BED_GAIN;
  let focusDuckUntilCtxTime = -10;
  let focusDuckScale = 1;

  // Movement state & edge detectors (all primitives -> zero per-frame allocations)
  let hasInitialState = false;
  let simTime = 0;
  let prevGrounded = true;
  let prevRoll = -1;
  let prevVerticalSpeed = 0;
  let prevInWater = false;
  let retainedPath = 0;
  let airTime = 0;
  let peakFallSpeed = 0;
  let stepCounter = 0;
  let rollMidFired = false;

  // Grounded, non-rolling countdown for the second landing boot
  let pendingLandBootTimer = 0;
  let pendingLandBootGain = 0;
  let pendingLandBootRate = 0;

  // Cooldown timestamps
  let lastStepTime = -10;
  let lastJumpTime = -10;
  let lastLandTime = -10;
  let lastRollTime = -10;
  let lastRollMidTime = -10;
  let lastRelayCtxTime = -10;

  // Throttled wind & focus release updates
  let windModAccum = 0;
  let lastWindSprintT = -1;

  function canAllocateVoice(category: VoiceCategory): boolean {
    return activeVoices < MAX_ACTIVE_VOICES && categoryVoices[category] < CATEGORY_CAPS[category];
  }

  function acquireVoice(category: VoiceCategory): () => void {
    activeVoices++;
    categoryVoices[category]++;
    let released = false;
    return () => {
      if (released) return;
      released = true;
      if (activeVoices > 0) activeVoices--;
      if (categoryVoices[category] > 0) categoryVoices[category]--;
    };
  }

  function clearActiveOneShots(): void {
    for (const cancel of activeOneShotCancels) {
      cancel();
    }
    activeOneShotCancels.clear();
  }

  function registerOneShotCancel(cancel: () => void): () => void {
    const wrapped = () => {
      activeOneShotCancels.delete(wrapped);
      cancel();
    };
    activeOneShotCancels.add(wrapped);
    return wrapped;
  }

  function nextRand(): number {
    let x = rngState | 0;
    x ^= x << 13;
    x ^= x >>> 17;
    x ^= x << 5;
    rngState = x;
    return (x >>> 0) / 0x100000000;
  }

  function jitter(spread: number): number {
    return 1 + (nextRand() * 2 - 1) * spread;
  }

  function pickNonRepeatingIndex(len: number, prev: number): number {
    if (len <= 1) return 0;
    const raw = Math.floor(nextRand() * len);
    if (raw === prev) {
      return (raw + 1 + Math.floor(nextRand() * (len - 1))) % len;
    }
    return raw;
  }

  function clearSuspendTimer(): void {
    if (suspendTimer !== null) {
      clearTimeout(suspendTimer);
      suspendTimer = null;
    }
  }

  function isAudible(): boolean {
    return (
      desiredActive &&
      !windowBlurred &&
      !disposed &&
      !audioUnavailable &&
      !isDocumentHidden() &&
      ctx !== null
    );
  }

  function updateAmbienceDucking(now: number): void {
    if (!ambienceBus) return;
    const scale = now < focusDuckUntilCtxTime ? focusDuckScale : 1;
    const target = AMBIENCE_BUS_GAIN * scale;
    if (Math.abs(target - lastAmbienceBusTarget) > 0.005) {
      const tau = target < lastAmbienceBusTarget ? 0.09 : 0.55;
      ambienceBus.gain.setTargetAtTime(target, now, tau);
      lastAmbienceBusTarget = target;
    }
  }

  function notifyForegroundFocus(durationSec: number, duckScale: number): void {
    if (!ctx) return;
    const now = ctx.currentTime;
    const until = now + durationSec;
    if (until > focusDuckUntilCtxTime) focusDuckUntilCtxTime = until;
    if (duckScale < focusDuckScale || now >= focusDuckUntilCtxTime - durationSec) {
      focusDuckScale = duckScale;
    }
    updateAmbienceDucking(now);
  }

  function startForestBed(buffer: AudioBuffer): void {
    if (disposed || !ctx || !ambienceBus || forestSource) return;
    try {
      const src = ctx.createBufferSource();
      src.buffer = buffer;
      src.loop = true;

      const hp = ctx.createBiquadFilter();
      hp.type = 'highpass';
      hp.frequency.value = 110;

      const lp = ctx.createBiquadFilter();
      lp.type = 'lowpass';
      lp.frequency.value = 7400;
      lp.Q.value = 0.65;

      const gain = ctx.createGain();
      const now = ctx.currentTime;
      gain.gain.setValueAtTime(0.0001, now);
      gain.gain.linearRampToValueAtTime(lastForestTarget, now + 1.2);

      src.connect(hp);
      hp.connect(lp);
      lp.connect(gain);
      gain.connect(ambienceBus);
      src.start(now);

      forestSource = src;
      forestHighpass = hp;
      forestLowpass = lp;
      forestGain = gain;
      windRig?.setHasForestBed(true, now);
    } catch {
      // Keep procedural wind bed running cleanly if forest bed fails
    }
  }

  function suspendContextNow(): void {
    clearSuspendTimer();
    clearActiveOneShots();
    machine?.silenceTransients();
    if (!disposed && ctx && !isAudible() && ctx.state === 'running') {
      void ctx.suspend().catch(() => {});
    }
  }

  function applyAudibilityRamp(shouldPlay: boolean, immediateRelease = false): void {
    if (!ctx || !masterGain || disposed) return;
    clearSuspendTimer();

    const now = ctx.currentTime;
    try {
      const param = masterGain.gain as AudioParam & {
        cancelAndHoldAtTime?: (cancelTime: number) => AudioParam;
      };
      if (typeof param.cancelAndHoldAtTime === 'function') {
        param.cancelAndHoldAtTime(now);
      } else {
        param.cancelScheduledValues(now);
        const currentVal = Number.isFinite(param.value)
          ? param.value
          : shouldPlay
            ? 0
            : MASTER_GAIN;
        param.setValueAtTime(currentVal, now);
      }

      if (shouldPlay) {
        if (ctx.state === 'suspended') {
          void ctx.resume().catch(() => {});
        }
        param.linearRampToValueAtTime(MASTER_GAIN, now + FADE_IN_SEC);
      } else {
        pendingLandBootTimer = 0;
        if (immediateRelease || isDocumentHidden()) {
          // Background tabs throttle timers; zero gain, release one-shots, and suspend immediately.
          param.setValueAtTime(0, now);
          suspendContextNow();
        } else {
          const fadeSec = windowBlurred ? BLUR_FADE_OUT_SEC : FADE_OUT_SEC;
          const delayMs = windowBlurred ? BLUR_SUSPEND_DELAY_MS : SUSPEND_DELAY_MS;
          param.linearRampToValueAtTime(0, now + fadeSec);
          suspendTimer = setTimeout(() => {
            suspendTimer = null;
            if (!disposed && ctx && !isAudible()) {
              suspendContextNow();
            }
          }, delayMs);
        }
      }
    } catch {
      // Ignore Web Audio state errors on restricted devices
    }
  }

  // Real release on blur, hidden tab, or pagehide: prevents inactive-tab double audio and
  // guarantees stale voices never burst when the user returns.
  const handleVisibilityChange = (): void => {
    if (disposed) return;
    if (isDocumentHidden()) {
      desiredActive = false;
      pendingLandBootTimer = 0;
      if (ctx) applyAudibilityRamp(false, true);
    }
  };

  const handleWindowBlur = (): void => {
    if (disposed) return;
    windowBlurred = true;
    desiredActive = false;
    pendingLandBootTimer = 0;
    if (ctx) applyAudibilityRamp(false, isDocumentHidden());
  };

  const handleWindowFocus = (): void => {
    if (disposed) return;
    windowBlurred = false;
    // Never auto-resume on focus alone: wait for explicit setActive(true) gesture.
  };

  const handlePageHide = (): void => {
    if (disposed) return;
    windowBlurred = true;
    desiredActive = false;
    pendingLandBootTimer = 0;
    if (ctx) applyAudibilityRamp(false, true);
  };

  function ensureContext(): boolean {
    if (disposed || audioUnavailable) return false;
    if (ctx) return true;

    const Ctor = getAudioContextCtor();
    if (!Ctor) {
      audioUnavailable = true;
      return false;
    }

    try {
      const audioCtx = new Ctor();
      const master = audioCtx.createGain();
      master.gain.value = 0;
      master.connect(audioCtx.destination);

      let mixTarget: AudioNode = master;
      if (typeof audioCtx.createDynamicsCompressor === 'function') {
        const comp = audioCtx.createDynamicsCompressor();
        comp.threshold.value = -14;
        comp.knee.value = 14;
        comp.ratio.value = 4;
        comp.attack.value = 0.005;
        comp.release.value = 0.18;
        comp.connect(master);
        limiter = comp;
        mixTarget = comp;
      }

      const foley = audioCtx.createGain();
      foley.gain.value = FOLEY_BUS_GAIN;
      foley.connect(mixTarget);

      const combat = audioCtx.createGain();
      combat.gain.value = COMBAT_BUS_GAIN;
      combat.connect(mixTarget);

      const ambience = audioCtx.createGain();
      ambience.gain.value = AMBIENCE_BUS_GAIN;
      ambience.connect(mixTarget);

      const relay = audioCtx.createGain();
      relay.gain.value = RELAY_BUS_GAIN;
      relay.connect(mixTarget);

      const noise = createLoopingPinkNoiseBuffer(audioCtx);
      const wind = createWindRig(audioCtx, noise, ambience);

      ctx = audioCtx;
      masterGain = master;
      foleyBus = foley;
      combatBus = combat;
      ambienceBus = ambience;
      relayBus = relay;
      noiseBuffer = noise;
      windRig = wind;
      machine = playReedbinder(audioCtx, noise, ambience, REEDBINDER_SITE, (spatialInput, rate, delay) => {
        playSample(library.lift, 0, spatialInput, 0.56, rate, 0, delay, 'lowpass', 4800, 'world');
      });

      if (!lifecycleAttached) {
        if (typeof document !== 'undefined') {
          document.addEventListener('visibilitychange', handleVisibilityChange);
        }
        if (typeof window !== 'undefined' && typeof window.addEventListener === 'function') {
          window.addEventListener('blur', handleWindowBlur);
          window.addEventListener('focus', handleWindowFocus);
          window.addEventListener('pagehide', handlePageHide);
        }
        lifecycleAttached = true;
      }

      if (!samplesRequested) {
        samplesRequested = true;
        abortController = typeof AbortController !== 'undefined' ? new AbortController() : null;
        const signal = abortController?.signal ?? ({ aborted: false } as AbortSignal);
        loadSampleLibrary(audioCtx, library, signal, {
          onAmbienceLoaded: startForestBed,
          onCreekLoaded(buffer) {
            if (!disposed && ctx && ambienceBus && typeof ctx.createStereoPanner === 'function') {
              stream = playCreek(ctx, buffer, ambienceBus, creek);
            }
          },
        });
      }

      return true;
    } catch {
      audioUnavailable = true;
      return false;
    }
  }

  function playSample(
    bank: readonly LoadedSample[],
    idx: number,
    dest: AudioNode,
    gainAmount: number,
    playbackRate: number,
    pan: number,
    delaySec: number,
    filterType: BiquadFilterType | null,
    filterFreq: number,
    category: VoiceCategory,
    durationSec?: number,
    filterQ?: number,
  ): boolean {
    if (!ctx || !canAllocateVoice(category)) return false;
    const sample = bank[idx];
    if (!sample || !sample.buffer) return false;

    const release = acquireVoice(category);
    try {
      const startTime = ctx.currentTime + delaySec;
      const src = ctx.createBufferSource();
      src.buffer = sample.buffer;
      src.playbackRate.value = playbackRate;

      const gain = ctx.createGain();
      const targetGain = clamp(gainAmount * sample.trim, 0, 1.0);
      gain.gain.value = targetGain;

      if (durationSec !== undefined && durationSec > 0.03) {
        const fadeStart = startTime + Math.max(0.01, durationSec - 0.025);
        gain.gain.setValueAtTime(targetGain, startTime);
        gain.gain.setValueAtTime(targetGain, fadeStart);
        gain.gain.linearRampToValueAtTime(0.0001, startTime + durationSec);
      }

      let chain: AudioNode = src;
      let filter: BiquadFilterNode | null = null;
      if (filterType !== null && filterFreq > 0) {
        filter = ctx.createBiquadFilter();
        filter.type = filterType;
        filter.frequency.value = filterFreq;
        if (filterQ !== undefined && filterQ > 0) {
          filter.Q.value = filterQ;
        }
        chain.connect(filter);
        chain = filter;
      }

      chain.connect(gain);
      let panner: StereoPannerNode | null = null;
      if (pan !== 0 && typeof ctx.createStereoPanner === 'function') {
        panner = ctx.createStereoPanner();
        panner.pan.value = clamp(pan, -1, 1);
        gain.connect(panner);
        panner.connect(dest);
      } else {
        gain.connect(dest);
      }

      let finished = false;
      const cleanup = () => {
        if (finished) return;
        finished = true;
        activeOneShotCancels.delete(cancel);
        src.onended = null;
        src.disconnect();
        if (filter) filter.disconnect();
        gain.disconnect();
        if (panner) panner.disconnect();
        release();
      };
      const cancel = () => {
        if (finished) return;
        try {
          src.stop();
        } catch {
          // Ignore already-stopped source
        }
        cleanup();
      };

      src.onended = cleanup;
      if (durationSec !== undefined && durationSec > 0) {
        src.start(startTime, 0, durationSec + 0.01);
      } else {
        src.start(startTime);
      }
      activeOneShotCancels.add(cancel);
      return true;
    } catch {
      release();
      return false;
    }
  }

  const combatAudio = createCombatAudio({
    getContext: () => ctx,
    getCombatBus: () => combatBus,
    getNoiseBuffer: () => noiseBuffer,
    library,
    playSample,
    canAllocateVoice,
    acquireVoice,
    registerCancel: (cancel) => {
      registerOneShotCancel(cancel);
    },
    nextRand,
    jitter,
    notifyCombatFocus: (dur) => notifyForegroundFocus(dur, 0.62),
  });

  // Keep the natural scrape before and after the plant. Only trim the bass rumble and keep grit restrained.
  function dryContact(
    onStone: boolean,
    gain: number,
    rate: number,
    pan: number,
    delay = 0,
    path = 0,
  ): boolean {
    if (!foleyBus) return false;
    if (onStone) {
      return playSample(
        library.stepStone,
        nextStone(),
        foleyBus,
        gain,
        rate,
        pan,
        delay,
        'highpass',
        120,
        'foleyPrimary',
      );
    }
    const p = clampUnit(path);
    const boot = playSample(
      library.stepGrass,
      nextGrass(),
      foleyBus,
      gain * (1 - 0.38 * p),
      rate,
      pan,
      delay,
      'highpass',
      130,
      'foleyPrimary',
    );
    if (p < 0.04) return boot;
    const grit = playSample(
      library.stepTrail,
      nextTrail(),
      foleyBus,
      gain * p * 0.56,
      rate * jitter(0.05),
      pan,
      delay + 0.007,
      'highpass',
      320,
      'foleySecondary',
    );
    return boot || grit;
  }

  function triggerFootstep(
    onStone: boolean,
    inWater: boolean,
    sprintT: number,
    side: number,
    path: number,
  ): void {
    if (!ctx || !foleyBus || !noiseBuffer) return;
    const minStepGap = MIN_STEP_GAP_WALK - sprintT * (MIN_STEP_GAP_WALK - MIN_STEP_GAP_SPRINT);
    if (simTime - lastStepTime < minStepGap) return;
    lastStepTime = simTime;
    stepCounter++;

    const pan = side * (inWater ? 0.075 : onStone ? 0.065 : 0.05);
    const rate = (0.965 + sprintT * (inWater ? 0.105 : 0.075)) * jitter(0.036);
    const gain = (inWater ? 0.11 + sprintT * 0.055 : 0.1 + sprintT * 0.06) * jitter(0.085);

    let played: boolean;
    if (inWater) {
      lastWaterStepIdx = pickNonRepeatingIndex(library.stepWater.length, lastWaterStepIdx);
      played = playSample(
        library.stepWater,
        lastWaterStepIdx,
        foleyBus,
        gain,
        rate,
        pan,
        0,
        'highpass',
        165,
        'foleyPrimary',
      );
    } else {
      played = dryContact(onStone, gain, rate, pan, 0, path);
    }

    if (!played && canAllocateVoice('foleyPrimary')) {
      const release = acquireVoice('foleyPrimary');
      const cancel = inWater
        ? playFallbackWaterSplash(ctx, noiseBuffer, foleyBus, ctx.currentTime, false, gain, rate, pan, release)
        : playFallbackStep(ctx, noiseBuffer, foleyBus, ctx.currentTime, onStone, gain, rate, pan, release);
      registerOneShotCancel(cancel);
    }

    // Subtle cloth gear whisper on every 4th sprint stride (avoid constant rustle piling)
    if (sprintT > 0.6 && (stepCounter & 3) === 0 && canAllocateVoice('foleySecondary')) {
      lastClothIdx = pickNonRepeatingIndex(library.cloth.length, lastClothIdx);
      playSample(
        library.cloth,
        lastClothIdx,
        foleyBus,
        0.022 * sprintT * jitter(0.08),
        1.08 * jitter(0.05),
        -pan * 0.5,
        0.012,
        'highpass',
        520,
        'foleySecondary',
      );
    }
  }

  function triggerJump(onStone: boolean, inWater: boolean, path: number): void {
    if (!ctx || !foleyBus || !noiseBuffer) return;
    if (simTime - lastJumpTime < MIN_JUMP_GAP) return;
    lastJumpTime = simTime;

    if (inWater) {
      lastWaterStepIdx = pickNonRepeatingIndex(library.stepWater.length, lastWaterStepIdx);
      const played = playSample(
        library.stepWater,
        lastWaterStepIdx,
        foleyBus,
        0.125 * jitter(0.06),
        1.12 * jitter(0.05),
        0,
        0,
        'highpass',
        180,
        'foleyPrimary',
      );
      if (!played && canAllocateVoice('foleyPrimary')) {
        const release = acquireVoice('foleyPrimary');
        const cancel = playFallbackWaterSplash(
          ctx, noiseBuffer, foleyBus, ctx.currentTime, false, 0.13, 1.12, 0, release,
        );
        registerOneShotCancel(cancel);
      }
    } else {
      dryContact(onStone, 0.115 * jitter(0.07), 1.08 * jitter(0.035), 0, 0, path);
    }

    // Soft gear lift; fall back to synthesized air only when cloth buffer isn't ready
    lastClothIdx = pickNonRepeatingIndex(library.cloth.length, lastClothIdx);
    const playedCloth = playSample(
      library.cloth,
      lastClothIdx,
      foleyBus,
      0.052 * jitter(0.07),
      1.15 * jitter(0.05),
      0,
      0.006,
      'highpass',
      480,
      'foleySecondary',
    );

    if (!playedCloth && canAllocateVoice('foleySecondary')) {
      const release = acquireVoice('foleySecondary');
      const cancel = playJumpAir(ctx, noiseBuffer, foleyBus, ctx.currentTime, jitter(0.05), release);
      registerOneShotCancel(cancel);
    }
  }

  function triggerLanding(
    onStone: boolean,
    inWater: boolean,
    impactSpeed: number,
    path: number,
    allowSecondBoot: boolean,
  ): void {
    if (!ctx || !foleyBus || !noiseBuffer) return;
    if (simTime - lastLandTime < MIN_LAND_GAP) return;
    lastLandTime = simTime;
    lastStepTime = simTime;
    pendingLandBootTimer = 0;

    const intensity = clamp((impactSpeed - 1.8) / 8.5, 0.16, 1.0);

    if (inWater) {
      const splashRate = (1.03 - intensity * 0.12) * jitter(0.05);
      const splashGain = (0.12 + intensity * 0.13) * jitter(0.06);
      lastWaterLandIdx = pickNonRepeatingIndex(library.landWater.length, lastWaterLandIdx);
      const playedSplash = playSample(
        library.landWater,
        lastWaterLandIdx,
        foleyBus,
        splashGain,
        splashRate,
        0,
        0,
        'highpass',
        125,
        'foleyPrimary',
      );

      if (!playedSplash && canAllocateVoice('foleyPrimary')) {
        const release = acquireVoice('foleyPrimary');
        const cancel = playFallbackWaterSplash(
          ctx, noiseBuffer, foleyBus, ctx.currentTime, true, splashGain, splashRate, 0, release,
        );
        registerOneShotCancel(cancel);
      }

      // Secondary spray shimmer only on hard jumps into the creek
      if (intensity > 0.72 && canAllocateVoice('foleySecondary')) {
        lastWaterStepIdx = pickNonRepeatingIndex(library.stepWater.length, lastWaterStepIdx);
        playSample(
          library.stepWater,
          lastWaterStepIdx,
          foleyBus,
          (0.055 + intensity * 0.04) * jitter(0.06),
          1.12 * jitter(0.05),
          jitter(0.08) - 1,
          0.025,
          'highpass',
          420,
          'foleySecondary',
        );
      }

      lastClothIdx = pickNonRepeatingIndex(library.cloth.length, lastClothIdx);
      playSample(
        library.cloth,
        lastClothIdx,
        foleyBus,
        (0.042 + intensity * 0.042) * jitter(0.07),
        0.95 * jitter(0.05),
        0,
        0.022,
        'highpass',
        380,
        'foleySecondary',
      );
      return;
    }

    // One boot absorbs most of the weight. The other plants a few frames later if still grounded.
    const surfRate = (1.01 - intensity * 0.08) * jitter(0.035);
    const playedSurface = dryContact(onStone, 0.12 + intensity * 0.095, surfRate, -0.05, 0, path);
    if (playedSurface && allowSecondBoot && intensity > 0.36) {
      pendingLandBootTimer = 0.05 + intensity * 0.028;
      pendingLandBootGain = 0.055 + intensity * 0.05;
      pendingLandBootRate = surfRate * 1.05;
    }

    if (!playedSurface && canAllocateVoice('foleyPrimary')) {
      const release = acquireVoice('foleyPrimary');
      const cancel = playFallbackStep(
        ctx, noiseBuffer, foleyBus, ctx.currentTime, onStone, 0.15 + intensity * 0.11, surfRate, 0, release,
      );
      registerOneShotCancel(cancel);
    }

    lastClothIdx = pickNonRepeatingIndex(library.cloth.length, lastClothIdx);
    playSample(
      library.cloth,
      lastClothIdx,
      foleyBus,
      (0.048 + intensity * 0.05) * jitter(0.07),
      0.94 * jitter(0.05),
      0,
      0.022,
      'highpass',
      360,
      'foleySecondary',
    );
  }

  function triggerRollStart(onStone: boolean, inWater: boolean, path: number): void {
    if (!ctx || !foleyBus || !noiseBuffer) return;
    if (simTime - lastRollTime < MIN_ROLL_GAP) return;
    lastRollTime = simTime;

    // 1. Real CC0 cloth tumble rustle (primary roll signature)
    lastClothIdx = pickNonRepeatingIndex(library.cloth.length, lastClothIdx);
    const playedCloth = playSample(
      library.cloth,
      lastClothIdx,
      foleyBus,
      0.095 * jitter(0.07),
      1.02 * jitter(0.05),
      0,
      0.008,
      'highpass',
      300,
      'foleyPrimary',
    );

    // 2. Fallback airy dodge whoosh only when recorded cloth isn't available yet (avoids duplicate noise)
    if (!playedCloth && canAllocateVoice('foleyPrimary')) {
      const release = acquireVoice('foleyPrimary');
      const cancel = playRollWhoosh(ctx, noiseBuffer, foleyBus, ctx.currentTime, jitter(0.06), release);
      registerOneShotCancel(cancel);
    }

    // 3. Subtle initial push-off brush (or splash if dodging in creek)
    if (inWater) {
      lastWaterStepIdx = pickNonRepeatingIndex(library.stepWater.length, lastWaterStepIdx);
      const played = playSample(
        library.stepWater,
        lastWaterStepIdx,
        foleyBus,
        0.13 * jitter(0.07),
        1.06 * jitter(0.05),
        0,
        0,
        'highpass',
        170,
        'foleyPrimary',
      );
      if (!played && canAllocateVoice('foleyPrimary')) {
        const release = acquireVoice('foleyPrimary');
        const cancel = playFallbackWaterSplash(
          ctx, noiseBuffer, foleyBus, ctx.currentTime, false, 0.13, 1.06, 0, release,
        );
        registerOneShotCancel(cancel);
      }
    } else {
      dryContact(onStone, 0.085 * jitter(0.07), 1.05 * jitter(0.04), 0, 0, path);
    }
  }

  function triggerRollMidSettle(onStone: boolean, inWater: boolean, path: number): void {
    if (!ctx || !foleyBus || !noiseBuffer) return;
    if (simTime - lastRollMidTime < MIN_ROLL_MID_GAP) return;
    lastRollMidTime = simTime;

    if (inWater) {
      lastWaterLandIdx = pickNonRepeatingIndex(library.landWater.length, lastWaterLandIdx);
      const played = playSample(
        library.landWater,
        lastWaterLandIdx,
        foleyBus,
        0.11 * jitter(0.07),
        0.96 * jitter(0.05),
        0,
        0,
        'lowpass',
        2600,
        'foleyPrimary',
      );
      if (!played && canAllocateVoice('foleyPrimary')) {
        const release = acquireVoice('foleyPrimary');
        const cancel = playFallbackWaterSplash(
          ctx, noiseBuffer, foleyBus, ctx.currentTime, true, 0.11, 0.96, 0, release,
        );
        registerOneShotCancel(cancel);
      }
    } else {
      dryContact(onStone, 0.092 * jitter(0.07), 0.88 * jitter(0.05), 0, 0.015, path);
    }

    if (categoryVoices.foleySecondary === 0) {
      lastClothIdx = pickNonRepeatingIndex(library.cloth.length, lastClothIdx);
      playSample(
        library.cloth,
        lastClothIdx,
        foleyBus,
        0.045 * jitter(0.07),
        0.94 * jitter(0.05),
        0,
        0.02,
        'highpass',
        360,
        'foleySecondary',
      );
    }
  }

  return {
    setActive(active: boolean): void {
      if (disposed) return;

      if (active) {
        // Refuse activation while tab is hidden (prevents inactive-tab double audio).
        if (isDocumentHidden()) {
          desiredActive = false;
          if (ctx) applyAudibilityRamp(false, true);
          return;
        }
        windowBlurred = false;
        desiredActive = true;
        if (!ensureContext()) return;
        applyAudibilityRamp(true);
      } else {
        desiredActive = false;
        pendingLandBootTimer = 0;
        if (ctx) applyAudibilityRamp(false, isDocumentHidden());
      }
    },

    update(
      dt: number,
      speed: number,
      grounded: boolean,
      roll: number,
      verticalSpeed: number,
      onStone: boolean,
      inWater = false,
      path = 0,
    ): void {
      if (disposed) return;
      if (!Number.isFinite(dt) || dt <= 0) return;

      const safeDt = dt > MAX_DT ? MAX_DT : dt;
      const safeSpeed = Number.isFinite(speed) && speed > 0 ? speed : 0;
      const safeRoll = Number.isFinite(roll) ? roll : -1;
      const safeVy = Number.isFinite(verticalSpeed) ? verticalSpeed : 0;
      const isRolling = safeRoll >= 0;
      const wet = inWater === true;
      const safePath = onStone || wet ? 0 : clampUnit(path);

      simTime += safeDt;

      // Latch initial state on first frame so spawn never triggers phantom edge sounds
      if (!hasInitialState) {
        hasInitialState = true;
        prevGrounded = grounded;
        prevRoll = safeRoll;
        prevVerticalSpeed = safeVy;
        prevInWater = wet;
        retainedPath = grounded ? safePath : 0;
        airTime = 0;
        peakFallSpeed = 0;
        rollMidFired = isRolling && safeRoll >= ROLL_MID_PROGRESS;
        pendingLandBootTimer = 0;
        return;
      }

      const audible = isAudible();
      const wasRolling = prevRoll >= 0;
      const contactPath =
        onStone || wet ? 0 : grounded ? safePath : safePath > 0 ? safePath : retainedPath;

      // 0. Second landing boot only completes while still grounded, dry, and not rolling.
      if (pendingLandBootTimer > 0) {
        if (!grounded || isRolling || wet || !audible) {
          pendingLandBootTimer = 0;
        } else {
          pendingLandBootTimer -= safeDt;
          if (pendingLandBootTimer <= 0) {
            pendingLandBootTimer = 0;
            dryContact(onStone, pendingLandBootGain, pendingLandBootRate, 0.05, 0, safePath);
          }
        }
      }

      // 1. Dodge roll start & mid-roll ground recovery brush
      if (isRolling) {
        if (!wasRolling || safeRoll < prevRoll - 0.4) {
          rollMidFired = false;
          if (audible) {
            triggerRollStart(onStone, wet, contactPath);
          }
        } else if (!rollMidFired && grounded && safeRoll >= ROLL_MID_PROGRESS) {
          rollMidFired = true;
          if (audible) {
            triggerRollMidSettle(onStone, wet, safePath);
          }
        }
      } else {
        rollMidFired = false;
      }

      // 2. Jump takeoff & airborne fall tracking
      if (prevGrounded && !grounded) {
        airTime = 0;
        peakFallSpeed = safeVy < 0 ? -safeVy : 0;
        if (!isRolling && safeVy > JUMP_TAKEOFF_VY && audible) {
          const jumpWet = prevInWater || wet;
          const jumpPath = onStone || jumpWet ? 0 : safePath > 0 ? safePath : retainedPath;
          triggerJump(onStone, jumpWet, jumpPath);
        }
      } else if (!grounded) {
        airTime += safeDt;
        if (safeVy < 0 && -safeVy > peakFallSpeed) {
          peakFallSpeed = -safeVy;
        }
      }

      // 3. Landing edge (accounts for controllers that zero verticalSpeed on touchdown tick)
      if (!prevGrounded && grounded) {
        let impactSpeed = peakFallSpeed;
        if (-safeVy > impactSpeed) impactSpeed = -safeVy;
        if (-prevVerticalSpeed > impactSpeed) impactSpeed = -prevVerticalSpeed;

        if ((airTime >= LAND_MIN_AIR_TIME || impactSpeed >= LAND_MIN_IMPACT_SPEED) && audible) {
          triggerLanding(onStone, wet, impactSpeed, safePath, !isRolling);
        }
        airTime = 0;
        peakFallSpeed = 0;
      }

      // Throttle wind & ambient focus release updates separately from footfalls.
      const sprintT = clamp((safeSpeed - WIND_START) / (SPRINT_SPEED - WIND_START), 0, 1);
      windModAccum += safeDt;
      if (windModAccum >= 0.1) {
        windModAccum = 0;
        if (audible && ctx) {
          const now = ctx.currentTime;
          updateAmbienceDucking(now);
          if (windRig) {
            const effectiveSprint = grounded ? sprintT : sprintT * 0.7;
            if (Math.abs(effectiveSprint - lastWindSprintT) > 0.025) {
              lastWindSprintT = effectiveSprint;
              windRig.setSpeedFactor(effectiveSprint, now);
            }
          }
        }
      }

      prevGrounded = grounded;
      prevRoll = safeRoll;
      prevVerticalSpeed = safeVy;
      prevInWater = wet;
      if (grounded) {
        retainedPath = safePath;
      }
    },

    listen(x, z, yaw, attention, effort) {
      if (Number.isFinite(x) && Number.isFinite(z)) {
        listenerX = x;
        listenerZ = z;
        listenerYaw = Number.isFinite(yaw) ? yaw : 0;
        hasListener = true;
      }
      if (!isAudible() || !ctx) return;

      const now = ctx.currentTime;
      updateAmbienceDucking(now);

      // Single clear nearby ambient focus: arbitrate between Reedbinder, Creek, and Forest bed
      // so overlapping continuous beds stay calm and never stack loudness.
      let creekProx = 0;
      if (stream) {
        creekProx = stream.peek(x, z, yaw);
      } else {
        creekProbe.sample(x, z, yaw);
        creekProx = creekProbe.proximity;
      }
      const rbProx = machine ? machine.peek(x, z, yaw, attention, effort) : 0;

      const rbFocusWeight = rbProx * (1 + 0.35 * clampUnit(attention));
      let creekScale = 1;
      let rbScale = 1;
      if (rbProx > 0.14 && rbFocusWeight >= creekProx * 0.85) {
        // Reedbinder is the clear nearby focus: gently tuck the creek underneath
        creekScale = clamp(1 - 0.56 * rbProx, 0.42, 1);
      } else if (creekProx > 0.14 && rbProx > 0.05) {
        // Creek is dominant: keep distant/secondary machine subtle
        rbScale = clamp(1 - 0.48 * creekProx, 0.48, 1);
      }

      stream?.listen(x, z, yaw, creekScale);
      machine?.listen(x, z, yaw, attention, effort, rbScale);

      // Gently tuck the forest wind bed whenever a close spatial ambience is active
      const dominantNear = Math.max(creekProx, rbProx);
      const nextForestTarget = FOREST_BED_GAIN * clamp(1 - 0.54 * dominantNear, 0.44, 1);
      if (Math.abs(nextForestTarget - lastForestTarget) > 0.008) {
        lastForestTarget = nextForestTarget;
        if (forestGain) {
          forestGain.gain.setTargetAtTime(nextForestTarget, now, 0.28);
        }
      }
    },

    footstep(side, speed, onStone, inWater, path = 0) {
      if (!isAudible()) return;
      const sprintT = clamp((speed - WALK_SPEED) / (SPRINT_SPEED - WALK_SPEED), 0, 1);
      triggerFootstep(onStone, inWater, sprintT, side, onStone || inWater ? 0 : clampUnit(path));
    },

    combat(frame: CombatFrame, selfId: string): void {
      if (!isAudible()) return;
      combatAudio.process(frame, selfId, listenerX, listenerZ, listenerYaw, hasListener);
    },

    reset(): void {
      if (disposed) return;

      hasInitialState = false;
      simTime = 0;
      prevGrounded = true;
      prevRoll = -1;
      prevVerticalSpeed = 0;
      prevInWater = false;
      retainedPath = 0;
      airTime = 0;
      peakFallSpeed = 0;
      stepCounter = 0;
      rollMidFired = false;

      pendingLandBootTimer = 0;
      pendingLandBootGain = 0;
      pendingLandBootRate = 0;

      lastStepTime = -10;
      lastJumpTime = -10;
      lastLandTime = -10;
      lastRollTime = -10;
      lastRollMidTime = -10;
      lastRelayCtxTime = -10;

      focusDuckUntilCtxTime = -10;
      focusDuckScale = 1;
      lastAmbienceBusTarget = AMBIENCE_BUS_GAIN;
      lastForestTarget = FOREST_BED_GAIN;

      windModAccum = 0;
      lastWindSprintT = -1;

      clearActiveOneShots();
      combatAudio.reset();

      if (ctx) {
        const now = ctx.currentTime;
        if (windRig) windRig.setSpeedFactor(0, now);
        if (ambienceBus) ambienceBus.gain.setTargetAtTime(AMBIENCE_BUS_GAIN, now, 0.08);
        if (forestGain) forestGain.gain.setTargetAtTime(FOREST_BED_GAIN, now, 0.08);
      }
      stream?.reset();
      machine?.reset();
    },

    relay(completed, step) {
      if (!isAudible() || !ctx || !relayBus || !noiseBuffer) return;

      const now = ctx.currentTime;
      if (now - lastRelayCtxTime < MIN_RELAY_GAP) return;
      if (!canAllocateVoice('relay')) return;
      lastRelayCtxTime = now;

      notifyForegroundFocus(completed ? 1.8 : 1.1, 0.66);

      // The catch snaps shut, then the housing settles just before the field lights up.
      playSample(library.relayCatch, 0, relayBus, 0.16, 1.04, -0.1, 0, 'lowpass', 4200, 'relay');
      if (canAllocateVoice('relay')) {
        const release = acquireVoice('relay');
        try {
          const cancel = playRelaySignal(ctx, noiseBuffer, relayBus, now + 0.055, completed, step, release);
          registerOneShotCancel(cancel);
        } catch {
          release();
        }
      }
    },

    dispose(): void {
      if (disposed) return;
      disposed = true;
      desiredActive = false;
      windowBlurred = false;
      pendingLandBootTimer = 0;

      clearSuspendTimer();
      clearActiveOneShots();
      combatAudio.reset();

      stream?.dispose();
      stream = undefined;
      machine?.dispose();
      machine = undefined;
      if (abortController) {
        abortController.abort();
        abortController = null;
      }

      if (lifecycleAttached) {
        if (typeof document !== 'undefined') {
          document.removeEventListener('visibilitychange', handleVisibilityChange);
        }
        if (typeof window !== 'undefined' && typeof window.removeEventListener === 'function') {
          window.removeEventListener('blur', handleWindowBlur);
          window.removeEventListener('focus', handleWindowFocus);
          window.removeEventListener('pagehide', handlePageHide);
        }
        lifecycleAttached = false;
      }

      if (windRig) {
        windRig.dispose();
        windRig = null;
      }

      if (forestSource) {
        try {
          forestSource.stop();
        } catch {
          // Ignore already-stopped source
        }
        forestSource.disconnect();
        forestSource = null;
      }
      if (forestHighpass) {
        forestHighpass.disconnect();
        forestHighpass = null;
      }
      if (forestLowpass) {
        forestLowpass.disconnect();
        forestLowpass = null;
      }
      if (forestGain) {
        forestGain.disconnect();
        forestGain = null;
      }

      if (foleyBus) {
        foleyBus.disconnect();
        foleyBus = null;
      }
      if (combatBus) {
        combatBus.disconnect();
        combatBus = null;
      }
      if (ambienceBus) {
        ambienceBus.disconnect();
        ambienceBus = null;
      }
      if (relayBus) {
        relayBus.disconnect();
        relayBus = null;
      }
      if (limiter) {
        limiter.disconnect();
        limiter = null;
      }
      if (masterGain) {
        masterGain.disconnect();
        masterGain = null;
      }

      noiseBuffer = null;
      activeVoices = 0;
      categoryVoices.foleyPrimary = 0;
      categoryVoices.foleySecondary = 0;
      categoryVoices.combatPrimary = 0;
      categoryVoices.combatSecondary = 0;
      categoryVoices.relay = 0;
      categoryVoices.world = 0;

      if (ctx) {
        const closing = ctx;
        ctx = null;
        if (closing.state !== 'closed' && typeof closing.close === 'function') {
          void closing.close().catch(() => {});
        }
      }
    },
  };
}
