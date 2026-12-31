export interface WindRig {
  setSpeedFactor(sprintT: number, now: number): void;
  setHasForestBed(hasForestBed: boolean, now: number): void;
  dispose(): void;
}

/**
 * Generates a seamless 4-second stereo pink-weighted noise buffer once at context init.
 * Reused across wind ambience, dodge whooshes, and fallback foley with zero runtime noise generation.
 */
export function createLoopingPinkNoiseBuffer(ctx: AudioContext): AudioBuffer {
  const durationSec = 4;
  const sampleRate = ctx.sampleRate || 44100;
  const length = Math.max(1024, Math.floor(sampleRate * durationSec));
  const buffer = ctx.createBuffer(2, length, sampleRate);
  const crossfadeLen = Math.min(Math.floor(sampleRate * 0.25), Math.floor(length * 0.2));

  // Deterministic xorshift32 per channel for clean, reproducible stereo decorrelation
  for (let ch = 0; ch < 2; ch++) {
    const out = buffer.getChannelData(ch);
    let seed = ch === 0 ? 0x6d2b79f5 : 0x9e3779b9;
    let b0 = 0;
    let b1 = 0;
    let b2 = 0;
    let b3 = 0;
    let b4 = 0;
    let b5 = 0;
    let b6 = 0;

    // Warm up filter state
    for (let i = 0; i < 64; i++) {
      seed ^= seed << 13;
      seed ^= seed >>> 17;
      seed ^= seed << 5;
      const white = ((seed >>> 0) / 0xffffffff) * 2 - 1;
      b0 = 0.99886 * b0 + white * 0.0555179;
      b1 = 0.99332 * b1 + white * 0.0750759;
      b2 = 0.96900 * b2 + white * 0.1538520;
      b3 = 0.86650 * b3 + white * 0.3104856;
      b4 = 0.55000 * b4 + white * 0.5329522;
      b5 = -0.7616 * b5 - white * 0.0168980;
      b6 = white * 0.115926;
    }

    for (let i = 0; i < length; i++) {
      seed ^= seed << 13;
      seed ^= seed >>> 17;
      seed ^= seed << 5;
      const white = ((seed >>> 0) / 0xffffffff) * 2 - 1;
      b0 = 0.99886 * b0 + white * 0.0555179;
      b1 = 0.99332 * b1 + white * 0.0750759;
      b2 = 0.96900 * b2 + white * 0.1538520;
      b3 = 0.86650 * b3 + white * 0.3104856;
      b4 = 0.55000 * b4 + white * 0.5329522;
      b5 = -0.7616 * b5 - white * 0.0168980;
      const pink = (b0 + b1 + b2 + b3 + b4 + b5 + b6 + white * 0.5362) * 0.11;
      b6 = white * 0.115926;
      out[i] = pink;
    }

    // Equal-power crossfade tail into head so looping is completely click-free
    for (let i = 0; i < crossfadeLen; i++) {
      const t = i / crossfadeLen;
      const fadeIn = Math.sin(t * Math.PI * 0.5);
      const fadeOut = Math.cos(t * Math.PI * 0.5);
      const tailIdx = length - crossfadeLen + i;
      out[i] = out[i] * fadeIn + out[tailIdx] * fadeOut;
    }
  }

  return buffer;
}

/**
 * Soft stereo filtered wind bed with slow organic gust modulation and subtle sprint air lift.
 * Ducks gently when a real CC0 forest ambience field recording is active.
 */
