export interface WindRig {
  setSpeedFactor(sprintT: number, now: number): void;
  setHasForestBed(hasForestBed: boolean, now: number): void;
  dispose(): void;
}

/**
 * Generates a seamless 4-second stereo pink-weighted noise buffer once at context init.
 * Reused across wind ambience, dodge whooshes, combat air layers, and fallback foley with zero runtime noise generation.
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
 * Drops nearly silent at rest once the real CC0 forest ambience field recording is active,
 * preventing broadband noise stacking.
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
  lowFilter.frequency.value = 250;
  lowFilter.Q.value = 0.9;

  const lowGain = ctx.createGain();
  lowGain.gain.value = 0.068;

  // Delicate high-canopy leaf whisper
  const highFilter = ctx.createBiquadFilter();
  highFilter.type = 'bandpass';
  highFilter.frequency.value = 920;
  highFilter.Q.value = 1.2;

  const highGain = ctx.createGain();
  highGain.gain.value = 0.022;

  // Slow organic LFOs for natural breathing wind gusts (kept below baseLow so gain never inverts)
  const lfoLow = ctx.createOscillator();
  lfoLow.type = 'sine';
  lfoLow.frequency.value = 0.071;
  const lfoLowDepth = ctx.createGain();
  lfoLowDepth.gain.value = 65;
  lfoLow.connect(lfoLowDepth);
  lfoLowDepth.connect(lowFilter.frequency);

  const lfoHigh = ctx.createOscillator();
  lfoHigh.type = 'sine';
  lfoHigh.frequency.value = 0.047;
  const lfoHighDepth = ctx.createGain();
  lfoHighDepth.gain.value = 190;
  lfoHigh.connect(lfoHighDepth);
  lfoHighDepth.connect(highFilter.frequency);

  const lfoAmp = ctx.createOscillator();
  lfoAmp.type = 'sine';
  lfoAmp.frequency.value = 0.059;
  const lfoAmpDepth = ctx.createGain();
  lfoAmpDepth.gain.value = 0.005;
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
    const baseLow = hasForestBed ? 0.012 : 0.068;
    const baseHigh = hasForestBed ? 0.004 : 0.022;
    const speedLift = lastSprintT * (hasForestBed ? 0.022 : 0.028);
    lowGain.gain.setTargetAtTime(baseLow + speedLift * 0.7, nowTime, 0.24);
    highGain.gain.setTargetAtTime(baseHigh + speedLift * 0.45, nowTime, 0.2);
    lowFilter.frequency.setTargetAtTime(250 + lastSprintT * 125, nowTime, 0.24);
    highFilter.frequency.setTargetAtTime(920 + lastSprintT * 320, nowTime, 0.2);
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
): () => void {
  const src = ctx.createBufferSource();
  src.buffer = noiseBuffer;
  src.loop = true;

  const filter = ctx.createBiquadFilter();
  filter.type = 'bandpass';
  filter.Q.value = 1.6;
  filter.frequency.setValueAtTime(280 * pitchJitter, time);
  filter.frequency.exponentialRampToValueAtTime(980 * pitchJitter, time + 0.08);
  filter.frequency.exponentialRampToValueAtTime(220 * pitchJitter, time + 0.26);

  const gain = ctx.createGain();
  gain.gain.setValueAtTime(0.0001, time);
  gain.gain.linearRampToValueAtTime(0.095, time + 0.055);
  gain.gain.exponentialRampToValueAtTime(0.0001, time + 0.27);

  src.connect(filter);
  filter.connect(gain);
  gain.connect(dest);

  let finished = false;
  const cleanup = () => {
    if (finished) return;
    finished = true;
    src.onended = null;
    src.disconnect();
    filter.disconnect();
    gain.disconnect();
    onVoiceEnd();
  };
  const cancel = () => {
    if (finished) return;
    try { src.stop(); } catch { /* already stopped */ }
    cleanup();
  };

  const offset = (Math.abs(time) * 0.73) % Math.max(0.5, noiseBuffer.duration - 0.5);
  src.onended = cleanup;
  src.start(time, offset, 0.29);
  return cancel;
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
): () => void {
  const src = ctx.createBufferSource();
  src.buffer = noiseBuffer;
  src.loop = true;

  const filter = ctx.createBiquadFilter();
  filter.type = 'bandpass';
  filter.Q.value = 1.8;
  filter.frequency.setValueAtTime(360 * pitchJitter, time);
  filter.frequency.exponentialRampToValueAtTime(940 * pitchJitter, time + 0.13);

  const gain = ctx.createGain();
  gain.gain.setValueAtTime(0.0001, time);
  gain.gain.linearRampToValueAtTime(0.032, time + 0.03);
  gain.gain.exponentialRampToValueAtTime(0.0001, time + 0.15);

  src.connect(filter);
  filter.connect(gain);
  gain.connect(dest);

  let finished = false;
  const cleanup = () => {
    if (finished) return;
    finished = true;
    src.onended = null;
    src.disconnect();
    filter.disconnect();
    gain.disconnect();
    onVoiceEnd();
  };
  const cancel = () => {
    if (finished) return;
    try { src.stop(); } catch { /* already stopped */ }
    cleanup();
  };

  const offset = (Math.abs(time) * 1.17) % Math.max(0.5, noiseBuffer.duration - 0.5);
  src.onended = cleanup;
  src.start(time, offset, 0.16);
  return cancel;
}

