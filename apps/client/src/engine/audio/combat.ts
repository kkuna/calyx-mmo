import { TRAINING_SITE as TRAINING_POST } from '@calyx/shared/arena';
import type {
  CombatAction,
  CombatEvent,
  CombatEventKind,
  CombatFrame,
  CombatPoint,
} from '@calyx/shared/combat-types';
import { playAirSlice, playDampedMetalPing } from './synth';
import type { LoadedSample, SampleLibrary } from './types';

export type VoiceCategory =
  | 'foleyPrimary'
  | 'foleySecondary'
  | 'combatPrimary'
  | 'combatSecondary'
  | 'relay'
  | 'world';

/** Distance (metres) beyond which non-local combat events are completely silent. */
export const COMBAT_MAX_DISTANCE = 20;
/** Attenuation applied to other players' actions so local foreground focus stays clear. */
export const COMBAT_REMOTE_SCALE = 0.5;
/** Maximum distance (metres) for the practice automaton windup telegraph cue. */
export const COMBAT_WARNING_MAX_DISTANCE = 14;

export interface CombatSpatialResult {
  distance: number;
  gainScale: number;
  pan: number;
  cutoffHz: number;
  audible: boolean;
}

const EVENT_KIND_INDEX: Record<CombatEventKind, number> = {
  swing: 0,
  arrow: 1,
  hit: 2,
  miss: 3,
  pulse: 4,
  block: 5,
  evade: 6,
  hurt: 7,
  swap: 8,
  guard: 9,
  skill: 10,
  down: 11,
  reset: 12,
};

const KIND_COUNT = 13;

// Tight responsive local cooldowns vs stricter remote cooldowns to prevent crowd drumming.
const LOCAL_COOLDOWN_SEC: readonly number[] = [
  0.09, // swing
  0.09, // arrow
  0.06, // hit
  0.16, // miss
  0.22, // pulse
  0.11, // block
  0.12, // evade
  0.12, // hurt
  0.18, // swap
  0.16, // guard
  0.13, // skill
  0.25, // down
  0.25, // reset
];

const REMOTE_COOLDOWN_SEC: readonly number[] = [
  0.26, // swing
  0.24, // arrow
  0.20, // hit
  0.40, // miss
  0.30, // pulse
  0.26, // block
  0.30, // evade
  0.28, // hurt
  0.38, // swap
  0.35, // guard
  0.26, // skill
  0.30, // down
  0.30, // reset
];

function clamp(v: number, min: number, max: number): number {
  return v < min ? min : v > max ? max : v;
}

/**
 * Pure spatial calculation for a combat event point relative to the listener.
 * Mutates `out` in place for zero-allocation 20 Hz combat processing.
 */
export function computeCombatSpatial(
  point: CombatPoint,
  listenerX: number,
  listenerZ: number,
  listenerYaw: number,
  hasListener: boolean,
  isLocal: boolean,
  isWorld: boolean,
  out: CombatSpatialResult,
): CombatSpatialResult {
  const px = Number.isFinite(point.x) ? point.x : 0;
  const pz = Number.isFinite(point.z) ? point.z : 0;

  if (isLocal) {
    if (!hasListener) {
      out.distance = 0;
      out.gainScale = 1;
      out.pan = 0;
      out.cutoffHz = 7200;
      out.audible = true;
      return out;
    }
    const dx = px - listenerX;
    const dz = pz - listenerZ;
    const dist = Math.hypot(dx, dz);
    const right = dx * Math.cos(listenerYaw) - dz * Math.sin(listenerYaw);
    out.distance = dist;
    out.gainScale = 1;
    out.pan = clamp((0.32 * right) / Math.max(1.5, dist), -0.32, 0.32);
    out.cutoffHz = 7200;
    out.audible = true;
    return out;
  }

  if (!hasListener) {
    out.distance = isWorld ? 4 : 7;
    out.gainScale = isWorld ? 0.62 : 0.34;
    out.pan = 0;
    out.cutoffHz = isWorld ? 4400 : 3200;
    out.audible = true;
    return out;
  }

  const dx = px - listenerX;
  const dz = pz - listenerZ;
  const dist = Math.hypot(dx, dz);
  out.distance = dist;

  if (dist >= COMBAT_MAX_DISTANCE) {
    out.gainScale = 0;
    out.pan = 0;
    out.cutoffHz = 950;
    out.audible = false;
    return out;
  }

  const f = 1 - dist / COMBAT_MAX_DISTANCE;
  const prox = (f * f * (3 - 2 * f)) / (1 + 0.22 * dist);
  const scale = isWorld ? 0.88 : COMBAT_REMOTE_SCALE;
  out.gainScale = prox * scale;
  out.cutoffHz = 950 + 5850 * prox;
  const right = dx * Math.cos(listenerYaw) - dz * Math.sin(listenerYaw);
  out.pan = clamp((0.74 * right) / Math.max(1.2, dist), -0.74, 0.74);
  out.audible = out.gainScale > 0.015;
  return out;
}