export function createWindRig(
  ctx: AudioContext,
  noiseBuffer: AudioBuffer,
  dest: AudioNode,
): WindRig {
  const source = ctx.createBufferSource();
  source.buffer = noiseBuffer;
  source.loop = true;

  // Warm low-mid open-air breeze
  const lowFilter = ctx.createBiquadFilter();
  lowFilter.type = 'bandpass';
  lowFilter.frequency.value = 260;
  lowFilter.Q.value = 0.85;

  const lowGain = ctx.createGain();
  lowGain.gain.value = 0.13;

  // Delicate high-canopy leaf whisper
  const highFilter = ctx.createBiquadFilter();
  highFilter.type = 'bandpass';
  highFilter.frequency.value = 940;
  highFilter.Q.value = 1.15;

  const highGain = ctx.createGain();
  highGain.gain.value = 0.048;

  // Slow organic LFOs for natural breathing wind gusts
  const lfoLow = ctx.createOscillator();
  lfoLow.type = 'sine';
  lfoLow.frequency.value = 0.071;
  const lfoLowDepth = ctx.createGain();
  lfoLowDepth.gain.value = 85;
  lfoLow.connect(lfoLowDepth);
  lfoLowDepth.connect(lowFilter.frequency);

  const lfoHigh = ctx.createOscillator();
  lfoHigh.type = 'sine';
  lfoHigh.frequency.value = 0.047;
  const lfoHighDepth = ctx.createGain();
  lfoHighDepth.gain.value = 240;
  lfoHigh.connect(lfoHighDepth);
  lfoHighDepth.connect(highFilter.frequency);

  const lfoAmp = ctx.createOscillator();
  lfoAmp.type = 'sine';
  lfoAmp.frequency.value = 0.059;
  const lfoAmpDepth = ctx.createGain();
  lfoAmpDepth.gain.value = 0.025;
  lfoAmp.connect(lfoAmpDepth);
  lfoAmpDepth.connect(lowGain.gain);

  source.connect(lowFilter);
  lowFilter.connect(lowGain);
  lowGain.connect(dest);

  source.connect(highFilter);
  highFilter.connect(highGain);
  highGain.connect(dest);

  const now = ctx.currentTime;
  source.start(now);
  lfoLow.start(now);
  lfoHigh.start(now);
  lfoAmp.start(now);

  let hasForestBed = false;
  let lastSprintT = 0;

  function applyTargets(nowTime: number): void {
    const baseLow = hasForestBed ? 0.055 : 0.13;
    const baseHigh = hasForestBed ? 0.018 : 0.048;
    const speedLift = lastSprintT * 0.045;
    lowGain.gain.setTargetAtTime(baseLow + speedLift * 0.7, nowTime, 0.22);
    highGain.gain.setTargetAtTime(baseHigh + speedLift * 0.5, nowTime, 0.18);
    lowFilter.frequency.setTargetAtTime(260 + lastSprintT * 140, nowTime, 0.22);
    highFilter.frequency.setTargetAtTime(940 + lastSprintT * 380, nowTime, 0.18);
  }

  return {
    setSpeedFactor(sprintT: number, nowTime: number): void {
      lastSprintT = sprintT;
      applyTargets(nowTime);
    },
    setHasForestBed(hasBed: boolean, nowTime: number): void {
      hasForestBed = hasBed;
      applyTargets(nowTime);
    },
    dispose(): void {
      try {
        source.stop();
        lfoLow.stop();
        lfoHigh.stop();
        lfoAmp.stop();
      } catch {
        // Ignore already-stopped nodes
      }
      source.disconnect();
      lowFilter.disconnect();
      lowGain.disconnect();
      highFilter.disconnect();
      highGain.disconnect();
      lfoLow.disconnect();
      lfoLowDepth.disconnect();
      lfoHigh.disconnect();
      lfoHighDepth.disconnect();
      lfoAmp.disconnect();
      lfoAmpDepth.disconnect();
    },
  };
}

function connectWithOptionalPan(
  ctx: AudioContext,
  node: AudioNode,
  dest: AudioNode,
  pan: number,
): AudioNode {
  if (pan !== 0 && typeof ctx.createStereoPanner === 'function') {
    const panner = ctx.createStereoPanner();
    panner.pan.value = pan;
    node.connect(panner);
    panner.connect(dest);
    return panner;
  }
  node.connect(dest);
  return node;
}