/**
 * Short non-musical bandpass air sweep for melee swings, bow release, evade slip, or shield field bloom.
 */
export function playAirSlice(
  ctx: AudioContext,
  noiseBuffer: AudioBuffer,
  dest: AudioNode,
  time: number,
  startFreq: number,
  endFreq: number,
  q: number,
  durationSec: number,
  peakGain: number,
  pan: number,
  onVoiceEnd: () => void,
): () => void {
  const src = ctx.createBufferSource();
  src.buffer = noiseBuffer;
  src.loop = true;

  const filter = ctx.createBiquadFilter();
  filter.type = 'bandpass';
  filter.Q.value = q;
  filter.frequency.setValueAtTime(Math.max(80, startFreq), time);
  filter.frequency.exponentialRampToValueAtTime(Math.max(80, endFreq), time + durationSec);

  const attack = Math.min(0.025, durationSec * 0.25);
  const gain = ctx.createGain();
  gain.gain.setValueAtTime(0.0001, time);
  gain.gain.linearRampToValueAtTime(Math.max(0.0002, peakGain), time + attack);
  gain.gain.exponentialRampToValueAtTime(0.0001, time + durationSec);

  src.connect(filter);
  filter.connect(gain);
  const tailNode = connectWithOptionalPan(ctx, gain, dest, pan);

  let finished = false;
  const cleanup = () => {
    if (finished) return;
    finished = true;
    src.onended = null;
    src.disconnect();
    filter.disconnect();
    gain.disconnect();
    if (tailNode !== gain) tailNode.disconnect();
    onVoiceEnd();
  };
  const cancel = () => {
    if (finished) return;
    try { src.stop(); } catch { /* already stopped */ }
    cleanup();
  };

  const offset = (Math.abs(time) * 1.63 + startFreq * 0.001) % Math.max(0.5, noiseBuffer.duration - 0.5);
  src.onended = cleanup;
  src.start(time, offset, durationSec + 0.02);
  return cancel;
}

/**
 * Restrained damped metallic ping (two inharmonic sine partials, non-musical) for weakpoint hits
 * or kinetic shield deflections.
 */