function eventPoint(ev: CombatEvent): CombatPoint {
  switch (ev.kind) {
    case 'hit':
    case 'block':
    case 'evade':
    case 'hurt':
    case 'pulse':
    case 'down':
    case 'reset':
      return ev.to;
    default:
      return ev.from;
  }
}

function localPriority(ev: CombatEvent): number {
  switch (ev.kind) {
    case 'hurt': return 100;
    case 'block': return 96;
    case 'evade': return 92;
    case 'hit': return ev.critical ? 90 : 82;
    case 'down': return 80;
    case 'skill': return 76;
    case 'arrow': return 72;
    case 'swing': return 62;
    case 'guard': return 58;
    case 'swap': return 54;
    case 'pulse': return 50;
    case 'reset': return 46;
    case 'miss': return 40;
    default: return 30;
  }
}

function isWorldEvent(ev: CombatEvent): boolean {
  return (
    ev.kind === 'pulse' ||
    ev.kind === 'down' ||
    ev.kind === 'reset' ||
    (ev.source === 'dummy' && ev.target !== '')
  );
}

export interface CombatAudioDeps {
  getContext: () => AudioContext | null;
  getCombatBus: () => GainNode | null;
  getNoiseBuffer: () => AudioBuffer | null;
  library: SampleLibrary;
  playSample: (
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
  ) => boolean;
  canAllocateVoice: (category: VoiceCategory) => boolean;
  acquireVoice: (category: VoiceCategory) => () => void;
  registerCancel: (cancel: () => void) => void;
  nextRand: () => number;
  jitter: (spread: number) => number;
  notifyCombatFocus: (durationSec: number) => void;
}

export interface CombatAudioController {
  process(
    frame: CombatFrame,
    selfId: string,
    listenerX: number,
    listenerZ: number,
    listenerYaw: number,
    hasListener: boolean,
  ): void;
  reset(): void;
}

