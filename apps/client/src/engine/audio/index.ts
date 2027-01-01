import { SPRINT_SPEED, WALK_SPEED } from '@calyx/shared';
import { createEmptySampleLibrary, loadSampleLibrary, stepSequence } from './samples';
import { REEDBINDER_SITE, type ArenaLayout } from '@calyx/shared/arena';
import { playCreek } from './creek';
import { playReedbinder } from './reedbinder';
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

const MASTER_GAIN = 1.05;
const FOLEY_BUS_GAIN = 0.95;
const AMBIENCE_BUS_GAIN = 0.34;
const FOREST_BED_GAIN = 0.62;
const RELAY_BUS_GAIN = 0.85;

const FADE_IN_SEC = 0.09;
const FADE_OUT_SEC = 0.07;
const SUSPEND_DELAY_MS = 95;

const MAX_ACTIVE_VOICES = 14;

// Per-cue cooldown gates (seconds) to prevent voice spam on rapid input or geometry jitter
const MIN_STEP_GAP = 0.14;
const MIN_JUMP_GAP = 0.22;
const MIN_LAND_GAP = 0.18;
const MIN_ROLL_GAP = 0.24;
const MIN_ROLL_MID_GAP = 0.25;
const MIN_RELAY_GAP = 0.08;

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
  // Audio graph references (lazily created on first setActive(true))
  let ctx: AudioContext | null = null;
  let masterGain: GainNode | null = null;
  let foleyBus: GainNode | null = null;
  let ambienceBus: GainNode | null = null;
  let relayBus: GainNode | null = null;
  let limiter: DynamicsCompressorNode | null = null;
  let noiseBuffer: AudioBuffer | null = null;
  let windRig: WindRig | null = null;
  let stream: ReturnType<typeof playCreek> | undefined;
  let machine: ReturnType<typeof playReedbinder> | undefined;
  let forestSource: AudioBufferSourceNode | null = null;
  let forestFilter: BiquadFilterNode | null = null;
  let forestGain: GainNode | null = null;
  let abortController: AbortController | null = null;
  let suspendTimer: ReturnType<typeof setTimeout> | null = null;

  const library = createEmptySampleLibrary();

  // Lifecycle state
  let desiredActive = false;
  let audioUnavailable = false;
  let disposed = false;
  let visibilityAttached = false;
  let samplesRequested = false;

  // Voice tracking & deterministic fast PRNG (zero allocation in hot path)
  let activeVoices = 0;
  let rngState = 0x2f6e2b1;
  const activeFoleyCancels = new Set<() => void>();

  const nextGrass = stepSequence(library.stepGrass.length, nextRand);
  const nextStone = stepSequence(library.stepStone.length, nextRand);
  const nextTrail = stepSequence(library.stepTrail.length, nextRand);
  let lastWaterStepIdx = -1;
  let lastWaterLandIdx = -1;
  let lastClothIdx = -1;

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

  // Throttled wind speed modulation
  let windModAccum = 0;
  let lastWindSprintT = -1;

  const releaseVoice = (): void => {
    if (activeVoices > 0) activeVoices--;
  };

  function clearActiveFoley(): void {
    for (const cancel of activeFoleyCancels) {
      cancel();
    }
    activeFoleyCancels.clear();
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
    return desiredActive && !disposed && !audioUnavailable && !isDocumentHidden() && ctx !== null;
  }

  function startForestBed(buffer: AudioBuffer): void {
    if (disposed || !ctx || !ambienceBus || forestSource) return;
    try {
      const src = ctx.createBufferSource();
      src.buffer = buffer;
      src.loop = true;

      const hp = ctx.createBiquadFilter();
      hp.type = 'highpass';
      hp.frequency.value = 80;

      const gain = ctx.createGain();
      const now = ctx.currentTime;
      gain.gain.setValueAtTime(0.0001, now);
      gain.gain.linearRampToValueAtTime(FOREST_BED_GAIN, now + 1.4);

      src.connect(hp);
      hp.connect(gain);
      gain.connect(ambienceBus);
      src.start(now);

      forestSource = src;
      forestFilter = hp;
      forestGain = gain;
      windRig?.setHasForestBed(true, now);
    } catch {
      // Keep procedural wind bed running cleanly if forest bed fails
    }
  }

  function applyAudibilityRamp(shouldPlay: boolean): void {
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
        param.linearRampToValueAtTime(0, now + FADE_OUT_SEC);
        suspendTimer = setTimeout(() => {
          suspendTimer = null;
          if (!disposed && ctx && !isAudible() && ctx.state === 'running') {
            void ctx.suspend().catch(() => {});
          }
        }, SUSPEND_DELAY_MS);
      }
    } catch {
      // Ignore Web Audio state errors on restricted devices
    }
  }

  const handleVisibilityChange = (): void => {
    if (disposed || !ctx) return;
    if (isDocumentHidden()) {
      applyAudibilityRamp(false);
    } else if (desiredActive) {
      applyAudibilityRamp(true);
    }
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
        comp.threshold.value = -10;
        comp.knee.value = 12;
        comp.ratio.value = 6;
        comp.attack.value = 0.004;
        comp.release.value = 0.14;
        comp.connect(master);
        limiter = comp;
        mixTarget = comp;
      }

      const foley = audioCtx.createGain();
      foley.gain.value = FOLEY_BUS_GAIN;
      foley.connect(mixTarget);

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
      ambienceBus = ambience;
      relayBus = relay;
      noiseBuffer = noise;
      windRig = wind;
      machine = playReedbinder(audioCtx, noise, ambience, REEDBINDER_SITE, (spatialInput, rate, delay) => {
        playSample(library.lift, 0, spatialInput, 0.96, rate, 0, delay, null, 0);
      });

      if (!visibilityAttached && typeof document !== 'undefined') {
        document.addEventListener('visibilitychange', handleVisibilityChange);
        visibilityAttached = true;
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
  ): boolean {
    if (!ctx || activeVoices >= MAX_ACTIVE_VOICES) return false;
    const sample = bank[idx];
    if (!sample || !sample.buffer) return false;

    try {
      const startTime = ctx.currentTime + delaySec;
      const src = ctx.createBufferSource();
      src.buffer = sample.buffer;
      src.playbackRate.value = playbackRate;

      const gain = ctx.createGain();
      gain.gain.value = clamp(gainAmount * sample.trim, 0, 1.0);

      let chain: AudioNode = src;
      let filter: BiquadFilterNode | null = null;
      if (filterType !== null && filterFreq > 0) {
        filter = ctx.createBiquadFilter();
        filter.type = filterType;
        filter.frequency.value = filterFreq;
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
        activeFoleyCancels.delete(cancel);
        src.onended = null;
        src.disconnect();
        if (filter) filter.disconnect();
        gain.disconnect();
        if (panner) panner.disconnect();
        releaseVoice();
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
      src.start(startTime);
      activeVoices++;
      if (dest === foleyBus) {
        activeFoleyCancels.add(cancel);
      }
      return true;
    } catch {
      return false;
    }
  }

  // Keep the natural scrape before and after the plant. Only trim the bass rumble.
  function dryContact(
    onStone: boolean, gain: number, rate: number, pan: number, delay = 0, path = 0,
  ): boolean {
    if (!foleyBus) return false;
    if (onStone) {
      return playSample(library.stepStone, nextStone(), foleyBus, gain, rate, pan, delay, 'highpass', 115);
    }
    const p = clampUnit(path);
    const boot = playSample(library.stepGrass, nextGrass(), foleyBus, gain * (1 - 0.42 * p), rate,
      pan, delay, 'highpass', 125);
    if (p < 0.04) return boot;
    const grit = playSample(library.stepTrail, nextTrail(), foleyBus, gain * p * 0.87,
      rate * jitter(0.05), pan, delay + 0.007, null, 0);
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
    if (simTime - lastStepTime < MIN_STEP_GAP) return;
    lastStepTime = simTime;
    stepCounter++;

    const pan = side * (inWater ? 0.08 : onStone ? 0.07 : 0.055);
    const rate = (0.965 + sprintT * (inWater ? 0.115 : 0.08)) * jitter(0.036);
    const gain = (inWater ? 0.15 + sprintT * 0.09 : 0.135 + sprintT * 0.1) * jitter(0.095);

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
        150,
      );
    } else {
      played = dryContact(onStone, gain, rate, pan, 0, path);
    }

    if (!played && activeVoices < MAX_ACTIVE_VOICES) {
      activeVoices++;
      if (inWater) {
        playFallbackWaterSplash(
          ctx,
          noiseBuffer,
          foleyBus,
          ctx.currentTime,
          false,
          gain,
          rate,
          pan,
          releaseVoice,
        );
      } else {
        playFallbackStep(
          ctx,
          noiseBuffer,
          foleyBus,
          ctx.currentTime,
          onStone,
          gain,
          rate,
          pan,
          releaseVoice,
        );
      }
    }

    // Subtle cloth gear whisper on alternating sprint strides
    if (sprintT > 0.55 && (stepCounter & 1) === 0 && activeVoices < MAX_ACTIVE_VOICES - 2) {
      lastClothIdx = pickNonRepeatingIndex(library.cloth.length, lastClothIdx);
      playSample(
        library.cloth,
        lastClothIdx,
        foleyBus,
        0.032 * sprintT * jitter(0.1),
        1.08 * jitter(0.06),
        -pan * 0.5,
        0.012,
        'highpass',
        480,
      );
    }
  }

  function triggerJump(onStone: boolean, inWater: boolean, path: number): void {
    if (!ctx || !foleyBus || !noiseBuffer) return;
    if (simTime - lastJumpTime < MIN_JUMP_GAP) return;
    lastJumpTime = simTime;

    // Crisp push-off foot impulse
    if (inWater) {
      lastWaterStepIdx = pickNonRepeatingIndex(library.stepWater.length, lastWaterStepIdx);
      const played = playSample(
        library.stepWater,
        lastWaterStepIdx,
        foleyBus,
        0.175 * jitter(0.07),
        1.14 * jitter(0.05),
        0,
        0,
        'highpass',
        180,
      );
      if (!played && activeVoices < MAX_ACTIVE_VOICES) {
        activeVoices++;
        playFallbackWaterSplash(
          ctx,
          noiseBuffer,
          foleyBus,
          ctx.currentTime,
          false,
          0.18,
          1.14,
          0,
          releaseVoice,
        );
      }
    } else {
      dryContact(onStone, 0.164 * jitter(0.08), 1.085 * jitter(0.035), 0, 0, path);
    }

    // Soft gear lift + airy upward breath
    lastClothIdx = pickNonRepeatingIndex(library.cloth.length, lastClothIdx);
    playSample(
      library.cloth,
      lastClothIdx,
      foleyBus,
      0.085 * jitter(0.08),
      1.16 * jitter(0.06),
      0,
      0.006,
      'highpass',
      460,
    );

    if (activeVoices < MAX_ACTIVE_VOICES) {
      activeVoices++;
      playJumpAir(ctx, noiseBuffer, foleyBus, ctx.currentTime, jitter(0.06), releaseVoice);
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
    lastStepTime = simTime; // The landing already includes the first planted foot.
    pendingLandBootTimer = 0;

    const intensity = clamp((impactSpeed - 1.8) / 8.5, 0.16, 1.0);

    if (inWater) {
      // Water splashdown replaces dry footstep + ground thud
      const splashRate = (1.03 - intensity * 0.14) * jitter(0.05);
      const splashGain = (0.17 + intensity * 0.21) * jitter(0.06);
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
        110,
      );

      if (!playedSplash && activeVoices < MAX_ACTIVE_VOICES) {
        activeVoices++;
        playFallbackWaterSplash(
          ctx,
          noiseBuffer,
          foleyBus,
          ctx.currentTime,
          true,
          splashGain,
          splashRate,
          0,
          releaseVoice,
        );
      }

      // Secondary crisp surface spray shimmer on harder jumps into the creek
      if (intensity > 0.42 && activeVoices < MAX_ACTIVE_VOICES - 1) {
        lastWaterStepIdx = pickNonRepeatingIndex(library.stepWater.length, lastWaterStepIdx);
        playSample(
          library.stepWater,
          lastWaterStepIdx,
          foleyBus,
          (0.09 + intensity * 0.08) * jitter(0.07),
          1.12 * jitter(0.06),
          jitter(0.1) - 1,
          0.025,
          'highpass',
          380,
        );
      }

      lastClothIdx = pickNonRepeatingIndex(library.cloth.length, lastClothIdx);
      playSample(
        library.cloth,
        lastClothIdx,
        foleyBus,
        (0.065 + intensity * 0.07) * jitter(0.08),
        0.95 * jitter(0.06),
        0,
        0.022,
        'highpass',
        360,
      );

      return;
    }

    // One boot absorbs most of the weight. The other plants a few frames later if still grounded.
    const surfRate = (1.01 - intensity * 0.085) * jitter(0.035);
    const playedSurface = dryContact(onStone, 0.17 + intensity * 0.14, surfRate, -0.055, 0, path);
    if (playedSurface && allowSecondBoot && intensity > 0.36) {
      pendingLandBootTimer = 0.05 + intensity * 0.028;
      pendingLandBootGain = 0.078 + intensity * 0.074;
      pendingLandBootRate = surfRate * 1.05;
    }

    if (!playedSurface && activeVoices < MAX_ACTIVE_VOICES) {
      activeVoices++;
      playFallbackStep(
        ctx,
        noiseBuffer,
        foleyBus,
        ctx.currentTime,
        onStone,
        0.22 + intensity * 0.18,
        surfRate,
        0,
        releaseVoice,
      );
    }

    // The cloth follows the boots as the body settles.
    lastClothIdx = pickNonRepeatingIndex(library.cloth.length, lastClothIdx);
    playSample(
      library.cloth,
      lastClothIdx,
      foleyBus,
      (0.075 + intensity * 0.085) * jitter(0.08),
      0.94 * jitter(0.06),
      0,
      0.022,
      'highpass',
      340,
    );
  }

  function triggerRollStart(onStone: boolean, inWater: boolean, path: number): void {
    if (!ctx || !foleyBus || !noiseBuffer) return;
    if (simTime - lastRollTime < MIN_ROLL_GAP) return;
    lastRollTime = simTime;

    // 1. Gentle airy dodge whoosh
    if (activeVoices < MAX_ACTIVE_VOICES) {
      activeVoices++;
      playRollWhoosh(ctx, noiseBuffer, foleyBus, ctx.currentTime, jitter(0.07), releaseVoice);
    }

    // 2. Real CC0 cloth tumble rustle
    lastClothIdx = pickNonRepeatingIndex(library.cloth.length, lastClothIdx);
    playSample(
      library.cloth,
      lastClothIdx,
      foleyBus,
      0.165 * jitter(0.08),
      1.02 * jitter(0.06),
      0,
      0.008,
      'highpass',
      280,
    );

    // 3. Subtle initial push-off brush (or splash if dodging in creek)
    if (inWater) {
      lastWaterStepIdx = pickNonRepeatingIndex(library.stepWater.length, lastWaterStepIdx);
      const played = playSample(
        library.stepWater,
        lastWaterStepIdx,
        foleyBus,
        0.19 * jitter(0.08),
        1.06 * jitter(0.06),
        0,
        0,
        'highpass',
        160,
      );
      if (!played && activeVoices < MAX_ACTIVE_VOICES) {
        activeVoices++;
        playFallbackWaterSplash(
          ctx,
          noiseBuffer,
          foleyBus,
          ctx.currentTime,
          false,
          0.19,
          1.06,
          0,
          releaseVoice,
        );
      }
    } else {
      dryContact(onStone, 0.132 * jitter(0.08), 1.055 * jitter(0.045), 0, 0, path);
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
        0.16 * jitter(0.08),
        0.96 * jitter(0.06),
        0,
        0,
        'lowpass',
        3200,
      );
      if (!played && activeVoices < MAX_ACTIVE_VOICES) {
        activeVoices++;
        playFallbackWaterSplash(
          ctx,
          noiseBuffer,
          foleyBus,
          ctx.currentTime,
          true,
          0.16,
          0.96,
          0,
          releaseVoice,
        );
      }
    } else {
      // A short scuff as the shoulder rolls through, followed by the harness.
      dryContact(onStone, 0.137 * jitter(0.08), 0.88 * jitter(0.06), 0, 0.015, path);
    }

    lastClothIdx = pickNonRepeatingIndex(library.cloth.length, lastClothIdx);
    playSample(
      library.cloth,
      lastClothIdx,
      foleyBus,
      0.08 * jitter(0.08),
      0.94 * jitter(0.06),
      0,
      0.02,
      'highpass',
      320,
    );
  }

  return {
    setActive(active: boolean): void {
      if (disposed) return;
      desiredActive = active;

      if (active) {
        if (!ensureContext()) return;
        applyAudibilityRamp(!isDocumentHidden());
      } else if (ctx) {
        applyAudibilityRamp(false);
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
            dryContact(onStone, pendingLandBootGain, pendingLandBootRate, 0.055, 0, safePath);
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

      // Throttle wind changes separately from the animator's foot contacts.
      const sprintT = clamp((safeSpeed - WIND_START) / (SPRINT_SPEED - WIND_START), 0, 1);
      windModAccum += safeDt;
      if (windModAccum >= 0.1) {
        windModAccum = 0;
        if (audible && windRig && ctx) {
          const effectiveSprint = grounded ? sprintT : sprintT * 0.75;
          if (Math.abs(effectiveSprint - lastWindSprintT) > 0.025) {
            lastWindSprintT = effectiveSprint;
            windRig.setSpeedFactor(effectiveSprint, ctx.currentTime);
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
      if (!isAudible()) return;
      stream?.listen(x, z, yaw);
      machine?.listen(x, z, yaw, attention, effort);
    },

    footstep(side, speed, onStone, inWater, path = 0) {
      if (!isAudible()) return;
      const sprintT = clamp((speed - WALK_SPEED) / (SPRINT_SPEED - WALK_SPEED), 0, 1);
      triggerFootstep(onStone, inWater, sprintT, side, onStone || inWater ? 0 : clampUnit(path));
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

      windModAccum = 0;
      lastWindSprintT = -1;

      clearActiveFoley();
      if (windRig && ctx) {
        windRig.setSpeedFactor(0, ctx.currentTime);
      }
      stream?.reset();
      machine?.reset();
    },

    relay(completed, step) {
      if (!isAudible() || !ctx || !relayBus || !noiseBuffer) return;

      const now = ctx.currentTime;
      if (now - lastRelayCtxTime < MIN_RELAY_GAP) return;
      if (activeVoices >= MAX_ACTIVE_VOICES + 2) return;
      lastRelayCtxTime = now;

      // The catch snaps shut, then the housing settles just before the field lights up.
      // The signal also works on its own if the recordings are still loading.
      playSample(library.relayCatch, 0, relayBus, 0.24, 1.04, -0.1, 0, null, 0);
      try {
        activeVoices++;
        playRelaySignal(ctx, noiseBuffer, relayBus, now + 0.055, completed, step, releaseVoice);
      } catch {
        releaseVoice();
      }
    },

    dispose(): void {
      if (disposed) return;
      disposed = true;
      desiredActive = false;
      pendingLandBootTimer = 0;

      clearSuspendTimer();
      clearActiveFoley();

      stream?.dispose();
      stream = undefined;
      machine?.dispose();
      machine = undefined;
      if (abortController) {
        abortController.abort();
        abortController = null;
      }

      if (visibilityAttached && typeof document !== 'undefined') {
        document.removeEventListener('visibilitychange', handleVisibilityChange);
        visibilityAttached = false;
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
      if (forestFilter) {
        forestFilter.disconnect();
        forestFilter = null;
      }
      if (forestGain) {
        forestGain.disconnect();
        forestGain = null;
      }

      if (foleyBus) {
        foleyBus.disconnect();
        foleyBus = null;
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