export function playDampedMetalPing(
  ctx: AudioContext,
  dest: AudioNode,
  time: number,
  baseFreq: number,
  ratio: number,
  decaySec: number,
  peakGain: number,
  pan: number,
  onVoiceEnd: () => void,
): () => void {
  const oscA = ctx.createOscillator();
  oscA.type = 'sine';
  oscA.frequency.setValueAtTime(baseFreq, time);

  const oscB = ctx.createOscillator();
  oscB.type = 'sine';
  oscB.frequency.setValueAtTime(baseFreq * ratio, time);

  const envA = ctx.createGain();
  envA.gain.setValueAtTime(0.0001, time);
  envA.gain.linearRampToValueAtTime(peakGain, time + 0.004);
  envA.gain.exponentialRampToValueAtTime(0.0001, time + decaySec);

  const envB = ctx.createGain();
  envB.gain.setValueAtTime(0.0001, time);
  envB.gain.linearRampToValueAtTime(peakGain * 0.45, time + 0.003);
  envB.gain.exponentialRampToValueAtTime(0.0001, time + decaySec * 0.65);

  const sum = ctx.createGain();
  sum.gain.value = 1;

  oscA.connect(envA);
  envA.connect(sum);
  oscB.connect(envB);
  envB.connect(sum);
  const tailNode = connectWithOptionalPan(ctx, sum, dest, pan);

  let finished = false;
  const cleanup = () => {
    if (finished) return;
    finished = true;
    oscA.onended = null;
    oscA.disconnect();
    oscB.disconnect();
    envA.disconnect();
    envB.disconnect();
    sum.disconnect();
    if (tailNode !== sum) tailNode.disconnect();
    onVoiceEnd();
  };
  const cancel = () => {
    if (finished) return;
    try { oscA.stop(); } catch { /* already stopped */ }
    try { oscB.stop(); } catch { /* already stopped */ }
    cleanup();
  };

  oscA.onended = cleanup;
  oscA.start(time);
  oscB.start(time);
  oscA.stop(time + decaySec + 0.015);
  oscB.stop(time + decaySec * 0.65 + 0.015);
  return cancel;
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
): () => void {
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
  gain.gain.linearRampToValueAtTime(gainAmount * 0.5, time + 0.008);
  gain.gain.exponentialRampToValueAtTime(0.0001, time + dur);

  src.connect(filter);
  filter.connect(gain);
  const tailNode = connectWithOptionalPan(ctx, gain, dest, pan);

  let finished = false;
  const cleanup = () => {
    if (finished) return;
    finished = true;
    src.onended = null;
    src.disconnect();
    filter.disconnect();
    gain.disconnect();
    if (tailNode !== gain) tailNode.disconnect();
    onVoiceEnd();
  };
  const cancel = () => {
    if (finished) return;
    try { src.stop(); } catch { /* already stopped */ }
    cleanup();
  };

  const offset = (Math.abs(time) * 1.91) % Math.max(0.5, noiseBuffer.duration - 0.5);
  src.onended = cleanup;
  src.start(time, offset, dur + 0.015);
  return cancel;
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
): () => void {
  const dur = heavy ? 0.30 : 0.18;

  // Filtered spray noise sweeping down as droplets settle
  const src = ctx.createBufferSource();
  src.buffer = noiseBuffer;
  src.loop = true;

  const sprayFilter = ctx.createBiquadFilter();
  sprayFilter.type = 'bandpass';
  sprayFilter.Q.value = heavy ? 0.95 : 1.25;
  sprayFilter.frequency.setValueAtTime((heavy ? 1750 : 1950) * pitchJitter, time);
  sprayFilter.frequency.exponentialRampToValueAtTime(
    (heavy ? 500 : 740) * pitchJitter,
    time + dur,
  );

  const sprayGain = ctx.createGain();
  sprayGain.gain.setValueAtTime(0.0001, time);
  sprayGain.gain.linearRampToValueAtTime(gainAmount * (heavy ? 0.65 : 0.5), time + 0.012);
  sprayGain.gain.exponentialRampToValueAtTime(0.0001, time + dur);

  src.connect(sprayFilter);
  sprayFilter.connect(sprayGain);
  const tailNode = connectWithOptionalPan(ctx, sprayGain, dest, pan);

  const bubbles: { osc: OscillatorNode; gain: GainNode }[] = [];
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
    bGain.gain.linearRampToValueAtTime(gainAmount * 0.18, startT + 0.008);
    bGain.gain.exponentialRampToValueAtTime(0.0001, startT + 0.07);

    osc.connect(bGain);
    bGain.connect(dest);
    osc.onended = () => {
      osc.disconnect();
      bGain.disconnect();
    };
    osc.start(startT);
    osc.stop(startT + 0.078);
    bubbles.push({ osc, gain: bGain });
  }

  let finished = false;
  const cleanup = () => {
    if (finished) return;
    finished = true;
    src.onended = null;
    src.disconnect();
    sprayFilter.disconnect();
    sprayGain.disconnect();
    if (tailNode !== sprayGain) tailNode.disconnect();
    onVoiceEnd();
  };
  const cancel = () => {
    if (finished) return;
    try { src.stop(); } catch { /* already stopped */ }
    for (const b of bubbles) {
      try { b.osc.stop(); } catch { /* already stopped */ }
      b.osc.disconnect();
      b.gain.disconnect();
    }
    cleanup();
  };

  const offset = (Math.abs(time) * 2.13) % Math.max(0.5, noiseBuffer.duration - 0.5);
  src.onended = cleanup;
  src.start(time, offset, dur + 0.02);
  return cancel;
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
  cancels: (() => void)[],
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

  let done = false;
  const finish = () => {
    if (done) return;
    done = true;
    osc.onended = null;
    osc.disconnect();
    env.disconnect();
    if (tailNode !== env) tailNode.disconnect();
    onEnd?.();
  };
  cancels.push(() => {
    if (done) return;
    try { osc.stop(); } catch { /* already stopped */ }
    finish();
  });

  osc.onended = finish;
  osc.start(startTime);
  osc.stop(startTime + attackSec + decaySec + 0.02);
}

