export type ViewQuality = 'low' | 'medium' | 'high';

export interface ViewPreset {
  /** Upper bound on device pixel ratio. */
  readonly maxDpr: number;
  /** Upper bound on shaded pixels; larger windows are upscaled in the composite. */
  readonly pixelBudget: number;
  readonly msaa: number;
  /** Bloom mip count; 0 turns the bloom chain off. */
  readonly bloomLevels: number;
  readonly nearShadowSize: number;
  readonly farShadowSize: number;
  readonly cloudSize: number;
  readonly birds: number;
}

export const VIEW_PRESETS: Readonly<Record<ViewQuality, ViewPreset>> = {
  low: {
    maxDpr: 1,
    pixelBudget: 1_500_000,
    msaa: 2,
    bloomLevels: 0,
    nearShadowSize: 1024,
    farShadowSize: 1024,
    cloudSize: 1536,
    birds: 0,
  },
  medium: {
    maxDpr: 1.5,
    pixelBudget: 2_800_000,
    msaa: 4,
    bloomLevels: 4,
    nearShadowSize: 1536,
    farShadowSize: 2048,
    cloudSize: 2048,
    birds: 7,
  },
  high: {
    maxDpr: 2,
    pixelBudget: 5_000_000,
    msaa: 4,
    bloomLevels: 5,
    nearShadowSize: 2048,
    farShadowSize: 4096,
    cloudSize: 3072,
    birds: 9,
  },
};