/**
 * Gentle, airy dodge-roll whoosh shaped via bandpass sweep on shared pink noise.
 */
export function playRollWhoosh(
  ctx: AudioContext,
  noiseBuffer: AudioBuffer,
  dest: AudioNode,
  time: number,
  pitchJitter: number,
  onVoiceEnd: () => void,
): void {
  const src = ctx.createBufferSource();
  src.buffer = noiseBuffer;
  src.loop = true;

  const filter = ctx.createBiquadFilter();
  filter.type = 'bandpass';
  filter.Q.value = 1.55;
  filter.frequency.setValueAtTime(280 * pitchJitter, time);
  filter.frequency.exponentialRampToValueAtTime(1060 * pitchJitter, time + 0.085);
  filter.frequency.exponentialRampToValueAtTime(230 * pitchJitter, time + 0.29);

  const gain = ctx.createGain();
  gain.gain.setValueAtTime(0.0001, time);
  gain.gain.linearRampToValueAtTime(0.18, time + 0.065);
  gain.gain.exponentialRampToValueAtTime(0.0001, time + 0.30);

  src.connect(filter);
  filter.connect(gain);
  gain.connect(dest);

  const offset = (time * 0.73) % Math.max(0.5, noiseBuffer.duration - 0.5);
  src.onended = () => {
    src.disconnect();
    filter.disconnect();
    gain.disconnect();
    onVoiceEnd();
  };
  src.start(time, offset, 0.32);
}

/**
 * Subtle upward air lift for jump takeoff.
 */
export function playJumpAir(
  ctx: AudioContext,
  noiseBuffer: AudioBuffer,
  dest: AudioNode,
  time: number,
  pitchJitter: number,
  onVoiceEnd: () => void,
): void {
  const src = ctx.createBufferSource();
  src.buffer = noiseBuffer;
  src.loop = true;

  const filter = ctx.createBiquadFilter();
  filter.type = 'bandpass';
  filter.Q.value = 1.8;
  filter.frequency.setValueAtTime(360 * pitchJitter, time);
  filter.frequency.exponentialRampToValueAtTime(980 * pitchJitter, time + 0.14);

  const gain = ctx.createGain();
  gain.gain.setValueAtTime(0.0001, time);
  gain.gain.linearRampToValueAtTime(0.06, time + 0.035);
  gain.gain.exponentialRampToValueAtTime(0.0001, time + 0.16);

  src.connect(filter);
  filter.connect(gain);
  gain.connect(dest);

  const offset = (time * 1.17) % Math.max(0.5, noiseBuffer.duration - 0.5);
  src.onended = () => {
    src.disconnect();
    filter.disconnect();
    gain.disconnect();
    onVoiceEnd();
  };
  src.start(time, offset, 0.17);
}

/**
 * Soft low-end physical body weight thump for medium/heavy landings.
 */
export function playLandingThump(
  ctx: AudioContext,
  dest: AudioNode,
  time: number,
  intensity: number,
  onStone: boolean,
  onVoiceEnd: () => void,
): void {
  const osc = ctx.createOscillator();
  osc.type = 'sine';
  const startFreq = onStone ? 112 : 92;
  const endFreq = onStone ? 48 : 38;
  osc.frequency.setValueAtTime(startFreq, time);
  osc.frequency.exponentialRampToValueAtTime(endFreq, time + 0.11);

  const gain = ctx.createGain();
  const peak = (0.045 + intensity * 0.095) * (onStone ? 0.9 : 1.0);
  gain.gain.setValueAtTime(0.0001, time);
  gain.gain.linearRampToValueAtTime(peak, time + 0.008);
  gain.gain.exponentialRampToValueAtTime(0.0001, time + 0.14);

  osc.connect(gain);
  gain.connect(dest);

  osc.onended = () => {
    osc.disconnect();
    gain.disconnect();
    onVoiceEnd();
  };
  osc.start(time);
  osc.stop(time + 0.15);
}