export function createCombatAudio(deps: CombatAudioDeps): CombatAudioController {
  const seenIds = new Int32Array(64);
  seenIds.fill(-1);
  let seenCursor = 0;

  const localCooldowns = new Float64Array(KIND_COUNT);
  const remoteCooldowns = new Float64Array(KIND_COUNT);
  localCooldowns.fill(-10);
  remoteCooldowns.fill(-10);

  let lastWarningActive = false;
  let lastWarningSoundTime = -10;
  let lastSelfDrawing = false;
  let lastDrawSoundTime = -10;
  let lastStoneIdx = -1;
  let lastTrailIdx = -1;
  let lastClothIdx = -1;
  let lastWaterIdx = -1;
  let lastLandWaterIdx = -1;
  let targetX: number = TRAINING_POST.x;
  let targetZ: number = TRAINING_POST.z;

  const spatialScratch: CombatSpatialResult = {
    distance: 0,
    gainScale: 0,
    pan: 0,
    cutoffHz: 7200,
    audible: false,
  };
  const remoteScratch: CombatSpatialResult = {
    distance: 0,
    gainScale: 0,
    pan: 0,
    cutoffHz: 7200,
    audible: false,
  };
  const worldScratch: CombatSpatialResult = {
    distance: 0,
    gainScale: 0,
    pan: 0,
    cutoffHz: 7200,
    audible: false,
  };

  function hasSeen(id: number): boolean {
    for (let i = 0; i < seenIds.length; i++) {
      if (seenIds[i] === id) return true;
    }
    return false;
  }

  function markSeen(id: number): void {
    seenIds[seenCursor] = id;
    seenCursor = (seenCursor + 1) & 63;
  }

  function pick(len: number, prev: number): number {
    if (len <= 1) return 0;
    const raw = Math.floor(deps.nextRand() * len);
    if (raw === prev) return (raw + 1 + Math.floor(deps.nextRand() * (len - 1))) % len;
    return raw;
  }

  function nextStone(): number {
    lastStoneIdx = pick(deps.library.stepStone.length, lastStoneIdx);
    return lastStoneIdx;
  }
  function nextTrail(): number {
    lastTrailIdx = pick(deps.library.stepTrail.length, lastTrailIdx);
    return lastTrailIdx;
  }
  function nextCloth(): number {
    lastClothIdx = pick(deps.library.cloth.length, lastClothIdx);
    return lastClothIdx;
  }
  function nextWater(): number {
    lastWaterIdx = pick(deps.library.stepWater.length, lastWaterIdx);
    return lastWaterIdx;
  }
  function nextLandWater(): number {
    lastLandWaterIdx = pick(deps.library.landWater.length, lastLandWaterIdx);
    return lastLandWaterIdx;
  }

  function spawnAir(
    ctx: AudioContext,
    bus: GainNode,
    noise: AudioBuffer,
    time: number,
    f0: number,
    f1: number,
    q: number,
    dur: number,
    gain: number,
    pan: number,
    category: VoiceCategory,
  ): void {
    if (!deps.canAllocateVoice(category)) return;
    const release = deps.acquireVoice(category);
    try {
      const cancel = playAirSlice(ctx, noise, bus, time, f0, f1, q, dur, gain, pan, release);
      deps.registerCancel(cancel);
    } catch {
      release();
    }
  }

  function spawnPing(
    ctx: AudioContext,
    bus: GainNode,
    time: number,
    freq: number,
    ratio: number,
    decay: number,
    gain: number,
    pan: number,
    category: VoiceCategory,
  ): void {
    if (!deps.canAllocateVoice(category)) return;
    const release = deps.acquireVoice(category);
    try {
      const cancel = playDampedMetalPing(ctx, bus, time, freq, ratio, decay, gain, pan, release);
      deps.registerCancel(cancel);
    } catch {
      release();
    }
  }

  function lpFreq(desired: number, spatial: CombatSpatialResult): number {
    return desired < spatial.cutoffHz ? desired : spatial.cutoffHz;
  }

  function playActionEvent(
    ev: CombatEvent,
    spatial: CombatSpatialResult,
    isLocal: boolean,
    tuckedSwing: boolean,
  ): void {
    const ctx = deps.getContext();
    const bus = deps.getCombatBus();
    const noise = deps.getNoiseBuffer();
    if (!ctx || !bus || !noise) return;

    const kindIdx = EVENT_KIND_INDEX[ev.kind];
    const now = ctx.currentTime;
    const table = isLocal ? localCooldowns : remoteCooldowns;
    const minGap = isLocal ? LOCAL_COOLDOWN_SEC[kindIdx]! : REMOTE_COOLDOWN_SEC[kindIdx]!;
    if (now - table[kindIdx]! < minGap) return;
    table[kindIdx] = now;

    const s = spatial.gainScale;
    const pan = spatial.pan;
    const cat: VoiceCategory = isLocal ? 'combatPrimary' : 'combatSecondary';
    const secCat: VoiceCategory = 'combatSecondary';
    const j = () => deps.jitter(0.065);
    const gJit = () => deps.jitter(0.075);

    switch (ev.kind) {
      case 'swap': {
        deps.playSample(
          deps.library.cloth, nextCloth(), bus, 0.11 * s * gJit(), 1.14 * j(),
          pan, 0, 'highpass', 420, cat,
        );
        deps.playSample(
          deps.library.relayCatch, 0, bus, 0.105 * s * gJit(), 1.04 * j(),
          pan, 0.018, 'bandpass', Math.min(1850, spatial.cutoffHz), secCat, undefined, 1.3,
        );
        break;
      }

      case 'guard': {
        const latched = deps.playSample(
          deps.library.relayCatch, 0, bus, 0.13 * s * gJit(), 0.86 * j(),
          pan, 0, 'lowpass', lpFreq(2300, spatial), cat,
        );
        deps.playSample(
          deps.library.stepStone, nextStone(), bus, 0.085 * s * gJit(), 0.78 * j(),
          pan, 0.008, 'lowpass', lpFreq(680, spatial), secCat,
        );
        if (!latched) {
          spawnAir(ctx, bus, noise, now, 320, 760, 2.0, 0.12, 0.06 * s, pan, cat);
        }
        break;
      }

      case 'swing': {
        const heavy = ev.action === 'thrust3' || ev.action === 'slam';
        const rate = ev.action === 'thrust2' ? 1.36 : heavy ? 1.12 : 1.26;
        const baseGain = (heavy ? 0.145 : 0.12) * s * gJit();
        const playedCloth = deps.playSample(
          deps.library.cloth, nextCloth(), bus, baseGain, rate * j(),
          pan, 0, 'highpass', 460, cat,
        );
        if (!playedCloth || isLocal) {
          spawnAir(
            ctx, bus, noise, now,
            (heavy ? 360 : 520) * j(),
            (heavy ? 1180 : 1580) * j(),
            1.9, heavy ? 0.15 : 0.11, (playedCloth ? 0.048 : 0.085) * s, pan,
            playedCloth ? secCat : cat,
          );
        }
        break;
      }

      case 'arrow': {
        const playedWhip = deps.playSample(
          deps.library.cloth, nextCloth(), bus, 0.115 * s * gJit(), 1.46 * j(),
          pan, 0, 'highpass', 620, cat,
        );
        const playedSnap = deps.playSample(
          deps.library.relayCatch, 0, bus, 0.092 * s * gJit(), 1.54 * j(),
          pan, 0.005, 'highpass', 880, secCat, 0.12,
        );
        if (!playedWhip && !playedSnap) {
          spawnAir(ctx, bus, noise, now, 950, 2200, 2.2, 0.09, 0.075 * s, pan, cat);
        }
        // Restrained single elemental accent layer for bow skills
        playElementalArrowAccent(ev.action, bus, s, pan, spatial, secCat, j);
        break;
      }

      case 'hit': {
        if (tuckedSwing) {
          deps.playSample(
            deps.library.cloth, nextCloth(), bus, 0.06 * s, 1.32 * j(),
            pan, 0, 'highpass', 540, secCat,
          );
        }
        const isBowHit =
          ev.action === 'loose' || ev.action === 'fire' || ev.action === 'frost' ||
          ev.action === 'tear' || ev.action === 'volley';
        const heavy = ev.critical || ev.action === 'thrust3' || ev.action === 'slam' || ev.action === 'lunge';
        const thudRate = (isBowHit ? 1.06 : heavy ? 0.78 : 0.88) * j();
        const thudGain = (heavy ? 0.175 : 0.145) * s * gJit();

        const playedThud = deps.playSample(
          deps.library.stepStone, nextStone(), bus, thudGain, thudRate,
          pan, 0, 'lowpass', lpFreq(heavy ? 1800 : 1450, spatial), cat,
        );
        if (!playedThud) {
          spawnAir(ctx, bus, noise, now, 520, 180, 1.4, 0.09, 0.10 * s, pan, cat);
        }

        if (ev.critical) {
          // Crisp, restrained weakpoint strike: mechanical latch + short inharmonic metallic ping
          deps.playSample(
            deps.library.relayCatch, 0, bus, 0.13 * s * gJit(), 1.34 * j(),
            pan, 0.004, 'highpass', 680, secCat, 0.16,
          );
          if (isLocal || spatial.distance < 10) {
            spawnPing(ctx, bus, now + 0.005, 1460 * j(), 1.58, 0.17, 0.044 * s, pan, isLocal ? cat : secCat);
          }
        } else {
          // Light surface crunch / elemental accent (single secondary voice)
          playHitAccent(ev.action, bus, s, pan, spatial, secCat, j);
        }
        break;
      }

      case 'miss': {
        deps.playSample(
          deps.library.cloth, nextCloth(), bus, 0.068 * s * gJit(), 0.82 * j(),
          pan, 0, 'lowpass', lpFreq(1150, spatial), secCat,
        );
        break;
      }

      case 'skill': {
        playSkillCue(ev.action, ctx, bus, noise, now, s, pan, spatial, cat, secCat, j, gJit);
        break;
      }

      case 'pulse': {
        const playedBody = deps.playSample(
          deps.library.stepStone, nextStone(), bus, 0.195 * s * gJit(), 0.56 * j(),
          pan, 0, 'lowpass', lpFreq(560, spatial), cat,
        );
        deps.playSample(
          deps.library.landWater, nextLandWater(), bus, 0.105 * s * gJit(), 0.66 * j(),
          pan, 0.015, 'lowpass', lpFreq(680, spatial), secCat, 0.38,
        );
        if (!playedBody) {
          spawnAir(ctx, bus, noise, now, 380, 120, 1.3, 0.24, 0.11 * s, pan, cat);
        }
        break;
      }

      case 'block': {
        const playedLatch = deps.playSample(
          deps.library.relayCatch, 0, bus, 0.145 * s * gJit(), 0.94 * j(),
          pan, 0, 'lowpass', lpFreq(2600, spatial), cat, 0.2,
        );
        deps.playSample(
          deps.library.stepStone, nextStone(), bus, 0.13 * s * gJit(), 1.12 * j(),
          pan, 0.004, 'bandpass', Math.min(1250, spatial.cutoffHz), secCat, undefined, 1.4,
        );
        if (isLocal || !playedLatch) {
          spawnPing(ctx, bus, now + 0.004, 860 * j(), 1.47, 0.13, 0.038 * s, pan, isLocal ? cat : secCat);
        }
        break;
      }

      case 'evade': {
        const playedCloth = deps.playSample(
          deps.library.cloth, nextCloth(), bus, 0.115 * s * gJit(), 1.38 * j(),
          pan, 0, 'highpass', 680, cat,
        );
        spawnAir(
          ctx, bus, noise, now, 620 * j(), 1650 * j(), 2.2, 0.13,
          (playedCloth ? 0.044 : 0.075) * s, pan, playedCloth ? secCat : cat,
        );
        break;
      }

      case 'hurt': {
        const playedThud = deps.playSample(
          deps.library.stepStone, nextStone(), bus, 0.155 * s * gJit(), 0.68 * j(),
          pan, 0, 'lowpass', lpFreq(540, spatial), cat,
        );
        deps.playSample(
          deps.library.cloth, nextCloth(), bus, 0.085 * s * gJit(), 0.86 * j(),
          pan, 0.01, 'lowpass', lpFreq(1300, spatial), secCat,
        );
        if (!playedThud) {
          spawnAir(ctx, bus, noise, now, 300, 110, 1.2, 0.14, 0.08 * s, pan, cat);
        }
        break;
      }

      case 'down': {
        const playedLift = deps.playSample(
          deps.library.lift, 0, bus, 0.135 * s * gJit(), 0.72 * j(),
          pan, 0, 'lowpass', lpFreq(1600, spatial), cat, 0.48,
        );
        deps.playSample(
          deps.library.stepStone, nextStone(), bus, 0.115 * s * gJit(), 0.66 * j(),
          pan, 0.06, 'lowpass', lpFreq(680, spatial), secCat,
        );
        if (!playedLift) {
          spawnAir(ctx, bus, noise, now, 620, 190, 1.8, 0.3, 0.07 * s, pan, cat);
        }
        break;
      }

      case 'reset': {
        deps.playSample(
          deps.library.relayCatch, 0, bus, 0.095 * s * gJit(), 1.12 * j(),
          pan, 0, 'lowpass', lpFreq(2600, spatial), cat, 0.18,
        );
        deps.playSample(
          deps.library.lift, 0, bus, 0.095 * s * gJit(), 1.04 * j(),
          pan, 0.03, 'bandpass', Math.min(1200, spatial.cutoffHz), secCat, 0.28, 1.2,
        );
        break;
      }
    }
  }

  function playElementalArrowAccent(
    action: CombatAction,
    bus: GainNode,
    s: number,
    pan: number,
    spatial: CombatSpatialResult,
    secCat: VoiceCategory,
    j: () => number,
  ): void {
    if (action === 'fire') {
      deps.playSample(
        deps.library.stepTrail, nextTrail(), bus, 0.08 * s, 0.86 * j(),
        pan, 0.012, 'bandpass', Math.min(1150, spatial.cutoffHz), secCat, 0.22, 1.2,
      );
    } else if (action === 'frost') {
      deps.playSample(
        deps.library.stepWater, nextWater(), bus, 0.078 * s, 1.44 * j(),
        pan, 0.01, 'highpass', 1750, secCat, 0.18,
      );
    } else if (action === 'tear') {
      deps.playSample(
        deps.library.lift, 0, bus, 0.082 * s, 1.48 * j(),
        pan, 0.01, 'bandpass', Math.min(1850, spatial.cutoffHz), secCat, 0.16, 1.6,
      );
    } else if (action === 'volley') {
      deps.playSample(
        deps.library.cloth, nextCloth(), bus, 0.068 * s, 1.56 * j(),
        pan, 0.042, 'highpass', 720, secCat, 0.16,
      );
    }
  }

  function playHitAccent(
    action: CombatAction,
    bus: GainNode,
    s: number,
    pan: number,
    spatial: CombatSpatialResult,
    secCat: VoiceCategory,
    j: () => number,
  ): void {
    if (action === 'fire') {
      deps.playSample(
        deps.library.stepTrail, nextTrail(), bus, 0.09 * s, 0.8 * j(),
        pan, 0.012, 'bandpass', Math.min(1100, spatial.cutoffHz), secCat, 0.24, 1.1,
      );
    } else if (action === 'frost') {
      deps.playSample(
        deps.library.stepWater, nextWater(), bus, 0.085 * s, 1.38 * j(),
        pan, 0.008, 'highpass', 1600, secCat, 0.2,
      );
    } else if (action === 'tear') {
      deps.playSample(
        deps.library.relayCatch, 0, bus, 0.105 * s, 1.24 * j(),
        pan, 0.008, 'bandpass', Math.min(1900, spatial.cutoffHz), secCat, 0.18, 1.5,
      );
    } else {
      deps.playSample(
        deps.library.stepTrail, nextTrail(), bus, 0.072 * s, 1.05 * j(),
        pan, 0.008, 'bandpass', Math.min(1450, spatial.cutoffHz), secCat, 0.16, 1.2,
      );
    }
  }

  function playSkillCue(
    action: CombatAction,
    ctx: AudioContext,
    bus: GainNode,
    noise: AudioBuffer,
    now: number,
    s: number,
    pan: number,
    spatial: CombatSpatialResult,
    cat: VoiceCategory,
    secCat: VoiceCategory,
    j: () => number,
    gJit: () => number,
  ): void {
    switch (action) {
      case 'lunge': {
        deps.playSample(
          deps.library.stepTrail, nextTrail(), bus, 0.115 * s * gJit(), 1.18 * j(),
          pan, 0, 'highpass', 320, cat,
        );
        deps.playSample(
          deps.library.cloth, nextCloth(), bus, 0.11 * s * gJit(), 1.28 * j(),
          pan, 0.012, 'highpass', 480, secCat,
        );
        break;
      }
      case 'taunt': {
        const played = deps.playSample(
          deps.library.lift, 0, bus, 0.125 * s * gJit(), 0.72 * j(),
          pan, 0, 'lowpass', lpFreq(1150, spatial), cat, 0.3,
        );
        deps.playSample(
          deps.library.relayCatch, 0, bus, 0.105 * s * gJit(), 0.88 * j(),
          pan, 0.015, 'lowpass', lpFreq(1900, spatial), secCat, 0.18,
        );
        if (!played) {
          spawnAir(ctx, bus, noise, now, 280, 620, 1.8, 0.22, 0.08 * s, pan, cat);
        }
        break;
      }
      case 'slam': {
        const played = deps.playSample(
          deps.library.stepStone, nextStone(), bus, 0.185 * s * gJit(), 0.62 * j(),
          pan, 0, 'lowpass', lpFreq(720, spatial), cat,
        );
        deps.playSample(
          deps.library.stepTrail, nextTrail(), bus, 0.095 * s * gJit(), 0.84 * j(),
          pan, 0.018, 'lowpass', lpFreq(1600, spatial), secCat, 0.25,
        );
        if (!played) {
          spawnAir(ctx, bus, noise, now, 420, 140, 1.3, 0.2, 0.1 * s, pan, cat);
        }
        break;
      }
      case 'dome': {
        deps.playSample(
          deps.library.relayCatch, 0, bus, 0.115 * s * gJit(), 0.76 * j(),
          pan, 0, 'lowpass', lpFreq(1800, spatial), cat, 0.24,
        );
        spawnAir(ctx, bus, noise, now + 0.01, 340, 980, 2.4, 0.34, 0.068 * s, pan, secCat);
        break;
      }
      default: {
        // Bow skills emitted as 'skill' or fallback generic cue
        deps.playSample(
          deps.library.cloth, nextCloth(), bus, 0.11 * s * gJit(), 1.24 * j(),
          pan, 0, 'highpass', 520, cat,
        );
        playElementalArrowAccent(action, bus, s, pan, spatial, secCat, j);
        break;
      }
    }
  }

  function playBowDrawEdge(ctx: AudioContext, bus: GainNode): void {
    const now = ctx.currentTime;
    if (now - lastDrawSoundTime < 0.24) return;
    lastDrawSoundTime = now;
    deps.playSample(
      deps.library.cloth, nextCloth(), bus, 0.068 * deps.jitter(0.06), 0.78 * deps.jitter(0.05),
      0.08, 0, 'bandpass', 760, 'combatSecondary', 0.26, 1.4,
    );
    deps.playSample(
      deps.library.relayCatch, 0, bus, 0.052 * deps.jitter(0.06), 1.22 * deps.jitter(0.05),
      0.08, 0.01, 'highpass', 950, 'combatSecondary', 0.09,
    );
  }

  function playWarningTelegraph(
    ctx: AudioContext,
    bus: GainNode,
    listenerX: number,
    listenerZ: number,
    listenerYaw: number,
    hasListener: boolean,
  ): void {
    const now = ctx.currentTime;
    if (now - lastWarningSoundTime < 0.85) return;

    const dx = targetX - listenerX;
    const dz = targetZ - listenerZ;
    const dist = hasListener ? Math.hypot(dx, dz) : 5;
    if (dist >= COMBAT_WARNING_MAX_DISTANCE) return;

    lastWarningSoundTime = now;
    const f = 1 - dist / COMBAT_WARNING_MAX_DISTANCE;
    const prox = (f * f * (3 - 2 * f)) / (1 + 0.18 * dist);
    const pan = hasListener
      ? clamp((0.68 * (dx * Math.cos(listenerYaw) - dz * Math.sin(listenerYaw))) / Math.max(1.2, dist), -0.68, 0.68)
      : 0;
    const cutoff = 900 + 2800 * prox;

    deps.playSample(
      deps.library.lift, 0, bus, 0.145 * prox, 0.84 * deps.jitter(0.04),
      pan, 0, 'bandpass', cutoff, 'combatPrimary', 0.42, 1.3,
    );
    deps.notifyCombatFocus(1.2);
  }

  return {
    process(frame, selfId, listenerX, listenerZ, listenerYaw, hasListener): void {
      const ctx = deps.getContext();
      const bus = deps.getCombatBus();
      if (!ctx || !bus) return;

      // 1. Track self bow-draw edge (zero allocation linear scan over small fighter list)
      let selfDrawing = false;
      const fighters = frame.fighters;
      for (let i = 0; i < fighters.length; i++) {
        const f = fighters[i];
        if (f && f.id === selfId) {
          selfDrawing = f.weapon === 'bow' && f.action === 'draw';
          break;
        }
      }
      if (selfDrawing && !lastSelfDrawing) {
        playBowDrawEdge(ctx, bus);
      }
      lastSelfDrawing = selfDrawing;

      // 2. Track target hazard warning telegraph edge (plays once per windup cycle)
      const warningActive = frame.target.warningMs > 0;
      if (warningActive && !lastWarningActive) {
        playWarningTelegraph(ctx, bus, listenerX, listenerZ, listenerYaw, hasListener);
      }
      lastWarningActive = warningActive;

      // 3. Arbitrate frame events: dedup + single clear nearby focus per tick (max 2 cues/tick)
      const events = frame.events;
      if (!events || events.length === 0) return;

      let bestLocal: CombatEvent | null = null;
      let bestLocalScore = -1;
      let localSwingSameTick = false;

      let bestWorld: CombatEvent | null = null;
      let bestWorldDist = Infinity;

      let bestRemote: CombatEvent | null = null;
      let bestRemoteDist = Infinity;

      for (let i = 0; i < events.length; i++) {
        const ev = events[i];
        if (!ev || hasSeen(ev.id)) continue;
        markSeen(ev.id);

        if (ev.target === 'dummy' && Number.isFinite(ev.to.x) && Number.isFinite(ev.to.z)) {
          targetX = ev.to.x;
          targetZ = ev.to.z;
        } else if (ev.source === 'dummy' && Number.isFinite(ev.from.x) && Number.isFinite(ev.from.z)) {
          targetX = ev.from.x;
          targetZ = ev.from.z;
        }

        const isLocal = ev.source === selfId || ev.target === selfId;
        if (isLocal) {
          if (ev.kind === 'swing') localSwingSameTick = true;
          const score = localPriority(ev);
          if (score > bestLocalScore) {
            bestLocalScore = score;
            bestLocal = ev;
          }
          continue;
        }

        const pt = eventPoint(ev);
        if (isWorldEvent(ev)) {
          computeCombatSpatial(pt, listenerX, listenerZ, listenerYaw, hasListener, false, true, spatialScratch);
          if (spatialScratch.audible && spatialScratch.distance < bestWorldDist) {
            bestWorldDist = spatialScratch.distance;
            bestWorld = ev;
            worldScratch.distance = spatialScratch.distance;
            worldScratch.gainScale = spatialScratch.gainScale;
            worldScratch.pan = spatialScratch.pan;
            worldScratch.cutoffHz = spatialScratch.cutoffHz;
            worldScratch.audible = true;
          }
          continue;
        }

        computeCombatSpatial(pt, listenerX, listenerZ, listenerYaw, hasListener, false, false, spatialScratch);
        if (spatialScratch.audible && spatialScratch.distance < bestRemoteDist) {
          bestRemoteDist = spatialScratch.distance;
          bestRemote = ev;
          remoteScratch.distance = spatialScratch.distance;
          remoteScratch.gainScale = spatialScratch.gainScale;
          remoteScratch.pan = spatialScratch.pan;
          remoteScratch.cutoffHz = spatialScratch.cutoffHz;
          remoteScratch.audible = true;
        }
      }

      let playedAny = false;

      if (bestLocal) {
        const pt = eventPoint(bestLocal);
        computeCombatSpatial(pt, listenerX, listenerZ, listenerYaw, hasListener, true, false, spatialScratch);
        const tucked = bestLocal.kind === 'hit' && localSwingSameTick;
        playActionEvent(bestLocal, spatialScratch, true, tucked);
        playedAny = true;

        // Allow at most ONE non-conflicting secondary spatial cue alongside local focus
        if (bestWorld && bestWorld.kind !== bestLocal.kind) {
          playActionEvent(bestWorld, worldScratch, false, false);
        } else if (bestRemote && bestRemote.kind !== bestLocal.kind && remoteScratch.distance < 10) {
          playActionEvent(bestRemote, remoteScratch, false, false);
        }
      } else if (bestWorld) {
        playActionEvent(bestWorld, worldScratch, false, false);
        playedAny = true;
        if (bestRemote && bestRemote.kind !== bestWorld.kind && remoteScratch.distance < 10) {
          playActionEvent(bestRemote, remoteScratch, false, false);
        }
      } else if (bestRemote) {
        playActionEvent(bestRemote, remoteScratch, false, false);
        playedAny = true;
      }

      if (playedAny) {
        deps.notifyCombatFocus(bestLocal ? 1.5 : 0.9);
      }
    },

    reset(): void {
      seenIds.fill(-1);
      seenCursor = 0;
      localCooldowns.fill(-10);
      remoteCooldowns.fill(-10);
      lastWarningActive = false;
      lastWarningSoundTime = -10;
      lastSelfDrawing = false;
      lastDrawSoundTime = -10;
      targetX = TRAINING_POST.x;
      targetZ = TRAINING_POST.z;
    },
  };
}
