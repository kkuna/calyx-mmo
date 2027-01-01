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
  /** Ambient occlusion taps at half resolution; 0 turns occlusion and light shafts off. */
  readonly occlusionTaps: number;
  /** Steps through the sun's shadow map for volumetric light shafts. */
  readonly shaftSteps: number;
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
    occlusionTaps: 0,
    shaftSteps: 0,
    cloudSize: 1024,
    birds: 0,
  },
  medium: {
    maxDpr: 1.5,
    pixelBudget: 2_800_000,
    msaa: 4,
    bloomLevels: 4,
    nearShadowSize: 1536,
    farShadowSize: 2048,
    occlusionTaps: 8,
    shaftSteps: 10,
    cloudSize: 1536,
    birds: 5,
  },
  high: {
    maxDpr: 2,
    pixelBudget: 5_000_000,
    msaa: 4,
    bloomLevels: 5,
    nearShadowSize: 2048,
    farShadowSize: 4096,
    occlusionTaps: 12,
    shaftSteps: 16,
    cloudSize: 2048,
    birds: 7,
  },
};