/**
 * Lightweight procedural fallback footstep if an .ogg buffer is still loading or unavailable.
 */
export function playFallbackStep(
  ctx: AudioContext,
  noiseBuffer: AudioBuffer,
  dest: AudioNode,
  time: number,
  onStone: boolean,
  gainAmount: number,
  pitchJitter: number,
  pan: number,
  onVoiceEnd: () => void,
): void {
  const src = ctx.createBufferSource();
  src.buffer = noiseBuffer;
  src.loop = true;

  const filter = ctx.createBiquadFilter();
  filter.type = 'bandpass';
  filter.frequency.value = (onStone ? 1250 : 620) * pitchJitter;
  filter.Q.value = onStone ? 2.4 : 1.1;

  const dur = onStone ? 0.065 : 0.11;
  const gain = ctx.createGain();
  gain.gain.setValueAtTime(0.0001, time);
  gain.gain.linearRampToValueAtTime(gainAmount * 0.55, time + 0.008);
  gain.gain.exponentialRampToValueAtTime(0.0001, time + dur);

  src.connect(filter);
  filter.connect(gain);
  const tailNode = connectWithOptionalPan(ctx, gain, dest, pan);

  const offset = (time * 1.91) % Math.max(0.5, noiseBuffer.duration - 0.5);
  src.onended = () => {
    src.disconnect();
    filter.disconnect();
    gain.disconnect();
    if (tailNode !== gain) tailNode.disconnect();
    onVoiceEnd();
  };
  src.start(time, offset, dur + 0.015);
}

/**
 * Procedural water splash / wading fallback (filtered spray noise + rapidly dropping resonant
 * bubbles) used if CC0 water .ogg buffers are still loading or unavailable.
 */
export function playFallbackWaterSplash(
  ctx: AudioContext,
  noiseBuffer: AudioBuffer,
  dest: AudioNode,
  time: number,
  heavy: boolean,
  gainAmount: number,
  pitchJitter: number,
  pan: number,
  onVoiceEnd: () => void,
): void {
  const dur = heavy ? 0.34 : 0.19;

  // Filtered spray noise sweeping down as droplets settle
  const src = ctx.createBufferSource();
  src.buffer = noiseBuffer;
  src.loop = true;

  const sprayFilter = ctx.createBiquadFilter();
  sprayFilter.type = 'bandpass';
  sprayFilter.Q.value = heavy ? 0.9 : 1.2;
  sprayFilter.frequency.setValueAtTime((heavy ? 1850 : 2100) * pitchJitter, time);
  sprayFilter.frequency.exponentialRampToValueAtTime(
    (heavy ? 520 : 760) * pitchJitter,
    time + dur,
  );

  const sprayGain = ctx.createGain();
  sprayGain.gain.setValueAtTime(0.0001, time);
  sprayGain.gain.linearRampToValueAtTime(gainAmount * (heavy ? 0.72 : 0.55), time + 0.012);
  sprayGain.gain.exponentialRampToValueAtTime(0.0001, time + dur);

  src.connect(sprayFilter);
  sprayFilter.connect(sprayGain);
  const tailNode = connectWithOptionalPan(ctx, sprayGain, dest, pan);

  // Two rapidly dropping resonant bubble pops (non-musical water-cavity resonance)
  const bubbleCount = heavy ? 2 : 1;
  for (let i = 0; i < bubbleCount; i++) {
    const startT = time + 0.015 + i * 0.045;
    const osc = ctx.createOscillator();
    osc.type = 'sine';
    const fStart = (heavy ? 520 - i * 110 : 620) * pitchJitter;
    const fEnd = (heavy ? 170 - i * 35 : 220) * pitchJitter;
    osc.frequency.setValueAtTime(fStart, startT);
    osc.frequency.exponentialRampToValueAtTime(fEnd, startT + 0.065);

    const bGain = ctx.createGain();
    bGain.gain.setValueAtTime(0.0001, startT);
    bGain.gain.linearRampToValueAtTime(gainAmount * 0.22, startT + 0.008);
    bGain.gain.exponentialRampToValueAtTime(0.0001, startT + 0.07);

    osc.connect(bGain);
    bGain.connect(dest);
    osc.onended = () => {
      osc.disconnect();
      bGain.disconnect();
    };
    osc.start(startT);
    osc.stop(startT + 0.078);
  }

  const offset = (Math.abs(time) * 2.13) % Math.max(0.5, noiseBuffer.duration - 0.5);
  src.onended = () => {
    src.disconnect();
    sprayFilter.disconnect();
    sprayGain.disconnect();
    if (tailNode !== sprayGain) tailNode.disconnect();
    onVoiceEnd();
  };
  src.start(time, offset, dur + 0.02);
}