/**
 * Delicate non-musical resonant electronic relay telemetry ping,
 * with a restrained multi-layered convergence signal on relay completion.
 */
export function playRelaySignal(
  ctx: AudioContext,
  noiseBuffer: AudioBuffer,
  dest: AudioNode,
  time: number,
  completed: boolean,
  stepIndex: number,
  onVoiceEnd: () => void,
): () => void {
  const cancels: (() => void)[] = [];

  // Subtle micro telemetry click transient (glassy sensor lock)
  const clickSrc = ctx.createBufferSource();
  clickSrc.buffer = noiseBuffer;
  const clickFilter = ctx.createBiquadFilter();
  clickFilter.type = 'bandpass';
  clickFilter.frequency.value = completed ? 2900 : 3300;
  clickFilter.Q.value = 5.0;
  const clickGain = ctx.createGain();
  clickGain.gain.setValueAtTime(0.0001, time);
  clickGain.gain.linearRampToValueAtTime(0.028, time + 0.003);
  clickGain.gain.exponentialRampToValueAtTime(0.0001, time + 0.022);
  clickSrc.connect(clickFilter);
  clickFilter.connect(clickGain);
  clickGain.connect(dest);
  let clickDone = false;
  const finishClick = () => {
    if (clickDone) return;
    clickDone = true;
    clickSrc.onended = null;
    clickSrc.disconnect();
    clickFilter.disconnect();
    clickGain.disconnect();
  };
  cancels.push(() => {
    if (clickDone) return;
    try { clickSrc.stop(); } catch { /* already stopped */ }
    finishClick();
  });
  clickSrc.onended = finishClick;
  clickSrc.start(time, 0.1, 0.026);

  if (!completed) {
    const f0 = RELAY_BASE_FREQS[stepIndex % RELAY_BASE_FREQS.length];
    // The casing rings briefly underneath the slower, softer glass resonance.
    spawnResonantPartial(ctx, dest, f0 * 0.456, time, 0.008, 0.32, 0.048, 0, cancels);
    spawnResonantPartial(ctx, dest, f0, time, 0.021, 1.05, 0.046, 0, cancels, onVoiceEnd);
    spawnResonantPartial(ctx, dest, f0 * 2.013, time + 0.004, 0.012, 0.82, 0.016, 0.24, cancels);
    spawnResonantPartial(ctx, dest, f0 * 1.51, time + 0.087, 0.036, 0.92, 0.018, -0.2, cancels);
    return () => { for (const c of cancels) c(); };
  }

  // Calm completion signal: Old-World Relay network convergence (non-musical resonant bloom)
  const fBase = 185;
  const fPing = 740;

  const humFilter = ctx.createBiquadFilter();
  humFilter.type = 'lowpass';
  humFilter.frequency.setValueAtTime(280, time);
  humFilter.frequency.exponentialRampToValueAtTime(1250, time + 0.34);
  humFilter.frequency.exponentialRampToValueAtTime(380, time + 1.85);
  humFilter.Q.value = 1.25;
  humFilter.connect(dest);

  const humOscA = ctx.createOscillator();
  humOscA.type = 'triangle';
  humOscA.frequency.setValueAtTime(fBase, time);

  const humOscB = ctx.createOscillator();
  humOscB.type = 'sine';
  humOscB.frequency.setValueAtTime(fBase * 2.003, time);

  const humEnv = ctx.createGain();
  humEnv.gain.setValueAtTime(0.0001, time);
  humEnv.gain.linearRampToValueAtTime(0.056, time + 0.11);
  humEnv.gain.exponentialRampToValueAtTime(0.0001, time + 1.9);

  humOscA.connect(humEnv);
  humOscB.connect(humEnv);
  humEnv.connect(humFilter);

  let humDone = false;
  const finishHum = () => {
    if (humDone) return;
    humDone = true;
    humOscA.onended = null;
    humOscA.disconnect();
    humOscB.disconnect();
    humEnv.disconnect();
    humFilter.disconnect();
    onVoiceEnd();
  };
  cancels.push(() => {
    if (humDone) return;
    try { humOscA.stop(); } catch { /* already stopped */ }
    try { humOscB.stop(); } catch { /* already stopped */ }
    finishHum();
  });
  humOscA.onended = finishHum;
  humOscA.start(time);
  humOscB.start(time);
  humOscA.stop(time + 1.94);
  humOscB.stop(time + 1.94);

  // Layered crystalline telemetry pings (restrained peak, fewer overlapping voices)
  spawnResonantPartial(ctx, dest, fPing, time, 0.02, 1.15, 0.052, 0, cancels);
  spawnResonantPartial(ctx, dest, fPing * 1.502, time + 0.075, 0.022, 1.30, 0.032, -0.26, cancels);
  spawnResonantPartial(ctx, dest, fPing * 2.005, time + 0.155, 0.032, 1.45, 0.024, 0.26, cancels);

  // Soft airy field-lock breath halo
  const haloSrc = ctx.createBufferSource();
  haloSrc.buffer = noiseBuffer;
  haloSrc.loop = true;
  const haloFilter = ctx.createBiquadFilter();
  haloFilter.type = 'bandpass';
  haloFilter.Q.value = 3.0;
  haloFilter.frequency.setValueAtTime(500, time + 0.02);
  haloFilter.frequency.exponentialRampToValueAtTime(1850, time + 0.34);
  haloFilter.frequency.exponentialRampToValueAtTime(720, time + 0.95);
  const haloGain = ctx.createGain();
  haloGain.gain.setValueAtTime(0.0001, time + 0.02);
  haloGain.gain.linearRampToValueAtTime(0.024, time + 0.22);
  haloGain.gain.exponentialRampToValueAtTime(0.0001, time + 1.0);

  haloSrc.connect(haloFilter);
  haloFilter.connect(haloGain);
  haloGain.connect(dest);
  let haloDone = false;
  const finishHalo = () => {
    if (haloDone) return;
    haloDone = true;
    haloSrc.onended = null;
    haloSrc.disconnect();
    haloFilter.disconnect();
    haloGain.disconnect();
  };
  cancels.push(() => {
    if (haloDone) return;
    try { haloSrc.stop(); } catch { /* already stopped */ }
    finishHalo();
  });
  haloSrc.onended = finishHalo;
  haloSrc.start(time + 0.02, 0.4, 1.02);

  return () => { for (const c of cancels) c(); };
}
