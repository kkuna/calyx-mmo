import type { LoadedSample, SampleLibrary, SampleSpec } from './types';

export const STEP_GRASS_SPECS: readonly SampleSpec[] = [
  { file: 'step_grass_0.ogg', trim: 1.0 },
  { file: 'step_grass_1.ogg', trim: 0.96 },
  { file: 'step_grass_2.ogg', trim: 0.99 },
  { file: 'step_grass_3.ogg', trim: 0.98 },
  { file: 'step_grass_4.ogg', trim: 0.94 },
];

export const STEP_STONE_SPECS: readonly SampleSpec[] = [
  { file: 'step_stone_0.ogg', trim: 0.94 },
  { file: 'step_stone_1.ogg', trim: 1.03 },
  { file: 'step_stone_2.ogg', trim: 1.05 },
  { file: 'step_stone_3.ogg', trim: 0.99 },
  { file: 'step_stone_4.ogg', trim: 0.96 },
];

// rubberduck CC0 water splashes: trims balance measured RMS (-29.6 to -23.6 dB) without re-encoding
export const STEP_WATER_SPECS: readonly SampleSpec[] = [
  { file: 'step_water_0.ogg', trim: 1.36 },
  { file: 'step_water_1.ogg', trim: 0.92 },
  { file: 'step_water_2.ogg', trim: 0.94 },
  { file: 'step_water_3.ogg', trim: 1.15 },
];

export const LAND_WATER_SPECS: readonly SampleSpec[] = [
  { file: 'land_water_0.ogg', trim: 1.08 },
  { file: 'land_water_1.ogg', trim: 0.85 },
  { file: 'land_water_2.ogg', trim: 1.05 },
];

export const IMPACT_SOFT_SPECS: readonly SampleSpec[] = [
  { file: 'impact_soft_0.ogg', trim: 1.0 },
  { file: 'impact_soft_1.ogg', trim: 1.04 },
  { file: 'impact_soft_2.ogg', trim: 0.99 },
];

export const IMPACT_HEAVY_SPECS: readonly SampleSpec[] = [
  { file: 'impact_heavy_0.ogg', trim: 1.0 },
  { file: 'impact_heavy_1.ogg', trim: 1.0 },
  { file: 'impact_heavy_2.ogg', trim: 0.98 },
];

// Kenney RPG cloth1..4 vary in peak loudness (-3.5 dB to -14.6 dB); trims equalize perceived level
// without lossy re-encoding of the original CC0 Ogg Vorbis files.
export const CLOTH_SPECS: readonly SampleSpec[] = [
  { file: 'cloth_0.ogg', trim: 0.95 },
  { file: 'cloth_1.ogg', trim: 1.32 },
  { file: 'cloth_2.ogg', trim: 1.52 },
  { file: 'cloth_3.ogg', trim: 1.95 },
];

export const AMBIENCE_FOREST_FILE = 'ambience_forest.ogg';
export const AMBIENCE_CREEK_FILE = 'ambience_creek.ogg';

function getSfxBaseUrl(): string {
  const raw =
    typeof import.meta !== 'undefined' &&
    typeof import.meta.env?.BASE_URL === 'string'
      ? import.meta.env.BASE_URL
      : '/';
  return raw.endsWith('/') ? `${raw}sfx/` : `${raw}/sfx/`;
}

function createBankSlots(specs: readonly SampleSpec[]): LoadedSample[] {
  const slots: LoadedSample[] = new Array(specs.length);
  for (let i = 0; i < specs.length; i++) {
    slots[i] = { buffer: null, trim: specs[i].trim };
  }
  return slots;
}

export function createEmptySampleLibrary(): SampleLibrary {
  return {
    stepGrass: createBankSlots(STEP_GRASS_SPECS),
    stepStone: createBankSlots(STEP_STONE_SPECS),
    stepWater: createBankSlots(STEP_WATER_SPECS),
    landWater: createBankSlots(LAND_WATER_SPECS),
    impactSoft: createBankSlots(IMPACT_SOFT_SPECS),
    impactHeavy: createBankSlots(IMPACT_HEAVY_SPECS),
    cloth: createBankSlots(CLOTH_SPECS),
  };
}

async function fetchAndDecode(
  ctx: AudioContext,
  url: string,
  signal: AbortSignal,
): Promise<AudioBuffer | null> {
  if (typeof fetch !== 'function' || signal.aborted) return null;
  try {
    const res = await fetch(url, { signal });
    if (!res.ok || signal.aborted) return null;
    const raw = await res.arrayBuffer();
    if (signal.aborted || raw.byteLength === 0) return null;
    return await ctx.decodeAudioData(raw);
  } catch {
    return null;
  }
}

export interface SampleLoaderCallbacks {
  onAmbienceLoaded?: (buffer: AudioBuffer) => void;
  onCreekLoaded?: (buffer: AudioBuffer) => void;
}

export function loadSampleLibrary(
  ctx: AudioContext,
  library: SampleLibrary,
  signal: AbortSignal,
  callbacks?: SampleLoaderCallbacks,
): void {
  const baseUrl = getSfxBaseUrl();

  const loadBank = (
    specs: readonly SampleSpec[],
    slots: readonly LoadedSample[],
  ): void => {
    for (let i = 0; i < specs.length; i++) {
      const slot = slots[i];
      const url = `${baseUrl}${specs[i].file}`;
      void fetchAndDecode(ctx, url, signal).then((decoded) => {
        if (!signal.aborted && decoded) {
          slot.buffer = decoded;
        }
      });
    }
  };

  loadBank(STEP_GRASS_SPECS, library.stepGrass);
  loadBank(STEP_STONE_SPECS, library.stepStone);
  loadBank(STEP_WATER_SPECS, library.stepWater);
  loadBank(LAND_WATER_SPECS, library.landWater);
  loadBank(IMPACT_SOFT_SPECS, library.impactSoft);
  loadBank(IMPACT_HEAVY_SPECS, library.impactHeavy);
  loadBank(CLOTH_SPECS, library.cloth);

  void fetchAndDecode(ctx, baseUrl + AMBIENCE_FOREST_FILE, signal).then(buffer => {
    if (!signal.aborted && buffer) callbacks?.onAmbienceLoaded?.(buffer);
  });
  void fetchAndDecode(ctx, baseUrl + AMBIENCE_CREEK_FILE, signal).then(buffer => {
    if (!signal.aborted && buffer) callbacks?.onCreekLoaded?.(buffer);
  });
}