const RELAY_BASE_FREQS = [584, 647] as const;

function spawnResonantPartial(
  ctx: AudioContext,
  dest: AudioNode,
  freq: number,
  startTime: number,
  attackSec: number,
  decaySec: number,
  peakGain: number,
  pan: number,
  onEnd?: () => void,
): void {
  const osc = ctx.createOscillator();
  osc.type = 'sine';
  osc.frequency.setValueAtTime(freq, startTime);

  const env = ctx.createGain();
  env.gain.setValueAtTime(0.0001, startTime);
  env.gain.linearRampToValueAtTime(peakGain, startTime + attackSec);
  env.gain.exponentialRampToValueAtTime(0.0001, startTime + attackSec + decaySec);

  osc.connect(env);
  const tailNode = connectWithOptionalPan(ctx, env, dest, pan);

  osc.onended = () => {
    osc.disconnect();
    env.disconnect();
    if (tailNode !== env) tailNode.disconnect();
    onEnd?.();
  };
  osc.start(startTime);
  osc.stop(startTime + attackSec + decaySec + 0.02);
}

/**
 * Delicate non-musical resonant electronic relay telemetry ping,
 * with a richer multi-layered convergence signal on relay completion.
 */
export function playRelaySignal(
  ctx: AudioContext,
  noiseBuffer: AudioBuffer,
  dest: AudioNode,
  time: number,
  completed: boolean,
  stepIndex: number,
  onVoiceEnd: () => void,
): void {
  // Subtle micro telemetry click transient (glassy sensor lock)
  const clickSrc = ctx.createBufferSource();
  clickSrc.buffer = noiseBuffer;
  const clickFilter = ctx.createBiquadFilter();
  clickFilter.type = 'bandpass';
  clickFilter.frequency.value = completed ? 3100 : 3500;
  clickFilter.Q.value = 5.5;
  const clickGain = ctx.createGain();
  clickGain.gain.setValueAtTime(0.0001, time);
  clickGain.gain.linearRampToValueAtTime(0.05, time + 0.003);
  clickGain.gain.exponentialRampToValueAtTime(0.0001, time + 0.022);
  clickSrc.connect(clickFilter);
  clickFilter.connect(clickGain);
  clickGain.connect(dest);
  clickSrc.onended = () => {
    clickSrc.disconnect();
    clickFilter.disconnect();
    clickGain.disconnect();
  };
  clickSrc.start(time, 0.1, 0.026);

  if (!completed) {
    const f0 = RELAY_BASE_FREQS[stepIndex % RELAY_BASE_FREQS.length];
    // The casing rings briefly underneath the slower, brighter glass resonance.
    spawnResonantPartial(ctx, dest, f0 * 0.456, time, 0.008, 0.38, 0.076, 0);
    spawnResonantPartial(ctx, dest, f0, time, 0.021, 1.26, 0.073, 0, onVoiceEnd);
    spawnResonantPartial(ctx, dest, f0 * 2.013, time + 0.004, 0.012, 0.98, 0.026, 0.26);
    spawnResonantPartial(ctx, dest, f0 * 3.51, time + 0.002, 0.004, 0.36, 0.015, -0.22);
    spawnResonantPartial(ctx, dest, f0 * 1.51, time + 0.087, 0.038, 1.08, 0.03, -0.21);
    return;
  }

  // Richer completion signal: Old-World Relay network convergence (non-musical resonant bloom)
  const fBase = 185;
  const fPing = 740;

  // 1. Warm resonant foundation hum through gently sweeping lowpass
  const humFilter = ctx.createBiquadFilter();
  humFilter.type = 'lowpass';
  humFilter.frequency.setValueAtTime(300, time);
  humFilter.frequency.exponentialRampToValueAtTime(1450, time + 0.35);
  humFilter.frequency.exponentialRampToValueAtTime(420, time + 2.15);
  humFilter.Q.value = 1.4;
  humFilter.connect(dest);

  const humOscA = ctx.createOscillator();
  humOscA.type = 'triangle';
  humOscA.frequency.setValueAtTime(fBase, time);

  const humOscB = ctx.createOscillator();
  humOscB.type = 'sine';
  humOscB.frequency.setValueAtTime(fBase * 2.003, time);

  const humEnv = ctx.createGain();
  humEnv.gain.setValueAtTime(0.0001, time);
  humEnv.gain.linearRampToValueAtTime(0.095, time + 0.11);
  humEnv.gain.exponentialRampToValueAtTime(0.0001, time + 2.25);

  humOscA.connect(humEnv);
  humOscB.connect(humEnv);
  humEnv.connect(humFilter);

  humOscA.onended = () => {
    humOscA.disconnect();
    humOscB.disconnect();
    humEnv.disconnect();
    humFilter.disconnect();
    onVoiceEnd();
  };
  humOscA.start(time);
  humOscB.start(time);
  humOscA.stop(time + 2.28);
  humOscB.stop(time + 2.28);

  // 2. Layered crystalline telemetry pings with wide stereo shimmer
  spawnResonantPartial(ctx, dest, fPing, time, 0.02, 1.35, 0.084, 0);
  spawnResonantPartial(ctx, dest, fPing * 1.502, time + 0.075, 0.022, 1.55, 0.052, -0.28);
  spawnResonantPartial(ctx, dest, fPing * 2.005, time + 0.155, 0.032, 1.80, 0.041, 0.28);
  spawnResonantPartial(ctx, dest, fPing * 3.008, time + 0.165, 0.012, 1.15, 0.024, -0.18);

  // 3. Soft airy field-lock breath halo
  const haloSrc = ctx.createBufferSource();
  haloSrc.buffer = noiseBuffer;
  haloSrc.loop = true;
  const haloFilter = ctx.createBiquadFilter();
  haloFilter.type = 'bandpass';
  haloFilter.Q.value = 3.0;
  haloFilter.frequency.setValueAtTime(520, time + 0.02);
  haloFilter.frequency.exponentialRampToValueAtTime(2100, time + 0.34);
  haloFilter.frequency.exponentialRampToValueAtTime(760, time + 1.05);
  const haloGain = ctx.createGain();
  haloGain.gain.setValueAtTime(0.0001, time + 0.02);
  haloGain.gain.linearRampToValueAtTime(0.042, time + 0.22);
  haloGain.gain.exponentialRampToValueAtTime(0.0001, time + 1.10);

  haloSrc.connect(haloFilter);
  haloFilter.connect(haloGain);
  haloGain.connect(dest);
  haloSrc.onended = () => {
    haloSrc.disconnect();
    haloFilter.disconnect();
    haloGain.disconnect();
  };
  haloSrc.start(time + 0.02, 0.4, 1.12);
}
